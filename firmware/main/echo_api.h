#pragma once
#include <string>
#include "cJSON.h"

namespace echo {
constexpr const char* CLIENT_ID = "01KZ811QEVV9ZYBQM3NXYXQT8Z";
constexpr const char* SCOPES =
    "profile daily:read diary:read muse:read "
    "todo:read";

// Returns newly allocated cJSON object; caller deletes with cJSON_Delete.
cJSON* DeviceStart(std::string& error);
// Returns token object on success, null for pending. error receives fatal code.
cJSON* DevicePoll(const std::string& device_code, std::string& error);

std::string JsonString(cJSON* object, const char* key, const std::string& fallback = "");
}  // namespace echo
