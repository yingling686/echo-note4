#include "echo_api.h"
#include "http.h"

#include "esp_log.h"

namespace echo {
namespace {
constexpr const char* BASE = "https://api.withecho.cn";

std::string Form(const std::initializer_list<std::pair<const char*, std::string>>& fields) {
    std::string out;
    for (const auto& [key, value] : fields) {
        if (!out.empty()) out += '&';
        out += http::UrlEncode(key) + "=" + http::UrlEncode(value);
    }
    return out;
}

cJSON* Parse(const http::Response& response, std::string& error) {
    if (!response.error.empty()) { error = "network_error"; return nullptr; }
    cJSON* json = cJSON_ParseWithLength(response.body.data(), response.body.size());
    if (!json) { error = "invalid_response"; return nullptr; }
    if (!response.ok()) {
        error = JsonString(json, "error", "http_" + std::to_string(response.status));
        cJSON_Delete(json);
        return nullptr;
    }
    return json;
}
}  // namespace

std::string JsonString(cJSON* object, const char* key, const std::string& fallback) {
    cJSON* value = cJSON_GetObjectItemCaseSensitive(object, key);
    return cJSON_IsString(value) && value->valuestring ? value->valuestring : fallback;
}

cJSON* DeviceStart(std::string& error) {
    std::string body = Form({{"client_id", CLIENT_ID}, {"scope", SCOPES},
                              {"device_name", "NOTE4"}});
    http::Response response = http::Request("POST", std::string(BASE) + "/oauth/device_authorization", "", body);
    return Parse(response, error);
}

cJSON* DevicePoll(const std::string& device_code, std::string& error) {
    std::string body = Form({{"grant_type", "urn:ietf:params:oauth:grant-type:device_code"},
                              {"device_code", device_code}, {"client_id", CLIENT_ID}});
    http::Response response = http::Request("POST", std::string(BASE) + "/oauth/token", "", body);
    cJSON* json = Parse(response, error);
    if (!json) return nullptr;
    if (!JsonString(json, "access_token").empty() && !JsonString(json, "refresh_token").empty())
        return json;
    cJSON_Delete(json);
    return nullptr;
}
}  // namespace echo
