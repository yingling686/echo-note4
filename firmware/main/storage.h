#pragma once
#include <string>

namespace storage {
void InitNvs();
std::string ReadText(const char* path);
bool WriteText(const char* path, const std::string& data);
std::string Credentials();
void SaveCredentials(const std::string& json);
std::string StateText();
void SaveStateText(const std::string& json);
std::string WifiSsid();
std::string WifiPassword();
void SaveWifi(const std::string& ssid, const std::string& password);
}  // namespace storage
