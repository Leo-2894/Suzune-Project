#pragma once
// 저장되는 알림(Issue #131 §6): 암호화 파일, 울리기·놓친 알림·반복의 다음 회차, 동작 표의 알림 만들기·목록·지우기 실행기. 시각 규칙은 alarm.hpp.
// 파일은 기억 파일과 같은 방식(DPAPI, 임시 파일 뒤 바꿔 끼우기, memfile)이고 캐릭터와 상관없이 하나다(<사용자 폴더>\alarms.dat).
#include <filesystem>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <vector>
#include "alarm.hpp"
#include "chores.hpp"
#include <climits>
#include "dub.hpp"
#include "memory.hpp"
#include "tasks.hpp"

namespace alarms {

constexpr size_t kMaxAlarms = 100;
constexpr size_t kMaxTextBytes = 200, kMaxJaBytes = 600;
constexpr size_t kMaxFileBytes = 256 * 1024;  // 100개를 꽉 채워도 약 85KB
constexpr long long kLateSec = 10 * 60;       // 이보다 늦으면 놓친 알림이다
constexpr int kMaxAsks = 3;                   // 할 일을 묻는 횟수: 때가 되면 한 번, 답이 없으면 30분 간격으로 두 번 더
constexpr long long kAgainSec = 30 * 60, kCarrySec = 4 * 3600;  // 다시 묻는 간격. 자정을 넘겨도 전날 할 일로 보는 시간(정한 시각부터)
constexpr const char* kFull = "알림은 100개까지야. 목록에서 지운 뒤 다시 부탁해 줘.";

// check 는 했는지 묻는 할 일(Issue #139 §4-3)이다. due 는 다음 회차이고(한 번짜리를 물은 뒤에는 0), at 부터는 지금 회차다: 정한 시각, 답, 답 없이 물은 횟수, 다음에 물을 때(0 이면 그만 묻는다)
enum ChoreState { Open, DoneIt, Skipped };
struct Alarm {
    unsigned id = 0; long long due = 0; unsigned repeat = 0; std::string text, ja;
    bool check = false; long long at = 0; int state = Open, asks = 0; long long next = 0;
    long long soonest() const { return due && next ? (std::min)(due, next) : due ? due : next ? next : LLONG_MAX; }  // 다음에 나올 때. 더 나올 때가 없으면(끝낸 한 번짜리) 가장 먼 값이다(PR #148 R1-3)
    bool live(long long now) const { return at && (at / kDay == now / kDay || next || (now >= at && now - at < kCarrySec)); }  // 아직 답할 수 있는 회차인가
};

// 내용: "suzune-alarms 1\nnext <다음 번호>\n" 뒤에 "<번호>\t<벽시계 초>\t<반복 요일 비트>\t<알릴 말>\t<일본어>\n".
// 할 일이 있으면 첫 줄이 2 이고, 할 일의 줄 끝에 "\t<at>\t<state>\t<asks>\t<next>"가 붙는다. 할 일이 없는 파일은 예전 꼴 그대로다
inline std::string writeAlarms(const std::vector<Alarm>& items, unsigned next) {
    const bool chore = std::any_of(items.begin(), items.end(), [](const Alarm& a) { return a.check; });
    std::string s = std::string("suzune-alarms ") + (chore ? "2" : "1") + "\nnext " + std::to_string(next) + "\n";
    for (const Alarm& a : items) s += std::to_string(a.id) + "\t" + std::to_string(a.due) + "\t" + std::to_string(a.repeat) + "\t" + a.text + "\t" + a.ja + (a.check ? "\t" + std::to_string(a.at) + "\t" + std::to_string(a.state) + "\t" + std::to_string(a.asks) + "\t" + std::to_string(a.next) : std::string()) + "\n";
    return s;
}
inline bool parseAlarms(const std::string& s, std::vector<Alarm>& items, unsigned& next) {  // 하나라도 어긋나면 false(일부만 읽어 쓰지 않는다)
    auto number = [](const std::string& v, long long max, long long& out) {
        if (v.empty() || v.size() > 12 || v.find_first_not_of("0123456789") != std::string::npos) return false;
        out = std::stoll(v); return out <= max;
    };
    if (!validUtf8(s) || s.empty() || s.back() != '\n') return false;
    size_t pos = 0; long long n = 0;
    auto line = [&] { const size_t end = s.find('\n', pos); std::string l = s.substr(pos, end - pos); pos = end + 1; return l; };
    const std::string kind = line(); const bool chores = kind == "suzune-alarms 2";
    if ((kind != "suzune-alarms 1" && !chores) || pos >= s.size()) return false;
    const std::string head = line();
    if (head.compare(0, 5, "next ") != 0 || !number(head.substr(5), 999999999, n) || n < 1) return false;
    next = static_cast<unsigned>(n); items.clear();
    while (pos < s.size()) {
        const std::string l = line(); std::vector<std::string> f;
        for (size_t p = 0; p <= l.size();) { const size_t e = (std::min)(l.find('\t', p), l.size()); f.push_back(l.substr(p, e - p)); p = e + 1; }
        long long id = 0, due = 0, repeat = 0;
        if ((f.size() != 5 && !(chores && f.size() == 9)) || !number(f[0], static_cast<long long>(next) - 1, id) || id < 1 || !number(f[1], 999999999999, due) || !number(f[2], kDaily, repeat)) return false;
        if (f[3].empty() || f[3].size() > kMaxTextBytes || f[4].size() > kMaxJaBytes) return false;
        for (const Alarm& a : items) if (a.id == static_cast<unsigned>(id)) return false;
        Alarm a{static_cast<unsigned>(id), due, static_cast<unsigned>(repeat), f[3], f[4]};
        if (f.size() == 9) {
            long long state = 0, asks = 0; a.check = true;
            if (!number(f[5], 999999999999, a.at) || !number(f[6], Skipped, state) || !number(f[7], kMaxAsks, asks) || !number(f[8], 999999999999, a.next) || (!a.due && (a.repeat || !a.at))) return false;
            a.state = static_cast<int>(state); a.asks = static_cast<int>(asks);
        }
        items.push_back(std::move(a));
        if (items.size() > kMaxAlarms) return false;
    }
    return true;
}

// 알림 목록. 파일이 없으면(모의 모드) 메모리에만 둔다. 부를 때마다 파일을 다시 읽어, 같은 폴더를 쓰는 실행이 둘이어도 서로의 알림을 지우지 않는다.
// 읽지 못하는 파일은 덮어쓰지 않는다.
// shortcut: 두 실행이 정확히 같은 순간에 저장하면 한쪽이 사라질 수 있다(기억 파일과 같은 한계). 여러 실행을 함께 쓰게 되면 파일 잠금을 더한다.
class Book {
public:
    struct Due { std::vector<Alarm> ring, missed; };  // due 는 울릴(놓친) 회차의 시각. 할 일은 ring 이면 묻기로 한 때, missed 면 정한 시각(at)이다
    struct Item { unsigned id = 0; long long at = 0; std::string text; int state = Open; bool waiting = false, asked = false; };  // 오늘 할 일 하나(회차). waiting: 묻는 중이다. asked: 정한 시각이 지났다

    void useFile(const std::filesystem::path& file) { std::lock_guard<std::mutex> lk(mu_); file_ = file; items_.clear(); next_ = 1; }
    void disable() { std::lock_guard<std::mutex> lk(mu_); disabled_ = true; }  // 저장 위치를 알 수 없는 실행

    std::string problem() { std::lock_guard<std::mutex> lk(mu_); return load(); }  // 쓸 수 없으면 이유
    std::vector<Alarm> list() { std::lock_guard<std::mutex> lk(mu_); load(); return items_; }

    // 넣고 번호를 돌려준다. 못 하면 0 과 이유
    unsigned add(long long due, unsigned repeat, const std::string& text, const std::string& ja, std::string& why, bool check = false) {
        std::lock_guard<std::mutex> lk(mu_);
        if (!(why = load()).empty()) return 0;
        if (items_.size() >= kMaxAlarms) { why = kFull; return 0; }
        std::vector<Alarm> items = items_;
        items.push_back({next_, due, repeat, text, ja, check});
        if (!save(items, next_ + 1)) { why = kNotSaved; return 0; }
        return next_ - 1;
    }
    // 옛 알림 was 를 to 로 바꾼다(#175). 번호와 했는지 묻기는 그대로 두고, 새 때부터 다시 센다. 묻는 사이에 울렸거나 바뀐 알림은 건드리지 않는다
    bool replace(const Alarm& was, const Alarm& to, std::string& why) {
        std::lock_guard<std::mutex> lk(mu_);
        if (!(why = load()).empty()) return false;
        std::vector<Alarm> items = items_;
        const auto it = std::find_if(items.begin(), items.end(), [&](const Alarm& a) { return a.id == was.id; });
        if (it == items.end() || it->due != was.due || it->at != was.at || it->repeat != was.repeat || it->text != was.text) { why = "그사이 그 알림이 울렸거나 바뀌었어."; return false; }
        *it = Alarm{was.id, to.due, to.repeat, to.text, to.ja, was.check};
        if (!save(items, next_)) { why = kNotSaved; return false; }
        return true;
    }
    // 이번에 켠 뒤 말로 맞춘 마지막 알림. "그거 11시로 바꿔 줘"의 그거다. 10분까지만 본다
    void made(unsigned id, long long at) { std::lock_guard<std::mutex> lk(mu_); made_ = {id, at}; }
    unsigned last(long long now) { std::lock_guard<std::mutex> lk(mu_); return now - made_.second <= 600 ? made_.first : 0; }
    bool remove(unsigned id, std::string& why) {
        std::lock_guard<std::mutex> lk(mu_);
        if (!(why = load()).empty()) return false;
        std::vector<Alarm> items = items_;
        const auto it = std::find_if(items.begin(), items.end(), [&](const Alarm& a) { return a.id == id; });
        if (it == items.end()) { why = "없는 알림이야."; return false; }
        items.erase(it);
        if (!save(items, next_)) { why = kNotSaved; return false; }
        return true;
    }

    // 때가 된 알림을 꺼낸다(회차마다 한 번). 10분까지 늦은 것은 울리고, 더 늦은 것은 놓친 알림이다.
    // 반복은 놓친 회차가 여럿이어도 한 번만 알리고 다음 회차로 넘어간다. 한 번짜리는 목록에서 빠진다.
    Due takeDue(long long now) {
        std::lock_guard<std::mutex> lk(mu_);
        Due out;
        if (!load().empty()) return out;  // 다음에 물을 때 다시 읽는다
        std::vector<Alarm> keep; bool changed = false;
        for (Alarm a : items_) {
            if (a.check) { changed = ask(a, now, out) || changed; if (a.due || a.live(now)) keep.push_back(a); else changed = true; continue; }
            if (a.due > now) { keep.push_back(a); continue; }
            changed = true;
            const auto told = told_.find(a.id);
            const bool again = told != told_.end() && told->second >= a.due;  // 저장하지 못해 파일에 남은 회차: 다시 울리지 않는다
            const long long last = a.repeat ? (std::max)(a.due, lastBefore(a.due, a.repeat, now)) : a.due;
            if (!again) {
                Alarm one = a; one.due = last;
                if (now - last > kLateSec) out.missed.push_back(one);
                else {
                    if (last > a.due) out.missed.push_back(a);
                    out.ring.push_back(one);
                }
            }
            told_[a.id] = last;
            if (a.repeat) { a.due = nextAfter(a.due, a.repeat, now); keep.push_back(a); }
        }
        if (changed && save(keep, next_)) told_.clear();  // 저장했으면 파일이 무엇을 울렸는지 안다
        return out;
    }

    // 오늘 할 일: 오늘 회차와, 자정을 넘겨 아직 답할 수 있는 어제 회차. 시각 순
    std::vector<Item> today(long long now) {
        std::lock_guard<std::mutex> lk(mu_); load();
        std::vector<Item> v;
        for (const Alarm& a : items_) {
            if (!a.check) continue;
            if (a.live(now)) v.push_back({a.id, a.at, a.text, a.state, a.state == Open && a.next, a.at <= now});
            if (a.due && a.due / kDay == now / kDay) v.push_back({a.id, a.due, a.text, Open, false, a.due <= now});
        }
        std::stable_sort(v.begin(), v.end(), [](const Item& x, const Item& y) { return x.at < y.at; });
        return v;
    }
    // 회차 하나(번호와 정한 시각)에 답한다: done 했어, skip 오늘은 안 해, later 30분 뒤, undo 잘못 눌렀다. 지난 회차의 단추가 새 회차를 바꾸지 않게 시각까지 맞아야 한다
    bool answer(unsigned id, long long at, const std::string& verb, long long now, Item& out, std::string& why) {
        std::lock_guard<std::mutex> lk(mu_);
        if (!(why = load()).empty()) return false;
        std::vector<Alarm> items = items_;
        const auto it = std::find_if(items.begin(), items.end(), [&](const Alarm& a) { return a.check && a.id == id; });
        if (it == items.end()) { why = "지운 할 일이야."; return false; }
        Alarm& a = *it; const bool end = verb == "done" || verb == "skip";
        if (end && at && a.due == at && at / kDay == now / kDay) { a.at = at; a.state = Open; a.asks = 0; a.next = 0; a.due = a.repeat ? nextAfter(at, a.repeat, at) : 0; }  // 묻기 전에 했다
        if (!at || a.at != at || !a.live(now)) { why = "지난 할 일이라 바꾸지 않았어."; return false; }
        if (end) { a.state = verb == "done" ? DoneIt : Skipped; a.next = 0; }
        else if (verb == "later" && a.state != Open) { why = a.state == DoneIt ? "이미 한 걸로 적었어. 아니면 되돌리기를 눌러 줘." : "오늘은 안 하기로 했어. 아니면 되돌리기를 눌러 줘."; return false; }
        else if (verb == "undo" && at > now) { a.due = at; a.at = 0; a.state = Open; }  // 아직 물을 때가 아니다: 제때 묻는다
        else if (verb == "later" || verb == "undo") { a.state = Open; a.asks = 0; a.next = now + kAgainSec; }
        else { why = "모르는 답이야."; return false; }
        out = {a.id, at, a.text, a.state, a.state == Open && a.next, at <= now};
        if (!save(items, next_)) { why = kNotSaved; return false; }
        return true;
    }

private:
    // 할 일 하나: 때가 되면 새 회차를 열고, 물을 때가 됐으면 묻는다. 10분 넘게 늦었으면(꺼짐, 잠듦) 모아서 한 번 알리고 그 회차는 더 저절로 묻지 않는다. 바뀌었으면 true
    bool ask(Alarm& a, long long now, Due& out) {
        bool changed = false;
        auto tell = [&](std::vector<Alarm>& to, long long when) { Alarm one = a; one.due = when; to.push_back(one); };
        if (a.due && a.due <= now) {
            const long long first = a.due, last = a.repeat ? (std::max)(first, lastBefore(first, a.repeat, now)) : first;
            const auto told = told_.find(a.id); const bool seen = told != told_.end() && told->second >= first;  // 저장하지 못한 채 이미 물은 회차
            if (last > first && now - last <= kLateSec && !seen) { a.at = first; a.next = 0; tell(out.missed, first); }
            a.at = last; a.state = Open; a.asks = 0; a.next = last; a.due = a.repeat ? nextAfter(first, a.repeat, now) : 0; changed = true;
        }
        if (a.state != Open || !a.next || a.next > now) return changed;
        const long long when = a.next; const auto told = told_.find(a.id); const bool again = told != told_.end() && told->second >= when;
        if (a.asks >= kMaxAsks) a.next = 0;  // 마지막 물음에도 답이 없었다: 그날은 그만둔다
        else {
            const bool late = now - when > kLateSec;
            ++a.asks; a.next = late ? 0 : now + kAgainSec;
            if (!again) tell(late ? out.missed : out.ring, late ? a.at : when);
            told_[a.id] = when;
        }
        return true;
    }
    static constexpr const char* kNotSaved = "알림 파일에 쓰지 못했어. 폴더 권한과 디스크 공간을 확인해.";

    std::string load() {  // mu_ 를 잡고 부른다. 쓸 수 있으면 빈 문자열
        if (disabled_) return "저장 위치를 알 수 없어서 알림을 쓸 수 없어(APPDATA 를 확인해).";
        if (file_.empty()) return {};
        std::string plain; std::vector<Alarm> items; unsigned next = 1;
        const memfile::Read r = memfile::readFile(file_, kMaxFileBytes, plain);
        if (r == memfile::Read::None) { items_.clear(); return {}; }
        if (r == memfile::Read::Broken || !parseAlarms(plain, items, next)) { items_.clear(); return "알림 파일(alarms.dat)을 읽지 못했어. 덮어쓰지 않았으니, 새로 쓰려면 그 파일을 옮기거나 지워 줘."; }
        items_ = std::move(items); next_ = (std::max)(next_, next);
        return {};
    }
    bool save(std::vector<Alarm> items, unsigned next) {  // 쓴 뒤 다시 읽어 같을 때만 성공이다
        std::stable_sort(items.begin(), items.end(), [](const Alarm& a, const Alarm& b) { return a.soonest() < b.soonest(); });
        if (!file_.empty()) {
            const std::string plain = writeAlarms(items, next); std::string back;
            if (!memfile::writeFile(file_, plain) || memfile::readFile(file_, kMaxFileBytes, back) != memfile::Read::Ok || back != plain) return false;
        }
        items_ = std::move(items); next_ = next;
        return true;
    }

    std::mutex mu_;
    std::filesystem::path file_;
    std::vector<Alarm> items_;  // 시각 순
    unsigned next_ = 1;         // 지운 번호는 다시 쓰지 않는다
    std::map<unsigned, long long> told_;
    std::pair<unsigned, long long> made_{0, 0};
    bool disabled_ = false;
};

// 목록의 때와 글: "매일 오후 10:00, 다음 12월 18일(금)", "약 먹기 (했는지 묻기)"
inline std::string whenLabel(const Alarm& a, long long now) { return a.due ? atText(a.due, a.repeat, now) : dueText(a.at, now); }
inline std::string textLabel(const Alarm& a) { return a.text + (a.check ? " (했는지 묻기)" : ""); }
inline std::string listText(const std::vector<Alarm>& items, long long now, size_t max) {
    std::string s;
    for (size_t i = 0; i < items.size() && i < max; ++i) s += (i ? "\n- " : "- ") + whenLabel(items[i], now) + " · " + textLabel(items[i]);
    if (items.size() > max) s += "\n더 있어(" + std::to_string(items.size() - max) + "개).";
    return s;
}

inline std::string usableJa(std::string ja) { ja = memoryLine(ja); return ja.size() > kMaxJaBytes || dubtext::hasHangul(ja) ? std::string() : ja; }

// 알림 동작 셋은 이 실행기가, 나머지는 base 가 한다. translate 는 만들 때만 부르는 일본어 번역이다(더빙이 꺼져 있거나 음성이 없으면 빈 글). 울릴 때는 부르지 않는다.
struct Executor : pc::Executor {
    Executor(std::shared_ptr<pc::Executor> b, Book& k, std::function<long long()> n, std::function<std::string(const std::string&)> tr)
        : base(b ? std::move(b) : std::make_shared<pc::Executor>()), book(k), now(std::move(n)), translate(std::move(tr)) {}
    std::shared_ptr<pc::Executor> base;
    Book& book;
    std::function<long long()> now;
    std::function<std::string(const std::string&)> translate;

    static bool mine(pc::Action a) { return a == pc::Action::RemindAdd || a == pc::Action::RemindList || a == pc::Action::RemindDelete; }
    bool supports(pc::Action a) const override { return mine(a) || base->supports(a); }

    pc::Found find(pc::Action a, const std::string& w) override {
        using pc::Failure;
        if (!mine(a)) return base->find(a, w);
        const std::string bad = book.problem();
        if (!bad.empty()) return {Failure::ExecFailed, bad, {}};
        const long long t = now();
        const std::vector<Alarm> items = book.list();
        if (a == pc::Action::RemindAdd) {
            const Spec s = splitSpec(w);
            const When when = parseWhen(s.when);
            if (!when.ok) return {Failure::NoTarget, "언제인지 알아듣지 못했어. 예: \"10분 뒤\", \"내일 오후 3시\", \"12/21 15:00\", \"매일 오전 9시\".", {}};
            if (when.plus && when.plus < kMinPlusSeconds) return {Failure::NoTarget, "10초보다 짧게는 맞출 수 없어.", {}};
            const long long due = resolve(when, t);
            if (!due) return {Failure::NoTarget, "이미 지났거나 없는 날짜야.", {}};
            if (memoryLine(s.text).size() > kMaxTextBytes) return {Failure::NoTarget, "알릴 말이 너무 길어(한글 60자쯤까지).", {}};
            if (items.size() >= kMaxAlarms) return {Failure::ExecFailed, kFull, {}};
            return {Failure::None, "", {pc::Target{atText(due, when.repeat, t) + " · " + memoryLine(s.text) + (when.check ? " (했는지 묻기)" : ""), w, "", 0, 0}}};
        }
        if (items.empty()) return {Failure::NoTarget, "맞춘 알림이 없어.", {}};
        if (a == pc::Action::RemindList) return {Failure::None, "", {pc::Target{"맞춘 알림", w == "다음" || w == "오늘" ? w : "alarms", "", 0, 0}}};
        std::string key = pc::squash(w);  // 지울 알림의 말. "알림"·"전부" 같은 말뿐이면 모두 후보다
        for (const char* k : {"알림", "알람", "모두", "전부", "목록"}) for (size_t p; (p = key.find(k)) != std::string::npos;) key.erase(p, std::char_traits<char>::length(k));
        const std::vector<std::string> said = alarmWords(clockWords(w));  // 때로 가리켰으면 낱말마다 본다: 시각은 그대로, 날은 셈해서, 나머지는 보이는 글에 있어야 한다
        const bool timed = std::any_of(said.begin(), said.end(), [](const std::string& s) { return s.find(':') != std::string::npos; });
        pc::Found f;
        for (const Alarm& x : items) {
            const std::string label = whenLabel(x, t) + " · " + textLabel(x), l = pc::squash(label);
            const std::vector<std::string> have = alarmWords(label);
            const auto points = [&](const std::string& s) {
                return s == ">" || (s.find(':') != std::string::npos ? std::find(have.begin(), have.end(), s) != have.end() : l.find(s) != std::string::npos || dayWord(s, x.due ? x.due : x.at, x.repeat, t));
            };
            const size_t at = l.find(key); const bool whole = at != std::string::npos && !(timed && at && key[0] >= '0' && key[0] <= '9' && l[at - 1] >= '0' && l[at - 1] <= '9');  // "1:06"은 "11:06"이 아니다
            if (key.empty() || whole || (timed && std::all_of(said.begin(), said.end(), points))) f.items.push_back(pc::Target{label, std::to_string(x.id), "", 0, 0});
        }
        if (f.items.empty()) return {Failure::NoTarget, "그런 알림을 찾지 못했어. `/alarm`으로 목록을 봐 줘.", {}};
        if (f.items.size() > pc::kMaxFoundChoices) f.why = "더 있어(" + std::to_string(f.items.size() - pc::kMaxFoundChoices) + "개). `/alarm`에서 지울 수 있어.";
        return f;
    }

    pc::Done run(pc::Action a, const pc::Target& target) override {
        using pc::Failure;
        if (!mine(a)) return base->run(a, target);
        const long long t = now();
        if (a == pc::Action::RemindList) {
            std::vector<Alarm> items = book.list();
            if (target.path == "다음" || target.path == "오늘") {  // 물은 것만 셈해서 말한다(#175 바퀴 3). 모델이 제 글을 쓰면 말할 문장 대신 detail 만 보이니 남은 시간은 둘 다에 둔다
                items.erase(std::remove_if(items.begin(), items.end(), [&](const Alarm& x) { return x.soonest() == LLONG_MAX || x.soonest() <= t || (target.path == "오늘" && x.soonest() / kDay != t / kDay); }), items.end());
                if (items.empty()) return pc::told("없음", target.path == "오늘" ? "오늘 남은 알림은 없어." : "다음에 울릴 알림은 없어.");
                if (target.path == "오늘") return pc::told(std::to_string(items.size()) + "개\n" + listText(items, t, pc::kMaxFoundChoices), "오늘 남은 알림은 " + std::to_string(items.size()) + "개야.");
                const Alarm next = *std::min_element(items.begin(), items.end(), [](const Alarm& x, const Alarm& y) { return x.soonest() < y.soonest(); }); const long long m = (next.soonest() - t + 59) / 60;
                const std::string left = m < 60 ? std::to_string(m) + "분" : m < 1440 ? std::to_string(m / 60) + "시간" + (m % 60 ? " " + std::to_string(m % 60) + "분" : "") : std::to_string(m / 1440) + "일" + (m % 1440 / 60 ? " " + std::to_string(m % 1440 / 60) + "시간" : "");
                return pc::told("다음 알림까지 " + left + "\n" + listText({next}, t, 1), "다음 알림은 " + dueText(next.soonest(), t) + "에 울려. " + left + " 남았어.");
            }
            return pc::told(std::to_string(items.size()) + "개\n" + listText(items, t, pc::kMaxFoundChoices), "맞춘 알림은 " + std::to_string(items.size()) + "개야.");
        }
        std::string why;
        if (a == pc::Action::RemindDelete) {
            if (!book.remove(static_cast<unsigned>(smallNumber(target.path)), why)) return {Failure::ExecFailed, why};
            return {Failure::None, "지웠어: " + target.label};
        }
        const Spec s = splitSpec(target.path);
        const When when = parseWhen(s.when);
        const std::string text = memoryLine(when.check ? chores::plain(s.text) : s.text);
        if (when.check) for (const Alarm& x : book.list()) if (x.check && x.text == text && x.repeat == when.repeat && x.due && x.due == resolve(when, now()))  // 같은 것을 두 번 맞추면 두 번 묻는다
            return pc::told("이미 있어: " + whenLabel(x, now()) + " · " + text, "그건 이미 챙기고 있어. 다음은 " + dueText(x.due, now()) + "이야.");
        std::string ja = usableJa(s.ja);
        if (ja.empty() && translate) ja = usableJa(translate(text));
        const long long at = now(), due = resolve(when, at);  // 승인을 기다렸으면 지금부터 다시 센다
        if (!due) return {Failure::ExecFailed, "이미 지난 시각이야."};
        const unsigned id = book.add(due, when.repeat, text, ja, why, when.check); if (!id) return {Failure::ExecFailed, why};
        book.made(id, at);
        if (when.check) {
            const std::string ask = (rolled(when, due, at) ? "오늘은 이미 지난 시각이라 내일이야. " : std::string()) + (when.repeat ? repeatText(when.repeat) + " " + timeText(due) + "에 했는지 물어볼게. 다음은 " + dueText(due, at) + "이야." : dueText(due, at) + "에 한 번 물어볼게. 매일 물어볼 거면 \"매일\"을 넣어서 말해 줘.");
            return pc::told(ask, ask);
        }
        if (rolled(when, due, at)) { const std::string next = "오늘은 이미 지난 시각이라 내일 알려줄게. " + dueText(due, at) + "이야."; return pc::told(next, next); }
        const std::string said = (when.repeat ? repeatText(when.repeat) + " " + timeText(due) + "에 알려줄게. 다음은 " + dueText(due, at) + "이야." : when.plus % 60 ? secondsText(when.plus, due) + "에 알려줄게." : dueText(due, at) + "에 알려줄게.");
        return pc::told(said, said);
    }
};

}  // namespace alarms
