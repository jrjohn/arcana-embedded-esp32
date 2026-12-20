
#include "impl/OtaServiceImpl.hpp"
#include "FirmwareKey.hpp"
#include "FirmwareSignature.hpp"
#include "FirmwareVersion.hpp"
#include "OtaUrl.hpp"
#include "sdkconfig.h"
#include "esp_log.h"
#include "esp_ota_ops.h"
#include "esp_http_client.h"
#include "esp_crt_bundle.h"
#include "esp_system.h"
#include "esp_rom_crc.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include <cstring>
#include <cstdio>

static const char* TAG = "OtaService";

namespace Arcana {

namespace {
constexpr uint32_t kRunningVersion = Ota::ParseVersion(kFirmwareVersionString);
static_assert(kRunningVersion != 0, "kFirmwareVersionString must be MAJOR.MINOR.PATCH");

#ifdef CONFIG_ARCANA_OTA_ALLOW_DOWNGRADE
constexpr bool kAllowDowngrade = true;   // development builds only (Kconfig, default n)
#else
constexpr bool kAllowDowngrade = false;
#endif

// One OTA at a time (guarded by mActive) — keep the verifier off the task stack.
Ota::ImageVerifier sVerifier;
} // namespace

OtaServiceImpl& OtaServiceImpl::getInstance() {
    static OtaServiceImpl sInstance(Crypto::kFirmwarePub);
    return sInstance;
}

bool OtaServiceImpl::confirmRunningImage() {
    const esp_partition_t* running = esp_ota_get_running_partition();
    esp_ota_img_states_t state;
    if (running &&
        esp_ota_get_state_partition(running, &state) == ESP_OK &&
        state == ESP_OTA_IMG_PENDING_VERIFY &&
        esp_ota_mark_app_valid_cancel_rollback() == ESP_OK) {
        ESP_LOGI(TAG, "OTA image verified — rollback cancelled");
        return true;
    }
    return false;
}

bool OtaServiceImpl::fail(uint8_t err) {
    mLastError = err;
    mActive = false;
    return false;
}

bool OtaServiceImpl::startUpdate(const char* host, uint16_t port,
                                  const char* path, uint32_t expectedSize,
                                  uint32_t expectedCrc32) {
    if (mActive) return false;

    mActive = true;
    mProgress = 0;
    mLastError = kErrNone;

    // https only — the host is a bare name, never a caller-supplied scheme.
    char url[256];
    if (!Ota::BuildHttpsUrl(host, port, path, url, sizeof(url))) {
        ESP_LOGE(TAG, "OTA URL rejected");
        return fail(kErrUrl);
    }
    ESP_LOGI(TAG, "OTA starting: %s (size=%lu, crc32=0x%08lx)",
             url, (unsigned long)expectedSize, (unsigned long)expectedCrc32);

    esp_http_client_config_t http_cfg = {};
    http_cfg.url = url;
    http_cfg.timeout_ms = 30000;
    http_cfg.transport_type = HTTP_TRANSPORT_OVER_SSL;
    http_cfg.crt_bundle_attach = esp_crt_bundle_attach;   // server cert must chain to the CA bundle

    esp_http_client_handle_t client = esp_http_client_init(&http_cfg);
    if (!client) {
        ESP_LOGE(TAG, "HTTP client init failed");
        return fail(kErrHttp);
    }

    esp_err_t err = esp_http_client_open(client, 0);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "HTTP open failed: %s", esp_err_to_name(err));
        esp_http_client_cleanup(client);
        return fail(kErrHttp);
    }

    int content_length = esp_http_client_fetch_headers(client);
    int status = esp_http_client_get_status_code(client);
    if (status != 200 || content_length <= 0) {
        ESP_LOGE(TAG, "Bad response: status=%d length=%d", status, content_length);
        esp_http_client_cleanup(client);
        return fail(kErrHttp);
    }

    // Size contract check before burning any flash
    if ((expectedSize != 0 && (uint32_t)content_length != expectedSize) ||
        !sVerifier.begin((uint32_t)content_length)) {
        ESP_LOGE(TAG, "Size rejected: server=%d expected=%lu",
                 content_length, (unsigned long)expectedSize);
        esp_http_client_cleanup(client);
        return fail(kErrSize);
    }

    const esp_partition_t* update_partition = esp_ota_get_next_update_partition(nullptr);
    if (!update_partition) {
        ESP_LOGE(TAG, "No OTA partition found");
        esp_http_client_cleanup(client);
        return fail(kErrFlash);
    }

    esp_ota_handle_t ota_handle;
    err = esp_ota_begin(update_partition, OTA_WITH_SEQUENTIAL_WRITES, &ota_handle);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "OTA begin failed: %s", esp_err_to_name(err));
        esp_http_client_cleanup(client);
        return fail(kErrFlash);
    }

    // Download: image bytes go to flash, the signature trailer stays in RAM.
    uint8_t buf[1024];
    uint32_t received = 0;
    uint32_t crc = 0;

    while (received < (uint32_t)content_length) {
        int readLen = esp_http_client_read(client, (char*)buf, sizeof(buf));
        if (readLen <= 0) {
            ESP_LOGE(TAG, "HTTP read failed at %lu bytes", (unsigned long)received);
            esp_ota_abort(ota_handle);
            esp_http_client_cleanup(client);
            return fail(kErrHttp);
        }
        size_t imagePart = sVerifier.feed(buf, (size_t)readLen);
        if (imagePart > 0) {
            err = esp_ota_write(ota_handle, buf, imagePart);
            if (err != ESP_OK) {
                ESP_LOGE(TAG, "OTA write failed: %s", esp_err_to_name(err));
                esp_ota_abort(ota_handle);
                esp_http_client_cleanup(client);
                return fail(kErrFlash);
            }
        }
        crc = esp_rom_crc32_le(crc, buf, readLen);
        received += readLen;
        mProgress = (uint8_t)((received * 99ULL) / (uint32_t)content_length);
    }

    esp_http_client_cleanup(client);

    // Transport CRC (optional). It is not a security check: the signature below is.
    if (expectedCrc32 != 0 && crc != expectedCrc32) {
        ESP_LOGE(TAG, "CRC mismatch: got=0x%08lx expected=0x%08lx",
                 (unsigned long)crc, (unsigned long)expectedCrc32);
        esp_ota_abort(ota_handle);
        return fail(kErrCrc);
    }

    // Signature + board + version — must pass before the boot partition changes.
    Ota::VerifyResult vr = sVerifier.finish(mTrustedPub, CONFIG_IDF_TARGET,
                                            kRunningVersion, kAllowDowngrade);
    if (vr != Ota::VerifyResult::Ok) {
        ESP_LOGE(TAG, "Image rejected: verify=%u version=%lu running=%lu",
                 (unsigned)vr, (unsigned long)sVerifier.version(),
                 (unsigned long)kRunningVersion);
        esp_ota_abort(ota_handle);
        return fail(vr == Ota::VerifyResult::Downgrade ? kErrDowngrade : kErrSignature);
    }

    err = esp_ota_end(ota_handle);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "OTA end failed: %s", esp_err_to_name(err));
        return fail(kErrFlash);
    }

    err = esp_ota_set_boot_partition(update_partition);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "Set boot partition failed: %s", esp_err_to_name(err));
        return fail(kErrActivate);
    }

    mProgress = 100;
    ESP_LOGI(TAG, "OTA verified (version %lu, %lu bytes), restarting...",
             (unsigned long)sVerifier.version(), (unsigned long)sVerifier.imageLen());

    vTaskDelay(pdMS_TO_TICKS(100));
    esp_restart();

    return true;  // never reached
}

} // namespace Arcana
