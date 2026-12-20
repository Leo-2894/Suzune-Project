#pragma once
// 3겹 확인의 답 규칙(Issue #144 v12 §9). 0-2 시험 도구만 쓴다(제품 밖). B가 부탁마다 "맞는 목록"의 모습을 규칙으로 적고,
// 도구는 확인 칸에 보인 3칸에 규칙을 적용해 "맞아"·"아니야"로 바로 답한다. 규칙의 내용은 읽어 적용하기만 하고 출력하지 않는다.
// 꼴: tools/anysite/README.md 의 "3겹 확인의 답 규칙"
#include <cmath>
#include <map>
#include <set>
#include "layers.hpp"

namespace rules {
using namespace site;

enum class Kind { Name, NotName, Has, Label, Cells, Range };
// n: 보인 칸 가운데 몇 칸 이상(①③④), 후보 전체 칸 수 하한(⑤). words: 정규화한 말(하나라도). whats: 값 종류(하나라도). lo·hi: 범위(⑥)
struct Cond { Kind kind = Kind::Name; int n = 1; std::vector<std::string> words; std::vector<What> whats; double lo = -HUGE_VAL, hi = HUGE_VAL; };
struct Rule { std::vector<Cond> conds; };

// 채점과 같은 정규화: NFC, 소문자, 글자·숫자만 남김
inline std::string norm(const std::string& s) {
    if (s.empty()) return {};
    int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), nullptr, 0); if (n <= 0) return {};
    std::wstring w(static_cast<size_t>(n), L'\0'); MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), w.data(), n);
    const int m = NormalizeString(NormalizationC, w.c_str(), n, nullptr, 0);
    if (m > 0) { std::wstring c(static_cast<size_t>(m), L'\0'); const int k = NormalizeString(NormalizationC, w.c_str(), n, c.data(), m); if (k > 0) { c.resize(static_cast<size_t>(k)); w = c; } }
    CharLowerBuffW(w.data(), static_cast<DWORD>(w.size()));
    std::wstring keep; for (const wchar_t c : w) if (IsCharAlphaNumericW(c)) keep += c;
    if (keep.empty()) return {};
    const int b = WideCharToMultiByte(CP_UTF8, 0, keep.c_str(), static_cast<int>(keep.size()), nullptr, 0, nullptr, nullptr);
    std::string o(static_cast<size_t>(b), '\0'); WideCharToMultiByte(CP_UTF8, 0, keep.c_str(), static_cast<int>(keep.size()), o.data(), b, nullptr, nullptr);
    return o;
}

inline std::vector<std::string> split(const std::string& l, char sep) { std::vector<std::string> f; for (size_t a = 0;;) { const size_t b = l.find(sep, a); f.push_back(l.substr(a, b - a)); if (b == std::string::npos) return f; a = b + 1; } }
inline bool count(const std::string& s, int lo, int hi, int& n) {
    if (s.empty() || s.size() > 6 || !std::all_of(s.begin(), s.end(), [](char c) { return c >= '0' && c <= '9'; })) return false;
    n = std::atoi(s.c_str()); return n >= lo && n <= hi;
}
inline bool whatOf(const std::string& s, What& w) { for (int i = 0; i <= static_cast<int>(What::Count); ++i) if (s == whatName(static_cast<What>(i))) { w = static_cast<What>(i); return true; } return false; }
// 범위 끝: "-"(열림), 수, 날짜·기간이면 YYYY-MM-DD(위 끝은 그날 끝까지). 날짜 값의 수는 1970년부터의 분이다(list.hpp)
inline bool bound(const std::string& s, What w, bool top, double& v) {
    if (s == "-") return true;
    if (w == What::Date || w == What::Period) {
        int y = 0, m = 0, d = 0; char e = 0;
        if (sscanf_s(s.c_str(), "%d-%d-%d%c", &y, &m, &d, &e, 1) != 3 || y < 1970 || m < 1 || m > 12 || d < 1 || d > 31) return false;
        v = static_cast<double>(daysOf(y, m, d) * 1440) + (top ? 1439 : 0); return true;
    }
    char* end = nullptr; v = std::strtod(s.c_str(), &end); return end && *end == 0 && end != s.c_str() && std::isfinite(v);
}
inline bool condOf(const std::string& f, Cond& c) {
    const std::vector<std::string> t = split(f, ' '); if (t.size() < 2) return false;
    auto wordsFrom = [&](size_t at) {  // 남은 글 전체를 | 로 나눈다. 정규화해 비는 말이 있으면 틀림
        std::string rest; for (size_t i = at; i < t.size(); ++i) rest += (i > at ? " " : "") + t[i];
        for (const std::string& w : split(rest, '|')) { const std::string x = norm(w); if (x.empty()) return false; c.words.push_back(x); }
        return !c.words.empty();
    };
    const std::string& k = t[0];
    if (k == "이름" || k == "이름표") { c.kind = k == "이름" ? Kind::Name : Kind::Label; return t.size() >= 3 && count(t[1], 1, 3, c.n) && wordsFrom(2); }
    if (k == "빼기") { c.kind = Kind::NotName; return wordsFrom(1); }
    if (k == "값") {
        c.kind = Kind::Has; if (t.size() != 3 || !count(t[1], 1, 3, c.n)) return false;
        for (const std::string& w : split(t[2], '|')) { What x; if (!whatOf(w, x)) return false; c.whats.push_back(x); }
        return true;
    }
    if (k == "칸수") { c.kind = Kind::Cells; return t.size() == 2 && count(t[1], 1, 100000, c.n); }
    if (k == "범위") {
        c.kind = Kind::Range; What w; if (t.size() != 4 || !whatOf(t[1], w)) return false; c.whats = {w};
        return bound(t[2], w, false, c.lo) && bound(t[3], w, true, c.hi) && (t[2] != "-" || t[3] != "-") && c.lo <= c.hi;
    }
    return false;
}
// 규칙 파일: 번호 \t 조건 \t 조건 ... 한 줄에 부탁 하나. # 으로 시작하는 줄은 건너뛴다. 한 줄이라도 틀리거나 규칙이 하나도 없으면 하나도 읽지 않는다(bad).
// 첫머리의 UTF-8 BOM은 뗀다. ids 를 주면 그 목록에 없는 번호의 규칙도 틀림이다(번호를 잘못 적은 규칙이 말없이 남지 않게)
inline std::map<std::string, Rule> read(const std::string& text, std::string& bad, const std::set<std::string>* ids = nullptr) {
    std::map<std::string, Rule> o; std::stringstream ss(text.rfind("\xEF\xBB\xBF", 0) == 0 ? text.substr(3) : text); bad.clear(); int no = 0;
    for (std::string l; std::getline(ss, l);) {
        ++no; while (!l.empty() && (l.back() == '\r' || l.back() == ' ')) l.pop_back();
        if (l.empty() || l[0] == '#') continue;
        const auto f = split(l, '\t'); Rule r;
        auto fail = [&](const std::string& why) { bad = std::to_string(no) + "째 줄: " + why; o.clear(); return o; };  // 규칙 글은 내지 않고 줄 번호만
        if (f.size() < 2 || f[0].empty()) return fail("번호와 조건이 없음");
        if (o.count(f[0])) return fail("번호가 겹침");
        if (ids && !ids->count(f[0])) return fail("목록에 없는 번호");
        for (size_t i = 1; i < f.size(); ++i) { Cond c; if (!condOf(f[i], c)) return fail(std::to_string(i) + "째 조건의 꼴이 틀림"); r.conds.push_back(std::move(c)); }
        o[f[0]] = std::move(r);
    }
    if (o.empty() && bad.empty()) bad = "규칙이 없음";
    return o;
}

inline bool any(const std::string& text, const std::vector<std::string>& words) { const std::string t = norm(text); return std::any_of(words.begin(), words.end(), [&](const std::string& w) { return t.find(w) != std::string::npos; }); }
inline bool kindIs(const Value& v, What w) { return v.what == w || (w == What::Date && v.what == What::Period); }  // valueOf 와 같게 날짜는 기간으로도 된다
inline bool holds(const Cond& c, const Shown& s) {
    auto cells = [&](auto f) { return static_cast<int>(std::count_if(s.cells.begin(), s.cells.end(), f)); };
    switch (c.kind) {
        case Kind::Name: return cells([&](const Cell& x) { return any(x.name, c.words); }) >= c.n;
        case Kind::NotName: return cells([&](const Cell& x) { return any(x.name, c.words); }) == 0;
        case Kind::Has: return cells([&](const Cell& x) { return std::any_of(x.values.begin(), x.values.end(), [&](const Value& v) { return std::any_of(c.whats.begin(), c.whats.end(), [&](What w) { return kindIs(v, w); }); }); }) >= c.n;
        case Kind::Label: return cells([&](const Cell& x) { return std::any_of(x.values.begin(), x.values.end(), [&](const Value& v) { return any(v.label, c.words); }); }) >= c.n;
        case Kind::Cells: return s.total >= c.n;
        case Kind::Range: {
            int seen = 0;
            for (const Cell& x : s.cells) for (const Value& v : x.values) if (kindIs(v, c.whats[0])) {
                ++seen; const bool in = v.what == What::Period ? v.num <= c.hi && v.end + 1439 >= c.lo : v.num >= c.lo && v.num <= c.hi;  // 기간은 범위와 겹치면 안(앱의 조건 거르기 arrange 와 같다)
                if (!in) return false;
            }
            return seen > 0;
        }
    }
    return false;
}
// 맞은 조건의 번호(줄 안의 차례, 1부터)
inline std::vector<int> met(const Rule& r, const Shown& s) { std::vector<int> o; for (size_t i = 0; i < r.conds.size(); ++i) if (holds(r.conds[i], s)) o.push_back(static_cast<int>(i) + 1); return o; }
inline bool fits(const Rule& r, const Shown& s) { return !r.conds.empty() && met(r, s).size() == r.conds.size(); }

}  // namespace rules
