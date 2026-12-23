#include "../main/energy.h"
#include <cassert>
using namespace energy;
int main() {
    constexpr int64_t midnight=20000LL*86400-28800;
    for (int s=0; s<86400; ++s) {
        auto t=midnight+s;
        assert(Night(t)==(s<25200 || s>=82800));
        if(Night(t)) {
            assert(ToMorning(t)>0 && ToMorning(t)<=28800);
            assert(LocalSecond(t+ToMorning(t))==25200);
        } else {
            assert(ToNight(t)>0 && LocalSecond(t+ToNight(t))==82800);
        }
    }
    assert(!Night(0));
    Schedule plan(true,0);
    assert(plan.NextSync()==300000 && plan.nextPage==120000);
    assert(!plan.SleepTonight(midnight,900000));
    plan.plugged=false;
    assert(plan.NextSync()==900000);
    assert(plan.SleepTonight(midnight,120000));
    plan.Touch(120100);
    assert(!plan.SleepTonight(midnight,240099));
    assert(plan.SleepTonight(midnight,240100));
    assert(!plan.SleepTonight(midnight+25200,240100));
    plan.lastSync=5000000000LL;
    plan.plugged=true;
    assert(plan.NextSync()==5000300000LL);
    plan.plugged=false;
    assert(plan.NextSync()==5000900000LL);
}
