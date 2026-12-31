// 창 둘을 나란히 놓기(Issue #175). 가짜 창만 쓴다. 실제 창은 bundle_live_tests 가 재는 bundlewin::place 가 놓는다.
#include <cstdio>
#include <vector>
#include "../src/dot.hpp"
#include "../src/pairs.hpp"
#include "../src/say.hpp"

static int failures = 0;
#define CHECK(c) do { if (!(c)) { std::printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); ++failures; } } while (0)
using pc::Action; using pc::Failure; using pc::Status;
static bool has(const std::string& s, const char* w) { return s.find(w) != std::string::npos; }

struct Desk : pc::Executor {
    std::vector<pc::Target> wins = {{"할 일 (메모장)", "", "할 일", 10, 1}, {"새 탭 (크롬)", "", "새 탭", 20, 2}, {"둘째 탭 (크롬)", "", "둘째 탭", 20, 3}, {"계산기 (계산기)", "", "계산기", 30, 4}};
    std::string ran;
    bool supports(Action a) const override { return a == Action::Focus || a == Action::WindowRestore; }
    pc::Found find(Action, const std::string& w) override {
        pc::Found f; for (const auto& t : wins) if (w == pc::windowRef(t) || has(t.label, ("(" + w).c_str())) f.items.push_back(t);
        return f.items.empty() ? pc::Found{Failure::NoTarget, "그 이름의 열린 창을 찾지 못했어.", {}} : f;
    }
    pc::Done run(Action a, const pc::Target& t) override { ran += std::string(pc::actionCode(a)) + std::to_string(t.window) + " "; return {}; }
};

int main() {
    auto desk = std::make_shared<Desk>(); std::string placed, bad;
    auto x = std::make_shared<pairs::Executor>(desk, [&](const pc::Target& t, const std::string& spot, const pc::Target& on) {
        placed += spot + std::to_string(t.window) + ":" + std::to_string(t.pid) + "@" + std::to_string(on.window) + " "; return spot == bad ? pc::Done{Failure::VerifyFailed, "놓지 못했어."} : pc::Done{Failure::None, "놓은 것을 확인했어."}; });
    pc::TaskBook b; b.use(x);
    auto go = [&](const char* words, const char* input, bool dot = false, bool voice = false) { placed.clear(); desk->ran.clear(); return b.propose("window.pair", words, input, false, voice, dot); };

    pc::Task t = go("메모장 > 계산기", "메모장이랑 계산기 나란히 놔 줘");
    CHECK(t.status == Status::Succeeded && placed == "left1:10@1 right4:30@1 " && desk->ran == "focus4 focus1 ");
    CHECK(say::result(t) == "메모장이랑 계산기 창을 나란히 놓았어." && !has(pc::resultText(say::redacted(t)), "할 일"));  // 창 제목은 말하지도 /debug 에 남기지도 않는다
    CHECK(go("계산기 > 메모장", ".계산기 메모장 반씩", true).status == Status::Succeeded && placed == "left4:30@4 right1:10@4 " && go("메모장 > 계산기", "메모장이랑 계산기 나란히", false, true).status == Status::Succeeded);
    CHECK(go("메모장 > 계산기", "메모장이랑 계산기 나란히 놓지 마").status == Status::Pending && placed.empty() && go("메모장 > 크롬", "메모장이랑 계산기 나란히 놔 줘").status == Status::Pending && go("메모장 > 계산기", "메모장이랑 계산기 중에 뭐가 좋아?").status == Status::Pending && placed.empty());
    t = go("메모장 > 크롬", "메모장이랑 크롬 나란히 놔 줘"); CHECK(t.status == Status::Pending && t.choices.size() == 2);  // 크롬 창이 둘이면 고른다
    t = go("크롬 > 크롬", "크롬 창 두 개 나란히 놔 줘"); CHECK(t.status == Status::Succeeded && placed == "left2:20@2 right3:20@2 ");
    CHECK(go("메모장 > 메모장", "메모장 나란히 놔 줘").fail == Failure::NoTarget && go("메모장", "메모장 나란히 놔 줘").fail == Failure::NoTarget && placed.empty());
    CHECK(go("window:1:10 > 메모장", "메모장 나란히 놔 줘").fail == Failure::NoTarget && placed.empty());  // 달리 불렀어도 같은 창이다
    CHECK(go("메모장 > 계산기", "계산기는 나란히 놓지 말고 크롬 켜 줘").status == Status::Pending && placed.empty());
    t = go("메모장 > 그림판", "메모장이랑 그림판 나란히 놔 줘"); CHECK(t.fail == Failure::NoTarget && has(say::result(t), "그림판: 그 이름의 열린 창") && placed.empty());
    bad = "right"; t = go("메모장 > 계산기", "메모장이랑 계산기 나란히 놔 줘"); CHECK(t.status == Status::Failed && has(t.why, "왼쪽 창만 놓았어") && desk->ran.empty());
    bad = "left"; t = go("메모장 > 계산기", "메모장이랑 계산기 나란히 놔 줘"); CHECK(t.status == Status::Failed && placed == "left1:10@1 "); bad.clear();

    CHECK(has(pc::instruction(*x), "window.pair") && !has(pc::instruction(*desk), "window.pair") && has(dot::instruction(), "window.pair") && !dot::parsePlan("window.pair|메모장 > 계산기").error && dot::parsePlan("window.pair|메모장").error);
    // 시킨 말일 때만 바로 놓는다(사용자 결정 8135599517, #175 바퀴 2). 타자와 `.`이 같다. 창 크기도 부탁 바로 뒤에 짧게 거두면 묻는다
    struct Any : pc::Executor { bool supports(Action) const override { return true; } pc::Found find(Action, const std::string& w) override { return {Failure::None, "", {{w, w, "", 1, 2}}}; } pc::Done run(Action, const pc::Target&) override { return {}; } };
    const auto all = std::make_shared<Any>(); const std::string two = "메모장 > 계산기";
    const auto did = [&](const char* a, const std::string& w, const std::string& in, bool dot) { pc::TaskBook t2; t2.use(all); return t2.propose(a, w, in, false, false, dot).status == Status::Succeeded; };
    for (const bool dot : {false, true}) {
        const auto want = [&](const char* a, const std::string& w, const std::string& in, bool now) { if (did(a, w, in, dot) != now) { std::printf("%s%s: %s\n", now ? "시켰는데 물음" : "시키지 않았는데 바로 함", dot ? "(.)" : "", in.c_str()); ++failures; } };
        for (const char* in : {"메모장이랑 계산기 나란히 놔 줘", "메모장 계산기 반씩", "메모장이랑 계산기 나란히 놓아 줄 수 있어?", "메모장이랑 계산기 나란히 정렬", "베껴 써야 하니까 메모장이랑 계산기 나란히 놔 줘", "메모장이랑 계산기 나란히 놔 줘 고마워", "메모장이랑 계산기 나란히 놔 줘 비교하게", "크롬 말고 메모장이랑 계산기 나란히 놔 줘", "메모장이랑 크롬 말고 계산기랑 나란히 놔 줘"}) want("window.pair", two, in, true);
        for (const char* in : {"메모장이랑 계산기 나란히 놓는 법 알려 줘", "메모장이랑 계산기 나란히 놔도 돼?", "형이 메모장이랑 계산기 나란히 놔 달래", "이모는 메모장이랑 계산기 반씩 놓고 써", "어제 메모장이랑 계산기 나란히 놨어", "나는 메모장이랑 계산기 나란히 놓고 일해", "메모장이랑 계산기 나란히 놓고 정리하는 중", "메모장이랑 계산기 나란히 놓지 않아도 돼", "메모장이랑 계산기 나란히 놔 줘 아니 됐어", "메모장이랑 계산기 반씩 놔 줘. 잠깐만", "메모장이랑 계산기 나란히 놔 줘 푸딩",
                "메모장이랑 계산기 말고 그림판이랑 크롬 나란히 놔 줘", "메모장이랑 계산기 말고 크롬이랑 나란히 놔 줘", "메모장이랑 계산기가 아니라 그림판이랑 계산기 나란히", "메모장 대신 그림판이랑 계산기 나란히 놔 줘"}) want("window.pair", two, in, false);
        for (const auto& [a, said] : std::vector<std::pair<const char*, const char*>>{{"window.min", "그림판 내려 줘"}, {"window.max", "그림판 최대화해 줘"}, {"window.restore", "그림판 복원해 줘"}}) {
            for (const char* after : {"", " 고마워", " 빨리", " 알겠지?", " 창이 너무 많아", " 복잡해서", " 아까부터 거슬려", " 숙제는 이따 할래", " 알람은 취소해 줘", " 그리고 볼륨 줄여 줘", " 하늘아"}) want(a, "그림판", std::string(said) + after, true);
            for (const char* after : {" 잠깐만", ". 스톱", ", 기다려", " 아니야", " 놔둬", " 안 해", " 나중에", " 그거 말고", " 땡", " 마음 바뀌었어", " 후회했어", " 놔두자", " 미안 잘못 말했어", " 다시 생각해 보니 안 해도 돼", " 방금 한 말 취소", " 어라 이게 아닌데", " 없던 걸로 해", " 역시 그대로 둘래 됐어요"}) want(a, "그림판", std::string(said) + after, false);
        }
    }
    std::printf(failures ? "pair_tests: %d failures\n" : "pair_tests ok\n", failures);
    return failures ? 1 : 0;
}
