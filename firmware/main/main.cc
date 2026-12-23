#include <cstdint>
#include <cstring>

#include "driver/gpio.h"
#include "esp_err.h"
#include "esp_log.h"
#include "esp_ota_ops.h"
#include "esp_heap_caps.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "zectrix_epd.h"
#include "ui.h"

namespace {
constexpr const char* TAG = "note4_firstlight";

void HoldPower() {
    gpio_config_t out = {};
    out.pin_bit_mask = 1ULL << GPIO_NUM_17;
    out.mode = GPIO_MODE_OUTPUT;
    gpio_config(&out);
    gpio_hold_dis(GPIO_NUM_17);
    gpio_set_level(GPIO_NUM_17, 1);
}

}  // namespace

extern "C" void echo_app_main(void);

extern "C" void app_main(void) {
    echo_app_main();
}
