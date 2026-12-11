// Host tests for MqttTransportServiceImpl — the real transport code, driven
// through a recording esp-mqtt stub (mocks/mqtt_client.h). Covers the README
// claims "MQTTS (TLS) ... LE-cert verified" (cert bundle attached, MQTT5) and
// the command path: only frames on the command topic reach CommandEvents,
// oversize frames are dropped, connect subscribes + reports status.
#include <gtest/gtest.h>
#include <cstring>
#include <vector>
#include "impl/MqttTransportServiceImpl.hpp"

using namespace Arcana;
using namespace Arcana::Mqtt;

namespace {

struct Fixture : ::testing::Test {
    MqttTransportService& svc = MqttTransportServiceImpl::getInstance();
    std::vector<MqttCommandEvent> cmds;
    std::vector<bool> conn;

    void SetUp() override {
        g_test_mqtt = TestMqttRecorder{};
        svc.output.CommandEvents->Clear();
        svc.output.ConnectionStatus->Clear();
        drain();
        svc.output.CommandEvents->Subscribe([this](const MqttCommandEvent& e) { cmds.push_back(e); });
        svc.output.ConnectionStatus->Subscribe([this](const MqttConnectionStatus& s) { conn.push_back(s.Connected); });
        ASSERT_EQ(svc.init_HAL(), ESP_OK);
        ASSERT_EQ(svc.start(), ESP_OK);
        ASSERT_NE(g_test_mqtt.handler, nullptr);
    }
    void TearDown() override { svc.stop(); }

    void drain() {
        while (svc.output.CommandEvents->ProcessOneAsyncEvent()) {}
        while (svc.output.ConnectionStatus->ProcessOneAsyncEvent()) {}
    }
    void fire(esp_mqtt_event_t ev) {
        ev.client = svc.clientHandle();
        g_test_mqtt.handler(g_test_mqtt.handlerArg, "MQTT_EVENTS", ev.event_id, &ev);
        drain();
    }
    void data(const char* topic, const std::vector<uint8_t>& payload) {
        esp_mqtt_event_t ev{};
        ev.event_id = MQTT_EVENT_DATA;
        ev.topic = const_cast<char*>(topic);
        ev.topic_len = static_cast<int>(strlen(topic));
        ev.data = reinterpret_cast<char*>(const_cast<uint8_t*>(payload.data()));
        ev.data_len = static_cast<int>(payload.size());
        fire(ev);
    }
};

} // namespace

TEST_F(Fixture, StartPassesBrokerUrlWithCertBundleAndMqtt5) {
    EXPECT_STREQ(g_test_mqtt.uri, CONFIG_BROKER_URL);
    EXPECT_EQ(strncmp(g_test_mqtt.uri, "mqtts://", 8), 0);
    EXPECT_TRUE(g_test_mqtt.tlsBundleAttached);
    EXPECT_EQ(g_test_mqtt.protocol, MQTT_PROTOCOL_V_5);
    EXPECT_EQ(g_test_mqtt.startCalls, 1);
}

TEST_F(Fixture, ConnectedSubscribesToCommandTopicAndReportsStatus) {
    esp_mqtt_event_t ev{};
    ev.event_id = MQTT_EVENT_CONNECTED;
    fire(ev);
    EXPECT_EQ(g_test_mqtt.subscribeCalls, 1);
    EXPECT_STREQ(g_test_mqtt.lastSubscribeTopic, "arcana/cmd");
    ASSERT_EQ(conn.size(), 1u);
    EXPECT_TRUE(conn[0]);

    ev.event_id = MQTT_EVENT_DISCONNECTED;
    fire(ev);
    ASSERT_EQ(conn.size(), 2u);
    EXPECT_FALSE(conn[1]);
}

TEST_F(Fixture, CommandTopicFrameIsCopiedIntoCommandEvent) {
    std::vector<uint8_t> frame = {0xAC, 0xDA, 0x01, 0x02, 0x03};
    data("arcana/cmd", frame);
    ASSERT_EQ(cmds.size(), 1u);
    EXPECT_EQ(cmds[0].Len, frame.size());
    EXPECT_EQ(memcmp(cmds[0].Data, frame.data(), frame.size()), 0);
}

TEST_F(Fixture, OtherTopicsAndPrefixesAreIgnored) {
    data("arcana/sensor", {1, 2, 3});
    data("arcana/cmdX", {1, 2, 3});
    data("arcana/cm", {1, 2, 3});
    EXPECT_TRUE(cmds.empty());
}

TEST_F(Fixture, OversizeCommandIsDropped) {
    std::vector<uint8_t> big(MqttCommandEvent::kMaxDataLen + 1, 0x55);
    data("arcana/cmd", big);
    EXPECT_TRUE(cmds.empty());
    std::vector<uint8_t> max(MqttCommandEvent::kMaxDataLen, 0x55);
    data("arcana/cmd", max);
    EXPECT_EQ(cmds.size(), 1u);
}

TEST_F(Fixture, PublishGoesToClientAndFailsWithoutClient) {
    const uint8_t msg[] = {'h', 'i'};
    EXPECT_EQ(svc.publish("arcana/rsp", msg, 2, 1), ESP_OK);
    EXPECT_STREQ(g_test_mqtt.lastPublishTopic, "arcana/rsp");
    g_test_mqtt.publishResult = -1;
    EXPECT_EQ(svc.publish("arcana/rsp", msg, 2, 1), ESP_FAIL);
    svc.stop();
    EXPECT_EQ(g_test_mqtt.destroyCalls, 1);
    EXPECT_EQ(svc.publish("arcana/rsp", msg, 2, 1), ESP_ERR_INVALID_STATE);
}

TEST_F(Fixture, SensorDataIsPublishedAsJson) {
    Observable<Sensor::SensorData> sensor;  // sync
    svc.input.SensorDataEvents = &sensor;
    ASSERT_EQ(svc.init(), ESP_OK);
    Sensor::SensorData d{};
    d.Temperature = 23.5f;
    d.Humidity = 41.0f;
    sensor.Notify(d);
    EXPECT_STREQ(g_test_mqtt.lastPublishTopic, "arcana/sensor");
    EXPECT_NE(strstr(g_test_mqtt.lastPublishData, "\"temperature\":23.5"), nullptr);
    EXPECT_NE(strstr(g_test_mqtt.lastPublishData, "\"humidity\":41.0"), nullptr);
    svc.input.SensorDataEvents = nullptr;
}

TEST_F(Fixture, ErrorAndBookkeepingEventsDoNotEmitCommands) {
    esp_mqtt_error_codes_t err{};
    err.error_type = MQTT_ERROR_TYPE_TCP_TRANSPORT;
    esp_mqtt_event_t ev{};
    ev.error_handle = &err;
    for (auto id : {MQTT_EVENT_ERROR, MQTT_EVENT_SUBSCRIBED, MQTT_EVENT_UNSUBSCRIBED,
                    MQTT_EVENT_PUBLISHED, MQTT_EVENT_BEFORE_CONNECT}) {
        ev.event_id = id;
        fire(ev);
    }
    EXPECT_TRUE(cmds.empty());
    EXPECT_TRUE(conn.empty());
}

TEST(MqttTransportStartFailure, InitOrStartFailureIsReported) {
    auto& svc = MqttTransportServiceImpl::getInstance();
    g_test_mqtt = TestMqttRecorder{};
    g_test_mqtt.initFails = true;
    EXPECT_EQ(svc.start(), ESP_FAIL);
    g_test_mqtt = TestMqttRecorder{};
    g_test_mqtt.startResult = ESP_FAIL;
    EXPECT_EQ(svc.start(), ESP_FAIL);
    svc.stop();
}
