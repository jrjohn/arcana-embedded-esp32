#pragma once
// Host stand-in for ESP-IDF's protocol_examples_common; see wifi_fake.h.
#include "esp_err.h"
extern "C" {
esp_err_t example_connect(void);
esp_err_t example_disconnect(void);
}
