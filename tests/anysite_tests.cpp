// 목록 읽기와 견주기(Issue #144 v5 순서 0-1). 화면은 모두 지어낸 것이다. 창, 네트워크, 모델 호출이 없다.
#include <cstdio>
#include "../tools/anysite/ask.hpp"
using namespace site;

static int bad = 0;
static void check(bool ok, const char* what) { if (!ok) { ++bad; std::printf("실패: %s\n", what); } }
static const Today kDay{2026, 12, 17, 600};  // 목요일

struct Draw {
    Page p{"https://shop.example/list", "시험", {}};
    int add(int parent, Kind k, const std::string& name = "", const std::string& url = "", const std::string& role = "") { Node n; n.parent = parent; n.kind = k; n.name = name; n.url = url; n.role = role; p.nodes.push_back(n); return static_cast<int>(p.nodes.size()) - 1; }
    int text(int parent, const std::string& s) { return add(parent, Kind::Text, s); }
    int link(int parent, const std::string& s, const std::string& path) { const int l = add(parent, Kind::Link, s, "https://shop.example" + path); text(l, s); return l; }
};
static const Cell* find(const std::vector<List>& ls, const std::string& name) { for (const List& l : ls) for (const Cell& c : l.cells) if (c.name == name) return &c; return nullptr; }
static double num(const Cell* c, What w) { const Value* v = c ? valueOf(*c, w) : nullptr; return v ? v->num : -1; }

// 0-1d(v8 §9): 0-1b ③에서 틀린 세 종류. 답은 모두 지어낸 것이다
static void askFix() {
    using ask::parse;
    const ask::Ask late = parse("종류: 최신\n사이트: 지어낸 신문\n찾을 말: 화성\n개수: 1", kDay);
    check(late.error.empty() && late.kind == "latest" && late.orderWhat == "date" && late.orderDir == "desc", "최신인데 순서가 비면 날짜 큰 것");
    const ask::Ask top = parse("종류: 최신\n사이트: 지어낸 방송\n조건: 순위 같음 2", kDay);
    check(top.kind == "latest" && top.orderWhat == "rank" && top.orderDir == "asc", "최신인데 순위를 말했으면 순위 작은 것");
    const ask::Ask keep = parse("종류: 최신\n사이트: 지어낸 신문\n순서: 조회 큰 것", kDay);
    check(keep.orderWhat == "views" && keep.orderDir == "desc", "최신에 순서를 적었으면 그대로");
    const ask::Ask lang = parse("종류: 열기\n사이트: 지어낸 백과\n찾을 말: 남산타워 영어판", kDay);
    check(lang.error.empty() && lang.query == "남산타워", "언어판은 찾을 말에서 뺌");
    check(parse("종류: 열기\n사이트: 지어낸 백과\n찾을 말: 프랑스어판 남산타워", kDay).query == "남산타워" && parse("종류: 열기\n사이트: 지어낸 백과\n찾을 말: 독일어 판 남산타워", kDay).query == "남산타워", "언어판이 앞에 있거나 띄어 써도 뺌");
    check(parse("종류: 열기\n사이트: 지어낸 백과\n찾을 말: 판교 출판 단지", kDay).query == "판교 출판 단지" && parse("종류: 열기\n사이트: 지어낸 백과\n찾을 말: 윈도우 제어판", kDay).query == "윈도우 제어판", "언어판이 아닌 '판'은 그대로");
    const ask::Ask third = parse("종류: 고르기\n사이트: 지어낸 방송\n찾을 말: 방송\n조건: 순위 같음 3\n개수: 1", kDay);
    check(third.kind == "latest" && third.orderWhat == "rank" && third.orderDir == "asc" && third.conds.size() == 1 && third.conds[0].value == 3, "'N위'는 고르기가 아니라 최신·순위, N은 조건으로 남김");
    check(parse("종류: 고르기\n사이트: 지어낸 요리\n순서: 순위 작은 것", kDay).kind == "latest", "순위 차례로 고르는 것도 최신·순위");
    const ask::Ask cheap = parse("종류: 고르기\n사이트: 지어낸 가게\n순서: 가격 작은 것\n조건: 평점 이상 4.5", kDay);
    check(cheap.kind == "pick" && cheap.orderWhat == "price", "순위가 아닌 고르기는 그대로");
    check(std::string(ask::kNote).find("어판") != std::string::npos && std::string(ask::kNote).find("N위") != std::string::npos, "안내문에 언어판과 N위를 적음");
}

// 3겹 후보(v8 §3-3, §9 0-1c): 목록이 여럿이면 찾을 말과 필요한 값이 많이 든 차례로 최대 3개. 부탁이 없으면 값이 든 칸이 많은 차례. 메뉴 자리는 뒤로, 광고만 있는 묶음은 뺀다
static Page shelf() {
    Draw d; const int main = d.add(-1, Kind::Other, "", "", "main"), side = d.add(-1, Kind::Other, "", "", "complementary");
    auto group = [&](int parent, int n, const std::string& name, const std::string& value, const std::string& unit, bool ad) {
        const int g = d.add(parent, Kind::Other);
        for (int i = 0; i < n; ++i) { const int c = d.add(g, Kind::Item); if (ad) d.text(c, "광고"); d.link(c, name + " " + std::to_string(i + 1) + "호", "/" + std::to_string(g) + "/" + std::to_string(i)); d.text(c, value + std::to_string(i + 1) + unit); }
    };
    group(main, 8, "지어낸 의자", "9,90", "원", false);           // 상품 8칸, 가격
    group(main, 5, "지어낸 소식", "2026.12.1", "", false);       // 글 5칸, 날짜
    group(side, 9, "지어낸 추천 의자", "8,80", "원", false);       // 메뉴 자리의 상품 9칸
    group(main, 6, "지어낸 광고 의자", "7,70", "원", true);        // 모두 광고
    return d.p;
}
static void candidatePick() {
    const auto ls = readLists(shelf(), kDay);
    auto title = [&](const Candidates& c, size_t k) { return k < c.lists.size() ? ls[static_cast<size_t>(c.lists[k])].cells[0].name : std::string(); };
    const Candidates none = candidates(ls, Want{}, {});
    check(none.lists.size() == 3 && title(none, 0) == "지어낸 의자 1호" && title(none, 1) == "지어낸 소식 1호" && title(none, 2) == "지어낸 추천 의자 1호", "부탁이 없으면 본문의 값이 든 목록부터, 메뉴 자리는 뒤, 광고만 있는 묶음은 뺌");
    Want late; late.sort = What::Date; late.big = true;
    const Candidates news = candidates(ls, late, {"소식"});
    check(!news.lists.empty() && title(news, 0) == "지어낸 소식 1호", "찾을 말과 필요한 값이 든 목록이 먼저");
    Want cheap; cheap.sort = What::Price;
    const Candidates chair = candidates(ls, cheap, {"의자"});
    check(chair.lists.size() == 2 && title(chair, 0) == "지어낸 의자 1호" && title(chair, 1) == "지어낸 추천 의자 1호", "필요한 값이 절반도 없는 목록은 후보가 아님");
    check(candidates({}, Want{}, {}).lists.empty() && !candidates({}, Want{}, {}).unsure, "목록이 없으면 후보도 없음");
    Draw d; for (int g = 0; g < 5; ++g) { const int box = d.add(-1, Kind::Other); for (int i = 0; i < 4; ++i) { const int c = d.add(box, Kind::Item); d.link(c, "지어낸 묶음" + std::to_string(g) + " 물건 " + std::to_string(i), "/b/" + std::to_string(g * 10 + i)); d.text(c, "1,00" + std::to_string(i) + "원"); } }
    const auto same = readLists(d.p, kDay); const Candidates tie = candidates(same, Want{}, {});
    check(same.size() == 5 && tie.lists.size() == 3 && tie.unsure, "넷째가 셋째와 비슷하면 앱이 차례를 정하지 못함(모델이 고를 자리)");
}

// 부탁 나누기(§3-1의 1): 모델의 답을 칸으로 읽고, 날짜·수는 앱이 계산한다. 꼴이 틀리면 실행하지 않는다
static void askSplit() {
    const ask::Ask a = ask::parse("종류: 고르기\n사이트: 다나와\n찾을 말: 무선 마우스\n조건: 가격 이하 3만 원\n순서: 가격 작은 것\n개수: 3개\n빼기: 유선 | 패드\n설명: 무시한다", kDay);
    check(ask::json(a) == "{\"error\":\"\",\"kind\":\"pick\",\"site\":\"다나와\",\"query\":\"무선 마우스\",\"tell\":\"\",\"conds\":[{\"what\":\"price\",\"op\":\"<=\",\"text\":\"3만 원\",\"value\":30000}],"
        "\"order\":{\"what\":\"price\",\"dir\":\"asc\"},\"count\":3,\"must\":[],\"not\":[\"유선\",\"패드\"]}", "나누기: 고르기 칸 전체");
    const ask::Ask b = ask::parse("- 종류: 알려주기\n- 사이트: 구석구석\n- 찾을 말: 불국사\n- 알아낼 것: 주소", kDay);
    check(b.error.empty() && b.kind == "tell" && b.tell == "주소" && b.count == 1 && b.conds.empty(), "나누기: 알려주기, 앞의 - 를 뗀다");
    const ask::Ask c = ask::parse("종류: 틀기\n조건: 길이 이하 1시간 30분\n조건: 시청자 이상 1.2만\n순서: 시청자 큰 것", kDay);
    check(c.error.empty() && c.conds.size() == 2 && c.conds[0].value == 5400 && c.conds[1].value == 12000 && c.orderDir == "desc", "나누기: 길이·수");
    // 날짜: 2026-12-17(목)에 불렀을 때. 주는 월요일부터
    auto range = [](const std::string& w, const Today& t) { std::string f, to; return ask::dateRange(w, t, f, to) ? f + "~" + to : std::string("없음"); };
    check(range("이번 주 토요일", kDay) == "2026-12-19~2026-12-19", "날짜: 이번 주 토요일");
    check(range("토요일", kDay) == "2026-12-19~2026-12-19" && range("지난주 월요일", kDay) == "2026-12-07~2026-12-07", "날짜: 요일");
    check(range("이번 주", kDay) == "2026-12-14~2026-12-20" && range("다음 주", kDay) == "2026-12-21~2026-12-27" && range("이번 주말", kDay) == "2026-12-19~2026-12-20", "날짜: 주");
    check(range("이번 주", Today{2026, 12, 20, 0}) == "2026-12-14~2026-12-20" && range("이번 주", Today{2026, 12, 21, 0}) == "2026-12-21~2026-12-27", "날짜: 일요일은 그 주의 끝");
    check(range("오늘", kDay) == "2026-12-17~2026-12-17" && range("내일", kDay) == "2026-12-18~2026-12-18" && range("3일 전", kDay) == "2026-12-14~2026-12-14", "날짜: 하루");
    check(range("최근 7일", kDay) == "2026-12-10~2026-12-17" && range("1주 이내", kDay) == "2026-12-10~2026-12-17", "날짜: 최근");
    check(range("12월 25일", kDay) == "2026-12-25~2026-12-25" && range("2027-01-02", kDay) == "2027-01-02~2027-01-02" && range("2027년 1월 3일", kDay) == "2027-01-03~2027-01-03" && range("2027.1.4", kDay) == "2027-01-04~2027-01-04", "날짜: 적힌 날");
    check(range("이번 달", kDay) == "2026-12-01~2026-12-31" && range("다음 달", kDay) == "2027-01-01~2027-01-31" && range("지난달", Today{2027, 1, 5, 0}) == "2026-12-01~2026-12-31", "날짜: 달");
    check(range("언젠가", kDay) == "없음" && range("13월 1일", kDay) == "없음", "날짜: 모르는 말");
    const ask::Ask d = ask::parse("종류: 고르기\n조건: 날짜 같음 이번 주 토요일", kDay);
    check(d.error.empty() && d.conds[0].from == "2026-12-19" && d.conds[0].to == "2026-12-19", "나누기: 날짜 조건");
    // 꼴이 틀리면 실행하지 않는다
    for (const char* wrong : {"종류: 예약", "사이트: 다나와", "종류: 고르기\n조건: 가격 이하 싸게", "종류: 고르기\n조건: 날짜 같음 언젠가", "종류: 고르기\n조건: 무게 이하 1kg", "종류: 고르기\n조건: 가격 쯤 1만",
                            "종류: 고르기\n개수: 몇 개", "종류: 고르기\n순서: 가격 아무거나", "종류: 틀기\n조건: 길이 이하 30", ""})
        check(!ask::parse(wrong, kDay).error.empty(), wrong);
}

int main() {
    askSplit();
    askFix();
    candidatePick();
    {   // 상품: 옛 값, 배송비, 카드 값이 섞여도 지금 값을 고른다. 나뉜 글을 잇고, 광고를 알아본다
        Draw d; const int list = d.add(-1, Kind::Other, "", "", "list");
        for (int i = 0; i < 6; ++i) {
            const int c = d.add(list, Kind::Item); if (i == 5) d.text(c, "광고");
            d.link(c, "푸른 연필 세트 " + std::string(1, static_cast<char>('A' + i)), "/item/" + std::to_string(i));
            d.text(c, "정가"); d.text(c, "9,900"); d.text(c, "원"); d.text(c, std::to_string(5 - (i % 5)) + ",500"); d.text(c, "원"); d.text(c, "배송비 1,000원"); d.text(c, "카드 할인 100원"); d.text(c, "4.8"); d.text(c, "("); d.text(c, "12"); d.text(c, ")");
        }
        const auto ls = readLists(d.p, kDay); check(ls.size() == 1 && ls[0].cells.size() == 6 && ls[0].ads == 1, "상품 목록 하나, 칸 6개, 광고 1개");
        const Cell* c = find(ls, "푸른 연필 세트 B"); check(num(c, What::Price) == 4500 && num(c, What::OldPrice) == 9900 && num(c, What::Reviews) == 12 && c->url == "https://shop.example/item/1", "지금 값, 옛 값, 리뷰 수, 주소");
        Want w; w.sort = What::Price; const Picked p = arrange(ls[0], w); check(p.seen == 5 && p.cells.size() == 5 && p.cells[0]->name == "푸른 연필 세트 E" && rangeSaid(p, 3, true) == "첫 3쪽의 5개 중에서", "광고를 빼고 가장 싼 것");
        check(!inOrder(ls[0], What::Price, false) && chooseList(ls, w, {"연필"}) == 0, "차례가 아님을 알아챔");
        w.limits = {{What::Price, -1e18, 2500}}; check(arrange(ls[0], w).cells.size() == 2, "2,500원 이하");
    }
    {   // 게시판 표: 머리글로 값의 뜻을 안다. 공지 줄을 알아본다
        Draw d; const int grid = d.add(-1, Kind::Other, "", "", "grid"), head = d.add(grid, Kind::Row, "", "", "row");
        for (const char* h : {"번호", "제목", "추천", "조회", "날짜"}) d.text(d.add(head, Kind::Other, h, "", "columnheader"), h);
        const int hits[] = {50, 7, 300, 12, 8};
        for (int i = 0; i < 5; ++i) {
            const int r = d.add(grid, Kind::Row, "", "", "row"); auto cell = [&](const std::string& s) { d.text(d.add(r, Kind::Other, s, "", "gridcell"), s); };
            cell(i ? std::to_string(900 - i) : "공지"); const int t = d.add(r, Kind::Other, "", "", "gridcell"); d.link(t, "지어낸 글 " + std::to_string(i) + "번째 이야기", "/read/" + std::to_string(i)); d.text(t, "[" + std::to_string(i * 2) + "]");
            cell(std::to_string(i)); cell(std::to_string(hits[i])); cell(i < 3 ? "09:1" + std::to_string(i) : "12-1" + std::to_string(i));
        }
        const auto ls = readLists(d.p, kDay); check(ls.size() == 1 && ls[0].cells.size() == 5 && ls[0].notices == 1, "글 5줄, 공지 1줄");
        const Cell* c = find(ls, "지어낸 글 2번째 이야기"); check(num(c, What::Views) == 300 && num(c, What::Likes) == 2 && num(c, What::Comments) == 4, "조회, 추천, 댓글을 섞지 않음");
        Want w; w.sort = What::Comments; w.big = true; check(arrange(ls[0], w).cells[0]->name == "지어낸 글 4번째 이야기", "댓글이 가장 많은 글");
        w.sort = What::Date; check(arrange(ls[0], w).cells[0]->name == "지어낸 글 2번째 이야기", "시각만 있는 글이 지난 날짜보다 최근");
    }
    {   // 한 줄에 셋씩 놓인 칸, 구역 제목이 있는 묶음 셋: 구역이 아니라 안의 글을 읽는다
        Draw d;
        for (int s = 0; s < 4; ++s) { const int sec = d.add(-1, Kind::Other); d.text(d.add(sec, Kind::Heading, "구역"), "구역"); for (int r = 0; r < 2; ++r) { const int row = d.add(sec, Kind::Other); for (int i = 0; i < 3 - r; ++i) { const int c = d.add(row, Kind::Other), k = s * 10 + r * 3 + i; d.link(c, "지어낸 영상 제목 " + std::to_string(k) + "호", "/v/" + std::to_string(k)); d.text(c, "조회 " + std::to_string(k + 1) + "만 · " + std::to_string(k + 1) + "일 전"); d.text(c, "12:3" + std::to_string(i)); } } }
        const auto ls = readLists(d.p, kDay); size_t n = 0; for (const List& l : ls) n += l.cells.size(); check(n == 20, "영상 20칸을 모두 읽음");
        const Cell* c = find(ls, "지어낸 영상 제목 12호"); check(num(c, What::Views) == 130000 && num(c, What::Length) == 752 && valueOf(*c, What::Date), "한 글에 든 조회 수와 날짜, 길이");
    }
    {   // 링크도 제목도 없는 순위, 기간
        Draw d; for (int i = 0; i < 5; ++i) { const int c = d.add(-1, Kind::Item); d.text(c, std::to_string(i + 1)); d.text(c, "지어낸 공연 이름 " + std::string(1, static_cast<char>('A' + i))); d.text(c, "2026.12.1" + std::to_string(i * 2)); d.text(c, "~"); d.text(c, "2026.12.20"); }
        const auto ls = readLists(d.p, kDay); const Cell* c = find(ls, "지어낸 공연 이름 C"); check(num(c, What::Rank) == 3 && c && valueOf(*c, What::Period), "순위와 기간");
        Want w; w.limits = {*daysIn("지금 하는", kDay)}; check(!ls.empty() && arrange(ls[0], w).cells.size() == 4, "오늘이 기간에 든 것");
    }
    {   // 값이 없는 메뉴는 목록으로 내지 않는다
        Draw d; const int nav = d.add(-1, Kind::Other, "", "", "navigation"); for (int i = 0; i < 8; ++i) d.link(d.add(nav, Kind::Item), "메뉴 " + std::string(1, static_cast<char>('A' + i)), "/m/" + std::to_string(i));
        check(readLists(d.p, kDay).empty() && readLists(Page{}, kDay).empty(), "메뉴와 빈 화면");
    }
    check(wordIn("지어낸 X5070 카드 5070 OC", "5070") && !wordIn("카드 X5070Ti", "5070") && wordIn("빨간 책 장", "책장"), "낱말 맞추기");
    check(numberOf("3만 5천원") == 35000 && numberOf("1.2만") == 12000 && numberOf("₩ 12,300") == 12300 && numberOf("1.5K") == 1500, "수");
    { const double day = static_cast<double>(daysOf(2026, 12, 19) * 1440); const auto sat = daysIn("이번 주 토요일", kDay), mon = daysIn("이번 달", kDay); check(sat && sat->from == day && mon && mon->from == static_cast<double>(daysOf(2026, 12, 1) * 1440) && mon->to == static_cast<double>(daysOf(2027, 1, 1) * 1440 - 1) && !daysIn("빨간 책장", kDay), "때를 날짜로"); }
    std::printf(bad ? "실패 %d개\n" : "통과\n", bad); return bad != 0;
}
