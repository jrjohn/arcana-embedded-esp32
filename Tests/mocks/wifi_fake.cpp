// Behaviour behind wifi_fake.h.
#include "wifi_fake.h"
#include "esp_netif_sntp.h"
#include "protocol_examples_common.h"

TestWifiRecorder g_test_wifi;
using Join = TestWifiRecorder::Join;

TestWifiRecorder::Join TestWifiRecorder::next() {
    if (joins.empty()) return Join::Up;
    Join j = joins.front();
    joins.pop_front();
    return j;
}
void TestWifiRecorder::fire(esp_event_base_t base, int32_t id) {
    for (const auto& h : handlers) if (h.base == base && h.id == id) h.fn(h.arg, base, id, nullptr);
}

extern "C" {
esp_event_base_t const WIFI_EVENT = "WIFI_EVENT";
esp_event_base_t const IP_EVENT = "IP_EVENT";

esp_err_t esp_event_handler_register(esp_event_base_t base, int32_t id, esp_event_handler_t fn, void* arg) {
    if (g_test_wifi.registerResult != ESP_OK) return g_test_wifi.registerResult;
    g_test_wifi.handlers.push_back({base, id, fn, arg});
    return ESP_OK;
}

esp_err_t example_connect(void) {
    g_test_wifi.helperConnects++;
    if (g_test_wifi.driverUp) { g_test_wifi.aborts++; return ESP_FAIL; }
    g_test_wifi.driverUp = true;
    if (g_test_wifi.next() == Join::Up) {
        g_test_wifi.helperUp = true;
        g_test_wifi.gotIp();
        return ESP_OK;
    }
    g_test_wifi.linkLost();
    return ESP_FAIL;
}
esp_err_t example_disconnect(void) {
    g_test_wifi.helperDisconnects++;
    if (!g_test_wifi.helperUp) g_test_wifi.aborts++;
    g_test_wifi.driverUp = g_test_wifi.helperUp = false;
    return ESP_OK;
}
esp_err_t esp_wifi_connect(void) {
    g_test_wifi.driverConnects++;
    switch (g_test_wifi.next()) {
    case Join::Up:       g_test_wifi.gotIp(); return ESP_OK;
    case Join::Rejected: g_test_wifi.linkLost(); return ESP_OK;
    case Join::Silent:   return ESP_OK;
    default:             return ESP_ERR_WIFI_CONN;
    }
}
esp_err_t esp_wifi_disconnect(void) { g_test_wifi.driverDisconnects++; return ESP_OK; }
esp_err_t esp_wifi_set_ps(wifi_ps_type_t) { return ESP_OK; }

esp_err_t esp_netif_sntp_init(const esp_sntp_config_t* c) {
    g_test_wifi.sntpInits++;
    g_test_wifi.sntpServer = c->server;
    return g_test_wifi.sntpInit;
}
esp_err_t esp_netif_sntp_sync_wait(TickType_t t) {
    g_test_wifi.sntpWaits++;
    g_test_wifi.sntpWaitTicks = t;
    return g_test_wifi.sntpWait;
}
}
