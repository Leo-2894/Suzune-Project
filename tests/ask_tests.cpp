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

// 물음표가 없어도 여러 사람이 쓰는 곳에 가는 길과 그곳의 요금, 시간을 묻는 말은 찾는다. 푸념, 이 PC의 일, 아는 사람과 자기 일의 "어떻게"는 묻는다
static void howTo() {
    for (const bool dot : {false, true}) {
        rows({{"search", "동대문역 구청 버스", "동대문역에서 구청까지 버스로 어떻게 가나요", true}, {"search", "속초터미널 가는 길", "속초터미널 어떻게 가요", true}, {"search", "식물원 입장료", "식물원 입장료가 어떻게 되나요", true}, {"search", "도서관 운영 시간", "도서관 운영 시간은 어떻게 되나요.", true},
              {"search", "이별 극복", "이걸 어떻게 견디나", false}, {"search", "월요일", "월요일을 어떻게 견디나", false}, {"search", "이별", "이별은 어떻게 견디나요", false}, {"search", "마음 정리", "마음 정리는 어떻게 하나요", false}, {"search", "재산 분할", "재산은 어떻게 되나요", false},
              {"search", "볼륨 줄이기", "볼륨은 어떻게 줄이나요", false}, {"search", "블루투스", "블루투스 어떻게 켜나", false}, {"search", "설정 화면", "설정 화면 어떻게 가나요", false}, {"search", "거래 내역", "거래 내역 어떻게 가나요", false}, {"search", "내역", "내역 어떻게 가나요", false},
              {"search", "민수 집", "민수 집 어떻게 가나요", false}, {"search", "민수 공항", "민수 공항에 어떻게 가나요", false}, {"search", "이모 도서관", "이모 도서관은 어떻게 가나요", false}, {"search", "우리 회사", "우리 회사 어떻게 가나요", false}, {"search", "속초터미널", "속초터미널 어떻게 갔는지 몰라", false}}, dot);
    }
}

static void timers() {
    howTo();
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

// 물건이나 분야 하나를 고르는 말에서는 줄여 말한 때, 값의 위아래, 쪽, 나라, 덧붙인 말을 흔한 말로 본다. 자기 이야기에 쓴 같은 말은 전처럼 묻는다
static void commonWords() {
    const auto go = [](const char* words, const char* in, bool dot) { pc::TaskBook b; auto e = std::make_shared<Any>(); b.use(e); b.unfit = places::unfit; b.propose("search", words, in, false, false, dot, false, {}, "하루"); return e->ran; };
    struct S { const char *words, *in, *want; };
    for (const S& x : std::vector<S>{{"물통 추천 목요일", "목욜에 쓸 물통 추천해 줘", "목욜에 쓸 물통 추천해 줘"}, {"우산 추천 삼만원 이하", "삼십만 원 아래 우산 추천해 줘", "삼십만 원 아래 우산 추천해 줘"}, {"탁상 시계 추천 2만원 이하", "2만원 아래로 시계 골라 줘", "2만원 아래로 시계 골라 줘"}, {"우리나라 문화 소식 전시 공연", "우리나라 문화 쪽 소식 알려 줘", "우리나라 문화 쪽 소식 알려 줘"}, {"우산 추천 비교 튼튼함 무게", "튼튼한 우산 추천해 주세요 비교도 같이요", "튼튼한 우산 추천해 주세요"},
                                    {"우리 쪽 사람들 모임", "우리 쪽 사람들 언제 와?", ""}, {"층간 소음 신고", "우리 집 아래층 소음 언제 끝나?", ""}, {"친정 날씨", "친정 쪽에 비 와?", ""}, {"속초 사람 모임", "속초에 같이 가는 사람 누구야?", ""}, {"약속 토요일", "토욜 약속 몇 시야?", ""}, {"회식 다음 주", "담주 회식 어디야?", ""}, {"월급 300만원 이하", "월급 300만원 아래야?", ""},
                                    {"민수 가방 5만원 이하 추천", "민수 5만원 아래 가방 추천해 줘", ""}, {"민수 여행 추천", "민수랑 같이 볼 영화 추천해 줘", ""}, {"민수 가방 추천", "민수 가방 추천해 주세요 비교도 같이요", ""}, {"우산 추천 비교", "우산 추천해 주세요라고 했는데", ""}, {"우산 추천 비교", "우산 추천해 주세요라고 했는데 비교도 같이요", ""}})
        for (const bool dot : {false, true}) CHECK(go(x.words, x.in, dot) == x.want, std::string(x.in) + (dot ? " [.]" : "") + " -> " + go(x.words, x.in, dot));
}

// `.` 명령도 하지 말라는 말은 켜기와 소리까지 바로 하지 않는다
static void dotNo() {
    commonWords();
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

// 모델이 없는 말을 많이 더했어도, 물건 하나를 골라 달라는 말이면 사용자가 물은 토막을 보낸다. 이름, 남의 일, 모르는 말, 거둔 말은 더한 말이 많으면 전처럼 묻는다
static void manyAdded() {
    const auto go = [](const char* words, const char* in, bool dot) { pc::TaskBook b; auto e = std::make_shared<Any>(); b.use(e); b.unfit = places::unfit; b.propose("search", words, in, false, false, dot, false, {}, "하루"); return e->ran; };
    struct S { const char *words, *in, *want; };
    for (const S& x : std::vector<S>{{"제습기 추천 용량 전기세 2026", "소형 제습기 추천해 줘", "소형 제습기 추천해 줘"}, {"무선 다리미 추천 온도 무게 예열", "무선 다리미 세 개만 비교해 줘", "무선 다리미 세 개만 비교해 줘"}, {"작은 선반 추천 하중 재질", "방에 둘 작은 선반 살 건데 두 개만 골라 줘", "작은 선반 두 개만 골라 줘"}, {"과학 소식 천문학 논문 발견", "이번 주 과학 소식 짚어 줘", "이번 주 과학 소식 짚어 줘"},
                                    // 사람 이름일 수 있는 말, 아는 사람, 모르는 말이 있으면 묻는다
                                    {"민수 가방 추천 브랜드 가격대 30대", "민수 가방 추천해 줘", ""}, {"민수 모자 추천 색깔 재질", "민수랑 쓸 모자 추천해 줘", ""}, {"민수 책 소설 만화", "민수한테 추천해 줘", ""}, {"민수 추천 책 소설 만화", "민수 추천해 줘", ""}, {"이모 추천 색깔 재질", "작은 이모 추천해 줘", ""}, {"금리 환율 증시", "경제 소식 알려 줘", ""}, {"민수 추천 책 소설 만화", "민수 볼 거 추천해 줘", ""}, {"민수 추천 색깔 재질", "민수 무선 거 추천해 줘", ""}, {"민수 추천 책 소설 만화", "민수 좋은 거 두 개만 골라 줘", ""}, {"민수 소식 결혼 직장", "민수 소식 알려 줘", ""}, {"이모 추천 브랜드 무게 색깔", "이모 추천해 줘", ""}, {"이모 가방 추천 브랜드 무게 색깔", "이모가 쓸 가방 추천해 줘", ""}, {"가방 추천 브랜드 무게 색깔", "내가 이혼하고 들 가방 추천해 줘", ""}, {"선반 추천 하중 재질", "못 안 박는 선반 추천해 줘", ""},
                                    // 모델이 다른 것을 찾으려 했거나, 물건을 고르는 말이 아니거나, 찾지 말라고 했다
                                    {"속초 항공권 렌터카", "제습기 추천해 줘", ""}, {"회식 메뉴 예약 주차", "회식 어디서 해?", ""}, {"제습기 용량 전기세 소음", "제습기 샀어", ""}, {"제습기 추천 용량 전기세 소음", "검색하지 말고 제습기 추천해 줘", ""}, {"제습기 추천 용량 전기세 소음", "제습기 추천해 주세요라고 했는데", ""}})
        for (const bool dot : {false, true}) CHECK(go(x.words, x.in, dot) == x.want, std::string(x.in) + (dot ? " [.]" : "") + " -> " + go(x.words, x.in, dot));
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
    CHECK(b.propose("search", "속초 맛집", "오늘 심심하다", false).why.rfind("먼저 제안한 작업이라", 0) == 0, "모델이 꺼낸 것: " + b.list().back().why);
}

int main() {
    whyAsked(); everyEnd(); notAsked(); bareWho(); dotNo(); sent(); others(); refused(); manyAdded(); moves(); timers(); search(); alarmNames();
    std::printf(failures ? "ask_tests: %d failures\n" : "ask_tests ok\n", failures);
    return failures ? 1 : 0;
}
