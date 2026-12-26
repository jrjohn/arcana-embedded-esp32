#pragma once

// Labels for the command channel key derivation, frame version 2. Client to device (C2D) and
// device to client (D2C) have separate keys, so equal counters never mean an equal key and nonce.
// tools/arcana_cmd_proto.py holds the same list; Tests/vectors/command_v2.txt pins both.

#include "CryptoEngine.hpp"
#include "CryptoMac.hpp"
#include <cstring>

namespace Arcana {
namespace Command {

inline constexpr const char* kInfoHandshakeC2D = "ARCANA-HANDSHAKE-V2-C2D";
inline constexpr const char* kInfoHandshakeD2C = "ARCANA-HANDSHAKE-V2-D2C";
inline constexpr const char* kInfoSessionC2D   = "ARCANA-SESSION-V2-C2D";
inline constexpr const char* kInfoSessionD2C   = "ARCANA-SESSION-V2-D2C";

inline bool DeriveKey(const uint8_t* ikm, size_t ikmLen, const uint8_t* salt, size_t saltLen,
                      const char* info, uint8_t out[CryptoEngine::kKeyLen]) {
    return Crypto::HkdfSha256(ikm, ikmLen, salt, saltLen,
                              reinterpret_cast<const uint8_t*>(info), strlen(info),
                              out, CryptoEngine::kKeyLen);
}

} // namespace Command
} // namespace Arcana
