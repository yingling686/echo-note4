#include "ui.h"
#include "gray16.h"

#include <algorithm>
#include <cstring>
#include <ctime>
#include <string>

extern "C" {
extern const uint8_t _binary_f10_bin_start[];
extern const uint8_t _binary_f13_bin_start[];
extern const uint8_t _binary_f14_bin_start[];
extern const uint8_t _binary_f15_bin_start[];
extern const uint8_t _binary_f16_bin_start[];
extern const uint8_t _binary_f17_bin_start[];
extern const uint8_t _binary_f18_bin_start[];
extern const uint8_t _binary_f20_bin_start[];
extern const uint8_t _binary_f22_bin_start[];
extern const uint8_t _binary_f36_bin_start[];
extern const uint8_t _binary_f42_bin_start[];
extern const uint8_t _binary_f88_bin_start[];
}

namespace ui {
namespace {
uint16_t Be16(const uint8_t* p) { return (p[0] << 8) | p[1]; }
uint32_t Be32(const uint8_t* p) {
    return (uint32_t(p[0]) << 24) | (uint32_t(p[1]) << 16) |
           (uint32_t(p[2]) << 8) | p[3];
}

uint32_t DecodeUtf8(const char*& p) {
    const auto* s = reinterpret_cast<const unsigned char*>(p);
    uint32_t cp;
    int n;
    if (s[0] < 0x80) { cp = s[0]; n = 1; }
    else if ((s[0] & 0xe0) == 0xc0) { cp = s[0] & 0x1f; n = 2; }
    else if ((s[0] & 0xf0) == 0xe0) { cp = s[0] & 0x0f; n = 3; }
    else if ((s[0] & 0xf8) == 0xf0) { cp = s[0] & 0x07; n = 4; }
    else { ++p; return 0xfffd; }
    for (int i = 1; i < n; ++i) {
        if ((s[i] & 0xc0) != 0x80) { ++p; return 0xfffd; }
        cp = (cp << 6) | (s[i] & 0x3f);
    }
    p += n;
    return cp;
}

void SetPixel(uint8_t* buf, int x, int y, int gray) {
    if (x < 0 || x >= W || y < 0 || y >= H) return;
    buf[y*W+x] = gray*17;
}

void DrawHLine(uint8_t* buf, int x0, int x1, int y, int gray) {
    for (int x = std::max(0, x0); x <= std::min(W - 1, x1); ++x)
        SetPixel(buf, x, y, gray);
}
}  // namespace

Canvas::Canvas() : surface_(W*H,255) {}

const uint8_t* Canvas::GrayFrame(bool comic) {
    static gray16::Encoder<W> encoder;
    encoder.Pack(surface_.data(),H,gray_,comic);
    return gray_;
}

void Canvas::Clear(int gray) {
    std::fill(surface_.begin(),surface_.end(),gray*17);
}

void Canvas::Pixel(int x, int y, int gray) { SetPixel(surface_.data(), x, y, gray > 15 ? gray >> 4 : gray); }

void Canvas::Rect(int x, int y, int w, int h, int gray, bool fill) {
    gray = gray > 15 ? gray >> 4 : gray;
    if (fill) {
        for (int yy = y; yy < y + h; ++yy)
            DrawHLine(surface_.data(), x, x + w - 1, yy, gray);
    } else {
        DrawHLine(surface_.data(), x, x + w - 1, y, gray);
        DrawHLine(surface_.data(), x, x + w - 1, y + h - 1, gray);
        for (int yy = y; yy < y + h; ++yy) {
            Pixel(x, yy, gray);
            Pixel(x + w - 1, yy, gray);
        }
    }
}

void Canvas::Line(int x0, int y0, int x1, int y1, int gray) {
    gray = gray > 15 ? gray >> 4 : gray;
    int dx = std::abs(x1 - x0), sx = x0 < x1 ? 1 : -1;
    int dy = -std::abs(y1 - y0), sy = y0 < y1 ? 1 : -1;
    int err = dx + dy;
    while (true) {
        Pixel(x0, y0, gray);
        if (x0 == x1 && y0 == y1) break;
        int e2 = 2 * err;
        if (e2 >= dy) { err += dy; x0 += sx; }
        if (e2 <= dx) { err += dx; y0 += sy; }
    }
}

const uint8_t* Canvas::Font(int size) const {
    if (size <= 10) return _binary_f10_bin_start;
    if (size <= 13) return _binary_f13_bin_start;
    if (size <= 14) return _binary_f14_bin_start;
    if (size <= 15) return _binary_f15_bin_start;
    if (size <= 16) return _binary_f16_bin_start;
    if (size <= 17) return _binary_f17_bin_start;
    if (size <= 18) return _binary_f18_bin_start;
    if (size <= 20) return _binary_f20_bin_start;
    if (size <= 22) return _binary_f22_bin_start;
    if (size <= 36) return _binary_f36_bin_start;
    if (size <= 42) return _binary_f42_bin_start;
    return _binary_f88_bin_start;
}

// EFNT v2, 13-byte records. See tools/desktop_fonts.py.
static constexpr int kRecord = 13;
static const uint8_t* Lookup(const uint8_t* base, uint32_t cp) {
    uint32_t lo=0, hi=Be32(base+8);
    while (lo<hi) {
        uint32_t mid=(lo+hi)/2;
        const uint8_t* rec=base+16+mid*kRecord;
        uint32_t key=Be32(rec);
        if (key==cp) return rec;
        if (key<cp) lo=mid+1; else hi=mid;
    }
    return nullptr;
}

int Canvas::TextWidth(const char* text, int size) const {
    const uint8_t* base=Font(size);
    int width=0;
    while (*text) {
        const auto* g=Lookup(base,DecodeUtf8(text));
        width+=g ? Be16(g+7) : size*64;
    }
    return (width+32)/64;
}

int Canvas::Text(int x, int y, const char* text, int size, int gray, int max_width) {
    const uint8_t* base=Font(size);
    const uint8_t* pixels=base+16+Be32(base+8)*kRecord;
    const int ink=gray>15 ? gray : gray*17;
    int cursor=0;
    // Pillow's "lt" anchor aligns the highest glyph in the string to y.
    int top=size;
    for (const char* p=text; *p;) {
        const auto* g=Lookup(base,DecodeUtf8(p));
        if (g && g[10]) top=std::min(top,int(int8_t(g[12])));
    }
    while (*text) {
        const auto* g=Lookup(base,DecodeUtf8(text));
        int advance=g ? Be16(g+7) : size*64;
        if ((cursor+advance+32)/64>max_width) break;
        int left=x+(cursor+32)/64;
        cursor+=advance;
        if (!g) continue;
        const auto* mask=pixels+(Be32(g+4)>>8);
        int w=g[9], h=g[10];
        left+=int8_t(g[11]);
        for (int r=0; r<h; ++r) {
            int yy=y+int8_t(g[12])-top+r;
            if (yy<0 || yy>=H) continue;
            auto* line=Row(yy);
            for (int c=0; c<w; ++c) {
                int xx=left+c, i=r*w+c;
                if (xx<0 || xx>=W) continue;
                int a=(mask[i/2]>>((i&1)?0:4))&15;
                line[xx]=(line[xx]*(15-a)+ink*a+7)/15;
            }
        }
    }
    return (cursor+32)/64;
}

const uint8_t* Canvas::MonoFrame() {
    GrayFrame();
    std::memset(mono_, 0xff, sizeof(mono_));
    static const int thresholds[4] = {6, 8, 10, 7};
    for (int y = 0; y < H; ++y) {
        for (int x = 0; x < W; ++x) {
            uint8_t pair = gray_[y * 200 + x / 2];
            int level = (x & 1) ? (pair & 15) : (pair >> 4);
            if (level < thresholds[(x + y) & 3])
                mono_[y * 50 + x / 8] &= ~(0x80 >> (x & 7));
        }
    }
    return mono_;
}

void DrawStatus(Canvas& c, const power::Status& power, bool light) {
    std::time_t now = std::time(nullptr) + 8 * 3600;
    std::tm tm = {};
    gmtime_r(&now, &tm);
    char stamp[32];
    std::snprintf(stamp, sizeof(stamp), "%02d-%02d %02d:%02d",
                  tm.tm_mon + 1, tm.tm_mday, tm.tm_hour, tm.tm_min);
    int ink = light ? 15 : 0;
    c.Text(172, 16, stamp, 13, ink, 128);
    if (power.percent >= 0) {
        std::string pct = std::to_string(power.percent) + "%";
        c.Text(302, 17, pct.c_str(), 10, ink, 34);
    } else {
        c.Text(302, 17, power.charging ? "充电" : "--", 10, ink, 34);
    }
    int x = 344, y = 15;
    c.Rect(x, y, 28, 14, ink, false);
    c.Rect(x + 29, y + 4, 3, 6, ink, true);
    if (power.percent > 0) {
        int width = std::max(1, 24 * std::min(100, power.percent) / 100);
        c.Rect(x + 2, y + 2, width, 10, ink, true);
    }
    if (power.charging) c.Text(x + 8, y - 1, "!", 13, light ? 0 : 15, 16);
}

void ShowClockPage(Canvas& c, const power::Status& power) {
    c.Clear(15);
    DrawStatus(c, power);
    c.Line(14, 40, 386, 40, 0);
    std::time_t now = std::time(nullptr) + 8 * 3600;
    std::tm tm = {};
    gmtime_r(&now, &tm);
    char hm[16], date[48];
    std::snprintf(hm, sizeof(hm), "%02d:%02d", tm.tm_hour, tm.tm_min);
    std::snprintf(date, sizeof(date), "%d年%d月%d日", tm.tm_year + 1900, tm.tm_mon + 1, tm.tm_mday);
    static const char* weekdays[] = {"星期日", "星期一", "星期二", "星期三", "星期四", "星期五", "星期六"};
    int width = c.TextWidth(hm, 88);
    c.Text((400 - width) / 2, 76, hm, 88, 0, 390);
    c.Line(58, 190, 342, 190, 0);
    width = c.TextWidth(date, 22);
    c.Text((400 - width) / 2, 207, date, 22, 0, 360);
    width = c.TextWidth(weekdays[tm.tm_wday], 17);
    c.Text((400 - width) / 2, 241, weekdays[tm.tm_wday], 17, 5, 300);
    if (power.voltage_mv > 0) {
        std::string battery = (power.charging ? "充电中  " : power.full ? "已充满  " : "") +
            std::to_string(power.percent) + "%  " + std::to_string(power.voltage_mv) + " mV";
        width = c.TextWidth(battery.c_str(), 13);
        c.Text((400 - width) / 2, 273, battery.c_str(), 13, 8, 360);
    }
}

void ShowBootPage(Canvas& c) {
    c.Clear(15);
    c.Text(20, 14, "Echo 独立固件", 22, 0, 360);
    c.Line(14, 43, 386, 43, 0);
    c.Text(22, 70, "屏幕与中文字库验证成功", 20, 0, 356);
    c.Text(22, 112, "待办清单 · 日常 · 月课表打卡", 17, 0, 356);
    c.Text(22, 150, "Wi-Fi 与 Echo 授权将在下一步配置", 15, 5, 356);
    c.Rect(22, 202, 356, 42, 14, true);
    c.Text(36, 212, "400 × 300   16 MB Flash   8 MB PSRAM", 13, 0, 330);
    c.Text(22, 266, "ZECTRIX NOTE4 / ESP32-S3", 13, 8, 350);
}

void ShowSetupPage(Canvas& c, const std::string& code, const std::string& url,
                   const std::string& status, const std::string& label) {
    bool provisioning = url == "192.168.4.1";
    c.Clear(15);
    c.Text(14, 8, provisioning ? "Echo Wi‑Fi 配网" : "Echo 设备授权", 22, 0, 300);
    c.Text(300, 16, provisioning ? "待配网" : "待授权", 13, 8, 84);
    c.Line(14, 40, 386, 40, 0);
    c.Text(18, 50, label.c_str(), 14, 8, 70);
    c.Text(92, 46, code.empty() ? "等待生成" : code.c_str(), 22, 0, 286);
    c.Text(18, 88, provisioning ? "连接热点后访问：" : "在手机或浏览器打开：", 14, 5, 360);

    std::string line;
    int y = 119;
    for (char ch : url) {
        std::string candidate = line + ch;
        if (!line.empty() && c.TextWidth(candidate.c_str(), 13) > 360) {
            c.Text(18, y, line.c_str(), 13, 0, 364);
            y += 22;
            line.clear();
        }
        line += ch;
        if (y > 185) break;
    }
    if (!line.empty() && y <= 185) c.Text(18, y, line.c_str(), 13, 0, 364);
    c.Text(18, 220, status.c_str(), 15, 0, 360);
    c.Text(18, 246, provisioning ? "仅支持 2.4GHz Wi‑Fi，保存后自动重启" : "授权成功后自动进入待办与课表", 14, 5, 360);
    c.Line(14, 268, 386, 268, 0);
    c.Text(18, 276, "请保持 Wi-Fi 连接与设备供电", 13, 8, 360);
}
}  // namespace ui
