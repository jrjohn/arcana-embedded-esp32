#include <gtest/gtest.h>
#include "MainViewModel.hpp"

using namespace Arcana::Lcd;
using namespace Arcana;

// ── Initial state ───────────────────────────────────────────────────────────

TEST(MainViewModelTest, InitialOutputIsZero) {
    MainViewModel vm;
    auto& out = vm.output();
    EXPECT_FLOAT_EQ(out.temperature, 0.0f);
    EXPECT_FLOAT_EQ(out.humidity, 0.0f);
    EXPECT_EQ(out.records, 0u);
    EXPECT_EQ(out.rate, 0);
    EXPECT_EQ(out.uptimeSec, 0u);
    EXPECT_EQ(out.dirty, DIRTY_ALL);
    LcdEffect effect;
    EXPECT_FALSE(vm.takeEffect(effect));
}

// ── Sensor data subscription ────────────────────────────────────────────────

TEST(MainViewModelTest, SensorDataUpdatesViewModel) {
    Observable<Sensor::SensorData> sensorObs;
    MainViewModel vm;
    vm.input.SensorData = &sensorObs;
    vm.init();

    Sensor::SensorData d;
    d.Temperature = 25.5f;
    d.Humidity = 60.0f;
    sensorObs.Notify(d);

    EXPECT_FLOAT_EQ(vm.output().temperature, 25.5f);
    EXPECT_FLOAT_EQ(vm.output().humidity, 60.0f);
    EXPECT_NE(vm.output().dirty & DIRTY_SENSOR, 0);
}

// ── Storage stats subscription ──────────────────────────────────────────────

TEST(MainViewModelTest, StorageStatsUpdatesViewModel) {
    Observable<Storage::StorageStats> storObs;
    MainViewModel vm;
    vm.input.StorageStats = &storObs;
    vm.init();

    Storage::StorageStats s;
    s.recordCount = 12345;
    s.writesPerSec = 100;
    storObs.Notify(s);

    EXPECT_EQ(vm.output().records, 12345u);
    EXPECT_EQ(vm.output().rate, 100);
    EXPECT_NE(vm.output().dirty & DIRTY_STORAGE, 0);
}

// ── Timer tick subscription ─────────────────────────────────────────────────

TEST(MainViewModelTest, TimerTickConvertsToSeconds) {
    Observable<Timer::TimerTick> timerObs;
    MainViewModel vm;
    vm.input.BaseTimer = &timerObs;
    vm.init();

    Timer::TimerTick t;
    t.Timestamp = 5'000'000;  // 5 seconds in microseconds
    timerObs.Notify(t);

    EXPECT_EQ(vm.output().uptimeSec, 5u);
    EXPECT_NE(vm.output().dirty & DIRTY_TIME, 0);
}

// ── Effect: toast ───────────────────────────────────────────────────────────

extern TickType_t g_test_tick_count;  // defined in mocks/esp_stubs.cpp

TEST(MainViewModelTest, ToastIsHandedOverOnce) {
    MainViewModel vm;
    vm.output().dirty = 0;
    g_test_tick_count = 100;
    vm.showToast("Hello", 5000);
    g_test_tick_count = 0;

    LcdEffect effect;
    ASSERT_TRUE(vm.takeEffect(effect));
    EXPECT_STREQ(effect.message, "Hello");
    EXPECT_EQ(effect.expiry, 100u + pdMS_TO_TICKS(5000));
    EXPECT_FALSE(vm.takeEffect(effect));
    EXPECT_EQ(vm.output().dirty, 0);  // no change of the state
}

TEST(MainViewModelTest, NewerToastReplacesOneNotShownYet) {
    MainViewModel vm;
    vm.showToast("1/3", 0);
    vm.showToast("2/3", 0);
    LcdEffect effect;
    ASSERT_TRUE(vm.takeEffect(effect));
    EXPECT_STREQ(effect.message, "2/3");
    EXPECT_EQ(effect.expiry, LcdEffect::kNever);
    EXPECT_FALSE(vm.takeEffect(effect));
}

TEST(MainViewModelTest, ShowToastTruncatesLongMessage) {
    MainViewModel vm;
    vm.showToast("This is a really long toast message that exceeds the buffer", 1000);
    LcdEffect effect;
    ASSERT_TRUE(vm.takeEffect(effect));
    EXPECT_STREQ(effect.message, "This is a really long");
}

TEST(MainViewModelTest, DismissToastSendsTheNormalView) {
    MainViewModel vm;
    vm.dismissToast();
    LcdEffect effect;
    ASSERT_TRUE(vm.takeEffect(effect));
    EXPECT_EQ(effect.expiry, 0u);
}

// ── Multiple subscriptions interaction ──────────────────────────────────────

TEST(MainViewModelTest, AllInputsCombineDirtyFlags) {
    Observable<Sensor::SensorData> sensorObs;
    Observable<Storage::StorageStats> storObs;
    Observable<Timer::TimerTick> timerObs;
    MainViewModel vm;
    vm.input.SensorData = &sensorObs;
    vm.input.StorageStats = &storObs;
    vm.input.BaseTimer = &timerObs;
    vm.init();

    sensorObs.Notify(Sensor::SensorData{});
    storObs.Notify(Storage::StorageStats{});
    timerObs.Notify(Timer::TimerTick{});

    auto& out = vm.output();
    EXPECT_NE(out.dirty & DIRTY_SENSOR, 0);
    EXPECT_NE(out.dirty & DIRTY_STORAGE, 0);
    EXPECT_NE(out.dirty & DIRTY_TIME, 0);
}

TEST(MainViewModelTest, NoInputWiringIsSafe) {
    MainViewModel vm;
    // input.SensorData/StorageStats/BaseTimer all nullptr
    vm.init();  // should not crash
    SUCCEED();
}

// ── notifyRender path: init() with non-null render task ───────────────────

TEST(MainViewModelTest, NotifyRenderHitsXTaskNotifyGiveWhenTaskSet) {
    Observable<Sensor::SensorData> sensorObs;
    MainViewModel vm;
    vm.input.SensorData = &sensorObs;
    // Provide a non-null fake task handle so notifyRender() reaches
    // xTaskNotifyGive (covered by esp_stubs).
    vm.init(reinterpret_cast<TaskHandle_t>(0xDEADBEEF));

    Sensor::SensorData d;
    d.Temperature = 22.0f;
    sensorObs.Notify(d);
    SUCCEED();
}

// ── DirtyFlag enum ──────────────────────────────────────────────────────────

TEST(MainViewModelTest, DirtyFlagValuesAreUnique) {
    EXPECT_EQ(int(DIRTY_SENSOR),  0x01);
    EXPECT_EQ(int(DIRTY_STORAGE), 0x02);
    EXPECT_EQ(int(DIRTY_TIME),    0x04);
    EXPECT_EQ(int(DIRTY_ALL),     0xFF);
}
