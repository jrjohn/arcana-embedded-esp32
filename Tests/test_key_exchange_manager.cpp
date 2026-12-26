#include <gtest/gtest.h>
#include "KeyExchangeManager.hpp"
#include "CryptoEngine.hpp"
#include "commands/KeyExchangeCommand.hpp"
#include <cstring>

#include "mbedtls/ecp.h"
#include "mbedtls/ecdh.h"
#include "mbedtls/entropy.h"
#include "mbedtls/ctr_drbg.h"

using namespace Arcana::Command;

// ── Helper: generate a valid P-256 keypair, return raw public key (x||y) ───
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

    const char* pers = "test_client";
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

static void makePsk(uint8_t psk[CryptoEngine::kKeyLen]) {
    for (size_t i = 0; i < CryptoEngine::kKeyLen; i++) {
        psk[i] = static_cast<uint8_t>(0xA0 + i);
    }
}

// ── Init ───────────────────────────────────────────────────────────────────

TEST(KeyExchangeManagerTest, InitWithPskSucceeds) {
    KeyExchangeManager kex;
    uint8_t psk[CryptoEngine::kKeyLen];
    makePsk(psk);
    EXPECT_EQ(kex.Init(psk), ESP_OK);
}

// ── PerformKeyExchange ──────────────────────────────────────────────────────

TEST(KeyExchangeManagerTest, PerformKeyExchangeWithValidPubKey) {
    KeyExchangeManager kex;
    uint8_t psk[CryptoEngine::kKeyLen];
    makePsk(psk);
    ASSERT_EQ(kex.Init(psk), ESP_OK);

    uint8_t clientPub[64];
    ASSERT_TRUE(generateClientKeypair(clientPub));

    uint8_t serverPub[64] = {0};
    uint8_t authTag[32] = {0};
    EXPECT_TRUE(kex.PerformKeyExchange(CommandSource::BLE, 1, clientPub, serverPub, authTag));

    // Server pub key + auth tag should be populated
    bool serverPubNonZero = false;
    for (int i = 0; i < 64; i++) if (serverPub[i] != 0) { serverPubNonZero = true; break; }
    EXPECT_TRUE(serverPubNonZero);

    bool authTagNonZero = false;
    for (int i = 0; i < 32; i++) if (authTag[i] != 0) { authTagNonZero = true; break; }
    EXPECT_TRUE(authTagNonZero);
}

TEST(KeyExchangeManagerTest, PerformKeyExchangeWithBogusPubKeyFails) {
    KeyExchangeManager kex;
    uint8_t psk[CryptoEngine::kKeyLen];
    makePsk(psk);
    ASSERT_EQ(kex.Init(psk), ESP_OK);

    // All zeros is not on the curve
    uint8_t clientPub[64] = {0};
    uint8_t serverPub[64];
    uint8_t authTag[32];
    EXPECT_FALSE(kex.PerformKeyExchange(CommandSource::BLE, 1, clientPub, serverPub, authTag));
}

TEST(KeyExchangeManagerTest, DuplicateKeyExchangeForSameConnIsRejected) {
    KeyExchangeManager kex;
    uint8_t psk[CryptoEngine::kKeyLen];
    makePsk(psk);
    ASSERT_EQ(kex.Init(psk), ESP_OK);

    uint8_t clientPub[64];
    ASSERT_TRUE(generateClientKeypair(clientPub));

    uint8_t serverPub[64];
    uint8_t authTag[32];
    EXPECT_TRUE(kex.PerformKeyExchange(CommandSource::BLE, 5, clientPub, serverPub, authTag));
    // Pending without install — duplicate KE for same conn should be rejected
    EXPECT_FALSE(kex.PerformKeyExchange(CommandSource::BLE, 5, clientPub, serverPub, authTag));
}

// ── InstallPendingSession ───────────────────────────────────────────────────

TEST(KeyExchangeManagerTest, InstallPendingSessionAfterKeyExchange) {
    KeyExchangeManager kex;
    uint8_t psk[CryptoEngine::kKeyLen];
    makePsk(psk);
    ASSERT_EQ(kex.Init(psk), ESP_OK);

    uint8_t clientPub[64];
    ASSERT_TRUE(generateClientKeypair(clientPub));

    uint8_t serverPub[64];
    uint8_t authTag[32];
    ASSERT_TRUE(kex.PerformKeyExchange(CommandSource::BLE, 7, clientPub, serverPub, authTag));
    EXPECT_TRUE(kex.InstallPendingSession(CommandSource::BLE, 7));

    // After install, HasSession should report an active session
    EXPECT_TRUE(kex.HasSession(CommandSource::BLE, 7));
}

TEST(KeyExchangeManagerTest, InstallPendingForUnknownConnFails) {
    KeyExchangeManager kex;
    uint8_t psk[CryptoEngine::kKeyLen];
    makePsk(psk);
    ASSERT_EQ(kex.Init(psk), ESP_OK);
    EXPECT_FALSE(kex.InstallPendingSession(CommandSource::BLE, 99));
}

TEST(KeyExchangeManagerTest, InstallPendingForMismatchedConnFails) {
    KeyExchangeManager kex;
    uint8_t psk[CryptoEngine::kKeyLen];
    makePsk(psk);
    ASSERT_EQ(kex.Init(psk), ESP_OK);

    uint8_t clientPub[64];
    ASSERT_TRUE(generateClientKeypair(clientPub));
    uint8_t serverPub[64], authTag[32];
    ASSERT_TRUE(kex.PerformKeyExchange(CommandSource::BLE, 1, clientPub, serverPub, authTag));
    // Try to install for a different connId
    EXPECT_FALSE(kex.InstallPendingSession(CommandSource::BLE, 2));
}

// ── HasSession ──────────────────────────────────────────────────────────────

TEST(KeyExchangeManagerTest, HasSessionIsFalseWithoutSession) {
    KeyExchangeManager kex;
    uint8_t psk[CryptoEngine::kKeyLen];
    makePsk(psk);
    ASSERT_EQ(kex.Init(psk), ESP_OK);
    EXPECT_FALSE(kex.HasSession(CommandSource::BLE, 0));
}

TEST(KeyExchangeManagerTest, DecryptWithoutSessionReturnsFalse) {
    KeyExchangeManager kex;
    uint8_t psk[CryptoEngine::kKeyLen];
    makePsk(psk);
    ASSERT_EQ(kex.Init(psk), ESP_OK);

    uint8_t in[64] = {0};
    uint8_t plain[64];
    size_t plainLen = 0;
    EXPECT_FALSE(kex.DecryptWithSession(CommandSource::BLE, 0, in, sizeof(in),
                                          plain, sizeof(plain), plainLen));
}

TEST(KeyExchangeManagerTest, EncryptWithoutSessionReturnsFalse) {
    KeyExchangeManager kex;
    uint8_t psk[CryptoEngine::kKeyLen];
    makePsk(psk);
    ASSERT_EQ(kex.Init(psk), ESP_OK);

    const char* msg = "hello";
    uint8_t out[64];
    size_t outLen = 0;
    EXPECT_FALSE(kex.EncryptWithSession(CommandSource::BLE, 0,
                                          reinterpret_cast<const uint8_t*>(msg), 5,
                                          out, sizeof(out), outLen));
}

// ── The two directions of a session ────────────────────────────────────────
// Until frame version 2 this test decrypted the device's own output with the device's own
// session. That worked only because both directions shared one key; now it must fail. The
// round trip with a real client is in test_command_session.cpp.

TEST(KeyExchangeManagerTest, DeviceCannotOpenItsOwnOutput) {
    KeyExchangeManager kex;
    uint8_t psk[CryptoEngine::kKeyLen];
    makePsk(psk);
    ASSERT_EQ(kex.Init(psk), ESP_OK);

    uint8_t clientPub[64];
    ASSERT_TRUE(generateClientKeypair(clientPub));
    uint8_t serverPub[64], authTag[32];
    ASSERT_TRUE(kex.PerformKeyExchange(CommandSource::MQTT, 0, clientPub, serverPub, authTag));
    ASSERT_TRUE(kex.InstallPendingSession(CommandSource::MQTT, 0));

    const uint8_t plain[14] = {'s', 'e', 'c', 'r', 'e', 't'};
    uint8_t cipher[128];
    size_t cipherLen = 0;
    ASSERT_TRUE(kex.EncryptWithSession(CommandSource::MQTT, 0, plain, sizeof(plain),
                                         cipher, sizeof(cipher), cipherLen));
    EXPECT_EQ(cipherLen, sizeof(plain) + CryptoEngine::kOverhead);

    uint8_t decoded[128];
    size_t decodedLen = 0;
    EXPECT_FALSE(kex.DecryptWithSession(CommandSource::MQTT, 0,
                                          cipher, cipherLen, decoded, sizeof(decoded), decodedLen));
}

// ── RemoveSession ───────────────────────────────────────────────────────────

TEST(KeyExchangeManagerTest, RemoveSessionFreesSlot) {
    KeyExchangeManager kex;
    uint8_t psk[CryptoEngine::kKeyLen];
    makePsk(psk);
    ASSERT_EQ(kex.Init(psk), ESP_OK);

    uint8_t clientPub[64];
    ASSERT_TRUE(generateClientKeypair(clientPub));
    uint8_t serverPub[64], authTag[32];
    ASSERT_TRUE(kex.PerformKeyExchange(CommandSource::BLE, 3, clientPub, serverPub, authTag));
    ASSERT_TRUE(kex.InstallPendingSession(CommandSource::BLE, 3));
    ASSERT_TRUE(kex.HasSession(CommandSource::BLE, 3));

    kex.RemoveSession(CommandSource::BLE, 3);
    EXPECT_FALSE(kex.HasSession(CommandSource::BLE, 3));
}

TEST(KeyExchangeManagerTest, RemoveNonexistentSessionIsSafe) {
    KeyExchangeManager kex;
    uint8_t psk[CryptoEngine::kKeyLen];
    makePsk(psk);
    ASSERT_EQ(kex.Init(psk), ESP_OK);
    kex.RemoveSession(CommandSource::BLE, 99);  // no crash
    SUCCEED();
}

TEST(KeyExchangeManagerTest, RemovePendingClearsItToo) {
    KeyExchangeManager kex;
    uint8_t psk[CryptoEngine::kKeyLen];
    makePsk(psk);
    ASSERT_EQ(kex.Init(psk), ESP_OK);

    uint8_t clientPub[64];
    ASSERT_TRUE(generateClientKeypair(clientPub));
    uint8_t serverPub[64], authTag[32];
    ASSERT_TRUE(kex.PerformKeyExchange(CommandSource::BLE, 4, clientPub, serverPub, authTag));
    // RemoveSession should also invalidate the pending entry
    kex.RemoveSession(CommandSource::BLE, 4);
    // Now installing should fail since pending was cleared
    EXPECT_FALSE(kex.InstallPendingSession(CommandSource::BLE, 4));
}

// ── Slot exhaustion ─────────────────────────────────────────────────────────

TEST(KeyExchangeManagerTest, SlotExhaustionAfterFourSessions) {
    KeyExchangeManager kex;
    uint8_t psk[CryptoEngine::kKeyLen];
    makePsk(psk);
    ASSERT_EQ(kex.Init(psk), ESP_OK);

    // Install 4 sessions (kMaxSessions = 4)
    for (int i = 0; i < KeyExchangeManager::kMaxSessions; i++) {
        uint8_t clientPub[64];
        ASSERT_TRUE(generateClientKeypair(clientPub));
        uint8_t serverPub[64], authTag[32];
        ASSERT_TRUE(kex.PerformKeyExchange(CommandSource::BLE,
                                             static_cast<uint16_t>(100 + i),
                                             clientPub, serverPub, authTag));
        ASSERT_TRUE(kex.InstallPendingSession(CommandSource::BLE,
                                                static_cast<uint16_t>(100 + i)));
    }

    // 5th session should be rejected (no free slot)
    uint8_t clientPub[64];
    ASSERT_TRUE(generateClientKeypair(clientPub));
    uint8_t serverPub[64], authTag[32];
    ASSERT_TRUE(kex.PerformKeyExchange(CommandSource::BLE, 200,
                                         clientPub, serverPub, authTag));
    EXPECT_FALSE(kex.InstallPendingSession(CommandSource::BLE, 200));
}

// ── Active session rejects new key exchange (covers L97/L100) ──────────────

TEST(KeyExchangeManagerTest, PerformKeyExchangeWhenActiveSessionExistsRejected) {
    KeyExchangeManager kex;
    uint8_t psk[CryptoEngine::kKeyLen];
    makePsk(psk);
    ASSERT_EQ(kex.Init(psk), ESP_OK);

    uint8_t clientPub[64];
    ASSERT_TRUE(generateClientKeypair(clientPub));
    uint8_t serverPub[64], authTag[32];

    // Establish active session for (BLE, 70)
    ASSERT_TRUE(kex.PerformKeyExchange(CommandSource::BLE, 70, clientPub, serverPub, authTag));
    ASSERT_TRUE(kex.InstallPendingSession(CommandSource::BLE, 70));
    ASSERT_TRUE(kex.HasSession(CommandSource::BLE, 70));

    // A second PerformKeyExchange for the SAME (source, connId) must be
    // rejected by the active-session check at L93-101.
    EXPECT_FALSE(kex.PerformKeyExchange(CommandSource::BLE, 70,
                                          clientPub, serverPub, authTag));
}

// ── Re-key after RemoveSession (covers slot reuse path) ────────────────────

TEST(KeyExchangeManagerTest, ReKeyAfterRemoveSessionReusesSlot) {
    KeyExchangeManager kex;
    uint8_t psk[CryptoEngine::kKeyLen];
    makePsk(psk);
    ASSERT_EQ(kex.Init(psk), ESP_OK);

    uint8_t clientPub1[64], clientPub2[64];
    ASSERT_TRUE(generateClientKeypair(clientPub1));
    ASSERT_TRUE(generateClientKeypair(clientPub2));

    uint8_t serverPub[64], authTag[32];

    // Session 1
    ASSERT_TRUE(kex.PerformKeyExchange(CommandSource::BLE, 60,
                                         clientPub1, serverPub, authTag));
    ASSERT_TRUE(kex.InstallPendingSession(CommandSource::BLE, 60));
    ASSERT_TRUE(kex.HasSession(CommandSource::BLE, 60));

    // Disconnect and re-key
    kex.RemoveSession(CommandSource::BLE, 60);
    EXPECT_FALSE(kex.HasSession(CommandSource::BLE, 60));

    ASSERT_TRUE(kex.PerformKeyExchange(CommandSource::BLE, 60,
                                         clientPub2, serverPub, authTag));
    ASSERT_TRUE(kex.InstallPendingSession(CommandSource::BLE, 60));
    EXPECT_TRUE(kex.HasSession(CommandSource::BLE, 60));
}

// ── KeyExchangeCommand integration with real KeyExchangeManager ────────────

TEST(KeyExchangeCommandTest, ExecuteWithValidPubKeySucceeds) {
    KeyExchangeManager kex;
    uint8_t psk[CryptoEngine::kKeyLen];
    makePsk(psk);
    ASSERT_EQ(kex.Init(psk), ESP_OK);

    uint8_t clientPub[64];
    ASSERT_TRUE(generateClientKeypair(clientPub));

    KeyExchangeCommand cmd(&kex);
    CommandRequest req;
    req.Source = CommandSource::BLE;
    req.ConnectionId = 8;
    req.ClusterId = Cluster::Security;
    req.Command = SecurityCmd::KeyExchange;
    req.PayloadLen = 64;
    memcpy(req.Payload, clientPub, 64);

    auto rsp = cmd.Execute(req);
    EXPECT_EQ(rsp.Status, kStatusOk);
    EXPECT_EQ(rsp.PayloadLen, 96);  // 64 serverPub + 32 authTag
}

TEST(KeyExchangeCommandTest, ExecuteWithNullManagerFails) {
    KeyExchangeCommand cmd(nullptr);
    CommandRequest req;
    req.PayloadLen = 64;
    auto rsp = cmd.Execute(req);
    EXPECT_EQ(rsp.Status, kStatusError);
}

TEST(KeyExchangeCommandTest, ExecuteWithWrongPayloadLenFails) {
    KeyExchangeManager kex;
    uint8_t psk[CryptoEngine::kKeyLen];
    makePsk(psk);
    ASSERT_EQ(kex.Init(psk), ESP_OK);

    KeyExchangeCommand cmd(&kex);
    CommandRequest req;
    req.PayloadLen = 32;  // wrong: should be 64
    auto rsp = cmd.Execute(req);
    EXPECT_EQ(rsp.Status, kStatusInvalidParam);
}

TEST(KeyExchangeCommandTest, ExecuteWithBogusPubKeyFails) {
    KeyExchangeManager kex;
    uint8_t psk[CryptoEngine::kKeyLen];
    makePsk(psk);
    ASSERT_EQ(kex.Init(psk), ESP_OK);

    KeyExchangeCommand cmd(&kex);
    CommandRequest req;
    req.PayloadLen = 64;
    memset(req.Payload, 0, 64);  // not on the curve
    auto rsp = cmd.Execute(req);
    EXPECT_EQ(rsp.Status, kStatusError);
}

// ── Independent BLE / MQTT slots ────────────────────────────────────────────

TEST(KeyExchangeManagerTest, BleAndMqttSessionsAreIndependent) {
    KeyExchangeManager kex;
    uint8_t psk[CryptoEngine::kKeyLen];
    makePsk(psk);
    ASSERT_EQ(kex.Init(psk), ESP_OK);

    uint8_t clientPubBle[64], clientPubMqtt[64];
    ASSERT_TRUE(generateClientKeypair(clientPubBle));
    ASSERT_TRUE(generateClientKeypair(clientPubMqtt));

    uint8_t serverPub[64], authTag[32];
    // BLE session on conn 1
    ASSERT_TRUE(kex.PerformKeyExchange(CommandSource::BLE, 1, clientPubBle,
                                         serverPub, authTag));
    ASSERT_TRUE(kex.InstallPendingSession(CommandSource::BLE, 1));
    // MQTT session on conn 1 (same connId, different source — separate slot)
    ASSERT_TRUE(kex.PerformKeyExchange(CommandSource::MQTT, 1, clientPubMqtt,
                                         serverPub, authTag));
    ASSERT_TRUE(kex.InstallPendingSession(CommandSource::MQTT, 1));

    EXPECT_TRUE(kex.HasSession(CommandSource::BLE, 1));
    EXPECT_TRUE(kex.HasSession(CommandSource::MQTT, 1));

    // Removing BLE should leave MQTT untouched
    kex.RemoveSession(CommandSource::BLE, 1);
    EXPECT_FALSE(kex.HasSession(CommandSource::BLE, 1));
    EXPECT_TRUE(kex.HasSession(CommandSource::MQTT, 1));
}
