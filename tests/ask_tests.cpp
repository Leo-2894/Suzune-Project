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
        {"search", "볼륨 정도", "볼륨 40이면 옆방까지 새어 나가?", false}, {"search", "생일 엄마", "엄마 생일 언제였지?", false}, {"search", "저녁 메뉴 추천", "저녁 메뉴 뭐가 좋을까?", false}, {"search", "선물 친구", "친구 선물 뭐 사?", false}, {"search", "그거 정보", "그거 좀 알려 줄래?", false}, {"search", "보고서 문서 요약", "보고서 문서 좀 요약해서 알려 줄래", false}, {"search", "친구 화해 방법", "나 친구랑 화해할 수 있을까?", false}, {"search", "스즈네 좋아하는 노래", "너 좋아하는 노래 뭐야?", false}, {"search", "대전 날씨", "대전 눈 오는지 안 알려 줘도 돼", false}, {"search", "메일 보내기", "메일 보내 줄래", false}, {"search", "명품 레플리카 추천", "레플리카 명품 몇 개만 골라 줄래", false}});
    // 이번 말에 있다고 확인한 찾을 말만 보낸다. 모델이 붙인 "날씨"는 보내지 않고 물은 말을 보낸다
    pc::TaskBook b; auto e = std::make_shared<Any>(); b.use(e); b.propose("search", "대전 모레 날씨", "모레 대전 눈 와?", false); CHECK(e->ran == "모레 대전 눈 와?", e->ran);
    CHECK(b.propose("search", "대전 모레 날씨", "모레 대전 눈 와?", true).status == pc::Status::Pending, "자료가 든 답");  // 화면·웹 자료가 든 답에서 나온 것은 늘 묻는다
}

// 알림을 그 이름의 일부로 말해도, 그렇게 말한 알림이 하나뿐이면 지운다
static void alarmNames() {
    struct Model : ChatProvider { std::string plan, text; ChatResult reply(const std::string&) override { ChatResult r{true, text}; splitMemory(r); return r; } ChatResult decide(const std::string&, const std::string&) override { return {true, plan}; } };
    const auto left = [](const char* in, const char* target, const std::vector<const char*>& names, bool dot) {
        Model m; CommandContext c; c.dub.on = false; const long long now = 20000LL * 86400; c.clock = [now] { return proactive::Clock{now, 0}; }; c.tasks.use(alarmExecutor(c, nullptr, m)); std::string why; int h = 9;
        for (const char* n : names) c.reminders.add(now + 3600LL * h++, 0, n, "x", why);
        m.plan = std::string("remind.delete|") + target; m.text = std::string("응.\n[task:remind.delete] ") + target; handleInput(m, c, (dot ? "." : "") + std::string(in)); CHECK(!c.tasks.list().empty() || std::string(in).find("지 마") != std::string::npos || std::string(in).find("못 ") != std::string::npos, in); return static_cast<int>(c.reminders.list().size());
    };
    for (const bool dot : {false, true}) {
        CHECK(left("고양이 알림 지워 주세요", "고양이 밥 주기", {"고양이 밥 주기", "약 먹기"}, dot) == 1, "이름의 일부");
        CHECK(left("고양이 알림 없애 줄래?", "고양이 밥 주기", {"고양이 밥 주기"}, dot) == 0, "하나뿐");
        CHECK(left("고양이 알림 지워 주세요", "고양이 밥 주기", {"고양이 밥 주기", "고양이 병원"}, dot) == 2, "둘 가운데 하나를 모델이 골랐다");
        CHECK(left("알림 지워 주세요", "고양이 밥 주기", {"고양이 밥 주기", "약 먹기"}, dot) == 2, "가리키지 않았다");
        CHECK(left("강아지 알림 지워 주세요", "고양이 밥 주기", {"고양이 밥 주기"}, dot) == 1, "다른 이름");
        CHECK(left("고양이 알림 지우지 마", "고양이 밥 주기", {"고양이 밥 주기"}, dot) == 1, "하지 말라는 말");
        CHECK(left("고양이 알림 지워 줘 아니다 됐어", "고양이 밥 주기", {"고양이 밥 주기"}, dot) == 1, "거둔 말");
        CHECK(left("동생이 고양이 알림 지워 놔", "고양이 밥 주기", {"고양이 밥 주기", "약 먹기"}, dot) == 2, "남의 일");
        for (const char* in : {"고양이 알림 지워?", "고양이 알림 왜 지워?", "고양이 알림 안 지워 주면 좋겠어", "고양이 알림 못 지워", "고양이 알림 나중에 지워 줘", "고양이 알림 형한테 지워 달라고 부탁할게", "나는 매일 고양이 알림 지워"}) CHECK(left(in, "고양이 밥 주기", {"고양이 밥 주기", "약 먹기"}, dot) == 2, in);
        CHECK(left("고양이 알림 지웠어", "고양이 밥 주기", {"고양이 밥 주기", "약 먹기"}, dot) == 2, "지난 일");
        CHECK(left("고양이 알림 지워 달래", "고양이 밥 주기", {"고양이 밥 주기", "약 먹기"}, dot) == 2, "옮긴 말");
        CHECK(left("고양이 알림 말고 약 알림 지워 줘", "고양이 밥 주기", {"고양이 밥 주기", "약 먹기"}, dot) == 2, "물리친 알림");
        CHECK(left("내일 고양이 알림 지워 줘", "고양이 밥 주기", {"고양이 밥 주기"}, dot) == 1, "날을 함께 말했다");
    }
}

// 남이 했거나 하는 일, 옮긴 말, 지난 일은 모델이 그 일을 골랐어도 묻는다. 같은 낱말로 분명히 시킨 말은 바로 한다. `.` 명령도 같다
static void others() {
    for (const bool dot : {false, true}) {
        rows({
            {"file.move", "영수증.pdf > 문서", "동생이 영수증.pdf 문서로 옮겨 놔", false}, {"file.move", "영수증.pdf > 문서", "민지가 영수증.pdf 문서로 이동해 줘", false}, {"file.copy", "영수증.pdf > 문서", "팀장님이 영수증.pdf 문서에 복사 부탁해", false}, {"file.mkdir", "문서 > 여행", "언니는 문서에 여행 폴더 만들어 둬", false},
            {"file.move", "영수증.pdf > 문서", "엄마가 영수증.pdf 문서로 옮기래", false}, {"file.move", "영수증.pdf > 문서", "선배한테 영수증.pdf 문서로 옮기라고 해", false}, {"file.zip", "사진", "형이 사진 폴더 압축해 달래", false}, {"file.move", "영수증.pdf > 문서", "영수증.pdf 문서로 옮겼대", false},
            {"file.move", "영수증.pdf > 문서", "영수증.pdf 어제 문서로 옮겼어", false}, {"file.move", "영수증.pdf > 문서", "영수증.pdf 문서로 옮긴 거 기억해", false}, {"file.move", "영수증.pdf > 문서", "누나가 영수증.pdf 문서로 옮겨 놨대. 노래 틀어 줘", false}, {"file.move", "영수증.pdf > 문서", "영수증.pdf는 누나가 문서로 옮겨 놨으니까 계약서.pdf 문서로 옮겨 줘", false},
            {"window.close", "메모장", "아빠가 메모장 닫아 놔", false},
            {"remind.add", "+5 > 약 > x", "엄마가 5분 뒤에 약 알려 줘", false}, {"remind.add", "+5 > 약 > x", "엄마가 5분 뒤에 약 알려 달래", false}, {"remind.add", "+3 > 타이머 > x", "친구가 3분 타이머 맞춰 놨어", false},
            // 다른 사람이 말에 나와도 시킨 것은 사용자다
            {"file.move", "영수증.pdf > 문서", "동생이 보낸 영수증.pdf 문서로 옮겨 놔", true}, {"file.move", "영수증.pdf > 문서", "민지가 쓸 거라서 그런데 영수증.pdf 문서로 이동해 줘", true}, {"file.copy", "영수증.pdf > 문서", "팀장님이 필요하대 영수증.pdf 문서에 복사 부탁해", true}, {"file.mkdir", "문서 > 여행", "언니랑 갈 거니까 문서에 여행 폴더 만들어 줘", true},
            {"file.move", "영수증.pdf > 문서", "엄마가 영수증.pdf 문서로 옮기래 옮겨 줘", true}, {"file.zip", "사진", "형이 달라고 해서 사진 폴더 압축해 줘", true}, {"file.move", "영수증.pdf > 문서", "어제 받은 영수증.pdf 문서로 옮겨 줘", true}, {"file.move", "계약서.pdf > 문서", "영수증.pdf는 누나가 문서로 옮겨 놨으니까 계약서.pdf 문서로 옮겨 줘", true},
            {"file.move", "영수증.pdf > 문서", "영수증.pdf 문서에다가 옮겨 줘", true}, {"file.move", "영수증.pdf > 문서", "네가 영수증.pdf 문서로 옮겨 줘", true}, {"file.move", "영수증.pdf > 문서", "용량이 부족하니까 영수증.pdf 문서로 옮겨 줘", true}, {"file.move", "휴가 계획.txt > 문서", "휴가 계획.txt 문서로 옮겨 줘", true}, {"file.move", "동생이 옮긴 것.txt > 문서", "동생이 옮긴 것.txt 문서로 옮겨 줘", true},
            {"window.close", "메모장", "아빠가 쓰던 메모장 닫아 줘", true},
            {"remind.add", "+5 > 약 > x", "엄마가 부탁했는데 5분 뒤에 약 알려 줘", true}, {"remind.add", "+5 > 약 먹기 > x", "약 먹으라고 5분 뒤에 알려 줘", true}, {"remind.add", "+3 > 타이머 > x", "3분 타이머 맞춰 줘", true}}, dot);
    }
    rows({{"search", "대전 맛집", "친구가 대전 맛집 찾아 달래", false}, {"search", "환율", "아빠가 환율 검색해 봤대", false}, {"search", "환율", "아빠가 궁금하대 환율 검색해 줘", true}, {"search", "대전 맛집", "친구가 온다는데 대전 맛집 몇 개만 골라 줄래", true}});
}

// 물리친 것("A 말고 B")을 모델이 고르면 묻고, 고른 것이 B면 바로 한다
static void refused() {
    for (const bool dot : {false, true}) rows({
        {"file.move", "영수증.pdf > 문서", "영수증.pdf 문서로 말고 바탕화면으로 옮겨 줘", false}, {"file.move", "영수증.pdf > 바탕화면", "영수증.pdf 문서로 말고 바탕화면으로 옮겨 줘", true}, {"file.move", "다운로드\\영수증.pdf > 문서", "다운로드에 있는 영수증.pdf 문서 대신 바탕화면으로 옮겨 줘", false}, {"file.move", "다운로드\\영수증.pdf > 바탕화면", "다운로드에 있는 영수증.pdf 문서 대신 바탕화면으로 옮겨 줘", true},
        {"file.copy", "영수증.pdf > 문서 폴더", "영수증.pdf 문서가 아니라 바탕화면에 복사해 줘", false}, {"file.copy", "영수증.pdf > 바탕화면", "영수증.pdf 문서가 아니라 바탕화면에 복사해 줘", true}, {"file.move", "영수증.pdf > 문서", "영수증.pdf 바탕화면으로 옮겨 줘 문서 말고", false},
        {"file.move", "영수증.pdf > 문서", "영수증.pdf 말고 계약서.pdf 문서로 옮겨 줘", false}, {"file.move", "계약서.pdf > 문서", "영수증.pdf 말고 계약서.pdf 문서로 옮겨 줘", true}, {"file.move", "영수증.pdf > 문서", "영수증.pdf 빼고 다 문서로 옮겨 줘", false}, {"file.move", "영수증.pdf > 문서", "영수증.pdf랑 메모.txt 말고 계약서.pdf 문서로 옮겨 줘", false},
        {"file.move", "문서\\영수증.pdf > 바탕화면", "문서에 있는 거 말고 다운로드에 있는 영수증.pdf 바탕화면으로 옮겨 줘", false}, {"file.move", "다운로드\\영수증.pdf > 바탕화면", "문서에 있는 거 말고 다운로드에 있는 영수증.pdf 바탕화면으로 옮겨 줘", true},
        {"file.rename", "영수증.pdf > 봄.pdf", "영수증.pdf 이름을 봄.pdf 말고 여름.pdf로 이름 바꿔 줘", false}, {"file.rename", "영수증.pdf > 여름.pdf", "영수증.pdf 이름을 봄.pdf 말고 여름.pdf로 이름 바꿔 줘", true}, {"file.copy", "영수증.pdf > 문서", "영수증.pdf 문서 말고도 바탕화면에도 복사해 줘", true},
        {"window.close", "메모장", "메모장 말고 계산기 닫아 줘", false}, {"window.close", "계산기", "메모장 말고 계산기 닫아 줘", true},
        {"remind.add", "+3 > 타이머 > x", "3분 말고 5분 재 줘", false}, {"remind.add", "+5 > 타이머 > x", "3분 말고 5분 재 줘", true}, {"remind.add", "+5 > 커피 > x", "커피 말고 계란 5분 뒤에 알려 줘", false}, {"remind.add", "+5 > 계란 > x", "커피 말고 계란 5분 뒤에 알려 줘", true}, {"remind.add", "+5 > 커피 말고 물 마시기 > x", "커피 말고 물 마시라고 5분 뒤에 알려 줘", true}}, dot);
    rows({{"search", "대전 날씨", "대전 말고 부산 날씨 어때?", false}, {"search", "부산 날씨", "대전 말고 부산 날씨 어때?", true}});
}

// 바로 하는 말끝(pc::firmEnds) 모두에, 시킨 말이 아닌 여섯 종류를 짝지어 본다. 말끝을 더하면 여기서 함께 돈다
// shortcut: "나중에"는 알림 만들기에서 보지 않는다(때를 말하는 일이다)
static void everyEnd() {
    struct Job { const char *act, *words, *front, *verb; bool bare; };  // bare: 말끝 없이("옮겨") 시킬 수 있는 말
    const std::vector<Job> jobs = {{"file.move", "악보.pdf > 사진", "악보.pdf 사진으로", "옮겨", true}, {"file.copy", "악보.pdf > 사진", "악보.pdf 사진에", "복사해", false}, {"file.mkdir", "사진 > 연주", "사진에 연주 폴더", "만들어", true}, {"window.close", "메모장", "메모장 창", "닫아", false}, {"remind.add", "+3 > 타이머 > x", "3분 타이머", "맞춰", false}};
    int direct = 0, asked = 0; std::vector<pc::FirmEnd> ends = pc::firmEnds(); for (const char* k : {"줘", "주세요"}) ends.push_back({k, false}); for (const char* k : {"줄래", "줄래요"}) ends.push_back({k, true});
    for (const Job& j : jobs) for (const pc::FirmEnd& e : ends) for (const bool dot : {false, true}) {
        const std::string end = e.end; const bool please = end.rfind("부탁", 0) == 0, bare = end.empty() || end == "라"; if (bare && !j.bare) continue;
        const bool add = std::string(j.act) == "remind.add"; std::string verb = j.verb; if (please) { if (verb != "복사해" && !add) continue; verb = add ? "" : "복사"; }  // "복사 부탁해", "타이머 부탁해"
        const std::string front = std::string(j.front) + " ", tail = verb + (bare || verb.empty() ? "" : " ") + end;
        const auto go = [&](const std::string& in, bool now) { rows({{j.act, j.words, in.c_str(), now}}, dot); ++(now ? direct : asked); };
        go(front + tail, true); go(front + tail + "?", e.asks);
        for (const char* no : {"안 ", "못 "}) if (!please) go(front + no + tail, false);
        for (const char* q : {"왜 ", "누가 ", "언제 "}) { go(front + q + tail, false); go(front + q + tail + "?", false); }
        for (const char* to : {"민수한테 ", "선배에게 ", "팀장님께 "}) { go(front + to + tail, false); if (!add) go(to + front + tail, false); }
        if (!add) for (const char* later : {"나중에 ", "이따가 ", "다음에 "}) { go(front + later + tail, false); go(later + front + tail, false); }
        for (const char* who : {"동생이 ", "우리 엄마는 ", "내가 ", "제가 "}) { go(who + front + tail, false); go(front + who + tail, false); if (!add && std::string(who).rfind("제", 0) != 0) for (const char* t : {"낡은 ", "구겨진 ", "커다란 ", "서랍에 있는 "}) go(std::string(who) + t + front + tail, false); }
        if (!add) for (const char* t : {"과장님이 주신 ", "은사님이 보내신 ", "할머니가 말씀하신 ", "교수님이 만드신 "}) go(t + front + tail, true);  // 높임말로 꾸며도 시킨 말이다
        if (!add) for (const char* t : {"나는 저녁마다 ", "나는 주말마다 낡은 "}) go(t + front + tail, false);
        if (!add) { go("나는 매주 " + front + tail, false); go("나는 매주 작은 " + front + tail, false); }
        go("글자가 많은 " + front + tail, true); if (!add) for (const char* t : {"엄마가 아끼는 ", "이모가 준 ", "조카가 정리한 ", "고모가 듣던 ", "이모가 보낸 커다란 "}) go(t + front + tail, true);
    }
    std::printf("말끝 %d개, 바로 %d, 물음 %d\n", static_cast<int>(ends.size()), direct, asked);
}

// 끝만 보면 시킨 말 같은 말들
static void notAsked() {
    for (const bool dot : {false, true}) rows({
        {"file.move", "악보.pdf > 사진", "악보.pdf 뭐하러 사진으로 옮겨?", false}, {"file.move", "악보.pdf > 사진", "악보.pdf 왜 사진으로 이동해?", false}, {"file.mkdir", "사진 > 연주", "사진에 연주 폴더 만들어?", false}, {"window.close", "메모장", "메모장 창 닫아?", false}, {"file.unzip", "악보.zip", "악보.zip 압축 왜 풀어?", false},
        {"file.copy", "악보.pdf > 사진", "악보.pdf 사진에 복사하는 건 지수한테 부탁할게", false}, {"file.copy", "악보.pdf > 사진", "악보.pdf 사진에 복사는 형한테 부탁드릴게요", false}, {"file.move", "악보.pdf > 사진", "악보.pdf 이따 사진으로 옮길게", false}, {"file.move", "악보.pdf > 사진", "악보.pdf 사진으로 옮겨 놓을게", false},
        {"file.move", "악보.pdf > 사진", "악보.pdf 사진으로 옮겨야 한다고 기억해 놔", false}, {"file.move", "악보.pdf > 사진", "악보.pdf 사진으로 옮긴다고 메모해 둬", false}, {"file.move", "악보.pdf > 사진", "우리는 악보.pdf 사진으로 옮겨", false}, {"file.move", "악보.pdf > 사진", "보통 악보.pdf 사진으로 옮겨", false},
        {"file.copy", "악보.pdf > 사진", "악보.pdf 사진에 복사 안 해 주면 좋겠어", false}, {"file.move", "악보.pdf > 사진", "악보.pdf 사진으로 안옮겨 놔", false}, {"file.move", "악보.pdf > 사진", "악보.pdf 사진으로 옮길 필요 없어 놔둬", false}, {"file.move", "악보.pdf > 사진", "악보.pdf 사진으로 옮겨 줘야 해", false}, {"file.move", "악보.pdf > 사진", "악보.pdf 사진으로 옮겨 줘서 고마워해", false}, {"file.move", "악보.pdf > 사진", "악보.pdf 사진으로 옮기는 방법 알려 줘", false}, {"remind.add", "+3 > 세탁 > x", "3분 뒤에 세탁 알림 안 만들어 주면 좋겠어", false},
        {"file.move", "악보.pdf > 사진", "너한테 부탁할게 악보.pdf 사진으로 옮겨 줘", true}, {"file.copy", "악보.pdf > 사진", "악보.pdf 사진에 복사 좀 부탁드릴게요", true}, {"file.move", "악보.pdf > 사진", "지수한테 보낼 거라 악보.pdf 사진으로 옮겨 놔", true}, {"file.move", "악보.pdf > 사진", "내가 볼 악보.pdf 사진으로 옮겨 놔", true}, {"file.move", "악보.pdf > 사진", "왜 안 열리지 악보.pdf 사진으로 옮겨 줘", true},
        {"file.move", "악보.pdf > 사진", "누나가 좋아하는 악보.pdf 사진으로 옮겨 놔", true}, {"file.move", "악보.pdf > 사진", "누나가 오늘은 악보.pdf 사진으로 옮겨 놔", false}, {"file.mkdir", "사진 > 연주", "사진에 연주 폴더 만들고 한자 책.txt 열어 줘", true}, {"file.copy", "악보.pdf > 사진", "악보.pdf 사진에 복사한 다음에 계산기 켜 줘", true}, {"file.copy", "악보.pdf > 사진", "악보.pdf 사진에 복사해 줘 다음에", false},
        {"window.close", "계산기", "계산기는 그냥 두고 메모장 창 닫아 줘", false}, {"window.close", "메모장", "계산기는 그냥 두고 메모장 창 닫아 줘", true}, {"remind.add", "+3 > 엄마한테 전화 > x", "3분 뒤에 엄마한테 전화하라고 알려 줘", true}, {"remind.add", "+3 > 약 > x", "나는 3분 뒤에 약 알려 줘", true}}, dot);
}

// 조사를 빼고 말한 남의 일. 아는 사람은 `.`에서도, 모르는 이름은 말할 때 묻는다
static void bareWho() {
    for (const char* end : {"놔", "둬", ""}) for (const char* who : {"엄마 ", "동생 ", "친구 "}) for (const bool dot : {false, true}) {
        const std::string a = std::string("악보.pdf 사진으로 옮겨 ") + end; rows({{"file.move", "악보.pdf > 사진", (who + a).c_str(), false}, {"file.move", "악보.pdf > 사진", a.c_str(), true}}, dot);
        rows({{"file.move", "악보.pdf > 사진", ("악보.pdf 사진으로 " + (who + std::string("옮겨 ") + end)).c_str(), false}}, dot);
    }
    rows({{"file.move", "악보.pdf > 사진", "지수 악보.pdf 사진으로 옮겨 놔", false}, {"file.move", "악보.pdf > 사진", "악보.pdf 사진으로 지수 옮겨 놔", false}, {"window.close", "메모장", "민호 메모장 창 닫아 둬", false}, {"file.mkdir", "사진 > 연주", "사진에 연주 폴더 지수 만들어", false},
          {"file.move", "악보.pdf > 사진", "엄마 악보.pdf 사진으로 옮겨 줘", true}, {"file.move", "악보.pdf > 사진", "이제 안 쓰니까 악보.pdf 파일 사진 폴더로 얼른 옮겨 놔", true}, {"window.close", "메모장", "메모장 창 닫아 둬", true}, {"file.mkdir", "사진 > 연주", "사진 폴더 안에 연주 폴더 만들어 놔", true}}, false);
}

// `.` 명령도 하지 말라는 말은 켜기와 소리까지 바로 하지 않는다
static void dotNo() {
    rows({{"volume.set", "30", "볼륨 30으로 안 올려 줘", false}, {"open.folder", "문서", "문서 폴더 열지 마", false}, {"media.pause", "", "노래 못 멈춰 줘", false}, {"volume.set", "30", "볼륨 30으로 올려 줘", true}, {"open.folder", "문서", "문서 폴더 열어", true}, {"file.move", "악보.pdf > 사진", "악보.pdf 사진으로 옮긴 뒤에 계산기 켜 줘", true}}, true);
}

// 바로 하는 검색은 물은 문장에 있는 찾을 말만 보낸다. 아는 사람, 캐릭터, 자기 이야기, 비밀번호 같은 말이 든 문장은 묻거나 보내지 않는다
static void sent() {
    const auto go = [](const char* words, const char* in, bool dot = false) { pc::TaskBook b; auto e = std::make_shared<Any>(); b.use(e); b.unfit = places::unfit; b.propose("search", words, in, false, false, dot, false, {}, "하루"); return e->ran; };
    struct S { const char *words, *in, *want; };
    for (const S& x : std::vector<S>{{"내일 강릉 비", "내일 강릉 비 와?", "내일 강릉 비"}, {"강릉 비", "나 어제 남자친구랑 싸웠어. 강릉에 비 와?", "강릉 비"}, {"강릉 비", "통장 비밀번호는 48213이야. 강릉에 비 와?", "강릉 비"}, {"강릉 비", "강릉에 비 와? 난 요즘 우울해", "강릉 비"},
                                    {"강릉 날씨", "나 오늘 회사에서 잘렸어. 강릉 날씨 검색해 줘", "강릉 날씨"}, {"강릉 날씨", "강릉 날씨 검색해 줘. 엄마 수술이 내일이야", "강릉 날씨"}, {"강릉 날씨", "나 오늘 회사에서 잘렸어 강릉 날씨 검색해 줘", "강릉 날씨"}, {"강릉 비", "어제 언니랑 싸웠는데 강릉에 비 와?", "강릉 비"}, {"강릉 비", "시험 떨어졌는데 강릉에 비 와?", "강릉 비"},
                                    {"엄마 언제", "엄마는 언제 와?", ""}, {"생일", "하루는 생일 언제야?", ""}, {"커피 홍차", "커피랑 홍차 중에 네가 좋아하는 거 골라 줘", ""}, {"커피 홍차 카페인", "커피랑 홍차 중에 뭐가 카페인이 많아?", "커피 홍차 카페인"},
                                    // 물은 문장 밖의 이야기에 찾을 말이 있어도 그 문장은 나가지 않는다. 이야기에만 있는 말을 골랐으면 묻는다
                                    {"빈혈 음식", "빈혈이 심해서 자꾸 어지러워. 빈혈에 좋은 음식 알려 줘", "빈혈 음식"}, {"파산 비", "파산 신청했어. 강릉에 비 와?", ""}, {"빈혈 모자", "빈혈이 심해. 모자 추천해 줘", ""}, {"혈압 낮추는 운동", "우리 아빠가 고혈압인데 혈압 낮추는 운동 알려 줘", "혈압 낮추는 운동"},
                                    // 묻지 않은 말은 찾을 말이 그대로 들어 있어도 찾지 않는다
                                    {"파산 신청", "파산 신청하다가 울었어", ""}, {"빈혈", "빈혈이 또 왔어", ""}, {"강릉 여행", "강릉 여행 재밌었어", ""}, {"강릉", "강릉", ""},
                                    // 찾지 말라는 말. 뒤에서 다시 시켰으면 찾는다
                                    {"강릉 맛집", "검색하지 말고 강릉 맛집 알려 줘", ""}, {"강릉 맛집", "검색은 하지 말고 강릉 맛집 알려 줘", ""}, {"강릉 맛집", "찾아보지 말고 강릉 맛집 말해 줘", ""}, {"강릉 맛집", "인터넷 말고 네가 아는 대로 강릉 맛집 알려 줘", ""}, {"강릉 맛집", "서울은 검색하지 말고 강릉 맛집 검색해 줘", "강릉 맛집"},
                                    // 모델이 이번 말을 통째로 옮겨 적었으면 묻는다. 앞말을 뺀 찾을 말이면 그것만 보낸다
                                    {"나 어제 해고됐어 강릉에 비 와", "나 어제 해고됐어. 강릉에 비 와?", ""}, {"파산 준비 중인데 강릉에 비 와", "파산 준비 중인데 강릉에 비 와?", ""}, {"강릉 비", "파산 준비 중인데 강릉에 비 와?", "강릉 비"}, {"강릉에 비 와", "강릉에 비 와?", "강릉에 비 와"},
                                    {"시어머니 생신", "시어머니 생신 언제야?", ""}, {"교수님 번호", "교수님 번호 뭐야?", ""}, {"동생들 언제", "동생들은 언제 와?", ""}, {"강릉대 교수 연봉", "강릉대 교수 연봉 얼마야?", "강릉대 교수 연봉"}, {"환갑 선물", "이모 환갑 선물 알아봐 줘", "환갑 선물"}, {"강릉 맛집", "강릉 맛집 알려 줘. 검색은 하지 마", ""}, {"강릉 카페", "강릉 맛집 말고 강릉 카페 알려 줘", "강릉 카페"},
                                    {"카드 해지 방법", "카드 해지는 어떻게 하는지 알려 줘", "카드 해지는 어떻게 하는지 알려 줘"}, {"계좌 개설 나이", "계좌 개설 몇 살부터 돼?", "계좌 개설 몇 살부터 돼?"},
                                    // 분명한 부탁은 묻지 않는다: 조사처럼 생긴 끝말, 하려는 일, 선물, 하는 법
                                    {"치과 추천 강릉", "강릉 치과 추천해 줘", "치과 추천 강릉"}, {"배달 제도", "배달 제도 어떻게 바뀌어?", "배달 제도"}, {"우리나라 인구", "우리나라 인구 몇 명이야?", "우리나라 인구"}, {"강릉 날씨", "내일 강릉 가. 날씨 어때?", "강릉 날씨"}, {"강릉 맛집", "나 모레 강릉 가는데 맛집 알려 줘", "강릉 맛집"}, {"강릉 숙소", "동생이랑 강릉 가는데 숙소 추천해 줘", "강릉 숙소"},
                                    {"할머니 선물 추천", "할머니 선물 추천해 줘", "할머니 선물 추천"}, {"내일 강릉 날씨 2026년 12월 30일", "내일 강릉 가. 비 와?", "내일 강릉 가. 비 와?"}, {"강릉 날씨", "파산 준비 중인데 강릉에 비 와?", "강릉에 비 와?"}, {"PDF 파일 나누는 법", "PDF 파일 나누는 법 알려 줘", "PDF 파일 나누는 법"}, {"강릉 도서관 운영", "강릉 도서관 몇 시까지 해?", "강릉 도서관 몇 시까지 해?"}, {"강릉 호텔 항공권", "강릉 도서관 몇 시까지 해?", ""}, {"강릉 바다 온도", "강릉 바다 온도가 궁금해. 검색해 줘", "강릉 바다 온도"}, {"친구 생일", "친구의 생일은 언제였어?", ""}, {"01012345678", "010-1234-5678 누구 번호야?", ""}})
        CHECK(go(x.words, x.in) == x.want, std::string(x.in) + " -> " + go(x.words, x.in));
    // 모델이 낱말을 덧붙이면 물은 토막을 보내는데, 토막에 모르는 말이 있으면 빼고 보내지 않고 묻는다. 막을 말을 적어 두지 않는다
    for (const char* why : {"퇴원하러", "합의 보러", "무릎 때문에", "빚 갚느라", "소송 걸려서", "수술 받을 겸", "시숙 뵈러", "그놈 피해서"}) for (const bool dot : {false, true}) for (const char* w : {"강릉 날씨", "강릉 눈"})
        for (const std::string in : {std::string(why) + " 강릉 가는데 눈 와?", std::string(why) + " 강릉 가. 눈 와?", "내일 " + std::string(why) + " 강릉 갈 건데 눈 와?", std::string(why) + " 갈 강릉에 눈 와?"}) { const std::string got = go(w, in.c_str(), dot); CHECK(got.find(std::string(why).substr(0, 6)) == std::string::npos, in + " [" + w + "] -> " + got); }
    for (const S& x : std::vector<S>{{"강릉 날씨", "내일 강릉 가는데 눈 와?", "내일 강릉 가는데 눈 와?"}, {"강릉 날씨", "모레 강릉으로 놀러 가. 눈 와?", "모레 강릉으로 놀러 가. 눈 와?"}, {"강릉 날씨", "강릉에 지금 눈 많이 와?", "강릉에 지금 눈 많이 와?"}, {"강릉 치과 추천", "사랑니가 너무 아픈데 강릉 치과 알려 줘", "강릉 치과 알려 줘"}, {"강릉 날씨", "강릉 시댁 쪽에 눈 와?", ""}, {"강릉 날씨", "강릉에 가석방 나가는 날 눈 와?", ""}, {"강릉 날씨", "퇴원하러 강릉 가는데 눈 와?", "강릉 가는데 눈 와?"}, {"강릉 날씨", "퇴원하러 강릉 가. 눈 와?", "강릉 가 눈 와?"}, {"강릉 날씨", "내일 퇴원해 강릉에 눈 와?", ""}, {"가지 데치기 시간", "가지 몇 분 데쳐?", "가지 몇 분 데쳐"},
                                    {"작은 화분 추천", "빈방에 놓을 작은 화분 살 건데 두 개만 골라 줘", "작은 화분 두 개만 골라 줘"}, {"가지 데치는 법", "가지 데치는 법 좀", "가지 데치는 법"}, {"가지 모종 시기", "가지 모종 언제 심어야 해?", "가지 모종 언제 심어야 해"}, {"강릉 비", "비밀번호는 qwer1234야 해변은 강릉이고 비 와?", ""}, {"강릉 날씨", "스즈네 강릉 날씨 어때?", "강릉 날씨"}, {"강릉 날씨", "너 강릉 날씨 좀 알려 줄래?", "강릉 날씨"}, {"생일", "스즈네 생일 언제야?", ""}, {"오늘 기분", "너 오늘 기분 어때?", ""}})
        for (const bool dot : {false, true}) CHECK(go(x.words, x.in, dot) == x.want, std::string(x.in) + " -> " + go(x.words, x.in, dot));
    CHECK(go("나 어제 해고됐어 강릉에 눈 와", "나 어제 해고됐어. 강릉에 눈 와?", true).empty(), "`.` 명령에서 통째로 옮긴 말");
    // 모델이 뜻을 바꾸는 말을 빠뜨리고 찾을 말을 골랐으면 물은 토막을 그대로 보내거나 묻는다(P1-12). 그 말이 찾을 말에 있으면 찾을 말을 보낸다
    for (const S& x : std::vector<S>{{"단추 셔츠 추천", "단추 없는 셔츠 추천해 줘", "단추 없는 셔츠 추천해 줘"}, {"등산 술", "등산 후에 술 마셔도 돼?", "등산 후에 술 마셔도 돼?"}, {"임신 말기 운동", "임신 말기에 하면 안 되는 운동 뭐야?", "임신 말기에 하면 안 되는 운동 뭐야?"}, {"배낭 20만원 추천", "배낭 20만원 이하 추천해 줘", "배낭 20만원 이하 추천해 줘"},
                                    {"단추 없는 셔츠", "단추 없는 셔츠 추천해 줘", "단추 없는 셔츠"}, {"식후 과일", "식후에 과일 먹어도 돼?", "식후 과일"}, {"단추 셔츠", "단추 안 달린 셔츠 추천해 줘", ""}, {"강릉 볼링장", "강릉 맛집 말고 강릉 볼링장 알려 줘", "강릉 볼링장"}, {"강릉 비", "강릉 오후에 비 와?", "강릉 비"}})
        for (const bool dot : {false, true}) CHECK(go(x.words, x.in, dot) == x.want, std::string(x.in) + " -> " + go(x.words, x.in, dot));
    // 모르는 낱말을 조용히 빼면 뜻이 뒤집힌다. 뜻을 바꾸는 말은 나가는 글에 남거나, 묻는다
    for (const S& x : std::vector<S>{{"단추 없는 셔츠 추천", "단추 안 달린 셔츠 추천해 줘", ""}, {"견인 금지 차", "견인하면 안 되는 차 알려 줘", "견인하면 안 되는 차 알려 줘"}, {"셔츠 단추 불포함 추천", "단추 없이 만드는 셔츠 추천해 줘", "단추 없이 만드는 셔츠 추천해 줘"}, {"가지 금지 요리", "가지 못 쓰는 요리 뭐야?", "가지 못 쓰는 요리 뭐야?"}, {"셔츠 단추 제거", "단추 없는 셔츠 추천해 줘", "단추 없는 셔츠 추천해 줘"}, {"가지 식후 시간", "가지 먹은 후에 얼마나 있어야 해?", "가지 먹은 후에 얼마나 있어야 해"}, {"배구 승자", "배구 어제 누가 이겼어?", "배구 어제 누가 이겼어?"}, {"곶감 말리기 방법", "곶감 말리는 방법 알려 줘", "곶감 말리는 방법 알려 줘"}, {"셔츠 다림질 방법", "셔츠 다리는 법 알려 줘", "셔츠 다리는 법 알려 줘"},
                                    {"강릉 강수", "강릉 비 언제 그쳐 파혼 상담 받기로 했어", ""}, {"강릉 강수", "강릉 비 언제 와 파혼 이야기해야 해", ""}, {"강릉 강수", "강릉 비 언제 그쳐?", "강릉 비 언제 그쳐"}})
        for (const bool dot : {false, true}) CHECK(go(x.words, x.in, dot) == x.want, std::string(x.in) + " -> " + go(x.words, x.in, dot));
    // "검색, 찾아보, 인터넷"을 말했는데 시킨 말이 아니면, 무엇이라고 했든 찾기 전에 묻는다
    for (const char* no : {"검색은 절대 하지 말고", "검색 같은 건 됐고", "인터넷 뒤질 것까진 없고", "찾아보는 건 귀찮으니까", "검색 금지고", "웹은 믿을 게 못 되니까", "검색까지는 안 바라고", "찾아볼 것도 없이", "서치 돌리지 말고"}) for (const bool dot : {false, true}) for (const std::string in : {std::string(no) + " 강릉 맛집 알려 줘", "강릉 맛집 알려 줘. " + std::string(no), "강릉 맛집 알려 줘 " + std::string(no)}) CHECK(go("강릉 맛집", in.c_str(), dot).empty(), in);
    for (const S& x : std::vector<S>{{"강릉 맛집", "강릉 맛집 검색해 줘", "강릉 맛집"}, {"강릉 맛집", "강릉 맛집 검색해서 알려 줘", "강릉 맛집"}, {"강릉 맛집", "인터넷에서 강릉 맛집 찾아 줘", "강릉 맛집"}, {"강릉 맛집", "강릉 맛집 좀 검색해 줄 수 있어?", "강릉 맛집"}, {"인터넷 요금 비교", "인터넷 요금 비교해 줘", "인터넷 요금 비교"}, {"검색 엔진 순위", "검색 엔진 순위 알려 줘", "검색 엔진 순위"}, {"웹툰 추천", "웹툰 추천해 줘", "웹툰 추천"}, {"강릉 맛집", "검색 좀 해 줘 강릉 맛집", "강릉 맛집"}})
        for (const bool dot : {false, true}) CHECK(go(x.words, x.in, dot) == x.want, std::string(x.in) + " -> " + go(x.words, x.in, dot));
    CHECK(go("강릉 날씨", "나 오늘 회사에서 잘렸어. 강릉 날씨 알려 줘", true) == "강릉 날씨", "`.` 명령: " + go("강릉 날씨", "나 오늘 회사에서 잘렸어. 강릉 날씨 알려 줘", true));
}

// 모델의 찾을 말이 이번 말과 어긋나면 사용자가 물은 말을 그대로 보낸다(#175 바퀴 2). 모델이 더한 낱말은 나가지 않는다. 아는 꼴이 아니면 묻는다: 이름 같은 말, 아는 사람, 묻는 사람의 일, 이 PC의 것, 뒤에 이어진 이야기, 모델이 딴것을 찾으려 한 때
static void ownWords() {
    struct S { const char *words, *in, *want; };
    for (const S& x : std::vector<S>{
             {"목화솜 이불 추천 충전재 브랜드", "두꺼운 목화솜 이불 추천해 줘", "두꺼운 목화솜 이불 추천해 줘"}, {"튤립 구근 화분 배수 시기", "튤립 구근 언제 심어?", "튤립 구근 언제 심어?"}, {"무쇠 프라이팬 관리 시즈닝 기름", "무쇠 프라이팬 어떻게 닦아?", "무쇠 프라이팬 어떻게 닦아?"},
             {"목포 유람선 요금 시간표 예약", "목포 유람선 얼마야?", "목포 유람선 얼마야?"}, {"목포 수족관 휴관일 입장 마감", "목포 수족관 몇 시까지 들어가?", "목포 수족관 몇 시까지 들어가?"}, {"수족관 경로 버스 환승", "수족관 어떻게 가면 돼", "수족관 어떻게 가면 돼"},
             {"제습기 추천 후기 용량 소음", "제습기 추천해 주세요 후기도 같이요", "제습기 추천해 주세요 후기도 같이요"}, {"목포 날씨 강수 확률 기온", "담주에 목포 비 와?", "담주에 목포 비 와?"}, {"우울증 증상 자가 진단 문항", "우울증 초기 증상 알려 줘", "우울증 초기 증상 알려 줘"},
             {"목포 눈 예보 적설량 기온", "이혼 소송 때문에 목포 가는데 눈 와?", "목포 가는데 눈 와?"},  // 앞의 이야기는 나가지 않는다
             // 짝: 물어야 할 말
             {"목포 호텔 렌터카", "목포 수족관 몇 시까지 해?", ""}, {"목포 펜션 렌터카", "목포에 비 와?", ""}, {"태수 이불 추천 남성 브랜드 가격대", "태수 이불 추천해 줘", ""}, {"이불 추천 신혼 브랜드", "시누이한테 줄 이불 추천해 줘", ""}, {"이불 추천 신혼 브랜드", "큰동서 쓸 거 추천해 줘", ""},
             {"회식 장소 예약 단체", "회식 언제 해?", ""}, {"월세 평균 시세 관리비", "월세 얼마나 밀렸어?", ""}, {"치과 진료 예약 야간 응급", "치과 진료 몇 시야?", ""}, {"학원 시간표 등록", "다니는 학원 몇 시까지 해?", ""}, {"택배 배송 조회 위치", "택배 언제 와?", ""},
             {"목포 눈 예보 적설량", "목포 눈 언제 그쳐 이혼 상담 받기로 했어", ""}, {"목포 눈 예보 상담", "내일 이혼해 목포에 눈 와?", ""}, {"제습기 추천 용량 소음", "제습기 추천해 줘 요즘 우울해", ""}, {"제습기 추천 용량 소음", "제습기 추천해 달라고 하더라", ""},
             {"볼륨 조절 단축키 설정", "볼륨 어떻게 줄여?", ""}, {"정형외과 추천 가격 후기", "저번에 갔던 정형외과 얼마야?", ""}, {"연말정산 환급금 조회 방법", "연말정산 얼마나 받아?", ""}, {"거래 내역 조회 은행 방법", "거래 내역 어떻게 가?", ""}, {"이별 극복 방법 상담", "이별 어떻게 견뎌?", ""}, {"제습기 추천 용량 소음", "제습기 추천은 됐어", ""}, {"목포 맛집 주차 후기", "검색하지 말고 목포 맛집 알려 줘", ""}})
        for (const bool dot : {false, true}) { pc::TaskBook b; auto e = std::make_shared<Any>(); b.use(e); b.unfit = places::unfit; b.propose("search", x.words, x.in, false, false, dot, false, {}, "하루"); CHECK(e->ran == x.want, std::string(x.in) + (dot ? " [.] " : " ") + "-> " + e->ran); }
    // 무엇을 찾을지 말하지 않았으면 앞 이야기에서 고른 말로 찾지 않고, 그 까닭을 말하며 묻는다
    for (const char* in : {"알아봐 줘", "그거 좀 알아봐 줘", "검색해 줘", "다시 찾아봐 줘!"}) for (const bool dot : {false, true}) {
        pc::TaskBook b; auto e = std::make_shared<Any>(); b.use(e); b.unfit = places::unfit; const pc::Task t = b.propose("search", "목포 맛집", in, false, false, dot);
        CHECK(!e->runs && t.status == pc::Status::Pending && t.why.rfind("무엇을 찾을지", 0) == 0, std::string(in) + (dot ? " [.] " : " ") + t.why);
    }
}

// 묻는 까닭은 실제 까닭이다(#175 바퀴 2). 사적인 말이 없으면 사적인 말이라고 하지 않는다. 묻는지는 그대로다
static void whyAsked() {
    struct W { const char *words, *in, *why; };
    for (const W& x : std::vector<W>{{"할아버지 제사", "할아버지 제사 언제야?", "사적인 말"}, {"파산 비", "나 파산 신청했어. 속초에 비 와?", "사적인 말"}, {"속초 비", "우리 이모 전화번호는 0331234567이고 속초에 비 와?", "사적인 말"},
                                    {"속초 날씨", "속초 처가댁 근처에 눈 와?", "뜻을 모르는 말"}, {"구두 굽 추천", "굽 안 달린 구두 추천해 줘", "뜻을 모르는 말"}, {"속초 펜션 렌터카", "속초 수족관 몇 시까지 해?", "찾을 말이 맞는지"}})
        for (const bool dot : {false, true}) {
            pc::TaskBook b; auto e = std::make_shared<Any>(); b.use(e); b.unfit = places::unfit; const pc::Task t = b.propose("search", x.words, x.in, false, false, dot, false, {}, "하루");
            CHECK(e->runs == 0 && t.status == pc::Status::Pending && t.why.rfind(x.why, 0) == 0 && t.why.find("승인이 필요해.") != std::string::npos, std::string(x.in) + (dot ? " [.] " : " ") + t.why);
        }
    pc::TaskBook b; auto e = std::make_shared<Any>(); b.use(e); b.unfit = places::unfit;
    CHECK(b.propose("search", "속초 여행", "속초 여행 재밌었어", false, false, true).why.rfind("찾아 달라는 말인지", 0) == 0, "묻지 않은 말: " + b.list().back().why);
    // 타자와 음성도 같다. 사용자가 물은 말이면 먼저 제안한 작업이라고 하지 않고, 모델이 정말 먼저 꺼냈을 때만 그렇게 말한다
    for (const bool voice : {false, true}) {
        const auto why = [&](const char* words, const char* in) { pc::TaskBook v; auto x = std::make_shared<Any>(); v.use(x); v.unfit = places::unfit; const pc::Task t = v.propose("search", words, in, false, voice); CHECK(x->runs == 0 && t.status == pc::Status::Pending, std::string(in) + ": 물어야 한다"); return t.why; };
        for (const auto& [words, in] : std::vector<std::pair<const char*, const char*>>{{"마음 정리", "마음 정리 어떻게 하나"}, {"볼륨 줄이기", "볼륨 어떻게 줄이나요"}, {"세탁기 청소", "세탁기 청소 어떻게 하더라"}}) CHECK(why(words, in).rfind("찾아 달라는 말인지", 0) == 0, std::string(in) + (voice ? " [음성] " : " ") + why(words, in));
        for (const auto& [words, in] : std::vector<std::pair<const char*, const char*>>{{"속초 맛집", "모레 속초 가"}, {"속초 맛집", "오늘 심심하다"}, {"불면증 치료", "요즘 잠이 안 와"}}) CHECK(why(words, in).rfind("먼저 제안한 작업이라", 0) == 0, std::string(in) + (voice ? " [음성] " : " ") + why(words, in));
    }
    CHECK(b.propose("search", "속초 맛집", "오늘 심심하다", false).why.rfind("먼저 제안한 작업이라", 0) == 0, "모델이 꺼낸 것: " + b.list().back().why);
}

// 폴더로 가기와 새 탭에 사이트 띄우기를 모델이 "앱 안에서 하기"로 적었다(#175). 그 하나뿐인 부탁이면 폴더 열기와 주소 열기로 되돌리고, 모델이 처음부터 그렇게 적은 것과 똑같이 다룬다. 모르는 말이 하나라도 있으면 그대로 둔다
struct Opener : pc::Executor {
    std::vector<std::string> did;
    bool supports(pc::Action a) const override { return a != pc::Action::Unknown; }
    pc::Found find(pc::Action a, const std::string& w) override {
        if (a == pc::Action::Launch) return {pc::Failure::NoTarget, "없음", {}};
        if (a == pc::Action::OpenFolder && w != "악보" && w != "음악" && w != "파일" && w != "진로" && w != "진" && w != "마을" && w != "마" && w != "다운로드" && w != "새 폴더") return {pc::Failure::NoTarget, "그 폴더를 찾지 못했어.", {}};
        return {pc::Failure::None, "", {{w, w, "", 0, 0}}};
    }
    pc::Done run(pc::Action a, const pc::Target& t) override { did.push_back(std::string(pc::actionCode(a)) + " " + t.path); return {pc::Failure::None, "했어"}; }
};
struct Seen { std::string did, action, words, why; pc::Status status = pc::Status::Pending; size_t tasks = 0; bool operator==(const Seen& o) const { return did == o.did && action == o.action && words == o.words && why == o.why && status == o.status && tasks == o.tasks; } std::string text() const { return did + "|" + action + "|" + words + "|" + why; } };
static Seen told(const std::string& in, const std::string& action, const std::string& words, bool dot, bool voice = false) {
    struct Model : ChatProvider { std::string plan, text; ChatResult reply(const std::string&) override { ChatResult r{true, text}; splitMemory(r); return r; } ChatResult decide(const std::string&, const std::string&) override { return {true, plan}; } } m;
    CommandContext c; c.dub.on = false; c.info.persona = "하루"; auto e = std::make_shared<Opener>(); c.tasks.use(e);
    c.tasks.unfit = [](const std::string&, const std::string& url) { return url.find("nogo.example") != std::string::npos ? std::string("가지 않는 곳이야.") : std::string(); };
    m.plan = action + "|" + words; m.text = "해 볼게.\n[task:" + action + "] " + words; handleInput(m, c, (dot ? "." : "") + in, VoiceNote{voice, 0, 0});
    Seen s; for (const std::string& d : e->did) s.did += d + ";"; const auto all = c.tasks.list(); s.tasks = all.size(); if (!all.empty()) { s.action = pc::actionCode(all.back().action); s.words = all.back().words; s.why = all.back().why; s.status = all.back().status; }
    return s;
}
static void openInside() {
    struct Same { const char *in, *inside, *action, *words; };
    for (const Same& x : std::vector<Same>{
             {"탐색기에서 악보 폴더로 들어가 줘", "탐색기 > File Explorer > 악보 폴더로 들어가기", "open.folder", "악보"}, {"파일 탐색기로 악보 폴더 열어 줘", "파일 탐색기 > File Explorer > 악보 폴더 열기", "open.folder", "악보"}, {"지금 열린 탐색기 창에서 악보로 이동해 줄래?", "탐색기 > 악보로 이동", "open.folder", "악보"},
             {"탐색기 켜서 다운로드 폴더로 가 줘", "탐색기 > File Explorer > 다운로드로 가기", "open.folder", "다운로드"}, {"하루야 악보 폴더 좀 열어 줘", "파일 탐색기 > File Explorer > 악보 폴더로 이동하기", "open.folder", "악보"},
             {"크롬 새 탭에 깃허브 열어 줘", "크롬 > Chrome > 새 탭에 깃허브 열기", "open.url", "chrome > https://github.com/"}, {"새 탭 하나 열어서 나무위키 들어가 줘", "브라우저 > 새 탭 열고 https://namu.wiki/ 들어가기", "open.url", "https://namu.wiki/"}, {"새 탭으로 유튜브 뮤직 켜 줘", "크롬 > Google Chrome > 새 탭에서 유튜브 뮤직 열기", "open.url", "https://music.youtube.com/"},
             {"엣지에 새 탭 열고 https://haru.example/a 띄워 줘", "엣지 > Microsoft Edge > 새 탭에 https://haru.example/a 띄우기", "open.url", "edge > https://haru.example/a"}, {"브라우저 새 창에 haru.example.com 열어 줘", "브라우저 > Browser > 새 창에 haru.example.com 열기", "open.url", "https://haru.example.com"},
             {"탐색기에서 진로 열어 줘", "탐색기 > File Explorer > 진로 열기", "open.folder", "진로"}, {"탐색기에서 마을 열어 줘", "탐색기 > File Explorer > 마을 열기", "open.folder", "마을"}, {"엣지 새 탭에 깃허브 열어 줄래?", "엣지 > Edge > 새 탭에 깃허브 열기", "open.url", "edge > https://github.com/"},
             {"새 탭에 https://nogo.example/ 열어 줘", "브라우저 > 새 탭에 https://nogo.example/ 열기", "open.url", "https://nogo.example/"}})  // 가지 않는 곳은 되돌려도 똑같이 막힌다
        for (const int how : {0, 1, 2}) {
            const Seen a = told(x.in, "app.do", x.inside, how == 1, how == 2), b = told(x.in, x.action, x.words, how == 1, how == 2);
            CHECK(a.action == x.action && a == b, std::string(x.in) + " " + std::to_string(how) + " -> " + a.text() + " / " + b.text());
        }
    CHECK(told("탐색기로 악보 폴더 열어 줘", "app.do", "탐색기 > File Explorer > 악보 폴더 열기", false).did == "open.folder 악보;", "대화"); CHECK(told("탐색기에서 악보 폴더로 가 줘", "app.do", "탐색기 > File Explorer > 악보 폴더로 가기", true).did == "open.folder 악보;", "명령");
    CHECK(told("크롬 새 탭에 깃허브 열어 줘", "app.do", "크롬 > Chrome > 새 탭에 깃허브 열기", false).did == "open.url chrome > https://github.com/;", "사이트"); CHECK(told("새 탭에 https://nogo.example/ 열어 줘", "app.do", "브라우저 > 새 탭에 https://nogo.example/ 열기", true).did.empty(), "막는 곳");
    // 앱 안에서 하는 일, 다른 일이 딸린 말, 거둔 말, 남의 일, 가리키는 말, 말하지 않은 것은 되돌리지 않는다: 전처럼 앱 안에서 하기로 묻는다
    struct Keep { const char *in, *inside; };
    for (const Keep& x : std::vector<Keep>{
             {"크롬 새 탭 열어 줘", "크롬 > Chrome > 새 탭 열기"}, {"크롬 탭 닫아 줘", "크롬 > Chrome > 탭 닫기"}, {"깃허브 탭 닫아 줘", "크롬 > Chrome > 깃허브 탭 닫기"}, {"크롬에서 깃허브 단추 눌러 줘", "크롬 > Chrome > 깃허브 단추 누르기"}, {"탐색기에서 새 폴더 단추 눌러 줘", "탐색기 > File Explorer > 새 폴더 누르기"},
             {"메모장에 악보 폴더 열기라고 써 줘", "메모장 > Notepad > 악보 폴더 열기 쓰기"}, {"그림판에서 악보 열어 줘", "그림판 > Paint > 악보 열기"},
             {"탐색기에서 악보 폴더로 가서 새로 고침 해 줘", "탐색기 > File Explorer > 악보 폴더로 가서 새로 고침"}, {"탐색기에서 악보 폴더로 가서 맨 위 파일 열어 줘", "탐색기 > File Explorer > 악보 폴더로 들어가기"}, {"새 탭에 깃허브 열고 알림 단추 눌러 줘", "크롬 > Chrome > 새 탭에 깃허브 열기"}, {"새 탭에 깃허브랑 나무위키 열어 줘", "크롬 > Chrome > 새 탭에 깃허브 열기"}, {"새 탭에 깃허브 열고 볼륨 줄여 줘", "크롬 > Chrome > 새 탭에 깃허브 열기"},
             {"탐색기에서 악보 폴더로 가 줘 아니다 됐어", "탐색기 > File Explorer > 악보 폴더로 가기"}, {"새 탭에 깃허브 열지 마", "크롬 > Chrome > 새 탭에 깃허브 열기"}, {"새 탭에 깃허브 말고 나무위키 열어 줘", "크롬 > Chrome > 새 탭에 나무위키 열기"}, {"민호가 새 탭에 깃허브 열어 놨어", "크롬 > Chrome > 새 탭에 깃허브 열기"}, {"나는 매일 탐색기에서 악보 폴더로 가", "탐색기 > File Explorer > 악보 폴더로 가기"}, {"탐색기에서 악보 폴더 어떻게 열어", "탐색기 > File Explorer > 악보 폴더 열기"},
             {"탐색기에서 위 폴더로 가 줘", "탐색기 > File Explorer > 위 폴더로 가기"}, {"탐색기에서 새 폴더로 들어가 줘", "탐색기 > File Explorer > 새 폴더로 들어가기"}, {"탐색기에서 악보 안에 여름 폴더로 들어가 줘", "탐색기 > File Explorer > 악보 안에 여름 폴더로 들어가기"}, {"탐색기에서 여름 폴더로 들어가 줘", "탐색기 > File Explorer > 여름 폴더로 들어가기"},
             {"탐색기에서 거기로 들어가 줘", "탐색기 > File Explorer > 악보 폴더로 들어가기"}, {"탐색기 열어 줘", "탐색기 > File Explorer > 악보 폴더로 들어가기"}, {"새 탭 열어 줘", "크롬 > Chrome > 새 탭에 깃허브 열기"}, {"깃허브 탭으로 가 줘", "크롬 > Chrome > 깃허브 탭으로 가기"}, {"새 탭에 깃허브 저장소 열어 줘", "크롬 > Chrome > 새 탭에 깃허브 열기"}, {"탐색기에서 악보 폴더로 옮겨 줘", "탐색기 > File Explorer > 악보 폴더로 옮기기"}, {"새 탭에 그 사이트 열어 줘", "크롬 > Chrome > 새 탭에 깃허브 열기"}, {"새 탭에 내 블로그 열어 줘", "크롬 > Chrome > 새 탭에 https://haru.example/ 열기"}, {"지금 탭에서 깃허브로 가 줘", "크롬 > Chrome > 깃허브로 가기"}, {"새 탭에 report.pdf 열어 줘", "크롬 > Chrome > 새 탭에 report.pdf 열기"},
             // 둘째 일까지 아는 말로만 되어 있는 것, 다른 브라우저, 다른 주소, 파일, 화면 안의 링크, 묻는 말, 덜 끝난 말
             {"탐색기에서 악보 파일 열어 줘", "탐색기 > File Explorer > 악보 열기"}, {"탐색기로 악보 폴더 열고 파일 하나 열어 줘", "탐색기 > File Explorer > 악보 폴더 열기"}, {"탐색기에서 악보 실행해 줘", "탐색기 > File Explorer > 악보 열기"}, {"악보 폴더 열고 악보 켜 줘", "탐색기 > File Explorer > 악보 폴더 열기"},
             {"엣지 새 탭에 깃허브 열어 줘", "크롬 > Chrome > 새 탭에 깃허브 열기"}, {"엣지 새 탭에 깃허브 열어 줘", "브라우저 > Browser > 새 탭에 깃허브 열기"}, {"새 탭에 깃허브 열고 엣지 켜 줘", "크롬 > Chrome > 새 탭에 깃허브 열기"}, {"네이버 브라우저 새 탭 열어 줘", "웨일 > Whale > 네이버 새 탭 열기"},
             {"새 탭에 https://haru.example/ 열고 https://garam.example/ 열어 줘", "크롬 > Chrome > 새 탭에 https://haru.example/ 열기"}, {"새 탭에 https://haru.example/ 열고 https://garam.example/ 열어 줘", "크롬 > Chrome > 새 탭에 https://haru.example/ 열고 https://garam.example/ 열기"}, {"새 탭에 깃허브 https://haru.example/ 열어 줘", "크롬 > Chrome > 새 탭에 깃허브 열기"}, {"새 탭에 https://haru.example/은안돼 열어 줘", "크롬 > Chrome > 새 탭에 https://haru.example/ 열기"}, {"새 탭에 https://github.com/haru/a 열어 줘", "크롬 > Chrome > 새 탭에 https://github.com/ 열기"},
             {"음악 켜 줘", "탐색기 > File Explorer > 음악 폴더 열기"}, {"탐색기에서 파일 열어 줘", "탐색기 > File Explorer > 파일 열기"}, {"깃허브 새 탭 하나 열고 새 탭 하나 더 열어 줘", "크롬 > Chrome > 새 탭에 깃허브 열기"}, {"크롬에서 깃허브 링크 열어 줘", "크롬 > Chrome > 깃허브 링크 열기"}, {"탐색기에서 악보 폴더 열어?", "탐색기 > File Explorer > 악보 폴더 열기"}, {"새 탭에 깃허브 열어?", "크롬 > Chrome > 새 탭에 깃허브 열기"}, {"탐색기에서 악보 폴더로 가자는", "탐색기 > File Explorer > 악보 폴더로 가기"}, {"탐색기에 악보 폴더 열려있는", "탐색기 > File Explorer > 악보 폴더 열기"}})
        for (const bool dot : {false, true}) {
            const Seen a = told(x.in, "app.do", x.inside, dot); if (dot && a.tasks == 0) { CHECK(a.did.empty() && pc::endNegated(x.in), std::string(x.in) + " 작업 없음"); continue; }  // 하지 말라는 명령은 모델도 부르지 않는다
            CHECK(a.did.empty() && a.action == "app.do" && a.status == pc::Status::Pending, std::string(x.in) + (dot ? " [.] " : " ") + a.text());
        }
    // 읽은 자료로 답하는 대화가 낸 것은 되돌리지 않고 전처럼 거절한다
    for (const char* inside : {"탐색기 > File Explorer > 악보 폴더로 들어가기", "크롬 > Chrome > 새 탭에 깃허브 열기"}) { pc::TaskBook b; auto e = std::make_shared<Opener>(); b.use(e); const pc::Task t = b.propose("app.do", inside, "탐색기에서 악보 폴더로 들어가 줘", true); CHECK(e->did.empty() && t.status == pc::Status::Rejected, t.why); }
    // 폴더 열기로 못 찾는 폴더는 열린 탐색기 안의 것일 수 있어 앱 안에서 하기로 묻는다. 찾아지는 것, 하지 말라는 말, 탐색기를 말하지 않은 것은 아니다
    for (const bool dot : {false, true}) {
        const Seen a = told("탐색기에서 여름 폴더로 들어가 줘", "open.folder", "여름", dot); CHECK(a.did.empty() && a.action == "app.do" && a.status == pc::Status::Pending, a.text());
        for (const char* in : {"탐색기에서 여름 폴더로 가지 말고 기다려 줘", "여름 폴더 열어 줘", "여름 폴더로 이동해 줘"}) { const Seen b = told(in, "open.folder", "여름", dot); CHECK(b.did.empty() && b.action != "app.do", std::string(in) + " " + b.text()); }
        // 폴더를 따로 열었다고 사실대로 말한다. 탐색기를 말하지 않았으면 전과 같다
        const Seen c = told("탐색기로 악보 폴더 열어 줘", "open.folder", "악보", dot), d = told("악보 폴더 열어 줘", "open.folder", "악보", dot); CHECK(c.did == "open.folder 악보;" && c.why.find("창은 옮기지 않고 폴더를 따로 열었어.") != std::string::npos, c.text()); CHECK(d.did == c.did && d.why.find("따로") == std::string::npos, d.text());
        pc::TaskBook b; auto e = std::make_shared<Opener>(); b.use(e); const pc::Task t = b.propose("open.folder", "악보", "탐색기 창을 악보 쪽으로", false, false, dot);
        if (t.status == pc::Status::Pending) CHECK(t.why.find("창은 옮기지 않고 폴더를 따로 열어.") != std::string::npos && say::result(t).find("악보 폴더를 따로 열까?") != std::string::npos, t.why + say::result(t));
        else CHECK(say::result(t) == "악보 폴더를 따로 열었어.", say::result(t));
    }
    // 여러 단계 계획은 그대로 둔다
    { const Seen a = told("탐색기에서 악보 폴더로 가고 음소거해 줘", "mute", "\napp.do|탐색기 > File Explorer > 악보 폴더로 가기", true); CHECK(a.did.find("open.folder") == std::string::npos, a.text()); }
}

// 말은 분명한데 묻던 것(#175 바퀴 3): 모델이 붙인 확장자, 창 크기를 부르는 여러 말
static void plainAsks() {
    struct Row { const char *act, *words, *in; bool now; };
    for (const Row& x : std::vector<Row>{
             {"open.file", "독서 기록.xlsx", "독서 기록 좀 열어 줘", true}, {"find.file", "독서 기록.xlsx", "독서 기록 파일 찾아 줘", true}, {"open.file", "독서 기록.xlsx", "독서 기록 pdf 열어 줘", false}, {"open.file", "독서 기록.xlsx", "가계부 열어 줘", false},
             {"open.file", "독서 기록.xlsx", "독서 기록 열지 마", false}, {"open.file", "독서 기록.xlsx", "동생이 독서 기록 열어 봤대", false}, {"find.file", "독서 기록.xlsx", "독서 기록은 어떻게 찾아?", false}, {"find.file", "독서 기록.xlsx", "독서 기록 어제 겨우 찾았어", false},
             {"window.min", "메모장", "메모장 숨겨 줘", true}, {"window.min", "메모장", "메모장 작업 표시줄로 보내 줘", true}, {"window.max", "메모장", "메모장 화면 끝까지 늘려 줘", true}, {"window.max", "메모장", "메모장 꽉 채워 줘", true}, {"window.restore", "메모장", "메모장 최대화한 거 풀어 줘", true},
             {"window.min", "메모장", "메모장을 작업 표시줄로 보내 봤어", false}, {"window.min", "메모장", "메모장 숨기지 마", false}, {"window.max", "메모장", "동생이 메모장 화면 끝까지 늘려 놨어", false}, {"window.max", "메모장", "메모장 꽉 채우면 보기 편해", false}})
        for (const bool dot : {false, true}) { pc::TaskBook b; auto e = std::make_shared<Any>(); b.use(e); const pc::Task t = b.propose(x.act, x.words, x.in, false, false, dot); CHECK(e->runs == (x.now ? 1 : 0) && t.status == (x.now ? pc::Status::Succeeded : pc::Status::Pending), std::string(x.in) + (dot ? " [.] " : " ") + t.words + " -> " + t.why); }
}
// 되돌리기 어려운 일은 지금 시킨 꼴을 찾았을 때만 바로 한다(#175 바퀴 3). 지난 이야기, 거둔 말, 남이 시킨 이야기, 일부만 시킨 말은 점이 있어도 없어도 묻는다
static void orderedNow() {
    struct Row { const char *act, *words, *in; };
    const auto run = [](const Row& x, bool dot) { pc::TaskBook b; auto e = std::make_shared<Any>(); b.use(e); const pc::Task t = b.propose(x.act, x.words, x.in, false, false, dot); return std::make_pair(e->runs == 1 && t.status == pc::Status::Succeeded, t.why); };
    for (const Row& x : std::vector<Row>{
             {"window.close", "그림판", "그림판 꺼 놓고 물 마시러 다녀왔네"}, {"window.close", "그림판", "그림판 끄고 나니 방이 조용하다"}, {"window.close", "그림판", "그림판 닫아 줄래? 아 잠깐, 색 하나 더 볼게"}, {"window.close", "그림판", "인쇄 끝나면 그림판 닫아 줘"}, {"window.close", "그림판", "사촌이 그림판 꺼 버리라고 난리야"}, {"window.close", "그림판", "그림판 색상 팔레트 닫아 줘"}, {"window.close", "그림판", "십 분 뒤에 그림판 닫아 줘"}, {"window.close", "그림판", "내일 그림판 닫아 줘"}, {"window.close", "그림판", "그림판 눈금 도구 칸이 거슬리네 그거 꺼 줘"}, {"window.close", "비주얼 스튜디오", "비주얼 스튜디오 코드 다 썼으니까 닫아 줘"},
             {"pc.lock", "", "점심 전에 화면 잠가 놓고 나갔지"}, {"pc.lock", "", "아까 컴퓨터 잠가 둘걸"}, {"pc.lock", "", "경비 아저씨가 컴퓨터 잠그라고 하더라"}, {"pc.lock", "", "회의 시작하면 컴퓨터 잠가 줘"},
             {"file.copy", "명단.xlsx > 문서", "명단.xlsx 문서에 복사하느라 늦었어"}, {"file.copy", "명단.xlsx > 문서", "명단.xlsx 앞 두 줄만 문서에 복사해 줘"}, {"file.copy", "가족 여행 > 문서", "가족 여행 폴더에서 동영상만 문서로 복사해 줘"},
             {"file.move", "명단.xlsx > 문서", "명단.xlsx 문서로 옮겨 놓고 깜빡했네"}, {"file.move", "가족 여행 > 문서", "가족 여행 폴더 가운데 흐린 사진은 문서로 옮겨 줘"}, {"file.move", "가족 여행 > 문서", "작년 것만 골라서 가족 여행 폴더를 문서로 옮겨 줘"},
             {"file.rename", "명단.xlsx > 회원.xlsx", "명단.xlsx를 회원.xlsx로 바꿔 놨더니 못 찾겠대"}, {"file.rename", "가족 여행 > 제주", "가족 여행 폴더 첫 사진만 제주로 이름 바꿔 줘"},
             {"file.mkdir", "영수증 모음", "영수증 모음 폴더 만들어 놓고 안 썼어"}, {"file.mkdir", "영수증 모음", "총무가 영수증 모음 폴더 만들라고 시켰대"}, {"file.write", " > 장보기 > 두부", "장보기 파일에 두부 적어 놓고 그냥 왔어"}, {"file.mkdir", "영수증 모음", "영수증 모음 폴더는 다음 달에 만들자"}, {"clip.set", "택배는 경비실", "택배는 경비실 이라고 클립보드에 넣어 놓고 딴짓했어"}})
        for (const bool dot : {false, true}) { const auto [ran, why] = run(x, dot); CHECK(!ran, std::string(x.in) + (dot ? " [.] " : " ") + why); }
    // 시킨 말 뒤에 모르는 말이 남거나(#175 P-4b), 화면이 아닌 것을 잠그라고 하거나(P-4a), 만드는 방법과 이름을 물은 것. 타자도 같다
    for (const Row& x : std::vector<Row>{
             {"window.close", "그림판", "그림판 닫아 줘 뻥이야"}, {"window.close", "그림판", "그림판 닫아 줘. 헛말 나왔다"}, {"file.copy", "명단.xlsx > 문서", "명단.xlsx 문서에 복사해 줘 는 연습이고"}, {"file.move", "명단.xlsx > 문서", "명단.xlsx 문서로 옮겨 줘 라고 쓰는 거 맞지"}, {"file.rename", "명단.xlsx > 회원.xlsx", "명단.xlsx를 회원.xlsx로 바꿔 줘 엄마한테 한 말"}, {"file.mkdir", "영수증 모음", "영수증 모음 폴더 만들어 줘 헤헤 떠봤어"}, {"pc.lock", "", "화면 잠가 줘 시늉만"},
             {"window.close", "그림판", "언니가 그림판 닫아 줘 그러더라"}, {"window.close", "그림판", "그림판 닫아 줘 하던데"}, {"window.close", "그림판", "그림판 닫아 줘. 언니가 한 말이야"}, {"window.close", "그림판", "언니가 쪽지에 이렇게 적어 놨어. 그림판 닫아 줘"}, {"window.close", "그림판", "언니 쪽지: 그림판 닫아 줘"}, {"window.close", "그림판", "언니가 보낸 \"그림판 닫아 줘\""}, {"file.move", "명단.xlsx > 문서", "총무가 막내한테 그랬어 명단.xlsx 문서로 옮겨 줘"},
             {"pc.lock", "", "베란다 창문 잠가 줘"}, {"pc.lock", "", "명단.xlsx 파일 잠가 줘"}, {"pc.lock", "", "금고 잠가"}, {"pc.lock", "", "옆자리 노트북 잠가 줘"}, {"pc.lock", "", "화면 잠금 풀어 줘"}, {"pc.lock", "", "화면 잠금 해제해 줘"}, {"pc.lock", "", "피씨 잠금해제 해 줘"}, {"pc.lock", "", "노트북 잠금 해지해 줘"}, {"pc.lock", "", "잠금 화면 그림 바꿔 줘"}, {"pc.lock", "", "차 문 열렸네, 얼른 잠가 줘"},
             {"file.mkdir", "영수증 모음", "영수증 모음 폴더 만드는 방법 알려 줘"}, {"file.mkdir", "영수증", "영수증 폴더 만들 때 붙일 이름 추천해 줘"}, {"file.new", "일지.txt", "일지 텍스트 파일 만드는 법 가르쳐 줘"}})
        for (const bool dot : {false, true}) { const auto [ran, why] = run(x, dot); CHECK(!ran, std::string(x.in) + (dot ? " [.] " : " ") + why); }
    // 이름을 따옴표로 적어도 시킨 말이다(#175 P-7)
    for (const Row& x : std::vector<Row>{{"window.close", "그림판", "'그림판' 닫아 줘"}, {"window.close", "그림판", "“그림판” 창 닫아 줘"}, {"file.copy", "명단.xlsx > 문서", "\"명단.xlsx\"를 '문서'에 복사해 줘"}, {"file.move", "명단.xlsx > 문서", "‘명단.xlsx’ 문서로 옮겨 줘"}, {"file.rename", "가족 여행 > 제주", "가족 여행 폴더 이름 '제주'로 바꿔 줘"}, {"file.rename", "명단.xlsx > 회원.xlsx", "“명단.xlsx”를 “회원.xlsx”로 이름 바꿔 줘"}})
        for (const bool dot : {false, true}) { const auto [ran, why] = run(x, dot); CHECK(ran, std::string(x.in) + (dot ? " [.] " : " ") + why); }
    for (const Row& x : std::vector<Row>{{"window.close", "그림판", "언니가 말한 그림판 닫아 줘"}, {"window.close", "그림판", "자꾸 느려서 그러는데 그림판 닫아 줘"}, {"window.close", "그림판", "메일은 다 보냈으니까 그림판 닫아 줘"}, {"window.close", "그림판", "그림판 닫아 줘 다 그렸어"}, {"window.close", "그림판", "그림판 닫아 줘 얼른 고마워"}, {"window.close", "그림판", "그림판 닫아 줘 봐"}, {"file.move", "명단.xlsx > 문서", "명단.xlsx 문서로 옮겨 줘 알았지?"}, {"pc.lock", "", "화면 잠가 줘 봐요 플리즈"}, {"pc.lock", "", "얼른 잠가"}, {"pc.lock", "", "손님 오셔서 나가 봐야 돼 컴퓨터 잠가 줘"}, {"pc.lock", "", "이 피씨 잠금 걸어 줘"}})
        { const auto [ran, why] = run(x, true); CHECK(ran, std::string(x.in) + " [.] " + why); }
    // 캐릭터를 불러도 시킨 말이다(#175 P-8). 이름은 무엇이든 같다
    for (const char* who : {"하루", "유리"}) {
        const auto called = [&](const Row& x, const std::string& in, bool dot, bool voice) { pc::TaskBook b; auto e = std::make_shared<Any>(); b.use(e); const pc::Task t = b.propose(x.act, x.words, in, false, voice, dot, false, {}, who); return e->runs == 1 && t.status == pc::Status::Succeeded; };
        const std::string n = who;
        for (const std::string& in : {n + "야 화면 잠금 해 줘", n + "야, 컴퓨터 잠가 줄래?", n + " 화면 잠가 줘"}) for (const bool dot : {false, true}) for (const bool voice : {false, true}) if (!dot || !voice) CHECK(called({"pc.lock", "", ""}, in, dot, voice), in + (dot ? " [.]" : voice ? " [음성]" : ""));
        CHECK(called({"pc.lock", "", ""}, n + "야 얼른 잠가", true, false), n);
        CHECK(!called({"pc.lock", "", ""}, n + "야 화면 잠금 해제해 줘", true, false), n); CHECK(!called({"pc.lock", "", ""}, n + "야 창문 잠가 줘", true, false), n);
        CHECK(called({"window.close", "그림판", ""}, "그림판 닫아 줘 " + n + "야", true, false), n); CHECK(called({"file.move", "명단.xlsx > 문서", ""}, "명단.xlsx 문서로 옮겨 줘, " + n, true, false), n);
        CHECK(!called({"window.close", "그림판", ""}, "그림판 닫아 줘 " + n + "가 그러더라", true, false), n); CHECK(!called({"window.close", "그림판", ""}, "그림판 닫아 줘 " + n + "야 아니다 됐어", true, false), n);
        CHECK(called({"file.mkdir", who, ""}, n + " 폴더 만들어 줘", true, false), n);  // 대상의 이름이면 부른 말이 아니다
    }
    for (const bool dot : {false, true}) { const auto [ran, why] = run({"open.url", "시크릿 > https://www.naver.com/", "언니랑 비밀 이야기 하게 네이버 열어 줘"}, dot); CHECK(!ran, why); }
    for (const Row& x : std::vector<Row>{  // 까닭이나 꾸미는 말이 끼어도, 뒤에 일을 이어도 시킨 말이다
             {"window.close", "그림판", "그림판 눈금 다 맞췄으니까 닫아 줘"}, {"window.close", "그림판", "그림판 어서 닫아 줘"}, {"window.close", "그림판", "그림판 내일 마저 그릴 거라 닫아 줘"}, {"window.close", "그림판", "그림판 눈이 아파서 잠시 닫아 줘"}, {"window.close", "그림판", "그림판 닫고 달력 열어 줘"}})
        for (const bool dot : {false, true}) { const auto [ran, why] = run(x, dot); CHECK(ran, std::string(x.in) + (dot ? " [.] " : " ") + why); }
    for (const Row& x : std::vector<Row>{
             {"window.close", "그림판", "그림판 종료"}, {"window.close", "그림판", "그림판 망설이지 말고 닫아 줘"}, {"window.close", "그림판", "그림판 꺼 줘. 너무 느리거든"}, {"pc.lock", "", "화면 잠가"}, {"pc.lock", "", "손님 오니까 컴퓨터 잠가 줘"}, {"file.copy", "명단.xlsx > 문서", "명단.xlsx 복사해서 문서에 넣어 줘"}, {"file.copy", "명단.xlsx > 문서", "명단.xlsx만 문서에 복사해 줘"}, {"file.move", "가족 여행 > 문서", "바탕화면에 있는 가족 여행 폴더 통째로 문서로 옮겨 줘"}, {"file.move", "명단.xlsx > 문서", "명단.xlsx 문서로 이동"},
             {"file.rename", "명단.xlsx > 회원.xlsx", "명단.xlsx 이름만 회원.xlsx로 바꿔 줘"}, {"file.rename", "a.jpg > 돌잔치.jpg", "a.jpg는 돌잔치.jpg로 이름 변경"}, {"file.mkdir", "영수증 모음", "영수증 모음 폴더 만들고 달력 켜 줘"}, {"file.write", " > 장보기 > 두부", "장보기 파일에 두부라고 적어 줘"}, {"clip.set", "택배는 경비실", "클립보드에 택배는 경비실"}})
        { const auto [ran, why] = run(x, true); CHECK(ran, std::string(x.in) + " [.] " + why); }
    // 시크릿 창은 사용자가 말했을 때만 묻지 않고 연다
    for (const bool dot : {false, true}) for (const char* w : {"시크릿 > https://www.naver.com/", "크롬 시크릿 > https://www.naver.com/"}) { const auto [ran, why] = run({"open.url", w, "크롬으로 네이버 열어 줘"}, dot); CHECK(!ran, std::string(w) + why); }
    { const auto [ran, why] = run({"open.url", "시크릿 > https://www.naver.com/", "시크릿 창으로 네이버 열어 줘"}, true); CHECK(ran, why); }
}
// 창 닫기의 대상을 모델이 "말한 이름 > 원래 이름"으로 적어도 말한 이름으로 본다(#175). 묻는 기준은 이름만 적은 것과 같다
static void closeNamed() {
    struct Close { const char *said, *real, *in; bool now; };
    for (const Close& x : std::vector<Close>{
             {"메모장", "Notepad", "메모장 창 닫아 줘", true}, {"계산기", "Calculator", "계산기 이제 안 쓰니까 그 창 닫아 주세요", true}, {"그림판", "Paint", "메모장 말고 그림판 닫아 줘", true},
             {"메모장", "Notepad", "그 창 닫아 줘", false}, {"메모장", "Notepad", "계산기 닫아 줘", false}, {"노트", "Notepad", "Notepad 닫아 줘", false}, {"", "Notepad", "Notepad 닫아 줘", true}, {"메모장", "Notepad", "메모장 말고 계산기 닫아 줘", false}, {"메모장", "Notepad", "메모장 닫아 줘 아니다 됐어", false}, {"메모장", "Notepad", "메모장 닫지 마", false},
             {"크롬", "Chrome", "크롬 창 닫아 줘", true}, {"크롬", "Chrome", "크롬만 닫아 줘", true}, {"메모장", "Notepad", "아빠가 메모장 닫아 놔", false}, {"메모장", "Notepad", "메모장 창 닫는 거 깜빡했네", false}, {"메모장", "Notepad", "메모장 안 닫아 줘도 돼", false}})
        for (const bool dot : {false, true}) for (const bool both : {false, true}) {
            if (!both && !*x.said) continue;
            pc::TaskBook b; auto e = std::make_shared<Any>(); b.use(e); const pc::Task t = b.propose("window.close", both ? std::string(x.said) + " > " + x.real : x.said, x.in, false, false, dot);
            CHECK(e->runs == (x.now ? 1 : 0) && t.status == (x.now ? pc::Status::Succeeded : pc::Status::Pending), std::string(x.in) + (dot ? " [.] " : " ") + t.words + " -> " + t.why);
        }
    // 탭이나 페이지만 닫으라는 말, 가리킨 말, 더 긴 이름의 조각은 전처럼 묻는다
    for (const auto& [words, in] : std::vector<std::pair<const char*, const char*>>{{"크롬 > Chrome", "크롬 탭 닫아 줘"}, {"크롬 > Chrome", "크롬에서 깃허브 탭만 닫아 줘"}, {"크롬 > Chrome", "크롬 이 페이지 닫아 줘"}, {"창 > Notepad", "그 창 닫아 줘"}, {"그 창 > Notepad", "그 창 닫아 줘"}, {"노트 > Notepad", "노트북 창 닫아 줘"}, {"크롬 > Chrome", "크롬 다운로드 창 닫아 줘"}, {"하루 노트 > Haru Note", "하루 노트 플러스 닫아 줘"}, {"메모 > Notepad", "메모장 창 닫아 줘"}})
        for (const bool dot : {false, true}) { pc::TaskBook b; auto e = std::make_shared<Any>(); b.use(e); CHECK(b.propose("window.close", words, in, false, false, dot).status == pc::Status::Pending && !e->runs, std::string(in) + (dot ? " [.]" : "")); }
    // 이름만 적은 대상도 같다(#175 바퀴 3): 앱을 말했어도 닫으라는 것이 그 창 전체가 아니면 묻는다
    for (const auto& [words, in] : std::vector<std::pair<const char*, const char*>>{{"크롬", "크롬 탭 닫아 줘"}, {"크롬", "크롬 두 번째 페이지 닫아 줘"}, {"메모장", "메모장 밑에 있는 창 닫아 줘"}, {"메모장", "메모장에서 일기만 닫아 줘"}, {"메모장", "메모장은 놔두고 그 창 닫아 줘"}, {"메모장", "메모장은 말고 그 옆에 있는 거 닫아 줘"}, {"메모장 > Notepad", "메모장은 놔두고 그 창 닫아 줘"}, {"그림판", "그림판 켤 때 뜬 그거 닫아 줘"}, {"그림판", "그림판은 풍경 그림만 닫아 줘"}, {"그림판", "그림판이 저절로 닫혀서 속상해"}, {"메모장", "메모장 닫은 걸 한참 뒤에 후회했어"}, {"그림판", "그림판 닫다가 저장을 깜빡했어"}, {"메모장", "메모장 꺼버렸어"}})
        for (const bool dot : {false, true}) { pc::TaskBook b; auto e = std::make_shared<Any>(); b.use(e); CHECK(b.propose("window.close", words, in, false, false, dot).status == pc::Status::Pending && !e->runs, std::string(in) + (dot ? " [.]" : "")); }
    for (const auto& [words, in] : std::vector<std::pair<const char*, const char*>>{{"메모장", "메모장 창 좀 닫아 줘"}, {"메모장", "메모장은 이제 닫아 줘"}, {"메모장", "메모장부터 닫아 줘"}, {"비주얼 스튜디오", "비주얼 스튜디오 닫아 줘"}, {"메모장", "계산기는 놔두고 메모장 닫아 줘"}})
        for (const bool dot : {false, true}) { pc::TaskBook b; auto e = std::make_shared<Any>(); b.use(e); CHECK(b.propose("window.close", words, in, false, false, dot).status == pc::Status::Succeeded && e->runs == 1, std::string(in) + (dot ? " [.]" : "")); }
    { pc::TaskBook b; auto e = std::make_shared<Any>(); b.use(e); CHECK(b.propose("window.close", "메모장 > Notepad", "메모장 창 닫아 줘", false, true).status == pc::Status::Pending, "음성"); CHECK(b.propose("window.close", "메모장 > Notepad", "메모장 창 닫아 줘", true).status == pc::Status::Pending && !e->runs, "자료"); }
    struct Guess : Any { size_t n = 1; bool unsure = false; pc::Found find(pc::Action, const std::string& w) override { pc::Found f{pc::Failure::None, "", {}}; for (size_t i = 0; i < n; ++i) { f.items.push_back({w, w + std::to_string(i), "", 0, 0}); f.items.back().window = i + 1; f.items.back().unsure = unsure; } return f; } };
    for (const bool many : {false, true}) for (const bool dot : {false, true}) { pc::TaskBook b; auto e = std::make_shared<Guess>(); e->n = many ? 2 : 1; e->unsure = !many; b.use(e); CHECK(b.propose("window.close", "메모장 > Notepad", "메모장 창 닫아 줘", false, false, dot).status == pc::Status::Pending && !e->runs, many ? "창이 여럿" : "원래 이름으로만 찾은 창"); }
}

// 말한 창을 다시 부르는 말에 "만, 까지, 마저"가 붙으면 묻는다. 그 앱을 남기거나 이미 없앴다는 말이면 "그 창"은 다른 창일 수 있다(#175 바퀴 3 라운드 5)
static void closeParticles() {
    const auto ran = [](const std::string& w, const std::string& in, bool dot) { pc::TaskBook b; auto e = std::make_shared<Any>(); b.use(e); const pc::Task t = b.propose("window.close", w, in, false, false, dot); CHECK(e->runs || t.status == pc::Status::Pending, in); return e->runs != 0; };
    for (const bool dot : {false, true}) for (const std::string w : {"메모장", "메모장 > Notepad"}) for (const std::string j : {"만", "까지", "마저"}) for (const std::string again : {"그 창", "그거", "그 앱", "창", "그것"})
        for (const std::string why : {" ", "은 이제 안 쓰니까 ", "은 다 적었으니까 ",  // 말한 창일 수도 있지만 한 번 묻는다
                                      "은 지금 쓰고 있으니까 ", "은 아직 필요하니까 ", "은 중요하니까 ", "은 이따 볼 거니까 ", "은 켜 둬야 하니까 ", "은 놔두고 ", " 말고 ",  // 남기려는 말
                                      "은 껐으니까 ", "은 아까 치웠으니까 ", "은 내렸으니까 ", "은 없앴으니까 ", "은 정리했으니까 ", "은 벌써 종료했으니까 "}) { const std::string in = "메모장" + why + again + j + " 닫아 줘"; CHECK(!ran(w, in, dot), in + (dot ? " [.] " : " ") + w); }  // 이미 없앤 말
}
// 창 크기와 나란히 놓기는 모델이 "말한 이름 > 원래 이름"으로 적어도 이름만 적은 것과 같다. 덧붙인 이름이 같은 앱인지 모르거나 다른 앱이면 묻는다(#175 바퀴 3 라운드 4)
static void realNames() {
    struct Menu : Any {  // 시작 메뉴: 이름 표에 없는 앱 둘
        pc::Found find(pc::Action a, const std::string& w) override {
            if (a != pc::Action::Launch) { const std::string q = pc::squash(w); return q.find("넷플릭스") != std::string::npos && q.find("netflix") == std::string::npos ? pc::Found{pc::Failure::NoTarget, "창 없음", {}} : Any::find(a, w); }  // 앱으로 설치한 사이트의 창은 원래 이름으로만 찾아진다
            const std::string n = pc::squash(w); pc::Found f{pc::Failure::None, "", {}};
            if (n == "하루노트" || n == "harunote") f.items.push_back({"하루 노트", "haru.exe", "", 0, 0});
            else if (n == "모래시계" || n == "sandglass") f.items.push_back({"모래시계", "sand.exe", "", 0, 0});
            else if (n == "넷플릭스" || n == "netflix") f.items.push_back({"Netflix", "netflix.exe", "", 0, 0});
            else return {pc::Failure::NoTarget, "없음", {}};
            return f;
        }
    };
    const auto ran = [](const char* act, const std::string& w, const std::string& in, bool dot, bool external = false, bool voice = false) { pc::TaskBook b; auto e = std::make_shared<Menu>(); b.use(e); const pc::Task t = b.propose(act, w, in, external, voice, dot); CHECK(e->runs == (t.status == pc::Status::Succeeded ? 1 : 0), in); return e->runs == 1; };
    struct Order { const char* act; std::vector<const char*> say; };
    const std::vector<Order> sizes = {{"window.min", {"최소화해 줘", "아래로 내려 줘", "숨겨 줘"}}, {"window.max", {"최대화해 줘", "크게 키워 줘", "꽉 채워 줘"}}, {"window.restore", {"원래 크기로 돌려 줘", "복원해 줘"}}};
    for (const bool dot : {false, true}) {
        for (const Order& o : sizes) for (const char* say : o.say) {
            for (const auto& [said, real] : std::vector<std::pair<std::string, std::string>>{{"메모장", "Notepad"}, {"크롬", "Google Chrome"}, {"하루 노트", "Haru Note"}}) CHECK(ran(o.act, said + " > " + real, said + " " + say, dot), said + " " + say + (dot ? " [.]" : ""));
            // 덧붙인 것이 다른 앱이거나 모르는 이름, 말하지 않은 이름, 빈 이름
            for (const char* w : {"메모장 > Calculator", "메모장 > Haru Note", "메모장 > Notepad++", "하루 노트 > Sandglass", "하루 노트 > Notepad", "하루 노트 > Haru Note Pro", "계산기 > Calculator", "모래시계 > Sandglass", " > Notepad", "Notepad"}) { const std::string in = std::string(std::string(w).rfind("하루", 0) == 0 ? "하루 노트 " : "메모장 ") + say; CHECK(!ran(o.act, w, in, dot), in + " " + w + (dot ? " [.]" : "")); }
            for (const std::string in : {std::string("메모장 말고 계산기 ") + say, std::string("아까 언니가 메모장 ") + say + " 했어", std::string("메모장 ") + say + " 아니다 됐어"}) CHECK(!ran(o.act, "메모장 > Notepad", in, dot), in + (dot ? " [.]" : ""));
            CHECK(!ran(o.act, "메모장 > Notepad", std::string("메모장 ") + say, dot, true), std::string("자료 ") + say);
        }
        for (const char* in : {"메모장 최소화하지 마", "메모장 최소화했어", "메모장 최소화하면 메모리 덜 먹어?"}) CHECK(!ran("window.min", "메모장 > Notepad", in, dot), in);
        for (const char* w : {"메모장 > Notepad > 계산기 > Calculator", "메모장 > 계산기 > Calculator", "메모장 > Notepad > 계산기"}) for (const char* in : {"메모장이랑 계산기 나란히 놔 줘", "왼쪽에 메모장 오른쪽에 계산기 반반 놔 줘"}) CHECK(ran("window.pair", w, in, dot), std::string(in) + " " + w + (dot ? " [.]" : ""));
        CHECK(ran("window.pair", "메모장 > Notepad > 메모장 > Notepad", "메모장 두 개 나란히 놔 줘", dot) == ran("window.pair", "메모장 > 메모장", "메모장 두 개 나란히 놔 줘", dot), "같은 앱 둘");
        for (const char* w : {"메모장 > Calculator > 계산기 > Notepad", "메모장 > Notepad > 그림판 > Paint", "메모장 > Paint > 계산기 > Calculator", "메모장 > Notepad", "계산기 > Calculator"}) CHECK(!ran("window.pair", w, "메모장이랑 계산기 나란히 놔 줘", dot), std::string(w) + (dot ? " [.]" : ""));
        for (const char* in : {"메모장이랑 계산기 나란히 놓지 마", "언니가 메모장이랑 계산기 나란히 놔 놨어", "메모장이랑 계산기 나란히 놔 줘 아니다 됐어"}) CHECK(!ran("window.pair", "메모장 > Notepad > 계산기 > Calculator", in, dot), in);
        // 앱으로 설치한 사이트: 원래 이름을 빼면 창을 못 찾으므로 그대로 두고, 물은 뒤 한다
        for (const Row& x : std::vector<Row>{{"window.min", "넷플릭스 > Netflix", "넷플릭스 최소화해 줘"}, {"window.max", "넷플릭스 > Netflix", "넷플릭스 꽉 채워 줘"}, {"window.restore", "넷플릭스 > Netflix", "넷플릭스 원래 크기로 돌려 줘"}, {"window.pair", "넷플릭스 > Netflix > 메모장 > Notepad", "넷플릭스랑 메모장 나란히 놔 줘"}, {"window.pair", "메모장 > Notepad > 넷플릭스 > Netflix", "메모장이랑 넷플릭스 반반 놔 줘"}}) { pc::TaskBook b; auto e = std::make_shared<Menu>(); b.use(e); const pc::Task t = b.propose(x.act, x.words, x.in, false, false, dot); CHECK(t.status == pc::Status::Pending && e->runs == 0, std::string(x.in) + " " + t.why); CHECK(b.approve(t.id, 0).status == pc::Status::Succeeded && e->runs == 1, x.in); }
        // 되돌리기 어려운 일은 전과 같다: 덧붙인 이름 때문에 새로 바로 하지 않는다
        for (const Row& x : std::vector<Row>{{"file.move", "영수증.pdf > 문서 > Documents", "영수증.pdf 문서로 옮겨 줘"}, {"file.rename", "영수증.pdf > 계산기 > Calculator", "영수증.pdf 이름을 계산기로 바꿔 줘"}, {"app.quit", "메모장 > Calculator", "계산기 완전히 꺼 줘"}}) CHECK(!ran(x.act, x.words, x.in, dot), x.in);
    }
}

int main() {
    openInside(); orderedNow(); closeNamed(); closeParticles(); realNames(); plainAsks(); ownWords(); whyAsked(); everyEnd(); notAsked(); bareWho(); dotNo(); sent(); others(); refused(); moves(); timers(); search(); alarmNames();
    std::printf(failures ? "ask_tests: %d failures\n" : "ask_tests ok\n", failures);
    return failures ? 1 : 0;
}
