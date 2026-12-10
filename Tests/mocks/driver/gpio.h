#pragma once
// Stub driver/gpio.h for host unit tests. Levels come from g_test_gpio_level[]
// (default 1 = released for active-LOW keys); gpio_config calls are counted.
#include <stdint.h>
#include "esp_err.h"

typedef int gpio_num_t;
typedef enum { GPIO_MODE_INPUT = 1 } gpio_mode_t;
typedef enum { GPIO_PULLUP_DISABLE = 0, GPIO_PULLUP_ENABLE = 1 } gpio_pullup_t;
typedef enum { GPIO_PULLDOWN_DISABLE = 0, GPIO_PULLDOWN_ENABLE = 1 } gpio_pulldown_t;
typedef enum { GPIO_INTR_DISABLE = 0 } gpio_int_type_t;
typedef struct {
    uint64_t pin_bit_mask;
    gpio_mode_t mode;
    gpio_pullup_t pull_up_en;
    gpio_pulldown_t pull_down_en;
    gpio_int_type_t intr_type;
} gpio_config_t;

extern int g_test_gpio_level[64];
extern int g_test_gpio_config_calls;
extern uint64_t g_test_gpio_pullup_mask;

inline esp_err_t gpio_config(const gpio_config_t* c) {
    g_test_gpio_config_calls++;
    if (c->pull_up_en == GPIO_PULLUP_ENABLE) g_test_gpio_pullup_mask |= c->pin_bit_mask;
    return ESP_OK;
}
inline int gpio_get_level(gpio_num_t n) { return g_test_gpio_level[n]; }
