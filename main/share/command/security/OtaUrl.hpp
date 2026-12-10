#pragma once

// OTA download URL policy. Kept free of mbedtls so the command parser can use it.

#include <cstddef>
#include <cstdint>
#include <cstdio>

namespace Arcana {
namespace Ota {

/**
 * OTA URL policy: always https, host must be a bare hostname/IP (no scheme, port,
 * path or credentials), path must be absolute. @return false → refuse the update.
 */
inline bool BuildHttpsUrl(const char* host, uint16_t port, const char* path,
                          char* out, size_t outLen) {
    if (!host || !path || !out || port == 0 || host[0] == '\0' || path[0] != '/') return false;
    for (const char* p = host; *p; ++p) {
        char c = *p;
        bool ok = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
                  (c >= '0' && c <= '9') || c == '.' || c == '-';
        if (!ok) return false;   // rejects "http://", "user@", ":port", "/path"
    }
    for (const char* p = path; *p; ++p) {
        if (static_cast<unsigned char>(*p) <= 0x20 || *p == '#') return false;
    }
    int n = snprintf(out, outLen, "https://%s:%u%s", host, static_cast<unsigned>(port), path);
    return n > 0 && static_cast<size_t>(n) < outLen;
}

} // namespace Ota
} // namespace Arcana
