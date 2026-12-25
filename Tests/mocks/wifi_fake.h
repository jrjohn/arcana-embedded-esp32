#pragma once
// Fake Wi-Fi driver, connect helper and SNTP client for host tests. It keeps the two
// ESP-IDF v6.1.1 behaviours the reconnect logic depends on:
//  - example_connect() aborts when the driver is already initialised (esp_wifi_init()
//    returns ESP_ERR_INVALID_STATE under ESP_ERROR_CHECK) -> recorded in `aborts`;
//  - example_disconnect() aborts unless example_connect() had succeeded.
// Link events reach the handlers the firmware registered through esp_event.
#include <deque>
#include <string>
#include <vector>
#include "esp_event.h"
#include "esp_wifi.h"
#include "freertos/FreeRTOS.h"

struct TestWifiRecorder {
    enum class Join { Up, Rejected, Silent, CallFails };   // outcome of one join attempt
    struct Handler { esp_event_base_t base; int32_t id; esp_event_handler_t fn; void* arg; };

    std::deque<Join> joins;          // next outcomes; empty = Up
    std::vector<Handler> handlers;
    esp_err_t registerResult = ESP_OK;
    bool driverUp = false, helperUp = false;
    int aborts = 0;
    int helperConnects = 0, helperDisconnects = 0, driverConnects = 0, driverDisconnects = 0;

    esp_err_t sntpInit = ESP_OK, sntpWait = ESP_OK;
    int sntpInits = 0, sntpWaits = 0;
    std::string sntpServer;
    TickType_t sntpWaitTicks = 0;

    Join next();
    void fire(esp_event_base_t base, int32_t id);
    void linkLost() { fire(WIFI_EVENT, WIFI_EVENT_STA_DISCONNECTED); }
    void gotIp() { fire(IP_EVENT, IP_EVENT_STA_GOT_IP); }
};
extern TestWifiRecorder g_test_wifi;
