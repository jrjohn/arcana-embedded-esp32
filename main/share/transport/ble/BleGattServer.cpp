#include "BleGattServer.hpp"
#include "BleGap.hpp"
#include "esp_log.h"

#include <cstring>

static const char* TAG = "BleGattServer";

namespace Arcana {
namespace Ble {

/*******************************************************************************
 * GATT Attribute Table Definition
 ******************************************************************************/

// Attribute values for declarations
static const uint16_t sPrimarySvcUuid   = UUID_PRIMARY_SERVICE;
static const uint16_t sCharDeclUuid     = UUID_CHAR_DECLARE;
static const uint16_t sCccdUuid         = UUID_DESC_CCCD;

// Service UUID
static const uint16_t sEnvSensingUuid   = UUID_SVC_ENVIRONMENTAL_SENSING;

// Characteristic UUIDs
static const uint16_t sTempUuid         = UUID_CHAR_TEMPERATURE;
static const uint16_t sHumidUuid        = UUID_CHAR_HUMIDITY;
static const uint16_t sStatusUuid       = UUID_CHAR_SENSOR_STATUS;
static const uint16_t sCmdUuid          = UUID_CHAR_COMMAND;
static const uint16_t sRspUuid          = UUID_CHAR_RESPONSE;

// Characteristic properties
static const uint8_t sCharPropReadNotify = ESP_GATT_CHAR_PROP_BIT_READ | ESP_GATT_CHAR_PROP_BIT_NOTIFY;
static const uint8_t sCharPropRead       = ESP_GATT_CHAR_PROP_BIT_READ;
static const uint8_t sCharPropWrite      = ESP_GATT_CHAR_PROP_BIT_WRITE;
static const uint8_t sCharPropNotify     = ESP_GATT_CHAR_PROP_BIT_NOTIFY;

// Default CCCD value (notifications disabled)
static const uint16_t sCccdDefaultVal = 0x0000;

// Default characteristic values
static const int16_t  sTempDefaultVal   = 0;
static const uint16_t sHumidDefaultVal  = 0;
static const uint8_t  sStatusDefaultVal = 0;
static const uint8_t  sCmdDefaultVal    = 0;
static const uint8_t  sRspDefaultVal    = 0;

// Maximum command/response value length
static constexpr uint16_t kCmdMaxLen = 131;  // 1 + 2 + 128 (funccode + len + payload)
static constexpr uint16_t kRspMaxLen = 260;  // 1 + 1 + 2 + 256

// Full GATT attribute table
static const esp_gatts_attr_db_t sAttrTable[ATTR_COUNT] = {
    // Service Declaration
    [ATTR_SVC] = {
        {ESP_GATT_AUTO_RSP},
        {
            ESP_UUID_LEN_16, (uint8_t*)&sPrimarySvcUuid,
            ESP_GATT_PERM_READ,
            sizeof(uint16_t), sizeof(sEnvSensingUuid),
            (uint8_t*)&sEnvSensingUuid
        }
    },

    // Temperature Characteristic Declaration
    [ATTR_TEMP_CHAR] = {
        {ESP_GATT_AUTO_RSP},
        {
            ESP_UUID_LEN_16, (uint8_t*)&sCharDeclUuid,
            ESP_GATT_PERM_READ,
            sizeof(uint8_t), sizeof(sCharPropReadNotify),
            (uint8_t*)&sCharPropReadNotify
        }
    },
    // Temperature Value
    [ATTR_TEMP_VAL] = {
        {ESP_GATT_AUTO_RSP},
        {
            ESP_UUID_LEN_16, (uint8_t*)&sTempUuid,
            ESP_GATT_PERM_READ,
            sizeof(int16_t), sizeof(sTempDefaultVal),
            (uint8_t*)&sTempDefaultVal
        }
    },
    // Temperature CCCD
    [ATTR_TEMP_CCCD] = {
        {ESP_GATT_AUTO_RSP},
        {
            ESP_UUID_LEN_16, (uint8_t*)&sCccdUuid,
            ESP_GATT_PERM_READ | ESP_GATT_PERM_WRITE,
            sizeof(uint16_t), sizeof(sCccdDefaultVal),
            (uint8_t*)&sCccdDefaultVal
        }
    },

    // Humidity Characteristic Declaration
    [ATTR_HUMID_CHAR] = {
        {ESP_GATT_AUTO_RSP},
        {
            ESP_UUID_LEN_16, (uint8_t*)&sCharDeclUuid,
            ESP_GATT_PERM_READ,
            sizeof(uint8_t), sizeof(sCharPropReadNotify),
            (uint8_t*)&sCharPropReadNotify
        }
    },
    // Humidity Value
    [ATTR_HUMID_VAL] = {
        {ESP_GATT_AUTO_RSP},
        {
            ESP_UUID_LEN_16, (uint8_t*)&sHumidUuid,
            ESP_GATT_PERM_READ,
            sizeof(uint16_t), sizeof(sHumidDefaultVal),
            (uint8_t*)&sHumidDefaultVal
        }
    },
    // Humidity CCCD
    [ATTR_HUMID_CCCD] = {
        {ESP_GATT_AUTO_RSP},
        {
            ESP_UUID_LEN_16, (uint8_t*)&sCccdUuid,
            ESP_GATT_PERM_READ | ESP_GATT_PERM_WRITE,
            sizeof(uint16_t), sizeof(sCccdDefaultVal),
            (uint8_t*)&sCccdDefaultVal
        }
    },

    // Sensor Status Characteristic Declaration
    [ATTR_STATUS_CHAR] = {
        {ESP_GATT_AUTO_RSP},
        {
            ESP_UUID_LEN_16, (uint8_t*)&sCharDeclUuid,
            ESP_GATT_PERM_READ,
            sizeof(uint8_t), sizeof(sCharPropRead),
            (uint8_t*)&sCharPropRead
        }
    },
    // Sensor Status Value
    [ATTR_STATUS_VAL] = {
        {ESP_GATT_AUTO_RSP},
        {
            ESP_UUID_LEN_16, (uint8_t*)&sStatusUuid,
            ESP_GATT_PERM_READ,
            sizeof(uint8_t), sizeof(sStatusDefaultVal),
            (uint8_t*)&sStatusDefaultVal
        }
    },

    // Command Characteristic Declaration (WRITE)
    [ATTR_CMD_CHAR] = {
        {ESP_GATT_AUTO_RSP},
        {
            ESP_UUID_LEN_16, (uint8_t*)&sCharDeclUuid,
            ESP_GATT_PERM_READ,
            sizeof(uint8_t), sizeof(sCharPropWrite),
            (uint8_t*)&sCharPropWrite
        }
    },
    // Command Value (ESP_GATT_RSP_BY_APP — app handles write)
    [ATTR_CMD_VAL] = {
        {ESP_GATT_RSP_BY_APP},
        {
            ESP_UUID_LEN_16, (uint8_t*)&sCmdUuid,
            ESP_GATT_PERM_WRITE,
            kCmdMaxLen, sizeof(sCmdDefaultVal),
            (uint8_t*)&sCmdDefaultVal
        }
    },

    // Response Characteristic Declaration (NOTIFY)
    [ATTR_RSP_CHAR] = {
        {ESP_GATT_AUTO_RSP},
        {
            ESP_UUID_LEN_16, (uint8_t*)&sCharDeclUuid,
            ESP_GATT_PERM_READ,
            sizeof(uint8_t), sizeof(sCharPropNotify),
            (uint8_t*)&sCharPropNotify
        }
    },
    // Response Value
    [ATTR_RSP_VAL] = {
        {ESP_GATT_AUTO_RSP},
        {
            ESP_UUID_LEN_16, (uint8_t*)&sRspUuid,
            ESP_GATT_PERM_READ,
            kRspMaxLen, sizeof(sRspDefaultVal),
            (uint8_t*)&sRspDefaultVal
        }
    },
    // Response CCCD
    [ATTR_RSP_CCCD] = {
        {ESP_GATT_AUTO_RSP},
        {
            ESP_UUID_LEN_16, (uint8_t*)&sCccdUuid,
            ESP_GATT_PERM_READ | ESP_GATT_PERM_WRITE,
            sizeof(uint16_t), sizeof(sCccdDefaultVal),
            (uint8_t*)&sCccdDefaultVal
        }
    },
};

/*******************************************************************************
 * Implementation
 ******************************************************************************/

BleGattServer& BleGattServer::Instance() {
    static BleGattServer sInstance;
    return sInstance;
}

BleGattServer::BleGattServer()
    : mGattsIf(ESP_GATT_IF_NONE)
    , mHandleTable{}
    , mClients{}
    , mClientsMutex(nullptr)
    , mTemperature(0)
    , mHumidity(0)
    , mSensorStatus(0)
{
    mClientsMutex = xSemaphoreCreateMutex();
    configASSERT(mClientsMutex != nullptr);
}

esp_err_t BleGattServer::Init() {
    return esp_ble_gatts_app_register(0);
}

void BleGattServer::CreateAttributeTable(esp_gatt_if_t gattsIf) {
    esp_err_t ret = esp_ble_gatts_create_attr_tab(sAttrTable, gattsIf, ATTR_COUNT, 0);
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "Create attr table failed: %s", esp_err_to_name(ret));
    }
}

void BleGattServer::HandleGattsEvent(esp_gatts_cb_event_t event, esp_gatt_if_t gattsIf,
                                      esp_ble_gatts_cb_param_t* param) {
    switch (event) {
    case ESP_GATTS_REG_EVT:
        if (param->reg.status == ESP_GATT_OK) {
            mGattsIf = gattsIf;
            ESP_LOGI(TAG, "GATTS app registered, app_id=%d", param->reg.app_id);
            CreateAttributeTable(gattsIf);
        } else {
            ESP_LOGE(TAG, "GATTS register failed, status=%d", param->reg.status);
        }
        break;

    case ESP_GATTS_CREAT_ATTR_TAB_EVT:
        if (param->add_attr_tab.status == ESP_GATT_OK && param->add_attr_tab.num_handle == ATTR_COUNT) {
            memcpy(mHandleTable, param->add_attr_tab.handles, sizeof(mHandleTable));
            esp_ble_gatts_start_service(mHandleTable[ATTR_SVC]);
            ESP_LOGI(TAG, "Attribute table created, handles=%d", param->add_attr_tab.num_handle);
        } else {
            ESP_LOGE(TAG, "Create attr tab failed, status=%d, num_handle=%d",
                param->add_attr_tab.status, param->add_attr_tab.num_handle);
        }
        break;

    case ESP_GATTS_START_EVT:
        ESP_LOGI(TAG, "Service started, handle=%d", param->start.service_handle);
        break;

    case ESP_GATTS_CONNECT_EVT:
        OnConnect(param);
        break;

    case ESP_GATTS_DISCONNECT_EVT:
        OnDisconnect(param);
        break;

    case ESP_GATTS_WRITE_EVT:
        OnWrite(gattsIf, param);
        break;

    case ESP_GATTS_MTU_EVT:
        ESP_LOGI(TAG, "MTU set to %d, conn_id=%d", param->mtu.mtu, param->mtu.conn_id);
        break;

    case ESP_GATTS_CONF_EVT:
        if (param->conf.status != ESP_GATT_OK) {
            ESP_LOGW(TAG, "Indication confirm failed, status=%d", param->conf.status);
        }
        break;

    default:
        ESP_LOGD(TAG, "Unhandled GATTS event: %d", event);
        break;
    }
}

void BleGattServer::OnConnect(const esp_ble_gatts_cb_param_t* param) {
    const auto& conn = param->connect;
    ESP_LOGI(TAG, "Client connected, conn_id=%d, addr=%02x:%02x:%02x:%02x:%02x:%02x",
        conn.conn_id,
        conn.remote_bda[0], conn.remote_bda[1], conn.remote_bda[2],
        conn.remote_bda[3], conn.remote_bda[4], conn.remote_bda[5]);

    xSemaphoreTake(mClientsMutex, portMAX_DELAY);
    // A conn_id we still hold means its disconnect was never seen: reuse that slot
    // (subscriptions reset) instead of occupying a second one for the same link.
    ServerClientInfo* slot = FindClient(conn.conn_id);
    if (!slot) slot = FindFreeSlot();
    if (slot) {
        *slot = ServerClientInfo();
        slot->Connected = true;
        slot->ConnId = conn.conn_id;
        memcpy(slot->Addr, conn.remote_bda, sizeof(esp_bd_addr_t));
    } else {
        ESP_LOGW(TAG, "Max clients reached, no slot available");
    }
    xSemaphoreGive(mClientsMutex);

    // Update connection parameters
    esp_ble_conn_update_params_t connParams = {};
    memcpy(connParams.bda, conn.remote_bda, sizeof(esp_bd_addr_t));
    connParams.latency  = 0;
    connParams.max_int  = 0x20;  // 40ms
    connParams.min_int  = 0x10;  // 20ms
    connParams.timeout  = 400;   // 4s
    esp_ble_gap_update_conn_params(&connParams);

    BleConnectionEvent evt;
    evt.Role = BleRole::Server;
    evt.State = ConnectionState::Connected;
    evt.ConnId = conn.conn_id;
    memcpy(evt.RemoteAddr, conn.remote_bda, sizeof(esp_bd_addr_t));
    mConnectionEvents.Notify(evt);
}

void BleGattServer::OnDisconnect(const esp_ble_gatts_cb_param_t* param) {
    ESP_LOGI(TAG, "Client disconnected, conn_id=%d, reason=0x%x",
        param->disconnect.conn_id, param->disconnect.reason);

    xSemaphoreTake(mClientsMutex, portMAX_DELAY);
    RemoveClient(param->disconnect.conn_id);
    xSemaphoreGive(mClientsMutex);

    BleConnectionEvent evt;
    evt.Role = BleRole::Server;
    evt.State = ConnectionState::Disconnected;
    evt.ConnId = param->disconnect.conn_id;
    memcpy(evt.RemoteAddr, param->disconnect.remote_bda, sizeof(esp_bd_addr_t));
    mConnectionEvents.Notify(evt);

    // Restart advertising after disconnect
    BleGap::Instance().StartAdvertising();
}

void BleGattServer::OnWrite(esp_gatt_if_t gattsIf, const esp_ble_gatts_cb_param_t* param) {
    const auto& write = param->write;
    esp_gatt_status_t status = ESP_GATT_OK;

    if (write.handle == mHandleTable[ATTR_TEMP_CCCD]) {
        OnCccdWrite(param, &ServerClientInfo::TempCccdEnabled, "Temperature");
    } else if (write.handle == mHandleTable[ATTR_HUMID_CCCD]) {
        OnCccdWrite(param, &ServerClientInfo::HumidCccdEnabled, "Humidity");
    } else if (write.handle == mHandleTable[ATTR_RSP_CCCD]) {
        OnCccdWrite(param, &ServerClientInfo::RspCccdEnabled, "Response");
    } else if (write.handle == mHandleTable[ATTR_CMD_VAL]) {
        status = OnCommandWrite(param);
    }

    if (write.need_rsp) {
        esp_ble_gatts_send_response(gattsIf, write.conn_id, write.trans_id, status, nullptr);
    }
}

void BleGattServer::OnCccdWrite(const esp_ble_gatts_cb_param_t* param,
                                bool ServerClientInfo::* subscribed, const char* name) {
    if (param->write.len != 2) return;

    uint16_t cccdVal = param->write.value[0] | (param->write.value[1] << 8);
    xSemaphoreTake(mClientsMutex, portMAX_DELAY);
    ServerClientInfo* client = FindClient(param->write.conn_id);
    if (client) {
        client->*subscribed = (cccdVal == 0x0001);
        ESP_LOGI(TAG, "%s CCCD: conn_id=%d enabled=%d",
            name, param->write.conn_id, client->*subscribed);
    }
    xSemaphoreGive(mClientsMutex);
}

esp_gatt_status_t BleGattServer::OnCommandWrite(const esp_ble_gatts_cb_param_t* param) {
    const auto& write = param->write;

    // Reject BLE Prepare Write (partial/queued writes)
    if (write.is_prep) {
        ESP_LOGW(TAG, "Prepare write rejected on CMD: conn_id=%d", write.conn_id);
        return ESP_GATT_REQ_NOT_SUPPORTED;
    }

    // Reject zero-length writes
    if (write.len == 0 || !write.value) {
        ESP_LOGW(TAG, "Zero-length CMD write rejected: conn_id=%d", write.conn_id);
        return ESP_GATT_INVALID_ATTR_LEN;
    }

    ESP_LOGI(TAG, "Command write: conn_id=%d len=%d", write.conn_id, write.len);
    mCommandWriteEvents.Notify(BleCommandWriteEvent(
        write.conn_id, std::vector<uint8_t>(write.value, write.value + write.len)));
    return ESP_GATT_OK;
}

void BleGattServer::UpdateTemperature(int16_t tempCenti) {
    mTemperature = tempCenti;

    // Update attribute value in local database
    esp_ble_gatts_set_attr_value(mHandleTable[ATTR_TEMP_VAL],
        sizeof(mTemperature), reinterpret_cast<uint8_t*>(&mTemperature));

    NotifyTemperature();
}

void BleGattServer::UpdateHumidity(uint16_t humidCenti) {
    mHumidity = humidCenti;

    esp_ble_gatts_set_attr_value(mHandleTable[ATTR_HUMID_VAL],
        sizeof(mHumidity), reinterpret_cast<uint8_t*>(&mHumidity));

    NotifyHumidity();
}

void BleGattServer::UpdateSensorStatus(uint8_t status) {
    mSensorStatus = status;

    esp_ble_gatts_set_attr_value(mHandleTable[ATTR_STATUS_VAL],
        sizeof(mSensorStatus), &mSensorStatus);
}

void BleGattServer::SendCommandResponse(uint16_t connId, const uint8_t* data, uint16_t len) {
    if (mGattsIf == ESP_GATT_IF_NONE) return;

    xSemaphoreTake(mClientsMutex, portMAX_DELAY);
    ServerClientInfo* client = FindClient(connId);
    bool shouldSend = (client && client->RspCccdEnabled);
    xSemaphoreGive(mClientsMutex);

    if (shouldSend) {
        esp_ble_gatts_send_indicate(mGattsIf, connId,
            mHandleTable[ATTR_RSP_VAL], len, const_cast<uint8_t*>(data), false);
    }
}

uint8_t BleGattServer::GetConnectionCount() const {
    xSemaphoreTake(mClientsMutex, portMAX_DELAY);
    uint8_t count = 0;
    for (const auto& client : mClients) {
        if (client.Connected) {
            ++count;
        }
    }
    xSemaphoreGive(mClientsMutex);
    return count;
}

void BleGattServer::NotifyTemperature() {
    if (mGattsIf == ESP_GATT_IF_NONE) return;

    xSemaphoreTake(mClientsMutex, portMAX_DELAY);
    for (auto& client : mClients) {
        if (client.Connected && client.TempCccdEnabled) {
            esp_ble_gatts_send_indicate(mGattsIf, client.ConnId,
                mHandleTable[ATTR_TEMP_VAL],
                sizeof(mTemperature), reinterpret_cast<uint8_t*>(&mTemperature), false);
        }
    }
    xSemaphoreGive(mClientsMutex);
}

void BleGattServer::NotifyHumidity() {
    if (mGattsIf == ESP_GATT_IF_NONE) return;

    xSemaphoreTake(mClientsMutex, portMAX_DELAY);
    for (auto& client : mClients) {
        if (client.Connected && client.HumidCccdEnabled) {
            esp_ble_gatts_send_indicate(mGattsIf, client.ConnId,
                mHandleTable[ATTR_HUMID_VAL],
                sizeof(mHumidity), reinterpret_cast<uint8_t*>(&mHumidity), false);
        }
    }
    xSemaphoreGive(mClientsMutex);
}

ServerClientInfo* BleGattServer::FindClient(uint16_t connId) {
    for (auto& client : mClients) {
        if (client.Connected && client.ConnId == connId) {
            return &client;
        }
    }
    return nullptr;
}

ServerClientInfo* BleGattServer::FindFreeSlot() {
    for (auto& client : mClients) {
        if (!client.Connected) {
            return &client;
        }
    }
    return nullptr;
}

void BleGattServer::RemoveClient(uint16_t connId) {
    for (auto& client : mClients) {
        if (client.Connected && client.ConnId == connId) {
            client = ServerClientInfo();
            return;
        }
    }
}

} // namespace Ble
} // namespace Arcana
