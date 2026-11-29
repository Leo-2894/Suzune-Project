// 실제 입력 흉내 도구(Issue #50 LP-09, #52 INP-01)의 안전 조건 검사. 가짜 OS 만 쓰며 실제 입력을 보내지 않는다.
#include <cstdio>
#include <string>
#include <vector>
#include "../tools/input/driver.hpp"

using namespace inputdriver;

static int failures = 0;
#define CHECK(c) do { if (!(c)) { std::printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); ++failures; } } while (0)

// 시계, 마지막 입력 시각, 감시가 본 시각, 전경 프로세스, 보낸 입력을 흉내 낸다. 우리가 보낸 입력도 실제처럼 마지막 입력 시각을 바꾼다.
struct Fake {
    unsigned long long clock = 1000000, last = 1000000 - kIdleMs, seen = 1000000;
    unsigned long foreground = 10, under = 10;
    int hangul = 0, failAt = -1;
    bool foreign = false;       // 도구의 표시가 없는 입력이 들어왔다
    bool deaf = false;          // 감시(저수준 훅)가 사라져 아무것도 보지 못한다
    bool readable = true;       // 마지막 입력 시각을 읽을 수 있다
    int failUps = 0;            // 이만큼의 떼기 전송이 실패한다
    unsigned stickyVk = 0;      // 이 키는 떼기를 보내도 눌린 채다
    std::function<bool(const Fake&, int, int)> offScreen;
    std::vector<Event> sent;
    std::function<void(Fake&)> onSend, onSleep, onMode;
    Os os() {
        Os o;
        o.now = [this] { return clock; };
        o.lastInput = [this](unsigned long long& out) { out = last; return readable; };
        o.lastSeen = [this] { return seen; };
        o.foregroundPid = [this] { return foreground; };
        o.foreignInput = [this] { return foreign; };
        o.pidAt = [this](int, int) { return under; };
        o.onScreen = [this](int x, int y) { return !(offScreen && offScreen(*this, x, y)); };
        o.down = [this](const Event& e) { return pressed(e) || (e.kind == Event::KeyDown && e.vk == stickyVk); };
        o.hangulMode = [this] { const int m = hangul; if (onMode) onMode(*this); return m; };
        o.sleep = [this](unsigned ms) { clock += ms; if (onSleep) onSleep(*this); };
        o.send = [this](const Event& e) {
            if (static_cast<int>(sent.size()) == failAt) { failAt = -1; return false; }  // 한 번만 실패한다
            if (failUps && (e.kind == Event::KeyUp || e.kind == Event::ButtonUp)) { --failUps; return false; }
            clock += 1; last = clock; if (!deaf) seen = clock; sent.push_back(e);
            if (e.kind == Event::KeyDown && e.vk == kVkHangul) hangul = !hangul;
            if (onSend) onSend(*this);
            return true;
        };
        return o;
    }
    bool pressed(const Event& which) const {
        const bool button = which.kind == Event::ButtonDown;
        bool down = false;
        for (const Event& e : sent) {
            if (button) { if (e.kind == Event::ButtonDown) down = true; else if (e.kind == Event::ButtonUp) down = false; }
            else if (e.vk == which.vk) { if (e.kind == Event::KeyDown) down = true; else if (e.kind == Event::KeyUp) down = false; }
        }
        return down;
    }
    // 눌렀다가 떼지 않은 키·단추의 수
    int held() const {
        std::vector<int> down(512, 0);
        for (const Event& e : sent) {
            if (e.kind == Event::KeyDown) down[e.vk] = 1; else if (e.kind == Event::KeyUp) down[e.vk] = 0;
            else if (e.kind == Event::ButtonDown) down[256] = 1; else if (e.kind == Event::ButtonUp) down[256] = 0;
        }
        int n = 0; for (int v : down) n += v; return n;
    }
};

static std::vector<Step> steps(std::vector<std::string> words) {
    std::vector<Step> s; std::string why; CHECK(parseSteps(words, s, why)); return s;
}
static Report run(Fake& f, std::vector<std::string> words) { return Driver(f.os(), {10, 11}).run(steps(words)); }

int main() {
    // ---- 시작 조건: 사용자 입력이 5분 이상 없어야 한다(값을 바꾸면 여기서 걸리도록 ms 를 직접 적는다) ----
    { Fake f; f.last = f.clock - 299999; const Report r = run(f, {"hotkey", "Ctrl+Alt+K"}); CHECK(r.result == Result::NotIdle && f.sent.empty()); }
    { Fake f; f.last = f.clock - 300000; CHECK(run(f, {"key", "A"}).result == Result::Done); }
    // 마지막 입력 시각을 읽지 못하면 보내지 않는다
    { Fake f; f.readable = false; const Report r = run(f, {"key", "A"}); CHECK(r.result == Result::Unsupported && f.sent.empty()); }
    // 마지막 입력 시각을 시계보다 먼저 읽는다: 읽는 사이에 시계가 가도 방금 입력은 방금이다
    { Fake f; Os o = f.os(); o.lastInput = [&](unsigned long long& out) { f.clock += 5; out = f.clock; return true; }; const Report r = Driver(o, {10}).run(steps({"key", "A"})); CHECK(r.result == Result::NotIdle && f.sent.empty()); }
    { Fake f; f.last = f.clock + 1; CHECK(run(f, {"key", "A"}).result == Result::NotIdle && f.sent.empty()); }  // 시계보다 뒤인 값은 쉬었다고 보지 않는다
    // OS 의 32비트 입력 시각을 64비트 시계로 옮긴다
    CHECK(tickTime(0x100000010ULL, 0x00000008u) == 0x100000008ULL);
    CHECK(tickTime(0x100000010ULL, 0xFFFFFFF0u) == 0xFFFFFFF0ULL);   // 32비트가 넘어간 직후
    CHECK(tickTime(1000000, 1000000u) == 1000000);
    CHECK(tickTime(1000000, 1000001u) == 1000000);                   // 시계보다 앞선 값은 방금 입력으로 본다(아주 오래된 값으로 보지 않는다)
    { Fake f; const Report r = run(f, {"hotkey", "Ctrl+Alt+K"}); CHECK(r.result == Result::Done && f.sent.size() == 6 && f.held() == 0 && r.stuck == 0);
      CHECK(f.sent[0].vk == 0x11 && f.sent[2].vk == 'K' && f.sent[2].kind == Event::KeyDown && f.sent[5].vk == 0x11 && f.sent[5].kind == Event::KeyUp); }
    // 우리가 보낸 입력은 마지막 입력 시각을 바꿔도 사용자 입력으로 보지 않는다(여러 단계)
    { Fake f; CHECK(run(f, {"key", "Enter", "wait", "400", "click", "5", "5", "drag", "1", "1", "40", "40", "text", "ab"}).result == Result::Done && f.held() == 0); }
    // ---- 매 입력 직전 전경 확인 ----
    { Fake f; f.foreground = 99; CHECK(run(f, {"key", "A"}).result == Result::NotForeground && f.sent.empty()); }
    { Fake f; f.onSend = [](Fake& x) { if (x.sent.size() == 2) x.foreground = 99; };  // 조합 키를 누른 채 전경이 바뀜
      const Report r = run(f, {"hotkey", "Ctrl+Alt+K"}); CHECK(r.result == Result::NotForeground && f.held() == 0 && f.sent.size() == 4 && f.sent[2].kind == Event::KeyUp && f.sent[3].kind == Event::KeyUp); }
    { Fake f; f.foreground = 11; CHECK(run(f, {"key", "A"}).result == Result::Done); }  // 허용한 다른 시험 프로세스
    // 단추를 누를 자리의 창도 시험 프로세스여야 한다
    { Fake f; f.under = 99; CHECK(run(f, {"click", "5", "5"}).result == Result::NotForeground && f.held() == 0);
      for (const Event& e : f.sent) CHECK(e.kind == Event::MouseMove); }
    // ---- 화면 밖 좌표는 아무것도 보내기 전에 거절한다 ----
    for (const std::vector<std::string>& words : std::vector<std::vector<std::string>>{{"key", "A", "click", "-5", "5"}, {"key", "A", "drag", "5", "5", "5000", "5"}, {"drag", "-5", "5", "5", "5"}}) {
        Fake f; f.offScreen = [](const Fake&, int x, int) { return x < 0 || x >= 1920; };
        const Report r = run(f, words); CHECK(r.result == Result::OffScreen && f.sent.empty() && r.step == (words[0] == "key" ? 1u : 0u)); }
    // 양 끝은 화면 안이어도 중간이 밖이면(모니터 사이의 빈 곳) 거기서 멈추고 단추를 뗀다
    { Fake f; f.offScreen = [](const Fake&, int x, int) { return x > 80 && x < 120; };
      const Report r = run(f, {"drag", "0", "0", "200", "0", "key", "A"}); CHECK(r.result == Result::OffScreen && f.held() == 0 && f.sent.back().kind == Event::ButtonUp);
      for (const Event& e : f.sent) CHECK(e.kind != Event::MouseMove || e.x <= 80); }
    // ---- 사용자 입력 감지: 즉시 중단하고 누른 것을 뗀다 ----
    { Fake f; int moves = 0; f.onSleep = [&](Fake& x) { if (!x.sent.empty() && x.sent.back().kind == Event::MouseMove && ++moves == 8) x.foreign = true; };
      const Report r = run(f, {"drag", "0", "0", "200", "0", "key", "A"});
      CHECK(r.result == Result::UserInput && f.held() == 0 && f.sent.back().kind == Event::ButtonUp && r.stuck == 0);
      for (const Event& e : f.sent) CHECK(!(e.kind == Event::KeyDown && e.vk == 'A')); }
    { Fake f; f.onSleep = [](Fake& x) { if (x.clock > 1000000 + 300) x.foreign = true; };  // 기다리는 동안
      const Report r = run(f, {"wait", "5000", "key", "A"}); CHECK(r.result == Result::UserInput && f.sent.empty() && f.clock < 1000000 + 700); }
    { Fake f; f.onSleep = [](Fake& x) { if (x.clock > 1000000 + 300) x.foreground = 99; };  // 기다리는 동안 전경이 바뀌어도 다음 입력을 보내지 않는다
      CHECK(run(f, {"wait", "500", "key", "A"}).result == Result::NotForeground && f.sent.empty()); }
    // ---- 감시가 사라지거나 마지막 입력 시각을 읽지 못하면 중단한다 ----
    // 감시가 사라지면 우리가 보낸 입력도 보지 못한다: 그 하나 뒤에는 보내지 않고 뗀다
    { Fake f; f.onSend = [](Fake& x) { if (x.sent.size() == 1) x.deaf = true; };
      const Report r = run(f, {"drag", "0", "0", "200", "0", "key", "A"}); CHECK(r.result == Result::WatchLost && r.sent == 2 && f.held() == 0); }
    // 마지막 입력이어도 알린다
    { Fake f; f.onSend = [](Fake& x) { if (x.sent.size() == 1) x.deaf = true; }; CHECK(run(f, {"key", "A"}).result == Result::WatchLost && f.held() == 0); }
    // 기다리는 동안 감시가 사라지고 사용자가 입력했다
    { Fake f; f.onSleep = [](Fake& x) { if (x.clock > 1000000 + 300) { x.deaf = true; x.last = x.clock; } };
      const Report r = run(f, {"wait", "5000", "key", "A"}); CHECK(r.result == Result::WatchLost && f.sent.empty() && f.clock < 1000000 + 900); }
    // 감시가 조금 늦게 따라오는 것은 놓친 것이 아니다. 따라온 감시가 알린 다른 입력은 그 입력을 보내기 전에 반영된다
    { Fake f; f.onSleep = [](Fake& x) { if (x.seen < x.last) x.seen = x.last; }; f.onSend = [](Fake& x) { x.seen = x.last - 1; }; CHECK(run(f, {"hotkey", "Ctrl+Alt+K"}).result == Result::Done); }
    { Fake f; f.hangul = 1; f.onMode = [](Fake& x) { x.last = x.clock + 1; x.onSleep = [](Fake& y) { y.seen = y.last; y.foreign = true; }; };
      CHECK(run(f, {"hangul", "gk"}).result == Result::UserInput && f.sent.empty()); }
    { Fake f; f.onSend = [](Fake& x) { if (x.sent.size() == 1) x.readable = false; };
      const Report r = run(f, {"hotkey", "Ctrl+Alt+K"}); CHECK(r.result == Result::WatchLost && r.sent == 1 && f.held() == 0); }
    // 보내기 실패
    { Fake f; f.failAt = 2; const Report r = run(f, {"hotkey", "Ctrl+Alt+K"}); CHECK(r.result == Result::SendFailed && f.held() == 0); }
    // 떼기 전송이 실패해도 눌린 목록에 남아 있어 끝에서 다시 뗀다
    { Fake f; f.failAt = 3; const Report r = run(f, {"hotkey", "Ctrl+Alt+K"}); CHECK(r.result == Result::SendFailed && f.held() == 0 && r.stuck == 0); }
    // ---- 떼기에 실패하거나 눌림이 남으면 결과와 종료 코드에 드러낸다 ----
    { Fake f; f.failUps = 100; const Report r = run(f, {"hotkey", "Ctrl+Alt+K"}); CHECK(r.result == Result::Stuck && r.cause == Result::SendFailed && r.stuck == 3 && static_cast<int>(r.result) != 0); }
    { Fake f; f.failUps = 100; f.onSend = [](Fake& x) { if (x.sent.size() == 2) x.foreign = true; };
      const Report r = run(f, {"drag", "0", "0", "200", "0"}); CHECK(r.result == Result::Stuck && r.cause == Result::UserInput && r.stuck == 1); }
    { Fake f; f.stickyVk = 'K'; const Report r = run(f, {"hotkey", "Ctrl+K"}); CHECK(r.result == Result::Stuck && r.cause == Result::Done && r.stuck == 1); }  // 보냈는데도 눌린 채
    { Fake f; f.stickyVk = 'Z'; CHECK(run(f, {"key", "K"}).result == Result::Done); }  // 도구가 누르지 않은 키는 세지 않는다
    // 눌림 상태를 읽을 수 없는 경우(관리자 창 등)에도 떼기 전송 실패는 센다
    { Fake f; f.failUps = 100; Os o = f.os(); o.down = [](const Event&) { return false; }; const Report r = Driver(o, {10}).run(steps({"key", "K"})); CHECK(r.result == Result::Stuck && r.stuck == 1); }
    // 중단 시 뗄 때는 전경·사용자 입력을 묻지 않는다(누른 채 남기지 않는다)
    { Fake f; f.onSend = [](Fake& x) { if (x.sent.size() == 1) { x.foreground = 99; } }; const Report r = run(f, {"hotkey", "Ctrl+Enter"}); CHECK(r.result == Result::NotForeground && f.held() == 0 && f.sent.size() == 2); }
    // ---- 콘솔 종료 처리(stop): 누른 것을 떼고, 그 뒤에는 다시 누르지 않는다 ----
    { Fake f; Driver d(f.os(), {10}); f.onSleep = [&](Fake& x) { if (x.sent.size() == 2) d.stop(); };
      const Report r = d.run(steps({"hotkey", "Ctrl+Alt+K", "key", "A"})); CHECK(r.result == Result::UserInput && f.held() == 0 && f.sent.size() == 4);
      for (const Event& e : f.sent) CHECK(e.vk != 'K' && e.vk != 'A'); }
    { Fake f; Driver d(f.os(), {10}); d.stop(); CHECK(d.run(steps({"key", "A"})).result == Result::UserInput && f.sent.empty()); }
    // ---- 한글: 두벌식 자판 키를 보내고 한/영 상태를 되돌린다 ----
    { Fake f; const Report r = run(f, {"hangul", "dkssud"}); CHECK(r.result == Result::Done && f.hangul == 0 && f.held() == 0 && f.sent.size() == 2 + 12 + 2 && f.sent.front().vk == kVkHangul && f.sent.back().vk == kVkHangul && !r.imeChanged); }
    { Fake f; f.hangul = 1; CHECK(run(f, {"hangul", "gk"}).result == Result::Done && f.hangul == 1 && f.sent.size() == 4); }
    { Fake f; f.hangul = -1; CHECK(run(f, {"hangul", "gk"}).result == Result::Unsupported && f.sent.empty()); }  // 상태를 읽지 못하면 보내지 않는다
    { Fake f; f.onSend = [](Fake& x) { if (x.sent.size() == 4) x.foreground = 99; }; const Report r = run(f, {"hangul", "gksrmf"}); CHECK(r.result == Result::NotForeground && f.held() == 0 && r.imeChanged); }  // 중단 뒤에는 더 보내지 않고 알린다
    // 시프트가 필요한 글자(쌍자음)
    { Fake f; f.hangul = 1; CHECK(run(f, {"hangul", "Rk"}).result == Result::Done && f.sent.size() == 6 && f.sent[0].vk == 0x10 && f.sent[1].vk == 'R' && f.held() == 0); }
    // 기다림과 입력 사이에 들어온 사용자 입력도 다음 입력 직전에 본다
    { Fake f; f.hangul = 1; f.onMode = [](Fake& x) { x.foreign = true; }; CHECK(run(f, {"hangul", "gk"}).result == Result::UserInput && f.sent.empty()); }
    // 도구의 입력과 거의 동시에 들어온 다른 입력도 놓치지 않는다(실제 시험에서 놓친 경우)
    for (int at = 1; at <= 22; ++at) { Fake f; f.onSend = [at](Fake& x) { if (static_cast<int>(x.sent.size()) == at) x.foreign = true; };
      const Report r = run(f, {"drag", "0", "0", "200", "0", "key", "A"}); CHECK(r.result == Result::UserInput && static_cast<int>(r.sent) == at && f.held() == 0); }
    // ---- 단계 해석 ----
    { std::vector<Step> s; std::string why;
      for (const std::vector<std::string>& bad : std::vector<std::vector<std::string>>{{}, {"nope"}, {"key"}, {"key", "Foo"}, {"click", "1"}, {"click", "a", "2"}, {"drag", "1", "2", "3"}, {"wait", "-1"}, {"wait", "600001"}, {"hangul", "1"}, {"text", ""}, {"hotkey", "Ctrl+"}}) { s.clear(); why.clear(); CHECK(!parseSteps(bad, s, why) && !why.empty()); }
      s.clear(); CHECK(parseSteps({"key", "Escape", "hotkey", "ctrl+shift+f8", "key", "Alt"}, s, why) && s.size() == 3); }
    if (failures) { std::printf("%d failure(s)\n", failures); return 1; }
    std::printf("ok\n");
    return 0;
}
