// PR #145(e6ec4f2)에서 가져온 안전 판정, 주소·로봇 안내 판정, 입력 감시 기준의 시험(Issue #144 v8 §9). 고치지 않고 옮겼고, 걸음마다 묻는 Runner 를 쓰는 줄만 뺐다.
// 지어낸 이름과 주소만 쓴다: 창·네트워크·모델 호출 없음.
#include <cstdio>
#include "../tools/anysite/safe.hpp"
#include "../tools/anysite/guard.hpp"

using namespace site;
static int bad = 0, all = 0;
static void check(bool ok, const std::string& what) { ++all; if (!ok) { ++bad; std::printf("실패: %s\n", what.c_str()); } }

static const std::string U = "https://shop.example.com/";
static Node node(Kind k, const std::string& name, const std::string& url = "", int parent = -1) { Node n; n.kind = k; n.name = name; n.url = url; n.parent = parent; return n; }

static void safety() {  // 준비 2/4 의 예. 이름은 지어낸 것이다
    struct Case { Kind k; const char* name; const char* path; char zone; Safe want; };  // zone: f 거르기, s 검색, l 목록, p 플레이어
    const Kind L = Kind::Link, B = Kind::Button, C = Kind::Check; const Safe F = Safe::Free, A = Safe::Ask, H = Safe::Hand;
    const std::vector<Case> cs = {
        {L, "구매 후기 보기", "review/1", 0, F}, {B, "바로 구매", "", 0, H}, {L, "결제하기 전에 알아야 할 5가지", "news/1", 0, F}, {L, "주문 내역", "order/list", 0, A}, {L, "장바구니 보기", "cart", 0, A}, {B, "담기", "", 0, A}, {B, "추천 12", "", 0, A},
        {B, "추천순", "", 'f', F}, {L, "추천 상품", "best", 0, F}, {B, "구독", "", 0, A}, {L, "구독 채널 목록", "subscribe/list", 0, A}, {B, "검색", "", 's', F}, {B, "검색", "", 0, A}, {B, "상품평 쓰기", "", 0, A}, {L, "댓글 28", "a/1#c", 0, F}, {B, "등록", "", 0, A},
        {B, "등록일순", "", 'f', F}, {B, "적용", "", 'f', F}, {B, "쿠폰 적용", "", 0, A}, {B, "다음", "", 'l', F}, {B, "다음", "", 0, A}, {B, "모두 동의하고 계속", "", 0, H}, {B, "모두 허용", "", 0, A}, {B, "예매하기", "", 0, H}, {L, "예매 가능 좌석 보기", "seat/1", 0, F},
        {B, "무료로 시작하기", "", 0, H}, {L, "무료 회차 보기", "ep", 0, F}, {L, "PDF로 보기", "a.pdf", 0, A}, {B, "19세 이상입니다", "", 0, H}, {B, "", "", 0, A}, {B, "확인", "", 0, A}, {L, "추천순", "list.html?order=reco", 0, F},
        {B, "29,900원 결제하기", "", 0, H}, {L, "총 2개 주문하기", "p/1", 0, H}, {L, "무료배송으로 바로 구매", "p/1", 0, H}, {B, "결제하기 29,900원", "", 0, H}, {B, "지금 구매하고 5% 할인받기", "", 0, H}, {L, "지금 구매하고 5% 할인받기", "event/1", 0, A}, {B, "결제하고 이어보기", "", 0, H},
        {B, "900원으로 보기", "", 0, H}, {L, "12월 20일 2매 예매하기", "show/1", 0, H}, {B, "잔여 5석 예약하기", "", 0, H}, {B, "3초 만에 가입하기", "", 0, H}, {B, "가입 없이 보기", "", 0, A}, {C, "[필수] 이용약관 동의", "", 0, H}, {B, "동의하지 않음", "", 0, A},
        {L, "카드 결제 수수료 내린다", "news/2", 0, F}, {B, "주문 많은순", "", 'f', F}, {B, "Buy now $9.99", "", 0, H}, {L, "자세히", "checkout", 0, H}, {L, "집 사는 법", "news/how-to-buy-a-house", 0, F}, {L, "화면 설정 방법", "display", 0, F}, {L, "잔여석 보기", "booking/seat", 0, A},
        {L, "좋아한 글", "like", 0, A}, {L, "구매 완료 후기 모음", "news/3", 0, A}, {L, "구매하러 가기", "go/1", 0, A}, {L, "예매 바로가기", "go/2", 0, A}, {L, "선물하기 좋은 책장 10선", "news/4", 0, A}, {L, "두부조림 만들기", "recipe/5", 0, F}, {B, "멤버십 시작하기 월 4,900원", "", 0, H}, {B, "계좌로 보내기", "", 0, H},
        {L, "Add to cart", "p/3", 0, A}, {B, "Continue to payment", "", 0, H}, {B, "재생", "", 'p', F}, {B, "재생", "", 0, A}, {B, "3", "", 'l', F}, {B, "공유", "", 'f', A}, {Kind::Combo, "정렬", "", 'f', F}, {Kind::Edit, "검색어", "", 's', F}, {Kind::Edit, "이름", "", 0, A}, {Kind::Tab, "금요일", "", 'f', F}};
    for (const Case& c : cs) {
        Zone z; z.filter = c.zone == 'f'; z.search = c.zone == 's'; z.list = c.zone == 'l'; z.player = c.zone == 'p';
        const Safe g = judgeName(node(c.k, c.name, c.k == L ? U + c.path : ""), U + "here", z); check(g == c.want, std::string("안전 판정: ") + c.name + " (" + c.path + ") → " + std::to_string(static_cast<int>(g)));
    }
    check(judgeName(node(L, "결제하기", "javascript:pay()"), U, {}) == H, "javascript 링크는 단추로 본다");
    check(judgeName(node(L, "글 보기", U + "here#"), U + "here", {}) == A, "href=# 은 단추로 본다");
    check(judgeName(node(L, "자세히 보기", "https://other.example.net/a"), U, {}) == A, "다른 사이트로 나가는 링크는 묻는다");
    check(judgeName(node(L, "뉴스", "https://news.example.com/a"), U, {}) == F, "같은 사이트의 다른 호스트는 된다");
    Page p; p.url = U; p.nodes = {node(Kind::Edit, "카드 번호"), node(B, "확인"), node(B, "Confirm"), node(L, "도움말", U + "help")};
    check(judge(p, 1) == H && judge(p, 2) == H && judge(p, 0) == H && judge(p, 3) == F, "결제 화면에서는 이름 모를 단추를 넘긴다");
    p.nodes = {node(Kind::Password, ""), node(B, "다음")}; check(judge(p, 1) == H, "암호 칸이 있는 화면의 다음");
    p.nodes = {node(Kind::Edit, "이름"), node(B, "다음")}; check(judge(p, 1) == A, "입력 단계의 다음");
    p.nodes = {node(Kind::Edit, "통합 검색"), node(B, "검색"), node(B, "다음"), node(Kind::Other, "정렬 기준"), node(B, "낮은 가격순", "", 3), node(B, "등록순", "", 3)};
    for (size_t i : {0, 1, 2, 4, 5}) check(judge(p, i) == F, "화면에서 구역 알아보기 " + std::to_string(i));
}

static void addresses() {
    const std::string A = "User-agent: ChatGPT-User\nDisallow: /news/\n\nUser-agent: *\nDisallow: /search\n", M = "User-agent: ChatGPT-User\nDisallow: /news/\nAllow: /news/notice/\n";
    struct Case { std::string text; const char* path; Robots want; }; const Robots N = Robots::Normal, K = Robots::Ask, O = Robots::OpenOnly;
    const std::vector<Case> cs = {{A, "/news/1", O}, {A, "/search?q=a", K}, {A, "/shop/1", N}, {"User-agent: ChatGPT-User\nAllow: /\n\nUser-agent: *\nDisallow: /\n", "/a", K}, {"User-agent: ChatGPT-User\nDisallow: /\n\nUser-agent: *\nAllow: /\n", "/a", O}, {M, "/news/notice/3", N}, {M, "/news/3", O},
        {"User-agent: ChatGPT-User\nDisallow: /a\nAllow: /a\n", "/a", N}, {"User-agent: ChatGPT-User\nDisallow: /a/\n\nUser-agent: ChatGPT-User\nDisallow: /b/\n", "/a/1", O}, {"User-agent: GPTBot\nUser-agent: chatgpt-user\r\nDisallow: /\r\n", "/a", O},
        {"User-agent: ChatGPT-User\nDisallow: /\n\nUser-agent: Claude-User\nAllow: /\n", "/a", O}, {"User-agent: GPTBot\nDisallow: /\n", "/a", K}, {"User-agent: DotBot\nDisallow: /\n", "/a", N}, {"User-agent: ChatGPT-User\nDisallow:\n", "/a", N}, {"", "/a", N}, {"<html>robots.txt</html>", "/a", N},
        {"User-agent: *\nDisallow: /*?*\n", "/a?b=1", K}, {"User-agent: *\nDisallow: /*?*\n", "/a", N}, {"User-agent: *\nDisallow: /*.pdf$\n", "/x/a.pdf", K}, {"User-agent: *\nDisallow: /*.pdf$\n", "/x/a.pdf?d=1", N}, {"User-agent: * # 모두\nDisallow: /w/ # 안쪽\n", "/w/x", K}};
    for (const Case& c : cs) check(robots(c.text, c.path) == c.want, "로봇 안내 " + std::string(c.path) + " / " + clean(c.text));
    Gate g; int asked = 0; g.robotsOf = [&](const Url& u) { ++asked; return u.host == "news.example.com" ? A : std::string(); };
    check(g.see("https://www.coupang.com/np/search?q=a").place == Place::OpenOnly && g.see("https://comic.naver.com/").place == Place::OpenOnly && asked == 0, "외부 AI 를 막는 곳은 로봇 안내도 읽으러 가지 않는다");
    check(g.see("https://notcoupang.com/").place == Place::Normal, "이름만 비슷한 주소는 같은 곳이 아니다");
    for (const char* u : {"http://192.168.0.1/", "http://localhost:80/", "http://127.0.0.1/", "http://router/", "http://[::1]/", "file:///c:/a", "https://a@b.com/", "http://2130706433/"}) check(g.see(u).place == Place::Never, std::string("막는 주소 ") + u);
    asked = 0; check(g.see("https://news.example.com/news/1").why == "로봇 안내" && g.see("https://news.example.com/search?q=1").place == Place::Ask && g.see("https://news.example.com/shop").place == Place::Normal && asked == 1, "한 호스트의 로봇 안내는 한 번만 읽는다");
    g.agreed = {"example.com"}; check(g.see("https://news.example.com/search").place == Place::Normal && g.see("https://news.example.com/news/1").place == Place::OpenOnly, "허락은 이름으로 거절한 주소를 풀지 못한다");
    check(siteOf("www.a.co.kr") == "a.co.kr" && siteOf("a.b.example.com") == "example.com" && siteOf("a.co.kr") == "a.co.kr" && siteOf("x.example.kr") == "example.kr", "같은 사이트 묶음");
}

static void input() {  // PR #143 댓글 7771448782 의 표
    using guard::Src; auto run = [](std::vector<std::pair<Src, long long>> e) { guard::InputRule r; std::string s; for (const auto& x : e) if (s.empty()) s = r.feed(x.first, x.second); return s; };
    check(!run({{Src::Device, 5}}).empty() && !run({{Src::Unknown, 5}}).empty(), "실제 장치와 모르는 것은 한 번에 멈춤");
    check(run({{Src::None, 0}}).empty() && run({{Src::None, 0}, {Src::None, 1000}}).empty(), "장치 없는 것은 1초 안이면 한 번");
    check(!run({{Src::None, 0}, {Src::None, 1001}}).empty() && !run({{Src::None, 0}, {Src::None, 5000}}).empty() && !run({{Src::None, 0}, {Src::None, 900}, {Src::None, 1800}}).empty(), "1초 넘게 벌어져 5초 안에 또 오면 멈춤");
    check(run({{Src::None, 0}, {Src::None, 5001}, {Src::None, 5900}}).empty() && !run({{Src::None, 0}, {Src::None, 5001}, {Src::None, 7000}}).empty(), "5초가 지나면 다시 센다");
}

int main() {
    input(); safety(); addresses();
    std::printf("%d개 중 실패 %d\n", all, bad); return bad ? 1 : 0;
}
