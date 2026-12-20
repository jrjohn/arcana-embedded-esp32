#pragma once
// Stub esp_ota_ops.h for host unit tests (OtaServiceImpl).
// Records every call so a test can assert the order: begin → write* → end →
// set_boot_partition, or begin → write* → abort with the boot slot unchanged.
#include "esp_err.h"
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct esp_partition_t {
    const char* label;
} esp_partition_t;

typedef uint32_t esp_ota_handle_t;

typedef enum {
    ESP_OTA_IMG_NEW = 0,
    ESP_OTA_IMG_PENDING_VERIFY = 1,
    ESP_OTA_IMG_VALID = 2,
    ESP_OTA_IMG_INVALID = 3,
    ESP_OTA_IMG_ABORTED = 4,
    ESP_OTA_IMG_UNDEFINED = -1,
} esp_ota_img_states_t;

#define OTA_WITH_SEQUENTIAL_WRITES 0xfffffffe

const esp_partition_t* esp_ota_get_next_update_partition(const esp_partition_t* start_from);
const esp_partition_t* esp_ota_get_running_partition(void);
const esp_partition_t* esp_ota_get_boot_partition(void);
esp_err_t esp_ota_begin(const esp_partition_t* partition, size_t image_size, esp_ota_handle_t* out_handle);
esp_err_t esp_ota_write(esp_ota_handle_t handle, const void* data, size_t size);
esp_err_t esp_ota_end(esp_ota_handle_t handle);
esp_err_t esp_ota_abort(esp_ota_handle_t handle);
esp_err_t esp_ota_set_boot_partition(const esp_partition_t* partition);
esp_err_t esp_ota_get_state_partition(const esp_partition_t* partition, esp_ota_img_states_t* state);
esp_err_t esp_ota_mark_app_valid_cancel_rollback(void);

#ifdef __cplusplus
}

// ── Test control / observation (C++ only) ──
#include <vector>
struct OtaFake {
    esp_partition_t slot0{"ota_0"};
    esp_partition_t slot1{"ota_1"};
    const esp_partition_t* running = &slot0;
    const esp_partition_t* boot = &slot0;       // what the bootloader would start next
    esp_ota_img_states_t runningState = ESP_OTA_IMG_VALID;
    bool noUpdatePartition = false;
    esp_err_t beginResult = ESP_OK;
    esp_err_t endResult = ESP_OK;               // IDF image validation
    esp_err_t setBootResult = ESP_OK;
    long writeFailAfter = -1;                   // fail once more than N bytes written
    std::vector<uint8_t> written;               // bytes in the inactive slot
    bool begun = false, ended = false, aborted = false, markedValid = false;
    int setBootCalls = 0;
};
OtaFake& ota_fake();
void ota_fake_reset();
#endif
