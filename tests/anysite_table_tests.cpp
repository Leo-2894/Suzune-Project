// 되는 일 표(Issue #144 v15 §3-6-1)와 표로 가는 길. 표·주소·화면은 모두 지어낸 것이다. 창, 네트워크, 모델 호출이 없다.
#include <cstdio>
#include "../tools/anysite/table.hpp"
using namespace site;

static int bad = 0;
static void check(bool ok, const char* what) { if (!ok) { ++bad; std::printf("실패: %s\n", what); } }

static const std::string kHead = "suzune-anysite-table 2\n# 머리 줄\n";
static std::string line(const std::string& id, const std::string& job, const std::string& what, const std::string& url, const std::string& enc = "UTF-8", const std::string& page = "-", const std::string& read = "0:list/10:listitem\t1:link#0\t*\t9:text#0;price;") {
    return id + "\t지어낸 가게|가짜몰\t" + (url.find("{말}") == std::string::npos ? "모두" : "-") + "\t" + job + "\t" + what + "\t" + url + "\t" + enc + "\t" + (url.find("{말}") == std::string::npos ? "-" : "예") + "\t" + page + "\t-\tshop.example/item/*\t2026-12-20\t화면1\t평소\t-\t" + read + "\n";
}

static void tableParse() {
    std::string why; const auto t = sheet::parse(kHead + line("A01s-1", "고르기", "가격", "https://shop.example/find?q={말}") + line("A01s-2", "열기", "-", "https://shop.example/find?q={말}", "UTF-8", "-", "0:list/10:listitem\t1:link#0\t*\t-"), why);
    check(why.empty() && t.size() == 2 && t[0].id == "A01s-1" && t[0].kind == "pick" && t[0].what == What::Price && t[1].kind == "open" && t[1].what == What::Count, "표: 번호, 할 일, 값");
    check(t.size() == 2 && t[0].slots.size() == 1 && t[0].slots[0].what == What::Price && t[0].name == "1:link#0" && t[1].slots.empty() && t[0].detail == "shop.example/item/*" && !t[0].ask, "표: 읽는 법, 상세 주소 꼴, 판정");
    auto refused = [&](const std::string& s, const char* what) { std::string w; check(sheet::parse(s, w).empty() && !w.empty(), what); };
    refused(line("A01s-1", "고르기", "가격", "https://shop.example/find?q={말}"), "표: 첫 줄이 다르면 읽지 않음");
    refused(kHead + line("A01s-1", "고르기", "조회", "https://shop.example/find?q={말}"), "표: 필요한 값의 자리가 없는 일은 넣지 않음");
    refused(kHead + line("A01s-1", "고르기", "가격", "https://shop.example/find?q={말}") + line("A01s-1", "고르기", "가격", "https://shop.example/find?q={말}"), "표: 번호가 겹침");
    refused(kHead + line("A01s-1", "고르기", "가격", "https://shop.example/find?q={말}", "CP437"), "표: 모르는 글자 방식");
    refused(kHead + line("A01s-1", "고르기", "가격", "shop.example/find?q={말}"), "표: 주소가 아님");
    refused(kHead + line("A01s-1", "춤추기", "가격", "https://shop.example/find?q={말}"), "표: 모르는 할 일");
}
static void tableAddress() {
    std::string why; const auto t = sheet::parse(kHead + line("A01s-1", "고르기", "가격", "https://shop.example/find?q={말}&sort=1", "UTF-8", "&page={쪽}") + line("A02s-1", "고르기", "가격", "https://old.example/find?q={말}", "EUC-KR") + line("A03c-1", "고르기", "가격", "https://list.example/all", "UTF-8", "?page={쪽}"), why);
    check(t.size() == 3, "표 셋"); if (t.size() != 3) return;
    check(sheet::address(t[0], "귤 5kg") == "https://shop.example/find?q=%EA%B7%A4%205kg&sort=1", "주소: UTF-8, 빈칸은 %20");
    check(sheet::address(t[0], "a&b=c#d") == "https://shop.example/find?q=a%26b%3Dc%23d&sort=1", "주소: 찾을 말의 기호는 주소를 바꾸지 못함");
    check(sheet::address(t[1], "마우스") == "https://old.example/find?q=%B8%B6%BF%EC%BD%BA", "주소: EUC-KR");
    check(sheet::address(t[1], "\xF0\x9F\x8E\xB5").empty(), "주소: EUC-KR 로 쓸 수 없는 글자면 만들지 않음");
    check(sheet::address(t[0], " ").empty(), "주소: 찾을 말 자리가 있는데 말이 없으면 만들지 않음");
    check(sheet::address(t[2], "마우스").empty() && sheet::address(t[2], "") == "https://list.example/all", "주소: 찾을 말 자리가 없는 정해진 목록에 말을 주면 만들지 않음");
    check(sheet::address(t[0], "귤", 3) == "https://shop.example/find?q=%EA%B7%A4&sort=1&page=3" && sheet::address(t[2], "", 2) == "https://list.example/all?page=2", "주소: 쪽 번호");
    check(sheet::address(t[1], "귤", 2).empty(), "주소: 쪽 자리가 없으면 둘째 쪽은 없음");
}
static void tableFill() {
    std::string why; const auto t = sheet::parse(kHead + line("A01s-1", "고르기", "가격", "https://shop.example/find?q={말}") + line("A02s-1", "고르기", "가격", "https://old.example/find?q={말}", "EUC-KR") + line("A03c-1", "고르기", "가격", "https://list.example/all"), why);
    const std::string jobs = sheet::fill(t, "# 말\nA01s-1\t귤\nA02s-1\t마우스\nA02s-1\t책\nA03c-1\t-\n", why);
    check(why.empty() && jobs == "A01s-1_1\tedge\t표\thttps://shop.example/find?q=%EA%B7%A4\t-\t-\nA02s-1_1\tedge\t표\thttps://old.example/find?q=%B8%B6%BF%EC%BD%BA\t-\t-\nA02s-1_2\tedge\t표\thttps://old.example/find?q=%C3%A5\t-\t-\nA03c-1_1\tedge\t표\thttps://list.example/all\t-\t-\n", "저장 목록: 줄 번호와 말로 만든 작업(시험 도구 --list 꼴)");
    check(sheet::fill(t, "A09-1\t귤\n", why).empty() && !why.empty(), "저장 목록: 표에 없는 번호");
    check(sheet::fill(t, "A01s-1\t-\n", why).empty() && !why.empty(), "저장 목록: 말이 필요한 줄에 말이 없음");
    check(sheet::fill(t, "", why).empty() && !why.empty(), "저장 목록: 빈 파일");
}

// ---- 표의 읽는 법으로 읽기 ----
static const Today kDay{2026, 12, 21, 600};
struct Draw {
    Page p{"https://shop.example/find?q=%EA%B7%A4", "시험", {}};
    int add(int parent, Kind k, const std::string& name = "", const std::string& url = "", const std::string& role = "") { Node n; n.parent = parent; n.kind = k; n.name = name; n.url = url; n.role = role; p.nodes.push_back(n); return static_cast<int>(p.nodes.size()) - 1; }
    int text(int parent, const std::string& s) { return add(parent, Kind::Text, s); }
    int list(int parent) { return add(parent, Kind::Other, "", "", "list"); }
    // 칸 하나: 이름 링크와 글들
    int item(int box, const std::string& name, const std::vector<std::string>& texts, const std::string& path = "") { const int c = add(box, Kind::Item, "", "", "listitem"); const int l = add(c, Kind::Link, name, "https://shop.example/item/" + (path.empty() ? std::to_string(p.nodes.size()) : path)); text(l, name); for (const std::string& x : texts) text(c, x); return c; }
};
static sheet::Row row(const std::string& job, const std::string& what, const std::string& slots, const std::string& path = "0/0:list/10:listitem", const std::string& box = "*") {
    std::string why; const auto t = sheet::parse(kHead + line("A01-1", job, what, "https://shop.example/find?q={말}", "UTF-8", "-", path + "\t1#0\t" + box + "\t" + slots), why);
    check(t.size() == 1, ("시험 표 줄: " + why).c_str()); return t.empty() ? sheet::Row{} : t[0];
}
static size_t kept(const sheet::Got& g) { return static_cast<size_t>(std::count_if(g.items.begin(), g.items.end(), [](const sheet::Item& x) { return x.out.empty(); })); }
static const sheet::Item* named(const sheet::Got& g, const std::string& n) { for (const sheet::Item& x : g.items) if (x.name == n) return &x; return nullptr; }

static void tableRead() {
    Draw d; const int m = d.add(-1, Kind::Other); const int b = d.list(m);
    d.item(b, "귤 5kg", {"무료배송", "19,900", "원", "리뷰", "(", "1,204", ")"}); d.item(b, "귤 10kg", {"광고아님", "오늘 도착", "29,900", "원", "리뷰", "(", "7", ")"}); d.item(b, "배 3kg", {"9,900", "원"});
    const sheet::Got g = sheet::read(d.p, row("고르기", "가격", "9#0;price;||9#0;reviews;리뷰"), kDay);
    check(!g.changed && kept(g) == 3, "표 읽기: 세 칸"); if (g.items.size() != 3) return;
    check(valueOf(g.items[0], What::Price)->num == 19900 && valueOf(g.items[1], What::Price)->num == 29900 && valueOf(g.items[2], What::Price)->num == 9900, "표 읽기: 앞에 다른 글이 더 있어도 가격 자리를 찾음(수와 다음 글 원)");
    check(valueOf(g.items[0], What::Reviews)->num == 1204 && valueOf(g.items[1], What::Reviews)->num == 7 && !valueOf(g.items[2], What::Reviews), "표 읽기: 이름표 뒤의 수, 없으면 비움");
    check(g.items[0].url.find("https://shop.example/item/") == 0 && g.items[0].name == "귤 5kg", "표 읽기: 이름과 주소");
    // 게시판: 조회와 날짜는 뒤에서 센다. 추천이 있는 줄에서도 밀리지 않는다
    Draw e; const int b2 = e.list(e.add(-1, Kind::Other)); e.item(b2, "첫 글", {"7001", "3", "120", "09:10"}); e.item(b2, "둘째 글", {"7000", "5 - 0", "88", "12-20"}); e.item(b2, "셋째 글", {"6999", "1.2만", "2026.12.19"});
    const sheet::Got h = sheet::read(e.p, row("고르기", "조회", "9#-1;views;||9#-1;date;"), kDay);
    check(kept(h) == 3 && valueOf(h.items[0], What::Views)->num == 120 && valueOf(h.items[1], What::Views)->num == 88 && valueOf(h.items[2], What::Views)->num == 12000, "표 읽기: 조회 수는 날짜·시각·추천-비추천이 아닌 끝의 수");
    check(kept(h) == 3 && valueOf(h.items[0], What::Date)->num > valueOf(h.items[1], What::Date)->num && valueOf(h.items[1], What::Date)->num > valueOf(h.items[2], What::Date)->num, "표 읽기: 날짜의 차례");
    // 이름표가 같은 글 안에 있으면 그 뒤의 수를 쓴다
    Draw f; const int b3 = f.list(f.add(-1, Kind::Other)); f.item(b3, "9월의 노래", {"작품, 9월의 노래, 조회수 1.5만"}); f.item(b3, "밤", {"작품, 밤, 조회수 300"});
    const sheet::Got v = sheet::read(f.p, row("고르기", "조회", "9#0;views;조회수"), kDay);
    check(kept(v) == 2 && valueOf(v.items[0], What::Views)->num == 15000, "표 읽기: 같은 글 안의 이름표 뒤 수");
    Draw q; const int b4 = q.list(q.add(-1, Kind::Other)); q.item(b4, "겨울 장터", {"2026. 12. 18. ~ 2026. 12. 27."}); q.item(b4, "빛 잔치", {"2026. 12. 1. ~ 2027. 1. 3."});
    const sheet::Got per = sheet::read(q.p, row("고르기", "기간", "9#0;period;"), kDay);
    check(kept(per) == 2 && valueOf(per.items[0], What::Period)->num == static_cast<double>(daysOf(2026, 12, 18) * 1440) && valueOf(per.items[1], What::Period)->end == static_cast<double>(daysOf(2027, 1, 3) * 1440), "표 읽기: 기간의 처음과 끝");
}
static void tableChanged() {
    Draw d; const int b = d.list(d.add(-1, Kind::Other)); for (int i = 0; i < 4; ++i) d.item(b, "귤 " + std::to_string(i), {i ? "문의" : "1,000원"});
    const sheet::Got g = sheet::read(d.p, row("고르기", "가격", "9#0;price;"), kDay); check(g.changed && g.why == "필요한 값이 빔", "값이 반 넘게 비면 모양이 바뀜");
    const sheet::Got z = sheet::read(d.p, row("고르기", "가격", "9#0;price;", "0/0:list/0:section/10:listitem"), kDay); check(z.changed && z.why == "칸 0", "칸이 0이면 모양이 바뀜");
    check(!sheet::read(d.p, row("열기", "-", "-"), kDay).changed, "값이 필요 없는 일은 이름만 있으면 됨");
    // 값이 있는 묶음만 읽고, 몇째 묶음인지 표가 고른다
    Draw e; const int m = e.add(-1, Kind::Other); const int menu = e.list(m); e.item(menu, "처음으로", {}); e.item(menu, "고객센터", {}); const int one = e.list(m); e.item(one, "가", {"1위"}); e.item(one, "나", {"2위"}); const int two = e.list(m); e.item(two, "다", {"1위"}); e.item(two, "라", {"2위"});
    const auto r1 = sheet::read(e.p, row("최신", "순위", "9#0;rank;", "0/0:list/10:listitem", "2"), kDay); check(kept(r1) == 2 && r1.items[0].name == "다", "값이 찬 묶음 가운데 둘째");
    check(kept(sheet::read(e.p, row("최신", "순위", "9#0;rank;"), kDay)) == 4, "묶음 * 는 값이 찬 묶음 모두");
}
// §3-4 답에서 빼는 것
static void tableExclude() {
    Draw d; const int m = d.add(-1, Kind::Other);
    const int g1 = d.add(m, Kind::Other, "", "", "group"); d.add(g1, Kind::Button, "광고표기"); const int b1 = d.list(g1); d.item(b1, "묶음 광고 귤", {"1,000원"}); d.item(b1, "묶음 광고 배", {"2,000원"});
    const int g2 = d.add(m, Kind::Other, "", "", "group"); d.text(g2, "전체 상품"); const int b2 = d.list(g2);
    d.item(b2, "귤", {"100g당 398원", "19,900원"}); d.item(b2, "배", {"8,900", "원/kg", "17,800", "원"}); const int ad = d.item(b2, "광고 감", {"500원"}); d.add(ad, Kind::Button, "광고 상품"); d.item(b2, "대추", {"(10g당", "50원", ")"}); d.item(b2, "담당 농부의 사과", {"담당", "7,000원"});
    const sheet::Row r = row("고르기", "가격", "9#0;price;", "0/0:group/0:list/10:listitem"); const sheet::Got g = sheet::read(d.p, r, kDay);
    check(named(g, "묶음 광고 귤") && named(g, "묶음 광고 귤")->out == "광고 묶음" && named(g, "묶음 광고 배")->out == "광고 묶음", "광고 표시가 붙은 묶음의 칸은 모두 뺌");
    check(named(g, "광고 감") && named(g, "광고 감")->out == "광고 칸" && g.ads == 3, "광고 표시가 있는 칸을 빼고 수를 셈");
    check(named(g, "귤") && valueOf(*named(g, "귤"), What::Price)->num == 19900 && valueOf(*named(g, "배"), What::Price)->num == 17800, "단위 가격은 건너뛰고 진짜 가격을 씀");
    check(named(g, "대추") && named(g, "대추")->out == "단위 가격뿐" && g.units == 3, "단위 가격뿐인 칸은 빼고, 버린 단위 가격의 수를 셈");
    check(named(g, "담당 농부의 사과") && named(g, "담당 농부의 사과")->out.empty(), "\"담당\"은 단위 가격이 아님");
    // 카드값, 배송비, 정가는 가격이 아니다
    Draw c; const int cb = c.list(c.add(-1, Kind::Other)); c.item(cb, "가", {"카드할인가 900원", "정가 2,000원", "배송비 3,000원", "1,500원"}); c.item(cb, "나", {"1,700원"});
    const sheet::Got cg = sheet::read(c.p, row("고르기", "가격", "9#0;price;"), kDay); check(kept(cg) == 2 && valueOf(cg.items[0], What::Price)->num == 1500, "카드값·정가·배송비는 가격으로 쓰지 않음");
    // 게시판의 공지·이벤트·안내 줄
    Draw e; const int nb = e.list(e.add(-1, Kind::Other)); e.item(nb, "이용 규칙", {"공지", "99999", "13/10/24"}); e.item(nb, "[이벤트] 연필 드려요", {"88888", "09:00"}); e.item(nb, "게시판 바뀜", {"안내", "77777", "09:00"}); e.item(nb, "말 이벤트 질문", {"12", "09:01"}); e.item(nb, "점심", {"30", "09:02"});
    const sheet::Row nr = row("고르기", "조회", "9#-1;views;||9#-1;date;"); const sheet::Got ng = sheet::read(e.p, nr, kDay);
    check(kept(ng) == 2 && ng.notices == 3 && named(ng, "말 이벤트 질문")->out.empty() && named(ng, "이용 규칙")->out == "공지", "공지·이벤트·안내 표시가 있는 줄만 빼고 수를 셈");
    check(kept(sheet::read(e.p, nr, kDay, true)) == 5, "공지를 달라고 했으면 빼지 않음");
    Draw s; const int sb = s.list(s.add(-1, Kind::Other)); s.item(sb, "[이벤트] 귤", {"1,000원"}); s.item(sb, "배", {"2,000원"});
    check(kept(sheet::read(s.p, row("고르기", "가격", "9#0;price;"), kDay)) == 2, "가격이 있는 상품 목록의 이벤트 표시는 공지가 아님");
}
// 부탁에 든 수와 단위
static void tableMeasure() {
    auto has = [](const std::string& t, const std::string& w) { return sheet::measured(t, sheet::measures(w, true)); };
    check(has("제주 귤 5kg", "귤 5kg") && has("귤 5 KG 한 상자", "5kg") && has("귤 5킬로", "5kg") && has("SSD 1TB", "1테라") && has("물 2L", "2리터"), "수와 단위: 같은 수, 같은 단위(쓰는 법이 달라도)");
    check(!has("귤 15kg", "5kg") && !has("귤 5kg", "15kg") && !has("귤 5g", "5kg") && !has("귤 2.5kg", "5kg") && !has("귤", "5kg") && !has("SSD 1TBx", "1TB"), "수와 단위: 15kg·2.5kg·5g 은 5kg 이 아님");
    check(sheet::measures("귤 5kg 3만 원 이하로 3개 보여 줘", false).size() == 1 && sheet::measures("10분 안에 1위", false).empty(), "문장에서는 재는 단위만 조건으로 봄(가격·개수·시간·순위는 아님)");
    check(sheet::measures("연필 12개입", true).size() == 1 && !has("연필 2개입", "연필 12개입"), "찾을 말에 붙은 개수는 조건");
    check(!has("귤 1kg당 5,000원", "1kg"), "단위 가격의 단위는 크기가 아님");
}

// 도착한 주소와 화면 종류
static void tablePlaces() {
    sheet::Row r; r.url = "https://shop.example/find?kind=all&q={말}"; r.detail = "shop.example/*/watch/*?v=*";
    check(sheet::arrived(r, "https://shop.example/find?q=%EA%B7%A4&kind=all&from=top", "귤") && !sheet::arrived(r, "https://shop.example/login?q=1&kind=2", "귤") && !sheet::arrived(r, "https://shop.example/find?kind=all", "귤") && !sheet::arrived(r, "https://other.example/find?kind=all&q=1", "귤"), "도착: 같은 화면이고 질의 열쇠가 다 있을 때만");
    r.landed = "shop.example?q=*"; check(sheet::arrived(r, "https://shop.example/?q=1", "귤") && !sheet::arrived(r, "https://shop.example/find?kind=all&q=1", "귤"), "도착: 표에 적은 도착 꼴이 있으면 그것으로 봄");
    r.landed.clear(); r.url = "https://shop.example/doc/{말}"; check(sheet::arrived(r, "https://shop.example/doc/%EA%B7%A4", "귤") && sheet::arrived(r, "https://shop.example/doc/귤", "귤"), "도착: 말이 주소 길에 있는 틀");
    check(sheet::isDetail(r, "https://shop.example/someone/watch/77?v=3&t=1") && !sheet::isDetail(r, "https://shop.example/someone/clip/77?v=3") && !sheet::isDetail(r, "https://shop.example/someone/watch/77") && !sheet::isDetail(r, "https://shop.example/a/b/watch/77?v=1") && !sheet::isDetail(r, "https://ads.example/someone/watch/77?v=3"), "화면 종류: 상세 주소 꼴의 * 자리는 무엇이든, 나머지는 같아야 함(클립 아님)");
}

int main() {
    tableParse();
    tableAddress();
    tableFill();
    tableRead();
    tableChanged();
    tableExclude();
    tableMeasure();
    tablePlaces();
    if (bad) { std::printf("%d개 실패\n", bad); return 1; }
    std::puts("모두 통과");
    return 0;
}
