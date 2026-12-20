// Stub esp_ota_ops implementation: one fake device with two app slots.
#include "esp_ota_ops.h"

namespace { OtaFake g; }

OtaFake& ota_fake() { return g; }
void ota_fake_reset() {
    g = OtaFake{};
    g.running = &g.slot0;   // the defaults point into the temporary
    g.boot = &g.slot0;
}

extern "C" {

const esp_partition_t* esp_ota_get_next_update_partition(const esp_partition_t*) {
    if (g.noUpdatePartition) return nullptr;
    return g.running == &g.slot0 ? &g.slot1 : &g.slot0;
}
const esp_partition_t* esp_ota_get_running_partition(void) { return g.running; }
const esp_partition_t* esp_ota_get_boot_partition(void) { return g.boot; }

esp_err_t esp_ota_begin(const esp_partition_t*, size_t, esp_ota_handle_t* out) {
    if (g.beginResult != ESP_OK) return g.beginResult;
    g.begun = true;
    g.written.clear();
    *out = 1;
    return ESP_OK;
}
esp_err_t esp_ota_write(esp_ota_handle_t, const void* data, size_t size) {
    if (g.writeFailAfter >= 0 && (long)(g.written.size() + size) > g.writeFailAfter)
        return ESP_FAIL;
    const auto* p = static_cast<const uint8_t*>(data);
    g.written.insert(g.written.end(), p, p + size);
    return ESP_OK;
}
esp_err_t esp_ota_end(esp_ota_handle_t) {
    g.ended = true;
    return g.endResult;
}
esp_err_t esp_ota_abort(esp_ota_handle_t) {
    g.aborted = true;
    return ESP_OK;
}
esp_err_t esp_ota_set_boot_partition(const esp_partition_t* p) {
    g.setBootCalls++;
    if (g.setBootResult != ESP_OK) return g.setBootResult;
    g.boot = p;
    return ESP_OK;
}
esp_err_t esp_ota_get_state_partition(const esp_partition_t* p, esp_ota_img_states_t* s) {
    if (!p || !s) return ESP_ERR_INVALID_ARG;
    *s = (p == g.running) ? g.runningState : ESP_OTA_IMG_UNDEFINED;
    return ESP_OK;
}
esp_err_t esp_ota_mark_app_valid_cancel_rollback(void) {
    g.markedValid = true;
    g.runningState = ESP_OTA_IMG_VALID;
    return ESP_OK;
}

} // extern "C"
