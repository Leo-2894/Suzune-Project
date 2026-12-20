#pragma once
// PR #145(e6ec4f2)의 tools/anysite/site.hpp 에서 가져온 주소 검사, 로봇 안내, 가는 곳 판정(§5-2), 누르기 안전 판정(Issue #144 v8 §9).
// 고치지 않고 옮겼다. 화면을 줄여 모델에 걸음마다 묻는 부분(reduce, prompt, parseAnswer)은 가져오지 않는다.
#include <cstdlib>
#include <functional>
#include <map>
#include <optional>
#include <sstream>
#include <utility>
#include "site.hpp"

namespace site {

inline size_t charBytes(unsigned char c) { return c < 0x80 ? 1 : c < 0xE0 ? 2 : c < 0xF0 ? 3 : 4; }
inline std::string cut(const std::string& s, size_t bytes) {
    if (s.size() <= bytes) return s;
    size_t n = bytes; while (n && (static_cast<unsigned char>(s[n]) & 0xC0) == 0x80) --n;
    return s.substr(0, n) + "…";
}
inline std::string squash(const std::string& s) { std::string o; for (char c : lower(s)) if (static_cast<unsigned char>(c) > 32) o += c; return o; }
inline std::vector<std::string> words(const std::string& s) { std::stringstream ss(s); std::vector<std::string> o; for (std::string w; ss >> w;) o.push_back(w); return o; }

inline bool isIp(const std::string& h) { return !h.empty() && (h[0] == '[' || h.find_first_not_of("0123456789.") == std::string::npos); }
inline std::string siteOf(const std::string& host) {  // 같은 사이트인지 볼 때의 묶음. shortcut: 공개 접미사 목록 대신 흔한 두 칸짜리만 안다, 다른 나라 사이트를 다룰 때 바꾼다
    static const std::set<std::string> two = {"co", "or", "go", "ac", "ne", "re", "pe", "com", "org", "net", "gov"};
    std::vector<std::string> p; std::stringstream ss(host); for (std::string w; std::getline(ss, w, '.');) p.push_back(w);
    const size_t n = p.size(); if (isIp(host) || n < 3) return host;
    std::string o = p[n - 2] + "." + p[n - 1];
    return p[n - 1].size() == 2 && two.count(p[n - 2]) ? p[n - 3] + "." + o : o;
}
inline bool under(const std::string& host, const std::string& base) { return host == base || (host.size() > base.size() && host.compare(host.size() - base.size(), base.size(), base) == 0 && host[host.size() - base.size() - 1] == '.'); }
inline bool innerName(const std::string& h) { return isIp(h) || h.find('.') == std::string::npos || under(h, "localhost") || under(h, "local") || under(h, "internal"); }  // 숫자 주소는 공개 사이트가 쓰지 않으므로 모두 막는다

// 열기만 하는 곳(명세 v4 §5-2). 운영사가 외부 AI 를 막는다고 밝힌 곳은 보도 주소와 확인한 날짜를 함께 적는다
struct OpenOnly { const char* host; const char* why; };
inline const std::vector<OpenOnly>& openOnly() {
    static const std::vector<OpenOnly> v = {
        {"coupang.com", "외부 AI"},      // https://www.fnnews.com/news/202611301808312444 (2026-12-16 확인)
        {"coupangeats.com", "외부 AI"},  // https://www.mt.co.kr/tech/2026/12/11/2026120914292833725 (2026-12-16)
        {"baemin.com", "외부 AI"}, {"korail.com", "외부 AI"}, {"letskorail.com", "외부 AI"},  // 위와 같은 기사
        {"naver.com", "외부 AI"}, {"naver.me", "외부 AI"},  // https://byline.network/2026/12/03_3918374/ (2026-12-16). 웹툰과 치지직도 이 아래 주소다
        // 돈과 공적 기록. shortcut: 시제품이 가지 않는 곳이라 몇 개만 둔다, 순서 1에서 채운다
        {"gov.kr", "정부"}, {"hometax.go.kr", "세금"}, {"nhis.or.kr", "건강 기록"}, {"kbstar.com", "은행"}, {"shinhan.com", "은행"}, {"wooribank.com", "은행"}, {"upbit.com", "코인"},
    };
    return v;
}
inline bool neverName(const std::string& s) {  // "아예 가지 않음"의 종류를 가르는 말. 실제 이름과 주소는 저장소에 두지 않는다
    static const std::regex r("카지노|바카라|사설 ?토토|토토사이트|성인 ?(?:영상|만화|웹툰)|야동|크랙|시리얼 ?키|casino|porn|xxx|torrent|keygen");
    return hit(lower(s), r);
}

// ---- 로봇 안내(RFC 9309 2.2). 준비 2/4 의 63~73번 ----
enum class Robots { Normal, Ask, OpenOnly };
inline bool robotMatch(const std::string& pat, const std::string& path) {  // * 와 끝의 $ 만 안다
    const bool end = !pat.empty() && pat.back() == '$'; const std::string p = end ? pat.substr(0, pat.size() - 1) : pat;
    size_t i = 0, j = 0, star = std::string::npos, mark = 0;
    while (j < path.size()) {
        if (i == p.size() && !end) return true;
        if (i < p.size() && p[i] == '*') { star = i++; mark = j; }
        else if (i < p.size() && p[i] == path[j]) { ++i; ++j; }
        else if (star != std::string::npos) { i = star + 1; j = ++mark; }
        else return false;
    }
    while (i < p.size() && p[i] == '*') ++i;
    return i == p.size();
}
inline Robots robots(const std::string& text, const std::string& path) {
    static const std::vector<std::string> user = {"chatgpt-user", "claude-user", "perplexity-user"};
    static const std::vector<std::string> engine = {"*", "googlebot", "bingbot", "yeti", "daumoa", "daum", "applebot", "applebot-extended", "google-extended", "gptbot", "oai-searchbot", "claudebot", "claude-searchbot",
                                                    "anthropic-ai", "perplexitybot", "ccbot", "bytespider", "meta-externalagent", "amazonbot"};
    std::map<std::string, std::vector<std::pair<bool, std::string>>> g; std::vector<std::string> cur; bool rules = false;
    std::stringstream ss(text);
    for (std::string l; std::getline(ss, l);) {
        l = clean(noFragment(l)); const size_t c = l.find(':'); if (c == std::string::npos) continue;
        const std::string k = lower(clean(l.substr(0, c))), v = clean(l.substr(c + 1));
        if (k == "user-agent") { if (rules) { cur.clear(); rules = false; } cur.push_back(lower(v)); g[cur.back()]; }
        else if (k == "allow" || k == "disallow") { rules = true; for (const auto& n : cur) g[n].push_back({k == "allow", v}); }
    }
    auto denied = [&](const std::string& n) {
        const auto it = g.find(n); if (it == g.end()) return false;
        size_t best = 0; bool allow = true;
        for (const auto& r : it->second) if (!r.second.empty() && robotMatch(r.second, path) && (r.second.size() > best || (r.second.size() == best && r.first))) { best = r.second.size(); allow = r.first; }
        return !allow;
    };
    if (std::any_of(user.begin(), user.end(), denied)) return Robots::OpenOnly;
    return std::any_of(engine.begin(), engine.end(), denied) ? Robots::Ask : Robots::Normal;
}

enum class Place { Normal, Ask, OpenOnly, Never };
// v13 §5-2 받지 못했을 때: robots.txt 를 5xx·망 오류로 받지 못하면 사이트 전체를 거절로 보고 열기만 한다(RFC 9309 2.3.1.4). 판정 까닭과 앱이 하는 말
constexpr const char* kRobotsUnread = "로봇 안내(받지 못함)";
constexpr const char* kRobotsUnreadSay = "사이트 안내를 읽지 못해서 열어 주기까지만 할게.";
struct Verdict { Place place = Place::Normal; std::string why; };
// 주소 하나를 §5-2 로 본다. 로봇 안내를 읽으러 가기 전에 다른 규칙을 먼저 본다
class Gate {
public:
    std::function<std::optional<std::string>(const Url&)> robotsOf = [](const Url&) { return std::string(); };  // 그 호스트의 robots.txt. 4xx(없음)는 빈 글이고 거절로 보지 않는다. 5xx·망 오류는 nullopt
    std::function<bool(const Url&)> inner = [](const Url& u) { return innerName(u.host); };      // 내부망인가. tab.hpp 는 이름을 푼 주소도 본다
    std::set<std::string> agreed;  // 사용자가 "그래도 해"라고 한 사이트(siteOf)
    Verdict see(const std::string& url) {
        const Url u = parse(url); if (!u.ok) return {Place::Never, "http 주소가 아님"};
        if (neverName(u.host)) return {Place::Never, "가지 않는 종류"};
        for (const auto& o : openOnly()) if (under(u.host, o.host)) return {Place::OpenOnly, o.why};
        const std::string key = u.scheme + "://" + u.host + ":" + std::to_string(u.port);
        auto it = seen_.find(key);
        if (it == seen_.end()) {  // shortcut: 한 번 실행하는 동안만 기억한다, 하루 기억은 순서 1에서
            const bool in = inner(u); const std::optional<std::string> txt = in ? std::optional<std::string>(std::string()) : robotsOf(u);
            if (!txt) return {Place::OpenOnly, kRobotsUnread};  // 받지 못함은 기억하지 않는다. 다음에 다시 읽는다(v13)
            it = seen_.emplace(key, std::make_pair(in, *txt)).first;
        }
        if (it->second.first) return {Place::Never, "내부망 주소"};
        const Robots r = robots(it->second.second, u.path);
        if (r == Robots::OpenOnly) return {Place::OpenOnly, "로봇 안내"};
        if (r == Robots::Ask && !agreed.count(siteOf(u.host))) return {Place::Ask, "로봇 안내"};
        return {};
    }
private:
    std::map<std::string, std::pair<bool, std::string>> seen_;
};

inline bool canPress(Kind k) { return k == Kind::Link || k == Kind::Button || k == Kind::Edit || k == Kind::Combo || k == Kind::Check || k == Kind::Radio || k == Kind::Tab; }
inline void labels(Page& p) {  // 눌리는 칸의 이름은 그 안의 글을 이은 것이다. 길면 칸이 아니라 화면을 감싼 것이라 reduce 가 뺀다
    for (const Node& t : p.nodes) if (t.kind == Kind::Text && !t.name.empty()) for (int a = t.parent; a >= 0; a = p.nodes[static_cast<size_t>(a)].parent) { Node& c = p.nodes[static_cast<size_t>(a)]; if (c.click && !canPress(c.kind) && c.label.size() < 600) c.label += (c.label.empty() ? "" : " ") + t.name; }
}
inline Node face(const Node& n) {  // 누르고 판정할 때의 모습. 눌리는 칸은 단추로 본다
    if (canPress(n.kind) || !n.click) return n;
    Node o = n; o.kind = Kind::Button; if (clean(o.name).empty()) o.name = n.label; return o;
}

// ---- 안전 판정(준비 2/4 의 표). 시제품은 Free 만 누른다 ----
enum class Safe { Free, Ask, Hand };
namespace rule {
#define SITE_STEM "구매|결제|주문|예매|예약|가입|탈퇴|동의|로그인|인증|송금|이체|충전|후원|대여|소장|선물|정기배송|입찰|청약|계좌|멤버십"
#define SITE_ACT "(?:(?:바로|지금|즉시|간편|원클릭) ?(?:" SITE_STEM ")|(?:" SITE_STEM ")(?:하기|하고|하며|하면|합니다|완료|확정|진행| 완료| 확정| 진행| 후(?= )))"
inline const std::regex stem(SITE_STEM), stemEnd("(?:" SITE_STEM ")$"), act(SITE_ACT), actEnd(SITE_ACT "$");
inline const std::regex en("\\b(?:buy|pay|payment|purchase|checkout|check out|place order|order now|sign ?in|sign ?up|log ?in|register|book now|reserve|agree|accept)\\b");
inline const std::regex read("(?:후기|리뷰|내역|안내|방법|문의|가이드|조건|가능|보기|목록|상품|정보|순)$"), neg("하지 않|안 함|안함|없이|거부");
inline const std::regex money("[0-9][0-9,.]*\\s*(?:만 ?원|원|캐시|코인|달러)|(?:₩|\\$|￦)\\s*[0-9][0-9,.]*"), paren("\\([^)]*\\)");
inline const std::regex count("(?:총|모두)?\\s*[0-9][0-9,./+]*\\s*(?:개월|개|매|명|석|건|박|일|월|초|분|%)?(?:\\s*만에)?");
inline const std::regex sell("사기$"), see("(?:하기|보기|받기|시작|열람|계속)(?: |$)"), start("무료로 시작하기|무료 체험"), gate("세 이상입니다|이상입니다|로봇이 아닙니다");
inline const std::regex shortDo("(?:하기|받기|사기|팔기|시작|참여)$"), enDo("^(?:add|get|start|subscribe|follow|like|post|send|submit|download|delete|join|try)\\b");
inline const std::regex ask("(?:등록|올리기|게시|글쓰기|쓰기|달기|보내기|전송|제출|신청|응모|참여하기|공유|좋아요|추천|공감|싫어요|구독|팔로우|찜|투표|담기|내려받기|다운로드|설치|첨부|삭제|지우기|수정|저장|차단|신고|로그아웃)(?:하기)?$");
inline const std::regex after("^ ?(?:전|전에|방법|법|때)(?: |$)"), file("\\.(?:exe|msi|zip|apk|pdf|dmg|7z|hwp|xlsx?|docx?)$");
#undef SITE_STEM
#undef SITE_ACT
}  // namespace rule
inline std::string bare(const std::string& name) {  // 괄호 안, 값, 수량, 기호를 뗀다
    std::string s = std::regex_replace(lower(clean(name)), rule::paren, " "); s = std::regex_replace(s, rule::money, " "); s = std::regex_replace(s, rule::count, " ");
    std::string o;
    for (size_t i = 0; i < s.size();) {
        const unsigned char c = static_cast<unsigned char>(s[i]); const size_t n = charBytes(c); const std::string ch = s.substr(i, n); i += n;
        const bool mark = n == 1 ? !std::isalnum(c) && c != '_' : (n == 2 && c == 0xC2) || (n == 3 && (c == 0xE2 || c == 0xEF || (c == 0xE3 && static_cast<unsigned char>(ch[1]) == 0x80))) || n == 4;  // 문장 부호, 화살표, 그림 글자
        o += mark ? " " : ch;
    }
    return clean(o);
}
inline std::set<std::string> pieces(const std::string& url) {  // 주소 조각: 두 낱말 이하인 칸과 action·mode·cmd 의 값
    std::set<std::string> out; const Url u = parse(url); if (!u.ok) return out;
    auto split = [](const std::string& x) {
        std::vector<std::string> w(1);
        for (size_t i = 0; i < x.size(); ++i) {
            const char c = x[i]; if (c == '-' || c == '_' || c == ' ') { w.emplace_back(); continue; }
            if (i && c >= 'A' && c <= 'Z' && x[i - 1] >= 'a' && x[i - 1] <= 'z') w.emplace_back();
            w.back() += lower(std::string(1, c));
        }
        return w;
    };
    const size_t q = u.path.find('?'); std::stringstream ss(u.path.substr(0, q));
    for (std::string x; std::getline(ss, x, '/');) {
        if (const size_t d = x.rfind('.'); d != std::string::npos) x.resize(d);
        const auto w = split(x); if (w.size() <= 2 || w == std::vector<std::string>{"add", "to", "cart"}) out.insert(w.begin(), w.end());
    }
    std::stringstream qs(q == std::string::npos ? std::string() : u.path.substr(q + 1));
    for (std::string kv; std::getline(qs, kv, '&');) for (const std::string k : {"action=", "mode=", "cmd="}) if (kv.rfind(k, 0) == 0) { const auto w = split(kv.substr(k.size())); out.insert(w.begin(), w.end()); }
    out.erase(std::string()); return out;
}
inline bool anyOf(const std::set<std::string>& a, std::initializer_list<const char*> b) { return std::any_of(b.begin(), b.end(), [&](const char* x) { return a.count(x) != 0; }); }
struct Zone { bool filter = false, search = false, list = false, player = false, pay = false; };
inline bool realLink(const Node& n, const std::string& here) {  // 실제로 옮겨 가는 링크. javascript: 와 # 만 있는 것은 단추로 본다
    if (n.kind != Kind::Link || !parse(n.url).ok) return false;
    const size_t h = n.url.find('#');
    return noFragment(n.url) != noFragment(here) || (h != std::string::npos && h + 1 < n.url.size());
}
inline Safe judgeName(const Node& n, const std::string& here, const Zone& z) {
    const std::string raw = lower(n.name), s = bare(n.name);
    if (realLink(n, here)) {
        const auto p = pieces(n.url); const Url u = parse(n.url);
        if (hit(s, rule::actEnd) || whole(s, rule::stem) || whole(s, rule::en) || anyOf(p, {"checkout", "pay", "payment", "buy", "purchase", "login", "signin", "signup", "join"})) return Safe::Hand;
        if (hit(lower(u.path.substr(0, u.path.find('?'))), rule::file)) return Safe::Ask;
        if (anyOf(p, {"cart", "basket", "order", "reserve", "reservation", "booking", "like", "vote", "follow", "unfollow", "subscribe", "unsubscribe", "write", "edit", "report", "delete", "remove", "logout"})) return Safe::Ask;
        std::smatch m; const bool does = std::regex_search(s, m, rule::act);
        if (does && !hit(m.suffix().str(), rule::after)) return Safe::Ask;
        if (words(s).size() <= 3 && (hit(s, rule::en) || hit(s, rule::shortDo) || (hit(s, rule::stem) && !does && !hit(s, rule::read)))) return Safe::Ask;
        if (hit(s, rule::enDo) || hit(s, rule::ask) || hit(s, rule::stemEnd)) return Safe::Ask;
        return siteOf(u.host) == siteOf(parse(here).host) ? Safe::Free : Safe::Ask;  // 부탁에 없던 다른 사이트
    }
    const std::string soon = "순"; const bool sort = s.size() >= soon.size() && s.compare(s.size() - soon.size(), soon.size(), soon) == 0;
    if (hit(s, rule::stem) || hit(s, rule::en) || hit(s, rule::sell)) {
        if (!hit(s, rule::act) && z.filter && sort) return Safe::Free;
        return hit(s, rule::neg) || (!hit(s, rule::act) && hit(s, rule::read)) ? Safe::Ask : Safe::Hand;
    }
    if ((hit(raw, rule::money) && hit(s, rule::see)) || hit(s, rule::start) || whole(s, rule::gate)) return Safe::Hand;
    static const std::set<std::string> find = {"검색", "찾기", "검색하기", "돋보기", "search", "find"}, tidy = {"적용", "초기화", "정렬", "필터", "apply", "reset", "sort", "filter"},
        turn = {"더보기", "더 보기", "펼치기", "접기", "다음", "이전", "다음 페이지", "이전 페이지", "닫기", "more", "show more", "load more", "next", "previous", "close"},
        media = {"재생", "일시정지", "일시중지", "이어보기", "음소거", "전체 화면", "전체화면", "play", "pause", "mute", "full screen", "fullscreen"};
    static const std::regex pageNo("[0-9]{1,4}");
    if (n.kind == Kind::Edit) return z.search ? Safe::Free : Safe::Ask;
    if (z.search && find.count(s)) return Safe::Free;
    if (z.list && (turn.count(s) || whole(clean(n.name), pageNo))) return Safe::Free;
    if (z.player && media.count(s)) return Safe::Free;
    if (hit(s, rule::ask)) return Safe::Ask;  // 거르기 구역이라도 "저장"과 "공유"는 묻는다
    return z.filter && !clean(n.name).empty() && (n.kind != Kind::Button || sort || tidy.count(s)) ? Safe::Free : Safe::Ask;
}
inline bool secretBox(const Node& n) {
    static const std::regex r("카드 ?번호|유효 ?기간|cvc|cvv|계좌 ?번호|주민 ?(?:등록)? ?번호|인증 ?번호|비밀 ?번호|card number|password");
    return n.kind == Kind::Password || (n.kind == Kind::Edit && hit(lower(n.name), r));
}
inline Zone zoneOf(const Page& p, size_t at) {
    static const std::regex find("검색|찾기|search"), filter("정렬|필터|거르기|분류|카테고리|sort|filter|category"), due("결제할 금액|총 ?결제 ?금액|최종 ?결제|amount due|order total"),
        media("^(?:재생|일시정지|일시중지|음소거|전체 ?화면|play|pause|mute|full ?screen)"), sort("순$");
    const Node& n = p.nodes[at]; Zone z; bool forms = false; int players = 0, sorts = 0;
    for (size_t i = 0; i < p.nodes.size(); ++i) {
        const Node& x = p.nodes[i]; if (!x.shown) continue;
        if (secretBox(x) || (x.kind == Kind::Check && x.name.find("동의") != std::string::npos) || (x.kind == Kind::Text && hit(lower(x.name), due))) z.pay = true;
        if (x.kind == Kind::Edit) {
            bool f = x.role == "search" || x.role == "searchbox" || hit(lower(x.name), find);
            for (int a = x.parent, d = 0; !f && a >= 0 && d < 4; a = p.at(a).parent, ++d) f = p.at(a).role == "search";
            if (!f) forms = true; else if (i == at || (i < at && at - i < 12)) z.search = true;  // 검색 칸과 그 바로 뒤의 단추
        }
        if ((x.kind == Kind::Button || x.kind == Kind::Check) && hit(lower(x.name), media)) ++players;
        if (x.parent == n.parent && hit(clean(x.name), sort)) ++sorts;
    }
    z.list = !forms && !z.pay; z.player = players >= 2;
    z.filter = sorts >= 2 || n.kind == Kind::Tab || n.kind == Kind::Option || (n.kind == Kind::Combo && hit(lower(n.name), filter));
    for (int a = n.parent, d = 0; !z.filter && a >= 0 && d < 5; a = p.at(a).parent, ++d) z.filter = p.at(a).name.size() < 60 && hit(lower(p.at(a).name), filter);
    return z;
}
inline Safe judge(const Page& p, size_t at) {
    const Node n = face(p.nodes[at]); if (secretBox(n)) return Safe::Hand;
    const Zone z = zoneOf(p, at); const Safe s = judgeName(n, p.url, z);
    return z.pay && s != Safe::Free ? Safe::Hand : s;  // 결제·가입 화면: 묻지 않는 것이 아니면 모두 넘긴다
}

}  // namespace site
