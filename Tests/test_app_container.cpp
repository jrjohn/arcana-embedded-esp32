// Boots the real AppContainer on the host (AppContainer::run, unmodified) around the real
// BLE, Wi-Fi, MQTT, sensor, command, timer and freeze-guard services, over the fakes in mocks/.
// Every assertion here depends on a line of wiring in AppContainer.cpp: remove the line and
// the test goes red. The sensor chip, display, storage, registration, upload and OTA are stand-ins
// (mocks/container/).
#include <gtest/gtest.h>
#include <cstring>
#include <vector>
#include "AppContainer.hpp"
#include "BleService.hpp"
#include "BoardConfig.hpp"
#include "FrameCodec.hpp"
#include "bluedroid_fake.h"
#include "esp_system.h"
#include "esp_task_wdt.h"
#include "impl/AtsStorageServiceImpl.hpp"
#include "impl/MqttTransportServiceImpl.hpp"
#include "impl/OtaServiceImpl.hpp"
#include "impl/SensorServiceImpl.hpp"
#include "impl/WifiServiceImpl.hpp"
#include "mqtt_client.h"
#include "wifi_fake.h"

using namespace Arcana;
using namespace Arcana::Ble;

static int gWdtSubscribed = 0;
extern "C" esp_reset_reason_t esp_reset_reason(void) { return ESP_RST_POWERON; }
extern "C" esp_err_t esp_task_wdt_add(TaskHandle_t) { gWdtSubscribed++; return ESP_OK; }
extern "C" esp_err_t esp_task_wdt_delete(TaskHandle_t) { gWdtSubscribed--; return ESP_OK; }
extern "C" esp_err_t esp_task_wdt_reset(void) { return ESP_OK; }

extern bool g_test_vtaskdelay_advances_tick;
extern TickType_t g_test_tick_count;
extern void (*g_test_vtaskdelay_hook)(int);

extern TaskFunction_t g_test_last_task_fn;

namespace {
struct StopRun {};

// The board's sensor chip: a fixed reading instead of a DHT / die-temperature read.
struct FakeChip : Sensor::ObservableSensor {
    FakeChip() : ObservableSensor(Sensor::SensorConfig().WithId(1).WithInterval(2000)) {}
    esp_err_t result = ESP_OK;
    esp_err_t ReadHardware(Sensor::SensorData& d) override {
        if (result != ESP_OK) return result;
        d.Temperature = 21.5f;
        d.Humidity = 48.25f;
        d.TimestampMs = 0x01020304;
        return ESP_OK;
    }
} gChip;
constexpr uint16_t kBase = 40;
constexpr uint32_t kMin = 60 * 1000;

struct Observed {
    bool reachedLoop = false, bootConnected = false, reconnected = false, wdtPausedDuringJoin = false;
    int bootAborts = 0, healthyPolls = 0;
    uint32_t lostAt = 0, joinedAt = 0;
    int confirms = 0;
    bool confirmedStarted = false, confirmedBeforeLoop = false;
} gObs;

// Runs inside every vTaskDelay() of AppContainer::run().
void script(int) {
    if (!gObs.reachedLoop) {
        if (gWdtSubscribed == 0) return;                 // still booting
        gObs.reachedLoop = true;
        gObs.bootConnected = Wifi::WifiServiceImpl::getInstance().isConnected();
        gObs.bootAborts = g_test_wifi.aborts;
        return;
    }
    if (gObs.lostAt == 0) {
        if (++gObs.healthyPolls < 5) return;             // some normal main-loop rounds first
        g_test_wifi.linkLost();                          // AP disappears for good
        g_test_wifi.driverConnects = 0;
        g_test_wifi.joins = {TestWifiRecorder::Join::Silent};
        gObs.lostAt = g_test_tick_count;
        return;
    }
    if (g_test_wifi.driverConnects == 1 && gObs.joinedAt == 0) {
        gObs.joinedAt = g_test_tick_count;
        gObs.wdtPausedDuringJoin = gWdtSubscribed == 0;
        g_test_wifi.gotIp();
        return;
    }
    if (gObs.joinedAt != 0 && gWdtSubscribed == 1) {     // back in the main loop
        gObs.reconnected = Wifi::WifiServiceImpl::getInstance().isConnected();
        throw StopRun{};
    }
    if (g_test_tick_count - gObs.lostAt > 20 * kMin) throw StopRun{};
}

void gatts(esp_gatts_cb_event_t ev, esp_ble_gatts_cb_param_t p) { g_test_ble.gatts(ev, 3, &p); }
void write(uint16_t conn, uint16_t handle, std::vector<uint8_t> v) {
    esp_ble_gatts_cb_param_t p{};
    p.write.conn_id = conn;
    p.write.handle = handle;
    p.write.len = static_cast<uint16_t>(v.size());
    p.write.value = v.data();
    gatts(ESP_GATTS_WRITE_EVT, p);
}

// The plaintext Ping frame documented in the README.
const std::vector<uint8_t> kPing = {0xAC, 0xDA, 0x01, 0x01, 0x00, 0x04, 0x00, 0x08, 0x00, 0x10, 0x01, 0xF8, 0x3F};

// Wraps an encoded CmdRequest / CmdResponse in the Arcana frame.
std::vector<uint8_t> framed(const std::vector<uint8_t>& pb) {
    uint8_t buf[64];
    size_t len = 0;
    EXPECT_TRUE(Command::FrameCodec::Frame(pb.data(), pb.size(), buf, sizeof buf, len, Command::FrameCodec::kFlagFin, 0));
    return {buf, buf + len};
}

// Runs one pass of the chip's real task body; returns how long it then sleeps.
uint32_t oneSensorCycle() {
    static Sensor::ObservableSensor probe;               // only to learn the task entry point
    static const TaskFunction_t entry = [] { probe.Start(); return g_test_last_task_fn; }();
    const uint32_t before = g_test_tick_count;
    g_test_vtaskdelay_hook = [](int) { throw StopRun{}; };
    try { entry(&gChip); } catch (const StopRun&) {}
    g_test_vtaskdelay_hook = nullptr;
    auto& out = Sensor::SensorServiceImpl::getInstance().output;
    while (out.DataEvents->ProcessOneAsyncEvent()) {}    // on the device tasks drain these
    while (out.ErrorEvents->ProcessOneAsyncEvent()) {}
    return g_test_tick_count - before;
}

struct AppContainerTest : ::testing::Test {
    static void SetUpTestSuite() {
        g_test_vtaskdelay_advances_tick = true;
        g_test_vtaskdelay_hook = script;
        g_test_wifi.joins = {TestWifiRecorder::Join::Rejected};   // AP not up yet at power-on
        Storage::AtsStorageServiceImpl::getInstance().test_setReady(true);
        OtaServiceImpl::onConfirm = [] {
            gObs.confirms++;
            gObs.confirmedBeforeLoop = !gObs.reachedLoop;
            gObs.confirmedStarted = Wifi::WifiServiceImpl::getInstance().isConnected() && g_test_mqtt.startCalls > 0;
        };
        try { AppContainer::getInstance().run(); } catch (const StopRun&) {}
        g_test_vtaskdelay_hook = nullptr;

        ASSERT_NE(g_test_ble.gatts, nullptr);
        esp_ble_gatts_cb_param_t p{};
        gatts(ESP_GATTS_REG_EVT, p);
        uint16_t handles[ATTR_COUNT];
        for (uint16_t i = 0; i < ATTR_COUNT; i++) handles[i] = kBase + i;
        p.add_attr_tab = {};
        p.add_attr_tab.num_handle = ATTR_COUNT;
        p.add_attr_tab.handles = handles;
        gatts(ESP_GATTS_CREAT_ATTR_TAB_EVT, p);
        p.connect = {};
        p.connect.conn_id = 1;
        gatts(ESP_GATTS_CONNECT_EVT, p);
    }
    void SetUp() override { g_test_ble.sends.clear(); }
};
}

Sensor::ObservableSensor& Board::createSensor() { return gChip; }

TEST_F(AppContainerTest, BootRetriesWifiThenSyncsTimeAndReachesTheMainLoop) {
    EXPECT_TRUE(gObs.reachedLoop);
    EXPECT_TRUE(gObs.bootConnected);
    EXPECT_EQ(gObs.bootAborts, 0);
    EXPECT_EQ(g_test_wifi.sntpWaits, 1);
}

// Without this call the bootloader goes back to the old firmware on the next reset; called too
// early, it keeps a firmware that cannot start.
TEST_F(AppContainerTest, NewFirmwareIsConfirmedOnceAfterEverythingStarted) {
    EXPECT_EQ(gObs.confirms, 1);
    EXPECT_TRUE(gObs.confirmedStarted) << "confirmed before the services were started";
    EXPECT_TRUE(gObs.confirmedBeforeLoop);
}

TEST_F(AppContainerTest, LostLinkIsRejoinedAfterFiveMinutesWithTheWatchdogPaused) {
    ASSERT_NE(gObs.joinedAt, 0u) << "main loop never tried to rejoin";
    EXPECT_GE(gObs.joinedAt - gObs.lostAt, 5 * kMin - 1000);
    EXPECT_LE(gObs.joinedAt - gObs.lostAt, 6 * kMin);
    EXPECT_TRUE(gObs.wdtPausedDuringJoin);
    EXPECT_TRUE(gObs.reconnected);
    EXPECT_EQ(g_test_wifi.aborts, 0);
}

TEST_F(AppContainerTest, BleIsStarted) {
    EXPECT_GE(g_test_ble.count("esp_ble_gap_start_advertising"), 1);
    EXPECT_GE(g_test_ble.count("esp_ble_gap_start_scanning"), 1);
}

TEST_F(AppContainerTest, SensorReadingReachesTheSubscribedBleClient) {
    write(1, kBase + ATTR_TEMP_CCCD, {1, 0});
    oneSensorCycle();
    ASSERT_EQ(g_test_ble.sends.size(), 1u);
    EXPECT_EQ(g_test_ble.sends[0].value, (std::vector<uint8_t>{0x66, 0x08}));   // 2150 LE
}

TEST_F(AppContainerTest, PingWrittenOverBleIsAnsweredOnTheResponseCharacteristic) {
    write(1, kBase + ATTR_RSP_CCCD, {1, 0});
    write(1, kBase + ATTR_CMD_VAL, kPing);
    ASSERT_EQ(g_test_ble.sends.size(), 1u);
    EXPECT_EQ(g_test_ble.sends[0].conn, 1);
    EXPECT_EQ(g_test_ble.sends[0].handle, kBase + ATTR_RSP_VAL);
    ASSERT_GE(g_test_ble.sends[0].value.size(), 9u);
    EXPECT_EQ(g_test_ble.sends[0].value[0], 0xAC);
    EXPECT_EQ(g_test_ble.sends[0].value[1], 0xDA);

    g_test_ble.sends.clear();
    write(1, kBase + ATTR_CMD_VAL, {0xAC, 0xDA, 0x01, 0x01, 0x00, 0x04, 0x00, 0x08, 0x00, 0x10, 0x01, 0xF8, 0x3E});
    EXPECT_TRUE(g_test_ble.sends.empty()) << "bad CRC must not be answered";
}

TEST_F(AppContainerTest, SamePingOverMqttIsAnsweredOnTheResponseTopicNotOverBle) {
    ASSERT_NE(g_test_mqtt.handler, nullptr);
    char topic[] = "arcana/cmd";
    std::vector<uint8_t> frame = kPing;
    esp_mqtt_event_t e{};
    auto fire = [&](esp_mqtt_event_id_t id) {
        e.event_id = id;
        g_test_mqtt.handler(g_test_mqtt.handlerArg, "MQTT", id, &e);
        // On the device a task drains these queues; here the test does.
        auto& out = Mqtt::MqttTransportServiceImpl::getInstance().output;
        while (out.ConnectionStatus->ProcessOneAsyncEvent()) {}
        while (out.CommandEvents->ProcessOneAsyncEvent()) {}
    };
    fire(MQTT_EVENT_CONNECTED);
    EXPECT_STREQ(g_test_mqtt.lastSubscribeTopic, "arcana/cmd");
    e.topic = topic;
    e.topic_len = sizeof topic - 1;
    e.data = reinterpret_cast<char*>(frame.data());
    e.data_len = static_cast<int>(frame.size());
    const int before = g_test_mqtt.publishCalls;
    fire(MQTT_EVENT_DATA);
    EXPECT_EQ(g_test_mqtt.publishCalls, before + 1);
    EXPECT_STREQ(g_test_mqtt.lastPublishTopic, "arcana/rsp");
    EXPECT_EQ(static_cast<uint8_t>(g_test_mqtt.lastPublishData[0]), 0xAC);
    EXPECT_TRUE(g_test_ble.sends.empty());
}

// Replies are compared byte for byte: the wire format is a contract with devices in the field.
TEST_F(AppContainerTest, GetDataIsAnsweredWithTheLastSensorReading) {
    write(1, kBase + ATTR_RSP_CCCD, {1, 0});
    write(1, kBase + ATTR_TEMP_CCCD, {0, 0});
    oneSensorCycle();
    write(1, kBase + ATTR_CMD_VAL, framed({0x08, 0x01, 0x10, 0x01}));
    ASSERT_EQ(g_test_ble.sends.size(), 1u);
    EXPECT_EQ(g_test_ble.sends[0].handle, kBase + ATTR_RSP_VAL);
    EXPECT_EQ(g_test_ble.sends[0].value,
              framed({0x08, 0x01, 0x10, 0x01, 0x22, 0x0C,      // status 0 is omitted by protobuf
                      0x00, 0x00, 0xAC, 0x41,                  // 21.5f
                      0x00, 0x00, 0x41, 0x42,                  // 48.25f
                      0x04, 0x03, 0x02, 0x01}));               // timestamp
}

TEST_F(AppContainerTest, FailedReadIsReportedAndGetDataKeepsTheLastGoodReading) {
    write(1, kBase + ATTR_RSP_CCCD, {1, 0});
    write(1, kBase + ATTR_TEMP_CCCD, {0, 0});
    oneSensorCycle();
    write(1, kBase + ATTR_CMD_VAL, framed({0x08, 0x01, 0x10, 0x01}));
    std::vector<int> errors;
    auto* events = Sensor::SensorServiceImpl::getInstance().output.ErrorEvents;
    const auto id = events->Subscribe([&](const Sensor::SensorError& e) { errors.push_back(e.ErrorCode); });
    gChip.result = ESP_ERR_TIMEOUT;
    oneSensorCycle();
    gChip.result = ESP_OK;
    events->Unsubscribe(id);
    EXPECT_EQ(errors, std::vector<int>{ESP_ERR_TIMEOUT});
    write(1, kBase + ATTR_CMD_VAL, framed({0x08, 0x01, 0x10, 0x01}));
    ASSERT_EQ(g_test_ble.sends.size(), 2u);
    EXPECT_EQ(g_test_ble.sends[1].value, g_test_ble.sends[0].value);
}

TEST_F(AppContainerTest, SetNotifyIntervalChangesHowOftenTheSensorIsRead) {
    write(1, kBase + ATTR_RSP_CCCD, {1, 0});
    write(1, kBase + ATTR_TEMP_CCCD, {0, 0});
    EXPECT_EQ(oneSensorCycle(), 2000u);
    write(1, kBase + ATTR_CMD_VAL, framed({0x08, 0x01, 0x10, 0x02, 0x1A, 0x04, 0x88, 0x13, 0x00, 0x00}));   // 5000 ms
    ASSERT_EQ(g_test_ble.sends.size(), 1u);
    EXPECT_EQ(g_test_ble.sends[0].value, framed({0x08, 0x01, 0x10, 0x02, 0x22, 0x04, 0x88, 0x13, 0x00, 0x00}));
    EXPECT_EQ(oneSensorCycle(), 5000u);

    g_test_ble.sends.clear();
    write(1, kBase + ATTR_CMD_VAL, framed({0x08, 0x01, 0x10, 0x02, 0x1A, 0x04, 0xE7, 0x03, 0x00, 0x00}));   // 999 ms: refused
    ASSERT_EQ(g_test_ble.sends.size(), 1u);
    EXPECT_EQ(g_test_ble.sends[0].value, framed({0x08, 0x01, 0x10, 0x02, 0x18, 0x02}));
    EXPECT_EQ(oneSensorCycle(), 5000u) << "a refused command must not change the interval";

    g_test_ble.sends.clear();
    write(1, kBase + ATTR_CMD_VAL, framed({0x08, 0x01, 0x10, 0x02, 0x1A, 0x04, 0xE8, 0x03, 0x00, 0x00}));   // 1000 ms: shortest
    ASSERT_EQ(g_test_ble.sends.size(), 1u);
    EXPECT_EQ(g_test_ble.sends[0].value, framed({0x08, 0x01, 0x10, 0x02, 0x22, 0x04, 0xE8, 0x03, 0x00, 0x00}));
    EXPECT_EQ(oneSensorCycle(), 1000u);
}

TEST_F(AppContainerTest, BleDisconnectReachesTheBridgeAndTheLinkIsGone) {   // last: ends the BLE session
    esp_ble_gatts_cb_param_t p{};
    p.disconnect.conn_id = 1;
    gatts(ESP_GATTS_DISCONNECT_EVT, p);
    EXPECT_EQ(BleGattServer::Instance().GetConnectionCount(), 0);
    write(1, kBase + ATTR_CMD_VAL, kPing);
    EXPECT_TRUE(g_test_ble.sends.empty());
}
