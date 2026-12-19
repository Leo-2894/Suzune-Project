// 목록 읽기의 2겹(저장된 읽는 법)과 3겹(한 번 확인)(Issue #144 v8 §3-3). 화면은 모두 지어낸 것이다. 창, 네트워크, 모델 호출이 없다.
#include <cstdio>
#include "../tools/anysite/recipe.hpp"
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

int main() {
    recipeRead();
    recipeStore();
    if (bad) { std::printf("%d개 실패\n", bad); return 1; }
    std::puts("모두 통과");
    return 0;
}
