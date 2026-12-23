#include "ui_pages.h"

#include <algorithm>
#include <array>
#include <cstdio>
#include <string>
#include <vector>

namespace ui {
namespace {
void Header(Canvas& c, const char* title, const echo::Data& data) {
    c.Text(14, 10, title, 22, 0, 150);
    DrawStatus(c, data.power);
    c.Line(14, 40, 386, 40, 0);
}

void Footer(Canvas& c, const char* text = "上下翻页     确认切换栏目", int size = 15) {
    c.Line(14, 264, 386, 264, 0);
    c.Text(15, 274, text, size, 4, 370);
}

std::vector<std::string> Wrap(Canvas& c, const std::string& text, int size, int width, size_t limit=0) {
    std::vector<std::string> lines;
    size_t start = 0;
    while (start < text.size()) {
        size_t end = text.find('\n', start);
        if (end == std::string::npos) end = text.size();
        std::string paragraph = text.substr(start, end - start);
        std::string line;
        // UTF-8 boundaries: never split a multi-byte character.
        size_t pos = 0;
        while (pos < paragraph.size()) {
            size_t next = pos + 1;
            while (next < paragraph.size() && (static_cast<unsigned char>(paragraph[next]) & 0xc0) == 0x80) ++next;
            std::string candidate = line + paragraph.substr(pos, next - pos);
            if (!line.empty() && c.TextWidth(candidate.c_str(), size) > width) {
                lines.push_back(line);
                if (limit && lines.size()>=limit) return lines;
                line = paragraph.substr(pos, next - pos);
            } else {
                line = candidate;
            }
            pos = next;
        }
        lines.push_back(line);
        if (limit && lines.size()>=limit) return lines;
        start = end + 1;
    }
    if (text.empty()) lines.push_back("");
    return lines;
}
}  // namespace

void ShowTodoPage(Canvas& c, const echo::Data& data, int page) {
    c.Clear(15);
    int pages = std::max(1, int((data.todos.size() + 3) / 4));
    page = std::max(0, std::min(page, pages - 1));
    Header(c, "待办清单", data);
    if (data.todos.empty()) {
        c.Text(20, 72, "清单暂无待办", 20, 0, 350);
        c.Text(20, 110, data.status.c_str(), 15, 6, 350);
    }
    int begin = page * 4;
    int count = std::min(4, int(data.todos.size()) - begin);
    for (int row = 0; row < count; ++row) {
        int y = 48 + row * 52;
        char number[16];
        std::snprintf(number, sizeof(number), "%d", begin + row + 1);
        c.Rect(13, y + 3, 29, 20, 13, true);
        c.Text(27 - c.TextWidth(number, 14) / 2, y + 6, number, 14, 1, 29);
        auto lines = Wrap(c, data.todos[begin + row], 18, 330);
        for (int i = 0; i < std::min<int>(2, lines.size()); ++i)
            c.Text(51, y + 4 + i * 22, lines[i].c_str(), 18, 0, 338);
        if (row + 1 < count) c.Line(14, y + 48, 386, y + 48, 0);
    }
    Footer(c);
}

namespace {
// Fit the last visible line without splitting a UTF-8 character.
std::string Ellipsize(Canvas& c, const std::string& text, int size, int width) {
    size_t pos=0;
    const int available=width-c.TextWidth("…",size);
    while(pos<text.size()) {
        size_t next=pos+1;
        while(next<text.size() && (static_cast<unsigned char>(text[next])&0xc0)==0x80) ++next;
        if(c.TextWidth(text.substr(0,next).c_str(),size)>available) break;
        pos=next;
    }
    return text.substr(0,pos)+"…";
}
} // namespace

int CardPageCount(Canvas&, const echo::Data& data) {
    return std::max(1,int(data.cards.size()));
}

void ShowCardPage(Canvas& c, const echo::Data& data, int page) {
    c.Clear(15);
    Header(c,"日常",data);
    const int count=CardPageCount(c,data);
    page=std::clamp(page,0,count-1);
    if(data.cards.empty()) {
        c.Text(20,72,"暂无内容",20,0,350);
    } else {
        const auto& card=data.cards[page];
        const auto split=card.rfind("\n#");
        const std::string body=card.substr(0,split);
        std::string tags=split==std::string::npos ? "" : card.substr(split+1);
        constexpr size_t rows=7;
        constexpr int width=362;
        auto lines=Wrap(c,body,20,width,rows+1);
        const bool clipped=lines.size()>rows;
        if(clipped) lines[rows-1]=Ellipsize(c,lines[rows-1],20,width);
        for(size_t i=0;i<std::min(rows,lines.size());++i)
            c.Text(19,51+int(i)*26,lines[i].c_str(),20,1,width);
        const char* hint="在 Echo App 查看全文";
        const int hintWidth=clipped ? c.TextWidth(hint,15) : 0;
        const int tagWidth=width-(clipped ? hintWidth+10 : 0);
        if(c.TextWidth(tags.c_str(),17)>tagWidth) tags=Ellipsize(c,tags,17,tagWidth);
        if(!tags.empty()) c.Text(19,237,tags.c_str(),17,4,tagWidth);
        if(clipped) c.Text(381-hintWidth,238,hint,15,4,hintWidth);
    }
    Footer(c,("第 "+std::to_string(page+1)+"/"+std::to_string(count)+" 页  上下翻页  确认切换").c_str(),16);
}

void ShowComicPage(Canvas& c, const echo::Data& data, int page) {
    (void)data;
    (void)page;
    c.Clear(15);
}

void ShowCalendarPage(Canvas& c, const echo::Data& data, int focus_rule, bool armed) {
    c.Clear(15);
    int year = std::atoi(data.day.substr(0, 4).c_str());
    int month = std::atoi(data.day.substr(5, 2).c_str());
    int today = std::atoi(data.day.substr(8, 2).c_str());
    int days = 31;
    if (month == 2) days = (year % 4 == 0 && (year % 100 != 0 || year % 400 == 0)) ? 29 : 28;
    else if (month == 4 || month == 6 || month == 9 || month == 11) days = 30;
    int review_count = data.review.size();
    c.Text(8, 7, (std::to_string(year) + "年" + std::to_string(month) + "月课表").c_str(), 17, 0, 155);
    DrawStatus(c, data.power);

    int focus_day = focus_rule >= 0 ? focus_rule / 8 : 0;
    int focus_slot = focus_rule >= 0 ? focus_rule % 8 : -1;
    const int left = 43, right = 399, top = 34;
    const int header_h = 30, row_h = 25;
    auto x_of = [&](int day) { return left + (day - 1) * (right - left) / days; };
    auto center_text = [&](int x0, int x1, int y, const std::string& text, int size, int ink) {
        int width = c.TextWidth(text.c_str(), size);
        c.Text(x0 + std::max(0, (x1 - x0 - width) / 2), y, text.c_str(), size, ink, 1000);
    };

    c.Rect(0, top, 400, header_h, 13, true);
    c.Text(3, top + 10, "时间", 10, 0, 38);
    for (int day = 1; day <= days; ++day) {
        int x0 = x_of(day), x1 = x_of(day + 1);
        int width = std::max(1, x1 - x0);
        if (day == today) c.Rect(x0, top, width, header_h, 0, true);
        int ink = day == today ? 15 : 0;
        if (day < 10) {
            center_text(x0, x1, top + 10, std::to_string(day), 10, ink);
        } else {
            center_text(x0, x1, top + 2, std::to_string(day / 10), 10, ink);
            center_text(x0, x1, top + 14, std::to_string(day % 10), 10, ink);
        }
        c.Line(x0, top, x0, top + header_h + 8 * row_h, 0);
    }

    for (int rule = 0; rule < 8; ++rule) {
        int y = top + header_h + rule * row_h;
        c.Text(2, y + 8, data.rules[rule].start.c_str(), 10, 0, 39);
        c.Line(0, y, 399, y, 0);
        for (int day = 1; day <= days; ++day) {
            int x0 = x_of(day), x1 = x_of(day + 1);
            std::pair<int, int> slot{day, rule};
            int cx = (x0 + x1) / 2;
            if (data.marked.count(slot)) {
                c.Line(x0 + 2, y + 13, cx, y + 17, 0);
                c.Line(cx, y + 17, x1 - 2, y + 7, 0);
            } else if (data.review.count(slot)) {
                bool focused = day == focus_day && rule == focus_slot;
                if (focused) c.Rect(x0 + 1, y + 1, std::max(1, x1 - x0 - 2), row_h - 2, 0, true);
                center_text(x0, x1, y + 5, "?", 13, focused ? 15 : 0);
            }
        }
    }
    c.Rect(0, top, 399, header_h + 8 * row_h, 0, false);
    c.Line(8, 268, 392, 268, 0);

    std::string hint = review_count ? "上下选择待核，确认两次打卡" : "确认切换栏目，上下翻页";
    if (focus_slot >= 0) {
        auto hit = data.review.find({focus_day, focus_slot});
        if (hit != data.review.end())
            hint = std::to_string(focus_day) + "日 第" + std::to_string(focus_slot + 1) +
                   "节 " + hit->second.span + (armed ? " 再按确认打卡" : " 确认两次打卡");
    }
    c.Text(9, 276, hint.c_str(), 10, 0, 292);
    std::string counts = "已上" + std::to_string(data.marked.size()) + " 待核" + std::to_string(review_count);
    c.Text(306, 276, counts.c_str(), 10, 0, 88);
}
}  // namespace ui
