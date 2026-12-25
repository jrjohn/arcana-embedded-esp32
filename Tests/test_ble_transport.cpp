// Host tests for the real BLE transport (BleService, BleGap, BleGattServer, BleGattClient,
// BleTransportServiceImpl). Events are fed through the callbacks the firmware registers with
// the fake Bluedroid in mocks/bluedroid_fake.h. No radio: advertising range, pairing, MTU
// truncation and coexistence are verified on hardware only.
#include <gtest/gtest.h>
#include <cstring>
#include <vector>
#include "impl/BleTransportServiceImpl.hpp"
#include "bluedroid_fake.h"

using namespace Arcana;
using namespace Arcana::Ble;

namespace {
constexpr esp_gatt_if_t kIf = 3, kClientIf = 4;
constexpr uint16_t kBase = 40;                       // attribute i gets handle kBase + i
constexpr uint16_t H(SensorServiceAttr a) { return kBase + a; }
const uint8_t kPeer[6] = {0x11, 0x22, 0x33, 0x44, 0x55, 0x66};

struct BleTest : ::testing::Test {
    BleTransportService& svc = BleTransportServiceImpl::getInstance();
    BleGattServer& server = BleGattServer::Instance();
    BleGattClient& client = BleGattClient::Instance();
    std::vector<BleConnectionEvent> conns;
    std::vector<BleCommandWriteEvent> cmds;

    void SetUp() override {
        g_test_ble.failCall.clear();
        ASSERT_EQ(svc.init_HAL(), ESP_OK);
        registerTable();
        for (uint16_t c = 0; c < 10; c++) disconnect(c);
        closeRemote();
        clearCalls();
        unsubscribeAll();
        svc.output.ConnectionEvents->Subscribe([this](const BleConnectionEvent& e) { conns.push_back(e); });
        svc.output.CommandWriteEvents->Subscribe([this](const BleCommandWriteEvent& e) { cmds.push_back(e); });
    }
    void TearDown() override { unsubscribeAll(); }       // the singletons outlive the fixture
    void unsubscribeAll() {
        server.ConnectionEvents().Clear();
        server.CommandWriteEvents().Clear();
        client.ConnectionEvents().Clear();
        client.NotificationEvents().Clear();
        BleGap::Instance().ScanResults().Clear();
    }
    static void clearCalls() {
        TestBleRecorder fresh;
        fresh.gap = g_test_ble.gap; fresh.gatts = g_test_ble.gatts; fresh.gattc = g_test_ble.gattc;
        fresh.table = g_test_ble.table; fresh.tableLen = g_test_ble.tableLen;
        g_test_ble = fresh;
    }

    // ── server-side events ──
    static void gatts(esp_gatts_cb_event_t ev, esp_ble_gatts_cb_param_t p) { g_test_ble.gatts(ev, kIf, &p); }
    static void registerTable() {
        esp_ble_gatts_cb_param_t p{};
        gatts(ESP_GATTS_REG_EVT, p);
        uint16_t handles[ATTR_COUNT];
        for (uint16_t i = 0; i < ATTR_COUNT; i++) handles[i] = kBase + i;
        p.add_attr_tab = {};
        p.add_attr_tab.num_handle = ATTR_COUNT;
        p.add_attr_tab.handles = handles;
        gatts(ESP_GATTS_CREAT_ATTR_TAB_EVT, p);
    }
    static void connect(uint16_t id) {
        esp_ble_gatts_cb_param_t p{};
        p.connect.conn_id = id;
        memcpy(p.connect.remote_bda, kPeer, 6);
        gatts(ESP_GATTS_CONNECT_EVT, p);
    }
    static void disconnect(uint16_t id) {
        esp_ble_gatts_cb_param_t p{};
        p.disconnect.conn_id = id;
        memcpy(p.disconnect.remote_bda, kPeer, 6);
        gatts(ESP_GATTS_DISCONNECT_EVT, p);
    }
    static void write(uint16_t id, uint16_t handle, std::vector<uint8_t> v, bool prep = false, bool rsp = true) {
        esp_ble_gatts_cb_param_t p{};
        p.write.conn_id = id;
        p.write.trans_id = 77;
        p.write.handle = handle;
        p.write.is_prep = prep;
        p.write.need_rsp = rsp;
        p.write.len = static_cast<uint16_t>(v.size());
        p.write.value = v.empty() ? nullptr : v.data();
        gatts(ESP_GATTS_WRITE_EVT, p);
    }
    static void subscribe(uint16_t id, SensorServiceAttr cccd, uint8_t v = 1) { write(id, H(cccd), {v, 0}); }
    static esp_gatt_status_t lastStatus() { return g_test_ble.responses.back().status; }

    // ── client-side events ──
    static void gattc(esp_gattc_cb_event_t ev, esp_ble_gattc_cb_param_t p) { g_test_ble.gattc(ev, kClientIf, &p); }
    static void closeRemote() {
        esp_ble_gattc_cb_param_t p{};
        gattc(ESP_GATTC_REG_EVT, p);
        p.close.conn_id = 7;
        gattc(ESP_GATTC_CLOSE_EVT, p);
    }
    void openRemote() {
        client.Connect(kPeer);
        esp_ble_gattc_cb_param_t p{};
        p.open.conn_id = 7;
        gattc(ESP_GATTC_OPEN_EVT, p);
    }
    static void foundService(uint16_t uuid) {
        esp_ble_gattc_cb_param_t p{};
        p.search_res.start_handle = 10;
        p.search_res.end_handle = 30;
        p.search_res.srvc_id.uuid.len = ESP_UUID_LEN_16;
        p.search_res.srvc_id.uuid.uuid.uuid16 = uuid;
        gattc(ESP_GATTC_SEARCH_RES_EVT, p);
    }
    static void searchDone(esp_gatt_status_t st = ESP_GATT_OK) {
        esp_ble_gattc_cb_param_t p{};
        p.search_cmpl.status = st;
        gattc(ESP_GATTC_SEARCH_CMPL_EVT, p);
    }
    static void notifyRegistered(uint16_t handle, esp_gatt_status_t st = ESP_GATT_OK) {
        esp_ble_gattc_cb_param_t p{};
        p.reg_for_notify.status = st;
        p.reg_for_notify.handle = handle;
        gattc(ESP_GATTC_REG_FOR_NOTIFY_EVT, p);
    }
};
}

// ── Bring-up. First, because BleService initialises once per process. ───────────
TEST(BleBringUp, StopsAtTheFirstFailingCallAndCanBeRetried) {
    auto& svc = BleTransportServiceImpl::getInstance();
    EXPECT_NE(svc.start(), ESP_OK) << "start before init_HAL";
    for (const char* call : {"esp_bt_controller_init", "esp_bt_controller_enable", "esp_bluedroid_init",
                             "esp_bluedroid_enable", "esp_ble_gap_register_callback",
                             "esp_ble_gatts_register_callback", "esp_ble_gattc_register_callback",
                             "esp_ble_gatts_app_register", "esp_ble_gattc_app_register",
                             "esp_ble_gap_set_scan_params"}) {
        g_test_ble = TestBleRecorder{};
        g_test_ble.failCall = call;
        EXPECT_NE(svc.init_HAL(), ESP_OK) << call;
        EXPECT_EQ(g_test_ble.calls.back(), call);
    }
    g_test_ble = TestBleRecorder{};
    g_bt_set_name_result = ESP_FAIL;
    EXPECT_NE(svc.init_HAL(), ESP_OK);
    g_bt_set_name_result = ESP_OK;

    // These three are logged, not fatal.
    g_test_ble = TestBleRecorder{};
    g_test_ble.failCall = "esp_ble_gap_config_adv_data";
    EXPECT_EQ(svc.init_HAL(), ESP_OK);
    EXPECT_EQ(g_test_ble.localMtu, 517);
    EXPECT_EQ(g_test_ble.advServiceUuid, (std::vector<uint8_t>{0x1A, 0x18}));
    const size_t calls = g_test_ble.calls.size();
    EXPECT_EQ(svc.init_HAL(), ESP_OK);
    EXPECT_EQ(g_test_ble.calls.size(), calls) << "second init_HAL touches nothing";
}

// ── Contract with devices and apps in the field ────────────────────────────────
TEST_F(BleTest, AttributeTableMatchesThePublishedGattContract) {
    enum { R = ESP_GATT_PERM_READ, W = ESP_GATT_PERM_WRITE };
    struct Row { uint16_t uuid, perm, maxLen; uint8_t autoRsp; std::vector<uint8_t> value; };
    const std::vector<Row> expected = {
        {0x2800, R, 2, 1, {0x1A, 0x18}},
        {0x2803, R, 1, 1, {0x12}}, {0x2A6E, R, 2, 1, {0, 0}}, {0x2902, R | W, 2, 1, {0, 0}},
        {0x2803, R, 1, 1, {0x12}}, {0x2A6F, R, 2, 1, {0, 0}}, {0x2902, R | W, 2, 1, {0, 0}},
        {0x2803, R, 1, 1, {0x02}}, {0xFF01, R, 1, 1, {0}},
        {0x2803, R, 1, 1, {0x08}}, {0xFF10, W, 131, 0, {0}},
        {0x2803, R, 1, 1, {0x10}}, {0xFF11, R, 260, 1, {0}}, {0x2902, R | W, 2, 1, {0, 0}},
    };
    ASSERT_EQ(g_test_ble.tableLen, expected.size());
    for (size_t i = 0; i < expected.size(); i++) {
        const auto& a = g_test_ble.table[i];
        uint16_t uuid;
        memcpy(&uuid, a.att_desc.uuid_p, 2);
        EXPECT_EQ(uuid, expected[i].uuid) << i;
        EXPECT_EQ(a.att_desc.perm, expected[i].perm) << i;
        EXPECT_EQ(a.att_desc.max_length, expected[i].maxLen) << i;
        EXPECT_EQ(a.attr_control.auto_rsp, expected[i].autoRsp) << i;
        EXPECT_EQ(std::vector<uint8_t>(a.att_desc.value, a.att_desc.value + a.att_desc.length), expected[i].value) << i;
    }
}

TEST_F(BleTest, FailedRegistrationOrTableDoesNotStartTheService) {
    esp_ble_gatts_cb_param_t p{};
    p.reg.status = ESP_GATT_ERROR;
    gatts(ESP_GATTS_REG_EVT, p);
    EXPECT_EQ(g_test_ble.count("esp_ble_gatts_create_attr_tab"), 0);

    uint16_t handles[ATTR_COUNT] = {};
    p.add_attr_tab = {};
    p.add_attr_tab.num_handle = ATTR_COUNT - 1;          // stack ran out of handles
    p.add_attr_tab.handles = handles;
    gatts(ESP_GATTS_CREAT_ATTR_TAB_EVT, p);
    EXPECT_EQ(g_test_ble.count("esp_ble_gatts_start_service"), 0);

    g_test_ble.failCall = "esp_ble_gatts_create_attr_tab";
    registerTable();                                     // refused table is only logged
    EXPECT_EQ(g_test_ble.startedService, H(ATTR_SVC));
}

// ── Sensor data → notifications ────────────────────────────────────────────────
TEST_F(BleTest, SensorReadingIsStoredAndNotifiedToSubscribersOnly) {
    Observable<Sensor::SensorData> sensor;
    svc.input.SensorDataEvents = &sensor;
    ASSERT_EQ(svc.init(), ESP_OK);
    connect(1);
    connect(2);
    subscribe(1, ATTR_TEMP_CCCD);
    subscribe(2, ATTR_HUMID_CCCD);

    Sensor::SensorData d{};
    d.Temperature = -5.25f;
    d.Humidity = 60.5f;
    sensor.Notify(d);

    ASSERT_EQ(g_test_ble.attrValues.size(), 2u);
    EXPECT_EQ(g_test_ble.attrValues[0].first, H(ATTR_TEMP_VAL));
    EXPECT_EQ(g_test_ble.attrValues[0].second, (std::vector<uint8_t>{0xF3, 0xFD}));   // -525 LE
    EXPECT_EQ(g_test_ble.attrValues[1].second, (std::vector<uint8_t>{0xA2, 0x17}));   // 6050 LE
    ASSERT_EQ(g_test_ble.sends.size(), 2u);
    EXPECT_EQ(g_test_ble.sends[0].conn, 1);
    EXPECT_EQ(g_test_ble.sends[0].handle, H(ATTR_TEMP_VAL));
    EXPECT_FALSE(g_test_ble.sends[0].confirm);
    EXPECT_EQ(g_test_ble.sends[1].conn, 2);
    EXPECT_EQ(g_test_ble.sends[1].handle, H(ATTR_HUMID_VAL));

    subscribe(1, ATTR_TEMP_CCCD, 0);                     // unsubscribe
    g_test_ble.sends.clear();
    server.UpdateTemperature(100);
    EXPECT_TRUE(g_test_ble.sends.empty());
    svc.input.SensorDataEvents = nullptr;
    EXPECT_EQ(svc.init(), ESP_OK);
}

TEST_F(BleTest, StatusByteIsReadableButNeverNotified) {
    connect(1);
    server.UpdateSensorStatus(2);
    EXPECT_EQ(g_test_ble.attrValues.back().first, H(ATTR_STATUS_VAL));
    EXPECT_TRUE(g_test_ble.sends.empty());
}

TEST_F(BleTest, MalformedOrUnknownClientCccdWritesChangeNothing) {
    connect(1);
    write(1, H(ATTR_TEMP_CCCD), {1});                    // 1 byte instead of 2
    subscribe(9, ATTR_TEMP_CCCD);                        // write from a link we never saw
    write(1, H(ATTR_TEMP_CCCD), {2, 0});                 // indications are not offered
    server.UpdateTemperature(100);
    EXPECT_TRUE(g_test_ble.sends.empty());
}

// ── Command characteristic ─────────────────────────────────────────────────────
TEST_F(BleTest, CommandWriteIsPublishedAndAcknowledged) {
    connect(1);
    write(1, H(ATTR_CMD_VAL), {0xAC, 0xDA, 0x01});
    ASSERT_EQ(cmds.size(), 1u);
    EXPECT_EQ(cmds[0].first, 1);
    EXPECT_EQ(cmds[0].second, (std::vector<uint8_t>{0xAC, 0xDA, 0x01}));
    ASSERT_EQ(g_test_ble.responses.size(), 1u);
    EXPECT_EQ(lastStatus(), ESP_GATT_OK);
    EXPECT_EQ(g_test_ble.responses[0].trans, 77u);
}

TEST_F(BleTest, PreparedAndEmptyCommandWritesAreRejected) {
    connect(1);
    write(1, H(ATTR_CMD_VAL), {0xAC}, /*prep=*/true);
    EXPECT_EQ(lastStatus(), ESP_GATT_REQ_NOT_SUPPORTED);
    write(1, H(ATTR_CMD_VAL), {});
    EXPECT_EQ(lastStatus(), ESP_GATT_INVALID_ATTR_LEN);
    EXPECT_EQ(g_test_ble.responses.size(), 2u);
    write(1, H(ATTR_CMD_VAL), {}, false, /*rsp=*/false); // no answer asked, none sent
    EXPECT_EQ(g_test_ble.responses.size(), 2u);
    EXPECT_TRUE(cmds.empty());
}

TEST_F(BleTest, ResponseGoesOnlyToTheSubscribedRequesterWhole) {
    connect(1);
    connect(2);
    const std::vector<uint8_t> rsp(200, 0x5A);
    server.SendCommandResponse(1, rsp.data(), 200);
    EXPECT_TRUE(g_test_ble.sends.empty()) << "not subscribed";
    subscribe(1, ATTR_RSP_CCCD);
    esp_ble_gatts_cb_param_t p{};
    p.mtu = {1, 23};
    gatts(ESP_GATTS_MTU_EVT, p);
    server.SendCommandResponse(1, rsp.data(), 200);
    server.SendCommandResponse(2, rsp.data(), 200);
    server.SendCommandResponse(9, rsp.data(), 200);
    ASSERT_EQ(g_test_ble.sends.size(), 1u);
    EXPECT_EQ(g_test_ble.sends[0].handle, H(ATTR_RSP_VAL));
    // The transport does not split by MTU; the stack truncates (README "MTU note").
    EXPECT_EQ(g_test_ble.sends[0].value, rsp);
}

// ── Connections ────────────────────────────────────────────────────────────────
TEST_F(BleTest, ConnectReportsPeerAndRequestsConnectionParameters) {
    connect(1);
    ASSERT_EQ(conns.size(), 1u);
    EXPECT_EQ(conns[0].State, ConnectionState::Connected);
    EXPECT_EQ(memcmp(conns[0].RemoteAddr, kPeer, 6), 0);
    EXPECT_EQ(g_test_ble.connParams.min_int, 0x10);
    EXPECT_EQ(g_test_ble.connParams.max_int, 0x20);
    EXPECT_EQ(g_test_ble.connParams.timeout, 400);
}

TEST_F(BleTest, DisconnectDropsSubscriptionsReportsAndAdvertisesAgain) {
    connect(1);
    subscribe(1, ATTR_TEMP_CCCD);
    subscribe(1, ATTR_RSP_CCCD);
    disconnect(1);
    EXPECT_EQ(conns.back().State, ConnectionState::Disconnected);
    EXPECT_EQ(conns.back().ConnId, 1);
    EXPECT_EQ(g_test_ble.count("esp_ble_gap_start_advertising"), 1);
    EXPECT_EQ(server.GetConnectionCount(), 0);

    connect(1);                                          // same id, new client: must opt in again
    const uint8_t b = 1;
    server.SendCommandResponse(1, &b, 1);
    server.UpdateTemperature(1);
    EXPECT_TRUE(g_test_ble.sends.empty());
}

TEST_F(BleTest, ReconnectWithoutADisconnectEventReusesTheSlot) {
    connect(1);
    subscribe(1, ATTR_TEMP_CCCD);
    connect(1);                                          // the disconnect event was lost
    EXPECT_EQ(server.GetConnectionCount(), 1);
    server.UpdateTemperature(1);
    EXPECT_TRUE(g_test_ble.sends.empty()) << "old subscription must not survive";
    disconnect(1);
    EXPECT_EQ(server.GetConnectionCount(), 0);
}

TEST_F(BleTest, FourthClientGetsNoSlotUntilOneLeaves) {
    for (uint16_t c = 1; c <= 4; c++) connect(c);
    EXPECT_EQ(server.GetConnectionCount(), 3);
    subscribe(4, ATTR_TEMP_CCCD);
    server.UpdateTemperature(1);
    EXPECT_TRUE(g_test_ble.sends.empty());
    disconnect(9);                                       // unknown id frees nothing
    EXPECT_EQ(server.GetConnectionCount(), 3);
    disconnect(2);
    connect(5);
    EXPECT_EQ(server.GetConnectionCount(), 3);
}

TEST_F(BleTest, InformationalServerEventsAreIgnored) {
    esp_ble_gatts_cb_param_t p{};
    gatts(ESP_GATTS_START_EVT, p);
    p.conf.status = ESP_GATT_ERROR;
    gatts(ESP_GATTS_CONF_EVT, p);
    gatts(ESP_GATTS_EXEC_WRITE_EVT, p);
    write(1, 0x7777, {1});                               // some other handle: acknowledged only
    EXPECT_EQ(lastStatus(), ESP_GATT_OK);
    EXPECT_TRUE(cmds.empty());
}

// ── GAP ────────────────────────────────────────────────────────────────────────
TEST_F(BleTest, StartAdvertisesAndScansEvenIfOneFailsStopUndoesBoth) {
    EXPECT_EQ(svc.start(), ESP_OK);
    EXPECT_EQ(g_test_ble.count("esp_ble_gap_start_advertising"), 1);
    EXPECT_EQ(g_test_ble.scanSeconds, 30u);
    svc.stop();
    EXPECT_EQ(g_test_ble.count("esp_ble_gap_stop_advertising"), 1);
    EXPECT_EQ(g_test_ble.count("esp_ble_gap_stop_scanning"), 1);

    clearCalls();
    g_test_ble.failCall = "esp_ble_gap_start_advertising";
    EXPECT_EQ(svc.start(), ESP_OK);
    EXPECT_EQ(g_test_ble.count("esp_ble_gap_start_scanning"), 1);
    g_test_ble.failCall = "esp_ble_gap_start_scanning";
    EXPECT_EQ(svc.start(), ESP_OK);
    EXPECT_EQ(&svc.server(), &server);
}

TEST_F(BleTest, ScanResultCarriesAddressRssiAndBoundedName) {
    std::vector<BleClientDiscovery> found;
    BleGap::Instance().ScanResults().Subscribe([&](const BleClientDiscovery& d) { found.push_back(d); });
    esp_ble_gap_cb_param_t p{};
    p.scan_rst.search_evt = ESP_GAP_SEARCH_INQ_RES_EVT;
    memcpy(p.scan_rst.bda, kPeer, 6);
    p.scan_rst.rssi = -70;
    p.scan_rst.ble_adv[0] = 41;                          // 40-char name, buffer holds 31
    p.scan_rst.ble_adv[1] = ESP_BLE_AD_TYPE_NAME_CMPL;
    memset(&p.scan_rst.ble_adv[2], 'n', 40);
    g_test_ble.gap(ESP_GAP_BLE_SCAN_RESULT_EVT, &p);
    memset(p.scan_rst.ble_adv, 0, sizeof p.scan_rst.ble_adv);
    g_test_ble.gap(ESP_GAP_BLE_SCAN_RESULT_EVT, &p);
    p.scan_rst.search_evt = ESP_GAP_SEARCH_INQ_CMPL_EVT;
    g_test_ble.gap(ESP_GAP_BLE_SCAN_RESULT_EVT, &p);
    ASSERT_EQ(found.size(), 2u);
    EXPECT_EQ(found[0].Rssi, -70);
    EXPECT_EQ(strlen(found[0].Name), 31u);
    EXPECT_STREQ(found[1].Name, "");
}

TEST_F(BleTest, GapCompletionEventsNeverStartAnything) {
    for (auto st : {ESP_BT_STATUS_SUCCESS, ESP_BT_STATUS_FAIL}) {
        for (auto ev : {ESP_GAP_BLE_ADV_DATA_SET_COMPLETE_EVT, ESP_GAP_BLE_SCAN_RSP_DATA_SET_COMPLETE_EVT,
                        ESP_GAP_BLE_SCAN_PARAM_SET_COMPLETE_EVT, ESP_GAP_BLE_ADV_START_COMPLETE_EVT,
                        ESP_GAP_BLE_SCAN_START_COMPLETE_EVT, ESP_GAP_BLE_ADV_STOP_COMPLETE_EVT,
                        ESP_GAP_BLE_SCAN_STOP_COMPLETE_EVT, ESP_GAP_BLE_UPDATE_CONN_PARAMS_EVT, ESP_GAP_BLE_KEY_EVT}) {
            esp_ble_gap_cb_param_t p{};
            p.adv_start_cmpl.status = st;
            g_test_ble.gap(ev, &p);
        }
    }
    EXPECT_TRUE(g_test_ble.calls.empty());
}

// ── GATT client. No production caller of Connect() yet: README marks it Experimental. ──
TEST_F(BleTest, ClientDiscoversSubscribesAndDeliversNotifications) {
    std::vector<BleSensorNotification> got;
    client.NotificationEvents().Subscribe([&](const BleSensorNotification& n) { got.push_back(n); });
    g_test_ble.remote = {{12, UUID_CHAR_TEMPERATURE, 13}, {15, UUID_CHAR_HUMIDITY, 16}, {18, 0, 0}};
    openRemote();
    EXPECT_EQ(g_test_ble.count("esp_ble_gattc_send_mtu_req"), 1);
    esp_ble_gattc_cb_param_t p{};
    p.cfg_mtu.status = ESP_GATT_ERROR;                   // refused MTU must not stop discovery
    gattc(ESP_GATTC_CFG_MTU_EVT, p);
    EXPECT_EQ(g_test_ble.count("esp_ble_gattc_search_service"), 1);
    foundService(0x180F);                                // unrelated service
    foundService(UUID_SVC_ENVIRONMENTAL_SENSING);
    searchDone();
    EXPECT_EQ(g_test_ble.notifyRegistrations, (std::vector<uint16_t>{12, 15}));
    notifyRegistered(12);
    notifyRegistered(15);
    notifyRegistered(12, ESP_GATT_ERROR);
    using Writes = std::vector<std::pair<uint16_t, uint16_t>>;
    EXPECT_EQ(g_test_ble.cccdWrites, (Writes{{13, 1}, {16, 1}}));

    uint8_t v[30] = {0xF3, 0xFD};
    for (uint16_t h : {12, 15, 99}) {
        p.notify = {};
        p.notify.handle = h;
        p.notify.value = v;
        p.notify.value_len = h == 99 ? 30 : 2;
        gattc(ESP_GATTC_NOTIFY_EVT, p);
    }
    ASSERT_EQ(got.size(), 3u);
    EXPECT_EQ(got[0].CharUuid, UUID_CHAR_TEMPERATURE);
    EXPECT_EQ(got[1].CharUuid, UUID_CHAR_HUMIDITY);
    EXPECT_EQ(got[2].CharUuid, 0);
    EXPECT_EQ(got[2].DataLen, 20) << "oversize notification is clipped to the buffer";
}

TEST_F(BleTest, ClientLookupFailuresNeverWriteToAGarbageHandle) {
    g_test_ble.remote = {{12, UUID_CHAR_TEMPERATURE, 13}};
    g_test_ble.descrStatus = ESP_GATT_NOT_FOUND;
    openRemote();
    foundService(UUID_SVC_ENVIRONMENTAL_SENSING);
    searchDone();
    notifyRegistered(12);
    EXPECT_TRUE(g_test_ble.cccdWrites.empty());

    closeRemote();
    clearCalls();
    openRemote();
    searchDone();                                        // handles of the old peer are gone
    searchDone(ESP_GATT_ERROR);
    g_test_ble.remote = {{12, UUID_CHAR_TEMPERATURE, 13}};
    g_test_ble.charStatus = ESP_GATT_ERROR;
    foundService(UUID_SVC_ENVIRONMENTAL_SENSING);
    searchDone();
    g_test_ble.remote.clear();
    searchDone();
    EXPECT_TRUE(g_test_ble.notifyRegistrations.empty());
}

TEST_F(BleTest, ClientConnectionStateAndFailures) {
    std::vector<BleConnectionEvent> evts;
    client.ConnectionEvents().Subscribe([&](const BleConnectionEvent& e) { evts.push_back(e); });
    EXPECT_EQ(client.Disconnect(), ESP_ERR_INVALID_STATE);
    esp_ble_gattc_cb_param_t p{};
    p.open.status = ESP_GATT_ERROR;
    gattc(ESP_GATTC_OPEN_EVT, p);
    EXPECT_TRUE(evts.empty());
    p.reg.status = ESP_GATT_ERROR;
    gattc(ESP_GATTC_REG_EVT, p);

    openRemote();
    ASSERT_EQ(evts.size(), 1u);
    EXPECT_EQ(evts[0].Role, BleRole::Client);
    EXPECT_EQ(client.Disconnect(), ESP_OK);
    closeRemote();
    EXPECT_EQ(evts.back().State, ConnectionState::Disconnected);
    EXPECT_EQ(client.Disconnect(), ESP_ERR_INVALID_STATE);

    // Stack calls that fail are logged and leave no pending state behind.
    g_test_ble.remote = {{12, UUID_CHAR_TEMPERATURE, 13}};
    openRemote();
    g_test_ble.failCall = "esp_ble_gattc_search_service";
    p.cfg_mtu.status = ESP_GATT_OK;
    gattc(ESP_GATTC_CFG_MTU_EVT, p);
    foundService(UUID_SVC_ENVIRONMENTAL_SENSING);
    g_test_ble.failCall = "esp_ble_gattc_register_for_notify";
    searchDone();
    g_test_ble.failCall = "esp_ble_gattc_write_char_descr";
    notifyRegistered(12);
    for (auto st : {ESP_GATT_OK, ESP_GATT_ERROR}) {
        p.write.status = st;
        gattc(ESP_GATTC_WRITE_DESCR_EVT, p);
    }
    gattc(ESP_GATTC_CONGEST_EVT, p);
    EXPECT_EQ(client.DiscoveryEvents().GetSubscriberCount(), 0u);
}
