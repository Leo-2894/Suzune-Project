// 매일 할 일 챙기기(Issue #139 §4-3, A2-03). 흉내 낸 시계와 임시 폴더만 쓴다. 모델·소리·창 없음, 실제 사용자 폴더의 알림 파일을 건드리지 않는다. 할 일은 모두 지어낸 것이다.
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iterator>
#include "../src/commands.hpp"

static int failures = 0;
#define CHECK(c) do { if (!(c)) { std::printf("FAIL chore_tests.cpp:%d %s\n", __LINE__, #c); ++failures; } } while (0)
static bool has(const std::string& s, const std::string& w) { return s.find(w) != std::string::npos; }
namespace fs = std::filesystem;
using namespace alarms;

struct Model : ChatProvider {  // 모든 호출을 센다
    std::string text = "응.", plan; int calls = 0; std::vector<std::string> context;
    ChatResult reply(const std::string&) override { ++calls; ChatResult r{true, text}; splitMemory(r); return r; }
    ChatResult translate(const std::string&) override { ++calls; return {true, "x"}; }
    ChatResult decide(const std::string&, const std::string&) override { ++calls; return {true, plan}; }
    void addContext(const std::string& u, const std::string& a) override { context.push_back(u + "/" + a); }
    void noteContext(const std::string& a) override { context.push_back(a); }
};
struct SilentSynth : Synth {
    std::string unavailable() override { return {}; }
    SynthResult synthesize(const std::string&, const std::function<bool()>&) override { return {}; }
};
static long long at(int d, int h, int mi = 0, int s = 0) { return dayOf(2026, 12, d) * kDay + h * 3600LL + mi * 60 + s; }  // 2026년 12월

struct App {  // 앱 한 번의 실행. 같은 파일로 다시 만들면 다시 시작한 것과 같다
    long long now; CommandContext ctx; Model model;
    App(const fs::path& file, long long t, bool dub = false) : now(t) {
        if (!file.empty()) ctx.reminders.useFile(file);
        ctx.clock = [this] { return proactive::Clock{now, static_cast<int>(now % kDay)}; };
        ctx.info.persona = "스즈네"; ctx.dub.on = dub; ctx.dub.synth = std::make_shared<SilentSynth>();
        ctx.tasks.use(alarmExecutor(ctx, nullptr, model));
    }
    ChatResult say(const std::string& in, bool voice = false) { VoiceNote v; v.on = voice; return handleInput(model, ctx, in, v); }
    Ringing ring(bool fullscreen = false) { proactive::Env e; e.now = now; e.secOfDay = static_cast<int>(now % kDay); e.fullscreen = fullscreen; return ringAlarms(ctx, e, true); }
    unsigned chore(long long due, const std::string& text, unsigned repeat = kDaily) { std::string why; const unsigned id = ctx.reminders.add(due, repeat, text, "薬を飲む", why, true); CHECK(id); return id; }
    std::vector<long long> asks(long long until, int step = 5) {  // until 까지 5초마다 물어 할 일을 물은 시각. 놓친 것이 나오면 음수로 적는다
        std::vector<long long> v;
        for (; now <= until; now += step) { const Ringing r = ring(); for (const auto& x : r.ring) if (x.chore.id) v.push_back(now); if (!r.missed.empty()) v.push_back(-now); }
        return v;
    }
    Pressed press(const char* verb, unsigned id, long long occ) { return pressChore(model, ctx, std::string(verb) + " " + std::to_string(id) + " " + std::to_string(occ)); }
    int state(unsigned id) { for (const auto& x : ctx.reminders.today(now)) if (x.id == id) return x.state; return -1; }
};
static bool about(long long a, long long b) { return a >= b && a <= b + 10; }

static void words() {
    // "챙겨 줘", "했는지 물어봐 줘"만 할 일이다. "알려 줘"는 알림 그대로다
    auto when = [](const char* w, const char* in) { return splitSpec(fixWords(std::string(w) + " > 약 먹기", in)).when; };
    for (const char* in : {"매일 밤 10시에 약 먹었는지 챙겨 줘", "매일 밤 10시에 약 먹었는지 물어봐 줘", "매일 밤 10시에 약 먹었냐고 물어봐 줄래?", "매일 밤 10시에 약 먹었는지 확인해 줘", "매일 밤 10시에 약 먹었는지 꼭 체크해 줘", "매일 밤 10시 약 챙겨"})
        CHECK(when("daily pm 10:00", in) == "daily pm 10:00 check");
    for (const char* in : {"매일 밤 10시에 약 먹으라고 알려 줘", "매일 밤 10시에 약 먹었는지 알려 줘", "매일 밤 10시에 우산 챙기라고 알려 줘", "매일 밤 10시에 강아지 밥 챙겨 줘야 한다고 알려 줘", "매일 밤 10시에 우산 챙겨 가라고 알려 줘", "매일 밤 10시에 회의 있는지 물어봐 줘", "매일 밤 10시에 메일 확인해 달라고 알려 줘"})
        CHECK(when("daily pm 10:00 check", in) == "daily pm 10:00");  // 모델이 붙인 표시는 믿지 않는다
    // 시각이 둘이면 챙기는 말은 그 앞의 시각에만
    const char* two = "매일 밤 10시에 약 챙겨 주고 매일 밤 11시에 자라고 알려 줘";
    CHECK(when("daily pm 10:00", "매일 밤 10시에 약 챙겨 줘, 밤 11시에 자라고 알려 줘") == "daily pm 10:00 check" && when("daily pm 11:00", "매일 밤 10시에 약 챙겨 줘, 밤 11시에 자라고 알려 줘") == "daily pm 11:00");
    // PR #148 R1-2: 이어 말한 시각은 모두 할 일이다
    for (const char* in : {"매일 아침 8시랑 밤 10시에 약 먹었는지 챙겨 줘", "매일 아침 8시하고 밤 10시에 약 먹었는지 챙겨 줘", "매일 아침 8시와 밤 10시에 약 챙겨 줘", "매일 아침 8시, 밤 10시에 약 먹었는지 물어봐 줘", "매일 아침 8시에, 그리고 밤 10시에 약 챙겨 줘", "매일 아침 여덟 시랑 밤 열 시에 약 챙겨 줘", "매일 아침 8:00, 밤 10:00에 약 챙겨 줘", "약 먹었는지 챙겨 줘, 매일 아침 8시랑 밤 10시에",
                           "매일 아침 8시에 약 먹었는지, 밤 10시에 일기 썼는지 물어봐 줘"}) CHECK(when("daily am 8:00", in) == "daily am 8:00 check" && when("daily pm 10:00", in) == "daily pm 10:00 check");
    { const char* in = "매일 아침 8시 30분, 낮 1시랑 밤 10시에 약 챙겨 줘"; CHECK(when("daily am 8:30", in) == "daily am 8:30 check" && when("daily pm 1:00", in) == "daily pm 1:00 check" && when("daily pm 10:00", in) == "daily pm 10:00 check"); }
    { const char* in = "매일 밤 10시에 약 챙겨 주고 11시에 자라고 알려 줘"; CHECK(when("daily pm 10:00", in) == "daily pm 10:00 check" && when("daily pm 11:00", in) == "daily pm 11:00"); }
    { const char* in = "매일 아침 8시에 일어나라고 알려 주고 밤 10시에 약 챙겨 줘"; CHECK(when("daily am 8:00", in) == "daily am 8:00" && when("daily pm 10:00", in) == "daily pm 10:00 check"); }
    CHECK(when("daily pm 11:00", two) == "daily pm 11:00" && when("daily pm 10:00", two) == "daily pm 10:00 check");
    CHECK(when("+30", "30분 뒤에 빨래 널었는지 물어봐 줘") == "+30 check" && parseWhen("+30 check").check && parseWhen("+30 check").plus == 1800);
    CHECK(chores::plain("약 먹었는지 확인") == "약 먹었는지" && chores::plain("약 챙기기") == "약" && chores::question("약 먹었는지") == "약 먹었어?" && chores::question("약 먹기") == "약 먹기, 했어?");

    // 했다는 말: 문장 전체가 그 할 일을 했다는 말일 때만
    auto done = [](const char* in, const char* text) { return chores::saidDone(in, text); };
    for (const char* in : {"약 먹었어", "약먹었어", "약 먹었어요!", "응 약 먹었어", "오늘 약은 먹었어", "방금 약 다 먹었어 ㅎㅎ", "약 벌써 먹었지", "약 먹음", "약 먹었습니다.", "약 먹기 완료", "약 먹기 했어", "약 챙겨 먹었어"}) CHECK(done(in, "약 먹기") == 2);
    for (const char* in : {"응 먹었어", "했어", "다 했어", "완료", "끝냈어"}) CHECK(done(in, "약 먹기") == 1);
    for (const char* in : {"약 안 먹었어", "약 못 먹었어", "약 아직 안 먹었어", "약 먹었어?", "약 먹었나", "약 먹었어야 했는데", "어제 약 먹었어", "엄마가 약 먹었어", "약 까먹었어", "약 빼먹었어", "약 먹다 말았어", "약 먹었는지 물어봐 줘", "약 먹었으면 좋겠다", "약 먹었다고 전해 줘",
                           "약 먹겠어", "약 있어", "약 먹고 있어", "약 먹어", "약 먹을게", "약 샀어", "운동 했어", "먹었어야지", "약 먹지 않았어", "내일 약 먹었어", "약 먹었던 것 같아", "약 다 떨어졌어", "약", "응", "약속 했어", "안 했어", "약 한 알만 먹었어", "약 먹었다는 거짓말이야"}) CHECK(done(in, "약 먹기") == 0);
    // 말끝 바꾸기: 불규칙까지
    for (const auto& [text, in] : std::vector<std::pair<const char*, const char*>>{{"물 마시기", "물 마셨어"}, {"운동하기", "운동했어"}, {"운동하기", "운동 했어"}, {"산책 가기", "산책 갔어"}, {"일기 쓰기", "일기 썼어"}, {"세탁기 돌리기", "세탁기 돌렸어"}, {"손 씻기", "손 씻었어"}, {"공원 걷기", "공원 걸었어"},
             {"연고 바르기", "연고 발랐어"}, {"화분에 물 주기", "화분에 물 줬어"}, {"방 치우기", "방 치웠어"}, {"뉴스 보기", "뉴스 봤어"}, {"가스 잠그기", "가스 잠갔어"}, {"영어 듣기", "영어 들었어"}, {"눕기", "누웠어"}, {"불 끄기", "불 껐어"}, {"단어 외우기", "단어 외웠어"}, {"밥 짓기", "밥 지었어"},
             {"씻기", "씻었어"}, {"약", "약 먹었어"}, {"약 먹었는지", "약 먹었어"}, {"스트레칭", "스트레칭 했어"}, {"재활용 쓰레기 버리기", "쓰레기 버렸어"}, {"문 열기", "문 열었어"}, {"숙제 내기", "숙제 냈어"}}) CHECK(done(in, text) == 2);
    CHECK(!done("약 까먹었어", "약") && !done("약 샀어", "약") && !done("약 안 먹었어", "약 먹었는지"));

    for (const char* in : {"오늘 할 일", "오늘 할 일 뭐 남았어?", "오늘 할일 보여 줘", "오늘 할 일 알려 줘", "오늘 할 일 목록", "오늘 할 일 다 했어?", "할 일 뭐 남았어", "오늘 남은 할 일 있어?", "오늘 챙길 거 뭐 남았어?"}) CHECK(chores::asksToday(in));
    for (const char* in : {"내일 할 일", "오늘 할 일이 너무 많아서 힘들어", "할 일 없어서 심심해", "오늘 할 일 추가해 줘", "오늘 뭐 해?", "오늘 할 일 알려 줘서 고마워", "매일 할 일 다 지워"}) CHECK(!chores::asksToday(in));
}

// PR #148 R1-1: 이름에 다른 일의 낱말이 섞여도 그 말만으로 했다고 적지 않는다
static void otherThings() {
    auto done = [](const char* text, const char* in) { return chores::saidDone(in, text); };
    for (const auto& [text, in] : std::vector<std::pair<const char*, const char*>>{
             {"저녁 약 먹기", "저녁 먹었어"}, {"저녁 약 먹기", "응 저녁 다 먹었어"}, {"저녁 약 먹기", "저녁은 먹었어"}, {"아침 약 먹기", "아침 먹었어"}, {"점심 약 먹기", "점심 먹었어"}, {"밥 먹고 약 먹기", "밥 먹었어"}, {"저녁 먹고 약 먹기", "저녁 먹었어"}, {"저녁 식후 약 먹기", "저녁 먹었어"},
             {"식사 후 약 먹기", "식사 했어"}, {"식후 약 먹기", "밥 먹었어"}, {"저녁 먹은 뒤 약 먹기", "저녁 먹었어"}, {"약 저녁에 먹기", "저녁에 먹었어"}, {"약 식후에 먹기", "식후에 먹었어"}, {"감기약 저녁", "저녁 먹었어"}, {"저녁 약", "저녁 먹었어"}, {"아침 약 먹었는지", "아침 먹었어"}, {"저녁 약 먹기", "약은 저녁 먹었어"},
             {"약이랑 영양제 먹기", "영양제 먹었어"}, {"약하고 영양제 먹기", "영양제 먹었어"}, {"약, 영양제 먹기", "영양제 먹었어"}, {"빨래 널기", "빨래 했어"}, {"숙제 제출하기", "숙제 했어"}, {"저녁 운동하기", "저녁 했어"}, {"영어 공부하기", "수학 공부했어"}, {"약 먹고 운동하기", "약 먹었어"}, {"커피 대신 물 마시기", "커피 마셨어"}}) { CHECK(done(text, in) == 0); if (done(text, in) != 0) std::printf("   %s <- %s = %d\n", text, in, done(text, in)); }
    for (const auto& [text, in] : std::vector<std::pair<const char*, const char*>>{
             {"저녁 약 먹기", "약 먹었어"}, {"저녁 약 먹기", "저녁 약 먹었어"}, {"저녁 약 먹기", "저녁 약 다 먹었어"}, {"밥 먹고 약 먹기", "약 먹었어"}, {"밥 먹고 약 먹기", "밥 먹고 약 먹었어"}, {"저녁 식후 약 먹기", "약 먹었어"}, {"식사 후 약 먹기", "약 먹었어"}, {"식사하고 약 먹기", "약 먹었어"}, {"약 저녁에 먹기", "약 먹었어"}, {"저녁 약", "약 먹었어"}, {"아침 약 먹었는지", "약 먹었어"},
             {"약이랑 영양제 먹기", "약이랑 영양제 먹었어"}, {"저녁 먹기", "저녁 먹었어"}, {"저녁 운동하기", "운동했어"}, {"저녁 먹고 산책하기", "산책했어"}, {"약 먹고 운동하기", "운동했어"}, {"영어 공부하기", "영어 공부했어"}, {"숙제 제출하기", "숙제 제출했어"}, {"숙제 하기", "숙제 했어"}, {"보고서 쓰기", "보고서 썼어"}, {"운동하기", "운동 끝냈어"}, {"빨래 널기", "빨래 널기 완료"}}) { CHECK(done(text, in) == 2); if (done(text, in) != 2) std::printf("   %s <- %s = %d\n", text, in, done(text, in)); }
    CHECK(done("저녁 약 먹기", "응 먹었어") == 1 && done("영어 공부하기", "공부했어") == 1 && done("저녁 약 먹기", "했어") == 1);
}

// 자주 쓸 이름과 말을 엇갈려 견준다: 제 이름의 말에만 2 가 나온다
static void crossed() {
    struct Row { const char *text, *said, *other; };
    const Row rows[] = {{"아침 비타민 먹기", "비타민 먹었어", "아침 먹었어"}, {"점심 먹고 양치하기", "양치했어", "점심 먹었어"}, {"자기 전에 세수하기", "세수했어", "샤워했어"}, {"저녁 먹고 설거지하기", "설거지 다 했어", "저녁 먹었어"}, {"강아지 밥 주기", "강아지 밥 줬어", "밥 먹었어"}, {"물 2리터 마시기", "물 2리터 마셨어", "커피 마셨어"},
                        {"공복에 유산균 먹기", "유산균 먹었어요", "밥 먹었어요"}, {"밥 먹은 후에 혈압약 먹기", "혈압약 먹었어", "밥 먹었어"}, {"저녁 약과 물 먹기", "저녁 약과 물 먹었어", "물 먹었어"}, {"방 청소하기", "방 청소했어", "방 정리했어"}, {"일기 쓰기", "일기 썼어", "편지 썼어"}, {"쓰레기 버리기", "쓰레기 버렸어", "쓰레기 주웠어"}};
    for (const Row& r : rows) { const int a = chores::saidDone(r.said, r.text), b = chores::saidDone(r.other, r.text); CHECK(a == 2 && b == 0); if (a != 2 || b) std::printf("   %s: %d %d\n", r.text, a, b); }
    for (const Row& r : rows) for (const Row& q : rows) if (&r != &q) CHECK(chores::saidDone(q.said, r.text) < 2);
}

static void store(const fs::path& file) {
    std::error_code ec;
    // 1차가 저장한 파일은 그대로 읽히고, 할 일이 없으면 파일 꼴도 그대로다(앱을 되돌려도 읽는다)
    const std::string old = "suzune-alarms 1\nnext 4\n1\t63949000000\t0\t병원\t病院\n3\t63949000300\t127\t약\t\n";
    std::vector<Alarm> items; unsigned next = 0;
    CHECK(parseAlarms(old, items, next) && next == 4 && items.size() == 2 && !items[0].check && items[1].repeat == kDaily && writeAlarms(items, next) == old);
    fs::remove(file, ec); CHECK(memfile::writeFile(file, old));
    { App a(file, at(17, 12)); const unsigned id = a.chore(at(17, 22), "약 먹기"); CHECK(id == 4 && a.ctx.reminders.list().size() == 3); }
    { App a(file, at(17, 12)); const auto l = a.ctx.reminders.list(); CHECK(l.size() == 3); int c = 0; for (const auto& x : l) c += x.check; CHECK(c == 1); }
    for (const char* bad : {"suzune-alarms 2\nnext 2\n1\t5\t0\tx\t\t0\t0\t0\n", "suzune-alarms 2\nnext 2\n1\t5\t0\tx\t\t0\t3\t0\t0\n", "suzune-alarms 2\nnext 2\n1\t0\t127\tx\t\t0\t0\t0\t0\n", "suzune-alarms 3\nnext 2\n", "suzune-alarms 2\nnext 2\n1\t5\t0\tx\t\t0\t0\t9\t0\n"}) CHECK(!parseAlarms(bad, items, next));
    fs::remove(file, ec);
}

static void making() {
    App a({}, at(17, 14));
    a.model.plan = "remind.add|daily pm 10:00 > 약 먹기 > 薬を飲む";
    ChatResult r = a.say(".매일 밤 10시에 약 먹었는지 챙겨 줘");
    CHECK(r.taskJson.empty() && has(r.text, "매일 오후 10:00에 했는지 물어볼게. 다음은 12월 17일(목) 오후 10:00이야") && a.ctx.reminders.list().size() == 1 && a.ctx.reminders.list()[0].check);
    r = a.say(".매일 밤 10시에 약 먹었는지 챙겨 줘"); CHECK(has(r.text, "이미") && a.ctx.reminders.list().size() == 1);  // 같은 것을 두 번 맞추면 두 번 묻게 된다
    a.model.text = "챙겨 줄게.\n[remind:daily am 9:00] 물 마시기 | 水を飲む";
    r = a.say("매일 아침 9시에 물 마셨는지 챙겨 줘"); CHECK(r.taskJson.empty() && has(r.notice, "매일 오전 9:00에 했는지 물어볼게") && a.ctx.reminders.list().size() == 2);
    a.model.plan = "remind.add|daily pm 11:00 > 일기 > 日記"; a.say(".매일 밤 11시에 일기 쓰라고 알려 줘"); for (const auto& x : a.ctx.reminders.list()) if (x.text == "일기") CHECK(!x.check);
    a.model.plan = "remind.add|pm 8:00 > 빨래 널기 > 洗濯"; r = a.say(".저녁 8시에 빨래 널었는지 물어봐 줘"); CHECK(has(r.text, "12월 17일(목) 오후 8:00에 한 번 물어볼게"));
    r = a.say("/alarm"); CHECK(has(r.text, "약 먹기 (했는지 묻기)") && !has(r.text, "일기 (했는지"));
    a.model.plan = "remind.delete|약 먹기"; r = a.say(".약 먹기 알림 지워"); CHECK(r.taskJson.empty() && a.ctx.reminders.list().size() == 3);
    // 음성: 만들기는 1차 알림과 같다. 입력에 없는 때면 승인을 묻는다
    a.model.plan = "remind.add|daily pm 7:00 > 약 먹기 > x"; CHECK(!a.say(".매일 저녁에 약 먹었는지 챙겨 줘").taskJson.empty());
}

// PR #148 R2-1: 같은 숫자의 시각이 오전과 오후로 함께 나와도 저마다 저장되고, 저마다 묻는다
static void twice() {
    auto when = [](const char* w, const std::string& in) { return splitSpec(fixWords(std::string(w) + " > 약 먹기", in)).when; };
    struct Row { const char *said, *first, *second; };
    const Row rows[] = {{"아침 8시랑 저녁 8시에", "am 8:00", "pm 8:00"}, {"오전 9시하고 오후 9시에", "am 9:00", "pm 9:00"}, {"저녁 7시랑 아침 7시에", "pm 7:00", "am 7:00"}, {"아침 8시, 밤 8시에", "am 8:00", "pm 8:00"}, {"오전 여덟 시와 오후 여덟 시에", "am 8:00", "pm 8:00"},
                        {"아침저녁 8시에", "am 8:00", "pm 8:00"}, {"아침저녁으로 8시에", "am 8:00", "pm 8:00"}, {"아침이랑 저녁 8시에", "am 8:00", "pm 8:00"}, {"오전 오후 9시에", "am 9:00", "pm 9:00"}, {"낮 12시랑 밤 12시에", "pm 12:00", "am 12:00"}, {"정오랑 자정에", "pm 12:00", "am 12:00"}, {"자정이랑 낮 12시에", "am 12:00", "pm 12:00"},
                        {"자정이랑 아침 8시에", "am 12:00", "am 8:00"}, {"8시랑 저녁 8시에", "am 8:00", "pm 8:00"}, {"아침 8시 30분이랑 저녁 8시에", "am 8:30", "pm 8:00"}, {"오전 8:00, 오후 8:00에", "am 8:00", "pm 8:00"}, {"아침 7시, 낮 1시, 저녁 7시에", "am 7:00", "pm 7:00"}, {"저녁 8시, 낮 12시, 아침 8시에", "pm 8:00", "am 8:00"}, {"아침 8시랑 20시에", "am 8:00", "20:00"}};
    for (const Row& r : rows) for (const bool ask : {true, false}) {
        const std::string in = std::string("매일 ") + r.said + (ask ? " 약 먹었는지 챙겨 줘" : " 약 먹으라고 알려 줘");
        const std::string a = std::string("daily ") + r.first, b = std::string("daily ") + r.second, t = ask ? " check" : "";
        const std::string x = when(a.c_str(), in), y = when(b.c_str(), in);
        CHECK(x == a + t && y == b + t); if (x != a + t || y != b + t) std::printf("   %s: %s, %s\n", in.c_str(), x.c_str(), y.c_str());
        // 만들기부터 묻기까지: `.` 명령과 대화
        for (const bool dot : {true, false}) {
            App m({}, at(17, 23, 59)); m.model.plan = "remind.add|" + a + " > 약 먹기 > 薬\nremind.add|" + b + " > 약 먹기 > 薬"; m.model.text = "응.\n[remind:" + a + "] 약 먹기 | 薬\n[remind:" + b + "] 약 먹기 | 薬";
            const ChatResult res = m.say((dot ? "." : "") + in); const auto l = m.ctx.reminders.list();
            CHECK(res.taskJson.empty() && l.size() == 2); if (l.size() != 2) { std::printf("   %s %zu\n", in.c_str(), l.size()); continue; }
            CHECK(l[0].due != l[1].due && l[0].check == ask && l[1].check == ask);
            if (ask && dot) { int first = 0; std::vector<long long> due; for (; m.now < at(19, 0); m.now += 60) for (const auto& o : m.ring().ring) { ++first; if (due.empty() || due.back() != o.chore.at) due.push_back(o.chore.at); m.press("done", o.chore.id, o.chore.at); } CHECK(first == 2 && due.size() == 2); }
        }
    }
    // 시각마다 다른 부탁이면 저마다 맞게
    { const char* in = "매일 아침 8시에 일어나라고 알려 주고 저녁 8시에 약 먹었는지 챙겨 줘"; CHECK(when("daily am 8:00", in) == "daily am 8:00" && when("daily pm 8:00", in) == "daily pm 8:00 check"); }
    { const char* in = "매일 아침 8시에 약 챙겨 주고 저녁 8시에 운동하라고 알려 줘"; CHECK(when("daily am 8:00", in) == "daily am 8:00 check" && when("daily pm 8:00", in) == "daily pm 8:00"); }
    // 한쪽만 말했으면 모델이 틀린 오전·오후를 바로잡는다. 24시간으로 적어도 같다
    CHECK(when("daily am 8:00", "매일 저녁 8시에 약 챙겨 줘") == "daily pm 8:00 check" && when("daily pm 8:00", "매일 아침 8시에 약 챙겨 줘") == "daily am 8:00 check" && when("daily 20:00", "매일 아침 8시에 약 챙겨 줘") == "daily am 8:00 check");
    CHECK(when("daily pm 8:00", "매일 8시에 약 챙겨 줘") == "daily 8:00 check" && when("daily am 8:00", "매일 저녁 8시랑 밤 10시에 약 챙겨 줘") == "daily pm 8:00 check");
    { const char* in = "매일 저녁 8시랑 아침 8시에 약 챙겨 줘"; CHECK(when("daily 20:00", in) == "daily pm 8:00 check" && when("daily 8:00", in) == "daily am 8:00 check"); }
}

static void asking(const fs::path& file) {
    std::error_code ec; const long long ten = at(17, 22);
    // 답이 없으면 30분 간격으로 모두 세 번, 그날은 그만. 다음 날은 다시 묻는다
    { App a({}, at(17, 21, 59), true); const unsigned id = a.chore(ten, "약 먹기");
      const Ringing none = a.ring(); CHECK(none.ring.empty()); a.now = ten; const Ringing r = a.ring();
      CHECK(r.ring.size() == 1 && r.ring[0].text == "스즈네: 약 먹기, 했어?" && has(r.ring[0].speech, "薬を飲む") && r.ring[0].chore.id == id && r.ring[0].chore.at == ten); CHECK(a.ring().ring.empty());
      a.now += 5; const auto v = a.asks(at(18, 21, 59)); CHECK(v.size() == 2 && about(v[0], ten + 1800) && about(v[1], ten + 3600));
      CHECK(a.state(id) == 0);  // 답이 없었다고 했다고 적지 않는다
      a.now = at(18, 22); CHECK(a.ring().ring.size() == 1 && a.model.calls == 0); CHECK(a.ring(true).ring.empty()); }
    { App a({}, ten, true); a.chore(ten, "약 먹기"); CHECK(a.ring(true).ring.at(0).speech.empty()); }  // 전체 화면: 글로만
    // 세 단추
    { App a({}, ten); const unsigned id = a.chore(ten, "약 먹기"); a.ring(); Pressed p = a.press("done", id, ten); CHECK(p.ok && has(p.say, "한 걸로 적었어") && has(p.json, "\"state\":\"done\"") && a.state(id) == 1 && a.asks(at(18, 21, 59)).empty()); CHECK(a.asks(at(18, 22)).size() == 1); }
    { App a({}, ten); const unsigned id = a.chore(ten, "약 먹기"); a.ring(); CHECK(a.press("skip", id, ten).ok && a.state(id) == 2 && a.asks(at(18, 21, 59)).empty()); CHECK(a.asks(at(18, 22)).size() == 1); }
    { App a({}, ten); const unsigned id = a.chore(ten, "약 먹기"); a.ring(); a.now = ten + 600; const Pressed p = a.press("later", id, ten); CHECK(p.ok && has(p.say, "오후 10:40"));  // 누른 때부터 30분 뒤, 거기서부터 다시 세 번까지
      const auto v = a.asks(at(18, 21, 59)); CHECK(v.size() == 3 && about(v[0], ten + 2400) && about(v[1], ten + 4200) && about(v[2], ten + 6000)); }
    { App a({}, ten); const unsigned id = a.chore(ten, "약 먹기"); a.ring(); a.press("done", id, ten); CHECK(a.press("done", id, ten).ok);  // 두 번 눌러도 같다
      CHECK(!a.press("later", id, ten).ok && a.state(id) == 1);  // 옛 줄의 "30분 뒤"가 한 일을 되살리지 않는다
      const Pressed p = a.press("undo", id, ten); CHECK(p.ok && has(p.say, "되돌렸어") && a.state(id) == 0); const auto v = a.asks(ten + 2000); CHECK(v.size() == 1 && about(v[0], ten + 1800)); }
    { App a({}, ten); const unsigned id = a.chore(ten, "약 먹기"); a.ring(); for (const char* bad : {"done", "done x 1", "done 99 1", "nope 1 1", "done 1 1 1", "done 1 99999999999999999999"}) { const Pressed p = pressChore(a.model, a.ctx, bad); CHECK(!p.ok && !p.say.empty()); } CHECK(a.state(id) == 0); }
    // 자정: 전날 밤 할 일로 남는다
    { const long long late = at(17, 23, 40); App a({}, late); const unsigned id = a.chore(late, "약 먹기"); const auto v = a.asks(at(18, 3)); CHECK(v.size() == 3 && about(v[1], at(18, 0, 10)) && about(v[2], at(18, 0, 40)));
      a.now = at(18, 0, 50); const ChatResult r = a.say("약 먹었어"); CHECK(has(r.text, "12월 17일(목) 오후 11:40") && has(r.text, "한 걸로"));
      CHECK(a.asks(at(18, 23, 39)).empty()); CHECK(a.asks(at(18, 23, 41)).size() == 1); CHECK(a.state(id) == 0); }  // 오늘 밤 것은 그대로 묻는다
    { const long long late = at(17, 23, 40); App a({}, late); const unsigned id = a.chore(late, "약 먹기"); a.asks(at(18, 0, 20)); CHECK(a.press("done", id, late).ok && a.asks(at(18, 23, 39)).empty() && a.asks(at(18, 23, 41)).size() == 1); }
    // 전날 줄의 단추는 새 회차를 바꾸지 않는다
    { App a({}, ten); const unsigned id = a.chore(ten, "약 먹기"); a.ring(); a.now = at(18, 22); a.ring(); CHECK(!a.press("done", id, ten).ok && a.state(id) == 0 && a.press("done", id, at(18, 22)).ok); }
    // 평일 할 일은 주말에 묻지 않는다
    { App a({}, at(18, 22)); a.chore(at(18, 22), "약 먹기", kWeekdays); a.ring(); a.press("done", a.ctx.reminders.list()[0].id, at(18, 22)); CHECK(a.asks(at(21, 21, 59), 60).empty() && a.ctx.reminders.today(at(20, 12)).empty()); CHECK(a.asks(at(21, 22), 60).size() == 1); }
    // 한 번짜리: 끝난 날이 지나면 목록에서 빠진다
    { App a({}, ten); const unsigned id = a.chore(ten, "빨래 널기", 0); CHECK(a.ring().ring.size() == 1 && a.ctx.reminders.list().size() == 1 && has(a.say("/alarm").text, "빨래")); a.press("done", id, ten); CHECK(a.state(id) == 1); a.now = at(18, 9); a.ring(); CHECK(a.ctx.reminders.list().empty()); }

    // ---- 다시 시작 ----
    fs::remove(file, ec); unsigned id = 0;
    { App a(file, ten); id = a.chore(ten, "약 먹기"); CHECK(a.ring().ring.size() == 1); }
    { App a(file, ten + 5); CHECK(a.ring().ring.empty() && a.state(id) == 0); const auto v = a.asks(ten + 1850); CHECK(v.size() == 1 && about(v[0], ten + 1800)); }  // 다시 켜도 같은 물음을 되풀이하지 않고 다음 물음은 제때
    { App a(file, ten + 1900); CHECK(a.ring().ring.empty() && a.press("done", id, ten).ok); }
    { App a(file, ten + 2000); CHECK(a.state(id) == 1 && a.asks(at(18, 21, 59)).empty()); }
    // 물은 뒤 꺼 두었다가 같은 밤에 켬: 한 번만 모아 알리고, 단추로 답할 수 있다
    fs::remove(file, ec);
    { App a(file, ten); id = a.chore(ten, "약 먹기"); a.ring(); }
    { App a(file, ten + 3000); const Ringing r = a.ring(); CHECK(r.ring.empty() && has(r.missed, "놓친 알림 1개") && has(r.missed, "약 먹기") && r.late.size() == 1 && r.late[0].id == id && r.late[0].at == ten); CHECK(a.asks(at(18, 21, 59)).empty()); }
    { App a(file, ten + 3600); CHECK(a.ring().missed.empty() && a.press("later", id, ten).ok); const auto v = a.asks(ten + 5500); CHECK(v.size() == 1 && about(v[0], ten + 5400)); }  // 모은 줄에서 30분 뒤를 누르면 다시 묻는다
    // 첫 물음부터 놓침. 잠들었다 깬 것도 같다. 10분까지는 제때로 본다
    for (const long long gap : {600LL, 601LL}) { App a({}, ten - 60); id = a.chore(ten, "약 먹기"); a.ring(); a.now = ten + gap; const Ringing r = a.ring(); CHECK(gap == 600 ? r.ring.size() == 1 && r.missed.empty() : r.ring.empty() && r.late.size() == 1); CHECK(a.ring().ring.empty() && a.ring().missed.empty() && a.state(id) == 0); }
    // 며칠 꺼 둠: 마지막 회차 하나만, 지난 날 것은 단추 없이
    { App a({}, at(17, 12)); id = a.chore(ten, "약 먹기"); a.now = at(20, 9); const Ringing r = a.ring(); CHECK(has(r.missed, "놓친 알림 1개") && has(r.missed, "12월 19일(토) 오후 10:00 · 약 먹기") && r.late.empty() && a.ring().missed.empty()); CHECK(a.asks(at(20, 21, 59), 60).empty()); CHECK(a.asks(at(20, 22), 60).size() == 1); }
    // 며칠 뒤 묻는 시각에 켬: 지난 것은 모으고 오늘 것은 묻는다
    { App a({}, at(17, 12)); a.chore(ten, "약 먹기"); a.now = at(20, 22, 1); const Ringing r = a.ring(); CHECK(r.ring.size() == 1 && r.ring[0].chore.at == at(20, 22) && has(r.missed, "12월 17일(목)")); }
    // 시계를 뒤로 돌려도 같은 회차를 다시 묻지 않는다
    { App a({}, ten); id = a.chore(ten, "약 먹기"); a.ring(); a.press("done", id, ten); a.now = ten - 3600; CHECK(a.asks(ten + 3600, 30).empty() && a.state(id) == 1); }
    // 저장하지 못하면: 한 번만 묻고, 했다고 하지 않는다
    fs::remove(file, ec);
    { App a(file, ten); id = a.chore(ten, "약 먹기"); SetFileAttributesW(file.c_str(), FILE_ATTRIBUTE_READONLY);
      CHECK(a.ring().ring.size() == 1 && a.ring().ring.empty()); const Pressed p = a.press("done", id, ten); CHECK(!p.ok && has(p.say, "쓰지 못했어") && a.state(id) == 0);
      const ChatResult r = a.say("약 먹었어"); CHECK(!has(r.text, "한 걸로 적었어") && has(r.text, "쓰지 못했어")); SetFileAttributesW(file.c_str(), FILE_ATTRIBUTE_NORMAL); CHECK(a.press("done", id, ten).ok && a.state(id) == 1); }
    fs::remove(file, ec);
    // 1차 알림은 그대로: 단추도 다시 묻기도 없다
    { App a({}, ten); std::string why; a.ctx.reminders.add(ten, kDaily, "약", "", why); const Ringing r = a.ring(); CHECK(r.ring.size() == 1 && !r.ring[0].chore.id && r.ring[0].text == "스즈네: 알림이야. 약"); a.now += 5; CHECK(a.asks(at(18, 21)).empty() && a.ctx.reminders.today(a.now).empty()); }
}

static void answering() {
    const long long ten = at(17, 22);
    auto two = [&](App& a) { return std::pair<unsigned, unsigned>{a.chore(ten, "약 먹기"), a.chore(ten, "일기 쓰기")}; };
    // 하나로 정해지면 완료. 모델을 부르지 않는다
    for (const bool voice : {false, true}) for (const char* in : {"약 먹었어", ".약 먹었어"}) { App a({}, ten); const auto id = two(a); a.ring(); const ChatResult r = a.say(in, voice); CHECK(has(r.text, "'약 먹기'") && has(r.text, "한 걸로 적었어") && has(r.chores, "\"state\":\"done\"") && a.state(id.first) == 1 && a.state(id.second) == 0 && a.model.calls == 0); }
    // 이름을 말하지 않으면 묻는 중인 것만. 여럿이면 고르게 한다
    { App a({}, ten); const auto id = two(a); a.ring(); const ChatResult r = a.say("했어"); CHECK(has(r.text, "어느") && has(r.chores, "약 먹기") && has(r.chores, "일기 쓰기") && a.state(id.first) == 0 && a.state(id.second) == 0 && a.model.calls == 0); a.say("일기 썼어"); CHECK(a.say("했어").chores.size() && a.state(id.first) == 1); }
    { App a({}, at(17, 14)); two(a); a.say("했어"); CHECK(a.model.calls == 1); }                     // 묻기 전의 "했어"는 대화다
    { App a({}, at(17, 14)); const auto id = two(a); for (const char* in : {"약 안 먹었어", "약 먹었어?", "어제 약 먹었어", "엄마가 약 먹었어"}) a.say(in); CHECK(a.model.calls == 4 && a.state(id.first) == 0); }
    // PR #148 R1-1 ②: 물음과 답 사이에 다른 대화가 있으면 이름 없는 말로는 적지 않는다. 이름을 말하면 된다
    for (const char* in : {"응 먹었어", "다 했어", "응 다 했어", "했어"}) {
        App a({}, ten); const unsigned id = a.chore(ten, "약 먹기"); a.ring(); a.model.text = "저녁은 먹었어?"; a.say("배고프다"); a.say(in); CHECK(a.state(id) == 0 && a.model.calls == 2);
        a.say("약 먹었어"); CHECK(a.state(id) == 1);
    }
    { App a({}, ten); const unsigned id = a.chore(ten, "약 먹기"); a.ring(); a.say("배고프다"); a.now = ten + 1800; a.ring(); a.say("응 먹었어"); CHECK(a.state(id) == 1); }  // 다시 물으면 다시 받는다
    { App a({}, ten); const unsigned id = a.chore(ten, "약 먹기"); a.ring(); talkReply(a.model, a.ctx, 60); a.say("응 다 했어"); CHECK(a.state(id) == 0); }  // 먼저 건 말이 사이에 있었다
    { App a({}, ten); const unsigned id = a.chore(ten, "약 먹기"); a.ring(); std::string why; a.ctx.reminders.add(ten + 60, 0, "빨래 걷기", "", why); a.now = ten + 60; a.ring(); a.say("응 했어"); CHECK(a.state(id) == 0); }  // 사이에 다른 알림이 울렸다
    { App a({}, ten); const unsigned id = a.chore(ten, "저녁 약 먹기"); a.ring(); a.say("저녁 먹었어"); CHECK(a.state(id) == 0 && a.model.calls == 1); }
    { App a({}, at(17, 18, 30)); const unsigned id = a.chore(at(17, 20), "저녁 약 먹기"); a.say("저녁 먹었어"); CHECK(a.state(id) == 0); CHECK(a.asks(at(17, 20, 1)).size() == 1); }
    // PR #148 R1-3: 더 물을 때가 없는 한 번짜리는 곧 울릴 알림이 아니고, 곧 울릴 알림을 가리지도 않는다
    for (const bool press : {true, false}) {
        App a({}, ten); const unsigned id = a.chore(ten, "빨래 널기", 0); std::string why; a.ctx.reminders.add(ten + 7200, 0, "물", "", why); a.ring();
        if (press) a.press("done", id, ten); else { a.now += 5; a.asks(ten + 5500); }
        const auto l = a.ctx.reminders.list(); CHECK(l.size() == 2 && l[0].soonest() == ten + 7200 && l[1].id == id && l[1].soonest() > a.now + 365 * kDay);
    }
    // 묻기 전에 했다고 하면 오늘은 묻지 않는다. 되돌리면 제때 묻는다
    { App a({}, at(17, 21)); const unsigned id = a.chore(ten, "약 먹기"); const ChatResult r = a.say("약 먹었어"); CHECK(has(r.text, "오늘은 안 물어볼게") && a.asks(at(18, 21, 59)).empty()); CHECK(a.asks(at(18, 22)).size() == 1); CHECK(a.ctx.reminders.list()[0].id == id); }
    { App a({}, at(17, 21)); const unsigned id = a.chore(ten, "약 먹기"); a.say("약 먹었어"); CHECK(a.press("undo", id, ten).ok && a.state(id) == 0); const auto v = a.asks(ten + 10); CHECK(v.size() == 1 && about(v[0], ten)); }
    // 하루 두 번: 지난 것이 먼저이고, 또 말했다고 저녁 것을 한 걸로 적지 않는다
    { App a({}, at(17, 8)); const unsigned am = a.chore(at(17, 8), "약 먹기"), pm = a.chore(ten, "약 먹기"); a.ring(); a.say("약 먹었어"); CHECK(a.state(am) == 1 && a.state(pm) == 0); const ChatResult r = a.say("약 먹었어"); CHECK(a.state(pm) == 0 && has(r.text, "어느") && has(r.chores, std::to_string(ten))); }
    { App a({}, ten); const unsigned id = a.chore(ten, "약 먹기"); a.ring(); a.press("skip", id, ten); a.say("약 먹었어"); CHECK(a.state(id) == 1); }  // 안 한다고 했다가 했다
    // 오늘 할 일: 남은 것과 끝낸 것, 모델 호출 0(더빙을 켜도)
    { App a({}, ten, true); const auto id = two(a); a.chore(at(19, 9), "화분에 물 주기", 1u << 5); a.ring(); a.press("done", id.first, ten);
      for (const char* in : {".오늘 할 일", ".오늘 할 일 뭐 남았어?", "오늘 할 일 뭐 남았어?"}) { const ChatResult r = a.say(in); CHECK(r.dub == 0 && has(r.text, "남은 것 1개") && has(r.text, "끝낸 것 1개") && r.text.find("일기 쓰기") < r.text.find("약 먹기") && !has(r.text, "화분") && has(r.chores, "일기 쓰기")); }
      a.say("일기 썼어"); CHECK(has(a.say(".오늘 할 일").text, "다 했어")); CHECK(a.model.calls == 0); }
    { App a({}, ten); CHECK(has(a.say(".오늘 할 일").text, "없어") && a.model.calls == 0); a.ctx.reminders.disable(); CHECK(has(a.say(".오늘 할 일").text, "저장 위치")); }
}

int main() {
    SetConsoleOutputCP(CP_UTF8);
    const fs::path dir = fs::temp_directory_path() / ("suzune_chore_test_" + std::to_string(GetCurrentProcessId())); std::error_code ec; fs::create_directories(dir, ec);
    words(); otherThings(); crossed(); store(dir / L"alarms.dat"); making(); twice(); asking(dir / L"alarms.dat"); answering();
    fs::remove_all(dir, ec);
    std::puts(failures ? "chore_tests: 실패 있음" : "chore_tests: 통과");
    return failures ? 1 : 0;
}
