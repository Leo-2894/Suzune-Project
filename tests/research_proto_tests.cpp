// 조사 문서 시제품(Issue #142 순서 0, 4-4)의 앱 검사. 지어낸 글만 쓰고 모델·웹은 부르지 않는다.
#include <cstdio>
#include "../tools/research-proto/research.hpp"

static int failures = 0;
#define CHECK(c) do { if (!(c)) { std::printf("FAIL research_proto_tests.cpp:%d %s\n", __LINE__, #c); ++failures; } } while (0)
static void same(int line, const std::string& got, const std::string& want) {
    if (got != want) { std::printf("FAIL research_proto_tests.cpp:%d\n  got  %s\n  want %s\n", line, got.c_str(), want.c_str()); ++failures; }
}
#define SAME(got, want) same(__LINE__, got, want)

static void citations() {
    using research::checkUnit;
    // 있는 번호는 그대로 두고 번호를 모은다
    research::Unit u = checkUnit("파이썬은 1991년에 나왔다 [1] [3].", 3);
    SAME(u.text, "파이썬은 1991년에 나왔다 [1] [3].");
    CHECK(u.sourced && u.refs == std::vector<int>({1, 3}) && u.dropped == 0);
    // 없는 번호는 지운다. 다른 번호가 남으면 출처가 있는 것이다
    u = checkUnit("러스트는 2015년에 1.0이 나왔다 [2] [9].", 3);
    SAME(u.text, "러스트는 2015년에 1.0이 나왔다 [2].");
    CHECK(u.sourced && u.refs == std::vector<int>({2}) && u.dropped == 1);
    // 번호가 모두 없는 번호면 지우고 "출처 확인 안 됨"을 붙인다
    u = checkUnit("화성 위성은 셋이다 [7].", 3);
    SAME(u.text, "화성 위성은 셋이다. (출처 확인 안 됨)");
    CHECK(!u.sourced && u.refs.empty() && u.dropped == 1);
    // 번호가 아예 없어도 붙인다. [0]은 없는 번호다. 쉼표로 묶은 번호는 하나씩 나눠 본다
    SAME(checkUnit("금성은 뜨겁다", 3).text, "금성은 뜨겁다 (출처 확인 안 됨)");
    u = checkUnit("값 [0] [1, 2]", 3);
    SAME(u.text, "값 [1] [2]"); CHECK(u.dropped == 1 && u.refs == std::vector<int>({1, 2}));
    u = checkUnit("값 [4, 0]", 3);
    SAME(u.text, "값 (출처 확인 안 됨)"); CHECK(u.dropped == 2);
    // 번호처럼 보이지 않는 대괄호는 건드리지 않는다
    SAME(checkUnit("배열 [a] 표기 [1]", 3).text, "배열 [a] 표기 [1]");
    // 빈칸과 "못 찾음"은 "못 찾음"으로 두고 출처를 요구하지 않는다
    SAME(checkUnit("", 3).text, "못 찾음");
    u = checkUnit("못 찾음 [4]", 3);
    SAME(u.text, "못 찾음"); CHECK(!u.sourced && u.dropped == 1);
    // 같은 번호를 두 번 달면 한 번만 센다
    CHECK(checkUnit("가 [2] 나 [2]", 3).refs == std::vector<int>({2}));
}

static bool has(const std::string& s, const std::string& w) { return s.find(w) != std::string::npos; }

static void material() {
    research::Material m;
    research::addSearch(m, "파이썬 역사", "파이썬은 1991년에 나왔다 ([위키](https://a.example/py?utm_source=openai)). 귀도가 만들었다 [b.example](https://b.example/g).",
                        {"https://a.example/py?utm_source=openai", "https://b.example/g", "https://c.example/x"});
    research::addSearch(m, "러스트", "러스트 1.0은 2015년이다 ([c](https://c.example/x)). 다른 곳 [z](https://z.example/not-listed).", {"https://c.example/x", "https://d.example/r"});
    CHECK(m.urls == std::vector<std::string>({"https://a.example/py", "https://b.example/g", "https://c.example/x", "https://d.example/r"}));
    const std::string t = research::materialText(m);
    CHECK(has(t, "## 검색: 파이썬 역사\n파이썬은 1991년에 나왔다 [1]. 귀도가 만들었다 [2]."));
    CHECK(has(t, "러스트 1.0은 2015년이다 [3]. 다른 곳 z."));  // 목록에 없는 주소는 이름만
    CHECK(has(t, "[4] https://d.example/r\n"));
    CHECK(!has(t, "utm_source"));
}

static void replies() {
    CHECK(research::parseQueries("검색어: 파이썬 역사\n잡담\n검색어: \"Rust 1.0 출시\"\n검색어: 셋째") == std::vector<std::string>({"파이썬 역사", "Rust 1.0 출시"}));
    CHECK(research::parseQueries("그냥 글").empty());
    CHECK(research::sentences("주경은 6.5m다 [1]. 발사는 2021년이다. [2] 끝!") == std::vector<std::string>({"주경은 6.5m다 [1].", "발사는 2021년이다. [2]", "끝!"}));

    // 표: 없는 번호 지움, 빈칸 "못 찾음", 출처 없는 칸 표시, 모자란 칸 채움
    research::Doc d = research::parseDoc("제목: 세 언어\n열: 언어 | 나온 해 | 만든 사람\n행: Python [1] | 1991 [1] [7] | 귀도\n행: Rust [2] | 못 찾음\n요약: 셋 다 쓰인다 [2]. 근거 없음.", true, 3);
    CHECK(d.error.empty()); CHECK(d.rows.size() == 2 && d.dropped == 1);
    SAME(d.rows[0][1].text, "1991 [1]");
    SAME(d.rows[0][2].text, "귀도 (출처 확인 안 됨)");
    SAME(d.rows[1][2].text, "못 찾음");
    SAME(d.paras[0][1].text, "근거 없음. (출처 확인 안 됨)");
    CHECK(has(research::parseDoc("제목: x\n열: a | b\n행: 1 | 2 | 3", true, 1).error, "많다"));
    CHECK(!research::parseDoc("열: a | b\n행: 1 | 2", true, 1).error.empty());
    CHECK(!research::parseDoc("제목: x\n열: a | b\n행: 1|2\n행: 1|2\n행: 1|2\n행: 1|2\n행: 1|2\n행: 1|2", true, 1).error.empty());
    CHECK(!research::parseDoc("제목: x\n아무 말", false, 1).error.empty());

    // 처음 쓰인 차례로 다시 매기고 쓰이지 않은 출처는 뺀다
    research::Doc g = research::parseDoc("제목: 망원경\n문단: 주경은 6.5m다 [3]. 거울은 18개다 [1] [3].", false, 3);
    research::renumber(g, {"https://one.example", "https://two.example", "https://three.example"});
    SAME(g.paras[0][0].text, "주경은 6.5m다 [1].");
    SAME(g.paras[0][1].text, "거울은 18개다 [2] [1].");
    CHECK(g.urls == std::vector<std::string>({"https://three.example", "https://one.example"}));
}

static void page() {
    research::Doc d = research::parseDoc("제목: <b>비교</b>\n열: 이름 | 값\n행: <script>alert(1)</script> [1] | <img src=x> [1]\n요약: 끝 [1].", true, 1);
    research::renumber(d, {"https://ok.example/a?b=1&c=2"});
    const std::string h = research::html(d, "2026-12-18", {"검색 & 비교"}, [](const std::string&) { return true; });
    CHECK(!has(h, "<script") && !has(h, "<img") && has(h, "&lt;script&gt;"));
    CHECK(has(h, "Content-Security-Policy") && has(h, "default-src 'none'"));
    CHECK(has(h, "<a href=\"#s1\">[1]</a>") && has(h, "href=\"https://ok.example/a?b=1&amp;c=2\""));
    CHECK(has(h, "조사한 날: 2026-12-18") && has(h, "검색어: 검색 &amp; 비교"));
    CHECK(!has(research::html(d, "", {}, [](const std::string&) { return false; }), "href=\"https"));  // 받지 않는 주소는 글자로만
    SAME(research::fileStem("a/b:c?  "), "abc");
    SAME(research::fileStem(""), "조사");
    SAME(research::freeName("x", [](const std::string& n) { return n == "x.html" || n == "x (2).html"; }), "x (3).html");
}

static void judging() {
    const auto facts = research::parseFacts("파이썬 1991=1991 ; 거울 18개=18 ; 귀도=Guido/귀도");
    CHECK(facts.size() == 3 && facts[2].words.size() == 2);
    research::Doc d = research::parseDoc("제목: x\n문단: 파이썬은 1991년 [1]. 귀도가 만들었다. 출처는 [18]이 아니다 [1].", false, 20);
    CHECK(research::factHits(d, facts, true) == std::vector<bool>({true, false, false}));   // 번호 [18]은 낱말 18이 아니다. 귀도는 출처 없는 문장에만
    CHECK(research::factHits(d, facts, false) == std::vector<bool>({true, false, true}));
    CHECK(research::needed(8) == 7 && research::needed(5) == 4 && research::needed(7) == 6);
    research::Doc many = research::parseDoc("제목: x\n문단: a1 [1]. a2 [1]. a3 [1]. 없음. a4 [1]. a5 [1]. a6 [1]. a7 [1]. a8 [1]. a9 [1].", false, 1);
    const auto pick = research::pickForCheck(many);
    CHECK(pick.size() == 5 && pick[0].text == "a1 [1]." && pick[4].text == "a9 [1].");
}

int main() {
    citations();
    material();
    replies();
    page();
    judging();
    if (failures) { std::printf("%d failures\n", failures); return 1; }
    std::puts("research_proto_tests: ok");
    return 0;
}
