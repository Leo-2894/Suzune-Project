// 작업 환경 묶음(Issue #142 §4-2). 흉내 낸 실행기·창·소리·모델만 쓴다. 창을 띄우거나 옮기지 않고, 볼륨·밝기를 바꾸지 않는다. 앱 이름은 모두 지어낸 것이다.
#include <cstdio>
#include <filesystem>
#include <fstream>
#include "../src/bundles.hpp"

static int failures = 0;
#define CHECK(c) do { if (!(c)) { std::printf("FAIL bundle_tests.cpp:%d %s\n", __LINE__, #c); ++failures; } } while (0)
using namespace bundles;
static bool same(const Box& a, const Box& b) { return a.left == b.left && a.top == b.top && a.right == b.right && a.bottom == b.bottom; }

int main() {
    {  // 끝낼 때: 묶음이 맞춘 값 그대로면 처음 값으로, 사용자가 그사이 바꿨으면 그대로 둔다
        CHECK(restoreTo(70, 40, 40) == 70);
        CHECK(restoreTo(70, 40, 41) == 70);              // 1 차이는 장치가 반올림한 것
        CHECK(!restoreTo(70, 40, 55));                   // 사용자가 바꿨다
        CHECK(!restoreTo(70, 40, 70));                   // 사용자가 처음 값으로 돌려놓았다: 할 일 없음
        CHECK(!restoreTo(40, 40, 40));                   // 묶음이 바꾼 것이 없다
        CHECK(!restoreTo(-1, 40, 40) && !restoreTo(70, -1, 40) && !restoreTo(70, 40, -1));  // 읽지 못한 값이 있으면 건드리지 않는다
    }
    {  // 저장한 위치: 화면 안이면 그대로, 화면 밖이면 주 모니터 안으로
        const Box primary{0, 0, 1920, 1040}, second{1920, 0, 3840, 1040};
        CHECK(same(fit({100, 100, 900, 700}, {primary}, primary), {100, 100, 900, 700}));
        CHECK(same(fit({2000, 100, 2800, 700}, {primary, second}, primary), {2000, 100, 2800, 700}));       // 둘째 모니터가 있으면 그대로
        const Box moved = fit({2000, 100, 2800, 700}, {primary}, primary);                                  // 둘째 모니터를 뺐다
        CHECK(moved.left >= 0 && moved.right <= 1920 && moved.top >= 0 && moved.bottom <= 1040 && width(moved) == 800 && height(moved) == 600);
        const Box big = fit({-3000, -200, 1000, 2000}, {primary}, primary);                                 // 화면보다 크고 밖에 걸침
        CHECK(same(big, primary));
        const Box half = fit({1500, 100, 2300, 700}, {primary}, primary);                                   // 반쯤 걸침(400/800): 반 넘게 보이지 않으면 옮긴다
        CHECK(same(half, {1500, 100, 2300, 700}));                                                          // 정확히 반이면 보이는 것으로 본다
        const Box most = fit({1700, 100, 2500, 700}, {primary}, primary);
        CHECK(most.right <= 1920 && most.left >= 0 && width(most) == 800);
    }
    {  // 모델 답 읽기: 이름 한 줄과 1~8개 항목. 틀리면 무엇이 틀렸는지 적는다
        Plan p = parse("name|게임\nlaunch|디스코드|left\nvolume|40\ntimer|50");
        CHECK(!p.error && p.cannot.empty() && p.name == "게임" && p.items.size() == 3);
        CHECK(p.items[0].kind == "launch" && p.items[0].target == "디스코드" && p.items[0].spot == "left");
        CHECK(p.items[1].kind == "volume" && p.items[1].target == "40" && p.items[2].kind == "timer" && p.items[2].target == "50");
        CHECK(parse("```\nname|공부\nopen.folder|문서\nbrightness|30\n```").items.size() == 2);       // 코드 울타리는 뗀다
        CHECK(!parse("none|묶음에 넣을 수 없는 일이야").cannot.empty());
        CHECK(parse("launch|메모장").error);                                                       // 이름 없음
        CHECK(parse("name|공부").error);                                                           // 항목 없음
        CHECK(parse("name|공부\nfile.move|a > b").error);                                          // 표에 없는 일
        CHECK(parse("name|공부\nvolume|120").error && parse("name|공부\nbrightness|abc").error);
        CHECK(parse("name|공부\ntimer|0").error && parse("name|공부\ntimer|721").error && !parse("name|공부\ntimer|720").error);
        CHECK(parse("name|공부\nlaunch|메모장|위쪽").error && parse("name|공부\nlaunch|메모장|saved").error);  // 저장한 위치는 지금 화면으로 만들 때만
        CHECK(parse("name|공부\nvolume|30\nvolume|40").error);                                    // 같은 일 두 번
        std::string nine = "name|공부";
        for (int i = 0; i < 9; ++i) nine += "\nlaunch|앱" + std::to_string(i);
        CHECK(parse(nine).error);                                                                  // 8개까지
    }
    {  // 길 나누기(코드로, 모델 호출 0). 이름은 사용자가 친 글에서 뗀다
        CHECK(route("게임 모드 만들어 줘. 디스코드 켜고 볼륨 40").kind == Route::Make);
        CHECK(route("공부 묶음 만들어 줘, 메모장이랑 볼륨 20").kind == Route::Make);
        Route r = route("지금 이대로 공부 모드로 저장해 줘");
        CHECK(r.kind == Route::Capture && r.name == "공부");
        r = route("지금 열린 창으로 코딩모드 만들어");
        CHECK(r.kind == Route::Capture && r.name == "코딩");
        r = route("지금 이대로 공부로 저장해 줘");
        CHECK(r.kind == Route::Capture && r.name == "공부");
        CHECK(route("묶음").kind == Route::List && route("묶음 목록").kind == Route::List && route("모드 목록").kind == Route::List);
        r = route("공부 모드 지워 줘");
        CHECK(r.kind == Route::Delete && r.name == "공부");
        r = route("공부 시작");
        CHECK(r.kind == Route::Named && r.name == "공부" && !r.end && !r.mode);
        r = route("게임 모드");
        CHECK(r.kind == Route::Named && r.name == "게임" && r.mode && !r.end);
        r = route("공부 끝");
        CHECK(r.kind == Route::Named && r.name == "공부" && r.end);
        r = route("공부 모드 끝내 줘");
        CHECK(r.kind == Route::Named && r.name == "공부" && r.end && r.mode);
        for (const char* other : {"볼륨 30", "메모장 켜 줘", "다운로드 끝나면 알려 줘", "검색 날씨", "게임 끝나면 알려 줘", "모드", "끝"}) CHECK(route(other).kind != Route::Make && route(other).kind != Route::Capture && (route(other).kind != Route::Named || !route(other).name.empty()));
        CHECK(route("볼륨 30").kind == Route::Named);                                               // 이름으로 보이지만 저장한 묶음이 없으면 부르는 쪽이 전처럼 넘긴다
        CHECK(key("공부 모드") == key("공부") && key("Game Mode") == key("game mode"));
    }
    {  // 이미 있는 명령과 같은 이름은 받지 않는다
        for (const char* bad : {"볼륨", "음소거", "기다리는 것", "묶음", "검색", "알림", "", "모드"}) CHECK(reserved(bad));
        for (const char* ok : {"공부", "게임", "코딩 모드", "주말"}) CHECK(!reserved(ok));
    }
    {  // 저장: 10개까지, 암호화 파일, 다시 읽어 같아야 성공. 같은 이름은 바꿔 쓴다
        const auto dir = std::filesystem::temp_directory_path() / L"suzune-bundle-tests";
        std::filesystem::remove_all(dir); std::filesystem::create_directories(dir);
        Store st; st.useFile(dir / L"bundles.dat");
        Bundle b{"공부", {{"launch", "메모장", "saved", {10, 20, 810, 620}}, {"volume", "20", "", {}}}};
        std::string why;
        CHECK(st.put(b, why) && st.list().size() == 1);
        Store again; again.useFile(dir / L"bundles.dat");                                          // 다시 켜도(캐릭터를 바꿔도) 남는다
        const auto got = again.find("공부 모드");
        CHECK(got && got->items.size() == 2 && got->items[0].box.right == 810 && got->items[0].spot == "saved");
        std::ifstream rf(dir / L"bundles.dat", std::ios::binary); const std::string raw((std::istreambuf_iterator<char>(rf)), {}); rf.close();
        CHECK(!raw.empty() && raw.find("메모장") == std::string::npos);                             // 평문이 없다
        b.items.pop_back();
        CHECK(again.put(b, why) && again.list().size() == 1 && again.find("공부")->items.size() == 1);  // 다시 저장
        for (int i = 0; i < 9; ++i) CHECK(again.put({"묶음" + std::to_string(i) + "번", {{"volume", "10", "", {}}}}, why));
        CHECK(!again.put({"열한째", {{"volume", "10", "", {}}}}, why) && !why.empty());               // 10개까지
        CHECK(again.remove("공부", why) && !again.find("공부") && !again.remove("공부", why));
        Bundle tab{"탭\t이름", {{"open.folder", "a\tb\nc", "", {}}}};
        CHECK(again.put(tab, why) && again.find("탭 이름"));                                        // 칸 나눔 글자는 빈칸으로 바꾼다
        std::filesystem::remove_all(dir);
    }
    std::printf(failures ? "bundle_tests: %d 실패\n" : "bundle_tests: 모두 통과\n", failures);
    return failures ? 1 : 0;
}
