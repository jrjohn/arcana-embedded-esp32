#pragma once

#include "BleTypes.hpp"
#include "BleUuids.hpp"
#include "Observable.hpp"

#include "esp_gatts_api.h"
#include "freertos/semphr.h"
#include <vector>
#include <utility>

namespace Arcana {
namespace Ble {

// BLE command write event: (connId, data)
using BleCommandWriteEvent = std::pair<uint16_t, std::vector<uint8_t>>;

class BleGattServer {
public:
    static BleGattServer& Instance();

    esp_err_t Init();
    void HandleGattsEvent(esp_gatts_cb_event_t event, esp_gatt_if_t gattsIf,
                          esp_ble_gatts_cb_param_t* param);

    void UpdateTemperature(int16_t tempCenti);
    void UpdateHumidity(uint16_t humidCenti);
    void UpdateSensorStatus(uint8_t status);

    void SendCommandResponse(uint16_t connId, const uint8_t* data, uint16_t len);
    uint8_t GetConnectionCount() const;

    Observable<BleConnectionEvent>& ConnectionEvents() { return mConnectionEvents; }
    Observable<BleCommandWriteEvent>& CommandWriteEvents() { return mCommandWriteEvents; }

private:
    BleGattServer();
    ~BleGattServer() = default;
    BleGattServer(const BleGattServer&) = delete;
    BleGattServer& operator=(const BleGattServer&) = delete;

    void CreateAttributeTable(esp_gatt_if_t gattsIf);
    void OnConnect(const esp_ble_gatts_cb_param_t* param);
    void OnDisconnect(const esp_ble_gatts_cb_param_t* param);
    void OnWrite(esp_gatt_if_t gattsIf, const esp_ble_gatts_cb_param_t* param);
    void OnCccdWrite(const esp_ble_gatts_cb_param_t* param,
                     bool ServerClientInfo::* subscribed, const char* name);
    /// Validates a write to 0xFF10; returns the GATT status to answer with.
    esp_gatt_status_t OnCommandWrite(const esp_ble_gatts_cb_param_t* param);
    void NotifyTemperature();
    void NotifyHumidity();

    ServerClientInfo* FindClient(uint16_t connId);
    ServerClientInfo* FindFreeSlot();
    void RemoveClient(uint16_t connId);

    Observable<BleConnectionEvent> mConnectionEvents;
    Observable<BleCommandWriteEvent> mCommandWriteEvents;

    esp_gatt_if_t mGattsIf;
    uint16_t mHandleTable[ATTR_COUNT];
    ServerClientInfo mClients[kMaxServerConnections];

    mutable SemaphoreHandle_t mClientsMutex;

    int16_t mTemperature;   // Celsius * 100
    uint16_t mHumidity;     // Percent * 100
    uint8_t mSensorStatus;
};

} // namespace Ble
} // namespace Arcana
