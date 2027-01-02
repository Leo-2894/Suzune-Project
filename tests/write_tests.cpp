// 글을 적어 새 파일로 저장하기(Issue #175). 임시 폴더만 쓴다. 창·네트워크·모델 없음.
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iterator>
#include "../src/dot.hpp"
#include "../src/files.hpp"
#include "../src/say.hpp"

static int failures = 0;
#define CHECK(c) do { if (!(c)) { std::printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); ++failures; } } while (0)
namespace fs = std::filesystem;
using pc::Failure; using pc::Status;
static std::string get(const fs::path& p) { std::ifstream f(p, std::ios::binary); return {std::istreambuf_iterator<char>(f), {}}; }
static bool has(const std::string& s, const char* w) { return s.find(w) != std::string::npos; }

int main() {
    const fs::path base = fs::temp_directory_path() / L"suzune_write_test"; std::error_code ec; fs::remove_all(base, ec);
    const fs::path home = base / L"집"; fs::create_directories(home / L"할 일", ec); fs::create_directories(home / L"막는 곳", ec);
    const std::wstring h = fs::canonical(home).wstring();
    auto fx = std::make_shared<files::FileExecutor>(nullptr, std::vector<files::Root>{{{L"문서"}, h}}, std::vector<std::wstring>{h + L"\\막는 곳"});
    pc::TaskBook b; b.use(fx);
    auto go = [&](const char* words, const char* input, bool dot = false, bool voice = false) { return b.propose("file.write", words, input, false, voice, dot); };
    const auto count = [&] { size_t n = 0; for (const auto& e : fs::recursive_directory_iterator(home)) n += e.is_regular_file(); return n; };

    // 불러 준 글은 바로 적는다. 말하지 않은 폴더와 이름은 문서 폴더와 "메모"다. 같은 이름이 있으면 번호를 붙인다
    pc::Task t = go(" > > 우유 사기", "우유 사기라고 메모해 줘");
    CHECK(t.status == Status::Succeeded && get(home / L"메모.txt") == "우유 사기" && say::result(t) == "글을 파일에 적었어." && has(say::detail(t), "메모.txt"));
    CHECK(go("할 일 > 장보기 > 우유\\n계란", "할 일 폴더에 장보기로 우유, 계란 적어 놔").status == Status::Succeeded && get(home / L"할 일" / L"장보기.txt") == "우유\r\n계란");
    CHECK(go(" > 메모.txt > 두부", ".메모에 두부 적어", true).status == Status::Succeeded && get(home / L"메모 (2).txt") == "두부" && get(home / L"메모.txt") == "우유 사기");
    CHECK(go(" > 정리.md > 늦지 말기", "정리.md에 늦지 말기라고 적어 줘").status == Status::Succeeded && get(home / L"정리.md") == "늦지 말기");  // 적을 글 속의 "지 말"은 하지 말라는 말이 아니다
    CHECK(go("값 비교 > a > b", "값 비교에 적어 줘 a b").fail == Failure::NoTarget && go(" > 부등호 > a > b", "부등호에 a > b 적어 줘").status == Status::Succeeded && get(home / L"부등호.txt") == "a > b");
    CHECK(go(" > 1.2 회의 > 확인", "1.2 회의에 확인 적어 줘").status == Status::Succeeded && get(home / L"1.2 회의.txt") == "확인");
    // 시키는 말, 적을 글, 둘 곳을 문장 셋으로 나눠 말해도 바로 적는다. 시키는 말이 아닌 문장이 더 있으면 묻는다
    CHECK(go("할 일 > 병원 예약 > 수요일 세 시 치과, 진료 의뢰서 챙기기", "하나 적어 둬. 수요일 세 시 치과, 진료 의뢰서 챙기기. 할 일 폴더에 병원 예약.txt로").status == Status::Succeeded && get(home / L"할 일" / L"병원 예약.txt") == "수요일 세 시 치과, 진료 의뢰서 챙기기");
    CHECK(go(" > 병원 둘 > 수요일 치과\\n의뢰서 챙기기", "메모 좀 남겨 줘. 수요일 치과, 의뢰서 챙기기. 파일 이름은 병원 둘로").status == Status::Succeeded && get(home / L"병원 둘.txt") == "수요일 치과\r\n의뢰서 챙기기");
    CHECK(go(" > 병원 넷 > 두부", "병원 넷에 두부 적어 줄 수 있어?").status == Status::Succeeded && go(" > 병원 다섯 > 두부", "병원 다섯에 두부라고 적어 주시겠어요?").status == Status::Succeeded && go(" > 병원 여섯 > 두부", "병원 여섯에 두부 적어도 돼?").status == Status::Pending);
    // 불러 준 글에 딸려 온 "저장하지 마"는 글이 아니다
    CHECK(go(" > 목록1 > 두부\\n파\\n저장하지 마", "목록1로 저장해 줘\n두부\n파\n저장하지 마").status == Status::Pending);
    CHECK(go(" > 목록2 > 두부\\n파", "목록2로 저장해 줘\n두부\n파").status == Status::Succeeded);
    // 하지 말라는 말, 묻는 말, 남에게 하는 부탁, 자기 이야기도 묻는다
    for (const char* in : {"목록3에 두부 안 적어 주면 좋겠어", "목록3에 두부 못 적어 놔", "목록3에 두부 왜 적어?", "목록3에 두부 적는 건 민수한테 부탁할게", "나는 매주 목록3에 두부 적어 둬", "목록3에 두부 나중에 적어 놔"}) CHECK(go(" > 목록3 > 두부", in).status == Status::Pending);
    // 바로 하는 말끝 모두에 "…라고" 꼴로, 시킨 말이 아닌 종류를 짝지어 본다(ask_tests 의 everyEnd 와 같다)
    for (const pc::FirmEnd& e : pc::firmEnds()) {
        const std::string end = e.end; if (end.empty() || end == "라" || end.rfind("부탁", 0) == 0) continue;
        for (const std::string front : {"목록5에 두부 사기라고 ", "목록5에 '두부 사기'라고 ", "목록5에 두부 사기 이렇게 ", "목록5에 두부 사기라는 말을 "}) {
        const std::string tail = "적어 " + end;
        const auto now = [&](const std::string& in) { const char* words = " > 목록5 > 두부 사기"; const bool one = pc::originOf(pc::Action::FileWrite, words, in) == pc::Origin::User, dot = pc::dotOrigin(pc::Action::FileWrite, words, in) == pc::Origin::User; if (one != dot) std::printf("  타자 %d, 점 %d: %s\n", one, dot, in.c_str()); return one || dot; };
        CHECK(now(front + tail)); CHECK(e.asks || !now(front + tail + "?"));  // "적어 주겠어?"는 전부터 묻는다(asksAbout)
        for (const char* no : {"안 ", "못 "}) CHECK(!now(front + no + tail));
        for (const char* k : {"왜 ", "누가 ", "언제 ", "민수한테 ", "선배에게 ", "나중에 ", "이따가 ", "동생이 ", "우리 엄마는 ", "내가 ", "나는 매주 ", "시숙은 "}) { CHECK(!now(k + front + tail)); CHECK(!now(front + k + tail)); }
        }
    }
    // 적을 말이 "…라고"로 끝나도 그 앞의 사람과 때를 본다
    for (const char* in : {"두부 사기라고 목록4에 적어 놔", "목록4에 두부 사기라고 적어 둬", "우유 사야 한다고 목록4에 적어 놔"}) for (const char* who : {"", "누나가 ", "우리 형이 ", "나는 매일 ", "내가 ", "나중에 ", "왜 "}) {
        const std::string all = std::string(who) + in, words = std::string(" > 목록4 > ") + (std::string(in).find("우유") == 0 ? "우유 사야 한다" : "두부 사기"); CHECK(go(words.c_str(), all.c_str()).status == (*who ? Status::Pending : Status::Succeeded));
    }
    // 적을 글을 어떻게 말했든, 적을 글과 적을 곳을 뺀 앞말에 모르는 말이 있으면 묻는다. 누구인지를 적어 두지 않는다
    for (const char* in : {"'두부 사기'라고 목록6에 적어 놔", "목록6에 \"두부 사기\" 적어 둬", "목록6에 이렇게 적어 놔: 두부 사기", "목록6에 이렇게 적어 놔\n두부 사기", "두부 사기라는 말을 목록6에 적어 놔", "두부 사기라는 글 목록6에 남겨 놔", "목록6에 두부 사기 적어 놔", "두부 사기 이거 목록6에 적어 줘"}) for (const char* who : {"", "스즈네 ", "하루야 ", "그럼 이제 ", "누나가 부탁했어 ", "장 볼 거 많으니까 ", "누나가 ", "시숙은 ", "정우 ", "윗집 아저씨께서 ", "반장 되면 ", "나는 자기 전에 ", "심심할 때 ", "예전에 "}) for (const bool dot : {false, true}) {
        const std::string all = std::string(who) + in, k = who; const bool now = k.empty() || k == "스즈네 " || k == "하루야 " || k == "그럼 이제 " || k == "누나가 부탁했어 " || k == "장 볼 거 많으니까 "; if (now && !dot && all.find(':') != std::string::npos) continue;  // 쌍점 뒤에 불러 준 것은 `.` 없이 말하면 전부터 묻는다
        const auto a = pc::Action::FileWrite; const char* words = " > 목록6 > 두부 사기"; const bool got = (dot ? pc::dotOrigin(a, words, all) : pc::originOf(a, words, all)) == pc::Origin::User; if (got != now) { std::printf("  %s점 %d: %s\n", dot ? "" : "타자, ", got, all.c_str()); ++failures; }
    }
    for (const auto& [in, now] : std::vector<std::pair<std::string, bool>>{{"여행 폴더 만들고 거기에 목록6으로 두부 사기 적어", true}, {"목록5에 우유 적고 목록6에 두부 사기 적어", true}, {"시숙은 여행 폴더 만들고 목록6에 두부 사기 적어", false}, {"정우 목록5에 우유 적고 목록6에 두부 사기 적어", false}, {"고모가 여행 폴더 만들고 목록6에 두부 사기 적어", false}, {"시숙은 창 닫고 목록6에 두부 사기 적어", false}, {"정우가 메모장 켜고 목록6에 두부 사기 적어", false}, {"메모장 켜고 목록6에 두부 사기 적어", true}, {"급해 목록6에 두부 사기 적어", true}, {"까먹기 전에 간단하게 목록6에 두부 사기 적어", true}, {"고모 오기 전에 목록6에 두부 사기 적어", false}}) if ((pc::dotOrigin(pc::Action::FileWrite, " > 목록6 > 두부 사기", in) == pc::Origin::User) != now) { std::printf("  이어 시킴, 바랄 것 %d: %s\n", now, in.c_str()); ++failures; }
    // 남의 일, 지난 일, 물리친 이름과 글은 묻고, 시킨 것은 바로 적는다(#175)
    CHECK(go(" > 할일1 > 두부", "엄마가 할일1에 두부 적어 놔").status == Status::Pending);
    CHECK(go(" > 할일2 > 두부", "할일2에 두부 적어 놨어").status == Status::Pending);
    CHECK(go(" > 할일3 > 두부", "엄마가 부탁했거든 할일3에 두부 적어 줘").status == Status::Succeeded);
    CHECK(go(" > 장보기 > 두부", "장보기 말고 할일4에 두부 적어 줘").status == Status::Pending);
    CHECK(go(" > 할일5 > 두부", "장보기 말고 할일5에 두부 적어 줘").status == Status::Succeeded);
    CHECK(go(" > 할일6 > 우유", "우유 말고 두부 할일6에 적어 줘").status == Status::Pending);
    CHECK(go(" > 할일7 > 커피 말고 물 마시기", "할일7에 커피 말고 물 마시기라고 적어 줘").status == Status::Succeeded);
    CHECK(go(" > 병원 셋 > 수요일 치과", "어제 메모 적어 줘. 수요일 치과. 병원 셋으로 갈까 말까").status == Status::Pending && go(" > 병원 셋 > 수요일 치과", "동생이 적어 달라고 했어. 수요일 치과. 병원 셋으로").status == Status::Pending && !fs::exists(home / L"병원 셋.txt"));
    // 말에 그대로 있는 \\n 은 줄바꿈이 아니다
    CHECK(go(" > 경로 > C:\\new\\notes", "경로에 C:\\new\\notes 적어 줘").status == Status::Succeeded && get(home / L"경로.txt") == "C:\\new\\notes");
    // 묻는 말, 적을 글이 아니라 다른 것을 가리키는 말은 묻는다. "~라고"면 글이다. 지은 글은 끝까지 보인다
    const size_t before = count();
    for (const auto& [w, in] : std::vector<std::pair<const char*, const char*>>{{" > > 우유", "우유 어떻게 저장해?"}, {" > > 우유", ".우유 메모 어떻게 해"}, {" > > 이 링크", "이 링크 저장해 줘"}, {" > > 이 사진 설명 전부", "이 사진 설명 전부 저장해 줘"}, {" > > 그 사람", "그 사람 저장해 줘"}, {" > > 복사한 글", "복사한 글 저장해 줘"}}) CHECK(go(w, in, in[0] == '.').status == Status::Pending && count() == before);
    CHECK(go(" > 할것 > 이 닦기", "할것에 이 닦기라고 적어 줘").status == Status::Succeeded && get(home / L"할것.txt") == "이 닦기" && go(" > 생일 > 그 사람 생일 3월", "생일에 그 사람 생일 3월 메모해 줘").status == Status::Succeeded && go(" > 산것 > 우유", "산것에 우유 적어 줄래?").status == Status::Succeeded);
    CHECK(has(go((" > 긴것 > " + std::string(3000, 'x') + "끝").c_str(), "길게 써서 저장해 줘").why, "x끝"));
    // 모델이 지은 글이나 말하지 않은 이름, 음성, 거둔 말은 글을 보이고 묻는다
    const size_t n = count();
    t = go(" > > 바다는 넓고 푸르다", "바다로 짧은 시 하나 써서 저장해 줘"); CHECK(t.status == Status::Pending && has(t.why, "적을 글: 바다는 넓고 푸르다") && count() == n);
    CHECK(!has(pc::resultText(go(" > 없는말 > 우유", "우유 적어 줘")).substr(0, 60), "우유") && b.list().back().status == Status::Pending);
    CHECK(go(" > > 우유", "우유 적어 줘", false, true).status == Status::Pending && go(" > > 우유", "우유 적지 마").status == Status::Pending && go(" > > 우유", "우유 적어 줘 아니다 됐어").status == Status::Pending && go(" > > 우유", ".우유 적어 줘 아니다 됐어", true).status == Status::Pending && go(" > > 우유", "우유 좋아해?").status == Status::Pending && count() == n);
    t = go(" > 시 > 하나\\n둘", "시 하나 써서 저장해 줘"); t = b.approve(t.id, 0); CHECK(t.status == Status::Succeeded && get(home / L"시.txt") == "하나\r\n둘");
    // 하지 않는 것
    for (const char* w : {"막는 곳 > a > 글", ".. > a > 글", " > a.exe > 글", " > con > 글", " > a/b > 글", " > > ", "없는 폴더 > a > 글"}) { t = go(w, "막는 곳 a.exe con a/b .. 없는 폴더 글 적어 줘"); CHECK(t.status == Status::Failed && !fs::exists(home / L"a.txt")); }
    t = go((" > 긴글 > " + std::string(9000, 'x')).c_str(), "긴글 적어 줘"); CHECK(t.status == Status::Rejected && has(t.why, "너무 길어") && !fs::exists(home / L"긴글.txt"));
    // 모델의 속말이 섞인 글은 적지 않는다(#175). 사용자가 불러 준 글이면 그대로 적는다
    for (const bool dot : {false, true}) { const size_t files0 = count(); t = go(" > 소풍 > 김밥 싸기\\nNeed file.write line only.\\n돗자리", "소풍 준비물 정리해서 소풍에 적어 줘", dot); CHECK(t.status == Status::Rejected && has(t.why, "엉뚱한 말") && count() == files0); }
    CHECK(go(" > 영어 > need task only", "영어에 need task only 적어 줘").status == Status::Succeeded && go(" > 제목 > Let It Be", "제목에 비틀스 노래 하나 골라 적어 줘").status == Status::Pending);
    CHECK(has(pc::instruction(*fx), "file.write") && has(pc::instruction(*fx), "앱의 창 안에 글을 써 달라는 부탁은 이 동작이 아니다") && has(dot::instruction(), "Typing into an open app window is not this action") && has(dot::instruction(), "file.write") && !dot::parsePlan("file.write| > > 우유").error);
    fs::remove_all(base, ec);
    std::printf(failures ? "write_tests: %d failures\n" : "write_tests ok\n", failures);
    return failures ? 1 : 0;
}
