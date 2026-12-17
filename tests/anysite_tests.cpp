// 목록 읽기와 견주기(Issue #144 v5 순서 0-1). 화면은 모두 지어낸 것이다. 창, 네트워크, 모델 호출이 없다.
#include <cstdio>
#include "../tools/anysite/list.hpp"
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

int main() {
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
