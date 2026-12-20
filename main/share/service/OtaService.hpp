#pragma once

#include <cstdint>

namespace Arcana {

/**
 * OTA firmware update service interface.
 *
 * ESP32 implementation uses native esp_ota_ops + esp_http_client (https,
 * CA-bundle verified) to download and flash firmware directly (no SD card
 * staging). The image must carry a valid firmware-key signature trailer
 * (command/security/FirmwareSignature.hpp) and a newer version, otherwise the
 * boot partition is not switched.
 */
class OtaService {
public:
    /// Last failure reason, reported in the GetProgress response.
    enum Error : uint8_t {
        kErrNone = 0,
        kErrUrl = 1,          // host/path not acceptable (https only)
        kErrHttp = 2,         // connect / TLS / read failure
        kErrSize = 3,         // size contract or too small to hold a signature
        kErrFlash = 4,        // OTA partition begin/write/end failure
        kErrCrc = 5,          // transport CRC mismatch
        kErrSignature = 6,    // missing/invalid signature, wrong board, hash mismatch
        kErrDowngrade = 7,    // version not newer than the running firmware
        kErrActivate = 8,     // set boot partition failed
    };

    virtual ~OtaService() = default;

    /**
     * Start OTA update (blocks until complete or failed).
     * @param host  Server hostname/IP (bare; always fetched over https)
     * @param port  Server port
     * @param path  HTTP path of the signed image (e.g. "/firmware.signed.bin")
     * @param expectedSize  Expected firmware size in bytes
     * @param expectedCrc32 Expected CRC-32 (IEEE) of the download; 0 skips only
     *                      the CRC, never the signature/version checks
     * @return true if succeeded and system will reset
     */
    virtual bool startUpdate(const char* host, uint16_t port,
                             const char* path, uint32_t expectedSize,
                             uint32_t expectedCrc32) = 0;

    virtual uint8_t getProgress() const = 0;
    virtual bool isActive() const = 0;
    virtual uint8_t getLastError() const { return kErrNone; }

    /**
     * Boot-time rollback gate. Call once the application has started cleanly: if the
     * running image is on probation (first boot after an update) it is marked valid
     * and rollback is cancelled. If the app crashes before this, the image stays
     * PENDING_VERIFY and the bootloader reverts to the previous slot on next reset.
     * @return true if a pending image was confirmed by this call
     */
    virtual bool confirmRunningImage() { return false; }
};

} // namespace Arcana
