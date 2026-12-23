#pragma once
#include <string>

namespace net {
bool StopWiFi();
void MaintainWiFi();
bool ConnectWiFi(const char* ssid, const char* password, int timeout_ms = 30000);
bool SynchronizeTime(int timeout_ms = 20000);
std::string LocalDate();  // YYYY-MM-DD, UTC+8
std::string LocalTime();
// Blocks until the provisioning form is submitted. Returns the new credentials.
bool ProvisionWiFi(std::string& ssid, std::string& password, int timeout_ms = 600000);
std::string ProvisioningSsid();
}  // namespace net
