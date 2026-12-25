#pragma once
// Host stand-in for the esp_wifi calls the firmware makes itself; see wifi_fake.h.
#include "esp_err.h"
#include "esp_event.h"
typedef enum { WIFI_PS_NONE, WIFI_PS_MIN_MODEM } wifi_ps_type_t;
#define ESP_ERR_WIFI_CONN 0x3007
extern "C" {
esp_err_t esp_wifi_connect(void);
esp_err_t esp_wifi_disconnect(void);
esp_err_t esp_wifi_set_ps(wifi_ps_type_t type);
}
