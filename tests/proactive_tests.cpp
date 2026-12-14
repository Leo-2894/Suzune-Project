// 먼저 말 걸기(Issue #126 범위 3, VO-11·VO-12). 시계는 흉내 낸 값만 쓴다. 모델·마이크·창 없음.
#include <cstdio>
#include <string>
#include "../src/proactive.hpp"

static int failures = 0;
#define CHECK(c) do { if (!(c)) { std::printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); ++failures; } } while (0)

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
    }

    if (failures) { std::printf("%d failure(s)\n", failures); return 1; }
    std::printf("proactive_tests ok\n");
    return 0;
}
