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
#include "dub.hpp"
#include "memory.hpp"
#include "tasks.hpp"

namespace alarms {

constexpr size_t kMaxAlarms = 100;
constexpr size_t kMaxTextBytes = 200, kMaxJaBytes = 600;
constexpr size_t kMaxFileBytes = 256 * 1024;  // 100개를 꽉 채워도 약 85KB
constexpr long long kLateSec = 10 * 60;       // 이보다 늦으면 놓친 알림이다
constexpr const char* kFull = "알림은 100개까지야. 목록에서 지운 뒤 다시 부탁해 줘.";

struct Alarm { unsigned id = 0; long long due = 0; unsigned repeat = 0; std::string text, ja; };

// 내용: "suzune-alarms 1\nnext <다음 번호>\n" 뒤에 "<번호>\t<벽시계 초>\t<반복 요일 비트>\t<알릴 말>\t<일본어>\n"
inline std::string writeAlarms(const std::vector<Alarm>& items, unsigned next) {
    std::string s = "suzune-alarms 1\nnext " + std::to_string(next) + "\n";
    for (const Alarm& a : items) s += std::to_string(a.id) + "\t" + std::to_string(a.due) + "\t" + std::to_string(a.repeat) + "\t" + a.text + "\t" + a.ja + "\n";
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
    if (line() != "suzune-alarms 1" || pos >= s.size()) return false;
    const std::string head = line();
    if (head.compare(0, 5, "next ") != 0 || !number(head.substr(5), 999999999, n) || n < 1) return false;
    next = static_cast<unsigned>(n); items.clear();
    while (pos < s.size()) {
        const std::string l = line(); std::vector<std::string> f;
        for (size_t p = 0; p <= l.size();) { const size_t e = (std::min)(l.find('\t', p), l.size()); f.push_back(l.substr(p, e - p)); p = e + 1; }
        long long id = 0, due = 0, repeat = 0;
        if (f.size() != 5 || !number(f[0], static_cast<long long>(next) - 1, id) || id < 1 || !number(f[1], 999999999999, due) || !number(f[2], kDaily, repeat)) return false;
        if (f[3].empty() || f[3].size() > kMaxTextBytes || f[4].size() > kMaxJaBytes) return false;
        for (const Alarm& a : items) if (a.id == static_cast<unsigned>(id)) return false;
        items.push_back({static_cast<unsigned>(id), due, static_cast<unsigned>(repeat), f[3], f[4]});
        if (items.size() > kMaxAlarms) return false;
    }
    return true;
}

// 알림 목록. 파일이 없으면(모의 모드) 메모리에만 둔다. 부를 때마다 파일을 다시 읽어, 같은 폴더를 쓰는 실행이 둘이어도 서로의 알림을 지우지 않는다.
// 읽지 못하는 파일은 덮어쓰지 않는다.
// shortcut: 두 실행이 정확히 같은 순간에 저장하면 한쪽이 사라질 수 있다(기억 파일과 같은 한계). 여러 실행을 함께 쓰게 되면 파일 잠금을 더한다.
class Book {
public:
    struct Due { std::vector<Alarm> ring, missed; };  // due 는 울릴(놓친) 회차의 시각

    void useFile(const std::filesystem::path& file) { std::lock_guard<std::mutex> lk(mu_); file_ = file; items_.clear(); next_ = 1; }
    void disable() { std::lock_guard<std::mutex> lk(mu_); disabled_ = true; }  // 저장 위치를 알 수 없는 실행

    std::string problem() { std::lock_guard<std::mutex> lk(mu_); return load(); }  // 쓸 수 없으면 이유
    std::vector<Alarm> list() { std::lock_guard<std::mutex> lk(mu_); load(); return items_; }

    // 넣고 번호를 돌려준다. 못 하면 0 과 이유
    unsigned add(long long due, unsigned repeat, const std::string& text, const std::string& ja, std::string& why) {
        std::lock_guard<std::mutex> lk(mu_);
        if (!(why = load()).empty()) return 0;
        if (items_.size() >= kMaxAlarms) { why = kFull; return 0; }
        std::vector<Alarm> items = items_;
        items.push_back({next_, due, repeat, text, ja});
        if (!save(items, next_ + 1)) { why = kNotSaved; return 0; }
        return next_ - 1;
    }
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
        if (changed) save(keep, next_);
        return out;
    }

private:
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
        std::stable_sort(items.begin(), items.end(), [](const Alarm& a, const Alarm& b) { return a.due < b.due; });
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
    bool disabled_ = false;
};

inline std::string listText(const std::vector<Alarm>& items, long long now, size_t max) {
    std::string s;
    for (size_t i = 0; i < items.size() && i < max; ++i) s += (i ? "\n- " : "- ") + atText(items[i].due, items[i].repeat, now) + " · " + items[i].text;
    if (items.size() > max) s += "\n더 있어(" + std::to_string(items.size() - max) + "개).";
    return s;
}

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
            return {Failure::None, "", {pc::Target{atText(due, when.repeat, t) + " · " + memoryLine(s.text), w, "", 0, 0}}};
        }
        if (items.empty()) return {Failure::NoTarget, "맞춘 알림이 없어.", {}};
        if (a == pc::Action::RemindList) return {Failure::None, "", {pc::Target{"맞춘 알림", "alarms", "", 0, 0}}};
        std::string key = pc::squash(w);  // 지울 알림의 말. "알림"·"전부" 같은 말뿐이면 모두 후보다
        for (const char* k : {"알림", "알람", "모두", "전부", "목록"}) for (size_t p; (p = key.find(k)) != std::string::npos;) key.erase(p, std::char_traits<char>::length(k));
        pc::Found f;
        for (const Alarm& x : items) {
            const std::string label = atText(x.due, x.repeat, t) + " · " + x.text, l = pc::squash(label);
            if (key.empty() || l.find(key) != std::string::npos) f.items.push_back(pc::Target{label, std::to_string(x.id), "", 0, 0});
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
            const std::vector<Alarm> items = book.list();
            return pc::told(std::to_string(items.size()) + "개\n" + listText(items, t, pc::kMaxFoundChoices), "맞춘 알림은 " + std::to_string(items.size()) + "개야.");
        }
        std::string why;
        if (a == pc::Action::RemindDelete) {
            if (!book.remove(static_cast<unsigned>(smallNumber(target.path)), why)) return {Failure::ExecFailed, why};
            return {Failure::None, "지웠어: " + target.label};
        }
        const Spec s = splitSpec(target.path);
        const std::string text = memoryLine(s.text);
        auto usable = [](std::string ja) { ja = memoryLine(ja); return ja.size() > kMaxJaBytes || dubtext::hasHangul(ja) ? std::string() : ja; };
        std::string ja = usable(s.ja);
        if (ja.empty() && translate) ja = usable(translate(text));
        const When when = parseWhen(s.when);
        const long long at = now(), due = resolve(when, at);  // 승인을 기다렸으면 지금부터 다시 센다
        if (!due) return {Failure::ExecFailed, "이미 지난 시각이야."};
        if (!book.add(due, when.repeat, text, ja, why)) return {Failure::ExecFailed, why};
        const std::string said = (when.repeat ? repeatText(when.repeat) + " " + timeText(due) + "에 알려줄게. 다음은 " + dueText(due, at) + "이야." : when.plus % 60 ? secondsText(when.plus, due) + "에 알려줄게." : dueText(due, at) + "에 알려줄게.");
        return pc::told(said, said);
    }
};

}  // namespace alarms
