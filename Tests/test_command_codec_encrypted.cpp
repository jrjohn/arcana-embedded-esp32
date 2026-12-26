#include <gtest/gtest.h>
#include "CommandCodec.hpp"
#include "FrameCodec.hpp"
#include "CommandTypes.hpp"
#include "KeyExchangeManager.hpp"
#include "command_client.hpp"
#include "mbedtls/ecp.h"
#include "mbedtls/entropy.h"
#include "mbedtls/ctr_drbg.h"
#include <cstring>

// Compiled with -DCONFIG_CMD_ENCRYPTION_ENABLED=1 and a 64-hex-char PSK to
// exercise the AES-256-CCM crypt path through CommandCodec::Init/Encode/Decode.

using namespace Arcana::Command;

// Forward declaration so KeyExchangeResponseInstallsSessionWithRealManager
// (defined below near the top) can call into the helper that's defined
// further down the file alongside the round-trip session tests.
static bool generateClientKeypair(uint8_t pubOut[64]);

// ── Round-trip via the encryption-enabled codec ────────────────────────────

TEST(CommandCodecEncryptedTest, InitWithValidPskSucceeds) {
    CommandCodec codec;
    EXPECT_EQ(codec.Init(), ESP_OK);
}

// Until frame version 2 this response went out under the command key (PSK). That key is the
// same after every reboot and the counter is not, so there is no such fallback any more.
TEST(CommandCodecEncryptedTest, ResponseWithoutSessionIsNotSent) {
    CommandCodec codec;
    ASSERT_EQ(codec.Init(), ESP_OK);

    CommandResponse rsp{};
    rsp.Source = CommandSource::BLE;
    rsp.ConnectionId = 1;
    rsp.ClusterId = Cluster::System;
    rsp.Command = SystemCmd::Ping;
    rsp.Status = kStatusOk;
    rsp.Fin = true;

    uint8_t buf[512];
    size_t outLen = 0;
    EXPECT_FALSE(codec.EncodeResponse(rsp, buf, sizeof(buf), outLen));
}

TEST(CommandCodecEncryptedTest, KeyExchangeResponseWithoutManagerIsAnError) {
    CommandCodec codec;
    ASSERT_EQ(codec.Init(), ESP_OK);

    // KeyExchange responses have their own key and install the session first.
    // With kex manager == nullptr there is none to install: the client gets an
    // error response instead of a session that does not exist.
    CommandResponse rsp{};
    rsp.Source = CommandSource::BLE;
    rsp.ConnectionId = 7;
    rsp.ClusterId = Cluster::Security;
    rsp.Command = SecurityCmd::KeyExchange;
    rsp.Status = kStatusOk;
    rsp.PayloadLen = 96;  // serverPub(64) + authTag(32)
    memset(rsp.Payload, 0xAB, 96);
    rsp.StreamId = 1;
    rsp.Fin = true;

    uint8_t buf[512];
    size_t outLen = 0;
    ASSERT_TRUE(codec.EncodeResponse(rsp, buf, sizeof(buf), outLen));
    TestClient::Client client({0,1,2,3,4,5,6,7,8,9,10,11,12,13,14,15,16,17,18,19,20,21,22,23,24,25,26,27,28,29,30,31});
    TestClient::Response seen;
    ASSERT_TRUE(client.openHandshake({buf, buf + outLen}, seen));
    EXPECT_EQ(seen.status, kStatusError);
    EXPECT_TRUE(seen.payload.empty());
}

// With a real KeyExchangeManager wired in, encoding a successful KeyExchange
// response should call InstallPendingSession.
TEST(CommandCodecEncryptedTest, KeyExchangeResponseInstallsSessionWithRealManager) {
    KeyExchangeManager kex;
    uint8_t psk[CryptoEngine::kKeyLen];
    for (size_t i = 0; i < sizeof(psk); i++) psk[i] = static_cast<uint8_t>(0xB0 + i);
    ASSERT_EQ(kex.Init(psk), ESP_OK);

    // Stage a pending session via PerformKeyExchange so InstallPendingSession
    // has something to install.
    uint8_t clientPub[64];
    ASSERT_TRUE(generateClientKeypair(clientPub));
    uint8_t serverPub[64], authTag[32];
    ASSERT_TRUE(kex.PerformKeyExchange(CommandSource::BLE, 11,
                                          clientPub, serverPub, authTag));

    CommandCodec codec;
    ASSERT_EQ(codec.Init(), ESP_OK);
    codec.SetKeyExchangeManager(&kex);

    // Encode a successful KeyExchange response → installs the session
    CommandResponse rsp{};
    rsp.Source = CommandSource::BLE;
    rsp.ConnectionId = 11;
    rsp.ClusterId = Cluster::Security;
    rsp.Command = SecurityCmd::KeyExchange;
    rsp.Status = kStatusOk;
    rsp.PayloadLen = 96;
    memcpy(rsp.Payload, serverPub, 64);
    memcpy(rsp.Payload + 64, authTag, 32);
    rsp.StreamId = 0;
    rsp.Fin = true;

    uint8_t buf[512];
    size_t outLen = 0;
    EXPECT_TRUE(codec.EncodeResponse(rsp, buf, sizeof(buf), outLen));

    // After InstallPendingSession, the session should be live for (BLE, 11).
    EXPECT_TRUE(kex.HasSession(CommandSource::BLE, 11));
}

// ── Helper: generate a real client keypair so we can run a session install ─

static bool generateClientKeypair(uint8_t pubOut[64]) {
    mbedtls_entropy_context entropy;
    mbedtls_ctr_drbg_context ctr;
    mbedtls_ecp_group grp;
    mbedtls_mpi d;
    mbedtls_ecp_point Q;

    mbedtls_entropy_init(&entropy);
    mbedtls_ctr_drbg_init(&ctr);
    mbedtls_ecp_group_init(&grp);
    mbedtls_mpi_init(&d);
    mbedtls_ecp_point_init(&Q);

    const char* pers = "codec_encrypted_test";
    bool ok = false;
    do {
        if (mbedtls_ctr_drbg_seed(&ctr, mbedtls_entropy_func, &entropy,
                                   reinterpret_cast<const unsigned char*>(pers),
                                   strlen(pers)) != 0) break;
        if (mbedtls_ecp_group_load(&grp, MBEDTLS_ECP_DP_SECP256R1) != 0) break;
        if (mbedtls_ecp_gen_keypair(&grp, &d, &Q,
                                     mbedtls_ctr_drbg_random, &ctr) != 0) break;
        if (mbedtls_mpi_write_binary(&Q.MBEDTLS_PRIVATE(X), pubOut, 32) != 0) break;
        if (mbedtls_mpi_write_binary(&Q.MBEDTLS_PRIVATE(Y), pubOut + 32, 32) != 0) break;
        ok = true;
    } while (false);

    mbedtls_ecp_point_free(&Q);
    mbedtls_mpi_free(&d);
    mbedtls_ecp_group_free(&grp);
    mbedtls_ctr_drbg_free(&ctr);
    mbedtls_entropy_free(&entropy);
    return ok;
}

// ── Session-key encrypt path: install a real session, then encode a non-
//    KeyExchange response so it goes through EncryptWithSession.

TEST(CommandCodecEncryptedTest, EncodeWithInstalledSessionEncryptsViaSession) {
    // Build a real KeyExchangeManager + install a session for (BLE, 1)
    KeyExchangeManager kex;
    uint8_t psk[CryptoEngine::kKeyLen];
    for (size_t i = 0; i < sizeof(psk); i++) psk[i] = static_cast<uint8_t>(i);
    ASSERT_EQ(kex.Init(psk), ESP_OK);

    uint8_t clientPub[64];
    ASSERT_TRUE(generateClientKeypair(clientPub));
    uint8_t serverPub[64], authTag[32];
    ASSERT_TRUE(kex.PerformKeyExchange(CommandSource::BLE, 1,
                                          clientPub, serverPub, authTag));
    ASSERT_TRUE(kex.InstallPendingSession(CommandSource::BLE, 1));

    CommandCodec codec;
    ASSERT_EQ(codec.Init(), ESP_OK);
    codec.SetKeyExchangeManager(&kex);

    // Non-KeyExchange response → goes through session encrypt path
    CommandResponse rsp{};
    rsp.Source = CommandSource::BLE;
    rsp.ConnectionId = 1;
    rsp.ClusterId = Cluster::System;
    rsp.Command = SystemCmd::Ping;
    rsp.Status = kStatusOk;
    rsp.PayloadLen = 4;
    rsp.Payload[0] = 0x10; rsp.Payload[1] = 0x20;
    rsp.Payload[2] = 0x30; rsp.Payload[3] = 0x40;
    rsp.StreamId = 9;
    rsp.Fin = true;

    for (uint8_t i = 0; i < 5; i++) {
        uint8_t buf[512];
        size_t outLen = 0;
        ASSERT_TRUE(codec.EncodeResponse(rsp, buf, sizeof(buf), outLen));
        EXPECT_GT(outLen, FrameCodec::kOverhead);
        EXPECT_EQ(buf[0], FrameCodec::kMagic[0]);
        EXPECT_EQ(buf[1], FrameCodec::kMagic[1]);
        EXPECT_EQ(buf[2], FrameCodec::kVersionEncrypted);
        EXPECT_EQ(buf[FrameCodec::kHeaderLen], i);   // counter, never repeated
    }
}

TEST(CommandCodecEncryptedTest, DecodeRejectsRandomGarbage) {
    CommandCodec codec;
    ASSERT_EQ(codec.Init(), ESP_OK);
    // Build a valid frame envelope around random "encrypted" garbage.
    // Decryption fails, as a session message and as a key exchange.
    uint8_t garbage[40];
    for (int i = 0; i < 40; i++) garbage[i] = static_cast<uint8_t>(i ^ 0x55);

    uint8_t frame[80];
    size_t outLen = 0;
    CommandRequest req;
    for (uint8_t flags : {FrameCodec::kFlagFin, FrameCodec::kFlagHandshake}) {
        ASSERT_TRUE(FrameCodec::Frame(garbage, sizeof(garbage), frame, sizeof(frame), outLen,
                                        flags, 0, FrameCodec::kVersionEncrypted));
        EXPECT_FALSE(codec.DecodeRequest(CommandSource::BLE, 0, frame, outLen, req));
    }
}

