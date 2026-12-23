#include "esp_sleep.h"
#include "esp_system.h"
#include "driver/rtc_io.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "power.h"
#include <algorithm>
#include "driver/gpio.h"
#include "esp_adc/adc_oneshot.h"
#include "esp_adc/adc_cali.h"
#include "esp_adc/adc_cali_scheme.h"
#include "esp_log.h"

#include "esp_timer.h"
#include <atomic>

namespace power {
namespace {
// ZECTRIX NOTE4: CHRG_L, STDBY_H and active-low green status LED.
// The charger has its own bias network. Do not enable internal pull-ups.
constexpr auto kCharging=GPIO_NUM_2, kFull=GPIO_NUM_1, kLed=GPIO_NUM_3;
std::atomic<int> stable{-1};

void Sample(void*) {
    static int previous=-1, count=0;
    const int state=(gpio_get_level(kCharging)==0 ? 1 : 0) |
                    (gpio_get_level(kFull)==1 ? 2 : 0);
    if (state!=previous) { previous=state; count=0; }
    if (count<4) ++count;
    if (count<4 || stable.load()==state) return;
    // Both signals asserted is an ambiguous state. Do not claim full charge.
    const bool plugged=state!=0;
    if (gpio_set_level(kLed,plugged ? 0 : 1)!=ESP_OK) return;
    stable.store(state);
    ESP_LOGI("note4_power","charge_active=%d full_active=%d led_gpio3=%d",
             state&1,(state>>1)&1,gpio_get_level(kLed));
}
} // namespace

void StartIndicator() {
    gpio_config_t pins{};
    pins.pin_bit_mask=(1ULL<<kCharging)|(1ULL<<kFull);
    pins.mode=GPIO_MODE_INPUT;
    ESP_ERROR_CHECK(gpio_config(&pins));
    ESP_ERROR_CHECK(gpio_hold_dis(kLed));
    ESP_ERROR_CHECK(gpio_set_level(kLed,1));
    pins.pin_bit_mask=1ULL<<kLed;
    pins.mode=GPIO_MODE_INPUT_OUTPUT;
    ESP_ERROR_CHECK(gpio_config(&pins));
    // Independent of long network requests, pairing and e-paper refresh.
    static esp_timer_handle_t timer=nullptr;
    esp_timer_create_args_t args{};
    args.callback=Sample;
    args.name="charge_led";
    args.skip_unhandled_events=true;
    ESP_ERROR_CHECK(esp_timer_create(&args,&timer));
    ESP_ERROR_CHECK(esp_timer_start_periodic(timer,100000));
}

Status Read() {
    static adc_oneshot_unit_handle_t adc = nullptr;
    static adc_cali_handle_t cali = nullptr;
    static bool attempted = false;
    if (!attempted) {
        attempted = true;
        adc_oneshot_unit_init_cfg_t unit = {};
        unit.unit_id = ADC_UNIT_1;
        if (adc_oneshot_new_unit(&unit, &adc) == ESP_OK) {
            adc_oneshot_chan_cfg_t config = {};
            config.atten = ADC_ATTEN_DB_12;
            config.bitwidth = ADC_BITWIDTH_12;
            if (adc_oneshot_config_channel(adc, ADC_CHANNEL_3, &config) != ESP_OK) {
                adc_oneshot_del_unit(adc); adc = nullptr;
            }
        }
        adc_cali_curve_fitting_config_t calibration = {};
        calibration.unit_id = ADC_UNIT_1;
        calibration.atten = ADC_ATTEN_DB_12;
        calibration.bitwidth = ADC_BITWIDTH_12;
        adc_cali_create_scheme_curve_fitting(&calibration, &cali);
    }
    Status out;
    const int state=stable.load();
    out.charging = state==1;
    out.full = state==2;
    if (!adc || !cali) return out;
    int sum = 0;
    for (int i = 0; i < 8; ++i) {
        int raw = 0, pin_mv = 0;
        if (adc_oneshot_read(adc, ADC_CHANNEL_3, &raw) != ESP_OK ||
            adc_cali_raw_to_voltage(cali, raw, &pin_mv) != ESP_OK) return out;
        sum += pin_mv * 2;
    }
    out.voltage_mv = sum / 8;
    int mv = out.voltage_mv;
    int calculated = (-mv * mv + 9016 * mv - 19189000) / 10000;
    out.percent = std::clamp(calculated, 0, 100);
    return out;
}
}  // namespace power

namespace power {
bool External() { return stable.load()!=0; }
bool CableSignal() {
    return gpio_get_level(kCharging)==0 || gpio_get_level(kFull)==1;
}

void RestoreWakePins() {
    if (esp_reset_reason()!=ESP_RST_DEEPSLEEP) return;
    for(auto pin:{GPIO_NUM_0,GPIO_NUM_18,kCharging,kFull}) {
        rtc_gpio_hold_dis(pin);
        rtc_gpio_deinit(pin);
    }
}

// All three buttons can wake light sleep. Wake also on either charger output.
int Nap(int64_t ms) {
    if (ms<100 || External() || CableSignal()) return -1;
    constexpr gpio_num_t pins[]={GPIO_NUM_0,GPIO_NUM_18,GPIO_NUM_39,kCharging,kFull};
    esp_err_t result=esp_sleep_enable_timer_wakeup(ms*1000);
    for(auto pin:pins)
        if(result==ESP_OK) result=gpio_wakeup_enable(pin,pin==kFull ? GPIO_INTR_HIGH_LEVEL : GPIO_INTR_LOW_LEVEL);
    if(result==ESP_OK) result=esp_sleep_enable_gpio_wakeup();
    if(result==ESP_OK) result=esp_light_sleep_start();
    int key=-1;
    if(result==ESP_OK && esp_sleep_get_wakeup_cause()==ESP_SLEEP_WAKEUP_GPIO) {
        for(auto pin:{GPIO_NUM_0,GPIO_NUM_18,GPIO_NUM_39})
            if(!gpio_get_level(pin)) {key=int(pin); break;}
    }
    for(auto pin:pins) gpio_wakeup_disable(pin);
    esp_sleep_disable_wakeup_source(ESP_SLEEP_WAKEUP_ALL);
    if(result!=ESP_OK) vTaskDelay(pdMS_TO_TICKS(50));
    return key;
}

bool NightSleep(int seconds) {
    if(seconds<1 || External() || CableSignal()) return false;
    for(auto pin:{GPIO_NUM_0,GPIO_NUM_18,GPIO_NUM_39})
        if (!gpio_get_level(pin)) return false;
    // GPIO39 is digital-only on S3. EXT1 watches both RTC buttons and CHRG_L.
    const uint64_t low=(1ULL<<GPIO_NUM_0)|(1ULL<<GPIO_NUM_18)|(1ULL<<kCharging);
    if (esp_sleep_enable_timer_wakeup(int64_t(seconds)*1000000)!=ESP_OK ||
        esp_sleep_enable_ext1_wakeup_io(low,ESP_EXT1_WAKEUP_ANY_LOW)!=ESP_OK ||
        esp_sleep_enable_ext0_wakeup(kFull,1)!=ESP_OK ||
        esp_sleep_pd_config(ESP_PD_DOMAIN_RTC_PERIPH,ESP_PD_OPTION_ON)!=ESP_OK ||
        rtc_gpio_pullup_en(GPIO_NUM_0)!=ESP_OK || rtc_gpio_pullup_en(GPIO_NUM_18)!=ESP_OK ||
        gpio_hold_en(GPIO_NUM_17)!=ESP_OK) {
        esp_sleep_disable_wakeup_source(ESP_SLEEP_WAKEUP_ALL);
        ESP_LOGW("note4_power","night wake setup failed; using light sleep");
        return false;
    }
    gpio_hold_en(kLed);
    ESP_LOGI("note4_power","deep sleep for %d seconds",seconds);
    esp_deep_sleep_start();
}
} // namespace power
