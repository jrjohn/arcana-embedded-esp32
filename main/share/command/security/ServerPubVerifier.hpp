#pragma once

// Verify the registration server's ECDH public key against the company key.
//
// Server side (tools/server/registration_api.py ecdsa_sign_server_pub):
//   sig = ECDSA-P256-SHA256(company_priv, server_pub[64] || device_id[0:8]), DER.
// device_id is bound in so a signature captured for one device cannot be
// replayed to another. Strict DER only — any anomaly is a rejection.
//
// Uses the raw mbedtls primitives (sha256 / ecp / ecdsa), not PSA, for the
// same reason as EcdhShared.hpp and CryptoMac.hpp.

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
namespace Crypto {

namespace detail {
// One positive, minimally-encoded DER INTEGER → 32-byte big-endian.
inline bool DerReadInt(const uint8_t*& p, const uint8_t* end, uint8_t out[32]) {
    if (end - p < 2 || p[0] != 0x02) return false;
    size_t n = p[1];
    p += 2;
    if (n == 0 || n > 33 || static_cast<size_t>(end - p) < n) return false;
    if (p[0] & 0x80) return false;                              // negative
    if (n > 1 && p[0] == 0x00 && !(p[1] & 0x80)) return false;  // non-minimal
    if (n == 33) { ++p; --n; }                                  // sign pad
    memset(out, 0, 32);
    memcpy(out + (32 - n), p, n);
    p += n;
    return true;
}
} // namespace detail

/** @return true only if derSig verifies under companyPub (64-byte raw x||y). */
inline bool VerifyServerPubSignature(const uint8_t companyPub[64],
                                     const uint8_t serverPub[64],
                                     const char* deviceId,
                                     const uint8_t* derSig, size_t derLen) {
    if (!companyPub || !serverPub || !deviceId || !derSig) return false;
    if (derLen < 8 || derLen > 72) return false;
    if (derSig[0] != 0x30 || derSig[1] >= 0x80 ||
        static_cast<size_t>(derSig[1]) + 2 != derLen) return false;
    const uint8_t* p = derSig + 2;
    const uint8_t* end = derSig + derLen;
    uint8_t rs[64];
    if (!detail::DerReadInt(p, end, rs) || !detail::DerReadInt(p, end, rs + 32) || p != end)
        return false;

    uint8_t hash[32];
    mbedtls_sha256_context sc;
    mbedtls_sha256_init(&sc);
    mbedtls_sha256_starts(&sc, 0);
    mbedtls_sha256_update(&sc, serverPub, 64);
    mbedtls_sha256_update(&sc, reinterpret_cast<const uint8_t*>(deviceId), 8);
    mbedtls_sha256_finish(&sc, hash);
    mbedtls_sha256_free(&sc);

    mbedtls_ecp_group grp;
    mbedtls_ecp_point Q;
    mbedtls_mpi r, s;
    mbedtls_ecp_group_init(&grp);
    mbedtls_ecp_point_init(&Q);
    mbedtls_mpi_init(&r);
    mbedtls_mpi_init(&s);

    uint8_t uncomp[65];
    uncomp[0] = 0x04;
    memcpy(uncomp + 1, companyPub, 64);

    // mbedtls_ecdsa_verify itself rejects r, s outside [1, n-1].
    bool ok =
        mbedtls_ecp_group_load(&grp, MBEDTLS_ECP_DP_SECP256R1) == 0 &&
        mbedtls_ecp_point_read_binary(&grp, &Q, uncomp, sizeof(uncomp)) == 0 &&
        mbedtls_ecp_check_pubkey(&grp, &Q) == 0 &&
        mbedtls_mpi_read_binary(&r, rs, 32) == 0 &&
        mbedtls_mpi_read_binary(&s, rs + 32, 32) == 0 &&
        mbedtls_ecdsa_verify(&grp, hash, sizeof(hash), &Q, &r, &s) == 0;

    mbedtls_mpi_free(&s);
    mbedtls_mpi_free(&r);
    mbedtls_ecp_point_free(&Q);
    mbedtls_ecp_group_free(&grp);
    return ok;
}

} // namespace Crypto
} // namespace Arcana
