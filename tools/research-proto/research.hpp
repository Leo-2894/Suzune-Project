#pragma once
// 조사 문서 시제품(Issue #142 순서 0, 4-4)의 앱 쪽 처리. 모델·웹·파일을 부르지 않는 순수 함수만 둔다(시험 대상).
#include <algorithm>
#include <string>
#include <vector>

namespace research {

constexpr const char* kUnsourced = "(출처 확인 안 됨)";
constexpr const char* kNotFound = "못 찾음";

inline std::string trim(const std::string& s) {
    const size_t a = s.find_first_not_of(" \t\r\n"), b = s.find_last_not_of(" \t\r\n");
    return a == std::string::npos ? std::string() : s.substr(a, b - a + 1);
}

// 표의 칸이나 글의 문장 하나를 검사한 결과
struct Unit { std::string text; std::vector<int> refs; bool sourced = false; int dropped = 0; };

// 출처 번호 검사(명세 §4-4 4): 1~sources 밖의 번호는 지우고, 남은 번호가 없으면 "출처 확인 안 됨"을 붙인다.
// 빈칸이나 "못 찾음"은 "못 찾음"으로 두고 출처를 요구하지 않는다. "[1, 2]"처럼 묶은 번호는 "[1] [2]"로 나눈다.
// OpenJarvis renumber_citations 는 없는 번호를 글에 그대로 남긴다. 여기서는 지운다(명세 §2-1).
inline Unit checkUnit(const std::string& raw, size_t sources) {
    Unit u;
    std::string out;
    for (size_t i = 0; i < raw.size();) {
        const size_t close = raw[i] == '[' ? raw.find(']', i) : std::string::npos;
        const std::string inside = close == std::string::npos ? std::string() : raw.substr(i + 1, close - i - 1);
        if (inside.empty() || inside.find_first_not_of("0123456789, ") != std::string::npos || inside.find_first_of("0123456789") == std::string::npos) {
            out += raw[i++];
            continue;
        }
        std::string kept;
        for (size_t p = 0; p < inside.size();) {
            const size_t q = inside.find_first_of("0123456789", p);
            if (q == std::string::npos) break;
            const size_t e = inside.find_first_not_of("0123456789", q);
            const std::string digits = inside.substr(q, e == std::string::npos ? std::string::npos : e - q);
            const int n = digits.size() > 4 ? 0 : std::stoi(digits);
            if (n >= 1 && static_cast<size_t>(n) <= sources) {
                kept += (kept.empty() ? "[" : " [") + std::to_string(n) + "]";
                if (std::find(u.refs.begin(), u.refs.end(), n) == u.refs.end()) u.refs.push_back(n);
            } else ++u.dropped;
            p = e == std::string::npos ? inside.size() : e;
        }
        if (kept.empty()) { while (!out.empty() && (out.back() == ' ' || out.back() == '\t')) out.pop_back(); }
        else out += kept;
        i = close + 1;
    }
    out = trim(out);
    std::string bare = out;
    while (!bare.empty() && (bare.back() == '.' || bare.back() == ' ')) bare.pop_back();
    if (bare.empty() || trim(bare) == kNotFound) { u.text = kNotFound; u.refs.clear(); return u; }
    u.sourced = !u.refs.empty();
    u.text = u.sourced ? out : out + " " + kUnsourced;
    return u;
}

// ---- 자료: 검색 결과에 앱이 번호를 붙인다(명세 §4-4 3) ----
inline std::string bareUrl(std::string u) {  // 검색 도구가 붙이는 추적 인자를 뗀다
    for (const char* t : {"?utm_source=openai", "&utm_source=openai"}) if (const size_t p = u.find(t); p != std::string::npos) u.erase(p, std::string(t).size());
    return u;
}
struct Material { std::vector<std::string> urls; std::string text; };
// 검색 결과 하나를 자료에 더한다. 출처 주소마다 번호를 정하고(이미 있는 주소는 그 번호), 결과 글의 마크다운 링크 [이름](주소)를 그 번호 [n]으로 바꾼다.
// 출처 목록에 없는 주소의 링크는 번호 없이 이름만 남긴다. 링크를 감싼 괄호 "([이름](주소))"도 함께 바꾼다.
inline void addSearch(Material& m, const std::string& query, const std::string& text, const std::vector<std::string>& sources) {
    auto number = [&](const std::string& url) {
        const std::string b = bareUrl(url);
        for (size_t i = 0; i < m.urls.size(); ++i) if (m.urls[i] == b) return static_cast<int>(i + 1);
        m.urls.push_back(b); return static_cast<int>(m.urls.size());
    };
    std::vector<std::string> known;
    for (const auto& s : sources) { known.push_back(bareUrl(s)); number(s); }
    std::string out;
    for (size_t i = 0; i < text.size();) {
        const bool wrapped = text.compare(i, 2, "([") == 0;
        const size_t open = wrapped ? i + 1 : i;
        const size_t mid = text[open] == '[' ? text.find("](", open) : std::string::npos;
        const size_t end = mid == std::string::npos ? std::string::npos : text.find(')', mid + 2);
        if (mid == std::string::npos || end == std::string::npos || text.find('\n', open) < end) { out += text[i++]; continue; }
        const std::string label = text.substr(open + 1, mid - open - 1), url = text.substr(mid + 2, end - mid - 2);
        const bool listed = std::find(known.begin(), known.end(), bareUrl(url)) != known.end();
        out += listed ? "[" + std::to_string(number(url)) + "]" : label;
        i = end + 1;
        if (wrapped && i < text.size() && text[i] == ')') ++i;
    }
    m.text += "## 검색: " + query + "\n" + out + "\n\n";
}
inline std::string materialText(const Material& m) {
    std::string s = m.text + "## 출처 목록\n";
    for (size_t i = 0; i < m.urls.size(); ++i) s += "[" + std::to_string(i + 1) + "] " + m.urls[i] + "\n";
    return s;
}

// ---- 모델의 답 읽기 ----
constexpr size_t kMaxQueries = 2;  // 시제품 몫(주제마다 호출 4회)에 맞춘 검색 수. 제품 상한은 3(§4-4 2)
// "검색어: ..." 줄을 최대 kMaxQueries 개. 따옴표를 떼고 100바이트를 넘는 줄은 버린다
inline std::vector<std::string> parseQueries(const std::string& reply) {
    std::vector<std::string> out;
    size_t p = 0;
    while (p < reply.size() && out.size() < kMaxQueries) {
        size_t e = reply.find('\n', p); if (e == std::string::npos) e = reply.size();
        std::string line = trim(reply.substr(p, e - p)); p = e + 1;
        const std::string head = "검색어:";
        if (line.rfind(head, 0) != 0) continue;
        line = trim(line.substr(head.size()));
        if (line.size() >= 2 && line.front() == '"' && line.back() == '"') line = trim(line.substr(1, line.size() - 2));
        if (!line.empty() && line.size() <= 100 && std::find(out.begin(), out.end(), line) == out.end()) out.push_back(line);
    }
    return out;
}

// 문장 나누기: . ! ? 뒤에 공백이나 끝이 오면 끊는다. 마침표 뒤에 붙은 번호 "[1]"은 앞 문장에 붙인다. "6.5m"처럼 뒤에 글자가 붙은 점은 끊지 않는다
inline std::vector<std::string> sentences(const std::string& para) {
    std::vector<std::string> out; std::string cur;
    for (size_t i = 0; i < para.size(); ++i) {
        cur += para[i];
        if (para[i] != '.' && para[i] != '!' && para[i] != '?') continue;
        size_t j = i + 1;
        for (;;) {  // 뒤따르는 공백과 번호 묶음을 먹는다
            size_t k = j; while (k < para.size() && para[k] == ' ') ++k;
            if (k < para.size() && para[k] == '[') { const size_t c = para.find(']', k); if (c != std::string::npos && para.substr(k + 1, c - k - 1).find_first_not_of("0123456789, ") == std::string::npos) { j = c + 1; continue; } }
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

struct Doc {
    bool table = false;
    std::string title;
    std::vector<std::string> cols;
    std::vector<std::vector<Unit>> rows;     // 표의 행(칸마다 검사함)
    std::vector<std::vector<Unit>> paras;    // 글의 문단, 표의 요약(문장마다 검사함)
    std::vector<std::string> urls;           // 문서에 남은 출처. 번호 n 은 urls[n-1]
    int dropped = 0;                         // 앱이 지운 없는 번호의 수
    std::string error;                       // 형식 오류(비면 정상)
};
inline std::vector<std::string> cells(const std::string& line) {
    std::vector<std::string> out; size_t p = 0;
    for (;;) { const size_t e = line.find('|', p); out.push_back(trim(line.substr(p, e == std::string::npos ? std::string::npos : e - p))); if (e == std::string::npos) break; p = e + 1; }
    return out;
}
constexpr size_t kMaxRows = 5;  // 비교 항목 상한(§4-4 1)
// 쓰기 답을 읽어 검사한다. 표: "제목:", "열: a | b", "행: x [1] | y [2]"(5개까지), "요약: 문장". 글: "제목:", "문단: 문장".
// 행의 칸이 열보다 적으면 "못 찾음"으로 채우고, 많으면 형식 오류다. 번호 검사(checkUnit)는 칸과 문장마다 한다.
inline Doc parseDoc(const std::string& reply, bool table, size_t sources) {
    Doc d; d.table = table;
    size_t p = 0;
    while (p < reply.size()) {
        size_t e = reply.find('\n', p); if (e == std::string::npos) e = reply.size();
        const std::string line = trim(reply.substr(p, e - p)); p = e + 1;
        auto field = [&](const std::string& head, std::string& v) { if (line.rfind(head, 0) != 0) return false; v = trim(line.substr(head.size())); return true; };
        std::string v;
        if (field("제목:", v)) { if (d.title.empty()) d.title = v; }
        else if (table && field("열:", v)) { if (d.cols.empty()) d.cols = cells(v); }
        else if (table && field("행:", v)) {
            std::vector<std::string> cs = cells(v);
            if (d.cols.empty()) { d.error = "열 줄보다 행 줄이 먼저 왔다"; return d; }
            if (cs.size() > d.cols.size()) { d.error = "행의 칸이 열보다 많다"; return d; }
            if (d.rows.size() >= kMaxRows) { d.error = "행이 5개를 넘는다"; return d; }
            cs.resize(d.cols.size());
            std::vector<Unit> row;
            for (const auto& c : cs) { row.push_back(checkUnit(c, sources)); d.dropped += row.back().dropped; }
            d.rows.push_back(row);
        } else if (field(table ? "요약:" : "문단:", v)) {
            std::vector<Unit> para;
            for (const auto& s : sentences(v)) { para.push_back(checkUnit(s, sources)); d.dropped += para.back().dropped; }
            if (!para.empty()) d.paras.push_back(para);
        }
    }
    if (d.title.empty()) d.error = "제목 줄이 없다";
    else if (table && (d.cols.size() < 2 || d.rows.empty())) d.error = "표의 열·행 줄이 없다";
    else if (!table && d.paras.empty()) d.error = "문단 줄이 없다";
    return d;
}

// 칸·문장을 문서 차례(표의 행, 그다음 문단)로 하나씩 본다
template <class F> void eachUnit(Doc& d, F f) { for (auto& r : d.rows) for (auto& u : r) f(u); for (auto& p : d.paras) for (auto& u : p) f(u); }
template <class F> void eachUnit(const Doc& d, F f) { for (const auto& r : d.rows) for (const auto& u : r) f(u); for (const auto& p : d.paras) for (const auto& u : p) f(u); }

// 처음 쓰인 차례로 번호를 1부터 다시 매기고, 쓰이지 않은 출처는 뺀다(OpenJarvis renumber_citations 와 같은 규칙)
inline void renumber(Doc& d, const std::vector<std::string>& urls) {
    std::vector<int> order;
    eachUnit(d, [&](const Unit& u) { for (int n : u.refs) if (std::find(order.begin(), order.end(), n) == order.end()) order.push_back(n); });
    auto now = [&](int old) { return static_cast<int>(std::find(order.begin(), order.end(), old) - order.begin()) + 1; };
    eachUnit(d, [&](Unit& u) {
        std::string t;
        for (size_t i = 0; i < u.text.size();) {
            const size_t c = u.text[i] == '[' ? u.text.find(']', i) : std::string::npos;
            const std::string in = c == std::string::npos ? std::string() : u.text.substr(i + 1, c - i - 1);
            if (!in.empty() && in.size() <= 4 && in.find_first_not_of("0123456789") == std::string::npos) { t += "[" + std::to_string(now(std::stoi(in))) + "]"; i = c + 1; }
            else t += u.text[i++];
        }
        u.text = t;
        for (int& n : u.refs) n = now(n);
    });
    d.urls.clear();
    for (int n : order) d.urls.push_back(urls[static_cast<size_t>(n - 1)]);
}

// ---- HTML(명세 §4-4: 스크립트·외부 그림 없음, 웹에서 온 글은 글자로만) ----
constexpr size_t kMaxHtmlBytes = 1024 * 1024;
inline std::string esc(const std::string& s) {
    std::string o;
    for (char c : s) switch (c) { case '&': o += "&amp;"; break; case '<': o += "&lt;"; break; case '>': o += "&gt;"; break; case '"': o += "&quot;"; break; case '\'': o += "&#39;"; break; default: o += c; }
    return o;
}
// 칸·문장의 글을 이스케이프한 뒤, 번호 "[n]"만 문서 안의 출처 항목으로 잇는다
inline std::string unitHtml(const Unit& u) {
    std::string e = esc(u.text), o;
    for (size_t i = 0; i < e.size();) {
        const size_t c = e[i] == '[' ? e.find(']', i) : std::string::npos;
        const std::string in = c == std::string::npos ? std::string() : e.substr(i + 1, c - i - 1);
        if (!in.empty() && in.size() <= 4 && in.find_first_not_of("0123456789") == std::string::npos) { o += "<a href=\"#s" + in + "\">[" + in + "]</a>"; i = c + 1; }
        else o += e[i++];
    }
    return o;
}
// urlOk: 출처 주소로 링크를 걸어도 되는가(제품의 chatgpt::webAddress). 아니면 글자로만 둔다
template <class UrlOk> std::string html(const Doc& d, const std::string& date, const std::vector<std::string>& queries, UrlOk urlOk) {
    std::string h = "<!DOCTYPE html>\n<html lang=\"ko\"><head><meta charset=\"utf-8\">"
        "<meta http-equiv=\"Content-Security-Policy\" content=\"default-src 'none'; style-src 'unsafe-inline'\">"
        "<title>" + esc(d.title) + "</title><style>body{font-family:sans-serif;max-width:60rem;margin:2rem auto;line-height:1.6}"
        "table{border-collapse:collapse}th,td{border:1px solid #999;padding:.4rem;vertical-align:top}</style></head><body>\n";
    h += "<h1>" + esc(d.title) + "</h1>\n<p>조사한 날: " + esc(date) + "<br>검색어: ";
    for (size_t i = 0; i < queries.size(); ++i) h += (i ? ", " : "") + esc(queries[i]);
    h += "</p>\n";
    if (d.table) {
        h += "<table><tr>";
        for (const auto& c : d.cols) h += "<th>" + esc(c) + "</th>";
        h += "</tr>\n";
        for (const auto& r : d.rows) { h += "<tr>"; for (const auto& u : r) h += "<td>" + unitHtml(u) + "</td>"; h += "</tr>\n"; }
        h += "</table>\n";
    }
    for (const auto& p : d.paras) { h += "<p>"; for (size_t i = 0; i < p.size(); ++i) h += (i ? " " : "") + unitHtml(p[i]); h += "</p>\n"; }
    h += "<h2>출처</h2>\n<ol>\n";
    for (size_t i = 0; i < d.urls.size(); ++i) {
        const std::string id = "s" + std::to_string(i + 1);
        h += "<li id=\"" + id + "\">" + (urlOk(d.urls[i]) ? "<a href=\"" + esc(d.urls[i]) + "\" rel=\"noreferrer\">" + esc(d.urls[i]) + "</a>" : esc(d.urls[i])) + "</li>\n";
    }
    h += "</ol>\n</body></html>\n";
    return h;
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
// 같은 이름이 있으면 " (2)", " (3)" … 을 붙인 이름. exists 는 그 이름의 파일이 있는가
template <class Exists> std::string freeName(const std::string& stem, Exists exists) {
    std::string n = stem + ".html";
    for (int i = 2; exists(n) && i < 1000; ++i) n = stem + " (" + std::to_string(i) + ").html";
    return n;
}

// ---- 판정(README 의 규칙) ----
struct Fact { std::string name; std::vector<std::string> words; };
// "이름=낱말/낱말 ; 이름=낱말" 꼴
inline std::vector<Fact> parseFacts(const std::string& s) {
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
inline std::string lowerAscii(std::string s) { for (char& c : s) if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a'); return s; }
inline std::string withoutRefs(const std::string& t) {  // 번호 "[18]"이 낱말 "18"로 잡히지 않게 번호를 뺀다
    std::string o;
    for (size_t i = 0; i < t.size();) {
        const size_t c = t[i] == '[' ? t.find(']', i) : std::string::npos;
        if (c != std::string::npos && c > i + 1 && t.substr(i + 1, c - i - 1).find_first_not_of("0123456789") == std::string::npos) { i = c + 1; continue; }
        o += t[i++];
    }
    return o;
}
// 사실마다 들어갔는가. strict 면 출처가 남은 칸·문장만, 아니면 모든 칸·문장(표의 열 이름은 세지 않는다)
inline std::vector<bool> factHits(const Doc& d, const std::vector<Fact>& facts, bool strict) {
    std::string body;
    eachUnit(d, [&](const Unit& u) { if (!strict || u.sourced) body += lowerAscii(withoutRefs(u.text)) + "\n"; });
    std::vector<bool> out;
    for (const auto& f : facts) out.push_back(std::any_of(f.words.begin(), f.words.end(), [&](const std::string& w) { return body.find(lowerAscii(w)) != std::string::npos; }));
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
