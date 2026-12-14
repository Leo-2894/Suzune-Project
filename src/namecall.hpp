#pragma once
// 이름 호출 판정(Issue #126 범위 2). 호출 대기가 받아쓴 짧은 말의 **맨 앞**이 부르는 이름인지 본다.
// 한글을 자모(초성·중성·종성)로 나눠 비슷한 정도를 잰다: 받아쓰기가 흔히 흔들리는 모음(ㅔ/ㅐ 등)·예사소리와 된소리·받침 하나는 싸게 친다.
// 이름 뒤는 끝·공백·문장부호이거나 부르는 말끝(아·야·님·씨)이어야 한다("레이저"는 "레이"가 아니다). 이름 뒤에 이어진 말은 부탁으로 넘긴다.
// 두 음절 이하 이름은 뒤에 공백만 오면 호출이 아니다("레이 지금…"은 받지 않고 "레이, 지금…"·"레이야 지금…"은 받는다).
// 받아쓴 글은 비교에만 쓰고 남기지 않는다(호출 대기의 소리·글은 저장·전송·기억·/debug 없음, VO-09).
#include <algorithm>
#include <string>
#include <vector>

namespace namecall {

struct Match { bool called = false; std::string name, request; double distance = 0; };

namespace detail {

struct Cp { char32_t c; size_t at, end; };  // 글자와 UTF-8 위치
inline std::vector<Cp> decode(const std::string& s) {
    std::vector<Cp> o;
    for (size_t i = 0; i < s.size();) {
        const unsigned char b = static_cast<unsigned char>(s[i]);
        const size_t n = b < 0x80 ? 1 : (b >> 5) == 6 ? 2 : (b >> 4) == 14 ? 3 : (b >> 3) == 30 ? 4 : 1;
        char32_t c = n == 1 ? b : n == 2 ? (b & 0x1F) : n == 3 ? (b & 0x0F) : (b & 0x07);
        for (size_t k = 1; k < n && i + k < s.size(); ++k) c = (c << 6) | (static_cast<unsigned char>(s[i + k]) & 0x3F);
        o.push_back({c, i, (std::min)(i + n, s.size())});
        i += n;
    }
    return o;
}
inline bool syllable(char32_t c) { return c >= 0xAC00 && c <= 0xD7A3; }
inline bool space(char32_t c) { return c == ' ' || c == '\t' || c == '\r' || c == '\n' || c == 0x3000; }
inline bool separator(char32_t c) {  // 낱말을 끝내는 것: 공백과 문장부호(글자·숫자는 아니다)
    if (space(c)) return true;
    if (c < 0x80) return !((c >= '0' && c <= '9') || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z'));
    return c == 0x3001 || c == 0x3002 || c == 0xFF0C || c == 0xFF01 || c == 0xFF1F || c == 0x2026 || (c >= 0x2018 && c <= 0x201D) || c == 0xB7;
}
// 자모: 초성 100+, 중성 200+, 받침 300+
inline void jamo(char32_t c, std::vector<int>& out) {
    const int i = static_cast<int>(c - 0xAC00);
    out.push_back(100 + i / 588); out.push_back(200 + (i % 588) / 28);
    if (i % 28) out.push_back(300 + i % 28);
}
inline int group(int j) {  // 받아쓰기가 흔히 바꾸는 소리끼리 같은 무리(0 이면 무리 없음)
    switch (j) {
        case 100: case 101: case 115: return 1;  // ㄱ ㄲ ㅋ
        case 103: case 104: case 116: return 2;  // ㄷ ㄸ ㅌ
        case 107: case 108: case 117: return 3;  // ㅂ ㅃ ㅍ
        case 112: case 113: case 114: return 4;  // ㅈ ㅉ ㅊ
        case 109: case 110: return 5;            // ㅅ ㅆ
        case 205: case 201: return 6;            // ㅔ ㅐ
        case 207: case 203: return 7;            // ㅖ ㅒ
        case 211: case 210: case 215: return 8;  // ㅚ ㅙ ㅞ
        default: return 0;
    }
}
inline double sub(int a, int b) {
    if (a == b) return 0;
    if (a / 100 != b / 100) return 1.5;  // 초성·중성·받침끼리만 바꾼다
    const int g = group(a);
    if (g && g == group(b)) return a >= 200 && a < 300 ? 0.3 : 0.5;
    return 1;
}
inline double gap(int j) { return j >= 300 ? 0.5 : 1; }  // 받침이 붙거나 빠지는 것은 싸다("스즌")
inline double distance(const std::vector<int>& a, const std::vector<int>& b) {
    std::vector<std::vector<double>> d(a.size() + 1, std::vector<double>(b.size() + 1, 0));
    for (size_t i = 1; i <= a.size(); ++i) d[i][0] = d[i - 1][0] + gap(a[i - 1]);
    for (size_t k = 1; k <= b.size(); ++k) d[0][k] = d[0][k - 1] + gap(b[k - 1]);
    for (size_t i = 1; i <= a.size(); ++i)
        for (size_t k = 1; k <= b.size(); ++k)
            d[i][k] = (std::min)({d[i - 1][k] + gap(a[i - 1]), d[i][k - 1] + gap(b[k - 1]), d[i - 1][k - 1] + sub(a[i - 1], b[k - 1])});
    return d[a.size()][b.size()];
}
inline bool vocative(char32_t c) { return c == U'아' || c == U'야' || c == U'님' || c == U'씨'; }

}  // namespace detail

// 부르는 이름: 한글 음절 1~6개(공백 없음)
inline bool validName(const std::string& n) {
    const auto cps = detail::decode(n);
    return !cps.empty() && cps.size() <= 6 && std::all_of(cps.begin(), cps.end(), [](const detail::Cp& c) { return detail::syllable(c.c); });
}
inline std::string trim(const std::string& s) {
    size_t a = 0, b = s.size();
    while (a < b && (s[a] == ' ' || s[a] == '\t')) ++a;
    while (b > a && (s[b - 1] == ' ' || s[b - 1] == '\t')) --b;
    return s.substr(a, b - a);
}
// "스즈네, 레이" → 올바른 이름만, 겹치지 않게, 최대 3개
inline std::vector<std::string> parseNames(const std::string& csv) {
    std::vector<std::string> out; std::string cur;
    auto take = [&] { const std::string n = trim(cur); cur.clear(); if (out.size() < 3 && validName(n) && std::find(out.begin(), out.end(), n) == out.end()) out.push_back(n); };
    for (char c : csv) { if (c == ',') take(); else cur += c; }
    take();
    return out;
}
inline std::string joinNames(const std::vector<std::string>& names) {
    std::string s; for (const auto& n : names) s += (s.empty() ? "" : ",") + n; return s;
}

inline Match match(const std::string& text, const std::vector<std::string>& names) {
    using namespace detail;
    Match best;
    const auto cps = decode(text);
    size_t p = 0;
    while (p < cps.size() && separator(cps[p].c)) ++p;  // 앞 공백·따옴표
    // 맨 앞 음절들(사이에는 공백만 허용: "스즈 네")
    std::vector<size_t> syl;
    for (size_t i = p; i < cps.size() && syl.size() < 8; ++i) {
        if (syllable(cps[i].c)) syl.push_back(i);
        else if (!space(cps[i].c)) break;
    }
    double bestScore = 1e9;
    for (const std::string& name : names) {
        if (!validName(name)) continue;
        std::vector<int> want; for (const auto& c : decode(name)) jamo(c.c, want);
        const double allowed = want.size() <= 4 ? 0.5 : 0.2 * static_cast<double>(want.size());
        const size_t len = decode(name).size();
        for (size_t k = len > 1 ? len - 1 : 1; k <= len + 1 && k <= syl.size(); ++k) {
            std::vector<int> got; for (size_t i = 0; i < k; ++i) jamo(cps[syl[i]].c, got);
            const double dist = distance(want, got);
            if (dist > allowed || dist >= bestScore) continue;
            // 이름 뒤 경계: 끝, 문장부호·공백, 또는 부르는 말끝(아·야·님·씨) 뒤의 끝·문장부호·공백
            size_t after = syl[k - 1] + 1;
            auto boundary = [&](size_t at) { return at >= cps.size() || separator(cps[at].c); };
            // 두 음절 이하 이름 뒤 공백만으로는 부른 것으로 보지 않는다(방송 말소리의 "레이 <문장>" 잘못된 호출, v2 측정)
            if (len <= 2 && after < cps.size() && space(cps[after].c)) continue;
            if (!boundary(after)) {
                if (!vocative(cps[after].c) || !boundary(after + 1)) continue;
                ++after;
            }
            while (after < cps.size() && separator(cps[after].c) && !(cps[after].c == '?' || cps[after].c == '!')) ++after;
            // 두 음절 이하 이름은 뒤에 부탁이 이어져야 호출이다(방송 말의 짧은 조각을 "레이"로만 받아쓴 잘못된 호출, v2 빔 2개 측정)
            if (len <= 2 && std::all_of(cps.begin() + static_cast<std::ptrdiff_t>(after), cps.end(), [](const Cp& c) { return separator(c.c); })) continue;
            bestScore = dist;
            best = {true, name, after < cps.size() ? trim(text.substr(cps[after].at)) : std::string(), dist};
        }
    }
    return best;
}

}  // namespace namecall
