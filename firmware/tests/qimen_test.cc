#include "../main/qimen.h"
#include <cassert>
#include <iostream>
int main(){
    qimen::View view;
    view.Draw(31,qimen::epoch+12000);
    view.Step(-1,qimen::epoch+12000);
    assert(!view.selected && !view.draw);
    view.Step(1,qimen::epoch+12000);
    assert(view.selected==qimen::epoch+19200);
    qimen::Chart a{};
    assert(!qimen::Calculate(qimen::epoch-1,0,a));
    assert(!qimen::Calculate(qimen::end,0,a));
    for(int64_t t=qimen::epoch; t<qimen::end; t+=86400) {
        assert(qimen::Calculate(t,0,a));
        assert(a.lunarDay>0 && a.lunarDay<=30 && a.termDay>0 && a.termDay<=17);
        assert(a.board>=0 && a.board<18);
    }
    int64_t t; int draw;
    while(std::cin>>t>>draw){
        assert(qimen::Calculate(t,draw,a));
        for(int p:a.pillars) std::cout<<p+1<<' ';
        std::cout<<a.term<<' '<<a.termDay<<' '<<a.lunarDay<<' '<<a.board;
        for(int i=0;i<35;i++) std::cout<<' '<<int(a.row[i]);
        std::cout<<'\n';
    }
}
