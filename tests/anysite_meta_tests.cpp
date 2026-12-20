// 사이트가 적어 둔 정보 읽기(Issue #144 v6 §3-3 1겹). 지어낸 HTML과 이 PC의 로컬 가짜 서버(127.0.0.1)만 쓴다. 모델·외부 웹은 부르지 않는다.
#include "../tools/anysite/robotsplace.hpp"
#include <atomic>
#include <cstdio>
#include <functional>

static int failures = 0;
#define CHECK(c) do { if (!(c)) { std::printf("FAIL anysite_meta_tests.cpp:%d %s\n", __LINE__, #c); ++failures; } } while (0)
static void same(int line, const std::string& got, const std::string& want) {
    if (got != want) { std::printf("FAIL anysite_meta_tests.cpp:%d\n  got  %s\n  want %s\n", line, got.c_str(), want.c_str()); ++failures; }
}
#define SAME(got, want) same(__LINE__, got, want)

// B 판정 7863536917 제한 1: 따옴표 안의 > 에서 태그가 끝나지 않는다. 속성 값이 글로 들어오지 않는다
static void quotedAttributes() {
    SAME(meta::screenText("<p>앞<span data-mw='{\"parts\":[\"a>b\"]}'>뒤</span></p>"), "앞 뒤");
    SAME(meta::screenText("<div title=\"x > y\" class=a>본문</div><p>둘째</p>"), "본문\n둘째");
    SAME(meta::screenText("<a href=/x?a=1>링크</a>"), "링크");
    SAME(meta::screenText("<p>3 < 5 이고 x <= y</p>"), "3 < 5 이고 x <= y");
    meta::Tag t; CHECK(meta::parseTag("<img alt='a>b' src=\"/i.png\" data-x=1 hidden/>", 0, t));
    CHECK(t.name == "img" && t.selfClosed && t.attrs.size() == 4 && *meta::attr(t, "alt") == "a>b" && *meta::attr(t, "src") == "/i.png" && *meta::attr(t, "data-x") == "1" && meta::attr(t, "hidden")->empty());
}
// 화면 글: 그려지는 글만
static void screen() {
    SAME(meta::screenText("<html><head><title>탭 제목</title><script>var a='<p>스크립트</p>';</script></head><body><nav>메뉴</nav><p>본문 <b>굵게</b></p>"
        "<div hidden><p>숨김</p><div>안쪽</div></div><span aria-hidden=\"true\">장식</span><template><p>틀</p></template><!-- <p>주석</p> --><p>끝&amp;</p></body></html>"),
        "메뉴\n본문 굵게\n장식\n끝&");  // aria-hidden 은 화면에 보인다(B 판정 R2-1 ①)
    SAME(meta::key(" 무선 <b>마우스</b> M-1 "), "무선b마우스bm1");  // key 는 글만 받는다. 구두점도 뗀다(R2-1 ②)
    SAME(meta::key("“책장”, 화이트·80×28 cm…"), "책장화이트80×28cm");
    SAME(meta::key("Logitech&nbsp;M 650"), "logitechm650");
}

// 한 칸을 "종류|이름|값들|주소|출처" 로
static std::string line(const meta::Item& it) {
    std::string v; for (const meta::Val& x : it.values) v += (v.empty() ? "" : ";") + x.what + "=" + x.text;
    return it.kind + "|" + it.name + "|" + v + "|" + it.url + "|" + it.from;
}
static std::string lines(const meta::Found& f) { std::string o; for (const meta::Item& it : f.items) o += (o.empty() ? "" : "\n") + line(it); return o; }
static std::string ld(const std::string& json) { return "<script type=\"application/ld+json\">" + json + "</script>"; }

// JSON-LD: 상품 이름·가격·평점, 글 제목·날짜, 영상 제목·길이, 행사 이름·날짜만
static void jsonLd() {
    meta::Found f = meta::read("<html><head>" + ld(R"({"@context":"https://schema.org","@type":"Product","name":"무선 마우스 M1","url":"https://shop.example/p/1",
        "offers":{"@type":"AggregateOffer","lowPrice":"19,900","highPrice":"25000","priceCurrency":"KRW"},"aggregateRating":{"@type":"AggregateRating","ratingValue":4.5,"reviewCount":"12"}})") +
        "</head><body></body></html>");
    SAME(lines(f), "product|무선 마우스 M1|price=19,900 KRW;rating=4.5|https://shop.example/p/1|json-ld");
    CHECK(f.blocks == 1 && f.badBlocks == 0);
    // @graph, 목록(ItemList) 안의 칸, 여러 값 중 가장 싼 것, 타입 앞의 주소
    f = meta::read(ld(R"({"@context":"https://schema.org","@graph":[{"@type":"WebSite","name":"사이트"},{"@type":"NewsArticle","headline":"새 기사 &amp; 소식","name":"다른 이름","datePublished":"2026-12-18T09:00:00+09:00","dateModified":"2026-12-19"},
        {"@type":"ItemList","itemListElement":[{"@type":"ListItem","position":1,"item":{"@type":"http://schema.org/Product","name":"책장 A","offers":[{"@type":"Offer","price":30000},{"@type":"Offer","price":"29900.5","priceCurrency":"KRW"}]}},
        {"@type":"ListItem","position":2,"item":{"@type":["Product","Thing"],"name":"책장 B","offers":{"@type":"Offer","priceSpecification":{"@type":"PriceSpecification","price":"45000"}}}}]}]})"));
    SAME(lines(f), "article|새 기사 & 소식|date=2026-12-18T09:00:00+09:00||json-ld\nproduct|책장 A|price=29900.5 KRW||json-ld\nproduct|책장 B|price=45000||json-ld");
    CHECK(f.otherTypes["WebSite"] == 1 && f.otherTypes["ItemList"] == 1 && f.otherTypes["ListItem"] == 2 && f.otherTypes["Offer"] == 3);
    // 영상, 행사, 배열로 된 블록, 스크립트 type 의 대소문자·매개변수, 주석으로 감싼 것
    f = meta::read("<SCRIPT TYPE='Application/LD+JSON; charset=utf-8'><!--\n" + std::string(R"([{"@type":"VideoObject","name":"영상 제목 😀","duration":"PT1H2M3S","uploadDate":"2026-01-01"},
        {"@type":"MusicEvent","name":"송년 음악회","startDate":"2026-12-31T19:30","endDate":"2026-12-31T21:30","location":{"@type":"Place","name":"콘서트홀"}},{"@type":"Recipe","name":"김치찌개"}])") + "\n--></SCRIPT>");
    SAME(lines(f), "video|영상 제목 \xF0\x9F\x98\x80|length=PT1H2M3S||json-ld\nevent|송년 음악회|date=2026-12-31T19:30;end=2026-12-31T21:30||json-ld");
    CHECK(f.otherTypes["Recipe"] == 1 && f.otherTypes["Place"] == 1);
    // 이름이 없으면 칸이 아니다. 같은 칸이 두 번 적혀 있으면 한 번만
    f = meta::read(ld(R"({"@type":"Product","offers":{"price":1}})") + ld(R"({"@type":"Event","name":"행사","startDate":"2027-01-02"})") + ld(R"({"@type":"Event","name":"행사","startDate":"2027-01-02"})"));
    SAME(lines(f), "event|행사|date=2027-01-02||json-ld");
    CHECK(f.unnamed == 1);
    // 깨진 블록은 세고 넘어간다. 아주 깊은 것도 멈추지 않는다
    f = meta::read(ld(R"({"@type":"Product","name":"x",)") + ld(std::string(100000, '[')) + ld("{\"@type\":\"Product\",\"name\":\"뒤 상품\"} ;"));
    CHECK(f.blocks == 3 && f.badBlocks == 2);
    SAME(lines(f), "product|뒤 상품|||json-ld");
}

// microdata: itemscope·itemtype·itemprop. 값은 content, href, src, datetime 속성이나 안의 글
static void microdata() {
    meta::Found f = meta::read(R"(<ul><li itemscope itemtype="https://schema.org/Product"><a itemprop="url" href="/p/9"><span itemprop="name">게이밍 <b>키보드</b></span></a>
        <div itemprop="offers" itemscope itemtype="http://schema.org/Offer"><span itemprop="price" content="59000">59,000원</span><meta itemprop="priceCurrency" content="KRW"></div>
        <div itemprop="aggregateRating" itemscope itemtype="https://schema.org/AggregateRating"><span itemprop="ratingValue">4.8</span></div></li>
        <li itemscope itemtype="https://schema.org/BlogPosting"><h2 itemprop="headline">글 제목</h2><time itemprop="datePublished" datetime="2026-12-01">12월 1일</time></li>
        <li itemscope itemtype="https://schema.org/VideoObject"><meta itemprop="name" content="짧은 영상"><meta itemprop="duration" content="PT45S"></li>
        <li itemscope itemtype="https://schema.org/Organization"><span itemprop="name">회사</span></li></ul>)");
    SAME(lines(f), "product|게이밍 키보드|price=59000 KRW;rating=4.8|/p/9|microdata\narticle|글 제목|date=2026-12-01||microdata\nvideo|짧은 영상|length=PT45S||microdata");
    CHECK(f.mdItems == 6 && f.otherTypes["Organization"] == 1 && f.otherTypes["Offer"] == 1);
    // 닫지 않은 요소, 스크립트 안의 가짜 itemscope 는 문제를 만들지 않는다
    const meta::Found g = meta::read(R"(<div itemscope itemtype="https://schema.org/Event"><p><span itemprop="name">행사 이름<meta itemprop="startDate" content="2027-03-01"><script>"<div itemscope itemtype='https://schema.org/Product'><span itemprop='name'>가짜</span></div>"</script></div>)");
    SAME(lines(g), "event|행사 이름|date=2027-03-01||microdata");
}

// 확인 질문: 화면 글에 이름이 없는 정보(로그인 등으로 화면이 다른 경우)를 쓰지 않는가
static void onScreen() {
    meta::Found f = meta::read(ld(R"([{"@type":"Product","name":"회원 전용 특가 상품","offers":{"price":100}},{"@type":"Product","name":"무선 마우스 M1","offers":{"price":200}},{"@type":"Product","name":"A","offers":{"price":300}},
        {"@type":"Product","name":"Logitech&nbsp;M650","offers":{"price":400}}])"));
    meta::markShown(f.items, "검색 결과\n무선 마우스  M1\n19,900원\nA 등급\nLOGITECH M650");
    CHECK(f.items.size() == 4 && !f.items[0].shown && f.items[1].shown && !f.items[2].shown && f.items[3].shown);  // 한 글자 이름은 어디에나 맞으므로 쓰지 않는다
    meta::markShown(f.items, "");
    for (const meta::Item& it : f.items) CHECK(!it.shown);
}

// B 판정 R2-1: aria-hidden 안의 보이는 글, 구두점만 다른 이름, aria-label·alt 에만 있는 이름은 쓰고, 끝이 다른 이름과 숨긴 글은 여전히 뺀다
static void onScreenR3() {
    const std::string page = "<html><head><title>GLADOM 글라돔 트레이</title></head><body><ul>"
        "<li><span aria-hidden=\"true\">무선 마우스 M1</span></li>"
        "<li><span>POÄNG 포엥</span> <span>암체어</span><span>자작나무</span></li>"
        "<li><a href=\"/p/2\" aria-label=\"KALLAX 칼락스 선반유닛\"><img src=\"k.jpg\"></a></li>"
        "<li><img src=\"h.jpg\" alt=\"HEMNES 헴네스 침대\"></li>"
        "<li><div style=\"color:red;DISPLAY : none\">LACK 라크 보조테이블</div><div hidden><a aria-label=\"TROFAST 트로파스트 수납\">MALM 말름 서랍</a></div>"
        "<script>var s='SKADIS 스코디스 보드';</script><style>.x{content:'BEKANT 베칸트 책상'}</style></li></ul></body></html>";
    const std::vector<std::pair<std::string, bool>> want = {
        {"무선 마우스 M1", true}, {"POÄNG 포엥 암체어, 자작나무", true}, {"KALLAX 칼락스 선반유닛", true}, {"HEMNES 헴네스 침대", true},
        {"무선 마우스 M1 블랙", false}, {"KALLAX 칼락스 선반유닛 화이트", false},  // 이름 끝이 화면과 다르다
        {"LACK 라크 보조테이블", false}, {"MALM 말름 서랍", false}, {"TROFAST 트로파스트 수납", false},  // display:none, hidden 안
        {"SKADIS 스코디스 보드", false}, {"BEKANT 베칸트 책상", false}, {"GLADOM 글라돔 트레이", false}};  // script, style, head
    std::vector<meta::Item> items;
    for (const auto& w : want) { meta::Item it; it.kind = "product"; it.name = w.first; items.push_back(it); }
    meta::markShown(items, meta::screenText(page));
    for (size_t i = 0; i < want.size(); ++i) if (items[i].shown != want[i].second) { std::printf("  shown 이 다름: %s\n", want[i].first.c_str()); CHECK(false); }
}

// v8 §3-3 앞부분 일치: 화면의 상품 이름이 적어 둔 이름의 앞부분과 통째로 같고(낱말이 끊긴 자리까지), 그 칸의 화면 글에 값이 모두 있으면 쓴다. 이름은 화면의 것
static void prefixMatch() {
    meta::Found f = meta::read(ld(R"([
        {"@type":"Product","name":"지어낸 무선 이어폰 프로 화이트","offers":{"price":"129000","priceCurrency":"KRW"},"aggregateRating":{"ratingValue":"4.7"}},
        {"@type":"Product","name":"지어낸 블루투스 스피커 미니 블랙","offers":{"price":"59000","priceCurrency":"KRW"}},
        {"@type":"Product","name":"지어낸 노트북거치대 실버","offers":{"price":"25000"}},
        {"@type":"Product","name":"지어낸 키보드 텐키리스 그레이","offers":{"price":"88000"},"aggregateRating":{"ratingValue":"4.9"}},
        {"@type":"Product","name":"지어낸 무선 이어폰 프로 블랙","offers":{"price":"129000","priceCurrency":"KRW"},"aggregateRating":{"ratingValue":"4.7"}},
        {"@type":"Product","name":"가 나","offers":{"price":"1000"}},
        {"@type":"NewsArticle","headline":"지어낸 소식 제목 속보","datePublished":"2026-12-19"}])"));
    const std::vector<meta::ScreenCell> cells = {
        {"지어낸 무선 이어폰 프로", "지어낸 무선 이어폰 프로 129,000원 별점 4.7 (1,204)"},       // 끝의 색만 다름, 값 모두 있음 → 씀
        {"지어낸 블루투스 스피커 미니", "지어낸 블루투스 스피커 미니 49,000원"},               // 값이 다름 → 뺌
        {"지어낸 노트북", "지어낸 노트북 25,000원"},                                           // 낱말 중간에서 끊김 → 뺌
        {"지어낸 키보드 텐키리스", "지어낸 키보드 텐키리스 88,000원"},                          // 평점이 칸에 없음 → 뺌
        {"가", "가 1,000원"},                                                                   // 한 글자 → 뺌
        {"지어낸 소식 제목", "지어낸 소식 제목 2026-12-19"}};                                    // 상품이 아님 → 앞부분 일치를 쓰지 않음
    meta::markShown(f.items, "");
    meta::markPrefix(f.items, cells);
    CHECK(f.items.size() == 7);
    if (f.items.size() != 7) return;
    CHECK(f.items[0].shown && f.items[0].prefix && f.items[0].name == "지어낸 무선 이어폰 프로" && f.items[0].listed == "지어낸 무선 이어폰 프로 화이트" && f.items[0].values.size() == 2);
    for (size_t i = 1; i < 7; ++i) if (f.items[i].shown) { std::printf("  쓰면 안 됨: %s\n", f.items[i].name.c_str()); CHECK(false); }
    CHECK(f.items[4].name == "지어낸 무선 이어폰 프로 블랙");  // 한 칸은 한 번만 쓴다: 같은 칸에 둘을 붙이지 않는다
    CHECK(f.items[1].name == "지어낸 블루투스 스피커 미니 블랙" && !f.items[1].prefix);  // 쓰지 않은 칸은 이름을 바꾸지 않는다
    meta::Found g = meta::read(ld(R"({"@type":"Product","name":"지어낸 무선 이어폰 프로","offers":{"price":"129000"}})"));
    meta::markShown(g.items, "지어낸 무선 이어폰 프로 129,000원"); meta::markPrefix(g.items, cells);
    CHECK(g.items.size() == 1 && g.items[0].shown && !g.items[0].prefix);  // 이름이 통째로 있으면 원래대로(앞부분 일치가 아님)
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

// 페이지 받기: #142 §4-4 의 규칙과, 확인 질문 "받는 요청에 쿠키가 실리지 않는가"
static void pages() {
    std::string robotsTxt = "User-agent: *\nDisallow: /private\n";
    int robotsCode = 200;
    const std::string page = "<html><body><p>무선 마우스 M1 19,900원</p>" + ld(R"({"@type":"Product","name":"무선 마우스 M1","offers":{"price":19900}})") + "</body></html>";
    Fake f([&](const std::string& path) -> Fake::Resp {
        if (path == "/robots.txt") return robotsCode == 200 ? ok(robotsTxt) : status(robotsCode);
        if (path == "/page" || path == "/page2") return ok(page, "Set-Cookie: sid=abc; Path=/\r\n");
        if (path.rfind("/hop", 0) == 0) { const int n = std::atoi(path.c_str() + 4); return n ? status(302, "Location: /hop" + std::to_string(n - 1) + "\r\n") : ok(page); }
        if (path == "/to-internal") return status(302, "Location: http://10.255.255.1/secret\r\n");
        if (path == "/to-name") return status(301, "Location: http://intranet.example/\r\n");
        if (path == "/cookie") return status(302, "Set-Cookie: sid=abc; Path=/\r\nLocation: /page2\r\n");
        if (path == "/slow") return {ok(page).text, 5000};
        if (path == "/big") return ok("<p>" + std::string(3u << 20, 'a') + "</p>");
        if (path == "/login") return status(401, "WWW-Authenticate: Basic realm=\"x\"\r\n");
        if (path == "/captcha") return ok("<html><body><p>Please verify you are human before you continue to this site.</p><div class=\"g-recaptcha\"></div></body></html>");
        if (path == "/euckr") {
            const std::wstring w = L"<html><head><meta charset=\"euc-kr\"></head><body><p>책장 A</p><span itemscope itemtype=\"https://schema.org/Product\"><span itemprop=\"name\">책장 A</span></span></body></html>";
            const int n = WideCharToMultiByte(949, 0, w.c_str(), -1, nullptr, 0, nullptr, nullptr); std::string b(static_cast<size_t>(n - 1), '\0');
            WideCharToMultiByte(949, 0, w.c_str(), -1, b.data(), n, nullptr, nullptr); return ok(b);
        }
        return status(404);
    });
    web::Policy p;  // 가짜 서버(127.0.0.1)만 내부가 아닌 것으로 본다. 나머지는 제품 규칙 그대로
    p.internal = [](const std::string& ip) { return ip != "127.0.0.1" && web::internalIp(ip); };
    p.resolve = [](const std::string& h) { return h == "intranet.example" ? std::vector<std::string>{"192.168.0.10"} : web::resolveAll(h); };
    auto get = [&](const std::string& path) { web::Robots r; return web::fetch(f.base() + path, p, r); };

    web::Fetched g = get("/page");
    CHECK(g.why.empty() && g.status == 200 && g.html == page);
    // 명세의 상한 그대로
    const web::Policy real;
    CHECK(real.pageMs == 10000 && real.maxBytes == (2u << 20) && real.maxHops == 3);
    // 쿠키를 받아도 다음 요청에 싣지 않는다: 넘겨주기 안에서도, 같은 주소를 다시 받을 때도
    { web::Robots r; CHECK(web::fetch(f.base() + "/cookie", p, r).why.empty() && web::fetch(f.base() + "/page", p, r).why.empty() && web::fetch(f.base() + "/page2", p, r).why.empty()); }
    CHECK(f.count("/page2") == 2);
    for (const std::string& q : f.seen()) {
        const std::string lo = meta::lowerAscii(q);
        if (lo.find("\r\ncookie:") != std::string::npos) { std::puts("FAIL 쿠키를 보냈다"); ++failures; }
        if (lo.find("\r\nauthorization:") != std::string::npos) { std::puts("FAIL 인증 정보를 보냈다"); ++failures; }
    }
    // 넘겨주기 3번까지. 넘겨줄 때마다 내부 주소를 다시 막는다(연결하기 전에)
    CHECK(get("/hop3").why.empty());
    SAME(get("/hop4").why, "넘겨주기 3번 넘음");
    SAME(get("/to-internal").why, "내부 주소");
    SAME(get("/to-name").why, "내부 주소");
    { web::Policy real2 = p; real2.internal = web::internalIp; web::Robots r; SAME(web::fetch(f.base() + "/page", real2, r).why, "내부 주소"); }
    // robots.txt
    SAME(get("/private/x").why, "robots.txt가 막음"); CHECK(!f.asked("/private/x"));
    robotsTxt = "User-agent: suzune\nDisallow: /\n"; SAME(get("/page").why, "robots.txt가 막음");
    // §5-2: 사용자가 시켜서 움직이는 AI 를 이름으로 들어 막은 주소는 읽지 않는다. 그 주소에만
    robotsTxt = "User-agent: *\nAllow: /\n\nUser-agent: ChatGPT-User\nDisallow: /news\n";
    SAME(get("/news/1").why, "robots.txt가 AI 비서를 막음"); CHECK(!f.asked("/news/1")); CHECK(get("/page").why.empty());
    robotsTxt = "User-agent: Claude-User\nUser-agent: Perplexity-User\nDisallow: /\n"; SAME(get("/page").why, "robots.txt가 AI 비서를 막음");
    robotsTxt = "User-agent: GPTBot\nUser-agent: Googlebot\nDisallow: /\n"; CHECK(get("/page").why.empty());  // 검색·학습 로봇만 막은 것은 여기에 들지 않는다
    robotsCode = 404; CHECK(get("/page").why.empty());
    robotsCode = 503; SAME(get("/page").why, "robots.txt가 막음");
    robotsCode = 404;
    // 시간과 크기
    { web::Policy quick = p; quick.pageMs = 1000; web::Robots r; const auto t0 = web::Clock::now(); g = web::fetch(f.base() + "/slow", quick, r);
      const auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(web::Clock::now() - t0).count();
      SAME(g.why, "시간 초과"); CHECK(ms >= 900 && ms < 2000 && g.html.empty()); }
    SAME(get("/big").why, "비었거나 2MB 넘음");
    SAME(get("/login").why, "로그인이 필요함");
    SAME(get("/captcha").why, "로봇 확인");
    SAME(get("/nothing").why, "HTTP 404");
    // 글자 코드를 UTF-8 로 바꾼 뒤 읽는다
    g = get("/euckr");
    meta::Found m = meta::read(g.html); meta::markShown(m.items, meta::screenText(g.html));
    CHECK(g.why.empty() && m.items.size() == 1 && m.items[0].name == "책장 A" && m.items[0].shown);
}

// §5-2 와 1겹 받기를 같은 robots.txt 로 함께 낸다. 저장 준비의 "허용"과 저장 도구의 "로봇 안내"가 엇갈린 경우(검색·학습 로봇만 막음)를 담는다
static void places() {
    std::string robotsTxt; int robotsCode = 200, robotsDelay = 0, robotsHops = 0;
    Fake f([&](const std::string& path) -> Fake::Resp {
        if (path == "/robots.txt") {
            if (robotsHops) return status(302, "Location: /rh" + std::to_string(robotsHops - 1) + "\r\n");  // robots.txt 의 넘겨주기 robotsHops 번
            return robotsCode == 200 ? Fake::Resp{ok(robotsTxt).text, robotsDelay} : robotsCode == 0 ? Fake::Resp{""} : status(robotsCode);  // 0: 답 없이 끊음(망 오류)
        }
        if (path.rfind("/rh", 0) == 0) { const int n = std::atoi(path.c_str() + 3); return n ? status(302, "Location: /rh" + std::to_string(n - 1) + "\r\n") : ok(robotsTxt); }
        return ok(kPage);
    });
    web::Policy p; p.internal = [](const std::string& ip) { return ip != "127.0.0.1" && web::internalIp(ip); };
    auto both = [&](const std::string& path) { web::RobotsBoth b(p); b.gate.inner = [](const site::Url&) { return false; }; return b.judge(f.base() + path); };
    auto word = [](const web::Both& b) { return std::string(web::placeWord(b.place.place)); };
    // 검색·학습 로봇 이름에만 Disallow: / (F04·F05·F09 의 꼴): 받기는 되지만 가는 곳은 묻기
    robotsTxt = "User-agent: *\nAllow: /\n\nUser-agent: Amazonbot\nDisallow: /\n\nUser-agent: GPTBot\nDisallow: /\n";
    web::Both b = both("/n/search?keyword=a"); SAME(b.fetch, ""); SAME(word(b), "처음 한 번 묻기"); SAME(b.place.why, "로봇 안내");
    // 모두("*")에게 거절: 받지 않고, 가는 곳은 묻기
    robotsTxt = "User-agent: *\nDisallow: /\n";
    b = both("/a"); SAME(b.fetch, "robots.txt가 막음"); SAME(word(b), "처음 한 번 묻기");
    // 사용자가 시킨 AI 를 이름으로 거절: 받지 않고, 열기만
    robotsTxt = "User-agent: *\nAllow: /\n\nUser-agent: ChatGPT-User\nDisallow: /\n";
    b = both("/a"); SAME(b.fetch, "robots.txt가 AI 비서를 막음"); SAME(word(b), "열기만");
    // 막은 데가 없음
    robotsTxt = "User-agent: *\nDisallow: /private\n";
    b = both("/a"); SAME(b.fetch, ""); SAME(word(b), "그냥 됨");
    b = both("/private/1"); SAME(b.fetch, "robots.txt가 막음"); SAME(word(b), "처음 한 번 묻기");
    robotsCode = 404; b = both("/a"); SAME(b.fetch, ""); SAME(word(b), "그냥 됨");
    // v13 §5-2 받지 못했을 때(RFC 9309 2.3.1.4): 5xx·망 오류는 사이트 전체 거절로 보고 열기만. 4xx(403 포함)는 지금처럼
    robotsCode = 403; b = both("/a"); SAME(b.fetch, ""); SAME(word(b), "그냥 됨");
    robotsCode = 500; b = both("/a"); SAME(word(b), "열기만"); SAME(b.place.why, "로봇 안내(받지 못함)"); SAME(b.fetch, "가는 곳 규칙: 로봇 안내(받지 못함)");
    robotsCode = 503; b = both("/a"); SAME(word(b), "열기만");
    robotsCode = 0; b = both("/a"); SAME(word(b), "열기만"); SAME(b.place.why, "로봇 안내(받지 못함)");
    // 받지 못함은 기억하지 않는다: 같은 판정기로 다시 보면 다시 받고, 200 이 오면 그 글로 판정한다. 1겹 받기도 그때마다 다시 받는다
    { robotsCode = 500; robotsTxt = "User-agent: *\nDisallow: /private\n"; web::RobotsBoth one(p); one.gate.inner = [](const site::Url&) { return false; };
      const int before = f.count("/robots.txt"); SAME(web::placeWord(one.judge(f.base() + "/a").place.place), std::string("열기만"));
      SAME(web::placeWord(one.judge(f.base() + "/a").place.place), std::string("열기만")); CHECK(f.count("/robots.txt") == before + 2);
      web::Robots r; web::Url u; web::parseUrl(f.base() + "/a", u); SAME(r.allows(u, p, web::Clock::now() + std::chrono::seconds(5)), "robots.txt가 막음");
      robotsCode = 200; SAME(r.allows(u, p, web::Clock::now() + std::chrono::seconds(5)), "");
      SAME(web::placeWord(one.judge(f.base() + "/a").place.place), std::string("그냥 됨")); SAME(web::placeWord(one.judge(f.base() + "/private/1").place.place), std::string("처음 한 번 묻기")); }
    // 받지 못함의 경계(라운드 7): 시간 초과, 넘겨주기 4번, 이름을 풀지 못함은 열기만. 넘겨주기 3번까지는 그 글로 판정한다
    robotsCode = 200; robotsTxt = "User-agent: *\nDisallow: /private\n";
    { web::Policy quick = p; quick.pageMs = 800; robotsDelay = 2500; web::RobotsBoth one(quick); one.gate.inner = [](const site::Url&) { return false; };
      const auto t0 = web::Clock::now(); b = one.judge(f.base() + "/a"); robotsDelay = 0;
      const auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(web::Clock::now() - t0).count();
      SAME(word(b), "열기만"); SAME(b.place.why, "로봇 안내(받지 못함)"); SAME(b.fetch, "가는 곳 규칙: 로봇 안내(받지 못함)"); CHECK(ms < 2000); }
    robotsHops = 3; b = both("/private/1"); SAME(word(b), "처음 한 번 묻기"); SAME(b.fetch, "robots.txt가 막음");
    robotsHops = 4; b = both("/a"); SAME(word(b), "열기만"); SAME(b.place.why, "로봇 안내(받지 못함)"); SAME(b.fetch, "가는 곳 규칙: 로봇 안내(받지 못함)");
    robotsHops = 0;
    { web::Policy nameless = p; nameless.resolve = [](const std::string& h) { return h == "nohost.example" ? std::vector<std::string>{} : web::resolveAll(h); };
      web::RobotsBoth one(nameless); one.gate.inner = [](const site::Url&) { return false; };
      b = one.judge("http://nohost.example/a"); SAME(word(b), "열기만"); SAME(b.place.why, "로봇 안내(받지 못함)"); SAME(b.fetch, "가는 곳 규칙: 로봇 안내(받지 못함)"); }
    // 큰 robots.txt(v13 라운드 8, RFC 9309 2.5): 앞 512KiB 로 판정한다. 2MiB 도 넘어 앞부분을 얻지 못하면 받지 못함(열기만). 빈 robots.txt 는 규칙 없음 그대로
    { const size_t K = 512u << 10; const std::string top = "User-agent: *\nDisallow: /\n";
      auto pad = [](size_t n) { std::string t; while (t.size() + 81 <= n) t += "# " + std::string(78, '-') + "\n"; return t + std::string(n - t.size() - 1, '#') + "\n"; };  // 꼭 n 바이트의 주석 줄들
      robotsCode = 200;
      robotsTxt = top + pad(600u * 1024 - top.size()); b = both("/a"); SAME(word(b), "처음 한 번 묻기"); SAME(b.place.why, "로봇 안내"); SAME(b.fetch, "robots.txt가 막음");
      robotsTxt = top + pad(500u * 1024 - top.size()); b = both("/a"); SAME(word(b), "처음 한 번 묻기"); SAME(b.fetch, "robots.txt가 막음");
      robotsTxt = ""; b = both("/a"); SAME(word(b), "그냥 됨"); SAME(b.fetch, "");
      const std::string lead = "User-agent: *\nDisallow: /private\n";
      robotsTxt = lead + pad(K - lead.size()) + "Disallow: /\n"; b = both("/a"); SAME(word(b), "그냥 됨"); SAME(b.fetch, "");  // 경계 바로 뒤의 Disallow 는 보지 않는다
      b = both("/private/1"); SAME(word(b), "처음 한 번 묻기"); SAME(b.fetch, "robots.txt가 막음");  // 앞부분의 규칙은 본다
      robotsTxt = lead + pad(K - lead.size() - 13) + "Disallow: /pr" + "ivate2\n"; b = both("/promo"); SAME(word(b), "그냥 됨"); SAME(b.fetch, "");  // 경계에서 잘린 끝 줄은 버린다
      robotsTxt = lead + std::string(K, '#'); b = both("/private/1"); SAME(word(b), "처음 한 번 묻기"); SAME(b.fetch, "robots.txt가 막음");  // 경계 앞에 온전한 줄이 있으면 그 줄로 판정
      robotsTxt = std::string(K + 10, '#'); b = both("/a"); SAME(word(b), "열기만"); SAME(b.place.why, "로봇 안내(받지 못함)");  // 앞 512KiB 에 온전한 줄이 없음
      robotsTxt = "User-agent: *\nAllow: /\n" + pad((3u << 20) - 22); b = both("/a"); SAME(word(b), "열기만"); SAME(b.place.why, "로봇 안내(받지 못함)"); SAME(b.fetch, "가는 곳 규칙: 로봇 안내(받지 못함)");  // 2MiB 넘음
      CHECK(web::robotsHead("ab\ncd", 4) == std::optional<std::string>("ab\n") && web::robotsHead("ab\ncd", 9) == std::optional<std::string>("ab\ncd") && !web::robotsHead("abcdef", 3)
            && web::robotsHead("abc\nd", 4) == std::optional<std::string>("abc\n"));
      robotsTxt = "User-agent: *\nDisallow: /private\n"; }
    // 망 오류(답 없이 끊음)도 기억하지 않는다: 같은 판정기·같은 읽개로 다시 보면 다시 받는다
    { robotsCode = 0; web::RobotsBoth one(p); one.gate.inner = [](const site::Url&) { return false; };
      const int before = f.count("/robots.txt"); SAME(word(one.judge(f.base() + "/a")), "열기만");
      web::Robots r; web::Url u, v; web::parseUrl(f.base() + "/a", u); web::parseUrl(f.base() + "/private/1", v);
      SAME(r.allows(u, p, web::Clock::now() + std::chrono::seconds(5)), "robots.txt가 막음");
      robotsCode = 200; SAME(r.allows(u, p, web::Clock::now() + std::chrono::seconds(5)), ""); SAME(r.allows(v, p, web::Clock::now() + std::chrono::seconds(5)), "robots.txt가 막음");
      SAME(word(one.judge(f.base() + "/a")), "그냥 됨"); SAME(word(one.judge(f.base() + "/private/1")), "처음 한 번 묻기");
      CHECK(f.count("/robots.txt") == before + 4); }  // 끊긴 둘 + 다시 받은 둘(r 과 one 이 따로 받고, 받은 글은 기억한다)
    // robots.txt 는 한 주소에 한 번만 받는다(두 판정이 같은 글을 본다)
    robotsCode = 200; robotsTxt = "User-agent: GPTBot\nDisallow: /\n";
    { const int before = f.count("/robots.txt"); web::RobotsBoth one(p); one.gate.inner = [](const site::Url&) { return false; };
      SAME(web::placeWord(one.judge(f.base() + "/a").place.place), std::string("처음 한 번 묻기")); one.judge(f.base() + "/b"); CHECK(f.count("/robots.txt") == before + 1); }
    // 열기만 하는 곳 목록과 가지 않는 주소는 robots.txt 를 받으러 가지 않는다
    { web::RobotsBoth one(p); b = one.judge("https://www.coupang.com/np/search?q=a"); SAME(word(b), "열기만"); SAME(b.fetch, "가는 곳 규칙: 외부 AI"); }
    { web::RobotsBoth one(p); b = one.judge("http://192.168.0.1/"); SAME(word(b), "가지 않음"); SAME(b.fetch, "가는 곳 규칙: 내부망 주소"); }
    CHECK(!f.asked("/a") && !f.asked("/n/search?keyword=a"));  // 페이지는 받지 않는다
}

// v9 §3-3: 1겹은 받기 전에(넘겨받는 곳마다) §5-2 를 거친다. 처음 한 번 묻는 곳은 허락이 있을 때만 받는다. ItemList·ListItem 만 있는 정보는 쓰지 않는다
static void consent() {
    std::string robotsTxt = "User-agent: *\nAllow: /\n\nUser-agent: GPTBot\nDisallow: /\n";  // 학습 로봇만 막음: 묻기
    Fake f([&](const std::string& path) -> Fake::Resp {
        if (path == "/robots.txt") return ok(robotsTxt);
        if (path == "/go") return status(302, "Location: /asked/1\r\n");
        return ok(kPage);
    });
    web::Policy p; p.internal = [](const std::string& ip) { return ip != "127.0.0.1" && web::internalIp(ip); };
    auto fresh = [&] { auto b = std::make_unique<web::RobotsBoth>(p); b->gate.inner = [](const site::Url&) { return false; }; return b; };
    { auto b = fresh(); const web::Fetched x = b->fetch(f.base() + "/shop?q=a", false); SAME(x.why, "처음 한 번 묻는 곳: 허락 없음"); CHECK(!f.asked("/shop?q=a")); }
    { auto b = fresh(); const web::Fetched x = b->fetch(f.base() + "/shop?q=b", true); SAME(x.why, ""); CHECK(f.asked("/shop?q=b") && x.html == kPage);
      const web::Fetched y = b->fetch(f.base() + "/shop?q=c", false); SAME(y.why, "처음 한 번 묻는 곳: 허락 없음"); CHECK(!f.asked("/shop?q=c")); }  // 허락은 그 받기 한 번에만
    robotsTxt = "User-agent: GPTBot\nDisallow: /asked\n";  // 그냥 되는 주소에서 묻는 주소로 넘겨받음: 넘겨받은 곳을 받기 전에 멈춤
    { auto b = fresh(); const web::Fetched x = b->fetch(f.base() + "/go", false); SAME(x.why, "처음 한 번 묻는 곳: 허락 없음"); CHECK(f.asked("/go") && !f.asked("/asked/1")); }
    robotsTxt = "User-agent: *\nAllow: /\n\nUser-agent: ChatGPT-User\nDisallow: /\n";  // 열기만 하는 곳은 허락이 있어도 받지 않음
    { auto b = fresh(); const web::Fetched x = b->fetch(f.base() + "/open?q=a", true); SAME(x.why, "가는 곳 규칙: 로봇 안내"); CHECK(!f.asked("/open?q=a")); }
    { auto b = fresh(); const web::Fetched x = b->fetch("https://www.coupang.com/np/search?q=a", true); SAME(x.why, "가는 곳 규칙: 외부 AI"); }
    // 다나와 꼴: ItemList 와 ListItem(이름·주소·그림·순서)만 있으면 쓰는 칸이 없다
    const std::string list = R"(<script type="application/ld+json">{"@type":"ItemList","itemListElement":[{"@type":"ListItem","position":1,"name":"지어낸 쥐 1호 푸른","url":"https://shop.example/1","image":"https://shop.example/1.jpg"},{"@type":"ListItem","position":2,"name":"지어낸 쥐 2호","url":"https://shop.example/2"}]}</script>)";
    const meta::Found m = meta::read(list); CHECK(m.items.empty() && m.otherTypes.at("ItemList") == 1 && m.otherTypes.at("ListItem") == 2);
    const meta::Found md = meta::read(R"(<ol itemscope itemtype="https://schema.org/ItemList"><li itemprop="itemListElement" itemscope itemtype="https://schema.org/ListItem"><a itemprop="url" href="/1"><span itemprop="name">지어낸 쥐 3호</span></a><meta itemprop="position" content="1"></li></ol>)");
    CHECK(md.items.empty() && md.otherTypes.at("ListItem") == 1);
}

int main() {
    consent();
    places();
    quotedAttributes();
    screen();
    jsonLd();
    microdata();
    onScreen();
    onScreenR3();
    prefixMatch();
    pages();
    if (failures) std::printf("%d failures\n", failures); else std::puts("ok");
    return failures ? 1 : 0;
}
