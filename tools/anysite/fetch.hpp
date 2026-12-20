#pragma once
// 사이트가 적어 둔 정보를 읽으려고 페이지를 받는다(Issue #144 v6 §3-3 1겹). 페이지 읽기 규칙은 #142 §4-4 그대로이고, 코드는 PR #153 tools/research-proto/fetch.hpp 에서 가져왔다.
// - 주소마다, 넘겨주기(redirect)마다 호스트를 풀어 내부 주소면 연결하기 전에 막는다. 넘겨주기는 3번까지. http·https 만.
// - 쿠키·로그인·저장된 비밀번호를 쓰지 않는다: 요청마다 새 WinHTTP 세션(WinHttpTransport)이라 받은 쿠키가 다음 요청에 실리지 않고, 인증 정보를 넣지 않는다. GET 만 한다.
// - 페이지 하나 10초(넘겨주기·robots.txt 포함), 받는 크기 2MB.
// - robots.txt 가 모든 프로그램(*)이나 스즈네(suzune)를 막으면 읽지 않는다. 사용자가 시켜서 움직이는 AI(ChatGPT-User 등)를 이름으로 들어 막은 주소도 읽지 않는다(§5-2 "열기만 함").
// - 로그인·로봇 확인 페이지는 쓰지 않는다. 페이지의 링크는 따라가지 않는다.
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <winhttp.h>
#include <chrono>
#include <cstdint>
#include <functional>
#include <map>
#include <mutex>
#include <optional>
#include <thread>
#include "../../src/chatgpt.hpp"
#include "../../src/docs.hpp"
#include "../../src/winhttp.hpp"
#include "meta.hpp"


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
    size_t maxRobotsBytes = 512u << 10;  // robots.txt 는 앞 이만큼으로 판정한다(RFC 9309 2.5). 받기는 maxBytes 까지
};
// 호스트가 막혔으면 그 까닭. 비면 읽어도 된다. 풀지 못한 이름도 막는다(OpenJarvis 처럼 실패하면 닫는다)
inline std::string blocked(std::string host, const Policy& p) {
    host = meta::lowerAscii(host);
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
// agent 무리가 있으면 그 규칙으로 1(됨)·0(막음). 없으면 starToo 일 때 "*" 무리로 정하고, 아니면 -1
inline int robotsDecide(const std::string& txt, const std::string& path, const std::string& agent, bool starToo) {
    struct Rule { bool allow; std::string pat; };
    std::vector<Rule> mine, any; bool haveMine = false;
    std::vector<std::string> agents; bool inRules = false; std::vector<Rule> rules;
    auto close = [&] {
        for (const std::string& a : agents) {
            if (a.find(agent) != std::string::npos) { haveMine = true; mine.insert(mine.end(), rules.begin(), rules.end()); }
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
        const std::string key = meta::lowerAscii(meta::trim(line.substr(0, colon))), val = meta::trim(line.substr(colon + 1));
        if (key == "user-agent") { if (inRules) close(); agents.push_back(meta::lowerAscii(val)); }
        else if (key == "allow" || key == "disallow") { inRules = true; if (!val.empty()) rules.push_back({key == "allow", val}); }
    }
    close();
    if (!haveMine && !starToo) return -1;
    const std::vector<Rule>& use = haveMine ? mine : any;
    const Rule* best = nullptr;
    for (const Rule& r : use)
        if (globMatch(r.pat, path) && (!best || r.pat.size() > best->pat.size() || (r.pat.size() == best->pat.size() && r.allow))) best = &r;
    return !best || best->allow ? 1 : 0;
}
inline bool robotsAllow(const std::string& txt, const std::string& path) { return robotsDecide(txt, path, "suzune", true) != 0; }
// §5-2: 사용자가 시켜서 움직이는 AI 를 이름으로 들어 막았는가. 스즈네의 이름이 없어도 같은 뜻으로 본다. "*" 무리만 막은 것은 들지 않는다
inline bool aiUserRefused(const std::string& txt, const std::string& path) {
    for (const char* a : {"chatgpt-user", "claude-user", "perplexity-user"}) if (robotsDecide(txt, path, a, false) == 0) return true;
    return false;
}

// 로그인·로봇 확인 페이지: 상태 코드, 또는 글이 짧은데 비밀번호 칸이나 로봇 확인 글이 있다. 비면 읽어도 된다
inline std::string wall(int status, const std::string& body, size_t textChars) {
    if (status == 401 || status == 407) return "로그인이 필요함";
    if (status == 403) return "막힘(403)";
    if (status == 429) return "너무 많은 요청(429)";
    if (status < 200 || status >= 300) return "HTTP " + std::to_string(status);
    const std::string lo = meta::lowerAscii(body.substr(0, 200000));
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
    const std::string lo = meta::lowerAscii(body.substr(0, 4096));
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
inline long long left(Clock::time_point end) { return std::chrono::duration_cast<std::chrono::milliseconds>(end - Clock::now()).count(); }
inline HttpResponse getOnce(const Url& u, long long ms, size_t maxBytes) {
    WinHttpTransport::Target t; t.host = files::wide(u.host); t.port = u.port; t.path = files::wide(u.path); t.secure = u.secure;
    t.timeoutMs = static_cast<DWORD>(ms < 1 ? 1 : ms); t.maxBody = maxBytes;
    return WinHttpTransport(t).request(L"GET", "Accept: text/html,application/xhtml+xml\r\nAccept-Language: ko,en;q=0.8", "");
}
// 넘겨주기를 하나씩 따라가며 매번 호스트를 다시 검사한다. robots 는 그 주소의 robots.txt 를 볼지(robots.txt 자체를 받을 때는 보지 않는다)
struct Got { HttpResponse r; std::string at, why; };
class Robots;
using Before = std::function<std::string(const Url&)>;  // 받기 전에 주소마다 보는 규칙(§5-2). 까닭이 비면 받는다
inline Got follow(std::string url, const Policy& p, Clock::time_point end, size_t maxBytes, Robots* robots, const Before& before = {});
// robots.txt 의 판정할 앞부분(RFC 9309 2.5, v13 라운드 8). n 을 넘으면 앞 n 바이트에서 중간에 잘린 끝 줄을 버린다(잘린 "Disallow: /pr" 이 /promo 를 막지 않게).
// 온전한 줄이 하나도 남지 않으면 받지 못함
inline std::optional<std::string> robotsHead(std::string body, size_t n) {
    if (body.size() <= n) return body;
    const size_t nl = body.rfind('\n', n - 1);
    if (nl == std::string::npos) return std::nullopt;
    body.resize(nl + 1); return body;
}
class Robots {
public:
    // 그 곳의 robots.txt 글. 2xx 는 그 글(앞 maxRobotsBytes, robotsHead), 4xx(없음)는 빈 글. 그 밖(5xx·망 오류·넘겨주기 실패)은 받지 못함(nullopt, RFC 9309 의 "닿지 않음")
    // 2xx 인데 maxBytes(2MiB)도 넘어 본문이 비었으면(HttpResponse::truncated) 앞부분을 얻지 못했으므로 받지 못함. 빈 robots.txt 는 그대로 규칙 없음
    // 받지 못함은 기억하지 않고 다음에 다시 받는다(v13 §5-2). 가는 곳 판정(safe.hpp Gate)도 이 글을 쓴다(robotsplace.hpp, 0-2 시험 도구)
    std::optional<std::string> read(const Url& u, const Policy& p, Clock::time_point end) {
        const std::string o = origin(u);
        { std::lock_guard<std::mutex> lk(m_); if (const auto it = seen_.find(o); it != seen_.end()) return it->second; }
        const Got g = follow(o + "/robots.txt", p, end, p.maxBytes, nullptr);
        const bool got = g.why.empty() && g.r.err == HttpResponse::Err::None;
        if (!got || ((g.r.status < 200 || g.r.status >= 300) && (g.r.status < 400 || g.r.status >= 500))) return std::nullopt;
        const bool ok2xx = g.r.status < 300;
        const std::optional<std::string> head = ok2xx ? (g.r.truncated ? std::nullopt : robotsHead(g.r.body, p.maxRobotsBytes)) : std::optional<std::string>(std::string());
        if (!head) return std::nullopt;
        std::lock_guard<std::mutex> lk(m_);
        return seen_.emplace(o, *head).first->second;
    }
    // 막은 까닭. 비면 읽어도 된다. 받지 못했으면 다 막음
    std::string allows(const Url& u, const Policy& p, Clock::time_point end) {
        const std::optional<std::string> t = read(u, p, end);
        if (!t || !robotsAllow(*t, u.path)) return "robots.txt가 막음";
        if (aiUserRefused(*t, u.path)) return "robots.txt가 AI 비서를 막음";
        return "";
    }
private:
    std::mutex m_; std::map<std::string, std::string> seen_;
};
inline Got follow(std::string url, const Policy& p, Clock::time_point end, size_t maxBytes, Robots* robots, const Before& before) {
    Got g;
    for (int hop = 0;; ++hop) {
        Url u;
        if (!parseUrl(url, u)) { g.why = "주소 형식이 이상함"; return g; }
        if (const std::string b = blocked(u.host, p); !b.empty()) { g.why = b; return g; }
        if (before) if (const std::string b = before(u); !b.empty()) { g.why = b; return g; }
        if (robots) if (const std::string b = robots->allows(u, p, end); !b.empty()) { g.why = b; return g; }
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

// 한 주소의 HTML. why 가 비면 받았다. html 은 UTF-8 로 바꾼 것. at: 넘겨주기 뒤의 주소
struct Fetched { std::string url, at, why, html; int status = 0; long long ms = 0; };
inline Fetched fetch(const std::string& url, const Policy& p, Robots& robots, const Before& before = {}) {
    const auto t0 = Clock::now();
    Fetched f; f.url = url;
    Got g = follow(url, p, t0 + std::chrono::milliseconds(p.pageMs), p.maxBytes, &robots, before);
    f.at = g.at; f.status = g.r.status;
    auto done = [&](const std::string& why) { f.why = why; if (!why.empty()) f.html.clear(); f.ms = std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now() - t0).count(); return f; };
    if (!g.why.empty()) return done(g.why);
    std::string& body = g.r.body;
    if (g.r.status >= 200 && g.r.status < 300 && body.empty()) return done("비었거나 2MB 넘음");
    if (body.compare(0, 5, "%PDF-") == 0) return done("HTML이 아님");
    if (const UINT cp = codePage(body); cp != CP_UTF8) { bool ok = false; std::string u8 = docs::fromCode(cp, body.data(), body.size(), ok); if (ok) body.swap(u8); }
    if (const std::string w = wall(g.r.status, body, meta::chars(meta::screenText(body))); !w.empty()) return done(w);
    f.html.swap(body);
    return done("");
}

}  // namespace web
