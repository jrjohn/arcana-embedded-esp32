#pragma once
// Stub mqtt_client.h for host unit tests — just the esp-mqtt surface that
// MqttTransportServiceImpl uses. Calls are recorded in g_test_mqtt (see
// mqtt_client_stub.cpp) so tests can drive the registered event handler and
// assert what the transport asked the client to do.
#include <stdint.h>
#include <stddef.h>
#include "esp_err.h"

typedef const char* esp_event_base_t;
typedef void (*esp_event_handler_t)(void* arg, esp_event_base_t base, int32_t id, void* data);
#ifndef ESP_EVENT_ANY_ID
#define ESP_EVENT_ANY_ID (-1)
#endif

typedef struct esp_mqtt_client* esp_mqtt_client_handle_t;

typedef enum {
    MQTT_EVENT_ANY = -1,
    MQTT_EVENT_ERROR = 0,
    MQTT_EVENT_CONNECTED,
    MQTT_EVENT_DISCONNECTED,
    MQTT_EVENT_SUBSCRIBED,
    MQTT_EVENT_UNSUBSCRIBED,
    MQTT_EVENT_PUBLISHED,
    MQTT_EVENT_DATA,
    MQTT_EVENT_BEFORE_CONNECT,
} esp_mqtt_event_id_t;

typedef enum { MQTT_ERROR_TYPE_NONE = 0, MQTT_ERROR_TYPE_TCP_TRANSPORT } esp_mqtt_error_type_t;
typedef enum { MQTT_PROTOCOL_UNDEFINED = 0, MQTT_PROTOCOL_V_3_1, MQTT_PROTOCOL_V_3_1_1, MQTT_PROTOCOL_V_5 } esp_mqtt_protocol_ver_t;

typedef struct {
    esp_err_t esp_tls_last_esp_err;
    int esp_tls_stack_err;
    int esp_transport_sock_errno;
    esp_mqtt_error_type_t error_type;
} esp_mqtt_error_codes_t;

typedef struct esp_mqtt_event_t {
    esp_mqtt_event_id_t event_id;
    esp_mqtt_client_handle_t client;
    char* data;
    int data_len;
    char* topic;
    int topic_len;
    int msg_id;
    esp_mqtt_error_codes_t* error_handle;
} esp_mqtt_event_t;
typedef esp_mqtt_event_t* esp_mqtt_event_handle_t;

typedef struct {
    struct {
        struct { const char* uri; } address;
        struct { esp_err_t (*crt_bundle_attach)(void*); } verification;
    } broker;
    struct {
        const char* username;
        struct { const char* password; } authentication;
    } credentials;
    struct { esp_mqtt_protocol_ver_t protocol_ver; } session;
    struct { bool disable_auto_reconnect; } network;
} esp_mqtt_client_config_t;

#ifdef __cplusplus
extern "C" {
#endif
esp_mqtt_client_handle_t esp_mqtt_client_init(const esp_mqtt_client_config_t* config);
esp_err_t esp_mqtt_client_register_event(esp_mqtt_client_handle_t client, esp_mqtt_event_id_t event,
                                         esp_event_handler_t handler, void* arg);
esp_err_t esp_mqtt_client_start(esp_mqtt_client_handle_t client);
esp_err_t esp_mqtt_client_stop(esp_mqtt_client_handle_t client);
esp_err_t esp_mqtt_client_destroy(esp_mqtt_client_handle_t client);
int esp_mqtt_client_publish(esp_mqtt_client_handle_t client, const char* topic, const char* data,
                            int len, int qos, int retain);
int esp_mqtt_client_subscribe(esp_mqtt_client_handle_t client, const char* topic, int qos);
#ifdef __cplusplus
}
#endif

// ── Test recorder ───────────────────────────────────────────────────────────
struct TestMqttRecorder {
    bool initFails = false;
    esp_err_t startResult = ESP_OK;
    int publishResult = 1;
    const char* uri = nullptr;
    bool tlsBundleAttached = false;
    esp_mqtt_protocol_ver_t protocol = MQTT_PROTOCOL_UNDEFINED;
    esp_event_handler_t handler = nullptr;
    void* handlerArg = nullptr;
    int startCalls = 0, stopCalls = 0, destroyCalls = 0;
    int publishCalls = 0;
    char lastPublishTopic[64] = {};
    char lastPublishData[160] = {};
    int subscribeCalls = 0;
    char lastSubscribeTopic[64] = {};
};
extern TestMqttRecorder g_test_mqtt;
