#pragma once
// 시험 앱에 실제 키보드·마우스 입력을 보내는 도구(Issue #50 범위 8)의 안전 조건과 단계. Win32 를 쓰지 않아 가짜 OS 로 검사한다.
// 조건: 사용자 입력이 5분 이상 없을 때만 시작, 매 입력 직전에 전경 창(단추를 누를 때는 그 자리의 창도)이 시험 프로세스인지 확인,
// 우리가 보낸 것이 아닌 입력이 생기면 즉시 중단, 중단할 때 누른 키·단추를 모두 뗀다. 사용자 입력의 내용은 읽지 않는다(마지막 입력 시각만 본다).
#include <cstdlib>
#include <functional>
#include <set>
#include <string>
#include <vector>

namespace inputdriver {

constexpr unsigned long long kIdleMs = 5 * 60 * 1000;
constexpr unsigned kVkShift = 0x10, kVkHangul = 0x15;
constexpr unsigned kSettleMs = 60;  // 우리 입력이 마지막 입력 시각에 반영되기를 기다리는 상한
constexpr unsigned kPaceMs = 25;    // 입력 사이 간격
constexpr unsigned kPollMs = 50;    // 기다리는 동안 확인 간격

struct Event {
    enum Kind { KeyDown, KeyUp, Char, MouseMove, ButtonDown, ButtonUp } kind;
    unsigned vk = 0;    // KeyDown·KeyUp 은 가상 키, Char 는 UTF-16 코드
    int x = 0, y = 0;   // 마우스 위치(화면 좌표)
};

struct Os {
    std::function<unsigned long long()> now;              // 밀리초
    std::function<unsigned long long()> lastInput;        // 마지막 입력 시각(now 와 같은 시계). 내용은 읽지 않는다
    std::function<unsigned long()> foregroundPid;
    std::function<unsigned long(int, int)> pidAt;         // 그 점을 누르면 받는 창의 프로세스
    std::function<int()> hangulMode;                      // 전경 창의 한/영: 1 한글, 0 영문, -1 알 수 없음
    std::function<void(unsigned)> sleep;
    std::function<bool(const Event&)> send;
};

struct Step {
    enum Kind { Keys, Click, Drag, Text, Hangul, Wait } kind;
    std::vector<unsigned> keys;  // Keys: 누르는 순서(조합은 보조 키부터), 뗄 때는 거꾸로
    int x = 0, y = 0, x2 = 0, y2 = 0;
    std::string text;
    unsigned ms = 0;
};

enum class Result { Done = 0, Usage = 1, NotIdle = 2, NotForeground = 3, UserInput = 4, SendFailed = 5, Unsupported = 6 };
inline const char* name(Result r) {
    switch (r) {
        case Result::Done: return "done"; case Result::Usage: return "usage"; case Result::NotIdle: return "not-idle"; case Result::NotForeground: return "not-foreground";
        case Result::UserInput: return "user-input"; case Result::SendFailed: return "send-failed"; case Result::Unsupported: return "unsupported";
    }
    return "?";
}
struct Report { Result result = Result::Done; size_t step = 0, sent = 0; bool imeChanged = false; };  // step: 중단한 단계(0부터)

// ---- 단계 해석 ----
inline bool parseKey(const std::string& text, unsigned& vk) {
    std::string t; for (char c : text) t += static_cast<char>(c >= 'A' && c <= 'Z' ? c - 'A' + 'a' : c);
    struct Named { const char* name; unsigned vk; };
    for (const Named& n : {Named{"ctrl", 0x11}, {"alt", 0x12}, {"shift", 0x10}, {"win", 0x5B}, {"enter", 0x0D}, {"escape", 0x1B}, {"esc", 0x1B}, {"tab", 0x09}, {"space", 0x20}, {"backspace", 0x08}, {"delete", 0x2E},
                            {"left", 0x25}, {"up", 0x26}, {"right", 0x27}, {"down", 0x28}, {"home", 0x24}, {"end", 0x23}, {"hangul", kVkHangul}})
        if (t == n.name) { vk = n.vk; return true; }
    if (t.size() == 1 && ((t[0] >= 'a' && t[0] <= 'z') || (t[0] >= '0' && t[0] <= '9'))) { vk = static_cast<unsigned>(t[0] >= 'a' ? t[0] - 'a' + 'A' : t[0]); return true; }
    if (t.size() >= 2 && t.size() <= 3 && t[0] == 'f' && t.find_first_not_of("0123456789", 1) == std::string::npos) { const int n = std::atoi(t.c_str() + 1); if (n >= 1 && n <= 24) { vk = 0x70u + static_cast<unsigned>(n - 1); return true; } }
    return false;
}
inline bool parseNumber(const std::string& s, int& out) {
    if (s.empty() || s.size() > 7 || s.find_first_not_of("0123456789", s[0] == '-' ? 1 : 0) != std::string::npos || s == "-") return false;
    out = std::atoi(s.c_str()); return true;
}
// 낱말 목록: key <키> | hotkey <조합> | click x y | drag x y x2 y2 | text <ASCII> | hangul <두벌식 자판의 영문 글쇠> | wait <ms>
inline bool parseSteps(const std::vector<std::string>& w, std::vector<Step>& out, std::string& why) {
    for (size_t i = 0; i < w.size();) {
        const std::string verb = w[i++];
        auto need = [&](size_t n) { if (i + n <= w.size()) return true; why = verb + " 의 값이 모자라"; return false; };
        Step s{};
        if (verb == "key" || verb == "hotkey") {
            if (!need(1)) return false;
            const std::string combo = w[i++]; size_t pos = 0; s.kind = Step::Keys;
            while (pos <= combo.size()) {
                size_t end = combo.find('+', pos); if (end == std::string::npos) end = combo.size();
                unsigned vk = 0; if (!parseKey(combo.substr(pos, end - pos), vk)) { why = "알 수 없는 키: " + combo; return false; }
                s.keys.push_back(vk); pos = end + 1;
            }
        } else if (verb == "click" || verb == "drag") {
            s.kind = verb == "click" ? Step::Click : Step::Drag;
            if (!need(s.kind == Step::Click ? 2 : 4)) return false;
            if (!parseNumber(w[i], s.x) || !parseNumber(w[i + 1], s.y) || (s.kind == Step::Drag && (!parseNumber(w[i + 2], s.x2) || !parseNumber(w[i + 3], s.y2)))) { why = verb + " 의 좌표가 숫자가 아니야"; return false; }
            i += s.kind == Step::Click ? 2 : 4;
        } else if (verb == "text" || verb == "hangul") {
            if (!need(1)) return false;
            s.kind = verb == "text" ? Step::Text : Step::Hangul; s.text = w[i++];
            bool ok = !s.text.empty();
            for (char c : s.text) ok = ok && (s.kind == Step::Text ? (c >= 0x20 && c < 0x7f) : ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == ' '));
            if (!ok) { why = verb + " 에 쓸 수 없는 글자가 있어"; return false; }
        } else if (verb == "wait") {
            int ms = 0; if (!need(1)) return false;
            if (!parseNumber(w[i++], ms) || ms < 0 || ms > 600000) { why = "wait 는 0~600000 ms"; return false; }
            s.kind = Step::Wait; s.ms = static_cast<unsigned>(ms);
        } else { why = "알 수 없는 동작: " + verb; return false; }
        out.push_back(s);
    }
    if (out.empty()) { why = "동작이 없어"; return false; }
    return true;
}

// ---- 실행 ----
class Driver {
public:
    Driver(Os os, std::set<unsigned long> pids) : os_(std::move(os)), pids_(std::move(pids)) {}
    // 중단이든 정상 종료든 돌아올 때는 누른 키·단추가 없다. 여러 번 불러도 된다(콘솔 닫기 처리에서도 부른다).
    void releaseAll() {
        while (!held_.empty()) { Event up = held_.back(); held_.pop_back(); up.kind = up.kind == Event::KeyDown ? Event::KeyUp : Event::ButtonUp; os_.send(up); }
    }
    Report run(const std::vector<Step>& steps) {
        Report r;
        expected_ = os_.lastInput();
        if (os_.now() - expected_ < kIdleMs) { r.result = Result::NotIdle; return r; }
        for (; r.step < steps.size() && r.result == Result::Done; ++r.step) r.result = one(steps[r.step], r);
        if (r.result != Result::Done) --r.step;
        releaseAll();
        return r;
    }

private:
    Result check() {
        if (os_.lastInput() != expected_) return Result::UserInput;
        if (!pids_.count(os_.foregroundPid())) return Result::NotForeground;
        return Result::Done;
    }
    Result put(const Event& e, Report& r) {
        Result c = check();
        if (c != Result::Done) return c;
        if (e.kind == Event::ButtonDown && !pids_.count(os_.pidAt(e.x, e.y))) return Result::NotForeground;
        const unsigned long long before = os_.lastInput();
        if (!os_.send(e)) return Result::SendFailed;
        ++r.sent;
        if (e.kind == Event::KeyDown || e.kind == Event::ButtonDown) held_.push_back(e);
        if (e.kind == Event::KeyUp || e.kind == Event::ButtonUp)
            for (size_t i = held_.size(); i-- > 0;) if ((held_[i].kind == Event::KeyDown) == (e.kind == Event::KeyUp) && held_[i].vk == e.vk) { held_.erase(held_.begin() + i); break; }
        // 우리 입력이 마지막 입력 시각에 반영되면 그 값을 기준으로 삼는다.
        for (unsigned waited = 0; os_.lastInput() == before && waited < kSettleMs; waited += 5) os_.sleep(5);
        expected_ = os_.lastInput();
        return pause(kPaceMs);
    }
    Result pause(unsigned ms) {  // 기다리는 동안에도 사용자 입력을 본다(전경은 다음 입력 직전에 본다)
        for (unsigned left = ms; left;) { const unsigned slice = left < kPollMs ? left : kPollMs; os_.sleep(slice); left -= slice; if (os_.lastInput() != expected_) return Result::UserInput; }
        return Result::Done;
    }
    Result tap(const std::vector<unsigned>& keys, Report& r) {
        Result x = Result::Done;
        for (size_t i = 0; i < keys.size() && x == Result::Done; ++i) x = put({Event::KeyDown, keys[i]}, r);
        for (size_t i = keys.size(); i-- > 0 && x == Result::Done;) x = put({Event::KeyUp, keys[i]}, r);
        return x;
    }
    Result one(const Step& s, Report& r) {
        Result x = Result::Done;
        switch (s.kind) {
            case Step::Wait: return pause(s.ms);
            case Step::Keys: return tap(s.keys, r);
            case Step::Text: for (char c : s.text) { if (x == Result::Done) x = put({Event::Char, static_cast<unsigned>(c)}, r); } return x;
            case Step::Click:
            case Step::Drag: {
                x = put({Event::MouseMove, 0, s.x, s.y}, r);
                if (x == Result::Done) x = put({Event::ButtonDown, 0, s.x, s.y}, r);
                int lastX = s.x, lastY = s.y;
                if (s.kind == Step::Drag) for (int i = 1; i <= 20 && x == Result::Done; ++i) { lastX = s.x + (s.x2 - s.x) * i / 20; lastY = s.y + (s.y2 - s.y) * i / 20; x = put({Event::MouseMove, 0, lastX, lastY}, r); }
                if (x == Result::Done) x = put({Event::ButtonUp, 0, lastX, lastY}, r);
                return x;
            }
            case Step::Hangul: {
                x = check(); if (x != Result::Done) return x;
                const int mode = os_.hangulMode();
                if (mode < 0) return Result::Unsupported;
                if (mode == 0) { x = tap({kVkHangul}, r); r.imeChanged = true; }
                for (char c : s.text) {
                    if (x != Result::Done) break;
                    const bool upper = c >= 'A' && c <= 'Z';
                    const unsigned vk = c == ' ' ? 0x20u : static_cast<unsigned>(upper ? c : c - 'a' + 'A');
                    x = upper ? tap({kVkShift, vk}, r) : tap({vk}, r);
                }
                if (mode == 0 && x == Result::Done) { x = tap({kVkHangul}, r); if (x == Result::Done) r.imeChanged = false; }
                return x;  // 중단했으면 더 보내지 않는다. 한/영이 바뀐 채일 수 있음을 imeChanged 로 알린다
            }
        }
        return x;
    }
    Os os_; std::set<unsigned long> pids_;
    std::vector<Event> held_;
    unsigned long long expected_ = 0;
};

}  // namespace inputdriver
