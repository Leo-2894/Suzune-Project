#pragma once
// 조사 문서 시제품 v2(Issue #142 4-0, 명세 §4-4 v2)의 앱 쪽 처리. 모델·웹·파일을 부르지 않는 순수 함수만 둔다(시험 대상). 흐름은 README.md.
#include <cmath>
#include <algorithm>
#include <map>
#include <set>
#include <string>
#include <utility>
#include <vector>

namespace research {

constexpr const char* kUnsourced = "(출처 확인 안 됨)";
constexpr const char* kNotFound = "못 찾음";
constexpr size_t kMaxQueries = 3, kMinQueries = 2;  // 검색어 2~3개(§4-4 1)
constexpr size_t kMaxItems = 5;                     // 비교 항목 상한
constexpr size_t kMaxPages = 8, kMaxPerSite = 3;    // 읽는 페이지(§4-4 3)
constexpr size_t kMaxGiven = 12000;                 // 모델에 주는 문단의 글자 수 합(§4-4 4)
constexpr size_t kMaxParaChars = 700, kMaxParasPerPage = 400;

using Ref = std::pair<int, int>;  // [페이지-문단]

inline std::string trim(const std::string& s) {
    const size_t a = s.find_first_not_of(" \t\r\n"), b = s.find_last_not_of(" \t\r\n");
    return a == std::string::npos ? std::string() : s.substr(a, b - a + 1);
}
inline std::string lowerAscii(std::string s) { for (char& c : s) if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a'); return s; }
inline size_t chars(const std::string& s) { size_t n = 0; for (unsigned char c : s) n += (c & 0xC0) != 0x80; return n; }
inline std::string cutChars(const std::string& s, size_t n) {  // 앞에서 n 글자
    size_t i = 0, k = 0;
    while (i < s.size() && k < n) { ++i; while (i < s.size() && (static_cast<unsigned char>(s[i]) & 0xC0) == 0x80) ++i; ++k; }
    return s.substr(0, i);
}
inline bool isDigit(char c) { return c >= '0' && c <= '9'; }
inline bool isAlpha(char c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z'); }

// ---- HTML 에서 글만(§4-4 3) ----
inline void utf8(std::string& o, unsigned long cp) {
    if (cp < 0x80) o += static_cast<char>(cp);
    else if (cp < 0x800) { o += static_cast<char>(0xC0 | (cp >> 6)); o += static_cast<char>(0x80 | (cp & 0x3F)); }
    else if (cp < 0x10000) { o += static_cast<char>(0xE0 | (cp >> 12)); o += static_cast<char>(0x80 | ((cp >> 6) & 0x3F)); o += static_cast<char>(0x80 | (cp & 0x3F)); }
    else if (cp < 0x110000) { o += static_cast<char>(0xF0 | (cp >> 18)); o += static_cast<char>(0x80 | ((cp >> 12) & 0x3F)); o += static_cast<char>(0x80 | ((cp >> 6) & 0x3F)); o += static_cast<char>(0x80 | (cp & 0x3F)); }
}
// 엔터티는 숫자 꼴과 흔한 이름만 푼다. 공백 묶음은 하나로
inline std::string plainText(const std::string& s) {
    static const std::pair<const char*, unsigned long> named[] = {{"amp", '&'}, {"lt", '<'}, {"gt", '>'}, {"quot", '"'}, {"apos", '\''}, {"nbsp", ' '}, {"middot", 0xB7},
        {"deg", 0xB0}, {"times", 0xD7}, {"ndash", 0x2013}, {"mdash", 0x2014}, {"hellip", 0x2026}, {"lsquo", 0x2018}, {"rsquo", 0x2019}, {"ldquo", 0x201C}, {"rdquo", 0x201D}, {"shy", 0}};
    std::string o;
    for (size_t i = 0; i < s.size();) {
        if (s[i] == '&') {
            const size_t e = s.find(';', i);
            if (e != std::string::npos && e - i <= 10) {
                const std::string n = s.substr(i + 1, e - i - 1);
                unsigned long cp = 0; bool hit = false;
                if (n.size() > 1 && n[0] == '#') {
                    const bool hex = n[1] == 'x' || n[1] == 'X'; const std::string d = n.substr(hex ? 2 : 1);
                    if (!d.empty() && d.size() <= 6 && d.find_first_not_of(hex ? "0123456789abcdefABCDEF" : "0123456789") == std::string::npos) { cp = std::stoul(d, nullptr, hex ? 16 : 10); hit = true; }
                } else for (const auto& p : named) if (n == p.first) { cp = p.second; hit = true; }
                if (hit) { if (cp == 0xA0) cp = ' '; if (cp) utf8(o, cp); i = e + 1; continue; }
            }
        }
        o += s[i++];
    }
    std::string w; bool space = false;
    for (size_t i = 0; i < o.size(); ++i) {
        const unsigned char c = static_cast<unsigned char>(o[i]);
        const bool sp = c == ' ' || c == '\t' || c == '\r' || c == '\n' || (c == 0xC2 && i + 1 < o.size() && static_cast<unsigned char>(o[i + 1]) == 0xA0);
        if (sp) { if (c == 0xC2) ++i; space = true; continue; }
        if (c < 0x20) continue;
        if (space && !w.empty()) w += ' ';
        space = false; w += o[i];
    }
    return w;
}
inline std::string tagAt(const std::string& lo, size_t i) {  // '<' 다음의 태그 이름(소문자)
    size_t j = i + 1; if (j < lo.size() && lo[j] == '/') ++j;
    size_t k = j; while (k < lo.size() && (isAlpha(lo[k]) || isDigit(lo[k]))) ++k;
    return lo.substr(j, k - j);
}
// 블록 단위의 글. 스크립트·스타일·메뉴·양식 같은 곳은 안의 글까지 버린다. OpenJarvis _fetch_url 처럼 script·style 을 지우되, 글을 문단으로 쓰려고 블록 태그에서 끊는다
inline std::vector<std::string> htmlBlocks(const std::string& h) {
    static const std::set<std::string> skip = {"script", "style", "noscript", "svg", "template", "head", "nav", "footer", "aside", "form", "button", "select", "iframe", "object", "textarea"};
    static const std::set<std::string> block = {"p", "div", "br", "li", "ul", "ol", "tr", "table", "h1", "h2", "h3", "h4", "h5", "h6", "section", "article", "main", "header",
        "blockquote", "pre", "dd", "dt", "dl", "figcaption", "figure", "hr", "caption", "tbody", "thead", "body", "title"};
    const std::string lo = lowerAscii(h);
    std::vector<std::string> out; std::string cur;
    auto flush = [&] { const std::string t = plainText(cur); if (!t.empty()) out.push_back(t); cur.clear(); };
    for (size_t i = 0; i < h.size();) {
        if (h[i] != '<') { cur += h[i++]; continue; }
        if (lo.compare(i, 4, "<!--") == 0) { const size_t e = lo.find("-->", i + 4); i = e == std::string::npos ? h.size() : e + 3; continue; }
        const size_t e = lo.find('>', i);
        if (e == std::string::npos) break;
        const std::string tag = tagAt(lo, i);
        const bool closing = i + 1 < lo.size() && lo[i + 1] == '/', selfClosed = lo[e - 1] == '/';
        i = e + 1;
        if (tag.empty()) continue;
        if (!closing && !selfClosed && skip.count(tag)) {
            const size_t c = lo.find("</" + tag, i);
            const size_t ce = c == std::string::npos ? std::string::npos : lo.find('>', c);
            i = ce == std::string::npos ? h.size() : ce + 1;
            continue;
        }
        if (block.count(tag)) flush();
        else if ((tag == "td" || tag == "th") && !closing) { if (!trim(cur).empty()) cur += " ; "; }
        else cur += ' ';
    }
    flush();
    return out;
}

// 문장 나누기: . ! ? 뒤에 공백이나 끝이 오면 끊는다. 뒤에 붙은 번호 "[1-2]"는 앞 문장에 붙인다. "6.5m"처럼 뒤에 글자가 붙은 점은 끊지 않는다
inline bool refGroup(const std::string& in) { return !in.empty() && in.find_first_not_of("0123456789, -") == std::string::npos && in.find_first_of("0123456789") != std::string::npos; }
inline std::vector<std::string> sentences(const std::string& para) {
    std::vector<std::string> out; std::string cur;
    for (size_t i = 0; i < para.size(); ++i) {
        cur += para[i];
        if (para[i] != '.' && para[i] != '!' && para[i] != '?') continue;
        size_t j = i + 1;
        for (;;) {
            size_t k = j; while (k < para.size() && para[k] == ' ') ++k;
            if (k < para.size() && para[k] == '[') { const size_t c = para.find(']', k); if (c != std::string::npos && refGroup(para.substr(k + 1, c - k - 1))) { j = c + 1; continue; } }
            break;
        }
        if (j < para.size() && para[j] != ' ') continue;
        cur += para.substr(i + 1, j - i - 1); i = j - 1;
        if (!trim(cur).empty()) out.push_back(trim(cur));
        cur.clear();
    }
    if (!trim(cur).empty()) out.push_back(trim(cur));
    return out;
}
// 본문을 2~4문장의 문단으로 자른다(§4-4 4). 20글자보다 짧은 블록(메뉴·단추 글)은 버린다.
// 다만 숫자가 든 짧은 블록("May 1995" 같은 날짜 제목)은 다음 블록 앞에 "1995: "처럼 붙인다
inline std::vector<std::string> paragraphs(const std::vector<std::string>& blocks) {
    std::vector<std::string> out; std::string heading;
    for (const std::string& raw : blocks) {
        if (chars(raw) < 20) { heading = raw.find_first_of("0123456789") != std::string::npos ? raw : std::string(); continue; }
        const std::string b = heading.empty() ? raw : heading + ": " + raw;
        heading.clear();
        std::string cur; int n = 0;
        for (const std::string& s : sentences(b)) {
            cur += (cur.empty() ? "" : " ") + s; ++n;
            if (n >= 4 || (n >= 2 && chars(cur) >= 200) || chars(cur) >= kMaxParaChars) { out.push_back(cutChars(cur, kMaxParaChars)); cur.clear(); n = 0; }
        }
        if (n) out.push_back(cutChars(cur, kMaxParaChars));
        if (out.size() >= kMaxParasPerPage) { out.resize(kMaxParasPerPage); break; }
    }
    return out;
}

// ---- 문단 고르기(§4-4 4): 항목 이름과 검색어의 낱말이 많이 든 문단. 비교면 항목마다 고르게 ----
struct Para { int page = 0, no = 0; std::string text; };
inline std::vector<std::string> keyWords(const std::vector<std::string>& items, const std::vector<std::string>& queries) {
    static const std::set<std::string> plain = {"비교", "정리", "문서", "차이", "특징", "장단점", "vs", "and", "the", "of", "in", "for"};
    std::vector<std::string> out;
    auto add = [&](const std::string& w) { const std::string l = lowerAscii(trim(w)); if (chars(l) >= 2 && !plain.count(l) && std::find(out.begin(), out.end(), l) == out.end()) out.push_back(l); };
    for (const std::string& s : items) { add(s); }
    for (const std::string& q : queries) {
        std::string w;
        for (char c : q + " ") { if (c == ' ' || c == ',' || c == '?' || c == '"' || c == '(' || c == ')') { add(w); w.clear(); } else w += c; }
    }
    return out;
}
inline std::vector<Para> choose(const std::vector<std::vector<std::string>>& pages, const std::vector<std::string>& items, const std::vector<std::string>& queries, size_t maxChars = kMaxGiven) {
    const std::vector<std::string> keys = keyWords(items, queries);
    struct C { Para p; std::string lo; int score = 0; };
    std::vector<C> all; std::set<std::string> seen;
    for (size_t pi = 0; pi < pages.size(); ++pi)
        for (size_t k = 0; k < pages[pi].size(); ++k) {
            C c{{static_cast<int>(pi + 1), static_cast<int>(k + 1), pages[pi][k]}, lowerAscii(pages[pi][k]), 0};
            for (const std::string& w : keys) c.score += c.lo.find(w) != std::string::npos;
            if (c.score > 0 && seen.insert(c.p.text).second) all.push_back(c);
        }
    // 고르는 값: 든 낱말 수의 두 배(숫자가 있으면 +1)에서, 같은 페이지에서 이미 고른 문단마다 1을 뺀다(한 페이지에 몰리지 않게).
    // 비교면 항목마다 번갈아 그 항목 이름이 든 문단을 고르고, 그다음 나머지를 고른다. 상한을 넘는 문단은 건너뛴다
    std::vector<std::vector<bool>> has(items.size(), std::vector<bool>(all.size(), false));
    for (size_t t = 0; t < items.size(); ++t) for (size_t i = 0; i < all.size(); ++i) has[t][i] = all[i].lo.find(lowerAscii(items[t])) != std::string::npos;
    std::vector<bool> taken(all.size(), false); std::map<int, int> fromPage;
    std::vector<Para> out; size_t total = 0;
    auto best = [&](int item) {
        size_t b = all.size(); int bv = 0;
        for (size_t i = 0; i < all.size(); ++i) {
            if (taken[i] || (item >= 0 && !has[static_cast<size_t>(item)][i])) continue;
            const int v = all[i].score * 2 + (all[i].p.text.find_first_of("0123456789") != std::string::npos) - fromPage[all[i].p.page];
            if (b == all.size() || v > bv) { b = i; bv = v; }
        }
        return b;
    };
    auto take = [&](size_t i) {
        taken[i] = true;
        const size_t n = chars(all[i].p.text);
        if (total + n > maxChars) return;
        total += n; ++fromPage[all[i].p.page]; out.push_back(all[i].p);
    };
    for (bool more = !items.empty(); more;) {
        more = false;
        for (size_t t = 0; t < items.size(); ++t) if (const size_t i = best(static_cast<int>(t)); i < all.size()) { take(i); more = true; }
    }
    for (size_t i = best(-1); i < all.size(); i = best(-1)) take(i);
    std::sort(out.begin(), out.end(), [](const Para& a, const Para& b) { return a.page != b.page ? a.page < b.page : a.no < b.no; });
    return out;
}
inline std::string label(const Ref& r) { return "[" + std::to_string(r.first) + "-" + std::to_string(r.second) + "]"; }
inline std::string materialText(const std::vector<Para>& ps) { std::string s; for (const Para& p : ps) s += label({p.page, p.no}) + " " + p.text + "\n"; return s; }
inline std::map<Ref, std::string> givenMap(const std::vector<Para>& ps) { std::map<Ref, std::string> m; for (const Para& p : ps) m[{p.page, p.no}] = p.text; return m; }

// 위키백과 글의 각주 번호([1], [주 2], [a], [note 3])와 [편집] 표시를 뺀다
inline std::string stripWikiMarks(const std::string& t) {
    std::string out;
    for (size_t i = 0; i < t.size();) {
        const size_t close = t[i] == '[' ? t.find(']', i) : std::string::npos;
        if (close != std::string::npos && close - i <= 24) {
            const std::string in = t.substr(i + 1, close - i - 1);
            const bool digits = !in.empty() && in.find_first_not_of("0123456789") == std::string::npos;
            const bool letters = !in.empty() && in.size() <= 2 && std::all_of(in.begin(), in.end(), [](char c) { return c >= 'a' && c <= 'z'; });
            const bool word = in == "편집" || in == "원본 편집" || in == "edit" || in == "출처 필요" || in == "citation needed" || in.rfind("주 ", 0) == 0 || in.rfind("note ", 0) == 0;
            if (digits || letters || word) { i = close + 1; continue; }
        }
        if (t[i] == ' ' && !out.empty() && out.back() == ' ') { ++i; continue; }
        out += t[i++];
    }
    return trim(out);
}

// ---- 모델의 나누기 답(§4-4 1) ----
struct Plan { std::string topic; bool table = false; std::vector<std::string> items, queries; std::string error, subject; int made = 0; };  // made: 앱이 만든 검색어 수. subject: 정리 글의 대상 이름(위키백과 글)
inline std::vector<std::string> cells(const std::string& line) {
    std::vector<std::string> out; size_t p = 0;
    for (;;) { const size_t e = line.find('|', p); out.push_back(trim(line.substr(p, e == std::string::npos ? std::string::npos : e - p))); if (e == std::string::npos) break; p = e + 1; }
    return out;
}
inline std::string unquote(std::string s) { s = trim(s); if (s.size() >= 2 && s.front() == '"' && s.back() == '"') s = trim(s.substr(1, s.size() - 2)); return s; }
inline bool addQuery(Plan& p, std::string v) {
    v = unquote(v);
    if (v.empty() || v.size() > 100 || p.queries.size() >= kMaxQueries || std::find(p.queries.begin(), p.queries.end(), v) != p.queries.end()) return false;
    p.queries.push_back(v); return true;
}
// 머리 줄("주제:" 같은 첫 낱말이 ':'로 끝나는 줄)인가
inline bool headLine(const std::string& line) { const size_t c = line.find(':'), sp = line.find(' '); return c != std::string::npos && c > 0 && (sp == std::string::npos || c < sp); }
inline std::string unlist(std::string s) {  // "- a", "* a", "1. a", "2) a"의 목록 표시를 벗긴다
    s = trim(s);
    if (s.size() >= 2 && (s[0] == '-' || s[0] == '*') && s[1] == ' ') return trim(s.substr(2));
    size_t i = 0; while (i < s.size() && isDigit(s[i])) ++i;
    if (i && i + 1 < s.size() && (s[i] == '.' || s[i] == ')') && s[i + 1] == ' ') return trim(s.substr(i + 2));
    return s;
}
// "주제:", "꼴: 비교표|정리 글", "항목: a | b"(비교표일 때, 2~5개), 검색어 2~3개(100바이트 이하).
// 검색어(v3): <검색어>…</검색어> 꼬리표가 있으면 꼬리표만 읽는다. 없으면 "검색어:" 줄과 그 아래 머리 없는 줄을 읽는다.
// 그래도 둘보다 적으면 주제, 항목 이름을 이은 것, 항목 이름 차례로 앱이 채운다(호출 0)
inline Plan parsePlan(const std::string& reply);
// 위키백과에서 읽을 이름: 비교표는 항목 이름, 정리 글은 대상 이름(없으면 주제)
inline std::vector<std::string> wikiNames(const Plan& p) { return p.table ? p.items : std::vector<std::string>{p.subject.empty() ? p.topic : p.subject}; }
inline Plan parsePlan(const std::string& reply) {
    Plan p; bool form = false, tagged = false;
    for (size_t a = reply.find("<검색어>"); a != std::string::npos; a = reply.find("<검색어>", a)) {
        a += std::string("<검색어>").size();
        const size_t e = reply.find("</검색어>", a), nl = reply.find('\n', a);
        if (e == std::string::npos || (nl != std::string::npos && nl < e)) continue;  // 닫지 않았거나 줄을 넘으면 없는 것
        tagged = true; addQuery(p, reply.substr(a, e - a));
    }
    bool underQuery = false;
    size_t at = 0;
    while (at < reply.size()) {
        size_t e = reply.find('\n', at); if (e == std::string::npos) e = reply.size();
        const std::string line = trim(reply.substr(at, e - at)); at = e + 1;
        auto field = [&](const std::string& head, std::string& v) { if (line.rfind(head, 0) != 0) return false; v = trim(line.substr(head.size())); return true; };
        std::string v;
        const bool wasUnder = underQuery; underQuery = false;
        if (field("주제:", v)) { if (p.topic.empty()) p.topic = v; }
        else if (field("이름:", v)) { if (p.subject.empty() && v.size() <= 100) p.subject = unquote(v); }
        else if (field("꼴:", v)) { if (v == "비교표") { p.table = true; form = true; } else if (v == "정리 글") { p.table = false; form = true; } }
        else if (field("항목:", v)) { if (p.items.empty()) for (const std::string& c : cells(v)) if (!c.empty() && p.items.size() < kMaxItems) p.items.push_back(c); }
        else if (field("검색어:", v)) { if (!tagged) addQuery(p, v); underQuery = true; }
        else if (wasUnder && !line.empty() && !headLine(line) && line.find_first_not_of("-=") != std::string::npos) { if (!tagged) addQuery(p, unlist(line)); underQuery = true; }
    }
    if (!p.table) p.items.clear(); else p.subject.clear();
    if (p.queries.size() < kMinQueries && !p.topic.empty()) {
        std::string joined; for (const auto& it : p.items) joined += (joined.empty() ? "" : " ") + it;
        std::vector<std::string> cand = {p.topic, joined}; cand.insert(cand.end(), p.items.begin(), p.items.end());
        for (std::string c : cand) {
            if (p.queries.size() >= kMinQueries) break;
            while (c.size() > 100) c = trim(cutChars(c, chars(c) - 1));
            p.made += addQuery(p, c);
        }
    }
    if (p.topic.empty()) p.error = "주제 줄이 없다";
    else if (!form) p.error = "꼴이 비교표나 정리 글이 아니다";
    else if (p.table && p.items.size() < 2) p.error = "비교 항목이 둘보다 적다";
    else if (p.queries.size() < kMinQueries) p.error = "검색어가 둘보다 적다";
    return p;
}

// ---- 문장의 숫자·연도·로마자 낱말(§4-4 6) ----
// 단위가 붙은 숫자는 단위까지 맞아야 한다. 단위 이름은 영어·한국어·기호를 같은 것으로 본다. '*'로 끝나면 그 글자로 시작하는 말이다
struct UnitKind { const char* name; std::vector<const char*> says; };
inline const std::vector<UnitKind>& unitKinds() {
    static const std::vector<UnitKind> k = {
        {"%", {"%", "percent*", "퍼센트*", "프로"}}, {"℃", {"℃", "°*", "도*", "degree*", "섭씨*"}},
        {"km", {"km", "kilomet*", "킬로미터*"}}, {"cm", {"cm", "centimet*", "센티미터*", "센티*"}}, {"mm", {"mm", "millimet*", "밀리미터*"}}, {"m", {"m", "meter*", "metre*", "미터*"}},
        {"kg", {"kg", "kilogram*", "킬로그램*"}}, {"mg", {"mg", "milligram*", "밀리그램*"}}, {"g", {"g", "gram*", "그램*"}},
        {"tb", {"tb", "테라바이트*"}}, {"gb", {"gb", "기가바이트*"}}, {"mb", {"mb", "메가바이트*"}},
        {"ft", {"ft", "feet", "foot", "피트*"}}, {"mi", {"mi", "mile*", "마일*"}}, {"in", {"inch*", "인치*"}}, {"yd", {"yd", "yard*", "야드*"}}, {"lb", {"lb", "lbs", "pound*", "파운드*"}},
        {"ghz", {"ghz", "기가헤르츠*"}}, {"mhz", {"mhz", "메가헤르츠*"}}, {"kw", {"kw", "킬로와트*"}}, {"w", {"w", "watt*", "와트*"}}, {"mah", {"mah"}}, {"ms", {"ms", "millisecond*", "밀리초*"}},
    };
    return k;
}
inline bool says(const UnitKind& k, const std::string& word) {
    for (const char* s : k.says) {
        const std::string t = s;
        if (!t.empty() && t.back() == '*' ? word.rfind(t.substr(0, t.size() - 1), 0) == 0 : word == t) return true;
    }
    return false;
}
inline const UnitKind* kindOf(const std::string& word) { for (const UnitKind& k : unitKinds()) if (!word.empty() && says(k, word)) return &k; return nullptr; }
// 숫자 뒤(빈칸 하나까지 건너뜀)의 낱말: 로마자, 한글 음절(6개까지), %, ℃, °
inline std::string unitAfter(const std::string& s, size_t i, bool& attached) {
    attached = true;
    if (i < s.size() && (s[i] == ' ' || (s[i] == '-' && i + 1 < s.size() && isAlpha(s[i + 1])))) { ++i; attached = false; }  // "6.5 m", "6.6-meter"
    std::string w;
    if (i < s.size() && isAlpha(s[i])) { while (i < s.size() && isAlpha(s[i])) w += s[i++]; return lowerAscii(w); }
    if (i < s.size() && s[i] == '%') return "%";
    if (s.compare(i, 3, "\xE2\x84\x83") == 0) return "℃";
    if (s.compare(i, 2, "\xC2\xB0") == 0) return "°";
    for (int n = 0; n < 6 && i + 2 < s.size() && static_cast<unsigned char>(s[i]) >= 0xEA && static_cast<unsigned char>(s[i]) <= 0xED; ++n, i += 3) w += s.substr(i, 3);
    return w;
}
inline int monthOf(const std::string& w) {
    static const char* names[] = {"january", "february", "march", "april", "may", "june", "july", "august", "september", "october", "november", "december"};
    for (int i = 0; i < 12; ++i) { const std::string n = names[i]; if (w == n || (w.size() >= 3 && n.rfind(w, 0) == 0 && (w.size() == 3 || w == "sept"))) return i + 1; }
    return 0;
}
// 숫자는 값으로 본다(v3). step 은 문장에 적힌 마지막 자리(8,848.86 → 0.01, 2.5 million → 100,000)
struct Num { double value = 0, step = 1; std::string after; bool attached = false; };  // after: 뒤의 낱말(단위)
struct Marks { std::vector<Num> nums; std::vector<std::string> words; bool approx = false; };  // approx: 반올림 표시가 있다
// 숫자로 읽는 낱말은 이 목록뿐이다
inline double numberWord(const std::string& w) {
    if (w == "centennial" || w == "centenary") return 100;
    if (w == "sesquicentennial") return 150;
    if (w == "bicentennial" || w == "bicentenary") return 200;
    return 0;
}
inline double englishScale(const std::string& w) { return w == "thousand" ? 1e3 : w == "million" ? 1e6 : w == "billion" ? 1e9 : 0; }
inline double koreanScale(const std::string& s, size_t i) {  // 천·만·억·조
    if (s.compare(i, 3, "천") == 0) return 1e3;
    if (s.compare(i, 3, "만") == 0) return 1e4;
    if (s.compare(i, 3, "억") == 0) return 1e8;
    if (s.compare(i, 3, "조") == 0) return 1e12;
    return 0;
}
inline bool hangulAt(const std::string& s, size_t i) { return i + 2 < s.size() && static_cast<unsigned char>(s[i]) >= 0xEA && static_cast<unsigned char>(s[i]) <= 0xED; }
// 반올림 표시: "약"(낱말 앞머리), "쯤", "가량", "정도", about, approximately, around
inline bool approxMark(const std::string& s, const std::vector<std::string>& words) {
    for (const char* w : {"about", "approximately", "around"}) if (std::find(words.begin(), words.end(), w) != words.end()) return true;
    for (const char* k : {"쯤", "가량", "정도"}) if (s.find(k) != std::string::npos) return true;
    for (size_t i = s.find("약"); i != std::string::npos; i = s.find("약", i + 3)) {
        const bool startsWord = i == 0 || !hangulAt(s, i - 3);
        const bool before = i + 3 < s.size() && (s[i + 3] == ' ' || isDigit(s[i + 3]));
        if (startsWord && before) return true;
    }
    return false;
}
inline Marks marks(const std::string& s) {
    Marks m;
    for (size_t i = 0; i < s.size();) {
        if (isAlpha(s[i])) {
            std::string w; while (i < s.size() && (isAlpha(s[i]) || isDigit(s[i]))) w += s[i++];
            const std::string lw = lowerAscii(w);
            if (w.size() >= 2) m.words.push_back(lw);
            if (const int mo = monthOf(lw)) m.nums.push_back({static_cast<double>(mo), 1, "", false});  // 영어 달 이름은 그 달의 숫자로도 본다(12월 = December)
            if (const double nv = numberWord(lw)) m.nums.push_back({nv, 1, "", false});              // centennial = 100
            continue;
        }
        if (!isDigit(s[i])) { ++i; continue; }
        std::string v; size_t group = 0; bool dot = false;
        for (;;) {
            if (i < s.size() && isDigit(s[i])) { v += s[i++]; ++group; continue; }
            const bool next = i + 1 < s.size() && isDigit(s[i + 1]);
            if (i >= s.size()) break;
            if (s[i] == ',' && next) { ++i; group = 0; continue; }
            if (s[i] == '.' && next && !dot) { v += s[i++]; dot = true; continue; }
            // "18 000": 세 자리 이하 뒤의 빈칸 하나와 꼭 세 자리
            if (s[i] == ' ' && !dot && group <= 3 && i + 3 < s.size() && isDigit(s[i + 1]) && isDigit(s[i + 2]) && isDigit(s[i + 3]) && (i + 4 >= s.size() || !isDigit(s[i + 4]))) { ++i; group = 0; continue; }
            break;
        }
        double value = std::atof(v.c_str()), step = 1;
        if (dot) for (size_t k = v.size() - v.find('.') - 1; k; --k) step /= 10;
        // 곱하는 말: 붙은 천·만·억·조(이어 쓴 것까지), 빈칸 하나 뒤의 thousand·million·billion
        bool scaled = false;
        for (double k; (k = koreanScale(s, i)) != 0; i += 3) { value *= k; step *= k; scaled = true; }
        if (!scaled) {
            size_t j = i + (i < s.size() && s[i] == ' ' ? 1 : 0), e = j; while (e < s.size() && isAlpha(s[e])) ++e;
            if (const double k = englishScale(lowerAscii(s.substr(j, e - j)))) { value *= k; step *= k; i = e; }
        }
        bool attached = false;
        const std::string after = unitAfter(s, i, attached);
        if (attached && (after == "st" || after == "nd" || after == "rd" || after == "th")) { m.nums.push_back({value, step, "", true}); i += 2; continue; }  // 서수 21st = 21
        if (attached && !after.empty() && isAlpha(after[0]) && !kindOf(after)) {  // "5G", "4K": 숫자가 아니라 낱말 하나
            m.words.push_back(lowerAscii(v + after)); i += after.size();
            continue;
        }
        m.nums.push_back({value, step, after, attached});
    }
    m.approx = approxMark(s, m.words);
    return m;
}
inline bool sameValue(double a, double b) { return std::fabs(a - b) <= 1e-9 * (std::max)(1.0, std::fabs(a)); }
// 문장의 표시(숫자·낱말)가 모두 그 글에 있는가. 숫자는 같은 값이어야 하고, 단위를 적었으면 같은 단위여야 한다.
// 문장에 반올림 표시가 있으면 글의 값을 문장의 자릿수로 반올림해 같아도 맞다
inline bool covers(const Marks& want, const std::string& text) {
    const Marks have = marks(text);
    for (const std::string& w : want.words) if (std::find(have.words.begin(), have.words.end(), w) == have.words.end()) return false;
    for (const Num& n : want.nums) {
        const UnitKind* k = kindOf(n.after);
        const bool hit = std::any_of(have.nums.begin(), have.nums.end(), [&](const Num& h) {
            if (k && !says(*k, h.after)) return false;
            return sameValue(h.value, n.value) || (want.approx && sameValue(std::round(h.value / n.step) * n.step, n.value));
        });
        if (!hit) return false;
    }
    return true;
}
inline bool empty(const Marks& m) { return m.nums.empty() && m.words.empty(); }

// ---- 쓰기 답과 확인(§4-4 5·6) ----
// 칸이나 문장 하나. body 는 번호를 뺀 글, refs 는 남은 번호
struct Unit { std::string body; std::vector<Ref> refs; bool sourced = false, autoRef = false, mismatch = false, notFound = false; int dropped = 0; };
struct Row { std::string label; std::vector<Unit> cells; };
struct Doc {
    bool table = false;
    std::string title, error;     // error 가 비면 형식이 맞다
    std::vector<std::string> cols;
    std::vector<Row> rows;                    // 표의 행. 첫 칸(비교 대상 이름)은 label 이고 검사하지 않는다
    std::vector<std::vector<Unit>> paras;     // 글의 문단, 표의 요약 줄(문장마다)
    int dropped = 0;                          // 앱이 지운 없는 번호
};
// 번호를 떼어 낸다. 받은 문단(given)에 없는 번호는 지우고 센다. "[1-2, 3-1]"은 나눠 본다. 번호 모양이 아닌 대괄호는 글로 둔다
inline Unit unitOf(const std::string& raw, const std::map<Ref, std::string>& given) {
    Unit u; std::string out;
    for (size_t i = 0; i < raw.size();) {
        const size_t close = raw[i] == '[' ? raw.find(']', i) : std::string::npos;
        const std::string in = close == std::string::npos ? std::string() : raw.substr(i + 1, close - i - 1);
        if (!refGroup(in)) { out += raw[i++]; continue; }
        for (const std::string& one : cells([&] { std::string t = in; std::replace(t.begin(), t.end(), ',', '|'); return t; }())) {
            const size_t dash = one.find('-');
            Ref r{0, 0};
            if (dash != std::string::npos && dash && dash + 1 < one.size() && one.size() <= 9 && one.find('-', dash + 1) == std::string::npos && one.find(' ') == std::string::npos)
                r = {std::stoi(one.substr(0, dash)), std::stoi(one.substr(dash + 1))};
            if (given.count(r)) { if (std::find(u.refs.begin(), u.refs.end(), r) == u.refs.end()) u.refs.push_back(r); }
            else if (!one.empty()) ++u.dropped;
        }
        while (!out.empty() && out.back() == ' ') out.pop_back();
        i = close + 1;
    }
    u.body = trim(out);
    std::string bare = u.body;
    while (!bare.empty() && (bare.back() == '.' || bare.back() == ' ')) bare.pop_back();
    if (bare.empty() || trim(bare) == kNotFound) { u.body = kNotFound; u.refs.clear(); u.notFound = true; }
    return u;
}
inline std::string unitText(const Unit& u) {
    if (u.notFound) return kNotFound;
    if (!u.sourced) return u.body + " " + kUnsourced;
    std::string s = u.body;
    for (const Ref& r : u.refs) s += " " + label(r);
    return s;
}
constexpr size_t kMaxRows = 5;
// 표: "제목:", "열: 항목 | a | b", "행: 이름 | 값 [p-k] | 값 [p-k]"(5개까지), "요약: 문장 [p-k]". 글: "제목:", "문단: 문장 [p-k]. 문장 [p-k]."
// 행의 칸이 열보다 적으면 "못 찾음"으로 채우고, 많으면 형식 오류다
inline Doc parseDoc(const std::string& reply, bool table, const std::map<Ref, std::string>& given) {
    Doc d; d.table = table;
    size_t p = 0;
    while (p < reply.size()) {
        size_t e = reply.find('\n', p); if (e == std::string::npos) e = reply.size();
        const std::string line = trim(reply.substr(p, e - p)); p = e + 1;
        auto field = [&](const std::string& head, std::string& v) { if (line.rfind(head, 0) != 0) return false; v = trim(line.substr(head.size())); return true; };
        std::string v;
        if (field("제목:", v)) { if (d.title.empty()) d.title = unitOf(v, given).body; }
        else if (table && field("열:", v)) { if (d.cols.empty()) d.cols = cells(v); }
        else if (table && field("행:", v)) {
            std::vector<std::string> cs = cells(v);
            if (d.cols.empty()) { d.error = "열 줄보다 행 줄이 먼저 왔다"; return d; }
            if (cs.size() > d.cols.size()) { d.error = "행의 칸이 열보다 많다"; return d; }
            if (d.rows.size() >= kMaxRows) { d.error = "행이 5개를 넘는다"; return d; }
            cs.resize(d.cols.size());
            Row r; r.label = unitOf(cs[0], given).body;
            for (size_t i = 1; i < cs.size(); ++i) { r.cells.push_back(unitOf(cs[i], given)); d.dropped += r.cells.back().dropped; }
            d.rows.push_back(r);
        } else if (field(table ? "요약:" : "문단:", v)) {
            std::vector<Unit> line_;
            for (const std::string& s : sentences(v)) { line_.push_back(unitOf(s, given)); d.dropped += line_.back().dropped; }
            if (!line_.empty()) d.paras.push_back(line_);
        }
    }
    if (d.title.empty()) d.error = "제목 줄이 없다";
    else if (table && (d.cols.size() < 2 || d.rows.empty())) d.error = "표의 열·행 줄이 없다";
    else if (!table && d.paras.empty()) d.error = "문단 줄이 없다";
    return d;
}
// 줄(표의 행 하나, 글의 문단 하나, 요약 줄 하나)마다 본다
template <class F> void eachLine(Doc& d, F f) { for (Row& r : d.rows) f(r.cells); for (auto& l : d.paras) f(l); }
template <class F> void eachUnit(const Doc& d, F f) { for (const Row& r : d.rows) for (const Unit& u : r.cells) f(u); for (const auto& l : d.paras) for (const Unit& u : l) f(u); }

// 앱이 확인한다(§4-4 6).
// 1) 번호가 있으면 문장의 숫자·연도·로마자 낱말이 그 번호 문단(여럿이면 합친 글)에 모두 있어야 한다. 하나라도 없으면 번호를 떼고 "출처 확인 안 됨".
// 2) 번호가 없으면 이 글에서 1)을 통과한 번호 가운데, 그 문장의 표시가 모두 든 문단 하나의 번호를 붙인다. 같은 줄의 번호(뒤쪽 먼저)를 먼저 보고, 없으면 글 전체를 본다.
//    표시가 없는 문장은 같은 줄의 번호가 하나뿐일 때만 그 번호를 붙인다(문단 끝에 번호를 한 번만 단 경우). 그 밖에는 "출처 확인 안 됨".
inline void verify(Doc& d, const std::map<Ref, std::string>& given) {
    std::vector<Ref> good;  // 1)을 통과한 번호, 글 차례
    eachLine(d, [&](std::vector<Unit>& line) {
        for (Unit& u : line) {
            if (u.notFound || u.refs.empty()) continue;
            std::string text; for (const Ref& r : u.refs) text += given.at(r) + "\n";
            if (covers(marks(u.body), text)) { u.sourced = true; for (const Ref& r : u.refs) if (std::find(good.begin(), good.end(), r) == good.end()) good.push_back(r); }
            else { u.mismatch = true; u.refs.clear(); }
        }
    });
    eachLine(d, [&](std::vector<Unit>& line) {
        for (size_t i = 0; i < line.size(); ++i) {
            Unit& u = line[i];
            if (u.notFound || u.sourced || u.mismatch) continue;
            std::vector<Ref> sameLine;  // 같은 줄에서 통과한 번호: 뒤쪽 먼저
            for (size_t j = i + 1; j < line.size(); ++j) if (line[j].sourced && !line[j].autoRef) for (const Ref& r : line[j].refs) if (std::find(sameLine.begin(), sameLine.end(), r) == sameLine.end()) sameLine.push_back(r);
            for (size_t j = 0; j < i; ++j) if (line[j].sourced && !line[j].autoRef) for (const Ref& r : line[j].refs) if (std::find(sameLine.begin(), sameLine.end(), r) == sameLine.end()) sameLine.push_back(r);
            const Marks m = marks(u.body);
            if (empty(m)) {
                if (sameLine.size() == 1) { u.refs = sameLine; u.sourced = u.autoRef = true; }
                continue;
            }
            for (const std::vector<Ref>* tier : {&sameLine, &good}) {
                for (const Ref& r : *tier) if (covers(m, given.at(r))) { u.refs = {r}; u.sourced = u.autoRef = true; break; }
                if (u.sourced) break;
            }
        }
    });
}
// 문서를 만들 만한가: 출처가 남은 칸·문장이 하나라도 있다
inline bool usable(const Doc& d) { bool any = false; eachUnit(d, [&](const Unit& u) { any = any || u.sourced; }); return any; }

// 출처 페이지 번호를 처음 쓰인 차례로 1부터 다시 매긴다. 돌려주는 값은 새 번호 차례의 옛 페이지 번호
inline std::vector<int> renumber(Doc& d) {
    std::vector<int> order;
    eachUnit(d, [&](const Unit& u) { for (const Ref& r : u.refs) if (std::find(order.begin(), order.end(), r.first) == order.end()) order.push_back(r.first); });
    eachLine(d, [&](std::vector<Unit>& line) {
        for (Unit& u : line) for (Ref& r : u.refs) r.first = static_cast<int>(std::find(order.begin(), order.end(), r.first) - order.begin()) + 1;
    });
    return order;
}

// ---- HTML(§4-4 7: 스크립트·외부 그림 없음, 웹에서 온 글은 글자로만) ----
constexpr size_t kMaxHtmlBytes = 1024 * 1024;
inline std::string esc(const std::string& s) {
    std::string o;
    for (char c : s) switch (c) { case '&': o += "&amp;"; break; case '<': o += "&lt;"; break; case '>': o += "&gt;"; break; case '"': o += "&quot;"; break; case '\'': o += "&#39;"; break; default: o += c; }
    return o;
}
inline std::string unitHtml(const Unit& u) {
    if (u.notFound) return esc(kNotFound);
    if (!u.sourced) return esc(u.body) + " <em>" + esc(kUnsourced) + "</em>";
    std::string h = esc(u.body);
    for (const Ref& r : u.refs) h += " <a href=\"#s" + std::to_string(r.first) + "\">" + label(r) + "</a>";
    return h;
}
struct Source { std::string url; std::vector<std::string> quotes; };  // 새 번호 차례. quotes 는 쓰인 문단의 원문(두 문장까지)
struct Failed { std::string url, why; };
// urlOk: 출처 주소로 링크를 걸어도 되는가(제품의 chatgpt::webAddress). 아니면 글자로만 둔다
template <class UrlOk> std::string html(const Doc& d, const std::string& date, const std::vector<std::string>& queries, const std::vector<Source>& sources, const std::vector<std::string>& read, const std::vector<Failed>& failed, UrlOk urlOk) {
    auto link = [&](const std::string& u) { return urlOk(u) ? "<a href=\"" + esc(u) + "\" rel=\"noreferrer\">" + esc(u) + "</a>" : esc(u); };
    std::string h = "<!DOCTYPE html>\n<html lang=\"ko\"><head><meta charset=\"utf-8\">"
        "<meta http-equiv=\"Content-Security-Policy\" content=\"default-src 'none'; style-src 'unsafe-inline'\">"
        "<title>" + esc(d.title) + "</title><style>body{font-family:sans-serif;max-width:60rem;margin:2rem auto;line-height:1.6}"
        "table{border-collapse:collapse}th,td{border:1px solid #999;padding:.4rem;vertical-align:top}em{color:#a33}blockquote{color:#555;margin:.2rem 0 .6rem 1rem}</style></head><body>\n";
    h += "<h1>" + esc(d.title) + "</h1>\n<p>조사한 날: " + esc(date) + "<br>검색어: ";
    for (size_t i = 0; i < queries.size(); ++i) h += (i ? ", " : "") + esc(queries[i]);
    h += "</p>\n";
    if (d.table) {
        h += "<table><tr>";
        for (const std::string& c : d.cols) h += "<th>" + esc(c) + "</th>";
        h += "</tr>\n";
        for (const Row& r : d.rows) { h += "<tr><th>" + esc(r.label) + "</th>"; for (const Unit& u : r.cells) h += "<td>" + unitHtml(u) + "</td>"; h += "</tr>\n"; }
        h += "</table>\n";
    }
    for (const auto& l : d.paras) { h += "<p>"; for (size_t i = 0; i < l.size(); ++i) h += (i ? " " : "") + unitHtml(l[i]); h += "</p>\n"; }
    h += "<h2>출처</h2>\n<ol>\n";
    for (size_t i = 0; i < sources.size(); ++i) {
        h += "<li id=\"s" + std::to_string(i + 1) + "\">" + link(sources[i].url);
        for (const std::string& q : sources[i].quotes) h += "<blockquote>" + esc(q) + "</blockquote>";
        h += "</li>\n";
    }
    h += "</ol>\n<h2>읽은 페이지</h2>\n<ul>\n";
    for (const std::string& u : read) h += "<li>" + link(u) + "</li>\n";
    h += "</ul>\n";
    if (!failed.empty()) {
        h += "<h2>못 연 페이지</h2>\n<ul>\n";
        for (const Failed& f : failed) h += "<li>" + esc(f.url) + " (" + esc(f.why) + ")</li>\n";
        h += "</ul>\n";
    }
    h += "</body></html>\n";
    return h;
}
// 출처마다 원문 두 문장까지: 쓰인 문단들의 첫 문장을 차례로
inline std::vector<std::string> quotesFor(const std::vector<Ref>& used, const std::map<Ref, std::string>& given) {
    std::vector<std::string> out;
    for (const Ref& r : used) { if (out.size() >= 2) break; const auto ss = sentences(given.at(r)); if (!ss.empty()) out.push_back(ss[0]); }
    return out;
}

// 파일 이름: 제목에서 Windows 가 받지 않는 글자를 빼고 60바이트 안으로. 비면 "조사"
inline std::string fileStem(const std::string& title) {
    std::string o;
    for (unsigned char c : title) { if (c < 0x20 || std::string("<>:\"/\\|?*").find(static_cast<char>(c)) != std::string::npos) continue; o += static_cast<char>(c); }
    o = trim(o);
    while (!o.empty() && (o.back() == '.' || o.back() == ' ')) o.pop_back();
    if (o.size() > 60) { size_t n = 60; while (n && (static_cast<unsigned char>(o[n]) & 0xC0) == 0x80) --n; o.resize(n); o = trim(o); }
    return o.empty() ? "조사" : o;
}
template <class Exists> std::string freeName(const std::string& stem, Exists exists) {
    std::string n = stem + ".html";
    for (int i = 2; exists(n) && i < 1000; ++i) n = stem + " (" + std::to_string(i) + ").html";
    return n;
}

// ---- 판정(README 의 규칙) ----
struct Fact { std::string name; std::vector<std::string> words; };
inline std::vector<Fact> parseFacts(const std::string& s) {  // "이름=낱말/낱말 ; 이름=낱말"
    std::vector<Fact> out; size_t p = 0;
    while (p <= s.size()) {
        size_t e = s.find(';', p); if (e == std::string::npos) e = s.size();
        const std::string one = trim(s.substr(p, e - p)); p = e + 1;
        const size_t eq = one.find('=');
        if (eq == std::string::npos) continue;
        Fact f{trim(one.substr(0, eq)), {}};
        const std::string ws = one.substr(eq + 1); size_t q = 0;
        while (q <= ws.size()) { size_t z = ws.find('/', q); if (z == std::string::npos) z = ws.size(); const std::string w = trim(ws.substr(q, z - q)); if (!w.empty()) f.words.push_back(w); q = z + 1; }
        if (!f.words.empty()) out.push_back(f);
    }
    return out;
}
// 사실마다 들어갔는가. strict 면 출처가 남은 칸·문장만, 아니면 모든 칸·문장과 표의 행 이름
inline std::vector<bool> factHits(const Doc& d, const std::vector<Fact>& facts, bool strict) {
    std::string body;
    eachUnit(d, [&](const Unit& u) { if (!u.notFound && (!strict || u.sourced)) body += lowerAscii(u.body) + "\n"; });
    if (!strict) for (const Row& r : d.rows) body += lowerAscii(r.label) + "\n";
    std::vector<bool> out;
    for (const Fact& f : facts) out.push_back(std::any_of(f.words.begin(), f.words.end(), [&](const std::string& w) { return body.find(lowerAscii(w)) != std::string::npos; }));
    return out;
}
inline size_t needed(size_t facts) { return (facts * 8 + 9) / 10; }  // 80% 올림
// 출처 대조할 칸·문장 5개: 출처가 남은 것 가운데 차례대로 고르게 나눈 자리
inline std::vector<Unit> pickForCheck(const Doc& d, size_t n = 5) {
    std::vector<Unit> all;
    eachUnit(d, [&](const Unit& u) { if (u.sourced) all.push_back(u); });
    if (all.size() <= n) return all;
    std::vector<Unit> out;
    for (size_t i = 0; i < n; ++i) out.push_back(all[(i * (all.size() - 1) + (n - 1) / 2) / (n - 1)]);
    return out;
}

}  // namespace research
