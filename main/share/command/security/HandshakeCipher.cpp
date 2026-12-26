#include "HandshakeCipher.hpp"
#include "CommandKeys.hpp"
#include "EspRng.hpp"
#include "esp_log.h"
#include <algorithm>
#include <cstring>

static const char* TAG = "HandshakeCipher";

namespace Arcana {
namespace Command {

void HandshakeCipher::SetKey(const uint8_t key[CryptoEngine::kKeyLen]) {
    memcpy(mKey, key, sizeof(mKey));
    mSeenCount = 0;
}

bool HandshakeCipher::InitEngine(CryptoEngine& engine, const uint8_t salt[kSaltLen],
                                 bool toDevice) const {
    uint8_t key[CryptoEngine::kKeyLen];
    return DeriveKey(mKey, sizeof(mKey), salt, kSaltLen,
                     toDevice ? kInfoHandshakeC2D : kInfoHandshakeD2C, key) &&
           engine.Init(key) == ESP_OK;
}

bool HandshakeCipher::Encrypt(const uint8_t* plain, size_t plainLen,
                              uint8_t* out, size_t outBufSize, size_t& outLen) const {
    if (outBufSize < plainLen + kOverhead) {
        ESP_LOGW(TAG, "Output buffer too small");
        return false;
    }
    esp_fill_random(out, kSaltLen);

    CryptoEngine engine;
    size_t len = 0;
    if (!InitEngine(engine, out, false) ||
        !engine.Encrypt(plain, plainLen, out + kSaltLen, outBufSize - kSaltLen, len)) {
        return false;
    }
    outLen = kSaltLen + len;
    return true;
}

bool HandshakeCipher::Decrypt(const uint8_t* in, size_t inLen,
                              uint8_t* plain, size_t plainBufSize, size_t& plainLen) {
    if (inLen < kOverhead) {
        ESP_LOGW(TAG, "Message too short: %zu", inLen);
        return false;
    }
    const size_t known = std::min(mSeenCount, kReplayWindow);
    for (size_t i = 0; i < known; ++i) {
        if (memcmp(mSeen[i], in, kSaltLen) == 0) {
            ESP_LOGW(TAG, "Replay detected: salt already used");
            return false;
        }
    }

    CryptoEngine engine;
    if (!InitEngine(engine, in, true) ||
        !engine.Decrypt(in + kSaltLen, inLen - kSaltLen, plain, plainBufSize, plainLen)) {
        return false;
    }
    memcpy(mSeen[mSeenCount % kReplayWindow], in, kSaltLen);
    ++mSeenCount;
    return true;
}

} // namespace Command
} // namespace Arcana
