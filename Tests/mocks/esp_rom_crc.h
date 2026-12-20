#pragma once
// Stub esp_rom_crc.h: IEEE CRC-32 (same result as the ROM's crc32_le and zlib crc32).
#include <stddef.h>
#include <stdint.h>
#include <zlib.h>
static inline uint32_t esp_rom_crc32_le(uint32_t crc, const uint8_t* buf, uint32_t len) {
    return (uint32_t)crc32(crc, buf, len);
}
