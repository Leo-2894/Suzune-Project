#pragma once
// 먼저 말 걸기(Issue #126 범위 3): 알림과 말 걸기의 규칙. 시계·입력·화면 상태는 부르는 쪽이 넘긴다(시험은 흉내 낸 값).
// 알림은 대화 호출의 답 맨 끝 한 줄(또는 `.` 명령)로 만들고, 그 시각에는 모델 없이 정해진 틀로 말한다. 저장·반복·놓친 알림은 alarmstore.hpp(Issue #131 §6).
// 말 걸기는 기본 꺼짐. 켜면 정한 시간 동안 대화가 없고 사용자가 PC 를 쓰는 중일 때만, 하루 상한·방해 금지·전체 화면·잠금을 지킨다.
#include <algorithm>
#include <cstdio>
#include <ctime>
#include <string>
#include <vector>
#include "alarm.hpp"

namespace proactive {

// 지금 시각(PC 지역 시간의 벽시계 초, alarm.hpp 와 같은 값)과 그날 0시부터의 초. 앱은 wallClock, 시험은 흉내 낸 값을 쓴다
struct Clock { long long now = 0; int secOfDay = 0; };
inline Clock wallClock() {
    const std::time_t t = std::time(nullptr); std::tm tm{}; localtime_s(&tm, &t);
    const int sec = tm.tm_hour * 3600 + tm.tm_min * 60 + (std::min)(tm.tm_sec, 59);
    return {alarms::dayOf(tm.tm_year + 1900, tm.tm_mon + 1, tm.tm_mday) * alarms::kDay + sec, sec};
}
// ---- 알림 줄: [remind:때] 한국어 알림말 | 일본어(더빙용). 때의 형식과 시각 해석은 alarm.hpp, 저장·울리기는 alarmstore.hpp(Issue #131 §6) ----
namespace detail {
inline std::string trim(const std::string& s) {
    const size_t a = s.find_first_not_of(" \t\r\n"), b = s.find_last_not_of(" \t\r\n");
    return a == std::string::npos ? std::string() : s.substr(a, b - a + 1);
}
inline bool digits(const std::string& s) { return !s.empty() && s.size() <= 4 && std::all_of(s.begin(), s.end(), [](char c) { return c >= '0' && c <= '9'; }); }
}  // namespace detail

// 답에서 줄 맨 앞의 알림 줄을 빼서(잘못된 줄도 뺀다) 그 줄을 돌려준다. 없으면 빈 문자열이고 답은 그대로다
inline std::string cutLine(std::string& reply) {
    const size_t at = reply.find("[remind:");
    if (at == std::string::npos || (at > 0 && reply[at - 1] != '\n')) return {};
    const size_t eol = reply.find('\n', at);
    std::string line = reply.substr(at, eol == std::string::npos ? std::string::npos : eol - at);
    reply = detail::trim(reply.substr(0, at) + (eol == std::string::npos ? std::string() : reply.substr(eol)));
    return line;
}

// 뗀 줄을 동작 표의 알림 만들기 대상 글("<때> > <알릴 말> > <일본어>")로 바꾼다. 형식이 틀리면 때가 비어 실행기가 거부한다
inline std::string lineWords(const std::string& line) {
    const size_t close = line.find(']');
    if (line.size() < 8 || close == std::string::npos) return "? > 알림";
    std::string body = line.substr(close + 1);
    for (char& c : body) if (c == '>') c = ' ';
    const size_t bar = body.find('|');
    return detail::trim(line.substr(8, close - 8)) + " > " + detail::trim(body.substr(0, bar)) + " > " + (bar == std::string::npos ? std::string() : detail::trim(body.substr(bar + 1)));
}

// 모델에게 주는 알림 형식(대화 호출의 지시에 붙인다). today 는 "2026-12-15(화)"
inline std::string instruction(const std::string& today) {
    return "[알림 형식] 사용자가 어느 때에 알려 달라거나, 했는지 챙겨 달라(물어봐 달라)고 하면 답의 맨 마지막에 `[remind:때] 알릴 말 | 같은 뜻의 일본어` 한 줄을 붙인다. 때는 `+분`, `+초s`(초를 말했을 때) 또는 `날짜나-반복 am나-pm 시:분`이다. "
           "날짜는 `MM/DD`, `d+N`(N일 뒤, 내일은 d+1), `월`~`일`(다가오는 요일), 반복은 `daily`, `weekday`(평일), `weekly 월수`이고 없으면 비운다. "
           "am·pm 은 사용자가 오전·오후(아침·저녁 등)를 말했을 때만 쓴다. 예: `+10`, `+45s`, `3:00`, `pm 3:00`, `12/21 15:00`, `daily am 9:00`, `weekday 8:00`, `weekly 월 10:00`. 오늘은 " + today + "이다. "
           "알릴 말은 사용자의 말에서 짧게 뽑고, 없으면 `알림`이라고 쓴다. 했는지 챙겨 달라는 부탁이면 할 일을 `~기`로 쓴다(예: `약 먹기`). 매월·매년 반복은 못 한다고 말한다. 알림을 부탁하지 않았으면 이 줄을 쓰지 않는다. 맞췄는지는 앱이 알린다.";
}

// 알림 시각의 말: 모델을 부르지 않는 정해진 틀
inline std::string reminderText(const std::string& name, const std::string& text) { return name + ": 알림이야. " + text; }
inline std::string reminderSpeech(const std::string& ja) { return "お知らせです。" + ja; }

// 할 일을 묻는 말(Issue #139 §4-3). again: 앞 물음에 답이 없었다
inline std::string choreText(const std::string& name, const std::string& question, bool again) { return name + ": " + question + (again ? " 아직 답을 못 들어서 다시 물어봐." : ""); }
inline std::string choreSpeech(const std::string& ja) { return "確認です。" + ja + "。もう終わりましたか?"; }

// ---- 말 걸기 ----
struct Settings { bool on = false; int minutes = 60, dailyCap = 5, quietFrom = 23 * 60, quietTo = 8 * 60; };  // 방해 금지는 분(0시 기준), 같으면 없음
// 지금 상태: 시각(초), 그날 0시부터의 초, 마지막 대화·입력 시각(초), 전체 화면 앱, 잠금 화면
struct Env { long long now = 0; int secOfDay = 0; long long lastChat = 0, lastInput = 0; bool fullscreen = false, locked = false; };
constexpr long long kAwaySec = 5 * 60;  // 이만큼 입력이 없으면 자리를 비운 것으로 본다
enum class Why { Off, Quiet, Fullscreen, Locked, Away, Waiting, Cap, Go };

// 화면이 보낸 설정 한 줄("talk on|off", "minutes 10~720", "cap 1~20", "quiet 시-시")을 검사해 바꾼다.
// 성공이면 빈 문자열과 settings.txt 에 남길 키·값, 실패면 이유(설정은 그대로)
inline std::string change(Settings& s, const std::string& body, std::string& key, std::string& value) {
    const size_t sp = body.find(' ');
    const std::string verb = body.substr(0, sp), arg = sp == std::string::npos ? std::string() : body.substr(sp + 1);
    auto num = [](const std::string& t, int lo, int hi, int& out) { if (!detail::digits(t) || t.size() > 3) return false; out = std::stoi(t); return out >= lo && out <= hi; };
    int a = 0, b = 0;
    if (verb == "talk" && (arg == "on" || arg == "off")) { s.on = arg == "on"; key = "talk"; value = arg; return {}; }
    if (verb == "minutes" && num(arg, 10, 720, a)) { s.minutes = a; key = "talkMinutes"; value = std::to_string(a); return {}; }
    if (verb == "cap" && num(arg, 1, 20, a)) { s.dailyCap = a; key = "talkCap"; value = std::to_string(a); return {}; }
    const size_t dash = arg.find('-');
    if (verb == "quiet" && dash != std::string::npos && num(arg.substr(0, dash), 0, 23, a) && num(arg.substr(dash + 1), 0, 23, b)) {
        s.quietFrom = a * 60; s.quietTo = b * 60; key = "talkQuiet"; value = std::to_string(a) + "-" + std::to_string(b); return {};
    }
    return "말 걸기 설정은 talk on|off, minutes 10~720, cap 1~20, quiet 시-시(0~23) 만 받아.";
}
// settings.txt 의 값(read(키))으로 시작한다. 없거나 틀린 값은 기본값
template <class Read> Settings load(Read read) {
    Settings s; std::string k, v;
    for (const char* key : {"talk", "talkMinutes", "talkCap", "talkQuiet"}) {
        const std::string saved = read(key);
        if (saved.empty()) continue;
        const std::string verb = std::string(key) == "talk" ? "talk" : std::string(key) == "talkMinutes" ? "minutes" : std::string(key) == "talkCap" ? "cap" : "quiet";
        change(s, verb + " " + saved, k, v);
    }
    return s;
}

inline bool quiet(const Settings& s, int secOfDay) {
    const int m = secOfDay / 60;
    if (s.quietFrom == s.quietTo) return false;
    return s.quietFrom < s.quietTo ? m >= s.quietFrom && m < s.quietTo : m >= s.quietFrom || m < s.quietTo;
}
inline Why decide(const Settings& s, const Env& e, int today) {
    if (!s.on) return Why::Off;
    if (quiet(s, e.secOfDay)) return Why::Quiet;
    if (e.fullscreen) return Why::Fullscreen;
    if (e.locked) return Why::Locked;
    if (e.now - e.lastInput > kAwaySec) return Why::Away;
    if (e.now - e.lastChat < s.minutes * 60LL) return Why::Waiting;
    if (today >= s.dailyCap) return Why::Cap;
    return Why::Go;
}

// 하루 횟수(날이 바뀌면 0)와 마지막으로 말을 건 시각을 들고 판정한다
class Talker {
public:
    Why check(const Settings& s, const Env& e) { roll(e); return decide(s, e, count_); }
    void spoke(const Env& e) { roll(e); ++count_; last_ = e.now; }
    int today() const { return count_; }
    long long lastTalk() const { return last_; }
private:
    void roll(const Env& e) { const long long d = (e.now - e.secOfDay) / 86400; if (d != day_) { day_ = d; count_ = 0; } }
    long long day_ = -1, last_ = 0;
    int count_ = 0;
};

// 알림은 방해 금지 시간에도 말한다. 전체 화면 앱을 쓰는 중이면 화면에만 보인다
inline bool reminderVoice(const Env& e) { return !e.fullscreen; }

// 말 걸기 호출에 넣는 지시(사용자 말 자리가 아니라 개발자 지시로 넣는다). 화면·웹 자료는 붙이지 않는다
inline std::string talkPrompt(long long idleMinutes) {
    return "[먼저 말 걸기] 사용자가 PC 를 쓰고 있고 " + std::to_string(idleMinutes) + "분 동안 대화가 없었다. 캐릭터로서 먼저 짧게(한두 문장) 말을 건다. "
           "화면이나 웹은 보지 않았으니 그 내용을 아는 척하지 않는다. 넣어 준 이전 대화에 없는 일을 사용자가 말했거나 했다고 하지 않는다. "
           "사용자의 일·기분·상황을 짐작해 '아까 ~라고 했지'처럼 말하지 않고, 이전 대화에 실제로 있는 말만 이어 받는다. "
           "이전 대화가 없으면 처음 말을 거는 것처럼 한다. 작업 제안 줄과 기억 줄은 쓰지 않는다.";
}

}  // namespace proactive
