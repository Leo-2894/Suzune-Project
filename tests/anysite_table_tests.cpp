// 되는 일 표(Issue #144 v15 §3-6-1)와 표로 가는 길. 표·주소·화면은 모두 지어낸 것이다. 창, 네트워크, 모델 호출이 없다.
#include <cstdio>
#include "../tools/anysite/table.hpp"
using namespace site;

static int bad = 0;
static void check(bool ok, const char* what) { if (!ok) { ++bad; std::printf("실패: %s\n", what); } }

static const std::string kHead = "suzune-anysite-table 1\n# 머리 줄\n";
static std::string line(const std::string& id, const std::string& job, const std::string& what, const std::string& url, const std::string& enc = "UTF-8", const std::string& page = "-", const std::string& read = "0:list/10:listitem\t1:link#0\t*\t9:text#0;price;") {
    return id + "\t" + job + "\t" + what + "\t" + url + "\t" + enc + "\t" + (url.find("{말}") == std::string::npos ? "-" : "예") + "\t" + page + "\tshop.example/item/*\t2026-12-20\t화면1\t평소\t-\t" + read + "\n";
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

int main() {
    tableParse();
    tableAddress();
    tableFill();
    if (bad) { std::printf("%d개 실패\n", bad); return 1; }
    std::puts("모두 통과");
    return 0;
}
