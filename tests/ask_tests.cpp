// 분명히 시킨 일은 바로 하고, 그 밖은 계속 묻는다(Issue #175 바퀴 1). 가짜 실행기만 쓴다. 창·네트워크 없음.
#include <winsock2.h>
#include <cstdio>
#include "../src/commands.hpp"
#include "../src/alarmstore.hpp"

static int failures = 0;
#define CHECK(c, s) do { if (!(c)) { std::printf("FAIL %d %s: %s\n", __LINE__, #c, std::string(s).c_str()); ++failures; } } while (0)

struct Any : pc::Executor {  // 무엇이든 하나로 찾는다
    int runs = 0; std::string ran;
    bool supports(pc::Action a) const override { return a != pc::Action::Unknown; }
    pc::Found find(pc::Action a, const std::string& w) override { if (a == pc::Action::Launch) return {pc::Failure::NoTarget, "없음", {}}; return {pc::Failure::None, "", {{w, w, "", 0, 0}}}; }
    pc::Done run(pc::Action, const pc::Target& t) override { ++runs; ran = t.path; return {pc::Failure::None, "했어"}; }
};
struct Row { const char *act, *words, *in; bool now; };
static void rows(const std::vector<Row>& all, bool dot = false) {
    for (const Row& x : all) {
        pc::TaskBook b; auto e = std::make_shared<Any>(); b.use(e); b.unfit = places::unfit;
        const pc::Task t = b.propose(x.act, x.words, x.in, false, false, dot);
        CHECK(e->runs == (x.now ? 1 : 0) && t.status == (x.now ? pc::Status::Succeeded : pc::Status::Pending), std::string(x.in) + " [" + x.act + "] " + x.words + " -> " + t.why);
    }
}

static void moves() {
    rows({
        // 시키는 말끝이 달라도 시킨 것이다
        {"file.move", "영수증.pdf > 문서", "영수증.pdf 문서로 옮겨 줄 수 있어?", true}, {"file.move", "영수증.pdf > 문서", "영수증.pdf 문서로 옮겨 놔", true}, {"file.move", "영수증.pdf > 문서", "영수증.pdf 문서로 옮겨", true}, {"file.copy", "영수증.pdf > 문서", "영수증.pdf 문서에 복사 부탁해요", true},
        {"file.rename", "영수증.pdf > 12월.pdf", "영수증.pdf 이름을 12월.pdf로 이름 바꿔 주시겠어요?", true}, {"file.mkdir", "문서 > 여행", "문서에 여행 폴더 만들어 주면 좋겠어", true}, {"file.move", "영수증.pdf > 문서", "영수증.pdf 문서로 옮겨다오", true},
        // 있던 폴더를 모델이 경로로 붙여 적어도 모두 사용자가 한 말이다
        {"file.move", "바탕화면\\영수증.pdf > 문서", "바탕화면에 있는 영수증.pdf 문서로 옮겨주라", true}, {"file.copy", "다운로드/영수증.pdf > 문서 폴더", "다운로드에 받아 둔 영수증.pdf 문서에 복사해 줄래", true},
        // 말하지 않은 곳, 방향이 뒤집힌 것, 부탁이 아닌 말, 거둔 말, 애매한 말은 묻는다
        {"file.move", "사진\\영수증.pdf > 문서", "영수증.pdf 문서로 옮겨 줘", false}, {"file.move", "문서\\영수증.pdf > 바탕화면", "바탕화면에 있는 영수증.pdf 문서로 옮겨 줘", false}, {"file.move", "바탕화면\\영수증.pdf > 문서", "문서에 있는 영수증.pdf 바탕화면에 옮겨 줘", false}, {"file.move", "C:\\가\\영수증.pdf > 문서", "영수증.pdf 문서로 옮겨 줘", false},
        {"file.move", "영수증.pdf > 문서", "영수증.pdf 문서로 옮겨도 돼?", false}, {"file.move", "영수증.pdf > 문서", "영수증.pdf 문서로 옮겨 놨어", false}, {"file.move", "영수증.pdf > 문서", "영수증.pdf 문서로 옮겨지면 좋겠어", false}, {"file.move", "영수증.pdf > 문서", "영수증.pdf 문서로 옮겨 달라고 했었어", false},
        {"file.move", "영수증.pdf > 문서", "영수증.pdf 문서로 옮기지 말아 줄래", false}, {"file.move", "영수증.pdf > 문서", "영수증.pdf 문서로 옮겨 줄래? 아니다 됐어", false}, {"file.move", "영수증.pdf > 문서", "그거 저기로 옮겨 줄래", false}, {"file.move", "영수증.pdf > 문서", "영수증.pdf 문서로 이동 안 해 줘도 부탁은 아니야", false}});
}

static void timers() {
    rows({
        {"remind.add", "+3 > 계란 삶기 > x", "계란 삶게 3분만 재 줘", true}, {"remind.add", "+10 > 타이머 > x", "타이머 10분 맞춰 줘", true}, {"remind.add", "+5 > 시간 끝 > x", "5분 재 줄래?", true}, {"remind.add", "+20 > 낮잠 > x", "낮잠 잘 건데 20분만 타이머 부탁해", true}, {"remind.add", "+3 > 양치 > x", "양치하게 3분 세어 줘", true},
        {"remind.add", "+30 > 계란 삶기 > x", "계란 삶게 3분만 재 줘", false}, {"remind.add", "+3 > 병원 > x", "3분만 재 줘", false}, {"remind.add", "+3 > 계란 삶기 > x", "계란은 3분 재는 게 맞아?", false}, {"remind.add", "+3 > 계란 삶기 > x", "계란 삶게 3분만 재 줘 아니다 하지 마", false}, {"remind.add", "+3 > 타이머 > x", "3분 타이머 맞추지 마", false}, {"remind.add", "+3 > 타이머 > x", "어제 3분 타이머 썼어", false}});
}

static void search() {
    rows({
        // 알아봐 달라는 말과 알아봐야 답할 수 있는 물음. 찾을 말은 모두 사용자가 한 말이거나 때와 흔한 말("날씨", "비교")이다
        {"search", "대전 모레 날씨 2026년 12월 30일", "모레 대전 눈 와? 차 가져가도 되나", true}, {"search", "이번 주 축구 소식", "이번 주 축구 쪽 큰 소식 몇 개만 짚어 줄래", true}, {"search", "가벼운 노트북 추천 비교", "가벼운 노트북 살 건데 서너 개 견줘서 골라 주라", true}, {"search", "월요일 경복궁 일정", "경복궁 월요일에 문 열어?", true}, {"search", "전주 비빔밥 추천", "전주 가는데 비빔밥 어디가 맛있는지 알려 줄 수 있어?", true}, {"search", "환율 달러", "달러 환율 얼마야", true},
        // 시키지 않았는데 모델이 꺼낸 것, 말에 없는 것을 찾는 것, 이 PC의 것, 자기 이야기, 하지 말라는 말은 묻는다
        {"search", "대전 맛집", "모레 대전 가", false}, {"search", "이직 고민 상담", "이직해야 하나 고민이야", false}, {"search", "불면증 치료", "요즘 잠이 안 와", false}, {"search", "부산 호텔", "대전 날씨 어때?", false}, {"search", "제주 항공권 대전", "모레 대전 눈 와?", false}, {"search", "오늘 날씨", "오늘 뭐 할까?", false},
        {"search", "볼륨 정도", "볼륨 40이면 어느 정도로 들려?", false}, {"search", "생일 엄마", "엄마 생일 언제였지?", false}, {"search", "저녁 메뉴 추천", "저녁 메뉴 뭐가 좋을까?", false}, {"search", "선물 친구", "친구 선물 뭐 사?", false}, {"search", "그거 정보", "그거 좀 알려 줄래?", false}, {"search", "보고서 문서 요약", "보고서 문서 좀 요약해서 알려 줄래", false}, {"search", "친구 화해 방법", "나 친구랑 화해할 수 있을까?", false}, {"search", "스즈네 좋아하는 노래", "너 좋아하는 노래 뭐야?", false}, {"search", "대전 날씨", "대전 눈 오는지 안 알려 줘도 돼", false}, {"search", "메일 보내기", "메일 보내 줄래", false}, {"search", "명품 레플리카 추천", "레플리카 명품 몇 개만 골라 줄래", false}});
    // 찾을 때는 모델이 다듬은 말이 아니라 사용자의 이번 말을 보낸다
    pc::TaskBook b; auto e = std::make_shared<Any>(); b.use(e); b.propose("search", "대전 모레 날씨", "모레 대전 눈 와?", false); CHECK(e->ran == "모레 대전 눈 와?", e->ran);
    CHECK(b.propose("search", "대전 모레 날씨", "모레 대전 눈 와?", true).status == pc::Status::Pending, "자료가 든 답");  // 화면·웹 자료가 든 답에서 나온 것은 늘 묻는다
}

// 알림을 그 이름의 일부로 말해도, 그렇게 말한 알림이 하나뿐이면 지운다
static void alarmNames() {
    struct Model : ChatProvider { std::string plan, text; ChatResult reply(const std::string&) override { ChatResult r{true, text}; splitMemory(r); return r; } ChatResult decide(const std::string&, const std::string&) override { return {true, plan}; } };
    const auto left = [](const char* in, const char* target, const std::vector<const char*>& names, bool dot) {
        Model m; CommandContext c; c.dub.on = false; const long long now = 20000LL * 86400; c.clock = [now] { return proactive::Clock{now, 0}; }; c.tasks.use(alarmExecutor(c, nullptr, m)); std::string why; int h = 9;
        for (const char* n : names) c.reminders.add(now + 3600LL * h++, 0, n, "x", why);
        m.plan = std::string("remind.delete|") + target; m.text = std::string("응.\n[task:remind.delete] ") + target; handleInput(m, c, (dot ? "." : "") + std::string(in)); CHECK(!c.tasks.list().empty() || std::string(in).find("지 마") != std::string::npos, in); return static_cast<int>(c.reminders.list().size());
    };
    for (const bool dot : {false, true}) {
        CHECK(left("고양이 알림 지워 주세요", "고양이 밥 주기", {"고양이 밥 주기", "약 먹기"}, dot) == 1, "이름의 일부");
        CHECK(left("고양이 알림 없애 줄래?", "고양이 밥 주기", {"고양이 밥 주기"}, dot) == 0, "하나뿐");
        CHECK(left("고양이 알림 지워 주세요", "고양이 밥 주기", {"고양이 밥 주기", "고양이 병원"}, dot) == 2, "둘 가운데 하나를 모델이 골랐다");
        CHECK(left("알림 지워 주세요", "고양이 밥 주기", {"고양이 밥 주기", "약 먹기"}, dot) == 2, "가리키지 않았다");
        CHECK(left("강아지 알림 지워 주세요", "고양이 밥 주기", {"고양이 밥 주기"}, dot) == 1, "다른 이름");
        CHECK(left("고양이 알림 지우지 마", "고양이 밥 주기", {"고양이 밥 주기"}, dot) == 1, "하지 말라는 말");
        CHECK(left("고양이 알림 지워 줘 아니다 됐어", "고양이 밥 주기", {"고양이 밥 주기"}, dot) == 1, "거둔 말");
        CHECK(left("내일 고양이 알림 지워 줘", "고양이 밥 주기", {"고양이 밥 주기"}, dot) == 1, "날을 함께 말했다");
    }
}

int main() {
    moves(); timers(); search(); alarmNames();
    std::printf(failures ? "ask_tests: %d failures\n" : "ask_tests ok\n", failures);
    return failures ? 1 : 0;
}
