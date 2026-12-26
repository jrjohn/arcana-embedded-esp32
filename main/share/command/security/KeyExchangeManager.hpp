#pragma once

#include "CommandTypes.hpp"
#include "CryptoEngine.hpp"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include <cstdint>
#include <cstddef>
#include "esp_err.h"

namespace Arcana {
namespace Command {

class KeyExchangeManager {
public:
    static constexpr size_t kPubKeyLen = 64;     // P-256 x||y raw coordinates
    static constexpr size_t kAuthTagLen = 32;    // HMAC-SHA256
    static constexpr int kMaxSessions = 4;       // 3 BLE + 1 MQTT

    KeyExchangeManager();
    ~KeyExchangeManager();

    KeyExchangeManager(const KeyExchangeManager&) = delete;
    KeyExchangeManager& operator=(const KeyExchangeManager&) = delete;

    esp_err_t Init(const uint8_t psk[CryptoEngine::kKeyLen]);

    // Replace the PSK at runtime (switch the compile-time bootstrap key for the
    // per-device key provisioned during registration). Clears all active and
    // pending sessions — they were authenticated against the old PSK.
    void SetPsk(const uint8_t psk[CryptoEngine::kKeyLen]);

    // ECDH: generate server keypair, derive session key, compute auth tag.
    // Result staged as "pending" (not installed until InstallPendingSession).
    // Refused while a BLE connection has a session (it ends with the connection). MQTT has no
    // disconnect per client, so there a new key exchange may replace the session: see
    // InstallPendingSession.
    bool PerformKeyExchange(CommandSource source, uint16_t connId,
                            const uint8_t clientPub[64],
                            uint8_t serverPub[64], uint8_t authTag[32]);

    // Install the pending session. If one is active for the same source, the new one waits as
    // a candidate and replaces it with the first message that decrypts under its key, so that
    // a repeated key exchange request cannot end a working session.
    bool InstallPendingSession(CommandSource source, uint16_t connId);

    bool HasSession(CommandSource source, uint16_t connId);

    // Thread-safe decrypt/encrypt: holds mutex during the crypto operation.
    // Return false if there is no session. There is no other key to fall back to.
    bool DecryptWithSession(CommandSource source, uint16_t connId,
                            const uint8_t* in, size_t inLen,
                            uint8_t* plain, size_t plainBufSize, size_t& plainLen);

    bool EncryptWithSession(CommandSource source, uint16_t connId,
                            const uint8_t* plain, size_t plainLen,
                            uint8_t* out, size_t outBufSize, size_t& outLen);

    // Remove session on disconnect
    void RemoveSession(CommandSource source, uint16_t connId);

private:
    struct Session {
        bool Active = false;
        bool Candidate = false;   // installed, waiting for the first message under its key
        CommandSource Source = CommandSource::Internal;
        uint16_t ConnId = 0;
        CryptoEngine Rx;          // client -> device
        CryptoEngine Tx;          // device -> client
    };

    struct PendingSession {
        bool Valid = false;
        CommandSource Source = CommandSource::Internal;
        uint16_t ConnId = 0;
        TickType_t StagedAt = 0;
        uint8_t RxKey[CryptoEngine::kKeyLen] = {};
        uint8_t TxKey[CryptoEngine::kKeyLen] = {};
    };

    // A response that never went out must not block the next key exchange for ever.
    static constexpr TickType_t kPendingLifetime = pdMS_TO_TICKS(10000);

    Session mSessions[kMaxSessions + 1];   // + 1: room for a candidate when all are in use
    PendingSession mPending;
    uint8_t mPsk[CryptoEngine::kKeyLen] = {};
    SemaphoreHandle_t mMutex = nullptr;

    // Callers hold mMutex.
    Session* Find(CommandSource source, uint16_t connId, bool candidate);
    Session* FreeSlot(bool candidate);
    void Promote(Session& candidate);

    // ECDH with a fresh device key pair. shared = x coordinate of the common point.
    static bool ComputeShared(const uint8_t clientPub[64], uint8_t serverPub[64], uint8_t shared[32]);
};

} // namespace Command
} // namespace Arcana
