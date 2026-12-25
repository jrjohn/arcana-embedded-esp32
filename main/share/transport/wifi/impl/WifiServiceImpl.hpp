#pragma once

#include "WifiService.hpp"
#include "esp_event.h"
#include <atomic>

namespace Arcana::Wifi {

class WifiServiceImpl : public WifiService {
public:
    static WifiServiceImpl& getInstance();
    WifiServiceImpl() = default;   // public so host tests get a fresh instance; the app uses getInstance()

    esp_err_t init_HAL() override;
    esp_err_t init() override;
    esp_err_t connect() override;
    void disconnect() override;
    bool isConnected() const override { return mLink.load() == Link::Up; }
    esp_err_t bringUp() override;
    bool reconnectDue(uint32_t nowTicks) override;
    esp_err_t syncNtp(uint32_t timeoutMs = 10000) override;

private:
    enum class Link : uint8_t { Down, Pending, Up };

    static void onLinkEvent(void* arg, esp_event_base_t base, int32_t id, void* data);
    esp_err_t registerLinkEvents();
    esp_err_t reassociate();

    std::atomic<Link> mLink{Link::Down};
    bool mEventsRegistered = false;
    bool mDriverUp = false;     // example_connect() ran: driver + netif exist
    bool mHelperUp = false;     // ... and succeeded: example_disconnect() is legal
    bool mTimeSynced = false;
    uint32_t mDownSince = 0;    // tick of the last poll that saw the link up
};

} // namespace Arcana::Wifi
