// 나눈 이야기와 마지막 답을 파일로(Issue #175). 가짜 모델과 임시 폴더만 쓴다. 창·네트워크 없음.
#include <winsock2.h>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iterator>
#include "../src/commands.hpp"

static int failures = 0;
#define CHECK(c) do { if (!(c)) { std::printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); ++failures; } } while (0)
namespace fs = std::filesystem;
static std::string get(const fs::path& p) { std::ifstream f(p, std::ios::binary); return {std::istreambuf_iterator<char>(f), {}}; }
static bool has(const std::string& s, const std::string& w) { return s.find(w) != std::string::npos; }

struct Model : ChatProvider {  // 모델로 간 글을 모두 적는다
    std::string sent, act, words, text, plan;
    ChatResult reply(const std::string& i) override { sent += i + "\n"; ChatResult r{true, text}; r.taskName = act; r.taskWords = words; return r; }
    ChatResult decide(const std::string&, const std::string& i) override { sent += i + "\n"; return {true, plan}; }
    void addContext(const std::string& u, const std::string& a) override { sent += u + a + "\n"; }
    void noteContext(const std::string& n) override { sent += n + "\n"; }
};

// 파일 실행기 앞에 클립보드 넣기 흉내와, 결과가 안내 줄에만 나오는 동작 흉내를 둔다. 클립보드 기능이 없는 판에서도 서게 동작은 이름으로 찾는다
struct Desk : pc::Executor {
    std::shared_ptr<files::FileExecutor> fx; std::string board;
    bool clip(pc::Action a) const { return a != pc::Action::Unknown && a == pc::actionOf("clip.set"); }
    bool supports(pc::Action a) const override { return clip(a) || a == pc::Action::SysBattery || a == pc::Action::Launch || fx->supports(a); }
    pc::Found find(pc::Action a, const std::string& w) override {
        if (!clip(a) && a != pc::Action::SysBattery && a != pc::Action::Launch) return fx->find(a, w);
        pc::Target t{clip(a) ? "클립보드" : w, "x", "", 0, 0}; if (!clip(a)) return {pc::Failure::None, "", {t}};
        t.title = pc::writtenOf(a, w).text; return {pc::Failure::None, pc::shownBody("넣을 글", t.title), {t}};
    }
    pc::Done run(pc::Action a, const pc::Target& t) override {
        if (clip(a)) { board = t.title; return {pc::Failure::None, "넣었어."}; }
        return a == pc::Action::SysBattery || a == pc::Action::Launch ? pc::Done{pc::Failure::None, "배터리 80%"} : fx->run(a, t);
    }
};
// 마지막 답이 어느 글인가(#175 P1). 턴마다 새 대화로 본다
static void lastAnswers(const fs::path& home) {
    using pc::Status; int n = 0;
    struct One { Model m; CommandContext ctx; std::shared_ptr<Desk> d = std::make_shared<Desk>();
        One(const fs::path& dir) { ctx.dub.on = false; d->fx = std::make_shared<files::FileExecutor>(nullptr, std::vector<files::Root>{{{L"문서"}, dir.wstring()}}, std::vector<std::wstring>{}); ctx.tasks.use(d); }
        ChatResult say(const std::string& in, const std::string& text, const std::string& act = {}, const std::string& words = {}) { m.text = text; m.act = act; m.words = words; return handleInput(m, ctx, in, VoiceNote{}); }
        pc::Task last() { return ctx.tasks.list().back(); } };
    const auto dir = [&] { const fs::path p = home / (L"판" + std::to_wstring(++n)); fs::create_directories(p); return p; };
    const auto keep = [](One& o, const std::string& in) { return o.say(in, "저장할게.", "file.write", " > > [마지막 답]"); };
    const auto asks = [&](One& o, const fs::path& p, const std::string& body, const char* why = "어느 답을 말한 것인지") { const pc::Task t = o.last(); return t.status == Status::Pending && has(t.why, why) && has(t.why, "적을 글: " + body) && !fs::exists(p / L"메모.txt"); };
    {   // 저장을 시킨 턴의 앞말이 아니라 저장한 그 글이다
        const fs::path p = dir(); One o(p); o.say("인사말 하나 써 줘", "처음 뵙겠습니다."); o.say("방금 쓴 글 저장해 줘", "저장할게.", "file.write", " > 글 > [마지막 답]"); CHECK(get(p / L"글.txt") == "처음 뵙겠습니다." && has(say::detail(o.last()), "적은 글: 처음 뵙겠습니다."));
        o.say("방금 쓴 글 둘로도 저장해 줘", "또 저장할게.", "file.write", " > 둘 > [마지막 답]"); CHECK(get(p / L"둘.txt") == "처음 뵙겠습니다.");
        if (pc::actionOf("clip.set") != pc::Action::Unknown) { o.say("방금 쓴 글 클립보드에도 넣어 줘", "넣을게.", "clip.set", "[마지막 답]"); CHECK(o.d->board == "처음 뵙겠습니다."); }
    }
    {   // 지은 글을 보고 승인한 뒤에도 그 글이다. 앞의 인사로 넘어가지 않는다
        const fs::path p = dir(); One o(p); o.say("안녕", "안녕, 반가워."); o.say("인사말 써서 저장해 줘", "저장할게.", "file.write", " > 편지 > 처음 뵙겠습니다."); afterApproval(o.m, o.ctx, o.ctx.tasks.approve(o.last().id, 0)); CHECK(get(p / L"편지.txt") == "처음 뵙겠습니다.");
        keep(o, "방금 쓴 글 저장해 줘"); CHECK(asks(o, p, "처음 뵙겠습니다."));
    }
    {   // 다른 일을 시킨 앞말은 건너뛰되, 그 앞의 답이 맞는지 묻는다
        const fs::path p = dir(); One o(p); o.say("시 써 줘", "바람이 분다"); o.say("가나 켜 줘", "켤게.", "launch", "가나"); keep(o, "방금 답 저장해 줘"); CHECK(asks(o, p, "바람이 분다"));
    }
    for (const bool dot : {false, true}) {  // 결과가 안내 줄에만 있으면 더 앞의 답으로 넘어가지 않는다
        const fs::path p = dir(); One o(p); o.say("시 써 줘", "바람이 분다"); o.m.plan = "sys.battery|"; if (dot) o.say(".배터리 알려 줘", ""); else o.say("배터리 알려 줘", "확인해 볼게.", "sys.battery");
        keep(o, "방금 답 저장해 줘"); CHECK(o.last().status == Status::Rejected && has(o.last().why, "안내 줄에 보인 결과") && !fs::exists(p / L"메모.txt"));
    }
    {   // 먼저 건 말이면 그 말을 보이고 묻는다. 알림처럼 턴으로 남지 않는 말이 끼어도 묻는다
        const fs::path p = dir(); One o(p); o.say("시 써 줘", "바람이 분다"); { std::lock_guard<std::mutex> lk(o.ctx.mu); logTurn(o.ctx, Turn{"[먼저 말 걸기: 30분 조용함]", true, "뭐 해?", {}, "때"}); } keep(o, "방금 한 말 저장해 줘"); CHECK(asks(o, p, "뭐 해?"));
        const fs::path q = dir(); One r(q); r.say("시 써 줘", "바람이 분다"); r.ctx.aside(); keep(r, "방금 답 저장해 줘"); CHECK(asks(r, q, "바람이 분다"));
        const fs::path s = dir(); One c(s); c.say("시 써 줘", "바람이 분다"); c.say("/help", ""); keep(c, "방금 답 저장해 줘"); CHECK(asks(c, s, "바람이 분다"));
    }
    {   // 사이에 다른 답이 있으면 "고친 글"이 그 답인지 묻는다. 이번 답에 글이 함께 있으면 그것을 보이고 묻는다
        const fs::path p = dir(); One o(p); o.say("맞춤법 고쳐 줘: 안녕하새요", "안녕하세요"); o.say("고마워", "응!"); keep(o, "고친 글 저장해 줘"); CHECK(asks(o, p, "응!"));
        const fs::path q = dir(); One r(q); r.say("안녕", "반가워."); r.say("시 써 주고 방금 답 저장해 줘", "바람이 분다\n꽃이 핀다", "file.write", " > > [마지막 답]"); CHECK(asks(r, q, "바람이 분다\n꽃이 핀다"));
        const fs::path s = dir(); One c(s); c.say("안녕", "반가워."); keep(c, "내가 방금 한 말 저장해 줘"); CHECK(asks(c, s, "반가워.", "먼저 제안한"));
    }
    // 여러 단계 계획(P2): 지은 글은 적기 전에 화면에 있다. 불러 준 글은 묻지 않는다
    {
        const fs::path p = dir(); One o(p); o.m.plan = "sys.battery|\nfile.write| > 편지 > 그대에게 보내는 글"; ChatResult r = o.say(".배터리 보고 편지 써서 저장해", ""); CHECK(has(r.notice, "적을 글: 그대에게 보내는 글") && !r.taskJson.empty() && !fs::exists(p / L"편지.txt"));
        o.ctx.tasks.approve(o.last().id, 0); CHECK(get(p / L"편지.txt") == "그대에게 보내는 글");
        o.m.plan = "file.mkdir|문서 > 할일\nfile.write|@1 > 장보기 > 우유"; o.say(".문서에 할일 폴더 만들고 거기에 장보기로 우유 적어", ""); CHECK(get(p / L"할일" / L"장보기.txt") == "우유");
    }
}

int main() {
    const fs::path base = fs::temp_directory_path() / L"suzune_talk_test"; std::error_code ec; fs::remove_all(base, ec); fs::create_directories(base, ec);
    const fs::path home = fs::canonical(base);
    Model m; CommandContext ctx; ctx.info.persona = "가나"; ctx.dub.on = false;
    ctx.tasks.use(std::make_shared<files::FileExecutor>(nullptr, std::vector<files::Root>{{{L"문서"}, home.wstring()}}, std::vector<std::wstring>{}));
    const auto say = [&](const std::string& in, const std::string& text, const std::string& act = {}, const std::string& words = {}) { m.text = text; m.act = act; m.words = words; return handleInput(m, ctx, in, VoiceNote{}); };

    say("방금 한 이야기 파일로 저장해 줘", "알았어.", "file.write", " > 이야기 > [대화]"); CHECK(!fs::exists(home / L"이야기.txt") && has(ctx.tasks.list().back().why, "나눈 이야기가 없어"));
    say("확인 전 비밀", "지울 답"); say("/reset", ""); say("확인", "");
    say("고양이 이름 뭐가 좋아?", "[scene:pleased] 웃는다.\n콩이 어때? 값은 a > b\\n 그대로."); say("그거 좋다", "두부도 있어."); say(".시각", "");
    m.sent.clear();
    ChatResult r = say("방금 한 이야기 고양이 파일로 저장해 줘", "저장할게.", "file.write", " > 고양이 > [대화]");
    CHECK(get(home / L"고양이.txt") == "나: 고양이 이름 뭐가 좋아?\r\n가나: 콩이 어때? 값은 a > b\\n 그대로.\r\n\r\n나: 그거 좋다\r\n가나: 두부도 있어.");  // 맥락을 지우기 전의 말과 지문, `.` 명령은 없다
    CHECK(!has(m.sent, "콩이") && !has(m.sent, "두부") && !has(r.notice, "콩이") && !has(debugMarkdown(ctx).substr(debugMarkdown(ctx).rfind("고양이 파일로")), "콩이"));  // 대화를 모델로 다시 보내지 않는다
    // 마지막 답만, `.` 명령으로도. 모델이 멋대로 고르면 글을 보이고 묻고, 승인하면 보인 그대로 적는다
    say("시 써 줘", "바람이 분다\n\n꽃이 핀다"); m.plan = "file.write| > 시 > [마지막 답]"; say(".방금 써준 시 저장해", ""); CHECK(get(home / L"시.txt") == "바람이 분다\r\n\r\n꽃이 핀다");
    r = say("이거 저장해 줘", "응.", "file.write", " > > [대화]"); pc::Task t = ctx.tasks.list().back(); CHECK(t.status == pc::Status::Pending && has(t.why, "적을 글: 나: 고양이") && !fs::exists(home / L"메모.txt") && !r.taskJson.empty());
    afterApproval(m, ctx, ctx.tasks.approve(t.id, 0)); const std::string kept = get(home / L"메모.txt"); CHECK(has(kept, "꽃이 핀다") && !has(kept, "이거 저장"));
    // 적을 글 속의 @1 은 앞 단계의 결과가 아니다
    m.plan = "file.write| > 메일 > 가@1 나"; say(".메일에 가@1 나 적어", ""); CHECK(get(home / L"메일.txt") == "가@1 나");
    m.plan = "file.write| > 하나 > 가\nfile.write| > 둘 > 나@1 다"; say(".하나에 가 적고 둘에 나@1 다 적어", ""); CHECK(get(home / L"하나.txt") == "가" && get(home / L"둘.txt") == "나@1 다");
    for (int i = 0; i < 25; ++i) say("말" + std::to_string(i) + "번", "답"); say("우리 대화 저장해 줘", "응.", "file.write", " > > [대화]"); const std::string many = get(home / L"메모 (2).txt"); CHECK(has(many, "말5번") && !has(many, "말4번") && has(many, "말24번"));
    CHECK(has(ctx.tasks.prompt(), pc::kTalk) && has(ctx.tasks.prompt(), pc::kLastAnswer) && has(dot::instruction(), pc::kTalk) && has(dot::instruction(), pc::kLastAnswer));
    lastAnswers(home);
    fs::remove_all(home, ec);
    std::printf(failures ? "talk_tests: %d failures\n" : "talk_tests ok\n", failures);
    return failures ? 1 : 0;
}
