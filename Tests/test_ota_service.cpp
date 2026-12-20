// OtaServiceImpl end-to-end on host: the real download → verify → flash → activate
// sequence, against fake HTTP (esp_http_client_stub) and a fake two-slot flash
// (esp_ota_ops_stub). The signing key is generated inside the test; the release key
// (kFirmwarePub) is never used to sign here.
//
// What each test proves (control = the other test of the pair):
//   signed+newer          → written to the inactive slot, boot slot switched
//   tampered / wrong key  → aborted, boot slot stays on the running image
//   connection drop / flash write error / IDF image check fails → aborted or not
//     activated, boot slot unchanged (the device keeps running the old image)
//   boot-time gate: PENDING_VERIFY image is confirmed; an already valid one is not
//     touched (crash before confirm = bootloader rollback, verified only on hardware)
#include <gtest/gtest.h>
#include "mbedtls/ecp.h"
#include "mbedtls/entropy.h"
#include "mbedtls/ctr_drbg.h"
#include "mbedtls/ecdsa.h"
#include "mbedtls/sha256.h"
#include "FirmwareSignature.hpp"
#include "FirmwareVersion.hpp"
#include "esp_http_client.h"
#include "esp_ota_ops.h"
#include "impl/OtaServiceImpl.hpp"
#include <cstring>
#include <vector>

using Arcana::OtaService;
using Arcana::OtaServiceImpl;

namespace {

struct TestSigner {
    mbedtls_entropy_context entropy;
    mbedtls_ctr_drbg_context ctr;
    mbedtls_ecp_keypair kp;
    uint8_t pub[64];
    explicit TestSigner(const char* pers) {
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
    // Same trailer layout as tools/sign_firmware.py.
    std::vector<uint8_t> sign(const std::vector<uint8_t>& image, uint32_t version,
                              const char* board) {
        uint8_t t[128] = {};
        memcpy(t, Arcana::Ota::kTrailerMagic, 8);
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

TestSigner& trusted() { static TestSigner s("ota-test-trusted"); return s; }
TestSigner& stranger() { static TestSigner s("ota-test-stranger"); return s; }

// Newer than whatever FirmwareVersion.hpp says the running image is.
uint32_t newerVersion() {
    return Arcana::Ota::ParseVersion(Arcana::kFirmwareVersionString) + 1;
}

std::vector<uint8_t> image() {
    std::vector<uint8_t> v(5000);   // > one 1024-byte read chunk, not a multiple of it
    for (size_t i = 0; i < v.size(); ++i) v[i] = (uint8_t)(i * 31 + 7);
    return v;
}

class OtaServiceTest : public ::testing::Test {
protected:
    void SetUp() override {
        http_test_reset();
        ota_fake_reset();
    }
    void serve(const std::vector<uint8_t>& d) {
        http_test_set_response(d.data(), (int)d.size(), 200);
    }
    bool run(OtaServiceImpl& svc, uint32_t size) {
        return svc.startUpdate("fw.example.com", 443, "/fw.signed.bin", size, 0);
    }
    void expectStillOnOldImage() {
        EXPECT_EQ(ota_fake().boot, &ota_fake().slot0) << "boot slot must not change";
        EXPECT_EQ(ota_fake().setBootCalls, 0);
    }
    OtaServiceImpl svc{trusted().pub};
};

TEST_F(OtaServiceTest, SignedNewerImageIsFlashedAndActivated) {
    auto img = image();
    auto dl = trusted().sign(img, newerVersion(), CONFIG_IDF_TARGET);
    serve(dl);
    EXPECT_TRUE(run(svc, (uint32_t)dl.size()));
    EXPECT_EQ(ota_fake().written, img) << "only image bytes go to flash, not the trailer";
    EXPECT_TRUE(ota_fake().ended);
    EXPECT_FALSE(ota_fake().aborted);
    EXPECT_EQ(ota_fake().boot, &ota_fake().slot1);
    EXPECT_EQ(svc.getLastError(), OtaService::kErrNone);
    EXPECT_EQ(svc.getProgress(), 100);
}

TEST_F(OtaServiceTest, TamperedImageIsRejectedAndNotActivated) {
    auto dl = trusted().sign(image(), newerVersion(), CONFIG_IDF_TARGET);
    dl[1234] ^= 0x01;
    serve(dl);
    EXPECT_FALSE(run(svc, (uint32_t)dl.size()));
    EXPECT_TRUE(ota_fake().aborted);
    EXPECT_FALSE(ota_fake().ended);
    EXPECT_EQ(svc.getLastError(), OtaService::kErrSignature);
    expectStillOnOldImage();
}

TEST_F(OtaServiceTest, ImageSignedByOtherKeyIsRejected) {
    auto dl = stranger().sign(image(), newerVersion(), CONFIG_IDF_TARGET);
    serve(dl);
    EXPECT_FALSE(run(svc, (uint32_t)dl.size()));
    EXPECT_TRUE(ota_fake().aborted);
    EXPECT_EQ(svc.getLastError(), OtaService::kErrSignature);
    expectStillOnOldImage();
}

TEST_F(OtaServiceTest, UnsignedImageIsRejected) {
    auto dl = image();
    serve(dl);
    EXPECT_FALSE(run(svc, (uint32_t)dl.size()));
    EXPECT_EQ(svc.getLastError(), OtaService::kErrSignature);
    expectStillOnOldImage();
}

TEST_F(OtaServiceTest, SameVersionIsRejectedAsDowngrade) {
    auto dl = trusted().sign(image(), newerVersion() - 1, CONFIG_IDF_TARGET);
    serve(dl);
    EXPECT_FALSE(run(svc, (uint32_t)dl.size()));
    EXPECT_EQ(svc.getLastError(), OtaService::kErrDowngrade);
    expectStillOnOldImage();
}

TEST_F(OtaServiceTest, ConnectionDropMidDownloadAbortsAndKeepsOldImage) {
    auto dl = trusted().sign(image(), newerVersion(), CONFIG_IDF_TARGET);
    serve(dl);
    http_test_set_read_fail_after(3000);
    EXPECT_FALSE(run(svc, (uint32_t)dl.size()));
    EXPECT_TRUE(ota_fake().aborted);
    EXPECT_EQ(svc.getLastError(), OtaService::kErrHttp);
    EXPECT_FALSE(svc.isActive()) << "a failed OTA must allow a retry";
    expectStillOnOldImage();
}

TEST_F(OtaServiceTest, FlashWriteErrorAbortsAndKeepsOldImage) {
    auto dl = trusted().sign(image(), newerVersion(), CONFIG_IDF_TARGET);
    serve(dl);
    ota_fake().writeFailAfter = 2048;
    EXPECT_FALSE(run(svc, (uint32_t)dl.size()));
    EXPECT_TRUE(ota_fake().aborted);
    EXPECT_EQ(svc.getLastError(), OtaService::kErrFlash);
    expectStillOnOldImage();
}

TEST_F(OtaServiceTest, IdfImageValidationFailureIsNotActivated) {
    auto dl = trusted().sign(image(), newerVersion(), CONFIG_IDF_TARGET);
    serve(dl);
    ota_fake().endResult = ESP_FAIL;   // esp_ota_end validates the app image header
    EXPECT_FALSE(run(svc, (uint32_t)dl.size()));
    EXPECT_EQ(svc.getLastError(), OtaService::kErrFlash);
    expectStillOnOldImage();
}

TEST_F(OtaServiceTest, SizeContractMismatchWritesNothing) {
    auto dl = trusted().sign(image(), newerVersion(), CONFIG_IDF_TARGET);
    serve(dl);
    EXPECT_FALSE(run(svc, (uint32_t)dl.size() + 1));
    EXPECT_EQ(svc.getLastError(), OtaService::kErrSize);
    EXPECT_FALSE(ota_fake().begun);
    expectStillOnOldImage();
}

TEST_F(OtaServiceTest, BadCrcIsRejected) {
    auto dl = trusted().sign(image(), newerVersion(), CONFIG_IDF_TARGET);
    serve(dl);
    EXPECT_FALSE(svc.startUpdate("fw.example.com", 443, "/fw.signed.bin",
                                 (uint32_t)dl.size(), 0xDEADBEEF));
    EXPECT_EQ(svc.getLastError(), OtaService::kErrCrc);
    expectStillOnOldImage();
}

TEST_F(OtaServiceTest, HttpErrorStatusAndUrlPolicy) {
    auto dl = trusted().sign(image(), newerVersion(), CONFIG_IDF_TARGET);
    http_test_set_response(dl.data(), (int)dl.size(), 404);
    EXPECT_FALSE(run(svc, (uint32_t)dl.size()));
    EXPECT_EQ(svc.getLastError(), OtaService::kErrHttp);
    EXPECT_FALSE(svc.startUpdate("http://evil", 80, "/x", 0, 0));
    EXPECT_EQ(svc.getLastError(), OtaService::kErrUrl);
    expectStillOnOldImage();
}

TEST_F(OtaServiceTest, SetBootFailureReportsActivateError) {
    auto dl = trusted().sign(image(), newerVersion(), CONFIG_IDF_TARGET);
    serve(dl);
    ota_fake().setBootResult = ESP_FAIL;
    EXPECT_FALSE(run(svc, (uint32_t)dl.size()));
    EXPECT_EQ(svc.getLastError(), OtaService::kErrActivate);
    EXPECT_EQ(ota_fake().boot, &ota_fake().slot0);
}

TEST_F(OtaServiceTest, NoUpdatePartitionOrBeginFailure) {
    auto dl = trusted().sign(image(), newerVersion(), CONFIG_IDF_TARGET);
    serve(dl);
    ota_fake().noUpdatePartition = true;
    EXPECT_FALSE(run(svc, (uint32_t)dl.size()));
    EXPECT_EQ(svc.getLastError(), OtaService::kErrFlash);
    ota_fake_reset();
    ota_fake().beginResult = ESP_FAIL;
    EXPECT_FALSE(run(svc, (uint32_t)dl.size()));
    EXPECT_EQ(svc.getLastError(), OtaService::kErrFlash);
    expectStillOnOldImage();
}

// ── Boot-time rollback gate (called from AppContainer::run after start-up) ──
TEST_F(OtaServiceTest, PendingImageIsConfirmedAfterCleanStart) {
    ota_fake().runningState = ESP_OTA_IMG_PENDING_VERIFY;
    EXPECT_TRUE(svc.confirmRunningImage());
    EXPECT_TRUE(ota_fake().markedValid);
}

TEST_F(OtaServiceTest, AlreadyValidImageIsLeftAlone) {
    ota_fake().runningState = ESP_OTA_IMG_VALID;
    EXPECT_FALSE(svc.confirmRunningImage());
    EXPECT_FALSE(ota_fake().markedValid);
}

TEST_F(OtaServiceTest, ProductionInstanceTrustsOnlyTheReleaseKey) {
    // getInstance() is wired to kFirmwarePub; a test-key image must not pass it.
    auto dl = trusted().sign(image(), newerVersion(), CONFIG_IDF_TARGET);
    serve(dl);
    auto& prod = OtaServiceImpl::getInstance();
    EXPECT_FALSE(prod.startUpdate("fw.example.com", 443, "/fw.signed.bin",
                                  (uint32_t)dl.size(), 0));
    EXPECT_EQ(prod.getLastError(), OtaService::kErrSignature);
    expectStillOnOldImage();
}

} // namespace
