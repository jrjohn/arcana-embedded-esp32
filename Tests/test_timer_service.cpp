// Host tests for the real TimerServiceImpl: one esp_timer at the fast rate,
// BaseTimer derived by a counter divider (README "Dual-rate TimerService").
#include <gtest/gtest.h>
#include "TimerService.hpp"
#include "impl/TimerServiceImpl.hpp"
#include "esp_timer.h"

extern esp_timer_cb_t g_test_esp_timer_cb;
extern void* g_test_esp_timer_arg;
extern uint64_t g_test_esp_timer_period_us;
extern esp_err_t g_test_esp_timer_create_result;

using namespace Arcana::Timer;

namespace {
struct Counts { int fast = 0; int base = 0; };

void drain(TimerService& t) {
    while (t.output.FastTimer->ProcessOneAsyncEvent()) {}
    while (t.output.BaseTimer->ProcessOneAsyncEvent()) {}
}
} // namespace

TEST(TimerServiceTest, SingleEspTimerDrivesFastAndDividedBaseTimer) {
    TimerService& t = TimerServiceImpl::getInstance();
    ASSERT_EQ(t.init_HAL(), ESP_OK);
    ASSERT_EQ(t.init(), ESP_OK);
    ASSERT_EQ(t.start(), ESP_OK);
    ASSERT_NE(g_test_esp_timer_cb, nullptr);
    EXPECT_EQ(g_test_esp_timer_period_us, CONFIG_TIMER_FAST_INTERVAL_MS * 1000ULL);

    Counts c;
    t.output.FastTimer->Subscribe([&](const TimerTick&) { c.fast++; });
    t.output.BaseTimer->Subscribe([&](const TimerTick&) { c.base++; });

    const int divider = CONFIG_TIMER_BASE_INTERVAL_MS / CONFIG_TIMER_FAST_INTERVAL_MS;
    for (int i = 0; i < 2 * divider + 1; i++) {
        g_test_esp_timer_cb(g_test_esp_timer_arg);
        drain(t);
    }
    EXPECT_EQ(c.fast, 2 * divider + 1);
    EXPECT_EQ(c.base, 2);

    // start() restarts the divider phase.
    ASSERT_EQ(t.start(), ESP_OK);
    for (int i = 0; i < divider - 1; i++) { g_test_esp_timer_cb(g_test_esp_timer_arg); drain(t); }
    EXPECT_EQ(c.base, 2);
    g_test_esp_timer_cb(g_test_esp_timer_arg);
    drain(t);
    EXPECT_EQ(c.base, 3);
    t.stop();
    t.output.FastTimer->Clear();
    t.output.BaseTimer->Clear();
}

TEST(TimerServiceTest, InitHalPropagatesTimerCreateFailure) {
    g_test_esp_timer_create_result = ESP_FAIL;
    EXPECT_EQ(TimerServiceImpl::getInstance().init_HAL(), ESP_FAIL);
    g_test_esp_timer_create_result = ESP_OK;
}
