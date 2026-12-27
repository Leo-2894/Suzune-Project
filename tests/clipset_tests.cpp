// 글을 클립보드에 넣기(Issue #175). 가짜 클립보드만 쓴다. 이 PC 의 클립보드는 읽지도 바꾸지도 않는다. 창·네트워크 없음.
#include <winsock2.h>
#include <cstdio>
#include "../src/clipboard.hpp"
#include "../src/commands.hpp"

static int failures = 0;
#define CHECK(c) do { if (!(c)) { std::printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); ++failures; } } while (0)
static bool has(const std::string& s, const std::string& w) { return s.find(w) != std::string::npos; }
using pc::Status;

struct Model : ChatProvider {  // 모델로 간 글을 모두 적는다
    std::string sent, act, words, text, plan;
    ChatResult reply(const std::string& i) override { sent += i + "\n"; ChatResult r{true, text}; r.taskName = act; r.taskWords = words; return r; }
    ChatResult decide(const std::string&, const std::string& i) override { sent += i + "\n"; return {true, plan}; }
    void addContext(const std::string& u, const std::string& a) override { sent += u + a + "\n"; }
    void noteContext(const std::string& n) override { sent += n + "\n"; }
};

int main() {
    std::string board = "전에 복사한 비밀"; bool works = true; int writes = 0;
    Model m; CommandContext ctx; ctx.dub.on = false;
    auto clip = std::make_shared<clipboard::Executor>(nullptr, [&] { return clipboard::Read{board.empty() ? clipboard::State::Empty : clipboard::State::Text, board}; });
    clip->write = [&](const std::string& s) { ++writes; if (works) board = s; return works; };
    ctx.tasks.use(clip);
    const auto say = [&](const std::string& in, const std::string& text, const std::string& words = {}) { m.text = text; m.act = words.empty() ? "" : "clip.set"; m.words = words; return handleInput(m, ctx, in, VoiceNote{}); };
    const auto last = [&] { return ctx.tasks.list().back(); };

    // 방금 고쳐 준 글: 모델은 자리만 가리키고 앱이 그대로 넣는다. 있던 클립보드 글과 넣은 글은 모델로 가지 않는다
    say("이 글 맞춤법 고쳐 줘: 안녕하새요", "안녕하세요.\n반가워요 > 정말."); m.sent.clear();
    ChatResult r = say("방금 고친 글 클립보드에 넣어 줘", "넣을게.", "[마지막 답]");
    CHECK(last().status == Status::Succeeded && board == "안녕하세요.\r\n반가워요 > 정말." && writes == 1 && has(debugMarkdown(ctx), "클립보드에 글을 넣었어"));
    CHECK(!has(m.sent, "비밀") && !has(m.sent, "반가워요") && !has(debugMarkdown(ctx), "비밀"));
    m.plan = "clip.set|내일 두 시 회의"; say(".내일 두 시 회의 복사해", ""); CHECK(board == "내일 두 시 회의");
    say("내일 세 시라고 복사해 줘", "응.", "내일 세 시"); CHECK(board == "내일 세 시");
    // 한 번에 고쳐서 넣어 달라고 하면 모델이 쓴 글을 보이고 묻는다. 시키지 않았으면 묻는다
    r = say("안녕하새요 고쳐서 클립보드에 넣어 줘", "응.", "안녕하세요"); CHECK(last().status == Status::Pending && has(last().why, "넣을 글: 안녕하세요") && !r.taskJson.empty() && board == "내일 세 시");
    afterApproval(m, ctx, ctx.tasks.approve(last().id, 0)); CHECK(board == "안녕하세요");
    say("안녕하세요가 맞아?", "응.", "안녕하세요"); CHECK(last().status == Status::Pending); say("클립보드에 가나 넣지 마", "응.", "가나"); CHECK(last().status == Status::Pending && board == "안녕하세요");
    say("네 마지막 답 복사해", "응.", "[마지막 답]"); CHECK(last().status == Status::Succeeded && board == "응.");  board = "안녕하세요";
    // 읽은 자료에서 나온 것은 늘 묻고, 못 넣으면 못 넣었다고 한다
    pc::Task t = ctx.tasks.propose("clip.set", "자료 글", "자료 글 복사해 줘", true); CHECK(t.status == Status::Pending && !has(pc::resultText(say::redacted(t)), "자료 글"));
    works = false; say("다라 복사해 줘", "응.", "다라"); CHECK(last().status == Status::Failed && has(last().why, "쓰고 있어서") && board == "안녕하세요"); works = true;
    clip->write = [&](const std::string&) { board = "딴 앱이 넣은 글"; return true; }; say("마바 복사해 줘", "응.", "마바"); CHECK(last().status == Status::Failed && last().fail == pc::Failure::VerifyFailed && !has(last().why, "딴 앱이"));
    CHECK(has(ctx.tasks.prompt(), "clip.set") && has(dot::instruction(), "clip.set"));
    std::printf(failures ? "clipset_tests: %d failures\n" : "clipset_tests ok\n", failures);
    return failures ? 1 : 0;
}
