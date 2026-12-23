#include "echo_data.h"
#include "echo_api.h"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <regex>

#include "esp_log.h"
#include "http.h"
#include "storage.h"

namespace echo {
namespace {
constexpr const char* BASE = "https://api.withecho.cn";
constexpr const char* TAG = "echo_data";

std::string Form(const std::map<std::string, std::string>& fields) {
    std::string out;
    for (const auto& [key, value] : fields) {
        if (value.empty()) continue;
        if (!out.empty()) out += '&';
        out += http::UrlEncode(key) + "=" + http::UrlEncode(value);
    }
    return out;
}

cJSON* ParseResponse(const http::Response& response, std::string& error) {
    if (!response.error.empty()) { error = "network_error"; return nullptr; }
    cJSON* json = cJSON_ParseWithLength(response.body.data(), response.body.size());
    if (!json) { error = "invalid_response"; return nullptr; }
    if (!response.ok()) {
        error = JsonString(json, "error", "http_" + std::to_string(response.status));
        cJSON_Delete(json);
        return nullptr;
    }
    return json;
}

bool ContainsAny(const std::string& text, const std::vector<const char*>& words) {
    for (const char* word : words) if (text.find(word) != std::string::npos) return true;
    return false;
}

std::vector<std::string> FindAll(const std::string& text, const std::vector<const char*>& words,
                                 int limit = 3) {
    std::vector<std::string> found;
    for (const char* word : words) {
        if (text.find(word) != std::string::npos &&
            std::find(found.begin(), found.end(), word) == found.end()) {
            found.emplace_back(word);
            if (int(found.size()) >= limit) break;
        }
    }
    return found;
}

std::string Join(const std::vector<std::string>& values, const char* separator) {
    std::string out;
    for (const auto& value : values) {
        if (!out.empty()) out += separator;
        out += value;
    }
    return out;
}

int OverlapMinutes(const Event& event, const Date& day, const Rule& rule) {
    Time a = ParseIso(event.start), b = ParseIso(event.end);
    Time x = AtBeijing(day, rule.start), y = AtBeijing(day, rule.end);
    int64_t start = std::max(a.epoch, x.epoch), end = std::min(b.epoch, y.epoch);
    return int(std::max<int64_t>(0, end - start) / 60);
}

Hit Evidence(const Rule& rule, const Event& event, const Time& now,
             const std::vector<Rule>& rules) {
    Hit none;
    if (Weekday(now.date) > 5) return none;
    Time end = AtBeijing(now.date, rule.end);
    if (now.epoch < end.epoch) return none;
    if (event.start.size()<16 || event.end.size()<16) return none;
    Time a = ParseIso(event.start), b = ParseIso(event.end);
    if (a.date.year != now.date.year || a.date.month != now.date.month ||
        a.date.day != now.date.day || b.epoch > now.epoch || b.epoch <= a.epoch) return none;
    int coverage = OverlapMinutes(event, now.date, rule);
    if (coverage < 10) return none;
    std::string text = Clean(event.title + "。" + event.summary);
    static const std::vector<const char*> excluded = {
        "旁听", "转述", "代为转达", "他人授课", "同事在", "同事正在", "同事带", "同事给", "同事上",
        "观摩", "讨论", "备课", "准备上课", "计划", "预计", "明天", "昨日", "昨天", "取消",
        "未完成", "没完成", "没有完成", "未下课", "没下课", "没有下课", "还没", "尚未",
        "将要", "如果", "?", "？", "明日", "下节课", "下一节课"};
    if (ContainsAny(text, excluded)) return none;
    bool course = ContainsAny(text, {"知动", "感统", "个训", "训练", "跳绳课"});
    bool teach = ContainsAny(text, {"指导", "引导", "口令", "纠正", "指令", "带领"});
    if (!teach) {
        static const std::regex teach_re("带.{0,12}(?:上|做|完成|练|训练)|给.{1,10}上");
        teach = std::regex_search(text, teach_re);
    }
    if (!course || !teach) return none;
    static const std::vector<const char*> actions = {
        "跳绳", "圈圈", "套圈", "拿圈", "捡圈", "半跪", "蹲起", "抬腿", "球拍",
        "跪走", "穿珠", "拍球", "仰卧起坐", "沙袋", "行走"};
    auto found_actions = FindAll(text, actions);
    static const std::vector<const char*> closings = {
        "下课", "课后", "课程结束", "课程顺利结束", "收尾", "收整教具", "收器材",
        "结束道别", "完成了一节", "完成了本节", "完成了全部训练", "完成一节",
        "完成本节", "完成全部训练", "训练已结束", "训练结束", "多轮训练完成"};
    std::string closing;
    for (const char* candidate : closings) {
        if (text.find(candidate) != std::string::npos) { closing = candidate; break; }
    }
    char span[40];
    std::snprintf(span, sizeof(span), "%02d:%02d–%02d:%02d", a.hour, a.minute, b.hour, b.minute);
    Hit hit;
    hit.span = span;
    hit.why = Join(found_actions, "、");
    int slots = 0;
    for (const auto& other : rules) if (OverlapMinutes(event, now.date, other) >= 10) ++slots;
    if (closing.empty()) {
        if (slots>1 && !found_actions.empty()) {
            hit.status = "待确认";
        } else hit.status = "缺少收尾";
        return hit;
    }
    hit.why += " / " + closing + " " + std::to_string(coverage) + "分";
    if (slots > 1) {
        hit.status = coverage >= 36 ? "已打卡" : "待确认";
    } else if (coverage < 20 || b.epoch > end.epoch + 15 * 60) {
        hit.status = "待确认";
    } else {
        hit.status = "已打卡";
    }
    return hit;
}

std::vector<Rule> DefaultRules() {
    static const char* starts[] = {"08:30", "09:25", "10:20", "11:15", "13:30", "14:25", "15:20", "16:15"};
    static const char* ends[] = {"09:15", "10:10", "11:05", "12:00", "14:15", "15:10", "16:05", "17:00"};
    std::vector<Rule> rules;
    for (int i = 0; i < 8; ++i) {
        Rule rule;
        rule.name = "第 " + std::to_string(i + 1) + " 节课";
        rule.start = starts[i]; rule.end = ends[i];
        rules.push_back(rule);
    }
    return rules;
}

std::string RuleTitle(const Rule& rule) {
    return rule.name + "  " + rule.start + "–" + rule.end;
}

void SaveManualChecks(const Data& data) {
    // Merge into storage to preserve earlier months and avoid unchanged writes.
    const std::string previous=storage::StateText();
    cJSON* root=cJSON_Parse(previous.c_str());
    if (!root) root=cJSON_CreateObject();
    for (const auto& [date, rules] : data.confirmed) {
        cJSON* day = cJSON_GetObjectItemCaseSensitive(root,date.c_str());
        if (!day) { day=cJSON_CreateObject(); cJSON_AddItemToObject(root,date.c_str(),day); }
        for (int rule : rules) {
            if (rule >= 0 && rule < int(data.rules.size()) && !cJSON_GetObjectItemCaseSensitive(day,RuleTitle(data.rules[rule]).c_str()))
                cJSON_AddStringToObject(day, RuleTitle(data.rules[rule]).c_str(), "设备手动确认");
        }
    }
    char* json = cJSON_PrintUnformatted(root);
    if (json) { if (previous!=json) storage::SaveStateText(json); cJSON_free(json); }
    cJSON_Delete(root);
}

void LoadManualChecks(Data& data) {
    cJSON* root = cJSON_Parse(storage::StateText().c_str());
    if (!root) { SaveManualChecks(data); return; }
    for (cJSON* day = root->child; day; day = day->next) {
        std::string date = day->string ? day->string : "";
        if (date.compare(0, 7, data.day.substr(0, 7)) != 0 || date > data.day) continue;
        int d = std::atoi(date.substr(8, 2).c_str());
        for (int i = 0; i < int(data.rules.size()); ++i) {
            cJSON* value = cJSON_GetObjectItemCaseSensitive(day, RuleTitle(data.rules[i]).c_str());
            if (cJSON_IsString(value)) {
                data.confirmed[date].insert(i);
                data.marked.insert({d, i});
            }
        }
    }
    cJSON_Delete(root);
    SaveManualChecks(data);
}
}  // namespace

int64_t DaysFromCivil(int y, int m, int d) {
    y -= m <= 2;
    int64_t era = y / 400;
    unsigned yoe = unsigned(y - era * 400);
    unsigned mp = unsigned(m + (m > 2 ? -3 : 9));
    unsigned doy = (153 * mp + 2) / 5 + d - 1;
    unsigned doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    return era * 146097 + int64_t(doe) - 719468;
}

Date Today() {
    std::time_t now = std::time(nullptr) + 8 * 3600;
    std::tm tm = {};
    gmtime_r(&now, &tm);
    return {tm.tm_year + 1900, tm.tm_mon + 1, tm.tm_mday};
}

int Weekday(const Date& d) {
    return int((DaysFromCivil(d.year, d.month, d.day) + 3) % 7 + 1);
}

std::string IsoDate(const Date& d) {
    char buf[16];
    std::snprintf(buf, sizeof(buf), "%04d-%02d-%02d", d.year, d.month, d.day);
    return buf;
}

Time AtBeijing(const Date& day, const std::string& hhmm) {
    int hour = std::atoi(hhmm.substr(0, 2).c_str());
    int minute = std::atoi(hhmm.substr(3, 2).c_str());
    Time out;
    out.date = day; out.hour = hour; out.minute = minute;
    out.epoch = DaysFromCivil(day.year, day.month, day.day) * 86400 + hour * 3600 + minute * 60 - 8 * 3600;
    return out;
}

Time ParseIso(const std::string& text) {
    Date d{std::atoi(text.substr(0, 4).c_str()), std::atoi(text.substr(5, 2).c_str()),
           std::atoi(text.substr(8, 2).c_str())};
    int hour = std::atoi(text.substr(11, 2).c_str());
    int minute = std::atoi(text.substr(14, 2).c_str());
    int second = text.size() >= 19 ? std::atoi(text.substr(17, 2).c_str()) : 0;
    int offset = 8 * 3600;
    size_t z = text.find_last_of("Zz");
    if (z != std::string::npos) offset = 0;
    else {
        size_t sign = text.find_last_of("+-");
        if (sign != std::string::npos && sign >= 19) {
            int oh = std::atoi(text.c_str() + sign + 1);
            int om = sign + 4 < text.size() ? std::atoi(text.c_str() + sign + 4) : 0;
            offset = oh * 3600 + om * 60;
            if (text[sign] == '-') offset = -offset;
        }
    }
    Time out;
    out.date = d; out.hour = hour; out.minute = minute;
    out.epoch = DaysFromCivil(d.year, d.month, d.day) * 86400 + hour * 3600 + minute * 60 + second - offset;
    // Echo timestamps may use UTC. Show local calendar dates and spans.
    std::time_t local=out.epoch+8*3600;
    std::tm tm{};
    gmtime_r(&local,&tm);
    out.date={tm.tm_year+1900,tm.tm_mon+1,tm.tm_mday};
    out.hour=tm.tm_hour;
    out.minute=tm.tm_min;
    return out;
}

std::string Clean(const std::string& value) {
    // Linear scanner: std::regex on long diary markdown is too memory-hungry here.
    std::string out;
    out.reserve(std::min<size_t>(value.size(), 16384));
    for (size_t i = 0; i < value.size();) {
        if (value.compare(i, 2, "![") == 0) {
            size_t end = value.find(")](", i + 2);
            if (end != std::string::npos) {
                end = value.find(')', end + 3);
                if (end != std::string::npos) { i = end + 1; continue; }
            }
        }
        if (value.compare(i, 8, "https://") == 0 || value.compare(i, 7, "http://") == 0) {
            size_t end = value.find_first_of(" \t\r\n)", i);
            i = end == std::string::npos ? value.size() : end;
            continue;
        }
        char c = value[i++];
        if (c == '#' || c == '*' || c == '`' || c == '>') continue;
        out += c;
    }
    std::string collapsed;
    bool space = true;
    for (unsigned char c : out) {
        if (std::isspace(c)) {
            if (c == '\n' || !space) collapsed += ' ';
            space = true;
        } else {
            collapsed += char(c);
            space = false;
        }
    }
    while (!collapsed.empty() && collapsed.back() == ' ') collapsed.pop_back();
    return collapsed;
}

Client::Client() {
    cJSON* token = cJSON_Parse(storage::Credentials().c_str());
    if (token) {
        access_ = JsonString(token, "access_token");
        refresh_ = JsonString(token, "refresh_token");
        expires_ = int64_t(cJSON_GetObjectItem(token, "expires_at") ?
                           cJSON_GetObjectItem(token, "expires_at")->valuedouble :
                           std::time(nullptr) + 7200);
        cJSON_Delete(token);
    }
}

void Client::Save(cJSON* token) {
    if (!JsonString(token, "refresh_token").empty()) refresh_ = JsonString(token, "refresh_token");
    access_ = JsonString(token, "access_token");
    expires_ = std::time(nullptr) + (cJSON_GetObjectItem(token, "expires_in") ?
                                    cJSON_GetObjectItem(token, "expires_in")->valueint : 7200);
    cJSON* copy = cJSON_Duplicate(token, true);
    if (copy) {
        cJSON_DeleteItemFromObject(copy, "expires_at");
        cJSON_AddNumberToObject(copy, "expires_at", double(expires_));
        char* json = cJSON_PrintUnformatted(copy);
        if (json) { storage::SaveCredentials(json); cJSON_free(json); }
        cJSON_Delete(copy);
    }
}

bool Client::Refresh(std::string& error) {
    std::string form = Form({{"grant_type", "refresh_token"}, {"refresh_token", refresh_},
                             {"client_id", CLIENT_ID}});
    auto response = http::Request("POST", std::string(BASE) + "/oauth/token", "", form);
    cJSON* json = ParseResponse(response, error);
    if (!json) return false;
    if (JsonString(json, "access_token").empty()) {
        error = JsonString(json, "error", "invalid_token");
        cJSON_Delete(json);
        return false;
    }
    Save(json);
    cJSON_Delete(json);
    return true;
}

cJSON* Client::Get(const std::string& path, const std::map<std::string, std::string>& params,
                   std::string& error) {
    if (expires_ - std::time(nullptr) < 300 && !refresh_.empty() && !Refresh(error)) return nullptr;
    std::string url = BASE + path;
    std::string query = Form(params);
    if (!query.empty()) url += "?" + query;
    auto response = http::Request("GET", url, access_);
    if (response.status == 401 && Refresh(error))
        response = http::Request("GET", url, access_);
    return ParseResponse(response, error);
}

std::string FirstComicUrl(const std::string& markdown) {
    size_t pos = 0;
    while ((pos = markdown.find("](", pos)) != std::string::npos) {
        size_t start = pos + 2, end = markdown.find(')', start);
        if (end == std::string::npos) break;
        std::string url = markdown.substr(start, end - start);
        if (url.rfind("https://echo-gz.tos-cn-guangzhou.volces.com/", 0) == 0) return url;
        pos = end + 1;
    }
    return "";
}

void SyncLatestDiary(Client& api, Data& data) {
    std::string ignored;
    cJSON* listing = api.Get("/open/diaries", {{"limit", "1"}}, ignored);
    if (!listing) return;
    cJSON* rows = cJSON_GetObjectItem(listing, "diaries");
    std::string id;
    if (cJSON_IsArray(rows) && rows->child) id = JsonString(rows->child, "diary_id");
    cJSON_Delete(listing);
    if (id.empty()) return;
    cJSON* diary = api.Get("/open/diaries/detail", {{"diary_id", id}}, ignored);
    if (!diary) return;
    std::string markdown = JsonString(diary, "content");
    std::string comic = FirstComicUrl(markdown);
    if (!comic.empty()) data.comics.push_back(comic);
    cJSON_Delete(diary);
}

void AnalyzeEvents(Data& data, const Date& day, const std::vector<Event>& events) {
    Time end_of_day = AtBeijing(day, "23:59");
    int d = day.day;
    for (int i = 0; i < int(data.rules.size()); ++i) {
        if (data.confirmed.count(IsoDate(day)) && data.confirmed[IsoDate(day)].count(i)) {
            data.marked.insert({d, i});
            continue;
        }
        Hit best;
        int rank = 0;
        for (const auto& event : events) {
            Hit hit = Evidence(data.rules[i], event, end_of_day, data.rules);
            int candidate_rank = hit.status == "已打卡" ? 3 : hit.status == "待确认" ? 2 : hit.status == "缺少收尾" ? 1 : 0;
            if (candidate_rank > rank) { best = hit; rank = candidate_rank; }
        }
        if (rank > 0) {
            if (best.status == "已打卡") data.marked.insert({d, i});
            else if (best.status == "待确认" && !data.marked.count({d, i}))
                data.review[{d, i}] = best;
        }
    }
}

Event ParseEvent(cJSON* item) {
    Event event;
    event.id = JsonString(item, "event_id");
    event.title = JsonString(item, "title");
    event.summary = JsonString(item, "summary");
    event.start = JsonString(item, "start_time");
    event.end = JsonString(item, "end_time");
    cJSON* tags = cJSON_GetObjectItem(item, "tags");
    if (cJSON_IsArray(tags)) for (cJSON* tag = tags->child; tag; tag = tag->next)
        if (cJSON_IsString(tag)) event.tags.emplace_back(tag->valuestring);
    return event;
}

void SyncHistory(Client& api, Data& data, const Date& today) {
    if (today.day <= 1) return;
    Date first{today.year, today.month, 1};
    Date yesterday = today;
    --yesterday.day;
    std::string ignored;
    cJSON* response = api.Get("/open/digest", {{"from", IsoDate(first)}, {"to", IsoDate(yesterday)}}, ignored);
    if (!response) {
        ESP_LOGW(TAG, "calendar history unavailable");
        return;
    }
    cJSON* digests = cJSON_GetObjectItem(response, "digests");
    for (cJSON* entry = cJSON_IsArray(digests) ? digests->child : nullptr; entry; entry = entry->next) {
        std::string date = JsonString(entry, "date");
        if (date.size() != 10 || date.compare(0, 7, data.day.substr(0, 7)) != 0) continue;
        Date day{std::atoi(date.substr(0, 4).c_str()), std::atoi(date.substr(5, 2).c_str()),
                 std::atoi(date.substr(8, 2).c_str())};
        std::vector<Event> events;
        cJSON* rows = cJSON_GetObjectItem(entry, "events");
        for (cJSON* item = cJSON_IsArray(rows) ? rows->child : nullptr; item; item = item->next)
            events.push_back(ParseEvent(item));
        AnalyzeEvents(data, day, events);
    }
    cJSON_Delete(response);
    ESP_LOGI(TAG, "calendar history synced: marked=%u review=%u",
             unsigned(data.marked.size()), unsigned(data.review.size()));
}

void InitOffline(Data& data) {
    data.day=IsoDate(Today());
    data.rules=DefaultRules();
    LoadManualChecks(data);
    data.status="等待同步";
}

bool Sync(Client& api, Data& data, std::string& error) {
    Date today = Today();
    data.day = IsoDate(today);
    data.rules = DefaultRules();
    data.cards.clear();
    data.comics.clear();
    data.review.clear();
    data.marked.clear();
    LoadManualChecks(data);

    cJSON* todos = api.Get("/open/todos", {{"status", "open"}, {"limit", "100"}}, error);
    if (!todos) return false;
    data.todos.clear();
    cJSON* rows = cJSON_GetObjectItem(todos, "todos");
    for (cJSON* row = rows ? rows->child : nullptr; row; row = row->next) {
        if (JsonString(row, "status", "open") == "open")
            data.todos.push_back(JsonString(row, "text"));
    }
    cJSON_Delete(todos);

    cJSON* digest = api.Get("/open/digest", {{"date", data.day}}, error);
    if (!digest) return false;
    cJSON* events = cJSON_GetObjectItem(digest, "events");
    std::vector<Event> course_events;
    for (cJSON* item = cJSON_IsArray(events) ? events->child : nullptr; item; item = item->next) {
        Event event;
        event.id = JsonString(item, "event_id");
        event.title = JsonString(item, "title");
        event.summary = JsonString(item, "summary");
        event.start = JsonString(item, "start_time");
        event.end = JsonString(item, "end_time");
        cJSON* tags = cJSON_GetObjectItem(item, "tags");
        if (cJSON_IsArray(tags)) for (cJSON* tag = tags->child; tag; tag = tag->next)
            if (cJSON_IsString(tag)) event.tags.emplace_back(tag->valuestring);
        course_events.push_back(event);
    }
    cJSON* muses = cJSON_GetObjectItem(digest, "muses");
    for (cJSON* muse = muses ? muses->child : nullptr; muse; muse = muse->next) {
        std::string body = Clean(JsonString(muse, "content"));
        if (!body.empty()) data.cards.push_back(body + "\n#碎碎念");
    }
    cJSON_Delete(digest);

    if (!course_events.empty()) {
        std::string ids;
        int count = 0;
        for (const auto& event : course_events) {
            if (!ids.empty()) ids += ',';
            ids += event.id;
            if (++count == 50) break;
        }
        cJSON* details = api.Get("/open/daily/detail", count == 1 ?
            std::map<std::string,std::string>{{"event_id", ids}} :
            std::map<std::string,std::string>{{"event_ids", ids}}, error);
        if (details) {
            cJSON* list = cJSON_GetObjectItem(details, "events");
            for (cJSON* item = list ? list->child : nullptr; item; item = item->next) {
                Event event=ParseEvent(item);
                std::string tags;
                for(const auto& raw:event.tags) {
                    auto tag=Clean(raw);
                    if(!tag.empty()) tags+=(tags.empty() ? "\n#" : "  #")+tag;
                }
                cJSON* deliverables = cJSON_GetObjectItem(item, "deliverables");
                for (cJSON* card = deliverables ? deliverables->child : nullptr; card; card = card->next) {
                    std::string body=Clean(JsonString(card,"title"));
                    auto summary=Clean(JsonString(card,"summary"));
                    if(summary.empty()) summary=Clean(JsonString(card,"content"));
                    if(!summary.empty()) {
                        if(!body.empty()) body+='\n';
                        body+=summary;
                    }
                    if(!body.empty()) data.cards.push_back(body+tags);
                }
                course_events.push_back(event);
            }
            cJSON_Delete(details);
        } else {
            error.clear();  // Detail failure should not discard todos/muses.
        }
    }

    AnalyzeEvents(data, today, course_events);
    unsigned pending=0;
    for (const auto& [slot,hit]:data.review)
        if (slot.first==today.day) pending |= 1u<<slot.second;
    unsigned marked=0, saved=0;
    cJSON* stored=cJSON_Parse(storage::StateText().c_str());
    cJSON* stored_day=cJSON_GetObjectItemCaseSensitive(stored,data.day.c_str());
    for (int i=0;i<int(data.rules.size());++i) {
        if (data.marked.count({today.day,i})) marked|=1u<<i;
        if (stored_day && cJSON_IsString(cJSON_GetObjectItemCaseSensitive(stored_day,RuleTitle(data.rules[i]).c_str())))
            saved|=1u<<i;
    }
    cJSON_Delete(stored);
    ESP_LOGI(TAG,"today review mask=0x%02x marked=0x%02x saved=0x%02x",pending,marked,saved);
    SyncHistory(api, data, today);
    data.status = "已同步";
    SyncLatestDiary(api, data);
    return true;
}
void ConfirmReview(Data& data, int day, int rule) {
    auto slot = std::make_pair(day, rule);
    if (!data.review.count(slot)) return;
    std::string date = data.day.substr(0, 8) + (day < 10 ? "0" : "") + std::to_string(day);
    data.review.erase(slot);
    data.marked.insert(slot);
    data.confirmed[date].insert(rule);
    SaveManualChecks(data);
}

bool NextReview(const Data& data, int& day, int& rule, int direction) {
    if (data.review.empty()) return false;
    std::vector<std::pair<int, int>> slots;
    for (const auto& [slot, hit] : data.review) slots.push_back(slot);
    std::pair<int, int> current{day, rule};
    if (direction > 0) {
        auto it = std::upper_bound(slots.begin(), slots.end(), current);
        if (it == slots.end()) it = slots.begin();
        day = it->first; rule = it->second;
    } else {
        auto it = std::lower_bound(slots.begin(), slots.end(), current);
        if (it == slots.begin()) it = slots.end();
        --it;
        day = it->first; rule = it->second;
    }
    return true;
}
}  // namespace echo
