// The encrypted command channel, end to end. CommandSessionTest boots the real AppContainer
// (real BLE, MQTT, bridge, codec, key exchange and commands, built with command encryption)
// and talks to it as a client would. CommandDeviceTest runs codec + key exchange alone, where
// a restart can be repeated. The client is Tests/command_client.hpp.
#include <gtest/gtest.h>
#include <fstream>
#include <map>
#include <set>
#include "AppContainer.hpp"
#include "BleService.hpp"
#include "BoardConfig.hpp"
#include "CommandCodec.hpp"
#include "KeyExchangeManager.hpp"
#include "bluedroid_fake.h"
#include "command_client.hpp"
#include "commands/KeyExchangeCommand.hpp"
#include "esp_system.h"
#include "esp_task_wdt.h"
#include "impl/AtsStorageServiceImpl.hpp"
#include "impl/CommandBridgeServiceImpl.hpp"
#include "impl/MqttTransportServiceImpl.hpp"
#include "mqtt_client.h"
#include "wifi_fake.h"

using namespace Arcana;
using namespace Arcana::Ble;
using Command::CommandSource;
using TestClient::Bytes;
using TestClient::Client;
using TestClient::Response;

extern "C" esp_reset_reason_t esp_reset_reason(void) { return ESP_RST_POWERON; }
static bool gLoopReached = false;
extern "C" esp_err_t esp_task_wdt_add(TaskHandle_t) { gLoopReached = true; return ESP_OK; }
extern "C" esp_err_t esp_task_wdt_delete(TaskHandle_t) { return ESP_OK; }
extern "C" esp_err_t esp_task_wdt_reset(void) { return ESP_OK; }
extern bool g_test_vtaskdelay_advances_tick;
extern TickType_t g_test_tick_count;
extern void (*g_test_vtaskdelay_hook)(int);
extern std::vector<uint8_t> g_test_random;

namespace {
struct StopRun {};
struct FakeChip : Sensor::ObservableSensor {
    FakeChip() : ObservableSensor(Sensor::SensorConfig().WithId(1).WithInterval(2000)) {}
    esp_err_t ReadHardware(Sensor::SensorData&) override { return ESP_OK; }
} gChip;
constexpr uint16_t kBase = 40;

Bytes hex(const std::string& s) {
    Bytes out;
    for (size_t i = 0; i + 1 < s.size(); i += 2) out.push_back(uint8_t(std::stoi(s.substr(i, 2), nullptr, 16)));
    return out;
}
const Bytes kKey = hex(CONFIG_CMD_ENCRYPTION_PSK);
const Bytes kInterval5s = {0x88, 0x13, 0x00, 0x00};

void gatts(esp_gatts_cb_event_t ev, esp_ble_gatts_cb_param_t p) { g_test_ble.gatts(ev, 3, &p); }
void write(uint16_t conn, uint16_t handle, Bytes v) {
    esp_ble_gatts_cb_param_t p{};
    p.write.conn_id = conn;
    p.write.handle = handle;
    p.write.len = uint16_t(v.size());
    p.write.value = v.data();
    gatts(ESP_GATTS_WRITE_EVT, p);
}
void connect(uint16_t conn) {
    esp_ble_gatts_cb_param_t p{};
    p.connect.conn_id = conn;
    gatts(ESP_GATTS_CONNECT_EVT, p);
    write(conn, kBase + ATTR_RSP_CCCD, {1, 0});
}
void disconnect(uint16_t conn) {
    esp_ble_gatts_cb_param_t p{};
    p.disconnect.conn_id = conn;
    gatts(ESP_GATTS_DISCONNECT_EVT, p);
}
// Writes to the command characteristic; returns what was notified (empty = no answer).
Bytes ble(uint16_t conn, const Bytes& frame) {
    g_test_ble.sends.clear();
    write(conn, kBase + ATTR_CMD_VAL, frame);
    return g_test_ble.sends.empty() ? Bytes{} : g_test_ble.sends.back().value;
}
void mqttEvent(esp_mqtt_event_id_t id, esp_mqtt_event_t e = {}) {
    e.event_id = id;
    g_test_mqtt.handler(g_test_mqtt.handlerArg, "MQTT", id, &e);
    auto& out = Mqtt::MqttTransportServiceImpl::getInstance().output;
    while (out.ConnectionStatus->ProcessOneAsyncEvent()) {}
    while (out.CommandEvents->ProcessOneAsyncEvent()) {}
}
Bytes mqtt(Bytes frame) {
    char topic[] = "arcana/cmd";
    esp_mqtt_event_t e{};
    e.topic = topic;
    e.topic_len = sizeof topic - 1;
    e.data = reinterpret_cast<char*>(frame.data());
    e.data_len = int(frame.size());
    const int before = g_test_mqtt.publishCalls;
    mqttEvent(MQTT_EVENT_DATA, e);
    if (g_test_mqtt.publishCalls == before) return {};
    EXPECT_STREQ(g_test_mqtt.lastPublishTopic, "arcana/rsp");
    const auto* d = reinterpret_cast<const uint8_t*>(g_test_mqtt.lastPublishData);
    return {d, d + 9 + (d[5] | d[6] << 8)};
}

struct CommandSessionTest : ::testing::Test {
    static void SetUpTestSuite() {
        g_test_vtaskdelay_advances_tick = true;
        g_test_vtaskdelay_hook = [](int) { if (gLoopReached) throw StopRun{}; };
        Storage::AtsStorageServiceImpl::getInstance().test_setReady(true);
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
        mqttEvent(MQTT_EVENT_CONNECTED);
    }
    void SetUp() override { connect(1); }
    void TearDown() override {
        disconnect(1);
        CommandBridgeServiceImpl::getInstance().SetCommandKey(kKey.data());   // ends every session
    }
};

// One boot of the device: codec and key exchange with an empty RAM.
struct Device {
    Command::KeyExchangeManager kex;
    Command::CommandCodec codec;
    int executed = 0;
    explicit Device(const Bytes& key = kKey) {
        EXPECT_EQ(kex.Init(key.data()), ESP_OK);
        EXPECT_EQ(codec.Init(), ESP_OK);
        codec.SetKeyExchangeManager(&kex);
        codec.SetKey(key.data());
    }
    Bytes encode(const Command::CommandResponse& rsp) {
        uint8_t buf[320];
        size_t n = 0;
        return codec.EncodeResponse(rsp, buf, sizeof buf, n) ? Bytes(buf, buf + n) : Bytes{};
    }
    Bytes handle(const Bytes& frame, CommandSource source = CommandSource::MQTT, uint16_t conn = 0) {
        Command::CommandRequest req;
        if (!codec.DecodeRequest(source, conn, frame.data(), frame.size(), req)) return {};
        ++executed;
        if (req.ClusterId == Command::Cluster::Security) {
            return encode(Command::KeyExchangeCommand(&kex).Execute(req));
        }
        Command::CommandResponse rsp;
        rsp.Source = source;
        rsp.ConnectionId = conn;
        rsp.ClusterId = req.ClusterId;
        rsp.Command = req.Command;
        rsp.Status = 0;
        rsp.PayloadLen = 8;
        for (uint8_t i = 0; i < 8; ++i) rsp.Payload[i] = i + 1;
        return encode(rsp);
    }
};
// What selects the nonce and, with a salt, the key: the first bytes of the payload.
Bytes nonceInput(const Bytes& frame) {
    const Bytes p = TestClient::payloadOf(frame);
    return p.size() < 12 ? Bytes{} : Bytes(p.begin(), p.begin() + (Client::kVersion == 1 ? 4 : 20));
}
}

Sensor::ObservableSensor& Board::createSensor() { return gChip; }

// ── through BLE and MQTT ────────────────────────────────────────────────────

TEST_F(CommandSessionTest, BleKeyExchangeThenPing) {
    Client c(kKey);
    ASSERT_TRUE(c.acceptKeyExchange(ble(1, c.keyExchange())));
    Response r;
    ASSERT_TRUE(c.openResponse(ble(1, c.command(0, 1)), r));
    EXPECT_EQ(r.status, 0);
    EXPECT_EQ(r.command, 1);
    EXPECT_EQ(r.payload.size(), 8u);
}

TEST_F(CommandSessionTest, DirectionsUseSeparateKeys) {
    Client c(kKey);
    ASSERT_TRUE(c.acceptKeyExchange(ble(1, c.keyExchange())));
    const Bytes command = c.command(0, 1), response = ble(1, command);
    ASSERT_FALSE(response.empty());
    EXPECT_FALSE(c.usesSendingKey(response))
        << "command and response have the same key, and both start at counter 0";
}

TEST_F(CommandSessionTest, CommandUnderTheCommandKeyIsNotExecuted) {
    Client c(kKey);
    const uint32_t before = gChip.GetConfig().ReadIntervalMs;
    EXPECT_TRUE(ble(1, c.underCommandKey(TestClient::request(1, 2, kInterval5s))).empty());
    EXPECT_TRUE(mqtt(c.underCommandKey(TestClient::request(1, 2, kInterval5s))).empty());
    EXPECT_EQ(gChip.GetConfig().ReadIntervalMs, before);
}

TEST_F(CommandSessionTest, ReplayedCommandIsNotAnswered) {
    Client c(kKey);
    ASSERT_TRUE(c.acceptKeyExchange(ble(1, c.keyExchange())));
    const Bytes first = c.command(0, 1);
    EXPECT_FALSE(ble(1, first).empty());
    EXPECT_TRUE(ble(1, first).empty());
    EXPECT_FALSE(ble(1, c.command(0, 1)).empty());
}

TEST_F(CommandSessionTest, SessionEndsWithTheBleConnection) {
    Client c(kKey);
    ASSERT_TRUE(c.acceptKeyExchange(ble(1, c.keyExchange())));
    disconnect(1);
    connect(1);
    EXPECT_TRUE(ble(1, c.command(0, 1)).empty());
    Client next(kKey);
    EXPECT_TRUE(next.acceptKeyExchange(ble(1, next.keyExchange())));
}

TEST_F(CommandSessionTest, MqttClientsFollowEachOther) {
    Client a(kKey), b(kKey);
    Response r;
    ASSERT_TRUE(a.acceptKeyExchange(mqtt(a.keyExchange())));
    ASSERT_TRUE(a.openResponse(mqtt(a.command(0, 1)), r));
    ASSERT_TRUE(b.acceptKeyExchange(mqtt(b.keyExchange())));
    EXPECT_TRUE(a.openResponse(mqtt(a.command(0, 1)), r)) << "b has not used its session yet";
    ASSERT_TRUE(b.openResponse(mqtt(b.command(3, 1)), r));
    EXPECT_EQ(r.cluster, 3);
    EXPECT_TRUE(mqtt(a.command(0, 1)).empty()) << "replaced by b";
}

#ifndef ARCANA_CONTROL_OLD
TEST_F(CommandSessionTest, ClientOfAnotherVersionIsToldTheVersion) {
    const Bytes notice = {0xAC, 0xDA, 0x02, 0x01, 0xFF, 0x01, 0x00, 0x02, 0xFB, 0xE4};
    const Bytes old = TestClient::frameOf(Bytes(20, 0x5A), 1);
    EXPECT_EQ(ble(1, old), notice);
    EXPECT_EQ(mqtt(old), notice);
    Bytes damaged = old;
    damaged.back() ^= 1;
    EXPECT_TRUE(ble(1, damaged).empty());
    EXPECT_TRUE(ble(1, TestClient::frameOf({1}, 1, 1, 0xFF)).empty()) << "a notice is not answered";
    EXPECT_TRUE(ble(1, TestClient::frameOf(Bytes(20, 0x5A), 2)).empty()) << "right version, wrong key";
    EXPECT_TRUE(ble(1, {0xAC, 0xDA, 0x01}).empty());
}
#endif

// ── restart, reuse, limits ──────────────────────────────────────────────────

TEST(CommandDeviceTest, RestartNeverRepeatsANonceUnderTheCommandKey) {
    std::set<Bytes> seen;
    for (int boot = 0; boot < 20; ++boot) {
        Device d;
        Client c(kKey);
        EXPECT_TRUE(seen.insert(nonceInput(c.keyExchange())).second || Client::kVersion == 1);
        const Bytes answer = d.handle(c.keyExchange());
        ASSERT_FALSE(answer.empty());
        EXPECT_TRUE(seen.insert(nonceInput(answer)).second) << "same key and nonce as in an earlier boot";
    }
}

TEST(CommandDeviceTest, RecordedTrafficIsUselessAfterARestart) {
    Client c(kKey);
    Bytes kexFrame = c.keyExchange(), underKey = c.underCommandKey(TestClient::request(0, 1)), inSession;
    {
        Device d;
        ASSERT_TRUE(c.acceptKeyExchange(d.handle(kexFrame)));
        inSession = c.command(0, 1);
        EXPECT_FALSE(d.handle(inSession).empty());
    }
    Device d;
    EXPECT_TRUE(d.handle(underKey).empty());
    EXPECT_TRUE(d.handle(inSession).empty());
    d.handle(kexFrame);                                // starts a key exchange ...
    EXPECT_TRUE(d.handle(inSession).empty());          // ... with other session keys
    EXPECT_LE(d.executed, 1) << "only the key exchange itself";
}

TEST(CommandDeviceTest, RecordedKeyExchangeIsRefusedInTheSameBoot) {
    Device d;
    Client c(kKey);
    const Bytes kexFrame = c.keyExchange();
    ASSERT_TRUE(c.acceptKeyExchange(d.handle(kexFrame)));
    EXPECT_FALSE(d.handle(c.command(0, 1)).empty());
    EXPECT_TRUE(d.handle(kexFrame).empty());
    EXPECT_FALSE(d.handle(c.command(0, 1)).empty());
}

#ifndef ARCANA_CONTROL_OLD
TEST(CommandDeviceTest, MatchesTheSharedVectors) {
    std::map<std::string, Bytes> v;
    std::ifstream in(COMMAND_VECTORS);
    for (std::string line; std::getline(in, line);) {
        const size_t eq = line.find(" = ");
        if (line[0] != '#' && eq != std::string::npos) v[line.substr(0, eq)] = hex(line.substr(eq + 3));
    }
    ASSERT_EQ(v.size(), 11u) << COMMAND_VECTORS;

    Client c(v["command_key"], v["client_private"]);
    EXPECT_EQ(c.keyExchange(v["client_salt"]), v["kex_request_frame"]);

    Device d(v["command_key"]);
    Command::CommandRequest req;
    const Bytes& kex = v["kex_request_frame"];
    ASSERT_TRUE(d.codec.DecodeRequest(CommandSource::BLE, 5, kex.data(), kex.size(), req));
    g_test_random = v["device_private"];
    const auto rsp = Command::KeyExchangeCommand(&d.kex).Execute(req);
    g_test_random = v["device_salt"];
    EXPECT_EQ(d.encode(rsp), v["kex_response_frame"]);
    EXPECT_TRUE(g_test_random.empty());
    g_test_random.clear();
    EXPECT_EQ(d.handle(v["ping_frame"], CommandSource::BLE, 5), v["ping_response_frame"]);
}

TEST(CommandDeviceTest, OneKeyForOnePurpose) {
    Device d;
    Client c(kKey);
    ASSERT_TRUE(c.acceptKeyExchange(d.handle(c.keyExchange())));
    EXPECT_TRUE(d.handle(c.command(4, 1, c.publicKey())).empty()) << "key exchange inside a session";
    Bytes marked = c.command(0, 1);
    marked = TestClient::frameOf(TestClient::payloadOf(marked), 2, 0x03);
    EXPECT_TRUE(d.handle(marked).empty()) << "session message marked as key exchange";
    EXPECT_TRUE(d.handle(TestClient::frameOf(Bytes(27, 1), 2, 0x03)).empty()) << "too short";
    EXPECT_EQ(d.executed, 1);
    EXPECT_FALSE(d.handle(c.command(0, 1)).empty());
}

TEST(CommandDeviceTest, UnusedMqttKeyExchangesDoNotEndTheSession) {
    Device d;
    Client user(kKey);
    ASSERT_TRUE(user.acceptKeyExchange(d.handle(user.keyExchange())));
    for (int i = 0; i < 10; ++i) {
        Client other(kKey);
        ASSERT_TRUE(other.acceptKeyExchange(d.handle(other.keyExchange())));
        EXPECT_FALSE(d.handle(user.command(0, 1)).empty()) << i;
    }
}

TEST(CommandDeviceTest, MqttCanStartAgainWhenAllSessionsAreInUse) {
    Device d;
    std::vector<std::unique_ptr<Client>> clients;
    auto join = [&](CommandSource s, uint16_t conn) {
        clients.push_back(std::make_unique<Client>(kKey));
        return clients.back()->acceptKeyExchange(d.handle(clients.back()->keyExchange(), s, conn));
    };
    ASSERT_TRUE(join(CommandSource::MQTT, 0));
    for (uint16_t conn = 1; conn < Command::KeyExchangeManager::kMaxSessions; ++conn) ASSERT_TRUE(join(CommandSource::BLE, conn));

    Client fifth(kKey);
    Response r;
    ASSERT_TRUE(fifth.openHandshake(d.handle(fifth.keyExchange(), CommandSource::BLE, 9), r));
    EXPECT_EQ(r.status, Command::kStatusError);
    EXPECT_TRUE(r.payload.empty());

    ASSERT_TRUE(join(CommandSource::MQTT, 0));
    EXPECT_FALSE(d.handle(clients.back()->command(0, 1)).empty());
    EXPECT_FALSE(d.handle(clients[1]->command(0, 1), CommandSource::BLE, 1).empty());
}

TEST(CommandDeviceTest, LostResponseBlocksTheNextKeyExchangeForTenSecondsAtMost) {
    Device d;
    Client c(kKey);
    uint8_t pub[64], tag[32];
    ASSERT_TRUE(d.kex.PerformKeyExchange(CommandSource::MQTT, 0, c.publicKey().data(), pub, tag));
    EXPECT_FALSE(d.kex.PerformKeyExchange(CommandSource::MQTT, 0, c.publicKey().data(), pub, tag));
    g_test_tick_count += pdMS_TO_TICKS(10000);
    EXPECT_TRUE(c.acceptKeyExchange(d.handle(c.keyExchange())));
}
#endif
