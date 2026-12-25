// Recording fake behind bluedroid_fake.h.
#include "bluedroid_fake.h"
#include <algorithm>
#include <cstring>

TestBleRecorder g_test_ble;

int TestBleRecorder::count(const std::string& name) const {
    return static_cast<int>(std::count(calls.begin(), calls.end(), name));
}

static esp_err_t rec(const char* name) {
    g_test_ble.calls.push_back(name);
    return g_test_ble.failCall == name ? ESP_FAIL : ESP_OK;
}
#define REC() rec(__func__)

extern "C" {
esp_err_t esp_bt_controller_mem_release(esp_bt_mode_t) { return REC(); }
esp_err_t esp_bt_controller_init(esp_bt_controller_config_t*) { return REC(); }
esp_err_t esp_bt_controller_enable(esp_bt_mode_t) { return REC(); }
esp_err_t esp_bt_controller_disable(void) { return REC(); }
esp_err_t esp_bt_controller_deinit(void) { return REC(); }
esp_err_t esp_bluedroid_init(void) { return REC(); }
esp_err_t esp_bluedroid_enable(void) { return REC(); }
esp_err_t esp_bluedroid_disable(void) { return REC(); }
esp_err_t esp_bluedroid_deinit(void) { return REC(); }

esp_err_t esp_ble_gap_register_callback(esp_gap_ble_cb_t cb) { g_test_ble.gap = cb; return REC(); }
esp_err_t esp_ble_gap_config_adv_data(esp_ble_adv_data_t* d) {
    if (!d->set_scan_rsp) g_test_ble.advServiceUuid.assign(d->p_service_uuid, d->p_service_uuid + d->service_uuid_len);
    return REC();
}
esp_err_t esp_ble_gap_set_scan_params(esp_ble_scan_params_t*) { return REC(); }
esp_err_t esp_ble_gap_start_advertising(esp_ble_adv_params_t*) { return REC(); }
esp_err_t esp_ble_gap_stop_advertising(void) { return REC(); }
esp_err_t esp_ble_gap_start_scanning(uint32_t s) { g_test_ble.scanSeconds = s; return REC(); }
esp_err_t esp_ble_gap_stop_scanning(void) { return REC(); }
esp_err_t esp_ble_gap_update_conn_params(esp_ble_conn_update_params_t* p) { g_test_ble.connParams = *p; return REC(); }
uint8_t* esp_ble_resolve_adv_data(uint8_t* adv, uint8_t type, uint8_t* len) {
    // AD structures: length, type, data...
    for (int i = 0; i < 62 && adv[i] != 0; i += adv[i] + 1) {
        if (adv[i + 1] == type) { *len = adv[i] - 1; return &adv[i + 2]; }
    }
    *len = 0;
    return nullptr;
}

esp_err_t esp_ble_gatt_set_local_mtu(uint16_t mtu) { g_test_ble.localMtu = mtu; return REC(); }
esp_err_t esp_ble_gatts_register_callback(esp_gatts_cb_t cb) { g_test_ble.gatts = cb; return REC(); }
esp_err_t esp_ble_gatts_app_register(uint16_t) { return REC(); }
esp_err_t esp_ble_gatts_create_attr_tab(const esp_gatts_attr_db_t* t, esp_gatt_if_t, uint16_t n, uint8_t) {
    g_test_ble.table = t; g_test_ble.tableLen = n; return REC();
}
esp_err_t esp_ble_gatts_start_service(uint16_t h) { g_test_ble.startedService = h; return REC(); }
esp_err_t esp_ble_gatts_send_indicate(esp_gatt_if_t, uint16_t conn, uint16_t handle, uint16_t len, uint8_t* v, bool confirm) {
    g_test_ble.sends.push_back({conn, handle, std::vector<uint8_t>(v, v + len), confirm});
    return REC();
}
esp_err_t esp_ble_gatts_send_response(esp_gatt_if_t, uint16_t conn, uint32_t trans, esp_gatt_status_t st, esp_gatt_rsp_t*) {
    g_test_ble.responses.push_back({conn, trans, st});
    return REC();
}
esp_err_t esp_ble_gatts_set_attr_value(uint16_t handle, uint16_t len, const uint8_t* v) {
    g_test_ble.attrValues.emplace_back(handle, std::vector<uint8_t>(v, v + len));
    return REC();
}

esp_err_t esp_ble_gattc_register_callback(esp_gattc_cb_t cb) { g_test_ble.gattc = cb; return REC(); }
esp_err_t esp_ble_gattc_app_register(uint16_t) { return REC(); }
esp_err_t esp_ble_gattc_open(esp_gatt_if_t, esp_bd_addr_t, esp_ble_addr_type_t, bool) { return REC(); }
esp_err_t esp_ble_gattc_close(esp_gatt_if_t, uint16_t) { return REC(); }
esp_err_t esp_ble_gattc_send_mtu_req(esp_gatt_if_t, uint16_t) { return REC(); }
esp_err_t esp_ble_gattc_search_service(esp_gatt_if_t, uint16_t, esp_bt_uuid_t*) { return REC(); }
esp_gatt_status_t esp_ble_gattc_get_attr_count(esp_gatt_if_t, uint16_t, esp_gatt_db_attr_type_t type, uint16_t, uint16_t,
                                               uint16_t charHandle, uint16_t* count) {
    if (type == ESP_GATT_DB_CHARACTERISTIC) {
        *count = static_cast<uint16_t>(g_test_ble.remote.size());
        return ESP_GATT_OK;
    }
    *count = 0;
    for (const auto& r : g_test_ble.remote) if (r.handle == charHandle && r.cccd) *count = 1;
    return ESP_GATT_OK;
}
esp_gatt_status_t esp_ble_gattc_get_all_char(esp_gatt_if_t, uint16_t, uint16_t, uint16_t, esp_gattc_char_elem_t* out,
                                             uint16_t* count, uint16_t) {
    if (g_test_ble.charStatus != ESP_GATT_OK) return g_test_ble.charStatus;
    for (uint16_t i = 0; i < *count; i++) {
        const auto& r = g_test_ble.remote[i];
        out[i].char_handle = r.handle;
        out[i].uuid.len = r.uuid ? ESP_UUID_LEN_16 : 16;   // uuid 0 stands for a 128-bit one
        out[i].uuid.uuid.uuid16 = r.uuid;
    }
    return ESP_GATT_OK;
}
esp_gatt_status_t esp_ble_gattc_get_descr_by_char_handle(esp_gatt_if_t, uint16_t, uint16_t charHandle, esp_bt_uuid_t,
                                                         esp_gattc_descr_elem_t* out, uint16_t* count) {
    if (g_test_ble.descrStatus != ESP_GATT_OK) {
        out[0].handle = 0xDEAD;            // the real call leaves result + count unspecified on error
        return g_test_ble.descrStatus;
    }
    for (const auto& r : g_test_ble.remote) if (r.handle == charHandle) out[0].handle = r.cccd;
    *count = 1;
    return ESP_GATT_OK;
}
esp_err_t esp_ble_gattc_register_for_notify(esp_gatt_if_t, esp_bd_addr_t, uint16_t handle) {
    g_test_ble.notifyRegistrations.push_back(handle);
    return REC();
}
esp_err_t esp_ble_gattc_write_char_descr(esp_gatt_if_t, uint16_t, uint16_t handle, uint16_t, uint8_t* v,
                                         esp_gatt_write_type_t, esp_gatt_auth_req_t) {
    g_test_ble.cccdWrites.emplace_back(handle, static_cast<uint16_t>(v[0] | (v[1] << 8)));
    return REC();
}
}
