#pragma once
// 지켜보기(Issue #159 v2): PC 상태와 메신저 새 알림의 규칙. 모델을 부르지 않는다. 여기에는 창도 신호도 없다(신호는 flash.hpp, 이 PC 의 창은 watchwin.hpp).
// 아는 것은 "그 앱이 깜빡였다"뿐이다. 본 앱의 이름은 이 메모리에만 있고 파일, 기억, /debug, 대화 맥락, 모델로 가는 글에 넣지 않는다.
#include <algorithm>
#include <cmath>
#include <functional>
#include <map>
#include <mutex>
#include <optional>
#include <regex>
#include <string>
#include <utility>
#include <vector>
#include "pcstate.hpp"
#include "tasks.hpp"

namespace watching {

using Time = pcstate::Clock::time_point;
using std::chrono::seconds; using std::chrono::minutes; using std::chrono::hours;

// ---- 켜고 끄기 ----
struct Settings { bool on = false, pc = true, chat = true; bool pcOn() const { return on && pc; } bool chatOn() const { return on && chat; } };
enum class Ask { On, Off, PcOn, PcOff, ChatOn, ChatOff, Toggle, State };
inline Settings changed(Settings s, Ask a) {
    if (a == Ask::Toggle) a = s.on ? Ask::Off : Ask::On;
    if (a == Ask::On) { s.on = true; if (!s.pc && !s.chat) s.pc = s.chat = true; }  // 둘 다 꺼 둔 채로 켜면 볼 것이 없다
    if (a == Ask::Off) s.on = false;
    if (a == Ask::PcOn || a == Ask::ChatOn) { if (!s.on) s.pc = s.chat = false; s.on = true; (a == Ask::PcOn ? s.pc : s.chat) = true; }  // 꺼져 있을 때 하나만 말했으면 그것만 켠다
    if (a == Ask::PcOff || a == Ask::ChatOff) { (a == Ask::PcOff ? s.pc : s.chat) = false; if (!s.pc && !s.chat) s.on = false; }
    return s;
}
// "지켜보기 켜 줘", "메신저 지켜보기 꺼 줘". 말 전체가 이 꼴일 때만이다
inline std::optional<Ask> said(const std::string& input) {
    std::string s = pc::lowerAscii(pc::squash(input));
    while (!s.empty() && (s.back() == '.' || s.back() == '!' || s.back() == '~')) s.pop_back();
    const bool asks = !s.empty() && s.back() == '?'; if (asks) s.pop_back();
    if (s.size() > 120) return std::nullopt;
    static const std::string head = "(?:(pc|피씨|피시|컴퓨터)(?:의)?(?:상태)?|(메신저)(?:의)?(?:새)?(?:알림)?)?(?:를|을)?(?:지켜보기|/mro)(?:를|을|는|은|만|도)?(?:이제|다시|좀|지금)*",
                             want = "(줘|줘요|줘라|주라|주세요|줄래|줄래요|주실래요|줄수있어|줄수있어요|줄수있니|줄수있을까|주면안돼|주면돼|주면좋겠어|줬으면해|줬으면좋겠어)";
    static const std::regex on(head + "(?:(?:켜|(?:시작|실행)?해)" + want + "?|켜자|켜기|켜라|켜놔|켜둬|시작|on)"), off(head + "(?:그만)?(?:(?:꺼|멈춰|끝내|(?:그만|중지|종료|정지)(?:해)?)" + want + "?|끄자|끄기|꺼라|그만둬|중지|종료|off)"),
                            state(head + "(?:켜져있어|켜져있니|켜져있나|켜졌어|켜있어|꺼져있어|꺼졌어|상태|상태는|상태알려줘)");
    std::smatch m;
    if (std::regex_match(s, state)) return Ask::State;
    const bool yes = std::regex_match(s, m, on), no = !yes && std::regex_match(s, m, off);
    if ((!yes && !no) || (asks && !m[3].matched)) return std::nullopt;  // "켜?"는 부탁이 아니다
    return m[1].matched ? (yes ? Ask::PcOn : Ask::PcOff) : m[2].matched ? (yes ? Ask::ChatOn : Ask::ChatOff) : yes ? Ask::On : Ask::Off;
}
inline std::string whatText(const Settings& s) { return s.pc && s.chat ? "PC 상태(저장 공간, 메모리, 그래픽카드 온도)와 메신저 새 알림" : s.pc ? "PC 상태(저장 공간, 메모리, 그래픽카드 온도)" : "메신저 새 알림"; }
inline std::string stateText(const Settings& s) { return !s.on ? "지켜보기는 꺼져 있어." : "지켜보기가 켜져 있어. 보는 것: " + whatText(s) + "."; }
inline std::string onText(const Settings& s) { return "지켜보기를 켰어. " + whatText(s) + "만 봐. 화면과 창의 글, 알림의 내용이나 보낸 사람은 보지 않아."; }

// ---- 앱 ----
struct App { std::string key, name; bool chat = false; unsigned long pid = 0; unsigned long long window = 0; };  // key: 실행 파일 경로(소문자). chat: 먼저 말해 줄 메신저
struct Messenger { const char* name; std::vector<const char*> exes, calls; };  // exes: 실행 파일 이름(소문자), calls: 부르는 말
inline const std::vector<Messenger>& messengers() {
    static const std::vector<Messenger> t = {
        {"카카오톡", {"kakaotalk.exe"}, {"카카오톡", "카톡", "kakaotalk"}}, {"디스코드", {"discord.exe", "discordptb.exe", "discordcanary.exe"}, {"디스코드", "디코", "discord"}},
        {"텔레그램", {"telegram.exe"}, {"텔레그램", "텔레", "telegram"}}, {"라인", {"line.exe"}, {"라인", "line"}}, {"슬랙", {"slack.exe"}, {"슬랙", "slack"}}, {"팀즈", {"ms-teams.exe", "teams.exe"}, {"팀즈", "teams"}},
    };
    return t;
}
inline const Messenger* messengerOf(const App& a) { if (a.chat) for (const Messenger& m : messengers()) if (a.name == m.name) return &m; return nullptr; }
inline std::vector<std::string> callsOf(const App& a) { const Messenger* m = messengerOf(a); return m ? std::vector<std::string>(m->calls.begin(), m->calls.end()) : std::vector<std::string>(); }
inline bool editionsOf(const App& a) { const Messenger* m = messengerOf(a); return m && m->exes.size() > 1; }  // 한 이름에 실행 파일이 여럿이다
// 실행 파일의 경로와 거기 적힌 이름으로 앱을 만든다. 창 제목은 받지 않는다
inline App appOf(const std::string& path, const std::string& described, unsigned long pid = 0, unsigned long long window = 0) {
    App a; a.key = pc::lowerAscii(path); a.pid = pid; a.window = window;
    const std::string file = a.key.substr(a.key.find_last_of("\\/") + 1);
    for (const Messenger& m : messengers()) for (const char* e : m.exes) if (file == e) { a.name = m.name; a.chat = true; return a; }
    a.name = !described.empty() ? described : path.substr(path.find_last_of("\\/") + 1, path.rfind('.') == std::string::npos || path.rfind('.') < path.find_last_of("\\/") + 1 ? std::string::npos : path.rfind('.') - path.find_last_of("\\/") - 1);
    return a;
}
inline std::string names(const std::vector<App>& v) { std::string s; for (const App& a : v) s += (s.empty() ? "" : ", ") + a.name; return s; }

// ---- 대화의 부탁 ----
constexpr const char *kList = "alert.list", *kFront = "alert.front";  // 동작 표에는 없다. 모델은 이 둘 가운데 하나인지만 고르고, 어느 앱인지는 앱이 채운다
enum class Kind { None, List, Front };
inline Kind kindOf(const std::string& action) { return action == kList ? Kind::List : action == kFront ? Kind::Front : Kind::None; }
// 새 알림이 왔는지 묻는 말에 창 읽기를 제안했으면 묻는 말로 본다(§2 "창 읽기를 제안하지 않는다"). 창의 글을 읽어 달라는 말은 아니다
inline bool asksAlerts(const std::string& input) {
    static const std::regex r("(?:알림|메신저|메시지|메세지|연락|카톡|디코|디엠|dm)[^.!?]*(?:왔|온거|온게|온것|온앱|온데|온곳|들어온|울린|울렸|쌓인|있어|있나|있니|없어|없나)"), no("화면|창|읽|요약|내용|글|맞춘|맞춰|예약");
    const std::string s = pc::lowerAscii(pc::squash(input)); return s.size() < 300 && std::regex_search(s, r) && !std::regex_search(s, no);
}
// 이번 말이 고른 앱만 남긴다. 앱 이름을 말했으면 그 앱, "메신저"면 메신저 가운데서만
inline std::vector<App> picked(const std::vector<App>& seen, const std::string& input) {
    const std::string s = pc::lowerAscii(pc::squash(input)), spaced = " " + pc::lowerAscii(input);
    const auto calls = [&](const std::string& w) { return s.find(pc::lowerAscii(pc::squash(w))) != std::string::npos; };
    const auto called = [&](const App& a) {
        if (a.chat) for (const Messenger& m : messengers()) if (a.name == m.name) return std::any_of(m.calls.begin(), m.calls.end(), [&](const char* w) { return spaced.find(std::string(" ") + w) != std::string::npos; });
        return a.name.size() > 3 && calls(a.name);
    };
    bool named = std::any_of(seen.begin(), seen.end(), called);
    for (const Messenger& m : messengers()) for (const char* w : m.calls) named = named || spaced.find(std::string(" ") + w) != std::string::npos;  // 본 적 없는 메신저를 말했으면 다른 앱으로 답하지 않는다
    static const std::regex notChat("메신저(?:는|를|은)?(?:말고|빼고|아닌|제외|외에|말고는)");
    const bool chat = s.find("메신저") != std::string::npos, other = std::regex_search(s, notChat);
    std::vector<App> out;
    for (const App& a : seen) if (named ? called(a) : !chat || a.chat != other) out.push_back(a);
    return out;
}
// 앞으로 가져오라고 분명히 부탁했는가. "알림 온 앱"을 이름 하나로 바꿔 #155의 앱 켜기 판정에 그대로 넣는다(하지 말라는 말, 거둔 말도 거기서 본다)
inline bool plainlyAsked(const std::string& input) {
    if (input.size() > 300) return false;  // 긴 글은 정규식의 셈 한도에 걸린다. 바로 하지 않고 묻는다
    static const std::regex what("(?:(?:새|방금|아까|지금) ?)*(?:메신저 ?|알림|알람|메시지|메세지|연락|톡|카톡|디코)[^.!?,]*?(?:앱|거|것|걸|게|데|곳|애|메신저|창|프로그램)(?= |을|를|은|는|이|가|도|만|부터|좀|으로|로|들|랑|$)|(?:깜빡|반짝)[^.!?,]*?(?:앱|거|것|걸|게|데|곳|애|메신저|창|프로그램)(?= |을|를|은|는|이|가|도|만|부터|좀|으로|로|들|랑|$)|메신저");
    const std::string name = "가나다마";
    const std::string s = std::regex_replace(input, what, " " + name + " ", std::regex_constants::format_first_only);
    return s != input && pc::originOf(pc::Action::Focus, name, s) == pc::Origin::User;
}
constexpr const char* kNoneText = "켜 둔 동안 본 건 없어. 작업 표시줄에 없는 앱은 모를 수 있어.";

// ---- 살피기 ----
struct Env { bool quiet = false, fullscreen = false, locked = false, away = false; };
struct Line { std::string text, speech; };  // speech 가 비면 화면에만 보인다. 앱 이름은 넣지 않는다

class Book {
public:
    Settings settings() const { std::lock_guard<std::mutex> lk(m_); return s_; }
    void use(const Settings& s) {
        std::lock_guard<std::mutex> lk(m_);
        s_ = s; look_.reset();
        if (!s_.pcOn()) { drop([](const std::string& k) { return k.rfind(kChat, 0) != 0; }); for (auto& p : problems_) p.second.since.reset(); blind_.clear(); }
        if (!s_.chatOn()) { drop([](const std::string& k) { return k.rfind(kChat, 0) == 0; }); seen_.clear(); }  // 끄면 본 것을 잊는다
    }
    // 앱이 깜빡였다. viewing: 지금 그 앱을 보고 있다
    void flashed(const App& a, bool viewing, Time) {
        std::lock_guard<std::mutex> lk(m_);
        if (!s_.chatOn() || a.key.empty()) return;
        if (viewing) { forget(a.key); return; }
        const auto it = std::find_if(seen_.begin(), seen_.end(), [&](const App& x) { return x.key == a.key; });
        if (it == seen_.end()) seen_.push_back(a); else *it = a;
        if (a.chat) queue(kChat + a.key, {a.name + "에 새 알림이 왔어.", "メッセンジャーに新しいお知らせが来ています。"});
    }
    void viewed(const std::string& key) { std::lock_guard<std::mutex> lk(m_); forget(key); }
    std::vector<App> seen() const { std::lock_guard<std::mutex> lk(m_); return seen_; }
    std::vector<std::string> unread() const { std::lock_guard<std::mutex> lk(m_); return blind_; }  // 읽지 못해 살피지 않는 값

    // 화면이 묻는 때마다 부른다. PC 상태는 1분에 한 번만 본다. front: 지금 앞에 있는 앱
    std::optional<Line> tick(const std::function<pcstate::State()>& read, const Env& e, const std::string& front, Time now) {
        std::lock_guard<std::mutex> lk(m_);
        if (!s_.on) return std::nullopt;
        const bool hold = e.locked || e.away, freed = std::exchange(held_, hold) && !hold;
        if (s_.pc && (!look_ || now - *look_ >= minutes(1) || (freed && !lines_.empty()))) {  // 모아 둔 것을 말하기 전에는 지금의 값을 다시 본다
            if (const pcstate::State s = read(); s.pc.ready) {
                if (look_ && now - *look_ > seconds(150)) for (auto& p : problems_) p.second.since.reset();  // 그사이는 보지 못했다(절전 등). 이어진 것으로 세지 않는다
                look_ = now; check(s, now);
            }
        }
        if (hold) return std::nullopt;  // 모아 두었다가 풀리거나 다시 쓰면 한 번에 말한다(자리 비움은 결정 8093872700)
        if (!front.empty()) forget(front);
        Line out; std::vector<std::string> spoken; std::vector<std::pair<std::string, Line>> blind;
        for (const auto& [key, l] : lines_) {  // 말한 기록(told, toldAt, chatSaid_)은 여기서, 실제로 내보낼 때만 남긴다
            if (key.rfind(kChat, 0) == 0) {
                const std::string app = key.substr(std::string(kChat).size()); const auto last = chatSaid_.find(app);
                if (last != chatSaid_.end() && now - last->second < minutes(10)) continue;  // 말한 지 10분이 안 됐다. 물으면 답한다
                chatSaid_[app] = now;
            } else {
                Problem& p = problems_[key]; if (!p.seen) { blind.push_back({key, l}); continue; }  // 지금 값을 읽지 못한다. 읽힐 때 다시 본다
                p.told = true; p.toldAt = now;
            }
            out.text += (out.text.empty() ? "" : " ") + l.text;
            if (std::find(spoken.begin(), spoken.end(), l.speech) == spoken.end()) spoken.push_back(l.speech);
        }
        lines_ = std::move(blind);
        if (out.text.empty()) return std::nullopt;
        if (!e.quiet && !e.fullscreen) { out.speech = "お知らせです。"; for (const std::string& s : spoken) out.speech += s; }
        return out;
    }

private:
    static constexpr const char* kChat = "chat:";
    struct Problem { std::optional<Time> since, toldAt; bool told = false, seen = false; };  // told: 이번에 말했고 아직 나아지지 않았다. seen: 방금 읽혔다
    void queue(const std::string& key, const Line& l) { for (auto& x : lines_) if (x.first == key) { x.second = l; return; } lines_.push_back({key, l}); }
    template <class F> void drop(F f) { lines_.erase(std::remove_if(lines_.begin(), lines_.end(), [&](const auto& x) { return f(x.first); }), lines_.end()); }
    void forget(const std::string& key) { seen_.erase(std::remove_if(seen_.begin(), seen_.end(), [&](const App& a) { return a.key == key; }), seen_.end()); drop([&](const std::string& k) { return k == kChat + key; }); }
    void judge(const std::string& key, bool readable, bool bad, bool good, minutes hold, const Line& l, Time now) {
        Problem& p = problems_[key];
        p.seen = readable; if (!readable || !bad) p.since.reset();
        if (readable && good) p.told = false;
        if (readable && !bad) drop([&](const std::string& k) { return k == key; });  // 말하기 전에 기준을 벗어났으면 말하지 않는다
        if (!readable || !bad) return;
        if (!p.since) p.since = now;
        const bool kept = std::any_of(lines_.begin(), lines_.end(), [&](const auto& x) { return x.first == key; });  // 모아 둔 것은 값만 지금 것으로 바꾼다
        if (kept || (now - *p.since >= hold && !p.told && !(p.toldAt && now - *p.toldAt < hours(6)))) queue(key, l);
    }
    void check(const pcstate::State& s, Time now) {
        blind_.clear(); for (auto& p : problems_) p.second.seen = false;
        const bool fresh = now - s.when <= std::chrono::milliseconds(pcstate::kStaleMs);
        const bool disks = fresh && s.disksRead && !s.disks.empty();
        if (!disks) blind_.push_back("저장 공간");
        if (disks) for (const pcstate::Disk& d : s.disks) if (!d.external) {
            if (d.freeGb < 0) blind_.push_back(d.name + " 저장 공간");
            const std::string gb = d.freeGb < 1 ? "1GB도 안 남았어." : std::to_string(static_cast<int>(std::floor(d.freeGb))) + "GB밖에 안 남았어.";
            judge("disk:" + d.name, d.freeGb >= 0, d.freeGb < 10, d.freeGb > 12, minutes(0), {d.name.substr(0, 1) + " 드라이브가 " + gb, "ディスクの空きが、残り少なくなっています。"}, now);
        }
        const int ram = s.pc.ramPercent; const bool ramOk = fresh && ram >= 0;
        if (!ramOk) blind_.push_back("메모리");
        judge("ram", ramOk, ram >= 90, ram < 85, minutes(5), {"메모리를 5분째 거의 다 쓰고 있어.", "メモリを五分ほど、ほとんど使い切っています。"}, now);
        const bool gpuOk = fresh && s.pc.gpu == overlay::PcSnapshot::Gpu::Ok;
        if (!gpuOk) blind_.push_back(s.pc.gpu == overlay::PcSnapshot::Gpu::NoSensor ? "그래픽카드 온도(센서 없음)" : "그래픽카드 온도");
        judge("gpu", gpuOk, s.pc.gpuTemp >= 85, s.pc.gpuTemp < 80, minutes(5), {"그래픽카드가 5분째 85도를 넘었어.", "グラフィックカードが、五分ほど熱いままです。"}, now);
    }

    mutable std::mutex m_;
    Settings s_; std::vector<App> seen_; std::map<std::string, Problem> problems_; std::map<std::string, Time> chatSaid_;
    std::vector<std::pair<std::string, Line>> lines_; std::vector<std::string> blind_; std::optional<Time> look_; bool held_ = false;
};

}  // namespace watching
