#pragma once
#include <cstdint>
#include <cstddef>
#include <string>
#include <vector>
#include "echo_data.h"
#include "power.h"

namespace ui {
constexpr int W = 400;
constexpr int H = 300;

class Canvas {
public:
    Canvas();
    void Clear(int gray = 15);
    void Pixel(int x, int y, int gray);
    void Rect(int x, int y, int w, int h, int gray, bool fill = false);
    void Line(int x0, int y0, int x1, int y1, int gray);
    int TextWidth(const char* text, int size) const;
    int Text(int x, int y, const char* text, int size = 20, int gray = 0,
             int max_width = 380);
    int TextFit(int x, int y, const char* text, int size, int gray, int max_width);
    const uint8_t* MonoFrame();
    const uint8_t* GrayFrame(bool comic=false);
    uint8_t* Row(int y) { return surface_.data()+y*W; }
private:
    const std::uint8_t* Font(int size) const;
    std::vector<uint8_t> surface_;
    std::uint8_t gray_[60000];
    std::uint8_t mono_[15000];
};

void ShowBootPage(Canvas& c);
void ShowSetupPage(Canvas& c, const std::string& code, const std::string& url,
                   const std::string& status, const std::string& label = "设备码");
void ShowTodoPage(Canvas& c, const echo::Data& data, int page);
void ShowCardPage(Canvas& c, const echo::Data& data, int page);
int CardPageCount(Canvas& c, const echo::Data& data);
void ShowComicPage(Canvas& c, const echo::Data& data, int page);
void ShowCalendarPage(Canvas& c, const echo::Data& data, int focus_rule = -1, bool armed=false);
void ShowClockPage(Canvas& c, const power::Status& power);
void DrawStatus(Canvas& c, const power::Status& power, bool light = false);
}  // namespace ui
