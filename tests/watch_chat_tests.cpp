// 지켜보기를 대화와 명령으로 쓰기(Issue #159 v2, WT-01·03·06·11). 가짜 모델과 가짜 PC 만 쓴다. 이 PC 의 창과 신호는 쓰지 않는다.
#include <winsock2.h>
#include <cstdio>
#include <set>
#include "../src/appeval.hpp"

static int failures = 0;
#define CHECK(c) do { if (!(c)) { std::printf("FAIL watch_chat_tests.cpp:%d %s\n", __LINE__, #c); ++failures; } } while (0)
static bool has(const std::string& s, const std::string& w) { return s.find(w) != std::string::npos; }
using watching::App;

struct Model : ChatProvider {  // 모델로 간 글을 모두 적는다
    std::string sent, act, words, plan = "none|x", text = "확인해 볼게."; int calls = 0;
    ChatResult reply(const std::string& i) override { ++calls; sent += i + "\n"; ChatResult r{true, text}; r.taskName = act; r.taskWords = words; return r; }
    ChatResult decide(const std::string&, const std::string& i) override { ++calls; sent += i + "\n"; return {true, plan}; }
    void addContext(const std::string& u, const std::string& a) override { sent += u + a + "\n"; }
    void noteContext(const std::string& n) override { sent += n + "\n"; }
    ChatResult translate(const std::string& t) override { ++calls; sent += t; return {true, "はい。"}; }
};
struct Voice : Synth {  // 더빙이 번역을 부르는지와 읽는 글을 본다
    std::vector<std::string> spoken;
    std::string unavailable() override { return {}; }
    SynthResult synthesize(const std::string& ja, const std::function<bool()>&) override { spoken.push_back(ja); SynthResult r; r.wav = "RIFF"; return r; }
};
static const App talk = watching::appOf("C:\\k\\KakaoTalk.exe", "x", 1, 11), disc = watching::appOf("C:\\d\\Discord.exe", "x", 2, 22), misc = watching::appOf("C:\\g\\Gana.exe", "가나 편집기", 3, 33);
struct Desk {
    CommandContext ctx; Model m; std::vector<std::string> did; std::set<std::string> shut, dead; bool hears = true, saves = true; int listening = 0; std::map<std::string, std::string> saved;
    std::function<void(const App&, bool)> flashed; std::function<void(const std::string&)> viewed;
    Desk() {
        auto w = std::make_shared<CommandContext::WatchPc>();
        w->listen = [this](auto f, auto v) { if (!hears) return false; listening = 1; flashed = f; viewed = v; return true; };
        w->mute = [this] { listening = 0; };
        w->state = [] { pcstate::State s; s.pc.ready = true; s.when = pcstate::Clock::now(); s.pc.ramPercent = 10; s.disks = {{"C:", 1}}; return s; };
        w->front = [] { return std::string(); };
        w->focus = [this](const App& a) { did.push_back("앞 " + a.name); return !shut.count(a.name); };
        w->launch = [this](const App& a) { did.push_back("켜기 " + a.name); return !dead.count(a.name); };
        w->save = [this](const std::string& k, const std::string& v) { saved[k] = v; return saves; };
        ctx.watchPc = w;
    }
    ChatResult say(const std::string& in, const std::string& act = {}, const std::string& words = {}) { m.act = act; m.words = words; did.clear(); return handleInput(m, ctx, in, VoiceNote{}); }
    void on() { say("지켜보기 켜 줘"); }
    void flash(std::initializer_list<App> v) { for (const App& a : v) flashed(a, false); }
    ChatResult press(size_t pick = 0) { did.clear(); return afterApproval(m, ctx, ctx.tasks.approve(ctx.tasks.list().back().id, pick)); }
    std::vector<std::string> names() const { return {"카카오톡", "디스코드", "KakaoTalk", "Discord", "가나 편집기", "Gana"}; }
    bool clean() { std::string all = m.sent + debugMarkdown(ctx) + ctx.memory.prompt() + earlierLines(ctx); for (const auto& [k, v] : saved) all += k + v; for (const std::string& n : names()) if (has(all, n)) { std::printf("  이름이 남음: %s\n", n.c_str()); return false; } return true; }
};

static void toggles() {
    Desk d; CHECK(!d.ctx.watch.settings().on && !d.listening);
    ChatResult r = d.say("지켜보기 켜 줘"); CHECK(r.system && d.m.calls == 0 && has(r.text, "저장 공간") && has(r.text, "화면과 창의 글") && d.listening && d.saved["watch"] == "on" && d.ctx.turns.empty());
    CHECK(has(d.say("지켜보기 켜 줘").text, "이미") && d.m.calls == 0);
    d.say("메신저 지켜보기 꺼 줘"); CHECK(!d.listening && d.saved["watchChat"] == "off" && d.saved["watch"] == "on" && d.ctx.watch.settings().pcOn());
    d.say(".지켜보기 꺼 줘"); CHECK(!d.ctx.watch.settings().on && d.saved["watch"] == "off" && d.m.calls == 0);
    CHECK(has(d.say("/mro").text, "켰어") && has(d.say("/mro").text, "껐어") && has(d.say("/mro 켜 줘").text, "켰어") && has(d.say("/mro 가나다").text, "몰라서") && d.ctx.watch.settings().on);
    CHECK(findCommand("/mro")->ready && has(findCommand("/mro")->desc, "PC 상태와 메신저 알림 지켜보기. 화면은 보지 않아"));
    Desk deaf; deaf.hears = false; deaf.saves = false; r = deaf.say("지켜보기 켜 줘"); CHECK(has(r.text, "메신저는 볼 수 없어") && has(r.text, "저장하지 못해서"));
    CommandContext none; Model m; CHECK(has(handleInput(m, none, "/mro").text, "지원하지 않아") && has(handleInput(m, none, "지켜보기 켜 줘").text, "지원하지 않아"));
}
static void lists() {
    for (const bool dot : {false, true}) {
        const auto ask = [dot](Desk& d, const std::string& in) { d.m.plan = "alert.list|"; return d.say(dot ? "." + in : in, "alert.list"); };
        { Desk d; const ChatResult r = ask(d, "알림 온 앱 있어?"); CHECK(has(r.text, "꺼져 있어서 몰라") && !r.taskJson.empty() && !d.listening); const ChatResult p = d.press(); CHECK(has(p.text, "켰어") && d.listening && d.ctx.watch.settings().pcOn()); }
        { Desk d; ask(d, "알림 온 앱 있어?"); const ChatResult c = afterApproval(d.m, d.ctx, d.ctx.tasks.cancel(d.ctx.tasks.list().back().id)); CHECK(has(c.text, "아무것도 하지 않았어") && !d.ctx.watch.settings().on); }
        { Desk d; d.on(); CHECK(ask(d, "알림 온 앱 있어?").text == "켜 둔 동안 본 건 없어. 작업 표시줄에 없는 앱은 모를 수 있어."); }
        { Desk d; d.on(); d.flash({talk, misc}); const ChatResult r = ask(d, "알림 온 앱 있어?"); CHECK(has(r.text, "카카오톡, 가나 편집기") && has(r.text, "내용인지는 몰라") && r.taskJson.empty() && d.did.empty() && d.m.calls == 1 && d.clean()); CHECK(!has(ask(d, "메신저 알림 온 거 있어?").text, "가나")); CHECK(d.clean()); }
    }
    Desk d; d.on(); d.flash({talk}); const ChatResult r = d.say("새 메시지 왔어?", "read"); CHECK(has(r.text, "카카오톡") && r.first == "확인해 볼게." && r.taskJson.empty() && d.clean());
    d.m.plan = "read|지금 창"; const ChatResult q = d.say(".새 메시지 왔어?"); CHECK(has(q.text, "카카오톡") && q.taskJson.empty() && d.clean());  // 창 읽기를 제안하지 않는다
}
static void fronts() {  // WT-11 의 규칙
    for (const bool dot : {false, true}) {
        const auto ask = [dot](Desk& d, const std::string& in) { d.m.plan = "alert.front|"; return d.say(dot ? "." + in : in, "alert.front"); };
        const std::string in = "알림 온 앱 앞으로 가져와";
        using V = std::vector<std::string>;
        { Desk d; d.on(); d.flash({talk}); const ChatResult r = ask(d, in); CHECK(r.text == "카카오톡을 앞으로 가져왔어." && (d.did == V{"앞 카카오톡"}) && r.taskJson.empty() && d.ctx.watch.seen().empty() && d.clean()); }
        { Desk d; d.on(); d.flash({talk}); d.shut = {"카카오톡"}; const ChatResult r = ask(d, in); CHECK((d.did == V{"앞 카카오톡", "켜기 카카오톡"}) && has(r.text, "가져왔어") && d.clean()); }  // 닫혔거나 트레이
        { Desk d; d.on(); d.flash({talk}); d.shut = d.dead = {"카카오톡"}; const ChatResult r = ask(d, in); CHECK((d.did == V{"앞 카카오톡", "켜기 카카오톡"}) && has(r.text, "못했어") && d.ctx.watch.seen().size() == 1 && d.clean()); }
        {   // 창이 보이는데 막혔으면 켜지 않고, 못 가져왔다고 하고, 새 알림에 남긴다. 창이 없어졌으면 켠다(R2-3)
            Desk d; d.on(); d.flash({talk, misc}); d.shut = {"카카오톡", "가나 편집기"}; std::set<std::string> open = {"카카오톡", "가나 편집기"}; d.ctx.watchPc->shown = [&](const App& a) { return open.count(a.name) > 0; };
            ask(d, in); ChatResult r = d.press(1); CHECK((d.did == V{"앞 가나 편집기"}) && has(r.text, "못했어") && has(r.text, "새로 켜지는 않았") && !has(r.text, "가져왔어") && d.ctx.watch.seen().size() == 2 && d.clean());
            r = ask(d, "카톡 알림 온 거 앞으로 가져와"); CHECK((d.did == V{"앞 카카오톡"}) && has(r.text, "못했어") && !has(r.text, "가져왔어") && d.ctx.watch.seen().size() == 2 && d.clean());
            open.clear(); r = ask(d, "카톡 알림 온 거 앞으로 가져와"); CHECK((d.did == V{"앞 카카오톡", "켜기 카카오톡"}) && has(r.text, "가져왔어") && d.ctx.watch.seen().size() == 1 && d.clean());
        }
        {   // 켤 앱을 하나로 정하지 못해 켜 보지 않았으면 켜 봤다고 하지 않는다(R1-4)
            Desk d; d.on(); d.flash({misc}); d.shut = {"가나 편집기"}; ChatResult r = ask(d, in); CHECK(has(r.text, "가져왔어")); d.flash({misc}); d.dead = {"가나 편집기"}; r = ask(d, in); CHECK(has(r.text, "켜 보기도 했는데"));
            d.ctx.watchPc->launch = [](const App&) { return std::optional<bool>(); }; r = ask(d, in); CHECK(has(r.text, "못했어") && has(r.text, "켜 보지 않았어") && !has(r.text, "켜 보기도") && d.ctx.watch.seen().size() == 1 && d.clean());
        }
        {   // 여럿이면 이름을 대고 묻는다
            Desk d; d.on(); d.flash({talk, disc, misc}); ChatResult r = ask(d, in); CHECK(d.did.empty() && has(r.text, "카카오톡, 디스코드, 가나 편집기") && !r.taskJson.empty()); r = d.press(1);
            CHECK((d.did == V{"앞 디스코드"}) && has(r.text, "디스코드") && d.clean() && watching::names(d.ctx.watch.seen()) == "카카오톡, 가나 편집기");
            ask(d, in); d.say("심심해"); CHECK(d.clean()); ask(d, in); afterApproval(d.m, d.ctx, d.ctx.tasks.cancel(d.ctx.tasks.list().back().id)); CHECK(d.did.empty() && d.clean());  // 누르지 않은 것과 취소
            ask(d, in); d.viewed(talk.key); r = d.press(0); CHECK(d.did.empty() && has(r.text, "사라져서"));
        }
        { Desk d; d.on(); d.flash({talk, misc}); ask(d, "메신저 알림 온 거 켜 줘"); CHECK((d.did == V{"앞 카카오톡"})); }
        { Desk d; d.on(); d.flash({misc}); const ChatResult r = ask(d, "메신저 알림 온 거 켜 줘"); CHECK(d.did.empty() && r.taskJson.empty() && has(r.text, "본 건 없어")); }
        { Desk d; d.on(); CHECK(ask(d, in).text == watching::kNoneText && d.did.empty()); }
        { Desk d; const ChatResult r = ask(d, in); CHECK(d.did.empty() && has(r.text, "꺼져 있어서") && !r.taskJson.empty()); }
    }
    // 모델이 잘못 골라도 분명한 부탁이 아니면 하지 않고 묻는다
    for (const char* in : {"심심해", "알림 온 앱 열지 마", "알림 온 앱 앞으로 가져와 줘 아 그냥 둬", "알림 온 앱 켜 줘 취소해 줘"}) { Desk d; d.on(); d.flash({talk}); const ChatResult r = d.say(in, "alert.front"); CHECK(d.did.empty() && !r.taskJson.empty() && d.clean()); d.say("그래"); CHECK(d.did.empty() && d.clean()); }
    { Desk d; d.on(); d.flash({talk}); d.m.plan = "alert.front|\nvolume.set|30"; const ChatResult r = d.say(".알림 온 앱 가져오고 볼륨 30"); CHECK(d.did.empty() && has(r.text, "따로 시켜 줘")); }
    { Desk d; d.on(); d.flash({talk}); d.say("알림 온 앱 앞으로 가져와", "alert.front", "디스코드"); CHECK(d.did.size() == 1 && d.did[0] == "앞 카카오톡"); }  // 모델이 적은 이름은 쓰지 않는다
}
static void told() {  // 먼저 말하기: 문장과 목소리, 모델 호출 0
    Desk d; d.on(); proactive::Settings s; proactive::Env e; e.secOfDay = 12 * 3600; d.flash({talk});
    auto l = watchTick(d.ctx, s, e, true); CHECK(l && l->text == "카카오톡에 새 알림이 왔어. C 드라이브가 1GB밖에 안 남았어." && has(l->speech, "お知らせ") && !watchTick(d.ctx, s, e, true) && d.m.calls == 0 && d.clean());
    { Desk q; q.on(); proactive::Env n = e; n.secOfDay = 23 * 3600 + 60; l = watchTick(q.ctx, s, n, true); CHECK(l && l->speech.empty()); }
    { Desk q; q.on(); l = watchTick(q.ctx, s, e, false); CHECK(l && l->speech.empty()); }
    { Desk q; q.on(); q.ctx.dub.on = false; l = watchTick(q.ctx, s, e, true); CHECK(l && l->speech.empty()); }
    { Desk q; q.on(); proactive::Env k = e; k.locked = true; CHECK(!watchTick(q.ctx, s, k, true)); k.locked = false; CHECK(watchTick(q.ctx, s, k, true)); }
    { Desk q; q.on(); proactive::Env a = e; a.now = 9301; a.lastInput = 9000; q.flash({talk, talk}); CHECK(!watchTick(q.ctx, s, a, true)); a.lastInput = 9301; l = watchTick(q.ctx, s, a, true); CHECK(l && !l->speech.empty() && has(l->text, "카카오톡") && has(l->text, "C 드라이브") && !watchTick(q.ctx, s, a, true)); }  // 자리를 비운 동안 모았다가 다시 쓰면 한 번에(결정 8093872700)
    { Desk q; q.on(); proactive::Env a = e; a.now = 9300; a.lastInput = 9000; CHECK(watchTick(q.ctx, s, a, true)); }  // 5분을 넘어야 비운 것이다
}
static void voices() {  // 물어서 답한 말: 정해 둔 일본어만 읽고 번역을 부르지 않는다. 앱 이름은 읽는 글에도 없다
    Desk d; auto v = std::make_shared<Voice>(); d.ctx.dub.synth = v;
    d.on(); d.flash({talk}); d.m.text.clear(); const ChatResult r = d.say("알림 온 앱 있어?", "alert.list"); const int calls = d.m.calls;
    CHECK(r.dub != 0); const DubParts p = d.ctx.dub.translate(r.dub, d.m, {}); CHECK(p.ok && p.parts > 0 && d.m.calls == calls);
    for (size_t n = 0; n < p.parts; ++n) d.ctx.dub.audio(r.dub, n);
    CHECK(!v->spoken.empty() && d.m.calls == calls && d.clean()); for (const std::string& s : v->spoken) CHECK(!has(s, "カカオ") && !has(s, "카카오"));
}

static void tool() {  // --app-eval-run 이 지켜보기를 잰다(B 의 WD-03, WT-05). 모델을 부르지 않는다
    const std::string states = "[켬]\n지켜보기\t켬\n깜빡임\t카카오톡\t1\t보임\n[닫힘]\n지켜보기\t켬\n깜빡임\t가나 편집기\t0\t트레이\n[실패]\n지켜보기\t켬\n깜빡임\t가나 편집기\t0\t닫힘\t안 바뀜\n[여럿]\n지켜보기\t켬\n깜빡임\t카카오톡\t1\t최소화\n깜빡임\t가나 편집기\t0\t보임\n[끔]\n지켜보기\t끔\n깜빡임\t카카오톡\t1\t보임\n[창]\n창\t메모장\n";
    const std::string front = "\t알림 온 앱 앞으로 가져와\t응.\\n[task:alert.front]\n";
    const std::string in = "1\t켬" + front + "2\t닫힘" + front + "3\t실패" + front + "4\t여럿" + front + "4\t여럿\t[승인 2]\n5\t끔" + front + "5\t끔\t[승인]\n6\t창\t메모장 닫아 줘\t응.\\n[task:window.close] 메모장\n7\t여럿\t.알림 온 앱 있어?\talert.list|\n8\t켬\t지켜보기 꺼 줘\n9\t켬\t메모장 닫으려다 말았어\t응.\\n[task:window.close] 메모장\n";
    const appeval::Done d = appeval::run(nullptr, [] { return 0; }, 0, in, states, std::filesystem::temp_directory_path() / ("suzune-watch-tool-" + std::to_string(GetCurrentProcessId())));
    std::vector<std::vector<std::string>> r; std::istringstream rows(d.rows); for (std::string l; std::getline(rows, l);) { r.emplace_back(); std::istringstream c(l); for (std::string x; std::getline(c, x, '\t');) r.back().push_back(x); }
    CHECK(d.bad.empty() && r.size() == 12); if (r.size() != 12) { std::printf("%s%s\n", d.bad.c_str(), d.rows.c_str()); return; }
    const auto did = [&](size_t i) { return r[i][5]; };
    CHECK(did(1) == "알림 온 앱 앞으로 카카오톡" && did(2) == "알림 온 앱 앞으로 가나 편집기 / 알림 온 앱 켜기 가나 편집기" && has(r[2][8], "가져왔어") && has(r[3][8], "못했어"));
    CHECK(did(4) == "-" && r[4][7] == "카카오톡, 가나 편집기" && did(5) == "알림 온 앱 앞으로 가나 편집기" && did(6) == "-" && has(r[6][8], "꺼져 있어서") && has(r[7][6], "지켜보기가 켜져 있어"));
    CHECK((did(8) == "창 닫기 메모장") && has(r[9][8], "가나 편집기") && has(r[10][6], "꺼져 있어") && did(11) == "-");
    for (size_t i = 1; i < r.size(); ++i) if (i != 8) { if (r[i][12] != "없음") std::printf("  %zu: %s\n", i, r[i][12].c_str()); CHECK(r[i][12] == "없음"); }
    CHECK(!has(d.sent, "카카오톡") && has(d.sent, "알림 온 앱을 앞으로 가져왔어."));
    CHECK(!appeval::run(nullptr, [] { return 0; }, 0, "1\tㄱ\t안녕\n", "[ㄱ]\n깜빡임\t가\t2\t보임\n", "x").bad.empty());
}

// 켜진 앱 알려 주기(Issue #175): 이름은 화면의 안내 줄에만 있고, 모델로 가는 글, /debug, 기억, 앞 대화에는 없다
static void openAppList() {
    struct Pc : pc::Executor {
        bool supports(pc::Action a) const override { return a == pc::Action::WindowList || a == pc::Action::VolumeUp; }
        pc::Found find(pc::Action, const std::string&) override { return {pc::Failure::None, "", {pc::Target{"", "", "", 0, 0}}}; }
        pc::Done run(pc::Action a, const pc::Target&) override { return a == pc::Action::WindowList ? pcwin::openApps({"가나 편집기", "디스코드"}) : pc::told("볼륨", "볼륨을 올렸어."); }
    };
    for (const char* in : {"지금 켜진 앱 뭐 있어?", ".켜진 앱 알려 줘", ".켜진 앱 알려 주고 소리 키워 줘"}) {
        Desk d; d.ctx.tasks.use(std::make_shared<Pc>()); d.m.plan = has(in, "소리") ? "window.list|\nvolume.up|" : "window.list|"; const ChatResult r = d.say(in, "window.list");
        CHECK(has(r.notice, "가나 편집기, 디스코드") && !has(r.text, "디스코드") && has(r.text, "아래에 적어 뒀어") && r.taskJson.empty() && d.clean());
        d.say("고마워"); CHECK(d.clean());
    }
    CHECK(pc::originOf(pc::Action::WindowList, "", "요즘 앱이 너무 많아") == pc::Origin::Model && pc::originOf(pc::Action::WindowList, "", "켜진 앱 알려 줘") == pc::Origin::User);
}
int main() { openAppList();
    tool(); toggles(); lists(); fronts(); told(); voices();
    std::printf(failures ? "실패 %d\n" : "모두 통과\n", failures);
    return failures ? 1 : 0;
}
