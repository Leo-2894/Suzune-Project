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
    const auto asks = [&](One& o, const fs::path& p, const std::string& body) { const pc::Task t = o.last(); return t.status == Status::Pending && has(t.why, "어느 답을 말한 것인지") && has(t.why, "적을 글: " + body) && !fs::exists(p / L"메모.txt"); };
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
        const fs::path s = dir(); One c(s); c.say("안녕", "반가워."); keep(c, "내가 방금 한 말 저장해 줘"); CHECK(asks(c, s, "반가워."));
    }
    // 가리킨 글이 하나로 정해질 때만 바로 한다(2차 P1). 앞의 말들, 이번 말, 바로 하는가
    using Said = std::vector<const char*>; const Said poem{"바다 시 써 줘", "겨울 노래 가사도 써 줘"}, chat{"바다 시 써 줘", "요즘 친구랑 싸워서 속상해"}, sorry{"사과 문자 뭐라고 보낼까"};
    struct Row { Said before; const char* in; bool now; };
    for (const Row& x : std::vector<Row>{
        {poem, "아까 써준 시 저장해 줘", false}, {poem, "처음에 써준 거 저장해 줘", false}, {poem, "마지막 거 말고 그 앞에 써준 거 저장해 줘", false}, {poem, "써준 시 저장해 줘", false}, {poem, "방금 전에 써준 시 저장해 줘", false}, {poem, "이전에 써준 가사 저장해 줘", false},
        {poem, "방금 써준 가사 저장해 줘", true}, {poem, "네가 써준 노래 가사를 파일로 저장해 줄래?", true}, {poem, "바로 앞에 써준 거 저장해", true}, {poem, "네 답 저장해 줘", true}, {poem, "마지막에 써 준 거 새 파일로 저장해 줘", true},
        {chat, "네가 말한 시 저장해 줘", false}, {chat, "네가 만든 시 저장해 줘", false}, {chat, "네가 추천한 책 제목 저장해 줘", false}, {chat, "방금 써준 시 저장해 줘", false}, {chat, "방금 써준 거 저장해 줘", false}, {chat, "네가 말한 거 저장해 줘", false}, {chat, "방금 한 말 저장해 줘", true}, {chat, "방금전에 네가 쓴 시 저장해 줘", false},
        {sorry, "방금 써 준 거 저장해 줘", true}, {sorry, "써준 거 저장해 줘", false}, {sorry, "방금 보낸 거 저장해 줘", false}, {sorry, "방금 답 첫 줄만 저장해 줘", false}, {sorry, "네 답 마지막 말 저장해 줘", false}, {sorry, "마지막 문장 저장해 줘", false}, {sorry, "아까 답 저장해 줘", false}, {sorry, "답 저장해 줘", false}, {sorry, "방금 문장 저장해 줘", false}, {sorry, "방금 저장한 거 저장해 줘", false}, {{"시 세 편 써 줘"}, "마지막 시 저장해 줘", false},
        {{"책 추천해 줘"}, "방금 추천한 책 저장해 줘", true}, {{"책 추천해 줘"}, "방금 추천한 책 제목 저장해 줘", false}, {{"시랑 편지 써 줘"}, "방금 써준 편지 저장해 줘", false}, {{"시랑 편지 써 줘"}, "방금 써준 거 다 저장해 줘", true}, {poem, "네가 써준 거 전부 저장해 줘", false}, {{"시 써 줘"}, "네가 써준 거 전부 저장해 줘", true}, {poem, "그거 저장해 줘", false}, {chat, "그 글 저장해 줘", false}, {chat, "그 답 저장해 줘", true}, {{"이 문장 맞춤법 봐 줘: 안녕하새요"}, "고친 문장 저장해 줘", true}, {{"한국어 문장 하나 알려 줘"}, "방금 문장 저장해 줘", true}, {{"결과 보고서 써 줘"}, "방금 써준 보고서 저장해 줘", true},
        // 앞말에 같은 낱말이 있어도 그 일을 시킨 부탁이 아니면 묻는다: 고맙다는 말, 묻는 말, "말고" 앞의 것, 거둔 말, 자기 이야기(판정 P1-3)
        {{"이거 영어로 번역해 줘: 안녕", "번역 고마워 잘 쓸게"}, "번역한 거 저장해 줘", false}, {{"이거 영어로 번역해 줘: 안녕", "번역 고마워 잘 쓸게"}, "방금 번역한 거 저장해 줘", false}, {{"시 써 줘", "시 써 줘서 고마워. 근데 나 이직해"}, "네가 써준 시 저장해 줘", false}, {{"요약해 줘서 고마워 이제 일해"}, "요약한 거 저장해 줘", false},
        {{"번역 앱 뭐가 좋아?"}, "번역한 거 저장해 줘", false}, {{"번역서 하나 추천해 줘"}, "번역한 거 저장해 줘", false}, {{"번역 앱 뭐가 좋아"}, "방금 번역한 거 저장해 줘", false}, {{"맞춤법 검사기 추천해 줘"}, "고친 글 저장해 줘", false}, {{"정리 잘하는 법 알려 줘"}, "정리한 거 저장해 줘", false}, {{"영어로 뭐라고 하면 돼?"}, "번역한 거 저장해 줘", false},
        {{"시 말고 소설 써 줘"}, "써준 시 저장해 줘", false}, {{"시 말고 소설 써 줘"}, "써준 소설 저장해 줘", true}, {{"시 언제 써?"}, "써준 시 저장해 줘", false}, {{"시는 왜 써"}, "써준 시 저장해 줘", false}, {{"요약 부탁한 적 없는데 나 회사 그만둬"}, "요약한 거 저장해 줘", false}, {{"시 써 줄래?"}, "써준 시 저장해 줘", true}, {{"요약 부탁해"}, "요약한 거 저장해 줘", true}, {{"편지 써 줘, 긴 거 말고"}, "써준 편지 저장해 줘", true}, {{"번역 말고 요약해 줘"}, "번역한 거 저장해 줘", false}, {{"번역 말고 요약해 줘"}, "요약한 거 저장해 줘", true}, {{"시 써 줘 아니 됐어"}, "써준 시 저장해 줘", false}, {{"시 좀 써 봐"}, "써준 시 저장해 줘", true}, {{"나 요즘 시 써"}, "써준 시 저장해 줘", false},
        {{"아래 글 세 줄로 요약 좀 해 줄래? 긴 글"}, "요약한 거 저장해 줘", true}, {{"이 문단 번역 부탁해"}, "번역한 거 저장해 줘", true}, {{"감사 편지 하나 써 주세요"}, "써준 편지 저장해 줘", true}, {{"생일 축하 글 써서 보여 줘"}, "써준 글 저장해 줘", true}, {{"자기소개 좀 다듬어 줄 수 있어?"}, "다듬은 거 저장해 줘", true},
        {{"환절기에 좋은 차 알려 줘"}, "지금 얘기한 내용 파일로 저장해 줘", true}, {{"환절기에 좋은 차 알려 줘"}, "방금 이야기한 거 저장해 줘", true}, {poem, "지금 얘기한 내용 저장해 줘", false}, {poem, "지금 말한 거 저장해 줘", true}, {poem, "지금 저장해 줘", false}, {{"시 써 줘"}, "지금 저장해 줘", false}, {{"시 써 줘"}, "지금까지 얘기한 내용 저장해 줘", false},
        {{"내일까지 보고서 써야 해"}, "써준 거 저장해 줘", false}, {{"내가 시 써 봤어"}, "내가 방금 쓴 시 저장해 줘", false}, {{"이거 영어로 번역해 줘: 안녕"}, "번역한 거 저장해 줘", true}}) {
        const fs::path p = dir(); One o(p); for (const char* b : x.before) o.say(b, std::string("답 ") + b); keep(o, x.in);
        const std::string body = std::string("답 ") + x.before.back(); const bool ok = x.now ? o.last().status == Status::Succeeded && get(p / L"메모.txt") == body : o.last().status == Status::Pending && has(o.last().why, body) && !fs::exists(p / L"메모.txt");
        if (!ok) std::printf("말: %s\n", x.in); CHECK(ok);
    }
    // 나눈 이야기는 모두를 말했을 때만 바로. 주제, 범위, 다른 사람을 말했으면 묻는다. 어느 쪽이든 오간 말의 수와 끝 줄을 보인다
    for (const Row& x : std::vector<Row>{
        {chat, "방금 저녁 메뉴 이야기한 거 저장해 줘", false}, {chat, "엄마랑 이야기한 거 저장해 줘", false}, {chat, "방금 한 이야기 저장해 줘", false}, {chat, "우리 대화 마지막 부분 저장해 줘", false}, {chat, "오늘 대화 저장해 줘", false}, {chat, "우리 대화에서 시 저장해 줘", false}, {chat, "네가 써준 이야기 저장해 줘", false}, {chat, "이야기 저장해 줘", false}, {chat, "네가 한 말 저장해 줘", false}, {chat, "한 말 저장해 줘", false}, {chat, "주고받은 말 저장해 줘", true},
        // 파일을 말할 때 쓰는 낱말도 이야기 바로 앞에 오면 이야깃거리다(판정 P1-4). "새 파일로"처럼 둘 곳을 말한 것은 아니다
        {chat, "이름 이야기한 거 저장해 줘", false}, {chat, "폴더 이야기한 거 저장해 줘", false}, {chat, "새 이야기 저장해 줘", false}, {chat, "파일 얘기한 거 다 저장해 줘", false}, {chat, "메모 우리 이야기한 거 저장해 줘", false}, {chat, "이야기한 이름 저장해 줘", false}, {chat, "우리 이야기한 폴더 저장해 줘", false}, {chat, "내용 이야기한 거 저장해 줘", false}, {chat, "나눈 대화 새 메모로 남겨 줘", true}, {chat, "폴더이야기한거 저장해줘", false}, {chat, "새 폴더 대화 저장해 줘", false}, {chat, "클립보드 이야기 나눈 거 저장해 줘", false},
        {chat, "지금 얘기한 내용 저장해 줘", false}, {{"안녕"}, "지금 얘기한 내용 저장해 줘", true}, {chat, "지금 우리 대화 저장해 줘", true},
        {chat, "지금까지 나눈 대화 저장해 줘", true}, {chat, "새 파일로 우리 대화 저장해 줘", true}, {chat, "새 텍스트 파일에 우리 이야기 전부 적어 줘", true}, {chat, "파일로우리대화저장해줘", true}, {chat, "지금까지 나눈 이야기 새 파일로 저장해 줘", true},
        {chat, "우리 대화 저장해 줘", true}, {chat, "지금까지 나눈 이야기 전부 저장해 줘", true}, {chat, "너랑 이야기한 거 다 파일로 저장해 줘", true}, {chat, "대화 내용 저장해 줘", true}, {{"안녕"}, "방금 한 이야기 저장해 줘", true}}) {
        const fs::path p = dir(); One o(p); for (const char* b : x.before) o.say(b, std::string("첫 줄\n답 ") + b); o.say(x.in, "저장할게.", "file.write", " > > [대화]");
        const std::string span = "오간 말 " + std::to_string(x.before.size()) + "번, 끝 줄: 답 " + x.before.back(); const bool ok = o.last().status == (x.now ? Status::Succeeded : Status::Pending) && has(o.last().why, span) && fs::exists(p / L"메모.txt") == x.now;
        if (!ok) std::printf("말: %s\n", x.in); CHECK(ok);
    }
    // 모델이 파일 이름을 "대화"로 골라도 "나눈 대화 파일로"의 대화는 이야기를 가리킨 말이다
    for (const Row& x : std::vector<Row>{{chat, "여태 나눈 대화 파일로 남겨 줘", true}, {chat, "우리 대화 파일로 저장해 줘", true}, {chat, "이름 대화 파일로 저장해 줘", false}, {chat, "저녁 대화 파일로 저장해 줘", false}}) {
        const fs::path p = dir(); One o(p); for (const char* b : x.before) o.say(b, "답"); o.say(x.in, "저장할게.", "file.write", " > 대화 > [대화]"); const bool ok = o.last().status == (x.now ? Status::Succeeded : Status::Pending) && fs::exists(p / L"대화.txt") == x.now;
        if (!ok) std::printf("말: %s\n", x.in); CHECK(ok);
    }
    // 모델이 파일 이름에서 .txt 를 빼고 적어도 "○○.txt로"는 이름이다
    for (const char* name : {"목 관리", "목 관리.txt"}) { const fs::path p = dir(); One o(p); o.say("목 아플 때 좋은 거 알려 줘", "답"); o.say("방금 답 문서에 목 관리.txt로 남겨 줘", "남길게.", "file.write", std::string("문서 > ") + name + " > [마지막 답]"); CHECK(o.last().status == Status::Succeeded && get(p / L"목 관리.txt") == "답"); }
    // 알아보고 저장하기: 찾은 것으로 한 그 답을 보이고 묻는다. 앞의 답을 대신 적지 않는다
    {
        struct Web : Model { std::string late; ChatResult search(const std::string&) override { ChatResult r{true, "웹 글"}; r.sources = {"https://gana.example/"}; return r; } ChatResult replyWeb(const std::string&, const std::string&) override { ChatResult r{true, late}; r.taskName = "file.write"; r.taskWords = " > 차 > [마지막 답]"; return r; } };
        struct Seek : Desk { bool supports(pc::Action a) const override { return a == pc::Action::Search || Desk::supports(a); } pc::Found find(pc::Action a, const std::string& w) override { return a == pc::Action::Search ? pc::Found{pc::Failure::None, "", {{w, w, "", 0, 0}}} : Desk::find(a, w); } pc::Done run(pc::Action a, const pc::Target& t) override { if (a != pc::Action::Search) return Desk::run(a, t); pc::Done d; d.material = "웹 글"; d.sources = {"https://gana.example/"}; return d; } };
        const fs::path p = dir(); Web m; m.late = "생강차가 좋아."; CommandContext c; c.dub.on = false; auto d = std::make_shared<Seek>(); d->fx = std::make_shared<files::FileExecutor>(nullptr, std::vector<files::Root>{{{L"문서"}, p.wstring()}}, std::vector<std::wstring>{}); c.tasks.use(d);
        m.text = "안녕!"; handleInput(m, c, "안녕", VoiceNote{}); m.text = "찾아볼게."; m.act = "search"; m.words = "목에 좋은 차"; const ChatResult r = handleInput(m, c, "목에 좋은 차 알아봐서 저장해 줘", VoiceNote{});
        const pc::Task t = c.tasks.list().back(); CHECK(t.status == Status::Pending && has(t.why, "적을 글: 생강차가 좋아.") && !r.taskJson.empty() && !fs::exists(p / L"차.txt")); c.tasks.approve(t.id, 0); CHECK(get(p / L"차.txt") == "생강차가 좋아.");
        m.plan = "search|목에 좋은 차\nfile.write| > 차 둘 > [마지막 답]"; m.late = "배숙도 좋아."; m.act.clear(); ChatResult s = handleInput(m, c, ".목에 좋은 차 알아보고 차 둘에 저장해", VoiceNote{});
        for (int i = 0; i < 3 && c.tasks.list().back().status == Status::Pending && !has(c.tasks.list().back().why, "배숙"); ++i) afterApproval(m, c, c.tasks.approve(c.tasks.list().back().id, 0));
        CHECK(c.tasks.list().back().status == Status::Pending && has(c.tasks.list().back().why, "적을 글: 배숙도 좋아.") && !fs::exists(p / L"차 둘.txt"));
        c.tasks.approve(c.tasks.list().back().id, 0); CHECK(get(p / L"차 둘.txt") == "배숙도 좋아.\r\n\r\n출처:\r\n- https://gana.example/");  // 조사해서 남기는 글에는 출처도 적는다(#175)
        // 알아보고 적어 달라는 말은 찾으라고 시킨 말이라, 묻는 것은 적을 글 하나뿐이다
        int k = 0; for (const char* in : {".쑥차 효능 알아보고 쑥에 적어 줘", ".쑥차 효능 찾아보고 쑥에 저장해", ".쑥차 효능 검색하고 쑥에 메모해 줘", ".쑥차 효능 알아봐서 쑥 파일로 남겨 줘"}) {
            m.plan = "search|쑥차 효능\nfile.write| > 쑥 > [마지막 답]"; m.late = "쑥 " + std::to_string(++k) + "번"; handleInput(m, c, in, VoiceNote{}); const pc::Task one = c.tasks.list().back(); if (!has(one.why, "적을 글: " + m.late)) std::printf("말: %s\n", in); CHECK(one.status == Status::Pending && has(one.why, "적을 글: " + m.late)); c.tasks.expire();
        }
    }
    {   // 다짐뿐인 말은 마지막 답이라고 해도 적지 않는다(#175)
        const fs::path p = dir(); One o(p); o.say("매실차 효능이 뭐야", "잠깐만, 살펴보고 정리해 줄게."); o.say("방금 답 저장해 줘", "저장할게.", "file.write", " > 차 > [마지막 답]"); CHECK(o.last().status == Status::Rejected && has(o.last().why, "적을 답이 아직 없어") && !fs::exists(p / L"차.txt"));
    }
    // 다짐을 적어 달라고 한 글은 거절하지 않는다. 찾아서 적으라는 말이면 다짐은 답이 아니다(#175)
    struct Vow { const char *in, *act, *words; bool ok; };
    for (const bool dot : {false, true}) for (const Vow& v : {Vow{"내일까지 확인하겠다고 답장.txt에 적어 줘", "file.write", " > 답장 > 내일까지 확인하겠습니다.", true}, Vow{"집은 내가 알아본다고 새 파일에 써 줘", "file.write", " > 집 > 집은 제가 알아보겠습니다.", true}, Vow{"이모한테 보낼 답장 하나 지어서 저장해 줘", "file.write", " > 답장 > 네, 읽어 볼게요.", true},
            Vow{"일지.txt에 서랍 정리하겠다고 덧붙여 줘", "file.append", "일지.txt > 서랍을 정리하겠습니다.", true}, Vow{"지금 찾는 중이라고 공손하게 써서 복사해 줘", "clip.set", "지금 찾는 중입니다.", true},
            Vow{"쑥차 효능 찾아서 저장해 줘", "file.write", " > 쑥 > 찾아볼게.", false}, Vow{"쑥차가 좋다고 하던데 효능 적어 줘", "file.write", " > 쑥 > 알아볼게.", false}, Vow{"늦는다고 답장 써서 저장해 줘", "file.write", " > 답장 > 바로 적어 볼게.", false}, Vow{"일지.txt에 어제 날씨 덧붙여 줘", "file.append", "일지.txt > 확인해 볼게.", false}, Vow{"쑥차 효능 복사해 줘", "clip.set", "찾아보겠습니다.", false},
            Vow{"방앗간이 문을 닫는다는 소식 적어 줘", "file.write", " > 소식 > 찾아볼게.", false}, Vow{"기차표 값이 오른다는데 얼마인지 적어 줘", "file.write", " > 값 > 확인해 볼게.", false}, Vow{"표는 내가 찾아본다는 말 메모로 남겨 줘", "file.write", " > 메모 > 표는 내가 찾아볼게.", true}, Vow{"저녁에 살펴보겠다고 메모 좀 해 줘", "file.write", " > 메모 > 저녁에 살펴보겠습니다.", true}}) {
        const fs::path p = dir(); std::ofstream(p / L"일지.txt") << "앞줄\n"; One o(p); o.m.plan = std::string(v.act) + "|" + v.words; o.say((dot ? "." : "") + std::string(v.in), "그럴게.", v.act, v.words);
        const bool ok = o.last().status == Status::Pending || o.last().status == Status::Succeeded; if (ok != v.ok) { std::printf("다짐 적기 %d: %s → %s\n", dot, v.in, o.last().why.c_str()); ++failures; }
    }
    for (const Vow& v : {Vow{"가게에 곧 확인하겠다고 답장 문구 써 줘", "", "네, 곧 확인하겠습니다.", true}, Vow{"쑥차 효능 알려 줘", "", "찾아볼게.", false}}) {
        const fs::path p = dir(); One o(p); o.say(v.in, v.words); o.say("방금 답 저장해 줘", "저장할게.", "file.write", " > 글 > [마지막 답]"); CHECK((o.last().status == Status::Rejected) != v.ok);
    }
    // 자료를 받고도 "찾아보겠다"는 말만 오면 한 번 다시 받고, 그래도 그러면 답하지 못했다고 한다. 그 말을 적지도, 했다고도 하지 않는다(#175)
    for (const char* s : {"찾아볼게.", "알겠어. 잠깐만 기다려 줘. 바로 확인해 볼게!", "네, 자료를 살펴보고 정리해 드리겠습니다.", "[scene:none] 화면을 본다.\n지금 알아보는 중이야…", "그럼 하나씩 읽어 볼까?", "자료를 살펴보는 중이야.", "찾은 글을 정리하는 중이에요.", "내용을 읽어 보는 중입니다. 잠깐만!", "식물원 여는 시간을 찾아보는 중이야.", "식물원이 월요일에 여는지 찾아보겠습니다.", "강릉에서 유명한 빵집 알아보는 중이야.", "비가 많은 달을 검색하는 중이에요.", "그 노래는 지금 찾아보는 중이야.", "표가 남았는지 알아보겠어요."}) CHECK(answercheck::onlyPromise(CommandContext::plain(s)));
    for (const char* s : {"", "응.", "생강차가 좋아.", "찾아봤는데 생강차가 좋대. 더 알아볼게.", "관련 글을 못 찾겠어. 다시 찾아볼게.", "답은 7이야. 적어 둘게.", "제목은 '봄밤'이야. 말해 줄게.", "비가 오니까 우산 챙겨. 또 알려 줄게.", "내일 비가 오겠어.", "답장 고마워, 잘 쓸게.", "산책하기 좋은 날이겠어요.", "오늘은 여기까지 할게.", "배숙을 마셔 볼까?", "그 집은 지금 공사 중이야.", "지금은 내부 정리 중이야.", "소방서가 아직 불난 까닭을 조사 중이야.", "구청에서 서류를 확인하는 중입니다.", "감독이 새 배우를 찾는 중이래. 아직 고르는 중이야.", "아직 확인 중이야.", "변호사가 자료를 살펴보는 중이야.", "협회에서 곧 정리하겠습니다.", "면사무소가 자료를 정리 중이야.", "경찰은 아직 까닭을 찾는 중이야.", "소방대가 불이 왜 났는지 알아보는 중이야.", "구청에서 잃어버린 개를 찾는 중입니다.", "협회가 새 장소를 찾아보겠습니다.", "아직 길 잃은 사람을 찾는 중이야."}) if (answercheck::onlyPromise(s)) { std::printf("답을 다짐으로 봄: %s\n", s); ++failures; }
    {
        struct Web : Model { std::vector<std::string> late; size_t webs = 0; std::string name, to, asked; ChatResult replyWeb(const std::string& in, const std::string&) override { asked += in + "\n"; ChatResult r{true, late[(std::min)(webs++, late.size() - 1)]}; r.taskName = name; r.taskWords = to; return r; } };
        struct Seek : Desk { bool supports(pc::Action a) const override { return a == pc::Action::Search || Desk::supports(a); } pc::Found find(pc::Action a, const std::string& w) override { return a == pc::Action::Search ? pc::Found{pc::Failure::None, "", {{w, w, "", 0, 0}}} : Desk::find(a, w); } pc::Done run(pc::Action a, const pc::Target& t) override { if (a != pc::Action::Search) return Desk::run(a, t); pc::Done d; d.material = "웹 글"; d.sources = {"https://gana.example/"}; return d; } };
        const auto files = [](const fs::path& p) { size_t n = 0; for (const auto& e : fs::recursive_directory_iterator(p)) n += e.is_regular_file(); return n; };
        {   // 남의 일을 알려 준 짧은 답은 다시 부르지 않고 그대로 보인다(#175)
            Web m; CommandContext c; c.dub.on = false; auto d = std::make_shared<Seek>(); d->fx = std::make_shared<files::FileExecutor>(nullptr, std::vector<files::Root>{{{L"문서"}, dir().wstring()}}, std::vector<std::wstring>{}); c.tasks.use(d); m.late = {"소방서가 아직 까닭을 조사 중이야."}; m.text = "찾아볼게."; m.act = "search"; m.words = "시장 불난 까닭";
            const ChatResult r = handleInput(m, c, "시장 불난 까닭 알아보고 알려 줘", VoiceNote{}); CHECK(r.ok && r.text == "소방서가 아직 까닭을 조사 중이야." && m.webs == 1);
            m.webs = 0; m.late = {"식물원 여는 시간을 찾아보는 중이야.", "아홉 시에 열어."}; m.words = "식물원 여는 시간"; const ChatResult again = handleInput(m, c, "식물원 여는 시간 찾아서 알려 줘", VoiceNote{}); CHECK(again.ok && again.text == "아홉 시에 열어." && m.webs == 2);  // 찾는 것을 적은 다짐도 다짐이다
        }
        // 묻는 말의 "…다고, …라는"은 불러 준 글이 아니다: 다짐뿐이면 다시 받는다. 적어 달라고 한 다짐은 그대로 답이다(#175)
        struct Heard { const char *in, *late; bool again; };
        for (const bool dot : {false, true}) for (const Heard& h : {Heard{"방앗간이 문을 닫는다는 이야기 알려 줘", "찾아볼게.", true}, Heard{"쑥차가 몸에 좋다고 하는 까닭이 뭐야", "바로 확인해 보겠습니다.", true}, Heard{"옛날엔 소금이 돈이었다고 책에 써 있던데 진짜야?", "알아볼게.", true}, Heard{"'봄밤'이라는 노래 누가 불렀어?", "잠깐만, 찾아볼게.", true}, Heard{"기차표 값이 오른다는데 언제야?", "살펴볼게.", true}, Heard{"가게 간판을 바꾼다는 글 봤는데 왜 바꿔", "알아볼게.", true},
                Heard{"이 글에 모레까지 확인하겠다고 답장 써 줘", "모레까지 확인하겠습니다.", false}, Heard{"이 쪽지에 내가 알아본다는 답 한 줄 적어 줘", "내가 알아볼게.", false}, Heard{"이 공지에 달 안내 문구 하나 지어 줘", "지금 조사하는 중입니다.", false}, Heard{"방앗간이 문을 닫는다는 이야기 알려 줘", "구청이 까닭을 조사 중이야.", false}}) {
            Web m; CommandContext c; c.dub.on = false; auto d = std::make_shared<Seek>(); d->fx = std::make_shared<files::FileExecutor>(nullptr, std::vector<files::Root>{{{L"문서"}, dir().wstring()}}, std::vector<std::wstring>{}); c.tasks.use(d);
            m.late = {h.late, "내용은 세 가지야."}; m.text = "잠깐만."; m.act = "search"; m.words = h.in; m.plan = std::string("search|") + h.in;
            ChatResult r = handleInput(m, c, (dot ? "." : "") + std::string(h.in), VoiceNote{}); if (c.tasks.list().back().status == Status::Pending) r = afterApproval(m, c, c.tasks.approve(c.tasks.list().back().id, 0));
            if (!r.ok || m.webs != (h.again ? 2u : 1u) || r.text != (h.again ? "내용은 세 가지야." : h.late)) { std::printf("다짐 %d: %s → %zu번 [%s]\n", dot, h.in, m.webs, r.text.c_str()); ++failures; }
        }
        for (const bool same : {false, true}) for (const bool saves : {false, true}) for (const bool dot : {false, true}) for (const bool comes : {false, true}) {  // same: 같은 찾기를 또 제안하며 다짐만 한다
            if (same && saves && !dot) continue;
            const fs::path p = dir(); Web m; CommandContext c; c.dub.on = false; auto d = std::make_shared<Seek>(); d->fx = std::make_shared<files::FileExecutor>(nullptr, std::vector<files::Root>{{{L"문서"}, p.wstring()}}, std::vector<std::wstring>{}); c.tasks.use(d);
            m.text = "바람이 분다"; handleInput(m, c, "시 써 줘", VoiceNote{});
            m.late = {"알았어. 찾아볼게.", comes ? "매실차가 좋아." : "잠깐만, 확인해 볼게."}; if (saves && !dot) { m.name = "file.write"; m.to = " > 차 > [마지막 답]"; } else if (same) { m.name = "search"; m.to = "소화에 좋은 차"; }
            m.text = "찾아볼게."; m.act = "search"; m.words = "소화에 좋은 차"; m.plan = std::string("search|소화에 좋은 차") + (saves ? "\nfile.write| > 차 > [마지막 답]" : "");
            ChatResult r = handleInput(m, c, std::string(dot ? "." : "") + "소화에 좋은 차 " + (saves ? "알아봐서 저장해 줘" : "알아보고 알려 줘"), VoiceNote{});
            if (dot && c.tasks.list().back().status == Status::Pending && c.tasks.list().back().action == pc::Action::Search) r = afterApproval(m, c, c.tasks.approve(c.tasks.list().back().id, 0));
            const std::string all = r.first + "\n" + r.text + "\n" + r.notice; const pc::Task t = c.tasks.list().back();
            if (m.webs != 2 || r.ok != comes) std::printf("저장 %d 점 %d 옴 %d: %zu번 [%s]\n", saves, dot, comes, m.webs, all.c_str());
            CHECK(m.webs == 2 && r.ok == comes && !has(r.text, "확인해 볼게") && has(m.asked, "자료는 이미 받았어"));
            if (comes) CHECK(r.text == "매실차가 좋아." && (!saves || (t.status == Status::Pending && has(t.why, "적을 글: 매실차가 좋아."))));
            else CHECK(has(r.text, "답하지 못했어") && t.action == pc::Action::Search && r.taskJson.empty() && !has(all, "적었어.") && (!saves || !dot || has(all, "글을 적지 않았어")));
            CHECK(files(p) == 0);
        }
        for (const bool comes : {false, true}) {   // 읽은 뒤에 같은 읽기를 또 제안하며 다짐만 해도 다시 받는다. 승인 칸은 생기지 않는다
            struct Eyes : Model { std::vector<std::string> late; size_t reads = 0; ChatResult replyScreen(const std::string&, const std::string&) override { ChatResult r{true, late[(std::min)(reads++, late.size() - 1)]}; r.taskName = "read"; r.taskWords = "같은 창"; return r; } };
            Eyes m; m.late = {"다시 읽어 볼게.", comes ? "창에는 할 일이 셋 있어." : "잠깐만, 살펴볼게."}; CommandContext c; c.dub.on = false; c.tasks.use(std::make_shared<Seek>());
            pc::Task t; t.id = 1; t.action = pc::actionOf("read"); t.status = Status::Succeeded; t.input = "이 창에 뭐라고 적혀 있어?"; t.material = "앱: memo\n---\n할 일 셋"; const ChatResult r = materialReply(m, c, t, 0);
            CHECK(m.reads == 2 && r.ok == comes && has(r.text, comes ? "할 일이 셋 있어." : "답하지 못했어") && r.taskJson.empty() && c.tasks.list().empty());
        }
        {   // 부탁 하나 5회 안에서만 다시 받는다. 답이 온 것은 한 번이면 된다
            const fs::path p = dir(); Web m; CommandContext c; c.dub.on = false; auto d = std::make_shared<Seek>(); d->fx = std::make_shared<files::FileExecutor>(nullptr, std::vector<files::Root>{{{L"문서"}, p.wstring()}}, std::vector<std::wstring>{}); c.tasks.use(d);
            m.late = {"매실차가 좋아. 더 찾아볼게."}; m.text = "찾아볼게."; m.act = "search"; m.words = "소화에 좋은 차"; CHECK(handleInput(m, c, "소화에 좋은 차 알아봐 줘", VoiceNote{}).ok && m.webs == 1);
            const pc::Task found = c.tasks.list().back(); m.webs = 0; m.late = {"찾아볼게."}; const auto five = std::make_shared<frame::Job>(); const Working w(five); for (int i = 0; i < 4; ++i) five->count(); const ChatResult r = materialReply(m, c, found, 0); CHECK(!r.ok && m.webs == 1 && !has(r.text, "찾아볼게"));
        }
    }
    // 파일 이름은 "○○로"처럼 이름으로 말했을 때만 이름이다. 가리킨 글의 이름이면 앞의 부탁과 맞아야 한다
    {
        const fs::path p = dir(); One o(p); for (const char* b : chat) o.say(b, "답"); o.say("네 답 문서 폴더에 고민으로 저장해 줘", "응.", "file.write", "문서 > 고민 > [마지막 답]"); CHECK(get(p / L"고민.txt") == "답");
        o.say("방금 저장한 글 고민 둘로도 저장해 줘", "응.", "file.write", " > 고민 둘 > [마지막 답]"); CHECK(get(p / L"고민 둘.txt") == "답");
        keep(o, "방금 저장한 편지 저장해 줘"); CHECK(asks(o, p, "답"));
        const fs::path q = dir(); One r(q); { std::lock_guard<std::mutex> lk(r.ctx.mu); ++r.ctx.heard; logTurn(r.ctx, Turn{"화면 봐 줘 [화면 자료: 창]", true, "표가 있어.", {}, "때"}); }
        keep(r, "네가 말한 시 저장해 줘"); CHECK(asks(r, q, "표가 있어."));
        o.say("그렇구나", "응."); o.say("방금 말한 시 저장해 줘", "응.", "file.write", " > 시 > [마지막 답]"); CHECK(o.last().status == Status::Pending);
    }
    if (pc::actionOf("clip.set") != pc::Action::Unknown) for (const Row& x : std::vector<Row>{{chat, "방금 저녁 메뉴 이야기한 거 클립보드에 넣어 줘", false}, {chat, "엄마랑 이야기한 거 클립보드에 넣어 줘", false}, {chat, "우리 대화 클립보드에 넣어 줘", true}}) {
        One o(dir()); for (const char* b : x.before) o.say(b, "답"); const ChatResult r = o.say(x.in, "넣을게.", "clip.set", "[대화]");
        CHECK(o.last().status == (x.now ? Status::Succeeded : Status::Pending) && o.d->board.empty() != x.now && has(r.notice, "오간 말 2번, 끝 줄: 답"));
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
    ChatResult r = say("지금까지 한 이야기 고양이 파일로 저장해 줘", "저장할게.", "file.write", " > 고양이 > [대화]");
    CHECK(get(home / L"고양이.txt") == "나: 고양이 이름 뭐가 좋아?\r\n가나: 콩이 어때? 값은 a > b\\n 그대로.\r\n\r\n나: 그거 좋다\r\n가나: 두부도 있어.");  // 맥락을 지우기 전의 말과 지문, `.` 명령은 없다
    CHECK(!has(m.sent, "콩이") && !has(m.sent, "두부") && !has(r.notice, "콩이") && !has(debugMarkdown(ctx).substr(debugMarkdown(ctx).rfind("고양이 파일로")), "콩이"));  // 대화를 모델로 다시 보내지 않는다
    // 마지막 답만, `.` 명령으로도. 모델이 멋대로 고르면 글을 보이고 묻고, 승인하면 보인 그대로 적는다
    say("시 써 줘", "바람이 분다\n\n꽃이 핀다"); m.plan = "file.write| > 시 > [마지막 답]"; say(".방금 써준 시 저장해", ""); CHECK(get(home / L"시.txt") == "바람이 분다\r\n\r\n꽃이 핀다");
    r = say("이거 저장해 줘", "응.", "file.write", " > > [대화]"); pc::Task t = ctx.tasks.list().back(); CHECK(t.status == pc::Status::Pending && has(t.why, "적을 글: 나: 고양이") && !fs::exists(home / L"메모.txt") && !r.taskJson.empty());
    afterApproval(m, ctx, ctx.tasks.approve(t.id, 0)); const std::string kept = get(home / L"메모.txt"); CHECK(has(kept, "꽃이 핀다") && !has(kept, "이거 저장"));
    // 적을 글 속의 @1 은 앞 단계의 결과가 아니다
    m.plan = "file.write| > 메일 > 가@1 나"; say(".메일에 가@1 나 적어", ""); CHECK(get(home / L"메일.txt") == "가@1 나");
    m.plan = "file.write| > 하나 > 가\nfile.write| > 둘 > 나@1 다"; say(".하나에 가 적고 둘에 나@1 다 적어", ""); CHECK(get(home / L"하나.txt") == "가" && get(home / L"둘.txt") == "나@1 다");
    for (int i = 0; i < 25; ++i) say("말" + std::to_string(i) + "번", "답"); say("우리 대화 저장해 줘", "응.", "file.write", " > > [대화]"); const std::string many = get(home / L"메모 (2).txt"); CHECK(has(many, "말5번") && !has(many, "말4번") && has(many, "말24번") && has(ctx.tasks.list().back().why, "오간 말 20번(그 앞의 것은 빠졌어), 끝 줄: 답"));
    CHECK(has(ctx.tasks.prompt(), pc::kTalk) && has(ctx.tasks.prompt(), pc::kLastAnswer) && has(dot::instruction(), pc::kTalk) && has(dot::instruction(), pc::kLastAnswer));
    lastAnswers(home);
    fs::remove_all(home, ec);
    std::printf(failures ? "talk_tests: %d failures\n" : "talk_tests ok\n", failures);
    return failures ? 1 : 0;
}
