// 구글 달력의 새 일정 화면 열기(Issue #175 바퀴 3). 가짜 실행기만 쓴다. 브라우저를 열지 않고 아무 데도 보내지 않는다
#include <winsock2.h>
#include <cstdio>
#include "../src/commands.hpp"
#include "../src/calendar.hpp"
static int failures = 0;
#define CHECK(x, more) do { if (!(x)) { ++failures; std::printf("FAIL %d %s: %s\n", __LINE__, #x, std::string(more).c_str()); } } while (0)
static bool has(const std::string& s, const std::string& k) { return s.find(k) != std::string::npos; }

struct Web : pc::Executor {  // 연 주소만 적어 두는 가짜
    std::vector<std::string> opened; bool fails = false;
    bool supports(pc::Action a) const override { return a == pc::Action::OpenUrl; }
    pc::Done run(pc::Action a, const pc::Target& t) override { CHECK(a == pc::Action::OpenUrl && files::normalUrl(t.path) == t.path && t.to.empty(), t.path); if (fails) return {pc::Failure::ExecFailed, "x"}; opened.push_back(t.path); return {pc::Failure::None, "열었어"}; }
};
// 2027-03-10 수요일 10:00 에 부탁했다고 본다
static const long long kNow = alarms::dayOf(2027, 3, 10) * alarms::kDay + 10 * 3600;
struct Desk {
    std::shared_ptr<Web> web = std::make_shared<Web>(); bool agreed = false; int saved = 0; pc::TaskBook book; alarms::Book bells;
    explicit Desk(bool ok) : agreed(ok) { auto c = std::make_shared<calendar::Executor>(web, [] { return kNow; }, [this] { return agreed; }, [this] { agreed = true; ++saved; }); book.use(std::make_shared<alarms::Executor>(c, bells, [] { return kNow; }, nullptr)); }
    pc::Task ask(const std::string& in, const std::string& words, bool dot = false, const char* act = "calendar.add", bool external = false) { return book.propose(act, words, in, external, false, dot); }
};

int main() {
    SetConsoleOutputCP(CP_UTF8);
    const std::string in = "내일 오후 세 시에 피아노 조율 일정 넣어 줘", words = "d+1 pm 3:00 > 피아노 조율";
    const std::string url = "https://calendar.google.com/calendar/render?action=TEMPLATE&text=%ED%94%BC%EC%95%84%EB%85%B8%20%EC%A1%B0%EC%9C%A8&dates=20270311T150000/20270311T160000";
    for (const bool dot : {false, true}) {
        Desk d(false); pc::Task t = d.ask(in, words, dot);  // 처음에는 무엇이 어디로 가는지 보이고 묻는다
        CHECK(t.status == pc::Status::Pending && d.web->opened.empty() && !d.agreed && t.choices.size() == 1 && has(t.choices[0].label, "3월 11일(목) 오후 3:00") && has(t.choices[0].label, "피아노 조율") && has(t.why, "calendar.google.com") && has(t.why, "처음"), t.why);
        d.book.cancel(t.id); CHECK(d.web->opened.empty() && !d.agreed, "취소"); t = d.ask(in, words, dot); CHECK(t.status == pc::Status::Pending, "취소하면 다음에 다시 묻는다");
        t = d.book.approve(t.id, 0); CHECK(t.status == pc::Status::Succeeded && d.web->opened == std::vector<std::string>{url} && d.agreed && d.saved == 1 && say::result(t) == calendar::kOpened && !has(say::result(t), "넣었어"), say::result(t));
        t = d.ask(in, words, dot); CHECK(t.status == pc::Status::Succeeded && d.web->opened.size() == 2 && d.saved == 1, t.why);  // 다음부터는 바로 연다
    }
    { Desk d(false); d.web->fails = true; pc::Task t = d.ask(in, words); t = d.book.approve(t.id, 0); CHECK(t.status == pc::Status::Failed && !d.agreed && say::result(t).find("못 열었어") != std::string::npos, say::result(t)); }
    { Desk d(true); CHECK(d.ask(in, words, false, "calendar.add", true).status == pc::Status::Pending && d.web->opened.empty(), "자료가 시킨 일정"); }
    struct Row { const char *in, *words; };
    for (const Row& x : std::vector<Row>{{"모레 10시에 에어컨 청소 일정 추가해 줘", "d+2 10:00 > 에어컨 청소"}, {"일정 추가해 줘, 모레 10시 에어컨 청소", "d+2 10:00 > 에어컨 청소"}, {"10시 에어컨 청소 일정으로 잡아 줘 모레 거야", "d+2 10:00 > 에어컨 청소"}, {"달력에 금요일 오후 2시 학부모 상담 넣어 줘", "금 pm 2:00 > 학부모 상담"}, {"4월 2일 저녁 7시 합창 연습을 구글 캘린더에 등록해 줘", "04/02 pm 7:00 > 합창 연습"}, {"내일 정오에 도시락 모임 스케줄 잡아 줘", "d+1 12:00 > 도시락 모임"}, {"두 시간 뒤에 화상 면담 일정 하나 만들어 줄래?", "+120 > 화상 면담"}, {"달력에 입력해 줘. 제목은 화분 갈이, 시간은 토요일 오전 11시", "토 am 11:00 > 화분 갈이"}, {"일정 하나 추가해 줘. 모레 오후 네 시 이불 빨래", "d+2 pm 4:00 > 이불 빨래"}, {"일욜 9시 이불 빨래 캘린더에 표시해 줘", "일 9:00 > 이불 빨래"}})
        for (const bool dot : {false, true}) for (const char* act : {"calendar.add", "remind.add"}) { Desk d(true); const pc::Task t = d.ask(x.in, x.words, dot, act); CHECK(t.status == pc::Status::Succeeded && d.web->opened.size() == 1 && d.bells.list().empty(), std::string(x.in) + " " + act + " " + t.why); }
    for (const Row& x : std::vector<Row>{{"어제 내일 세 시 피아노 조율 일정 넣어 놨어", "d+1 pm 3:00 > 피아노 조율"}, {"일정 넣어 줘 농이었어, 내일 세 시 피아노 조율", "d+1 pm 3:00 > 피아노 조율"}, {"내일 세 시 피아노 조율 일정 넣어 줘 그러더라", "d+1 pm 3:00 > 피아노 조율"}, {"내일 세 시에 피아노 조율 일정 넣어 줘. 아니다 됐어", "d+1 pm 3:00 > 피아노 조율"}, {"언니가 내일 세 시에 피아노 조율 일정 넣으라고 했대", "d+1 pm 3:00 > 피아노 조율"}, {"언니가 내일 세 시에 피아노 조율 일정 넣어 줘 그러던데", "d+1 pm 3:00 > 피아노 조율"}, {"일정 추가해 줘. 내일 세 시 피아노 조율 취소됐네", "d+1 pm 3:00 > 피아노 조율"}, {"내일 세 시 피아노 조율 일정 넣지 마", "d+1 pm 3:00 > 피아노 조율"}, {"비용이 맞으면 내일 세 시에 피아노 조율 일정 넣어 줘", "d+1 pm 3:00 > 피아노 조율"}, {"내일 세 시에 피아노 조율 일정 있어서 바빠", "d+1 pm 3:00 > 피아노 조율"},
                                         {"내일 세 시에 피아노 조율 일정 넣어 줘", "d+1 pm 3:00 > 피아노 조율 준비물 챙기기"}, {"내일 세 시에 피아노 조율 일정 넣어 줘", "d+1 pm 5:00 > 피아노 조율"}})  // 뒤의 둘: 말하지 않은 제목, 말하지 않은 때
        for (const bool dot : {false, true}) { Desk d(true); const pc::Task t = d.ask(x.in, x.words, dot); CHECK(t.status == pc::Status::Pending && d.web->opened.empty(), std::string(x.in) + " " + t.why); }
    // 때나 제목을 말하지 않았으면 지어낸 것으로 채우지 않고 묻는다
    for (const auto& [x, want] : std::vector<std::pair<Row, std::string>>{{{"내일 피아노 조율 일정 넣어 줘", "d+1 9:00 > 피아노 조율"}, pc::kNoCalendarTime}, {{"피아노 조율 달력에 넣어 줘", " > 피아노 조율"}, pc::kNoCalendarTime}, {{"내일 오후 세 시에 일정 하나 넣어 줘", "d+1 pm 3:00 > 일정"}, pc::kNoCalendarTitle}, {{"내일 오후 세 시에 일정 넣어 줘", "d+1 pm 3:00"}, pc::kNoCalendarTitle}})
        for (const bool dot : {false, true}) { Desk d(true); const pc::Task t = d.ask(x.in, x.words, dot); CHECK(t.status == pc::Status::Rejected && say::result(t) == want && d.web->opened.empty(), std::string(x.in) + " " + say::result(t)); }
    { Desk d(true); CHECK(d.ask("매주 월요일 오전 9시에 조회 일정 넣어 줘", "weekly 월 am 9:00 > 조회").status == pc::Status::Failed && d.web->opened.empty(), "되풀이"); }
    // 알림은 알림이다. 달력이나 일정이라고 말하지 않았으면 모델이 달력을 골라도 지금까지처럼 알림으로 본다
    for (const Row& x : std::vector<Row>{{"내일 오후 세 시에 피아노 조율 알려 줘", "d+1 pm 3:00 > 피아노 조율"}, {"내일 오후 세 시에 피아노 조율 일정 있다고 알려 줘", "d+1 pm 3:00 > 피아노 조율"}}) { Desk d(true); const pc::Task t = d.ask(x.in, x.words, false, "remind.add"); CHECK(t.action == pc::Action::RemindAdd && t.status == pc::Status::Succeeded && d.bells.list().size() == 1 && d.web->opened.empty(), x.in); }
    { Desk d(true); const pc::Task t = d.ask("내일 오후 세 시 피아노 조율 넣어 줘", "d+1 pm 3:00 > 피아노 조율", true); CHECK(t.action == pc::Action::RemindAdd && d.web->opened.empty(), t.why); }
    { Desk d(true); const pc::Task t = d.ask("내일 오후 세 시에 피아노 조율이라 바빠", "d+1 pm 3:00 > 피아노 조율", true); CHECK(t.status == pc::Status::Pending && d.web->opened.empty() && d.bells.list().empty(), t.why); }  // 시킨 말이 없다
    { Desk d(true); const pc::Task t = d.ask("내일 오후 세 시에 피아노 조율하라고 깨워 줘", "d+1 pm 3:00 > 피아노 조율"); CHECK(t.action == pc::Action::RemindAdd && d.web->opened.empty(), t.why); }
    // 묻는 말, 말한 날과 다른 날, 말한 자리가 이어지지 않은 제목은 열지 않는다(#175 P-10~P-12)
    for (const Row& x : std::vector<Row>{
             {"내일 오후 세 시 피아노 조율 일정 어떻게 넣어?", "d+1 pm 3:00 > 피아노 조율"}, {"내일 오후 세 시 피아노 조율 일정 왜 넣어", "d+1 pm 3:00 > 피아노 조율"}, {"내일 오후 세 시 피아노 조율 일정 어디에 적어?", "d+1 pm 3:00 > 피아노 조율"}, {"내일 오후 세 시 피아노 조율 일정 누가 넣어?", "d+1 pm 3:00 > 피아노 조율"}, {"내일 오후 세 시 피아노 조율 일정 넣어?", "d+1 pm 3:00 > 피아노 조율"},
             {"내일 오후 세 시 피아노 조율 일정 넣어 줘", "pm 3:00 > 피아노 조율"}, {"내일 오후 세 시 피아노 조율 일정 넣어 줘", "d+0 pm 3:00 > 피아노 조율"}, {"금요일 오후 세 시 피아노 조율 일정 넣어 줘", "목 pm 3:00 > 피아노 조율"}, {"4월 12일 오후 세 시 피아노 조율 일정 넣어 줘", "04/02 pm 3:00 > 피아노 조율"}, {"매주 금요일 오후 세 시 피아노 조율 일정 넣어 줘", "금 pm 3:00 > 피아노 조율"}, {"격주 금요일 오후 세 시 피아노 조율 일정 넣어 줘", "금 pm 3:00 > 피아노 조율"}, {"금요일마다 오후 세 시 피아노 조율 일정 넣어 줘", "금 pm 3:00 > 피아노 조율"},
             {"어제 오후 세 시 피아노 조율 일정 넣어 줘", "pm 3:00 > 피아노 조율"}, {"지난 화요일 오후 세 시 피아노 조율 일정 넣어 줘", "화 pm 3:00 > 피아노 조율"}, {"오늘 오전 아홉 시 피아노 조율 일정 넣어 줘", "d+0 am 9:00 > 피아노 조율"}, {"내일 밤 12시 피아노 조율 일정 넣어 줘", "d+1 am 12:00 > 피아노 조율"}, {"내일 자정 피아노 조율 일정 넣어 줘", "d+1 0:00 > 피아노 조율"}, {"1월 8일 오후 세 시 피아노 조율 일정 넣어 줘", "01/08 pm 3:00 > 피아노 조율"}, {"오후 세 시 피아노 조율 일정 넣어 줘", "pm 3:00 > 피아노 조율"},
             {"이웃이 시끄럽대서 내일 오후 세 시 피아노 조율 일정 넣어 줘", "d+1 pm 3:00 > 이웃이 시끄럽대서 피아노 조율"}, {"이웃이랑 다퉈서 속상해. 내일 오후 세 시 피아노 조율 일정 넣어 줘", "d+1 pm 3:00 > 피아노 조율 이웃"}, {"소리가 싫어 내일 오후 세 시 피아노 조율 일정 넣어 줘", "d+1 pm 3:00 > 소리가 싫어 피아노 조율"}, {"내일 오후 세 시 피아노 조율 일정 넣어 줘 빈말이야", "d+1 pm 3:00 > 피아노 조율 빈말이야"}, {"내일 오후 세 시 일정 넣어 줘 빈말이야", "d+1 pm 3:00 > 빈말이야"}, {"내일 오후 세 시 피아노 조율 일정 넣어 줘 아니 됐어", "d+1 pm 3:00 > 피아노 조율"}})
        for (const bool dot : {false, true}) { Desk d(true); const pc::Task t = d.ask(x.in, x.words, dot); CHECK(t.status == pc::Status::Pending && d.web->opened.empty(), std::string(x.in) + " / " + x.words + " " + t.why); }
    for (const Row& x : std::vector<Row>{{"내일 오후 세 시 피아노 조율 일정 넣어 줄래?", "d+1 pm 3:00 > 피아노 조율"}, {"오늘 오후 세 시 피아노 조율 일정 넣어 줘", "pm 3:00 > 피아노 조율"}, {"금요일 오후 세 시 이모네 피아노 조율 달력에 적어 줘", "금 pm 3:00 > 이모네 피아노 조율"}, {"내일 오후 세 시 문서 창고 정리 일정 넣어 줘", "d+1 pm 3:00 > 문서 창고 정리"}, {"피아노 조율 내일 오후 세 시야 달력에 넣어 줘", "d+1 pm 3:00 > 피아노 조율"}, {"일정 등록해 줘. 사흘 뒤 오후 세 시 피아노 조율이야", "d+3 pm 3:00 > 피아노 조율"}})
        for (const bool dot : {false, true}) { Desk d(true); const pc::Task t = d.ask(x.in, x.words, dot); CHECK(t.status == pc::Status::Succeeded && d.web->opened.size() == 1, std::string(x.in) + " " + t.why); }
    // 점 없는 대화에서는 모델의 말이 나가므로 알림줄이 저장을 직접 눌러야 한다고 알린다. 두 번째부터도 같다(P-13)
    { Desk d(true); for (int i = 0; i < 2; ++i) { const pc::Task t = d.ask(in, words); CHECK(t.status == pc::Status::Succeeded && has(pc::resultText(t), "저장은 직접 눌러야") && has(pc::resultText(t), "3월 11일(목) 오후 3:00"), pc::resultText(t)); } }
    // 낱말이 되풀이된 긴 글에서 예외를 내지 않는다
    for (const char* w : {"일정", "일정 ", "달력에", "넣어", "내일 ", "https://ex.com/a?b=c1d2", "가나다라마", "?", "월"}) for (const int n : {50, 500, 1500}) { std::string many; for (int i = 0; i < n; ++i) many += w; for (const std::string& t : {many + " 내일 세 시 피아노 조율 일정 넣어 줘", "내일 세 시 " + many + " 일정 넣어 줘", "일정 넣어 줘 내일 세 시 " + many}) for (const std::string& title : {std::string("피아노 조율"), many.substr(0, 300)}) { Desk d(true); try { d.ask(t, "d+1 pm 3:00 > " + title); } catch (const std::exception& e) { CHECK(false, std::string(w) + " " + std::to_string(n) + " " + e.what()); } } }
    if (!failures) std::printf("calendar_tests ok\n"); else std::printf("calendar_tests: %d failures\n", failures);
    return failures ? 1 : 0;
}
