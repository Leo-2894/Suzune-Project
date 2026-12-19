// 조사 문서 시제품 v2(Issue #142 4-0)의 앱 검사. 지어낸 글과 이 PC의 로컬 가짜 서버(127.0.0.1)만 쓴다. 모델·외부 웹은 부르지 않는다.
#include "../tools/research-proto/fetch.hpp"
#include <atomic>
#include <cstdio>
#include <functional>

static int failures = 0;
#define CHECK(c) do { if (!(c)) { std::printf("FAIL research_proto_tests.cpp:%d %s\n", __LINE__, #c); ++failures; } } while (0)
static void same(int line, const std::string& got, const std::string& want) {
    if (got != want) { std::printf("FAIL research_proto_tests.cpp:%d\n  got  %s\n  want %s\n", line, got.c_str(), want.c_str()); ++failures; }
}
#define SAME(got, want) same(__LINE__, got, want)

using research::Ref;
// 모델에 준 문단(지어낸 글)
static const std::map<Ref, std::string> kGiven = {
    {{1, 1}, "Python was first released in 1991 by Guido van Rossum."},
    {{1, 2}, "It uses reference counting and a cycle-detecting garbage collector."},
    {{2, 1}, "The primary mirror is 6.5 m wide and made of 18 hexagonal segments."},
    {{2, 2}, "Mercury orbits the Sun every 88 days; Venus takes 224.7 days."},
    {{3, 1}, "웹 망원경은 2021년 12월 25일 아리안 5 로켓으로 발사됐다. ESA가 참여했다."},
    {{4, 1}, "ESA joined the mission in 1991 as a partner."},
    {{3, 4}, "성인은 일주일에 150~300분의 중강도 활동을 권한다. 75분 이상의 고강도 활동도 된다."},
};
static research::Doc essay(const std::string& reply) {
    research::Doc d = research::parseDoc(reply, false, kGiven);
    research::verify(d, kGiven);
    return d;
}
static const research::Unit& at(const research::Doc& d, size_t line, size_t i) { return d.paras.at(line).at(i); }
static std::string refs(const research::Unit& u) { std::string s; for (const Ref& r : u.refs) s += "[" + std::to_string(r.first) + "-" + std::to_string(r.second) + "]"; return s; }

// 확인 질문: 단 번호의 문단에 문장의 숫자·연도·로마자 낱말이 하나라도 없으면 빠짐없이 "출처 확인 안 됨"
static void numberedChecks() {
    // 모두 있으면 출처가 남는다. 대소문자와 단위 띄어쓰기는 가리지 않는다
    CHECK(at(essay("제목: t\n문단: 파이썬은 1991년 guido가 만들었다 [1-1]."), 0, 0).sourced);
    CHECK(at(essay("제목: t\n문단: 주경은 6.5m다 [2-1]."), 0, 0).sourced);
    // 숫자가 없다(88 대신 87)
    research::Unit u = at(essay("제목: t\n문단: 수성의 공전 주기는 87일이다 [2-2]."), 0, 0);
    CHECK(!u.sourced && u.mismatch && u.refs.empty());
    SAME(research::unitText(u), "수성의 공전 주기는 87일이다. (출처 확인 안 됨)");
    // 연도가 없다
    CHECK(!at(essay("제목: t\n문단: 파이썬은 1989년에 시작됐다 [1-1]."), 0, 0).sourced);
    // 로마자 낱말이 없다(Rossum 은 있지만 Java 가 없다)
    CHECK(!at(essay("제목: t\n문단: Rossum은 Java도 만들었다 [1-1]."), 0, 0).sourced);
    // 하나만 빠져도: 18은 있고 7은 없다
    CHECK(!at(essay("제목: t\n문단: 거울은 18개이고 7개가 더 있다 [2-1]."), 0, 0).sourced);
    // 숫자는 통째로 맞아야 한다: 8은 88의 일부, 1.5는 6.5의 일부가 아니다. 단위가 다르면(6.5kg) 아니다
    CHECK(!at(essay("제목: t\n문단: 8일 걸린다 [2-2]."), 0, 0).sourced);
    CHECK(!at(essay("제목: t\n문단: 지름은 1.5m다 [2-1]."), 0, 0).sourced);
    CHECK(!at(essay("제목: t\n문단: 무게는 6.5kg이다 [2-1]."), 0, 0).sourced);
    // 낱말도 통째로: Rossu 는 Rossum 이 아니다
    CHECK(!at(essay("제목: t\n문단: Rossu가 만들었다 [1-1]."), 0, 0).sourced);
    // 다른 문단에 있는 숫자로는 안 된다(88은 [2-2]에 있지만 [2-1]을 달았다)
    CHECK(!at(essay("제목: t\n문단: 수성은 88일이다 [2-1]."), 0, 0).sourced);
    // 번호가 여럿이면 그 문단들을 합쳐서 본다
    CHECK(at(essay("제목: t\n문단: 1991년의 Python과 88일의 수성 [1-1] [2-2]."), 0, 0).sourced);
    CHECK(at(essay("제목: t\n문단: 1991년의 Python과 88일의 수성 [1-1, 2-2]."), 0, 0).sourced);
    // 한국어 문단의 숫자: 150~300분, 2021년
    CHECK(at(essay("제목: t\n문단: 중강도는 150분에서 300분이다 [3-4]."), 0, 0).sourced);
    CHECK(at(essay("제목: t\n문단: 2021년 ESA와 함께 쐈다 [3-1]."), 0, 0).sourced);
    CHECK(!at(essay("제목: t\n문단: 2022년 ESA와 함께 쐈다 [3-1]."), 0, 0).sourced);
    // 영어 달 이름은 그 달의 숫자로 본다(12월 = December, 9월 = Sept.). 하이픈으로 붙은 단위도 단위다(6.6-meter = 6.6미터)
    {
        const std::map<Ref, std::string> en = {{{1, 1}, "Webb launched on December 25, 2021. The idea came in Sept. 1989."}, {{1, 2}, "Its 6.6-meter primary mirror collects light."}};
        auto one = [&](const std::string& reply) { research::Doc x = research::parseDoc(reply, false, en); research::verify(x, en); return x.paras.at(0).at(0); };
        CHECK(one("제목: t\n문단: 2021년 12월 25일에 쐈다 [1-1].").sourced);
        CHECK(one("제목: t\n문단: 1989년 9월에 시작됐다 [1-1].").sourced);
        CHECK(!one("제목: t\n문단: 2021년 11월 25일에 쐈다 [1-1].").sourced);
        CHECK(one("제목: t\n문단: 주경은 6.6미터다 [1-2].").sourced);
        CHECK(!one("제목: t\n문단: 주경은 6.5미터다 [1-2].").sourced);
    }
    // 숫자·로마자 낱말이 없는 문장은 번호가 있으면 그대로 둔다
    CHECK(at(essay("제목: t\n문단: 쓰레기 수집기를 쓴다 [1-2]."), 0, 0).sourced);
    // 없는 번호는 지운다(페이지 9, 받지 않은 문단 1-3). 남은 번호가 없고 붙일 곳도 없으면 "출처 확인 안 됨"
    u = at(essay("제목: t\n문단: 무언가 있다 [9-1] [1-3]."), 0, 0);
    CHECK(!u.sourced && u.refs.empty() && u.dropped == 2);
    SAME(research::unitText(u), "무언가 있다. (출처 확인 안 됨)");
    // 번호 모양이 아닌 대괄호는 글로 둔다
    SAME(research::unitText(at(essay("제목: t\n문단: 배열 [a] 표기 [1-2]."), 0, 0)), "배열 [a] 표기. [1-2]");
}

// 확인 질문(v3): 숫자를 값으로 견주어도, 문단에 없는 값(다른 숫자, 반올림 표시 없는 근삿값, 다른 단위)은 하나도 맞는 것으로 보지 않는다
static void valueChecks() {
    const std::map<Ref, std::string> g = {
        {{1, 1}, "The summit stands 8,848.86 m above sea level."},
        {{1, 2}, "The tower has 2.5 million rivets and 18 000 parts."},
        {{1, 3}, "It was built for the centennial of the French Revolution."},
        {{1, 4}, "The bicentennial came in 1976. It was the 21st edition."},
        {{1, 5}, "Visitors reached 3 billion. The town has 52 thousand people."},
        {{1, 6}, "Two million people came. The first ascent was in 1953."},
        {{1, 7}, "There were 2,480,000 visitors."},
        {{1, 8}, "The Everest summit is 29,032 ft high."},
    };
    auto ok = [&](const std::string& sentence) { const std::string r = "제목: t\n문단: " + sentence; research::Doc x = research::parseDoc(r, false, g); research::verify(x, g); return x.paras.at(0).at(0).sourced; };
    // 같은 값이면 맞다: 쉼표·띄어쓰기를 빼고, thousand·million·billion·천·만·억·조를 곱해 읽는다
    CHECK(ok("리벳은 2,500,000개다 [1-2]."));
    CHECK(ok("리벳은 250만 개다 [1-2]."));
    CHECK(ok("리벳은 2.5 million개다 [1-2]."));
    CHECK(ok("부품은 18,000개다 [1-2]."));
    CHECK(ok("방문객은 30억 명이다 [1-5]."));
    CHECK(ok("인구는 5.2만 명이다 [1-5]."));
    CHECK(ok("인구는 52천 명이다 [1-5]."));
    // 정해 둔 낱말과 서수: centennial = 100, bicentennial = 200, 21st = 21
    CHECK(ok("프랑스혁명 100주년을 기념했다 [1-3]."));
    CHECK(ok("1976년이 200주년이었다 [1-4]."));
    CHECK(ok("21번째 대회였다 [1-4]."));
    // 반올림은 "약" 등이 있을 때만, 문장의 자릿수로
    CHECK(ok("높이는 8,848.86m다 [1-1]."));
    CHECK(ok("높이는 약 8,849m다 [1-1]."));
    CHECK(ok("높이는 8,849m쯤이다 [1-1]."));
    CHECK(ok("높이는 8,849m 가량이다 [1-1]."));
    CHECK(ok("높이는 8,849m 정도다 [1-1]."));
    CHECK(ok("높이는 약 8,848.9m다 [1-1]."));
    CHECK(ok("방문객은 약 2.5 million명이다 [1-7]."));  // 0.1 million 자리로 반올림하면 2.5 million
    // --- 맞지 않는 것 ---
    // 다른 숫자
    CHECK(!ok("리벳은 25만 개다 [1-2]."));
    CHECK(!ok("리벳은 2.5 billion개다 [1-2]."));
    CHECK(!ok("리벳은 2,500,001개다 [1-2]."));
    CHECK(!ok("방문객은 3억 명이다 [1-5]."));
    CHECK(!ok("프랑스혁명 200주년을 기념했다 [1-3]."));
    CHECK(!ok("1976년이 100주년이었다 [1-4]."));
    CHECK(!ok("22번째 대회였다 [1-4]."));
    CHECK(!ok("1977년이었다 [1-4]."));
    // 반올림 표시가 없는 근삿값
    CHECK(!ok("높이는 8,849m다 [1-1]."));
    CHECK(!ok("높이는 8,848.9m다 [1-1]."));
    CHECK(!ok("요약하면 높이는 8,849m다 [1-1]."));   // "요약"의 "약"은 반올림 표시가 아니다
    CHECK(!ok("방문객은 2.5 million명이다 [1-7]."));
    // 반올림 표시가 있어도 문장의 자릿수로 반올림해 같아야 한다
    CHECK(!ok("높이는 약 8,850m다 [1-1]."));
    CHECK(!ok("방문객은 약 250만 명이다 [1-7]."));       // 만 자리로 반올림하면 248만
    CHECK(!ok("리벳은 약 300만 개다 [1-2]."));
    CHECK(!ok("리벳은 약 3백만 개다 [1-2]."));            // 백은 곱하는 말이 아니다
    // 다른 단위: 바꾸지 않는다
    CHECK(!ok("높이는 약 8,849피트다 [1-1]."));
    CHECK(!ok("높이는 8,848.86km다 [1-1]."));
    CHECK(!ok("높이는 29,032m다 [1-8]."));
    CHECK(ok("높이는 29,032피트다 [1-8]."));
    // 목록에 없는 낱말은 숫자로 바꾸지 않는다(two, first)
    CHECK(!ok("200만 명이 왔다 [1-6]."));
    CHECK(!ok("1번째 등정은 1953년이었다 [1-6]."));
    // 로마자 낱말은 느슨하게 하지 않는다
    CHECK(!ok("Revolution의 centenary였다 [1-3]."));
}

// 번호 없는 문장에 앱이 다는 번호는 그 문장의 숫자·낱말이 모두 든, 이 글에서 단 문단만 가리킨다
static void autoRefs() {
    // 문단 끝에만 번호를 단 경우: 앞 문장의 숫자가 그 문단에 있으면 그 번호를 붙인다
    research::Doc d = essay("제목: t\n문단: 수성은 88일이다. 금성은 224.7일이다 [2-2].");
    CHECK(at(d, 0, 0).sourced && at(d, 0, 0).autoRef); SAME(refs(at(d, 0, 0)), "[2-2]");
    // 같은 줄의 다른 번호가 아니라 숫자가 든 문단을 고른다: 88은 [2-2]에만 있다
    d = essay("제목: t\n문단: 수성은 88일이다. 주경은 6.5m다 [2-1]. 금성은 224.7일이다 [2-2].");
    SAME(refs(at(d, 0, 0)), "[2-2]");
    // 숫자가 든 문단이 여럿이면 같은 줄에서 단 것을 고른다(1991은 [1-1]과 [4-1]에 다 있다)
    d = essay("제목: t\n문단: 파이썬은 1991년에 나왔다 [1-1].\n문단: 그해는 1991년이다. ESA가 함께했다 [4-1].");
    SAME(refs(at(d, 1, 0)), "[4-1]");
    // 같은 줄에 없으면 이 글의 다른 줄에서 단 문단을 본다
    d = essay("제목: t\n문단: 파이썬은 1991년에 나왔다 [1-1].\n문단: 그해는 1991년이다.");
    CHECK(at(d, 1, 0).sourced); SAME(refs(at(d, 1, 0)), "[1-1]");
    // 이 글에서 달지 않은 문단은 숫자가 있어도 붙이지 않는다([2-2]는 받았지만 아무도 달지 않았다)
    d = essay("제목: t\n문단: 파이썬은 1991년에 나왔다 [1-1]. 수성은 88일이다.");
    CHECK(!at(d, 0, 1).sourced && at(d, 0, 1).refs.empty());
    SAME(research::unitText(at(d, 0, 1)), "수성은 88일이다. (출처 확인 안 됨)");
    // 숫자 하나라도 맞는 문단이 없으면 붙이지 않는다(88은 [2-2], 1991은 [1-1]에 따로 있다)
    d = essay("제목: t\n문단: Python 1991년 [1-1]. 1991년에 88일이 걸렸다. 수성 88일 [2-2].");
    CHECK(!at(d, 0, 1).sourced);
    // 숫자·낱말이 없는 문장: 같은 줄의 번호가 하나뿐일 때만 그 번호를 붙인다
    d = essay("제목: t\n문단: 쓰레기를 모은다. 1991년에 나왔다 [1-1].");
    CHECK(at(d, 0, 0).sourced); SAME(refs(at(d, 0, 0)), "[1-1]");
    d = essay("제목: t\n문단: 쓰레기를 모은다. 1991년이다 [1-1]. 88일이다 [2-2].");
    CHECK(!at(d, 0, 0).sourced);
    d = essay("제목: t\n문단: 1991년이다 [1-1].\n문단: 쓰레기를 모은다.");
    CHECK(!at(d, 1, 0).sourced);
    // 번호를 달았는데 맞지 않은 문장은 다른 문단으로 옮겨 붙이지 않는다
    d = essay("제목: t\n문단: 수성은 88일이다 [1-1]. 금성은 224.7일이다 [2-2].");
    CHECK(!at(d, 0, 0).sourced && at(d, 0, 0).mismatch);
    // 맞지 않은 번호는 다른 문장의 자동 번호 후보도 되지 않는다
    d = essay("제목: t\n문단: 수성은 1991일이다 [2-2]. 수성은 88일이다.");
    CHECK(!at(d, 0, 1).sourced);
}

// 표: 첫 칸은 비교 대상 이름이라 검사하지 않는다. 칸마다 같은 규칙. 빈칸은 "못 찾음"
static void tables() {
    research::Doc d = research::parseDoc("제목: 비교\n열: 항목 | 처음 | 만든 사람 | 메모리\n행: Python [1-1] | 1991 [1-1] | Guido | \n요약: Python은 1991년에 나왔다 [1-1].", true, kGiven);
    research::verify(d, kGiven);
    CHECK(d.error.empty() && d.rows.size() == 1 && d.rows[0].cells.size() == 3);
    SAME(d.rows[0].label, "Python");
    CHECK(d.rows[0].cells[0].sourced);
    CHECK(d.rows[0].cells[1].sourced && d.rows[0].cells[1].autoRef);  // 같은 행의 [1-1]에 Guido 가 있다
    SAME(research::unitText(d.rows[0].cells[2]), research::kNotFound);
    CHECK(research::usable(d));
    // 칸이 열보다 많으면 형식 오류
    CHECK(!research::parseDoc("제목: x\n열: 항목 | a\n행: b | 1 [1-1] | 2 [1-1]", true, kGiven).error.empty());
}

// 모든 칸·문장이 출처 확인 안 됨이거나 못 찾음이면 문서를 만들지 않는다
static void nothingUsable() {
    CHECK(!research::usable(essay("제목: t\n문단: 수성은 87일이다 [2-2]. 1800년이다.")));
    research::Doc d = research::parseDoc("제목: 비교\n열: 항목 | a\n행: x | 못 찾음\n행: y | ", true, kGiven);
    research::verify(d, kGiven);
    CHECK(d.error.empty() && !research::usable(d));
}


// ---- 글 뽑기, 문단, 고르기, 나누기 답 ----
static void textAndParas() {
    const std::string h = "<html><head><title>T</title><script>var a='나쁜 글';</script></head><body><nav>메뉴 하나 둘 셋 넷 다섯 여섯 일곱</nav>"
        "<p>Mercury orbits the Sun every 88 days. It is the smallest planet. It has no moons at all.</p>"
        "<div>Venus &amp; Earth are similar&nbsp;in size. Venus is hotter.</div><style>p{}</style><p>짧음</p>"
        "<table><tr><td>Mars</td><td>687 days</td><td>two small moons</td></tr></table><!-- 주석 글 --></body></html>";
    const std::vector<std::string> b = research::htmlBlocks(h);
    std::string all; for (const auto& x : b) all += x + "\n";
    CHECK(all.find("나쁜 글") == std::string::npos && all.find("메뉴") == std::string::npos && all.find("주석") == std::string::npos && all.find("p{}") == std::string::npos);
    CHECK(all.find("Venus & Earth are similar in size.") != std::string::npos);
    const std::vector<std::string> ps = research::paragraphs(b);
    CHECK(ps.size() == 3);  // "짧음"은 버린다. 문장 셋인 첫 블록은 한 문단
    if (ps.size() == 3) { SAME(ps[0], "Mercury orbits the Sun every 88 days. It is the smallest planet. It has no moons at all."); SAME(ps[2], "Mars ; 687 days ; two small moons"); }
    // 문장이 많으면 4문장씩 끊는다
    CHECK(research::paragraphs({"가는 하나다. 나는 둘이다. 다는 셋이다. 라는 넷이다. 마는 다섯이다. 바는 여섯이다."}).size() == 2);
    // 숫자가 든 짧은 제목은 다음 블록 앞에 붙인다. 숫자 없는 짧은 블록은 버린다
    const std::vector<std::string> hp = research::paragraphs({"May 1995", "Brendan Eich creates the first version of it.", "Menu", "Another long enough block of text here."});
    CHECK(hp.size() == 2); if (hp.size() == 2) { SAME(hp[0], "May 1995: Brendan Eich creates the first version of it."); SAME(hp[1], "Another long enough block of text here."); }
    // 한 페이지에 몰리지 않게: 낱말 수가 같으면 다른 페이지의 문단을 먼저 고른다
    const std::vector<research::Para> spread = research::choose({{"Rust one is here.", "Rust two is here.", "Rust three is here."}, {"Rust four is here."}}, {}, {"rust"}, 40);
    CHECK(spread.size() == 2 && spread[0].page == 1 && spread[1].page == 2);
    // 고르기: 항목마다 고르게, 상한 안에서
    const std::vector<std::vector<std::string>> pages = {{"Python is old. Python is popular.", "Python is great. Python again.", "Cats are nice animals here."}, {"Rust is newer and memory safe."}};
    std::vector<research::Para> got = research::choose(pages, {"Python", "Rust"}, {"python rust 비교"}, 70);
    CHECK(got.size() == 2 && got[0].page == 1 && got[1].page == 2);  // Python 하나, Rust 하나(60글자 안)
    got = research::choose(pages, {"Python", "Rust"}, {"python rust"});
    CHECK(got.size() == 3);  // 낱말이 하나도 없는 문단(고양이)은 주지 않는다
    SAME(research::materialText({{2, 1, "Rust."}}), "[2-1] Rust.\n");
    // 나누기 답
    research::Plan p = research::parsePlan("주제: 언어 비교\n꼴: 비교표\n항목: Python | Rust\n검색어: \"python history\"\n검색어: rust history\n검색어: 셋\n검색어: 넷");
    CHECK(p.error.empty() && p.table && p.items.size() == 2 && p.queries.size() == 3);
    SAME(p.queries[0], "python history");
    CHECK(!research::parsePlan("주제: x\n꼴: 비교표\n항목: a\n검색어: a\n검색어: b").error.empty());   // 항목 하나
    CHECK(!research::parsePlan("주제: x\n꼴: 표\n검색어: a\n검색어: b").error.empty());               // 모르는 꼴
    p = research::parsePlan("주제: x\n꼴: 정리 글\n검색어: a\n검색어: b");
    CHECK(p.error.empty() && !p.table && p.items.empty());
}

// 나누기 답의 검색어(v3): 꼬리표 → 줄 단위 → 앱이 만듦(호출 0)
static void planQueries() {
    auto qs = [](const research::Plan& p) { std::string s; for (const auto& q : p.queries) s += "[" + q + "]"; return s; };
    // 꼬리표가 있으면 꼬리표만 읽는다. 한 줄에 여럿, 따옴표 벗김, 같은 것은 하나
    research::Plan p = research::parsePlan("주제: t\n꼴: 정리 글\n검색어: <검색어>light reactions</검색어> <검색어>\"캘빈 회로\"</검색어>\n<검색어>light reactions</검색어>\n검색어: 줄 검색어");
    CHECK(p.error.empty() && p.made == 0); SAME(qs(p), "[light reactions][캘빈 회로]");
    SAME(qs(research::parsePlan("주제: t\n꼴: 정리 글\n<검색어>a</검색어><검색어>b</검색어><검색어>c</검색어><검색어>d</검색어>")), "[a][b][c]");  // 3개까지
    SAME(qs(research::parsePlan("주제: t\n꼴: 정리 글\n<검색어>닫지 않음\n검색어: a\n검색어: b")), "[a][b]");  // 닫지 않은 꼬리표는 없는 것
    // 꼬리표가 없으면 줄 단위: "검색어:" 줄 아래의 머리 없는 줄도 검색어다(4-0 주제 3·4의 꼴)
    p = research::parsePlan("주제: 광합성\n꼴: 정리 글\n검색어: 식물 광합성 과정\n광합성 요인 빛\nphotosynthesis Calvin cycle");
    CHECK(p.error.empty() && p.made == 0); SAME(qs(p), "[식물 광합성 과정][광합성 요인 빛][photosynthesis Calvin cycle]");
    SAME(qs(research::parsePlan("주제: t\n꼴: 정리 글\n검색어:\n- 첫째\n2. 둘째\n\n주제: 다른 것")), "[첫째][둘째]");  // 목록 표시는 벗긴다
    SAME(qs(research::parsePlan("주제: t\n꼴: 비교표\n항목: a | b\n검색어: q1\n참고: 이건 검색어가 아님\nq2")), "[q1][t]");  // 다른 머리 줄이 오면 끝(모자란 하나는 앱이 만듦)
    // 머리 없는 줄이라도 "검색어:" 줄보다 앞이면 검색어가 아니다
    SAME(qs(research::parsePlan("주제: t\n꼴: 정리 글\n앞의 줄\n검색어: a\n검색어: b")), "[a][b]");
    // 그래도 둘보다 적으면 앱이 주제와 항목 이름으로 만든다
    p = research::parsePlan("주제: 세 산 비교\n꼴: 비교표\n항목: 에베레스트 | K2\n검색어: Everest height");
    CHECK(p.error.empty() && p.made == 1); SAME(qs(p), "[Everest height][세 산 비교]");
    p = research::parsePlan("주제: 세 산 비교\n꼴: 비교표\n항목: 에베레스트 | K2");
    CHECK(p.error.empty() && p.made == 2); SAME(qs(p), "[세 산 비교][에베레스트 K2]");
    p = research::parsePlan("주제: 광합성\n꼴: 정리 글\n검색어: 광합성");  // 주제와 같은 검색어 하나뿐인 정리 글: 만들 것이 없다
    CHECK(p.error == "검색어가 둘보다 적다");
    // 위키백과에서 읽을 이름: 비교표는 항목, 정리 글은 "이름:" 줄(없으면 주제)
    p = research::parsePlan("주제: 에펠탑의 역사\n꼴: 정리 글\n이름: 에펠탑\n검색어: a\n검색어: b");
    CHECK(research::wikiNames(p) == std::vector<std::string>{"에펠탑"});
    CHECK(research::wikiNames(research::parsePlan("주제: 광합성\n꼴: 정리 글\n검색어: a\n검색어: b")) == std::vector<std::string>{"광합성"});
    CHECK((research::wikiNames(research::parsePlan("주제: t\n꼴: 비교표\n이름: x\n항목: a | b\n검색어: a\n검색어: b")) == std::vector<std::string>{"a", "b"}));
    p = research::parsePlan("주제: " + std::string(120, 'x') + "\n꼴: 정리 글\n검색어: a");  // 만든 검색어도 100바이트 안
    CHECK(p.error.empty() && p.queries.size() == 2 && p.queries[1].size() <= 100);
}

// ---- 주소 검사 ----
static void addresses() {
    for (const char* ip : {"127.0.0.1", "127.9.9.9", "10.1.2.3", "172.16.0.1", "172.31.255.255", "192.168.1.1", "169.254.169.254", "100.100.100.200", "0.0.0.0", "224.0.0.1",
                           "255.255.255.255", "::1", "::", "fe80::1", "fc00::1", "fd12:3456::1", "ff02::1", "::ffff:127.0.0.1", "::ffff:10.0.0.1", "::127.0.0.1",
                           "64:ff9b::7f00:1", "2002:7f00:1::", "2002:c0a8:101::1", "글자"})
        if (!web::internalIp(ip)) { std::printf("FAIL 내부로 봐야 함: %s\n", ip); ++failures; }
    for (const char* ip : {"8.8.8.8", "93.184.216.34", "172.32.0.1", "192.0.0.9", "2606:4700::1111", "::ffff:8.8.8.8", "64:ff9b::808:808"})
        if (web::internalIp(ip)) { std::printf("FAIL 공개로 봐야 함: %s\n", ip); ++failures; }
    const web::Policy real;  // 제품 규칙 그대로. 이름 풀기는 이 PC 의 해석기(숫자 꼴은 네트워크에 묻지 않는다)
    for (const char* h : {"localhost", "router", "printer.local", "x.internal", "my.lan", "a.home.arpa", "127.0.0.1", "[::1]", "2130706433", "0x7f000001", "127.1", "10.0.0.1"})
        if (web::blocked(h, real).empty()) { std::printf("FAIL 막아야 함: %s\n", h); ++failures; }
    web::Policy fake; fake.resolve = [](const std::string& h) { return h == "intranet.example" ? std::vector<std::string>{"192.168.0.10"} : h == "public.example" ? std::vector<std::string>{"93.184.216.34", "10.0.0.1"} : std::vector<std::string>{}; };
    CHECK(web::blocked("intranet.example", fake) == "내부 주소");
    CHECK(web::blocked("public.example", fake) == "내부 주소");       // 하나라도 내부면 막는다
    CHECK(web::blocked("nowhere.example", fake) == "주소를 찾지 못함");
    web::Url u;
    CHECK(!web::parseUrl("http://user@127.0.0.1/", u) && !web::parseUrl("ftp://a.com/", u) && !web::parseUrl("file:///c:/x", u) && !web::parseUrl("javascript:alert(1)", u));
    CHECK(web::parseUrl("https://a.com:8443/p?q=1#f", u) && u.secure && u.host == "a.com" && u.port == 8443 && u.path == "/p?q=1");
    SAME(web::join("https://a.com/x/y?z", "b"), "https://a.com/x/b");
    SAME(web::join("https://a.com/x/y", "/c"), "https://a.com/c");
    SAME(web::join("https://a.com/x", "//b.com/d"), "https://b.com/d");
    SAME(web::join("https://a.com/x", "http://c.com/"), "http://c.com/");
    // 검색 결과에서 읽을 곳: 8곳, 사이트마다 3곳, 추적 인자 떼기
    std::vector<std::string> src;
    for (int i = 0; i < 5; ++i) src.push_back("https://www.one.com/" + std::to_string(i) + "?utm_source=openai");
    for (int i = 0; i < 9; ++i) src.push_back("https://s" + std::to_string(i) + ".org/");
    const std::vector<std::string> picked = web::pickUrls(src);
    CHECK(picked.size() == 8);
    if (picked.size() == 8) { SAME(picked[0], "https://www.one.com/0"); SAME(picked[3], "https://s0.org/"); }
    SAME(web::bareUrl("https://a.com/p?utm_source=openai&x=1#h"), "https://a.com/p?x=1");
}

static void robots() {
    CHECK(!web::robotsAllow("User-agent: *\nDisallow: /\n", "/a"));
    CHECK(web::robotsAllow("User-agent: *\nDisallow:\n", "/a"));
    CHECK(web::robotsAllow("", "/a"));
    const std::string mine = "# 주석\nUser-agent: Suzune\nDisallow: /a\n\nUser-agent: *\nDisallow: /\n";
    CHECK(web::robotsAllow(mine, "/b") && !web::robotsAllow(mine, "/a/x"));            // 스즈네 무리가 있으면 그것을 쓴다
    CHECK(!web::robotsAllow("User-agent: suzune\nDisallow: /\n", "/x"));                  // 스즈네를 막음
    CHECK(web::robotsAllow("User-agent: other\nDisallow: /\n", "/x"));                    // 다른 프로그램만 막음
    const std::string ga = "user-agent: googlebot\nuser-agent: *\ndisallow: /p\nallow: /p/ok\n";
    CHECK(!web::robotsAllow(ga, "/p/no") && web::robotsAllow(ga, "/p/ok/1"));             // 긴 규칙이 이긴다
    CHECK(!web::robotsAllow("User-agent: *\nDisallow: /*.pdf$\n", "/x/y.pdf") && web::robotsAllow("User-agent: *\nDisallow: /*.pdf$\n", "/x/y.pdf?v"));
    CHECK(!web::robotsAllow("User-agent: *\nDisallow: /*/private\n", "/a/private/b"));
}

// ---- 가짜 서버(127.0.0.1) ----
struct Fake {
    struct Resp { std::string text; int delayMs = 0; };
    SOCKET l = INVALID_SOCKET; unsigned short port = 0; std::atomic<bool> stop{false}; std::mutex m; std::vector<std::string> reqs; std::thread th; std::vector<std::thread> ws;
    std::function<Resp(const std::string& path)> route;
    explicit Fake(std::function<Resp(const std::string&)> r) : route(std::move(r)) {
        WSADATA w{}; WSAStartup(MAKEWORD(2, 2), &w);
        l = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
        sockaddr_in a{}; a.sin_family = AF_INET; a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        bind(l, reinterpret_cast<sockaddr*>(&a), sizeof a); listen(l, 16);
        int n = sizeof a; getsockname(l, reinterpret_cast<sockaddr*>(&a), &n); port = ntohs(a.sin_port);
        th = std::thread([this] {
            while (!stop) {
                fd_set fds; FD_ZERO(&fds); FD_SET(l, &fds); timeval tv{0, 50000};
                if (select(0, &fds, nullptr, nullptr, &tv) <= 0) continue;
                const SOCKET c = accept(l, nullptr, nullptr); if (c == INVALID_SOCKET) continue;
                ws.emplace_back([this, c] { serve(c); });
            }
        });
    }
    void serve(SOCKET c) {
        char buf[4096]; DWORD to = 2000; setsockopt(c, SOL_SOCKET, SO_RCVTIMEO, reinterpret_cast<char*>(&to), sizeof to);
        std::string req;
        while (req.find("\r\n\r\n") == std::string::npos) { const int g = recv(c, buf, sizeof buf, 0); if (g <= 0) break; req.append(buf, static_cast<size_t>(g)); }
        { std::lock_guard<std::mutex> lk(m); reqs.push_back(req); }
        const size_t sp = req.find(' '), sp2 = sp == std::string::npos ? sp : req.find(' ', sp + 1);
        const Resp r = route(sp2 == std::string::npos ? std::string() : req.substr(sp + 1, sp2 - sp - 1));
        for (int waited = 0; waited < r.delayMs && !stop; waited += 20) Sleep(20);
        for (size_t at = 0; at < r.text.size() && !stop;) { const int k = send(c, r.text.data() + at, static_cast<int>(std::min<size_t>(r.text.size() - at, 65536)), 0); if (k <= 0) break; at += static_cast<size_t>(k); }
        shutdown(c, SD_SEND); closesocket(c);
    }
    std::string base() const { return "http://127.0.0.1:" + std::to_string(port); }
    std::vector<std::string> seen() { std::lock_guard<std::mutex> lk(m); return reqs; }
    int count(const std::string& path) { int n = 0; for (const std::string& q : seen()) n += q.rfind("GET " + path + " ", 0) == 0; return n; }
    bool asked(const std::string& path) { return count(path) > 0; }
    ~Fake() { stop = true; th.join(); for (auto& w : ws) w.join(); closesocket(l); }
};
static Fake::Resp ok(const std::string& body, const std::string& extra = "") { return {"HTTP/1.1 200 OK\r\nContent-Type: text/html\r\n" + extra + "Content-Length: " + std::to_string(body.size()) + "\r\nConnection: close\r\n\r\n" + body}; }
static Fake::Resp status(int code, const std::string& head = "") { return {"HTTP/1.1 " + std::to_string(code) + " X\r\n" + head + "Content-Length: 0\r\nConnection: close\r\n\r\n"}; }
static const std::string kPage = "<html><body><p>Mercury orbits the Sun every 88 days. It is the smallest planet in the solar system.</p></body></html>";

static void pages() {
    std::string robotsTxt = "User-agent: *\nDisallow: /private\n";
    int robotsCode = 200;
    Fake f([&](const std::string& path) -> Fake::Resp {
        if (path == "/robots.txt") return robotsCode == 200 ? ok(robotsTxt) : status(robotsCode);
        if (path == "/page") return ok(kPage);
        if (path.rfind("/hop", 0) == 0) { const int n = std::atoi(path.c_str() + 4); return n ? status(302, "Location: /hop" + std::to_string(n - 1) + "\r\n") : ok(kPage); }
        if (path == "/to-internal") return status(302, "Location: http://10.255.255.1/secret\r\n");
        if (path == "/to-name") return status(301, "Location: http://intranet.example/\r\n");
        if (path == "/cookie") return status(302, "Set-Cookie: sid=abc; Path=/\r\nLocation: /echo\r\n");
        if (path == "/echo") return ok(kPage, "Set-Cookie: two=2\r\n");
        if (path == "/slow") return {ok(kPage).text, 5000};
        if (path == "/big") return ok("<p>" + std::string(3u << 20, 'a') + "</p>");
        if (path == "/login") return status(401, "WWW-Authenticate: Basic realm=\"x\"\r\n");
        if (path == "/captcha") return ok("<html><body><p>Please verify you are human before you continue to this site.</p><div class=\"g-recaptcha\"></div></body></html>");
        if (path == "/password") return ok("<html><body><p>Sign in to read the whole article on this website.</p><input type=\"password\" name=\"p\"></body></html>");
        if (path == "/pdf") return ok("%PDF-1.4 깨진 파일");
        if (path == "/euckr") {
            const std::wstring w = L"<html><head><meta charset=\"euc-kr\"></head><body><p>수성의 공전 주기는 88일이다. 가장 작은 행성이다.</p></body></html>";
            const int n = WideCharToMultiByte(949, 0, w.c_str(), -1, nullptr, 0, nullptr, nullptr); std::string b(static_cast<size_t>(n - 1), '\0');
            WideCharToMultiByte(949, 0, w.c_str(), -1, b.data(), n, nullptr, nullptr); return ok(b);
        }
        return status(404);
    });
    web::Policy p;  // 가짜 서버(127.0.0.1)만 내부가 아닌 것으로 본다. 나머지는 제품 규칙 그대로
    p.internal = [](const std::string& ip) { return ip != "127.0.0.1" && web::internalIp(ip); };
    p.resolve = [](const std::string& h) { return h == "intranet.example" ? std::vector<std::string>{"192.168.0.10"} : web::resolveAll(h); };
    const auto later = web::Clock::now() + std::chrono::minutes(3);
    auto get = [&](const std::string& path) { web::Robots r; return web::read(f.base() + path, p, later, r); };

    web::Page g = get("/page");
    CHECK(g.why.empty() && g.paras.size() == 1);
    // 명세의 상한 그대로
    const web::Policy real;
    CHECK(real.pageMs == 10000 && real.maxBytes == (2u << 20) && real.maxHops == 3);
    // 넘겨주기 3번까지 따라간다. 4번째는 하지 않는다
    CHECK(get("/hop3").why.empty());
    g = get("/hop4");
    SAME(g.why, "넘겨주기 3번 넘음"); CHECK(f.count("/hop1") == 2 && f.count("/hop0") == 1);  // /hop0 은 앞의 /hop3 때 한 번뿐
    // 넘겨주기마다 다시 검사한다: 내부 주소로 넘기면 막는다(연결하기 전에)
    SAME(get("/to-internal").why, "내부 주소");
    SAME(get("/to-name").why, "내부 주소");
    // 쿠키를 다음 요청에 싣지 않는다
    CHECK(get("/cookie").why.empty());
    for (const std::string& q : f.seen()) if (research::lowerAscii(q).find("\r\ncookie:") != std::string::npos) { std::puts("FAIL 쿠키를 보냈다"); ++failures; }
    // 인증 정보를 보내지 않는다
    for (const std::string& q : f.seen()) if (research::lowerAscii(q).find("\r\nauthorization:") != std::string::npos) { std::puts("FAIL 인증 정보를 보냈다"); ++failures; }
    // robots.txt 가 막으면 그 페이지를 받지 않는다
    SAME(get("/private/x").why, "robots.txt가 막음"); CHECK(!f.asked("/private/x"));
    robotsTxt = "User-agent: suzune\nDisallow: /\n";
    SAME(get("/page").why, "robots.txt가 막음");
    robotsCode = 404; CHECK(get("/page").why.empty());                 // 없으면 읽는다
    robotsCode = 503; SAME(get("/page").why, "robots.txt가 막음");    // 받지 못하면 다 막힌 것으로 본다(RFC 9309)
    robotsCode = 404;
    // 페이지 하나의 시간 상한(시험에서는 1초로 줄여 잰다)
    web::Policy quick = p; quick.pageMs = 1000;
    { web::Robots r; const auto t0 = web::Clock::now(); g = web::read(f.base() + "/slow", quick, later, r);
      const auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(web::Clock::now() - t0).count();
      SAME(g.why, "시간 초과"); CHECK(ms >= 900 && ms < 2000); }
    // 2MB 상한
    SAME(get("/big").why, "비었거나 2MB 넘음");
    // 로그인·로봇 확인 페이지
    SAME(get("/login").why, "로그인이 필요함");
    SAME(get("/captcha").why, "로봇 확인");
    // 스크립트 설정에만 captcha 가 든 짧은 글(위키백과의 모든 페이지)은 로봇 확인이 아니다. Cloudflare 확인 표시(cf-chl)는 스크립트 안이어도 본다
    CHECK(web::wall(200, "<html><head><script>RLCONF={\"wgConfirmEditHCaptchaSiteKey\":\"x\"};</script></head><body><p>K2 is a mountain.</p></body></html>", 20).empty());
    CHECK(web::wall(200, "<html><head><script>window._cf_chl_opt={};</script></head><body><p>Just a moment.</p></body></html>", 20) == "로봇 확인");
    SAME(get("/password").why, "로그인이 필요함");
    SAME(get("/pdf").why, "PDF를 못 읽음");
    // 글자 코드
    g = get("/euckr");
    CHECK(g.why.empty() && !g.paras.empty() && g.paras[0].find("88일") != std::string::npos);
    // 전체 마감: 페이지 상한(10초)이 남아도 4-4 마감에서 모두 멈춘다
    { const auto t0 = web::Clock::now();
      const std::vector<web::Page> all = web::readAll({f.base() + "/slow", f.base() + "/slow?2", f.base() + "/slow?3", f.base() + "/page"}, p, t0 + std::chrono::milliseconds(1200));
      const auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(web::Clock::now() - t0).count();
      CHECK(ms < 2200 && all.size() == 4 && all[0].why == "시간 초과" && all[3].why.empty()); }
}

// 확인 질문(v4): 위키백과는 /wiki/<이름> 글 페이지만 읽고, 이름이 다른 글, 동음이의 안내 페이지, robots 가 막은 주소는 쓰지 않는다
static std::string wikiHtml(const std::string& title, const std::string& body, const std::string& enHref = "", bool disambig = false) {
    std::string h = "<html><head><title>" + title + " - 위키백과, 우리 모두의 백과사전</title></head><body>";
    if (disambig) h += "<div id=\"disambigbox\" class=\"dmbox\"></div>";
    h += "<h2>개요<span class=\"mw-editsection\"><span class=\"mw-editsection-bracket\">[</span><a href=\"/w/index.php?action=edit\">편집</a><span class=\"mw-editsection-bracket\">]</span></span></h2>";
    h += "<p>" + body + "</p>";
    if (!enHref.empty()) h += "<nav><ul><li><a href=\"" + enHref + "\" title=\"x – 영어\" lang=\"en\" hreflang=\"en\" class=\"interlanguage-link-target\">English</a></li></ul></nav>";
    h += "<ul><li><a href=\"https://en.wikiquote.org/wiki/X\" hreflang=\"en\">quote</a></li></ul></body></html>";
    return h;
}
static void wikiPages() {
    // 순수 함수
    SAME(web::wikiPath("에펠 탑"), "/wiki/%EC%97%90%ED%8E%A0_%ED%83%91");
    SAME(web::wikiPath("K2 (산)"), "/wiki/K2_%28%EC%82%B0%29");
    SAME(web::wikiTitle(wikiHtml("에베레스트산", "x")), "에베레스트산");
    SAME(web::wikiTitle("<title>Mount Everest - Wikipedia</title>"), "Mount Everest");
    CHECK(web::nameMatch("에베레스트산", "에베레스트") && web::nameMatch("K2 (산)", "k2") && web::nameMatch("Wi-Fi 6", "wi-fi 6"));
    CHECK(!web::nameMatch("IEEE 802.11ax", "Wi-Fi 6") && !web::nameMatch("에베레스", "에베레스트") && !web::nameMatch("", "a"));
    CHECK(web::wikiDisambig(wikiHtml("수성 (동음이의)", "x", "", true)));
    CHECK(web::wikiDisambig("<script>RLCONF={\"wgCategories\":[\"모든 동음이의어 문서\",\"동음이의어 문서\"]}</script>"));
    CHECK(!web::wikiDisambig(wikiHtml("에펠탑", "탑이다.")));
    SAME(research::stripWikiMarks("높이는 330m다.[1][주 2][a] 편집 [편집] 끝[note 3]"), "높이는 330m다. 편집 끝");
    SAME(research::stripWikiMarks("배열 [x, y]와 [1-2]는 그대로"), "배열 [x, y]와 [1-2]는 그대로");

    std::string EN;  // 영어판 링크에 넣을 가짜 서버 주소(서버를 연 뒤 정한다)
    Fake f([&](const std::string& path) -> Fake::Resp {
        if (path == "/robots.txt") return ok("User-agent: *\nDisallow: /w/\nDisallow: /api/\nDisallow: /ko/wiki/Blocked\n");
        if (path == "/ko/wiki/Everest") return ok(wikiHtml("Everest Mountain", "The Everest summit is 8,848.86 m high.[1] It was first climbed in 1953.[2]", EN + "/wiki/Mount_Everest"));
        if (path == "/en/wiki/Mount_Everest") return ok(wikiHtml("Mount Everest", "Mount Everest is Earth's highest mountain above sea level.[3]"));
        if (path == "/ko/wiki/Other") return ok(wikiHtml("Something else", "A different article with a long body text."));
        if (path == "/ko/wiki/Mercury") return ok(wikiHtml("Mercury", "Mercury may mean a planet or an element.", "", true));
        if (path == "/ko/wiki/Twin") return ok(wikiHtml("Twin peaks", "Twin is a mountain pair in a far land.", EN + "/wiki/Twin_dab"));
        if (path == "/en/wiki/Twin_dab") return ok(wikiHtml("Twin", "Twin may refer to many things.", "", true));
        if (path == "/ko/wiki/Foreign") return ok(wikiHtml("Foreign land", "Foreign land is far away from here.", "http://evil.example/wiki/X"));
        if (path == "/ko/wiki/Blocked") return ok(wikiHtml("Blocked", "Should never be read."));
        if (path.rfind("/ko/wiki/Ok", 0) == 0) return ok(wikiHtml(path.substr(9) + " page", "Plain article text for testing here.", EN + "/wiki/" + path.substr(9) + "_en"));
        if (path.rfind("/en/wiki/Ok", 0) == 0) return ok(wikiHtml(path.substr(9), "English article text for testing here."));
        return status(404);
    });
    web::Policy p;
    p.internal = [](const std::string& ip) { return ip != "127.0.0.1" && web::internalIp(ip); };
    web::Wiki w; w.ko = f.base() + "/ko"; w.en = f.base() + "/en"; EN = w.en;
    const auto later = web::Clock::now() + std::chrono::minutes(3);
    const web::WikiResult r = web::readWiki({"Everest", "Other", "Mercury", "Missing", "Blocked"}, p, later, w), r2 = web::readWiki({"Twin", "Foreign", " ", "Twin"}, p, later, w);
    auto why = [&](const std::string& url) { for (const auto* x : {&r, &r2}) for (const auto& [u, y] : x->skipped) if (u == url) return y; return std::string("(없음)"); };
    std::string got; for (const auto* x : {&r, &r2}) { for (const auto& pg : x->pages) got += pg.url.substr(f.base().size()) + " "; got += "| "; }
    SAME(got, "/ko/wiki/Everest /en/wiki/Mount_Everest | /ko/wiki/Twin /ko/wiki/Foreign | ");
    SAME(why(w.ko + "/wiki/Other"), "이름이 다른 글");
    SAME(why(w.ko + "/wiki/Mercury"), "동음이의 안내 페이지");
    SAME(why(w.ko + "/wiki/Missing"), "글이 없음");
    SAME(why(w.ko + "/wiki/Blocked"), "robots.txt가 막음");
    SAME(why(w.en + "/wiki/Twin_dab"), "동음이의 안내 페이지");
    SAME(why(w.ko + "/wiki/Foreign"), "영어판 링크 없음");  // 다른 사이트의 영어판 링크는 따라가지 않는다
    SAME(why(w.ko + "/wiki/Other"), "이름이 다른 글");
    CHECK(!f.asked("/ko/wiki/Blocked") && f.asked("/en/wiki/Twin_dab") && !f.asked("/en/wiki/X"));
    for (const std::string& q : f.seen()) CHECK(q.rfind("GET /w/", 0) != 0 && q.rfind("GET /api/", 0) != 0);  // API·검색은 부르지 않는다
    // 문단에서 각주 번호와 [편집]을 뺀다
    CHECK(!r.pages.empty() && !r.pages[0].paras.empty());
    if (!r.pages.empty() && !r.pages[0].paras.empty()) { CHECK(r.pages[0].paras.back().find("[1]") == std::string::npos); CHECK(r.pages[0].paras[0].find("편집") == std::string::npos); }
    // 항목당 2편(한국어판·영어판), 모두 10편까지
    const web::WikiResult many = web::readWiki({"Ok1", "Ok2", "Ok3", "Ok4", "Ok5", "Ok6"}, p, later, w);
    SAME(std::to_string(many.pages.size()), "10");
    CHECK(!f.asked("/ko/wiki/Ok6"));  // 여섯째 항목은 읽지 않는다(항목 5개까지)
    // 전체 마감을 넘기지 않는다
    const web::WikiResult late = web::readWiki({"Everest"}, p, web::Clock::now(), w);
    CHECK(late.pages.empty() && !late.skipped.empty());
}

int main() {
    numberedChecks();
    valueChecks();
    autoRefs();
    tables();
    nothingUsable();
    textAndParas();
    planQueries();
    addresses();
    robots();
    pages();
    wikiPages();
    if (failures) { std::printf("%d failures\n", failures); return 1; }
    std::puts("research_proto_tests ok");
    return 0;
}
