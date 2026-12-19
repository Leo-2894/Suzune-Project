// 목록 읽기의 2겹(저장된 읽는 법)과 3겹(한 번 확인)(Issue #144 v8 §3-3). 화면은 모두 지어낸 것이다. 창, 네트워크, 모델 호출이 없다.
#include <cstdio>
#include "../tools/anysite/layers.hpp"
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

// 읽는 법 저장: 이미 있는 암호화 파일(memfile, DPAPI)을 쓴다. 꼴이 틀린 파일은 하나도 읽지 않는다
static void recipeStore() {
    const auto ls = readLists(shop("푸른"), kDay); const List* l = named(ls, "푸른 연필 1호"); if (!l) return;
    const Recipe r = learn(shop("푸른"), *l, "shop.example", "검색 결과");
    std::vector<Recipe> back; check(parse(write({r}), back) && back.size() == 1 && write(back) == write({r}), "쓰고 다시 읽으면 같음");
    check(!parse(write({r}) + "깨진 줄\n", back) && back.empty(), "깨진 줄이 있으면 하나도 읽지 않음");
    wchar_t tmp[MAX_PATH]; GetTempPathW(MAX_PATH, tmp); const std::filesystem::path file = std::filesystem::path(tmp) / L"suzune-anysite-layer-test.dat";
    std::error_code ec; std::filesystem::remove(file, ec);
    Book b(file); check(b.load() && !b.find("shop.example", "검색 결과"), "파일이 없으면 빈 책");
    b.put(r); check(b.save(), "암호화해 저장");
    std::string raw; { std::ifstream f(file, std::ios::binary); raw.assign(std::istreambuf_iterator<char>(f), {}); }
    check(!raw.empty() && raw.find("shop.example") == std::string::npos, "파일에 읽는 법이 맨글로 보이지 않음");
    Book again(file); check(again.load() && again.find("shop.example", "검색 결과") && !again.find("shop.example", "게시판"), "다시 읽으면 같은 사이트·화면 종류만 찾음");
    Recipe other = r; other.path += "/9"; again.put(other); check(again.find("shop.example", "검색 결과")->path == other.path, "같은 사이트·화면 종류는 새 것으로 바꿈");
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
    check(o.saved && book.find("shop.example", "검색 결과") != nullptr, "맞아면 읽는 법을 2겹에 저장");
    Book again(file); check(again.load() && again.find("shop.example", "검색 결과") != nullptr, "저장한 읽는 법이 파일에 남음");
    seen.clear();
    const Outcome two = readScreen(board("붉은"), kDay, "shop.example", "검색 결과", Want{}, {}, again, true, a);
    check(two.layer == 2 && two.asked == 0 && seen.empty() && two.list.cells.size() == 5 && two.list.cells[0].name == "붉은 소식 1", "같은 사이트의 같은 화면 종류는 다시 묻지 않음(W-15)");
    const Outcome other = readScreen(board("붉은"), kDay, "shop.example", "게시판", Want{}, {}, again, true, a);
    check(other.layer == 3 && other.asked == 2, "화면 종류가 다르면 다시 확인");
    std::error_code ec; std::filesystem::remove(file, ec);
}
static void confirmNo() {
    const auto file = tempBook(L"suzune-anysite-no-test.dat"); Book book(file); book.load(); int asked = 0;
    Ask3 a; a.confirm = [&](const Shown&) { ++asked; return false; };
    const Outcome o = readScreen(board("푸른"), kDay, "shop.example", "검색 결과", Want{}, {}, book, true, a);
    check(o.layer == 0 && o.opened && asked == 3 && o.list.cells.empty() && !book.find("shop.example", "검색 결과"), "3개 모두 아니야면 열어 주기만 하고 저장하지 않음");
    check(!o.said.empty() && o.said.back() == "이 사이트 목록은 아직 못 읽어", "아직 못 읽는다고 말함");
    asked = 0; const Outcome web = readScreen(board("푸른"), kDay, "shop.example", "검색 결과", Want{}, {}, book, false, a);
    check(asked == 0 && web.asked == 0 && web.opened && !web.said.empty() && web.said.back() == "이 사이트 목록은 아직 못 읽어", "사용자가 이번에 시킨 일이 아니면 확인 칸을 띄우지 않음");
    Draw d; d.text(d.add(-1, Kind::Other), "지어낸 안내 글"); asked = 0;
    const Outcome none = readScreen(d.p, kDay, "shop.example", "검색 결과", Want{}, {}, book, true, a);
    check(asked == 0 && none.opened && none.said.back() == "이 사이트 목록은 아직 못 읽어", "후보가 없으면 묻지 않고 열어 주기만 함");
}
static void confirmChanged() {
    const auto file = tempBook(L"suzune-anysite-changed-test.dat"); Book book(file); book.load();
    const auto ls = readLists(shop("푸른"), kDay); const List* l = named(ls, "푸른 연필 1호"); if (!l) { check(false, "모양 바뀜 준비"); return; }
    book.put(learn(shop("푸른"), *l, "shop.example", "검색 결과")); int asked = 0;
    Ask3 a; a.confirm = [&](const Shown&) { ++asked; return true; };
    const Outcome o = readScreen(shop("붉은", true), kDay, "shop.example", "검색 결과", Want{}, {}, book, true, a);
    check(!o.said.empty() && o.said.front() == "이 사이트 모양이 바뀐 것 같아" && o.layer == 3 && asked == 1, "읽는 법이 깨지면 모양이 바뀐 것 같다고 하고 3겹으로");
    check(book.find("shop.example", "검색 결과") && readWith(shop("붉은", true), *book.find("shop.example", "검색 결과"), kDay).list.cells.size() == 6 && !readWith(shop("붉은", true), *book.find("shop.example", "검색 결과"), kDay).changed, "다시 맞아 한 읽는 법으로 바꿈");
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

int main() {
    recipeRead();
    recipeStore();
    confirmFlow();
    confirmNo();
    confirmChanged();
    confirmPick();
    if (bad) { std::printf("%d개 실패\n", bad); return 1; }
    std::puts("모두 통과");
    return 0;
}
