#include "storage.h"

#include <cstdio>
#include <cstring>
#include "esp_log.h"
#include "nvs.h"
#include "nvs_flash.h"

namespace storage {
namespace {
constexpr const char* TAG = "note4_store";
bool ready = false;
}  // namespace

void InitNvs() {
    if (ready) return;
    esp_err_t err = nvs_flash_init();
    if (err == ESP_ERR_NVS_NO_FREE_PAGES || err == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        ESP_LOGW(TAG, "NVS incompatible; erasing NVS only");
        ESP_ERROR_CHECK(nvs_flash_erase());
        err = nvs_flash_init();
    }
    ESP_ERROR_CHECK(err);
    ready = true;
}

std::string ReadText(const char* path) {
    FILE* f = std::fopen(path, "rb");
    if (!f) return "";
    std::string out;
    char buf[512];
    size_t n;
    while ((n = std::fread(buf, 1, sizeof(buf), f)) > 0) out.append(buf, n);
    std::fclose(f);
    return out;
}

bool WriteText(const char* path, const std::string& data) {
    std::string tmp = std::string(path) + ".tmp";
    FILE* f = std::fopen(tmp.c_str(), "wb");
    if (!f) return false;
    bool ok = std::fwrite(data.data(), 1, data.size(), f) == data.size();
    ok = std::fclose(f) == 0 && ok;
    if (ok) {
        std::remove(path);
        ok = std::rename(tmp.c_str(), path) == 0;
    }
    return ok;
}

std::string Credentials() {
    InitNvs();
    nvs_handle_t h;
    if (nvs_open("echo", NVS_READONLY, &h) != ESP_OK) return "";
    size_t size = 0;
    std::string out;
    if (nvs_get_str(h, "token", nullptr, &size) == ESP_OK && size > 1) {
        out.resize(size - 1);
        if (nvs_get_str(h, "token", &out[0], &size) != ESP_OK) out.clear();
    }
    nvs_close(h);
    return out;
}

void SaveCredentials(const std::string& json) {
    InitNvs();
    nvs_handle_t h;
    ESP_ERROR_CHECK(nvs_open("echo", NVS_READWRITE, &h));
    ESP_ERROR_CHECK(nvs_set_str(h, "token", json.c_str()));
    ESP_ERROR_CHECK(nvs_commit(h));
    nvs_close(h);
}
std::string StateText() {
    InitNvs();
    nvs_handle_t h;
    if (nvs_open("echo", NVS_READONLY, &h) != ESP_OK) return "";
    size_t size = 0;
    std::string out;
    if (nvs_get_str(h, "state", nullptr, &size) == ESP_OK && size > 1) {
        out.resize(size - 1);
        if (nvs_get_str(h, "state", &out[0], &size) != ESP_OK) out.clear();
    }
    nvs_close(h);
    return out;
}

void SaveStateText(const std::string& json) {
    InitNvs();
    nvs_handle_t h;
    ESP_ERROR_CHECK(nvs_open("echo", NVS_READWRITE, &h));
    ESP_ERROR_CHECK(nvs_set_str(h, "state", json.c_str()));
    ESP_ERROR_CHECK(nvs_commit(h));
    nvs_close(h);
}
std::string WifiSsid() {
    InitNvs();
    nvs_handle_t h;
    if (nvs_open("echo", NVS_READONLY, &h) != ESP_OK) return "";
    size_t size = 0;
    std::string out;
    if (nvs_get_str(h, "wifi_ssid", nullptr, &size) == ESP_OK && size > 1) {
        out.resize(size - 1);
        if (nvs_get_str(h, "wifi_ssid", &out[0], &size) != ESP_OK) out.clear();
    }
    nvs_close(h);
    return out;
}

std::string WifiPassword() {
    InitNvs();
    nvs_handle_t h;
    if (nvs_open("echo", NVS_READONLY, &h) != ESP_OK) return "";
    size_t size = 0;
    std::string out;
    if (nvs_get_str(h, "wifi_pass", nullptr, &size) == ESP_OK && size > 1) {
        out.resize(size - 1);
        if (nvs_get_str(h, "wifi_pass", &out[0], &size) != ESP_OK) out.clear();
    }
    nvs_close(h);
    return out;
}

void SaveWifi(const std::string& ssid, const std::string& password) {
    InitNvs();
    nvs_handle_t h;
    ESP_ERROR_CHECK(nvs_open("echo", NVS_READWRITE, &h));
    ESP_ERROR_CHECK(nvs_set_str(h, "wifi_ssid", ssid.c_str()));
    ESP_ERROR_CHECK(nvs_set_str(h, "wifi_pass", password.c_str()));
    ESP_ERROR_CHECK(nvs_commit(h));
    nvs_close(h);
}
}  // namespace storage
