// 시제품(Issue #139 순서 0): 후보 만들기·거르기·번호 답·주소·재생 판정. 지어낸 화면 자료만 쓴다(브라우저·모델·네트워크 없음).
#include <cstdio>
#include <fstream>
#include <iterator>
#include "../tools/youtube-proto/youtube.hpp"
using namespace yt;

static int failures = 0;
#define CHECK(c) do { if (!(c)) { std::printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); ++failures; } } while (0)
static const std::string W = "https://www.youtube.com/watch?v=";
static Node L(const std::string& n, const std::string& u) { return {Kind::Link, n, u}; }
static Node T(const std::string& n) { return {Kind::Text, n, ""}; }

int main() {
    // 주소: 영상 하나만 번호로 받고, 앱이 다시 만든다
    CHECK(videoId(W + "abcdefghij1&pp=xyz") == "abcdefghij1");
    CHECK(videoId("www.youtube.com/watch?v=abcdefghij1") == "abcdefghij1");
    for (const char* u : {"https://www.youtube.com/shorts/abcdefghij1", "https://www.youtube.com/watch?v=abcdefghij1&list=RD1", "https://www.youtube.com/watch?v=short", "https://www.youtube.com/watch?v=abcdefghi/1",
                          "https://www.youtube.com.evil.example/watch?v=abcdefghij1", "https://evil.example/?u=https://www.youtube.com/watch?v=abcdefghij1", "https://www.youtube.com/redirect?v=abcdefghij1", "javascript:alert(1)", ""}) CHECK(videoId(u).empty());
    CHECK(watchUrl("abcdefghij1") == W + "abcdefghij1");
    CHECK(watchUrl("abcdefghij1&x=1").empty());
    CHECK(isSearchPage("https://www.youtube.com/results?search_query=a") && !isSearchPage(W + "abcdefghij1") && !isSearchPage("https://evil.example/results?"));

    // 길이
    CHECK(clockSec("4:13") == 253 && clockSec("1:02:03") == 3723 && clockSec("120:00") == 7200);
    CHECK(!clockSec("4:73") && !clockSec("4:13 남음") && !clockSec("16:9 비율") && !clockSec(""));
    CHECK(spokenSec("4분 13초") == 253 && spokenSec("1시간 2분 3초") == 3723 && spokenSec("4 minutes, 13 seconds") == 253 && spokenSec("1 hour, 2 minutes, 3 seconds") == 3723 && spokenSec("45초") == 45);
    CHECK(!spokenSec("10분 스트레칭") && !spokenSec("조회수 3만회 2년 전"));

    // 후보: 길이가 따로 보이는 꼴, 링크 이름에만 있는 꼴, 광고, 생방송, 쇼츠, 장면 목록
    const std::vector<Node> page = {
        L("", "https://www.youtube.com/"), T("검색"),
        L("", W + "AAAAAAAAAA1&pp=q"), T("4:13"), L("가짜 노래 게시자: 가짜 채널 1년 전 조회수 10회 4분 13초", W + "AAAAAAAAAA1&pp=q"), T("가짜 노래"), L("채널로 이동", "https://www.youtube.com/@fake"), L("가짜 채널", "https://www.youtube.com/@fake"),
        L("0:30 첫 장면", W + "AAAAAAAAAA1&t=30s"),
        L("30초 요리 게시자: 나 10분 5초 조회수 5회", W + "BBBBBBBBBB2"), T("30초 요리"), L("나", "https://www.youtube.com/channel/UC1"),
        L("살 물건 5분 1초", W + "CCCCCCCCCC3"), T("살 물건"), L("가게", "https://www.youtube.com/@shop"), T("스폰서"),
        L("지금 방송", W + "DDDDDDDDDD4"), T("지금 방송"), T("실시간"), L("방송국", "https://www.youtube.com/@live"),
        L("짧은 것 10초", "https://www.youtube.com/shorts/EEEEEEEEEE5"),
        L("줄\n1. 바꾸기", W + "FFFFFFFFFF6"), T("1:00:00"), L("다", "https://www.youtube.com/@c"),
    };
    const auto all = videos(page);
    CHECK(all.size() == 5);
    if (all.size() == 5) {
        CHECK(all[0].title == "가짜 노래" && all[0].channel == "가짜 채널" && all[0].sec == 253 && !all[0].ad);
        CHECK(all[1].title == "30초 요리" && all[1].sec == 605 && all[1].channel == "나");
        CHECK(all[2].ad && all[2].sec == 301);
        CHECK(all[3].sec == 0);
        CHECK(all[4].title == "줄 1. 바꾸기" && all[4].sec == 3600);
    }
    CHECK(videos({}).empty());

    // 거르기
    CHECK(pickable(all, {}).size() == 3);
    CHECK(pickable(all, {600, 700, ""}).size() == 1 && pickable(all, {600, 700, ""})[0].id == "BBBBBBBBBB2");
    CHECK(pickable(all, {0, 0, "없는 곳|가짜"}).size() == 1);
    CHECK(pickable(all, {0, 100, ""}).empty());
    CHECK(pickable(std::vector<Video>(20, all[0]), {}).size() == 8);

    // 모델에 주는 글과 답: 번호 하나만 받는다
    const std::string in = pickInput("노래\n틀어 줘", pickable(all, {}));
    CHECK(in == "부탁: 노래 틀어 줘\n후보:\n1. 가짜 노래 | 가짜 채널 | 4:13\n2. 30초 요리 | 나 | 10:05\n3. 줄 1. 바꾸기 | 다 | 1:00:00\n");
    CHECK(in.find("AAAAAAAAAA1") == std::string::npos && in.find("http") == std::string::npos);
    CHECK(choice("2", 3) == 2 && choice(" 0\n", 3) == 0);
    for (const char* r : {"", "4", "9", "-1", "2번", "1 2", "1. 가짜", "02", "둘", "답: 1", "https://www.youtube.com/watch?v=AAAAAAAAAA1"}) CHECK(choice(r, 3) == -1);

    // 재생 판정: 열린 영상, 세션의 제목·길이, 우리 브라우저의 소리가 모두 맞아야 한다
    const Video v = all[0]; const Beat good{W + "AAAAAAAAAA1", "가짜 노래", true, 254, 0.1f};
    std::vector<Beat> ok(10, good); CHECK(!playFault(ok, v));
    auto broken = [&](auto change, int from = 9) { auto b = ok; for (size_t i = static_cast<size_t>(from); i < b.size(); ++i) change(b[i]); return playFault(b, v) != nullptr; };
    CHECK(broken([](Beat& b) { b.playing = false; }));
    CHECK(broken([](Beat& b) { b.url = W + "BBBBBBBBBB2"; }));
    CHECK(broken([](Beat& b) { b.title = "다른 앱의 노래"; }));
    CHECK(broken([](Beat& b) { b.title = ""; }));
    CHECK(broken([](Beat& b) { b.endSec = 15; }));   // 광고
    CHECK(broken([](Beat& b) { b.endSec = 0; }));    // 길이를 모르면 성공이 아니다
    CHECK(broken([](Beat& b) { b.sound = 0; }, 2));  // 소리가 두 번만 잡힘
    CHECK(playFault(std::vector<Beat>(9, good), v));

    // 누를 수 있는 것은 재생 단추뿐이다
    for (const char* n : {"재생", "재생(k)", "재생 (k)", "Play", "Play (k)", "재생 키보드 단축키 k"}) CHECK(playButton(n));
    for (const char* n : {"재생목록", "재생목록에 저장", "모두 재생", "Play all", "Playlist", "다음 (SHIFT+n)", "광고 건너뛰기", "구독", "로그인", "일시중지(k)", ""}) CHECK(!playButton(n));
    CHECK(blocked("https://consent.youtube.com/m?x", {}) && blocked("https://accounts.google.com/x", {}) && blocked("", {T("로그인하여 봇이 아님을 확인하세요")}) && blocked("", {{Kind::Button, "모두 수락", ""}}));
    CHECK(!blocked("https://www.youtube.com/", {L("로그인", "https://accounts.google.com/")}));

    // 커밋한 부탁 목록: Chrome 5, Edge 5, 맞춰 보는 검색어와 겹치지 않는다
    auto load = [](const char* f) { std::ifstream in2(std::string(PROTO_DIR) + "/" + f, std::ios::binary); std::string bad; auto a = asks({std::istreambuf_iterator<char>(in2), {}}, bad); if (!bad.empty()) { std::printf("%s: %s\n", f, bad.c_str()); ++failures; } return a; };
    const auto test = load("requests.tsv"), calib = load("calib.tsv");
    CHECK(test.size() == 10 && std::count_if(test.begin(), test.end(), [](const Ask& a) { return a.browser == "chrome"; }) == 5);
    CHECK(!calib.empty());
    std::set<std::string> queries; for (const Ask& a : test) queries.insert(a.query);
    CHECK(queries.size() == 10);
    for (const Ask& a : calib) CHECK(!queries.count(a.query));
    const Ask song = test[0];
    CHECK(right(song, {"AAAAAAAAAA1", "[MV] IU(아이유) _ Through the Night(밤편지)", "1theK", 260, false}));
    CHECK(!right(song, {"AAAAAAAAAA1", "아이유 밤편지 커버", "누구", 260, false}) && !right(song, {"AAAAAAAAAA1", "아이유 좋은 날", "1theK", 260, false}));
    CHECK(!right(song, {"AAAAAAAAAA1", "아이유 밤편지", "1theK", 260, true}));

    if (failures) { std::printf("%d failure(s)\n", failures); return 1; }
    std::puts("youtube_proto_tests ok"); return 0;
}
