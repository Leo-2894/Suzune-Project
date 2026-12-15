// 먼저 말 걸기(Issue #126 범위 3, VO-11·VO-12). 시계는 흉내 낸 값만 쓴다. 모델·마이크·창 없음.
#include <cstdio>
#include <string>
#include "../src/proactive.hpp"
#include "../src/memory.hpp"
#include "../src/commands.hpp"

static int failures = 0;
#define CHECK(c) do { if (!(c)) { std::printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); ++failures; } } while (0)
static bool has(const std::string& s, const char* w) { return s.find(w) != std::string::npos; }

// 어떤 호출을 몇 번 받았는지 센다. 답은 정한 글을 실제 공급자처럼 splitMemory 로 나눠 돌려준다
struct Counting : ChatProvider {
    std::string text, note, screen;
    int replies = 0, talks = 0, screens = 0, webs = 0, searches = 0;
    int others() const { return screens + webs + searches; }
    ChatResult answer() { ChatResult r{true, text}; r.scened = true; splitMemory(r); return r; }
    ChatResult reply(const std::string&) override { ++replies; return answer(); }
    ChatResult talk(const std::string& n) override { ++talks; note = n; return answer(); }
    ChatResult replyScreen(const std::string&, const std::string& s) override { ++screens; screen = s; return answer(); }
    ChatResult replyWeb(const std::string&, const std::string& s) override { ++webs; screen = s; return answer(); }
    ChatResult search(const std::string&) override { ++searches; return {false, "x"}; }
};

int main() {
    using namespace proactive;
    const long long day0 = 1'800'000'000;              // 어느 날의 어떤 시각(초). 그날 0시부터 secOfDay 만큼 지났다고 본다
    const int at1430 = 14 * 3600 + 30 * 60;

    // ---- 알림 줄: 답 맨 끝의 [remind:+분] 또는 [remind:시:분] 한국어 | 일본어 한 줄 ----
    {
        std::string t = "알았어, 10분 뒤에 알려 줄게.\n[remind:+10] 물 마셔 | 水を飲んで";
        const Line l = takeLine(t, day0, at1430);
        CHECK(l.found && l.valid && l.due == day0 + 600 && l.text == "물 마셔" && l.ja == "水を飲んで");
        CHECK(t == "알았어, 10분 뒤에 알려 줄게.");  // 줄은 대사에서 뺀다
    }
    {
        std::string t = "그래.\n[remind:15:00] 회의 | 会議";  // 오늘 15시(지금 14:30)
        const Line l = takeLine(t, day0, at1430);
        CHECK(l.valid && l.due == day0 + 30 * 60);
    }
    {
        std::string t = "응.\n[remind:3:00] 약 | 薬";  // 이미 지난 시각이면 다음 날
        const Line l = takeLine(t, day0, at1430);
        CHECK(l.valid && l.due == day0 - at1430 + 86400 + 3 * 3600);
    }
    {
        std::string t = "응.\n[remind:+0] 물 | 水"; const Line l0 = takeLine(t, day0, at1430); CHECK(l0.found && !l0.valid);
        std::string u = "응.\n[remind:+1441] 물 | 水"; CHECK(!takeLine(u, day0, at1430).valid);  // 하루를 넘는 알림은 받지 않는다(저장·캘린더 없음)
        std::string v = "응.\n[remind:25:00] 물 | 水"; CHECK(!takeLine(v, day0, at1430).valid);
        std::string w = "응.\n[remind:+5]  | 水"; CHECK(!takeLine(w, day0, at1430).valid);  // 알릴 말이 없다
        CHECK(v == "응." && w == "응.");  // 잘못된 줄도 대사에서 뺀다
        std::string x = "그냥 대답이야."; CHECK(!takeLine(x, day0, at1430).found && x == "그냥 대답이야.");
        std::string y = "응.\n[remind:+5] 물 마셔"; const Line ly = takeLine(y, day0, at1430);
        CHECK(ly.valid && ly.text == "물 마셔" && ly.ja.empty());  // 일본어가 없으면 더빙 없이 글로만 알린다
    }

    // ---- 알림 목록: 넣기, 지우기, 때가 된 것 꺼내기(한 번만) ----
    {
        Book b;
        const unsigned a = b.add(day0 + 600, "물 마셔", "水を飲んで"), c = b.add(day0 + 60, "회의", "会議");
        CHECK(a && c && a != c && b.list().size() == 2 && b.list()[0].id == c);  // 시각 순
        CHECK(b.takeDue(day0 + 59).empty());
        const auto due = b.takeDue(day0 + 61);
        CHECK(due.size() == 1 && due[0].id == c && b.list().size() == 1);
        CHECK(b.takeDue(day0 + 61).empty());
        CHECK(b.remove(a) && !b.remove(a) && b.list().empty() && b.takeDue(day0 + 9999).empty());
        for (unsigned i = 0; i < kMaxReminders; ++i) CHECK(b.add(day0 + 100 + i, "x", ""));
        CHECK(b.add(day0, "넘침", "") == 0);  // 상한
    }
    // 알림 시각의 말: 모델 없이 정해진 틀 + 캐릭터 이름
    CHECK(reminderText("스즈네", "물 마셔") == "스즈네: 알림이야. 물 마셔");
    CHECK(reminderSpeech("水を飲んで") == "お知らせです。水を飲んで");

    // ---- 말 걸기 조건(VO-12): 기본 꺼짐, 정한 시간, 하루 상한, 방해 금지, 전체 화면, 잠금, 자리 비움 ----
    {
        Settings s;  // 기본값
        CHECK(!s.on && s.minutes == 60 && s.dailyCap == 5 && s.quietFrom == 23 * 60 && s.quietTo == 8 * 60);
        Env e; e.now = day0; e.secOfDay = at1430; e.lastChat = day0 - 61 * 60; e.lastInput = day0 - 10;
        CHECK(decide(s, e, 0) == Why::Off);
        s.on = true;
        CHECK(decide(s, e, 0) == Why::Go);
        { Env f = e; f.lastChat = day0 - 59 * 60; CHECK(decide(s, f, 0) == Why::Waiting); }  // 정한 시간 전
        { Settings t = s; t.minutes = 30; Env f = e; f.lastChat = day0 - 31 * 60; CHECK(decide(t, f, 0) == Why::Go); }  // 사용자가 바꾼 시간
        CHECK(decide(s, e, 5) == Why::Cap);  // 하루 상한
        CHECK(decide(s, e, 4) == Why::Go);
        { Env f = e; f.fullscreen = true; CHECK(decide(s, f, 0) == Why::Fullscreen); }
        { Env f = e; f.locked = true; CHECK(decide(s, f, 0) == Why::Locked); }
        { Env f = e; f.lastInput = day0 - kAwaySec - 1; CHECK(decide(s, f, 0) == Why::Away); }  // 입력이 오래 없다
        { Env f = e; f.lastInput = day0 - kAwaySec + 1; CHECK(decide(s, f, 0) == Why::Go); }
        { Env f = e; f.secOfDay = 23 * 3600 + 5 * 60; CHECK(decide(s, f, 0) == Why::Quiet); }  // 23:05
        { Env f = e; f.secOfDay = 7 * 3600 + 59 * 60; CHECK(decide(s, f, 0) == Why::Quiet); }  // 07:59
        { Env f = e; f.secOfDay = 8 * 3600; CHECK(decide(s, f, 0) == Why::Go); }               // 08:00
        { Settings t = s; t.quietFrom = t.quietTo; Env f = e; f.secOfDay = 3 * 3600; CHECK(decide(t, f, 0) == Why::Go); }  // 방해 금지 없음
        { Settings t = s; t.quietFrom = 13 * 60; t.quietTo = 15 * 60; CHECK(decide(t, e, 0) == Why::Quiet); }  // 하루를 넘지 않는 구간
    }
    // 하루 횟수는 날이 바뀌면 0부터. 말을 걸면 그때부터 다시 정한 시간을 기다린다
    {
        Settings s; s.on = true;
        Talker k;
        Env e; e.now = day0; e.secOfDay = at1430; e.lastChat = day0 - 61 * 60; e.lastInput = day0 - 10;
        for (int i = 0; i < 5; ++i) { CHECK(k.check(s, e) == Why::Go); k.spoke(e); e.now += 61 * 60; e.secOfDay += 61 * 60; e.lastInput = e.now; e.lastChat = k.lastTalk(); }
        CHECK(k.check(s, e) == Why::Cap && k.today() == 5);
        e.now += 86400; e.secOfDay = 9 * 3600; e.lastInput = e.now;  // 다음 날 9시
        CHECK(k.check(s, e) == Why::Go && k.today() == 0);
        k.spoke(e); e.lastChat = k.lastTalk();
        CHECK(k.check(s, e) == Why::Waiting);
    }
    // 알림은 방해 금지 시간에도 말하고, 전체 화면이면 화면에만 보인다
    {
        Env e; e.secOfDay = 2 * 3600; CHECK(reminderVoice(e));
        e.fullscreen = true; CHECK(!reminderVoice(e));
    }
    // 말 걸기 지시: 화면·웹 자료와 작업·기억을 쓰지 말라는 말이 있고, 사용자가 쓴 말처럼 보이지 않는다
    {
        const std::string p = talkPrompt(65);
        CHECK(p.find("65분") != std::string::npos && p.find("[task") == std::string::npos);
        CHECK(p.find("작업") != std::string::npos && p.find("기억") != std::string::npos);
        // PR #132 R1 F1: 넣지 않은 앞 대화를 지어내지 않는다
        CHECK(has(p, "넣어 준 이전 대화에 없는 일을 사용자가 말했거나 했다고 하지 않는다") && has(p, "이전 대화가 없으면 처음 말을 거는 것처럼 한다"));
        CHECK(has(p, "짐작해") && has(p, "실제로 있는 말만"));  // R2 재측정 9회 중 1회가 짐작한 앞 대화를 말해 보강
    }

    // ---- 말 걸기 설정: 화면이 보내는 글을 검사하고 settings.txt 에 남길 키·값을 낸다 ----
    {
        Settings s; std::string k, v;
        CHECK(change(s, "talk on", k, v).empty() && s.on && k == "talk" && v == "on");
        CHECK(change(s, "minutes 30", k, v).empty() && s.minutes == 30 && k == "talkMinutes" && v == "30");
        CHECK(change(s, "cap 3", k, v).empty() && s.dailyCap == 3 && v == "3");
        CHECK(change(s, "quiet 22-7", k, v).empty() && s.quietFrom == 22 * 60 && s.quietTo == 7 * 60 && k == "talkQuiet" && v == "22-7");
        CHECK(change(s, "quiet 0-0", k, v).empty() && s.quietFrom == s.quietTo);  // 방해 금지 없음
        const Settings before = s;
        for (const char* bad : {"minutes 5", "minutes 721", "minutes x", "cap 0", "cap 21", "quiet 24-7", "quiet 7", "talk maybe", "minutes 30 extra", "", "minutes 0030000"}) {
            CHECK(!change(s, bad, k, v).empty());
        }
        CHECK(s.minutes == before.minutes && s.dailyCap == before.dailyCap && s.quietFrom == before.quietFrom && s.on == before.on);
        // settings.txt 의 값으로 시작한다(없거나 틀린 값은 기본값)
        const Settings l = load([](const std::string& key) { return key == "talk" ? std::string("on") : key == "talkMinutes" ? std::string("90") : key == "talkCap" ? std::string("99") : std::string(); });
        CHECK(l.on && l.minutes == 90 && l.dailyCap == 5 && l.quietFrom == 23 * 60 && l.quietTo == 8 * 60);
        CHECK(!load([](const std::string&) { return std::string(); }).on);  // 기본 꺼짐
    }
    // ---- 앱 경로(VO-11): 알림 줄은 같은 대화 호출의 답에서 만들고, 호출 수는 늘지 않는다 ----
    {
        CommandContext ctx; Counting p;
        ctx.clock = [&] { return Clock{day0, at1430}; };
        p.text = "알았어, 10분 뒤에 알려 줄게.\n[remind:+10] 물 마셔 | 水を飲んで";
        const ChatResult r = handleInput(p, ctx, "10분 뒤에 물 마시라고 알려줘");
        CHECK(r.ok && r.text == "알았어, 10분 뒤에 알려 줄게." && p.replies == 1 && p.others() == 0);
        CHECK(has(r.notice, "14:40") && has(r.notice, "앱을 끄면"));  // 맞춘 시각과 사라진다는 안내
        const auto list = ctx.reminders.list();
        CHECK(list.size() == 1 && list[0].due == day0 + 600 && list[0].text == "물 마셔" && list[0].ja == "水を飲んで");
        CHECK(!has(ctx.turns.back().text, "[remind"));
        p.text = "응.\n[remind:+5000] 물 | 水";  // 하루를 넘는 알림은 맞추지 않고 알린다
        const ChatResult bad = handleInput(p, ctx, "나중에 알려줘");
        CHECK(bad.text == "응." && has(bad.notice, "맞추지 못했어") && ctx.reminders.list().size() == 1 && p.replies == 2);
        // 모의 공급자로 앱을 돌릴 때의 알림 시험 경로
        MockProvider mock(false);
        const ChatResult m = handleInput(mock, ctx, "모의알림 +3 차 | お茶");
        CHECK(m.ok && !has(m.text, "[remind") && ctx.reminders.list().size() == 2);
        // /remind(/알림): 목록을 보인다(모델 호출 없음). /cm 에 사용 가능으로 나온다
        const ChatResult listed = handleInput(p, ctx, "/알림");
        CHECK(listed.system && has(listed.text, "14:40 물 마셔") && has(listed.text, "14:33 차") && has(listed.text, "앱을 끄면") && p.replies == 2);
        CHECK(has(handleInput(p, ctx, "/cm").text, "[사용 가능] /remind · /알림"));
        // 알림 시각: 꺼낼 뿐 모델을 부르지 않는다
        CHECK(ctx.reminders.takeDue(day0 + 600).size() == 2 && p.replies == 2 && p.others() == 0);
    }
    // ---- 말 걸기 호출(VO-12): 화면·웹 자료 없음, 작업 제안·기억 저장 0, 사용자 말 자리를 쓰지 않음 ----
    {
        CommandContext ctx; Counting p;
        ctx.clock = [&] { return Clock{day0, at1430}; };
        p.text = "[scene:none] (모의 지문)\n오랜만이네. 뭐 하고 있어?\n[task:launch] 메모장\n[mem:new] 사용자는 말이 없다\n[remind:+5] 물 | 水";
        const ChatResult r = talkReply(p, ctx, 61);
        CHECK(r.ok && p.talks == 1 && p.replies == 0 && p.others() == 0);  // 대화·화면·웹·검색 호출 없음
        CHECK(has(p.note, "61분") && has(p.note, "화면이나 웹은 보지 않았") && p.screen.empty());
        CHECK(r.taskJson.empty() && r.taskName.empty() && ctx.tasks.list().empty());  // 작업 제안 없음
        CHECK(ctx.memory.view().items.empty() && r.mem.empty());                       // 기억 저장 없음
        CHECK(ctx.reminders.list().empty());                                           // 알림도 만들지 않음
        CHECK(r.text == "오랜만이네. 뭐 하고 있어?" && r.scene == "(모의 지문)");
        CHECK(ctx.lastChat == day0 && ctx.turns.size() == 1 && has(ctx.turns.back().user, "먼저 말 걸기"));
        // 사용자가 답하면 평소 대화로 이어진다(대화 호출 1회)
        p.text = "그렇구나.";
        CHECK(handleInput(p, ctx, "그냥 일해").ok && p.replies == 1 && p.talks == 1);
    }
    // ---- PR #132 R1 F3: 모델 답이 나간 모든 대화 경로(/search, 승인 뒤 결과 답)가 말 걸기 시간을 다시 센다 ----
    {
        long long now = day0;
        MockProvider mock(false); CommandContext ctx;
        ctx.clock = [&] { return Clock{now, at1430}; };
        ctx.tasks.use(std::make_shared<pc::SearchExecutor>(nullptr, [&mock](const std::string& q) { return webSearch(mock, q); }));
        now = day0 + 50 * 60;
        CHECK(handleInput(mock, ctx, "/search 오늘 서울 날씨").ok && ctx.lastChat == now);  // searchCommand
        Counting p;
        pc::Task read; read.action = pc::Action::Read; read.status = pc::Status::Succeeded; read.input = "창 요약해 줘"; read.material = "앱: 모의.exe\n글";
        now = day0 + 55 * 60; p.text = "요약이야.";
        CHECK(materialReply(p, ctx, read).ok && ctx.lastChat == now);  // 승인 뒤 결과 답
        now = day0 + 56 * 60; p.text = "말 걸기.";
        talkReply(p, ctx, 61);
        CHECK(ctx.lastChat == now);
    }
    {  // 모의 공급자도 말 걸기를 받는다(앱 경로 시험용)
        CommandContext ctx; MockProvider mock(false);
        const ChatResult r = talkReply(mock, ctx, 60);
        CHECK(r.ok && has(r.text, "모의 말 걸기"));
    }

    if (failures) { std::printf("%d failure(s)\n", failures); return 1; }
    std::printf("proactive_tests ok\n");
    return 0;
}
