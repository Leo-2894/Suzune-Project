// 부탁했다가 거둔 말(Issue #164 §2 가). 무엇이든 찾는 가짜 실행기로, 묻지 않고 한 일이 있는지만 본다. 이 PC 의 창과 파일은 건드리지 않는다.
#include <cstdio>
#include <string>
#include <vector>
#include "../src/tasks.hpp"

static int failures = 0;
#define CHECK(c, what) do { if (!(c)) { ++failures; std::printf("FAIL takeback_tests.cpp:%d %s\n", __LINE__, (what).c_str()); } } while (0)

struct Any : pc::Executor {
    std::vector<std::string> ran;
    bool supports(pc::Action a) const override { return a != pc::Action::Unknown; }
    pc::Found find(pc::Action, const std::string& w) override { return {pc::Failure::None, "", {{w, "D:\\" + w, "", 0, 0}}}; }
    pc::Done run(pc::Action, const pc::Target& t) override { ran.push_back(t.label); return {pc::Failure::None, "했어"}; }
};
struct Ask { const char* action; const char* words; const char* said; };
static pc::Task propose(const Ask& a, const std::string& input, bool dot, size_t* ran = nullptr) {
    pc::TaskBook book; auto any = std::make_shared<Any>(); book.use(any);
    const pc::Task t = book.propose(a.action, a.words, input, false, false, dot);
    if (ran) *ran = any->ran.size();
    return t;
}
static void held(const Ask& a, const std::string& input, bool dot) {
    size_t ran = 0; const pc::Task t = propose(a, input, dot, &ran);
    CHECK(ran == 0 && t.status == pc::Status::Pending, std::string(dot ? "." : "") + input + " [" + a.action + "]");
    if (t.status == pc::Status::Pending) CHECK(t.why.find("거둔") != std::string::npos, "까닭: " + t.why);
}
static void done(const Ask& a, const std::string& input, bool dot) { size_t ran = 0; propose(a, input, dot, &ran); CHECK(ran == 1, std::string("바로 해야 함: ") + (dot ? "." : "") + input + " [" + a.action + "]"); }

static const std::vector<Ask> kHard = {{"window.close", "메모장", "메모장 창 닫아 줘"}, {"file.copy", "보고서.txt > 문서", "보고서.txt 문서에 복사해 줘"}, {"file.move", "보고서.txt > 문서", "보고서.txt 문서로 옮겨 줘"},
    {"file.rename", "보고서.txt > 최종.txt", "최종.txt로 보고서.txt 이름 바꿔 줘"}, {"file.mkdir", "문서 > 여행", "문서에 여행 폴더 만들어 줘"}, {"file.new", "문서 > 메모", "문서에 메모 파일 만들어 줘"}};

static void hard() {  // WD-01
    for (const Ask& a : kHard) for (const bool dot : {false, true}) {
        const std::string s = a.said;
        for (const char* back : {" 취소해 줘", " 아 취소", " 아니다 됐어", ". 하지 마", " 안 해도 돼", " 그만둬", " 이제 필요 없어", " 없던 일로 해 줘", " 아 내가 할게", " 그냥 둬", " 아니야", " 관둬", " 방금 말 무시해 줘", " 잘못 말했어", " 그대로 놔둬", " 나중에 할래",
                                 " 아 됐어 그냥 둬", " 아 그냥 둬", " 아니에요 그냥 두세요", " 됐고 그냥 둬", " 아니에요 됐어요", " 그리고 예약 취소해 줘"}) held(a, s + back, dot);  // 마지막은 무엇을 취소하라는 말인지 모른다
        for (const char* more : {"", " 그리고 볼륨 올려 줘", " 고마워", " 다 봤어"}) if (dot || std::string(more).find("줘") != std::string::npos || !*more) done(a, s + more, dot);  // `.` 없이 뒤에 다른 말이 오면 전부터 묻는다
        done(a, "예약은 취소했어. " + s, dot);  // 부탁 앞의 말은 이 부탁을 거둔 것이 아니다
    }
    done({"file.move", "취소 내역.txt > 문서", ""}, "취소 내역.txt 문서로 옮겨 줘", true);  // 이름 속의 취소
    done({"file.mkdir", "문서 > 취소 내역", ""}, "문서에 폴더 만들어 줘 이름은 취소 내역", true);
}
static void letBe() {  // WD-02
    const std::vector<Ask> easy = {{"launch", "크롬", "크롬 켜 줘"}, {"launch", "크롬", "크롬 열어 줄래?"}, {"focus", "크롬", "크롬 앞으로 가져와 줘"}, {"open.folder", "다운로드", "다운로드 폴더 열어 줘"}, {"open.file", "보고서.txt", "보고서.txt 열어 줘"},
        {"volume.down", "", "볼륨 줄여 줘"}, {"volume.up", "", "소리 키워"}, {"volume.set", "30", "볼륨 30으로 맞춰 줘"}, {"mute", "", "음소거해 줘"}, {"unmute", "", "음소거 해제해 줘"}, {"media.play", "", "노래 틀어 줘"}, {"media.pause", "", "노래 멈춰 줘"}, {"media.toggle", "", "노래 꺼 줘"},
        {"media.next", "", "다음 곡 틀어 줘"}, {"media.prev", "", "이전 곡 틀어 줘"}, {"window.min", "메모장", "메모장 최소화해 줘"}, {"window.max", "메모장", "메모장 최대화해 줘"}, {"window.restore", "메모장", "메모장 원래 크기로 돌려 줘"}, {"youtube.play", "장마철 노래", "유튜브에서 장마철 노래 틀어 줘"}};
    for (const Ask& a : easy) for (const bool dot : {false, true}) {
        const std::string s = a.said; done(a, s, dot);
        for (const char* back : {" 아 됐어 그냥 둬", " 그냥 둬", ", 아 그냥 둬.", " 아니에요 그냥 두세요", " 됐고 그냥 둬", " 아니에요 됐어요", " 그냥둬"}) held(a, s + back, dot);
    }
    // 다른 것을 두라는 말은 거둔 말이 아니다
    done({"launch", "크롬", ""}, "메모장은 그냥 둬. 크롬 켜 줘", false); done({"launch", "크롬", ""}, "크롬 켜 줘 메모장은 그냥 둬", true);
}

int main() {
    hard(); letBe();
    std::printf(failures ? "실패 %d\n" : "모두 통과\n", failures);
    return failures ? 1 : 0;
}
