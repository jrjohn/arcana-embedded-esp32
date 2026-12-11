// Host tests for the real IoServiceImpl key state machine (classic ESP32
// board: button A = GPIO5, button B = GPIO36, both active-LOW). The service's
// own poll task body is run via the task entry captured from xTaskCreate; the
// vTaskDelay stub feeds per-poll GPIO levels and escapes the for(;;) loop.
#include <gtest/gtest.h>
#include <setjmp.h>
#include <functional>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "driver/gpio.h"
#include "impl/IoServiceImpl.hpp"
#include "BoardConfig.hpp"

int g_test_gpio_level[64];
int g_test_gpio_config_calls = 0;
uint64_t g_test_gpio_pullup_mask = 0;

extern TaskFunction_t g_test_last_task_fn;
extern void* g_test_last_task_arg;
extern BaseType_t g_test_xtaskcreate_result;
extern sigjmp_buf g_test_vtaskdelay_escape_buf;
extern int g_test_vtaskdelay_escape_after;
extern int g_test_vtaskdelay_calls;
extern void (*g_test_vtaskdelay_hook)(int call);
extern TickType_t g_test_tick_count;

using Arcana::Io::IoServiceImpl;

namespace {
// Per-poll level script. Call 1 is the 2 s boot-settle delay; each later call
// is one 10 ms poll, and the levels set here are what that poll reads.
std::function<void(int)> g_script;
void hook(int call) {
    for (int& l : g_test_gpio_level) l = 1;  // released
    if (g_script) g_script(call);
}

struct IoFixture : ::testing::Test {
    IoServiceImpl& io = IoServiceImpl::getInstance();
    void SetUp() override {
        g_test_tick_count = 100000;           // well past any earlier cooldown
        io.disarmCancel();                    // resets flags; cooldown = tick+5000
        g_test_tick_count = 200000;
        io.clearFormatRequest();
        g_script = nullptr;
        g_test_vtaskdelay_hook = hook;
        g_test_xtaskcreate_result = pdPASS;
    }
    void TearDown() override {
        g_test_vtaskdelay_hook = nullptr;
        g_test_vtaskdelay_escape_after = -1;
    }
    // Run the service task body for `polls` polls with the given level script.
    void run(int polls, std::function<void(int)> script) {
        g_script = std::move(script);
        ASSERT_EQ(io.start(), ESP_OK);
        TaskFunction_t fn = g_test_last_task_fn;
        void* arg = g_test_last_task_arg;
        ASSERT_EQ(arg, &io);
        g_test_vtaskdelay_calls = 0;
        g_test_vtaskdelay_escape_after = polls + 1;
        if (sigsetjmp(g_test_vtaskdelay_escape_buf, 1) == 0) {
            fn(arg);
            FAIL() << "task loop returned";
        }
        g_test_vtaskdelay_escape_after = -1;
    }
    static auto press(int gpio, int from, int to) {
        return [=](int call) { if (call >= from && call <= to) g_test_gpio_level[gpio] = 0; };
    }
};
} // namespace

TEST_F(IoFixture, InitHalConfiguresBothKeysWithBoardPullups) {
    g_test_gpio_config_calls = 0;
    g_test_gpio_pullup_mask = 0;
    EXPECT_EQ(io.init_HAL(), ESP_OK);
    EXPECT_EQ(io.init(), ESP_OK);
    EXPECT_EQ(g_test_gpio_config_calls, 2);
    EXPECT_TRUE(g_test_gpio_pullup_mask & (1ULL << BOARD_BUTTON_A_GPIO));
    EXPECT_FALSE(g_test_gpio_pullup_mask & (1ULL << BOARD_BUTTON_B_GPIO));  // GPIO36: no internal pull-up
}

TEST_F(IoFixture, StartReportsTaskCreateFailure) {
    g_test_xtaskcreate_result = pdFAIL;
    EXPECT_EQ(io.start(), ESP_ERR_NO_MEM);
}

TEST_F(IoFixture, ButtonAPressReleaseRequestsUpload) {
    run(20, press(BOARD_BUTTON_A_GPIO, 2, 8));
    EXPECT_TRUE(io.isUploadRequested());
    EXPECT_FALSE(io.isCancelRequested());
    io.clearUploadRequest();
    EXPECT_FALSE(io.isUploadRequested());
}

TEST_F(IoFixture, ButtonABounceShorterThanDebounceIsIgnored) {
    run(20, press(BOARD_BUTTON_A_GPIO, 2, 3));  // 2 samples < 3-sample debounce
    EXPECT_FALSE(io.isUploadRequested());
}

TEST_F(IoFixture, ButtonAHeldWithoutReleaseDoesNothingYet) {
    run(20, press(BOARD_BUTTON_A_GPIO, 2, 100));
    EXPECT_FALSE(io.isUploadRequested());
}

TEST_F(IoFixture, ButtonADuringUploadRequestsCancel) {
    io.armCancel();
    run(20, press(BOARD_BUTTON_A_GPIO, 2, 8));
    EXPECT_TRUE(io.isCancelRequested());
    EXPECT_FALSE(io.isUploadRequested());
    io.clearCancelRequest();
    EXPECT_FALSE(io.isCancelRequested());
}

TEST_F(IoFixture, DisarmStartsFiveSecondCooldown) {
    io.disarmCancel();                         // cooldown until tick + 5000
    run(20, press(BOARD_BUTTON_A_GPIO, 2, 8)); // tick does not advance
    EXPECT_FALSE(io.isUploadRequested());
    g_test_tick_count += 5000;
    run(20, press(BOARD_BUTTON_A_GPIO, 2, 8));
    EXPECT_TRUE(io.isUploadRequested());
}

TEST_F(IoFixture, ButtonBHeldTwoSecondsRequestsFormat) {
    run(230, press(BOARD_BUTTON_B_GPIO, 2, 1000));
    EXPECT_TRUE(io.isFormatRequested());
    io.clearFormatRequest();
    EXPECT_FALSE(io.isFormatRequested());
}

TEST_F(IoFixture, ButtonBShortHoldDoesNotFormat) {
    run(230, [](int call) {
        if (call >= 2 && call <= 150) g_test_gpio_level[BOARD_BUTTON_B_GPIO] = 0;  // 1.5 s
    });
    EXPECT_FALSE(io.isFormatRequested());
}
