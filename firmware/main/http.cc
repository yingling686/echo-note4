#include "http.h"

#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <memory>

#include "esp_crt_bundle.h"
#include "esp_http_client.h"
#include "esp_log.h"

namespace http {
namespace {
constexpr const char* TAG = "note4_http";
constexpr int kMaxBody = 2 * 1024 * 1024;

esp_err_t EventHandler(esp_http_client_event_t* evt) {
    if (evt->event_id == HTTP_EVENT_ON_DATA && evt->data && evt->data_len > 0) {
        auto* body = static_cast<std::string*>(evt->user_data);
        if (body->size() + evt->data_len <= kMaxBody)
            body->append(static_cast<const char*>(evt->data), evt->data_len);
        else
            return ESP_ERR_NO_MEM;
    }
    return ESP_OK;
}
}  // namespace

Blob::~Blob() { std::free(data); }
Blob::Blob(Blob&& other) noexcept
    : data(other.data), size(other.size), capacity(other.capacity),
      status(other.status), error(std::move(other.error)) {
    other.data = nullptr; other.size = other.capacity = 0;
}
Blob& Blob::operator=(Blob&& other) noexcept {
    if (this != &other) {
        std::free(data);
        data = other.data; size = other.size; capacity = other.capacity;
        status = other.status; error = std::move(other.error);
        other.data = nullptr; other.size = other.capacity = 0;
    }
    return *this;
}

bool Download(const std::string& url, Blob& out, size_t max_bytes) {
    struct Context { Blob* blob; size_t max; bool too_large = false; } context{&out, max_bytes};
    auto on_data = [](esp_http_client_event_t* evt) -> esp_err_t {
        if (evt->event_id != HTTP_EVENT_ON_DATA || !evt->data || evt->data_len <= 0) return ESP_OK;
        auto* ctx = static_cast<Context*>(evt->user_data);
        Blob& b = *ctx->blob;
        size_t add = evt->data_len;
        if (b.size + add > ctx->max) { ctx->too_large = true; return ESP_ERR_NO_MEM; }
        if (b.size + add > b.capacity) {
            size_t capacity = std::max<size_t>(16384, b.capacity ? b.capacity : 65536);
            while (capacity < b.size + add) capacity *= 2;
            auto* next = static_cast<uint8_t*>(std::realloc(b.data, capacity));
            if (!next) return ESP_ERR_NO_MEM;
            b.data = next; b.capacity = capacity;
        }
        std::memcpy(b.data + b.size, evt->data, add);
        b.size += add;
        return ESP_OK;
    };
    esp_http_client_config_t config = {};
    config.url = url.c_str();
    config.timeout_ms = 30000;
    config.buffer_size = 4096;
    config.crt_bundle_attach = esp_crt_bundle_attach;
    config.event_handler = on_data;
    config.user_data = &context;
    esp_http_client_handle_t client = esp_http_client_init(&config);
    if (!client) { out.error = "client_init"; return false; }
    esp_http_client_set_header(client, "Accept", "image/jpeg,image/*");
    esp_err_t err = esp_http_client_perform(client);
    out.status = esp_http_client_get_status_code(client);
    esp_http_client_cleanup(client);
    if (context.too_large) out.error = "image_too_large";
    else if (err != ESP_OK) out.error = esp_err_to_name(err);
    else if (out.status < 200 || out.status >= 300) out.error = "http_" + std::to_string(out.status);
    return out.error.empty() && out.data && out.size > 4;
}

std::string UrlEncode(const std::string& value) {
    static const char hex[] = "0123456789ABCDEF";
    std::string out;
    for (unsigned char c : value) {
        if ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') ||
            (c >= '0' && c <= '9') || c == '-' || c == '_' || c == '.' || c == '~') {
            out.push_back(char(c));
        } else {
            out.push_back('%');
            out.push_back(hex[c >> 4]);
            out.push_back(hex[c & 15]);
        }
    }
    return out;
}

Response Request(const std::string& method, const std::string& url,
                 const std::string& bearer, const std::string& form) {
    Response result;
    esp_http_client_config_t config = {};
    config.url = url.c_str();
    config.method = method == "POST" ? HTTP_METHOD_POST : HTTP_METHOD_GET;
    config.timeout_ms = 30000;
    config.buffer_size = 4096;
    config.buffer_size_tx = 2048;
    config.crt_bundle_attach = esp_crt_bundle_attach;
    config.event_handler = EventHandler;
    config.user_data = &result.body;
    config.disable_auto_redirect = false;

    esp_http_client_handle_t client = esp_http_client_init(&config);
    if (!client) {
        result.error = "client_init";
        return result;
    }
    if (!bearer.empty())
        esp_http_client_set_header(client, "Authorization", ("Bearer " + bearer).c_str());
    esp_http_client_set_header(client, "Accept", "application/json");
    if (!form.empty()) {
        esp_http_client_set_header(client, "Content-Type", "application/x-www-form-urlencoded");
        esp_http_client_set_post_field(client, form.data(), int(form.size()));
    }
    esp_err_t err = esp_http_client_perform(client);
    if (err == ESP_OK) {
        result.status = esp_http_client_get_status_code(client);
    } else {
        result.error = esp_err_to_name(err);
        ESP_LOGW(TAG, "%s %s failed: %s", method.c_str(), url.c_str(), result.error.c_str());
    }
    esp_http_client_cleanup(client);
    return result;
}
}  // namespace http
