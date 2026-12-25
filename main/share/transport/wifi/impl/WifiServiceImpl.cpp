#include "impl/WifiServiceImpl.hpp"
#include "protocol_examples_common.h"
#include "esp_log.h"
#include "esp_netif_sntp.h"
#include "esp_wifi.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include <ctime>

static const char* TAG = "WifiService";

namespace Arcana::Wifi {

static constexpr int      kConnectAttempts = 5;
static constexpr uint32_t kRetryDelayMs    = 3000;
static constexpr uint32_t kSntpTimeoutMs   = 10000;
static constexpr uint32_t kDownIntervalMs  = 5 * 60 * 1000;
static constexpr uint32_t kJoinTimeoutMs   = 15000;
static constexpr uint32_t kJoinPollMs      = 100;

WifiServiceImpl& WifiServiceImpl::getInstance() {
    static WifiServiceImpl sInstance;
    return sInstance;
}

esp_err_t WifiServiceImpl::init_HAL() {
    // WiFi is initialized by esp_netif_init() + esp_event_loop in app_main
    return ESP_OK;
}

esp_err_t WifiServiceImpl::init() {
    return ESP_OK;
}

void WifiServiceImpl::onLinkEvent(void* arg, esp_event_base_t base, int32_t id, void*) {
    auto* self = static_cast<WifiServiceImpl*>(arg);
    if (base == IP_EVENT && id == IP_EVENT_STA_GOT_IP) {
        self->mLink.store(Link::Up);
    } else if (base == WIFI_EVENT && id == WIFI_EVENT_STA_DISCONNECTED) {
        self->mLink.store(Link::Down);
    }
}

esp_err_t WifiServiceImpl::registerLinkEvents() {
    if (mEventsRegistered) return ESP_OK;
    esp_err_t ret = esp_event_handler_register(IP_EVENT, IP_EVENT_STA_GOT_IP, &onLinkEvent, this);
    if (ret == ESP_OK) {
        ret = esp_event_handler_register(WIFI_EVENT, WIFI_EVENT_STA_DISCONNECTED, &onLinkEvent, this);
    }
    mEventsRegistered = (ret == ESP_OK);
    return ret;
}

// Join again on the driver that is already running. example_connect() must not be
// called a second time: it repeats esp_wifi_init() under ESP_ERROR_CHECK and aborts.
esp_err_t WifiServiceImpl::reassociate() {
    mLink.store(Link::Pending);
    esp_err_t ret = esp_wifi_connect();
    if (ret != ESP_OK) {
        mLink.store(Link::Down);
        return ret;
    }
    for (uint32_t waited = 0; waited < kJoinTimeoutMs && mLink.load() == Link::Pending;
         waited += kJoinPollMs) {
        vTaskDelay(pdMS_TO_TICKS(kJoinPollMs));
    }
    if (mLink.load() == Link::Up) return ESP_OK;
    if (mLink.load() == Link::Pending) {   // associated but no address, or no answer
        esp_wifi_disconnect();
        mLink.store(Link::Down);
        return ESP_ERR_TIMEOUT;
    }
    return ESP_FAIL;
}

esp_err_t WifiServiceImpl::connect() {
    ESP_LOGI(TAG, "Connecting to WiFi...");
#if CONFIG_EXAMPLE_CONNECT_WIFI
    esp_err_t ret = registerLinkEvents();
    if (ret == ESP_OK) {
        if (mDriverUp) {
            ret = reassociate();
        } else {
            mDriverUp = true;
            ret = example_connect();
            mHelperUp = (ret == ESP_OK);
        }
    }
#else   // Ethernet/PPP/Thread builds: no station link to track
    esp_err_t ret = example_connect();
    mHelperUp = (ret == ESP_OK);
    if (ret == ESP_OK) mLink.store(Link::Up);
#endif
    if (ret == ESP_OK) {
        ESP_LOGI(TAG, "WiFi connected");
    } else {
        ESP_LOGE(TAG, "WiFi connect failed: %s", esp_err_to_name(ret));
    }
    return ret;
}

esp_err_t WifiServiceImpl::bringUp() {
    esp_err_t ret = ESP_FAIL;
    for (int attempt = 1; attempt <= kConnectAttempts; attempt++) {
        if (attempt > 1) vTaskDelay(pdMS_TO_TICKS(kRetryDelayMs));
        ret = connect();
        if (ret == ESP_OK) break;
        ESP_LOGW(TAG, "WiFi connect attempt %d/%d failed (%s)",
                 attempt, kConnectAttempts, esp_err_to_name(ret));
    }
    mDownSince = xTaskGetTickCount();
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "WiFi still down after %d attempts — continuing without network",
                 kConnectAttempts);
        return ret;
    }
    if (!mTimeSynced) syncNtp(kSntpTimeoutMs);   // once set, SNTP keeps polling by itself
    return ret;
}

bool WifiServiceImpl::reconnectDue(uint32_t nowTicks) {
#if CONFIG_EXAMPLE_CONNECT_WIFI && CONFIG_EXAMPLE_WIFI_CONN_MAX_RETRY < 0
    (void)nowTicks;
    return false;   // the connect helper retries forever; a second caller would race it
#else
    // Waiting a full interval also lets the helper's own quick retries run out first.
    if (isConnected()) {
        mDownSince = nowTicks;
        return false;
    }
    return (nowTicks - mDownSince) >= pdMS_TO_TICKS(kDownIntervalMs);
#endif
}

void WifiServiceImpl::disconnect() {
    if (mHelperUp) {
        example_disconnect();   // also stops and frees the driver
        mHelperUp = false;
        mDriverUp = false;
    } else if (mDriverUp) {
        esp_wifi_disconnect();
    }
    mLink.store(Link::Down);
    ESP_LOGI(TAG, "WiFi disconnected");
}

esp_err_t WifiServiceImpl::syncNtp(uint32_t timeoutMs) {
    esp_sntp_config_t sntp_cfg = ESP_NETIF_SNTP_DEFAULT_CONFIG("pool.ntp.org");
    esp_err_t ret = esp_netif_sntp_init(&sntp_cfg);
    if (ret != ESP_OK && ret != ESP_ERR_INVALID_STATE) {
        ESP_LOGE(TAG, "SNTP init failed: %s", esp_err_to_name(ret));
        return ret;
    }

    ESP_LOGI(TAG, "SNTP waiting for sync...");
    ret = esp_netif_sntp_sync_wait(pdMS_TO_TICKS(timeoutMs));
    if (ret == ESP_OK) {
        mTimeSynced = true;
        time_t now;
        time(&now);
        struct tm tm;
        localtime_r(&now, &tm);
        ESP_LOGI(TAG, "Time synced: %04d-%02d-%02d %02d:%02d:%02d",
                 tm.tm_year + 1900, tm.tm_mon + 1, tm.tm_mday,
                 tm.tm_hour, tm.tm_min, tm.tm_sec);
    } else {
        ESP_LOGW(TAG, "SNTP sync timeout");
    }
    return ret;
}

} // namespace Arcana::Wifi
