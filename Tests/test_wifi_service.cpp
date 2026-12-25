// Host tests for the real WifiServiceImpl (join, retry, link loss, reconnect, SNTP) over
// the fake driver in mocks/wifi_fake.h. No radio: association, DHCP and NTP packets are
// verified on hardware only.
#include <gtest/gtest.h>
#include "impl/WifiServiceImpl.hpp"
#include "wifi_fake.h"

using Arcana::Wifi::WifiServiceImpl;
using Join = TestWifiRecorder::Join;

extern bool g_test_vtaskdelay_advances_tick;
extern TickType_t g_test_tick_count;
extern void (*g_test_vtaskdelay_hook)(int);

namespace {
constexpr uint32_t kFiveMin = 5 * 60 * 1000;

struct WifiServiceTest : ::testing::Test {
    WifiServiceImpl svc;
    void SetUp() override {
        g_test_wifi = TestWifiRecorder{};
        g_test_vtaskdelay_advances_tick = true;
        g_test_vtaskdelay_hook = nullptr;
        g_test_tick_count = 1000;
    }
    void TearDown() override {
        g_test_vtaskdelay_hook = nullptr;
        EXPECT_EQ(g_test_wifi.aborts, 0) << "would have aborted (rebooted) on the device";
    }
};
}

TEST_F(WifiServiceTest, FirstJoinConnectsAndSyncsTimeOnce) {
    EXPECT_FALSE(svc.isConnected());
    EXPECT_EQ(svc.bringUp(), ESP_OK);
    EXPECT_TRUE(svc.isConnected());
    EXPECT_EQ(g_test_wifi.helperConnects, 1);
    EXPECT_EQ(g_test_wifi.sntpServer, "pool.ntp.org");
    EXPECT_EQ(g_test_wifi.sntpWaitTicks, 10000u);
    EXPECT_EQ(g_test_tick_count, 1000u) << "no retry delay on the good path";
}

TEST_F(WifiServiceTest, ApMissingAtBootIsRetriedWithoutReinitialisingTheDriver) {
    g_test_wifi.joins = {Join::Rejected, Join::Rejected, Join::Up};
    EXPECT_EQ(svc.bringUp(), ESP_OK);
    EXPECT_TRUE(svc.isConnected());
    EXPECT_EQ(g_test_wifi.helperConnects, 1);
    EXPECT_EQ(g_test_wifi.driverConnects, 2);
    EXPECT_GE(g_test_tick_count, 1000u + 2 * 3000u);
}

TEST_F(WifiServiceTest, GivesUpAfterFiveAttemptsAndSkipsSntp) {
    g_test_wifi.joins.assign(20, Join::Rejected);
    EXPECT_NE(svc.bringUp(), ESP_OK);
    EXPECT_FALSE(svc.isConnected());
    EXPECT_EQ(g_test_wifi.helperConnects + g_test_wifi.driverConnects, 5);
    EXPECT_EQ(g_test_wifi.sntpInits, 0);
}

TEST_F(WifiServiceTest, JoinWithoutAnAddressTimesOutAndIsCancelled) {
    g_test_wifi.joins = {Join::Rejected, Join::Silent};
    EXPECT_NE(svc.connect(), ESP_OK);
    const uint32_t before = g_test_tick_count;
    EXPECT_EQ(svc.connect(), ESP_ERR_TIMEOUT);
    EXPECT_EQ(g_test_tick_count - before, 15000u);
    EXPECT_EQ(g_test_wifi.driverDisconnects, 1);
    EXPECT_FALSE(svc.isConnected());
}

TEST_F(WifiServiceTest, AddressArrivingWhileWaitingCompletesTheJoin) {
    g_test_wifi.joins = {Join::Rejected, Join::Silent};
    svc.connect();
    g_test_vtaskdelay_hook = [](int) { if (g_test_tick_count >= 3000) g_test_wifi.gotIp(); };
    EXPECT_EQ(svc.connect(), ESP_OK);
    EXPECT_TRUE(svc.isConnected());
}

TEST_F(WifiServiceTest, DriverRefusingTheJoinIsReportedNotWaitedFor) {
    g_test_wifi.joins = {Join::Rejected, Join::CallFails};
    svc.connect();
    const uint32_t before = g_test_tick_count;
    EXPECT_EQ(svc.connect(), ESP_ERR_WIFI_CONN);
    EXPECT_EQ(g_test_tick_count, before);
}

TEST_F(WifiServiceTest, LinkLossIsSeenAndRecoveryByTheHelperCancelsTheWatchdog) {
    svc.bringUp();
    g_test_wifi.linkLost();
    EXPECT_FALSE(svc.isConnected());
    EXPECT_FALSE(svc.reconnectDue(g_test_tick_count + kFiveMin - 1));
    g_test_wifi.gotIp();                      // helper's own quick retry got through
    EXPECT_TRUE(svc.isConnected());
    EXPECT_FALSE(svc.reconnectDue(g_test_tick_count + kFiveMin));
}

TEST_F(WifiServiceTest, FiveMinutesDownTriggersReconnectWithoutASecondTimeSync) {
    svc.bringUp();
    ASSERT_EQ(g_test_wifi.sntpWaits, 1);
    uint32_t now = g_test_tick_count + 60 * kFiveMin;   // up for hours
    EXPECT_FALSE(svc.reconnectDue(now));
    g_test_wifi.linkLost();
    g_test_wifi.linkLost();                             // every failed retry repeats the event
    EXPECT_FALSE(svc.reconnectDue(now + kFiveMin - 1));
    EXPECT_TRUE(svc.reconnectDue(now + kFiveMin));
    EXPECT_EQ(svc.bringUp(), ESP_OK);
    EXPECT_TRUE(svc.isConnected());
    EXPECT_EQ(g_test_wifi.driverConnects, 1);
    EXPECT_EQ(g_test_wifi.sntpWaits, 1);
}

TEST_F(WifiServiceTest, FailedReconnectWaitsAnotherFullIntervalAcrossTickWrap) {
    g_test_tick_count = 0xFFFFFFFFu - 20000u;           // 1 kHz tick wraps after 49.7 days
    g_test_wifi.joins.assign(5, Join::Rejected);
    svc.bringUp();
    const uint32_t end = g_test_tick_count;
    EXPECT_FALSE(svc.reconnectDue(end + kFiveMin - 1));
    EXPECT_TRUE(svc.reconnectDue(end + kFiveMin));
}

TEST_F(WifiServiceTest, SntpFailuresAreReportedAndRetriedOnNextBringUp) {
    g_test_wifi.sntpWait = ESP_ERR_TIMEOUT;
    EXPECT_EQ(svc.bringUp(), ESP_OK) << "no NTP answer must not look like no Wi-Fi";
    EXPECT_EQ(svc.syncNtp(500), ESP_ERR_TIMEOUT);
    EXPECT_EQ(g_test_wifi.sntpWaitTicks, 500u);
    g_test_wifi.sntpInit = ESP_ERR_NO_MEM;
    EXPECT_EQ(svc.syncNtp(500), ESP_ERR_NO_MEM);
    EXPECT_EQ(g_test_wifi.sntpWaits, 2);
    g_test_wifi.sntpInit = ESP_ERR_INVALID_STATE;       // client already running
    g_test_wifi.sntpWait = ESP_OK;
    g_test_wifi.linkLost();
    EXPECT_EQ(svc.bringUp(), ESP_OK);
    EXPECT_EQ(g_test_wifi.sntpWaits, 3);
}

TEST_F(WifiServiceTest, EventRegistrationFailureIsReportedBeforeTouchingTheDriver) {
    g_test_wifi.registerResult = ESP_ERR_NO_MEM;
    EXPECT_EQ(svc.connect(), ESP_ERR_NO_MEM);
    EXPECT_EQ(g_test_wifi.helperConnects, 0);
}

TEST_F(WifiServiceTest, DisconnectIsLegalInEveryStateAndAllowsAFreshStart) {
    svc.disconnect();                                   // never connected
    EXPECT_EQ(g_test_wifi.helperDisconnects + g_test_wifi.driverDisconnects, 0);
    g_test_wifi.joins = {Join::Rejected};
    svc.connect();
    svc.disconnect();                                   // helper failed: its teardown would abort
    EXPECT_EQ(g_test_wifi.helperDisconnects, 0);
    EXPECT_EQ(g_test_wifi.driverDisconnects, 1);

    WifiServiceImpl fresh;
    g_test_wifi = TestWifiRecorder{};
    EXPECT_EQ(fresh.connect(), ESP_OK);
    fresh.disconnect();
    EXPECT_FALSE(fresh.isConnected());
    EXPECT_EQ(g_test_wifi.helperDisconnects, 1);
    EXPECT_EQ(fresh.connect(), ESP_OK);
    EXPECT_EQ(g_test_wifi.helperConnects, 2);
}

TEST_F(WifiServiceTest, SingletonAndNoopLifecycle) {
    auto& a = WifiServiceImpl::getInstance();
    EXPECT_EQ(&a, &WifiServiceImpl::getInstance());
    EXPECT_EQ(a.init_HAL(), ESP_OK);
    EXPECT_EQ(a.init(), ESP_OK);
}
