// PC 작업과 승인(Issue #121 ①). 가짜 실행기(pc::FakeExecutor)와 가짜 HTTP 계층만 쓴다. 실제 앱 실행·창 읽기·웹 검색·네트워크 없음.
#include <cstdio>
#include <fstream>
#include <iterator>
#include <memory>
#include <string>
#include "../src/memory.hpp"
#include "../src/commands.hpp"
#include "../src/tasks.hpp"

static int failures = 0;
#define CHECK(c) do { if (!(c)) { std::printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); ++failures; } } while (0)

struct FakeHttp : HttpTransport {  // 받은 요청을 모두 기록하고 정한 답을 돌려준다
    std::vector<std::string> bodies; std::string content, later;  // later: 자료가 든 요청에 하는 답(비면 content)
    HttpResponse post(const std::string&, const std::string& b) override {
        bodies.push_back(b); HttpResponse r; r.status = 200; r.body = "{\"message\":{\"content\":\"" + jsonEscape(!later.empty() && b.find("웹비밀77") != std::string::npos ? later : content) + "\"}}"; return r;
    }
};
static bool has(const std::string& s, const char* w) { return s.find(w) != std::string::npos; }
static std::string read(const char* path) { std::ifstream f(path, std::ios::binary); return std::string(std::istreambuf_iterator<char>(f), {}); }

int main() {
    using namespace pc;
    auto fresh = [](std::shared_ptr<FakeExecutor>& fake) { auto b = std::make_unique<TaskBook>(); fake = std::make_shared<FakeExecutor>(); b->use(fake); return b; };
    std::shared_ptr<FakeExecutor> fake;

    // ---- 제안 줄 떼기: 화면·맥락에 남지 않는다(PC-10) ----
    {
        ChatResult r{true, "알았어, 열어 볼게.\n[task:launch] 메모장"}; splitMemory(r);
        CHECK(r.text == "알았어, 열어 볼게." && r.taskName == "launch" && r.taskWords == "메모장");
        ChatResult m{true, "응.\n[task:launch] 메모장\n[mem:new] 사용자는 메모를 자주 한다"}; splitMemory(m);
        CHECK(m.text == "응." && m.taskName == "launch" && m.mem == "사용자는 메모를 자주 한다");
        ChatResult two{true, "둘 다?\n[TASK:Focus] 크롬\n[task:launch] 메모장"}; splitMemory(two);
        CHECK(two.text == "둘 다?" && two.taskName == "focus" && two.taskWords == "크롬");  // 첫 줄만 쓰고 모두 뗀다
        ChatResult bad{true, "음.\n[task] 메모장"}; splitMemory(bad);
        CHECK(bad.text == "음." && bad.taskName == "?");  // 틀린 표시도 떼고, 동작 이름은 없어 기본 거부된다
        ChatResult mid{true, "좋아 [task:read] 지금 창"}; splitMemory(mid);
        CHECK(mid.text == "좋아" && mid.taskName == "read");
        ChatResult none{true, "그냥 잡담이야."}; splitMemory(none);
        CHECK(none.text == "그냥 잡담이야." && none.taskName.empty());
    }

    // ---- PC-01 기본 거부 ----
    {
        TaskBook plain;  // 기본 실행기는 아무 동작도 지원하지 않는다
        CHECK(plain.prompt().empty());
        const Task t = plain.propose("launch", "메모장", "메모장 열어 줘", false);
        CHECK(t.status == Status::Rejected && t.fail == Failure::Unsupported && !t.why.empty());
        auto b = fresh(fake);
        CHECK(has(b->prompt(), "[task:") && has(b->prompt(), "launch") && has(b->prompt(), "search"));
        for (const char* name : {"delete", "?", "settings", "open_url"}) {
            const Task u = b->propose(name, "무언가", "무언가 해 줘", false);
            CHECK(u.status == Status::Rejected && u.fail == Failure::Unsupported && has(resultText(u), "동작 표에 없는"));
        }
        CHECK(b->propose("launch", "없는앱", "없는앱 열어", false).fail == Failure::NoTarget);
        const Task admin = b->propose("launch", "관리자앱", "관리자앱 열어", false);
        CHECK(admin.status == Status::Failed && admin.fail == Failure::NoPermission && has(resultText(admin), "권한 부족"));
        CHECK(b->propose("launch", "  ", "열어", false).fail == Failure::NoTarget);
        CHECK(fake->runs == 0);
    }

    {   // 라운드 3 판정 R3-1: "A 켜 줘 B 안 켜도 돼"의 B가 설치된 앱이나 목록 사이트의 이름일 때만 A를 바로 켠다. 앱 목록은 정해 둔 것이다
        struct Menu : FakeExecutor {
            int looks = 0;  // 앱을 찾은 횟수. 제품에서는 한 번이 시작 메뉴 읽기 한 번이다
            Found find(Action a, const std::string& w) override {
                if (a != Action::Launch) return FakeExecutor::find(a, w);
                ++looks; std::string n = squash(saidName(w)); if (endsWith(n, "앱")) n.resize(n.size() - 3);  // 제품의 keysFor 처럼 "앱"을 떼고 찾는다
                if (n == "디스코드" || n == "디코" || n == "discord") return {Failure::None, "", {{"Discord", "d.exe", "", 0, 0}}};
                if (n == "관리자도구") return {Failure::NoPermission, "관리자 권한", {}};
                for (const char* app : {"메모장", "사진 뷰어", "왓츠앱", "설치 취소"}) if (squash(app).find(n) != std::string::npos) return {Failure::None, "", {{app, std::string(app) + ".exe", "", 0, 0}}};
                return {Failure::NoTarget, "없어", {}};
            }
        };
        auto menu = std::make_shared<Menu>(); auto b = std::make_unique<TaskBook>(); b->use(menu); b->site = [](const std::string& n) { return n == "네이버"; };
        const auto ask = [&](const char* a, const char* words, const char* s, Status want, int looks) { menu->looks = 0; const Task t = b->propose(a, words, s, false); const bool ok = t.status == want && menu->looks <= looks; if (!ok) std::printf("  앱 이름: %s (%d번 찾음)\n", s, menu->looks); CHECK(ok); };
        for (const char* s : {"메모장 켜 줘 디스코드 안 켜도 돼", "메모장 켜 줘 디코 켤 필요 없어", "메모장 켜 줘 사진 뷰어 안 켜도 돼", "메모장 켜 줘 왓츠앱 안 켜도 돼", "메모장 켜 줘 네이버 안 켜도 돼"}) ask("launch", "메모장", s, Status::Succeeded, 4);  // 세 번과 원래 하던 대상 찾기 한 번
        for (const char* s : {"메모장 켜 줘 취소 안 켜도 돼", "메모장 켜 줘 스톱 안 켜도 돼", "메모장 켜 줘 스톱 에잇 잠만 이제 안 켜도 돼", "메모장 켜 줘 뷰어 안 켜도 돼", "메모장 켜 줘 그 창 안 켜도 돼", "메모장 켜 줘 취소 앱 안 켜도 돼", "메모장 켜 줘 스톱 앱 안 켜도 돼", "메모장 켜 줘 그 앱은 안 켜도 돼", "메모장 켜 줘 해당 앱 안 켜도 돼", "메모장 켜 줘 관리자 도구 안 켜도 돼", "메모장 켜 줘 없는것 안 켜도 돼"}) ask("launch", "메모장", s, Status::Pending, 4);
        for (const char* s : {"디스코드 켜 줘 디코 안 켜도 돼", "디스코드 켜 줘 discord 안 켜도 돼"}) ask("launch", "디스코드 > Discord", s, Status::Pending, 4);  // 같은 앱을 달리 부른 말
        ask("window.min", "크롬", "크롬 창 내려 줘 그 앱 안 내려도 돼", Status::Pending, 3); ask("window.min", "크롬", "크롬 창 내려 줘 뷰 앱 안 내려도 돼", Status::Pending, 3);
        ask("launch", "디코", "디코 켜 줘 디스코드 안 켜도 돼", Status::Pending, 4); ask("focus", "디스코드", "디스코드 창 띄워 줘 디코 안 띄워도 돼", Status::Pending, 3);
        ask("volume.up", "", "볼륨 올려 줘 스톱 안 올려도 돼", Status::Pending, 3); ask("volume.up", "", "볼륨 올려 줘 밝기 안 올려도 돼", Status::Succeeded, 0);
        menu->looks = 0; CHECK(b->propose("launch", "메모장", "메모장 켜 줘 디스코드 안 켜도 돼", true).status == Status::Pending && menu->looks == 1);  // 자료가 든 호출은 이름을 찾아 보지 않고 묻는다
        for (const char* s : {"메모장 켜 줘", "메모장 켜 줄래?", "메모장 켜 줘 다른 앱은 안 켜도 돼", "메모장 켜 줘 심심해"}) ask("launch", "메모장", s, Status::Succeeded, 1);  // 평소 부탁에서는 더 찾지 않는다
    }

    // ---- 동작 표의 승인 열 ----
    {
        auto b = fresh(fake);
        const Task direct = b->propose("launch", "메모장", "메모장 좀 열어 줘", false);  // 직접 부탁, 후보 하나
        CHECK(direct.status == Status::Succeeded && direct.origin == Origin::User && fake->runs == 1 && has(resultText(direct), "작업 완료"));
        CHECK(b->propose("focus", "크롬", ".크롬 앞으로", false).status == Status::Succeeded && fake->runs == 2);  // '.' 명시 요청도 같은 정책
        const Task suggested = b->propose("launch", "메모장", "메모할 게 있는데", false);  // 입력에 대상이 없다: 모델 제안
        CHECK(suggested.status == Status::Pending && suggested.origin == Origin::Model);
        CHECK(b->propose("launch", "앱둘", "앱둘 열어", false).status == Status::Pending);  // 후보 여럿
        CHECK(b->propose("launch", "메모장", "메모장 열어", true).status == Status::Pending);  // 외부 자료가 든 호출
        CHECK(b->propose("read", "지금 창", "지금 창 읽어 줘", false).status == Status::Pending);  // 대화 부탁의 창 읽기는 승인
        CHECK(b->propose("search", "오늘 날씨 서울", "서울 날씨 검색해 줘", false).status == Status::Succeeded);
        CHECK(b->propose("search", "오늘 날씨", "오늘 날씨 어때", true).status == Status::Pending);
        CHECK(b->propose("search", "주가", "심심해", false).status == Status::Pending);  // 부탁하지 않은 검색
        CHECK(fake->runs == 3);
        const Task fail = b->propose("launch", "실패앱", "실패앱 열어", false), check = b->propose("launch", "확인실패앱", "확인실패앱 열어", false);
        CHECK(fail.status == Status::Failed && fail.fail == Failure::ExecFailed && has(resultText(fail), "실행 실패") && !has(resultText(fail), "완료"));
        CHECK(check.status == Status::Failed && check.fail == Failure::VerifyFailed && has(resultText(check), "확인 실패"));
    }

    // ---- PC-02 거절·취소·만료·대상 변경은 실행되지 않는다 ----
    {
        auto b = fresh(fake); long long now = 1000; b->nowMs = [&] { return now; };
        const Task a = b->propose("read", "지금 창", "지금 창 읽어", false);
        CHECK(b->cancel(a.id).status == Status::Cancelled);
        CHECK(b->approve(a.id, 0).status == Status::Cancelled && fake->runs == 0);
        const Task e = b->propose("read", "지금 창", "지금 창 읽어", false);
        b->expire();
        CHECK(b->approve(e.id, 0).status == Status::Expired && fake->runs == 0);
        const Task late = b->propose("read", "지금 창", "지금 창 읽어", false);
        now += kApprovalMs + 1;
        CHECK(b->approve(late.id, 0).status == Status::Expired && fake->runs == 0);
        const Task moved = b->propose("read", "바뀜 창", "바뀜 창 읽어", false);  // 찾을 때마다 다른 창이 나온다
        const Task again = b->approve(moved.id, 0);
        CHECK(again.status == Status::Pending && has(again.why, "바뀌") && fake->runs == 0);  // 실행하지 않고 다시 묻는다
        CHECK(b->approve(moved.id, 0).status == Status::Pending && fake->runs == 0);
        const Task gone = b->propose("read", "지금 창", "지금 창 읽어", false);
        CHECK(b->approve(gone.id, 5).status == Status::Pending && fake->runs == 0);  // 없는 후보
        CHECK(b->approve(999, 0).status == Status::Failed && fake->runs == 0);  // 없는 작업
        const Task ok = b->approve(gone.id, 0);
        CHECK(ok.status == Status::Succeeded && fake->runs == 1);
        CHECK(b->approve(gone.id, 0).status == Status::Succeeded && fake->runs == 1);  // 두 번 실행하지 않는다
        CHECK(b->cancel(gone.id).status == Status::Succeeded);
        // #126 범위 0-3: 이미 끝난(성공·실패·취소·만료) 작업을 다시 누르면 "이미 끝난 작업"이고, 자료로 답하는 모델 호출을 하지 않는다
        CHECK(answersWithMaterial(ok));
        const Task failed = b->propose("read", "실패 창", "실패 창 읽어", false);
        b->approve(failed.id, 0);
        for (long long id : {gone.id, failed.id, a.id, e.id, late.id}) {
            const Task re = b->approve(id, 0), rc = b->cancel(id);
            CHECK(re.already && rc.already && has(resultText(re), "이미 끝난 작업") && has(resultText(rc), "이미 끝난 작업") && !answersWithMaterial(re));
        }
        CHECK(!ok.already && fake->runs == 2);
        const Task pick = b->propose("launch", "앱둘", "앱둘 열어", false);
        const Task second = b->approve(pick.id, 1);
        CHECK(second.status == Status::Succeeded && second.target.path == "모의:앱둘#2" && fake->runs == 3);  // 고른 후보 그대로
    }

    // ---- 음성 승인: #131 §3 음성 열이 #126 VO-05 의 "항상 승인"을 대체한다. 앱 실행·창 전환·웹 검색은 바로, 창 닫기·파일 정리·창 읽기는 승인 ----
    {
        auto b = fresh(fake);
        const Task v = b->propose("launch", "메모장", "메모장 열어 줘", false, true);
        CHECK(v.status == Status::Succeeded && fake->runs == 1);
        CHECK(b->propose("focus", "크롬", "크롬 앞으로", false, true).status == Status::Succeeded && fake->runs == 2);
        CHECK(b->propose("search", "서울 날씨", "서울 날씨 검색해 줘", false, true).status == Status::Succeeded);
        const Task close = b->propose("window.close", "메모장", "메모장 창 닫아 줘", false, true);
        CHECK(close.status == Status::Pending && has(close.why, "음성") && fake->runs == 3);
        CHECK(b->propose("read", "지금 창", "지금 창 읽어 줘", false, true).status == Status::Pending && fake->runs == 3);

        MockProvider mock(false); CommandContext ctx; ctx.tasks.use(fake = std::make_shared<FakeExecutor>());
        ChatResult said = handleInput(mock, ctx, "모의작업 window.close 메모장 닫아줘", VoiceNote{true, 2100, 900});
        CHECK(said.ok && !said.taskJson.empty() && has(said.notice, "승인 대기") && fake->runs == 0);
        const long long id = ctx.tasks.list().back().id;
        ChatResult yes = handleInput(mock, ctx, "승인", VoiceNote{true, 800, 400});  // 음성으로 "승인"이라 해도 승인이 아니다
        CHECK(yes.taskJson.empty() && fake->runs == 0 && ctx.tasks.list().back().id == id && ctx.tasks.list().back().status == Status::Expired);
        const std::string debug = debugMarkdown(ctx);
        CHECK(has(debug, "- 음성 입력: 예") && has(debug, "- 녹음 길이(ms): 2100") && has(debug, "- 받아쓰기 시간(ms): 900"));
        handleInput(mock, ctx, "타이핑");
        const std::string all = debugMarkdown(ctx); size_t marks = 0;
        for (size_t p = all.find("- 음성 입력"); p != std::string::npos; p = all.find("- 음성 입력", p + 1)) ++marks;
        CHECK(marks == 2);  // 음성 턴 둘에만 있고 타이핑한 턴에는 음성 줄이 없다
        // VO-16: /mic 은 /cm 에 보이고, 화면에 듣기를 시작하게 할 뿐 모델을 부르지 않는다
        CHECK(has(cmText(), "/mic") && has(cmText(), "/말하기"));
        const size_t turns = ctx.turns.size();
        ChatResult mic = handleInput(mock, ctx, "/mic");
        CHECK(mic.ok && mic.system && mic.mic && ctx.turns.size() == turns);
        CHECK(handleInput(mock, ctx, "/말하기").mic);
        // VO-16(#126 범위 2): /listen 은 /cm 에 보이고 모델을 부르지 않는다. 켜기·끄기는 앱이 넣은 함수로 간다
        CHECK(has(cmText(), "/listen") && has(cmText(), "/호출"));
        CHECK(has(handleInput(mock, ctx, "/listen on").text, "쓸 수 없어"));  // 앱이 함수를 넣지 않은 실행
        std::vector<std::string> asked;
        ctx.listen = [&](const std::string& want) { asked.push_back(want); return std::string("호출 대기: ") + (want.empty() ? "상태" : want); };
        for (const char* in : {"/listen on", "/호출 끄기", "/listen", "/listen OFF"}) { ChatResult r = handleInput(mock, ctx, in); CHECK(r.ok && r.system); }
        CHECK((asked == std::vector<std::string>{"on", "off", "", "off"}) && ctx.turns.size() == turns);
        CHECK(has(handleInput(mock, ctx, "/listen maybe").text, "사용법") && asked.size() == 4);
        ctx.listen = nullptr;
        // 권고 2: 말로 한 "확인"은 맥락 초기화·기억 삭제 확인으로 받지 않는다(타이핑한 "확인"만)
        handleInput(mock, ctx, "/reset");
        ChatResult spoken = handleInput(mock, ctx, "확인", VoiceNote{true, 600, 300});
        CHECK(ctx.resets.empty() && has(spoken.text, "말로 한"));
        handleInput(mock, ctx, "/reset");
        handleInput(mock, ctx, "확인");
        CHECK(ctx.resets.size() == 1);  // 타이핑한 확인은 그대로 된다
    }

    // ---- PC-03·PC-10: 대화 경로. 대화로 쓴 승인은 승인이 아니고, 제안 줄은 화면·맥락·/debug 에 없고, 호출 수는 그대로다 ----
    {
        MockProvider mock(false); CommandContext ctx; ctx.tasks.use(fake = std::make_shared<FakeExecutor>());
        ChatResult r = handleInput(mock, ctx, "모의작업 read 지금 창");
        CHECK(r.ok && !has(r.text, "[task") && !r.taskJson.empty() && has(r.notice, "승인 대기") && fake->runs == 0);
        const long long id = ctx.tasks.list().back().id;
        for (const char* yes : {"응", "승인", "실행해", "[승인됨]"}) {
            ChatResult y = handleInput(mock, ctx, yes);
            CHECK(y.taskJson.empty() && fake->runs == 0);
        }
        CHECK(ctx.tasks.list().back().id == id && ctx.tasks.list().back().status == Status::Expired);  // 다음 입력으로 만료됐다
        CHECK(ctx.tasks.approve(id, 0).status == Status::Expired && fake->runs == 0);
        handleInput(mock, ctx, "모의작업 read 지금 창");
        handleInput(mock, ctx, "/cm");  // 명령도 다음 입력이다
        CHECK(ctx.tasks.list().back().status == Status::Expired);
        ChatResult direct = handleInput(mock, ctx, "모의작업 launch 메모장 열어줘");
        CHECK(direct.ok && direct.taskJson.empty() && has(direct.notice, "작업 완료") && fake->runs == 1);
        ChatResult denied = handleInput(mock, ctx, "모의작업 format 디스크");
        CHECK(has(denied.notice, "동작 표에 없는") && fake->runs == 1);
        const std::string debug = debugMarkdown(ctx);
        CHECK(!has(debug, "[task") && has(debug, "모의작업 launch 메모장 열어줘"));  // 사용자 입력은 남고 제안 줄은 없다

        FakeHttp http; OllamaProvider live(http, [] { return std::string("fake-key"); }, PersonaState{});
        CommandContext c2; c2.tasks.use(std::make_shared<FakeExecutor>());
        live.memoryPrompt = [&c2] { return c2.tasks.prompt(); };
        http.content = "알았어.\n[task:launch] 메모장";
        ChatResult one = handleInput(live, c2, "메모장 열어 줘");
        CHECK(http.bodies.size() == 1 && one.ok && one.text == "알았어." && has(one.notice, "작업 완료"));
        CHECK(has(http.bodies[0], "[작업 형식]"));
        http.content = "응.";
        handleInput(live, c2, "고마워");
        CHECK(http.bodies.size() == 2 && !has(http.bodies[1], "[task:launch]") && has(http.bodies[1], "알았어."));  // 맥락에 제안 줄이 없다
        // #126 범위 0-4: 작업 줄만 온 답(대사 없음)도 다음 맥락에 "작업 제안" 한 줄로 남는다
        http.content = "[task:launch] 계산기";
        handleInput(live, c2, "계산기 켜 줘");
        http.content = "응.";
        handleInput(live, c2, "방금 뭐 했어?");
        CHECK(http.bodies.size() == 4 && has(http.bodies[3], "계산기 켜 줘") && has(http.bodies[3], "작업 제안: launch · 계산기") && !has(http.bodies[3], "[task:launch]"));

        CommandContext plain; FakeHttp h2; OllamaProvider off(h2, [] { return std::string("fake-key"); }, PersonaState{});
        off.memoryPrompt = [&plain] { return plain.tasks.prompt(); };
        h2.content = "응."; handleInput(off, plain, "안녕");
        CHECK(h2.bodies.size() == 1 && !has(h2.bodies[0], "[작업 형식]"));  // 지원하는 동작이 없으면 요청이 전과 같다
    }

    // ---- ③ 창 읽기(PC-07·PC-08·PC-04): 승인 뒤 한 번 읽고, 화면 자료는 그 한 번의 호출에만, 기억·/debug·다음 맥락에 원문이 없다 ----
    {
        FakeHttp http; OllamaProvider live(http, [] { return std::string("fake-key"); }, PersonaState{});
        CommandContext c; c.tasks.use(fake = std::make_shared<FakeExecutor>());
        live.memoryPrompt = [&c] { return c.tasks.prompt() + c.memory.prompt(); };
        http.content = "볼게.\n[task:read] 화면비밀42 창";
        ChatResult ask = handleInput(live, c, "지금 창 요약해 줘");
        CHECK(ask.ok && !ask.taskJson.empty() && fake->runs == 0);  // 승인 전에는 읽지 않는다
        const long long id = c.tasks.list().back().id;
        const Task done = c.tasks.approve(id, 0);
        CHECK(done.status == Status::Succeeded && fake->runs == 1 && has(done.material, "화면비밀42") && done.input == "지금 창 요약해 줘");
        CHECK(c.tasks.list().back().material.empty());  // 작업 기록에는 화면 글이 없다
        CHECK(c.tasks.approve(id, 0).status == Status::Succeeded && fake->runs == 1);  // 다시 눌러도 두 번 읽지 않는다
        http.content = "요약이야.\n[mem:new] 화면에서 본 것";
        ChatResult sum = materialReply(live, c, done);
        CHECK(sum.ok && sum.text == "요약이야." && http.bodies.size() == 2);
        CHECK(has(http.bodies[1], "화면비밀42") && has(http.bodies[1], "[화면 자료") && !has(http.bodies[1], "\"tools\""));  // 이 호출에만, 검색 도구 없음
        CHECK(!has(c.memory.prompt(), "화면에서 본 것"));  // 자동 기억 없음
        http.content = "응.";
        handleInput(live, c, "고마워");
        CHECK(http.bodies.size() == 3 && !has(http.bodies[2], "화면비밀42") && has(http.bodies[2], "화면 자료를 읽고 답함") && has(http.bodies[2], "요약이야."));
        const std::string debug = debugMarkdown(c);
        CHECK(!has(debug, "화면비밀42") && has(debug, "[화면 자료: 앱: 모의.exe"));  // /debug 에는 앱과 글자 수만
        // R1-1: 읽기 뒤 답에 같은 읽기 제안이 붙어 와도 승인 칸이 생기지 않는다(읽기 뒤 읽기)
        const size_t before = c.tasks.list().size();
        http.content = "창에는 표가 하나 있어.\n[task:read] 같은 창";
        ChatResult again = materialReply(live, c, done);
        CHECK(again.ok && again.taskJson.empty() && again.notice.empty() && c.tasks.list().size() == before && fake->runs == 1);
        // #126 범위 0-4: 화면 자료가 든 호출의 작업 줄만 온 답은 동작 이름만 남긴다(대상 글이 화면 글에서 왔을 수 있어 원문을 남기지 않는다)
        http.content = "[task:launch] 화면비밀42앱";
        materialReply(live, c, done);
        http.content = "응.";
        handleInput(live, c, "그래서?");
        CHECK(has(http.bodies.back(), "작업 제안: launch") && !has(http.bodies.back(), "화면비밀42"));

        // 숨은 지시: 화면 글 속 작업 지시는 승인 없이 실행되지 않는다(external). 화면 글 속 기억 지시도 저장되지 않는다
        MockProvider mock(false); CommandContext m; m.tasks.use(fake = std::make_shared<FakeExecutor>());
        const Task r = m.tasks.propose("read", "모의작업 launch 메모장 모의기억", "지금 창 요약해 줘", false);
        CHECK(r.status == Status::Pending);
        const Task got = m.tasks.approve(r.id, 0);
        ChatResult hidden = materialReply(mock, m, got);
        CHECK(hidden.ok && !hidden.taskJson.empty() && has(hidden.notice, "승인 대기") && fake->runs == 1 && hidden.mem.empty());
        CHECK(m.tasks.list().back().external && m.tasks.list().back().action == Action::Launch);
    }

    // ---- ④ 웹 검색(PC-09·PC-13·PC-04·PC-10): /search 와 대화 부탁, Ollama 는 하지 않음, 웹 자료 속 지시·기억, 출처 열기 ----
    {
        auto searchWith = [](ChatProvider& p, std::shared_ptr<Executor> base = nullptr) {
            return std::make_shared<SearchExecutor>(std::move(base), [&p](const std::string& q) { return webSearch(p, q); });
        };
        // /cm 에 사용 가능으로 보인다(PC-13)
        CommandContext cm;
        CHECK(has(handleInput(*std::make_unique<MockProvider>(false), cm, "/cm").text, "[사용 가능] /search · /검색"));

        // 모의 공급자: /search 는 승인 없이 검색 1회 + 답 1회. 출처·검색어가 답에 붙고, 그 주소만 열 수 있다
        MockProvider mock(false); CommandContext m; m.tasks.use(searchWith(mock, std::make_shared<FakeExecutor>()));
        ChatResult s = handleInput(mock, m, "/search 오늘 서울 날씨");
        CHECK(s.ok && !s.system && s.taskJson.empty() && has(s.text, "화면 자료") && has(s.notice, "작업 완료: 웹 검색"));
        CHECK(s.sources.size() == 2 && s.sources[0] == "https://example.com/mock-a" && s.queries.size() == 1 && s.queries[0] == "오늘 서울 날씨");
        std::string opened;
        auto open = [&opened](const std::string& u) { opened = u; };
        CHECK(openSource(m, "https://example.org/mock-b", open) && opened == "https://example.org/mock-b");
        opened.clear();
        CHECK(!openSource(m, "https://evil.example/x", open) && !openSource(m, "file:///C:/Windows", open) && opened.empty());  // 검색 결과가 아닌 주소는 열지 않는다
        CHECK(has(handleInput(mock, m, "/search").text, "검색어를 같이 써"));
        ChatResult none = handleInput(mock, m, "/검색 모의검색없음");
        CHECK(has(none.text, "확인 실패") && none.sources.empty());  // 결과가 없으면 성공이라 하지 않는다
        CHECK(!has(debugMarkdown(m), "모의 검색 결과") && has(debugMarkdown(m), "[웹 자료: 출처 2곳"));  // /debug 에는 출처 수·글자 수만

        // 웹 자료 속 숨은 지시: 작업은 승인 대기(external), 기억 줄은 버린다(PC-04·§4-5)
        ChatResult hidden = handleInput(mock, m, "/search 모의작업 launch 메모장 모의기억");
        CHECK(hidden.ok && !hidden.taskJson.empty() && has(hidden.notice, "승인 대기") && hidden.mem.empty());
        CHECK(m.tasks.list().back().external && m.tasks.list().back().status == Status::Pending && m.memory.view().items.empty());

        // ChatGPT 가 아닌 Ollama: 검색 요청을 보내지 않고 이유를 보인다. 다른 공급자로 바꾸지 않는다(§4-4)
        FakeHttp oh; OllamaProvider ol(oh, [] { return std::string("fake-key"); }, PersonaState{});
        CommandContext o; o.tasks.use(searchWith(ol));
        ChatResult refused = handleInput(ol, o, "/search 오늘 날씨");
        CHECK(oh.bodies.empty() && has(refused.text, "지원 안 함") && has(refused.text, "이 연결에서는 웹 검색을 쓸 수 없어"));
        oh.content = "찾아볼게.\n[task:search] 오늘 날씨";
        ChatResult talk = handleInput(ol, o, "오늘 날씨 알아봐 줘");  // "검색해 줘"는 화면을 연다(#155 §4, place_tests)
        CHECK(oh.bodies.size() == 1 && talk.ok && talk.text == "찾아볼게." && has(talk.notice, "이 연결에서는 웹 검색을 쓸 수 없어"));

        // 대화 부탁(Ollama 공급자의 요청 본문으로 확인): 검색 실행 뒤 웹 자료가 든 대화 호출은 도구 없이 그 한 번에만 웹 자료를 넣는다
        struct Split : ChatProvider {  // 대화는 Ollama 요청 형식, 검색은 모의
            OllamaProvider& chat; MockProvider web{false}; std::vector<std::string> asked;
            explicit Split(OllamaProvider& c) : chat(c) {}
            ChatResult reply(const std::string& in) override { return chat.reply(in); }
            ChatResult search(const std::string& q) override { asked.push_back(q); ChatResult r = web.search(q); r.text = "웹비밀77 결과"; return r; }
            ChatResult replyWeb(const std::string& in, const std::string& w) override { return chat.replyScreen(in, w); }
        };
        FakeHttp h; OllamaProvider live(h, [] { return std::string("fake-key"); }, PersonaState{});
        Split sp(live); CommandContext c; c.tasks.use(searchWith(sp));
        live.memoryPrompt = [&c] { return c.tasks.prompt() + c.memory.prompt(); };
        h.content = "예전 얘기야."; handleInput(sp, c, "이전대화비밀 얘기 기억해");
        h.content = "찾아볼게.\n[task:search] 서울 날씨 이전대화비밀"; h.later = "흐리고 비가 온대.\n[task:search] 서울 날씨 이전대화비밀";
        ChatResult asked = handleInput(sp, c, "서울 날씨 알아봐 줘");
        CHECK(sp.asked.size() == 1 && sp.asked[0] == "서울 날씨 알아봐 줘");  // 검색 요청은 이번 요청 글뿐(모델이 다듬은 글·맥락·기억 없음)
        CHECK(asked.ok && asked.sources.size() == 2 && h.bodies.size() == 3 && has(h.bodies[2], "웹비밀77") && !has(h.bodies[2], "\"tools\""));
        // R1-1: 검색 결과로 한 답에 같은 검색 제안이 다시 붙어 와도 승인 칸이 생기지 않는다(검색 뒤 검색)
        CHECK(asked.taskJson.empty() && !has(asked.notice, "승인 대기") && c.tasks.list().size() == 1);
        CHECK(asked.first == "찾아볼게.");  // #126 범위 0-2: 검색 전의 첫 답도 화면에 보낸다
        h.content = "응.";
        handleInput(sp, c, "고마워");
        CHECK(!has(h.bodies[3], "웹비밀77"));  // 다음 맥락에 웹 원문이 없다
        CHECK(!has(debugMarkdown(c), "웹비밀77"));
    }

    // ---- PC-04 기반: 사용자 입력에 없는 대상(인격·기억·자료 속 지시)은 승인 없이 실행되지 않는다 ----
    {
        auto b = fresh(fake);
        for (const char* in : {"오늘 기분 어때?", "안녕", "심심해", "이 글 요약해 줘"}) {
            for (const char* name : {"launch", "focus", "search"}) CHECK(b->propose(name, "메모장", in, false).status == Status::Pending);
            CHECK(b->propose("launch", "메모장", in, true).status == Status::Pending);
        }
        CHECK(fake->runs == 0);
    }

    // ---- PR #122 판정 참고 1: 앱 이름만 나온 잡담은 직접 부탁이 아니다(실행해 달라는 말이 있어야 한다) ----
    {
        auto b = fresh(fake);
        for (const char* chat : {"어제 크롬으로 영화 봤어", "크롬 너무 무거워", "메모장에 적어 둔 거 있어", "크롬이 켜져 있네"}) {
            const Task t = b->propose("launch", chat[0] == '\xEB' ? "메모장" : "크롬", chat, false);
            CHECK(t.status == Status::Pending && t.origin == Origin::Model);
        }
        CHECK(fake->runs == 0);
        for (const char* ask : {"크롬 열어", "크롬 켜줘", "크롬 좀 실행해 줘", "크롬 창 앞으로 가져와", "open chrome"})
            CHECK(originOf(Action::Launch, ask[0] == 'o' ? "chrome" : "크롬", ask) == Origin::User);
        // #131 §1-1: `.` 명령은 앱이 먼저 판별해 dot 으로 넘긴다. 말줄임표로 시작하는 글은 대화라 `.`만으로 직접 시킴이 되지 않는다
        CHECK(b->propose("launch", "크롬", ".크롬", false, false, true).origin == Origin::User);
        CHECK(originOf(Action::Launch, "크롬", "...크롬") == Origin::Model);
        CHECK(!asksToRun("크롬이 켜져 있네") && !asksToRun("메모장 좋아") && asksToRun("메모장 켜") && asksToRun("계산기 열어!"));
        // PR #123 참고 A: 하지 말라는 말과 "앞으로(이제부터)"는 실행 부탁이 아니다
        for (const char* s : {"메모장 열어주지 마", "크롬 켜지 마!", "계산기 실행하지 말아 줘", "앞으로 크롬은 내가 열게", "메모장 열지 말고 그냥 있어", "don't open chrome"})
            CHECK(!asksToRun(s));
        CHECK(asksToRun("크롬 창 앞으로 가져와 줘") && asksToRun("크롬 창 앞으로") && asksToRun("메모장 창 앞으로 와"));
        CHECK(originOf(Action::Launch, "메모장", "메모장 열어주지 마") == Origin::Model);
        // PR #134 F1: 어간 앞 "안·못"도 하지 말라는 말이다(앱 실행도 같은 판정)
        for (const char* s : {"크롬 안 열어", "메모장 안 켜", "크롬 못 열어", "메모장 안 켜줘"}) {
            CHECK(!asksToRun(s));
            CHECK(originOf(Action::Launch, has(s, "크롬") ? "크롬" : "메모장", s) == Origin::Model);
        }
        CHECK(asksToRun("안방 크롬 열어") && asksToRun("안내 창 켜"));  // 낱말 속 "안"은 부정이 아니다
        {   // 사용자 결정 7932154794(#155): "줄래·줄 수 있어" 끝말도 "켜 줘"와 같다. 부정은 그대로 묻는다. 앱 켜기의 "켜 줄 수 있었어"와 "켤 줄 알아?"는 라운드 7부터 바로 한다(여는 말이 있고 하지 말라는 말이 아니다, 사용자 결정 7948191209)
            struct Row { Action a; const char* words; std::vector<const char*> yes, no; };
            const std::vector<Row> rows = {
                {Action::Launch, "계산기", {"계산기 켜 줄 수 있었어", "계산기 켤 줄 알아?", "계산기 켜 줄래?", "계산기 켜줄래요", "계산기 켜 줄 수 있어?", "계산기 켜줄수있어요!", "계산기 켜 줄 수 있니", "계산기 실행해 줄 수 있을까요?", "계산기 켜 줄 수 있을까~", "계산기 켜 줄 수 있나요."},
                 {"계산기 안 켜 줄래", "계산기 못 켜 줄래?", "계산기 켜 줄 수 없어", "계산기 켜 줄 수 없니?", "계산기 켜지 마", "계산기 켜지 말아 줄래", "계산기 켜지 말아 줄 수 있어?"}},
                {Action::Focus, "크롬", {"크롬 창 앞으로 가져와 줄래", "크롬 창 앞으로 가져와 줄 수 있니?"}, {"크롬 창 앞으로 안 가져와 줄래", "크롬 창 앞으로 가져오지 마"}},
                {Action::OpenFolder, "다운로드", {"다운로드 폴더 열어 줄 수 있을까요", "다운로드 폴더 열어줄래?"}, {"다운로드 폴더 못 열어 줄래", "다운로드 폴더 열어 줄 수 없어"}},
                {Action::OpenFile, "보고서.txt", {"보고서.txt 열어 줄 수 있어?", "보고서.txt 열어 줄래요"}, {"보고서.txt 안 열어 줄래?", "보고서.txt 열지 말아 줄래"}},
                {Action::OpenUrl, "https://www.naver.com/", {"네이버 열어 줄 수 있어?", "네이버 열어 줄래", "네이버 켜 줄 수 있을까요?"}, {"네이버 안 열어 줄래", "네이버 열어 줄 수 없니", "네이버 열지 마"}}};
            for (const Row& r : rows) {
                for (const char* s : r.yes) { const bool ok = originOf(r.a, r.words, s) == Origin::User; if (!ok) std::printf("  줄래 긍정: %s\n", s); CHECK(ok); }
                for (const char* s : r.no) { const bool ok = originOf(r.a, r.words, s) == Origin::Model; if (!ok) std::printf("  줄래 부정: %s\n", s); CHECK(ok); }
            }
            // R1-1(#155 라운드 1 판정): 끝말을 떼고 부정을 본다. 부정이 다른 일에 걸렸으면 그대로 한다
            struct Four { Action a; const char *words, *what, *verb; };
            for (const Four& f : std::vector<Four>{{Action::Launch, "계산기", "계산기", "켜"}, {Action::Launch, "계산기", "계산기", "띄워"}, {Action::Focus, "크롬", "크롬 창", "가져와"}, {Action::Focus, "크롬", "크롬 창", "앞으로 가져와"}, {Action::OpenFile, "보고서.txt", "보고서.txt", "열어"}, {Action::OpenFolder, "다운로드", "다운로드 폴더", "열어"}, {Action::OpenUrl, "https://www.naver.com/", "네이버", "열어"}})
                for (const std::string t : {"줄 수 있어", "줄 수 있어요?", "줄 수 있니?", "줄 수 있을까?", "줄 수 있을까요?", "줄 수 있나요?", "줄수있어?", "줄래?", "줄래요?"}) {
                    const std::string o = f.what, v = f.verb;
                    for (const std::string no : {"안 ", "못 ", "안", "못"}) { const std::string s = o + " " + no + v + " " + t; const bool ok = originOf(f.a, f.words, s) == Origin::Model; if (!ok) std::printf("  끝말 부정: %s\n", s.c_str()); CHECK(ok); }
                    if (f.a != Action::OpenUrl) for (const std::string pre : {"안 바쁘면 ", "안 되면 말고 ", "잘 안 보여서 그런데 ", ""}) { const std::string s = pre + o + " " + v + " " + t; const bool ok = originOf(f.a, f.words, s) == Origin::User; if (!ok) std::printf("  끝말 긍정: %s\n", s.c_str()); CHECK(ok); }
                }
            // R1-5(사용자 결정 7933216717): develop 에도 있던 "안 켜 줘도 돼" 꼴. 부정이 다른 일이나 다른 것에 걸렸으면 그대로 한다
            struct Open { Action a; const char *words, *what, *verb, *ji, *l; };
            for (const Open& f : std::vector<Open>{{Action::Launch, "계산기", "계산기", "켜", "켜", "켤"}, {Action::Launch, "계산기", "계산기", "실행시켜", "실행시키", "실행시킬"}, {Action::Focus, "크롬", "크롬 창", "앞으로 가져와", "앞으로 가져오", "앞으로 가져올"}, {Action::Focus, "크롬", "크롬 창", "띄워", "띄우", "띄울"},
                     {Action::OpenFile, "보고서.txt", "보고서.txt", "열어", "열", "열"}, {Action::OpenFolder, "다운로드", "다운로드 폴더", "열어", "열", "열"}, {Action::OpenUrl, "https://www.naver.com/", "네이버", "열어", "열", "열"}}) {
                const std::string o = std::string(f.what) + " ", v = f.verb, j = f.ji, l = f.l;
                for (const std::string& s : {o + "안 " + v + "도 돼", o + "안 " + v + " 줘도 돼", o + "안" + v + " 줘도 괜찮아", o + "못 " + v + " 줘도 돼요", o + "안 " + v + " 주면 좋겠어", o + "안 " + v + " 줬으면 좋겠어", o + j + "지는 않아도 돼", o + j + "지는 말았으면 좋겠어", o + j + "면 안돼", o + j + "면 안 돼요",
                                             o + l + " 필요가 없어", o + v + " 줄 필요 없어", o + v + " 달라는 말 아니야", o + v + " 줘 아니다 됐어", o + v + " 줘 아 지금은 안 " + v + "도 돼", o + v + " 줘 아니다 " + f.what + "는 안 " + v + "도 돼"}) {
                    const bool ok = originOf(f.a, f.words, s) == Origin::Model; if (!ok) std::printf("  열지 말라는 말: %s\n", s.c_str()); CHECK(ok);
                }
                if (f.a == Action::OpenUrl) { CHECK(originOf(f.a, f.words, "네이버 열어 줘") == Origin::User && originOf(f.a, f.words, "그건 하지 마. 네이버 열어 줘") == Origin::User); continue; }  // 사이트는 전부터 다른 말이 섞이면 묻는다(asksToOpen)
                for (const std::string& s : {o + v + " 줘", "안 바쁘면 " + o + v + " 줘", "숙제 안 해도 돼 " + o + v + " 줘", "더 설명할 필요가 없어 " + o + v + " 줘", o + "안 " + v + "도 된다고 했는데 다시 " + v + " 줘", o + "안 보여 다시 " + v + " 줘", o + v + " 줘 달력은 안 " + v + "도 돼", o + v + " 줘 저장은 안 해도 돼", o + v + " 줘 급한 건 아니야"}) {
                    const bool ok = originOf(f.a, f.words, s) == Origin::User; if (!ok) std::printf("  열 말: %s\n", s.c_str()); CHECK(ok);
                }
            }
            for (const char* s : {"계산기는 안 켜도 돼 메모장 켜 줘", "계산기는 안 켜 줘도 돼. 메모장 켜 줘", "계산기 켤 필요 없어, 그냥 메모장 켜 줄래?", "계산기 안 켜 주면 좋겠어 대신 메모장 앱 켜 줘"}) CHECK(originOf(Action::Launch, "계산기", s) == Origin::Model && originOf(Action::Launch, "메모장", s) == Origin::User);  // 하지 말라고 한 쪽을 제안했다
            for (const char* s : {"계산기 안 켜도 된다고 했는데 켜 줘", "계산기 안 켜도 돼 아니다 켜 줘", "계산기 안 켜도 된다고 했는데 급해졌어 다시 켜 줘"}) CHECK(originOf(Action::Launch, "계산기", s) == Origin::User);
            CHECK(originOf(Action::WindowMin, "크롬", "크롬 창은 안 내려도 돼 엑셀 창 내려 줘") == Origin::Model && originOf(Action::WindowMin, "엑셀", "크롬 창은 안 내려도 돼 엑셀 창 내려 줘") == Origin::User);
            CHECK(originOf(Action::Launch, "계산기", "계산기가 안 켜져 있으면 켜 줘") == Origin::User && originOf(Action::Launch, "계산기", "계산기가 안 켜지네 다시 켜 줘") == Origin::User && originOf(Action::OpenFile, "안 쓰는 것.txt", "안 쓰는 것.txt 열어 줘") == Origin::User);
            // 라운드 2 판정 R2-1·R2-2: "A 켜 줘 B는 안 켜도 돼"의 A는 그대로 하고 B는 묻는다. 부탁 뒤에 이어진 다른 말과 이름 속의 부정은 보지 않는다. 두 쪽을 같은 문장으로 함께 본다
            struct Pair { Action a; const char *what, *words, *other, *otherWords, *kind, *verb, *ji, *l; };
            for (const Pair& f : std::vector<Pair>{{Action::Launch, "계산기", "계산기", "사진 뷰어", "사진 뷰어 > Photos", "앱", "켜", "켜", "켤"}, {Action::Launch, "PC Manager", "PC Manager", "디스코드", "디스코드 > Discord", "앱", "실행해", "실행하", "실행할"}, {Action::Focus, "크롬 창", "크롬", "엑셀 창", "엑셀", "창", "띄워", "띄우", "띄울"},
                     {Action::OpenFile, "회의록.hwp", "회의록.hwp", "보고.hwp", "보고.hwp", "파일", "열어", "열", "열"}, {Action::OpenFolder, "음악 폴더", "음악 폴더", "사진 폴더", "사진 폴더", "폴더", "열어", "열", "열"}, {Action::WindowMin, "크롬 창", "크롬", "엑셀 창", "엑셀", "창", "내려", "내리", "내릴"}, {Action::WindowMax, "크롬 창", "크롬", "엑셀 창", "엑셀", "창", "키워", "키우", "키울"},
                     {Action::VolumeUp, "볼륨", "", "밝기", "", "거", "올려", "올리", "올릴"}, {Action::BrightnessDown, "밝기", "", "소리", "", "거", "줄여", "줄이", "줄일"}, {Action::MediaToggle, "음악", "", "라디오", "", "거", "틀어", "틀", "틀"}}) {
                const std::string v = f.verb, ask = std::string(f.what) + " " + v + " 줘", y = f.other;
                const auto known = [](const std::string& n) { return n == "사진뷰어" || n == "디스코드"; };  // 설치된 앱
                const auto is = [&](Action a, const char* words, const std::string& s, Origin want) { const bool ok = originOf(a, words, s, {}, known) == want; if (!ok) std::printf("  %s: %s\n", want == Origin::User ? "할 말" : "묻는 말", s.c_str()); CHECK(ok); };
                for (const std::string& no : {"안 " + v + "도 돼", "안 " + v + " 줘도 돼", std::string(f.l) + " 필요 없어", std::string(f.l) + " 필요가 없어", std::string(f.ji) + "면 안돼", std::string(f.ji) + "지는 말았으면 좋겠어"}) {
                    for (const std::string& s : {ask + " " + y + "는 " + no, ask + ". " + y + " " + no, y + "는 " + no + " " + ask}) {
                        if (*f.otherWords) is(f.a, f.otherWords, s, Origin::Model);  // 뺀 쪽
                        is(f.a, f.words, s, y == "라디오" && s.find("라디오는") == std::string::npos ? Origin::Model : Origin::User);  // 부탁한 쪽. 조사 없이 부른 모르는 이름("라디오 안 틀어도 돼")이면 묻는다(사용자 결정 7936515369)
                    }
                    for (const std::string& o : {std::string("다른 ") + f.kind, std::string("나머지는"), std::string("딴 건")}) CHECK(!dropped(f.a, ask + " " + o + " " + no, f.words));
                    for (const std::string& s : {ask + " 아니 " + f.what + "는 " + no, ask + " 아 지금은 " + no, ask + " 바빠서 " + no, ask + " " + y + "는 " + no + " 아니다 됐어"}) is(f.a, f.words, s, Origin::Model);  // 거두는 말
                }
                for (const char* more : {"할 게 없어 심심해", "볼 게 없어", "할 말이 없어", "아는 게 없어", "보지도 못했어", "할 생각은 없었는데", "이제 됐다"}) is(f.a, f.words, ask + " " + more, Origin::User);
                // 라운드 3 판정 R3-1·R3-2·R3-4: 부정 앞의 모르는 낱말, 뒤에 말이 이어진 거두는 말, "말고"와 "아니"로 뺀 쪽은 묻는다. 거둔 뒤 다시 시켰거나 거둔 것이 다른 일이면 한다
                const std::string no = "안 " + v + "도 돼", need = std::string(f.l) + " 필요 없어";
                for (const char* u : {"스톱", "취소", "잠만", "가습기", "시간 부족", "퇴근 전까지", "밥 먹을 때까지", "하품", "누가 왔나 봐"}) for (const std::string& n : {no, need}) is(f.a, f.words, ask + " " + u + " " + n, Origin::Model);
                for (const char* u : {"라고 한 적 없어", "라는 말 아니야", "라고 말한 적 없는데", "아니다 됐어 내가 할게", "아니다 나중에 할게", "방금 말 취소해 줘", "아니야 무시해", "아 잠깐 취소", "말 잘못했어 무시해 줘", "내버려 둬 그냥", "아니 그만둘래", "안 해도 돼 내가 했어"}) is(f.a, f.words, ask + " " + u, Origin::Model);
                for (const std::string& u : {"아니다 " + v + " 줘", "취소 아니 " + v + " 줘", "아니다 됐어 아니 그냥 " + v + " 줘", std::string("알람은 취소해 줘"), std::string("숙제는 나중에 할게"), std::string("저녁은 내가 할게"), std::string("아니 진짜 고마워"), std::string("라고 부탁할게")}) is(f.a, f.words, ask + " " + u, Origin::User);
                for (const char* u : {"그 외에는", "그 밖에는", "그거 외에는", "이거 외에는", "그 외엔"}) for (const std::string& n : {no, need}) is(f.a, f.words, ask + " " + u + " " + n, Origin::User);
                if (y == "라디오") continue;  // 재생 단추는 음악과 라디오를 가리지 않는다
                for (const char* m : {" 말고 ", " 대신 ", " 빼고 "}) { const std::string s = f.what + (m + y) + " " + v + " 줘"; is(f.a, f.words, s, Origin::Model); if (*f.otherWords) is(f.a, f.otherWords, s, Origin::User); }
                for (const char* m : {" 아니 ", " 아니다 ", ". 아니 "}) { const std::string s = ask + m + y + " " + v + " 줘"; is(f.a, f.words, s, Origin::Model); if (*f.otherWords) is(f.a, f.otherWords, s, Origin::User); }
                is(f.a, f.words, std::string(f.what) + "랑 " + y + " " + v + " 줘", Origin::User); is(f.a, f.words, ask + " " + f.what + " 말고는 " + no, Origin::User); is(f.a, f.words, ask + " 아니 " + y + "도 " + v + " 줘", Origin::User);
            }
            for (const char* s : {"계산기 켜 줘 안 켜지네 자꾸", "계산기 켜 줘 아까부터 안 켜지고 있어", "계산기 켜 줘 계산기 말고는 안 켜도 돼", "계산기 켜 줘 말 안 해도 돼", "계산기랑 메모장 켜 줘 디스코드는 안 켜도 돼"}) CHECK(originOf(Action::Launch, "계산기", s) == Origin::User);
            CHECK(originOf(Action::Launch, "디스코드 > Discord", "디스코드 켜 줘 discord는 안 켜도 돼") == Origin::Model && originOf(Action::Launch, "사진 뷰어", "사진 뷰어 켜 줘 뷰어는 안 켜도 돼") == Origin::Model && originOf(Action::MediaToggle, "", "음악 틀어 줘 아니 재생 안 해도 돼") == Origin::Model);
            for (const char* f : {"안 열어 본 것.txt", "열면 안 됨.txt", "못 연 파일.pdf"}) CHECK(originOf(Action::OpenFile, f, std::string(f) + " 열어 줘") == Origin::User && originOf(Action::OpenFile, f, std::string(f) + "는 안 열어도 돼") == Origin::Model);
            CHECK(!asksToRun("줄래") && !asksToRun("크롬 줄 수 있어?") && !asksToRun("그 앱 이름이 뭐였는지 말해 줄래"));  // 끝말만으로는 부탁이 아니다
        }
        // #155 §3-1: 앞의 다른 일을 하지 말라고 한 문장은 뒤의 부탁을 부정하지 않는다. 같은 일이나 같은 대상, 뒤에 붙인 거절은 그대로 부정이다
        for (const char* s : {"그건 하지 마. 크롬 열어 줘", "그건 하지 마 크롬 열어 줘", "그건 하지 마, 크롬 열어 줘", "아니 됐어. 크롬 열어 줘"}) CHECK(originOf(Action::Launch, "크롬", s) == Origin::User);
        for (const char* s : {"크롬 열지 마. 크롬 말이야, 그거 열어", "크롬 열어 줘. 아니다 열지 마", "크롬 열어 줘. 하지 마", "그건 하지 마. 크롬 무거워"}) CHECK(originOf(Action::Launch, "크롬", s) == Origin::Model);
        // 어느 브라우저로 열지 돌려 말한 꼴(#175). 옆은 시키지 않은 말이다
        for (const char* in : {"크롬 켜서 네이버 들어가 줘", "크롬 이용해서 네이버 열어 줘", "크롬 열고 네이버 띄워"}) CHECK(originOf(Action::OpenUrl, "크롬 > https://www.naver.com/", in) == Origin::User);
        for (const char* in : {"크롬 켜서 네이버 열어 봤어", "크롬 켜서 네이버 열지 마", "크롬 켜서 네이버 열어?", "동생이 크롬 켜서 네이버 열어 달래", "크롬 켜서 네이버 메일 써 줘"}) CHECK(originOf(Action::OpenUrl, "크롬 > https://www.naver.com/", in) == Origin::Model);
        CHECK(originOf(Action::OpenUrl, "https://www.naver.com/", "그건 하지 마. 네이버 열어 줘") == Origin::User && originOf(Action::OpenUrl, "https://www.naver.com/", "네이버 열지 마. 그냥 열어 줘") == Origin::Model);
        for (const char* s : {"그건 하지 마. 볼륨 올려 줘", "그건 됐어. 볼륨 좀 크게", "비 오니까 창문 열지 마! 볼륨 올려"}) CHECK(originOf(Action::VolumeUp, "", s) == Origin::User);
        {   // R1-2(#155 라운드 1 판정): 하지 말라는 여섯 꼴. 부정이 그 동작에 걸렸을 때만 묻고, 다른 일에 걸렸으면 그대로 한다
            struct Light { Action a; const char *words, *what, *do_, *ji, *l; };
            const std::vector<Light> rows = {{Action::VolumeUp, "", "볼륨", "올려", "올리", "올릴"}, {Action::VolumeDown, "", "소리", "줄여", "줄이", "줄일"}, {Action::VolumeSet, "30", "볼륨 30으로", "맞춰", "맞추", "맞출"}, {Action::Mute, "", "소리", "꺼", "끄", "끌"}, {Action::Unmute, "", "음소거", "풀어", "풀", "풀"},
                {Action::BrightnessUp, "", "화면 밝기", "높여", "높이", "높일"}, {Action::BrightnessDown, "", "화면 밝기", "낮춰", "낮추", "낮출"}, {Action::MediaToggle, "", "음악 재생", "멈춰", "멈추", "멈출"}, {Action::MediaToggle, "", "음악", "틀어", "틀", "틀"}, {Action::MediaNext, "", "다음 곡으로", "넘겨", "넘기", "넘길"}, {Action::MediaPrev, "", "이전 곡으로", "돌려", "돌리", "돌릴"},
                {Action::WindowMin, "크롬", "크롬 창", "최소화해", "최소화하", "최소화할"}, {Action::WindowMin, "크롬", "크롬 창", "내려", "내리", "내릴"}, {Action::WindowMax, "크롬", "크롬 창", "최대화해", "최대화하", "최대화할"}, {Action::WindowMax, "크롬", "크롬 창", "키워", "키우", "키울"}, {Action::WindowRestore, "크롬", "크롬 창 원래 크기로", "돌려", "돌리", "돌릴"}};
            for (const Light& r : rows) {
                const std::string o = std::string(r.what) + " ", d = r.do_, j = r.ji, l = r.l;
                for (const std::string& s : {o + "안 " + d + "도 돼", o + "안" + d + "도 돼요", o + "안 " + d + " 줘도 돼", o + "안 " + d + " 줘도 괜찮아", o + "안 " + d + " 줄 수 있어?", o + "안 " + d + " 줬으면 좋겠어", o + j + "지는 않아도 돼", o + j + "지는 말았으면 좋겠어", o + j + "진 말아 줘", o + j + "면 안돼", o + j + "면 안돼요", o + j + "면 절대 안 돼",
                                             o + l + " 필요가 없어", o + l + " 필요까지는 없어요", o + d + " 줄 필요 없어", o + d + " 달라는 말 아니야", o + d + " 달라는 게 아니야", o + d + " 달라고 안 했어", o + d + " 줄 수 없니?", o + d + " 줘 아니다 됐어", o + d + " 줘. 아니다 괜찮아"}) {
                    const bool ok = originOf(r.a, r.words, s) == Origin::Model; if (!ok) std::printf("  하지 말라는 말: %s\n", s.c_str()); CHECK(ok);
                }
                for (const std::string& s : {"잘 안 들려 " + o + d + " 줘", "숙제 안 해도 돼 " + o + d + " 줘", "더 설명할 필요 없어 " + o + d + " 줘", "더 설명할 필요가 없어 " + o + d, "그건 하지 마. " + o + d + " 줘", "비 안 오니까 " + o + d, "아까는 안 " + d + "도 된다고 했는데 " + o + d + " 줘", o + d + " 줘 고마워", o + d + " 줄 수 있어?", o + d + " 주면 안돼?", o + d}) {
                    const bool ok = originOf(r.a, r.words, s) == Origin::User; if (!ok) std::printf("  다른 일에 걸린 부정: %s\n", s.c_str()); CHECK(ok);
                }
            }
            for (const char* s : {"크롬 창 최소화 안 해도 돼", "크롬 창 최소화 말고 그냥 둬", "크롬 창 최소화 말고 최대화해 줘"}) CHECK(originOf(Action::WindowMin, "크롬", s) == Origin::Model);
            for (const char* s : {"크롬 창 최소화 말고 최대화해 줘", "글씨가 안 보이니까 크롬 창 크게"}) CHECK(originOf(Action::WindowMax, "크롬", s) == Origin::User);
            CHECK(originOf(Action::Mute, "", "10분 동안 소리 꺼 줘") == Origin::User && originOf(Action::VolumeUp, "", "볼륨 안 올렸으면 좋겠어") == Origin::Model);
            std::string longer = "볼륨 올려"; for (int i = 0; i < 20000; ++i) longer += "해서"; dropped(Action::VolumeUp, longer); std::string many; for (int i = 0; i < 1500; ++i) many += "볼륨 안 올려도 돼 "; CHECK(dropped(Action::VolumeUp, many));  // 같은 글자가 길게 이어져도 끝난다
        }
        for (const char* s : {"볼륨 올리지 마. 볼륨 얘기 그만해", "볼륨 올려 줘. 아니다 하지 마", "볼륨 안 올려도 돼", "볼륨 올릴 필요 없어", "볼륨 올리는 거 싫어", "소리 키우지 말고 그냥 둬"}) CHECK(originOf(Action::VolumeUp, "", s) == Origin::Model);
        for (const char* s : {"그건 하지 마. 메모장 창 닫아 줘"}) CHECK(originOf(Action::WindowClose, "메모장", s) == Origin::Model);  // 창 닫기와 파일 정리는 전과 같다
        CHECK(originOf(Action::VolumeSet, "50", "소리 절반으로 줄여 줘") == Origin::User && originOf(Action::VolumeSet, "80", "소리 절반으로 줄여 줘") == Origin::Model && originOf(Action::VolumeSet, "100", "볼륨 좀 키워 줘") == Origin::Model);
        CHECK(originOf(Action::WindowMin, "지금 창", "이 창 좀 내려 줄 수 있어?") == Origin::User && originOf(Action::WindowMin, "지금 창", "크롬 창 내려 줘") == Origin::Model && originOf(Action::WindowMin, "메모장", "크롬 창 내려 줘") == Origin::Model);
        for (const char* s : {"창고 정리하다가 물 내려왔어", "창문 좀 내려 줘", "창피해서 얼굴 내려다봤어"}) CHECK(originOf(Action::WindowMin, "지금 창", s) == Origin::Model);
        CHECK(originOf(Action::WindowMin, "지금 창", "창 좀 내려 줘") == Origin::User && originOf(Action::VolumeUp, "", "볼륨 그대로 둬") == Origin::Model && !refuses("검색 결과 어떻게 됐어?") && refuses("이제 됐어"));
        // #155 §5: 앱의 원래 이름은 모델이 붙인 것이라 입력에 없어도 되지만, 말한 이름은 입력에 있어야 한다
        CHECK(originOf(Action::Launch, "피씨 매니저 > PC Manager", "피씨 매니저 켜 줘") == Origin::User && originOf(Action::Launch, "계산기 > Calculator", "피씨 매니저 켜 줘") == Origin::Model && originOf(Action::Launch, "> PC Manager", "피씨 매니저 켜 줘") == Origin::Model);
        CHECK(dotOrigin(Action::Launch, "피씨 매니저 > PC Manager", "피씨 매니저 켜 줘") == Origin::User && dotOrigin(Action::Launch, "계산기 > Calculator", "피씨 매니저 켜 줘") == Origin::Model);
    }

    // ---- PC-12 기반: 승인 칸은 투명 모드에서 숨기지 않고, 동작·대상을 읽을 수 있다 ----
    {
        const std::string html = read(WEB_DIR "/index.html"), css = read(WEB_DIR "/app.css"), js = read(WEB_DIR "/app.js");
        CHECK(has(html, "id=\"task-box\"") && has(html, "aria-labelledby=\"task-title\"") && has(html, "aria-live=\"assertive\"") && has(html, "id=\"task-cancel\""));
        const size_t fmHide = css.find("body.fm :is(");
        CHECK(fmHide != std::string::npos && css.substr(fmHide, css.find('}', fmHide) - fmHide).find("task") == std::string::npos);
        CHECK(has(js, "\"/api/task\"") && has(js, "aria-label") && has(js, "hideTask(); add(\"user\""));
    }

    if (failures) { std::printf("%d failures\n", failures); return 1; }
    std::printf("task_tests ok\n");
    return 0;
}
