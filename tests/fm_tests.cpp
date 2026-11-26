// /fm 투명 모드의 순수 로직 검사(Issue #48): 전환 상태와 복귀, 배치, 명령, 단축키 해석. 창·네트워크·실제 파일을 쓰지 않는다.
#include <cstdio>
#include <cstdlib>
#include <string>
#include "../src/chat.hpp"
#include "../src/commands.hpp"
#include "../src/fm.hpp"
#include "../src/overlay_model.hpp"

static int failures = 0;
#define CHECK(c) do { if (!(c)) { std::printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); ++failures; } } while (0)

static bool has(const std::string& s, const std::string& t) { return s.find(t) != std::string::npos; }

// 창·오버레이를 흉내 낸다. 실제 코드와 같이 Mode 는 Ops 로만 바깥을 만진다.
struct Fake {
    bool windowFm = false, overlay = false, failEnter = false, notified = false;
    int enters = 0, leaves = 0, changes = 0;
    fm::Ops ops() {
        fm::Ops o;
        o.enterWindow = [this](std::string& why) { ++enters; windowFm = true; if (failEnter) { why = "창을 바꾸지 못했어."; return false; } return true; };
        o.leaveWindow = [this] { ++leaves; windowFm = false; };
        o.overlayShown = [this] { return overlay; };
        o.showOverlay = [this](bool v) { overlay = v; };
        o.changed = [this](bool v) { ++changes; notified = v; };
        return o;
    }
};

static bool overlaps(const fm::Box& a, const fm::Box& b) { return a.left < b.right && b.left < a.right && a.top < b.bottom && b.top < a.bottom; }
static bool inside(const fm::Box& a, const fm::Box& w) { return a.left >= w.left && a.top >= w.top && a.right <= w.right && a.bottom <= w.bottom && a.right > a.left && a.bottom > a.top; }

int main() {
    std::string why;
    // ---- FM-03: 켜면 오버레이를 함께 열고, 끄면 이전 상태로 돌린다 ----
    for (const bool before : {false, true}) {
        Fake f; f.overlay = before; fm::Mode m; const auto o = f.ops();
        CHECK(m.apply(fm::Ask::Toggle, o, why) == fm::Outcome::On && m.on() && f.windowFm && f.overlay && f.notified);
        f.overlay = !f.overlay;  // /fm 중에 오버레이 단축키로 닫고 연다
        CHECK(m.apply(fm::Ask::Toggle, o, why) == fm::Outcome::Off && !m.on() && !f.windowFm && f.overlay == before && !f.notified);
    }
    // ---- FM-02: /n 은 끄기만 한다. 이미 꺼져 있으면 아무것도 만지지 않는다 ----
    {
        Fake f; fm::Mode m; const auto o = f.ops();
        CHECK(m.apply(fm::Ask::Off, o, why) == fm::Outcome::AlreadyOff && f.enters == 0 && f.leaves == 0 && f.changes == 0);
        m.apply(fm::Ask::Toggle, o, why);
        CHECK(m.apply(fm::Ask::Off, o, why) == fm::Outcome::Off && !m.on() && !f.windowFm);
        CHECK(m.apply(fm::Ask::Off, o, why) == fm::Outcome::AlreadyOff && f.leaves == 1);
    }
    // ---- FM-07: 구성에 실패하면 원래 창을 되돌리고 오버레이는 그대로 둔다 ----
    for (const bool before : {false, true}) {
        Fake f; f.overlay = before; f.failEnter = true; fm::Mode m; const auto o = f.ops();
        why.clear();
        CHECK(m.apply(fm::Ask::Toggle, o, why) == fm::Outcome::Failed && !m.on() && !f.windowFm && f.leaves == 1 && f.overlay == before && f.changes == 0 && !why.empty());
        f.failEnter = false;  // 실패 뒤에도 다시 켤 수 있다
        CHECK(m.apply(fm::Ask::Toggle, o, why) == fm::Outcome::On && m.on());
    }
    // ---- FM-08: 전환 도중에 끼어든 요청은 아무것도 만지지 않는다(창을 바꾸는 중에 다른 스레드가 보낸 메시지가 처리될 수 있다) ----
    {
        Fake f; fm::Mode m; auto o = f.ops();
        const auto enter = o.enterWindow; const auto leave = o.leaveWindow;
        fm::Outcome inside = fm::Outcome::On;
        o.enterWindow = [&](std::string& w) { std::string e; inside = m.apply(fm::Ask::Toggle, o, e); CHECK(!m.arrange([] {})); return enter(w); };
        CHECK(m.apply(fm::Ask::Toggle, o, why) == fm::Outcome::On && inside == fm::Outcome::Busy && f.enters == 1 && f.leaves == 0 && m.on());
        o.enterWindow = enter;
        o.leaveWindow = [&] { std::string e; inside = m.apply(fm::Ask::Toggle, o, e); CHECK(!m.arrange([] {})); leave(); };
        CHECK(m.apply(fm::Ask::Toggle, o, why) == fm::Outcome::Off && inside == fm::Outcome::Busy && f.enters == 1 && f.leaves == 1 && !m.on() && !f.windowFm);
    }
    // ---- R1-1: 재배치도 같은 겹침 방지 안이다 ----
    {
        Fake f; fm::Mode m; const auto o = f.ops();
        int runs = 0;
        CHECK(!m.arrange([&] { ++runs; }) && runs == 0);  // 꺼져 있으면 놓지 않는다
        m.apply(fm::Ask::Toggle, o, why);
        CHECK(m.arrange([&] {
            ++runs; std::string e;
            CHECK(m.apply(fm::Ask::Off, o, e) == fm::Outcome::Busy && m.apply(fm::Ask::Toggle, o, e) == fm::Outcome::Busy);
            CHECK(!m.arrange([&] { ++runs; }));  // 겹친 재배치도 하지 않는다
        }));
        CHECK(runs == 1 && m.on() && f.windowFm && f.leaves == 0);
        CHECK(m.apply(fm::Ask::Off, o, why) == fm::Outcome::Off && !f.windowFm);  // 끝난 뒤에는 처리한다
    }
    // ---- FM-05: 투명 모드를 오가도(답을 기다리는 중 포함) 대화·맥락·토큰 합계가 이어지고 요청은 한 번이다 ----
    {
        struct Counting : ChatProvider {
            CommandContext* c = nullptr; std::vector<std::string> sent; bool switchWhileWaiting = false;
            ChatResult reply(const std::string& input) override {
                sent.push_back(input);
                if (switchWhileWaiting) { switchWhileWaiting = false; handleInput(*this, *c, "/fm"); }  // 답이 오기 전에 전환 명령이 처리된다
                ChatResult r{true, "답:" + input}; r.meta.promptEvalCount = 10; r.meta.evalCount = 5; return r;
            }
            void clearContext() override { sent.push_back("(clear)"); }
        };
        CommandContext c; Counting p; p.c = &c; Fake f; fm::Mode m; const auto o = f.ops();
        c.fm = [&](fm::Ask a) { std::string e; const fm::Outcome r = m.apply(a, o, e); return fm::Reply{r, fm::replyText(r, "", e)}; };
        handleInput(p, c, "Q1");
        CHECK(handleInput(p, c, "/fm").ok && m.on());
        handleInput(p, c, "Q2");
        p.switchWhileWaiting = true;
        const ChatResult late = handleInput(p, c, "Q3");
        CHECK(late.ok && late.text == "답:Q3" && !m.on() && !f.windowFm);
        handleInput(p, c, "/n");
        CHECK(p.sent == std::vector<std::string>({"Q1", "Q2", "Q3"}));  // 중복 전송도 맥락 초기화도 없다
        CHECK(c.turns.size() == 3 && c.turns[0].user == "Q1" && c.turns[2].user == "Q3" && c.turns[2].text == "답:Q3");
        const TokenTally t = c.tokenTally();
        CHECK(t.in == 30 && t.out == 15 && t.responses == 3 && t.missing == 0);
    }
    // ---- O-3: 겹쳐서 처리하지 못한 요청은 "켜지 못했어"라고 하지 않는다 ----
    {
        MockProvider p(false); CommandContext c;
        c.fm = [](fm::Ask) { return fm::Reply{fm::Outcome::Busy, fm::replyText(fm::Outcome::Busy, "", "")}; };
        for (const char* in : {"/fm", "/n"}) {
            const ChatResult r = handleInput(p, c, in);
            CHECK(!r.ok && r.system && has(r.text, "처리하지 않았어") && !has(r.text, "켜지 못했어") && !has(r.text, "원래 창은 그대로"));
        }
    }
    // ---- FM-08: 반복 전환 ----
    {
        Fake f; fm::Mode m; const auto o = f.ops();
        for (int i = 0; i < 100; ++i) { m.apply(fm::Ask::Toggle, o, why); m.apply(fm::Ask::Toggle, o, why); }
        CHECK(!m.on() && !f.windowFm && !f.overlay && f.enters == 100 && f.leaves == 100);
    }
    // ---- 안내 문구: 돌아오는 방법을 알려 주고, 등록하지 못한 단축키는 말하지 않는다 ----
    {
        const std::string with = fm::replyText(fm::Outcome::On, "Ctrl+Alt+K", ""), without = fm::replyText(fm::Outcome::On, "", "");
        for (const std::string& s : {with, without}) CHECK(has(s, "/fm") && has(s, "/n") && has(s, "원래 창") && has(s, "Alt+F4"));
        CHECK(has(with, "Ctrl+Alt+K") && !has(without, "Ctrl+Alt+K"));
        CHECK(has(fm::replyText(fm::Outcome::Failed, "", "이유X"), "이유X") && has(fm::replyText(fm::Outcome::Failed, "", "이유X"), "원래 창은 그대로"));
        CHECK(has(fm::replyText(fm::Outcome::Off, "", ""), "원래 창"));
    }
    // ---- FM-02: 명령. /fm 은 사용 가능이고 모델을 부르지 않는다. /n 은 투명 모드를 끈다 ----
    {
        MockProvider p(false); CommandContext c;
        const Command* cmd = findCommand("/FM");
        CHECK(cmd && cmd->ready && has(cmText(), "[사용 가능] /fm") && has(helpText(), "/fm"));
        auto r = handleInput(p, c, "/fm");  // 자체 창이 아니면(후크 없음) 안내만
        CHECK(r.ok && r.system && r.text == fm::kUnsupported);
        CHECK(handleInput(p, c, "/n").ok && has(handleInput(p, c, "/n").text, "일반 모드"));
        std::vector<fm::Ask> asks; fm::Outcome next = fm::Outcome::On;
        c.fm = [&](fm::Ask a) { asks.push_back(a); return fm::Reply{next, "답:" + std::to_string(static_cast<int>(next))}; };
        r = handleInput(p, c, "/fm"); CHECK(r.ok && r.system && r.text == "답:0" && asks.size() == 1 && asks[0] == fm::Ask::Toggle);
        next = fm::Outcome::Failed; r = handleInput(p, c, "/fm"); CHECK(!r.ok && r.system);
        for (const char* in : {"/n", "/normal", "/노말"}) { next = fm::Outcome::Off; asks.clear(); r = handleInput(p, c, in); CHECK(r.ok && r.text == "답:1" && asks.size() == 1 && asks[0] == fm::Ask::Off); }
        next = fm::Outcome::AlreadyOff; r = handleInput(p, c, "/n"); CHECK(r.ok && has(r.text, "일반 모드"));
        CHECK(c.turns.empty());  // 명령은 대화 기록에 들어가지 않는다
    }
    // ---- FM-02: 단축키 해석(오버레이와 같은 해석기)과 실패 안내 ----
    {
        overlay::Hotkey k; std::string e;
        CHECK(overlay::parseHotkey(fm::kDefaultHotkey, k, e) && k.vk == 'K' && k.mods == (overlay::kModControl | overlay::kModAlt) && k.name == "Ctrl+Alt+K");
        overlay::Hotkey status;  // 상태 오버레이의 기본 단축키와 겹치지 않는다
        CHECK(overlay::parseHotkey(overlay::kDefaultHotkey, status, e) && (status.vk != k.vk || status.mods != k.mods));
        CHECK(!overlay::parseHotkey("Foo+K", k, e) && !e.empty());
        const std::string used = fm::hotkeyNote("Ctrl+Alt+K", 1409), bad = fm::hotkeyNote("Ctrl+Alt+K", 5);
        CHECK(has(used, "Ctrl+Alt+K") && has(used, "이미 쓰고") && has(used, "--fm-hotkey") && has(used, "/fm"));
        CHECK(has(bad, "5") && has(bad, "--fm-hotkey") && !has(bad, "--overlay-hotkey"));
    }
    // ---- FM-03·06: 배치. 모두 작업 영역 안에 있고 서로 겹치지 않는다 ----
    {
        struct Screen { fm::Box work; unsigned dpi; };
        const Screen screens[] = {{{0, 0, 2560, 1528}, 144}, {{0, 0, 1920, 1032}, 144}, {{0, 0, 1920, 1040}, 96}, {{0, 0, 1366, 728}, 96},
                                  {{0, 0, 1280, 672}, 144}, {{0, 0, 3840, 2112}, 192}, {{80, 40, 1920, 1080}, 120}, {{-1920, 0, 0, 1040}, 96}, {{0, 0, 2560, 1400}, 96}};
        const int images[][2] = {{800, 1600}, {1000, 1000}, {1600, 800}, {300, 3000}, {0, 0}};
        for (const Screen& s : screens) for (const int overlayDip : {120, 244, 330}) for (const auto& img : images) {
            auto dip = [&](int v) { return v * static_cast<int>(s.dpi) / 96; };
            const int oh = dip(overlayDip), m = dip(14);
            const fm::Box over{s.work.right - m - dip(300), s.work.top + m, s.work.right - m, s.work.top + m + oh};  // 오버레이가 스스로 놓는 자리
            const fm::Layout l = fm::layout(s.work, s.dpi, img[0], img[1], oh);
            const bool ok = inside(l.dock, s.work) && !overlaps(l.dock, over) && l.dock.right - l.dock.left >= dip(300) && l.dock.bottom - l.dock.top >= dip(150) &&
                            (img[0] ? true : !l.avatarShown) && (!l.avatarShown || (inside(l.avatar, s.work) && !overlaps(l.avatar, over) && !overlaps(l.avatar, l.dock)));
            CHECK(ok);
            if (!ok) std::printf("  work=(%d,%d,%d,%d) dpi=%u overlay=%d image=%dx%d\n", s.work.left, s.work.top, s.work.right, s.work.bottom, s.dpi, overlayDip, img[0], img[1]);
            if (l.avatarShown && img[0]) {  // 비율 유지(1px 반올림)
                const int w = l.avatar.right - l.avatar.left, h = l.avatar.bottom - l.avatar.top;
                CHECK(std::abs(static_cast<long long>(w) * img[1] - static_cast<long long>(h) * img[0]) <= (img[0] > img[1] ? img[0] : img[1]));
            }
        }
        // 공간이 넉넉하면 위에서부터 오버레이, 아바타, 입력창 순서로 오른쪽에 선다
        const fm::Layout wide = fm::layout({0, 0, 2560, 1528}, 144, 800, 1600, 366);
        CHECK(wide.avatarShown && !wide.avatarBeside && wide.dock.right == 2560 - 21 && wide.dock.bottom == 1528 - 21 && wide.avatar.right == wide.dock.right && wide.avatar.bottom < wide.dock.top && wide.avatar.top > 21 + 366);
        // 넉넉한 화면에서는 세로·정사각·가로 그림이 모두 보이고, /2dOff 면 보이지 않는다(입력창 자리는 같다).
        // 1:10 처럼 가느다란 그림은 폭이 60 DIP 미만이 되어 띄우지 않는다(fm-mode.md 의 한계).
        for (const auto& img : images) {
            const fm::Layout on = fm::layout({0, 0, 2560, 1528}, 144, img[0], img[1], 366), off = fm::layout({0, 0, 2560, 1528}, 144, img[0], img[1], 366, false);
            const bool thin = img[0] * 10 <= img[1];
            CHECK(on.avatarShown == (img[0] > 0 && !thin) && !off.avatarShown && off.dock == on.dock);
        }
        // 세로가 모자라면 아바타를 입력창 왼쪽에 세운다
        const fm::Layout low = fm::layout({0, 0, 1920, 1032}, 144, 800, 1600, 366);
        CHECK(low.avatarShown && low.avatarBeside && low.avatar.right < low.dock.left && low.avatar.bottom == 1032 - 21);
    }
    // ---- FM-14: Ctrl+Enter 해석, 켜짐 안내(가로챈다는 점), 등록 실패 안내 ----
    {
        overlay::Hotkey k, toggle; std::string e;
        CHECK(std::string(fm::kDefaultFocusHotkey) == "Ctrl+Enter");
        CHECK(overlay::parseHotkey(fm::kDefaultFocusHotkey, k, e) && k.vk == 0x0D && k.mods == overlay::kModControl && k.name == "Ctrl+Enter");
        CHECK(overlay::parseHotkey(" alt + ENTER ", k, e) && k.vk == 0x0D && k.mods == overlay::kModAlt && k.name == "Alt+Enter");
        CHECK(!overlay::parseHotkey("Enter", k, e) && !overlay::parseHotkey("Shift+Enter", k, e));  // 보조 키 없이 가로채지 않는다
        CHECK(overlay::parseHotkey(fm::kDefaultHotkey, toggle, e) && overlay::parseHotkey(fm::kDefaultFocusHotkey, k, e) && (toggle.vk != k.vk || toggle.mods != k.mods));
        const std::string on = fm::replyText(fm::Outcome::On, "Ctrl+Alt+K", "", "Ctrl+Enter", "");
        CHECK(has(on, "Ctrl+Enter") && has(on, "앞으로") && has(on, "다른 앱") && has(on, "받지 못해"));
        const std::string failed = fm::replyText(fm::Outcome::On, "Ctrl+Alt+K", "", "", fm::focusHotkeyNote("Ctrl+Enter", 1409));
        CHECK(has(failed, "투명 모드를 켰어") && has(failed, "이미 쓰고") && has(failed, "--fm-focus-hotkey") && !has(failed, "받지 못해"));
        CHECK(has(fm::focusHotkeyNote("Ctrl+Enter", 5), "5") && !has(fm::focusHotkeyNote("Ctrl+Enter", 5), "이미 쓰고"));
        for (const fm::Outcome o : {fm::Outcome::Off, fm::Outcome::AlreadyOff, fm::Outcome::Failed, fm::Outcome::Busy}) CHECK(!has(fm::replyText(o, "", "", "Ctrl+Enter", ""), "Ctrl+Enter"));
    }
    // ---- FM-12: 끌어 옮긴 아바타의 위치 ----
    {
        const fm::Box work{0, 0, 1920, 1040}, automatic{1500, 400, 1700, 800};  // 200×400
        fm::Spot spot;
        CHECK(fm::placeAvatar(automatic, spot, work, 96) == automatic);  // 옮기지 않았으면 자동 배치
        spot = {true, 100, 900, 200, 400, 96};                            // 왼쪽 아래와 크기를 기억한다
        CHECK((fm::placeAvatar(automatic, spot, work, 96) == fm::Box{100, 500, 300, 900}));
        // 오버레이 높이가 바뀌어 자동 배치의 크기·자리가 달라져도, 옮긴 아바타는 그대로다
        CHECK((fm::placeAvatar({0, 0, 100, 200}, spot, work, 96) == fm::Box{100, 500, 300, 900}));
        CHECK((fm::placeAvatar(automatic, spot, work, 144) == fm::Box{100, 300, 400, 900}));  // 배율이 바뀌면 크기만 따라 바꾼다
        // 작업 영역이 줄면 안으로만 맞추고, 다시 넓어지면 옮긴 자리다
        CHECK((fm::placeAvatar(automatic, spot, {0, 0, 800, 600}, 96) == fm::Box{100, 200, 300, 600}));
        CHECK((fm::placeAvatar(automatic, spot, work, 96) == fm::Box{100, 500, 300, 900}));
        // 기억한 크기가 영역에 들어가지 않으면 자동 배치의 크기를 쓴다
        CHECK((fm::placeAvatar({0, 0, 100, 200}, spot, {0, 0, 800, 300}, 96) == fm::Box{100, 100, 200, 300}));
        // 네 방향 어디로 끌어도 영역 밖으로 나가지 않는다(원점이 0 이 아닌 영역 포함)
        for (const fm::Box& w : {fm::Box{0, 0, 1920, 1040}, fm::Box{80, 40, 1920, 1080}, fm::Box{-1920, 0, 0, 1040}})
            for (const int x : {-100000, w.left, w.left + 5, w.right, 100000}) for (const int y : {-100000, w.top, w.bottom - 7, 100000}) {
                const fm::Box b = fm::keepInside({x, y, x + 200, y + 400}, w);
                CHECK(inside(b, w) && b.right - b.left == 200 && b.bottom - b.top == 400);
            }
        CHECK((fm::keepInside({10, 20, 210, 420}, work) == fm::Box{10, 20, 210, 420}));          // 안에 있으면 그대로
        CHECK((fm::keepInside({50, 50, 2050, 1250}, work) == fm::Box{0, 0, 2000, 1200}));        // 영역보다 크면 왼쪽 위에 맞춘다
    }
    if (failures) { std::printf("%d failure(s)\n", failures); return 1; }
    std::printf("ok\n");
    return 0;
}
