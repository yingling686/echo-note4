#pragma once
#include <algorithm>
#include <iterator>
#include <cstdint>
#include "qimen_tables.h"
namespace ui { class Canvas; }
namespace qimen {
// UTC timestamp at 2000-01-01 00:00 in Beijing. All calendar arithmetic is CST.
constexpr int64_t epoch=946656000;
constexpr int64_t end=epoch+36525LL*86400;
constexpr int64_t Minute(int64_t t) { return t-t%60; }
struct View {
    int64_t selected=0;
    int draw=0;
    void Step(int direction,int64_t now) {
        if (draw) { selected=0; draw=0; if (direction<0) return; }
        const int64_t t=(selected?selected:Minute(now))+direction*7200;
        if(t>=epoch && t<end) selected=t;
    }
    void Draw(int id,int64_t now) { selected=Minute(now); draw=id; }
};
struct Chart {
    int pillars[4]; // 0 = 甲子
    int term,termDay,month,lunarDay,board;
    const uint8_t* row;
};
inline bool Calculate(int64_t now,int draw,Chart& out) {
    if(now<epoch || now>=end || draw<0 || draw>60) return false;
    const int64_t seconds=Minute(now)-epoch;
    const int days=seconds/86400, hour=seconds%86400/3600;
    const uint32_t stamp=uint32_t(seconds+366*86400);
    const int term=int(std::upper_bound(std::begin(table::terms),std::end(table::terms),stamp)-table::terms)-1;
    const int month=int(std::upper_bound(std::begin(table::starts),std::end(table::starts),days+31)-table::starts)-1;
    if(term<0 || month<0) return false;
    out.term=term%24;
    out.termDay=(stamp-table::terms[term])/86400+1;
    out.month=table::monthsById[month];
    out.lunarDay=days+31-table::starts[month]+1;
    const int year=1999+term/24;
    out.pillars[0]=(year-1924)%60;
    out.pillars[1]=((year-1924)*12+out.term/2+2)%60;
    // SCC uses the next day pillar starting at 23:00.
    out.pillars[2]=(54+days+(hour==23))%60;
    out.pillars[3]=draw ? draw-1 : (48+days*12+(hour+1)/2)%60;
    out.board=table::ju[out.term*3+(out.pillars[2]%15)/5];
    out.row=table::boards[out.board*60+out.pillars[3]];
    return true;
}
void Render(ui::Canvas& canvas,const View& view,int64_t now);
} // namespace qimen
