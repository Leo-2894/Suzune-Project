// 저장되는 알림(Issue #131 §6, AS-07). 흉내 낸 시계와 임시 폴더만 쓴다. 모델·네트워크·소리·창 없음, 실제 사용자 폴더의 알림 파일을 건드리지 않는다.
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include "../src/commands.hpp"

static int failures = 0;
#define CHECK(c) do { if (!(c)) { std::printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); ++failures; } } while (0)
static bool has(const std::string& s, const char* w) { return s.find(w) != std::string::npos; }
namespace fs = std::filesystem;
using namespace alarms;

// 모든 모델 호출을 센다. 답은 정한 글을 실제 공급자처럼 splitMemory 로 나눠 돌려준다
struct Counting : ChatProvider {
    std::string text, plan, ja = "[happy]会議です"; int calls = 0, translates = 0;
    ChatResult answer(const std::string& t) { ++calls; ChatResult r{true, t}; splitMemory(r); return r; }
    ChatResult reply(const std::string&) override { return answer(text); }
    ChatResult replyScreen(const std::string&, const std::string&) override { return answer(text); }
    ChatResult replyWeb(const std::string&, const std::string&) override { return answer(text); }
    ChatResult search(const std::string&) override { return answer("x"); }
    ChatResult talk(const std::string&) override { return answer(text); }
    ChatResult translate(const std::string&) override { ++translates; return answer(ja); }
    ChatResult decide(const std::string&, const std::string&) override { ++calls; return {true, plan}; }
};
struct SilentSynth : Synth {
    std::string unavailable() override { return {}; }
    SynthResult synthesize(const std::string&, const std::function<bool()>&) override { return {}; }
};
static long long at(int y, int m, int d, int h, int mi = 0, int s = 0) { return dayOf(y, m, d) * kDay + h * 3600LL + mi * 60 + s; }
static std::string bytes(const fs::path& p) { std::ifstream f(p, std::ios::binary); return {std::istreambuf_iterator<char>(f), {}}; }
static void put(const fs::path& p, const std::string& s) { std::ofstream(p, std::ios::binary) << s; }

// 앱 한 번의 실행. 같은 파일로 다시 만들면 다시 시작한 것과 같다
struct App {
    long long now; CommandContext ctx; Counting model;
    App(const fs::path& file, long long t, bool dub = false) : now(t) {
        if (!file.empty()) ctx.reminders.useFile(file);
        ctx.clock = [this] { return proactive::Clock{now, static_cast<int>(now % kDay)}; };
        ctx.info.persona = "스즈네"; ctx.dub.on = dub; ctx.dub.synth = std::make_shared<SilentSynth>();
        ctx.tasks.use(alarmExecutor(ctx, nullptr, model));
    }
    ChatResult say(const std::string& in) { return handleInput(model, ctx, in); }
    Ringing ring(bool fullscreen = false) { proactive::Env e; e.now = now; e.secOfDay = static_cast<int>(now % kDay); e.fullscreen = fullscreen; return ringAlarms(ctx, e, true); }  // 화면의 5초 물음
};

int main() {
    const fs::path dir = fs::temp_directory_path() / L"suzune_alarm_test" / L"한글 폴더"; std::error_code ec;
    fs::remove_all(dir.parent_path(), ec); fs::create_directories(dir, ec);
    const fs::path file = dir / L"alarms.dat";
    const long long now = at(2026, 12, 15, 14, 30);  // 화요일

    // ---- 달력 ----
    CHECK(dayOf(1970, 1, 1) == 0 && dayOf(2000, 3, 1) == 11017 && weekdayOf(dayOf(2026, 12, 15)) == 1 && weekdayOf(dayOf(2026, 12, 21)) == 0);
    for (long long d = dayOf(1999, 1, 1); d < dayOf(2101, 1, 1); ++d) { const Date x = dateOf(d); if (dayOf(x.y, x.m, x.d) != d) { CHECK(false); break; } }
    CHECK(validDate(2028, 2, 29) && !validDate(2026, 2, 29) && !validDate(2026, 4, 31) && !validDate(2026, 13, 1));

    // ---- 시각 해석 규칙 ----
    auto when = [&](const char* s, long long t) { return resolve(parseWhen(s), t); };
    CHECK(when("+10", now) == now + 600 && when("+2880", now) == now + 2 * kDay);
    CHECK(when("3:00", now) == at(2026, 12, 15, 15));                          // 오전·오후 없음: 가까운 3시
    CHECK(when("3:00", at(2026, 12, 15, 16)) == at(2026, 12, 16, 3));
    CHECK(when("12:00", at(2026, 12, 15, 9)) == at(2026, 12, 15, 12) && when("12:30", at(2026, 12, 15, 13)) == at(2026, 12, 16, 0, 30));
    CHECK(when("pm 3:00", now) == at(2026, 12, 15, 15) && when("am 9:00", now) == at(2026, 12, 16, 9));  // 오늘 지난 시각은 내일
    CHECK(when("15:00", at(2026, 12, 15, 15)) == at(2026, 12, 16, 15));        // 바로 지금도 지난 것이다
    CHECK(when("am 12:00", now) == at(2026, 12, 16, 0) && when("pm 12:00", now) == at(2026, 12, 16, 12) && when("0:30", now) == at(2026, 12, 16, 0, 30));
    CHECK(when("12/21 15:00", now) == at(2026, 12, 21, 15));
    CHECK(when("3/1 pm 2:00", now) == at(2027, 3, 1, 14) && when("12/14 pm 2:00", now) == at(2027, 12, 14, 14));  // 연도 없는 지난 날짜는 내년
    CHECK(when("2/29 9:00", now) == at(2028, 2, 29, 9));
    CHECK(when("2026-12-20 am 8:00", now) == at(2026, 12, 20, 8) && when("2026-12-01 am 8:00", now) == 0 && when("2026-12-15 am 8:00", now) == 0);
    CHECK(when("d+1 am 9:00", now) == at(2026, 12, 16, 9) && when("d+0 am 9:00", now) == at(2026, 12, 16, 9) && when("내일 am 9:00", now) == at(2026, 12, 16, 9));
    CHECK(when("월 10:00", now) == at(2026, 12, 21, 10) && when("화 pm 1:00", now) == at(2026, 12, 22, 13) && when("화 pm 8:00", now) == at(2026, 12, 15, 20));
    CHECK(when("daily 9:00", now) == at(2026, 12, 16, 9) && when("daily pm 9:00", now) == at(2026, 12, 15, 21));
    CHECK(when("weekday 8:00", at(2026, 12, 18, 9)) == at(2026, 12, 21, 8));   // 금요일 9시 뒤의 평일 8시는 월요일
    CHECK(when("weekly 월 10:00", now) == at(2026, 12, 21, 10) && when("weekly 월수금 10:00", now) == at(2026, 12, 16, 10));
    for (const char* bad : {"", "?", "+0", "+x", "+999999", "25:00", "3:60", "3", "13/1 9:00", "2/30 9:00", "monthly 9:00", "weekly 9:00", "12/21", "daily 12/21 9:00", "월수 9:00", "3:00 4:00", "d+999 9:00"})
        CHECK(!parseWhen(bad).ok);
    for (const char* ok : {"+10", "3:00", "pm 3:00", "12/21 15:00", "2026-12-20 am 8:00", "d+1 am 9:00", "월 10:00", "daily 9:00", "weekday 8:00", "weekly 월수 pm 1:05"}) CHECK(whenText(parseWhen(ok)) == ok);

    // ---- 다음 회차: 매일·평일·매주 ----
    CHECK(nextAfter(at(2026, 12, 15, 9), kDaily, at(2026, 12, 15, 9)) == at(2026, 12, 16, 9) && nextAfter(at(2026, 12, 15, 9), kDaily, at(2026, 12, 20, 10)) == at(2026, 12, 21, 9));
    CHECK(nextAfter(at(2026, 12, 18, 8), kWeekdays, at(2026, 12, 18, 8)) == at(2026, 12, 21, 8));
    CHECK(nextAfter(at(2026, 12, 21, 10), 1, at(2026, 12, 21, 10)) == at(2026, 12, 28, 10));

    // ---- 보이는 글 ----
    CHECK(dueText(at(2026, 12, 21, 15), now) == "12월 21일(월) 오후 3:00" && dueText(at(2027, 3, 1, 0, 5), now) == "2027년 3월 1일(월) 오전 12:05");
    CHECK(atText(at(2026, 12, 16, 9), kDaily, now) == "매일 오전 9:00, 다음 12월 16일(수)" && repeatText(kWeekdays) == "평일" && repeatText(5) == "매주 월·수요일");

    // ---- 오전·오후를 말하지 않은 1~12시(결정 7723523950). 사용자 글과 모델이 낸 때에서 맞출 시각까지 본다 ----
    {
        auto due = [](const char* w, const char* in, long long t) { return resolve(parseWhen(splitSpec(fixWords(std::string(w) + " > 회의", in)).when), t); };
        const long long one = at(2026, 12, 15, 13);
        // 1: 날짜·요일·반복이 없거나 "오늘" — 앞으로 올 가장 가까운 시각. 깨우는 부탁이어도 같다
        CHECK(due("3:00", "3시에 회의 알려줘", one) == at(2026, 12, 15, 15) && due("d+0 3:00", "오늘 3시에 회의 알려줘", one) == at(2026, 12, 15, 15));
        CHECK(due("6:00", "6시에 깨워 줘", one) == at(2026, 12, 15, 18) && due("6:00", "6시에 깨워 줘", at(2026, 12, 15, 23)) == at(2026, 12, 16, 6));
        // 2: 날짜·요일·반복이 있는 깨우는 부탁 — 1~11시 오전, 12시 낮
        for (const char* in : {"내일 6시에 깨워 줘", "내일 6시에 일어나라고 알려줘", "내일 6시 기상 알림 맞춰 줘"}) CHECK(due("d+1 6:00", in, one) == at(2026, 12, 16, 6) && due("d+1 18:00", in, one) == at(2026, 12, 16, 6));
        CHECK(due("d+1 1:00", "내일 1시에 깨워 줘", one) == at(2026, 12, 16, 1) && due("d+1 11:00", "내일 11시에 깨워 줘", one) == at(2026, 12, 16, 11) && due("d+1 12:00", "내일 12시에 깨워 줘", one) == at(2026, 12, 16, 12));
        CHECK(due("daily 6:00", "매일 6시에 깨워 줘", one) == at(2026, 12, 16, 6) && due("월 5:00", "월요일 5시에 깨워 줘", one) == at(2026, 12, 21, 5));
        // 3: 날짜·요일·반복이 있는 그 밖의 부탁 — 1~6시 오후, 7~11시 오전, 12시 낮
        for (int h = 1; h <= 12; ++h) {
            const std::string s = std::to_string(h);
            CHECK(due(("d+1 " + s + ":00").c_str(), ("내일 " + s + "시에 회의 알려줘").c_str(), one) == at(2026, 12, 16, h <= 6 ? h + 12 : h));
        }
        CHECK(due("daily 12:00", "매일 12시에 회의 알려줘", one) == at(2026, 12, 16, 12) && due("weekday 8:00", "평일 8시에 회의 알려줘", one) == at(2026, 12, 16, 8));
        CHECK(due("12/21 3:00", "12/21 3시에 회의 알려줘", one) == at(2026, 12, 21, 15) && due("weekly 금 5:00", "매주 금요일 5시에 회의 알려줘", one) == at(2026, 12, 18, 17));
        CHECK(due("d+1 3:00", "내일 3시에 기상청 회의 알려줘", one) == at(2026, 12, 16, 15));  // "기상청"은 깨우는 말이 아니다
        // 말한 날이 오늘인데 고른 쪽이 이미 지났으면 같은 날의 다른 쪽. 반복에는 쓰지 않는다
        CHECK(due("화 9:00", "화요일 9시에 회의 알려줘", one) == at(2026, 12, 15, 21) && due("12/15 6:00", "12/15 6시에 깨워 줘", one) == at(2026, 12, 15, 18));
        CHECK(due("화 3:00", "화요일 3시에 회의 알려줘", at(2026, 12, 15, 2)) == at(2026, 12, 15, 15));  // 고른 쪽이 남아 있으면 그대로
        CHECK(due("화 3:00", "화요일 3시에 회의 알려줘", at(2026, 12, 15, 16)) == at(2026, 12, 22, 15) && due("daily 9:00", "매일 9시에 회의 알려줘", one) == at(2026, 12, 16, 9));
        // 오전·오후를 말했으면 표를 쓰지 않는다
        CHECK(due("d+1 am 3:00", "내일 새벽 3시에 회의 알려줘", one) == at(2026, 12, 16, 3) && due("d+1 pm 6:00", "내일 저녁 6시에 깨워 줘", one) == at(2026, 12, 16, 18) && due("daily am 12:00", "매일 밤 12시에 회의 알려줘", one) == at(2026, 12, 16, 0));
        // "낮": 7~11시는 오전, 12시와 1~6시는 오후. 모델이 오전·오후를 어떻게 적었든 같다
        for (int h = 1; h <= 12; ++h) {
            const std::string s = std::to_string(h), in = "낮 " + s + "시에 회의 알려줘"; const int want = h <= 6 ? h + 12 : h;
            for (const std::string half : {"am ", "pm ", ""}) {
                const std::string t = half + s + ":00";
                CHECK(due(("d+1 " + t).c_str(), ("내일 " + in).c_str(), one) == at(2026, 12, 16, want) && due(("daily " + t).c_str(), ("매일 " + in).c_str(), at(2026, 12, 15, 0)) == at(2026, 12, 15, want));
                CHECK(due(t.c_str(), in.c_str(), at(2026, 12, 15, 6)) == at(2026, 12, 15, want));
            }
        }
        CHECK(due("d+1 23:00", "내일 낮 11시에 회의 알려줘", one) == at(2026, 12, 16, 11) && due("d+1 pm 11:00", "내일 낮에 열한 시 회의 알려줘", one) == at(2026, 12, 16, 11));
        // 한 부탁에 시각이 둘이면 깨우는 말은 그 앞의 시각에만
        const char* two = "내일 6시에 깨워 주고 3시에 회의 알려줘";
        CHECK(due("d+1 6:00", two, one) == at(2026, 12, 16, 6) && due("d+1 3:00", two, one) == at(2026, 12, 16, 15));
        // 만든 뒤 절대 시각을 보인다(되묻지 않는다)
        App a({}, one); a.model.plan = "remind.add|d+1 3:00 > 회의 > 会議";
        const ChatResult r = a.say(".내일 3시에 회의 알려줘");
        CHECK(has(r.text, "12월 16일(수) 오후 3:00에 알려줄게") && r.taskJson.empty());
        a.model.text = "응.\n[remind:d+1 6:00] 일어나기 | 起きる";
        CHECK(has(a.say("내일 6시에 깨워 줘").notice, "12월 16일(수) 오전 6:00에 알려줄게"));
    }

    // ---- 입력과의 대조: 모델이 짐작한 오전·오후를 지우고, 사용자가 말한 때·알릴 말만 직접 시킴으로 본다 ----
    auto fixed = [](const char* w, const char* in) { return fixWords(w, in); };
    CHECK(fixed("pm 3:00 > 회의 > 会議", "3시에 회의 알려줘") == "3:00 > 회의 > 会議");
    CHECK(fixed("15:00 > 회의", "3시에 회의 알려줘") == "3:00 > 회의" && fixed("15:00 > 회의", "15시에 회의 알려줘") == "15:00 > 회의");
    CHECK(fixed("9:00 > 약", "저녁 9시에 약 알려줘") == "pm 9:00 > 약" && fixed("daily 7:00 > 약", "매일 아침 7시에 약 알려줘") == "daily am 7:00 > 약");
    CHECK(fixed("11:00 > 잠", "밤 11시에 자라고 알려줘") == "pm 11:00 > 잠" && fixed("1:00 > 잠", "밤 1시에 자라고 알려줘") == "am 1:00 > 잠");
    auto ok = [](const char* w, const char* in) { return said(w, in); };
    CHECK(ok("+10 > 물 마시기", "10분 뒤에 물 마시라고 알려줘") && ok("+90 > 빨래", "한 시간 반 뒤에 빨래 알려줘") && ok("+30 > 알림", "30분 뒤에 알려줘"));
    CHECK(ok("3:30 > 회의", "세 시 반에 회의 알려줘") && ok("12/21 15:00 > 병원", "12월 21일 15시에 병원 알려줘") && ok("d+1 am 9:00 > 약", "내일 오전 9시에 약 알려줘"));
    CHECK(ok("12/21 15:00 > 병원", "12/21 15:00에 병원 알려줘") && !ok("11:05 > 병원", "12/1 1:05에 병원 알려줘"));
    CHECK(ok("weekday am 8:00 > 약 먹기", "평일 아침 8시에 약 먹으라고 알려줘") && ok("weekly 월 10:00 > 회의", "매주 월요일 10시에 회의 알려줘"));
    CHECK(!ok("+20 > 물", "10분 뒤에 물 알려줘") && !ok("4:00 > 회의", "3시에 회의 알려줘") && !ok("daily 3:00 > 회의", "3시에 회의 알려줘"));  // 입력에 없는 때
    CHECK(!ok("3:00 > 송금", "3시에 회의 알려줘") && !ok("12/21 10:00 > 회의", "다음 주 월요일 10시에 회의 알려줘") && !ok("3:00 > 회의", "3시간 뒤에 회의 알려줘"));

    // ---- 만들기: 대화 한 번, `.` 명령은 결정 한 번. 저장하고 절대 시각을 말한다 ----
    {
        App a(file, now);
        a.model.text = "응, 알려 줄게.\n[remind:pm 3:00] 회의 | 会議";
        const ChatResult r = a.say("3시에 회의 알려줘");
        CHECK(r.text == "응, 알려 줄게." && has(r.notice, "12월 15일(화) 오후 3:00에 알려줄게") && a.model.calls == 1);
        a.model.plan = "remind.add|weekday am 8:00 > 약 먹기 > 薬を飲む";
        const ChatResult d = a.say(".평일 아침 8시에 약 먹으라고 알려줘");
        CHECK(!d.system && d.taskJson.empty() && has(d.text, "평일 오전 8:00에 알려줄게. 다음은 12월 16일(수) 오전 8:00이야") && !has(d.text, "薬") && a.model.calls == 2);
        a.model.plan = "remind.add|12/21 15:00 > 병원 > 病院";
        CHECK(has(a.say(".12/21 15:00에 병원 알려줘").text, "12월 21일(월) 오후 3:00에 알려줄게"));
        CHECK(a.ctx.reminders.list().size() == 3);
        // 입력에 없는 때를 모델이 고르면 승인 칸에 절대 시각을 보이고, 승인해야 맞춘다
        a.model.plan = "remind.add|5:00 > 회의 > 会議";
        const ChatResult w = a.say(".이따 회의 알려줘");
        CHECK(has(w.taskJson, "오후 5:00 · 회의") && !has(w.taskJson, "会議") && a.ctx.reminders.list().size() == 3);
        a.now += 60;
        const pc::Task t = a.ctx.tasks.approve(a.ctx.tasks.list().back().id, 0);
        CHECK(t.status == pc::Status::Succeeded && a.ctx.reminders.list().size() == 4);
        // 입력에 없는 지난 날짜·없는 날짜는 거부한다
        a.model.plan = "remind.add|2026-12-01 9:00 > 회의";
        CHECK(has(a.say(".2026-12-01 9시에 회의 알려줘").text, "이미 지났거나") && a.ctx.reminders.list().size() == 4);
        a.model.text = "응.\n[remind:3:00] 송금 | 送金";  // 화면 자료가 든 답의 알림 줄은 쓰지 않는다(숨은 지시)
        pc::Task read; read.action = pc::Action::Read; read.status = pc::Status::Succeeded; read.input = "창 요약해 줘"; read.material = "앱: 모의.exe\n글";
        CHECK(materialReply(a.model, a.ctx, read).text == "응." && a.ctx.reminders.list().size() == 4);
        // 부정은 맞추지 않는다
        a.model.text = "알았어.\n[remind:3:00] 회의 | 会議";
        a.say("3시에 회의 알려주지 마"); CHECK(a.ctx.reminders.list().size() == 4);
    }
    // 파일에 평문이 없다
    {
        const std::string raw = bytes(file);
        CHECK(!raw.empty());
        for (const char* k : {"suzune", "회의", "会議", "약", "薬", "병원", "next"}) CHECK(!has(raw, k));
        CHECK(std::distance(fs::directory_iterator(dir), fs::directory_iterator()) == 1);  // 임시 파일이 남지 않는다
    }
    // ---- 다시 시작해도 남고, 5초 물음으로 ±30초 안에 한 번만 울린다. 목록·지우기 ----
    {
        App a(file, now + 120, true);  // 더빙 켬
        CHECK(a.ctx.reminders.list().size() == 4);
        const ChatResult l = a.say("/alarm");
        CHECK(l.alarm && has(l.text, "맞춘 알림 4개") && has(l.text, "평일 오전 8:00, 다음 12월 16일(수) · 약 먹기") && has(a.say(".알림 목록").text, "4개"));
        int rings = 0; long long late = -1;
        for (a.now = at(2026, 12, 15, 14, 58, 2); a.now < at(2026, 12, 15, 15, 5); a.now += 5) {
            const Ringing r = a.ring();
            CHECK(r.missed.empty());
            for (const auto& x : r.ring) { ++rings; late = a.now - x.due; CHECK(x.text == "스즈네: 알림이야. 회의" && x.speech == "お知らせです。会議"); }
        }
        CHECK(rings == 1 && late >= 0 && late <= 30 && a.model.calls == 0);  // 더빙을 켠 채 다시 시작한 뒤의 울림: 모델 호출 0
        CHECK(a.ctx.reminders.list().size() == 3);
        // 말로 지우기: 하나면 바로, 여럿이면 고르기
        a.model.plan = "remind.delete|병원";
        CHECK(has(a.say(".병원 알림 지워").notice, "지웠어: 12월 21일(월) 오후 3:00 · 병원") && a.ctx.reminders.list().size() == 2);
        const ChatResult pick = a.say(".알림 지워");
        CHECK(has(pick.taskJson, "약 먹기") && has(pick.taskJson, "회의") && a.ctx.reminders.list().size() == 2);
        const pc::Task gone = a.ctx.tasks.approve(a.ctx.tasks.list().back().id, 0);
        CHECK(gone.status == pc::Status::Succeeded && a.ctx.reminders.list().size() == 1);
    }
    // ---- 말로 지우기: 사용자가 말한 알림과 맞을 때만 바로 지운다(N5). 아니면 하나뿐이어도 지울 알림을 보이고 묻는다 ----
    {
        enum { Dot, Chat, Voice };
        enum { Gone, Asks, None };  // 바로 지움 · 지울 알림을 보이고 물음 · 찾지 못함
        auto del = [&](int way, const char* in, const char* target, std::vector<const char*> names, unsigned repeat = 0) {  // 알림은 12/16 오후 3시부터 한 시간 간격
            App a({}, now); std::string why; int h = 15;
            for (const char* n : names) CHECK(a.ctx.reminders.add(at(2026, 12, 16, h++), repeat, n, "x", why));
            a.model.plan = std::string("remind.delete|") + target; a.model.text = std::string("응.\n[task:remind.delete] ") + target;
            const ChatResult r = handleInput(a.model, a.ctx, (way == Dot ? "." : "") + std::string(in), way == Voice ? VoiceNote{true, 0, 0} : VoiceNote{});
            const size_t left = a.ctx.reminders.list().size();
            if (left + 1 == names.size()) return static_cast<int>(Gone);
            CHECK(left == names.size());
            if (r.taskJson.empty()) return static_cast<int>(None);
            for (const char* n : names) CHECK(names.size() > 1 || has(r.taskJson, n));  // 묻는 칸에 지울 알림이 보인다
            const pc::Task t = a.ctx.tasks.approve(a.ctx.tasks.list().back().id, 0);
            CHECK(t.status == pc::Status::Succeeded && a.ctx.reminders.list().size() + 1 == names.size());  // 승인하면 지운다
            return static_cast<int>(Asks);
        };
        for (int way : {Dot, Chat, Voice}) {
            CHECK(del(way, "회의 알림 삭제해 줘", "", {"약"}) == Asks);         // 하나뿐인데 다른 이름을 말했고 모델이 대상을 비움
            CHECK(del(way, "회의 알림 삭제해 줘", "알림", {"약"}) == Asks);     // "알림"뿐인 대상은 빈 것과 같다
            CHECK(del(way, "회의 알림 좀 지워 줘", "약", {"약"}) == Asks);      // 모델이 말하지 않은 알림을 고름
            CHECK(del(way, "회의 알림 좀 지워 줘", "회의", {"약"}) == None);
            CHECK(del(way, "약 알림 지워 줘", "", {"약"}) == Asks);              // 이름은 맞아도 모델이 대상을 비웠으면 묻는다
            CHECK(del(way, "3시 알림 지워 줘", "", {"약"}) == Asks && del(way, "내일 알림 지워 줘", "", {"약"}) == Asks);  // 시각·날짜로 말함
            CHECK(del(way, "모레 회의 알림 지워 줘", "회의", {"회의"}) == Asks);  // 이름은 맞지만 날이 다를 수 있다
            CHECK(del(way, "약 알림 지워 줘", "약", {"약속"}) == Asks);          // 글자만 겹치는 다른 알림
            CHECK(del(way, "회의 말고 약 알림 지워 줘", "회의", {"회의"}) == Asks && del(way, "다음 알림 지워 줘", "다음", {"약"}, kDaily) == Asks);
            // 이름이 맞으면 지금처럼 바로
            for (const char* in : {"약 알림 지워 줘", "약 알림 좀 지워 줘", "약 알람을 삭제해 주세요", "약 알림 취소해 줄래"}) CHECK(del(way, in, "약", {"약"}) == Gone && del(way, in, "약", {"회의", "약"}) == Gone);
            CHECK(del(way, "PT 알림 지워 줘", "pt", {"PT 예약"}) == Gone && del(way, "오후 3:00 알림 지워 줘", "오후 3:00", {"회의", "약"}) == Gone);
            // 가리키는 말이 없으면 지금과 같다: 하나면 바로, 여럿이면 고르기
            for (const char* in : {"알림 지워 줘", "알림 좀 지워 줘", "알림지워줘", "맞춘 알림 전부 삭제해 줘"}) CHECK(del(way, in, "", {"약"}) == Gone && del(way, in, "", {"약", "회의"}) == Asks);
            // 여럿이면 이름이 있든 없든 빈 대상으로는 지우지 않는다
            CHECK(del(way, "회의 알림 삭제해 줘", "", {"약", "물"}) == Asks && del(way, "회의 알림 삭제해 줘", "", {"약", "회의"}) == Asks && del(way, "회의 알림 삭제해 줘", "회의", {"약", "물"}) == None);
        }
        for (int way : {Dot, Chat, Voice}) {  // 지우라는 말이 없으면 모델이 지우기를 골랐어도 묻는다
            for (const char* in : {"알림 맞춰 줘", "약 알림 맞춰 줘", "약 알림", "약 알림 해 줘", "약 알림 좀", "알림 전부"})
                for (const char* target : {"", "약"}) CHECK(del(way, in, target, {"약"}) == Asks);
            // 지우는 말과 같은 글자가 이름 자리에 있는 것은 지우라는 말이 아니다
            for (const char* in : {"취소 알림", "취소 알림 맞춰 줘", "삭제 알림 해 줘", "알림 취소 맞춰 줘"})
                for (const char* target : {"", "취소"}) CHECK(del(way, in, target, {"취소"}) == Asks);
            for (const char* in : {"알림 지워 줘", "알림 삭제해 줘", "알림 취소해 줘", "알림 없애 줘", "알림 해제해 주세요", "알림 꺼 줘"}) CHECK(del(way, in, "", {"약"}) == Gone);
        }
        CHECK(del(Dot, "알림 지워", "", {"약"}) == Gone && del(Dot, "알림 삭제", "", {"약", "회의"}) == Asks);  // 모델 없이 알아듣는 말
        CHECK(del(Dot, "취소 알림 지워", "", {"약"}) == Asks && del(Dot, "취소 알림 지워", "취소", {"취소"}) == Gone);  // 지우는 말과 같은 이름
        {  // 여러 단계: 시작 전에 다른 이유로 승인했어도 지우기 앞에서 묻는다
            App a({}, now); std::string why; CHECK(a.ctx.reminders.add(now + 600, 0, "약", "x", why));
            a.model.plan = "remind.delete|\nremind.list|";
            CHECK(has(a.say(".회의 알림 지우고 알림 목록 보여 줘").taskJson, "약") && a.ctx.reminders.list().size() == 1);
            CHECK(a.ctx.tasks.approve(a.ctx.tasks.list().back().id, 0).status == pc::Status::Succeeded && a.ctx.reminders.list().empty());
        }
        for (const char* in : {".알림 맞춰 줘", ".약 알림", ".취소 알림 맞춰 줘"}) {  // 여러 단계에서도 지우라는 말이 없으면 묻는다
            App a({}, now); std::string why; CHECK(a.ctx.reminders.add(now + 600, 0, "약", "x", why));
            a.model.plan = "remind.delete|\nremind.list|";
            CHECK(has(a.say(in).taskJson, "약") && a.ctx.reminders.list().size() == 1);
        }
    }
    // ---- 시각으로 가리켜 지우기: 24시간꼴, "세 시 반", 날짜가 섞여도 목록의 때와 맞춘다. 못 찾으면 못 지웠다고 말한다 ----
    {
        enum { Gone, Asks, None };
        auto del = [&](const char* in, const char* target) {  // 12/15 오후 3:06 물, 12/16 오전 11:06 회의, 12/16 오후 3:30 약
            App a({}, now); std::string why;
            CHECK(a.ctx.reminders.add(at(2026, 12, 15, 15, 6), 0, "물 마시기", "x", why) && a.ctx.reminders.add(at(2026, 12, 16, 11, 6), 0, "회의", "x", why) && a.ctx.reminders.add(at(2026, 12, 16, 15, 30), 0, "약", "x", why));
            a.model.text = std::string("응, 지울게.\n[task:remind.delete] ") + target;
            const ChatResult r = a.say(in);
            const auto left = a.ctx.reminders.list();
            if (left.size() == 2) return std::pair<int, std::string>(Gone, r.notice);
            CHECK(left.size() == 3);
            return std::pair<int, std::string>(r.taskJson.empty() ? None : Asks, r.taskJson.empty() ? r.text : r.taskJson);
        };
        for (const char* target : {"15:06", "오후 3:06", "pm 3:06", "오후 3시 6분", "3:06"})
            for (const char* in : {"15:06 알림 지워 줘", "오후 3시 6분 알림 지워 줘", "15시 6분에 맞춘 알림 지워 줘", "오후 3:06 알림 취소해 줘"}) { const auto r = del(in, target); CHECK(r.first == Gone && has(r.second, "물 마시기")); }
        for (const char* target : {"오늘 15:06", "12/15 15:06", "2026-12-15 15:06", "15:06 > 물 마시기"}) { const auto r = del("15:06 알림 지워 줘", target); CHECK(r.first == Asks && has(r.second, "물 마시기") && !has(r.second, "회의")); }  // 찾기는 하고, 말에 없는 날이나 이름을 붙였으면 묻는다
        CHECK(has(del("오후 세 시 반 알림 지워 줘", "15:30").second, "약") && del("오후 세 시 반 알림 지워 줘", "내일 오후 3:30").first == Asks);
        CHECK(del("내일 오전 11시 6분 알림 지워 줘", "내일 11:06").first == Asks);  // 날짜를 말하면 전처럼 지울 알림을 보이고 묻는다
        CHECK(del("1시 6분 알림 지워 줘", "1:06").first == None);                  // "11:06"의 일부가 아니다
        CHECK(del("15:06 알림 지워 줘", "15:30").first == Asks);                   // 모델이 다른 시각을 골랐다
        for (const char* target : {"15:07", "오전 3:06", "내일 15:06", "12/16 15:06", "회의 15:06"}) {
            const auto r = del("15:07 알림 지워 줘", target);
            CHECK(r.first == None && r.second.find("응, 지울게.") == 0 && has(r.second, "알림을 못 지웠어. 그런 알림을 찾지 못했어"));  // 지우겠다고 한 말을 그대로 두지 않는다
        }
        App b({}, now); std::string why; CHECK(b.ctx.reminders.add(at(2026, 12, 16, 9), 0, "3시 회의", "x", why));  // 이름에 시각이 든 알림은 전처럼
        b.model.plan = "remind.delete|3시 회의"; CHECK(b.say(".3시 회의 알림 지워").ok && b.ctx.reminders.list().empty());
    }
    // ---- 오늘 그 시각이 이미 지나 다음 날로 넘어간 알림은 그렇다고 말한다 ----
    {
        auto set = [&](long long t, const char* plan, const char* in) { App a({}, t); a.model.plan = std::string("remind.add|") + plan; return a.say(in).text; };
        const long long just = at(2026, 12, 15, 15, 6, 4);
        CHECK(set(just, "15:06 > 물", ".15:06에 물 알려줘") == "오늘은 이미 지난 시각이라 내일 알려줄게. 12월 16일(수) 오후 3:06이야.");
        CHECK(has(set(just, "d+0 pm 3:06 > 물", ".오늘 오후 3시 6분에 물 알려줘"), "이미 지난 시각이라 내일") && has(set(just, "d+0 pm 3:06 > 물", ".오늘 오후 3시 6분에 물 마셨는지 물어봐 줘"), "이미 지난 시각이라 내일") && has(set(just, "3:06 > 물", ".3시 6분에 물 알려줘"), "내일 알려줄게. 12월 16일(수) 오전 3:06"));
        for (const auto& [plan, in] : {std::pair<const char*, const char*>{"3:07 > 물", ".3시 7분에 물 알려줘"}, {"d+1 pm 3:06 > 물", ".내일 오후 3시 6분에 물 알려줘"}, {"daily pm 3:06 > 물", ".매일 오후 3시 6분에 물 알려줘"}, {"+1440 > 물", ".1440분 뒤에 물 알려줘"}, {"12/16 pm 3:06 > 물", ".12/16 오후 3시 6분에 물 알려줘"}})
            CHECK(!has(set(just, plan, in), "이미 지난") && has(set(just, plan, in), "알려줄게"));
    }
    // ---- 놓친 알림: 10분까지는 울리고, 더 늦으면 켰을 때 모아서 한 번 ----
    {
        fs::remove(file, ec);
        std::string why;
        { App a(file, now); CHECK(a.ctx.reminders.add(now + 60, 0, "물", "水", why) && a.ctx.reminders.add(now + 120, 0, "차", "お茶", why) && a.ctx.reminders.add(at(2026, 12, 16, 9), kDaily, "약", "薬", why)); }
        App late(file, now + 60 + kLateSec, true);
        const Ringing r = late.ring();
        CHECK(r.ring.size() == 2 && r.missed.empty() && r.ring[0].text == "스즈네: 알림이야. 물" && r.ring[1].speech == "お知らせです。お茶");  // 정확히 10분은 울린다. 여럿은 시각 순서로
        fs::remove(file, ec);
        { App a(file, now); CHECK(a.ctx.reminders.add(now + 60, 0, "물", "水", why) && a.ctx.reminders.add(now + 120, 0, "차", "お茶", why) && a.ctx.reminders.add(at(2026, 12, 16, 9), kDaily, "약", "薬", why)); }
        App b(file, at(2026, 12, 19, 12), true);  // 나흘 꺼져 있었다. 매일 알림은 네 번 놓쳤다
        const Ringing m = b.ring();
        CHECK(m.ring.empty() && has(m.missed, "놓친 알림 3개") && has(m.missed, "12월 15일(화) 오후 2:31 · 물") && has(m.missed, "12월 19일(토) 오전 9:00 · 약"));
        CHECK(b.ctx.reminders.list().size() == 1 && b.ctx.reminders.list()[0].due == at(2026, 12, 20, 9));  // 다음 회차로
        CHECK(b.ring().missed.empty());
        { App c(file, b.now + 5); CHECK(c.ring().missed.empty()); }  // 다시 켜도 또 알리지 않는다
        b.now = at(2026, 12, 20, 9, 0, 3);  // 반복의 다음 회차
        const Ringing n = b.ring();
        CHECK(n.ring.size() == 1 && n.ring[0].due == at(2026, 12, 20, 9) && n.ring[0].speech == "お知らせです。薬" && b.ctx.reminders.list()[0].due == at(2026, 12, 21, 9));
        CHECK(late.model.calls == 0 && b.model.calls == 0);  // 놓친 알림·반복 다음 회차에서도 모델 호출 0
        // 평일·매주도 울린 뒤 다음 회차로
        b.now = at(2026, 12, 18, 7);
        App d({}, at(2026, 12, 18, 7));
        CHECK(d.ctx.reminders.add(at(2026, 12, 18, 8), kWeekdays, "출근", "", why) && d.ctx.reminders.add(at(2026, 12, 21, 10), 1, "회의", "", why));
        d.now = at(2026, 12, 18, 8, 0, 4); CHECK(d.ring().ring.size() == 1 && d.ctx.reminders.list()[0].due == at(2026, 12, 21, 8));
        d.now = at(2026, 12, 21, 10, 0, 1);
        const Ringing e = d.ring();
        CHECK(e.ring.size() == 1 && e.ring[0].text == "스즈네: 알림이야. 회의" && has(e.missed, "놓친 알림 1개") && has(e.missed, "출근"));
        CHECK(d.ctx.reminders.list().size() == 2 && d.ctx.reminders.list()[0].due == at(2026, 12, 22, 8) && d.ctx.reminders.list()[1].due == at(2026, 12, 28, 10));
    }
    // ---- 같은 시각 둘은 함께 나와 차례로 말한다(화면이 순서대로 재생). 전체 화면·더빙 끔·일본어 없음이면 글로만 ----
    {
        std::string why; App a({}, now, true);
        for (const char* t : {"하나", "둘"}) CHECK(a.ctx.reminders.add(now + 60, 0, t, "ja", why));
        a.now = now + 62; const Ringing r = a.ring();
        CHECK(r.ring.size() == 2 && has(r.ring[0].text, "하나") && has(r.ring[1].text, "둘") && !r.ring[0].speech.empty() && !r.ring[1].speech.empty());
        CHECK(a.ctx.reminders.add(a.now, 0, "셋", "ja", why)); CHECK(a.ring(true).ring.at(0).speech.empty());
        CHECK(a.ctx.reminders.add(a.now, 0, "넷", "", why)); CHECK(a.ring().ring.at(0).speech.empty());
        a.ctx.dub.on = false; CHECK(a.ctx.reminders.add(a.now, 0, "다섯", "ja", why)); CHECK(a.ring().ring.at(0).speech.empty());
        CHECK(a.model.calls == 0);
    }
    // ---- 번역은 만들 때만: 더빙이 켜져 있고 모델이 일본어를 주지 않았을 때 한 번 ----
    {
        App a({}, now, true);
        a.model.plan = "remind.add|+10 > 회의";
        CHECK(a.say(".10분 뒤에 회의 알려줘").ok && a.model.calls == 2 && a.model.translates == 1 && a.ctx.reminders.list()[0].ja == "会議です");
        a.model.plan = "remind.add|+10 > 회의 > 会議";
        CHECK(a.say(".10분 뒤에 회의 알려줘").ok && a.model.calls == 3 && a.model.translates == 1);  // 이미 받았다
        a.model.plan = "remind.add|+10 > 회의"; a.model.ja = "회의です";  // 쓸 수 없는 번역이면 글로만 알린다
        CHECK(a.say(".10분 뒤에 회의 알려줘").ok && a.model.translates == 2 && a.ctx.reminders.list()[2].ja.empty());
        a.ctx.dub.on = false;
        CHECK(a.say(".10분 뒤에 회의 알려줘").ok && a.model.translates == 2);  // 더빙 끔: 번역 호출 없음
        const int before = a.model.calls; a.now = now + 601; CHECK(a.ring().ring.size() == 4 && a.model.calls == before);
    }
    // ---- 맞춘 알림 고치기(#175 바퀴 2). 모델은 새 알림으로 적는다. 늘 옛것과 새것을 보이고 묻고, 둘 다 남기지 않는다 ----
    {
        enum { Dot, Chat, Pair };  // Pair: 지우고 새로 만들기로 적었다
        struct Old { const char* text; long long due; unsigned repeat; };
        const long long d = at(2026, 12, 15, 0), t9 = d + 21 * 3600;
        const auto put9 = [&](App& a, std::vector<Old> v, bool made) { std::string why; unsigned id = 0; for (const Old& o : v) CHECK((id = a.ctx.reminders.add(o.due, o.repeat, o.text, "x", why)) != 0); if (made) a.ctx.reminders.made(id, now - 60); };
        const auto ask = [&](App& a, int way, const std::string& in, const std::string& w) {
            const Spec s = splitSpec(w); const std::string line = "[remind:" + s.when + "] " + s.text + " | " + (s.ja.empty() ? "x" : s.ja);
            a.model.plan = (way == Pair ? "remind.delete|\n" : "") + ("remind.add|" + w); a.model.text = "응, 바꿀게.\n" + line + (way == Pair ? "\n[task:remind.delete] " : ""); return a.say((way == Chat ? "" : ".") + in);
        };
        struct Good { const char *in, *w; std::vector<Old> old; bool made; const char* text; long long due; unsigned repeat; };
        for (const int way : {Dot, Chat, Pair}) for (const Good& g : {
                Good{"아 그거 9시 40분으로 바꿔 줘", "21:40 > 창문 닫기", {{"창문 닫기", t9, 0}}, true, "창문 닫기", t9 + 2400, 0},  // 모델이 짐작한 오전·오후는 옛 시각에 가까운 쪽으로
                Good{"창문 알림 9시 40분으로 미뤄 줄래?", "9:40 > 창문", {{"창문 닫기", t9, 0}, {"물 끓이기", t9 + 600, 0}}, true, "창문 닫기", t9 + 2400, 0}, Good{"그 알림 10분만 늦춰 줘", "+10 > 알림", {{"창문 닫기", t9, 0}}, true, "창문 닫기", t9 + 600, 0},
                Good{"창문 말고 가습기 끄라고 해 줘", "+5 > 가습기 끄기 > 加湿器を消す", {{"창문 닫기", now + 300, 0}}, true, "가습기 끄기", now + 300, 0}, Good{"그거 가습기 끄기로 바꿔 줘", "21:00 > 가습기 끄기 > 加湿器を消す", {{"창문 닫기", t9, 0}}, true, "가습기 끄기", t9, 0},
                Good{"9시 말고 10시에 창문 닫으라고 알려 줘", "22:00 > 창문 닫기", {{"창문 닫기", t9, 0}}, false, "창문 닫기", t9 + 3600, 0}, Good{"9시 알림을 저녁 8시로 바꿔 줘", "pm 8:00 > 알림", {{"창문 닫기", t9, 0}, {"물 끓이기", t9 + 600, 0}}, false, "창문 닫기", t9 - 3600, 0},
                Good{"물 끓이기 알림 시간 8시 반으로 수정해 주세요", "8:30 > 물 끓이기", {{"창문 닫기", t9, 0}, {"물 끓이기", t9, kDaily}}, true, "물 끓이기", t9 - 1800, kDaily}, Good{"아니 9시 40분으로 해 줘", "9:40 > 창문 닫기", {{"창문 닫기", t9, 0}}, true, "창문 닫기", t9 + 2400, 0},
                Good{"내일 창문 알림 밤 8시로 옮겨 줘", "pm 8:00 > 창문 닫기", {{"창문 닫기", t9 + kDay, 0}}, false, "창문 닫기", t9 + kDay - 3600, 0}}) {
            App a({}, now); put9(a, g.old, g.made); ChatResult r = ask(a, way, g.in, g.w); const std::vector<Alarm> was = a.ctx.reminders.list();
            CHECK(was.size() == g.old.size()); if (r.taskJson.empty() || !has(r.taskJson, " → ")) { std::printf("알림 고치기 %d: %s → %s %s\n", way, g.in, r.text.c_str(), r.notice.c_str()); ++failures; continue; }
            const pc::Task card = a.ctx.tasks.list().back(); CHECK(card.choices.size() == 1);
            r = afterApproval(a.model, a.ctx, a.ctx.tasks.approve(card.id, 0)); const std::vector<Alarm> v = a.ctx.reminders.list();
            const bool good = v.size() == g.old.size() && std::count_if(v.begin(), v.end(), [&](const Alarm& x) { return x.text == g.text && x.due == g.due && x.repeat == g.repeat; }) == 1 && has(r.text, "알림을 바꿨어. ");
            if (!good) { std::printf("알림 고치기 %d: %s → %s | %s\n", way, g.in, card.choices[0].label.c_str(), r.text.c_str()); ++failures; }
        }
        for (const int way : {Dot, Chat}) {
            { App a({}, now); put9(a, {{"창문 닫기", t9, 0}, {"물 끓이기", t9, 0}}, false); const ChatResult r = ask(a, way, "알림 10시로 바꿔 줘", "10:00 > 알림"); CHECK(!r.taskJson.empty() && has(r.taskJson, "창문") && has(r.taskJson, "물 끓이기"));  // 어느 알림인지 모르면 고른다
                const ChatResult e = afterApproval(a.model, a.ctx, a.ctx.tasks.approve(a.ctx.tasks.list().back().id, 1)); const std::vector<Alarm> v = a.ctx.reminders.list(); CHECK(has(e.text, "오후 10:00") && v.size() == 2 && v[0].due == t9 && v[1].due == t9 + 3600); }
            { App a({}, now); put9(a, {{"창문 닫기", t9, 0}}, true); const ChatResult r = ask(a, way, "그거 9시 40분으로 바꿔 줘", "21:40 > 창문 닫기"); CHECK(!r.taskJson.empty());  // 취소하면 그대로다. 다음 말이 오면 만료된다
                CHECK(afterApproval(a.model, a.ctx, a.ctx.tasks.cancel(a.ctx.tasks.list().back().id)).text == "알겠어, 알림은 그대로 뒀어." && a.ctx.reminders.list().size() == 1 && a.ctx.reminders.list()[0].due == t9); }
            { App a({}, now); std::string why; put9(a, {{"창문 닫기", t9, 0}}, true); ask(a, way, "그거 9시 40분으로 바꿔 줘", "21:40 > 창문 닫기"); const long long id = a.ctx.tasks.list().back().id; CHECK(a.ctx.reminders.remove(1, why));  // 묻는 사이에 사라졌다
                CHECK(has(afterApproval(a.model, a.ctx, a.ctx.tasks.approve(id, 0)).text, "바꾸지 못했어") && a.ctx.reminders.list().empty()); }
            struct Bad { const char *in, *w; std::vector<Old> old; };  // 바꾸지도 새로 만들지도 않는다
            for (const Bad& b : {Bad{"세탁기 알림 10시로 바꿔 줘", "22:00 > 세탁기", {{"창문 닫기", t9, 0}}}, Bad{"세탁기 확인 10시로 바꿔 줘", "22:00 > 세탁기 확인", {{"창문 닫기", t9, 0}}}, Bad{"7시 알림 10시로 바꿔 줘", "22:00 > 알림", {{"창문 닫기", t9, 0}}},
                    Bad{"창문 알림 내일만 10시로 바꿔 줘", "d+1 22:00 > 창문 닫기", {{"창문 닫기", t9, kDaily}}}, Bad{"창문 알림 9시로 바꿔 줘", "21:00 > 창문 닫기", {{"창문 닫기", t9, 0}}}}) {
                App a({}, now); put9(a, b.old, true); const ChatResult r = ask(a, way, b.in, b.w); const std::vector<Alarm> v = a.ctx.reminders.list();
                if (!r.taskJson.empty() || v.size() != b.old.size() || v[0].due != t9 || v[0].repeat != b.old[0].repeat || r.text.size() < 40) { std::printf("바꾸지 않을 알림 %d: %s → %s %s\n", way, b.in, r.text.c_str(), r.taskJson.c_str()); ++failures; }
            }
            // 고치라는 말이 아니면 전과 같다: 새로 만든다
            for (const auto& [in, w] : std::vector<std::pair<const char*, const char*>>{{"밤 10시에 비밀번호 바꾸라고 알려 줘", "pm 10:00 > 비밀번호 바꾸기"}, {"7시 말고 8시에 산책 가라고 알려 줘", "20:00 > 산책"},
                    {"밤 10시에도 창문 닫으라고 알려 줘", "pm 10:00 > 창문 닫기"}, {"밤 10시에 필터 바꿔야 한다고 알려 줘", "pm 10:00 > 필터 바꾸기"}, {"커피 말고 물 마시라고 밤 10시에 알려 줘", "pm 10:00 > 물 마시기"}}) {
                App a({}, now); put9(a, {{"창문 닫기", t9, 0}}, true); const ChatResult r = ask(a, way, in, w); if (!r.taskJson.empty() || a.ctx.reminders.list().size() != 2) { std::printf("새 알림 %d: %s → %s %s\n", way, in, r.text.c_str(), r.taskJson.c_str()); ++failures; }
            }
            { App a({}, now); put9(a, {{"창문 닫기", t9, 0}}, true); CHECK(!has(ask(a, way, "잊지 말고 밤 10시에 약 먹으라고 알려 줘", "pm 10:00 > 약 먹기").taskJson, " → ")); }  // 묻더라도 새로 만들지를 묻는다
            { App a({}, now); const ChatResult r = ask(a, way, "그거 밤 10시로 바꿔 줘", "pm 10:00 > 창문 닫기"); CHECK(!has(r.taskJson, " → ")); }  // 맞춘 알림이 없으면 전과 같다
        }
        // 날이나 되풀이만 말했으면 시각은 그대로다. 모델이 지어 적은 시각도, 빠뜨린 시각도 쓰지 않는다
        struct Day { const char *in, *day; long long due; unsigned repeat; };
        for (const int way : {Dot, Chat, Pair}) for (const Day& g : {Day{"내일로 미뤄 줘", "d+1", t9 + kDay, 0}, Day{"창문 알림 토요일로 옮겨 줘", "토", t9 + 4 * kDay, 0}, Day{"9시 알림 모레로 바꿔 줘", "d+2", t9 + 2 * kDay, 0}, Day{"9시로 맞춘 알림 내일로 바꿔 줘", "d+1", t9 + kDay, 0}, Day{"그거 이틀만 늦춰 줄래?", "d+2", t9 + 2 * kDay, 0},
                Day{"그 알림 매일로 바꿔 줘", "daily", t9, kDaily}, Day{"오늘 말고 내일로 바꿔 줘", "d+1", t9 + kDay, 0}, Day{"아니 내일로 해 줘", "d+1", t9 + kDay, 0}, Day{"시간 말고 날짜만 내일로 바꿔 줘", "d+1", t9 + kDay, 0}})
            for (const std::string w : {g.day + std::string(" 7:00"), g.day + std::string(" 21:00"), std::string(g.day), std::string("3:15"), std::string()}) {
                App a({}, now); put9(a, {{"창문 닫기", t9, 0}}, true); ask(a, way, g.in, w + " > 창문 닫기"); const std::vector<pc::Task> all = a.ctx.tasks.list(); if (!all.empty() && all.back().status == pc::Status::Pending) afterApproval(a.model, a.ctx, a.ctx.tasks.approve(all.back().id, 0));
                const std::vector<Alarm> v = a.ctx.reminders.list(); if (v.size() != 1 || v[0].due != g.due || v[0].repeat != g.repeat) { std::printf("날만 바꾸기 %d: %s [%s] → %s\n", way, g.in, w.c_str(), v.empty() ? "" : whenLabel(v[0], now).c_str()); ++failures; }
            }
        for (const Day& g : {Day{"내일 7시로 바꿔 줘", "d+1 am 7:00", d + kDay + 7 * 3600, 0}, Day{"내일 아침으로 미뤄 줘", "d+1 am 8:00", d + kDay + 8 * 3600, 0}, Day{"내일 아홉 시 반으로 바꿔 줘", "d+1 am 9:30", d + kDay + 9 * 3600 + 1800, 0}, Day{"30분 미뤄 줘", "+30", t9 + 1800, 0}, Day{"오늘 밤 11시로 미뤄 줘", "d+0 pm 11:00", t9 + 7200, 0}}) {  // 시각을 말했으면 전과 같다
            App a({}, now); put9(a, {{"창문 닫기", t9, 0}}, true); ask(a, Chat, g.in, std::string(g.day) + " > 창문 닫기"); afterApproval(a.model, a.ctx, a.ctx.tasks.approve(a.ctx.tasks.list().back().id, 0)); CHECK(a.ctx.reminders.list().size() == 1 && a.ctx.reminders.list()[0].due == g.due);
        }
        for (const char* w : {"9:00", "", "d+0 9:00"}) { App a({}, at(2026, 12, 15, 22)); std::string why; a.ctx.reminders.add(t9 + kDay, 0, "창문 닫기", "x", why); CHECK(ask(a, Chat, "창문 알림 오늘로 당겨 줘", std::string(w) + " > 창문 닫기").taskJson.empty() && a.ctx.reminders.list()[0].due == t9 + kDay); }  // 오늘 그 시각은 지났다
        { App a({}, now); put9(a, {{"창문 닫기", t9, 0}}, true); const std::string card = ask(a, Chat, "내일로 미뤄 줘", "d+1 7:00 > 창문 닫기").taskJson; CHECK(has(card, " → ") && has(card, "창문 닫기\"]") && !has(card, " — ")); }  // 칸에 후보 번호를 보이지 않는다
        { App a({}, now); a.model.plan = "remind.add|21:00 > 창문 닫기"; a.say(".밤 9시에 창문 닫으라고 알려 줘"); CHECK(a.ctx.reminders.list().size() == 1); a.now += 60; CHECK(has(ask(a, Chat, "아 그거 9시 40분으로 바꿔 줘", "21:40 > 창문 닫기").taskJson, "오후 9:40")); }  // 방금 말로 맞춘 것
        { App a({}, now); std::string why; CHECK(a.ctx.reminders.add(t9, kDaily, "약", "x", why, true)); CHECK(!ask(a, Dot, "약 알림 10시로 바꿔 줘", "22:00 > 약").taskJson.empty()); afterApproval(a.model, a.ctx, a.ctx.tasks.approve(a.ctx.tasks.list().back().id, 0)); const Alarm x = a.ctx.reminders.list().at(0); CHECK(x.check && x.repeat == kDaily && x.due == t9 + 3600); }  // 했는지 묻기는 그대로
        for (const char* in : {"바꿔줘", "11시로바꿔줄래?", "변경해주세요", "바꿔줘고마워", "미뤄", "수정해줄수있어?", "바꿔서알려줘"}) CHECK(changeEnd(in));
        for (const char* in : {"바꾸라고알려줘", "바꿔먹으라고해줘", "바꿨어", "고쳤는지물어봐줘", "옮겨놓은거3시에알려줘", "바꿔야한다고말해줘", "알려줘"}) CHECK(!changeEnd(in));
    }
    // ---- 100개 상한, 망가진 파일, 저장 실패 ----
    {
        fs::remove(file, ec);
        App a(file, now); std::string why;
        for (size_t i = 0; i < kMaxAlarms; ++i) CHECK(a.ctx.reminders.add(now + 3600 + static_cast<long long>(i), 0, "x", "", why));
        CHECK(!a.ctx.reminders.add(now + 60, 0, "넘침", "", why) && has(why, "알림은 100개까지야"));
        a.model.plan = "remind.add|+10 > 회의";
        CHECK(has(a.say(".10분 뒤에 회의 알려줘").text, "알림은 100개까지야") && a.ctx.reminders.list().size() == kMaxAlarms);

        put(file, "망가진 파일");
        App b(file, now);
        CHECK(has(b.say("/alarm").text, "읽지 못했어") && !b.ctx.reminders.add(now + 60, 0, "x", "", why) && b.ring().ring.empty() && bytes(file) == "망가진 파일");  // 덮어쓰지 않는다

        // 저장하지 못하면 맞췄다고 하지 않고, 울린 알림을 되풀이하지 않는다
        const fs::path blocked = dir / L"폴더가아님"; put(blocked, "x");
        App c(blocked / L"alarms.dat", now);
        CHECK(!c.ctx.reminders.add(now + 60, 0, "x", "", why) && !why.empty());
        fs::remove(file, ec);
        App d(file, now); CHECK(d.ctx.reminders.add(now + 60, 0, "한 번", "", why));
        SetFileAttributesW(file.c_str(), FILE_ATTRIBUTE_READONLY);
        d.now = now + 61; const size_t first = d.ring().ring.size(), second = d.ring().ring.size();
        SetFileAttributesW(file.c_str(), FILE_ATTRIBUTE_NORMAL);
        CHECK(first == 1 && second == 0);
        App e({}, now); e.ctx.reminders.disable(); CHECK(has(e.say("/alarm").text, "저장 위치"));
        CHECK(!parseAlarms("suzune-alarms 1\nnext 2\n1\t5\t0\tx\n", *std::make_unique<std::vector<Alarm>>(), *std::make_unique<unsigned>()));  // 칸이 모자란 줄
    }
    {   // 물은 것만 답한다(#175 바퀴 3): 다음 것, 오늘 남은 것, 나머지는 전부
        for (const char* q : {"다음 알림 언제야", "제일 먼저 울리는 게 뭐야", "알람 울리려면 얼마나 남았어", "다음엔 뭘 알려 줘?"}) CHECK(listKind(q) == "다음");
        for (const char* q : {"오늘 남은 알림 있어?", "자정까지 알림 뭐 있어"}) CHECK(listKind(q) == "오늘");
        for (const char* q : {"알림 다 보여 줘", "맞춘 알람 목록", "다음 주 알림 보여 줘"}) CHECK(listKind(q).empty());
        for (const char* q : {"치과 예약 알림 언제 울려?", "화분 물 주기 알람은 몇 시에 울려", "우유 사기 알림까지 얼마나 남았어", "오늘 것만 빼고 알림 보여 줘", "오늘 말고 다른 날 알림 있어?", "오늘하고 모레 알림 알려 줘", "오늘부터 토요일까지 알림 뭐 있어", "오늘 건 됐고 그 뒤에 있는 알림 알려 줘", "오늘 세탁소 알림 있었나?"}) CHECK(listKind(q).empty());  // 이름을 말한 물음, 오늘을 뺀 말, 다른 날을 함께 말한 말은 전부 보인다
        std::string bad; App a({}, now); const auto run = [&](const char* q) { const pc::Task t = a.ctx.tasks.propose("remind.list", "", q, false, false); return t.why + "\n" + t.say; };
        CHECK(has(run("다음 알림 언제야?"), "맞춘 알림이 없어"));
        CHECK(a.ctx.reminders.add(now + 90 * 60, 0, "빨래", "", bad) && a.ctx.reminders.add(now + 3 * kDay, 0, "병원", "", bad));
        CHECK(has(run("다음 알림 언제야?"), "빨래") && has(run("다음 알림 언제야?"), "에 울려. 1시간 30분 남았어.") && !has(run("다음 알림 언제야?"), "병원") && has(run("알림 다 보여 줘"), "병원"));
        CHECK(has(a.ctx.tasks.propose("remind.list", "", "다음 알림까지 얼마 남았어?", false, false).why, "다음 알림까지 1시간 30분"));  // 모델이 제 글을 쓰면 이것만 보인다
    }
    fs::remove_all(dir.parent_path(), ec);
    if (failures) { std::printf("%d failure(s)\n", failures); return 1; }
    std::printf("alarm_tests ok\n");
    return 0;
}
