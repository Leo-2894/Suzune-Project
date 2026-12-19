#pragma once
// 조사 문서 시제품 v2(Issue #142 4-0)의 웹 페이지 직접 읽기(명세 §4-4 "페이지 읽기 규칙", §5 "웹 페이지 직접 읽기").
// - 이번 검색 결과의 주소만 읽는다(pickUrls). 페이지의 링크는 따라가지 않는다. http·https 만.
// - 주소마다, 넘겨주기(redirect)마다 호스트를 풀어 내부 주소면 연결하기 전에 막는다. 넘겨주기는 3번까지.
// - 쿠키·로그인·저장된 비밀번호를 쓰지 않는다: 요청마다 새 WinHTTP 세션(WinHttpTransport)이라 받은 쿠키가 다음 요청에 실리지 않고, 인증 정보를 넣지 않는다. GET 만 하고 아무것도 보내지 않는다.
// - 페이지 하나 10초(넘겨주기·robots.txt 포함), 받는 크기 2MB. 4-4 전체 마감(3분)도 넘기지 않는다. 시간은 WinHttpTransport 의 감시 스레드가 지킨다.
// - robots.txt 가 모든 프로그램이나 스즈네(suzune)를 막으면 읽지 않는다. 로그인·로봇 확인 페이지는 넘기지 않는다.
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <winhttp.h>
#include <chrono>
#include <cstdint>
#include <functional>
#include <map>
#include <mutex>
#include <thread>
#include "../../src/chatgpt.hpp"
#include "../../src/docs.hpp"
#include "../../src/winhttp.hpp"
#include "research.hpp"

namespace web {
using Clock = std::chrono::steady_clock;

// ---- 내부 주소: 내 PC, 공유기, 사설망, 링크 로컬. OpenJarvis security/ssrf.py 의 목록과 같고, IPv6 안에 든 IPv4 는 그 IPv4 로 본다 ----
inline bool internalV4(uint32_t a) {
    struct N { uint32_t net; int bits; };
    static const N nets[] = {{0x00000000u, 8}, {0x0A000000u, 8}, {0x64400000u, 10}, {0x7F000000u, 8}, {0xA9FE0000u, 16}, {0xAC100000u, 12},
        {0xC0000000u, 24}, {0xC0A80000u, 16}, {0xC6120000u, 15}, {0xE0000000u, 4}, {0xF0000000u, 4}};
    if (a == 0xC0000009u || a == 0xC000000Au) return false;  // IANA 가 공개로 둔 192.0.0.9, 192.0.0.10
    for (const N& n : nets) if ((a & (0xFFFFFFFFu << (32 - n.bits))) == n.net) return true;
    return false;
}
// 모르는 꼴은 내부로 본다(막는다)
inline bool internalIp(const std::string& ip) {
    in_addr v4{}; in6_addr v6{};
    if (inet_pton(AF_INET, ip.c_str(), &v4) == 1) return internalV4(ntohl(v4.s_addr));
    if (inet_pton(AF_INET6, ip.c_str(), &v6) != 1) return true;
    const unsigned char* b = v6.s6_addr;
    auto at = [&](int o) { return (uint32_t(b[o]) << 24) | (uint32_t(b[o + 1]) << 16) | (uint32_t(b[o + 2]) << 8) | uint32_t(b[o + 3]); };
    auto zeros = [&](int from, int to) { for (int i = from; i < to; ++i) if (b[i]) return false; return true; };
    if (zeros(0, 10) && b[10] == 0xFF && b[11] == 0xFF) return internalV4(at(12));                  // ::ffff:a.b.c.d
    if (zeros(0, 12)) { const uint32_t x = at(12); return x <= 1 || internalV4(x); }                  // ::, ::1, ::a.b.c.d
    if (b[0] == 0 && b[1] == 0x64 && b[2] == 0xFF && b[3] == 0x9B) return zeros(4, 12) ? internalV4(at(12)) : (b[4] == 0 && b[5] == 1);  // NAT64, 64:ff9b:1::/48
    if (b[0] == 0x20 && b[1] == 0x02) return internalV4(at(2));                                       // 6to4
    if ((b[0] & 0xFE) == 0xFC || b[0] == 0xFF || (b[0] == 0xFE && (b[1] & 0x80) == 0x80)) return true; // fc00::/7, ff00::/8, fe80::/10·fec0::/10
    return false;
}
inline std::vector<std::string> resolveAll(const std::string& host) {
    std::vector<std::string> out;
    static const bool started = [] { WSADATA w{}; return WSAStartup(MAKEWORD(2, 2), &w) == 0; }();  // getaddrinfo 앞에 한 번(다른 곳이 먼저 열지 않았을 때)
    if (!started) return out;
    addrinfo hints{}; hints.ai_family = AF_UNSPEC; hints.ai_socktype = SOCK_STREAM;
    addrinfo* res = nullptr;
    if (getaddrinfo(host.c_str(), nullptr, &hints, &res) != 0) return out;
    for (addrinfo* a = res; a; a = a->ai_next) {
        char buf[INET6_ADDRSTRLEN] = {};
        const void* p = a->ai_family == AF_INET ? static_cast<const void*>(&reinterpret_cast<sockaddr_in*>(a->ai_addr)->sin_addr) : static_cast<const void*>(&reinterpret_cast<sockaddr_in6*>(a->ai_addr)->sin6_addr);
        if ((a->ai_family == AF_INET || a->ai_family == AF_INET6) && inet_ntop(a->ai_family, p, buf, sizeof buf)) out.push_back(buf);
    }
    freeaddrinfo(res);
    return out;
}

struct Policy {
    std::function<std::vector<std::string>(const std::string&)> resolve = resolveAll;
    std::function<bool(const std::string&)> internal = internalIp;
    DWORD pageMs = 10000;            // 페이지 하나(§4-4)
    size_t maxBytes = 2u << 20;      // 받는 크기(§4-4)
    int maxHops = 3;                 // 넘겨주기(§4-4)
    size_t maxRobotsBytes = 512u << 10;
};
// 호스트가 막혔으면 그 까닭. 비면 읽어도 된다. 풀지 못한 이름도 막는다(OpenJarvis 처럼 실패하면 닫는다)
inline std::string blocked(std::string host, const Policy& p) {
    host = research::lowerAscii(host);
    if (host.size() > 2 && host.front() == '[' && host.back() == ']') host = host.substr(1, host.size() - 2);
    if (host.empty()) return "주소 형식이 이상함";
    in6_addr v6{};
    const bool literal = inet_pton(AF_INET6, host.c_str(), &v6) == 1;
    auto ends = [&](const char* s) { const std::string t = s; return host == t.substr(1) || (host.size() > t.size() && host.compare(host.size() - t.size(), t.size(), t) == 0); };
    if (!literal && (host.find('.') == std::string::npos || ends(".localhost") || ends(".local") || ends(".internal") || ends(".lan") || ends(".home.arpa"))) return "내부 주소";
    const std::vector<std::string> ips = p.resolve(host);
    if (ips.empty()) return "주소를 찾지 못함";
    for (const std::string& ip : ips) if (p.internal(ip)) return "내부 주소";
    return "";
}

// ---- 주소 ----
struct Url { bool secure = false; std::string host; INTERNET_PORT port = 0; std::string path; };
inline bool parseUrl(const std::string& u, Url& out) {
    if (!chatgpt::webAddress(u)) return false;
    const std::wstring w = files::wide(u);
    wchar_t scheme[16] = {}, host[512] = {}, user[64] = {}, path[2048] = {}, extra[2048] = {};
    URL_COMPONENTS c{}; c.dwStructSize = sizeof c;
    c.lpszScheme = scheme; c.dwSchemeLength = 16; c.lpszHostName = host; c.dwHostNameLength = 512; c.lpszUserName = user; c.dwUserNameLength = 64;
    c.lpszUrlPath = path; c.dwUrlPathLength = 2048; c.lpszExtraInfo = extra; c.dwExtraInfoLength = 2048;
    if (!WinHttpCrackUrl(w.c_str(), 0, 0, &c)) return false;
    if (c.dwUserNameLength || (c.nScheme != INTERNET_SCHEME_HTTP && c.nScheme != INTERNET_SCHEME_HTTPS)) return false;  // 주소 안의 사용자 이름은 받지 않는다
    std::wstring rawPath = std::wstring(path) + extra;
    if (const size_t hash = rawPath.find(L'#'); hash != std::wstring::npos) rawPath.resize(hash);
    out.secure = c.nScheme == INTERNET_SCHEME_HTTPS; out.host = files::utf8(host); out.port = c.nPort; out.path = files::utf8(rawPath.empty() ? L"/" : rawPath);
    return !out.host.empty();
}
inline std::string origin(const Url& u) {
    const bool plain = (u.secure && u.port == INTERNET_DEFAULT_HTTPS_PORT) || (!u.secure && u.port == INTERNET_DEFAULT_HTTP_PORT);
    return std::string(u.secure ? "https://" : "http://") + u.host + (plain ? "" : ":" + std::to_string(u.port));
}
// 넘겨주기의 Location 을 지금 주소에 맞춰 푼다
inline std::string join(const std::string& base, const std::string& loc) {
    if (loc.rfind("http://", 0) == 0 || loc.rfind("https://", 0) == 0) return loc;
    const size_t s = base.find("://");
    if (s == std::string::npos) return loc;
    if (loc.rfind("//", 0) == 0) return base.substr(0, s + 1) + loc;
    const size_t slash = base.find('/', s + 3);
    const std::string org = base.substr(0, slash);
    if (!loc.empty() && loc[0] == '/') return org + loc;
    std::string dir = slash == std::string::npos ? "/" : base.substr(slash, base.find_first_of("?#", slash) - slash);
    dir = dir.substr(0, dir.rfind('/') + 1);
    return org + dir + loc;
}
// 검색 결과의 출처 주소에서 읽을 곳: 차례대로 8곳, 한 사이트(www. 를 뗀 호스트)에서 3곳까지. 검색 도구가 붙이는 추적 인자와 # 뒤는 뗀다
inline std::string bareUrl(std::string u) {
    if (const size_t h = u.find('#'); h != std::string::npos) u.resize(h);
    for (const char* t : {"?utm_source=openai", "&utm_source=openai"}) if (const size_t p = u.find(t); p != std::string::npos) u.erase(p, std::string(t).size());
    if (const size_t amp = u.find('&'); amp != std::string::npos && u.find('?') == std::string::npos) u[amp] = '?';
    return u;
}
inline std::vector<std::string> pickUrls(const std::vector<std::string>& sources) {
    std::vector<std::string> out; std::map<std::string, size_t> per;
    for (const std::string& raw : sources) {
        const std::string u = bareUrl(raw);
        Url p; if (!parseUrl(u, p) || std::find(out.begin(), out.end(), u) != out.end()) continue;
        std::string site = research::lowerAscii(p.host); if (site.rfind("www.", 0) == 0) site = site.substr(4);
        if (per[site] >= research::kMaxPerSite) continue;
        ++per[site]; out.push_back(u);
        if (out.size() >= research::kMaxPages) break;
    }
    return out;
}

// ---- robots.txt(RFC 9309) ----
// "suzune" 무리가 있으면 그것, 없으면 "*" 무리를 쓴다. 가장 긴 규칙이 이기고, 길이가 같으면 Allow. * 와 끝의 $ 를 안다
inline bool globMatch(const std::string& pat, const std::string& path) {
    const bool anchored = !pat.empty() && pat.back() == '$';
    const std::string p = anchored ? pat.substr(0, pat.size() - 1) : pat;
    size_t i = 0, j = 0, star = std::string::npos, mark = 0;
    while (j < path.size()) {
        if (i < p.size() && p[i] == '*') { star = i++; mark = j; continue; }
        if (i < p.size() && p[i] == path[j]) { ++i; ++j; continue; }
        if (i == p.size() && !anchored) return true;  // 앞부분이 맞았다
        if (star != std::string::npos) { i = star + 1; j = ++mark; continue; }
        return false;
    }
    while (i < p.size() && p[i] == '*') ++i;
    return i == p.size();
}
inline bool robotsAllow(const std::string& txt, const std::string& path) {
    struct Rule { bool allow; std::string pat; };
    std::vector<Rule> mine, any; bool haveMine = false;
    std::vector<std::string> agents; bool inRules = false; std::vector<Rule> rules;
    auto close = [&] {
        for (const std::string& a : agents) {
            if (a.find("suzune") != std::string::npos) { haveMine = true; mine.insert(mine.end(), rules.begin(), rules.end()); }
            else if (a == "*") any.insert(any.end(), rules.begin(), rules.end());
        }
        agents.clear(); rules.clear(); inRules = false;
    };
    size_t at = 0;
    while (at <= txt.size()) {
        size_t e = txt.find('\n', at); if (e == std::string::npos) e = txt.size();
        std::string line = txt.substr(at, e - at); at = e + 1;
        if (const size_t h = line.find('#'); h != std::string::npos) line.resize(h);
        const size_t colon = line.find(':');
        if (colon == std::string::npos) continue;
        const std::string key = research::lowerAscii(research::trim(line.substr(0, colon))), val = research::trim(line.substr(colon + 1));
        if (key == "user-agent") { if (inRules) close(); agents.push_back(research::lowerAscii(val)); }
        else if (key == "allow" || key == "disallow") { inRules = true; if (!val.empty()) rules.push_back({key == "allow", val}); }
    }
    close();
    const std::vector<Rule>& use = haveMine ? mine : any;
    const Rule* best = nullptr;
    for (const Rule& r : use)
        if (globMatch(r.pat, path) && (!best || r.pat.size() > best->pat.size() || (r.pat.size() == best->pat.size() && r.allow))) best = &r;
    return !best || best->allow;
}

// 로그인·로봇 확인 페이지: 상태 코드, 또는 글이 짧은데 비밀번호 칸이나 로봇 확인 글이 있다. 비면 읽어도 된다
inline std::string wall(int status, const std::string& body, size_t textChars) {
    if (status == 401 || status == 407) return "로그인이 필요함";
    if (status == 403) return "막힘(403)";
    if (status == 429) return "너무 많은 요청(429)";
    if (status < 200 || status >= 300) return "HTTP " + std::to_string(status);
    const std::string lo = research::lowerAscii(body.substr(0, 200000));
    const bool shortPage = textChars < 3000;
    // 스크립트 안의 낱말은 보지 않는다(위키백과는 모든 페이지의 설정에 captcha 가 있다). Cloudflare 확인 표시만은 스크립트 안도 본다
    std::string shown;
    for (size_t a = 0; a < lo.size();) {
        const size_t s0 = lo.find("<script", a);
        shown += lo.substr(a, s0 == std::string::npos ? std::string::npos : s0 - a);
        if (s0 == std::string::npos) break;
        const size_t e = lo.find("</script", s0); if (e == std::string::npos) break;
        a = e + 8;
    }
    for (const char* k : {"cf-chl", "_cf_chl"}) if (shortPage && lo.find(k) != std::string::npos) return "로봇 확인";
    for (const char* k : {"captcha", "verify you are human", "are you a robot", "unusual traffic", "로봇이 아닙니다", "자동입력 방지"})
        if (shortPage && shown.find(k) != std::string::npos) return "로봇 확인";
    for (const char* k : {"type=\"password\"", "type='password'", "type=password"})
        if (shortPage && lo.find(k) != std::string::npos) return "로그인이 필요함";
    return "";
}
// HTML 의 글자 코드: meta 에 적힌 것. 모르면 UTF-8
inline UINT codePage(const std::string& body) {
    const std::string lo = research::lowerAscii(body.substr(0, 4096));
    const size_t c = lo.find("charset=");
    if (c == std::string::npos) return CP_UTF8;
    std::string v; for (size_t i = c + 8; i < lo.size() && v.size() < 20; ++i) { const char ch = lo[i]; if (ch == '"' || ch == '\'') { if (v.empty()) continue; break; } if (ch == ' ' || ch == ';' || ch == '>' || ch == '/') break; v += ch; }
    if (v == "euc-kr" || v == "ks_c_5601-1987" || v == "cp949" || v == "x-windows-949") return 949;
    if (v == "shift_jis" || v == "sjis") return 932;
    if (v == "gb2312" || v == "gbk") return 936;
    if (v == "iso-8859-1" || v == "windows-1252" || v == "latin1") return 1252;
    return CP_UTF8;
}

// ---- 읽기 ----
struct Page { std::string url, at, why; std::vector<std::string> paras; bool pdf = false; long long ms = 0; std::string title, link; };  // title·link: 위키백과 글의 제목과 영어판 주소  // why 가 비면 읽었다. at: 넘겨주기 뒤의 주소
inline long long left(Clock::time_point end) { return std::chrono::duration_cast<std::chrono::milliseconds>(end - Clock::now()).count(); }
inline HttpResponse getOnce(const Url& u, long long ms, size_t maxBytes) {
    WinHttpTransport::Target t; t.host = files::wide(u.host); t.port = u.port; t.path = files::wide(u.path); t.secure = u.secure;
    t.timeoutMs = static_cast<DWORD>(ms < 1 ? 1 : ms); t.maxBody = maxBytes;
    return WinHttpTransport(t).request(L"GET", "Accept: text/html,application/xhtml+xml,application/pdf;q=0.9,text/plain;q=0.8\r\nAccept-Language: ko,en;q=0.8", "");
}
// 넘겨주기를 하나씩 따라가며 매번 호스트를 다시 검사한다. robots 는 그 주소의 robots.txt 를 볼지(robots.txt 자체를 받을 때는 보지 않는다)
struct Got { HttpResponse r; std::string at, why; };
class Robots;
inline Got follow(std::string url, const Policy& p, Clock::time_point end, size_t maxBytes, Robots* robots);
class Robots {
public:
    // 0 다 됨, 1 규칙대로, 2 다 막음(받지 못함: RFC 9309 의 "닿지 않음")
    bool allows(const Url& u, const Policy& p, Clock::time_point end) {
        const std::string o = origin(u);
        { std::lock_guard<std::mutex> lk(m_); if (const auto it = seen_.find(o); it != seen_.end()) return decide(it->second, u.path); }
        const Got g = follow(o + "/robots.txt", p, end, p.maxRobotsBytes, nullptr);
        Entry e;
        if (g.why.empty() && g.r.err == HttpResponse::Err::None && g.r.status >= 200 && g.r.status < 300) { e.state = 1; e.txt = g.r.body; }
        else if (g.why.empty() && g.r.err == HttpResponse::Err::None && g.r.status >= 400 && g.r.status < 500) e.state = 0;
        else e.state = 2;
        std::lock_guard<std::mutex> lk(m_);
        return decide(seen_.emplace(o, e).first->second, u.path);
    }
private:
    struct Entry { int state = 0; std::string txt; };
    static bool decide(const Entry& e, const std::string& path) { return e.state == 0 || (e.state == 1 && robotsAllow(e.txt, path)); }
    std::mutex m_; std::map<std::string, Entry> seen_;
};
inline Got follow(std::string url, const Policy& p, Clock::time_point end, size_t maxBytes, Robots* robots) {
    Got g;
    for (int hop = 0;; ++hop) {
        Url u;
        if (!parseUrl(url, u)) { g.why = "주소 형식이 이상함"; return g; }
        if (const std::string b = blocked(u.host, p); !b.empty()) { g.why = b; return g; }
        if (robots && !robots->allows(u, p, end)) { g.why = "robots.txt가 막음"; return g; }
        if (left(end) <= 0) { g.why = "시간 초과"; return g; }
        g.r = getOnce(u, left(end), maxBytes); g.at = url;
        if (g.r.err == HttpResponse::Err::Timeout) { g.why = "시간 초과"; return g; }
        if (g.r.err != HttpResponse::Err::None) { g.why = "연결 실패"; return g; }
        if (g.r.status < 300 || g.r.status >= 400) return g;
        if (g.r.location.empty()) { g.why = "넘겨주기 주소가 없음"; return g; }
        if (hop >= p.maxHops) { g.why = "넘겨주기 3번 넘음"; return g; }
        url = join(url, g.r.location);
    }
}
// look: HTML 을 받은 뒤 더 볼 것(위키백과의 제목·동음이의). 이유를 돌려주면 그 페이지는 쓰지 않는다
using Look = std::function<std::string(const std::string& html, Page& pg)>;
inline Page read(const std::string& url, const Policy& p, Clock::time_point allEnd, Robots& robots, const Look& look = {}) {
    const auto t0 = Clock::now();
    const Clock::time_point end = (std::min)(allEnd, t0 + std::chrono::milliseconds(p.pageMs));
    Page pg; pg.url = url;
    Got g = follow(url, p, end, p.maxBytes, &robots);
    pg.at = g.at;
    auto done = [&](const std::string& why) { pg.why = why; pg.ms = std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now() - t0).count(); if (!why.empty()) pg.paras.clear(); return pg; };
    if (!g.why.empty()) return done(g.why);
    std::string& body = g.r.body;
    if (g.r.status >= 200 && g.r.status < 300 && body.empty()) return done("비었거나 2MB 넘음");
    std::vector<std::string> blocks;
    if (body.compare(0, 5, "%PDF-") == 0) {
        pg.pdf = true;
        const docs::Text t = docs::read(L"pdf", body);
        if (!t.why.empty()) return done("PDF를 못 읽음");
        size_t a = 0;
        while (a < t.text.size()) { size_t e = t.text.find('\n', a); if (e == std::string::npos) e = t.text.size(); blocks.push_back(research::plainText(t.text.substr(a, e - a))); a = e + 1; }
    } else {
        if (const UINT cp = codePage(body); cp != CP_UTF8) { bool ok = false; std::string u8 = docs::fromCode(cp, body.data(), body.size(), ok); if (ok) body.swap(u8); }
        if (look && g.r.status >= 200 && g.r.status < 300) if (const std::string w = look(body, pg); !w.empty()) { SecureZeroMemory(body.data(), body.size()); return done(w); }
        blocks = research::htmlBlocks(body);
    }
    pg.paras = research::paragraphs(blocks);
    size_t n = 0; for (const std::string& s : pg.paras) n += research::chars(s);
    if (const std::string w = wall(g.r.status, body, n); !w.empty()) return done(w);
    if (pg.paras.empty()) return done("글이 없음");
    SecureZeroMemory(body.data(), body.size());
    return done("");
}
// 여러 페이지를 함께 읽는다. 돌려준 차례는 urls 차례다
inline std::vector<Page> readAll(const std::vector<std::string>& urls, const Policy& p, Clock::time_point allEnd) {
    std::vector<Page> out(urls.size()); Robots robots; std::vector<std::thread> ts;
    for (size_t i = 0; i < urls.size(); ++i) ts.emplace_back([&, i] { out[i] = read(urls[i], p, allEnd, robots); });
    for (std::thread& t : ts) t.join();
    return out;
}

// ---- 위키백과(v4): API·위키백과 안의 검색 없이 /wiki/<이름> 글 페이지만 읽는다 ----
constexpr size_t kMaxWiki = 10;  // 항목당 2편(한국어판·영어판), 모두 10편
struct Wiki { std::string ko = "https://ko.wikipedia.org", en = "https://en.wikipedia.org"; };
inline std::string wikiPath(const std::string& name) {  // 빈칸은 '_', 나머지는 퍼센트 부호
    static const char* hex = "0123456789ABCDEF";
    std::string out = "/wiki/";
    for (unsigned char c : research::trim(name)) {
        if (c == ' ') out += '_';
        else if (research::isAlpha(static_cast<char>(c)) || research::isDigit(static_cast<char>(c)) || c == '-' || c == '_' || c == '.' || c == '~') out += static_cast<char>(c);
        else { out += '%'; out += hex[c >> 4]; out += hex[c & 15]; }
    }
    return out;
}
inline std::string wikiTitle(const std::string& html) {
    const std::string lo = research::lowerAscii(html.substr(0, 20000));
    const size_t a = lo.find("<title>"), b = a == std::string::npos ? a : lo.find("</title>", a);
    if (b == std::string::npos) return "";
    std::string t = research::plainText(html.substr(a + 7, b - a - 7));
    if (const size_t dash = t.rfind(" - "); dash != std::string::npos) t.resize(dash);
    return research::trim(t);
}
inline std::string nameKey(const std::string& s) { std::string k; for (char c : research::lowerAscii(s)) if (c != ' ' && c != '_') k += c; return k; }
// 이름이 맞는 글: 제목에 이름이 그대로 들어 있다(대소문자·빈칸은 가리지 않음). "에베레스트" → "에베레스트산"
inline bool nameMatch(const std::string& title, const std::string& name) { const std::string t = nameKey(title), n = nameKey(name); return !n.empty() && t.find(n) != std::string::npos; }
inline bool wikiDisambig(const std::string& html) {
    if (html.find("disambigbox") != std::string::npos) return true;
    const size_t c = html.find("\"wgCategories\":["), e = c == std::string::npos ? c : html.find(']', c);
    if (e == std::string::npos) return false;
    const std::string cats = research::lowerAscii(html.substr(c, e - c));
    return cats.find("동음이의어 문서") != std::string::npos || cats.find("disambiguation pages") != std::string::npos;
}
// 그 글의 영어판 링크(interlanguage-link-target, hreflang="en"). en/wiki/ 아래가 아니면 없는 것으로 본다
inline std::string wikiEnLink(const std::string& html, const std::string& enBase) {
    for (size_t a = html.find("<a "); a != std::string::npos; a = html.find("<a ", a + 3)) {
        const size_t e = html.find('>', a); if (e == std::string::npos) break;
        const std::string tag = html.substr(a, e - a);
        if (tag.find("hreflang=\"en\"") == std::string::npos || tag.find("interlanguage-link-target") == std::string::npos) continue;
        const size_t h = tag.find("href=\""); if (h == std::string::npos) continue;
        const size_t q = tag.find('"', h + 6); if (q == std::string::npos) continue;
        const std::string href = research::plainText(tag.substr(h + 6, q - h - 6));
        return href.rfind(enBase + "/wiki/", 0) == 0 ? href : "";
    }
    return "";
}
struct WikiResult { std::vector<Page> pages; std::vector<std::pair<std::string, std::string>> skipped; };  // 쓰지 않은 주소와 이유
inline WikiResult readWiki(const std::vector<std::string>& names, const Policy& p, Clock::time_point end, const Wiki& w = {}) {
    std::vector<std::string> ns;
    for (const std::string& n : names) if (!research::trim(n).empty() && ns.size() < kMaxWiki / 2 && std::find(ns.begin(), ns.end(), research::trim(n)) == ns.end()) ns.push_back(research::trim(n));
    Robots robots;
    auto many = [&](const std::vector<std::string>& urls, const std::vector<Look>& looks) {
        std::vector<Page> out(urls.size()); std::vector<std::thread> ts;
        for (size_t i = 0; i < urls.size(); ++i) ts.emplace_back([&, i] { out[i] = read(urls[i], p, end, robots, looks[i]); });
        for (std::thread& t : ts) t.join();
        for (Page& pg : out) { if (pg.why == "HTTP 404") pg.why = "글이 없음"; for (std::string& s : pg.paras) s = research::stripWikiMarks(s); }
        return out;
    };
    std::vector<std::string> koUrls; std::vector<Look> koLooks;
    for (const std::string& n : ns) {
        koUrls.push_back(w.ko + wikiPath(n));
        koLooks.push_back([n, &w](const std::string& html, Page& pg) -> std::string {
            pg.title = wikiTitle(html);
            if (!nameMatch(pg.title, n)) return "이름이 다른 글";
            if (wikiDisambig(html)) return "동음이의 안내 페이지";
            pg.link = wikiEnLink(html, w.en);
            return "";
        });
    }
    const std::vector<Page> ko = many(koUrls, koLooks);
    std::vector<std::string> enUrls; std::vector<Look> enLooks;  // 영어판은 같은 글이라 이름을 다시 보지 않고 동음이의만 본다
    for (const Page& k : ko) if (k.why.empty() && !k.link.empty()) {
        enUrls.push_back(k.link);
        enLooks.push_back([](const std::string& html, Page& pg) -> std::string { pg.title = wikiTitle(html); return wikiDisambig(html) ? "동음이의 안내 페이지" : ""; });
    }
    const std::vector<Page> en = many(enUrls, enLooks);
    WikiResult r; size_t ei = 0;
    auto take = [&](const Page& pg, const std::string& key) {
        if (!pg.why.empty()) r.skipped.push_back({key, pg.why});
        else if (r.pages.size() >= kMaxWiki) r.skipped.push_back({key, "10편 넘음"});
        else r.pages.push_back(pg);
    };
    for (const Page& k : ko) {
        take(k, k.url);
        if (!k.why.empty()) continue;
        if (k.link.empty()) { r.skipped.push_back({k.url, "영어판 링크 없음"}); continue; }
        const Page& e = en[ei++]; take(e, e.url);
    }
    return r;
}

}  // namespace web
