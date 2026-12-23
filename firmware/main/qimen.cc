#include "qimen.h"
#include "ui.h"
#include <cstdio>
#include <ctime>
#include <string>

namespace qimen {
namespace {
constexpr const char* stems[]={"","甲","乙","丙","丁","戊","己","庚","辛","壬","癸"};
constexpr const char* branches[]={"子","丑","寅","卯","辰","巳","午","未","申","酉","戌","亥"};
constexpr const char* labels[]={"年","月","日","时"};
int Hidden(int pillar) { return pillar%10==0 ? 5 : pillar%10+1; }
}
void Render(ui::Canvas& c,const View& view,int64_t now) {
    c.Clear();
    const int64_t selected=view.selected ? view.selected : now;
    Chart a{};
    if (!Calculate(selected,view.draw,a)) {
        c.Text(18,35,"奇门排盘",22);
        c.Text(18,108,"请检查网络校时，支持 2000 至 2099 年",18);
        c.Text(18,268,"确认切换栏目",15,4);
        return;
    }
    std::time_t local=selected+8*3600;
    std::tm t{};
    gmtime_r(&local,&t);
    char buf[96];
    std::strftime(buf,sizeof buf,"%Y-%m-%d %H:%M",&t);
    c.Text(5,5,buf,15);
    std::snprintf(buf,sizeof buf,"%s%d日  %s第%d天",table::months[a.month],a.lunarDay,
                  table::names[a.term],a.termDay);
    c.Text(395-c.TextWidth(buf,13),6,buf,13);
    c.Line(5,25,394,25,6);
    for(int i=0;i<4;++i) {
        int p=a.pillars[i];
        std::string pair=std::string(stems[p%10+1])+branches[p%12];
        c.Text(5,39+i*59,pair.c_str(),42);
        if(i==2) c.Text(6,39+i*59,pair.c_str(),42);
        c.Text(95,58+i*59,labels[i],17);
    }
    const auto* r=a.row;
    auto stem=[&](int x,int y,int id,bool sky) {
        if(!id) return;
        bool day=sky && id==Hidden(a.pillars[2]);
        if(day || (sky && id==Hidden(a.pillars[3]))) c.Rect(x-1,y-2,18,20,0,day);
        c.Text(x,y,stems[id],16,day?15:0);
    };
    for(int i=0;i<9;++i) {
        const int x=121+(i%3)*91, y=29+(i/3)*79;
        c.Rect(x,y,92,80,0);
        if(i==4) {
            std::snprintf(buf,sizeof buf,"%s%d局",a.board<9?"阳遁":"阴遁",a.board%9+1);
            c.Text(x+5,y+5,buf,14);
            if(view.draw) {
                int p=a.pillars[3];
                std::snprintf(buf,sizeof buf,"抽%s%s",stems[p%10+1],branches[p%12]);
            } else std::snprintf(buf,sizeof buf,"时家转盘");
            c.Text(x+5,y+24,buf,14);
            std::snprintf(buf,sizeof buf,"符%s 使%.3s",table::stars[r[0]]+3,table::doors[r[1]]);
            c.Text(x+5,y+44,buf,13);
            c.Text(x+65,y+56,stems[r[2]],20);
            continue;
        }
        const int n=i-(i>4);
        const auto* p=r+3+4*n;
        const int god=p[0]>>4, flags=p[1];
        c.Text(x+4,y+4,table::gods[god],18);
        if(god==1) c.Text(x+5,y+4,table::gods[god],18);
        c.Text(x+44,y+7,table::palaces[n],10,4);
        if(flags&16) c.Text(x+66,y+6,"○",10);
        if(flags&32) c.Text(x+78,y+6,"马",10);
        c.Text(x+4,y+28,table::stars[p[0]&15],18);
        if(flags&64) {
            c.Rect(x+2,y+49,40,24,0);
            c.Text(x+5,y+52,table::doors[flags&15],18);
        }
        c.Text(x+4,y+52,table::doors[flags&15],18);
        for(int k=0;k<2;k++) {
            stem(x+56,y+29+k*24,p[2+k]>>4,k==0);
            stem(x+73,y+29+k*24,p[2+k]&15,k==0);
        }
    }
    const char* mode=view.draw?"随机盘  上键回此时":view.selected?"选时盘  上下切时辰":"时间盘  上下切时辰";
    c.Text(5,277,mode,13);
    c.Text(216,277,"长按确认抽盘  短按切页",13,3);
}
} // namespace qimen
