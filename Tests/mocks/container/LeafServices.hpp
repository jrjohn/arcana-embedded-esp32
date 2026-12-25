#pragma once
// Stand-ins for the services test_app_container does not exercise (sensor chip, LED, LCD,
// SD benchmark, registration, upload, OTA, diagnostics, board driver). They shadow the
// "impl/XServiceImpl.hpp" headers so the real AppContainer.cpp links on the host around
// the real BLE, Wi-Fi, MQTT, command, timer and freeze-guard services.
#include <vector>
#include "DiagnosticService.hpp"
#include "DriverService.hpp"
#include "HttpUploadService.hpp"
#include "LcdService.hpp"
#include "LedService.hpp"
#include "OtaService.hpp"
#include "RegistrationService.hpp"
#include "SdBenchmarkService.hpp"
#include "SensorService.hpp"

#define LEAF_LIFECYCLE()                          \
    esp_err_t init_HAL() override { return ESP_OK; } \
    esp_err_t init() override { return ESP_OK; }     \
    esp_err_t start() override { return ESP_OK; }    \
    void stop() override {}

namespace Arcana {
namespace Sensor {
struct SensorServiceImpl : SensorService {
    Observable<SensorData> data;          // synchronous: Notify() runs the subscribers
    Observable<SensorError> errors;
    SensorServiceImpl() { output.DataEvents = &data; output.ErrorEvents = &errors; }
    static SensorService& getInstance() { static SensorServiceImpl s; return s; }
    LEAF_LIFECYCLE()
};
}
namespace Led {
struct LedServiceImpl : LedService {
    static LedService& getInstance() { static LedServiceImpl s; return s; }
    LEAF_LIFECYCLE()
};
}
namespace Lcd {
struct LcdServiceImpl : LcdService {
    Ssd1306 oled{0, 0};
    static LcdService& getInstance() { static LcdServiceImpl s; return s; }
    LEAF_LIFECYCLE()
    Ssd1306& getDisplay() override { return oled; }
};
}
namespace Diagnostic {
struct DiagnosticServiceImpl : DiagnosticService {
    static DiagnosticService& getInstance() { static DiagnosticServiceImpl s; return s; }
    LEAF_LIFECYCLE()
    void logBootMemory() override {}
};
}
namespace Driver {
struct DriverServiceImpl : DriverService {
    static DriverService& getInstance() { static DriverServiceImpl s; return s; }
    LEAF_LIFECYCLE()
    bool hasExpander() const override { return false; }
    esp_err_t expanderPinMode(uint16_t, bool) override { return ESP_FAIL; }
    esp_err_t expanderPinWrite(uint16_t, bool) override { return ESP_FAIL; }
    esp_err_t expanderRead(uint16_t&) override { return ESP_FAIL; }
};
}
namespace SdBench {
struct SdBenchmarkServiceImpl : SdBenchmarkService {
    static SdBenchmarkServiceImpl& getInstance() { static SdBenchmarkServiceImpl s; return s; }
    SdBenchmarkResult runBenchmark(uint32_t) override { return {}; }
};
}
namespace Registration {
struct RegistrationServiceImpl : RegistrationService {
    Credentials creds;
    static RegistrationServiceImpl& getInstance() { static RegistrationServiceImpl s; return s; }
    bool isRegistered() const override { return false; }
    const Credentials& credentials() const override { return creds; }
    bool doRegistration() override { return false; }
    bool loadCredentials() override { return false; }
    bool refreshToken() override { return false; }
    const char* deviceId() const override { return "HOST"; }
};
}
namespace Upload {
struct HttpUploadServiceImpl : HttpUploadService {
    UploadProgress prog;
    static HttpUploadServiceImpl& getInstance() { static HttpUploadServiceImpl s; return s; }
    void setProgressCallback(UploadProgressCallback, void*) override {}
    uint8_t uploadPendingFiles() override { return 0; }
    bool uploadFile(const char*, const char*, const char*) override { return false; }
    const UploadProgress& progress() const override { return prog; }
};
}
struct OtaServiceImpl : OtaService {
    static OtaServiceImpl& getInstance() { static OtaServiceImpl s; return s; }
    bool startUpdate(const char*, uint16_t, const char*, uint32_t, uint32_t) override { return false; }
    uint8_t getProgress() const override { return 0; }
    bool isActive() const override { return false; }
};
} // namespace Arcana
