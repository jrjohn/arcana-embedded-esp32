#pragma once
// Fake Bluedroid for host tests: the subset of the ESP-IDF v6.1.1 GAP / GATTS / GATTC
// API that main/share/transport/ble/ calls, with the same names, signatures and enum
// values. The seam is the IDF C API itself, as for mqtt_client.h and esp_ota_ops.h: the
// production .cpp files compile unchanged, outgoing calls are recorded in g_test_ble,
// and tests feed events through the callbacks the firmware registered.
// It models no radio: timing, pairing, MTU truncation and coexistence are not covered.
#include <stdint.h>
#include <stddef.h>
#include <string>
#include <vector>
#include "esp_bt_defs.h"
#include "esp_bt_device.h"
#include "esp_err.h"

// ── esp_bt_defs / esp_gatt_defs ────────────────────────────────────────────────
#define ESP_UUID_LEN_16 2
typedef struct { uint16_t len; union { uint16_t uuid16; uint32_t uuid32; uint8_t uuid128[16]; } uuid; } esp_bt_uuid_t;
typedef enum { ESP_BT_STATUS_SUCCESS = 0, ESP_BT_STATUS_FAIL } esp_bt_status_t;
typedef enum { BLE_ADDR_TYPE_PUBLIC = 0, BLE_ADDR_TYPE_RANDOM = 1 } esp_ble_addr_type_t;
typedef uint8_t esp_gatt_if_t;
#define ESP_GATT_IF_NONE 0xff
typedef enum {
    ESP_GATT_OK = 0x0, ESP_GATT_INVALID_HANDLE = 0x01, ESP_GATT_REQ_NOT_SUPPORTED = 0x06,
    ESP_GATT_NOT_FOUND = 0x0a, ESP_GATT_INVALID_ATTR_LEN = 0x0d, ESP_GATT_ERROR = 0x85,
} esp_gatt_status_t;
typedef int esp_gatt_conn_reason_t;
typedef uint16_t esp_gatt_perm_t;
#define ESP_GATT_PERM_READ (1 << 0)
#define ESP_GATT_PERM_WRITE (1 << 4)
#define ESP_GATT_CHAR_PROP_BIT_READ (1 << 1)
#define ESP_GATT_CHAR_PROP_BIT_WRITE (1 << 3)
#define ESP_GATT_CHAR_PROP_BIT_NOTIFY (1 << 4)
#define ESP_GATT_RSP_BY_APP 0
#define ESP_GATT_AUTO_RSP 1
typedef struct { uint8_t auto_rsp; } esp_attr_control_t;
typedef struct {
    uint16_t uuid_length; uint8_t* uuid_p; uint16_t perm; uint16_t max_length; uint16_t length; uint8_t* value;
} esp_attr_desc_t;
typedef struct { esp_attr_control_t attr_control; esp_attr_desc_t att_desc; } esp_gatts_attr_db_t;
typedef struct esp_gatt_rsp_t esp_gatt_rsp_t;
typedef struct { esp_bt_uuid_t uuid; uint8_t inst_id; } esp_gatt_id_t;
typedef enum {
    ESP_GATT_DB_PRIMARY_SERVICE, ESP_GATT_DB_SECONDARY_SERVICE, ESP_GATT_DB_CHARACTERISTIC, ESP_GATT_DB_DESCRIPTOR,
} esp_gatt_db_attr_type_t;
typedef enum { ESP_GATT_WRITE_TYPE_NO_RSP = 1, ESP_GATT_WRITE_TYPE_RSP = 2 } esp_gatt_write_type_t;
typedef enum { ESP_GATT_AUTH_REQ_NONE = 0 } esp_gatt_auth_req_t;
typedef struct { uint16_t char_handle; uint8_t properties; esp_bt_uuid_t uuid; } esp_gattc_char_elem_t;
typedef struct { uint16_t handle; esp_bt_uuid_t uuid; } esp_gattc_descr_elem_t;

// ── esp_gatts_api ──────────────────────────────────────────────────────────────
typedef enum {
    ESP_GATTS_REG_EVT = 0, ESP_GATTS_READ_EVT = 1, ESP_GATTS_WRITE_EVT = 2, ESP_GATTS_EXEC_WRITE_EVT = 3,
    ESP_GATTS_MTU_EVT = 4, ESP_GATTS_CONF_EVT = 5, ESP_GATTS_START_EVT = 12, ESP_GATTS_CONNECT_EVT = 14,
    ESP_GATTS_DISCONNECT_EVT = 15, ESP_GATTS_CREAT_ATTR_TAB_EVT = 22,
} esp_gatts_cb_event_t;
typedef union {
    struct { esp_gatt_status_t status; uint16_t app_id; } reg;
    struct {
        uint16_t conn_id; uint32_t trans_id; esp_bd_addr_t bda; uint16_t handle; uint16_t offset;
        bool need_rsp; bool is_prep; uint16_t len; uint8_t* value;
    } write;
    struct { uint16_t conn_id; uint16_t mtu; } mtu;
    struct { esp_gatt_status_t status; uint16_t conn_id; } conf;
    struct { esp_gatt_status_t status; uint16_t service_handle; } start;
    struct { uint16_t conn_id; uint8_t link_role; esp_bd_addr_t remote_bda; } connect;
    struct { uint16_t conn_id; esp_bd_addr_t remote_bda; esp_gatt_conn_reason_t reason; } disconnect;
    struct { esp_gatt_status_t status; esp_bt_uuid_t svc_uuid; uint8_t svc_inst_id; uint16_t num_handle; uint16_t* handles; } add_attr_tab;
} esp_ble_gatts_cb_param_t;
typedef void (*esp_gatts_cb_t)(esp_gatts_cb_event_t, esp_gatt_if_t, esp_ble_gatts_cb_param_t*);

// ── esp_gattc_api ──────────────────────────────────────────────────────────────
typedef enum {
    ESP_GATTC_REG_EVT = 0, ESP_GATTC_OPEN_EVT = 2, ESP_GATTC_CLOSE_EVT = 5, ESP_GATTC_SEARCH_CMPL_EVT = 6,
    ESP_GATTC_SEARCH_RES_EVT = 7, ESP_GATTC_WRITE_DESCR_EVT = 9, ESP_GATTC_NOTIFY_EVT = 10,
    ESP_GATTC_CFG_MTU_EVT = 18, ESP_GATTC_CONGEST_EVT = 24, ESP_GATTC_REG_FOR_NOTIFY_EVT = 38,
} esp_gattc_cb_event_t;
typedef union {
    struct { esp_gatt_status_t status; uint16_t app_id; } reg;
    struct { esp_gatt_status_t status; uint16_t conn_id; esp_bd_addr_t remote_bda; uint16_t mtu; } open;
    struct { esp_gatt_status_t status; uint16_t conn_id; esp_bd_addr_t remote_bda; esp_gatt_conn_reason_t reason; } close;
    struct { esp_gatt_status_t status; uint16_t conn_id; uint16_t mtu; } cfg_mtu;
    struct { esp_gatt_status_t status; uint16_t conn_id; } search_cmpl;
    struct { uint16_t conn_id; uint16_t start_handle; uint16_t end_handle; esp_gatt_id_t srvc_id; bool is_primary; } search_res;
    struct { uint16_t conn_id; esp_bd_addr_t remote_bda; uint16_t handle; uint16_t value_len; uint8_t* value; bool is_notify; } notify;
    struct { esp_gatt_status_t status; uint16_t conn_id; uint16_t handle; uint16_t offset; } write;
    struct { esp_gatt_status_t status; uint16_t handle; } reg_for_notify;
} esp_ble_gattc_cb_param_t;
typedef void (*esp_gattc_cb_t)(esp_gattc_cb_event_t, esp_gatt_if_t, esp_ble_gattc_cb_param_t*);

// ── esp_gap_ble_api ────────────────────────────────────────────────────────────
typedef enum {
    ESP_GAP_BLE_ADV_DATA_SET_COMPLETE_EVT = 0, ESP_GAP_BLE_SCAN_RSP_DATA_SET_COMPLETE_EVT = 1,
    ESP_GAP_BLE_SCAN_PARAM_SET_COMPLETE_EVT = 2, ESP_GAP_BLE_SCAN_RESULT_EVT = 3,
    ESP_GAP_BLE_ADV_START_COMPLETE_EVT = 6, ESP_GAP_BLE_SCAN_START_COMPLETE_EVT = 7, ESP_GAP_BLE_KEY_EVT = 9,
    ESP_GAP_BLE_ADV_STOP_COMPLETE_EVT = 17, ESP_GAP_BLE_SCAN_STOP_COMPLETE_EVT = 18,
    ESP_GAP_BLE_UPDATE_CONN_PARAMS_EVT = 20,
} esp_gap_ble_cb_event_t;
typedef enum { ESP_GAP_SEARCH_INQ_RES_EVT = 0, ESP_GAP_SEARCH_INQ_CMPL_EVT = 1 } esp_gap_search_evt_t;
typedef union {
    struct { esp_bt_status_t status; } adv_start_cmpl;
    struct { esp_bt_status_t status; } scan_start_cmpl;
    struct { esp_gap_search_evt_t search_evt; esp_bd_addr_t bda; int rssi; uint8_t ble_adv[62]; } scan_rst;
    struct { esp_bt_status_t status; esp_bd_addr_t bda; uint16_t min_int, max_int, latency, conn_int, timeout; } update_conn_params;
} esp_ble_gap_cb_param_t;
typedef void (*esp_gap_ble_cb_t)(esp_gap_ble_cb_event_t, esp_ble_gap_cb_param_t*);
typedef enum { ADV_TYPE_IND = 0 } esp_ble_adv_type_t;
typedef enum { ADV_CHNL_ALL = 7 } esp_ble_adv_channel_t;
typedef enum { ADV_FILTER_ALLOW_SCAN_ANY_CON_ANY = 0 } esp_ble_adv_filter_t;
typedef enum { BLE_SCAN_TYPE_PASSIVE = 0, BLE_SCAN_TYPE_ACTIVE = 1 } esp_ble_scan_type_t;
typedef enum { BLE_SCAN_FILTER_ALLOW_ALL = 0 } esp_ble_scan_filter_t;
typedef enum { BLE_SCAN_DUPLICATE_DISABLE = 0, BLE_SCAN_DUPLICATE_ENABLE = 1 } esp_ble_scan_duplicate_t;
#define ESP_BLE_ADV_FLAG_GEN_DISC (1 << 1)
#define ESP_BLE_ADV_FLAG_BREDR_NOT_SPT (1 << 2)
typedef enum { ESP_BLE_AD_TYPE_NAME_CMPL = 0x09 } esp_ble_adv_data_type;
typedef struct {
    uint16_t adv_int_min, adv_int_max; esp_ble_adv_type_t adv_type; esp_ble_addr_type_t own_addr_type;
    esp_ble_adv_channel_t channel_map; esp_ble_adv_filter_t adv_filter_policy;
} esp_ble_adv_params_t;
typedef struct {
    esp_ble_scan_type_t scan_type; esp_ble_addr_type_t own_addr_type; esp_ble_scan_filter_t scan_filter_policy;
    uint16_t scan_interval, scan_window; esp_ble_scan_duplicate_t scan_duplicate;
} esp_ble_scan_params_t;
typedef struct {
    bool set_scan_rsp, include_name, include_txpower; int min_interval, max_interval, appearance;
    uint16_t service_uuid_len; uint8_t* p_service_uuid; uint8_t flag;
} esp_ble_adv_data_t;
typedef struct { esp_bd_addr_t bda; uint16_t min_int, max_int, latency, timeout; } esp_ble_conn_update_params_t;

// ── esp_bt / esp_bt_main ───────────────────────────────────────────────────────
typedef enum { ESP_BT_MODE_BLE = 1, ESP_BT_MODE_CLASSIC_BT = 2 } esp_bt_mode_t;
typedef struct { int unused; } esp_bt_controller_config_t;
#define BT_CONTROLLER_INIT_CONFIG_DEFAULT() {0}

extern "C" {
esp_err_t esp_bt_controller_mem_release(esp_bt_mode_t);
esp_err_t esp_bt_controller_init(esp_bt_controller_config_t*);
esp_err_t esp_bt_controller_enable(esp_bt_mode_t);
esp_err_t esp_bt_controller_disable(void);
esp_err_t esp_bt_controller_deinit(void);
esp_err_t esp_bluedroid_init(void);
esp_err_t esp_bluedroid_enable(void);
esp_err_t esp_bluedroid_disable(void);
esp_err_t esp_bluedroid_deinit(void);

esp_err_t esp_ble_gap_register_callback(esp_gap_ble_cb_t);
esp_err_t esp_ble_gap_config_adv_data(esp_ble_adv_data_t*);
esp_err_t esp_ble_gap_set_scan_params(esp_ble_scan_params_t*);
esp_err_t esp_ble_gap_start_advertising(esp_ble_adv_params_t*);
esp_err_t esp_ble_gap_stop_advertising(void);
esp_err_t esp_ble_gap_start_scanning(uint32_t);
esp_err_t esp_ble_gap_stop_scanning(void);
esp_err_t esp_ble_gap_update_conn_params(esp_ble_conn_update_params_t*);
uint8_t* esp_ble_resolve_adv_data(uint8_t* adv, uint8_t type, uint8_t* len);

esp_err_t esp_ble_gatt_set_local_mtu(uint16_t);
esp_err_t esp_ble_gatts_register_callback(esp_gatts_cb_t);
esp_err_t esp_ble_gatts_app_register(uint16_t);
esp_err_t esp_ble_gatts_create_attr_tab(const esp_gatts_attr_db_t*, esp_gatt_if_t, uint16_t, uint8_t);
esp_err_t esp_ble_gatts_start_service(uint16_t);
esp_err_t esp_ble_gatts_send_indicate(esp_gatt_if_t, uint16_t conn, uint16_t handle, uint16_t len, uint8_t* value, bool confirm);
esp_err_t esp_ble_gatts_send_response(esp_gatt_if_t, uint16_t conn, uint32_t trans, esp_gatt_status_t, esp_gatt_rsp_t*);
esp_err_t esp_ble_gatts_set_attr_value(uint16_t handle, uint16_t len, const uint8_t* value);

esp_err_t esp_ble_gattc_register_callback(esp_gattc_cb_t);
esp_err_t esp_ble_gattc_app_register(uint16_t);
esp_err_t esp_ble_gattc_open(esp_gatt_if_t, esp_bd_addr_t, esp_ble_addr_type_t, bool);
esp_err_t esp_ble_gattc_close(esp_gatt_if_t, uint16_t);
esp_err_t esp_ble_gattc_send_mtu_req(esp_gatt_if_t, uint16_t);
esp_err_t esp_ble_gattc_search_service(esp_gatt_if_t, uint16_t, esp_bt_uuid_t*);
esp_gatt_status_t esp_ble_gattc_get_attr_count(esp_gatt_if_t, uint16_t, esp_gatt_db_attr_type_t, uint16_t, uint16_t, uint16_t, uint16_t*);
esp_gatt_status_t esp_ble_gattc_get_all_char(esp_gatt_if_t, uint16_t, uint16_t, uint16_t, esp_gattc_char_elem_t*, uint16_t*, uint16_t);
esp_gatt_status_t esp_ble_gattc_get_descr_by_char_handle(esp_gatt_if_t, uint16_t, uint16_t, esp_bt_uuid_t, esp_gattc_descr_elem_t*, uint16_t*);
esp_err_t esp_ble_gattc_register_for_notify(esp_gatt_if_t, esp_bd_addr_t, uint16_t);
esp_err_t esp_ble_gattc_write_char_descr(esp_gatt_if_t, uint16_t, uint16_t handle, uint16_t len, uint8_t*, esp_gatt_write_type_t, esp_gatt_auth_req_t);
}

// ── Recorder ───────────────────────────────────────────────────────────────────
struct TestBleRecorder {
    struct Send { uint16_t conn, handle; std::vector<uint8_t> value; bool confirm; };
    struct Response { uint16_t conn; uint32_t trans; esp_gatt_status_t status; };
    struct Remote { uint16_t handle, uuid, cccd; };       // a characteristic on the peer

    esp_gap_ble_cb_t gap = nullptr;                       // callbacks the firmware registered
    esp_gatts_cb_t gatts = nullptr;
    esp_gattc_cb_t gattc = nullptr;

    std::string failCall;                                 // IDF function that returns ESP_FAIL
    std::vector<std::string> calls;                       // every IDF call, in order
    const esp_gatts_attr_db_t* table = nullptr;
    uint16_t tableLen = 0, startedService = 0, localMtu = 0;
    std::vector<Send> sends;
    std::vector<Response> responses;
    std::vector<std::pair<uint16_t, std::vector<uint8_t>>> attrValues;
    esp_ble_conn_update_params_t connParams = {};
    std::vector<uint8_t> advServiceUuid;
    uint32_t scanSeconds = 0;

    std::vector<Remote> remote;                           // GATT client: discovery results
    esp_gatt_status_t descrStatus = ESP_GATT_OK, charStatus = ESP_GATT_OK;
    std::vector<uint16_t> notifyRegistrations;
    std::vector<std::pair<uint16_t, uint16_t>> cccdWrites;   // (handle, value)

    int count(const std::string& name) const;
};
extern TestBleRecorder g_test_ble;
