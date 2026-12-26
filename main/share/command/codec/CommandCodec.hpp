#pragma once

#include "CommandTypes.hpp"
#include "CryptoEngine.hpp"
#include "HandshakeCipher.hpp"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include <cstdint>
#include <cstddef>
#include "esp_err.h"

namespace Arcana {
namespace Command {

class KeyExchangeManager;

class CommandCodec {
public:
    esp_err_t Init();

    void SetKeyExchangeManager(KeyExchangeManager* mgr) { mKeyExchangeMgr = mgr; }

    // Replace the command key at runtime with the per-device key provisioned
    // during registration: for the key exchange itself and in the KeyExchangeManager.
    // Ends all sessions. No-op when encryption is disabled.
    void SetKey(const uint8_t key[CryptoEngine::kKeyLen]);

    // With encryption on, a key exchange frame opens with the command key and every other
    // command needs the session of (source, connId).
    bool DecodeRequest(CommandSource source, uint16_t connId,
                       const uint8_t* data, size_t len,
                       CommandRequest& out);

    bool EncodeResponse(const CommandResponse& rsp,
                        uint8_t* buf, size_t bufSize, size_t& outLen);

    // If data is a sound frame of another protocol version, builds the plaintext answer that
    // tells the client which version this device speaks. Returns false for anything else.
    bool EncodeVersionNotice(const uint8_t* data, size_t len,
                             uint8_t* buf, size_t bufSize, size_t& outLen) const;

    static constexpr size_t kVersionNoticeLen = 10;

private:
    uint8_t WireVersion() const;
    bool DecryptRequest(CommandSource source, uint16_t connId, bool handshake,
                        const uint8_t* in, size_t inLen,
                        uint8_t* plain, size_t plainBufSize, size_t& plainLen);
    bool EncryptResponse(const CommandResponse& rsp, const uint8_t* plain, size_t plainLen,
                         uint8_t* out, size_t outBufSize, size_t& outLen);

    bool mEncryptionEnabled = false;
    HandshakeCipher mHandshake;                 // command key, key exchange only
    KeyExchangeManager* mKeyExchangeMgr = nullptr;
    // Serializes mHandshake: DecodeRequest (decrypt) and
    // EncodeResponse (encrypt) run on different tasks (BLE/MQTT event task vs
    // the cmdrsp response task on ESP32-S3), and SetKey on a third. The session path is already guarded by
    // KeyExchangeManager's own mutex. Created only when encryption is enabled.
    SemaphoreHandle_t mCryptoMutex = nullptr;
};

} // namespace Command
} // namespace Arcana
