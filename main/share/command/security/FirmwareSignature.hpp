#pragma once

// Signed OTA image — verification of the trailer appended by tools/sign_firmware.py.
//
// Download = image bytes || 128-byte trailer (all integers little-endian):
//
//   off  len  field
//     0    8  magic      "ARCFWSG1"
//     8    4  version    uint32, MAJOR*1000000 + MINOR*1000 + PATCH
//    12   16  board      target id, NUL padded (CONFIG_IDF_TARGET, e.g. "esp32s3")
//    28    4  imageLen   bytes of image before the trailer
//    32   32  sha256     SHA-256(image)
//    64   64  signature  ECDSA-P256 raw r||s over SHA-256(trailer[0..64))
//
// The signed region binds hash, version and board together, so a valid image cannot
// be replayed as an older version or onto another board. The verifier is fed the
// download in order; only image bytes are passed through to flash, and finish()
// must return Ok before the caller may switch the boot partition.
//
// Uses the raw mbedtls primitives (sha256 / ecp / ecdsa), same as ServerPubVerifier.

#ifndef MBEDTLS_DECLARE_PRIVATE_IDENTIFIERS
#define MBEDTLS_DECLARE_PRIVATE_IDENTIFIERS
#endif
#include "mbedtls/ecp.h"
#include "mbedtls/private/ecp.h"
#include "mbedtls/private/ecdsa.h"
#include "mbedtls/private/sha256.h"
#include <cstddef>
#include <cstdint>
#include <cstring>

namespace Arcana {
namespace Ota {

constexpr size_t kTrailerSize = 128;
constexpr size_t kSignedLen = 64;
constexpr size_t kBoardLen = 16;
constexpr char kTrailerMagic[8] = {'A', 'R', 'C', 'F', 'W', 'S', 'G', '1'};

enum class VerifyResult : uint8_t {
    Ok = 0,
    NotStarted,
    Incomplete,     // fewer bytes fed than announced
    BadMagic,       // no trailer / unsigned image
    LengthMismatch,
    BoardMismatch,
    Downgrade,      // version <= running version
    HashMismatch,   // image bytes differ from the signed hash
    BadSignature,   // not signed by the trusted key
};

/** "1.5.2" → 1005002; 0 on malformed input. constexpr so it can run at compile time. */
constexpr uint32_t ParseVersion(const char* s) {
    uint32_t parts[3] = {0, 0, 0};
    int idx = 0;
    bool digit = false;
    for (; *s; ++s) {
        if (*s >= '0' && *s <= '9') {
            parts[idx] = parts[idx] * 10 + static_cast<uint32_t>(*s - '0');
            if (parts[idx] > 999) return 0;
            digit = true;
        } else if (*s == '.' && digit && idx < 2) {
            ++idx;
            digit = false;
        } else {
            return 0;
        }
    }
    if (idx != 2 || !digit) return 0;
    return parts[0] * 1000000u + parts[1] * 1000u + parts[2];
}

/** ECDSA-P256 verify of a 32-byte hash with raw r||s against raw x||y. */
inline bool VerifyP256Raw(const uint8_t pub[64], const uint8_t hash[32], const uint8_t rs[64]) {
    mbedtls_ecp_group grp;
    mbedtls_ecp_point Q;
    mbedtls_mpi r, s;
    mbedtls_ecp_group_init(&grp);
    mbedtls_ecp_point_init(&Q);
    mbedtls_mpi_init(&r);
    mbedtls_mpi_init(&s);
    uint8_t uncomp[65];
    uncomp[0] = 0x04;
    memcpy(uncomp + 1, pub, 64);
    // mbedtls_ecdsa_verify rejects r, s outside [1, n-1].
    bool ok =
        mbedtls_ecp_group_load(&grp, MBEDTLS_ECP_DP_SECP256R1) == 0 &&
        mbedtls_ecp_point_read_binary(&grp, &Q, uncomp, sizeof(uncomp)) == 0 &&
        mbedtls_ecp_check_pubkey(&grp, &Q) == 0 &&
        mbedtls_mpi_read_binary(&r, rs, 32) == 0 &&
        mbedtls_mpi_read_binary(&s, rs + 32, 32) == 0 &&
        mbedtls_ecdsa_verify(&grp, hash, 32, &Q, &r, &s) == 0;
    mbedtls_mpi_free(&s);
    mbedtls_mpi_free(&r);
    mbedtls_ecp_point_free(&Q);
    mbedtls_ecp_group_free(&grp);
    return ok;
}

/**
 * Streaming verifier. Usage:
 *   begin(contentLength) → feed(chunk) returns how many leading bytes of the chunk are
 *   image bytes (write exactly those to flash) → finish(...) == Ok before activating.
 */
class ImageVerifier {
public:
    ImageVerifier() { mbedtls_sha256_init(&mSha); }
    ~ImageVerifier() { mbedtls_sha256_free(&mSha); }
    ImageVerifier(const ImageVerifier&) = delete;
    ImageVerifier& operator=(const ImageVerifier&) = delete;

    /** @return false if the download cannot contain an image plus trailer. */
    bool begin(uint32_t totalLen) {
        mStarted = false;
        mFed = 0;
        if (totalLen <= kTrailerSize) return false;
        mTotal = totalLen;
        mImageLen = totalLen - kTrailerSize;
        mbedtls_sha256_free(&mSha);
        mbedtls_sha256_init(&mSha);
        mbedtls_sha256_starts(&mSha, 0);
        memset(mTrailer, 0, sizeof(mTrailer));
        mStarted = true;
        return true;
    }

    /** @return number of leading bytes of data that belong to the image. */
    size_t feed(const uint8_t* data, size_t len) {
        if (!mStarted || !data) return 0;
        size_t imagePart = 0;
        if (mFed < mImageLen) {
            uint32_t left = mImageLen - mFed;
            imagePart = len < left ? len : left;
            mbedtls_sha256_update(&mSha, data, imagePart);
        }
        for (size_t i = imagePart; i < len; ++i) {
            uint32_t pos = mFed + static_cast<uint32_t>(i) - mImageLen;
            if (pos < kTrailerSize) mTrailer[pos] = data[i];
        }
        mFed += static_cast<uint32_t>(len);
        return imagePart;
    }

    VerifyResult finish(const uint8_t trustedPub[64], const char* board,
                        uint32_t runningVersion, bool allowDowngrade) {
        if (!mStarted) return VerifyResult::NotStarted;
        mStarted = false;
        if (mFed != mTotal) return VerifyResult::Incomplete;

        uint8_t digest[32];
        mbedtls_sha256_finish(&mSha, digest);

        if (memcmp(mTrailer, kTrailerMagic, sizeof(kTrailerMagic)) != 0)
            return VerifyResult::BadMagic;
        mVersion = rdU32(mTrailer + 8);
        if (rdU32(mTrailer + 28) != mImageLen) return VerifyResult::LengthMismatch;

        char want[kBoardLen] = {};
        if (!board || strlen(board) >= kBoardLen) return VerifyResult::BoardMismatch;
        memcpy(want, board, strlen(board));
        if (memcmp(mTrailer + 12, want, kBoardLen) != 0) return VerifyResult::BoardMismatch;

        // Signature first: version/hash fields are only meaningful once authenticated.
        uint8_t signedHash[32];
        mbedtls_sha256_context sc;
        mbedtls_sha256_init(&sc);
        mbedtls_sha256_starts(&sc, 0);
        mbedtls_sha256_update(&sc, mTrailer, kSignedLen);
        mbedtls_sha256_finish(&sc, signedHash);
        mbedtls_sha256_free(&sc);
        if (!trustedPub || !VerifyP256Raw(trustedPub, signedHash, mTrailer + kSignedLen))
            return VerifyResult::BadSignature;

        if (memcmp(digest, mTrailer + 32, 32) != 0) return VerifyResult::HashMismatch;
        if (!allowDowngrade && mVersion <= runningVersion) return VerifyResult::Downgrade;
        return VerifyResult::Ok;
    }

    uint32_t imageLen() const { return mImageLen; }
    uint32_t version() const { return mVersion; }

private:
    static uint32_t rdU32(const uint8_t* p) {
        return static_cast<uint32_t>(p[0]) | (static_cast<uint32_t>(p[1]) << 8) |
               (static_cast<uint32_t>(p[2]) << 16) | (static_cast<uint32_t>(p[3]) << 24);
    }

    mbedtls_sha256_context mSha;
    uint8_t mTrailer[kTrailerSize] = {};
    uint32_t mTotal = 0;
    uint32_t mImageLen = 0;
    uint32_t mFed = 0;
    uint32_t mVersion = 0;
    bool mStarted = false;
};

} // namespace Ota
} // namespace Arcana
