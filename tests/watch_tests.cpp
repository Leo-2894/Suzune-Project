// 지켜보기의 규칙(Issue #159 v2, WT-01~04). 흉내 낸 값과 시계만 쓴다. 이 PC 의 값, 창, 신호는 쓰지 않는다.
#include <winsock2.h>
#include "../src/watch.hpp"
#include <cstdio>

static int failures = 0;
#define CHECK(c) do { if (!(c)) { std::printf("FAIL watch_tests.cpp:%d %s\n", __LINE__, #c); ++failures; } } while (0)
using namespace watching;
using Gpu = overlay::PcSnapshot::Gpu;

struct Pc {  // 흉내 낸 PC 와 시계. t 는 초
    Book book; pcstate::State s; Env e; std::string front; int reads = 0; long long t = 0; const Time zero = pcstate::Clock::now();
    explicit Pc(Settings x = {true, true, true}) { s.pc.ready = true; s.pc.ramPercent = 40; s.pc.gpu = Gpu::Ok; s.pc.gpuTemp = 50; s.disks = {{"C:", 100}, {"D:", 100}}; book.use(x); }
    Time now() const { return zero + seconds(t); }
    std::string at(long long sec) { t = sec; const auto l = book.tick([&] { ++reads; pcstate::State x = s; if (x.when == Time{}) x.when = now(); return x; }, e, front, now()); last = l; return l ? l->text : ""; }
    std::string until(long long end, long long step = 5) { std::string all; while (t + step <= end) all += at(t + step); return all; }  // 화면이 5초마다 묻는 것처럼
    void flash(const App& a, bool viewing = false) { book.flashed(a, viewing, now()); }
    std::optional<Line> last;
};
static const App talk = appOf("C:\\Program Files\\Kakao\\KakaoTalk\\KakaoTalk.exe", "KakaoTalk"), disc = appOf("C:\\x\\Discord.exe", "Discord"), other = appOf("C:\\y\\Gana.exe", "가나 편집기");
static const std::string kRam = "메모리를 5분째 거의 다 쓰고 있어.", kGpu = "그래픽카드가 5분째 85도를 넘었어.";

static void switches() {  // WT-01
    Book b; CHECK(!b.settings().on);
    Pc off{Settings{}}; off.s.disks[0].freeGb = 1; off.flash(talk); CHECK(off.until(600).empty() && off.reads == 0 && off.book.seen().empty());
    Pc chat{Settings{true, false, true}}; chat.s.disks[0].freeGb = 1; chat.flash(talk); CHECK(chat.at(5) == "카카오톡에 새 알림이 왔어." && chat.reads == 0);
    Pc pcOnly{Settings{true, true, false}}; pcOnly.s.disks[0].freeGb = 1; pcOnly.flash(talk); CHECK(pcOnly.at(5) == "C 드라이브가 1GB밖에 안 남았어." && pcOnly.book.seen().empty());
    Pc p; p.flash(talk); p.book.use({false, true, true}); CHECK(p.at(5).empty() && p.book.seen().empty());  // 끄면 본 것도 잊는다
    p.book.use({true, true, true}); CHECK(p.at(10).empty());
    const auto is = [](Settings s, Ask a, bool on, bool pc, bool chat) { const Settings r = changed(s, a); return r.on == on && r.pc == pc && r.chat == chat; };
    CHECK(is({}, Ask::On, true, true, true) && is({true, true, false}, Ask::Off, false, true, false) && is({false, true, false}, Ask::On, true, true, false) && is({false, false, false}, Ask::On, true, true, true));
    CHECK(is({}, Ask::ChatOn, true, false, true) && is({true, true, true}, Ask::PcOff, true, false, true) && is({true, false, true}, Ask::ChatOff, false, false, false) && is({true, true, false}, Ask::ChatOn, true, true, true));
    CHECK(is({}, Ask::Toggle, true, true, true) && is({true, true, true}, Ask::Toggle, false, true, true));
    const std::pair<const char*, Ask> says[] = {{"지켜보기 켜 줘", Ask::On}, {"지켜보기 꺼 줘", Ask::Off}, {"지켜보기를 켜줄래?", Ask::On}, {"지켜보기 켜.", Ask::On}, {"지켜보기 끄기", Ask::Off}, {"지켜보기 그만해 줘", Ask::Off}, {"지켜보기 이제 그만 꺼 줘", Ask::Off}, {"메신저 지켜보기 꺼 줘", Ask::ChatOff}, {"메신저 알림 지켜보기 켜 줘", Ask::ChatOn}, {"PC 상태 지켜보기 꺼 줘", Ask::PcOff}, {"pc 지켜보기만 켜 줘", Ask::PcOn}, {"지켜보기 켜져 있어?", Ask::State}};
    for (const auto& [w, a] : says) { const auto r = said(w); if (!r || *r != a) std::printf("  %s\n", w); CHECK(r && *r == a); }
    for (const char* w : {"지켜보기가 뭐야?", "지켜보기 켜?", "지켜보기 켜지 마", "지켜보기 켜 줘 아니다 하지 마", "영화 지켜보기 켜 줘", "지켜보기 켜면 뭐가 좋아?", "지켜봐 줘", ""}) { if (said(w)) std::printf("  %s\n", w); CHECK(!said(w)); }
}
static void values() {  // WT-02
    for (const auto& [gb, want] : {std::pair<double, const char*>{10, ""}, {9.99, "C 드라이브가 9GB밖에 안 남았어."}, {8.2, "C 드라이브가 8GB밖에 안 남았어."}, {0.3, "C 드라이브가 1GB도 안 남았어."}, {0, "C 드라이브가 1GB도 안 남았어."}, {-1, ""}}) { Pc p; p.s.disks[0].freeGb = gb; const std::string got = p.at(5); CHECK(got == want); }
    { Pc p; p.s.disks = {{"C:", 8}, {"D:", 3}, {"E:", 2, true}}; CHECK(p.at(5) == "C 드라이브가 8GB밖에 안 남았어. D 드라이브가 3GB밖에 안 남았어."); CHECK(p.last->speech == "お知らせです。ディスクの空きが、残り少なくなっています。"); CHECK(p.until(3600).empty()); }  // 외장은 뺀다
    {   // 오르내림과 6시간
        Pc p; p.s.disks[0].freeGb = 9; CHECK(!p.at(0).empty()); p.s.disks[0].freeGb = 11; CHECK(p.until(7 * 3600, 60).empty()); p.s.disks[0].freeGb = 12; CHECK(p.until(8 * 3600, 60).empty());
        p.s.disks[0].freeGb = 9; CHECK(p.until(9 * 3600, 60).empty());  // 12GB를 지나지 않았으면 6시간이 지나도 같은 일이다
        p.s.disks[0].freeGb = 12.1; CHECK(p.until(9 * 3600 + 120, 60).empty()); p.s.disks[0].freeGb = 9; CHECK(!p.until(9 * 3600 + 240, 60).empty());
        Pc q; q.s.disks[0].freeGb = 9; CHECK(!q.at(0).empty()); q.s.disks[0].freeGb = 50; q.until(600, 60); q.s.disks[0].freeGb = 9; CHECK(q.until(6 * 3600 - 60, 60).empty()); CHECK(q.until(6 * 3600, 60) == "C 드라이브가 9GB밖에 안 남았어.");  // 다시 나빠져도 6시간 안에는 말하지 않는다
    }
    for (const bool gpu : {false, true}) {
        const std::string line = gpu ? kGpu : kRam; const int bad = gpu ? 85 : 90, mid = gpu ? 80 : 85;
        const auto set = [gpu](Pc& p, int v) { (gpu ? p.s.pc.gpuTemp : p.s.pc.ramPercent) = v; };
        { Pc p; set(p, bad); p.at(0); CHECK(p.until(240, 60).empty() && p.at(299).empty() && p.at(300) == line && p.until(3600).empty()); }
        { Pc p; set(p, bad - 1); CHECK(p.until(3600).empty()); }
        { Pc p; set(p, bad); p.until(240); set(p, bad - 1); p.until(310); set(p, bad); CHECK(p.until(590).empty()); }  // 끊겼다가 이어진 것은 다시 5분이다
        { Pc p; set(p, bad); CHECK(p.until(400) == line); set(p, mid); p.until(7 * 3600, 60); set(p, bad); CHECK(p.until(8 * 3600, 60).empty()); set(p, mid - 1); p.until(8 * 3600 + 120, 60); set(p, bad); CHECK(p.until(9 * 3600, 60) == line); }
        { Pc p; set(p, bad); p.at(0); p.at(60); CHECK(p.at(3600).empty() && p.at(3660).empty() && p.until(3910) == line); }  // 절전으로 보지 못한 동안은 세지 않는다
    }
    {   // 읽지 못하는 값: 살피지 않고 그렇다고 적는다
        Pc p; p.s.pc.gpu = Gpu::NoSensor; p.s.pc.gpuTemp = 99; p.s.pc.ramPercent = -1; p.s.disks[1].freeGb = -1; CHECK(p.until(3600).empty());
        CHECK((p.book.unread() == std::vector<std::string>{"D: 저장 공간", "메모리", "그래픽카드 온도(센서 없음)"}));
        Pc q; q.s.disksRead = false; q.s.disks.clear(); q.s.pc.gpu = Gpu::ReadFail; q.at(5); CHECK((q.book.unread() == std::vector<std::string>{"저장 공간", "그래픽카드 온도"}));
        Pc r; r.s.when = r.zero; r.s.disks[0].freeGb = 1; CHECK(r.at(40).empty() && r.book.unread().size() == 3);  // 재는 일이 멈췄다
        Pc s; s.s.pc.ready = false; s.s.disks[0].freeGb = 1; CHECK(s.at(5).empty()); s.s.pc.ready = true; CHECK(!s.at(10).empty());
        Pc t; t.s.pc.ramPercent = 95; t.until(240); t.s.pc.ramPercent = -1; t.until(310); t.s.pc.ramPercent = 95; CHECK(t.until(600).empty());
    }
    { Pc p; p.until(600); CHECK(p.reads == 10); }  // 1분에 한 번만 본다
}
static void when() {  // WT-03
    { Pc p; p.e.quiet = true; p.flash(talk); CHECK(p.at(5) == "카카오톡에 새 알림이 왔어." && p.last->speech.empty()); }
    { Pc p; p.e.fullscreen = true; p.s.disks[0].freeGb = 1; CHECK(!p.at(5).empty() && p.last->speech.empty()); }
    {
        Pc p; p.e.locked = true; p.s.disks[0].freeGb = 1; p.s.pc.ramPercent = 95; p.flash(talk); p.flash(disc); p.flash(talk); p.flash(other); CHECK(p.until(900).empty());
        p.e.locked = false; CHECK(p.at(905) == "카카오톡에 새 알림이 왔어. 디스코드에 새 알림이 왔어. C 드라이브가 1GB밖에 안 남았어. " + kRam);
        CHECK(p.last->speech == "お知らせです。メッセンジャーに新しいお知らせが来ています。ディスクの空きが、残り少なくなっています。メモリを五分ほど、ほとんど使い切っています。"); CHECK(p.until(1400).empty());
    }
    { Pc p; p.e.away = true; p.s.disks[0].freeGb = 1; p.flash(talk); CHECK(p.until(900).empty()); p.e.away = false; CHECK(p.at(905) == "카카오톡에 새 알림이 왔어. C 드라이브가 1GB밖에 안 남았어." && !p.last->speech.empty() && p.until(1400).empty()); }  // 자리 비움도 잠금과 같다(결정 8093872700)
    { Pc p; p.e.fullscreen = true; p.s.disks[0].freeGb = 1; p.at(5); p.e.fullscreen = false; CHECK(p.until(900).empty()); }  // 화면에만 보인 것도 말한 것이다
    { Pc p; p.e.locked = true; p.s.pc.ramPercent = 95; p.until(400); p.s.pc.ramPercent = 40; p.until(500); p.e.locked = false; CHECK(p.until(600).empty()); }  // 잠긴 사이에 나아졌다
}
static const std::string kTalk = "카카오톡에 새 알림이 왔어.", kD9 = "C 드라이브가 9GB밖에 안 남았어.";
static void held() {  // R1-3: 말한 기록은 내보낸 때에만 남고, 값도 그때의 값이다. 잠금과 자리 비움이 같다
    for (const bool away : {false, true}) {
        const auto hold = [away](Pc& p, bool on) { (away ? p.e.away : p.e.locked) = on; };
        {   // ① 8시간 뒤 풀려 말하고, 나아졌다가 다시 나빠지면 그때부터 6시간 뒤
            Pc p; hold(p, true); p.s.disks[0].freeGb = 9; CHECK(p.until(8 * 3600, 60).empty()); hold(p, false); CHECK(p.at(8 * 3600 + 5) == kD9);
            p.s.disks[0].freeGb = 50; p.until(8 * 3600 + 305, 60); p.s.disks[0].freeGb = 9; CHECK(p.until(14 * 3600 - 60, 60).empty()); CHECK(p.until(14 * 3600 + 65, 60) == kD9);
        }
        for (const bool ram : {false, true}) {  // ② 모아 둔 사이 나아졌다가 다시 나빠졌다
            Pc p; hold(p, true); const auto bad = [&](bool b) { if (ram) p.s.pc.ramPercent = b ? 95 : 40; else p.s.disks[0].freeGb = b ? 9 : 50; };
            bad(true); p.until(600); bad(false); p.until(1200); bad(true); CHECK(p.until(2400).empty()); hold(p, false); CHECK(p.at(2405) == (ram ? kRam : kD9)); CHECK(p.until(7200, 60).empty());
        }
        { Pc p; hold(p, true); p.s.disks[0].freeGb = 9.5; p.until(300); p.s.disks[0].freeGb = 2.5; hold(p, false); CHECK(p.at(305) == "C 드라이브가 2GB밖에 안 남았어."); }  // ③ 풀릴 때의 값
        { Pc p; hold(p, true); p.s.disks[0].freeGb = 9.5; p.until(300); p.s.disks[0].freeGb = 11; hold(p, false); CHECK(p.until(900).empty()); p.s.disks[0].freeGb = 9.5; CHECK(p.until(1020) == kD9); }  // 지금은 기준 아래가 아니다
        { Pc p; hold(p, true); p.s.pc.ramPercent = 95; p.until(600); p.s.pc.ramPercent = 87; p.until(720); hold(p, false); CHECK(p.until(1200).empty()); }
        { Pc p; hold(p, true); p.s.disks[0].freeGb = 9.5; p.until(300); p.s.disks[0].freeGb = -1; hold(p, false); CHECK(p.until(600).empty()); p.s.disks[0].freeGb = 9.5; CHECK(p.until(720) == kD9); }  // 읽지 못하는 동안은 말하지 않는다
        {   // ④ 메신저의 10분도 내보내는 때에 잰다
            Pc p; p.flash(talk); CHECK(p.at(0) == kTalk); p.at(540); hold(p, true); p.flash(talk); CHECK(p.until(7200, 60).empty()); hold(p, false); CHECK(p.at(7205) == kTalk && p.until(9000, 60).empty());
            Pc q; q.flash(talk); CHECK(q.at(0) == kTalk); hold(q, true); q.t = 60; q.flash(talk); q.until(300); hold(q, false); CHECK(q.until(1800).empty() && q.book.seen().size() == 1);  // 말한 지 10분 안에 풀렸다. 물으면 답한다
            Pc r; r.flash(talk); CHECK(r.at(0) == kTalk); r.t = 300; r.flash(talk); CHECK(r.until(1800).empty());  // 잠그지 않았을 때
        }
    }
    // 마구 섞은 차례: 간격은 내보낸 때부터 재고, 내보낸 값은 그때의 값이고, 말할 것을 빠뜨리지 않는다
    unsigned seed = 7; const auto roll = [&seed](unsigned n) { seed = seed * 1103515245u + 12345u; return (seed >> 16) % n; };
    for (int run = 0; run < 60; ++run) {
        Pc p; p.s.disks = {{"C:", 50}}; long long told = -1, talked = -1, badSince = -1, waiting = -1; bool episode = false;
        for (long long t = 60; t < 40 * 3600; t += 60) {
            if (!roll(40)) p.s.disks[0].freeGb = roll(3) ? 1.0 + roll(9) : 50; if (!roll(60)) p.e.locked = !p.e.locked; if (!roll(60)) p.e.away = !p.e.away; p.t = t; if (!roll(20)) { p.flash(talk); waiting = t; }
            const double gb = p.s.disks[0].freeGb; const bool bad = gb < 10; if (!bad) { episode = false; badSince = -1; } else if (badSince < 0) badSince = t;
            const std::string got = p.at(t), line = "C 드라이브가 " + std::to_string(static_cast<int>(gb)) + "GB밖에 안 남았어."; const bool disk = got.find("드라이브") != std::string::npos, chat = got.find(kTalk) != std::string::npos, free = !p.e.locked && !p.e.away;
            const bool wantDisk = free && bad && !episode && (told < 0 || t - told >= 6 * 3600), wantChat = free && waiting >= 0 && (talked < 0 || t - talked >= 600);
            if (disk != wantDisk || chat != wantChat || (disk && got.find(line) == std::string::npos)) { std::printf("  차례 %d, %lld초: '%s'\n", run, t, got.c_str()); CHECK(false); break; }
            if (disk) { told = t; episode = true; } if (chat) talked = t; if (free) waiting = -1;
        }
    }
}
static void chats() {  // WT-04
    CHECK(talk.name == "카카오톡" && talk.chat && other.name == "가나 편집기" && !other.chat && appOf("C:\\a.b\\Raba.exe", "").name == "Raba" && !appOf("C:\\Discord.exe\\note.exe", "Discord 메모").chat);
    Pc p; for (int i = 0; i < 20; ++i) { p.flash(talk); p.flash(other); }
    CHECK(p.at(5) == "카카오톡에 새 알림이 왔어." && p.last->speech.find("カ") == std::string::npos && names(p.book.seen()) == "카카오톡, 가나 편집기");  // 물으면 둘 다 답한다
    for (int i = 0; i < 20; ++i) { p.t += 29; p.flash(talk); CHECK(p.at(p.t).empty()); }  // 10분 안
    p.t = 605; p.flash(talk); CHECK(p.at(605) == "카카오톡에 새 알림이 왔어.");
    p.book.viewed(talk.key); CHECK(names(p.book.seen()) == "가나 편집기");
    Pc q; q.flash(talk, true); CHECK(q.at(5).empty() && q.book.seen().empty());  // 보고 있는 창
    q.flash(talk); q.front = talk.key; CHECK(q.at(10).empty() && q.book.seen().empty());  // 말하기 전에 그 앱을 앞으로 가져왔다
}
static void asks() {
    const std::vector<App> all = {talk, disc, other};
    const auto pick = [&](const char* in) { return names(picked(all, in)); };
    CHECK(pick("알림 온 앱 있어?") == "카카오톡, 디스코드, 가나 편집기" && pick("메신저 알림 온 거 있어?") == "카카오톡, 디스코드" && pick("메신저 말고 알림 온 앱 가져와") == "가나 편집기");
    CHECK(pick("알림 온 카톡 앞으로 가져와") == "카카오톡" && pick("텔레그램 왔어?").empty() && pick("온라인 알림 온 앱 있어?") == "카카오톡, 디스코드, 가나 편집기" && pick("가나편집기 알림 왔어?") == "가나 편집기");
    for (const char* in : {"알림 온 앱 앞으로 가져와", "알림 울린 거 켜 줘", "알림 온 앱 앞으로 가져와 줘", "메신저 알림 온 거 띄워 줘", "알림 온 메신저 열어 줘", "방금 알림 온 앱 열어 줄래?", "깜빡이는 앱 앞으로 가져와 줘", "메시지 온 앱 켜 줘", "알림 온 앱으로 전환해 줘", "알림 온 앱을 앞으로 가져와 줘", "알림 온 앱부터 켜 줘"}) { if (!plainlyAsked(in)) std::printf("  부탁: %s\n", in); CHECK(plainlyAsked(in)); }
    for (const char* p : {"주시겠어요", "주시겠습니까", "주실 수 있나요", "주시죠", "주시면 감사하겠습니다", "주셨으면 합니다"}) for (const char* verb : {"앞으로 가져와 ", "켜 ", "앞으로 불러와 "}) {  // 존댓말 부탁과 그 뒤의 거둔 말(R2-1)
        const std::string in = std::string("알림 온 앱 ") + verb + p; CHECK(plainlyAsked(in)); if (!plainlyAsked(in)) std::printf("  부탁: %s\n", in.c_str());
        for (const char* back : {" 아 됐어 그냥 둬", " 그냥 둬", "? 아 그냥 둬", "? 아니에요 그냥 두세요", " 됐고 그냥 둬", "? 아니에요 됐어요"}) if (plainlyAsked(in + back)) { std::printf("  부탁 아님: %s%s\n", in.c_str(), back); CHECK(false); }
    }
    for (const char* in : {"알림 온 앱 열지 마", "알림 온 앱 앞으로 가져와 줘 아 그냥 둬", "알림 온 앱 켜 줘 취소해 줘", "알림 온 앱 있어?", "알림 온 앱은 내가 켤게", "알림 온 앱스토어 켜 줘", "알림 온 앱 앞으로 가져와 아 됐어 그냥 둬", "알림 온 앱 앞으로 가져와 그냥 둬", "알림 온 앱 앞으로 가져와 아 그냥 둬", "알림 온 앱 앞으로 가져와 아니에요 그냥 두세요", "알림 온 앱 앞으로 가져와 됐고 그냥 둬", "알림 온 앱 앞으로 가져와 아니에요 됐어요", "알림 온 앱 앞으로 가져와라 그냥 둬", "알림 온 앱 앞으로 불러와 아 그냥 둬", "심심해", "알림 소리가 너무 커"}) { if (plainlyAsked(in)) std::printf("  부탁 아님: %s\n", in); CHECK(!plainlyAsked(in)); }
    for (const char* in : {"알림 온 거 있어?", "새 메시지 왔어?", "메신저 연락 온 거 있나", "카톡 왔어?"}) CHECK(asksAlerts(in));
    for (const char* w : {"알림 ", "메신저", "깜빡", "새 ", "알림온", "켜 줘 ", "가"}) for (const size_t n : {90, 290, 1000, 4000, 30000}) {  // 긴 글에도 예외가 나지 않는다
        std::string in; while (in.size() < n) in += w;
        try { said(in); asksAlerts(in); plainlyAsked(in); plainlyAsked(in + "알림 온 앱 켜 줘"); picked(all, in); } catch (const std::exception& x) { std::printf("  예외 %s x%zu: %s\n", w, n, x.what()); CHECK(false); }
    }
    for (const char* in : {"이 창 내용 읽어 줘", "알림 창에 뭐라고 써 있어?", "카톡 온 내용 읽어 줘", "맞춘 알림 있어?", "화면에 알림 뜬 거 있어?"}) CHECK(!asksAlerts(in));
}

int main() {
    switches(); values(); when(); held(); chats(); asks();
    std::printf(failures ? "실패 %d\n" : "모두 통과\n", failures);
    return failures ? 1 : 0;
}
