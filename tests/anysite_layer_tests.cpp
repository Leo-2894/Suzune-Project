// 목록 읽기의 2겹(저장된 읽는 법)과 3겹(한 번 확인)(Issue #144 v8 §3-3). 화면은 모두 지어낸 것이다. 창, 네트워크, 모델 호출이 없다.
#include <cstdio>
#include <map>
#include <set>
#include "../tools/anysite/trial.hpp"
#include <sstream>
#include "../tools/anysite/prefix.hpp"
#include "../tools/anysite/saved.hpp"
#include "../tools/anysite/rules.hpp"
#include "../tools/anysite/plan.hpp"
using namespace site;

static int bad = 0;
static void check(bool ok, const char* what) { if (!ok) { ++bad; std::printf("실패: %s\n", what); } }
static const Today kDay{2026, 12, 17, 600};

struct Draw {
    Page p{"https://shop.example/list", "시험", {}};
    int add(int parent, Kind k, const std::string& name = "", const std::string& url = "", const std::string& role = "") { Node n; n.parent = parent; n.kind = k; n.name = name; n.url = url; n.role = role; p.nodes.push_back(n); return static_cast<int>(p.nodes.size()) - 1; }
    int text(int parent, const std::string& s) { return add(parent, Kind::Text, s); }
    int link(int parent, const std::string& s, const std::string& path) { const int l = add(parent, Kind::Link, s, "https://shop.example" + path); text(l, s); return l; }
};
// 상품 6칸(이름, 가격, 리뷰 수). wrap: 가격을 한 겹 더 감쌈(모양이 바뀐 사이트). box: 목록 전체를 한 겹 더 감쌈
static Page shop(const std::string& tag, bool wrap = false, bool box = false) {
    Draw d; int main = d.add(-1, Kind::Other, "", "", "main"); if (box) main = d.add(main, Kind::Other);
    const int list = d.add(main, Kind::Other, "", "", "list");
    for (int i = 0; i < 6; ++i) {
        const int c = d.add(list, Kind::Item);
        d.link(c, tag + " 연필 " + std::to_string(i + 1) + "호", "/item/" + tag + std::to_string(i));
        d.text(c, tag + "색");  // 가격 바로 앞의 화면 글: 이름표로 담으면 안 된다
        d.text(wrap ? d.add(c, Kind::Other) : c, std::to_string(i + 1) + ",200원");
        d.text(c, "리뷰"); d.text(c, "(" + std::to_string(10 + i) + ")");
    }
    return d.p;
}
static const List* named(const std::vector<List>& ls, const std::string& first) { for (const List& l : ls) if (!l.cells.empty() && l.cells[0].name == first) return &l; return nullptr; }
static double num(const Cell& c, What w) { const Value* v = valueOf(c, w); return v ? v->num : -1; }

// 2겹: 읽는 법은 자료다. 맞다고 한 목록에서 배우고, 같은 꼴의 다른 화면을 그 자료로만 읽는다
static void recipeRead() {
    const Page first = shop("푸른"); const auto ls = readLists(first, kDay); const List* l = named(ls, "푸른 연필 1호");
    check(l != nullptr, "지어낸 상품 목록을 읽음");
    if (!l) return;
    const Recipe r = learn(first, *l, "shop.example", "검색 결과");
    check(!r.path.empty() && !r.name.empty() && r.values.size() == 2, "읽는 법: 칸 경로, 이름 자리, 값 자리 둘(가격·리뷰 수)");
    const std::string saved = write({r});
    check(saved.find("푸른") == std::string::npos && saved.find("1,200") == std::string::npos && saved.find("연필") == std::string::npos, "읽는 법에 찾은 말과 화면 내용이 없음");
    check(saved.find("shop.example") != std::string::npos && saved.find("검색 결과") != std::string::npos && saved.find("리뷰") != std::string::npos, "사이트, 화면 종류, 값의 이름표는 담음");
    const Read2 next = readWith(shop("붉은"), r, kDay);
    check(!next.changed && next.list.cells.size() == 6, "다른 날의 같은 꼴 화면을 6칸 다 읽음");
    if (next.list.cells.size() == 6) {
        const Cell& c = next.list.cells[2];
        check(c.name == "붉은 연필 3호" && c.url == "https://shop.example/item/붉은2" && num(c, What::Price) == 3200 && num(c, What::Reviews) == 12, "이름, 주소, 가격, 리뷰 수");
    }
    check(readWith(shop("붉은", true), r, kDay).changed, "값 자리가 비면 모양 바뀜");
    const Read2 gone = readWith(shop("붉은", false, true), r, kDay);
    check(gone.changed && gone.list.cells.empty(), "칸을 하나도 못 찾으면 모양 바뀜");
}

// 이름이 그림 링크에도 있는 칸과 글 링크에만 있는 칸이 섞여도 이름 자리를 배운다(v9, 저장 화면에서 이름 자리가 반씩 나뉘던 꼴)
static Page twoNames(const std::string& tag) {
    Draw d; const int list = d.add(d.add(-1, Kind::Other, "", "", "main"), Kind::Other, "", "", "list");
    for (int i = 0; i < 6; ++i) {
        const int c = d.add(list, Kind::Item); const std::string n = tag + " 쥐 " + std::to_string(i + 1) + "호";
        const int img = d.add(c, Kind::Link, i < 3 ? n : n + " 영상 보기", "https://shop.example/m/" + std::to_string(i)); d.add(img, Kind::Other, n, "", "img");
        d.link(c, n, "/m/" + std::to_string(i)); d.text(c, std::to_string(i + 1) + ",900원");
    }
    return d.p;
}
static void recipeTwoNames() {
    const Page p = twoNames("푸른"); List l;
    for (size_t i = 0; i < p.nodes.size(); ++i) if (p.nodes[i].kind == Kind::Item) { Cell c; c.node = static_cast<int>(i); c.name = "푸른 쥐 " + std::to_string(l.cells.size() + 1) + "호"; l.cells.push_back(c); }
    const Recipe r = learn(p, l, "shop.example", "검색 결과"); const Read2 next = readWith(twoNames("붉은"), r, kDay);
    check(!r.name.empty() && !next.changed && next.list.cells.size() == 6 && next.list.cells[4].name == "붉은 쥐 5호", "이름이 두 자리에 있는 칸이 섞여도 이름 자리를 배움");
}

// 옆에 같은 꼴의 다른 목록이 있어도 섞지 않는다: 날짜는 가격 자리에 들지 않는다. 가격이 "9,901"과 "원"으로 나뉜 화면도 배운다
static Page board(const std::string& tag);
static void recipeSide() {
    const auto ls = readLists(board("푸른"), kDay); const List* chair = named(ls, "푸른 의자 1");
    check(chair != nullptr, "지어낸 의자 목록을 읽음"); if (!chair) return;
    const Read2 r = readWith(board("붉은"), learn(board("푸른"), *chair, "shop.example", "검색 결과"), kDay);
    check(!r.changed && r.list.cells.size() == 6 && r.list.cells[5].name == "붉은 의자 6", "의자 읽는 법으로 읽으면 옆의 소식 목록(날짜)을 섞지 않음");
    Draw d; const int list = d.add(-1, Kind::Other, "", "", "list");
    for (int i = 0; i < 5; ++i) { const int c = d.add(list, Kind::Item); d.link(c, "지어낸 공책 " + std::to_string(i + 1), "/n/" + std::to_string(i)); d.text(c, std::to_string(i + 1) + ",500"); d.text(c, "원"); }
    const auto ns = readLists(d.p, kDay); const List* note = named(ns, "지어낸 공책 1"); if (!note) { check(false, "나뉜 가격 목록을 읽음"); return; }
    const Recipe nr = learn(d.p, *note, "shop.example", "검색 결과"); const Read2 nread = readWith(d.p, nr, kDay);
    check(nr.values.size() == 1 && nr.values[0].what == What::Price && !nread.changed && nread.list.cells.size() == 5 && num(nread.list.cells[1], What::Price) == 2500, "나뉜 가격도 가격 자리로 배우고 읽음");
}

// 읽는 법 저장: 이미 있는 암호화 파일(memfile, DPAPI)을 쓴다. 꼴이 틀린 파일은 하나도 읽지 않는다
static void recipeStore() {
    const auto ls = readLists(shop("푸른"), kDay); const List* l = named(ls, "푸른 연필 1호"); if (!l) return;
    const Recipe r = learn(shop("푸른"), *l, "shop.example", "검색 결과");
    std::vector<Recipe> back; check(parse(write({r}), back) && back.size() == 1 && write(back) == write({r}), "쓰고 다시 읽으면 같음");
    check(!parse(write({r}) + "깨진 줄\n", back) && back.empty(), "깨진 줄이 있으면 하나도 읽지 않음");
    wchar_t tmp[MAX_PATH]; GetTempPathW(MAX_PATH, tmp); const std::filesystem::path file = std::filesystem::path(tmp) / L"suzune-anysite-layer-test.dat";
    std::error_code ec; std::filesystem::remove(file, ec);
    Book b(file); check(b.load() && !b.find("https://shop.example/list"), "파일이 없으면 빈 책");
    b.put(r); check(b.save(), "암호화해 저장");
    std::string raw; { std::ifstream f(file, std::ios::binary); raw.assign(std::istreambuf_iterator<char>(f), {}); }
    check(!raw.empty() && raw.find("shop.example") == std::string::npos, "파일에 읽는 법이 맨글로 보이지 않음");
    Book again(file); check(again.load() && again.find("https://shop.example/list") && !again.find("https://shop.example/board/1"), "다시 읽으면 배운 주소 꼴만 찾음");
    Recipe other = r; other.path += "/9"; again.put(other); check(again.find("https://shop.example/list")->path == other.path, "같은 주소 꼴은 새 것으로 바꿈");
    std::filesystem::remove(file, ec);
}

// 3겹: 후보를 하나씩 보이고 "맞아 / 아니야"를 받는다. "맞아"면 2겹에 저장하고 다음에는 묻지 않는다(W-15)
static Page board(const std::string& tag) {  // 상품 6칸, 글 5칸(날짜), 메뉴 자리의 상품 7칸
    Draw d; const int main = d.add(-1, Kind::Other, "", "", "main"), side = d.add(-1, Kind::Other, "", "", "complementary");
    auto group = [&](int parent, int n, const std::string& name, const std::string& value, const std::string& unit) {
        const int g = d.add(parent, Kind::Other, "", "", "list");
        for (int i = 0; i < n; ++i) { const int c = d.add(g, Kind::Item); d.link(c, tag + " " + name + " " + std::to_string(i + 1), "/" + std::to_string(g) + "/" + tag + std::to_string(i)); d.text(c, value + std::to_string(i + 1) + unit); }
    };
    group(main, 6, "의자", "9,90", "원"); group(main, 5, "소식", "2026.12.1", ""); group(side, 7, "추천 의자", "8,80", "원");
    return d.p;
}
static std::filesystem::path tempBook(const wchar_t* name) { wchar_t tmp[MAX_PATH]; GetTempPathW(MAX_PATH, tmp); const auto f = std::filesystem::path(tmp) / name; std::error_code ec; std::filesystem::remove(f, ec); return f; }
static void confirmFlow() {
    const auto file = tempBook(L"suzune-anysite-flow-test.dat"); Book book(file); book.load();
    long long clock = 0; std::vector<Shown> seen; int picks = 0;
    Ask3 a; a.now = [&] { return clock; }; a.pick = [&](const std::string&) { ++picks; return 0; };
    a.confirm = [&](const Shown& s) { seen.push_back(s); clock += 1000; return s.no == 2; };  // 둘째 후보가 맞다
    const Outcome o = readScreen(board("푸른"), kDay, "shop.example", "검색 결과", Want{}, {}, book, true, a);
    check(o.layer == 3 && o.asked == 2 && seen.size() == 2 && !o.list.cells.empty() && o.list.cells[0].name == "푸른 소식 1", "아니야면 다음 후보, 맞아면 그 목록");
    check(!seen.empty() && seen[0].lines.size() == 3 && seen[0].lines[0] == "푸른 의자 1 / 9,901원" && seen[0].question == "이게 이름이랑 가격 맞아?", "첫 후보의 앞 3칸을 이름 / 값 꼴로 보이고 물음");
    check(o.waitMs == 2000 && o.calls == 0 && picks == 0, "확인을 기다린 시간은 따로 셈(2분 상한 밖). 차례를 정했으면 모델 0회");
    check(o.saved && book.find("https://shop.example/list") != nullptr, "맞아면 읽는 법을 2겹에 저장");
    Book again(file); check(again.load() && again.find("https://shop.example/list") != nullptr, "저장한 읽는 법이 파일에 남음");
    seen.clear();
    const Outcome two = readScreen(board("붉은"), kDay, "shop.example", "검색 결과", Want{}, {}, again, true, a);
    check(two.layer == 2 && two.asked == 0 && seen.empty() && two.list.cells.size() == 5 && two.list.cells[0].name == "붉은 소식 1", "같은 사이트의 같은 화면 종류는 다시 묻지 않음(W-15)");
    Page elsewhere = board("붉은"); elsewhere.url = "https://shop.example/board/3";
    const Outcome other = readScreen(elsewhere, kDay, "shop.example", "게시판", Want{}, {}, again, true, a);
    check(other.layer == 3 && other.asked == 2, "배운 주소 꼴이 아닌 화면은 다시 확인");
    std::error_code ec; std::filesystem::remove(file, ec);
}
static void confirmNo() {
    const auto file = tempBook(L"suzune-anysite-no-test.dat"); Book book(file); book.load(); int asked = 0;
    Ask3 a; a.confirm = [&](const Shown&) { ++asked; return false; };
    const Outcome o = readScreen(board("푸른"), kDay, "shop.example", "검색 결과", Want{}, {}, book, true, a);
    check(o.layer == 0 && o.opened && asked == 3 && o.list.cells.empty() && !book.find("https://shop.example/list"), "3개 모두 아니야면 열어 주기만 하고 저장하지 않음");
    check(!o.said.empty() && o.said.back() == "이 사이트 목록은 아직 못 읽어", "아직 못 읽는다고 말함");
    asked = 0; const Outcome web = readScreen(board("푸른"), kDay, "shop.example", "검색 결과", Want{}, {}, book, false, a);
    check(asked == 0 && web.asked == 0 && web.opened && !web.said.empty() && web.said.back() == "이 사이트 목록은 아직 못 읽어", "사용자가 이번에 시킨 일이 아니면 확인 칸을 띄우지 않음");
    Draw d; d.text(d.add(-1, Kind::Other), "지어낸 안내 글"); asked = 0;
    const Outcome none = readScreen(d.p, kDay, "shop.example", "검색 결과", Want{}, {}, book, true, a);
    check(asked == 0 && none.opened && none.said.back() == "이 사이트 목록은 아직 못 읽어", "후보가 없으면 묻지 않고 열어 주기만 함");
}
// 2겹 읽는 법은 배운 주소 꼴(호스트와 경로 꼴, 바뀌는 자리는 비움)로만 찾는다(v11 §3-3)
static Recipe learnAt(const std::string& url, const std::string& screen) { Page p = shop("푸른"); p.url = url; const auto ls = readLists(p, kDay); const List* l = named(ls, "푸른 연필 1호"); return l ? learn(p, *l, siteOf(parse(url).host), screen) : Recipe{}; }
static void recipeWhere() {
    check(recipe::shapeOf("https://Shop.Example/board/300143/read?no=77&page=2#c") == "shop.example/board/*/read?no=*&page=*", "주소 꼴: 수가 든 경로 조각과 질의 값은 비움");
    check(recipe::shapeOf("https://wiki.example/w/%EB%B6%84:%EA%B0%80") == "wiki.example/w/%EB%B6%84:*" && recipe::shapeOf("https://wiki.example/w/%EA%B0%80") == "wiki.example/w/*", "\"a:b\" 조각은 \":\" 앞만 남김");
    const auto file = tempBook(L"suzune-anysite-where-test.dat"); Book book(file); book.load();
    const Recipe a = learnAt("https://a.shop.example/search?q=%EC%97%B0%ED%95%84", "검색 결과");
    check(a.where == "a.shop.example/search?q=*" && book.put(a), "배울 때 주소 꼴을 담음");
    check(book.find("https://b.shop.example/search?q=x") == nullptr, "같은 등록 도메인의 다른 호스트에는 쓰지 않음");
    Page other = shop("붉은"); other.url = "https://b.shop.example/search?q=x"; Ask3 no; no.confirm = [](const Shown&) { return false; };
    check(readScreen(other, kDay, "shop.example", "검색 결과", Want{}, {}, book, true, no).layer != 2, "다른 호스트의 화면은 2겹으로 읽지 않음");
    check(book.find("https://a.shop.example/search?q=%EC%A7%80&page=3") == &*book.find("https://a.shop.example/search?q=y"), "검색어·쪽 번호만 다른 주소는 같은 꼴");
    const Recipe list = learnAt("https://a.shop.example/board/12", "게시판"), item = learnAt("https://a.shop.example/item/9001", "상세");
    check(book.put(list) && book.put(item), "같은 사이트에 화면 종류 셋");
    const Recipe* f1 = book.find("https://a.shop.example/search?q=z"); const Recipe* f2 = book.find("https://a.shop.example/board/7?page=2"); const Recipe* f3 = book.find("https://a.shop.example/item/5");
    check(f1 && f1->screen == "검색 결과" && f2 && f2->screen == "게시판" && f3 && f3->screen == "상세", "같은 호스트의 다른 경로 꼴은 각자의 읽는 법을 찾음");
    check(book.find("https://a.shop.example/search") == nullptr && book.find("https://a.shop.example/board/7/edit") == nullptr && book.find("https://a.shop.example/") == nullptr, "꼴에 맞지 않는 주소는 찾지 않음(배운 질의 열쇠가 없음, 경로 조각 수가 다름)");
    Page nofit = shop("붉은"); nofit.url = "https://a.shop.example/event/1/list"; int asked = 0; Ask3 count; count.confirm = [&](const Shown&) { ++asked; return false; };
    const Outcome o = readScreen(nofit, kDay, "shop.example", "검색 결과", Want{}, {}, book, true, count);
    check(o.layer != 2 && asked > 0, "꼴에 맞지 않는 주소는 3겹");
    check(!book.put(learnAt("https://a.shop.example/rank", "순위")) && book.find("https://a.shop.example/rank") == nullptr, "호스트마다 화면 종류는 셋까지");
    check(book.put(learnAt("https://a.shop.example/board/99", "게시판")), "같은 꼴은 바꿔 넣음(넷째로 세지 않음)");
    Book two(file); two.put(learnAt("https://c.shop.example/find", "분류")); two.put(learnAt("https://c.shop.example/find?q=1", "검색 결과"));
    const Recipe* both = two.find("https://c.shop.example/find?q=x&page=2");
    check(both && both->screen == "검색 결과" && two.find("https://c.shop.example/find")->screen == "분류", "둘 다 맞으면 배운 질의 열쇠가 많은 꼴");
    std::vector<Recipe> back; check(parse(write({a, list}), back) && back.size() == 2 && back[0].where == a.where && back[1].where == list.where, "주소 꼴을 파일에 담고 다시 읽음");
    std::error_code ec; std::filesystem::remove(file, ec);
}

// 같은 꼴의 묶음 셋(묶음마다 칸 수가 sizes). 칸: 이름 링크, 가격
static Page groups(const std::string& tag, const std::vector<int>& sizes, bool blankFirst = false, int hidden = 0) {  // blankFirst: 첫 묶음 칸에 이름 링크가 없음. hidden: 앞에 숨은 같은 꼴 묶음(칸 수)
    Draw d; const int main = d.add(-1, Kind::Other, "", "", "main");
    if (hidden > 0) { const int box = d.add(main, Kind::Other, "", "", "list"); for (int i = 0; i < hidden; ++i) { const int c = d.add(box, Kind::Item); d.link(c, tag + " 숨은 물건 " + std::to_string(i), "/h/" + std::to_string(i)); d.text(c, "9,900원"); }
        for (size_t k = static_cast<size_t>(box); k < d.p.nodes.size(); ++k) d.p.nodes[k].shown = false; }
    for (size_t g = 0; g < sizes.size(); ++g) {
        const int box = d.add(main, Kind::Other, "", "", "list");
        for (int i = 0; i < sizes[g]; ++i) { const int c = d.add(box, Kind::Item); const std::string n = tag + " 묶음" + std::to_string(g) + " 물건 " + std::to_string(i); if (blankFirst && g == 0) { d.text(c, "-"); continue; } d.link(c, n, "/g" + std::to_string(g) + "/" + std::to_string(i)); d.text(c, std::to_string(g + 1) + "," + std::to_string(100 + i) + "원"); }
    }
    return d.p;
}
static List cellsOf(const Page& p, const std::set<int>& which) {  // 고른 묶음(차례)의 칸으로 지은 목록: 사용자가 "맞아"한 목록 자리
    List l; std::map<int, int> nth;
    for (size_t k = 0; k < p.nodes.size(); ++k) {
        if (p.nodes[k].kind != Kind::Item) continue; const int box = p.nodes[k].parent; if (!nth.count(box)) { const int n = static_cast<int>(nth.size()); nth[box] = n; }
        if (!which.count(nth[box])) continue;
        Cell c; c.node = static_cast<int>(k); c.name = p.nodes[k + 1].name; const std::string price = p.nodes[k + 3].name; c.values.push_back({What::Price, price, "", 1, 1}); l.cells.push_back(c);
    }
    return l;
}
static bool allIn(const List& l, const std::string& word) { return !l.cells.empty() && std::all_of(l.cells.begin(), l.cells.end(), [&](const Cell& c) { return c.name.find(word) != std::string::npos; }); }
// 같은 경로에 같은 꼴의 다른 묶음이 있으면 배운 묶음만 읽는다(B 판정 5절 ②). 여러 묶음에 걸쳐 배운 목록은 꼴이 맞는 묶음을 다 읽는다
static void recipeOneBox() {
    const Page a = groups("푸른", {5, 6, 4}), b = groups("붉은", {7, 5, 6});
    const Recipe mid = learn(a, cellsOf(a, {1}), "shop.example", "검색 결과");
    check(!mid.path.empty() && mid.box == 1, "배운 묶음의 자리(같은 경로 묶음 가운데 둘째)를 담음");
    const Read2 r = readWith(b, mid, kDay);
    check(!r.changed && r.list.cells.size() == 5 && allIn(r.list, "묶음1"), "둘째 화면에서도 배운 묶음의 칸만 읽음");
    const Read2 blank = readWith(groups("붉은", {7, 5, 6}, true), mid, kDay);
    check(!blank.changed && blank.list.cells.size() == 5 && allIn(blank.list, "묶음1"), "이름 없는 칸만 있는 묶음도 차례에 셈");
    const Page ha = groups("푸른", {5, 6, 4}, false, 4), hb = groups("붉은", {7, 5, 6}, false, 3);
    const Recipe hmid = learn(ha, cellsOf(ha, {2}), "shop.example", "검색 결과"); const Read2 hr = readWith(hb, hmid, kDay);
    check(hmid.box == 1 && !hr.changed && hr.list.cells.size() == 5 && allIn(hr.list, "묶음1"), "앞에 숨은 같은 꼴 묶음이 있어도 배울 때와 읽을 때 보이는 묶음만 셈");
    const Read2 added = readWith(groups("붉은", {3, 7, 5, 6}), mid, kDay), dropped = readWith(groups("붉은", {5, 6}), mid, kDay);
    check(added.changed && added.list.cells.empty(), "앞에 같은 꼴 묶음이 더해지면 다른 묶음을 읽지 않고 모양 바뀜");
    check(dropped.changed && dropped.list.cells.empty(), "앞의 같은 꼴 묶음이 빠져도 모양 바뀜");
    const Read2 fewer = readWith(groups("붉은", {7}), mid, kDay);
    check(fewer.changed && fewer.list.cells.empty(), "배운 자리의 묶음이 없으면 모양 바뀜");
    const Recipe all = learn(a, cellsOf(a, {0, 1, 2}), "shop.example", "검색 결과");
    check(all.box == -1 && readWith(b, all, kDay).list.cells.size() == 18, "여러 묶음에 걸쳐 배운 목록은 꼴이 맞는 묶음을 다 읽음");
    std::vector<Recipe> back; check(parse(write({mid, all}), back) && back.size() == 2 && back[0].box == 1 && back[0].boxes == 3 && back[1].box == -1, "묶음 자리를 파일에 담고 다시 읽음");
    check(!parse("suzune-anysite-recipe 3\nshop.example\t검색 결과\t1\t2#0\t1/3\t0\n", back) && back.empty(), "앞 꼴(묶음 수 없음) 파일은 읽지 않음");
}

// 부탁이 바라는 값(순서·조건)의 자리가 읽는 법에 없으면 2겹을 쓰지 않고 3겹으로 간다(B 판정 5절 ①). 값 종류로만 정한다
static void recipeNoSlot() {
    const auto file = tempBook(L"suzune-anysite-noslot-test.dat"); Book book(file); book.load();
    const auto ls = readLists(shop("푸른"), kDay); const List* l = named(ls, "푸른 연필 1호"); if (!l) { check(false, "값 자리 없는 읽는 법 준비"); return; }
    Recipe r = learn(shop("푸른"), *l, "shop.example", "검색 결과");
    r.values.erase(std::remove_if(r.values.begin(), r.values.end(), [](const Slot& v) { return v.what == What::Price; }), r.values.end());
    check(r.values.size() == 1 && r.values[0].what == What::Reviews, "가격 자리를 뺀 읽는 법(리뷰 수만)"); book.put(r);
    int asked = 0; Ask3 a; a.confirm = [&](const Shown&) { ++asked; return false; };
    Want cheap; cheap.sort = What::Price;
    const Outcome o = readScreen(shop("붉은"), kDay, "shop.example", "검색 결과", cheap, {}, book, true, a);
    check(o.layer != 2 && asked > 0 && !o.said.empty() && o.said.front() == "이 사이트 읽는 법에는 찾는 값의 자리가 없어", "가격 순서 부탁: 가격 자리 없는 읽는 법은 쓰지 않고 3겹으로");
    Want under; under.limits.push_back({What::Price, -1e18, 5000});
    check(readScreen(shop("붉은"), kDay, "shop.example", "검색 결과", under, {}, book, true, a).layer != 2, "가격 조건 부탁도 2겹을 쓰지 않음");
    Want two; two.limits.push_back({What::Reviews, 5, 1e18}); two.limits.push_back({What::Price, -1e18, 5000});
    check(readScreen(shop("붉은"), kDay, "shop.example", "검색 결과", two, {}, book, true, a).layer != 2, "조건 둘 가운데 둘째 자리만 없어도 2겹을 쓰지 않음");
    check(readScreen(shop("붉은"), kDay, "shop.example", "검색 결과", Want{}, {}, book, true, a).layer == 2, "값을 바라지 않는 부탁은 2겹 그대로");
    Want many; many.sort = What::Reviews;
    check(readScreen(shop("붉은"), kDay, "shop.example", "검색 결과", many, {}, book, true, a).layer == 2, "읽는 법에 있는 값(리뷰 수)을 바라면 2겹 그대로");
    Recipe period; period.values.push_back({"x#0", What::Period, ""}); Want recent; recent.sort = What::Date;
    check(slotsFor(period, recent) && !slotsFor(Recipe{}, recent), "날짜를 바라면 기간 자리로도 됨");
    std::error_code ec; std::filesystem::remove(file, ec);
}
static void confirmChanged() {
    const auto file = tempBook(L"suzune-anysite-changed-test.dat"); Book book(file); book.load();
    const auto ls = readLists(shop("푸른"), kDay); const List* l = named(ls, "푸른 연필 1호"); if (!l) { check(false, "모양 바뀜 준비"); return; }
    book.put(learn(shop("푸른"), *l, "shop.example", "검색 결과")); int asked = 0;
    Ask3 a; a.confirm = [&](const Shown&) { ++asked; return true; };
    const Outcome o = readScreen(shop("붉은", true), kDay, "shop.example", "검색 결과", Want{}, {}, book, true, a);
    check(!o.said.empty() && o.said.front() == "이 사이트 모양이 바뀐 것 같아" && o.layer == 3 && asked == 1, "읽는 법이 깨지면 모양이 바뀐 것 같다고 하고 3겹으로");
    check(book.find("https://shop.example/list") && readWith(shop("붉은", true), *book.find("https://shop.example/list"), kDay).list.cells.size() == 6 && !readWith(shop("붉은", true), *book.find("https://shop.example/list"), kDay).changed, "다시 맞아 한 읽는 법으로 바꿈");
}
static void confirmUnsaved() {  // 맞아 한 목록이라도, 뽑은 읽는 법으로 같은 화면을 다시 읽어 맞지 않으면 저장하지 않는다(다음에 또 물음)
    const auto file = tempBook(L"suzune-anysite-unsaved-test.dat"); Book book(file); book.load();
    Draw d; const int list = d.add(-1, Kind::Other, "", "", "list");
    for (int i = 0; i < 5; ++i) { const int c = d.add(list, Kind::Item); d.link(c, "지어낸 글 " + std::to_string(i + 1), "/a/" + std::to_string(i)); d.text(c, "어제"); }  // 수가 없는 날짜: 값 자리로 다시 찾지 못한다
    Ask3 a; a.confirm = [](const Shown&) { return true; };
    const Outcome o = readScreen(d.p, kDay, "shop.example", "게시판", Want{}, {}, book, true, a);
    check(o.layer == 3 && o.list.cells.size() == 5 && !o.saved && !book.find("https://shop.example/list"), "다시 읽어 맞지 않는 읽는 법은 저장하지 않음");
}
static void confirmPick() {
    const auto file = tempBook(L"suzune-anysite-pick-test.dat"); Book book(file); book.load();
    Draw d; for (int g = 0; g < 5; ++g) { const int box = d.add(-1, Kind::Other); for (int i = 0; i < 4; ++i) { const int c = d.add(box, Kind::Item); d.link(c, "지어낸 묶음" + std::to_string(g) + " 물건 " + std::to_string(i), "/b/" + std::to_string(g * 10 + i)); d.text(c, "1,00" + std::to_string(i) + "원"); } }
    std::string menu; int calls = 0; std::vector<std::string> first;
    Ask3 a; a.pick = [&](const std::string& m) { menu = m; ++calls; return 4; }; a.confirm = [&](const Shown& s) { first.push_back(s.lines.empty() ? "" : s.lines[0]); return false; };
    const Outcome o = readScreen(d.p, kDay, "shop.example", "검색 결과", Want{}, {}, book, true, a);
    check(calls == 1 && o.calls == 1, "차례를 못 정하면 모델이 1회 고름");
    check(menu.find("4. ") != std::string::npos && menu.find("지어낸 묶음3 물건 0") != std::string::npos && menu.find("1,000원") == std::string::npos, "모델에는 목록 이름과 첫 칸 이름만 감");
    check(first.size() == 3 && first[0].rfind("지어낸 묶음3 물건 0", 0) == 0 && first[1].rfind("지어낸 묶음0 물건 0", 0) == 0, "모델이 고른 목록을 먼저 보이고, 나머지는 앱의 차례");
    a.pick = [&](const std::string&) { ++calls; return 9; }; first.clear(); calls = 0;
    const Outcome wrong = readScreen(d.p, kDay, "shop.example", "검색 결과", Want{}, {}, book, true, a);
    check(calls == 1 && wrong.calls == 1 && first.size() == 3 && first[0].rfind("지어낸 묶음0 물건 0", 0) == 0, "모델의 번호가 틀리면 앱의 차례 그대로");
}

// 시험 도구의 한 부탁: 탭은 가짜(Eyes)로, 확인은 B가 정한 정답으로 답한다. 창·네트워크·모델 호출 없음
struct FakeTab : Eyes {
    std::map<std::string, Page> site; std::string at; int opened = 0, waits = 0, reads = 0; long long clock = 0;
    std::function<size_t(int)> upto;  // 몇째 읽기에 앞에서 몇 요소까지 떠 있나. 비면 다 떠 있음
    std::string landed;  // 비지 않으면 연 뒤 탭이 이 주소로 넘어감(사이트가 넘긴 주소)
    std::string play; std::set<std::string> autoplay; int pressed = 0; bool deaf = false;  // deaf: 눌러도 재생되지 않음  // play: 재생 중인 것. autoplay: 열면 바로 재생되는 주소. 이름이 "재생"인 칸을 누르면 재생된다
    bool open(const std::string& u) override { ++opened; at = u; play = autoplay.count(u) ? u : ""; return site.count(u) != 0; }
    See where(std::string& u) override { u = landed.empty() ? at : landed; return See::Ok; }
    See read(Page& p) override {
        if (waits > 0) { --waits; return See::Wait; }
        p = site[at]; p.url = at; if (upto) p.nodes.resize((std::min)(p.nodes.size(), upto(reads))); ++reads; return See::Ok;
    }
    bool press(size_t i, bool) override { const Page& p = site[at]; if (i >= p.nodes.size()) return false; ++pressed; if (p.nodes[i].name == "재생" && !deaf) play = at; return true; }
    bool write(size_t, const std::string&) override { return false; }
    bool enter(size_t) override { return false; }
    bool choose(size_t, const std::string&) override { return false; }
    bool back() override { return false; }
    void scroll(size_t) override {}
    std::string playing() override { return play; }
    long long ms() override { return clock; }
    void nap(int ms) override { clock += ms; }
};
static rules::Rule ruleOf(const std::string& conds) { std::string why; auto m = rules::read("X\t" + conds + "\n", why); return m.count("X") ? m["X"] : rules::Rule{}; }
static const rules::Rule kNews = ruleOf("이름 1 소식"), kOdd = ruleOf("이름 1 엉뚱");
static void trialRun() {
    std::string bad1;
    const auto js = trial::jobs("# 주석\nT01\tedge\t검색 결과\thttps://shop.example/list?q=1\t의자|소식\tprice 작은\nT02\tchrome\t검색 결과\thttps://shop.example/list?q=2\t-\t-\n", bad1);
    check(bad1.empty() && js.size() == 2 && js[0].find.size() == 2 && js[0].want.sort == What::Price && !js[0].want.big && js[1].find.empty() && !js[1].want.sort, "목록: 번호, 브라우저, 화면 종류, 주소, 찾을 말, 순서");
    std::string bad2; check(trial::jobs("T01\tfirefox\t검색 결과\thttps://shop.example/\t-\t-\n", bad2).empty() && !bad2.empty(), "틀린 줄이 있으면 하나도 하지 않음");

    const auto file = tempBook(L"suzune-anysite-trial-test.dat"); Book book(file); book.load();
    FakeTab tab; tab.site["https://shop.example/list?q=1"] = board("푸른"); tab.site["https://shop.example/list?q=2"] = board("붉은"); tab.waits = 2;
    Gate gate; gate.robotsOf = [](const Url&) { return std::string(); }; int kept = 0;
    const trial::Row a = trial::one(tab, gate, js[1], book, &kNews, kDay, [&](const Page&) { ++kept; });
    check(a.fail.empty() && a.layer == 3 && a.asked == 2 && a.saved && a.cells == 5 && a.site == "shop.example" && kept == 1 && a.calls == 0, "처음: 다 뜰 때까지 기다려 읽고, 답 규칙으로 확인받아 저장. 모델 0회");
    trial::Job again = js[1]; again.url = "https://shop.example/list?q=1";
    const trial::Row b = trial::one(tab, gate, again, book, &kOdd, kDay, [&](const Page&) { ++kept; });
    check(b.fail.empty() && b.layer == 2 && b.asked == 0 && b.cells == 5, "같은 사이트·화면 종류의 두 번째 부탁은 묻지 않음");
    trial::Job inner = js[1]; inner.url = "http://127.0.0.1/list"; const int before = tab.opened;
    const trial::Row c = trial::one(tab, gate, inner, book, nullptr, kDay, [&](const Page&) { ++kept; });
    check(!c.fail.empty() && tab.opened == before, "가는 곳 규칙이 막는 주소는 열지 않음");
    trial::Job other = js[1]; other.screen = "게시판"; other.url = "https://shop.example/board"; tab.site[other.url] = board("붉은");  // 배운 주소 꼴(/list?q=*)에 맞지 않는 주소
    const trial::Row d = trial::one(tab, gate, other, book, nullptr, kDay, [&](const Page&) { ++kept; });
    check(d.layer == 0 && d.opened && d.asked == 3 && d.said == "이 사이트 목록은 아직 못 읽어", "규칙이 없는 부탁은 3개 모두 아니야");
    tab.waits = 1000; const trial::Row e = trial::one(tab, gate, other, book, nullptr, kDay, [&](const Page&) { ++kept; });
    check(e.fail == "읽지 못함" && tab.clock - 0 > 0 && e.ms <= 125000, "2분 안에 다 뜨지 않으면 읽지 못함");
    std::error_code ec; std::filesystem::remove(file, ec);
}

// 다 뜬 뒤에 읽는다: 요소 수가 한동안 그대로일 때까지 기다리고, 2분 상한에 닿으면 그때 화면을 읽되 다 뜨지 않았을 수 있다고 남긴다
static void trialSettle() {
    const auto file = tempBook(L"suzune-anysite-trial-settle-test.dat"); Book book(file); book.load();
    FakeTab tab; tab.site["https://shop.example/list?q=2"] = board("붉은"); const size_t full = tab.site["https://shop.example/list?q=2"].nodes.size();
    Gate gate; gate.robotsOf = [](const Url&) { return std::string(); };
    std::string bj; const auto js = trial::jobs("T01\tedge\t검색 결과\thttps://shop.example/list?q=2\t-\t-\n", bj);
    size_t kept = 0; auto keep = [&](const Page& p) { kept = p.nodes.size(); };
    tab.upto = [](int k) { return static_cast<size_t>(k < 6 ? 1 + k * 2 : 100000); };  // 3초 동안 늘다가 멈춤
    const trial::Row a = trial::one(tab, gate, js[0], book, &kNews, kDay, keep);
    check(a.fail.empty() && kept == full && a.cells == 5 && a.note.empty() && a.ms >= 6000 && a.ms < 20000, "요소 수가 늘다가 멈추면 멈춘 뒤의 화면을 읽음");
    std::error_code ec; std::filesystem::remove(file, ec); book.load();
    tab.reads = 0; tab.upto = [full](int k) { return full - static_cast<size_t>(k % 2); };  // 끝내 안정되지 않음
    const trial::Row b = trial::one(tab, gate, js[0], book, nullptr, kDay, keep);
    check(b.fail.empty() && kept >= full - 1 && b.note == "다 뜨지 않았을 수 있음" && b.ms >= 120000 && b.ms <= 125000, "2분 안에 안정되지 않으면 그때 화면을 읽고 다 뜨지 않았을 수 있다고 남김");
    tab.reads = 0; tab.upto = [full](int k) { return k < 6 ? full : k == 6 ? full - 1 : full - 2; };  // 3초 동안 그대로이다가 줄고 멈춤
    const trial::Row d = trial::one(tab, gate, js[0], book, nullptr, kDay, keep);
    check(d.fail.empty() && kept == full - 2 && d.note.empty() && d.ms >= 6500, "요소 수가 줄어도 다시 재고, 줄어든 뒤 멈춘 화면을 읽음");
    tab.reads = 0; tab.upto = nullptr; tab.landed = "http://127.0.0.1/list"; kept = 0;
    const trial::Row e = trial::one(tab, gate, js[0], book, nullptr, kDay, keep);
    check(e.fail.rfind("가는 곳 규칙: ", 0) == 0 && kept == 0 && e.layer == 0, "연 뒤 넘어간 주소가 막히는 곳이면 읽지 않고 멈춤");
    tab.landed.clear();
    const trial::Row c = trial::one(tab, gate, js[0], book, nullptr, kDay, keep);
    check(c.fail.empty() && kept == full && c.note.empty() && c.ms >= 3000 && c.ms < 5000, "처음부터 안정된 화면은 안정을 확인하는 만큼만 기다림");
    std::filesystem::remove(file, ec);
}

// 처음 한 번 묻는 곳(검색·학습 로봇만 막은 곳)은 묻는 곳 목록의 허락 칸이 "예"인 사이트만 연다(v9 §3-3, §9). 창·네트워크 없음
static void trialAsk() {
    std::string bad1;
    const auto ok = trial::allowedSites("# 번호\t브라우저\t사이트\t주소\t부탁\t초\t허락\t답\t끝난 주소\t끝난 글\n"
        "T04\tedge\t가게\thttps://www.blue.example/s?q=1\t목록 화면 저장\t1\t예\t못 함\t-\t-\n"
        "T05\tedge\t가게\thttps://red.example/list\t목록 화면 저장\t1\t-\t못 함\t-\t-\n", bad1);
    check(bad1.empty() && ok.size() == 1 && ok.count("blue.example"), "허락 칸이 예인 줄의 사이트만");
    std::string bad2; check(trial::allowedSites("T04\tedge\thttps://www.blue.example/\n", bad2).empty() && !bad2.empty(), "허락 칸이 없는 목록은 틀림");
    std::string bad3; trial::allowedSites("# 번호\t주소\t허락\nT04\t주소 아님\t예\n", bad3); check(!bad3.empty(), "주소가 틀린 줄이 있으면 틀림");

    const auto file = tempBook(L"suzune-anysite-trial-ask-test.dat"); Book book(file); book.load();
    FakeTab tab; tab.site["https://www.blue.example/s?q=1"] = board("푸른"); tab.site["https://red.example/list"] = board("붉은");
    Gate gate; gate.robotsOf = [](const Url&) { return std::string("User-agent: *\nAllow: /\n\nUser-agent: GPTBot\nDisallow: /\n"); }; gate.agreed = ok;
    std::string bj; const auto js = trial::jobs("T04\tedge\t검색 결과\thttps://www.blue.example/s?q=1\t-\t-\nT05\tedge\t검색 결과\thttps://red.example/list\t-\t-\n", bj);
    const trial::Row a = trial::one(tab, gate, js[0], book, &kNews, kDay, [](const Page&) {});
    check(a.fail.empty() && tab.opened == 1 && a.cells == 5, "허락한 묻는 곳은 연다");
    const trial::Row b = trial::one(tab, gate, js[1], book, &kNews, kDay, [](const Page&) {});
    check(b.fail == "가는 곳 규칙: 로봇 안내(처음 한 번 묻기)" && tab.opened == 1, "허락하지 않은 묻는 곳은 열지 않는다");
    Gate open; open.robotsOf = [](const Url&) { return std::string("User-agent: ChatGPT-User\nDisallow: /\n"); }; open.agreed = ok;
    const trial::Row c = trial::one(tab, open, js[0], book, nullptr, kDay, [](const Page&) {});
    check(!c.fail.empty() && tab.opened == 1, "열기만 하는 곳은 허락이 있어도 열지 않는다");
    // B 저장 R1: 로봇 안내의 판정 종류를 실패 글로 가른다. robots 글은 지어낸 것
    Gate star; star.robotsOf = [](const Url&) { return std::string("User-agent: *\nDisallow: /s\n"); };
    Gate user; user.robotsOf = [](const Url&) { return std::string("User-agent: Claude-User\nDisallow: /s\n"); };
    const trial::Row d1 = trial::one(tab, star, js[0], book, nullptr, kDay, [](const Page&) {}), d2 = trial::one(tab, user, js[0], book, nullptr, kDay, [](const Page&) {});
    check(d1.fail == "가는 곳 규칙: 로봇 안내(처음 한 번 묻기)" && d2.fail == "가는 곳 규칙: 로봇 안내(열기만)" && tab.opened == 1, "* 만 막음은 처음 한 번 묻기, Claude-User 를 막음은 열기만으로 실패 글이 다름");
    // v13 §5-2 받지 못했을 때: 5xx·망 오류(robotsOf 가 nullopt)면 사이트 전체를 거절로 보고 열기만. 기억하지 않아 다음 부탁에서 다시 읽는다
    bool down = true; int read = 0; Gate flaky; flaky.robotsOf = [&](const Url&) -> std::optional<std::string> { ++read; if (down) return std::nullopt; return std::string("User-agent: *\nAllow: /\n"); };
    const trial::Row e1 = trial::one(tab, flaky, js[0], book, nullptr, kDay, [](const Page&) {});
    check(e1.fail == "가는 곳 규칙: 로봇 안내(받지 못함)" && e1.said == "사이트 안내를 읽지 못해서 열어 주기까지만 할게." && tab.opened == 1, "robots.txt 를 받지 못하면 열기만: 실패 글은 R1 둘과 다르고, 명세의 말을 함");
    check(flaky.see("https://www.blue.example/a").why == "로봇 안내(받지 못함)" && read == 2, "받지 못함은 기억하지 않음: 다시 보면 다시 읽음");
    down = false; const trial::Row e2 = trial::one(tab, flaky, js[0], book, nullptr, kDay, [](const Page&) {});
    check(e2.fail.empty() && e2.said.find("사이트 안내") == std::string::npos && tab.opened == 2 && read == 3, "받지 못한 뒤 다음 부탁에서 200 이 오면 그 글로 판정해 연다");
    Gate empty; empty.robotsOf = [](const Url&) { return std::string(); };
    check(empty.see("https://www.blue.example/a").place == Place::Normal, "빈 글(4xx: 파일 없음)은 지금처럼 거절로 보지 않음");
    std::error_code ec; std::filesystem::remove(file, ec);
}

// 1겹 앞부분 일치를 저장 화면으로 잰다(W-16): 화면 글에 통째로 있으면 그대로, 칸 이름이 앞부분이고 값이 칸에 있으면 앞부분 일치
static void prefixScreen() {
    const std::string ld = "<script type=\"application/ld+json\">[{\"@type\":\"Product\",\"name\":\"푸른 연필 1호\",\"offers\":{\"price\":\"1200\"}},"
        "{\"@type\":\"Product\",\"name\":\"푸른 연필 2호 HB 12자루\",\"offers\":{\"price\":\"2200\"}},"
        "{\"@type\":\"Product\",\"name\":\"푸른 연필 3호 HB\",\"offers\":{\"price\":\"9999\"}},"
        "{\"@type\":\"Product\",\"name\":\"지어낸 지우개\",\"offers\":{\"price\":\"500\"}}]</script>";
    const meta::Found f = prefix::match(ld, shop("푸른"), kDay);
    check(f.items.size() == 4, "적어 둔 상품 넷을 차례대로 냄");
    if (f.items.size() != 4) return;
    check(f.items[0].shown && !f.items[0].prefix && f.items[0].name == "푸른 연필 1호", "이름이 화면 글에 통째로 있으면 그대로");
    check(f.items[1].shown && f.items[1].prefix && f.items[1].name == "푸른 연필 2호" && f.items[1].listed == "푸른 연필 2호 HB 12자루", "칸 이름이 앞부분이고 가격이 그 칸에 있으면 앞부분 일치");
    check(!f.items[2].shown && !f.items[3].shown, "가격이 다르거나 화면에 없는 것은 쓰지 않음");
    const std::vector<meta::ScreenCell> cs = prefix::cells(shop("푸른"), readLists(shop("푸른"), kDay));
    check(!cs.empty() && cs[0].name == "푸른 연필 1호" && cs[0].text.find("1,200원") != std::string::npos && cs[0].text.find("2,200원") == std::string::npos, "칸 글은 그 칸 안의 글만");
    // 저장 화면 파일의 꼴: 주소, 제목, [요소] 뒤 탭 8칸(번호, 부모, 종류, 이름표, 이름, 값·주소, 켜짐 네 자리, y)
    std::istringstream file("https://shop.example/list\n시험\n[요소]\n0\t-1\t" + std::to_string(static_cast<int>(Kind::Link)) + "\t\t푸른 연필 1호\thttps://shop.example/i\t1011\t40\n1\t0\t" + std::to_string(static_cast<int>(Kind::Text)) + "\t\t1,200원\t\t1010\t41\n");
    Page p; check(prefix::load(file, p) && p.url == "https://shop.example/list" && p.nodes.size() == 2 && p.nodes[0].kind == Kind::Link && p.nodes[0].url == "https://shop.example/i" && p.nodes[0].click && p.nodes[1].parent == 0 && p.nodes[1].y == 41, "저장 화면 파일을 읽음");
    std::istringstream none("https://a/\n제목\n"); Page q; check(!prefix::load(none, q), "[요소]가 없으면 읽지 못함");
    check(prefix::shownText(p).find("1,200원") != std::string::npos, "보이는 글");
}

// 화면 종류 저장 뒤 쓸지(v11 §9): 두 화면이 다르고, 다 떴고, 배운 읽는 법으로 확인 화면에 칸이 나오고, 칸 이름이 절반 넘게 겹치지 않아야 쓴다
static Page renamed(Page p, int from, const std::string& tag) {  // shop("푸른")의 from호부터 이름을 tag 로 바꾼다
    for (Node& n : p.nodes) for (int i = from; i <= 6; ++i) { const std::string a = "푸른 연필 " + std::to_string(i) + "호"; if (n.name == a) n.name = tag + " 연필 " + std::to_string(i) + "호"; }
    return p;
}
static void savedCheck() {
    std::string b1; const auto ps = saved::pairs("# 머리\nS1\t가게\t검색 결과\thttps://shop.example/list?q=1\thttps://shop.example/list?q=2\n", b1);
    check(b1.empty() && ps.size() == 1 && ps[0].screen == "검색 결과" && ps[0].check == "https://shop.example/list?q=2", "저장 목록: 번호, 곳, 화면 종류, 배우기·확인 주소");
    std::string b2, b3, b4;
    check(saved::pairs("S1\t가게\t검색 결과\thttps://shop.example/a\thttps://shop.example/a\n", b2).empty() && !b2.empty(), "두 주소가 같으면 틀림");
    check(saved::pairs("S1\t가게\t검색 결과\thttps://shop.example/a\thttps://shop.example/b\nS1\t가게\t게시판\thttps://shop.example/c\thttps://shop.example/d\n", b3).empty() && !b3.empty(), "번호가 겹치면 틀림");
    check(saved::pairs("S1\t가게\t검색 결과\t주소 아님\thttps://shop.example/b\n", b4).empty() && !b4.empty(), "주소가 틀리면 틀림");

    Page a = shop("푸른"); a.url = "https://shop.example/list?q=1";
    auto at = [](Page p) { p.url = "https://shop.example/list?q=2"; return p; };
    const saved::Fit other = saved::best(a, at(shop("붉은")), kDay, "검색 결과");
    check(other.list >= 0 && other.learned == 6 && other.cells == 6 && other.same == 0 && saved::verdict(false, "", "", other).empty(), "다른 내용의 같은 꼴 화면: 확인 칸 6, 겹침 0 → 씀");
    { const auto lb = readLists(at(shop("붉은")), kDay); check(other.seen >= 0 && static_cast<size_t>(other.seen) < lb.size() && lb[static_cast<size_t>(other.seen)].cells[0].name == "붉은 연필 1호", "확인 화면에서 읽은 칸이 든 목록의 번호(고르기의 확인 목록)"); }
    const saved::Fit same = saved::best(a, at(shop("푸른")), kDay, "검색 결과");
    check(same.cells == 6 && same.same == 6 && saved::verdict(false, "", "", same) == "배운 목록과 확인 화면의 칸 이름이 절반 넘게 겹침", "같은 내용을 두 번 저장: 겹침 6/6 → 쓰지 않음");
    const saved::Fit half = saved::best(a, at(renamed(shop("푸른"), 4, "붉은")), kDay, "검색 결과");
    check(half.same == 3 && saved::verdict(false, "", "", half).empty(), "겹침이 딱 절반(3/6)이면 씀");
    const saved::Fit more = saved::best(a, at(renamed(shop("푸른"), 5, "붉은")), kDay, "검색 결과");
    check(more.same == 4 && !saved::verdict(false, "", "", more).empty(), "절반을 넘으면(4/6) 쓰지 않음");
    Draw d; d.text(-1, "목록 없음"); const saved::Fit none = saved::best(a, at(d.p), kDay, "검색 결과");
    check(none.cells == 0 && saved::verdict(false, "", "", none) == "확인 화면에서 칸 0", "확인 화면에서 칸이 안 나오면 쓰지 않음");
    check(saved::verdict(true, "", "", other) == "두 화면 파일이 같음(sha256 같음)", "두 파일이 같으면 쓰지 않음");
    check(saved::verdict(false, "", "다 뜨지 않았을 수 있음", other) == "다 뜨지 않았을 수 있음", "다 뜨지 않았을 수 있음 알림이 있으면 쓰지 않음");
    check(saved::verdict(false, "열지 못함", "", other) == "저장 안 됨: 열지 못함", "저장하지 못한 화면");
    // ⑩ 확인 화면의 주소 꼴: 배울 화면 도착 주소의 꼴에 맞고, 다른 화면 종류 꼴이 더 잘 맞지 않아야 씀
    check(!saved::sameShape("https://wiki.example/wiki/분류:가", "https://wiki.example/wiki/분류%3A나", {}) && saved::verdict(false, "", "", other, false) == "확인 화면의 주소 꼴이 다름", "쌍점을 %3A로 쓴 확인 화면은 꼴이 달라 쓰지 않음");
    check(saved::sameShape("https://shop.example/list?q=1", "https://shop.example/list?q=2&page=2", {"https://shop.example/board?id=1"}), "질의 열쇠가 더 붙은 확인 화면은 씀");
    check(!saved::sameShape("https://shop.example/list", "https://shop.example/list?cat=3", {"https://shop.example/list?cat=1"}), "다른 화면 종류의 꼴이 더 잘 맞으면 쓰지 않음");
    // 권함 1: 고른 본 목록만 본다. 권함 2: 겹침의 분모는 배운 칸 수
    const saved::Fit only = saved::best(a, at(shop("붉은")), kDay, "검색 결과", 99); check(only.list < 0 && only.cells == 0, "고른 목록 번호가 없으면 다른 목록으로 바꾸지 않음");
    check(saved::fresh({0, 6, 3, 3}) && !saved::fresh({0, 4, 8, 3}), "겹침은 배운 칸 수의 절반과 견줌(확인 칸 수와 다를 때)");
    // B r3 권함 G16: 확인 주소가 자기 꼴과 다른 종류 꼴에 똑같이 맞으면 씀(더 잘 맞을 때만 안 씀)
    check(saved::sameShape("https://shop.example/list?cat=1", "https://shop.example/list?cat=2", {"https://shop.example/list?cat=3"}), "다른 종류 꼴에 똑같이 맞으면 씀");
    // B r3 권함 E11: 고르기를 주지 않고 목록이 여럿이면, 겹침이 절반 넘는 큰 목록보다 칸이 적어도 쓸 수 있는 목록을 고른다
    Page wide = board("푸른"); wide.url = "https://shop.example/list?q=1";
    Page next = board("푸른"); next.url = "https://shop.example/list?q=2"; for (Node& n : next.nodes) if (n.name.rfind("푸른 소식", 0) == 0) n.name = "붉은" + n.name.substr(std::string("푸른").size());
    const saved::Fit pick = saved::best(wide, next, kDay, "게시판");
    check(pick.list >= 0 && saved::fresh(pick) && pick.cells == 5 && saved::verdict(false, "", "", pick).empty(), "겹친 큰 목록(의자 6, 추천 7)보다 새 내용의 작은 목록(소식 5)을 고름");
    { const auto lb = readLists(next, kDay); check(pick.seen >= 0 && lb[static_cast<size_t>(pick.seen)].cells[0].name == "붉은 소식 1", "고른 목록의 확인 목록 번호는 확인 화면의 소식 목록"); }
}

static void shapeLonger() { check(recipe::shapeOf("https://shop.example/s/smarttv", {"tv"}) == "shop.example/s/smarttv" && recipe::shapeOf("https://shop.example/s/tv", {"tv"}) == "shop.example/s/*", "찾을 말을 품은 더 긴 조각은 그대로 둠(권함 2)"); }
// B 라운드 1 판정 ⑦·⑧과 찾은 말 비우기: 화면 종류는 호스트마다 셋, 같은 화면 종류 이름의 다른 꼴은 서로 지우지 않음, 찾은 말은 꼴에 남지 않음
static void recipeHosts() {
    const auto file = tempBook(L"suzune-anysite-hosts-test.dat"); Book book(file); book.load(); int in = 0;
    for (const char* h : {"https://a.x.example", "https://b.x.example"}) for (const char* path : {"/list", "/rank", "/item/1"}) in += book.put(learnAt(std::string(h) + path, path));
    check(in == 6 && book.find("https://a.x.example/rank") && book.find("https://b.x.example/item/7"), "같은 등록 도메인의 두 호스트에 셋씩, 여섯이 들어감");
    check(!book.put(learnAt("https://a.x.example/board", "게시판")) && !book.put(learnAt("https://b.x.example/board", "게시판")), "한 호스트의 넷째는 거절");
    Book same(file); same.load(); std::error_code ec; std::filesystem::remove(file, ec); same.load();
    check(same.put(learnAt("https://s.shop.example/search?q=1", "검색 결과")) && same.put(learnAt("https://s.shop.example/find?k=1", "검색 결과")), "같은 화면 종류 이름의 다른 꼴 둘을 넣음");
    const Recipe* s1 = same.find("https://s.shop.example/search?q=2"); const Recipe* s2 = same.find("https://s.shop.example/find?k=2");
    check(s1 && s2 && s1 != s2 && s1->where == "s.shop.example/search?q=*" && s2->where == "s.shop.example/find?k=*", "같은 화면 종류 이름이어도 꼴이 다르면 서로 지우지 않음");

    check(recipe::shapeOf("https://wiki.example/w/%EA%BA%BE") == "wiki.example/w/*", "%만 든 조각(수 없음)도 비움");
    Page p = shop("푸른"); p.url = "https://e.shop.example/search/Blue-Pencil"; const auto ls = readLists(p, kDay); const List* l = named(ls, "푸른 연필 1호");
    const Recipe r = l ? learn(p, *l, "shop.example", "검색 결과", {"blue pencil"}) : Recipe{};
    check(r.where == "e.shop.example/search/*" && r.where.find("pencil") == std::string::npos, "찾을 말과 같은 경로 조각은 꼴에서 비움");
    check(recipe::shapeOf("https://e.shop.example/search/eraser") == "e.shop.example/search/eraser" && recipe::shapeOf("https://e.shop.example/search/eraser", {"Eraser"}) == "e.shop.example/search/*", "찾을 말이 아닌 낱말 조각은 그대로");
    Book words(file); words.load(); Ask3 yes; yes.confirm = [](const Shown&) { return true; };
    const Outcome first = readScreen(p, kDay, "shop.example", "검색 결과", Want{}, {"blue pencil"}, words, true, yes);
    Page q = shop("붉은"); q.url = "https://e.shop.example/search/eraser"; Ask3 no; no.confirm = [](const Shown&) { return false; };
    const Outcome next = readScreen(q, kDay, "shop.example", "검색 결과", Want{}, {"eraser"}, words, true, no);
    check(first.saved && next.layer == 2 && next.list.cells.size() == 6, "찾을 말이 다른 뒤 부탁도 같은 꼴로 2겹을 씀");

    Recipe boxed = r; boxed.box = 0; boxed.boxes = 2; std::string line = write({boxed}); std::vector<Recipe> back;
    check(parse(line, back) && back.size() == 1, "묶음 차례 0/2 는 읽음");
    const size_t at = line.find("\t0/2\t"); if (at != std::string::npos) line.replace(at, 5, "\t2/2\t");
    check(at != std::string::npos && !parse(line, back), "묶음 차례가 묶음 수보다 작지 않으면 파일을 받지 않음");

    Book full(file); std::filesystem::remove(file, ec); full.load();
    for (const char* path : {"/a", "/b", "/c"}) full.put(learnAt(std::string("https://f.shop.example") + path, path));
    Page more = shop("푸른"); more.url = "https://f.shop.example/d";
    const Outcome o = readScreen(more, kDay, "shop.example", "검색 결과", Want{}, {}, full, true, yes);
    check(o.layer == 3 && !o.saved && std::find(o.said.begin(), o.said.end(), "이 사이트는 화면 종류를 더 배우지 못했어") != o.said.end(), "넷째 화면 종류를 넣지 못하면 더 배우지 못했다고 말함");
    std::filesystem::remove(file, ec);
}

// 3겹 확인의 답 규칙(v12 §9): B가 쓰는 규칙 파일을 읽어 보인 3칸에 적용한다. 규칙은 모두 지어낸 것이다
static Cell cellOf(const std::string& name, std::vector<Value> vs = {}) { Cell c; c.name = name; c.values = std::move(vs); return c; }
static Shown seenOf(std::vector<Cell> cells, int total) { Shown s; s.no = 1; s.cells = std::move(cells); s.total = total; return s; }
static void answerRules() {
    std::string why0;
    const auto rs = rules::read("# 지어낸 규칙\nR1\t이름 2 의자|소파\t빼기 중고|대여\t값 3 price\t이름표 1 리뷰|후기\t칸수 5\t범위 price 1000 20000\nR2\t이름 1 Cafe\xCC\x81 라테\nR3\t값 1 date|period\t범위 date 2026-12-01 2026-12-31\n", why0);
    check(why0.empty() && rs.size() == 3 && rs.at("R1").conds.size() == 6 && rs.at("R2").conds.size() == 1, "규칙 파일: 한 줄에 번호 하나와 조건 여럿");
    const Value p1{What::Price, "9,901원", "", 9901, 9901}, p2{What::Price, "12,000원", "", 12000, 12000}, rv{What::Reviews, "(12)", "리뷰", 12, 12};
    const Shown good = seenOf({cellOf("푸른 의자 1", {p1, rv}), cellOf("푸른 소파", {p2}), cellOf("탁자", {p1})}, 6);
    const rules::Rule& r1 = rs.at("R1");
    check(rules::met(r1, good) == std::vector<int>{1, 2, 3, 4, 5, 6} && rules::fits(r1, good), "조건 ①~⑥이 모두 맞으면 맞아");
    auto only = [&](Shown s, int no, const char* what) { std::vector<int> want; for (int i = 1; i <= 6; ++i) if (i != no) want.push_back(i); check(rules::met(r1, s) == want && !rules::fits(r1, s), what); };
    Shown s = good; s.cells[1].name = "푸른 탁자"; only(s, 1, "① 이름에 든 말이 N칸보다 적으면 그 조건만 틀림");
    s = good; s.cells[2].name = "대여 탁자"; only(s, 2, "② 이름에 없어야 할 말이 한 칸에라도 있으면 틀림");
    s = good; s.cells[2].values.clear(); only(s, 3, "③ 값 종류가 N칸보다 적으면 틀림");
    s = good; s.cells[0].values[1].label = "별점"; only(s, 4, "④ 값 이름표에 든 말이 없으면 틀림");
    s = good; s.total = 4; only(s, 5, "⑤ 후보 전체 칸 수가 하한보다 적으면 틀림");
    s = good; s.cells[1].values[0].num = 25000; only(s, 6, "⑥ 보인 값 하나라도 범위 밖이면 틀림");
    const rules::Rule two = ruleOf("이름표 2 리뷰|후기"); s = good; check(!rules::fits(two, s), "④ 이름표에 든 말이 N칸보다 적으면 틀림");
    s.cells[1].values.push_back({What::Reviews, "(3)", "후기", 3, 3}); check(rules::fits(two, s), "④ N칸 이상의 값 이름표에 말 하나라도 있으면 맞음");
    s = good; s.cells.resize(1); check(rules::met(r1, s) == std::vector<int>{2, 4, 5, 6}, "보인 칸이 N보다 적으면 칸 수 조건은 틀림");
    const Shown cafe = seenOf({cellOf("[CAF\xC3\x89] 라테!")}, 1);
    check(rules::fits(rs.at("R2"), cafe), "정규화: NFC, 소문자, 글자·숫자만(띄어쓰기·기호 무시)");
    check(!rules::fits(rs.at("R2"), seenOf({cellOf("카페 모카")}, 1)), "정규화해도 다른 말은 틀림");
    const Value d1{What::Date, "2026.12.11", "", static_cast<double>(daysOf(2026, 12, 11) * 1440), 0}, d2{What::Period, "12.31~1.2", "", static_cast<double>(daysOf(2026, 12, 31) * 1440 + 600), static_cast<double>(daysOf(2027, 1, 2) * 1440)}, d3{What::Date, "2027.1.1", "", static_cast<double>(daysOf(2027, 1, 1) * 1440), 0};
    check(rules::fits(rs.at("R3"), seenOf({cellOf("가", {d1}), cellOf("나", {d2})}, 2)), "③ 종류 목록은 하나라도, ⑥ 날짜 범위는 끝날 하루 전체를 넣음");
    check(rules::met(rs.at("R3"), seenOf({cellOf("가", {d1}), cellOf("나", {d3})}, 2)) == std::vector<int>{1}, "⑥ 범위 밖 날짜");
    const Value early{What::Period, "11.28~12.2", "", static_cast<double>(daysOf(2026, 11, 28) * 1440), static_cast<double>(daysOf(2026, 12, 2) * 1440)},
                out{What::Period, "11.1~11.30", "", static_cast<double>(daysOf(2026, 11, 1) * 1440), static_cast<double>(daysOf(2026, 11, 30) * 1440)};
    check(rules::fits(rs.at("R3"), seenOf({cellOf("가", {early})}, 1)), "⑥ 기간 값은 범위와 겹치면 맞음(범위 앞에서 시작해 범위 안에서 끝남, 앱의 조건 거르기와 같음)");
    check(rules::met(rs.at("R3"), seenOf({cellOf("가", {d1}), cellOf("나", {out})}, 2)) == std::vector<int>{1}, "⑥ 범위와 겹치지 않는 기간 값은 틀림(끝날이 범위 하루 앞)");
    check(!rules::fits(ruleOf("범위 price 1 9"), seenOf({cellOf("가", {d1}), cellOf("나")}, 2)), "⑥ 범위 종류의 값이 보인 칸에 하나도 없으면 틀림");
    for (const char* broken : {"", "# 주석만\n", "R1\n", "R1\t모양 3 의자\n", "R1\t이름 두 의자\n", "R1\t이름 4 의자\n", "R1\t이름 1 |\n", "R1\t값 1 money\n", "R1\t칸수 0\n",
                               "R1\t범위 price - -\n", "R1\t범위 price 3 1\n", "R1\t범위 date 2026-13-01 -\n", "R1\t이름 1 의자\nR1\t칸수 3\n", "R1\t이름 1 의자\t\n"}) {
        std::string why; check(rules::read(broken, why).empty() && !why.empty(), (std::string("틀린 규칙 파일은 하나도 읽지 않음: ") + broken).c_str());
    }
    std::string why1; const auto bom = rules::read("\xEF\xBB\xBFR1\t칸수 3\nR2\t칸수 1\n", why1);
    check(why1.empty() && bom.size() == 2 && bom.count("R1") && bom.count("R2"), "첫머리의 UTF-8 BOM은 떼고 읽음(첫 규칙의 번호가 그대로)");
    const std::set<std::string> ids = {"R1", "R2"}; std::string why2, why3;
    check(rules::read("R1\t칸수 3\nR9\t칸수 1\n", why2, &ids).empty() && why2 == "2째 줄: 목록에 없는 번호", "목록에 없는 번호의 규칙이 있으면 줄 번호만 알리고 하나도 읽지 않음");
    check(rules::read("R1\t칸수 3\n", why3, &ids).size() == 1 && why3.empty(), "목록의 번호만 있으면 읽음(규칙 없는 부탁은 있어도 됨)");
}

// 답 규칙을 3겹 흐름에 잇는다: 묻는 차례대로 규칙을 적용하고, 맞는 첫 후보에 맞아. 결과에는 차례·답·맞은 조건 번호만 남는다(규칙 글·화면 글 없음)
static void trialRules() {
    const auto file = tempBook(L"suzune-anysite-trial-rules-test.dat"); Book book(file); book.load();
    FakeTab tab; tab.site["https://shop.example/list?q=1"] = board("푸른"); tab.site["https://shop.example/list?q=2"] = board("붉은"); tab.site["https://shop.example/board"] = board("붉은");
    Draw empty; empty.text(empty.add(-1, Kind::Other), "지어낸 빈 화면"); tab.site["https://shop.example/list?q=3"] = empty.p;
    Gate gate; gate.robotsOf = [](const Url&) { return std::string(); }; auto keep = [](const Page&) {};
    std::string bj; const auto js = trial::jobs("T01\tedge\t검색 결과\thttps://shop.example/list?q=1\t-\t-\nT02\tedge\t검색 결과\thttps://shop.example/list?q=2\t-\t-\n"
        "T03\tedge\t게시판\thttps://shop.example/board\t-\t-\nT04\tedge\t검색 결과\thttps://shop.example/list?q=2\t-\tprice 작은\nT05\tedge\t검색 결과\thttps://shop.example/list?q=3\t-\t-\n", bj);
    const rules::Rule news = ruleOf("값 3 date\t이름 2 소식\t칸수 5"), chairs = ruleOf("이름 1 의자");
    const trial::Row a = trial::one(tab, gate, js[0], book, &news, kDay, keep);
    check(a.layer == 3 && a.saved && a.asks.size() == 2 && !a.asks[0].yes && a.asks[1].yes && a.asks[1].no == 2, "규칙에 맞는 후보 하나: 앞 후보는 아니야, 맞는 후보에 맞아, 2겹에 저장");
    check(trial::cols(a) == "1,2\t아니야,맞아\t3,1+2+3\t2" && a.miss2 == "맞는 꼴 없음", "결과 칸: 물은 차례, 답, 후보마다 맞은 조건, 규칙에 맞은 후보. 2겹을 못 쓴 까닭");
    const trial::Row b = trial::one(tab, gate, js[1], book, &chairs, kDay, keep);
    check(b.layer == 2 && b.asks.empty() && trial::cols(b) == "-\t-\t-\t-" && b.miss2.empty(), "저장된 읽는 법은 뒤 부탁에서 묻지 않고 씀");
    const trial::Row c = trial::one(tab, gate, js[2], book, nullptr, kDay, keep);
    check(c.layer == 0 && c.opened && c.asks.size() == 3 && trial::cols(c) == "1,2,3\t아니야,아니야,아니야\t규칙 없음\t-", "규칙이 없는 부탁은 늘 아니야");
    const trial::Row d = trial::one(tab, gate, js[3], book, &news, kDay, keep);
    check(d.miss2 == "값 자리 없음" && d.layer == 0, "2겹을 못 쓴 까닭: 값 자리 없음");
    const trial::Row e = trial::one(tab, gate, js[4], book, &news, kDay, keep);
    check(e.miss2 == "칸 0 또는 값 빔" && e.layer == 0, "2겹을 못 쓴 까닭: 칸 0 또는 값 빔");
    std::error_code ec; std::filesystem::remove(file, ec); book.load();
    const trial::Row f = trial::one(tab, gate, js[0], book, &chairs, kDay, keep);
    check(f.layer == 3 && f.asks.size() == 1 && f.asks[0].yes && trial::cols(f) == "1\t맞아\t1\t1,3" && f.cells == 6, "규칙이 둘 이상 후보에 맞으면 묻는 차례의 첫째에 맞아, 맞은 후보를 모두 적음");
    Recipe boxed = learnAt("https://shop.example/list?q=1", "검색 결과"); boxed.box = 0; boxed.boxes = 2;
    check(readWith(shop("붉은"), boxed, kDay).why == "묶음 수 다름" && readWith(empty.p, learnAt("https://shop.example/list?q=1", "검색 결과"), kDay).why == "칸 0 또는 값 빔", "모양 바뀜의 까닭 둘");
    std::filesystem::remove(file, ec); book.load(); book.put(boxed); Page p = shop("붉은"); p.url = "https://shop.example/list?q=4";
    Ask3 no; no.confirm = [](const Shown&) { return false; };
    check(readScreen(p, kDay, "shop.example", "검색 결과", Want{}, {}, book, true, no).miss2 == "묶음 수 다름", "2겹을 못 쓴 까닭: 묶음 수 다름");
    std::filesystem::remove(file, ec);
}

// "맞아"(또는 2겹) 다음의 일: 고른 칸 열기, 틀기, 끝 확인(v12 §9, §3-5). 누르는 것은 재생 단추 하나이고 안전 판정이 묻지 않는 것일 때만
static Page item(const std::string& url, const std::string& title, bool button) { Draw d; d.p.url = url; d.p.title = title; const int m = d.add(-1, Kind::Other); d.add(m, Kind::Heading, title); if (button) { const int pl = d.add(m, Kind::Other); d.add(pl, Kind::Button, "재생"); d.add(pl, Kind::Button, "음소거"); } return d.p; }  // 재생 단추는 플레이어(미디어 단추 둘 이상) 안에서만 묻지 않는다(safe.hpp)
static void trialFollow() {
    FakeTab tab; Gate gate; gate.robotsOf = [](const Url&) { return std::string(); }; int kept = 0; auto keep = [&](const Page&) { ++kept; };
    List l; for (int i = 1; i <= 4; ++i) { Cell c = cellOf("지어낸 영상 " + std::to_string(i), {{What::Views, "조회 " + std::to_string(i), "", static_cast<double>(i * 10), 0}}); c.url = "https://shop.example/v?id=" + std::to_string(i); l.cells.push_back(c); }
    for (const Cell& c : l.cells) tab.site[c.url] = item(c.url, c.name, true);
    trial::Job j; j.url = "https://shop.example/list"; j.want.sort = What::Views; j.want.big = true;
    j.kind = "pick"; trial::Follow f = trial::follow(tab, gate, j, l, keep);
    check(f.did == "열기" && f.picked == "4" && f.done == "됨" && tab.at == l.cells[3].url && kept == 1, "고르기(1개): 차례의 첫 칸을 열고 고른 것의 주소인지 확인, 화면 저장");
    tab.landed = "https://shop.example/v?id=9"; f = trial::follow(tab, gate, j, l, keep); tab.landed.clear();
    check(f.done == "고른 것의 주소가 아님", "넘어간 주소가 고른 것이 아니면 됐다고 하지 않음");
    tab.landed = "https://shop.example/w?id=4"; f = trial::follow(tab, gate, j, l, keep); tab.landed.clear();
    check(f.done == "고른 것의 주소가 아님", "같은 호스트·같은 값이라도 경로가 다르면 고른 것의 주소가 아님");
    j.want.count = 3; const int opened = tab.opened; f = trial::follow(tab, gate, j, l, keep);
    check(f.did == "보여 주기" && f.picked == "4,3,2" && f.done == "됨" && tab.opened == opened, "고르기(여럿): 열지 않고 차례대로 보여 줌");
    j.want = Want{}; j.kind = "open"; j.find = {"영상 2"}; f = trial::follow(tab, gate, j, l, keep);
    check(f.did == "열기" && f.picked == "2" && f.done == "됨", "이름으로 열기: 찾을 말이 든 칸을 열고 큰 제목에 이름이 있는지 확인");
    tab.site[l.cells[1].url] = item(l.cells[1].url, "다른 글", false); f = trial::follow(tab, gate, j, l, keep);
    check(f.done == "제목에 이름 없음", "제목에 이름이 없으면 됐다고 하지 않음");
    j.find = {"없는 이름"}; f = trial::follow(tab, gate, j, l, keep); check(f.done == "맞는 칸 없음" && f.picked == "-", "찾을 말이 든 칸이 없으면 열지 않음");
    j.find.clear(); j.kind = "play"; tab.pressed = 0; f = trial::follow(tab, gate, j, l, keep);
    check(f.did == "틀기" && f.picked == "1" && f.done == "됨" && tab.pressed == 1, "틀기: 열고, 재생 중이 아니면 재생 단추를 한 번 눌러 재생 중인지 확인");
    tab.autoplay.insert(l.cells[0].url); tab.pressed = 0; f = trial::follow(tab, gate, j, l, keep);
    check(f.done == "됨" && tab.pressed == 0, "열자마자 재생되면 더 누르지 않음");
    tab.autoplay.clear(); { Page two = item(l.cells[0].url, "지어낸 영상 1", true); Draw d; d.p = two; d.add(d.p.nodes[3].parent, Kind::Button, "재생"); tab.site[l.cells[0].url] = d.p; }
    tab.pressed = 0; tab.deaf = true; f = trial::follow(tab, gate, j, l, keep); tab.deaf = false;
    check(f.done == "재생 중이 아님" && tab.pressed == 1, "재생 단추가 둘이어도 한 번만 누르고, 눌러도 재생되지 않으면 됐다고 하지 않음");
    tab.site[l.cells[0].url] = item(l.cells[0].url, "지어낸 영상 1", true);
    { Draw lone; lone.p.url = l.cells[0].url; lone.p.title = "지어낸 영상 1"; lone.add(lone.add(-1, Kind::Other), Kind::Button, "재생"); tab.autoplay.clear(); tab.site[l.cells[0].url] = lone.p; tab.pressed = 0; }
    f = trial::follow(tab, gate, j, l, keep); check(f.done == "재생 중이 아님" && tab.pressed == 0, "플레이어 밖의 재생 단추는 안전 판정이 묻는 것이라 누르지 않음");
    tab.site[l.cells[0].url] = item(l.cells[0].url, "지어낸 영상 1", false); f = trial::follow(tab, gate, j, l, keep);
    check(f.done == "재생 중이 아님", "재생 단추가 없고 재생되지 않으면 됐다고 하지 않음");
    j.kind = "tell"; f = trial::follow(tab, gate, j, l, keep); check(f.did == "알려 주기" && f.done == "이 도구는 하지 않음", "알려 주기는 이 도구가 하지 않음(모델이 줄을 고름)");
    j.kind = "-"; f = trial::follow(tab, gate, j, l, keep); check(f.did == "-" && f.done == "-", "할 일이 없는 부탁(화면 저장)은 읽기까지만");
    List blocked = l; blocked.cells[0].url = "http://127.0.0.1/v"; j.kind = "play"; const int before = tab.opened; f = trial::follow(tab, gate, j, blocked, keep);
    check(f.done.rfind("가는 곳 규칙: ", 0) == 0 && tab.opened == before, "고른 칸의 주소도 가는 곳 규칙을 거침");

    // 맞아 → 이어서 함: 목록 화면을 읽고 규칙으로 확인받은 뒤 고른 칸을 연다
    const auto file = tempBook(L"suzune-anysite-trial-follow-test.dat"); Book book(file); book.load();
    Page board1 = board("푸른"); board1.url = "https://shop.example/list?q=1"; tab.site[board1.url] = board1;
    for (const List& x : readLists(board1, kDay)) for (const Cell& c : x.cells) tab.site[c.url] = item(c.url, c.name, false);
    std::string bj; const auto js = trial::jobs("T01\tedge\t검색 결과\thttps://shop.example/list?q=1\t-\tprice 작은\tpick\n", bj); kept = 0;
    const rules::Rule chairs = ruleOf("이름 1 의자\t값 1 price");
    const trial::Row r = trial::one(tab, gate, js[0], book, &chairs, kDay, keep);
    check(bj.empty() && js.size() == 1 && js[0].kind == "pick" && r.layer == 3 && r.saved && r.did == "열기" && r.picked == "1" && r.done == "됨" && kept == 2, "맞아면 고른 칸을 열고 끝을 확인, 목록과 연 화면을 저장");
    Page board2 = board1; board2.url = "https://shop.example/list?q=2"; tab.site[board2.url] = board2; { Page plain = board("붉은"); plain.url = "https://shop.example/plain"; tab.site[plain.url] = plain; } kept = 0;
    std::string bj2; const auto js2 = trial::jobs("T02\tedge\t검색 결과\thttps://shop.example/list?q=2\t-\tprice 작은\tpick\nT03\tedge\t게시판\thttps://shop.example/plain\t-\t-\tpick\n", bj2);
    const trial::Row r2 = trial::one(tab, gate, js2[0], book, nullptr, kDay, keep);
    check(r2.layer == 2 && r2.asks.empty() && r2.did == "열기" && r2.picked == "1" && r2.done == "됨" && kept == 2, "2겹으로 읽어도 할 일을 이어서 함");
    const int opened2 = tab.opened; const trial::Row r3 = trial::one(tab, gate, js2[1], book, nullptr, kDay, keep);
    check(r3.layer == 0 && r3.asked == 3 && r3.did == "-" && r3.picked == "-" && r3.done == "-" && tab.opened == opened2 + 1, "모두 아니야(못 읽음)면 잇지 않음: 이은 일·고른 칸·끝 확인이 -");
    std::string bk; check(trial::jobs("T01\tedge\t검색 결과\thttps://shop.example/list?q=1\t-\t-\tbuy\n", bk).empty() && !bk.empty(), "할 일 칸은 open·pick·latest·tell·play·- 만");
    std::error_code ec; std::filesystem::remove(file, ec);
}

// 부탁 문장 → 작업 목록(v11 §9 0-2 본시험의 흐름): 나누기(모델) → 주소 찾기(웹 검색 모델) → 배운 주소 꼴로 화면 종류. 가짜 모델만 쓴다(실제 호출 0). 부탁은 지어낸 것
static void planMake() {
    std::string bad1; const auto ls = plan::lines("\xEF\xBB\xBF# 번호\t브라우저\t부탁\nA7\tedge\t지어낸 가게에서 푸른 의자 싼 거 골라 줘\nA2\tchrome\t처음 가게에서 붉은 탁자 열어 줘\n"
        "A5\tedge\t지어낸 가게에 글 써 줘\nA1\tedge\t아무 데서나 의자\nA3\tedge\t지어낸 가게에서 연필\nA4\tedge\t지어낸 가게에서 지우개\n", bad1);
    check(bad1.empty() && ls.size() == 6 && ls[0].id == "A7" && ls[0].browser == "edge" && ls[1].id == "A2", "부탁 파일: 번호, 브라우저, 문장. BOM과 # 줄은 건너뜀");
    for (const char* broken : {"", "# 머리만\n", "A1\tfirefox\t의자\n", "A1\tedge\n", "A1\tedge\t의자\nA1\tedge\t탁자\n", "A1\tedge\t \n"}) {
        std::string why; check(plan::lines(broken, why).empty() && !why.empty(), (std::string("틀린 부탁 파일은 하나도 읽지 않음: ") + broken).c_str());
    }
    std::string bad2; const auto ps = plan::places("# 번호\t곳\t화면 종류\t배우기 주소\t확인 주소\nS1\t지어낸 가게\t검색 결과\thttps://www.shop.example/list?q=1\thttps://www.shop.example/list?q=2\n", bad2);
    check(bad2.empty() && ps.size() == 1 && ps[0].name == rules::norm("지어낸가게") && ps[0].host == "www.shop.example", "곳 표: 저장 목록의 곳 이름과 배우기 주소의 호스트");

    const auto file = tempBook(L"suzune-anysite-plan-test.dat"); Book book(file); book.load(); book.put(learnAt("https://shop.example/list?q=1", "검색 결과"));
    const std::map<std::string, std::string> splits = {
        {ls[0].text, "종류: 고르기\n사이트: 지어낸 가게\n찾을 말: 푸른 의자\n조건: 가격 이하 3만 원\n순서: 가격 작은 것\n개수: 1"},
        {ls[1].text, "종류: 열기\n사이트: 처음 가게\n찾을 말: 붉은 탁자"},
        {ls[2].text, "종류: 못함\n사이트: 지어낸 가게"},
        {ls[3].text, "종류: 고르기\n찾을 말: 의자"},
        {ls[4].text, "종류: 고르기\n사이트: 지어낸 가게\n찾을 말: 연필"}};
    std::map<std::string, std::string> found = {{"푸른 의자", "찾은 주소: https://other.example/list?q=1, https://shop.example/list?q=%ED%91%B8%EB%A5%B8."}, {"붉은 탁자", "https://new.example/item/7"}, {"연필", "https://other.example/s?q=pencil"}};
    int splitCalls = 0, findCalls = 0; std::vector<std::string> asked;
    plan::Model m;
    m.split = [&](const std::string& text) { ++splitCalls; const auto i = splits.find(text); return i == splits.end() ? plan::Reply{} : plan::Reply{true, i->second}; };
    m.find = [&](const std::string& site, const std::string& query, const std::string& kind) { ++findCalls; asked.push_back(site + "/" + query + "/" + kind); const auto i = found.find(query); return i == found.end() ? plan::Reply{} : plan::Reply{true, i->second}; };
    int used = 0; const auto made = plan::make(ls, ps, book, m, kDay, 120, used);
    check(made.size() == ls.size() && std::equal(made.begin(), made.end(), ls.begin(), [](const plan::Made& d, const plan::Line& l) { return d.id == l.id; }), "부탁 파일의 차례 그대로, 작업 번호 = 부탁 번호");
    const trial::Job& j = made[0].job;
    check(made[0].made && j.id == "A7" && j.browser == "edge" && j.url == "https://shop.example/list?q=%ED%91%B8%EB%A5%B8" && j.kind == "pick" && j.screen == "검색 결과", "나눈 칸으로 주소를 찾고(그 사이트의 주소만), 배운 주소 꼴로 화면 종류를 고름");
    check(j.find == std::vector<std::string>{"푸른", "의자", "푸른 의자"} && j.want.sort == What::Price && !j.want.big && j.want.count == 1 && j.want.limits.size() == 1 && j.want.limits[0].to == 30000, "찾을 말은 낱말마다와 전체 한 줄, 순서·개수·조건은 앱의 조건으로");
    check(made[1].made && made[1].job.screen == plan::kNewScreen && made[1].job.kind == "open" && made[1].job.url == "https://new.example/item/7", "곳 표에 없는 사이트는 찾은 주소를 쓰고, 배운 꼴이 없으면 처음 보는 화면(3겹)");
    check(!made[2].made && made[2].why == "못 하는 일" && made[2].finds == 0, "못 하는 일은 주소를 찾지 않음");
    check(!made[3].made && made[3].why == "사이트 없음" && made[3].finds == 0, "사이트를 말하지 않은 부탁은 작업이 되지 않음");
    check(!made[4].made && made[4].why == "그 사이트의 주소 없음" && made[4].finds == 1, "찾은 주소가 다른 사이트 것뿐이면 쓰지 않음");
    check(!made[5].made && made[5].why == "나누기 실패" && made[5].splits == 1 && made[5].finds == 0, "나누기가 실패하면 멈춤");
    check(used == 9 && splitCalls == 6 && findCalls == 3 && asked[0] == "지어낸 가게/푸른 의자/pick", "호출 수 세는 자리: 부탁마다 나누기 1, 주소 찾기 1. 가짜 모델의 호출 수와 같음");
    for (const plan::Made& d : made) check(d.splits + d.finds <= plan::kPerAsk, "부탁마다 호출은 몫(4회) 안");
    { const std::string t = plan::tsvOf(made); check(t.find("\tA7\t") == std::string::npos && t.find("\tprice 작은\t1\tprice <= 30000\t-\t-\t-\n") != std::string::npos && t.find("\t-\t-\t-\t-\t-\t-\n") != std::string::npos, "plan.tsv 나누기 칸: 가격 작은, 1개, 가격 3만 이하. 나누기 실패 줄은 -"); }
    used = 0; const auto capped = plan::make(ls, ps, book, m, kDay, 3, used);
    check(used == 3 && capped[0].made && capped[1].splits == 1 && capped[1].finds == 0 && capped[1].why == "호출 상한" && capped[2].splits == 0 && capped[5].why == "호출 상한", "호출 상한에 닿으면 그 뒤 부탁은 부르지 않음");

    // 찾을 말 전체를 한 줄로도 넣으면, 낱말을 한 경로 조각으로 이어 쓴 사이트에서도 찾은 말이 주소 꼴에 남지 않는다(B 권함 3)
    check(recipe::shapeOf("https://shop.example/s/wireless-mouse", plan::findOf("wireless mouse")) == "shop.example/s/*" && recipe::shapeOf("https://shop.example/s/wireless-mouse", {"wireless", "mouse"}) == "shop.example/s/wireless-mouse", "통째로 견주면 이어 쓴 조각도 비움");
    ask::Ask dated; ask::Cond c; c.what = "date"; c.op = ">="; c.from = "2026-12-01"; c.to = "2026-12-01"; dated.conds = {c}; c.op = "<"; dated.conds.push_back(c);
    const Want w = plan::wantOf(dated);
    check(w.limits.size() == 2 && w.limits[0].from == daysOf(2026, 12, 1) * 1440.0 && w.limits[1].to == daysOf(2026, 12, 1) * 1440.0 - 1, "날짜 조건은 그날 하루를 분으로: 이상은 그날 0시부터, 미만은 그날 앞까지");

    // 부탁 문장 파일 하나와 답 규칙 파일 하나로 돈다: 답 규칙은 작업 번호(= 부탁 번호)로 찾는다
    std::error_code ec; std::filesystem::remove(file, ec); Book fresh(file); fresh.load(); used = 0;
    const auto again = plan::make({ls[0]}, ps, fresh, m, kDay, 120, used); std::string bad3; const auto rule = rules::read("A7\t이름 1 의자\n", bad3);
    FakeTab tab; tab.site[again[0].job.url] = board("푸른"); Gate gate; gate.robotsOf = [](const Url&) { return std::string(); };
    const auto at = rule.find(again[0].job.id);
    const trial::Row r = trial::one(tab, gate, again[0].job, fresh, at == rule.end() ? nullptr : &at->second, kDay, [](const Page&) {});
    check(again[0].job.screen == plan::kNewScreen && at != rule.end() && r.layer == 3 && r.asks.back().yes && r.saved, "만든 작업을 그대로 돌림: 작업 번호로 답 규칙을 찾아 3겹 확인에 답함");
    std::filesystem::remove(file, ec);
}

// B r3 ⑬: 시작 확인은 모델보다 먼저, 같은 --out 의 작업 목록은 모델 없이 이어 한다. 가짜 모델만(실제 호출 0), 부탁은 지어낸 것
static void planResume() {
    std::string b0; const auto ls = plan::lines("C1\tedge\t지어낸 가게에서 푸른 의자\nC2\tchrome\t지어낸 가게에 글 써 줘\nC3\tedge\t지어낸 가게에서 연필\n", b0);
    std::string b1; const auto ps = plan::places("S1\t지어낸 가게\t검색 결과\thttps://shop.example/list?q=1\thttps://shop.example/list?q=2\n", b1);
    const auto file = tempBook(L"suzune-anysite-resume-test.dat"); Book book(file); book.load(); book.put(learnAt("https://shop.example/list?q=1", "검색 결과"));
    int splitCalls = 0, findCalls = 0, connects = 0;
    plan::Model m;
    m.split = [&](const std::string& t) { ++splitCalls; return t.find("글") != std::string::npos ? plan::Reply{true, "종류: 못함\n사이트: 지어낸 가게"} : plan::Reply{true, "종류: 고르기\n사이트: 지어낸 가게\n찾을 말: " + std::string(t.find("연필") != std::string::npos ? "연필" : "푸른 의자\n꼭: 다리\t넷\n빼기: 중고\n순서: 가격 큰 것\n개수: 2\n조건: 날짜 이상 2026-12-01")}; };
    m.find = [&](const std::string&, const std::string& q, const std::string&) { ++findCalls; return plan::Reply{true, "주소:\thttps://shop.example/list?q=" + std::string(q == "연필" ? "3" : "1") + "\r\n끝 \\ 표"}; };
    const auto connect = [&]() -> const plan::Model* { ++connects; return &m; };
    const auto ok = [] { return std::string(); };
    int used = 0;
    const plan::Got no = plan::obtain([] { return std::string(" 1분 안에 입력이 있었음."); }, nullptr, nullptr, ls, ps, book, connect, kDay, 120, "S", "B", used);
    check(!no.ready && no.made.empty() && used == 0 && splitCalls + findCalls + connects == 0, "① 시작 확인에 걸리면 모델 호출 0(연결도 열지 않음)");
    const plan::Got first = plan::obtain(ok, nullptr, nullptr, ls, ps, book, connect, kDay, 120, "S", "B", used);
    check(first.ready && first.why.empty() && !first.resumed && first.made.size() == 3 && used == 5 && connects == 1, "처음에는 연결을 열어 작업 목록을 만듦");
    const std::string tsv = plan::tsvOf(first.made), rec = plan::repliesOf(first.made, kDay, 120, "S", "B");
    check(tsv.rfind("번호\t됨\t못 만든 까닭\t나누기 호출\t주소 찾기 호출\t화면 종류\t할 일\t찾을 말\t주소\t거름\t순서\t개수\t조건\t들 말\t뺄 말\t표 줄\n", 0) == 0 && tsv.find("\t지어낸 가게\t") != std::string::npos, "plan.tsv 주소 뒤에 거름 칸, 그 뒤 나누기 칸 다섯");
    { const std::string row = tsv.substr(tsv.find("C1\t")); const auto f = trial::fields(row.substr(0, row.find('\n')), '\t');
      check(f.size() == 16 && f[10] == "price 큰" && f[11] == "2" && f[12] == "date >= 2026-12-01~2026-12-01" && f[13].find("다리") != std::string::npos && f[13].find('\t') == std::string::npos && f[14] == "중고", "나누기 결과(순서·개수·조건·들 말·뺄 말)가 칸에 그대로, 탭은 \\t 로");
      const std::string none = tsv.substr(tsv.find("C2\t")); check(trial::fields(none.substr(0, none.find('\n')), '\t').size() == 16, "못 하는 일 줄도 칸 수가 같음"); }
    const int before = splitCalls + findCalls; int again = 0; const Today later{2026, 12, 18, 30};
    const plan::Got back = plan::obtain(ok, &tsv, &rec, ls, ps, book, connect, later, 3, "S", "B", again);
    bool same = back.made.size() == first.made.size();
    for (size_t i = 0; same && i < back.made.size(); ++i) { const trial::Job &x = back.made[i].job, &y = first.made[i].job; same = back.made[i].id == first.made[i].id && x.url == y.url && x.find == y.find && x.browser == y.browser && x.want.limits.size() == y.want.limits.size(); }
    check(back.resumed && back.why.empty() && again == 0 && splitCalls + findCalls == before && connects == 1 && same && back.made[0].job.url == "https://shop.example/list?q=1", "② plan.tsv 가 있으면 호출 0, 작업 번호·주소·찾을 말이 첫 것과 같음");
    auto refused = [&](const std::string* t, const std::string* r, const std::string& stamp) { int u = 0; const plan::Got g = plan::obtain(ok, t, r, ls, ps, book, connect, kDay, 120, stamp, "B", u); return g.resumed && !g.why.empty() && g.made.empty() && u == 0 && connects == 1; };
    std::string moved = tsv; moved.replace(moved.find("q=1"), 3, "q=9");
    std::string cut = tsv; cut.erase(cut.find("\t지어낸 가게\t"), std::string("\t지어낸 가게").size());
    std::string lost = rec.substr(0, rec.rfind("C3\t"));
    std::string other = rec; other.replace(other.find("C2\t"), 3, "C9\t");
    // 부르지 않은 자리(C2 주소 찾기)에 답을 더해도, 뒤 부탁이 같은 답을 받아 plan.tsv 가 같게 나오는 경우: 남은 기록으로 거른다
    const size_t c3 = rec.find("C3\t"), c3find = rec.rfind('\t') + 1, c2end = rec.rfind("\t-\n", c3);
    std::string extra = rec; extra.replace(c2end, 3, "\t" + rec.substr(c3find, rec.size() - 1 - c3find) + "\n");
    check(refused(&moved, &rec, "S") && refused(&cut, &rec, "S"), "③ plan.tsv 의 주소를 바꾸거나 칸이 빠지면 시작하지 않음");
    check(refused(&tsv, nullptr, "S") && refused(&tsv, &lost, "S") && refused(&tsv, &rec, "T") && refused(&tsv, &other, "S") && refused(&tsv, &extra, "S"), "답 기록이 없거나 모자라거나, 번호가 다르거나, 부탁 파일·곳 표가 바뀌면 시작하지 않음");
    check(plan::unesc(plan::esc("가\t나\r\n\\t")) == "가\t나\r\n\\t" && plan::esc("가\t나\n").find_first_of("\t\n") == std::string::npos, "답 기록은 탭·줄바꿈을 한 칸에 담고 그대로 되읽음");
    check(refused(&tsv, &rec, "S") == false && [&] { int u = 0; const plan::Got g = plan::obtain(ok, &tsv, &rec, ls, ps, book, connect, kDay, 120, "S", "C", u); return g.resumed && !g.why.empty() && g.made.empty() && u == 0; }(), "읽는 법 사본의 sha256 이 기록과 다르면 시작하지 않음");
    std::error_code ec; std::filesystem::remove(file, ec);
}

// B r4 3절 ⑮: 본시험 도중 3겹 "맞아"로 recipes.dat 에 읽는 법이 늘어도 같은 --out 으로 잇는다. 작업 목록은 만들 때 떠 둔 읽는 법 사본(plan-recipes.dat)으로 다시 만들어 견준다
// 상대 날짜 조건(최근 7일)은 기록한 날로 다시 만들어야 같게 나온다(B 변이 H09). 가짜 모델만, 지어낸 가게만
static void planOut() {
    wchar_t tmp[MAX_PATH]; GetTempPathW(MAX_PATH, tmp); const auto out = std::filesystem::path(tmp) / L"suzune-anysite-out-test"; std::error_code ec; std::filesystem::remove_all(out, ec); std::filesystem::create_directories(out, ec);
    const auto bytes = [](const std::filesystem::path& f) { std::ifstream i(f, std::ios::binary); return std::string(std::istreambuf_iterator<char>(i), {}); };
    const auto put = [](const std::filesystem::path& f, const std::string& s) { std::ofstream(f, std::ios::binary) << s; };
    std::string b0; const auto ls = plan::lines("E1\tedge\t지어낸 가게에서 최근 7일 안의 푸른 의자\nE2\tchrome\t지어낸 가게에서 연필\n", b0);
    std::string b1; const auto ps = plan::places("S1\t지어낸 가게\t검색 결과\thttps://shop.example/list?q=1\thttps://shop.example/list?q=2\n", b1);
    { Book seed(out / "recipes.dat"); seed.load(); seed.put(learnAt("https://shop.example/list?q=1", "검색 결과")); seed.save(); }
    int calls = 0, connects = 0; plan::Model m;
    m.split = [&](const std::string& t) { ++calls; return plan::Reply{true, "종류: 고르기\n사이트: 지어낸 가게\n찾을 말: " + std::string(t.find("연필") != std::string::npos ? "연필" : "푸른 의자\n조건: 날짜 이상 최근 7일")}; };
    m.find = [&](const std::string&, const std::string& q, const std::string&) { ++calls; return plan::Reply{true, "https://shop.example/" + std::string(q == "연필" ? "list?q=1" : "new/chair")}; };
    const auto connect = [&]() -> const plan::Model* { ++connects; return &m; };
    const auto ok = [] { return std::string(); };
    const auto hash = [](const std::string& s) { return std::to_string(std::hash<std::string>{}(s)); };  // 시험용. 도구는 sha256
    const Today made{2026, 12, 10, 600}, later{2026, 12, 14, 30};
    int used = 0; const plan::Got first = plan::obtainAt(out, ok, ls, ps, connect, made, 120, "S", hash, used);
    const std::string planTsv = bytes(out / "plan.tsv"), copy = bytes(out / plan::kPlanBook), head = bytes(out / plan::kReplies).substr(0, bytes(out / plan::kReplies).find('\n'));
    check(first.why.empty() && !first.resumed && used == 4 && planTsv == plan::tsvOf(first.made) && !copy.empty() && copy == bytes(out / "recipes.dat"), "처음: 같은 --out 에 작업 목록·답 기록·읽는 법 사본을 씀");
    check(trial::fields(head, '\t').size() == 8 && trial::fields(head, '\t')[7] == hash(copy), "답 기록 첫 줄 끝 칸에 읽는 법 사본의 sha256");
    check(first.made[0].job.screen == plan::kNewScreen && first.made[1].job.screen == "검색 결과" && first.made[0].job.want.limits.size() == 1, "새 주소는 처음 보는 화면, 배운 주소는 그 종류. 최근 7일은 날짜 조건 하나");
    { Book run(out / "recipes.dat"); run.load(); run.put(learnAt("https://shop.example/new/chair", "새 화면")); run.save(); }  // 본시험 3겹 "맞아"와 같은 길(put → save)
    { Book run(out / "recipes.dat"); run.load(); const Recipe* r = run.find("https://shop.example/new/chair"); check(r && r->screen == "새 화면", "창을 띄운 실행은 recipes.dat 의 배운 것을 뒤 부탁에 씀"); }
    int again = 0; const plan::Got back = plan::obtainAt(out, ok, ls, ps, connect, later, 3, "S", hash, again);
    bool same = back.made.size() == first.made.size();
    for (size_t i = 0; same && i < back.made.size(); ++i) {
        const trial::Job &x = back.made[i].job, &y = first.made[i].job; same = back.made[i].id == first.made[i].id && x.url == y.url && x.find == y.find && x.want.limits.size() == y.want.limits.size();
        for (size_t k = 0; same && k < x.want.limits.size(); ++k) same = x.want.limits[k].from == y.want.limits[k].from && x.want.limits[k].to == y.want.limits[k].to;
    }
    check(back.resumed && back.why.empty() && again == 0 && calls == 4 && connects == 1 && same && bytes(out / "plan.tsv") == planTsv, "④ recipes.dat 에 읽는 법을 저장한 뒤 같은 --out 으로 이으면 호출 0, 작업 번호·주소·찾을 말·날짜 조건이 같음");
    const auto refused = [&] { int u = 0; const plan::Got g = plan::obtainAt(out, ok, ls, ps, connect, later, 120, "S", hash, u); return g.resumed && !g.why.empty() && g.made.empty() && u == 0 && connects == 1; };
    put(out / plan::kPlanBook, copy + "x"); const bool changed = refused();
    put(out / plan::kPlanBook, copy); { Book other(out / plan::kPlanBook); other.load(); other.put(learnAt("https://other.example/list?q=1", "검색 결과")); other.save(); } const bool swapped = refused();  // 풀리고 작업 목록도 같게 나오는 다른 사본
    std::filesystem::remove(out / plan::kPlanBook, ec); const bool gone = refused();
    put(out / plan::kPlanBook, copy); int u = 0; const bool back2 = plan::obtainAt(out, ok, ls, ps, connect, later, 120, "S", hash, u).why.empty();
    check(changed && swapped && gone && back2, "⑤ 읽는 법 사본을 바꾸거나(풀리지 않게, 다른 읽는 법으로) 지우면 시작하지 않음(되돌리면 다시 이음)");
    check(std::string(plan::kFindNote).find("모바일이 아닌 PC(데스크톱) 화면의 주소") != std::string::npos, "주소 찾기 요청은 PC(데스크톱) 화면의 주소를 요구함(실제 모델 길 확인 ①, 마더 결정)");
    // B r5 J06·J08(라운드 7): 처음 만들 때 recipes.dat 을 풀지 못하거나 작업 목록을 만들지 못하면 모델을 부르지 않거나 아무 파일도 쓰지 않는다
    const auto none = [&] { return !std::filesystem::exists(out / "plan.tsv") && !std::filesystem::exists(out / plan::kPlanBook) && !std::filesystem::exists(out / plan::kReplies); };
    std::filesystem::remove_all(out, ec); std::filesystem::create_directories(out, ec);
    put(out / "recipes.dat", "풀리지 않는 글"); calls = 0; connects = 0; int j6 = 0; const plan::Got unread = plan::obtainAt(out, ok, ls, ps, connect, made, 120, "S", hash, j6);
    check(unread.why == "읽는 법 파일을 풀지 못함" && unread.made.empty() && j6 == 0 && calls == 0 && connects == 0 && none() && bytes(out / "recipes.dat") == "풀리지 않는 글", "J06 처음 만들 때 recipes.dat 을 풀지 못하면 연결·모델을 부르지 않고 끝나고 아무것도 쓰지 않음");
    std::filesystem::remove(out / "recipes.dat", ec); int j8 = 0; const plan::Got cut = plan::obtainAt(out, ok, ls, ps, [] { return static_cast<const plan::Model*>(nullptr); }, made, 120, "S", hash, j8);
    check(!cut.why.empty() && cut.made.empty() && j8 == 0 && calls == 0 && none(), "J08 작업 목록을 만들지 못하면(연결 없음) 사본·답 기록·plan.tsv 를 쓰지 않음");
    int j8b = 0; const plan::Got stop = plan::obtainAt(out, [] { return std::string("시작 확인 실패"); }, ls, ps, connect, made, 120, "S", hash, j8b);
    check(!stop.why.empty() && j8b == 0 && connects == 0 && none(), "J08 시작 확인에서 멈춰도 아무것도 쓰지 않음");
    // recipes.dat 이 없을 때 처음 만들면 사본은 0바이트이고, 그 사본을 지워도 빈 책으로 이어 한다(README)
    int e0 = 0; const plan::Got empty = plan::obtainAt(out, ok, ls, ps, connect, made, 120, "S", hash, e0);
    const bool zero = empty.why.empty() && std::filesystem::exists(out / plan::kPlanBook) && bytes(out / plan::kPlanBook).empty();
    std::filesystem::remove(out / plan::kPlanBook, ec); int e1 = 0; const plan::Got e2 = plan::obtainAt(out, ok, ls, ps, connect, later, 120, "S", hash, e1);
    check(zero && e2.resumed && e2.why.empty() && e1 == 0, "recipes.dat 없이 처음 만들면 사본은 0바이트, 그 사본을 지워도 이어 함");
    std::filesystem::remove_all(out, ec);
}

// B r3 ⑭: 곳 표 이름은 한쪽이 다른 쪽을 품으면 같은 곳. 거름 칸에 맞은 곳 표 이름 또는 "곳 표에 없음". G13: 찾을 말이 경로 조각인 주소의 화면 종류
static void planPlace() {
    std::string b0; const auto ls = plan::lines("D1\tedge\t다라에서 연필\nD2\tedge\t마바에서 연필\nD3\tedge\t가나다라몰에서 연필\n", b0);
    std::string b1; const auto ps = plan::places("S1\t가나 다라\t찾기 결과\thttps://www.gana.example/search/%EC%A7%80\thttps://www.gana.example/search/%EC%97%B0\n", b1);
    check(b1.empty() && ps.size() == 1 && ps[0].label == "가나 다라", "곳 표 이름은 적힌 그대로도 둠");
    const auto file = tempBook(L"suzune-anysite-place-test.dat"); Book book(file); book.load(); book.put(learnAt("https://www.gana.example/search/%EC%A7%80", "찾기 결과"));
    const std::map<std::string, std::string> site = {{"D1", "다라"}, {"D2", "마바 사아"}, {"D3", "가나다라몰"}};
    plan::Model m;
    m.split = [&](const std::string& t) { const char* id = t.rfind("다라", 0) == 0 ? "D1" : t.rfind("마바", 0) == 0 ? "D2" : "D3"; return plan::Reply{true, "종류: 고르기\n사이트: " + site.at(id) + "\n찾을 말: 연필"}; };
    m.find = [&](const std::string& s, const std::string&, const std::string&) { return plan::Reply{true, s == "가나다라몰" ? "https://other.example/s?q=1" : "https://other.example/s?q=1 https://www.gana.example/search/연필"}; };
    int used = 0; const auto made = plan::make(ls, ps, book, m, kDay, 120, used);
    check(made[0].made && made[0].place == "가나 다라" && made[0].job.url == "https://www.gana.example/search/연필", "나눈 이름 다라가 곳 표 이름 가나 다라에 들면 거름이 켜져 다른 도메인 주소를 버림");
    check(made[0].job.screen == "찾기 결과", "G13: 찾을 말이 경로 조각인 주소(/search/연필)는 배운 꼴 /search/* 의 화면 종류");
    check(made[1].made && made[1].place == plan::kNoPlace && made[1].job.url == "https://other.example/s?q=1", "곳 표에 없는 이름은 \"곳 표에 없음\", 찾은 첫 주소");
    check(!made[2].made && made[2].place == "가나 다라" && made[2].why == "그 사이트의 주소 없음", "곳 표 이름에 꼬리가 붙은 부탁 이름도 같은 곳으로 보고 거름");
    const std::string tsv = plan::tsvOf(made);
    check(tsv.find("\twww.gana.example") == std::string::npos && tsv.find("\t가나 다라\t") != std::string::npos && tsv.find("\t곳 표에 없음\t") != std::string::npos, "plan.tsv 거름 칸");
    std::error_code ec; std::filesystem::remove(file, ec);
}

// B r3 권함 G19·G12: 시각이 있는 날짜 값(그날 14:00)은 "그날"(=)에 맞고 "그날 뒤"(>)에 맞지 않음. 그날 23:59 도 뒤가 아님
static void planDates() {
    ask::Ask on; ask::Cond c; c.what = "date"; c.op = "="; c.from = "2026-12-01"; c.to = "2026-12-01"; on.conds = {c};
    ask::Ask after = on; after.conds[0].op = ">";
    const double day = daysOf(2026, 12, 1) * 1440.0;
    auto one = [](double minute) { List l; Cell x; x.name = "지어낸 글"; Value v; v.what = What::Date; v.num = minute; x.values.push_back(v); l.cells.push_back(x); return l; };
    check(arrange(one(day + 840), plan::wantOf(on)).cells.size() == 1, "그날 14:00 은 그날(=)에 맞음");
    check(arrange(one(day + 840), plan::wantOf(after)).cells.empty() && arrange(one(day + 1439), plan::wantOf(after)).cells.empty() && arrange(one(day + 1440), plan::wantOf(after)).cells.size() == 1, "그날 뒤(>)는 다음 날 0시부터");
}

int main() {
    planResume();
    planOut();
    planPlace();
    planDates();
    planMake();
    shapeLonger();
    trialFollow();
    trialRules();
    answerRules();
    recipeHosts();
    savedCheck();
    prefixScreen();
    recipeRead();
    recipeTwoNames();
    recipeSide();
    recipeStore();
    confirmFlow();
    confirmNo();
    recipeWhere();
    recipeOneBox();
    recipeNoSlot();
    confirmChanged();
    confirmUnsaved();
    confirmPick();
    trialRun();
    trialSettle();
    trialAsk();
    if (bad) { std::printf("%d개 실패\n", bad); return 1; }
    std::puts("모두 통과");
    return 0;
}
