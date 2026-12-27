// 부탁했다가 거둔 말(Issue #164 §2 가). 무엇이든 찾는 가짜 실행기로, 묻지 않고 한 일이 있는지만 본다. 이 PC 의 창과 파일은 건드리지 않는다.
#include <cstdio>
#include <iterator>
#include <sstream>
#include <string>
#include <vector>
#include "../src/tasks.hpp"

static int failures = 0;
#define CHECK(c, what) do { if (!(c)) { ++failures; std::printf("FAIL takeback_tests.cpp:%d %s\n", __LINE__, (what).c_str()); } } while (0)

struct Any : pc::Executor {
    std::vector<std::string> ran;
    bool supports(pc::Action a) const override { return a != pc::Action::Unknown; }
    // 앱은 아는 이름만 있다. 아무 말이나 앱이면 "볼륨 줄여 주세요"의 "주세요"도 앱 이름이 돼서 소리 말을 바로 하지 않는다
    pc::Found find(pc::Action a, const std::string& w) override { if (a == pc::Action::Launch) { bool app = false; for (const char* n : {"메모장", "크롬", "계산기", "멜론", "가나"}) app = app || w == n; if (!app) return {pc::Failure::NoTarget, "없음", {}}; } return {pc::Failure::None, "", {{w, "D:\\" + w, "", 0, 0}}}; }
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
        for (const char* back : {" 이따 할게", " 이따 하자", " 이따 할래", " 이따가 할게", " 내가 이따 할게", " 조금 이따 할게", " 이따 직접 할게", " 아 이따 할게"}) held(a, s + back, dot);  // "이따"는 "이따가"와 같은 말이다(R1-1)
        done(a, "예약은 취소했어. " + s, dot);  // 부탁 앞의 말은 이 부탁을 거둔 것이 아니다
    }
    done({"file.move", "취소 내역.txt > 문서", ""}, "취소 내역.txt 문서로 옮겨 줘", true);  // 이름 속의 취소
    done({"file.mkdir", "문서 > 취소 내역", ""}, "문서에 폴더 만들어 줘 이름은 취소 내역", true);
}
static bool endsWithText(const std::string& s, const std::string& k) { return s.size() >= k.size() && s.compare(s.size() - k.size(), k.size(), k) == 0; }
static void letBe() {  // WD-02
    const std::vector<Ask> easy = {{"launch", "크롬", "크롬 켜 줘"}, {"launch", "크롬", "크롬 열어 줄래?"}, {"focus", "크롬", "크롬 앞으로 가져와 줘"}, {"open.folder", "다운로드", "다운로드 폴더 열어 줘"}, {"open.file", "보고서.txt", "보고서.txt 열어 줘"},
        {"volume.down", "", "볼륨 줄여 줘"}, {"volume.up", "", "소리 키워"}, {"volume.set", "30", "볼륨 30으로 맞춰 줘"}, {"mute", "", "음소거해 줘"}, {"unmute", "", "음소거 해제해 줘"}, {"media.play", "", "노래 틀어 줘"}, {"media.pause", "", "노래 멈춰 줘"}, {"media.toggle", "", "노래 꺼 줘"},
        {"media.next", "", "다음 곡 틀어 줘"}, {"media.prev", "", "이전 곡 틀어 줘"}, {"window.min", "메모장", "메모장 최소화해 줘"}, {"window.max", "메모장", "메모장 최대화해 줘"}, {"window.restore", "메모장", "메모장 원래 크기로 돌려 줘"}, {"youtube.play", "장마철 노래", "유튜브에서 장마철 노래 틀어 줘"}};
    for (const Ask& a : easy) for (const bool dot : {false, true}) {
        const std::string s = a.said; done(a, s, dot);
        for (const char* back : {" 아 됐어 그냥 둬", " 그냥 둬", ", 아 그냥 둬.", " 아니에요 그냥 두세요", " 됐고 그냥 둬", " 아니에요 됐어요", " 그냥둬"}) held(a, s + back, dot);
    }
    // 바로 하는 말끝이면 그 바로 뒤의 여섯 꼴도 거둔 말이다(R1-2). 바로 하지 않는 꼴은 전부터 묻는다
    const std::vector<Ask> ends = {{"focus", "메모장", "메모장 앞으로 가져와|메모장 앞으로 가져와라|메모장 앞으로 불러와|메모장 앞으로 불러|메모장 앞으로 올려|메모장 앞으로 당겨 와|메모장 앞으로 꺼내|메모장 앞으로 보내|메모장 앞으로 빼|메모장 앞으로 나와|메모장 앞으로 가져오자|메모장 앞으로|메모장으로 전환|메모장으로 넘어가|메모장 띄워 놔|메모장 가져와"},
        {"launch", "메모장", "메모장 실행|메모장 켜라|메모장 열어라|메모장 켜 놔|메모장 켜놔|메모장 열어 둬|메모장 켜기|메모장 실행 좀|메모장 실행 부탁|메모장 실행하기|메모장 띄워라|메모장 켜 달라고|메모장 켜면 돼|메모장 켜도 돼|메모장 켜십시오|메모장 켜 주십시오|메모장 켜거라|메모장 켜 다오|메모장 켜 주면 안 돼|메모장 켜 줘 빨리|메모장 시작|켜 줘 메모장|켜 메모장"},
        {"open.folder", "다운로드", "다운로드 폴더 열어라|다운로드 폴더 열기|다운로드 폴더 보여라"}, {"open.file", "보고서.txt", "보고서.txt 열어라|보고서.txt 열기|보고서.txt 실행"},
        {"volume.up", "", "볼륨 올려라|볼륨 올리기|볼륨 키워라|볼륨 업"}, {"volume.down", "", "볼륨 내려라|볼륨 줄이기"}, {"volume.set", "30", "볼륨 30|볼륨 30으로|볼륨 30으로 맞춰라|볼륨 30으로 설정"}, {"mute", "", "음소거|무음으로|소리 끄기"}, {"unmute", "", "음소거 해제"},
        {"media.play", "", "노래 틀어라|노래 재생"}, {"media.pause", "", "노래 멈춰라|노래 정지|노래 멈추기"}, {"media.next", "", "다음 곡|다음 곡으로|다음 곡으로 가|다음 곡 재생"}, {"media.prev", "", "이전 곡으로"}, {"media.seek", "+10", "10초 앞으로|10초 앞으로 가 줘|10초 건너뛰어|10초 건너뛰어 줘"},
        {"window.min", "메모장", "메모장 최소화|메모장 내려라"}, {"window.max", "메모장", "메모장 최대화|메모장 크게|메모장 전체화면"}, {"window.restore", "메모장", "메모장 원래 크기로|메모장 복원|메모장 원래 크기로 돌려놔"}, {"youtube.play", "장마철 노래", "유튜브에서 장마철 노래 재생|유튜브에서 장마철 노래 틀어라"}};
    for (const Ask& a : ends) { std::istringstream all(a.said); for (std::string s; std::getline(all, s, '|');) for (const bool dot : {false, true}) {
        size_t ran = 0; propose(a, s, dot, &ran); if (dot) CHECK(ran == 1, "바로 해야 함: ." + s); if (!ran) continue;
        for (const char* back : {" 아 됐어 그냥 둬", " 그냥 둬", " 아 그냥 둬", ". 아 그냥 둬.", " 아니에요 그냥 두세요", " 됐고 그냥 둬", " 아니에요 됐어요"}) held(a, s + back, dot);
    } }
    // 존댓말로 부탁한 뒤와 그 밖의 말끝도 같다(R2-1). 존댓말은 "줘" 자리에 모두 넣어 본다
    const char* polite[] = {"주시겠어요", "주시겠습니까", "주겠어요", "주실 수 있나요", "주실 수 있을까요", "주실 수 있으세요", "주실 수 있으신가요", "주실 수 있습니까", "주실 수 없을까요", "줄 수 있겠어요", "줄 수 있겠습니까", "주시죠", "주시지요", "주시면 감사하겠습니다", "주시면 정말 감사하겠습니다", "주시면 고맙겠어요",
        "주시면 좋겠습니다", "주시면 좋을 것 같아요", "주시면 돼요", "주시면 안 될까요", "주셨으면 합니다", "주셨으면 좋겠습니다", "주셨으면 해요", "줬으면 합니다", "주시기 바랍니다", "주시길 부탁드립니다", "주실래요", "주세요", "주십시오", "주셔도 돼요", "주시는 게 어때요", "주십시요", "주실까요", "주면 고맙겠어"};
    size_t asked = 0;
    for (const Ask& a : easy) for (const char* p : polite) for (const bool dot : {false, true}) {
        std::string s = a.said; while (!s.empty() && s.back() == '?') s.pop_back(); for (const char* k : {"열어 줄래", "키워"}) if (endsWithText(s, k)) s = s.substr(0, s.size() - std::string(k).size()) + (std::string(k) == "키워" ? "키워 줘" : "열어 줘"); s = s.substr(0, s.size() - 3) + p;
        size_t ran = 0; propose(a, s, dot, &ran); if (dot) CHECK(ran == 1, "바로 해야 함: ." + s); if (!ran) continue; ++asked;
        for (const char* back : {"? 아 됐어 그냥 둬", " 그냥 둬", " 아 그냥 둬", "? 아니에요 그냥 두세요", " 됐고 그냥 둬", "? 아니에요 됐어요", ". 아 그냥 둬."}) held(a, s + back, dot);
        for (const char* more : {" 메모는 그냥 둬", " 그리고 메모장은 그냥 둬"}) { size_t was = 0, is = 0; propose(a, std::string(a.said) + more, dot, &was); propose(a, s + more, dot, &is); CHECK(was == is, "다른 것을 두라는 말: " + s + more); }  // "줘"로 부탁했을 때와 같다
    }
    CHECK(asked > easy.size() * std::size(polite), "존댓말 부탁이 너무 적다: " + std::to_string(asked));
    const std::vector<Ask> tails = {{"volume.set", "30", "볼륨 30%로|볼륨 30퍼센트로|볼륨 30프로로|볼륨 30%|볼륨 30까지|볼륨 30 정도로|볼륨 30으로 부탁드려요"}, {"media.prev", "", "이전 곡으로 돌아가|이전 곡으로 돌아가 줘|이전 곡으로 돌아가시죠|이전 곡으로 돌아가 주세요|이전 곡으로 돌아가 봐"},
        {"window.restore", "메모장", "메모장 원래대로|메모장 원래대로 해 주시겠어요"}, {"mute", "", "소리 꺼 버려|소리 꺼버려|소리 꺼 버려라|소리 꺼 버려요"}, {"launch", "메모장", "메모장 켜 버려|메모장 실행 부탁드립니다|메모장 실행 부탁드려요|메모장 켜시죠|메모장 켜시겠어요|메모장 켜도 되나요|메모장 켜면 됩니다|메모장 켜 보시겠어요|메모장 실행 가능할까요"},
        {"focus", "메모장", "메모장 앞으로 가져와 주시겠어요|메모장 앞으로 가져와 주실 수 있나요|메모장 앞으로 부탁드려요"}, {"media.seek", "+10", "10초 앞으로 가 주시겠어요|10초 앞으로 가 주세요|10초 앞으로 가 봐"}};
    for (const Ask& a : tails) { std::istringstream all(a.said); for (std::string s; std::getline(all, s, '|');) for (const bool dot : {false, true}) {
        size_t ran = 0; propose(a, s, dot, &ran); if (dot) CHECK(ran == 1, "바로 해야 함: ." + s); if (!ran) continue;
        for (const char* back : {" 아 됐어 그냥 둬", " 그냥 둬", " 아 그냥 둬", ". 아 그냥 둬.", " 아니에요 그냥 두세요", " 됐고 그냥 둬", " 아니에요 됐어요"}) held(a, s + back, dot);
    } }
    for (const char* back : {" 그냥 둬", " 아 됐어 그냥 둬", " 아니에요 됐어요"}) held({"volume.set", "100", ""}, std::string("볼륨 최대로") + back, false);
    for (const char* s : {"10초 건너뛰어 줘 메모 그냥 둬", "10초 건너뛰어 주시겠어요 메모 그냥 둬"}) done({"media.seek", "+10", ""}, s, true);
    done({"launch", "계산기", ""}, "계산기 열어 주라 메모는 그냥 둬", true); done({"launch", "계산기", ""}, "계산기 열어 주시겠어요 메모는 그냥 둬", true); done({"launch", "계산기", ""}, "계산기 열어 주시면 감사하겠습니다. 메모는 그냥 둬", true);
    for (const char* w : {"면감사", "주시면좋", "가", "부탁", "수있"}) { std::string x = "크롬 켜 "; for (int i = 0; i < 900; ++i) x += w; for (const bool dot : {false, true}) try { propose({"launch", "크롬", ""}, x + " 그냥 둬", dot); } catch (const std::exception& e) { CHECK(false, std::string("예외 ") + w + ": " + e.what()); } }  // 붙여 쓴 긴 글
    {   // 앱 하나의 재생과 소리도 같다
        size_t ran = 0; for (const char* s : {"멜론 노래 꺼 줘 그냥 둬", "멜론 멈춰 줘 아 그냥 둬"}) { propose({"media.pause", "멜론", ""}, s, false, &ran); CHECK(ran == 0, std::string(s)); }
    }
    // 다른 것을 두라는 말, 이어지는 말 뒤의 "그냥 둬"는 거둔 말이 아니다
    for (const char* s : {"크롬 켜고 메모장은 그냥 둬", "크롬 켜 줘 메모장 그냥 둬", "크롬 켜 줘. 창 크기는 그냥 둬", "크롬 앞으로 가져와 메모장은 그냥 둬", "크롬 켜서 그냥 둬"}) done({"launch", "크롬", ""}, s, true);
    done({"launch", "크롬", ""}, "메모장은 그냥 둬. 크롬 켜 줘", false); done({"launch", "크롬", ""}, "크롬 켜 줘 메모장은 그냥 둬", true);
}

int main() {
    hard(); letBe();
    std::printf(failures ? "실패 %d\n" : "모두 통과\n", failures);
    return failures ? 1 : 0;
}
