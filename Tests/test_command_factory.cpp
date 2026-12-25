#include <gtest/gtest.h>
#include <fstream>
#include <string>
#include "CommandFactory.hpp"
#include "ICommand.hpp"
#include "ObservableSensor.hpp"
#include "BleTypes.hpp"
#include "BleService.hpp"

using namespace Arcana::Command;

// Helper: factory with no Sensor / KeyExchangeManager
static CommandFactory makeFactory() {
    CommandFactory::Dependencies deps;
    deps.Sensor = nullptr;
    deps.KeyExchangeMgr = nullptr;
    return CommandFactory(deps);
}

// Helper: factory with a real (stub-backed) ObservableSensor for the
// success path of GetSensorData / SetNotifyInterval. The stub
// constructor sets sane defaults; method calls are no-ops.
static CommandFactory makeFactoryWithSensor(Arcana::Sensor::ObservableSensor* s) {
    CommandFactory::Dependencies deps;
    deps.Sensor = s;
    deps.KeyExchangeMgr = nullptr;
    return CommandFactory(deps);
}

// ── System cluster ──────────────────────────────────────────────────────────

TEST(CommandFactoryTest, CreatePingCommand) {
    auto factory = makeFactory();
    auto cmd = factory.Create(Cluster::System, SystemCmd::Ping);
    ASSERT_NE(cmd.get(), nullptr);
}

TEST(CommandFactoryTest, CreateGetDeviceInfoCommand) {
    auto factory = makeFactory();
    auto cmd = factory.Create(Cluster::System, SystemCmd::GetDeviceInfo);
    ASSERT_NE(cmd.get(), nullptr);
}

TEST(CommandFactoryTest, SystemUnknownCommand) {
    auto factory = makeFactory();
    EXPECT_EQ(factory.Create(Cluster::System, 0xFF).get(), nullptr);
    EXPECT_EQ(factory.Create(Cluster::System, 0x00).get(), nullptr);
}

// ── Ota cluster ─────────────────────────────────────────────────────────────

TEST(CommandFactoryTest, CreateOtaStartUpdateCommand) {
    auto factory = makeFactory();   // Ota dep nullptr — factory still builds it
    auto cmd = factory.Create(Cluster::Ota, OtaCmd::StartUpdate);
    ASSERT_NE(cmd.get(), nullptr);
}

TEST(CommandFactoryTest, CreateOtaGetProgressCommand) {
    auto factory = makeFactory();
    auto cmd = factory.Create(Cluster::Ota, OtaCmd::GetProgress);
    ASSERT_NE(cmd.get(), nullptr);
}

TEST(CommandFactoryTest, OtaUnknownCommand) {
    auto factory = makeFactory();
    EXPECT_EQ(factory.Create(Cluster::Ota, 0xFF).get(), nullptr);
}

// ── Sensor cluster (commands take nullptr Sensor → return error path) ──────

TEST(CommandFactoryTest, CreateGetSensorDataCommand) {
    auto factory = makeFactory();
    auto cmd = factory.Create(Cluster::Sensor, SensorCmd::GetData);
    ASSERT_NE(cmd.get(), nullptr);
    // Execute with nullptr sensor → error status
    CommandRequest req;
    req.ClusterId = Cluster::Sensor;
    req.Command = SensorCmd::GetData;
    auto rsp = cmd->Execute(req);
    EXPECT_EQ(rsp.Status, kStatusError);
}

TEST(CommandFactoryTest, CreateSetNotifyIntervalCommand) {
    auto factory = makeFactory();
    auto cmd = factory.Create(Cluster::Sensor, SensorCmd::SetNotifyInterval);
    ASSERT_NE(cmd.get(), nullptr);
    // Execute with nullptr sensor → invalid param
    CommandRequest req;
    req.ClusterId = Cluster::Sensor;
    req.Command = SensorCmd::SetNotifyInterval;
    req.PayloadLen = 4;
    auto rsp = cmd->Execute(req);
    EXPECT_EQ(rsp.Status, kStatusInvalidParam);
}

TEST(CommandFactoryTest, SensorUnknownCommand) {
    auto factory = makeFactory();
    EXPECT_EQ(factory.Create(Cluster::Sensor, 0xFF).get(), nullptr);
}

// ── Sensor cluster (success paths with a real-but-stubbed sensor) ──────────

TEST(CommandFactoryTest, GetSensorDataReturnsPayloadOnSuccess) {
    Arcana::Sensor::ObservableSensor sensor;
    auto factory = makeFactoryWithSensor(&sensor);
    auto cmd = factory.Create(Cluster::Sensor, SensorCmd::GetData);
    ASSERT_NE(cmd.get(), nullptr);
    CommandRequest req;
    req.ClusterId = Cluster::Sensor;
    req.Command = SensorCmd::GetData;
    auto rsp = cmd->Execute(req);
    EXPECT_EQ(rsp.Status, kStatusOk);
    EXPECT_EQ(rsp.PayloadLen, 12);  // float + float + uint32_t
}

TEST(CommandFactoryTest, SetNotifyIntervalAccepts1000To60000MsOnly) {
    Arcana::Sensor::ObservableSensor sensor;
    auto factory = makeFactoryWithSensor(&sensor);
    auto cmd = factory.Create(Cluster::Sensor, SensorCmd::SetNotifyInterval);
    ASSERT_NE(cmd.get(), nullptr);
    CommandRequest req;
    req.ClusterId = Cluster::Sensor;
    req.Command = SensorCmd::SetNotifyInterval;
    req.PayloadLen = sizeof(uint32_t);

    for (uint32_t ms : {0u, 100u, 999u, 60001u}) {
        memcpy(req.Payload, &ms, sizeof(uint32_t));
        EXPECT_EQ(cmd->Execute(req).Status, kStatusInvalidParam) << ms;
    }
    for (uint32_t ms : {1000u, 60000u}) {
        memcpy(req.Payload, &ms, sizeof(uint32_t));
        EXPECT_EQ(cmd->Execute(req).Status, kStatusOk) << ms;
    }
}

// Kconfig cannot read a C++ constant, so this keeps the two copies of the range equal.
TEST(CommandFactoryTest, SensorIntervalLimitsMatchKconfig) {
    std::ifstream f(KCONFIG_PATH);
    ASSERT_TRUE(f) << KCONFIG_PATH;
    std::string line;
    while (std::getline(f, line) && line.find("config DHT_SENSOR_READ_INTERVAL_MS") == std::string::npos) {}
    while (std::getline(f, line) && line.find("range ") == std::string::npos) {}
    using Cfg = Arcana::Sensor::SensorConfig;
    EXPECT_EQ(line.substr(line.find("range ")), "range " + std::to_string(Cfg::kMinReadIntervalMs) + " " +
                                                    std::to_string(Cfg::kMaxReadIntervalMs));
}

TEST(CommandFactoryTest, SetNotifyIntervalAcceptsValidValue) {
    Arcana::Sensor::ObservableSensor sensor;
    auto factory = makeFactoryWithSensor(&sensor);
    auto cmd = factory.Create(Cluster::Sensor, SensorCmd::SetNotifyInterval);
    CommandRequest req;
    req.ClusterId = Cluster::Sensor;
    req.Command = SensorCmd::SetNotifyInterval;
    req.PayloadLen = sizeof(uint32_t);
    uint32_t valid = 5000;
    memcpy(req.Payload, &valid, sizeof(uint32_t));
    auto rsp = cmd->Execute(req);
    EXPECT_EQ(rsp.Status, kStatusOk);
    uint32_t echoed = 0;
    memcpy(&echoed, rsp.Payload, sizeof(uint32_t));
    EXPECT_EQ(echoed, 5000u);
}

TEST(CommandFactoryTest, SetNotifyIntervalShortPayloadRejected) {
    Arcana::Sensor::ObservableSensor sensor;
    auto factory = makeFactoryWithSensor(&sensor);
    auto cmd = factory.Create(Cluster::Sensor, SensorCmd::SetNotifyInterval);
    CommandRequest req;
    req.ClusterId = Cluster::Sensor;
    req.Command = SensorCmd::SetNotifyInterval;
    req.PayloadLen = 2;  // < 4
    EXPECT_EQ(cmd->Execute(req).Status, kStatusInvalidParam);
}

// ── BLE cluster ─────────────────────────────────────────────────────────────

TEST(CommandFactoryTest, CreateGetBleStatusCommand) {
    auto factory = makeFactory();
    auto cmd = factory.Create(Cluster::Ble, BleCmd::GetStatus);
    ASSERT_NE(cmd.get(), nullptr);
}

TEST(CommandFactoryTest, GetBleStatusReturnsConnectionCount) {
    auto factory = makeFactory();
    auto cmd = factory.Create(Cluster::Ble, BleCmd::GetStatus);
    CommandRequest req;
    req.ClusterId = Cluster::Ble;
    req.Command = BleCmd::GetStatus;
    auto rsp = cmd->Execute(req);
    EXPECT_EQ(rsp.Status, kStatusOk);
    EXPECT_EQ(rsp.PayloadLen, 1);
    // Stub BleGattServer::GetConnectionCount() always returns 0
    EXPECT_EQ(rsp.Payload[0], 0);
}

TEST(CommandFactoryTest, CreateSetDeviceNameCommand) {
    auto factory = makeFactory();
    auto cmd = factory.Create(Cluster::Ble, BleCmd::SetDeviceName);
    ASSERT_NE(cmd.get(), nullptr);
    // Empty payload → invalid param
    CommandRequest req;
    req.ClusterId = Cluster::Ble;
    req.Command = BleCmd::SetDeviceName;
    req.PayloadLen = 0;
    auto rsp = cmd->Execute(req);
    EXPECT_EQ(rsp.Status, kStatusInvalidParam);
}

TEST(CommandFactoryTest, SetDeviceNameTooLongFails) {
    auto factory = makeFactory();
    auto cmd = factory.Create(Cluster::Ble, BleCmd::SetDeviceName);
    CommandRequest req;
    req.ClusterId = Cluster::Ble;
    req.Command = BleCmd::SetDeviceName;
    req.PayloadLen = 30;  // > 29
    auto rsp = cmd->Execute(req);
    EXPECT_EQ(rsp.Status, kStatusInvalidParam);
}

TEST(CommandFactoryTest, SetDeviceNameValidPayload) {
    auto factory = makeFactory();
    auto cmd = factory.Create(Cluster::Ble, BleCmd::SetDeviceName);
    CommandRequest req;
    req.ClusterId = Cluster::Ble;
    req.Command = BleCmd::SetDeviceName;
    const char* name = "TestDevice";
    req.PayloadLen = strlen(name);
    memcpy(req.Payload, name, req.PayloadLen);
    auto rsp = cmd->Execute(req);
    // Stub returns ESP_OK → command returns OK
    EXPECT_EQ(rsp.Status, kStatusOk);
    EXPECT_EQ(rsp.PayloadLen, strlen(name));
}

TEST(CommandFactoryTest, CreateBleScanCommand) {
    auto factory = makeFactory();
    auto cmd = factory.Create(Cluster::Ble, BleCmd::Scan);
    ASSERT_NE(cmd.get(), nullptr);
    EXPECT_TRUE(cmd->IsAsync());  // BleScan is async
}

TEST(CommandFactoryTest, BleScanWithDefaultDuration) {
    auto factory = makeFactory();
    auto cmd = factory.Create(Cluster::Ble, BleCmd::Scan);
    CommandRequest req;
    req.ClusterId = Cluster::Ble;
    req.Command = BleCmd::Scan;
    req.PayloadLen = 0;
    auto rsp = cmd->Execute(req);
    EXPECT_EQ(rsp.Status, kStatusOk);
    EXPECT_EQ(rsp.PayloadLen, sizeof(uint32_t));
    uint32_t duration = 0;
    memcpy(&duration, rsp.Payload, sizeof(uint32_t));
    EXPECT_EQ(duration, 10u);  // default
}

TEST(CommandFactoryTest, BleScanWithExplicitDuration) {
    auto factory = makeFactory();
    auto cmd = factory.Create(Cluster::Ble, BleCmd::Scan);
    CommandRequest req;
    req.ClusterId = Cluster::Ble;
    req.Command = BleCmd::Scan;
    uint32_t want = 30;
    memcpy(req.Payload, &want, sizeof(uint32_t));
    req.PayloadLen = sizeof(uint32_t);
    auto rsp = cmd->Execute(req);
    uint32_t got = 0;
    memcpy(&got, rsp.Payload, sizeof(uint32_t));
    EXPECT_EQ(got, 30u);
}

TEST(CommandFactoryTest, BleScanRejectsZeroDuration) {
    auto factory = makeFactory();
    auto cmd = factory.Create(Cluster::Ble, BleCmd::Scan);
    CommandRequest req;
    req.ClusterId = Cluster::Ble;
    req.Command = BleCmd::Scan;
    uint32_t zero = 0;
    memcpy(req.Payload, &zero, sizeof(uint32_t));
    req.PayloadLen = sizeof(uint32_t);
    auto rsp = cmd->Execute(req);
    // Falls back to default 10
    uint32_t got = 0;
    memcpy(&got, rsp.Payload, sizeof(uint32_t));
    EXPECT_EQ(got, 10u);
}

TEST(CommandFactoryTest, BleScanRejectsExcessiveDuration) {
    auto factory = makeFactory();
    auto cmd = factory.Create(Cluster::Ble, BleCmd::Scan);
    CommandRequest req;
    req.ClusterId = Cluster::Ble;
    req.Command = BleCmd::Scan;
    uint32_t huge = 1000;  // > 300
    memcpy(req.Payload, &huge, sizeof(uint32_t));
    req.PayloadLen = sizeof(uint32_t);
    auto rsp = cmd->Execute(req);
    uint32_t got = 0;
    memcpy(&got, rsp.Payload, sizeof(uint32_t));
    EXPECT_EQ(got, 10u);  // clamped
}

TEST(CommandFactoryTest, BleUnknownCommand) {
    auto factory = makeFactory();
    EXPECT_EQ(factory.Create(Cluster::Ble, 0xFF).get(), nullptr);
}

// ── MQTT cluster ────────────────────────────────────────────────────────────

TEST(CommandFactoryTest, CreateGetMqttStatusCommand) {
    auto factory = makeFactory();
    auto cmd = factory.Create(Cluster::Mqtt, MqttCmd::GetStatus);
    ASSERT_NE(cmd.get(), nullptr);
    // Factory caches the pointer
    EXPECT_NE(factory.MqttStatusCmd(), nullptr);
}

TEST(CommandFactoryTest, MqttUnknownCommand) {
    auto factory = makeFactory();
    EXPECT_EQ(factory.Create(Cluster::Mqtt, 0xFF).get(), nullptr);
}

// ── Security cluster ────────────────────────────────────────────────────────

TEST(CommandFactoryTest, CreateKeyExchangeCommand) {
    auto factory = makeFactory();
    auto cmd = factory.Create(Cluster::Security, SecurityCmd::KeyExchange);
    ASSERT_NE(cmd.get(), nullptr);
    // Execute with nullptr KeyExchangeManager → error
    CommandRequest req;
    req.ClusterId = Cluster::Security;
    req.Command = SecurityCmd::KeyExchange;
    req.PayloadLen = 64;
    auto rsp = cmd->Execute(req);
    EXPECT_EQ(rsp.Status, kStatusError);
}

TEST(CommandFactoryTest, SecurityUnknownCommand) {
    auto factory = makeFactory();
    EXPECT_EQ(factory.Create(Cluster::Security, 0xFF).get(), nullptr);
}

// ── BleTypes default constructors ───────────────────────────────────────────

TEST(BleTypesTest, BleConnectionEventDefaultConstructor) {
    Arcana::Ble::BleConnectionEvent ev;
    EXPECT_EQ(ev.Role, Arcana::Ble::BleRole::Server);
    EXPECT_EQ(ev.State, Arcana::Ble::ConnectionState::Disconnected);
    EXPECT_EQ(ev.ConnId, 0);
}

TEST(BleTypesTest, BleSensorNotificationDefaultConstructor) {
    Arcana::Ble::BleSensorNotification n;
    EXPECT_EQ(n.CharUuid, 0);
    EXPECT_EQ(n.DataLen, 0);
}

TEST(BleTypesTest, BleClientDiscoveryDefaultConstructor) {
    Arcana::Ble::BleClientDiscovery d;
    EXPECT_EQ(d.Rssi, 0);
    EXPECT_EQ(d.Name[0], '\0');
}

TEST(BleTypesTest, ServerClientInfoDefaultConstructor) {
    Arcana::Ble::ServerClientInfo c;
    EXPECT_FALSE(c.Connected);
    EXPECT_EQ(c.ConnId, 0);
    EXPECT_FALSE(c.TempCccdEnabled);
    EXPECT_FALSE(c.HumidCccdEnabled);
    EXPECT_FALSE(c.RspCccdEnabled);
}

// ── ObservableSensor accessor coverage ─────────────────────────────────────

TEST(CommandFactoryTest, ObservableSensorIsRunningAccessor) {
    Arcana::Sensor::ObservableSensor sensor;
    EXPECT_FALSE(sensor.IsRunning());
}

TEST(CommandFactoryTest, CreateSensorFactoryFunction) {
    auto ptr = Arcana::Sensor::CreateSensor();
    EXPECT_NE(ptr.get(), nullptr);
}

// ── Stub-failure paths for BLE commands ───────────────────────────────────

extern "C" esp_err_t g_bt_set_name_result;

TEST(CommandFactoryTest, BleScanReturnsErrorWhenStartScanningFails) {
    // Force BleGap::StartScanning to fail
    Arcana::Ble::BleGap::Instance().test_setScanResult(ESP_FAIL);

    auto factory = makeFactory();
    auto cmd = factory.Create(Cluster::Ble, BleCmd::Scan);
    CommandRequest req;
    req.ClusterId = Cluster::Ble;
    req.Command = BleCmd::Scan;
    req.PayloadLen = 0;  // default duration
    auto rsp = cmd->Execute(req);
    EXPECT_EQ(rsp.Status, kStatusError);

    // Restore default for other tests
    Arcana::Ble::BleGap::Instance().test_setScanResult(ESP_OK);
}

TEST(CommandFactoryTest, SetDeviceNameReturnsErrorWhenStubFails) {
    g_bt_set_name_result = ESP_FAIL;

    auto factory = makeFactory();
    auto cmd = factory.Create(Cluster::Ble, BleCmd::SetDeviceName);
    CommandRequest req;
    req.ClusterId = Cluster::Ble;
    req.Command = BleCmd::SetDeviceName;
    const char* name = "Test";
    req.PayloadLen = strlen(name);
    memcpy(req.Payload, name, req.PayloadLen);
    auto rsp = cmd->Execute(req);
    EXPECT_EQ(rsp.Status, kStatusError);

    g_bt_set_name_result = ESP_OK;
}

// ── Invalid cluster ─────────────────────────────────────────────────────────

TEST(CommandFactoryTest, InvalidClusterReturnsNullptr) {
    auto factory = makeFactory();
    auto cmd = factory.Create(static_cast<Cluster>(0xFF), 0x01);
    EXPECT_EQ(cmd.get(), nullptr);
}
