#pragma once
#include <cstdint>

namespace energy {
constexpr int64_t kPage=120000;
constexpr int64_t Period(bool external) { return external ? 300000 : 900000; }
constexpr int LocalSecond(int64_t utc) { return int((utc+28800)%86400); }
constexpr bool Night(int64_t utc) {
    return utc>=1700000000 && (LocalSecond(utc)>=23*3600 || LocalSecond(utc)<7*3600);
}
constexpr int ToMorning(int64_t utc) { return (7*3600-LocalSecond(utc)+86400)%86400; }
constexpr int ToNight(int64_t utc) { return (23*3600-LocalSecond(utc)+86400)%86400; }
struct Schedule {
    bool plugged;
    int64_t lastSync, nextPage, awakeUntil;
    Schedule(bool ext,int64_t now):plugged(ext),lastSync(now),nextPage(now+kPage),awakeUntil(now+kPage){}
    int64_t NextSync() const { return lastSync+Period(plugged); }
    void Touch(int64_t now) { nextPage=awakeUntil=now+kPage; }
    bool SleepTonight(int64_t utc,int64_t ms) const {
        return !plugged && Night(utc) && ms>=awakeUntil;
    }
};
} // namespace energy
