#include "esp_timer.h"
#include <atomic>
#include "net.h"

#include <cstring>
#include <cstdio>
#include <ctime>

#include "esp_event.h"
#include "esp_log.h"
#include "esp_netif.h"
#include "esp_wifi.h"
#include "freertos/FreeRTOS.h"
#include "freertos/event_groups.h"
#include "freertos/task.h"
#include "esp_sntp.h"
#include "esp_http_server.h"
#include "esp_mac.h"
#include <cstdlib>

namespace net {
namespace {
constexpr int kConnected = BIT0;
constexpr int kFailed = BIT1;
EventGroupHandle_t events = nullptr;
bool initialized = false;

std::atomic<bool> active{false};
bool ap_created=false;
void EventHandler(void*,esp_event_base_t base,int32_t id,void*) {
    if(!active.load()) return;
    if(base==WIFI_EVENT && id==WIFI_EVENT_STA_START) {
        esp_wifi_connect();
    } else if(base==WIFI_EVENT && id==WIFI_EVENT_STA_DISCONNECTED) {
        xEventGroupClearBits(events,kConnected);
        xEventGroupSetBits(events,kFailed);
    } else if(base==IP_EVENT && id==IP_EVENT_STA_GOT_IP) {
        xEventGroupClearBits(events,kFailed);
        xEventGroupSetBits(events,kConnected);
    }
}
} // namespace

bool StopWiFi() {
    if(!active.exchange(false)) return true;
    esp_err_t result=esp_wifi_stop();
    if(result!=ESP_OK && result!=ESP_ERR_WIFI_NOT_STARTED) {
        active.store(true);
        ESP_LOGW("net","Wi-Fi stop failed: %s",esp_err_to_name(result));
        return false;
    }
    xEventGroupClearBits(events,kConnected|kFailed);
    ESP_LOGI("net","Wi-Fi off");
    return true;
}

void MaintainWiFi() {
    static int64_t retry=0;
    if(!active.load() || esp_timer_get_time()<retry) return;
    if(xEventGroupClearBits(events,kFailed)&kFailed) {
        retry=esp_timer_get_time()+5000000;
        if(esp_wifi_connect()!=ESP_OK) xEventGroupSetBits(events,kFailed);
    }
}

bool ConnectWiFi(const char* ssid,const char* password,int timeout_ms) {
    if(!initialized) {
        ESP_ERROR_CHECK(esp_netif_init());
        ESP_ERROR_CHECK(esp_event_loop_create_default());
        esp_netif_create_default_wifi_sta();
        wifi_init_config_t cfg=WIFI_INIT_CONFIG_DEFAULT();
        ESP_ERROR_CHECK(esp_wifi_init(&cfg));
        events=xEventGroupCreate();
        ESP_ERROR_CHECK(esp_event_handler_register(WIFI_EVENT,ESP_EVENT_ANY_ID,&EventHandler,nullptr));
        ESP_ERROR_CHECK(esp_event_handler_register(IP_EVENT,IP_EVENT_STA_GOT_IP,&EventHandler,nullptr));
        wifi_config_t wifi{};
        std::strncpy(reinterpret_cast<char*>(wifi.sta.ssid),ssid,sizeof(wifi.sta.ssid)-1);
        std::strncpy(reinterpret_cast<char*>(wifi.sta.password),password,sizeof(wifi.sta.password)-1);
        wifi.sta.threshold.authmode=WIFI_AUTH_WPA2_PSK;
        ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_STA));
        ESP_ERROR_CHECK(esp_wifi_set_config(WIFI_IF_STA,&wifi));
        initialized=true;
    }
    if(!active.load()) {
        xEventGroupClearBits(events,kConnected|kFailed);
        active.store(true);
        if(esp_wifi_start()!=ESP_OK) { active.store(false); return false; }
        esp_wifi_set_ps(WIFI_PS_MIN_MODEM);
    }
    const int64_t until=esp_timer_get_time()+int64_t(timeout_ms)*1000;
    while(esp_timer_get_time()<until) {
        MaintainWiFi();
        if(xEventGroupWaitBits(events,kConnected,pdFALSE,pdFALSE,pdMS_TO_TICKS(200))&kConnected)
            return true;
    }
    return false;
}

std::string ProvisioningSsid() {
    uint8_t mac[6] = {};
    esp_read_mac(mac, ESP_MAC_WIFI_STA);
    char name[32];
    std::snprintf(name, sizeof(name), "Echo-NOTE4-%02X%02X", mac[4], mac[5]);
    return name;
}

bool ProvisionWiFi(std::string& ssid, std::string& password, int timeout_ms) {
    if (!initialized) {
        ESP_ERROR_CHECK(esp_netif_init());
        ESP_ERROR_CHECK(esp_event_loop_create_default());

        wifi_init_config_t cfg = WIFI_INIT_CONFIG_DEFAULT();
        ESP_ERROR_CHECK(esp_wifi_init(&cfg));
        initialized = true;
    }
    StopWiFi();
    if(!ap_created) { esp_netif_create_default_wifi_ap(); ap_created=true; }
    wifi_config_t ap = {};
    std::string name = ProvisioningSsid();
    std::strcpy(reinterpret_cast<char*>(ap.ap.ssid), name.c_str());
    ap.ap.ssid_len = name.size();
    ap.ap.channel = 6;
    ap.ap.max_connection = 4;
    ap.ap.authmode = WIFI_AUTH_OPEN;
    ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_AP));
    ESP_ERROR_CHECK(esp_wifi_set_config(WIFI_IF_AP, &ap));
    ESP_ERROR_CHECK(esp_wifi_start());

    static std::string submitted_ssid, submitted_password;
    static EventGroupHandle_t submitted;
    if (!submitted) submitted = xEventGroupCreate();
    xEventGroupClearBits(submitted, BIT0);
    submitted_ssid.clear(); submitted_password.clear();

    auto decode = [](const std::string& value) {
        std::string out;
        for (size_t i = 0; i < value.size(); ++i) {
            if (value[i] == '+') out += ' ';
            else if (value[i] == '%' && i + 2 < value.size()) {
                auto hex = [](char c) { return c <= '9' ? c - '0' : (c & 7) + 9; };
                out += char(hex(value[i + 1]) * 16 + hex(value[i + 2]));
                i += 2;
            } else out += value[i];
        }
        return out;
    };
    auto field = [&](const std::string& body, const std::string& key) {
        std::string prefix = key + "=";
        size_t start = body.find(prefix);
        if (start == std::string::npos) return std::string();
        start += prefix.size();
        size_t end = body.find('&', start);
        return decode(body.substr(start, end == std::string::npos ? std::string::npos : end - start));
    };
    static const char* page =
        "<!doctype html><html lang='zh-CN'><meta charset='utf-8'>"
        "<meta name='viewport' content='width=device-width,initial-scale=1'>"
        "<title>Echo NOTE4 配网</title><body style='font-family:sans-serif;max-width:420px;margin:40px auto;padding:0 20px'>"
        "<h2>Echo NOTE4 配网</h2><p>选择或输入你的 2.4GHz Wi‑Fi。保存后设备会自动重启。</p>"
        "<form method='POST' action='/save'>"
        "<label>Wi‑Fi 名称</label><input name='ssid' required maxlength='32' style='width:100%;font-size:18px;padding:12px;margin:8px 0 20px;box-sizing:border-box'>"
        "<label>密码</label><input name='password' type='password' maxlength='63' style='width:100%;font-size:18px;padding:12px;margin:8px 0 20px;box-sizing:border-box'>"
        "<button style='font-size:18px;padding:12px 28px'>保存并连接</button></form></body></html>";

    httpd_handle_t server = nullptr;
    httpd_config_t config = HTTPD_DEFAULT_CONFIG();
    config.stack_size = 8192;
    config.max_uri_handlers = 4;
    config.lru_purge_enable = true;
    if (httpd_start(&server, &config) != ESP_OK) return false;
    auto root_handler = [](httpd_req_t* req) -> esp_err_t {
        httpd_resp_set_type(req, "text/html; charset=utf-8");
        return httpd_resp_send(req, page, HTTPD_RESP_USE_STRLEN);
    };
    auto save_handler = [](httpd_req_t* req) -> esp_err_t {
        if (req->content_len <= 0 || req->content_len > 512) {
            httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "invalid form");
            return ESP_FAIL;
        }
        std::string body(req->content_len, '\0');
        int received = 0;
        while (received < req->content_len) {
            int n = httpd_req_recv(req, &body[received], req->content_len - received);
            if (n <= 0) return ESP_FAIL;
            received += n;
        }
        auto decode = [](const std::string& value) {
            std::string out;
            for (size_t i = 0; i < value.size(); ++i) {
                if (value[i] == '+') out += ' ';
                else if (value[i] == '%' && i + 2 < value.size()) {
                    auto hex = [](char c) { return c <= '9' ? c - '0' : (c & 7) + 9; };
                    out += char(hex(value[i + 1]) * 16 + hex(value[i + 2]));
                    i += 2;
                } else out += value[i];
            }
            return out;
        };
        auto field = [&](const std::string& key) {
            std::string prefix = key + "=";
            size_t start = body.find(prefix);
            if (start == std::string::npos) return std::string();
            start += prefix.size();
            size_t end = body.find('&', start);
            return decode(body.substr(start, end == std::string::npos ? std::string::npos : end - start));
        };
        submitted_ssid = field("ssid");
        submitted_password = field("password");
        if (submitted_ssid.empty()) {
            httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "ssid required");
            return ESP_FAIL;
        }
        httpd_resp_set_type(req, "text/html; charset=utf-8");
        httpd_resp_sendstr(req, "<meta charset='utf-8'><h3>已保存，设备正在重启并连接 Wi‑Fi。</h3>");
        xEventGroupSetBits(submitted, BIT0);
        return ESP_OK;
    };
    httpd_uri_t root = {"/", HTTP_GET, root_handler, nullptr};
    httpd_uri_t save = {"/save", HTTP_POST, save_handler, nullptr};
    httpd_register_uri_handler(server, &root);
    httpd_register_uri_handler(server, &save);
    // Many phones probe a captive-portal URL; serving the form avoids a dead end.
    httpd_uri_t probe = {"/generate_204", HTTP_GET, root_handler, nullptr};
    httpd_register_uri_handler(server, &probe);

    EventBits_t bits = xEventGroupWaitBits(submitted, BIT0, pdTRUE, pdFALSE, pdMS_TO_TICKS(timeout_ms));
    httpd_stop(server);
    esp_wifi_stop();
    if (!(bits & BIT0) || submitted_ssid.empty()) return false;
    ssid = submitted_ssid;
    password = submitted_password;
    return true;
}

bool SynchronizeTime(int timeout_ms) {
    esp_sntp_setoperatingmode(ESP_SNTP_OPMODE_POLL);
    esp_sntp_setservername(0, "ntp.aliyun.com");
    esp_sntp_setservername(1, "pool.ntp.org");
    esp_sntp_init();
    TickType_t start = xTaskGetTickCount();
    while ((xTaskGetTickCount() - start) * portTICK_PERIOD_MS < timeout_ms) {
        if (std::time(nullptr) > 1700000000) {
            setenv("TZ", "CST-8", 1);
            tzset();
            return true;
        }
        vTaskDelay(pdMS_TO_TICKS(500));
    }
    return false;
}

std::string LocalDate() {
    std::time_t now = std::time(nullptr) + 8 * 3600;
    std::tm tm = {};
    gmtime_r(&now, &tm);
    char buf[16];
    std::strftime(buf, sizeof(buf), "%Y-%m-%d", &tm);
    return buf;
}

std::string LocalTime() {
    std::time_t now = std::time(nullptr) + 8 * 3600;
    std::tm tm = {};
    gmtime_r(&now, &tm);
    char buf[32];
    std::strftime(buf, sizeof(buf), "%Y-%m-%d %H:%M", &tm);
    return buf;
}
}  // namespace net
