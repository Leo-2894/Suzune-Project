#pragma once
// 화면 종류 저장(Issue #144 v11 §9 "0-2 연습 뒤 따로 저장") 전의 판정과 저장 뒤 쓸지 가르는 검사. 망·창·모델이 없다
// 저장 목록 한 줄: 번호 \t 곳 \t 화면 종류 \t 배우기 주소 \t 확인 주소. 확인 주소는 같은 화면 종류의 다른 내용(2쪽, 다른 검색어, 다른 분류)
#include "recipe.hpp"
#include "safe.hpp"

namespace saved {

struct Pair { std::string id, place, screen, learn, check; };
inline std::vector<Pair> pairs(const std::string& tsv, std::string& bad) {
    std::vector<Pair> o; std::stringstream ss(tsv); bad.clear(); std::set<std::string> ids;
    for (std::string l; std::getline(ss, l);) {
        while (!l.empty() && (l.back() == '\r' || l.back() == ' ')) l.pop_back();
        if (l.empty() || l[0] == '#') continue;
        std::vector<std::string> f(1); for (char c : l) if (c == '\t') f.emplace_back(); else f.back() += c;
        if (f.size() != 5 || f[0].empty() || !ids.insert(f[0]).second || f[2].empty() || !site::parse(f[3]).ok || !site::parse(f[4]).ok || f[3] == f[4]) { bad = l; return {}; }
        o.push_back({f[0], f[1], f[2], f[3], f[4]});
    }
    if (o.empty() && bad.empty()) bad = "줄이 없음";
    return o;
}

// learned: 배운 목록의 칸 수. cells: 그 읽는 법으로 확인 화면에서 읽은 칸(anysite_recipes 의 확인 칸). same: 그 가운데 배운 목록과 이름이 같은 칸
// seen: 확인 화면의 readLists 차례에서 읽은 칸과 이름이 가장 많이 같은 목록(anysite_recipes 고르기의 "그 화면의 목록 번호")
struct Fit { int list = -1; size_t learned = 0, cells = 0, same = 0; int seen = -1; };
inline bool fresh(const Fit& f) { return f.cells > 0 && f.same * 2 <= f.learned; }  // 겹침이 절반 이하여야 같은 내용을 두 번 저장한 것이 아니다
// 배울 화면의 목록마다 읽는 법을 배워(anysite_recipes 와 같은 learn·readWith) 확인 화면을 읽는다.
// 쓸 수 있는 목록(fresh) 가운데 확인 칸이 가장 많은 것. 없으면 확인 칸이 가장 많은 것을 돌려 왜 안 되는지 보이게 한다.
// only: A가 고른 그 화면 종류의 본 목록 번호(readLists 차례). 주면 그 목록만 본다(B 권함 1: 곁 목록이 대신 뽑혀 씀이 되지 않게)
inline Fit best(const site::Page& a, const site::Page& b, const site::Today& t, const std::string& screen, int only = -1) {
    Fit top; const auto ls = site::readLists(a, t); const std::string host = site::siteOf(site::parse(a.url).host); std::set<std::string> read;
    for (size_t i = 0; i < ls.size(); ++i) {
        if (only >= 0 && static_cast<int>(i) != only) continue;
        const site::Recipe r = site::learn(a, ls[i], host, screen); if (r.path.empty() || r.name.empty()) continue;
        const site::Read2 got = site::readWith(b, r, t); if (got.changed) continue;
        std::set<std::string> mine; for (const site::Cell& c : ls[i].cells) mine.insert(c.name);
        Fit f{static_cast<int>(i), ls[i].cells.size(), got.list.cells.size(), 0}; for (const site::Cell& c : got.list.cells) f.same += mine.count(c.name);
        if (top.list < 0 || fresh(f) > fresh(top) || (fresh(f) == fresh(top) && f.cells > top.cells)) { top = f; read.clear(); for (const site::Cell& c : got.list.cells) read.insert(c.name); }
    }
    const auto lb = site::readLists(b, t); size_t most = 0;
    for (size_t k = 0; top.list >= 0 && k < lb.size(); ++k) { size_t n = 0; for (const site::Cell& c : lb[k].cells) n += read.count(c.name); if (n > most) { most = n; top.seen = static_cast<int>(k); } }
    return top;
}
// ⑩ 확인 화면이 같은 화면 종류인가: 확인 화면 도착 주소가 배울 화면 도착 주소의 꼴에 맞고(fits ≥ 0), 저장 목록의 다른 화면 종류 꼴(others: 그 배울 화면 도착 주소)이 더 잘 맞지 않는다
inline bool sameShape(const std::string& learned, const std::string& checked, const std::vector<std::string>& others) {
    const int mine = site::recipe::fits(site::recipe::shapeOf(learned), checked); if (mine < 0) return false;
    return std::none_of(others.begin(), others.end(), [&](const std::string& o) { return site::recipe::fits(site::recipe::shapeOf(o), checked) > mine; });
}
// 저장한 두 화면을 쓸지. 빈 글이면 쓴다. fail·note 는 시험 도구 result.tsv 의 실패·알림 칸("-"는 빈 것으로 넘긴다). shape: sameShape
inline std::string verdict(bool sameBytes, const std::string& fail, const std::string& note, const Fit& f, bool shape = true) {
    if (!fail.empty()) return "저장 안 됨: " + fail;
    if (sameBytes) return "두 화면 파일이 같음(sha256 같음)";
    if (!note.empty()) return note;
    if (!shape) return "확인 화면의 주소 꼴이 다름";
    if (f.list < 0 || f.cells == 0) return "확인 화면에서 칸 0";
    if (!fresh(f)) return "배운 목록과 확인 화면의 칸 이름이 절반 넘게 겹침";
    return "";
}

}  // namespace saved
