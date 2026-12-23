#pragma once
#include <cstdint>
#include <string>

namespace http {
struct Response {
    int status = 0;
    std::string body;
    std::string error;
    bool ok() const { return status >= 200 && status < 300; }
};

Response Request(const std::string& method, const std::string& url,
                 const std::string& bearer = "", const std::string& form = "");
struct Blob {
    uint8_t* data = nullptr;
    size_t size = 0;
    size_t capacity = 0;
    int status = 0;
    std::string error;
    ~Blob();
    Blob() = default;
    Blob(const Blob&) = delete;
    Blob& operator=(const Blob&) = delete;
    Blob(Blob&& other) noexcept;
    Blob& operator=(Blob&& other) noexcept;
};
bool Download(const std::string& url, Blob& out, size_t max_bytes = 8 * 1024 * 1024);
std::string UrlEncode(const std::string& value);
}  // namespace http
