#pragma once
// 시험 앱에 실제 키보드·마우스 입력을 보내는 도구(Issue #50 범위 8, #52 범위 3)의 안전 조건과 단계. Win32 를 쓰지 않아 가짜 OS 로 검사한다.
// 조건: 사용자 입력이 5분 이상 없을 때만 시작, 매 입력 직전에 전경 창(단추를 누를 때는 그 자리의 창도)이 시험 프로세스인지 확인,
// 우리가 보낸 것이 아닌 입력이 생기거나 감시를 믿을 수 없으면 즉시 중단, 화면 밖 좌표는 거절, 중단할 때 누른 키·단추를 모두 떼고 남으면 알린다.
// 사용자 입력의 내용은 읽지 않는다(마지막 입력 시각과 도구 표시의 유무만 본다).
#include <cstdlib>
#include <functional>
#include <mutex>
#include <set>
#include <string>
#include <utility>
#include <vector>

namespace inputdriver {

constexpr unsigned long long kIdleMs = 5 * 60 * 1000;
constexpr unsigned kVkShift = 0x10, kVkHangul = 0x15;
constexpr unsigned kPaceMs = 25;    // 입력 사이 간격
constexpr unsigned kPollMs = 50;    // 기다리는 동안 확인 간격
constexpr unsigned kSettleMs = 50;  // 뗀 뒤 눌림 상태를 읽기까지
constexpr int kCatchUps = 4;        // 감시가 마지막 입력을 따라오기를 kPollMs 씩 기다리는 횟수

struct Event {
    enum Kind { KeyDown, KeyUp, Char, MouseMove, ButtonDown, ButtonUp } kind;
    unsigned vk = 0;    // KeyDown·KeyUp 은 가상 키, Char 는 UTF-16 코드
    int x = 0, y = 0;   // 마우스 위치(화면 좌표)
};

struct Os {
    std::function<unsigned long long()> now;              // 밀리초
    std::function<bool(unsigned long long&)> lastInput;   // 마지막 입력 시각(now 와 같은 시계). 읽지 못하면 false
    std::function<unsigned long long()> lastSeen;         // 감시가 마지막으로 입력을 본 시각(감시를 건 시각부터)
    std::function<bool()> foreignInput;                   // 시작한 뒤 도구의 표시가 없는 입력이 들어온 적이 있는가
    std::function<unsigned long()> foregroundPid;
    std::function<unsigned long(int, int)> pidAt;         // 그 점을 누르면 받는 창의 프로세스
    std::function<bool(int, int)> onScreen;               // 그 점이 어느 모니터 안인가
    std::function<bool(const Event&)> down;               // 그 키(KeyDown)·왼쪽 단추(ButtonDown)가 지금 눌려 있는가
    std::function<int()> hangulMode;                      // 전경 창의 한/영: 1 한글, 0 영문, -1 알 수 없음
    std::function<void(unsigned)> sleep;
    std::function<bool(const Event&)> send;
};

// OS 의 32비트 입력 시각을 64비트 시계로 옮긴다. 시계보다 앞선 값은 방금으로 본다.
inline unsigned long long tickTime(unsigned long long now, unsigned tick) {
    const unsigned ago = static_cast<unsigned>(now) - tick;
    return ago > 0x80000000u ? now : now - ago;
}

struct Step {
    enum Kind { Keys, Click, Drag, Text, Hangul, Wait } kind;
    std::vector<unsigned> keys;  // Keys: 누르는 순서(조합은 보조 키부터), 뗄 때는 거꾸로
    int x = 0, y = 0, x2 = 0, y2 = 0;
    std::string text;
    unsigned ms = 0;
};

enum class Result { Done = 0, Usage = 1, NotIdle = 2, NotForeground = 3, UserInput = 4, SendFailed = 5, Unsupported = 6, OffScreen = 7, WatchLost = 8, Stuck = 9 };
inline const char* name(Result r) {
    switch (r) {
        case Result::Done: return "done"; case Result::Usage: return "usage"; case Result::NotIdle: return "not-idle"; case Result::NotForeground: return "not-foreground";
        case Result::UserInput: return "user-input"; case Result::SendFailed: return "send-failed"; case Result::Unsupported: return "unsupported";
        case Result::OffScreen: return "off-screen"; case Result::WatchLost: return "watch-lost"; case Result::Stuck: return "stuck";
    }
    return "?";
}
struct Report {
    Result result = Result::Done; size_t step = 0, sent = 0; bool imeChanged = false;  // step: 중단한 단계(0부터)
    unsigned stuck = 0; Result cause = Result::Done;  // stuck: 떼지 못했거나 눌린 채인 키·단추 수. 있으면 result 는 Stuck, 중단 이유는 cause
};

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
    // 콘솔 종료 처리(다른 스레드)에서 부른다: 누른 것을 떼고, 이 뒤로는 아무것도 보내지 않는다.
    void stop() { std::lock_guard<std::mutex> hold(lock_); stopped_ = true; release(); }
    // 중단이든 정상 종료든 돌아올 때는 누른 키·단추를 뗀 뒤다. 떼지 못한 것은 stuck 으로 알린다.
    Report run(const std::vector<Step>& steps) {
        Report r;
        for (; r.step < steps.size(); ++r.step) {  // 화면 밖 좌표가 하나라도 있으면 아무것도 보내지 않는다
            const Step& s = steps[r.step];
            if (((s.kind == Step::Click || s.kind == Step::Drag) && !os_.onScreen(s.x, s.y)) || (s.kind == Step::Drag && !os_.onScreen(s.x2, s.y2))) { r.result = Result::OffScreen; return r; }
        }
        r.step = 0;
        unsigned long long last = 0;
        if (!os_.lastInput(last)) { r.result = Result::Unsupported; return r; }
        const unsigned long long now = os_.now();  // 마지막 입력 시각을 먼저 읽는다(순서가 바뀌면 방금 입력이 시계보다 뒤가 된다)
        if (now < last || now - last < kIdleMs) { r.result = Result::NotIdle; return r; }
        for (; r.step < steps.size() && r.result == Result::Done; ++r.step) r.result = one(steps[r.step], r);
        if (r.result != Result::Done) --r.step;
        { std::lock_guard<std::mutex> hold(lock_); release(); }
        if (!pressed_.empty()) {
            os_.sleep(kSettleMs);
            std::lock_guard<std::mutex> hold(lock_);
            for (const Key& k : pressed_) if (failed_.count(k) || os_.down(Event{k.first, k.second})) ++r.stuck;
        }
        if (r.stuck) { r.cause = r.result; r.result = Result::Stuck; }
        return r;
    }

private:
    using Key = std::pair<Event::Kind, unsigned>;  // 누른 것: KeyDown + 가상 키, ButtonDown + 0
    // lock_ 을 쥐고 부른다
    void release() {
        while (!held_.empty()) {
            Event up = held_.back(); held_.pop_back(); const Key k{up.kind, up.vk};
            up.kind = up.kind == Event::KeyDown ? Event::KeyUp : Event::ButtonUp;
            if (!os_.send(up)) failed_.insert(k);
        }
    }
    // 감시가 살아 있는가: OS 가 아는 마지막 입력을 감시도 봤어야 한다. 늦게 따라오는 것은 잠깐 기다린다.
    bool watched() {
        for (int tries = 0;; ++tries) {
            unsigned long long last = 0;
            if (!os_.lastInput(last)) return false;
            if (last <= os_.lastSeen()) return true;
            if (tries == kCatchUps) return false;
            os_.sleep(kPollMs);
        }
    }
    // 감시를 먼저 본다: 따라온 감시가 알리는 다른 입력까지 반영된 뒤에 묻는다
    Result listen() {
        if (!watched()) return os_.foreignInput() ? Result::UserInput : Result::WatchLost;
        return os_.foreignInput() ? Result::UserInput : Result::Done;
    }
    Result check() {
        const Result heard = listen();
        if (heard != Result::Done) return heard;
        return pids_.count(os_.foregroundPid()) ? Result::Done : Result::NotForeground;
    }
    Result put(const Event& e, Report& r) {
        {
            std::lock_guard<std::mutex> hold(lock_);
            if (stopped_) return Result::UserInput;
            const Result c = check();
            if (c != Result::Done) return c;
            if ((e.kind == Event::MouseMove || e.kind == Event::ButtonDown) && !os_.onScreen(e.x, e.y)) return Result::OffScreen;
            if (e.kind == Event::ButtonDown && !pids_.count(os_.pidAt(e.x, e.y))) return Result::NotForeground;
            if (!os_.send(e)) return Result::SendFailed;
            ++r.sent;
            if (e.kind == Event::KeyDown || e.kind == Event::ButtonDown) { held_.push_back(e); pressed_.insert({e.kind, e.vk}); }
            if (e.kind == Event::KeyUp || e.kind == Event::ButtonUp)
                for (size_t i = held_.size(); i-- > 0;) if ((held_[i].kind == Event::KeyDown) == (e.kind == Event::KeyUp) && held_[i].vk == e.vk) { held_.erase(held_.begin() + static_cast<std::ptrdiff_t>(i)); break; }
        }
        return pause(kPaceMs);
    }
    Result pause(unsigned ms) {  // 기다리는 동안에도 사용자 입력과 감시를 본다(전경은 다음 입력 직전에 본다)
        for (unsigned left = ms; left;) {
            const unsigned slice = left < kPollMs ? left : kPollMs; os_.sleep(slice); left -= slice;
            const Result heard = listen(); if (heard != Result::Done) return heard;
        }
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
    std::mutex lock_;          // stop() 과 보내기가 겹치지 않게: 보냄·눌린 목록·stopped_
    bool stopped_ = false;
    std::vector<Event> held_;
    std::set<Key> pressed_, failed_;
};

}  // namespace inputdriver
