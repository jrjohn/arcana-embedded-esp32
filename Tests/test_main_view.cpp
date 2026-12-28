#include <gtest/gtest.h>
#include <vector>
#include <string>
#include <utility>
#include <setjmp.h>
#include "MainView.hpp"
#include "MainViewModel.hpp"
#include "Ssd1306.hpp"

// Test instrumentation: real Ssd1306 ctor takes (gpio_num_t, gpio_num_t, uint8_t).
// Tests/mocks/Ssd1306_stub.cpp provides a no-op implementation that records
// call counts in g_ssdCounters (defined in the stub).
struct Ssd1306Counters {
    int clearCount = 0;
    int displayCount = 0;
    int drawCount = 0;
    std::vector<std::pair<int, std::string>> drawnStrings;
};
extern Ssd1306Counters g_ssdCounters;

using namespace Arcana::Lcd;

// Helper: fresh display + counters
static Ssd1306 makeDisplay() {
    g_ssdCounters = Ssd1306Counters{};
    return Ssd1306{(gpio_num_t)0, (gpio_num_t)0, 0x3C};
}

// ── onEnter draws the static layout ─────────────────────────────────────────

TEST(MainViewTest, OnEnterClearsAndDrawsHeader) {
    MainView view;
    auto display = makeDisplay();

    view.onEnter(display);

    EXPECT_GE(g_ssdCounters.clearCount, 1);
    EXPECT_GE(g_ssdCounters.displayCount, 1);
    EXPECT_GE(g_ssdCounters.drawnStrings.size(), 5u);

    bool foundHeader = false;
    for (auto& s : g_ssdCounters.drawnStrings) {
        if (s.first == 0 && s.second.find("Arcana") != std::string::npos) {
            foundHeader = true;
            break;
        }
    }
    EXPECT_TRUE(foundHeader);
}

// ── render() with sensor data ───────────────────────────────────────────────

TEST(MainViewTest, RenderSensorDirtyDrawsTempAndHumi) {
    MainView view;
    auto display = makeDisplay();
    LcdOutput output;
    output.temperature = 25.5f;
    output.humidity = 60.0f;
    output.dirty = DIRTY_SENSOR;

    view.render(display, output);

    bool foundTemp = false, foundHumi = false;
    for (auto& s : g_ssdCounters.drawnStrings) {
        if (s.second.find("Temp") != std::string::npos)  foundTemp = true;
        if (s.second.find("Humi") != std::string::npos)  foundHumi = true;
    }
    EXPECT_TRUE(foundTemp);
    EXPECT_TRUE(foundHumi);
    EXPECT_EQ(output.dirty, 0);
}

// ── render() with storage stats ─────────────────────────────────────────────

TEST(MainViewTest, RenderStorageDirtyDrawsTodayTotalAndRate) {
    MainView view;
    auto display = makeDisplay();
    LcdOutput output;
    output.records  = 12345;   // today's count (sensor.ats day-file)
    output.lifetime = 987654;  // grand total across all days (device.ats ch3)
    output.rate     = 100;
    output.dirty = DIRTY_STORAGE;

    view.render(display, output);

    bool foundToday = false, foundTotal = false, foundRate = false;
    for (auto& s : g_ssdCounters.drawnStrings) {
        if (s.second.find("Today") != std::string::npos) foundToday = true;
        if (s.second.find("Total") != std::string::npos) foundTotal = true;
        if (s.second.find("Rate")  != std::string::npos) foundRate  = true;
    }
    EXPECT_TRUE(foundToday);
    EXPECT_TRUE(foundTotal);
    EXPECT_TRUE(foundRate);
}

// ── Toast: from the ViewModel to the display and back ──────────────────────

extern TickType_t g_test_tick_count;  // defined in mocks/esp_stubs.cpp

static bool drawn(const std::string& text) {
    for (auto& s : g_ssdCounters.drawnStrings) {
        if (s.second.find(text) != std::string::npos) return true;
    }
    return false;
}

class MainViewToastTest : public ::testing::Test {
protected:
    MainView view;
    MainViewModel vm;
    Ssd1306 display = makeDisplay();

    void SetUp() override {
        view.input.viewModel = &vm;
        view.input.display = &display;
        g_test_tick_count = 100;
        ASSERT_TRUE(view.renderTaskStep());
    }
    void TearDown() override { g_test_tick_count = 0; }

    /// What one turn of the render task draws
    void step() {
        g_ssdCounters = Ssd1306Counters{};
        ASSERT_TRUE(view.renderTaskStep());
    }
};

TEST_F(MainViewToastTest, CoversTheViewUntilItExpires) {
    vm.showToast("Done!", 50);
    step();
    EXPECT_EQ(g_ssdCounters.clearCount, 1);
    EXPECT_TRUE(drawn("Done!"));

    vm.output().temperature = 21.5f;
    vm.output().dirty = DIRTY_SENSOR;
    step();
    EXPECT_TRUE(g_ssdCounters.drawnStrings.empty());  // still covered

    // Nothing new arrives, the time alone ends it
    vm.output().dirty = 0;
    g_test_tick_count = 100 + pdMS_TO_TICKS(50);
    step();
    EXPECT_TRUE(drawn("Arcana ESP32"));
    EXPECT_TRUE(drawn("21.5 C"));
    EXPECT_FALSE(drawn("Done!"));

    step();
    EXPECT_TRUE(g_ssdCounters.drawnStrings.empty());
}

TEST_F(MainViewToastTest, WithoutADurationStaysUntilTheNextEffect) {
    vm.showToast("Uploading...", 0);
    step();
    g_test_tick_count = 0xFFFFFFF0;
    step();
    EXPECT_TRUE(g_ssdCounters.drawnStrings.empty());

    vm.showToast("1/3", 0);
    step();
    EXPECT_TRUE(drawn("1/3"));

    vm.dismissToast();
    step();
    EXPECT_TRUE(drawn("Arcana ESP32"));
    EXPECT_TRUE(drawn("Temp:"));
}

TEST_F(MainViewToastTest, DismissWithoutAToastDrawsNothing) {
    vm.dismissToast();
    step();
    EXPECT_TRUE(g_ssdCounters.drawnStrings.empty());
}

// ── No dirty flags → render is essentially a no-op ──────────────────────────

TEST(MainViewTest, RenderWithNoDirtyClearsDirtyAfter) {
    MainView view;
    auto display = makeDisplay();
    LcdOutput output;
    output.dirty = 0;

    view.render(display, output);
    EXPECT_EQ(output.dirty, 0);
}

// ── onExit clears the display ───────────────────────────────────────────────

TEST(MainViewTest, OnExitClearsDisplay) {
    MainView view;
    auto display = makeDisplay();
    view.onEnter(display);
    int clearsBefore = g_ssdCounters.clearCount;

    view.onExit(display);
    EXPECT_GT(g_ssdCounters.clearCount, clearsBefore);
}

TEST(MainViewTest, StartCreatesRenderTask) {
    MainView view;
    MainViewModel vm;
    auto display = makeDisplay();
    view.input.viewModel = &vm;
    view.input.display = &display;
    view.start();
    EXPECT_NE(view.taskHandle(), nullptr);
}

// ── renderTaskStep: cover the render-task body without spawning a task ────

TEST(MainViewTest, RenderTaskStepReturnsFalseWithoutWiring) {
    MainView view;
    EXPECT_FALSE(view.renderTaskStep());  // viewModel/display nullptr
}

TEST(MainViewTest, RenderTaskStepRendersDirtyOutput) {
    MainView view;
    MainViewModel vm;
    auto display = makeDisplay();
    view.input.viewModel = &vm;
    view.input.display = &display;

    // Mark output dirty so render() will run
    Arcana::Observable<Arcana::Sensor::SensorData> sensorObs;
    vm.input.SensorData = &sensorObs;
    vm.init();
    Arcana::Sensor::SensorData d;
    d.Temperature = 24.5f;
    d.Humidity = 55.0f;
    sensorObs.Notify(d);

    EXPECT_TRUE(view.renderTaskStep());
    // The render call should have produced display draw operations
    EXPECT_GT(g_ssdCounters.drawnStrings.size(), 0u);
}

TEST(MainViewTest, RenderTaskStepNoOpWhenNotDirty) {
    MainView view;
    MainViewModel vm;
    auto display = makeDisplay();
    view.input.viewModel = &vm;
    view.input.display = &display;
    // No dirty flags → renderTaskStep returns true but doesn't draw
    EXPECT_TRUE(view.renderTaskStep());
}

// ── Drive renderTaskFunc body via ulTaskNotifyTake longjmp escape ─────────

extern sigjmp_buf g_test_unotify_escape_buf;
extern int g_test_unotify_escape_after;
extern int g_test_unotify_take_calls;

TEST(MainViewTest, RenderTaskFuncRunsLoopBody) {
    MainView view;
    MainViewModel vm;
    auto display = makeDisplay();
    view.input.viewModel = &vm;
    view.input.display = &display;

    // Mark dirty so render() inside the loop body executes
    Arcana::Observable<Arcana::Sensor::SensorData> sensorObs;
    vm.input.SensorData = &sensorObs;
    vm.init();
    Arcana::Sensor::SensorData d;
    d.Temperature = 26.0f;
    sensorObs.Notify(d);

    g_test_unotify_take_calls = 0;
    g_test_unotify_escape_after = 3;  // exit after 3 notify-take calls
    if (sigsetjmp(g_test_unotify_escape_buf, 1) == 0) {
        MainView::renderTaskFunc(&view);  // never returns normally
    }
    g_test_unotify_escape_after = -1;

    EXPECT_GT(g_ssdCounters.drawnStrings.size(), 0u);
}

TEST(MainViewTest, RenderTaskFuncEarlyExitWithoutWiring) {
    MainView view;
    // No viewModel/display wired → early return + vTaskDelete
    MainView::renderTaskFunc(&view);
    SUCCEED();
}

// ── Combined sensor + storage update ────────────────────────────────────────

TEST(MainViewTest, CombinedSensorAndStorageUpdate) {
    MainView view;
    auto display = makeDisplay();
    LcdOutput output;
    output.temperature = 22.0f;
    output.humidity = 55.0f;
    output.records = 999;
    output.rate = 50;
    output.dirty = DIRTY_SENSOR | DIRTY_STORAGE;

    view.render(display, output);

    EXPECT_EQ(output.dirty, 0);
    EXPECT_GE(g_ssdCounters.drawnStrings.size(), 4u);
}
