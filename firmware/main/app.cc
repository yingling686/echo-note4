#include "energy.h"
#include "esp_timer.h"
#include "esp_system.h"
#include <algorithm>
#include <string>

#include "driver/gpio.h"
#include "esp_log.h"
#include "esp_ota_ops.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "zectrix_epd.h"
#include "ui.h"
#include "net.h"
#include "storage.h"
#include "echo_api.h"
#include "echo_data.h"
#include "ui_pages.h"
#include "comic.h"
#include "qimen.h"
#include "esp_random.h"
#include <ctime>

namespace {
constexpr int kQimen=5;
constexpr int kTabs=kQimen+1;
qimen::View chart;
int64_t chart_minute=0;
constexpr const char* TAG = "note4_app";
zectrix_epd_handle_t epd = nullptr;

void HoldPower() {
    gpio_config_t out = {};
    out.pin_bit_mask = 1ULL << GPIO_NUM_17;
    out.mode = GPIO_MODE_OUTPUT;
    gpio_config(&out);
    gpio_set_level(GPIO_NUM_17, 1);
    gpio_hold_dis(GPIO_NUM_17);
}

void Display(ui::Canvas& canvas, bool grayscale = true, bool comic_image = false) {
    if (!epd) {
        zectrix_epd_config_t config = {};
        zectrix_epd_get_default_config(&config);
        if (zectrix_epd_new(&config, &epd) != ESP_OK) return;
    }
    if (zectrix_epd_power_on(epd) != ESP_OK) return;
    esp_err_t err = grayscale
        ? zectrix_epd_refresh_full_4bpp(epd, canvas.GrayFrame(comic_image), ZECTRIX_EPD_4BPP_FRAME_BYTES)
        : zectrix_epd_refresh_full_1bpp(epd, canvas.MonoFrame(), ZECTRIX_EPD_1BPP_FRAME_BYTES);
    zectrix_epd_power_off(epd);
    ESP_LOGI(TAG, "display refresh=%s mode=%s", esp_err_to_name(err), grayscale ? "4bpp" : "1bpp");
}

void ShowSetup(ui::Canvas& canvas, const std::string& code, const std::string& url,
               const std::string& status, const std::string& label = "设备码") {
    ui::ShowSetupPage(canvas, code, url, status, label);
    Display(canvas);
}

bool Authorized() {
    cJSON* token = cJSON_Parse(storage::Credentials().c_str());
    bool valid = token && !echo::JsonString(token, "refresh_token").empty();
    if (token) cJSON_Delete(token);
    return valid;
}

void DeviceAuthorization(ui::Canvas& canvas) {
    std::string error;
    while (true) {
        cJSON* start = echo::DeviceStart(error);
        if (start) {
            std::string code = echo::JsonString(start, "user_code");
            std::string url = echo::JsonString(start, "verification_uri_complete",
                              echo::JsonString(start, "verification_uri"));
            std::string device_code = echo::JsonString(start, "device_code");
            cJSON* interval_item = cJSON_GetObjectItem(start, "interval");
            cJSON* expires_item = cJSON_GetObjectItem(start, "expires_in");
            int interval = std::max(2, interval_item ? interval_item->valueint : 5);
            int expires = expires_item ? expires_item->valueint : 600;
            cJSON_Delete(start);
            ShowSetup(canvas, code, url, "等待手机授权…");

            TickType_t deadline = xTaskGetTickCount() + pdMS_TO_TICKS(expires * 1000);
            while (xTaskGetTickCount() < deadline) {
                vTaskDelay(pdMS_TO_TICKS(interval * 1000));
                error.clear();
                cJSON* token = echo::DevicePoll(device_code, error);
                if (token) {
                    char* json = cJSON_PrintUnformatted(token);
                    storage::SaveCredentials(json ? json : "{}");
                    if (json) cJSON_free(json);
                    cJSON_Delete(token);
                    ShowSetup(canvas, code, url, "授权成功，正在进入 Echo…");
                    return;
                }
                if (error == "slow_down") interval += 5;
                if (error == "expired_token" || error == "access_denied") break;
            }
        }
        ShowSetup(canvas, "", "", "网络失败，30 秒后重试");
        vTaskDelay(pdMS_TO_TICKS(30000));
    }
}
void RenderData(ui::Canvas& canvas, const echo::Data& data, int tab, int page, int focus, bool armed=false) {
    bool comic_image = false;
    if (tab == 0) ui::ShowClockPage(canvas, data.power);
    else if (tab == 1) ui::ShowTodoPage(canvas, data, page);
    else if (tab == 2) ui::ShowCardPage(canvas, data, page);
    else if (tab == 3) {
        ui::ShowComicPage(canvas, data, page);
        std::string comic_error;
        comic_image = comic::Render(canvas, data, page, comic_error);
        if (!comic_image && !comic_error.empty()) {
            canvas.Rect(12, 55, 376, 150, 15, true);
            canvas.Text(20, 82, "漫画暂时无法显示", 20, 0, 350);
            canvas.Text(20, 122, comic_error.c_str(), 15, 5, 350);
        }
    }
    else if (tab==kQimen) {
        chart_minute=qimen::Minute(std::time(nullptr));
        qimen::Render(canvas,chart,chart_minute);
    } else ui::ShowCalendarPage(canvas, data, focus, armed);
    Display(canvas, true, comic_image);
}

int PageCount(ui::Canvas& canvas, const echo::Data& data, int tab) {
    if (tab == 1) return std::max(1, (int(data.todos.size()) + 3) / 4);
    if (tab == 2) return ui::CardPageCount(canvas, data);
    if (tab == 3) return std::max(1, comic::PageCount());
    return 1;  // clock, chart and calendar are single-screen in this firmware
}

struct ButtonState {
    int pin;
    int level = 1;
    int64_t started = 0;
    bool long_sent = false;
};

int PollButton(ButtonState& b, int64_t now) {
    int level = gpio_get_level(static_cast<gpio_num_t>(b.pin));
    if (level == b.level) {
        if (level == 0 && !b.long_sent && now - b.started > 1500) {
            b.long_sent = true;
            return 10 + b.pin;  // long events are not used by the first UI
        }
        return -1;
    }
    b.level = level;
    if (level == 0) { b.started = now; b.long_sent = false; return -1; }
    if (!b.long_sent && now - b.started < 1500) return b.pin;
    return -1;
}
}  // namespace

extern "C" void echo_app_main(void) {
    HoldPower();
    power::RestoreWakePins();
    power::StartIndicator();
    storage::InitNvs();
    esp_ota_mark_app_valid_cancel_rollback();
    static ui::Canvas canvas;
    const bool resumed=esp_reset_reason()==ESP_RST_DEEPSLEEP;
    if(!resumed) ShowSetup(canvas, "", "", "正在连接 Wi-Fi…");
    else vTaskDelay(pdMS_TO_TICKS(500));
    std::string wifi_ssid = storage::WifiSsid();
    std::string wifi_password = storage::WifiPassword();
    bool online=false;
    while (!(online=!wifi_ssid.empty() && net::ConnectWiFi(wifi_ssid.c_str(),wifi_password.c_str(),resumed ? 12000 : 30000))) {
        if (!wifi_ssid.empty() && Authorized() && (resumed || !power::External())) break;
        if (!wifi_ssid.empty()) ShowSetup(canvas, wifi_ssid, "", "Wi‑Fi 连接失败，请重新配网");
        ShowSetup(canvas, net::ProvisioningSsid(), "192.168.4.1", "连接此热点后打开网址配置 Wi‑Fi", "热点");
        if (net::ProvisionWiFi(wifi_ssid, wifi_password)) {
            storage::SaveWifi(wifi_ssid, wifi_password);
            esp_restart();
        }
        vTaskDelay(pdMS_TO_TICKS(1000));
    }
    bool clock_started=false;
    echo::Client api;
    echo::Data data;
    int tab = 0, page = 0, focus = -1, confirm_focus = -1;
    auto nowMs=[]() -> int64_t { return esp_timer_get_time()/1000; };
    auto sync=[&](bool connected) {
        bool ok=false;
        if(connected) {
            ESP_LOGI(TAG,"Wi-Fi connected");
            if(!clock_started) { net::SynchronizeTime(); clock_started=true; }
            if(!Authorized()) { DeviceAuthorization(canvas); api=echo::Client(); }
            echo::Data fresh;
            std::string error;
            if(echo::Sync(api,fresh,error)) {
                if(!fresh.comics.empty() && !comic::Prefetch(fresh,error))
                    ESP_LOGW(TAG,"comic prefetch failed");
                if(data.day!=fresh.day) focus=confirm_focus=-1;
                data=std::move(fresh);
                ok=true;
            }
        }
        if(!power::External()) net::StopWiFi();
        if(!ok) {
            ESP_LOGW(TAG,"sync failed; retaining cached pages");
            if(data.rules.empty()) echo::InitOffline(data);
        }
        data.power=power::Read();
        ESP_LOGI(TAG,"time %s %s sync=%s",net::LocalTime().c_str(),
                 power::External()?"USB":"battery",ok?"ok":"failed");
        return ok;
    };
    sync(online);
    RenderData(canvas,data,tab,page,focus);

    gpio_config_t keys = {};
    keys.pin_bit_mask = (1ULL << GPIO_NUM_39) | (1ULL << GPIO_NUM_18) | (1ULL << GPIO_NUM_0);
    keys.mode = GPIO_MODE_INPUT;
    keys.pull_up_en = GPIO_PULLUP_ENABLE;
    gpio_config(&keys);
    ButtonState up{39}, down{18}, ok{0};
    energy::Schedule plan(power::External(),nowMs());
    auto& next_carousel=plan.nextPage;
    int64_t retryNight=0;
    while(true) {
        int64_t now=nowMs();
        if(plan.plugged!=power::External()) {
            plan.plugged=power::External();
            data.power=power::Read();
            if(plan.plugged) net::ConnectWiFi(wifi_ssid.c_str(),wifi_password.c_str(),1000);
            else net::StopWiFi();
            ESP_LOGI(TAG,"external=%d sync interval=%llds",plan.plugged,(long long)(energy::Period(plan.plugged)/1000));
        }
        if(plan.plugged) net::MaintainWiFi();
        else net::StopWiFi();
        int key = PollButton(up, now);
        if (key < 0) key = PollButton(down, now);
        if (key < 0) key = PollButton(ok, now);
        bool changed = false;
        if(key>=0) plan.Touch(now);
        if(!plan.plugged && key<0 && (power::CableSignal() || !up.level || !down.level || !ok.level)) {
            vTaskDelay(pdMS_TO_TICKS(25));
            continue;
        }
        if(plan.SleepTonight(std::time(nullptr),now) && now>=retryNight && net::StopWiFi()) {
            power::NightSleep(energy::ToMorning(std::time(nullptr)));
            retryNight=now+30000;
        }
        if (key == 0) {
            if (tab == 4 && focus >= 0 && data.review.count({focus / 8, focus % 8})) {
                if (confirm_focus == focus) {
                    echo::ConfirmReview(data, focus / 8, focus % 8);
                    confirm_focus = -1;
                    focus = -1;
                } else {
                    confirm_focus = focus;
                }
            } else {
                confirm_focus = -1;
                chart = {};
                tab = (tab + 1) % kTabs; page = 0; focus = -1;
            }
            changed = true;
        }
        else if (tab==4 && key==10 && focus>=0) {
            focus=confirm_focus=-1;
            changed=true;
        }
        else if (tab==kQimen && key==10) {
            chart.Draw(1+esp_random()%60,std::time(nullptr));
            changed=true;
        }
        else if (key == 39 || key == 18) {
            int step = key == 18 ? 1 : -1;
            if (tab >= 1 && tab <= 3) {
                int pages = PageCount(canvas, data, tab);
                page = (page + step + pages) % pages;
            } else if (tab==kQimen) {
                chart.Step(step,std::time(nullptr));
            } else if (tab == 4 && !data.review.empty()) {
                int day = focus >= 0 ? focus / 8 : 0;
                int rule = focus >= 0 ? focus % 8 : -1;
                echo::NextReview(data, day, rule, step);
                focus = day * 8 + rule;
                confirm_focus = -1;
            }
            changed = true;
        }
        if (changed) {
            RenderData(canvas, data, tab, page, focus, focus>=0 && confirm_focus==focus);
            next_carousel = nowMs()+energy::kPage;
        }
        if (!changed && nowMs() >= next_carousel &&
            !(tab == 4 && focus >= 0)) {
            int pages = PageCount(canvas, data, tab);
            if (page + 1 < pages) {
                ++page;
            } else {
                chart = {};
                tab = (tab + 1) % kTabs;
                page = 0;
                focus = -1;
            }
            data.power = power::Read();
            RenderData(canvas, data, tab, page, focus);
            next_carousel = nowMs()+energy::kPage;
        }
        if (tab==kQimen && !chart.selected && chart_minute!=qimen::Minute(std::time(nullptr))) {
            RenderData(canvas,data,tab,page,focus);
        }
        if(nowMs()>=plan.NextSync()) {
            if(sync(net::ConnectWiFi(wifi_ssid.c_str(),wifi_password.c_str(),15000))) {
                confirm_focus=-1;
                if(focus>=0 && !data.review.count({focus/8,focus%8})) focus=-1;
                page=std::min(page,PageCount(canvas,data,tab)-1);
                if(tab!=kQimen && (plan.plugged || focus>=0))
                    RenderData(canvas,data,tab,page,focus);
            }
            plan.lastSync=nowMs();
        }
        if(!plan.plugged && !power::External() && !power::CableSignal() &&
           up.level && down.level && ok.level && net::StopWiFi()) {
            const int64_t ms=nowMs(), utc=std::time(nullptr);
            int64_t deadline=plan.NextSync();
            if(!(tab==4 && focus>=0)) deadline=std::min(deadline,next_carousel);
            if(tab==kQimen && !chart.selected)
                deadline=std::min(deadline,ms+(60-utc%60)*1000);
            if(energy::Night(utc)) deadline=std::min(deadline,std::max(plan.awakeUntil,retryNight));
            else if(utc>=1700000000) deadline=std::min(deadline,ms+int64_t(energy::ToNight(utc))*1000);
            if(deadline-ms>=100) {
                int wake=power::Nap(deadline-ms);
                for(auto* b:{&up,&down,&ok}) if(wake==b->pin) {
                    b->level=0; b->started=nowMs(); b->long_sent=false;
                }
                continue;
            }
        }
        vTaskDelay(pdMS_TO_TICKS(50));
    }
}
