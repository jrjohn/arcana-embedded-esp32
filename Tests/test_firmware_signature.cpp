// OTA image gate: signature trailer, board, version, URL policy.
//
// Control run: -DARCANA_OTA_CONTROL_OLD swaps the gate for the pre-fix acceptance rule
// (CRC-32 only, skipped when expectedCrc32 == 0; URL built as http://). Under the control
// the "accepts valid" tests pass and every rejection test fails — that proves the tests
// see the hole the fix closes.
#include <gtest/gtest.h>
#include "mbedtls/ecp.h"
#include "mbedtls/entropy.h"
#include "mbedtls/ctr_drbg.h"
#include "mbedtls/ecdsa.h"
#include "mbedtls/sha256.h"
#include "FirmwareSignature.hpp"
#include "OtaUrl.hpp"
#include "FirmwareVersion.hpp"
#include "CompanyKey.hpp"
#include "FirmwareKey.hpp"
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>
#include <zlib.h>

using namespace Arcana::Ota;

namespace {

// Produced by tools/sign_firmware.py with tools/keys/test_firmware_signing_key.pem:
// image = 300 bytes (i*7+3)&0xff, version 1.5.3, board "esp32". Proves the tool and the
// device verifier agree on the format byte-for-byte.
static const uint8_t kToolPub[64] = {
    0x9e, 0x80, 0x99, 0xe8, 0xcf, 0xf7, 0xe7, 0x9e, 0x24, 0xca, 0xaf, 0x7c,
    0xd3, 0x7b, 0xd3, 0xd4, 0x56, 0x92, 0x78, 0x98, 0x38, 0x8a, 0x7b, 0x4e,
    0xc5, 0x0b, 0x2a, 0x2a, 0xf9, 0xaa, 0x0a, 0xe8, 0x9a, 0x47, 0x58, 0x54,
    0x3e, 0xa0, 0x19, 0x1b, 0x44, 0x99, 0x1a, 0xae, 0x63, 0x6d, 0x3f, 0x79,
    0xac, 0xb6, 0xb6, 0xa6, 0xda, 0x40, 0xee, 0xcf, 0xf8, 0x6d, 0x14, 0xf5,
    0x46, 0x7d, 0xb6, 0x6a
};
static const uint8_t kToolTrailer[128] = {
    0x41, 0x52, 0x43, 0x46, 0x57, 0x53, 0x47, 0x31, 0xcb, 0x55, 0x0f, 0x00,
    0x65, 0x73, 0x70, 0x33, 0x32, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x2c, 0x01, 0x00, 0x00, 0x04, 0x77, 0x3f, 0x87,
    0x26, 0xc8, 0x1c, 0xaf, 0xcf, 0xa1, 0xa0, 0x9a, 0x82, 0x66, 0x4b, 0x98,
    0xb0, 0x0d, 0x20, 0x21, 0x03, 0x1a, 0x17, 0x15, 0xbc, 0xa1, 0x15, 0x4f,
    0x2d, 0xad, 0x34, 0x72, 0xee, 0x94, 0xe6, 0x3b, 0xdd, 0xa6, 0x04, 0xa1,
    0x69, 0xa8, 0xc6, 0xd8, 0xb9, 0xc0, 0xdd, 0xa1, 0x2c, 0x62, 0x02, 0x0a,
    0xd9, 0x61, 0x09, 0x29, 0xf1, 0x43, 0xc4, 0xca, 0x83, 0xca, 0xd0, 0x1a,
    0x5a, 0x4b, 0xeb, 0xf9, 0x3b, 0x27, 0x50, 0x78, 0x6c, 0xbe, 0x9d, 0x64,
    0xe9, 0x9d, 0x4b, 0x0d, 0x82, 0x6e, 0x3c, 0x29, 0x66, 0xa6, 0xdd, 0xd7,
    0xf3, 0xda, 0x79, 0x26, 0x9a, 0x7f, 0x4b, 0xa7
};

std::vector<uint8_t> toolImage() {
    std::vector<uint8_t> v(300);
    for (size_t i = 0; i < v.size(); ++i) v[i] = (uint8_t)((i * 7 + 3) & 0xff);
    return v;
}

struct Signer {
    mbedtls_entropy_context entropy;
    mbedtls_ctr_drbg_context ctr;
    mbedtls_ecp_keypair kp;
    uint8_t pub[64];
    explicit Signer(const char* pers) {
        mbedtls_entropy_init(&entropy);
        mbedtls_ctr_drbg_init(&ctr);
        mbedtls_ecp_keypair_init(&kp);
        mbedtls_ctr_drbg_seed(&ctr, mbedtls_entropy_func, &entropy,
                              reinterpret_cast<const unsigned char*>(pers), strlen(pers));
        mbedtls_ecp_gen_key(MBEDTLS_ECP_DP_SECP256R1, &kp, mbedtls_ctr_drbg_random, &ctr);
        uint8_t u[65]; size_t olen = 0;
        mbedtls_ecp_point_write_binary(&kp.MBEDTLS_PRIVATE(grp), &kp.MBEDTLS_PRIVATE(Q),
                                       MBEDTLS_ECP_PF_UNCOMPRESSED, &olen, u, sizeof(u));
        memcpy(pub, u + 1, 64);
    }
    static void sha(const uint8_t* d, size_t n, uint8_t out[32]) {
        mbedtls_sha256_context sc;
        mbedtls_sha256_init(&sc);
        mbedtls_sha256_starts(&sc, 0);
        mbedtls_sha256_update(&sc, d, n);
        mbedtls_sha256_finish(&sc, out);
        mbedtls_sha256_free(&sc);
    }
    // Same layout as tools/sign_firmware.py.
    std::vector<uint8_t> sign(const std::vector<uint8_t>& image, uint32_t version,
                              const char* board) {
        uint8_t t[128] = {};
        memcpy(t, kTrailerMagic, 8);
        for (int i = 0; i < 4; ++i) t[8 + i] = (uint8_t)(version >> (8 * i));
        memcpy(t + 12, board, strlen(board));
        uint32_t n = (uint32_t)image.size();
        for (int i = 0; i < 4; ++i) t[28 + i] = (uint8_t)(n >> (8 * i));
        sha(image.data(), image.size(), t + 32);
        uint8_t h[32];
        sha(t, 64, h);
        mbedtls_mpi r, s;
        mbedtls_mpi_init(&r); mbedtls_mpi_init(&s);
        mbedtls_ecdsa_sign(&kp.MBEDTLS_PRIVATE(grp), &r, &s, &kp.MBEDTLS_PRIVATE(d), h, 32,
                           mbedtls_ctr_drbg_random, &ctr);
        mbedtls_mpi_write_binary(&r, t + 64, 32);
        mbedtls_mpi_write_binary(&s, t + 96, 32);
        mbedtls_mpi_free(&r); mbedtls_mpi_free(&s);
        std::vector<uint8_t> out = image;
        out.insert(out.end(), t, t + 128);
        return out;
    }
};

Signer& trusted() { static Signer s("trusted"); return s; }
Signer& stranger() { static Signer s("stranger"); return s; }

constexpr uint32_t kRunning = 1005002;   // 1.5.2

std::vector<uint8_t> sampleImage() {
    std::vector<uint8_t> v(5000);
    for (size_t i = 0; i < v.size(); ++i) v[i] = (uint8_t)(i * 31 + 7);
    return v;
}

uint32_t crcOf(const std::vector<uint8_t>& d) {
    return (uint32_t)crc32(0, d.data(), (uInt)d.size());
}

// The decision OtaServiceImpl makes before esp_ota_set_boot_partition, fed in odd-sized
// chunks like the HTTP loop. Returns true = device would boot the download.
bool deviceAccepts(const std::vector<uint8_t>& download, uint32_t expectedCrc,
                   const uint8_t* pub = trusted().pub, const char* board = "esp32",
                   bool allowDowngrade = false) {
#ifdef ARCANA_OTA_CONTROL_OLD
    (void)pub; (void)board; (void)allowDowngrade;
    return expectedCrc == 0 || crcOf(download) == expectedCrc;
#else
    ImageVerifier v;
    if (!v.begin((uint32_t)download.size())) return false;
    size_t imageBytes = 0;
    for (size_t off = 0; off < download.size(); off += 97) {
        size_t n = std::min<size_t>(97, download.size() - off);
        imageBytes += v.feed(download.data() + off, n);
    }
    if (imageBytes != v.imageLen()) return false;
    if (expectedCrc != 0 && crcOf(download) != expectedCrc) return false;
    return v.finish(pub, board, kRunning, allowDowngrade) == VerifyResult::Ok;
#endif
}

std::string otaUrl(const char* host, const char* path) {
    char url[192];
#ifdef ARCANA_OTA_CONTROL_OLD
    snprintf(url, sizeof(url), "http://%s:%u%s", host, 8443u, path);
    return url;
#else
    return BuildHttpsUrl(host, 8443, path, url, sizeof(url)) ? std::string(url) : std::string();
#endif
}

} // namespace

TEST(OtaGate, AcceptsCorrectlySignedNewerImage) {
    auto img = trusted().sign(sampleImage(), 1005003, "esp32");
    EXPECT_TRUE(deviceAccepts(img, crcOf(img)));
    EXPECT_TRUE(deviceAccepts(img, 0));
}

TEST(OtaGate, RejectsOneFlippedByte) {
    auto img = trusted().sign(sampleImage(), 1005003, "esp32");
    for (size_t pos : {size_t(0), size_t(2500), img.size() - 129, img.size() - 100,
                       img.size() - 1}) {
        auto bad = img; bad[pos] ^= 0x01;
        EXPECT_FALSE(deviceAccepts(bad, 0)) << "flipped byte at " << pos;
        EXPECT_FALSE(deviceAccepts(bad, crcOf(bad))) << "flipped byte at " << pos;
    }
}

TEST(OtaGate, RejectsUnsignedImage) {
    auto raw = sampleImage();
    EXPECT_FALSE(deviceAccepts(raw, 0));
    EXPECT_FALSE(deviceAccepts(raw, crcOf(raw)));
}

TEST(OtaGate, RejectsImageSignedByOtherKey) {
    auto img = stranger().sign(sampleImage(), 1005003, "esp32");
    EXPECT_FALSE(deviceAccepts(img, 0));
    EXPECT_FALSE(deviceAccepts(img, crcOf(img)));
}

TEST(OtaGate, RejectsDowngradeAndSameVersion) {
    auto older = trusted().sign(sampleImage(), 1005001, "esp32");
    auto same = trusted().sign(sampleImage(), kRunning, "esp32");
    EXPECT_FALSE(deviceAccepts(older, 0));
    EXPECT_FALSE(deviceAccepts(same, crcOf(same)));
}

TEST(OtaGate, CrcZeroStillVerifiesSignature) {
    auto img = stranger().sign(sampleImage(), 1005003, "esp32");
    auto raw = sampleImage();
    EXPECT_FALSE(deviceAccepts(img, 0));
    EXPECT_FALSE(deviceAccepts(raw, 0));
}

TEST(OtaGate, RejectsImageForOtherBoard) {
    auto img = trusted().sign(sampleImage(), 1005003, "esp32s3");
    EXPECT_FALSE(deviceAccepts(img, 0, trusted().pub, "esp32"));
}

TEST(OtaGate, RejectsHttpUrl) {
    EXPECT_EQ(otaUrl("ota.example.com", "/fw.bin"), "https://ota.example.com:8443/fw.bin");
    EXPECT_EQ(otaUrl("http://evil.example", "/fw.bin"), "");
    EXPECT_EQ(otaUrl("user@host", "/fw.bin"), "");
    EXPECT_EQ(otaUrl("host:80", "/fw.bin"), "");
}

#ifndef ARCANA_OTA_CONTROL_OLD
TEST(OtaGate, DowngradeFlagOnlyRelaxesVersion) {
    auto older = trusted().sign(sampleImage(), 1005001, "esp32");
    EXPECT_TRUE(deviceAccepts(older, 0, trusted().pub, "esp32", true));
    auto forged = stranger().sign(sampleImage(), 1005001, "esp32");
    EXPECT_FALSE(deviceAccepts(forged, 0, trusted().pub, "esp32", true));
}

TEST(OtaGate, ToolFixtureVerifiesOnDevice) {
    auto img = toolImage();
    std::vector<uint8_t> blob = img;
    blob.insert(blob.end(), kToolTrailer, kToolTrailer + 128);
    EXPECT_TRUE(deviceAccepts(blob, 0, kToolPub, "esp32"));
    // Devices trust only the firmware key: the test key is rejected.
    EXPECT_FALSE(deviceAccepts(blob, 0, Arcana::Crypto::kFirmwarePub, "esp32"));
}

TEST(OtaGate, ImageSignedWithCompanyKeyIsRejected) {
    // Registration (company) key and firmware key are separate trust anchors: an image
    // signed by the company test key must not pass the firmware anchor.
    static Signer companyTest("company-test");
    auto img = companyTest.sign(sampleImage(), 1005003, "esp32");
    EXPECT_FALSE(deviceAccepts(img, 0, trusted().pub));
    EXPECT_TRUE(deviceAccepts(img, 0, companyTest.pub));   // control: the image itself is valid
}

TEST(OtaGate, FirmwarePubIsTheReleaseKeyAndDistinctFromCompanyKey) {
    const char* hex =
        "abda1506a810be9c451abe95feecdaf467fe61d77909aa232a50cf8a397a5d1c"
        "931a613f7c1dba268e64f4407ec0bbca5a079482edce14308a4c81a8392455b2";
    for (int i = 0; i < 64; ++i) {
        unsigned v = 0;
        sscanf(hex + 2 * i, "%2x", &v);
        EXPECT_EQ(Arcana::Crypto::kFirmwarePub[i], (uint8_t)v) << "byte " << i;
    }
    EXPECT_NE(memcmp(Arcana::Crypto::kFirmwarePub, Arcana::Crypto::kCompanyPub, 64), 0);
}

TEST(OtaGate, VerifierEdgeCases) {
    ImageVerifier v;
    EXPECT_EQ(v.finish(trusted().pub, "esp32", kRunning, false), VerifyResult::NotStarted);
    EXPECT_FALSE(v.begin(128));
    auto img = trusted().sign(sampleImage(), 1005003, "esp32");
    ASSERT_TRUE(v.begin((uint32_t)img.size()));
    v.feed(img.data(), 100);
    EXPECT_EQ(v.finish(trusted().pub, "esp32", kRunning, false), VerifyResult::Incomplete);
    ASSERT_TRUE(v.begin((uint32_t)img.size()));
    EXPECT_EQ(v.feed(nullptr, 5), 0u);
    v.feed(img.data(), img.size());
    EXPECT_EQ(v.finish(nullptr, "esp32", kRunning, false), VerifyResult::BadSignature);
    ASSERT_TRUE(v.begin((uint32_t)img.size()));
    v.feed(img.data(), img.size());
    EXPECT_EQ(v.finish(trusted().pub, "a-board-name-too-long", kRunning, false),
              VerifyResult::BoardMismatch);
    // Trailer whose length field disagrees with the download.
    auto shorter = img; shorter.insert(shorter.begin(), 0x00);
    ASSERT_TRUE(v.begin((uint32_t)shorter.size()));
    v.feed(shorter.data(), shorter.size());
    EXPECT_EQ(v.finish(trusted().pub, "esp32", kRunning, false), VerifyResult::LengthMismatch);
    // Signed hash that does not match the image (trailer re-signed over another image).
    auto other = sampleImage(); other[0] ^= 0xFF;
    auto t = trusted().sign(other, 1005003, "esp32");
    auto spliced = sampleImage();
    spliced.insert(spliced.end(), t.end() - 128, t.end());
    ASSERT_TRUE(v.begin((uint32_t)spliced.size()));
    v.feed(spliced.data(), spliced.size());
    EXPECT_EQ(v.finish(trusted().pub, "esp32", kRunning, false), VerifyResult::HashMismatch);
}

TEST(OtaGate, VersionParsing) {
    static_assert(ParseVersion("1.5.2") == 1005002);
    EXPECT_NE(ParseVersion(Arcana::kFirmwareVersionString), 0u);
    EXPECT_EQ(ParseVersion("1.5"), 0u);
    EXPECT_EQ(ParseVersion("1.5.2.1"), 0u);
    EXPECT_EQ(ParseVersion("1..2"), 0u);
    EXPECT_EQ(ParseVersion("1.1000.0"), 0u);
    EXPECT_EQ(ParseVersion("v1.5.2"), 0u);
}

TEST(OtaGate, UrlPolicyEdgeCases) {
    char url[32];
    EXPECT_FALSE(BuildHttpsUrl(nullptr, 443, "/a", url, sizeof(url)));
    EXPECT_FALSE(BuildHttpsUrl("h", 0, "/a", url, sizeof(url)));
    EXPECT_FALSE(BuildHttpsUrl("", 443, "/a", url, sizeof(url)));
    EXPECT_FALSE(BuildHttpsUrl("h", 443, "a", url, sizeof(url)));
    EXPECT_FALSE(BuildHttpsUrl("h", 443, "/a b", url, sizeof(url)));
    EXPECT_FALSE(BuildHttpsUrl("h", 443, "/a#x", url, sizeof(url)));
    EXPECT_FALSE(BuildHttpsUrl("a-very-long-host-name.example.com", 443, "/a", url, sizeof(url)));
}
#endif
