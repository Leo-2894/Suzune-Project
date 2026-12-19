#pragma once
// 사이트가 적어 둔 정보 읽기(Issue #144 v6 §3-3 1겹). 창, 네트워크, 모델을 쓰지 않는 순수 함수만 둔다(시험 대상).
#include <algorithm>
#include <cstdlib>
#include <map>
#include <cctype>
#include <set>
#include <string>
#include <utility>
#include <vector>

namespace meta {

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
inline bool isSpace(char c) { return c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '\f'; }

// ---- 태그 ----
// '<' 자리의 태그 하나. 속성 값은 '=' 뒤의 따옴표로 감싼 것을 통째로 읽어, 그 안의 '>'가 태그를 끝내지 않는다(B 판정 7863536917 제한 1)
struct Tag { std::string name; bool closing = false, selfClosed = false; std::vector<std::pair<std::string, std::string>> attrs; size_t end = 0; };  // end: '>' 다음
inline const std::string* attr(const Tag& t, const std::string& name) { for (const auto& a : t.attrs) if (a.first == name) return &a.second; return nullptr; }
inline bool parseTag(const std::string& h, size_t i, Tag& t) {
    t = Tag{}; size_t j = i + 1;
    if (j < h.size() && h[j] == '/') { t.closing = true; ++j; }
    const size_t n0 = j;
    while (j < h.size() && (isAlpha(h[j]) || (j > n0 && (isDigit(h[j]) || h[j] == '-' || h[j] == ':')))) ++j;
    t.name = lowerAscii(h.substr(n0, j - n0));
    if (t.name.empty()) return false;  // "a < b" 같은 글
    while (j < h.size()) {
        if (h[j] == '>') { t.end = j + 1; return true; }
        if (isSpace(h[j])) { ++j; continue; }
        if (h[j] == '/') { t.selfClosed = j + 1 < h.size() && h[j + 1] == '>'; ++j; continue; }
        const size_t a0 = j;
        while (j < h.size() && !isSpace(h[j]) && h[j] != '/' && h[j] != '>' && (h[j] != '=' || j == a0)) ++j;
        std::string name = lowerAscii(h.substr(a0, j - a0)), val;
        size_t k = j; while (k < h.size() && isSpace(h[k])) ++k;
        if (k < h.size() && h[k] == '=') {
            ++k; while (k < h.size() && isSpace(h[k])) ++k;
            if (k < h.size() && (h[k] == '"' || h[k] == '\'')) {
                const size_t e = h.find(h[k], k + 1);
                if (e == std::string::npos) return false;
                val = h.substr(k + 1, e - k - 1); j = e + 1;
            } else { const size_t v0 = k; while (k < h.size() && !isSpace(h[k]) && h[k] != '>') ++k; val = h.substr(v0, k - v0); j = k; }
        }
        t.attrs.emplace_back(name, plainText(val));
    }
    return false;
}
// 안의 글을 HTML 로 읽지 않는 요소
inline bool rawText(const std::string& tag) { return tag == "script" || tag == "style" || tag == "textarea" || tag == "title" || tag == "xmp" || tag == "noscript" || tag == "iframe" || tag == "noembed" || tag == "noframes" || tag == "plaintext"; }
inline bool voidTag(const std::string& tag) {
    static const std::set<std::string> v = {"area", "base", "br", "col", "embed", "hr", "img", "input", "link", "meta", "param", "source", "track", "wbr"};
    return v.count(tag) != 0;
}
// from 부터 </tag 의 '>' 다음. 없으면 끝
inline size_t afterClose(const std::string& lo, size_t from, const std::string& tag) {
    const size_t c = lo.find("</" + tag, from);
    const size_t e = c == std::string::npos ? std::string::npos : lo.find('>', c);
    return e == std::string::npos ? lo.size() : e + 1;
}
// 주석, <!DOCTYPE>, <?xml?> 을 건너뛴 자리. 그런 것이 아니면 i 그대로
inline size_t skipMarkup(const std::string& h, size_t i) {
    if (h.compare(i, 4, "<!--") == 0) { const size_t e = h.find("-->", i + 4); return e == std::string::npos ? h.size() : e + 3; }
    if (i + 1 < h.size() && (h[i + 1] == '!' || h[i + 1] == '?')) { const size_t e = h.find('>', i); return e == std::string::npos ? h.size() : e + 1; }
    return i;
}

// ---- 화면 글 ----
// 그려지는 글만: head, 스크립트·스타일, 템플릿, svg, hidden·display:none 이 붙은 요소의 안은 버린다. 블록 태그에서 줄을 바꾼다.
// aria-hidden 안의 글은 화면에 보이므로 넣고, 접근성 이름(aria-label, alt)도 한 줄로 넣는다(B 판정 R2-1 ①③)
// 앱 창에서는 사용자 브라우저의 화면 글을 쓰고, 이것은 쿠키 없이 받은 같은 주소의 화면 글이다(개발용 도구)
inline std::string screenText(const std::string& h) {
    static const std::set<std::string> skip = {"head", "template", "svg", "object", "select", "datalist"};
    static const std::set<std::string> block = {"p", "div", "br", "li", "ul", "ol", "tr", "td", "th", "table", "h1", "h2", "h3", "h4", "h5", "h6", "section", "article", "main", "header",
        "footer", "nav", "aside", "form", "blockquote", "pre", "dd", "dt", "dl", "figcaption", "figure", "hr", "caption", "tbody", "thead", "body", "button", "label", "option"};
    const std::string lo = lowerAscii(h);
    std::string out, cur;
    auto flush = [&] { const std::string t = plainText(cur); if (!t.empty()) out += (out.empty() ? "" : "\n") + t; cur.clear(); };
    for (size_t i = 0; i < h.size();) {
        if (h[i] != '<') { cur += h[i++]; continue; }
        if (const size_t k = skipMarkup(h, i); k != i) { i = k; continue; }
        Tag t;
        if (!parseTag(h, i, t)) { if (t.name.empty()) { cur += h[i++]; continue; } break; }
        i = t.end;
        const std::string* style = attr(t, "style");
        std::string st; if (style) for (const char c : lowerAscii(*style)) if (!isSpace(c)) st += c;
        const bool hidden = attr(t, "hidden") || st.find("display:none") != std::string::npos;
        if (!t.closing && (rawText(t.name) || skip.count(t.name) || (hidden && !voidTag(t.name) && !t.selfClosed))) {
            if (rawText(t.name)) { i = afterClose(lo, i, t.name); continue; }
            // 같은 이름의 요소가 안에 또 있을 수 있다
            int depth = 1;
            while (i < h.size() && depth) {
                const size_t n = h.find('<', i); if (n == std::string::npos) { i = h.size(); break; }
                if (const size_t k = skipMarkup(h, n); k != n) { i = k; continue; }
                Tag in; if (!parseTag(h, n, in)) { i = n + 1; continue; }
                i = in.end;
                if (rawText(in.name) && !in.closing) { i = afterClose(lo, i, in.name); continue; }
                if (in.name == t.name && !in.selfClosed) depth += in.closing ? -1 : 1;
            }
            continue;
        }
        if (block.count(t.name)) flush(); else cur += ' ';
        for (const char* a : {"aria-label", "alt"}) if (const std::string* v = attr(t, a); v && !t.closing && !trim(*v).empty()) { flush(); cur = *v; flush(); }
    }
    flush();
    return out;
}
// 이름 견주기용: 엔터티를 풀고, 영문 소문자로, 빈칸과 구두점을 모두 뗀다(화면은 태그 사이에서 빈칸이 생기거나 없어지고, 쉼표 같은 구두점 없이 조각으로 나뉜다. R2-1 ②)
inline bool punct(unsigned long c) {
    return (c < 0x80 && std::ispunct(static_cast<int>(c))) || c == 0xA0 || c == 0xA1 || c == 0xA7 || c == 0xAB || c == 0xB6 || c == 0xB7 || c == 0xBB || c == 0xBF ||
        (c >= 0x2000 && c <= 0x206F) || (c >= 0x3000 && c <= 0x303F) || c == 0x30FB ||
        (c >= 0xFF01 && c <= 0xFF0F) || (c >= 0xFF1A && c <= 0xFF20) || (c >= 0xFF3B && c <= 0xFF40) || (c >= 0xFF5B && c <= 0xFF65);
}
inline unsigned long codeAt(const std::string& t, size_t i, size_t& n) {  // UTF-8 한 글자. n: 바이트 수
    const unsigned char b = static_cast<unsigned char>(t[i]);
    n = b < 0x80 ? 1 : (b >> 5) == 6 ? 2 : (b >> 4) == 14 ? 3 : (b >> 3) == 30 ? 4 : 1;
    unsigned long c = n == 1 ? b : b & (0x3F >> (n - 1));
    for (size_t k = 1; k < n && i + k < t.size(); ++k) c = (c << 6) | (static_cast<unsigned char>(t[i + k]) & 0x3F);
    return c;
}
inline std::string key(const std::string& s) {
    const std::string t = lowerAscii(plainText(s)); std::string o;
    for (size_t i = 0, n = 1; i < t.size(); i += n) { const unsigned long c = codeAt(t, i, n); if (!isSpace(t[i]) && !punct(c)) o += t.substr(i, n); }
    return o;
}

// ---- JSON(JSON-LD 용). 깊이 64까지, 문자열 안의 날것 줄바꿈은 받는다 ----
struct J {
    enum class T { Null, Bool, Num, Str, Arr, Obj } t = T::Null;
    std::string s; std::vector<J> a; std::vector<std::pair<std::string, J>> o;  // Num 은 적힌 글 그대로 s 에
    const J* get(const std::string& k) const { for (const auto& p : o) if (p.first == k) return &p.second; return nullptr; }
};
class JsonReader {
public:
    explicit JsonReader(const std::string& s) : s_(s) {}
    bool read(J& out) {
        if (!value(out, 0)) return false;
        ws(); while (i_ < s_.size() && s_[i_] == ';') { ++i_; ws(); }
        return i_ == s_.size();
    }
private:
    void ws() { while (i_ < s_.size() && isSpace(s_[i_])) ++i_; }
    bool lit(const char* w) { const std::string x = w; if (s_.compare(i_, x.size(), x) != 0) return false; i_ += x.size(); return true; }
    bool hex4(unsigned long& v) {
        if (i_ + 4 > s_.size()) return false;
        v = 0; for (int k = 0; k < 4; ++k) { const char c = s_[i_++]; v = v * 16 + (isDigit(c) ? c - '0' : (c >= 'a' && c <= 'f') ? c - 'a' + 10 : (c >= 'A' && c <= 'F') ? c - 'A' + 10 : 99); if (v > 0xFFFF) return false; }
        return true;
    }
    bool str(std::string& o) {
        ++i_;
        while (i_ < s_.size()) {
            const char c = s_[i_++];
            if (c == '"') return true;
            if (c != '\\') { o += c; continue; }
            if (i_ >= s_.size()) return false;
            const char e = s_[i_++];
            switch (e) {
                case 'n': o += '\n'; break; case 't': o += '\t'; break; case 'r': o += '\r'; break; case 'b': o += '\b'; break; case 'f': o += '\f'; break;
                case 'u': {
                    unsigned long cp = 0; if (!hex4(cp)) return false;
                    if (cp >= 0xD800 && cp < 0xDC00 && s_.compare(i_, 2, "\\u") == 0) { i_ += 2; unsigned long lo = 0; if (!hex4(lo)) return false; if (lo >= 0xDC00 && lo < 0xE000) cp = 0x10000 + ((cp - 0xD800) << 10) + (lo - 0xDC00); }
                    if (cp >= 0xD800 && cp < 0xE000) cp = 0xFFFD;
                    utf8(o, cp); break;
                }
                default: o += e;
            }
        }
        return false;
    }
    bool value(J& v, int depth) {
        if (depth > 64) return false;
        ws(); if (i_ >= s_.size()) return false;
        const char c = s_[i_];
        if (c == '"') { v.t = J::T::Str; return str(v.s); }
        if (c == '{') {
            v.t = J::T::Obj; ++i_; ws();
            if (i_ < s_.size() && s_[i_] == '}') { ++i_; return true; }
            for (;;) {
                ws(); if (i_ >= s_.size() || s_[i_] != '"') return false;
                std::string k; if (!str(k)) return false;
                ws(); if (i_ >= s_.size() || s_[i_++] != ':') return false;
                J x; if (!value(x, depth + 1)) return false;
                v.o.emplace_back(std::move(k), std::move(x));
                ws(); if (i_ >= s_.size()) return false;
                if (s_[i_] == ',') { ++i_; continue; }
                if (s_[i_] == '}') { ++i_; return true; }
                return false;
            }
        }
        if (c == '[') {
            v.t = J::T::Arr; ++i_; ws();
            if (i_ < s_.size() && s_[i_] == ']') { ++i_; return true; }
            for (;;) {
                J x; if (!value(x, depth + 1)) return false;
                v.a.push_back(std::move(x));
                ws(); if (i_ >= s_.size()) return false;
                if (s_[i_] == ',') { ++i_; continue; }
                if (s_[i_] == ']') { ++i_; return true; }
                return false;
            }
        }
        if (lit("true") || lit("false")) { v.t = J::T::Bool; return true; }
        if (lit("null")) { v.t = J::T::Null; return true; }
        const size_t n0 = i_;
        while (i_ < s_.size() && (isDigit(s_[i_]) || s_[i_] == '-' || s_[i_] == '+' || s_[i_] == '.' || s_[i_] == 'e' || s_[i_] == 'E')) ++i_;
        if (i_ == n0) return false;
        v.t = J::T::Num; v.s = s_.substr(n0, i_ - n0); return true;
    }
    const std::string& s_; size_t i_ = 0;
};

// ---- 사이트가 적어 둔 정보(schema.org) ----
// 쓰는 것(§3-3 1겹): 상품 이름·가격·평점, 글 제목·날짜, 영상 제목·길이, 행사 이름·날짜. 값은 적힌 글 그대로 둔다
struct Val { std::string what, text; };  // what: price, rating, date, end, length
struct Item { std::string kind, name, url, from; std::vector<Val> values; bool shown = false, prefix = false; std::string listed; };  // kind: product, article, video, event. from: json-ld, microdata. shown: 이름이 화면 글에 있음. prefix: 앞부분 일치로 씀(name 은 화면의 것, listed 는 적어 둔 것)
struct Found {
    int blocks = 0, badBlocks = 0, mdItems = 0, unnamed = 0;  // JSON-LD 블록, 읽지 못한 블록, microdata 의 itemscope, 이름이 없어 뺀 것
    std::map<std::string, int> otherTypes;                    // 쓰지 않는 종류(@type)와 수
    std::vector<Item> items;
};
inline std::string typeName(std::string t) {  // "http://schema.org/Product", "schema:Product" → "Product"
    t = trim(t); while (!t.empty() && t.back() == '/') t.pop_back();
    const size_t k = t.find_last_of("/:#"); return k == std::string::npos ? t : t.substr(k + 1);
}
inline std::string kindOf(const std::string& t) {
    static const std::set<std::string> product = {"Product", "ProductGroup", "IndividualProduct", "ProductModel", "SomeProducts"};
    static const std::set<std::string> article = {"Article", "NewsArticle", "BlogPosting", "LiveBlogPosting", "Report", "ScholarlyArticle", "TechArticle", "SocialMediaPosting", "DiscussionForumPosting", "OpinionNewsArticle",
        "AnalysisNewsArticle", "ReportageNewsArticle", "ReviewNewsArticle", "BackgroundNewsArticle", "AskPublicNewsArticle", "SatiricalArticle", "AdvertiserContentArticle"};
    if (product.count(t)) return "product";
    if (article.count(t)) return "article";
    if (t == "VideoObject") return "video";
    if (t == "Event" || t == "Festival" || (t.size() > 5 && t.compare(t.size() - 5, 5, "Event") == 0)) return "event";
    return "";
}
inline std::string textOf(const J* j) {
    if (!j) return "";
    if (j->t == J::T::Str || j->t == J::T::Num) return trim(plainText(j->s));
    if (j->t == J::T::Arr) { for (const J& x : j->a) if (const std::string t = textOf(&x); !t.empty()) return t; return ""; }
    if (j->t == J::T::Obj) return textOf(j->get("@value"));
    return "";
}
inline std::vector<const J*> each(const J* j) {  // 하나이거나 배열
    std::vector<const J*> out; if (!j) return out;
    if (j->t == J::T::Arr) { for (const J& x : j->a) out.push_back(&x); } else out.push_back(j);
    return out;
}
// 가격: 값 여럿이면 가장 작은 것(v5 §3-3). 반쉼표는 떼고 견준다
inline std::string priceOf(const J& product) {
    std::string best; double low = 0;
    auto take = [&](const J* p, const J& offer) {
        const std::string t = textOf(p); if (t.empty()) return;
        std::string d; for (char c : t) if (c != ',') d += c;
        char* e = nullptr; const double v = std::strtod(d.c_str(), &e); if (e == d.c_str()) return;
        if (best.empty() || v < low) { low = v; const std::string cur = textOf(offer.get("priceCurrency")); best = t + (cur.empty() ? "" : " " + cur); }
    };
    for (const J* o : each(product.get("offers"))) {
        if (o->t != J::T::Obj) continue;
        if (o->get("price")) take(o->get("price"), *o);
        else if (o->get("lowPrice")) take(o->get("lowPrice"), *o);
        else for (const J* ps : each(o->get("priceSpecification"))) if (ps->t == J::T::Obj) take(ps->get("price"), *ps);
    }
    return best;
}
inline void collect(const J& j, const std::string& from, Found& f, int depth = 0) {
    if (depth > 64) return;
    if (j.t == J::T::Arr) { for (const J& x : j.a) collect(x, from, f, depth + 1); return; }
    if (j.t != J::T::Obj) return;
    std::string kind, first;
    for (const J* t : each(j.get("@type"))) { const std::string n = typeName(textOf(t)); if (first.empty()) first = n; if (kind.empty()) kind = kindOf(n); }
    if (!kind.empty()) {
        Item it; it.kind = kind; it.from = from; it.url = textOf(j.get("url"));
        it.name = textOf(kind == "article" && j.get("headline") ? j.get("headline") : j.get("name"));
        auto put = [&](const char* what, const std::string& v) { if (!v.empty()) it.values.push_back({what, v}); };
        if (kind == "product") { put("price", priceOf(j)); if (const J* r = j.get("aggregateRating"); r && r->t == J::T::Obj) put("rating", textOf(r->get("ratingValue"))); }
        if (kind == "article") put("date", textOf(j.get(j.get("datePublished") ? "datePublished" : "dateCreated")));
        if (kind == "video") put("length", textOf(j.get("duration")));
        if (kind == "event") { put("date", textOf(j.get("startDate"))); put("end", textOf(j.get("endDate"))); }
        if (it.name.empty()) ++f.unnamed;
        else if (std::none_of(f.items.begin(), f.items.end(), [&](const Item& x) { return x.kind == it.kind && x.name == it.name && x.url == it.url && x.from == it.from &&
                     x.values.size() == it.values.size() && std::equal(x.values.begin(), x.values.end(), it.values.begin(), [](const Val& a, const Val& b) { return a.what == b.what && a.text == b.text; }); }))
            f.items.push_back(it);
    } else if (!first.empty()) ++f.otherTypes[first];
    for (const auto& p : j.o) if (p.first != "@type") collect(p.second, from, f, depth + 1);
}

// microdata 를 J 로: itemtype 은 "@type", itemprop 은 그 이름의 값(여럿이면 배열)
inline void addProp(J& obj, const std::string& names, const J& v) {
    std::string n;
    for (size_t i = 0; i <= names.size(); ++i) {
        if (i < names.size() && !isSpace(names[i])) { n += names[i]; continue; }
        if (n.empty()) continue;
        J* have = nullptr; for (auto& p : obj.o) if (p.first == n) have = &p.second;
        if (!have) obj.o.emplace_back(n, v);
        else { if (have->t != J::T::Arr) { J arr; arr.t = J::T::Arr; arr.a.push_back(*have); *have = arr; } have->a.push_back(v); }
        n.clear();
    }
}
inline std::vector<J> microdata(const std::string& h, int& itemCount) {
    struct Md { J obj; int parent = -1; std::string prop; };
    struct Open { std::string name; int item = -1, capture = -1; };   // capture: 글을 모으는 itemprop
    struct Cap { int item; std::string prop, text; };
    std::vector<Md> items; std::vector<Open> stack; std::vector<Cap> caps;
    const std::string lo = lowerAscii(h);
    auto nearest = [&] { for (size_t k = stack.size(); k-- > 0;) if (stack[k].item >= 0) return stack[k].item; return -1; };
    auto closeTop = [&] {
        const Open o = stack.back(); stack.pop_back();
        if (o.capture >= 0) { J v; v.t = J::T::Str; v.s = caps[static_cast<size_t>(o.capture)].text; addProp(items[static_cast<size_t>(caps[static_cast<size_t>(o.capture)].item)].obj, caps[static_cast<size_t>(o.capture)].prop, v); caps[static_cast<size_t>(o.capture)].item = -1; }
    };
    for (size_t i = 0; i < h.size();) {
        if (h[i] != '<') { const size_t n = h.find('<', i); const std::string t = h.substr(i, n == std::string::npos ? std::string::npos : n - i); for (Cap& c : caps) if (c.item >= 0 && c.text.size() < 2000) c.text += t; i = n == std::string::npos ? h.size() : n; continue; }
        if (const size_t k = skipMarkup(h, i); k != i) { i = k; continue; }
        Tag t;
        if (!parseTag(h, i, t)) { if (t.name.empty()) { for (Cap& c : caps) if (c.item >= 0) c.text += '<'; ++i; continue; } break; }
        i = t.end;
        if (t.closing) {
            if (std::any_of(stack.begin(), stack.end(), [&](const Open& o) { return o.name == t.name; })) { while (stack.back().name != t.name) closeTop(); closeTop(); }
            continue;
        }
        if (rawText(t.name) && t.name != "title") { i = afterClose(lo, i, t.name); continue; }
        for (Cap& c : caps) if (c.item >= 0) c.text += ' ';
        const std::string* prop = attr(t, "itemprop");
        const int parent = nearest();
        Open o; o.name = t.name;
        if (attr(t, "itemscope") && items.size() < 5000 && stack.size() < 64) {
            Md m; m.obj.t = J::T::Obj; m.parent = parent; if (prop) m.prop = *prop;
            if (const std::string* ty = attr(t, "itemtype")) { J v; v.t = J::T::Str; v.s = *ty; std::string first; for (char c : *ty + " ") { if (isSpace(c)) { if (!first.empty()) break; } else first += c; } v.s = first; m.obj.o.emplace_back("@type", v); }
            items.push_back(m); o.item = static_cast<int>(items.size()) - 1;
        } else if (prop && parent >= 0) {
            const char* from = t.name == "meta" ? "content" : (t.name == "a" || t.name == "area" || t.name == "link") ? "href" : (t.name == "img" || t.name == "audio" || t.name == "video" || t.name == "source" || t.name == "iframe" || t.name == "embed" || t.name == "track") ? "src"
                : t.name == "time" ? "datetime" : (t.name == "data" || t.name == "meter") ? "value" : t.name == "object" ? "data" : nullptr;
            const std::string* v = attr(t, "content"); if (!v && from) v = attr(t, from);
            if (v || voidTag(t.name) || t.selfClosed) { J x; x.t = J::T::Str; x.s = v ? *v : ""; addProp(items[static_cast<size_t>(parent)].obj, *prop, x); }
            else { caps.push_back({parent, *prop, ""}); o.capture = static_cast<int>(caps.size()) - 1; }
        }
        if (!voidTag(t.name) && !t.selfClosed) stack.push_back(o);
    }
    while (!stack.empty()) closeTop();
    itemCount = static_cast<int>(items.size());
    for (size_t k = items.size(); k-- > 0;) if (items[k].parent >= 0 && !items[k].prop.empty()) addProp(items[static_cast<size_t>(items[k].parent)].obj, items[k].prop, items[k].obj);
    std::vector<J> roots; for (const Md& m : items) if (m.parent < 0 || m.prop.empty()) roots.push_back(m.obj);
    return roots;
}

// 한 페이지의 JSON-LD 와 microdata
inline Found read(const std::string& h) {
    Found f; const std::string lo = lowerAscii(h);
    for (size_t i = lo.find("<script"); i != std::string::npos; i = lo.find("<script", i)) {
        Tag t; if (!parseTag(h, i, t)) break;
        i = t.end; const size_t c = lo.find("</script", i); const std::string body = h.substr(i, c == std::string::npos ? std::string::npos : c - i);
        if (c != std::string::npos) i = c;
        const std::string* ty = attr(t, "type");
        if (t.name != "script" || !ty || lowerAscii(trim(*ty)).rfind("application/ld+json", 0) != 0) continue;
        ++f.blocks;
        std::string b = trim(body);
        for (const char* w : {"<!--", "//<![CDATA[", "<![CDATA["}) if (b.rfind(w, 0) == 0) b = trim(b.substr(std::string(w).size()));
        for (const char* w : {"-->", "//]]>", "]]>"}) { const std::string x = w; if (b.size() >= x.size() && b.compare(b.size() - x.size(), x.size(), x) == 0) b = trim(b.substr(0, b.size() - x.size())); }
        J j; if (!JsonReader(b).read(j)) { ++f.badBlocks; continue; }
        collect(j, "json-ld", f);
    }
    for (const J& j : microdata(h, f.mdItems)) collect(j, "microdata", f);
    return f;
}
// 화면 글에 이름이 있는 것만 쓴다(§3-3 1겹). 두 글자보다 짧은 이름은 어디에나 맞으므로 쓰지 않는다
inline void markShown(std::vector<Item>& items, const std::string& screen) {
    const std::string s = key(screen);
    for (Item& it : items) { const std::string n = key(it.name); it.shown = chars(n) >= 2 && s.find(n) != std::string::npos; }
}

// v8 §3-3 앞부분 일치: 이름이 화면 글에 통째로 없는 상품만. 화면 칸의 이름이 적어 둔 이름의 앞부분과 통째로 같고(그 뒤가 빈칸이나 구두점),
// 적어 둔 값(가격·평점)이 모두 그 칸의 화면 글에 있으면 쓴다. 이름은 화면의 것으로 바꾸고 적어 둔 끝은 버린다. 한 칸은 한 번만 쓴다
struct ScreenCell { std::string name, text; };  // 화면 목록의 칸 하나: 이름과 그 칸의 화면 글 전부
inline std::vector<double> numbersIn(const std::string& s) {  // 반쉼표를 뗀 수들
    std::vector<double> o;
    for (size_t i = 0; i < s.size();) {
        if (!isDigit(s[i])) { ++i; continue; }
        std::string d; while (i < s.size() && (isDigit(s[i]) || s[i] == ',' || (s[i] == '.' && i + 1 < s.size() && isDigit(s[i + 1])))) { if (s[i] != ',') d += s[i]; ++i; }
        o.push_back(std::strtod(d.c_str(), nullptr));
    }
    return o;
}
inline bool valueIn(const Val& v, const std::string& cell) {  // 수는 수로(12,900원과 12900 KRW), 수가 없으면 글로
    const std::vector<double> want = numbersIn(v.text);
    if (want.empty()) return key(cell).find(key(v.text)) != std::string::npos;
    const std::vector<double> have = numbersIn(cell);
    return std::find(have.begin(), have.end(), want[0]) != have.end();
}
inline bool headOf(const std::string& listed, const std::string& shown) {  // shown 이 listed 의 앞부분과 통째로 같고 그 뒤가 낱말이 끊긴 자리인가
    const std::string want = key(shown); if (chars(want) < 2) return false;
    for (size_t i = 0, n = 1; i < listed.size(); i += n) {
        const unsigned long c = codeAt(listed, i, n);
        if (i && (isSpace(listed[i]) || punct(c)) && key(listed.substr(0, i)) == want) return !key(listed.substr(i)).empty();
    }
    return false;
}
inline void markPrefix(std::vector<Item>& items, const std::vector<ScreenCell>& cells) {
    std::vector<char> used(cells.size(), 0);
    for (Item& it : items) {
        if (it.shown || it.kind != "product") continue;
        for (size_t k = 0; k < cells.size(); ++k) {
            if (used[k] || !headOf(it.name, cells[k].name)) continue;
            if (!std::all_of(it.values.begin(), it.values.end(), [&](const Val& v) { return valueIn(v, cells[k].text); })) continue;
            used[k] = 1; it.shown = it.prefix = true; it.listed = it.name; it.name = trim(plainText(cells[k].name)); break;
        }
    }
}

}  // namespace meta
