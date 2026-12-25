#pragma once

#include "esp_err.h"
#include <cstdint>

namespace Arcana::Wifi {

class WifiService {
public:
    virtual ~WifiService() = default;

    virtual esp_err_t init_HAL() = 0;
    virtual esp_err_t init() = 0;
    virtual esp_err_t connect() = 0;
    virtual void disconnect() = 0;
    virtual bool isConnected() const = 0;

    /// connect() with retries, then SNTP if the clock was never set. Blocks for the
    /// whole retry sequence; returns the last connect() result.
    virtual esp_err_t bringUp() = 0;

    /// Link watchdog, polled from the main loop: true once the link has been down for
    /// a full check interval. The caller answers with bringUp().
    virtual bool reconnectDue(uint32_t nowTicks) = 0;

    /// Sync time via SNTP. Blocks up to timeoutMs.
    virtual esp_err_t syncNtp(uint32_t timeoutMs = 10000) = 0;

protected:
    WifiService() = default;
};

} // namespace Arcana::Wifi
