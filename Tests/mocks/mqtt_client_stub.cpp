// Recording stub for esp-mqtt (see mqtt_client.h).
#include "mqtt_client.h"
#include <cstring>

TestMqttRecorder g_test_mqtt;

extern "C" esp_mqtt_client_handle_t esp_mqtt_client_init(const esp_mqtt_client_config_t* cfg) {
    if (g_test_mqtt.initFails) return nullptr;
    g_test_mqtt.uri = cfg->broker.address.uri;
    g_test_mqtt.tlsBundleAttached = cfg->broker.verification.crt_bundle_attach != nullptr;
    g_test_mqtt.protocol = cfg->session.protocol_ver;
    return reinterpret_cast<esp_mqtt_client_handle_t>(0x4D51);
}
extern "C" esp_err_t esp_mqtt_client_register_event(esp_mqtt_client_handle_t, esp_mqtt_event_id_t,
                                                    esp_event_handler_t handler, void* arg) {
    g_test_mqtt.handler = handler;
    g_test_mqtt.handlerArg = arg;
    return ESP_OK;
}
extern "C" esp_err_t esp_mqtt_client_start(esp_mqtt_client_handle_t) {
    g_test_mqtt.startCalls++;
    return g_test_mqtt.startResult;
}
extern "C" esp_err_t esp_mqtt_client_stop(esp_mqtt_client_handle_t) { g_test_mqtt.stopCalls++; return ESP_OK; }
extern "C" esp_err_t esp_mqtt_client_destroy(esp_mqtt_client_handle_t) { g_test_mqtt.destroyCalls++; return ESP_OK; }
extern "C" int esp_mqtt_client_publish(esp_mqtt_client_handle_t, const char* topic, const char* data,
                                       int len, int, int) {
    g_test_mqtt.publishCalls++;
    strncpy(g_test_mqtt.lastPublishTopic, topic, sizeof(g_test_mqtt.lastPublishTopic) - 1);
    size_t n = static_cast<size_t>(len) < sizeof(g_test_mqtt.lastPublishData) - 1
                   ? static_cast<size_t>(len) : sizeof(g_test_mqtt.lastPublishData) - 1;
    memcpy(g_test_mqtt.lastPublishData, data, n);
    g_test_mqtt.lastPublishData[n] = '\0';
    return g_test_mqtt.publishResult;
}
extern "C" int esp_mqtt_client_subscribe(esp_mqtt_client_handle_t, const char* topic, int) {
    g_test_mqtt.subscribeCalls++;
    strncpy(g_test_mqtt.lastSubscribeTopic, topic, sizeof(g_test_mqtt.lastSubscribeTopic) - 1);
    return 7;
}
