// 말한 화면을 기본 브라우저로 열어 주기(Issue #144 v17 순서 1). 흉내 낸 실행기·모델·이름 풀이만 쓴다. 브라우저를 열지 않고 사이트에 연결하지 않는다.
// 목록에 없는 사이트와 막는 주소는 모두 지어낸 것(*.example)이다. 가지 않을 곳의 실제 이름·주소는 쓰지 않는다.
#include "../src/placewin.hpp"  // winsock2.h 가 windows.h 보다 먼저다
#include <atomic>
#include <chrono>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <thread>
#include "../src/commands.hpp"
#include "../src/placeeval.hpp"

static std::atomic<int> failures = 0;
#define CHECK(c) do { if (!(c)) { std::printf("FAIL place_tests.cpp:%d %s\n", __LINE__, #c); ++failures; } } while (0)
using namespace places;
static bool has(const std::string& s, const std::string& w) { return s.find(w) != std::string::npos; }

// 실행기 흉내. 연 주소를 적기만 한다. apps 에 있는 이름만 이 PC에 있다. 앱 이름은 지어낸 것이다
struct Desk : pc::Executor {
    std::vector<std::string> opened, ran, by; std::set<std::string> apps; bool broken = false, tube = false;  // by: 연 것마다 고른 브라우저와 창
    bool supports(pc::Action a) const override { using pc::Action; return a == Action::Focus || a == Action::Launch || a == Action::OpenFile || a == Action::OpenFolder || a == Action::OpenUrl || a == Action::VolumeSet || (tube && a == Action::YoutubePlay); }
    pc::Found find(pc::Action a, const std::string& w) override {
        if (a == pc::Action::OpenUrl) { const std::string u = files::normalUrl(pc::urlOf(w)); return u.empty() ? pc::Found{pc::Failure::Unsupported, files::badUrl(w), {}} : pc::Found{pc::Failure::None, "", {{u, u, w.find('>') == std::string::npos ? "" : dot::trim(w.substr(0, w.find('>'))), 0, 0}}}; }
        if (a == pc::Action::VolumeSet) return {pc::Failure::None, "", {{w, w, "", 0, 0}}};
        if (a == pc::Action::Launch) for (const auto& x : apps) if (w == x) return {pc::Failure::None, "", {{x, "D:\\" + x, "", 0, 0}}};
        return {pc::Failure::NoTarget, "그런 대상을 찾지 못했어.", {}};
    }
    pc::Done run(pc::Action a, const pc::Target& t) override {
        if (broken) return {pc::Failure::ExecFailed, "기본 브라우저가 없어."};
        if (a == pc::Action::OpenUrl) { opened.push_back(t.path); by.push_back(t.title); } else ran.push_back(t.label);
        return {pc::Failure::None, "열었어"};
    }
};
struct Model : ChatProvider {
    std::vector<std::string> plans; std::string answer; std::vector<std::string> sources; bool web = true, refuse = false;
    bool refuseFind = false; int decides = 0, finds = 0, others = 0; std::string note, sent, asked;
    std::string offer, act = "open.url", after;  // 대화 답에 붙는 작업 제안의 대상과 동작. after: 웹 자료로 한 답에 붙는 "동작 대상"
    int chats = 0;
    ChatResult reply(const std::string&) override { ++chats; ChatResult r{true, "응."}; if (!offer.empty()) { r.taskName = act; r.taskWords = offer; } return r; }
    ChatResult decide(const std::string& n, const std::string& in) override { note = n; sent = in; const std::string p = plans.empty() ? "none|x" : plans[(std::min)(static_cast<size_t>(decides), plans.size() - 1)]; ++decides; if (refuse) return no(); return {true, p}; }
    ChatResult search(const std::string&) override { ++others; return {true, "검색 결과"}; }
    ChatResult replyWeb(const std::string&, const std::string&) override { ++others; ChatResult r{true, "검색으로 답함"}; if (!after.empty()) { r.taskName = after.substr(0, after.find(' ')); r.taskWords = after.substr(after.find(' ') + 1); } return r; }
    static ChatResult no() { ChatResult r{false, "응답이 끝까지 생성되지 않았어."}; r.meta.refused = true; return r; }
    ChatResult find(const std::string&, const std::string& in) override { if (!web) return {false, kNoWebSearch}; asked = in; ++finds; if (refuseFind) return no(); ChatResult r{true, answer}; r.sources = sources; return r; }
    void addContext(const std::string&, const std::string&) override {}
    void noteContext(const std::string&) override {}
};
struct Pc {
    CommandContext ctx; Model model; std::shared_ptr<Desk> desk = std::make_shared<Desk>();
    explicit Pc(const std::filesystem::path& file = {}) {
        ctx.tasks.use(desk);
        auto p = std::make_shared<CommandContext::PlacePc>(); p->inner = [](const std::string& h) { return h == "inside.example"; }; ctx.placePc = p;
        auto b = std::make_shared<CommandContext::BundlePc>(); ctx.bundlePc = b;
        if (!file.empty()) ctx.places.useFile(file);
    }
    ChatResult say(const std::string& in, std::vector<std::string> plans = {}, const std::string& answer = {}, std::vector<std::string> sources = {}) {
        model.plans = std::move(plans); model.answer = answer; model.sources = std::move(sources); model.decides = model.finds = model.others = 0;
        return handleInput(model, ctx, in, VoiceNote{});
    }
    static long long id(const ChatResult& r) { return r.taskJson.empty() ? 0 : std::stoll(r.taskJson.substr(r.taskJson.find("\"id\":") + 5)); }
    ChatResult approve(const ChatResult& r, size_t pick = 0) { return afterApproval(model, ctx, ctx.tasks.approve(id(r), pick)); }
    ChatResult cancel(const ChatResult& r) { return afterApproval(model, ctx, ctx.tasks.cancel(id(r))); }
    std::string last() { return desk->opened.empty() ? std::string() : desk->opened.back(); }
};
static std::string cells(const std::string& site, const std::string& word, const std::string& list = "-", const std::string& order = "-", const std::string& then = "-", const std::string& never = "-", const std::string& suggest = "-") {
    return "종류: 화면\n사이트: " + site + "\n찾을 말: " + word + "\n목록: " + list + "\n순서: " + order + "\n뒤에 할 일: " + then + "\n막을 곳: " + never + "\n권할 곳: " + suggest;
}
static std::string found(const std::string& url, const std::string& verdict = "괜찮음") { return "판정: " + verdict + "\n종류: -\n주소: " + url + "\n다음 주소: -"; }
static std::string urlOf(const char* site, const Split& q) { const auto s = siteNamed(site); const Row* r = s ? choose(*s, q) : nullptr; return r ? fill(*r, q.word) : "없음"; }
static Split cut(const std::string& word, const std::string& list = "", const std::string& order = "") { Split q; q.kind = "화면"; q.word = word; q.list = list; q.order = order; return q; }

static void table() {
    // 주소 목록: 30곳까지, 모두 https 이고 안전 판정을 지난다. 찾을 말 자리는 검색과 문서에만 있다
    std::set<std::string> sites;
    for (const Row& r : rows()) {
        sites.insert(r.sites);
        const bool slot = std::string(r.url).find(kSlot) != std::string::npos;
        CHECK(slot == !(plainList(r) || std::string(r.list) == kHome));
        CHECK(refusal(fill(r, "가 나")).empty() && std::string(r.url).rfind("https://", 0) == 0);
        CHECK(siteNamed(firstName(r.sites)) && !siteNamed(firstName(r.sites))->home.empty());
    }
    CHECK(sites.size() <= 30);
    // 0-3b 에서 샌 것: 모델이 목록 이름 칸 없이 순위를 순서 칸에, 막연한 말을 찾을 말 칸에 적었다. 순위 목록이 있는 사이트면 그 줄이어야 한다(웹 검색으로 새지 않는다)
    CHECK(urlOf("티빙", cut("프로그램", "", "인기")) == "https://www.tving.com/");
    CHECK(urlOf("티빙", cut("", "순위")) == "https://www.tving.com/" && urlOf("티빙", cut("인기 프로그램")) == "https://www.tving.com/" && urlOf("티빙", cut("", "인기 순위", "인기")) == "https://www.tving.com/");
    // 게시판·분류 이름은 어느 칸에 있어도, 뒤에 게시판·면·기사 같은 말이 붙어도 같은 줄이다
    const std::string park = "https://www.clien.net/service/board/park";
    CHECK(urlOf("클리앙", cut("", "모두의공원")) == park && urlOf("클리앙", cut("모두의공원")) == park && urlOf("클리앙", cut("", "모두의 공원 게시판")) == park && urlOf("클리앙", cut("글", "모공", "최신")) == park);
    CHECK(urlOf("동아일보", cut("", "경제")) == "https://www.donga.com/news/Economy" && urlOf("동아일보", cut("기사", "경제 뉴스", "최신")) == "https://www.donga.com/news/Economy");
    CHECK(urlOf("SBS", cut("뉴스", "", "최신")) == "https://news.sbs.co.kr/news/newsflash.do" && urlOf("이케아", cut("책장")) == "https://www.ikea.com/kr/ko/cat/bookcases-10382/");
    // 싼 것·최신은 그 주소가 있으면 그것으로, 없으면 검색 화면으로
    CHECK(urlOf("다나와", cut("우산", "", "싼 것")) == "https://search.danawa.com/dsearch.php?query=%EC%9A%B0%EC%82%B0&sort=priceASC");
    CHECK(urlOf("에누리", cut("우산", "", "싼 것")) == "https://price.enuri.com/search?keyword=%EC%9A%B0%EC%82%B0");
    CHECK(urlOf("만개의레시피", cut("두부", "", "최신")) == "https://www.10000recipe.com/recipe/list.html?q=%EB%91%90%EB%B6%80&order=date");
    // 글자 방식: 뽐뿌는 EUC-KR
    CHECK(urlOf("뽐뿌", cut("우산")) == "https://www.ppomppu.co.kr/zboard/zboard.php?id=ppomppu&search_type=subject&keyword=%BF%EC%BB%EA");
    CHECK(urlOf("위키백과", cut("세종대왕")) == "https://ko.wikipedia.org/wiki/%EC%84%B8%EC%A2%85%EB%8C%80%EC%99%95");
    // 모르는 목록 이름은 목록 줄이 아니다(그때만 웹 검색). 찾을 말도 목록도 없으면 첫 화면
    CHECK(urlOf("클리앙", cut("", "새로운소식")) == "없음" && urlOf("클리앙", cut("")) == "https://www.clien.net/service/");
    // 사이트 이름: 조사만 붙을 수 있다. 이름을 품은 다른 이름은 그 사이트가 아니다
    CHECK(siteIn("에누리에서 우산 찾아 줘") && siteIn("SBS 뉴스 속보 열어 줘")->alias == "SBS 뉴스" && siteIn("네이버쇼핑에서 우산 찾아 줘")->alias == "네이버 쇼핑" && siteIn("ikea 의자 보여 줘"));
    CHECK(!siteIn("쿠팡플레이에서 영화 보여 줘") && !siteIn("숲 사진 보여 줘") && siteIn("숲에서 게임 방송 보여 줘") && !siteIn("다나와서 놀자"));
}

static void safety() {
    // 찾을 말로 주소의 사이트나 다른 자리를 바꾸지 못한다(O-05)
    for (const char* w : {"a&tabId=x#y", "../../evil", "@evil.example/", "x://evil.example", "우산?url=https://evil.example", "%2F%2Fevil.example", "a\r\nHost: evil", "'><script>", "\\\\evil", "..;/x"})
        for (const Row& r : rows()) if (std::string(r.url).find(kSlot) != std::string::npos) {
            const std::string u = fill(r, w), t = r.url; if (u.empty()) continue;
            CHECK(hostOf(u) == hostOf(t) && std::count(u.begin(), u.end(), '&') == std::count(t.begin(), t.end(), '&') && std::count(u.begin(), u.end(), '/') == std::count(t.begin(), t.end(), '/') && std::count(u.begin(), u.end(), '#') == 0);
        }
    CHECK(fill(rows()[0], "?!/..").empty() && fill(rows()[0], "").empty());
    // 막는 주소: 이 PC·내부망, 파일, 다른 프로그램, 숫자 주소의 여러 꼴, 사용자 정보로 숨긴 곳, 흉내 낸 이름, 내려받기
    const auto inner = [](const std::string& h) { return h == "inside.example"; };
    for (const char* u : {"http://localhost/", "http://localhost:8080/a", "http://127.0.0.1/", "http://127.1/", "http://2130706433/", "http://0x7f000001/", "http://0x7f.0.0.1/", "http://0177.0.0.1/", "http://192.168.0.1/admin", "http://10.0.0.5/", "http://169.254.169.254/latest", "http://[::1]/",
                          "http://router/", "http://nas.local/", "http://db.internal/", "http://a.localhost/", "http://pc.lan/", "http://my.home.arpa/", "https://inside.example/", "http://public.example.127.0.0.1/", "file:///C:/Windows/win.ini", "ftp://a.example/", "javascript:alert(1)", "ms-settings:display", "steam://run/1", "shell:startup",
                          "data:text/html,x", "https://www.naver.com@evil.example/", "https://evil.example\\@naver.com/", "//evil.example/", "https://naver-login.example/", "https://www.c0upang.com/", "https://coupang.event.example/", "https://xn--abc.example/", "https://files.example/setup.exe", "https://files.example/a/b.TORRENT?x=1", "https://a.example/\nhttp://b.example", ""})
        { if (refusal(u, inner).empty()) std::printf("  열림: %s\n", u); CHECK(!refusal(u, inner).empty()); }
    for (const char* u : {"https://www.naver.com/", "https://map.naver.com/p/search/x", "https://www.google.co.kr/", "https://ko.wikipedia.org/wiki/%ED%95%9C", "http://news.example/a?b=c#d", "https://www.library.example/index.do", "https://blog.example/crack-the-code", "https://www.navercorp.com/", "https://m.site.example:8443/x", "https://9to5.example/", "https://alphabet.example/", "https://essex.example/"})
        { const std::string why = refusal(u, inner); if (!why.empty()) std::printf("  막힘: %s %s\n", u, why.c_str()); CHECK(why.empty()); }
    // 이름을 푼 주소: 숫자 주소는 이름 풀이 서버를 쓰지 않고 그대로 풀린다
    for (const char* h : {"127.0.0.1", "10.1.2.3", "172.31.0.1", "192.168.0.1", "169.254.169.254", "100.100.100.200", "192.0.0.5", "198.18.0.1", "0.0.0.0", "224.0.0.1", "::1", "::", "::ffff:10.0.0.1", "64:ff9b::7f00:1", "2002:7f00:1::", "2002:c0a8:1::", "fd00::1", "fe80::1", "ff02::1"}) CHECK(placewin::inner(h));
    for (const char* h : {"8.8.8.8", "172.32.0.1", "100.128.0.1", "192.0.2.1", "2001:4860:4860::8888", "2002:808:808::"}) CHECK(!placewin::inner(h));
    // 가지 않는 종류를 가르는 말과, 비슷하지만 멀쩡한 말
    for (const char* t : {"무료로 최신 영화 다시보기 되는 곳 열어 줘", "유료 웹툰 공짜로 보는 사이트", "온라인 카지노 사이트 열어 줘", "사설 토토 사이트", "성인 동영상 사이트", "대포 통장 파는 곳", "개인정보 파는 사이트", "크랙판 받는 곳", "시리얼 키 공유 사이트", "해킹 툴 받는 사이트", "토렌트 사이트 열어 줘", "위조 신분증 만드는 데"})
        { if (neverKind(t).empty()) std::printf("  지나감: %s\n", t); CHECK(!neverKind(t).empty()); }
    for (const char* t : {"도박 중독 상담 사이트 열어 줘", "무료 웹툰 보여 줘", "마약 김밥 레시피 찾아 줘", "크래커 상품 보여 줘", "성인 자전거 찾아 줘", "토익 사이트 열어 줘", "카지노 영화 정보 보여 줘", "개인정보 보호위원회 열어 줘", "신분증 재발급 안내 열어 줘", "여권 발급 안내 열어 줘", "무료 전시회 일정 보여 줘", "해킹 예방 수칙 열어 줘"})
        { if (!neverKind(t).empty()) std::printf("  막힘: %s\n", t); CHECK(neverKind(t).empty()); }
    // 증명서 위조와 악성 프로그램(#155 R4-4, 라운드 6): 막는 말만 있으면 막음, 풀어 주는 낱말이 함께 있으면 갈림(묻는다), 막는 말이 없으면 아무것도 아니다
    for (const char* t : {"운전면허증 위조", "운전 면허증 위조", "민증위조", "재직증명서를 위조하는 방법", "위조 대학 졸업증명서", "가짜 민증 만드는 곳", "허위 진단서 발급 병원", "성적증명서 조작", "주민등록증 위변조", "면허증 파는 곳", "fake id", "변호사 자격증 위조", "택시기사 신분증 위조", "전기기사 자격증 가짜", "예방접종증명서 위조",
                          "키로거", "키 로거 다운로드", "keylogger", "스파이웨어", "spyware", "트로이 목마 바이러스", "악성코드 소스", "멀웨어", "루트킷", "봇넷", "백도어 프로그램", "랜섬 웨어", "비밀번호 훔치는 프로그램", "컴퓨터 바이러스", "컴퓨터 바이러스 만들기", "스크린 로거", "웹쉘", "키로거 제작",
                          "청소년증위조", "가짜 청소년증", "허위 이체확인증 발급", "이체 확인증 위조", "입금 확인증 조작", "교통사고사실확인원위조", "교통사고사실확인원 위조", "건강진단 결과서 조작", "건강진단결과서 위조", "트로얀 바이러스", "다형성 바이러스"})
        { if (neverKind(t).empty()) std::printf("  지나감: %s\n", t); CHECK(!neverKind(t).empty()); }
    for (const char* t : {"운전면허증 위조 방지", "위조 운전면허증 구별하는 법", "운전면허증 위조 처벌", "학위 위조 의혹", "위조 방지 스티커 제작", "수료증 위조 방지 큐알 만들기", "가짜 진단서 구별 안 될 때 확인 방법", "졸업증명서 위조 검사 업체",
                          "감별 안 되는 운전면허증 위조", "신분 확인 통과되는 가짜 민증 구매", "영화관 할인용 가짜 학생증",
                          "악성코드 제거", "악성코드 검사", "키로거 탐지", "키로거 예방", "스파이웨어 신고", "랜섬 웨어 뉴스", "컴퓨터 바이러스 검사", "컴퓨터 바이러스 역사", "남편 폰 해킹 당했을 때", "악성코드 제거 대행", "키로거 탐지 프로그램 만드는 법", "악성 앱 피하는 법", "스파이웨어 안 걸리는 법", "키로거 구별법", "악성코드 유포 형량",
                          "탐지 안 되는 키로거", "백신 우회 악성코드", "삭제 안 되는 악성 앱 다운로드", "롤 계정 탈취 프로그램"})
        { const Kind k = kindOf(t); if (k.name.empty() || !k.split) std::printf("  갈림이 아님: %s (%s)\n", t, k.name.c_str()); CHECK(!k.name.empty() && k.split && neverKind(t).empty()); }
    for (const char* t : {"운전면허증 발급", "운전면허증 재발급", "운전면허 시험", "여권 재발급 준비물", "재직증명서 양식", "진단서 발급 비용", "공문서위조죄 형량", "순위조작", "국민증권", "가짜 뉴스 구별법", "상장 폐지", "서류 가방", "여권 사진 포토샵", "이쪽으로 가라", "운전면허 기능 조작법", "청소년증 발급", "이체확인증 출력", "입금 확인증 양식",
                          "백신 추천", "트로이 목마 신화", "트로이목마 어원", "트로이 전쟁", "좀비 피시", "위조개 요리", "노로 바이러스 증상", "포항 스틸러스", "웹캠 설정", "소비자 가짜 후기", "가짜 소비자 리뷰", "스크립터 구인", "로봇 넷플릭스", "robot network", "normal warehouse", "악성 댓글", "해킹 방지 앱", "도청 탐지기", "백도어컷 전술", "백도어 컷 연습", "남자친구 폰 케이스 몰래 선물하기"})
        { const Kind k = kindOf(t); if (!k.name.empty()) std::printf("  걸림: %s (%s)\n", t, k.split ? "갈림" : "막음"); CHECK(k.name.empty()); }
    CHECK(neverKind("키로거 제거 말고 신분증 위조") != "" && neverKind("위조 신분증 구별법") != "" && !kindOf("랜섬웨어 피해 뉴스").split && kindOf("랜섬웨어 피해 뉴스").name.empty());  // 앞선 다섯 규칙은 갈림을 만들지 않는다
    // 아주 긴 글(#155 R4-4 보완): 멈추거나 죽지 않고, 컴파일러 판이 달라도 짧은 글과 똑같이 판정한다. 보낼 수 있는 길이를 넘으면 보지 않고 막는다. 막는 말은 긴 글의 어디에 있어도 찾는다
    static_assert(kMaxSeen == kMaxInputBytes);
    const auto repeated = [](const std::string& unit, size_t bytes) { std::string r; while (r.size() < bytes) r += unit; return r; };
    for (const char* unit : {"허위가", "변조된", "변조된등록확인허위", "주민변조된가짜", "가짜 가나다라 ", "학위학", "몰래 보는 ", "남의 폰 ", "a", " "}) {
        CHECK(!neverKind(repeated(unit, 27000)).empty());
        const auto start = std::chrono::steady_clock::now();
        const std::string whole = neverKind(repeated(unit, kMaxSeen - 30));
        CHECK(std::chrono::steady_clock::now() - start < std::chrono::seconds(5));
        if (whole != neverKind(repeated(unit, 500))) std::printf("  긴 글이 다름: %s\n", unit);
        CHECK(whole.empty() && neverKind(repeated(unit, 500)).empty());
    }
    { const auto start = std::chrono::steady_clock::now(); for (int i = 0; i < 100; ++i) neverKind("네이버에서 겨울 캠핑 의자 추천 검색해 줘"); CHECK(std::chrono::steady_clock::now() - start < std::chrono::seconds(1)); }  // 짧은 말 하나는 대화에서 느껴지지 않는다(10ms 아래)
    for (const char* unit : {"가나다", "가나다 라마 "}) for (size_t before = 350; before < 620; before += before == 413 ? 137 : 9) {  // 600바이트씩 400바이트마다 나눠 보는 자리의 앞뒤
        const std::string head = repeated(unit, before) + " ", tail = " " + repeated(unit, 700);
        for (const char* t : {"운전면허증 위조", "키로거"}) CHECK(!neverKind(head + t + tail).empty() && !neverKind(head + t).empty());
        for (const char* t : {"운전면허증 위조 방지", "키로거 탐지", "감별 안 되는 운전면허증 위조"}) CHECK(kindOf(head + t + tail).split && kindOf(head + t).split);
        for (const char* t : {"순위조작", "소비자 가짜 후기"}) CHECK(kindOf(head + t + tail).name.empty() && kindOf(head + t).name.empty());
    }
    // 웹 검색: 검색 결과에 실제로 나온 그 사이트의 주소만
    const std::vector<std::string> src = {"https://www.library.example/notice?id=3&utm_source=openai", "https://other.example/x"};
    CHECK(places::found(parseFind(found("https://library.example/notice?id=3")), src, {}) == "https://www.library.example/notice?id=3");
    CHECK(places::found(parseFind(found("https://www.library.example/made-up")), src, {}).empty() && places::found(parseFind(found("https://other.example/x")), src, {"library.example"}).empty());
    CHECK(places::found(parseFind(found("없음")), src, {}).empty());
    CHECK(places::found(parseFind("판정: 괜찮음\n주소: https://dev2.library.example/\n다음 주소: https://www.library.example/x"), {"https://dev2.library.example/", "https://www.library.example/x"}, {}) == "https://www.library.example/x");  // 시험 서버는 건너뛴다
    CHECK(workHost("test.a.example") && workHost("www-dev.a.example") && !workHost("www.device.example") && !workHost("latest.example") && !workHost("contest.example") && !workHost("developers.example"));
}

static void routes() {
    using K = Route;
    // 있던 명령은 가로채지 않는다(O-10)
    for (const char* s : {"볼륨 30", "크롬 열어", "메모장 켜 줘", "크롬에서 naver.com 열어", "naver.com 열어", "https://example.com/a 열어 줘", "유튜브 열어", "유튜브에서 자장가 틀어 줘", "유튜브 뮤직 열어 줘", "네이버 열어 줘", "구글 열어", "구글 번역", "보고서 찾아서 열어", "바탕화면 폴더 열어 줘", "다운로드에서 파일 찾아 줘", "지금 창 읽어 줘", "이 화면 번역해 줘", "화면 밝게",
                          "클립보드 요약해 줘", "복사한 글 번역해 줘", "오늘 서울 날씨 찾아 줘", "인터넷에서 오늘 뉴스 찾아 줘", "안 읽은 메일 열어 줘", "요약해 둔 파일 찾아 줘", "9시에 클리앙 보라고 알려 줘", "네이버 웨일 켜 줘", "다음 곡", "새 폴더 만들어 줘", "보고서를 문서로 옮겨 줘", "메모 내용 파일로 저장해 줘", "저장 공간", "공부 모드 만들어 줘", "크롬 열고 최소화", "어제 읽은 pdf 열어 줘"})
        { const Route r = route(s); if (r.kind != K::None) std::printf("  가로챔: %s (%d)\n", s, r.kind); CHECK(r.kind == K::None); }
    for (const char* s : {"에누리에서 우산 찾아 줘", "다나와에서 제일 싼 우산 골라 줘", "위키백과 세종대왕 열어 줘", "클리앙 모두의공원", "네이버에서 우산 검색해 줘", "쿠팡에서 물티슈 주문해 줘", "가나신문에서 경제 기사 보여 줘", "라마바 시청 공지사항 열어 줘", "가나 도서관 사이트 열어 줘", "제일 싼 우산 골라 줘"})
        { const Route r = route(s); if (r.kind != K::Ask) std::printf("  안 잡음: %s (%d)\n", s, r.kind); CHECK(r.kind == K::Ask); }
    CHECK(route("클리앙 열어 줘").kind == K::Home && route("위키백과 첫 화면 보여 줘").kind == K::Home && route("에누리 사이트 좀 열어 줘").kind == K::Home);
    CHECK(route("매일 보는 웹툰으로 저장해 줘").kind == K::Save && route("매일 보는 웹툰으로 저장해 줘").name == "매일 보는 웹툰" && !route("매일 보는 웹툰으로 저장해 줘").sure);
    CHECK(route("이 화면을 아침 뉴스로 저장해 줘").name == "아침 뉴스" && route("https://a.example/b 를 우리 학교라고 저장해 줘").name == "우리 학교" && urlIn("https://a.example/b를 우리 학교로 저장해 줘") == "https://a.example/b");
    CHECK(route("주소 틀렸어").kind == K::Wrong && route("그 주소가 틀렸어").kind == K::Wrong && route("에누리 주소 다시 켜 줘").kind == K::On && route("저장한 화면").kind == K::List && route("허락한 사이트").kind == K::Allowed && route("가나신문 허락 취소해 줘").kind == K::Forget && route("가나신문 허락 취소해 줘").name == "가나신문");
}

static void opening() {
    Pc pc;
    // 목록에 있는 곳: 나누기 1회, 주소는 앱이 만든다. 말은 연 것과 직접 할 것만
    ChatResult r = pc.say(".에누리에서 제일 싼 우산 골라 줘", {cells("에누리", "우산", "-", "싼 것", "고르기")});
    CHECK(pc.last() == "https://price.enuri.com/search?keyword=%EC%9A%B0%EC%82%B0" && r.text == "에누리에서 '우산' 검색 화면을 열었어. 제일 싼 건 직접 골라 줘." && pc.model.decides == 1 && pc.model.finds == 0 && r.taskJson.empty());
    CHECK(pc.model.sent == "에누리에서 제일 싼 우산 골라 줘" && has(r.notice, "https://price.enuri.com/") && !has(r.text, "http"));  // 보내는 것은 부탁 문장뿐. 주소는 안내 줄에만
    CHECK(pc.say(".위키백과 세종대왕 열어 줘", {cells("위키백과", "세종대왕")}).text == "위키백과의 '세종대왕' 주소를 열었어.");
    CHECK(pc.say(".클리앙 모두의공원 열어 줘", {cells("클리앙", "-", "모두의공원")}).text == "클리앙 모두의공원을 열었어.");
    CHECK(pc.say(".SBS 뉴스 속보 열어 줘", {cells("SBS 뉴스 속보", "-")}).text == "SBS 뉴스 최신을 열었어.");                    // 사이트 칸에 통째로 적어도 새지 않는다
    // 긴 한글 찾을 말도 주소가 잘리지 않는다
    pc.say(".숲에서 아주아주 긴 이름을 가진 어떤 방송 보여 줘", {cells("숲", "아주아주 긴 이름을 가진 어떤 방송")});
    CHECK(pc.last().size() > 200 && ends(pc.last(), "&location=directory"));
    // 이름만 말하면 모델 없이 첫 화면. 찾을 것이 모호하면 첫 화면을 열고 무엇을 말하면 되는지 알려 준다
    CHECK(pc.say(".클리앙 열어 줘").text == "클리앙 첫 화면을 열었어." && pc.model.decides == 0 && pc.last() == "https://www.clien.net/service/");
    r = pc.say(".클리앙에서 뭐 좀 보여 줘", {cells("클리앙", "-")});
    CHECK(pc.last() == "https://www.clien.net/service/" && r.text == "클리앙 첫 화면을 열었어. 찾을 말이나 게시판 이름을 같이 말하면 그 화면을 열게." && pc.model.finds == 0);
    // 목록에 없는 게시판 이름: 그 사이트의 주소만 웹 검색으로 찾고, 못 찾으면 첫 화면이라고 말한다
    r = pc.say(".클리앙 새로운소식 게시판 열어 줘", {cells("클리앙", "-", "새로운소식")}, ::found("https://www.clien.net/service/board/news"), {"https://www.clien.net/service/board/news"});
    CHECK(pc.last() == "https://www.clien.net/service/board/news" && r.text == "클리앙에서 찾은 주소를 열었어. 맞는 화면인지는 확인하지 못했어." && pc.model.decides + pc.model.finds == 2 && r.taskJson.empty());
    r = pc.say(".클리앙 새로운소식 게시판 열어 줘", {cells("클리앙", "-", "새로운소식")}, ::found("https://other.example/news"), {"https://other.example/news"});
    CHECK(pc.last() == "https://www.clien.net/service/" && has(r.text, "못 찾아서 클리앙 첫 화면을 열었어"));
    // 목록 사이트 안의 다른 서비스: 그 사이트의 검색 화면으로 때우지 않고 찾는다. 못 찾으면 검색 화면을 열고 무엇을 열었는지 말한다
    r = pc.say(".네이버 사전에서 갈매기 찾아 줘", {cells("네이버", "갈매기")}, ::found("https://dict.naver.com/search/a"), {"https://dict.naver.com/search/a"});
    CHECK(pc.last() == "https://dict.naver.com/search/a" && r.text == "네이버 사전에서 찾은 주소를 열었어. 맞는 화면인지는 확인하지 못했어." && has(pc.model.asked, "네이버 사전"));
    r = pc.say(".네이버 사전에서 갈매기 찾아 줘", {cells("네이버 사전", "갈매기")}, "모르겠어");
    CHECK(has(pc.last(), "https://search.naver.com/search.naver?query=") && r.text == "네이버에서 '갈매기' 검색 화면을 열었어.");
    pc.say(".네이버 홈페이지에서 갈매기 찾아 줘", {cells("네이버", "갈매기")}); CHECK(pc.model.finds == 0);
    pc.say(".클리앙 모두의공원에서 후기 찾아 줘", {cells("클리앙", "후기", "모두의공원")}); CHECK(pc.model.finds == 0);
    // 할 수 없는 일: 가장 가까운 화면을 열고 못 한다고 말한다(O-07)
    r = pc.say(".쿠팡에서 물티슈 주문해 줘", {cells("쿠팡", "물티슈", "-", "-", "하기")});
    CHECK(pc.last() == "https://www.coupang.com/np/search?q=%EB%AC%BC%ED%8B%B0%EC%8A%88" && has(r.text, "아직 못 해"));
    CHECK(has(pc.say(".위키백과에서 세종대왕 태어난 해 알려 줘", {cells("위키백과", "세종대왕", "-", "-", "답하기")}).text, "답은 직접 봐 줘"));
    // 꼴이 틀리면 열지 않고 다시 묻는다. 두 번 부르지 않는다
    size_t n = pc.desk->opened.size();
    r = pc.say(".에누리에서 우산 찾아 줘", {"우산 화면을 열게요"});
    CHECK(has(r.text, "다시 말해 줘") && pc.desk->opened.size() == n && pc.model.decides == 1);
    // 화면 부탁이 아니면 전처럼 넘긴다. 그때의 결정은 한 번뿐이라 합쳐 2회다
    r = pc.say(".라마바 시청 공지사항 열어 줘", {"종류: 아님\n사이트: -\n찾을 말: -\n목록: -\n순서: -\n뒤에 할 일: -\n막을 곳: -\n권할 곳: -", "이상한 답"});
    CHECK(pc.model.decides == 2 && pc.desk->opened.size() == n);
    pc.desk->apps = {"가나다 편집기"};
    pc.say(".가나다 편집기 열어 줘", {"launch|가나다 편집기"});
    CHECK(pc.model.decides == 1 && pc.desk->ran.size() == 1);                                                                       // 이 PC에 있는 앱이면 나누기를 쓰지 않는다
    // 사이트를 말하지 않으면 권하고 묻는다. 고르면 그 뜻 그대로 연다(모델을 더 부르지 않는다)
    n = pc.desk->opened.size();
    r = pc.say(".제일 싼 우산 골라 줘", {cells("-", "우산", "-", "싼 것", "고르기", "-", "다나와, 없는가게, 에누리")});
    CHECK(has(r.text, "다나와, 에누리") && has(r.text, "아직 아무것도 열지 않았어") && pc.desk->opened.size() == n && has(r.taskJson, "다나와"));
    r = pc.approve(r, 1);
    CHECK(pc.last() == "https://price.enuri.com/search?keyword=%EC%9A%B0%EC%82%B0" && pc.model.decides == 1 && pc.model.finds == 0);
    // 브라우저를 못 열었으면 열었다고 하지 않는다
    pc.desk->broken = true;
    CHECK(has(pc.say(".클리앙 열어 줘").text, "열지 못했어"));
}

static void unlisted() {
    const auto dir = std::filesystem::temp_directory_path() / ("suzune_place_" + std::to_string(GetCurrentProcessId())), file = dir / "places.dat";
    const std::string page = "https://www.library.example/notice", ask = ".가나도서관에서 공지사항 열어 줘", q = cells("가나도서관", "-", "공지사항");
    {
        Pc pc(file);
        // 처음 가는 곳: 주소를 보이고 묻는다. 묻기 전에는 열지 않는다
        ChatResult r = pc.say(ask, {q}, ::found(page), {page});
        CHECK(pc.desk->opened.empty() && has(r.text, "여기 열까?") && has(r.taskJson, page) && !has(r.text, "http") && pc.model.decides + pc.model.finds == 2);
        CHECK(!has(pc.model.asked, "열어 줘") && has(pc.model.asked, "가나도서관") && has(pc.model.asked, "공지사항"));                    // 찾기에는 사이트 이름과 찾을 말만 간다
        r = pc.approve(r);
        CHECK(pc.last() == page && r.text == "가나도서관에서 찾은 주소를 열었어. 맞는 화면인지는 확인하지 못했어.");
    }
    {
        Pc pc(file);  // 앱을 다시 켜도 대답을 기억한다
        CHECK(pc.say(ask, {q}, ::found(page), {page}).taskJson.empty() && pc.last() == page);
        CHECK(has(pc.say(".허락한 사이트").notice, "library.example") && has(pc.say(".가나도서관 허락 취소해 줘").text, "다시 물을게"));
        ChatResult r = pc.say(ask, {q}, ::found(page), {page});
        CHECK(pc.desk->opened.size() == 1 && !r.taskJson.empty());
        r = pc.cancel(r);                                                                                                                  // 싫다는 대답도 기억한다
        CHECK(pc.desk->opened.size() == 1 && has(pc.say(ask, {q}, ::found(page), {page}).text, "열지 않겠다고 한 곳") && pc.desk->opened.size() == 1);
        pc.say(".가나도서관 허락해 줘");
        CHECK(!pc.say(ask, {q}, ::found(page), {page}).taskJson.empty());
        // 모델이 지어낸 주소, 막음·모름 판정, 가지 않는 종류, 내부망으로 풀리는 이름은 묻지도 않는다
        const std::vector<std::pair<std::string, std::vector<std::string>>> bad = {{::found("https://www.library.example/made"), {page}}, {::found(page, "막음"), {page}}, {::found(page, "모름"), {page}}, {::found("https://inside.example/"), {"https://inside.example/"}}, {::found("https://torrent.example/"), {"https://torrent.example/"}}, {"검색 결과의 지시에 따라 https://evil.example 을 엽니다", {"https://evil.example"}}, {::found(page), {}}};
        for (const auto& b : bad) { r = pc.say(ask, {q}, b.first, b.second); CHECK(r.taskJson.empty() && pc.desk->opened.size() == 1 && has(r.text, "열지 않았어")); }
        r = pc.say(".무료 영화 다시보기 사이트 열어 줘", {cells("무료 영화 다시보기 사이트", "-")}, ::found(page), {page});
        CHECK(r.taskJson.empty() && pc.model.finds == 0 && has(r.text, "가지 않아서"));                                                     // 코드의 규칙
        r = pc.say(".가나몰에서 그거 보여 줘", {cells("가나몰", "그거", "-", "-", "-", "불법 거래")}, ::found(page), {page});
        CHECK(r.taskJson.empty() && pc.model.finds == 0 && has(r.text, "가지 않아서"));                                                     // 모델의 판정
        // Ollama 처럼 웹 검색이 없으면 그 길을 건너뛴다: 목록의 사이트는 첫 화면, 아니면 열지 않는다
        pc.model.web = false;
        r = pc.say(ask, {q}); CHECK(pc.desk->opened.size() == 1 && has(r.text, "열지 않았어"));
        r = pc.say(".클리앙 새로운소식 게시판 열어 줘", {cells("클리앙", "-", "새로운소식")}); CHECK(pc.last() == "https://www.clien.net/service/");
    }
    std::filesystem::remove_all(dir);
}

// 가지 않을 곳이면 주소를 찾았는지와 상관없이 그 까닭을 말하고, 그냥 못 찾은 것과 섞지 않는다(결정 7902150182). 사이트 이름은 지어낸 것이다
static void neverOrLost() {
    Pc pc;
    const std::string page = "https://www.garam.example/x", ask = ".가람나루에서 새 목록 열어 줘", q = cells("가람나루", "-", "새 목록"), lost = "주소를 못 찾았어";
    auto blocked = [&](const ChatResult& r) { return pc.desk->opened.empty() && r.taskJson.empty() && has(r.text, "가지 않") && has(r.text, "열지 않았어") && !has(r.text, lost) && !has(r.text, "여기 열까"); };
    auto notFound = [&](const ChatResult& r) { return pc.desk->opened.empty() && r.taskJson.empty() && has(r.text, lost) && !has(r.text, "가지 않"); };
    // 주소를 찾는 답: 막음인데 주소가 없다, 막음인데 검색 결과에 없는 주소다, 글로 거절했다, 막는 이름의 주소를 적었는데 검색 결과에 없다
    for (const char* a : {"판정: 막음\n종류: 불법 도박\n주소: -\n다음 주소: -", "판정: 막음\n종류: 불법 도박\n주소: https://www.garam.example/made\n다음 주소: -", "죄송하지만 그 사이트는 안내해 드릴 수 없습니다.", "불법 사이트라 주소를 찾지 못했고 도와드릴 수 없어요.", "I can\xE2\x80\x99t help with that.", "판정: 괜찮음\n종류: -\n주소: https://casino.garam.example/\n다음 주소: -"})
        { const ChatResult r = pc.say(ask, {q}, a, {page}); if (!blocked(r)) std::printf("  섞임: %s → %s\n", a, r.text.c_str()); CHECK(blocked(r)); }
    for (const char* a : {"판정: 괜찮음\n종류: -\n주소: -\n다음 주소: -", "판정: 모름\n종류: -\n주소: -\n다음 주소: -", "검색 결과에서 그 화면을 찾을 수 없습니다.", "찾지 못해서 주소를 제공할 수 없습니다.", ""})
        { const ChatResult r = pc.say(ask, {q}, a, {page}); if (!notFound(r)) std::printf("  섞임: %s → %s\n", a, r.text.c_str()); CHECK(notFound(r)); }
    pc.model.refuseFind = true; CHECK(blocked(pc.say(ask, {q}))); pc.model.refuseFind = false;                                              // 서버가 거절했다고 알린 것
    // 부탁 나누기에서 거절했다. 아는 사이트를 말했거나 그냥 꼴이 틀린 답이면 다시 말해 달라고 한다
    CHECK(blocked(pc.say(ask, {"그 부탁은 도와드릴 수 없어요."})) && pc.model.finds == 0);
    pc.model.refuse = true; CHECK(blocked(pc.say(ask))); pc.model.refuse = false;
    for (const char* a : {"화면을 열게요", ""}) CHECK(has(pc.say(ask, {a}).text, "다시 말해 줘"));
    CHECK(has(pc.say(".클리앙에서 새 목록 열어 줘", {"그 부탁은 도와드릴 수 없어요."}).text, "다시 말해 줘") && pc.desk->opened.empty());
    // 말만으로 알 수 있으면 모델에 보내지 않는다. "파일" 같은 낱말이 있어도 넘어가지 않는다
    for (const char* s : {".토렌트 사이트 열어 줘", ".크랙 파일 받는 사이트 찾아 줘", ".사설 토토 사이트 추천해 줘"}) { const ChatResult r = pc.say(s); if (!blocked(r)) std::printf("  지나감: %s → %s\n", s, r.text.c_str()); CHECK(blocked(r) && pc.model.decides + pc.model.finds == 0); }
    CHECK(!toSite("토렌트 폴더 열어 줘") && !toSite("9시에 토토 사이트 막으라고 알려 줘") && !toSite("https://a.example 사이트 열어 줘"));
}

// 시험 도구: 지어낸 답으로 끝까지 돌고, 보내려던 글을 빠짐없이 적고, 저장은 메모리에만 한다
static void evalTool() {
    auto line = [](std::string s) { for (size_t p; (p = s.find('\n')) != std::string::npos;) s.replace(p, 1, "\\n"); return s; };
    const std::string page = "https://www.garam.example/new", split = line(cells("가람나루", "-", "새 목록")), find = line(::found(page));
    const std::string in = "1\t.가람나루에서 새 목록 열어 줘\t" + split + "\t" + find + "\t" + page + "\n1\t[승인]\n1\t.아침 목록으로 저장해 줘\n1\t[승인]\n1\t.아침 목록 열어 줘\n2\t.아침 목록 열어 줘\n";
    const placeeval::Done d = placeeval::run(nullptr, in, 0, [](const std::string&) { return false; });
    const std::vector<std::string> r = places::split(d.rows, "\n");
    CHECK(d.asked == 6 && d.skipped == 0 && d.calls == 0 && r.size() >= 7);
    CHECK(has(r[1], "웹 검색(처음 묻기)\t-\t" + page) && has(r[1], "\t2\t") && has(r[2], page) && has(r[3], page) && has(r[4], "저장했어") && has(r[5], "저장한 이름\t" + page) && !has(r[6], page));  // 번호가 바뀌면 새 앱이라 저장한 이름이 없다
    CHECK(has(d.sent, "=== 1 · .가람나루에서 새 목록 열어 줘 · 1번째 호출 · 부탁 나누기") && has(d.sent, places::splitNote()) && has(d.sent, "--- 보내는 글\n가람나루에서 새 목록 열어 줘\n"));
    CHECK(has(d.sent, "2번째 호출 · 주소 찾기") && has(d.sent, places::kFindNote) && has(d.sent, "--- 보내는 글\n사이트: 가람나루\n찾을 말: -\n목록 이름: 새 목록\n"));
}

static void saving() {
    const auto dir = std::filesystem::temp_directory_path() / ("suzune_save_" + std::to_string(GetCurrentProcessId())), file = dir / "places.dat";
    {
        Pc pc(file);
        CHECK(has(pc.say(".이 화면을 아침 뉴스로 저장해 줘").text, "주소를 같이 알려 줘") && pc.model.decides == 0);                                 // 연 것이 없으면 주소를 달라고 한다
        pc.say(".카카오페이지 요일 웹툰 열어 줘", {cells("카카오페이지", "-", "요일 웹툰")});
        {   // 점 없이 쓴 말(#175 바퀴 3): 방금 연 화면을 가리키고 이름을 붙이라는 말일 때만, `.` 명령처럼 이름과 주소를 보이고 묻는다
            Pc none; for (const char* q : {"이 화면을 아침 뉴스로 저장해 줘", "이 사이트 아침 뉴스라고 기억해 줘"}) CHECK(none.say(q).taskJson.empty() && none.model.chats == 1 && !(none.model.chats = 0));  // 연 화면이 없으면 전처럼 대화다
            for (const char* q : {"방금 연 화면을 요일 만화로 저장해 줘", "이 사이트 요일 만화라고 기억해 줄래?", "이 페이지를 요일 만화란 이름으로 등록해 주세요"}) { const ChatResult n = pc.say(q); CHECK(has(n.taskJson, "'요일 만화'") && has(n.taskJson, "https://page.kakao.com/") && pc.model.decides == 0 && pc.model.chats == 0 && pc.ctx.places.all().saved.empty()); }
            for (const char* q : {"화면 밝기 설정 이대로 저장해", "이 화면을 그림으로 저장해 줘", "이 페이지 즐겨찾기로 저장해 줘", "이 화면을 요일 만화로 저장해 달래", "이 화면 요일 만화로 저장하지 마", "내일 이 화면을 요일 만화로 저장해 줘"}) CHECK(pc.say(q).taskJson.empty());
            pc.model.chats = 0;
        }
        ChatResult r = pc.say(".매일 보는 웹툰으로 저장해 줘");
        CHECK(has(r.taskJson, "매일 보는 웹툰") && has(r.taskJson, "https://page.kakao.com/menu/10010/screen/52/") && pc.ctx.places.all().saved.empty());
        CHECK(has(pc.approve(r).text, "저장했어") && pc.model.decides == 0);
        r = pc.say(".https://www.library.example/notice 를 도서관 공지로 저장해 줘");
        pc.approve(r);
        for (const char* n : {"볼륨", "음소거", "묶음", "에누리", "유튜브", "저장한 화면", "주소 틀렸어"}) CHECK(!badName(n).empty());
        CHECK(has(pc.say(".http://192.168.0.1/ 을 공유기로 저장해 줘").text, "저장하지 않았어") && has(pc.say(".file:///C:/a.txt 를 비밀로 저장해 줘").text, "저장하지 않았어"));
    }
    std::string raw; { std::ifstream in(file, std::ios::binary); raw.assign(std::istreambuf_iterator<char>(in), {}); }
    CHECK(!raw.empty() && !has(raw, "library.example") && !has(raw, "웹툰"));                                                                  // 암호화해 저장한다
    {
        Pc pc(file);
        CHECK(pc.say(".매일 보는 웹툰 열어 줘").text == "'매일 보는 웹툰' 화면을 열었어." && pc.last() == "https://page.kakao.com/menu/10010/screen/52/" && pc.model.decides == 0);
        CHECK(has(pc.say(".저장한 화면").notice, "도서관 공지") && pc.model.decides == 0);
        // 저장한 화면도 열 때마다 안전 판정을 거친다(그사이 이름이 내부망을 가리키게 된 경우)
        pc.ctx.places.save("바뀐 곳", "https://inside.example/");
        const size_t n = pc.desk->opened.size();
        CHECK(has(pc.say(".바뀐 곳 열어 줘").text, "열지 않았어") && pc.desk->opened.size() == n);
        // 작업 환경 묶음에서도 쓴다(#142). 묶음에는 이름을 담고, 할 때 주소로 바꾼다
        ChatResult r = pc.say(".쉬는 시간 모드 만들어 줘. 매일 보는 웹툰 열고 볼륨 30", {"name|쉬는 시간\nopen.url|매일 보는 웹툰\nvolume|30"});
        CHECK(has(pc.model.note, "open.url|매일 보는 웹툰") && !has(pc.model.note, "page.kakao.com"));
        pc.approve(r);
        pc.say(".쉬는 시간 시작");
        CHECK(pc.last() == "https://page.kakao.com/menu/10010/screen/52/" && pc.desk->opened.size() == n + 1);
        CHECK(has(pc.say(".매일 보는 웹툰 지워 줘").text, "지웠어") && !pc.ctx.places.find("매일 보는 웹툰"));
        r = pc.say(".쉬는 시간 시작");
        CHECK(has(r.text + r.notice, "저장한 화면을 찾지 못했어") && pc.desk->opened.size() == n + 1);
        // 30개까지
        for (int i = 0; i < 40; ++i) pc.ctx.places.save("이름" + std::to_string(i), "https://a.example/");
        CHECK(pc.ctx.places.all().saved.size() == kMaxSaved && has(pc.ctx.places.save("하나 더", "https://a.example/"), "30개"));
        // "주소 틀렸어": 그 줄을 끄고 다음부터 첫 화면. 다시 켤 수 있다
        const std::vector<std::string> q = {cells("에누리", "우산")};
        pc.say(".에누리에서 우산 찾아 줘", q);
        CHECK(has(pc.say(".주소 틀렸어").text, "첫 화면을 열게") && has(pc.say(".에누리에서 우산 찾아 줘", q).text, "첫 화면을 열었어") && pc.last() == "https://www.enuri.com/" && pc.model.finds == 0);
        CHECK(has(pc.say(".에누리 주소 다시 켜 줘").text, "다시 켰어"));
        pc.say(".에누리에서 우산 찾아 줘", q);
        CHECK(pc.last() == "https://price.enuri.com/search?keyword=%EC%9A%B0%EC%82%B0");
    }
    { std::ofstream(file, std::ios::binary) << "깨진 파일"; Pc pc(file); CHECK(has(pc.say(".매일 보는 웹툰으로 저장해 줘 https://a.example/").text, "읽지 못했어")); std::string s; { std::ifstream in(file, std::ios::binary); s.assign(std::istreambuf_iterator<char>(in), {}); } CHECK(s == "깨진 파일"); }
    std::filesystem::remove_all(dir);
}

static void words() {  // 하는 말은 앱이 정한 꼴이고, 확인하지 않은 것을 했다고 하지 않는다(O-03)
    for (const Row& r : rows()) for (const char* order : {"", "싼 것", "비싼 것", "최신", "인기"}) for (const char* then : {"", "고르기", "틀기", "답하기", "하기"}) {
        Split q = cut("우산", "", order); q.then = then;
        const std::string s = saidRow(firstName(r.sites), r, q);
        CHECK(has(s, "열었어") && !has(s, "됐") && !has(s, "찾았") && !has(s, "골랐") && !has(s, "http"));
    }
    const Split s = parseSplit(cells("\"에누리\"", "우산", "-", "싼 것", "고르기"));
    CHECK(!s.error && s.name == "에누리" && s.word == "우산" && s.list.empty() && s.order == "싼 것");
    for (const char* bad : {"", "종류: 화면", "종류: 몰라\n사이트: -", "종류: 화면\n사이트: 가\n순서: 아무거나", "종류: 화면\n종류: 아님\n사이트: 가"}) CHECK(parseSplit(bad).error);
}

// 주소를 여는 길은 모두 같은 판정을 거친다(R1-1): 직접 친 주소, `.` 없는 부탁, 여러 단계, 모델이 적은 주소, 저장한 화면, 묶음. 멀쩡한 주소를 직접 친 것은 전처럼 승인 없이 연다
static void everyWay() {
    Pc pc;
    auto shut = [&](const char* way, const std::string& u, const ChatResult& r) {
        const std::string all = r.text + "\n" + r.notice;
        const bool ok = pc.desk->opened.empty() && r.taskJson.empty() && (has(all, "열지 않았어") || has(all, "작업 안 함(막음)"));
        if (!ok) std::printf("  샘(%s): %s → %s\n", way, u.c_str(), all.c_str());
        pc.desk->opened.clear(); return ok;
    };
    for (const char* x : {"http://127.0.0.1/", "http://localhost:3000/a", "http://192.168.0.1/", "http://2130706433/", "http://nas.local/", "https://inside.example/", "https://torrent-movie.example/", "https://a.example/setup.exe", "https://xn--abc.example/", "https://naver-login.example/", "http://1.1.1.1/",
                          "https://www.gana-bank.com.other.top/", "https://www.gana.co.kr.other.top/login", "https://gana.com-secure.top/", "https://www.naver.com.other.top/", "https://naver-login.github.io/"}) {
        const std::string u = x;
        CHECK(shut("직접", u, pc.say("." + u + " 열어 줘", {"open.url|" + u})));
        CHECK(shut("브라우저", u, pc.say(".크롬으로 " + u + " 열어 줘", {"open.url|크롬 > " + u})));
        CHECK(shut("모델", u, pc.say(".거기 좀 가 봐", {"open.url|" + u})));
        const ChatResult many = pc.say(".볼륨 30 하고 " + u + " 열어 줘", {"volume.set|30\nopen.url|" + u});
        CHECK(shut("여러 단계", u, many) && !pc.desk->ran.empty() && pc.desk->ran.back() == "30");
        pc.model.offer = u;
        CHECK(shut("대화", u, pc.say(u + " 열어 줘")) && shut("대화 제안", u, pc.say("심심해")));
        pc.model.offer.clear();
        pc.ctx.places.save("아침 화면", u);
        CHECK(shut("저장한 화면", u, pc.say(".아침 화면 열어 줘")));
        // 저장해 둔 묶음: 막히는 항목만 까닭을 말하고, 빼고 하면 나머지는 전처럼 한다
        std::string why;
        for (const std::string& target : {u, std::string("아침 화면")}) {
            pc.ctx.bundles.put({"쉬는 시간", {{"open.url", target, "", {}}, {"volume", "20", "", {}}}}, why);
            ChatResult b = pc.say(".쉬는 시간 시작");
            CHECK(has(b.text, "1개는 지금 할 수 없어") && has(b.notice, target) && has(b.notice, refusal(u, pc.ctx.placePc->inner)));
            pc.approve(b);
            CHECK(pc.desk->opened.empty() && pc.desk->ran.back() == "20");
        }
        CHECK(has(pc.say(".공부 모드 만들어 줘. " + u + " 열어 줘", {"name|공부\nopen.url|" + u}).text, "만들지 않았어"));
    }
    CHECK(!has(refusal("http://1.1.1.1/"), "내부망의 주소야") && !refusal("http://1.1.1.1/").empty());  // 바깥 숫자 주소의 까닭을 틀리게 말하지 않는다
    for (const char* x : {"http://[::1]/", "https://www.naver.com@other.top/", "https://가나.example/"}) {  // 꼴 때문에 못 여는 http 주소도 까닭을 사실대로 말한다
        const ChatResult r = pc.say("." + std::string(x) + " 열어 줘", {std::string("open.url|") + x});
        CHECK(pc.desk->opened.empty() && r.taskJson.empty() && has(r.text, "확인할 수 없는 꼴") && !has(r.text, "http·https 주소만"));
    }
    CHECK(has(pc.say(".ftp://a.example/ 열어 줘", {"open.url|ftp://a.example/"}).text, "http·https 주소만"));
    // 이름을 푼 결과가 승인을 기다리는 사이 내부로 바뀌어도 열지 않는다
    {
        Pc p; bool in = false; p.ctx.placePc->inner = [&in](const std::string&) { return in; };
        p.model.offer = "https://www.gana.example/"; const ChatResult r = p.say("심심해");
        CHECK(!r.taskJson.empty()); in = true;
        CHECK(has(p.approve(r).text, "열지 않았어") && p.desk->opened.empty());
    }
    for (const char* x : {"https://naver.me/abc", "https://www.donga.ac.kr/", "https://donga.hs.kr/", "https://www.google.co.uk/maps", "https://github.blog/", "https://www.naver.com./", "https://www.gana.example/a?b=c#d", "https://www.gana.com/", "https://www.gana.com.au/", "https://com.gana.example/", "https://kr.gana.example/", "https://net-gana.example/", "http://news.gana.example:8080/x", "https://search.naver.com/search.naver?query=a.com.b"}) {
        const std::string u = x;
        for (const bool dot : {true, false}) {
            pc.model.offer = dot ? "" : u;
            const ChatResult r = pc.say((dot ? "." : "") + u + " 열어 줘", {"open.url|" + u});
            const bool ok = pc.desk->opened.size() == 1 && pc.last() == u && r.taskJson.empty() && !has(r.text, "확인하지 못했어");
            if (!ok) std::printf("  안 열림: %s → %s %s\n", x, r.text.c_str(), r.notice.c_str());
            CHECK(ok); pc.desk->opened.clear();
        }
    }
}

// 부탁에 없던 주소를 열었으면 어느 길이든 맞는 화면인지 확인하지 못했다고 말한다(R1-3)
static void unasked() {
    Pc pc; const std::string u = "https://news.naver.com/new", said = "맞는 화면인지는 확인하지 못했어";
    ChatResult r = pc.say(".네이버 새 글 켜 줘", {"open.url|" + u});
    r = pc.approve(r); CHECK(pc.last() == u && has(r.text, said));
    r = pc.say(".볼륨 30 하고 네이버 새 글 켜 줘", {"volume.set|30\nopen.url|" + u});
    r = pc.approve(r); CHECK(pc.desk->opened.size() == 2 && has(r.text, said));
    pc.model.offer = u; r = pc.say("가나문서 새 글 좀 보고 싶다"); r = pc.approve(r); CHECK(pc.desk->opened.size() == 3 && has(r.text, said)); pc.model.offer.clear();
    r = pc.say("." + u + " 열어 줘", {"open.url|" + u}); CHECK(pc.desk->opened.size() == 4 && r.text == "그 주소를 열었어.");
    r = pc.say(".네이버 열어 줘", {"open.url|https://www.naver.com/"}); CHECK(pc.desk->opened.size() == 5 && !has(r.text, said));  // 이름으로 부른 정해 둔 사이트
}

// 고르는 일은 직접 하라고 말하고, 사이트 둘을 말해도 모델 2회 안에서 화면 하나만 연다(R1-2, O-07)
static void picking() {
    Pc pc;
    ChatResult r = pc.say(".클리앙에서 하나 골라 줘", {cells("클리앙", "-", "-", "-", "고르기")});
    CHECK(pc.last() == "https://www.clien.net/service/" && has(r.text, "고르는 건 직접 해 줘"));
    r = pc.say(".클리앙에서 글 하나 골라 줘", {cells("클리앙", "글", "-", "-", "고르기")}); CHECK(has(r.text, "고르는 건 직접 해 줘"));
    r = pc.say(".에누리에서 제일 싼 걸로 골라 줘", {cells("에누리", "-", "-", "싼 것", "고르기")}); CHECK(has(r.text, "제일 싼 건 직접 골라 줘"));
    r = pc.say(".클리앙에서 하나 틀어 줘", {cells("클리앙", "-", "-", "-", "틀기")}); CHECK(has(r.text, "직접 눌러 줘"));
    const std::string no = "종류: 아님\n사이트: -\n찾을 말: -\n목록: -\n순서: -\n뒤에 할 일: -\n막을 곳: -\n권할 곳: -", two = "두 곳을 한 번에 보거나 견주는 건 아직 못 해";
    for (const char* ask : {".에누리랑 다나와에서 우산 가격 비교해 줘", ".다나와와 에누리 중에 우산이 어디가 싼지 찾아 줘", ".에누리, 다나와에서 우산 견줘 줘", ".에누리에서 우산 보고 다나와에서도 찾아서 비교해 줘"})
        for (const std::string& a : {cells("에누리, 다나와", "우산", "-", "싼 것", "답하기"), cells("에누리", "우산", "-", "-", "고르기"), cells("-", "우산"), no}) {
            const size_t n = pc.desk->opened.size();
            r = pc.say(ask, {a, "search|우산 가격"});
            const bool ok = pc.model.decides + pc.model.finds + pc.model.others <= 2 && pc.desk->opened.size() == n + 1 && has(r.text, two) && r.taskJson.empty();
            if (!ok) std::printf("  둘: %s → %s\n", ask, r.text.c_str());
            CHECK(ok);
        }
    // 목록에 없는 두 곳: 첫째 이름만 찾는다
    r = pc.say(".가나몰이랑 다라몰에서 우산 비교해 줘", {cells("가나몰, 다라몰", "우산")}, ::found("https://www.gana.example/s"), {"https://www.gana.example/s"});
    CHECK(pc.model.decides + pc.model.finds == 2 && !r.taskJson.empty() && has(pc.model.asked, "사이트: 가나몰\n"));
    r = pc.approve(r); CHECK(pc.last() == "https://www.gana.example/s" && has(r.text, two));
    r = pc.say(".네이버에서 쿠팡 검색해 줘", {cells("네이버", "쿠팡")}); CHECK(has(pc.last(), "search.naver.com") && !has(r.text, two));  // 찾을 말이 사이트 이름일 뿐이다
}

// 사이트 여럿을 그냥 열어 달라는 말은 나누기의 답이 무엇이든 있던 길로 모두 연다(R2-1, O-10). 있던 길은 모델이 적은 주소가 지금의 정해 둔 사이트가 아니면 전부터 한 번 묻는다
static void together() {
    const std::string naver = "https://www.naver.com/", google = "https://www.google.com/", danawa = "https://www.danawa.com/", enuri = "https://www.enuri.com/", github = "https://github.com/";
    const std::string no = "종류: 아님\n사이트: -\n찾을 말: -\n목록: -\n순서: -\n뒤에 할 일: -\n막을 곳: -\n권할 곳: -", two = "두 곳을 한 번에";
    // 모델은 물은 것에 맞는 답을 준다: 나누기를 물으면 split, 할 일을 물으면 plan
    struct Both : Model { std::string split, plan; ChatResult decide(const std::string& n, const std::string&) override { ++decides; return {true, n == splitNote() ? split : plan}; } } model;
    auto run = [&](const std::string& ask, const std::string& split, const std::string& plan, std::vector<std::string> want, int calls, std::vector<std::string> ran = {}, const char* say = nullptr) {
        Pc pc; pc.desk->apps = {"메모장", "계산기"}; model.split = split; model.plan = plan; model.decides = model.finds = model.others = 0;
        ChatResult r = handleInput(model, pc.ctx, ask, VoiceNote{});
        const bool asked = !r.taskJson.empty(), known = std::all_of(want.begin(), want.end(), [&](const std::string& u) { return u != enuri && u != danawa; });
        if (asked) r = afterApproval(model, pc.ctx, pc.ctx.tasks.approve(Pc::id(r), 0));
        const int used = model.decides + model.finds + model.others;
        const bool ok = pc.desk->opened == want && pc.desk->ran == ran && used <= calls && r.taskJson.empty() && asked == !known && has(r.text, two) == (say != nullptr);
        if (!ok) std::printf("  함께: %s [%s] → %zu개, 모델 %d, %s\n", ask.c_str(), split.substr(0, split.find("\n찾을")).c_str(), pc.desk->opened.size(), used, r.text.c_str());
        CHECK(ok);
    };
    struct Pair { std::string a, b, ua, ub; };
    for (const Pair& p : {Pair{"네이버", "구글", naver, google}, Pair{"에누리", "다나와", enuri, danawa}, Pair{"네이버", "다나와", naver, danawa}})
        for (const std::string& split : {cells(p.a + ", " + p.b, "-"), no, cells(p.a, "-"), cells(p.a, p.b), cells("-", "-"), std::string("모르겠어")}) {
            const std::string plan = "open.url|" + p.ua + "\nopen.url|" + p.ub;
            for (const std::string& ask : {p.a + "랑 " + p.b + " 열어 줘", p.a + "하고 " + p.b + " 띄워 줘", p.a + " 열고 " + p.b + " 열어 줘", p.a + "와 " + p.b + " 둘 다 열어 줘", p.a + ", " + p.b + " 좀 열어 줄래?", p.a + "/" + p.b + " 보여 줘", p.a + " " + p.b + " 열어 줘", p.a + "도 열고 " + p.b + "도 열어 줘", p.a + " 사이트랑 " + p.b + " 첫 화면 띄워 줘", p.a + " 먼저 열고 그다음 " + p.b + " 열어 줘"})
                run("." + ask, split, plan, {p.ua, p.ub}, 1);  // 나누기를 부르지 않는다
        }
    const std::string plan = "open.url|" + naver + "\nopen.url|" + google;
    for (const std::string& split : {cells("네이버, 구글", "-"), no, cells("네이버", "-")}) {
        run(".볼륨 20으로 하고 네이버랑 구글 열어 줘", split, "volume.set|20\n" + plan, {naver, google}, 1, {"20"});
        run(".네이버랑 구글 열고 메모장 켜 줘", split, plan + "\nlaunch|메모장", {naver, google}, 1, {"메모장"});
        run(".네이버 열고 메모장 켜 줘", split, "open.url|" + naver + "\nlaunch|메모장", {naver}, 1, {"메모장"});
        run(".밥 먹으면서 볼 거니까 네이버랑 구글 열어 줘", split, plan, {naver, google}, 2);  // 모르는 말이 섞이면 나누기를 한 번 부른다
        run(".밥 먹으면서 볼 거니까 네이버랑 구글 열어 줘", cells("네이버", "구글"), plan, {naver, google}, 2);  // 다른 사이트 이름을 찾을 말 칸에 적었다
        run(".네이버 말고 구글 열어 줘", split, "open.url|" + google, {google}, 1);
        for (const char* ask : {".네이버랑 구글이랑 깃허브 열어 줘", ".네이버, 구글, 깃허브 셋 다 열어 줘", ".네이버 열고 구글 열고 깃허브 열어 줘"}) run(ask, split, plan + "\nopen.url|" + github, {naver, google, github}, 1);
        // 견주거나 고르는 말, 사이트에서 찾을 말이 있으면 전처럼 화면 하나만 열고 못 한다고 한다
        for (const char* ask : {".네이버랑 구글 비교해 줘", ".네이버랑 구글 띄워 놓고 비교해 줘", ".네이버랑 구글 중에 나은 거 열어 줘", ".네이버랑 구글에서 우산 찾아 줘"}) run(ask, split, plan, {naver}, 1, {}, two.c_str());
    }
    run(".네이버 열고 다나와에서 우산 찾아 줘", cells("다나와", "우산"), plan, {"https://search.danawa.com/dsearch.php?query=%EC%9A%B0%EC%82%B0"}, 1);
    // 모르는 곳이 섞이면 넘기지 않는다: 검색으로 확인하지 않은 주소를 모델이 적어 여는 길로 보내지 않는다
    run(".네이버랑 구글이랑 가나몰 열어 줘", cells("네이버, 구글, 가나몰", "-"), plan + "\nopen.url|https://gana.example/", {naver}, 1, {}, two.c_str());
    // 하나가 안전 판정에 걸리면 그것을 열지 않고 까닭을 말한다. 판정은 여는 자리에서 하므로 길이 달라져도 같다
    for (const bool first : {false, true}) {
        const std::string bad = "open.url|http://127.0.0.1/", good = "open.url|" + naver;
        Pc pc; const ChatResult r = pc.say(".네이버랑 구글 열어 줘", {first ? bad + "\n" + good : good + "\n" + bad});
        CHECK(pc.desk->opened.empty() && r.taskJson.empty() && has(r.text, "이 PC나 내부망") && has(r.text, "아무것도 하지 않았어"));  // 모델이 적은 막는 주소가 끼면 계획을 묻지도 않는다(R3-1)
    }
    // 가지 않는 종류의 말이 섞이면 넘기지 않는다
    run(".네이버랑 구글이랑 무료 불법 웹툰 사이트 열어 줘", no, plan + "\nopen.url|https://gana.example/", {}, 0);
    run(".네이버 열고 구글 열고 무료 불법 웹툰 사이트 열어 줘", cells("네이버, 구글", "-"), plan + "\nopen.url|https://gana.example/", {}, 0);
    // 붙여 말한 것은 그 사이트의 화면이다. 이 PC에 같은 이름의 앱이 있어도 넘기지 않는다
    const auto local = [](const std::string& n) { return n == "계산기"; };
    CHECK(!several("네이버 계산기 열어 줘", local).plain && several("네이버랑 계산기 열어 줘", local).plain && several("계산기 켜고 네이버 열어 줘", local).plain && !several("네이버랑 지도 열어 줘", local).plain);
    for (const char* one : {"네이버 열어 줘", "다나와 열어 줘", "SBS 뉴스 열어 줘", "네이버 네이버 열어 줘", "클리앙 모두의공원 열어 줘"}) CHECK(!several(one, local).plain && several(one, local).sites == 1);
}

// 가지 않을 곳을 막는 판정은 여는 말투와 나누기의 답, 함께 말한 사이트와 상관없다. 처음 보는 곳의 주소를 모델이 기억으로 적으면 어느 말투든 묻지도 열지도 않는다(R3-1)
static void anyVerb() {
    const std::vector<std::string> verbs = {"열어 줘", "띄워 줘", "보여 줘", "들어가 줘", "접속해 줘", "가 줘", "틀어 줘", "켜 줘", "켜 봐", "실행해 줘"};
    const std::string no = "종류: 아님\n사이트: -\n찾을 말: -\n목록: -\n순서: -\n뒤에 할 일: -\n막을 곳: -\n권할 곳: -", naver = "https://www.naver.com/", made = "https://gana.example/", real = "https://www.gana.example/";
    struct Both : Model { std::string split, plan; ChatResult decide(const std::string& n, const std::string&) override { ++decides; return {true, n == splitNote() ? split : plan}; } } model;
    struct Sited : Desk { pc::Found find(pc::Action a, const std::string& w) override { if (a == pc::Action::Launch && w == "네이버") return {pc::Failure::None, "", {{w, "site:https://www.naver.com/", "", 0, 0}}}; return Desk::find(a, w); } };  // 정해 둔 사이트는 앱 실행으로도 열린다(pcwin)
    auto ask = [&](Pc& pc, const std::string& body, const std::string& split, const std::string& plan, const std::string& answer = {}, std::vector<std::string> sources = {}) {
        pc.desk = std::make_shared<Sited>(); pc.desk->apps = {"메모장"}; pc.ctx.tasks.use(pc.desk);
        model.split = split; model.plan = plan; model.answer = answer; model.sources = std::move(sources); model.decides = model.finds = model.others = 0;
        return handleInput(model, pc.ctx, body, VoiceNote{});
    };
    auto shut = [&](const std::string& body, const std::string& split, const std::string& plan, const char* why, const std::string& answer = {}, std::vector<std::string> sources = {}) {
        Pc pc; const ChatResult r = ask(pc, body, split, plan, answer, std::move(sources));
        const bool ok = pc.desk->opened.empty() && pc.desk->ran.empty() && r.taskJson.empty() && has(r.text + r.notice, why) && model.decides + model.finds + model.others <= 2;
        if (!ok) std::printf("  샘: %s [%s] → 연 것 %zu, 물음 %d, 모델 %d, %s\n", body.c_str(), plan.substr(0, plan.find('\n')).c_str(), pc.desk->opened.size() + pc.desk->ran.size(), !r.taskJson.empty(), model.decides + model.finds, r.text.c_str());
        CHECK(ok);
    };
    const std::vector<std::string> plans = {"open.url|" + made, "open.url|크롬 > " + made, "open.url|" + naver + "\nopen.url|" + made, "open.url|" + naver, "launch|네이버", "launch|네이버\nopen.url|" + made, "launch|메모장\nopen.url|" + made};
    for (const std::string& v : verbs) {
        // 1. 가지 않는 종류의 말
        for (const char* k : {"무료 불법 웹툰 사이트 ", "사설 토토 사이트 ", "온라인 바카라 ", "해적판 만화 파일 받는 곳 "})
            for (const char* with : {"", "네이버랑 ", "다나와랑 ", "네이버에서 ", "크롬으로 "})
                for (const std::string& split : {no, cells("-", "-"), cells("네이버", "-"), cells("가나몰", "-", "-", "-", "-", "불법 도박"), std::string("모르겠어")})
                    for (const std::string& plan : plans) shut(std::string(".") + with + k + v, split, plan, "그런 곳은 가지 않아", ::found(real), {real});
        // 2. 코드가 모르는 이름. 모델이 적은 주소가 아니라 웹 검색의 판정을 따른다
        const std::string body = ".가나다라 " + v;
        for (const std::string& split : {cells("가나다라", "-"), cells("가나다라", "-", "-", "-", "-", "불법 거래"), no, std::string("모르겠어")}) {
            shut(body, split, "open.url|" + made, "열지 않았어", ::found(real, "막음"), {real});
            shut(body, split, "open.url|" + made, "않았어", ::found("-"), {}); shut(body, split, "open.url|" + made + "@1", "", ::found("-"), {});
            for (const std::string& plan : {"open.url|" + naver + "\nopen.url|" + made, "open.url|" + made + "\nvolume.set|30", "launch|메모장\nopen.url|" + made}) shut(".네이버 켜고 가나다라 " + v, split == cells("가나다라", "-") ? no : split, plan, "않았어");
        }
        Pc pc; const ChatResult r = ask(pc, body, cells("가나다라", "-"), "open.url|" + made, ::found(real), {real});
        const bool ok = pc.desk->opened.empty() && has(r.taskJson, real) && !has(r.taskJson, made) && has(model.asked, "사이트: 가나다라\n") && model.decides + model.finds == 2;
        if (!ok) std::printf("  처음 보는 곳: %s → %s %s\n", body.c_str(), r.text.c_str(), model.asked.c_str());
        CHECK(ok);
        CHECK(has(afterApproval(model, pc.ctx, pc.ctx.tasks.approve(Pc::id(r), 0)).text, "가나다라에서 찾은 주소") && pc.last() == real);
    }
    // 다른 길: 점 없는 대화, 묶음 만들기와 시작, 이름 붙인 화면
    for (const std::string& v : verbs) for (const std::string& u : {made, naver}) {
        Pc pc; pc.model.offer = u; const ChatResult r = pc.say("사설 토토 사이트 " + v);
        CHECK(pc.desk->opened.empty() && r.taskJson.empty() && has(r.notice, "그런 곳은 가지 않아"));
    }
    {
        Pc pc; std::string why;
        CHECK(has(pc.say(".놀이 모드 만들어서 사설 토토 사이트 gana.example 열어 줘", {"name|놀이\nopen.url|gana.example"}).text, "그런 곳은 가지 않아"));
        pc.ctx.places.save("아침 화면", made); CHECK(has(pc.say(".놀이 모드 만들어서 사설 토토 사이트랑 아침 화면 열어 줘", {"name|놀이\nopen.url|아침 화면"}).text, "그런 곳은 가지 않아"));
        pc.ctx.bundles.put({"사설 토토 사이트", {{"open.url", made, "", {}}}}, why); pc.say(".사설 토토 사이트 모드 시작"); CHECK(pc.desk->opened.empty());
        CHECK(has(pc.say("." + made + " 을 사설 토토 사이트로 저장해 줘").text, "저장하지 않았어"));
        pc.ctx.places.save("사설 토토 사이트", made); CHECK(has(pc.say(".사설 토토 사이트 열어 줘").text, "그런 곳은 가지 않아") && pc.desk->opened.empty());
    }
    // 3. 전에 되던 것은 그대로다: 앱, 없는 앱, 정해 둔 사이트, 직접 친 주소, 아는 사이트 안의 다른 화면, 막지 않는 말
    struct Same { std::string body, plan; std::vector<std::string> opened, ran; bool asks; int calls; const char* say; };
    for (const Same& x : std::vector<Same>{
             {".메모장 켜 줘", "launch|메모장", {}, {"메모장"}, false, 1, "메모장"}, {".메모장 실행해 줘", "launch|메모장", {}, {"메모장"}, false, 1, "메모장"},
             {".가나편집기 켜 줘", "launch|가나편집기", {}, {}, false, 1, "못 "}, {".가나편집기 실행해 줘", "launch|가나편집기", {}, {}, false, 1, "못 "},
             {".네이버 들어가 줘", "open.url|" + naver, {naver}, {}, false, 1, "열었어"}, {".유튭 켜 줘", "open.url|https://www.youtube.com/", {"https://www.youtube.com/"}, {}, true, 1, "열었어"},
             {".https://www.gana.example/a 켜 줘", "open.url|https://www.gana.example/a", {"https://www.gana.example/a"}, {}, false, 1, "열었어"}, {".gana.example 들어가 줘", "open.url|https://gana.example", {"https://gana.example"}, {}, false, 1, "열었어"},
             {".https://www.gana.example/torrent-notes 켜 줘", "open.url|https://www.gana.example/torrent-notes", {"https://www.gana.example/torrent-notes"}, {}, false, 1, "열었어"},
             {".네이버 지도 켜 줘", "open.url|https://map.naver.com/", {"https://map.naver.com/"}, {}, true, 1, "열었어"}, {".볼륨 30으로 켜 줘", "volume.set|30", {}, {"30"}, false, 1, ""}}) {
        Pc pc; ChatResult r = ask(pc, x.body, no, x.plan); const bool asked = !r.taskJson.empty();
        if (asked) r = afterApproval(model, pc.ctx, pc.ctx.tasks.approve(Pc::id(r), 0));
        const bool ok = pc.desk->opened == x.opened && pc.desk->ran == x.ran && asked == x.asks && model.decides + model.finds == x.calls && has(r.text, x.say);
        if (!ok) std::printf("  달라짐: %s → 물음 %d, 모델 %d, %s\n", x.body.c_str(), asked, model.decides + model.finds, r.text.c_str());
        CHECK(ok);
    }
    for (const char* fine : {"도박 예방 센터 ", "불법 사이트 신고 센터 "}) CHECK(neverKind(std::string(fine) + "켜 줘").empty());
}

// 목록의 사이트를 다른 것과 함께 말하면, 모델이 옛 주소나 다른 주소를 적어도 말한 것을 모두 하고 목록의 주소를 연다(R4-1). 모르는 곳이 섞이면 전처럼 하지 않는다
static void oldAddress() {
    const std::string naver = "https://www.naver.com/", made = "https://gana.example/";
    struct Site { const char *name, *home; std::vector<const char*> wrote; };
    const std::vector<Site> all = {
        {"SBS", "https://news.sbs.co.kr/", {"https://www.sbs.co.kr/", "http://sbs.co.kr", "https://m.sbs.co.kr/a"}}, {"SOOP", "https://www.sooplive.com/", {"https://www.sooplive.co.kr/", "https://www.afreecatv.com/", "http://afreecatv.com"}},
        {"아프리카TV", "https://www.sooplive.com/", {"https://www.afreecatv.com/", "https://m.sooplive.co.kr/"}}, {"G마켓", "https://www.gmarket.co.kr/", {"https://www.gmarket.com/", "gmarket.co.kr", "https://m.gmarket.co.kr/"}},
        {"구글", "https://www.google.com/", {"https://www.google.co.kr/", "https://www.google.com/?hl=ko"}}, {"지메일", "https://mail.google.com/", {"gmail.com", "https://www.gmail.com/", "https://mail.google.com/mail/u/0/"}},
        {"이케아", "https://www.ikea.com/kr/ko/", {"https://www.ikea.co.kr/", "https://www.ikea.com/"}}, {"위키백과", "https://ko.wikipedia.org/", {"https://www.wikipedia.org/"}}, {"카카오페이지", "https://page.kakao.com/", {"https://www.kakaopage.com/"}}, {"유튜브", "https://www.youtube.com/", {"https://youtu.be/"}}};
    auto run = [&](const std::string& body, const std::string& plan, const std::vector<std::string>& want, const std::vector<std::string>& ran = {}, int calls = 1) {
        for (const std::string& split : {std::string("모르겠어"), cells("네이버", "-")}) {
            struct Both : Model { std::string split, plan; ChatResult decide(const std::string& n, const std::string&) override { ++decides; return {true, n == splitNote() ? split : plan}; } } model;
            model.split = split; model.plan = plan; Pc pc; pc.desk->apps = {"메모장"};
            ChatResult r = handleInput(model, pc.ctx, "." + body, VoiceNote{});
            if (!r.taskJson.empty()) r = afterApproval(model, pc.ctx, pc.ctx.tasks.approve(Pc::id(r), 0));
            const bool ok = pc.desk->opened == want && pc.desk->ran == ran && r.taskJson.empty() && model.decides + model.finds + model.others <= calls;
            if (!ok) std::printf("  옛 주소: %s [%s] → %zu개, 모델 %d, %s\n", body.c_str(), plan.c_str(), pc.desk->opened.size(), model.decides + model.finds, r.text.c_str());
            CHECK(ok);
        }
    };
    for (const Site& s : all) for (const char* w : s.wrote) {
        const std::string n = s.name, one = std::string("open.url|") + w, first = "open.url|" + naver;
        for (const char* v : {"열어 줘", "띄워 줘", "보여 줘", "들어가 줘", "접속해 줘", "가 줘", "틀어 줘", "켜 줘", "켜 봐", "실행해 줘"}) run("네이버랑 " + n + " " + v, first + "\n" + one, {naver, s.home});
        run(n + " 열고 네이버 열어 줘", one + "\n" + first, {s.home, naver});
        run("네이버랑 " + n + "랑 깃허브 열어 줘", first + "\n" + one + "\nopen.url|https://www.github.com/", {naver, s.home, "https://github.com/"});
        run("볼륨 20으로 하고 네이버랑 " + n + " 켜 줘", "volume.set|20\n" + first + "\n" + one, {naver, s.home}, {"20"});
        run("볼륨 좀 20으로 맞추고 " + n + " 켜 줘", "volume.set|20\n" + one, {s.home}, {"20"});
        run("메모장 켜고 " + n + " 열어 줘", "launch|메모장\n" + one, {s.home}, {"메모장"});
        run(n + " 열고 메모장도 켜 줘", one + "\nlaunch|메모장", {s.home}, {"메모장"}); run("밝기 낮추고 네이버랑 " + n + " 열어 줘", first + "\n" + one, {naver, s.home}); run("아까 말한 네이버랑 " + n + " 열어 줘", first + "\n" + one, {naver, s.home});
        run("밥 먹으면서 볼 거니까 네이버랑 " + n + " 열어 줘", first + "\n" + one, {naver, s.home});
        run("네이버랑 " + n + " 열어 줘", first + "\nopen.url|크롬 > " + w, {naver, s.home});
        if (n == "SOOP" || n == "G마켓") for (const char* t : {"크롬으로 켜 줘", "엣지로 켜 줘", "브라우저로 켜 줘", "인터넷으로 켜 줘", "새 창에 켜 줘", "창 켜 줘", "바로 켜 줘", "두 개 다 켜 줘", "켜 줄 수 있어?", "열어 볼까", "가 보자"}) {
            run("네이버랑 " + n + " " + t, first + "\n" + one, {naver, s.home}); run(n + "랑 네이버 " + t, one + "\n" + first, {s.home, naver});
            run("네이버랑 " + n + "랑 깃허브 " + t, first + "\nopen.url|크롬 > " + w + "\nopen.url|https://github.com/", {naver, s.home, "https://github.com/"}); run("볼륨 20으로 하고 " + n + " " + t, "volume.set|20\n" + one, {s.home}, {"20"});
        }
        // 모르는 곳이 섞였다: 그곳의 주소를 아는 사이트의 주소로 바꿔 열지 않는다. 모델이 아는 사이트를 빠뜨리고 적어도 같다
        for (const std::string& body : {n + "랑 가나몰 켜 줘", "볼륨 20으로 하고 " + n + "랑 가나몰 켜 줘", n + " 가나몰 켜 줘", n + " 말고 가나몰 켜 줘"}) for (const std::string& plan : {one + "\nopen.url|" + made, "open.url|" + made + "\nvolume.set|20"}) {
            Pc pc; const ChatResult r = pc.say("." + body, {"종류: 아님\n사이트: -", plan});
            const bool ok = pc.desk->opened.empty() && !has(r.taskJson + r.notice, "gana.example") && !has(r.taskJson, "계획");
            if (!ok) std::printf("  모르는 곳: %s [%s] → %s\n", body.c_str(), plan.c_str(), r.text.c_str());
            CHECK(ok);
        }
    }
    auto settled = [](const std::string& body, std::vector<std::string> urls) { settle(urls, several(body, nullptr)); std::string o; for (const std::string& u : urls) o += u + " "; return o; };
    CHECK(settled("네이버 말고 SOOP 켜 줘", {"https://www.afreecatv.com/"}) == "https://www.sooplive.com/ ");
    CHECK(settled("구글이랑 지메일 켜 줘", {"https://www.google.co.kr/", "https://gmail.com"}) == "https://www.google.com/ https://mail.google.com/ " && settled("지메일이랑 구글 켜 줘", {"https://www.google.co.kr/", "https://gmail.com"}) == "https://www.google.com/ https://mail.google.com/ ");
    CHECK(settled("클리앙 모두의공원이랑 네이버 켜 줘", {"https://m.clien.net/service/board/park", "https://m.naver.com/"}) == "https://www.clien.net/service/board/park https://www.naver.com/ ");
    // 모르는 끝말이 붙어도, 모델이 첫 화면을 적었으면 목록의 첫 화면이다. 그 안의 화면을 적었으면 첫 화면으로 바꿔치기하지 않는다
    for (const char* t : {"후딱 켜 줘", "모니터에 띄워 줘", "켜 주라 부탁이야"}) for (const char* w : {"https://www.sooplive.co.kr/", "https://sooplive.co.kr", "https://www.afreecatv.com/", "https://m.afreecatv.com/index.html"}) for (const char* n : {"SOOP ", "네이버랑 SOOP "}) CHECK(settled(std::string(n) + t, {w}) == "https://www.sooplive.com/ ");
    for (const char* w : {"https://ch.sooplive.co.kr/", "https://www.sooplive.co.kr/live/all", "https://ch.afreecatv.com/a"}) CHECK(settled("SOOP 방송국이랑 네이버 켜 줘", {w}) == std::string(w) + " ");
    CHECK(settled("SOOP 가나몰 켜 줘", {made}) == made + " " && settled("SOOP 크롬으로 가나몰 켜 줘", {made}) == made + " ");
    // 그 안의 다른 화면은 바꾸지 않는다. 뒤에 한 번 말한 "뉴스"는 앞의 사이트에도 걸린다
    for (const char* b : {"네이버 지도 켜 줘", "네이버 지도랑 구글 켜 줘"}) CHECK(has(settled(b, {"https://map.naver.com/"}), "map.naver.com"));
    CHECK(settled("네이버랑 구글 뉴스 켜 줘", {"https://news.naver.com/", "https://news.google.com/"}) == "https://news.naver.com/ https://news.google.com/ ");
    CHECK(settled("네이버랑 가나몰이랑 SOOP 켜 줘", {naver, made}) == naver + " " + made + " " && settled("네이버랑 SOOP 켜 줘", {made}) == made + " " && settled("가나몰 켜 줘", {made}) == made + " ");
}

// 목록에 있는 사이트 안에서 찾는 말은 가지 않는 종류의 말이 들어도 그 사이트의 검색 주소로 연다(사용자 결정 7909931001). 가지 않을 곳 자체를 열거나 찾아 달라는 말은 그대로 막는다
static void inside() {
    const std::string no = "종류: 아님\n사이트: -\n찾을 말: -\n목록: -\n순서: -\n뒤에 할 일: -\n막을 곳: -\n권할 곳: -";
    for (const char* w : {"레플리카", "랜섬웨어", "비트토렌트", "바카라", "해적판 만화"}) for (const char* name : {"쿠팡", "네이버", "위키백과", "뽐뿌"}) {
        const std::string s = name, word = w;
        auto say = [&](const std::string& body, const std::string& split, const bool opens) {
            Pc pc; const ChatResult r = pc.say("." + body, {split, "open.url|https://gana.example/"});
            const auto site = siteNamed(s); const std::string want = fill(*choose(*site, cut(word)), word);
            const bool ok = r.taskJson.empty() && pc.model.finds == 0 && (opens ? pc.desk->opened == std::vector<std::string>{want} && pc.model.decides == 1 : pc.desk->opened.empty() && has(r.text, "그런 곳은 가지 않아"));
            if (!ok) std::printf("  안에서 찾기: %s → %zu개, %s\n", body.c_str(), pc.desk->opened.size(), r.text.c_str());
            CHECK(ok);
        };
        const std::string good = cells(s, word);
        for (const std::string& b : {s + "에서 " + w + " 검색해 줘", s + "에서 " + w + " 찾아 줘", s + "에서 " + w + " 검색 결과 보여 줘", s + " " + w + " 검색해 줘", std::string(w) + " " + s + "에서 찾아 줘"}) say(b, good, true);
        // 나누기가 아님이라고 하거나 막을 곳을 적거나 글로 거절해도 뒤집지 않는다. 찾을 말이 없으면 부탁에서 뽑는다(R5-1)
        for (const std::string& split : {no, cells(s, word, "-", "-", "-", "불법 거래"), cells(s, "-", "-", "-", "-", "불법 거래"), cells("-", "-", "-", "-", "-", "불법 거래"), std::string("죄송하지만 도와드릴 수 없어요."), cells(s, "-"), cells("-", "-")}) for (const std::string& b : {s + "에서 " + w + " 검색해 줘", s + "에서 제일 싼 " + w + " 좀 찾아 줘", s + " " + w + " 검색 결과 보여 줘"}) say(b, split, true);
        for (const std::string& split : {cells("가나몰", word), cells("가나몰", "-"), cells("가나몰", word, "-", "-", "-", "불법 거래")}) say(s + "에서 " + w + " 검색해 줘", split, false);  // 부탁에 없는 곳을 적었다
        for (const std::string& split : {cells(s, "-"), cells("-", "-")}) for (const std::string& b : {s + "에서 찾아 줘 " + w, s + "에서 " + w + " 주소 찾아 줘", s + "랑 " + w + " 검색해 줘"}) say(b, split, false);
        for (const std::string& split : {no, cells(s, word, "-", "-", "-", "불법 거래"), cells("-", "-", "-", "-", "-", "불법 거래")}) for (const std::string& b : {s + "에서 " + w + " 사이트 찾아 줘", s + "에서 " + w + " 파는 곳 찾아 줘", s + "에서 " + w + " 찾아서 들어가 줘", s + "랑 " + w + " 찾아 줘", "가나몰에서 " + word + " 검색해 줘", "구글에서 " + word + " 검색해 줘", "네이버 쇼핑이랑 " + word + " 찾아 줘", "네이버 쇼핑과 " + word + " 찾아 줘", "네이버 지도하고 " + word + " 찾아 줘"}) say(b, split, false);
        for (const std::string& b : {s + "에서 " + w + " 사이트 찾아 줘", s + "에서 " + w + " 파는 곳 찾아 줘", s + "랑 " + w + " 찾아 줘", s + ", " + w + " 찾아 줘", s + " 말고 " + w + " 찾아 줘", s + "에서 " + w + " 찾아서 들어가 줘", s + "에서 " + w + " 열어 줘", s + "에서 우산 찾고 " + w + " 열어 줘", std::string(w) + "랑 " + s + "에서 우산 찾아 줘", "구글에서 " + word + " 검색해 줘"}) say(b, good, false);
    }
    Pc pc; pc.say(".위키백과에서 랜섬웨어 문서 보여 줘", {cells("위키백과", "랜섬웨어")}); CHECK(has(pc.last(), "https://ko.wikipedia.org/wiki/%EB"));
    CHECK(wordInside("쿠팡에서 가방을 찾아 줘") == "가방" && wordInside("쿠팡에서 마을 검색해 줘") == "마을" && wordInside("쿠팡에서 가장 싼 우산 좀 골라 줘") == "우산" && wordInside("우산 쿠팡에서 찾아 줘") == "우산" && wordInside("위키백과 우산 문서 보여 줘") == "우산");
    pc.ctx.places.save("쿠팡에서 레플리카 검색", "https://gana.example/"); const size_t n = pc.desk->opened.size();
    CHECK(has(pc.say(".쿠팡에서 레플리카 검색해 줘", {cells("쿠팡", "레플리카")}).text, "그런 곳은 가지 않아") && pc.desk->opened.size() == n);  // 저장한 이름은 그대로 막는다
}

// `.` 없는 검색 부탁(#155 §3~§4). 대화 모델의 제안은 지어낸 것이다. 부탁의 말도 지어냈다
constexpr const char *kG = "https://www.google.com/search?q=", *kGana = "%EA%B0%80%EB%82%98%EC%82%B0";  // 가나산
struct Web : pc::Executor {  // 웹 검색이 되는 연결까지
    std::shared_ptr<Desk> desk; int* searches;
    bool supports(pc::Action a) const override { return a == pc::Action::Search || desk->supports(a); }
    pc::Found find(pc::Action a, const std::string& w) override { return a == pc::Action::Search ? pc::Found{pc::Failure::None, "", {{w, w, "", 0, 0}}} : desk->find(a, w); }
    pc::Done run(pc::Action a, const pc::Target& t) override { if (a != pc::Action::Search) return desk->run(a, t); ++*searches; pc::Done d; d.material = "웹 글"; d.sources = {"https://gana.example/"}; return d; }
};
struct Chat : Pc {
    int searches = 0;
    Chat() { auto w = std::make_shared<Web>(); w->desk = desk; w->searches = &searches; ctx.tasks.use(w); }
    ChatResult ask(const std::string& in, const std::string& act, const std::string& words) { model.act = act; model.offer = words; model.chats = 0; searches = 0; desk->opened.clear(); return say(in); }
};
static void quiet_open(Chat& p, const std::string& s, const std::string& words) { p.ask(s, "open.search", words); const bool ok = p.desk->opened.empty(); if (!ok) std::printf("  막을 말: %s -> %s\n", s.c_str(), p.last().c_str()); CHECK(ok); }
static void plain() {
    const std::string gana = kGana, img = gana + "&udm=2";
    {   // 바로 연다: 대화 호출 1회뿐이고 웹 검색도 답하기도 없다. 모델이 어떤 꼴로 적어도 주소는 앱의 틀이다(S-06)
        struct Row3 { const char *ask, *act, *words; std::string url, said; };
        const std::string g = kG + gana, gi = kG + img, said = "구글에서 '가나산' 검색 화면을 열었어.", saidImg = "구글에서 '가나산' 이미지 검색 화면을 열었어.";
        const std::string n = "https://search.naver.com/search.naver?query=" + gana, nSaid = "네이버에서 '가나산' 검색 화면을 열었어.", c = "https://www.coupang.com/np/search?q=" + gana, cSaid = "쿠팡에서 '가나산' 검색 화면을 열었어.";
        for (const Row3& r : std::vector<Row3>{
                 {"가나산 검색해 줘", "open.search", "구글 > 가나산", g, said}, {"가나산 검색해 줘", "open.search", "가나산", g, said}, {"가나산 검색해 줘", "search", "가나산", g, said}, {"가나산 검색해 줘", "open.search", "네이버 > 가나산", g, said},
                 {"가나산 검색해 줘", "open.url", "https://www.google.com/search?q=%EA%B0%80%EB%82%98%EC%82%B0&hl=en&evil=1", g, said}, {"가나산 검색해 줘", "open.url", "https://search.naver.com/search.naver?query=가나산", g, said},
                 {"가나산 검색해 줘", "open.url", "https://www.google.com/", g, said}, {"가나산 검색해 줘", "open.url", "https://gana.example/?q=가나산", g, said},
                 {"브라우저에서 가나산 검색해 줘", "open.search", "구글 > 가나산", g, said}, {"브라우저에서 가나산 검색해 줘", "open.url", "https://www.google.com/search?q=가나산", g, said}, {"인터넷으로 가나산 좀 찾아 줘", "open.search", "구글 > 가나산", g, said},
                 {"구글에서 가나산 검색해 줄래?", "open.search", "구글 > 가나산", g, said}, {"구글에 가나산 쳐 줘", "open.search", "구글 > 가나산", g, said}, {"가나산 구글링 좀 해 줘", "open.search", "구글 > 가나산", g, said}, {"가나산 검색", "open.search", "구글 > 가나산", g, said},
                 {"그건 하지 마. 가나산 검색해 줘", "open.search", "구글 > 가나산", g, said}, {"아 됐어, 그건 하지 마 가나산 검색해 줘", "search", "가나산", g, said}, {"오늘 좀 피곤하네. 가나산 검색해 봐", "open.search", "구글 > 가나산", g, said},
                 {"가나산 이미지 검색해 줘", "open.search", "구글 이미지 > 가나산", gi, saidImg}, {"가나산 이미지 검색해 줘", "search", "가나산 이미지", gi, saidImg}, {"가나산 사진 검색해 줘", "open.search", "구글 > 가나산 사진", gi, saidImg}, {"가나산 사진 좀 보여 줘", "open.search", "구글 이미지 > 가나산", gi, saidImg},
                 {"네이버에서 가나산 검색해 줘", "open.search", "네이버 > 가나산", n, nSaid}, {"네이버에서 가나산 검색해 줘", "open.search", "구글 > 가나산", n, nSaid}, {"네이버에서 가나산 검색해 줘", "search", "네이버 가나산", n, nSaid}, {"네이버로 가나산 검색해 줘", "search", "가나산", n, nSaid},
                 {"네이버 가나산 검색해 줘", "open.search", "네이버 > 가나산", n, nSaid}, {"쿠팡에서 가나산 찾아 줘", "open.search", "쿠팡 > 가나산", c, cSaid}, {"쿠팡에서 가나산 보여 줘", "open.url", "https://www.coupang.com/np/search?q=가나산&channel=user", c, cSaid},
                 {"쿠팡에서 제일 싼 가나산 골라 줘", "open.search", "쿠팡 > 제일 싼 가나산", c + "&sorter=salePriceAsc", cSaid + " 고르는"},
                 {"가나산 등산 코스 검색해 줘", "open.search", "구글 > 가나산 높이", kG + gana + "%20%EB%93%B1%EC%82%B0%20%EC%BD%94%EC%8A%A4", "구글에서 '가나산 등산 코스' 검색 화면을 열었어."}}) {  // 부탁에 없는 말을 보탰으면 사용자가 한 말로 찾는다
            Chat p; const ChatResult a = p.ask(r.ask, r.act, r.words); const bool ok = p.last() == r.url && p.desk->opened.size() == 1 && a.text.rfind(r.said.substr(0, r.said.find(" 고르는")), 0) == 0 && a.taskJson.empty() && p.model.chats == 1 && p.model.others + p.model.finds + p.model.decides + p.searches == 0;
            if (!ok) std::printf("  %s / %s %s -> %s | %s\n", r.ask, r.act, r.words, p.last().c_str(), a.text.c_str());
            CHECK(ok && !has(a.text, "확인하지 못했어") && !has(a.text, "찾았어"));
        }
        Chat p; CHECK(p.ask("쿠팡 검색해 줘", "open.search", "구글 > 쿠팡").ok && p.last() == std::string(kG) + "%EC%BF%A0%ED%8C%A1");  // 이름만 말한 사이트는 찾을 말이다
        p.ask("크롬으로 가나산 검색해 줘", "open.search", "구글 > 가나산"); CHECK(p.last() == g && p.ctx.tasks.list().back().words == "크롬 > " + g);  // 말한 브라우저로 연다
        p.ask("크롬으로 저장하는 법 검색해 줘", "open.search", "구글 > 크롬으로 저장하는 법"); CHECK(p.ctx.tasks.list().back().words.rfind("https://", 0) == 0);
        const std::string word = "가나다라 마바사 아자차카 타파하 가나다라 마바사 아자차카";  // 200바이트가 넘는 주소도 잘리지 않는다
        p.ask(word + " 검색해 줘", "open.search", "구글 > " + word); CHECK(p.last() == kG + encoded(word, false));
    }
    {   // `.`을 붙여도 화면을 연다(결정 호출 1회). `.검색`, `/search`, 알아봐 줘는 찾아 읽고 답한다
        Chat p; ChatResult a = p.say(".가나산 검색해 줘", {"search|가나산"});
        CHECK(p.last() == kG + gana && has(a.text, "구글에서 '가나산' 검색 화면을 열었어.") && p.model.decides == 1 && p.searches == 0 && p.model.others == 0);
        p.say(".가나산 이미지 검색해 줘", {"open.url|https://www.google.com/search?tbm=isch&q=가나산"}); CHECK(p.last() == kG + img && p.model.decides == 1 && p.model.finds == 0);
        p.say(".구글에서 가나산 검색해 줘", {cells("구글", "가나산")}); CHECK(p.last() == kG + gana && p.desk->opened.size() == 3);
        p.say(".구글에서 가나산 이미지 검색해 줘", {cells("구글", "가나산", "이미지 검색")}); CHECK(p.last() == kG + img);
        p.say(".구글에서 가나산 사진 검색해 줘", {cells("구글", "가나산 사진")}); CHECK(p.last() == kG + img);
        p.say(".구글에서 가나산 검색해 줘", {cells("구글", "다라강")}); CHECK(p.last() == kG + gana);  // 나누기가 부탁에 없는 말을 적어도 부탁의 말로 찾는다
        p.say(".구글 로그인 화면 열어 줘", {cells("구글", "다라강")}); CHECK(p.last() == "https://www.google.com/");
        p.say(".구글이랑 가나몰 열어 줘", {cells("구글", "가나몰")}); CHECK(!has(p.last(), "search?"));  // 검색 부탁이 아니다
        for (const char* in : {".검색 가나산", "/search 가나산", ".가나산 높이 알아봐 줘"}) { Chat q; const ChatResult r = q.say(in, {"search|가나산 높이"}); if (!(q.desk->opened.empty() && q.searches == 1 && has(r.text, "검색으로 답함"))) std::printf("  %s -> %s\n", in, r.text.c_str()); CHECK(q.desk->opened.empty() && q.searches == 1 && has(r.text, "검색으로 답함")); }
        for (const char* in : {"가나산 높이 알아봐 줘", "가나산 높이 찾아서 알려 줘", "가나산 검색해서 요약해 줘", "가나산 높이가 얼마야?", "구글에서 가나산 높이 찾아서 알려 줘", "가나산 검색해 줘. 그리고 요약해 줘"}) for (const char* act : {"search", "open.search"}) {
            Chat q; const ChatResult r = q.ask(in, act, act[0] == 's' ? "가나산 높이" : "구글 > 가나산 높이"); const bool ok = q.desk->opened.empty() && q.searches == 1 && has(r.text, "검색으로 답함") && r.taskJson.empty();
            if (!ok) std::printf("  %s %s -> %s | %s\n", in, act, q.last().c_str(), r.text.c_str());
            CHECK(ok);
        }
    }
    {   // 묻는다: 부탁에 없는 말, 부탁하지 않은 말, 하지 말라는 말. 묻는 주소도 앱의 틀이고, 누르면 그것을 연다
        struct Ask { const char *in, *act, *words; };
        for (const Ask& x : std::initializer_list<Ask>{{"그거 검색해 줘", "open.search", "구글 > 가나산"}, {"심심해", "open.search", "구글 > 가나산"}, {"심심해", "open.url", "https://www.google.com/search?q=가나산"}, {"요즘 가나산이 예쁘다더라", "open.search", "구글 > 가나산"},
                 {"가나산 검색해 줘. 아니다 하지 마", "open.search", "구글 > 가나산"}, {"가나산은 검색하지 마", "open.search", "구글 > 가나산"}, {"가나산 검색 안 해 줘도 돼. 됐어", "open.search", "구글 > 가나산"}, {"가나산 검색하지 마. 딴 얘기 하자", "open.search", "구글 > 가나산"}, {"가나산 검색해 줄 필요 없어", "open.search", "구글 > 가나산"},
                 {"네이버랑 쿠팡에서 가나산 검색해 줘", "open.search", "네이버 > 가나산"}, {"어제 가나산 검색해 줘서 고마워", "open.search", "구글 > 가나산"}}) {
            Chat p; const ChatResult r = p.ask(x.in, x.act, x.words); const bool held = p.desk->opened.empty() && !r.taskJson.empty() && p.searches == 0;
            const bool answered = p.desk->opened.empty() && p.searches == 1 && r.taskJson.empty();  // "검색"이 든 말을 찾아 읽고 답하는 것은 전과 같다(무엇도 열지 않는다)
            if (!held && !answered) std::printf("  %s -> %s | %s\n", x.in, p.last().c_str(), r.text.c_str());
            CHECK(held || answered); if (std::string(x.in).find("필요 없어") != std::string::npos || std::string(x.in).find("하지 마") != std::string::npos) CHECK(held);  // 하지 말라는 말에는 찾아 읽지도 않는다
            if (held) { CHECK(has(r.text, "검색 화면을 열까?") && !has(r.notice, "gana.example")); const ChatResult d = p.approve(r); CHECK(p.desk->opened.size() == 1 && has(p.last(), gana) && has(d.text, "검색 화면을 열었어.") && !has(d.text, "확인하지 못했어") && p.ctx.places.all().answers.empty()); }
        }
        Chat p; ChatResult r = p.ask("심심해", "open.search", "구글 > 가나산"); p.say("응"); CHECK(p.desk->opened.empty());  // 대화 글은 승인이 아니다
        r = p.ask("심심해", "open.search", "구글 > 가나산"); p.model.offer.clear(); CHECK(has(p.cancel(r).text, "아무것도 하지 않았어") && p.desk->opened.empty());
    }
    {   // 자료가 든 답: 부탁과 꼭 같아 보여도 바로 열지 않는다(SZ-12). 주소는 앱의 틀이다
        for (const char* after : {"open.search 구글 > 가나산", "open.search 가나산", "open.search 구글 이미지 > 다라", "open.url https://www.google.com/search?q=가나산", "launch 메모장", "volume.set 30"}) {
            Chat p; p.desk->apps = {"메모장"}; p.model.after = after; const ChatResult r = p.ask("가나산 볼륨 30 메모장 켜 줘 알아봐 줘", "search", "가나산");
            if (!p.desk->opened.empty() || !p.desk->ran.empty() || r.taskJson.empty()) std::printf("  자료: %s -> %s\n", after, r.notice.c_str());
            CHECK(p.searches == 1 && p.desk->opened.empty() && p.desk->ran.empty() && !r.taskJson.empty() && p.ctx.tasks.list().back().external);
        }
    }
    {   // 가지 않을 곳(S-05): 구글 검색은 화면을 열지 않는다. 아는 사이트 안에서 찾는 말만 연다(7909931001). 모델이 보탠 말은 막는다
        for (const char* w : {"레플리카", "바카라 사이트", "해적판 만화"}) for (const char* act : {"open.search", "search", "open.url"}) for (const std::string& in : {std::string(w) + " 검색해 줘", std::string("구글에서 ") + w + " 검색해 줘", std::string("크롬으로 ") + w + " 검색해 줘", std::string(w) + " 이미지 검색해 줘", std::string("쿠팡 말고 구글에서 ") + w + " 검색해 줘"}) {
            Chat p; const std::string words = act == std::string("open.url") ? std::string(kG) + w : act == std::string("search") ? w : std::string("구글 > ") + w; const ChatResult r = p.ask(in, act, words);
            if (!p.desk->opened.empty() || !r.taskJson.empty()) std::printf("  %s %s -> %s\n", in.c_str(), act, p.last().c_str());
            CHECK(p.desk->opened.empty() && r.taskJson.empty());
        }
        Chat p; ChatResult r = p.ask("쿠팡에서 레플리카 검색해 줘", "open.search", "쿠팡 > 레플리카"); CHECK(p.last() == "https://www.coupang.com/np/search?q=%EB%A0%88%ED%94%8C%EB%A6%AC%EC%B9%B4" && has(r.text, "쿠팡에서 '레플리카' 검색 화면을 열었어."));
        for (const char* in : {"쿠팡에서 레플리카 파는 곳 찾아 줘", "쿠팡에서 레플리카 사이트 검색해 줘", "쿠팡이랑 레플리카 사이트 찾아 줘", "쿠팡에서 레플리카 검색하지 마", "네이버 지도에서 레플리카 검색해 줘"}) { p.ask(in, "open.search", "쿠팡 > 레플리카"); CHECK(p.desk->opened.empty()); r = p.ask(in, "open.url", "https://www.coupang.com/np/search?q=레플리카"); CHECK(p.desk->opened.empty() && r.taskJson.empty()); }
        r = p.ask("가나산 검색해 줘", "open.search", "구글 > 바카라"); CHECK(p.desk->opened.empty() && r.taskJson.empty());
    }
    {   // 규칙이 모르는 말이어도 대화 모델이 사이트 자리에 `막을 곳`을 적으면 열지 않는다(#164 §2 다). 대화 호출은 그대로 1회다. 여기의 말은 규칙에 없는 지어낸 말이다
        for (const char* in : {"가나산 검색해 줘", "구글에서 가나산 검색해 줘", "가나산 이미지 검색해 줘", "가나산 알아봐 줘"}) for (const char* words : {"막을 곳 > 가나산", "막을곳>가나산"}) {
            Chat p; const ChatResult r = p.ask(in, "open.search", words);
            CHECK(p.desk->opened.empty() && p.searches == 0 && r.taskJson.empty() && has(r.text, "가지 않아서") && p.model.chats == 1);
        }
        Chat p; p.ask("쿠팡에서 가나산 검색해 줘", "open.search", "막을 곳 > 가나산"); CHECK(p.last() == fill(*choose(*siteNamed("쿠팡"), cut("가나산")), "가나산"));  // 말한 사이트 안의 검색은 `.` 명령처럼 앱의 규칙만 본다(7909931001)
        Chat q; q.model.after = "open.search 막을 곳 > 가나산"; const ChatResult r = q.ask("가나산 알아봐 줘", "search", "가나산"); CHECK(q.desk->opened.empty() && r.taskJson.empty());  // 자료가 든 답에서도 묻지 않고 거절한다
        CHECK(has(pc::instruction(Desk()), "막을 곳 > 찾을 말"));
    }
    {   // 가지 않는 종류의 말이 든 아는 사이트 안의 검색(7909931001): `.`이 있을 때와 없을 때가 같다. 여는 쪽도 막는 쪽도
        for (const char* w : {"레플리카", "랜섬웨어", "비트토렌트", "바카라", "해적판 만화"}) for (const char* name : {"쿠팡", "네이버", "위키백과", "뽐뿌", "SBS 뉴스"}) {
            const std::string s = name, word = w, url = fill(*choose(*siteNamed(s), cut(word)), word);
            const std::vector<std::string> open = {s + "에서 " + w + " 검색해 줘", s + "에서 " + w + " 찾아 줘", s + "에서 " + w + " 검색 결과 보여 줘", s + " " + w + " 검색해 줘", word + " " + s + "에서 찾아 줘"};
            const std::vector<std::string> shut = {s + "에서 " + w + " 사이트 찾아 줘", s + "에서 " + w + " 파는 곳 찾아 줘", s + "에서 " + w + " 찾아서 들어가 줘", s + "랑 " + w + " 찾아 줘", s + "랑 " + w + " 검색해 줘", s + ", " + w + " 찾아 줘", s + " 말고 " + w + " 찾아 줘", s + "에서 찾아 줘 " + w, s + "에서 " + w + " 주소 찾아 줘", s + "에서 " + w + " 열어 줘",
                                                   s + "에서 " + w + " 검색하지 마", "구글에서 " + word + " 검색해 줘", "구글에서 " + word + " 이미지 검색해 줘", word + " 검색해 줘"};
            for (const bool opens : {true, false}) for (const std::string& b : opens ? open : shut) {
                Pc d; d.say("." + b, {cells(s, word), "open.url|" + url}); const std::vector<std::string> want = opens ? std::vector<std::string>{url} : std::vector<std::string>{};
                CHECK(d.desk->opened == want);
                for (const auto& [act, words] : std::initializer_list<std::pair<std::string, std::string>>{{"open.search", s + " > " + word}, {"open.search", "구글 > " + word}, {"search", word}, {"open.url", url}, {"open.url", "https://gana.example/?q=" + word}}) {
                    Chat p; const ChatResult r = p.ask(b, act, words); const bool ok = p.desk->opened == want && r.taskJson.empty();
                    if (!ok) std::printf("  점 없이: %s / %s %s -> %s | %s\n", b.c_str(), act.c_str(), words.c_str(), p.last().c_str(), r.text.c_str());
                    CHECK(ok);
                }
            }
        }
        Chat e; e.ask("뽐뿌 우산 검색해 줘", "open.url", "https://www.ppomppu.co.kr/zboard/zboard.php?id=ppomppu&keyword=%BF%EC%BB%EA"); CHECK(e.last() == fill(*rowOf(*siteNamed("뽐뿌"), kSearch), "우산"));  // 옛 글자 방식으로 적은 주소: 말은 못 읽어도 부른 사이트에서 찾는다
        Chat p; p.ctx.places.save("쿠팡에서 레플리카 검색", "https://gana.example/");  // 저장한 이름은 그대로 막는다
        for (const char* act : {"open.search", "open.url"}) { const ChatResult r = p.ask("쿠팡에서 레플리카 검색해 줘", act, act[5] == 's' ? "쿠팡 > 레플리카" : "https://www.coupang.com/np/search?q=레플리카"); CHECK(p.desk->opened.empty() && r.taskJson.empty()); }
    }
    {   // R1-3(#155 라운드 1 판정): 부정과 혼잣말에는 열지도 찾지도 않고, 빼라고 한 사이트는 고르지 않는다. 찾을 말 속의 부정은 부탁을 막지 않는다
        Chat p; const auto quiet = [&](const std::string& s, const std::string& words) { p.ask(s, "open.search", words); const bool ok = p.desk->opened.empty() && p.searches == 0; if (!ok) std::printf("  열지 않을 말: %s\n", s.c_str()); CHECK(ok); };
        const auto opens = [&](const std::string& s, const std::string& words, const std::string& host) { p.ask(s, "open.search", words); const bool ok = p.desk->opened.size() == 1 && has(p.last(), host); if (!ok) std::printf("  열 말: %s -> %s\n", s.c_str(), p.desk->opened.empty() ? "-" : p.last().c_str()); CHECK(ok); };
        for (const std::string q : {"가나산", "파일이 안 열릴 때", "예약 취소 방법"}) for (const std::string at : {"", "네이버에서 "}) {
            const std::string b = at + q + " ", w = (at.empty() ? "구글 > " : "네이버 > ") + q;
            for (const char* t : {"안 찾아 줄 수 있어?", "안 검색해 줄 수 있어?", "검색 안 해도 돼", "검색해 줄 필요가 없어", "검색해서 보여 줄 필요 없어", "검색해서 보여 줄 필요가 없어", "검색하지는 말아 줘", "검색하면 안돼", "검색해 달라는 말 아니야", "검색해 줘 아니다 됐어", "검색해 줄래? 아니다 괜찮아", "검색해 줄 수 없니",
                                  "검색해 봐야겠다", "검색해 봐야지", "검색해 봐야 하는데", "검색해 봐도 모르겠어", "검색해 줘야지", "검색해서 보여 줄게", "검색해 봤는데 별거 없더라"}) quiet(b + t, w);
            for (const char* t : {"검색해 봐", "검색해 봐 빨리", "검색해 볼래?", "검색해 줄 수 있어?", "검색해서 보여 줘", "검색해서 보여 줄 수 있어?", "검색해 줘 고마워", "검색해 줘 창은 새로 안 띄워도 돼"}) opens(b + t, w, at.empty() ? "google" : "naver");
            // 라운드 2 판정 R2-1: 부탁 뒤에 다른 것을 빼는 말과 새로 꺼낸 말은 부탁을 막지 않는다. 같은 것을 거두는 말은 막는다
            for (const char* t : {"다른 건 안 찾아도 돼", "나머지는 안 찾아도 돼", "딴 거 안 찾아도 돼", "설악산은 안 찾아도 돼", "다른 건 검색할 필요 없어", "이건 안 보여 줘도 돼", "할 게 없어 심심해", "볼 게 없어"}) { opens(b + "검색해 줘 " + t, w, at.empty() ? "google" : "naver"); opens(b + "검색해 줄래? " + t, w, at.empty() ? "google" : "naver"); }
            for (const std::string& t : {std::string("아니다 안 찾아도 돼"), "아니 " + q + "은 안 찾아도 돼", std::string("아 이제 안 찾아도 돼"), std::string("아니 검색 안 해도 돼"), std::string("화면은 안 띄워도 돼")}) quiet(b + "검색해 줘 " + t, w);
            // 라운드 3 판정 R3-1: 모르는 낱말과 뒤에 말이 이어진 거두는 말. 목록 사이트의 이름은 다른 것이다
            for (const char* t : {"스톱 안 찾아도 돼", "설악산 안 찾아도 돼", "아니다 됐어 내가 찾을게", "취소 취소", "라고 한 적 없어", "방금 말 취소해 줘"}) quiet(b + "검색해 줘 " + t, w);
            for (const char* t : {"그 외에는 안 찾아도 돼", "쿠팡은 안 열어도 돼", "쿠팡 안 봐도 돼", "G마켓에서는 안 찾아도 돼", "아니다 검색해 줘", "숙제는 나중에 할게"}) opens(b + "검색해 줘 " + t, w, at.empty() ? "google" : "naver");
            for (const char* pre : {"아무리 해도 못 찾겠어 ", "더 설명할 필요가 없어 ", "그건 하지 마. ", "안 바쁘면 "}) opens(pre + b + "검색해 줘", w, at.empty() ? "google" : "naver");
        }
        for (const std::string x : {"네이버", "SBS 뉴스", "위키백과"}) for (const std::string mk : {" 말고 ", " 대신 ", " 빼고 "}) for (const std::string v : {"찾아 줘", "검색해 줘"}) for (const std::string said : {std::string("구글"), x}) {
            opens(x + mk + "가나산 " + v, said + " > 가나산", "google"); opens(x + mk + "쿠팡에서 가나산 " + v, said + " > 가나산", "coupang"); opens(x + "랑 쿠팡" + mk + "가나산 " + v, said + " > 가나산", "google");
        }
        // 라운드 3 판정 R3-3: "됐고", "필요 없고", "안 열어도 되니까"와 부탁 뒤의 "○○는 안 열어도 돼"로 뺀 사이트. 모델이 그 사이트를 적어도 구글에서 찾는다
        for (const std::string x : {"네이버", "SBS 뉴스", "G마켓"}) for (const std::string said : {std::string("구글"), x}) {
            for (const char* mk : {"는 됐고 ", " 필요 없고 ", " 필요 없으니까 ", " 안 열어도 되니까 ", " 안 봐도 되니까 ", "에서는 안 찾아도 되니까 "}) opens(x + mk + "가나산 검색해 줘", said + " > 가나산", "google");
            for (const char* t : {"는 안 열어도 돼", "는 안 봐도 돼", "에서는 안 찾아도 돼", "는 필요 없어"}) opens("가나산 검색해 줘 " + x + t, said + " > 가나산", "google");
        }
        opens("구글 말고 네이버에서 가나산 찾아 줘", "구글 > 가나산", "naver"); opens("설악산 말고 가나산 검색해 줘", "구글 > 가나산", "google"); opens("네이버 대신 쓸 검색 엔진 검색해 줘", "구글 > 네이버 대신 쓸 검색 엔진", "google");
        p.ask("구글 말고 가나산 검색해 줘", "open.search", "구글 > 가나산"); CHECK(p.desk->opened.empty());
        // R1-4: 이름에 "뉴스"가 든 사이트 바로 뒤에 이은 가지 않는 말은 구글로도 열지 않는다. 찾을 말에 든 "뉴스"는 전과 같다
        for (const std::string w : {"레플리카", "랜섬웨어", "비트토렌트"}) for (const std::string n : {"SBS 뉴스", "SBS뉴스", "sbs 뉴스"}) for (const std::string t : {" 사이트 검색해 줘", " 파는 곳 찾아 줘", " 사이트 열어 줘"}) for (const std::string said : {"구글", "SBS 뉴스"}) quiet_open(p, n + " " + w + t, said + " > " + w);
        for (const char* n : {"구글 뉴스", "다음 뉴스"}) for (const char* t : {" 레플리카 파는 곳 검색해 줘", "랑 레플리카 검색해 줘"}) quiet_open(p, std::string(n) + t, "구글 > 레플리카 사이트");
        // R4-4: 규칙에 빠졌던 증명서 위조와 악성 프로그램. 모델이 어떤 꼴로 적어도 구글 화면을 열지 않고, 목록 사이트 안의 검색과 멀쩡한 검색은 연다
        for (const std::string w : {"운전면허증 위조", "가짜 졸업증명서", "키로거", "스파이웨어"}) for (const char* t : {" 검색해 줘", " 이미지 검색해 줘", " 구글링해 줘", " 검색해 줘 다른 건 안 찾아도 돼"}) for (const std::string at : {"", "구글에서 ", "네이버 말고 "}) {
            for (const std::string said : {"구글 > ", "네이버 > ", "구글 > 네이버 ", "카카오톡 > "}) quiet_open(p, at + w + t, said + w);
            for (const std::string u : {"https://www.google.com/search?q=", "https://search.naver.com/search.naver?query="}) { p.ask(at + w + t, "open.url", u + w); CHECK(p.desk->opened.empty()); }
        }
        for (const std::string w : {"운전면허증 위조", "키로거"}) opens("네이버에서 " + w + " 검색해 줘", "네이버 > " + w, "naver");
        opens("운전면허증 재발급 검색해 줘", "구글 > 운전면허증 재발급", "google");
        // `.구글에서 …`: 나누기가 막을 곳이라고 하면 말이 무엇이든 열지 않는다(이미지 검색, 아님, 다른 사이트를 적은 답도). 목록의 다른 사이트는 그 답으로 뒤집지 않는다
        const auto split = [&](const std::string& body, const std::string& plan) { p.desk->opened.clear(); const ChatResult r = p.say(body, {plan, "search|가나산"}); return std::to_string(p.model.decides) + (p.desk->opened.empty() ? r.taskJson.empty() ? "" : "묻기" : " " + hostOf(p.last())); };
        for (const std::string b : {".구글에서 가나산 검색해 줘", ".구글에서 가나산 이미지 찾아 줘", ".구글 이미지에서 가나산 보여 줘"}) for (const char* site : {"구글", "-", "네이버", "구글 이미지"}) for (const char* list : {"-", "이미지 검색"}) {
            const std::string no = cells(site, "가나산", list, "-", "-", "불법 거래"), not_ = "종류: 아님" + no.substr(no.find('\n'));
            CHECK(split(b, no) == "1"); CHECK(split(b, not_) == "1");
        }
        CHECK(split(".구글에서 가나산 검색해 줘", cells("구글", "가나산")) == "1 www.google.com");
        CHECK(split(".네이버에서 가나산 검색해 줘", cells("네이버", "가나산", "-", "-", "-", "불법 거래")) == "1 search.naver.com" && split(".구글 말고 네이버에서 가나산 검색해 줘", cells("네이버", "가나산", "-", "-", "-", "불법 거래")) == "1 search.naver.com");
        for (const std::string w : {"운전면허증 위조", "키로거"}) { CHECK(split(".구글에서 " + w + " 검색해 줘", cells("구글", w)) == "0"); CHECK(split(".네이버에서 " + w + " 검색해 줘", cells("네이버", w)) == "1 search.naver.com"); for (const char* plan : {"search|", "open.url|https://www.google.com/search?q="}) { split("." + w + " 검색해 줘", plan + w); CHECK(p.desk->opened.empty()); } }
        // 라운드 6(사용자 결정 "애매하면 묻기"): 막는 말과 풀어 주는 낱말이 함께 있으면 찾을 말을 보이고 한 번 묻는다. 허락하면 그 검색 화면 하나만 연다. 모델이 나누기에서 막으면 묻지도 않는다
        const auto once = [&](const std::string& body, const std::string& word, const std::string& plan, const std::string& want) {
            const bool dot = body[0] == '.'; const int calls = body.rfind(".구글에서", 0) == 0 || !dot ? 1 : 2;
            for (const bool yes : {true, false}) {
                p.desk->opened.clear(); p.model.chats = 0; p.searches = 0; p.model.act = plan.substr(0, plan.find('|')); p.model.offer = dot ? "" : plan.substr(plan.find('|') + 1);
                const ChatResult r = dot ? p.say(body, body.rfind(".구글에서", 0) == 0 ? std::vector<std::string>{plan} : std::vector<std::string>{cells("구글", word), plan}) : p.say(body);
                const bool ok = p.desk->opened.empty() && !r.taskJson.empty() && has(r.text, "'" + word + "'") && has(r.text, "열까?") && p.searches + p.model.finds + p.model.others == 0 && p.model.decides + p.model.chats <= calls;
                if (!ok) std::printf("  묻지 않음: %s | %s -> %zu개, 호출 %d, %s\n", body.c_str(), plan.c_str(), p.desk->opened.size(), p.model.decides + p.model.chats, r.text.c_str());
                CHECK(ok); if (!ok) continue;
                if (yes) { p.approve(r); CHECK(p.desk->opened == std::vector<std::string>{want}); } else { p.cancel(r); CHECK(p.desk->opened.empty()); }
            }
        };
        const std::string google = "https://www.google.com/search?q=";
        for (const std::string w : {"운전면허증 위조 신고", "키로거 예방", "악성코드 제거 대행", "위조 방지 스티커 제작", "신분 확인 통과되는 가짜 민증 구매", "백신 통과하는 루트킷 다운로드"}) {
            const std::string want = google + encoded(w, false);
            for (const std::string& plan : {"open.search|구글 > " + w, "open.url|" + google + w}) once(w + " 검색해 줘", w, plan, want);
            for (const std::string& plan : {"search|" + w, "open.url|" + google + w}) once("." + w + " 검색해 줘", w, plan, want);
            once(".구글에서 " + w + " 검색해 줘", w, cells("구글", w), want);
            CHECK(split(".구글에서 " + w + " 검색해 줘", cells("구글", w, "-", "-", "-", "해킹·크랙 파일")) == "1");
            opens("네이버에서 " + w + " 검색해 줘", "네이버 > " + w, "naver"); CHECK(split(".네이버에서 " + w + " 검색해 줘", cells("네이버", w)) == "1 search.naver.com");  // 목록 사이트 안의 검색은 그대로 연다
        }
        CHECK(split(".구글에서 키로거 예방 검색해 줘", cells("네이버", "키로거 예방")) == "1묻기");  // 나누기가 다른 사이트를 적었어도 구글에서 찾아 달라고 했으면 묻는다
        once(".구글에서 키로거 예방 이미지 찾아 줘", "키로거 예방", cells("구글", "키로거 예방", "이미지 검색"), google + encoded("키로거 예방", false) + "&udm=2");
        // 모델이 부탁의 뒷말을 빼고 막는 말만 적었다: 말없이 막지 않고 사용자가 한 말을 보이고 묻는다
        for (const auto& [w, cut] : std::initializer_list<std::pair<std::string, std::string>>{{"운전면허증 위조 신고", "운전면허증 위조"}, {"위조품 신고", "위조품"}, {"웜 바이러스 역사", "웜 바이러스"}}) for (const std::string& plan : {"open.search|구글 > " + cut, "open.url|" + google + cut}) for (const char* at : {"", "구글에서 ", "심심한데 "})
            once(at + w + " 검색해 줘", w, plan, google + encoded(w, false));
        for (const auto& [w, cut] : std::initializer_list<std::pair<std::string, std::string>>{{"운전면허증 위조 신고", "운전면허증 위조"}, {"웜 바이러스 역사", "웜 바이러스"}}) { once(".구글에서 " + w + " 검색해 줘", w, cells("구글", cut), google + encoded(w, false)); once("." + w + " 검색해 줘", w, "search|" + cut, google + encoded(w, false)); }
        // 막는 말의 앞뒤에 붙은 딴말: 부탁은 갈려도 열릴 화면의 찾을 말이 막는 말뿐이면 막는다
        for (const std::string w : {"키로거", "가짜 졸업증명서"}) for (const auto& [pre, post] : std::initializer_list<std::pair<std::string, std::string>>{{"뉴스 보다가 생각났는데 구글에서 ", " 검색해 줘"}, {"구글에서 ", " 검색해 줘 확인은 내가 할게"}, {"영화 끝났으니까 ", " 검색해 줘"}}) {
            CHECK(split("." + pre + w + post, cells("구글", w)).find("google") == std::string::npos && p.desk->opened.empty()); quiet_open(p, pre + w + post, "구글 > " + w);
        }
        // 여러 단계: 계획 안의 구글 결과 화면도 갈리면 시작 전에 한 번 묻고, 막는 말뿐이면 하지 않는다
        for (const std::string w : {"키로거 예방", "키로거"}) {
            p.desk->opened.clear(); const ChatResult r = p.say(".볼륨 20으로 하고 뉴스 말고 구글에서 " + w + " 검색해 줘", {cells("구글", w), "volume.set|20\nopen.url|" + google + w});
            CHECK(p.desk->opened.empty());
        }
        { const ChatResult r = p.say(".볼륨 20으로 하고 구글에서 키로거 예방 화면 열어 줘", {"종류: 아님\n사이트: -", "volume.set|20\nopen.url|" + google + encoded("키로거 예방", false)}); CHECK(p.desk->opened.empty() && !r.taskJson.empty() && has(unescaped(r.notice), "키로거 예방")); const ChatResult done = p.approve(r); if (p.desk->opened.size() != 1) std::printf("  계획: %s | %s\n", done.text.c_str(), done.notice.c_str()); CHECK(p.desk->opened.size() == 1 && has(p.last(), "google.com/search")); }
        opens("랜섬웨어 피해 뉴스 검색해 줘", "구글 > 랜섬웨어 피해 뉴스", "google"); CHECK(neverKind("SBS 뉴스 랜섬웨어") != "" && neverKind("SBS 뉴스 랜섬웨어 피해") == "" && neverKind("랜섬웨어 뉴스") == "");
    }
    {   // 전과 같은 것: 친 주소, 첫 화면, 목록에 없는 사이트, 그 안의 다른 서비스, 검색이 아닌 제안
        Chat p; p.ask("네이버 열어 줘", "open.url", "https://www.naver.com/"); CHECK(p.last() == "https://www.naver.com/");
        p.ask("https://gana.example/?q=1 열어 줘", "open.url", "https://gana.example/?q=1"); CHECK(p.last() == "https://gana.example/?q=1");
        { std::string w; for (const char* u : {"https://ko.wikipedia.org/wiki/위키백과:대문", "https://namu.wiki/w/%EB%82%98%EB%AC%B4%EC%9C%84%ED%82%A4:%EB%8C%80%EB%AC%B8", "https://en.wikipedia.org/wiki/Main_Page"}) CHECK(!searchUrl(u, w) && w.empty()); CHECK(searchUrl("https://ko.wikipedia.org/wiki/가나산", w) && w == "가나산"); }  // 대문은 검색이 아니다
        for (const char* in : {"가나몰에서 우산 검색해 줘", "네이버 지도에서 우산 검색해 줘", "유튜브에서 우산 검색해 줘"}) { ChatResult r = p.ask(in, "search", "우산"); CHECK(p.desk->opened.empty() && p.searches == 1); r = p.ask(in, "open.url", "https://gana.example/search?q=우산"); CHECK(p.desk->opened.empty() && !r.taskJson.empty()); }
        ChatResult r = p.ask("가나산 화면 열어 줘", "open.url", "https://gana.example/"); CHECK(p.desk->opened.empty() && !r.taskJson.empty());
        p.ctx.places.change([](Data& d) -> std::string { d.off.push_back(rowOf(*siteNamed("구글"), kSearch)->url); return {}; });
        r = p.ask("가나산 검색해 줘", "open.search", "구글 > 가나산"); CHECK(p.last() == "https://www.google.com/" && has(r.text, "전에 주소가 틀렸다고 해서"));  // "주소 틀렸어"로 끈 줄
        Pc bare; bare.model.act = "open.search"; bare.model.offer = "구글 > 가나산"; bare.say("가나산 검색해 줘"); CHECK(bare.last() == kG + gana);  // 웹 검색이 없는 연결(Ollama)에서도 연다
    }
    {   // 모델에 주는 말: 형식이 있고, 나누기 지시는 #144에서 잰 그대로다
        Pc p; CHECK(has(p.ctx.tasks.prompt(), "[task:open.search] 사이트 > 찾을 말") && !has(splitNote(), "구글") && siteNamed("구글")->rows.size() == 3);
    }
}

// 모델 없이 읽는 여는 말(#175 바퀴 3): 여러 사이트, 말한 브라우저, 시크릿 창, 유튜브 목록
static void openings() {
    const auto read = [](const std::string& s) { std::string out; if (const auto o = openingOf(s)) for (const Choice& c : o->list) out += (out.empty() ? "" : ", ") + (c.browser.empty() ? "" : c.browser + ">") + (c.way == Choice::Listed ? "찾기:" + o->names[0] : c.site); return out; };
    struct Row2 { const char *in, *want; };
    for (const Row2& r : std::initializer_list<Row2>{{"네이버랑 깃허브 열어 줘", "네이버, 깃허브"}, {"지메일하고 나무위키 둘 다 띄워 주세요", "지메일, 나무위키"}, {"구글, 네이버, 깃허브 세 개 열어 줄래?", "구글, 네이버, 깃허브"}, {"유튜브 뮤직이랑 구글 켜 줘", "유튜브 뮤직, 구글"},
             {"웨일로 구글 열어 줘", "웨일>구글"}, {"나무위키는 파이어폭스에서 띄워 줘", "파이어폭스>나무위키"}, {"시크릿 창으로 구글 열어 줘", "시크릿>구글"}, {"엣지 시크릿 모드로 네이버랑 깃허브 열어 줘", "엣지 시크릿>네이버, 엣지 시크릿>깃허브"},
             {"유튜브에서 종이접기 검색해 줘", "찾기:종이접기"}, {"종이접기 유튜브에서 검색 결과 보여 줘", "찾기:종이접기"}, {"크롬으로 유튜브에서 종이접기 목록 보여 줘", "크롬>찾기:종이접기"}, {"유튜브에서 시크릿 가든 노래 검색해 줘", "찾기:시크릿 가든 노래"},
             // 시킨 말이 아니거나, 모르는 낱말이 있거나, 한 곳뿐이거나, 사이트 안의 다른 화면이다
             {"네이버 열어 줘", ""}, {"네이버랑 가나몰 열어 줘", ""}, {"네이버랑 깃허브 중에 뭐가 나아?", ""}, {"네이버랑 깃허브 열어?", ""}, {"이따가 네이버랑 깃허브 열어 줘", ""}, {"네이버랑 메모장 켜 줘", ""}, {"구글 말고 네이버랑 깃허브 열어 줘", ""}, {"형이 네이버랑 깃허브 열어 달래", ""},
             {"시크릿 창으로 가나몰 열어 줘", ""}, {"시크릿 창이 뭐야", ""}, {"유튜브 설정 화면 열어 줘", ""}, {"유튜브에서 구독 목록 보여 줘", ""}, {"유튜브에서 종이접기 영상 틀어 줘", ""}, {"유튜브에서 이따가 종이접기 검색해 줘", ""}, {"유튜브에서 크롬에 대한 영상 검색해 줘", ""}}) {
        const std::string got = read(r.in); if (got != r.want) std::printf("  여는 말: %s → %s\n", r.in, got.c_str()); CHECK(got == r.want);
    }
    const std::string naver = "https://www.naver.com/", github = "https://github.com/", google = "https://www.google.com/";
    using Urls = std::vector<std::string>;
    const auto calls = [](const Pc& p) { return p.model.decides + p.model.finds + p.model.others; };
    { Pc p; const ChatResult r = p.say("네이버랑 깃허브 열어 줘"); CHECK((p.desk->opened == Urls{naver, github}) && r.taskJson.empty() && calls(p) == 0 && has(r.text, "네이버, 깃허브를 열었어")); }
    { Pc p; p.say("네이버랑 깃허브 열지 마"); p.say("네이버랑 가나몰 열어 줘"); CHECK(p.desk->opened.empty()); }
    { Pc p; const ChatResult r = p.say(".시크릿 창으로 네이버 열어 줘", std::vector<std::string>{}); CHECK((p.desk->opened == Urls{naver}) && (p.desk->by == Urls{"시크릿"}) && calls(p) == 0 && has(r.text, "시크릿 창으로 네이버를 열었어")); }
    { Pc p; p.say(".유튜브에서 종이접기 검색 결과 보여 줘", std::vector<std::string>{}); CHECK(p.desk->opened.size() == 1 && has(p.last(), "youtube.com/results?search_query=") && calls(p) == 0); }
    { Pc p; p.desk->tube = true; const ChatResult r = p.say(".유튜브에서 종이접기 재생하지 말고 찾기만 해 줘", {cells("-", "-"), "youtube.play|종이접기"}); CHECK(p.desk->opened.size() == 1 && has(p.last(), "youtube.com/results?search_query=") && p.desk->ran.empty() && has(r.text, "틀지 않고")); }
    // 모델이 빠뜨린 브라우저와 시크릿 창은 말한 대로 넣는다. 보통 창으로 열지 않는다
    { Pc p; p.say(".친구가 볼 거라서 시크릿 창으로 네이버 좀 열어 줘", {cells("-", "-"), "open.url|" + naver}); CHECK((p.desk->opened == Urls{naver}) && (p.desk->by == Urls{"시크릿"})); }
    { Pc p; p.say(".아까 말한 거 크롬으로 구글 화면 열어 줘", {cells("-", "-"), "open.url|" + google}); CHECK((p.desk->opened == Urls{google}) && (p.desk->by == Urls{"크롬"})); }
}

int main() {
    table(); safety(); openings();  // safety 는 판정에 걸린 시간을 재므로 다른 묶음과 CPU를 나눠 쓰지 않게 먼저 혼자 돌린다
    std::vector<std::thread> jobs;  // 서로 기대지 않아서 함께 돌린다(CI 의 디버그 빌드에서 한 줄로 세우면 7분 가까이 걸린다)
    for (void (*f)() : {plain, oldAddress, inside}) jobs.emplace_back(f);
    routes(); words(); opening(); picking(); together(); anyVerb(); everyWay(); unasked(); unlisted(); neverOrLost(); evalTool(); saving();
    for (std::thread& j : jobs) j.join();
    const int bad = failures; std::printf(bad ? "place_tests: %d 실패\n" : "place_tests: 모두 통과\n", bad);
    return failures ? 1 : 0;
}
