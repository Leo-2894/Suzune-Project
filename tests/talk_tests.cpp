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
    fs::remove_all(home, ec);
    std::printf(failures ? "talk_tests: %d failures\n" : "talk_tests ok\n", failures);
    return failures ? 1 : 0;
}
