#pragma once
#include <cstdint>
#include <map>
#include <set>
#include <string>
#include <vector>
#include "power.h"
#include "cJSON.h"

namespace echo {
struct Date { int year = 1970, month = 1, day = 1; };
struct Time { int64_t epoch = 0; int hour = 0, minute = 0; Date date; };
struct Event {
    std::string id, title, summary, start, end;
    std::vector<std::string> tags;
};
struct Rule { std::string name, start, end; };
struct Hit { std::string status, span, why; };

Time ParseIso(const std::string& text);
Time AtBeijing(const Date& day, const std::string& hhmm);
Date Today();
int Weekday(const Date& day);
int64_t DaysFromCivil(int y, int m, int d);
std::string IsoDate(const Date& d);
std::string Clean(const std::string& value);

class Client {
public:
    Client();
    bool authorized() const { return !refresh_.empty(); }
    cJSON* Get(const std::string& path, const std::map<std::string, std::string>& params,
               std::string& error);
    bool Refresh(std::string& error);
private:
    std::string access_, refresh_;
    int64_t expires_ = 0;
    void Save(cJSON* token);
};

struct Data {
    std::vector<std::string> todos;
    std::vector<std::string> cards;
    std::vector<std::string> comics;  // At most one URL: newest illustrated diary only.
    std::vector<Rule> rules;
    std::set<std::pair<int, int>> marked;
    std::map<std::string, std::set<int>> confirmed;
    std::map<std::pair<int, int>, Hit> review;
    std::string day;
    std::string status = "正在同步";
    power::Status power;
};

void InitOffline(Data& data);
bool Sync(Client& api, Data& data, std::string& error);
void ConfirmReview(Data& data, int day, int rule);
bool NextReview(const Data& data, int& day, int& rule, int direction);
}  // namespace echo
