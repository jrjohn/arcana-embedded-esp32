#pragma once

#include "Observable.hpp"
#include "SensorTypes.hpp"
#include "StorageTypes.hpp"
#include "TimerTypes.hpp"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include <cstdint>
#include <cstring>

namespace Arcana::Lcd {

/// Dirty flags for diff-based rendering
enum DirtyFlag : uint8_t {
    DIRTY_SENSOR  = 0x01,
    DIRTY_STORAGE = 0x02,
    DIRTY_TIME    = 0x04,
    DIRTY_ALL     = 0xFF,
};

/// ViewModel output — pure data, no rendering
struct LcdOutput {
    float temperature = 0.0f;
    float humidity = 0.0f;
    uint32_t records = 0;     ///< current day-file (sensor.ats), resets at midnight
    uint64_t lifetime = 0;    ///< grand total across all days (device.ats ch3)
    uint16_t rate = 0;        ///< records/sec
    uint32_t uptimeSec = 0;

    uint8_t dirty = DIRTY_ALL;
};

/// ViewModel effect — happens once: the view takes it and it is gone.
/// A toast over the normal view until `expiry`.
struct LcdEffect {
    static constexpr uint32_t kNever = 0xFFFFFFFF;

    char message[22] = {};    ///< max 21 chars + null
    uint32_t expiry = 0;      ///< tick; kNever = until the next effect, 0 = back to the normal view
};

/**
 * ViewModel: subscribes to Service Observables, transforms data into LcdOutput,
 * and hands toasts to the view as LcdEffect.
 * Pure state transformation — no rendering code.
 */
class MainViewModel {
public:
    struct Input {
        Observable<Sensor::SensorData>* SensorData = nullptr;
        Observable<Storage::StorageStats>* StorageStats = nullptr;
        Observable<Timer::TimerTick>* BaseTimer = nullptr;
    };

    Input input;

    /// Initialize subscriptions. Call after wiring inputs.
    /// renderTask: task to notify when output changes.
    void init(TaskHandle_t renderTask = nullptr) {
        mRenderTask = renderTask;

        if (input.SensorData) {
            input.SensorData->Subscribe([this](const Sensor::SensorData& d) {
                mOutput.temperature = d.Temperature;
                mOutput.humidity = d.Humidity;
                mOutput.dirty |= DIRTY_SENSOR;
                notifyRender();
            });
        }

        if (input.StorageStats) {
            input.StorageStats->Subscribe([this](const Storage::StorageStats& s) {
                mOutput.records = s.recordCount;
                mOutput.lifetime = s.lifetimeRecords;
                mOutput.rate = s.writesPerSec;
                mOutput.dirty |= DIRTY_STORAGE;
                notifyRender();
            });
        }

        if (input.BaseTimer) {
            input.BaseTimer->Subscribe([this](const Timer::TimerTick& t) {
                mOutput.uptimeSec = (uint32_t)(t.Timestamp / 1000000ULL);
                mOutput.dirty |= DIRTY_TIME;
                notifyRender();
            });
        }
    }

    /// Access current output (read by View)
    LcdOutput& output() { return mOutput; }

    /// Show a toast message for durationMs (0 = indefinite)
    void showToast(const char* msg, uint32_t durationMs = 5000) {
        LcdEffect effect;
        strncpy(effect.message, msg, sizeof(effect.message) - 1);
        effect.expiry = (durationMs == 0)
            ? LcdEffect::kNever
            : xTaskGetTickCount() + pdMS_TO_TICKS(durationMs);
        send(effect);
    }

    /// Dismiss current toast
    void dismissToast() {
        send(LcdEffect{});
    }

    /// Take the pending effect (called by View). False if there is none.
    bool takeEffect(LcdEffect& effect) {
        taskENTER_CRITICAL(&mEffectLock);
        const bool pending = mEffectPending;
        if (pending) effect = mEffect;
        mEffectPending = false;
        taskEXIT_CRITICAL(&mEffectLock);
        return pending;
    }

private:
    /// Toasts come from other tasks than the render task. A newer one replaces one not shown yet.
    void send(const LcdEffect& effect) {
        taskENTER_CRITICAL(&mEffectLock);
        mEffect = effect;
        mEffectPending = true;
        taskEXIT_CRITICAL(&mEffectLock);
        notifyRender();
    }

    void notifyRender() {
        if (mRenderTask) {
            xTaskNotifyGive(mRenderTask);
        }
    }

    LcdOutput mOutput;
    LcdEffect mEffect;
    bool mEffectPending = false;
    portMUX_TYPE mEffectLock = portMUX_INITIALIZER_UNLOCKED;
    TaskHandle_t mRenderTask = nullptr;
};

} // namespace Arcana::Lcd
