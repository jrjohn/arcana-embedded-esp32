#pragma once

#include "CryptoEngine.hpp"
#include <cstdint>
#include <cstddef>

namespace Arcana {
namespace Command {

// Protects the key exchange with the persistent command key (Kconfig PSK or the key from
// registration), and nothing else. That key survives a reboot while a RAM counter does not,
// so it never encrypts directly: every message brings a random salt, and
//   message key = HKDF-SHA256(command key, salt, "ARCANA-HANDSHAKE-V2-" + direction)
// encrypts that one message with counter 0.
//
// Wire: [salt:16][counter:4 = 0][ciphertext:N][tag:8]
//
// Not thread-safe: CommandCodec calls it under its own lock.
class HandshakeCipher {
public:
    static constexpr size_t kSaltLen  = 16;
    static constexpr size_t kOverhead = kSaltLen + CryptoEngine::kOverhead; // 28
    static constexpr size_t kReplayWindow = 8;

    void SetKey(const uint8_t key[CryptoEngine::kKeyLen]);

    // Device -> client.
    bool Encrypt(const uint8_t* plain, size_t plainLen,
                 uint8_t* out, size_t outBufSize, size_t& outLen) const;

    // Client -> device. A salt that was accepted recently is refused. An older request, or one
    // from before a reboot, can start a key exchange but not finish it: the session key also
    // needs the client's private key.
    bool Decrypt(const uint8_t* in, size_t inLen,
                 uint8_t* plain, size_t plainBufSize, size_t& plainLen);

private:
    uint8_t mKey[CryptoEngine::kKeyLen] = {};
    uint8_t mSeen[kReplayWindow][kSaltLen] = {};
    size_t  mSeenCount = 0;   // total accepted; the next slot is mSeenCount % kReplayWindow

    bool InitEngine(CryptoEngine& engine, const uint8_t salt[kSaltLen], bool toDevice) const;
};

} // namespace Command
} // namespace Arcana
