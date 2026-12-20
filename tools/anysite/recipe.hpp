#pragma once
// 목록 읽기 2겹: 저장된 읽는 법(Issue #144 v8 §3-3). 읽는 법은 코드가 아니라 자료다.
// 담는 것: 사이트, 화면 종류, 칸을 찾는 구조 경로, 칸 안의 이름·값 자리, 값의 이름표. 찾은 말, 화면 내용, 개인 정보는 담지 않는다.
// 경로는 요소의 종류와 역할(role)만 "종류:역할/종류/..." 꼴로 잇는다. 글은 넣지 않는다.
#include <filesystem>
#include <fstream>
#include <map>
#include <optional>
#include <set>
#include <sstream>
#include "list.hpp"  // windows.h 의 near 매크로보다 먼저
#include "../../src/memory.hpp"

namespace site {

struct Slot { std::string path; What what = What::Count; std::string label; };  // path: 칸에서 그 글까지
struct Recipe { std::string site, screen, where, path, name; std::vector<Slot> values; int box = -1, boxes = 0; };  // where: 배운 주소 꼴(shapeOf). boxes: 배울 때 같은 경로 묶음 수(box 가 있을 때만). path: 문서에서 칸까지. name: 칸에서 이름 글까지. box: 배운 목록이 든 묶음(같은 경로 칸을 감싼 묶음 가운데 몇째, 문서 차례). -1 이면 여러 묶음에 걸친 목록이라 꼴이 맞는 묶음을 다 읽는다
struct Read2 { List list; bool changed = false; std::string why; };  // changed: 읽은 칸이 0개이거나 값 자리가 비어 모양이 바뀐 것으로 봄. why: "묶음 수 다름" 또는 "칸 0 또는 값 빔"

namespace recipe {
inline std::string letters(const std::string& s) { std::string o; for (unsigned char c : s) if (std::isalnum(c) || c >= 0x80) o += static_cast<char>(std::tolower(c)); return o; }  // 소문자, 글자·숫자만
// 주소 꼴: 호스트 + 경로 꼴 + 질의 열쇠. 바뀌는 자리(수나 %가 든 경로 조각, 질의 값)는 비운다. "a:b" 조각은 ":" 앞만 남긴다(문서 이름공간)
// find: 부탁의 찾을 말. 그 말과 같은 경로 조각(검색어를 경로에 넣는 사이트)도 비워, 찾은 말이 꼴에 남지 않는다(README "찾은 말은 담지 않는다")
inline std::string shapeOf(const std::string& url, const std::vector<std::string>& find = {}) {
    const Url u = parse(url); if (!u.ok) return {};
    const size_t q = u.path.find('?'); const std::string path = u.path.substr(0, q), query = q == std::string::npos ? std::string() : u.path.substr(q + 1);
    std::string o = lower(u.host); size_t at = 0;
    while (at < path.size()) {
        size_t e = path.find('/', at); if (e == std::string::npos) e = path.size();
        const std::string seg = path.substr(at, e - at); at = e + 1; if (seg.empty()) continue;
        const size_t colon = seg.find(':'); const bool asked = std::any_of(find.begin(), find.end(), [&](const std::string& w) { return !letters(w).empty() && letters(w) == letters(seg); });
        o += "/" + (colon != std::string::npos ? seg.substr(0, colon) + ":*" : asked || seg.find_first_of("0123456789%") != std::string::npos ? std::string("*") : lower(seg));
    }
    std::set<std::string> keys; for (size_t a = 0; a < query.size();) { size_t e = query.find('&', a); if (e == std::string::npos) e = query.size(); const std::string kv = query.substr(a, e - a); a = e + 1; if (!kv.empty()) keys.insert(kv.substr(0, kv.find('='))); }
    std::string k; for (const std::string& x : keys) k += (k.empty() ? "?" : "&") + x + "=*";
    return o + k;
}
// 열린 주소가 배운 꼴에 맞는가: 호스트와 경로 꼴이 같고, 배운 질의 열쇠가 다 있다(쪽 번호처럼 더 붙은 열쇠는 된다). 맞으면 배운 열쇠 수, 아니면 -1
inline int fits(const std::string& where, const std::string& url, const std::vector<std::string>& find = {}) {
    const std::string got = shapeOf(url, find); if (where.empty() || got.empty()) return -1;
    const size_t a = where.find('?'), b = got.find('?'); if (where.substr(0, a) != got.substr(0, b)) return -1;
    if (a == std::string::npos) return 0;
    const std::string have = "&" + (b == std::string::npos ? std::string() : got.substr(b + 1)) + "&"; int n = 0;
    for (size_t at = a + 1; at < where.size();) { size_t e = where.find('&', at); if (e == std::string::npos) e = where.size(); if (have.find("&" + where.substr(at, e - at) + "&") == std::string::npos) return -1; ++n; at = e + 1; }
    return n;
}
inline std::string tag(const Node& n) { return std::to_string(static_cast<int>(n.kind)) + (n.role.empty() ? "" : ":" + clean(n.role)); }
inline std::vector<std::string> paths(const Page& p) {  // 문서에서 각 요소까지
    std::vector<std::string> o(p.nodes.size());
    for (size_t i = 0; i < p.nodes.size(); ++i) { const int a = p.nodes[i].parent; o[i] = (a >= 0 ? o[static_cast<size_t>(a)] + "/" : std::string()) + tag(p.nodes[i]); }
    return o;
}
inline std::vector<int> ends(const Page& p) {  // 요소마다 그 아래가 끝나는 번호
    std::vector<int> e(p.nodes.size()); for (size_t i = 0; i < e.size(); ++i) e[i] = static_cast<int>(i) + 1;
    for (size_t i = p.nodes.size(); i-- > 0;) if (p.nodes[i].parent >= 0) { int& a = e[static_cast<size_t>(p.nodes[i].parent)]; a = (std::max)(a, e[i]); }
    return e;
}
inline std::string below(const std::vector<std::string>& ps, int cell, int at) { const std::string& a = ps[static_cast<size_t>(cell)]; const std::string& b = ps[static_cast<size_t>(at)]; return at == cell ? std::string(".") : b.substr(a.size() + 1); }
inline bool counts(const Node& n, bool num) { const std::string t = clean(n.name); return n.shown && !t.empty() && (!num || t.find_first_of("0123456789") != std::string::npos); }
// 칸 안의 자리: 경로와 그 경로의 몇째인지. 값 자리는 수가 든 글만 센다: 앞에 "광고"·"리뷰" 같은 글이 더 있어도 자리가 밀리지 않는다
// shortcut: 같은 경로의 수가 든 글이 칸마다 더하거나 빠지면 자리가 밀린다. 0-2에서 20곳 화면으로 깨지는 곳이 나오면 이름표로 찾는 길을 더한다
inline std::string place(const Page& p, const std::vector<std::string>& ps, int cell, int at, bool num) {
    const std::string rel = below(ps, cell, at); int k = 0; for (int i = cell; i < at; ++i) k += counts(p.at(i), num) && below(ps, cell, i) == rel;
    return rel + "#" + std::to_string(k);
}
inline int find(const Page& p, const std::vector<std::string>& ps, const std::vector<int>& end, int cell, const std::string& where, bool num) {
    const size_t h = where.rfind('#'); if (h == std::string::npos) return -1; const std::string rel = where.substr(0, h); int k = std::atoi(where.c_str() + h + 1);
    for (int i = cell; i < end[static_cast<size_t>(cell)]; ++i) if (counts(p.at(i), num) && below(ps, cell, i) == rel && k-- == 0) return i;
    return -1;
}
inline bool digit(char c) { return c >= '0' && c <= '9'; }
inline bool holds(const std::string& text, const std::string& v) {  // 수가 이어진 자리에서 끊기지 않게 찾는다: "10"은 "110"에 없다
    for (size_t at = text.find(v); at != std::string::npos; at = text.find(v, at + 1)) if ((at == 0 || !digit(text[at - 1])) && (at + v.size() >= text.size() || !digit(text[at + v.size()]))) return true;
    return false;
}
inline std::string labelWord(const std::string& s) {  // 이름표는 일반 낱말일 때만 담는다. 상품 이름 같은 화면 글은 담지 않는다
    using namespace cellrule; const std::string l = lower(clean(s));
    if (l.empty() || l.size() > 30 || l.find_first_of("0123456789") != std::string::npos) return {};
    for (const std::regex* r : {&comments, &views, &likes, &viewers, &reviews, &rating, &when, &length, &old, &ship, &rent, &card, &save}) if (hit(l, *r)) return clean(s);
    return {};
}
// 같은 경로의 보이는 칸을 감싼 묶음마다 차례(문서 차례). 배울 때와 읽을 때 같은 것으로 센다
inline std::map<int, int> boxOrder(const Page& p, const std::vector<std::string>& ps, const std::string& path) {
    std::map<int, int> o; for (size_t k = 0; k < p.nodes.size(); ++k) if (ps[k] == path && p.nodes[k].shown) o.emplace(p.nodes[k].parent, 0);
    int n = 0; for (auto& b : o) b.second = n++;  // 부모 번호 차례가 문서 차례다
    return o;
}
template <class M> std::string most(const M& votes, size_t& count) { std::string best; count = 0; for (const auto& v : votes) if (v.second > count) { count = v.second; best = v.first; } return best; }
}  // namespace recipe

// 사용자가 "맞아"라고 한 목록에서 읽는 법을 뽑는다. 칸의 절반 넘게에서 같은 자리여야 남긴다
inline Recipe learn(const Page& p, const List& l, const std::string& site, const std::string& screen, const std::vector<std::string>& find = {}) {
    using namespace recipe; Recipe r; r.site = site; r.screen = screen; r.where = shapeOf(p.url, find); if (l.cells.empty()) return r;
    const auto ps = paths(p); const auto end = ends(p);
    std::map<std::string, size_t> at, name; std::map<What, std::map<std::string, size_t>> slot; std::map<What, std::string> label;
    for (const Cell& c : l.cells) {
        if (c.node < 0 || static_cast<size_t>(c.node) >= p.nodes.size()) continue;
        ++at[ps[static_cast<size_t>(c.node)]];
        // 이름이 그림 링크와 글 링크 둘에 있는 칸도 있다: 칸마다 이름이 있는 자리를 모두 한 표씩 세어 가장 많은 칸에 있는 자리를 고른다
        std::set<std::string> here; for (int i = c.node; i < end[static_cast<size_t>(c.node)]; ++i) if (p.at(i).shown && clean(p.at(i).name) == c.name) here.insert(place(p, ps, c.node, i, false));
        for (const std::string& h : here) ++name[h];
        for (const Value& v : c.values) {  // 값이 "9,901"+"원"처럼 나뉘어 있으면 앞의 수가 든 글을 자리로 본다
            static const std::regex lead("[0-9][0-9,.]*"); std::smatch m; const std::string first = std::regex_search(v.text, m, lead) ? m.str() : v.text;
            for (const std::string& want : {v.text, first}) {
                int got = -1; for (int i = c.node; i < end[static_cast<size_t>(c.node)] && got < 0; ++i) if (p.at(i).shown && p.at(i).kind == Kind::Text && holds(clean(p.at(i).name), want)) got = i;
                if (got < 0) continue;
                ++slot[v.what][place(p, ps, c.node, got, true)]; if (!label.count(v.what)) label[v.what] = labelWord(v.label); break;
            }
        }
    }
    const size_t half = l.cells.size() / 2 + 1; size_t n = 0;
    r.path = most(at, n); if (n < half) { r.path.clear(); return r; }
    // 배운 칸이 한 묶음에만 있으면 그 묶음의 자리를 담는다. 같은 꼴의 다른 묶음(다른 상품 묶음 등)은 읽지 않는다
    std::set<int> mine; for (const Cell& c : l.cells) if (c.node >= 0 && static_cast<size_t>(c.node) < p.nodes.size() && ps[static_cast<size_t>(c.node)] == r.path) mine.insert(p.at(c.node).parent);
    const auto order = boxOrder(p, ps, r.path); if (mine.size() == 1 && order.count(*mine.begin())) { r.box = order.at(*mine.begin()); r.boxes = static_cast<int>(order.size()); }
    r.name = most(name, n); if (n < half) { r.name.clear(); return r; }
    for (const auto& s : slot) { const std::string w = most(s.second, n); if (n >= half) r.values.push_back({w, s.first, label[s.first]}); }
    return r;
}

namespace recipe {
inline std::optional<double> valueIn(const std::string& text, What w, const Today& t) {  // 그 종류의 꼴일 때만 수로 본다: 날짜는 가격이 아니다
    std::smatch m;
    switch (w) {
    case What::Price: case What::OldPrice: case What::OtherMoney: if (std::regex_search(text, m, cellrule::money)) return numberOf(m.str()); if (whole(text, cellrule::number)) return numberOf(text); return std::nullopt;  // 수만 있는 글은 "원"이 옆 글로 나뉜 것
    case What::Date: case What::Period: return dateOf(text, t);
    case What::Length: { const double x = secondsOf(text); if (x > 0) return x; return std::nullopt; }
    default: if (text.find_first_of("0123456789") != std::string::npos) return numberOf(text); return std::nullopt;
    }
}
}  // namespace recipe

// 읽는 법으로만 읽는다. 같은 경로의 칸을 감싼 묶음마다 보고, 칸의 절반 넘게에서 값 자리가 다 맞는 묶음만 읽는다(옆에 같은 꼴의 다른 목록이 있어도 섞지 않는다)
// 묶음 자리(box)가 있으면 그 차례의 묶음만 보고, 묶음 수가 배울 때와 다르면 모양이 바뀐 것으로 본다. 맞는 묶음이 없으면(칸이 0개이거나 값 자리가 비면) 모양이 바뀐 것으로 본다
inline Read2 readWith(const Page& p, const Recipe& r, const Today& t) {
    using namespace recipe; Read2 o; o.why = "칸 0 또는 값 빔"; if (r.path.empty() || r.name.empty()) { o.changed = true; return o; }
    const auto ps = paths(p); const auto end = ends(p);
    auto linkOf = [&](int i) { for (; i >= 0; i = p.at(i).parent) if (p.at(i).kind == Kind::Link && parse(p.at(i).url).ok) return p.at(i).url; return std::string(); };
    struct Box { std::vector<Cell> cells; size_t full = 0; };
    std::map<int, Box> boxes;
    for (size_t k = 0; k < p.nodes.size(); ++k) {
        const int at = static_cast<int>(k); if (ps[k] != r.path || !p.nodes[k].shown) continue;
        Box& b = boxes[p.nodes[k].parent];  // 이름이 없는 칸만 있는 묶음도 차례에 센다(boxOrder 와 같게)
        const int nm = recipe::find(p, ps, end, at, r.name, false); if (nm < 0) continue;
        Cell c; c.node = at; c.name = clean(p.at(nm).name); c.url = linkOf(nm);
        for (int i = at; i < end[k] && c.url.empty(); ++i) if (p.at(i).kind == Kind::Link && parse(p.at(i).url).ok) c.url = p.at(i).url;
        for (int i = at; i < end[k]; ++i) if (p.at(i).shown && p.at(i).kind == Kind::Text) { c.ad = c.ad || adText(p.at(i).name); c.notice = c.notice || noticeText(p.at(i).name); }
        size_t got = 0;
        for (const Slot& sl : r.values) {
            const int v = recipe::find(p, ps, end, at, sl.path, true); if (v < 0) continue;
            const std::string text = clean(p.at(v).name); const auto num = valueIn(text, sl.what, t); if (!num) continue;
            c.values.push_back({sl.what, text, sl.label, *num, *num}); ++got;
        }
        b.full += got == r.values.size(); b.cells.push_back(std::move(c));
    }
    if (r.box >= 0 && !boxes.empty() && static_cast<int>(boxes.size()) != r.boxes) { o.changed = true; o.why = "묶음 수 다름"; return o; }  // 같은 꼴 묶음이 더하거나 빠지면 차례가 밀려 다른 묶음을 읽는다. 하나도 없으면 칸 0
    int n = 0;
    for (auto& b : boxes) if ((r.box < 0 || r.box == n++) && b.second.full * 2 > b.second.cells.size()) for (Cell& c : b.second.cells) { o.list.ads += c.ad; o.list.notices += c.notice; o.list.cells.push_back(std::move(c)); }
    o.changed = o.list.cells.empty(); if (!o.changed) o.why.clear();
    return o;
}

// ---- 파일 꼴: "suzune-anysite-recipe 4\n" 뒤에 읽는 법마다 한 줄. 칸은 탭으로 나눈다 ----
// 사이트 \t 화면 종류 \t 주소 꼴 \t 칸 경로 \t 이름 자리 \t 묶음 자리/묶음 수(없으면 *) \t 값 수 \t (값 자리 \t 종류 \t 이름표) × 값 수. 앞 판(1~3)은 읽지 않는다
inline std::string write(const std::vector<Recipe>& rs) {
    std::string s = "suzune-anysite-recipe 4\n";
    for (const Recipe& r : rs) {
        s += clean(r.site) + "\t" + clean(r.screen) + "\t" + r.where + "\t" + r.path + "\t" + r.name + "\t" + (r.box < 0 ? std::string("*") : std::to_string(r.box) + "/" + std::to_string(r.boxes)) + "\t" + std::to_string(r.values.size());
        for (const Slot& v : r.values) s += "\t" + v.path + "\t" + whatName(v.what) + "\t" + clean(v.label);
        s += "\n";
    }
    return s;
}
inline bool parse(const std::string& s, std::vector<Recipe>& out) {  // 한 줄이라도 틀리면 하나도 읽지 않는다
    out.clear(); std::stringstream ss(s); std::string line;
    if (!std::getline(ss, line) || line != "suzune-anysite-recipe 4") return false;
    auto what = [](const std::string& w, What& o) { for (int i = 0; i <= static_cast<int>(What::Count); ++i) if (w == whatName(static_cast<What>(i))) { o = static_cast<What>(i); return true; } return false; };
    while (std::getline(ss, line)) {
        std::vector<std::string> f; for (size_t a = 0;;) { const size_t b = line.find('\t', a); f.push_back(line.substr(a, b - a)); if (b == std::string::npos) break; a = b + 1; }
        if (f.size() < 3 || f[2].empty()) { out.clear(); return false; }
        const std::string where = f[2]; f.erase(f.begin() + 2);  // 아래는 주소 꼴 칸을 뺀 3판과 같다
        auto digits = [](const std::string& x) { return !x.empty() && x.size() <= 3 && x.find_first_not_of("0123456789") == std::string::npos; };
        if (f.size() < 6 || f[0].empty() || f[1].empty() || f[2].empty() || f[3].empty() || !digits(f[5])) { out.clear(); return false; }
        const size_t slash = f[4].find('/'); int box = -1, boxes = 0;
        if (f[4] != "*") { if (slash == std::string::npos || !digits(f[4].substr(0, slash)) || !digits(f[4].substr(slash + 1))) { out.clear(); return false; } box = std::atoi(f[4].c_str()); boxes = std::atoi(f[4].c_str() + slash + 1); if (box >= boxes) { out.clear(); return false; } }
        const size_t n = static_cast<size_t>(std::atoi(f[5].c_str())); if (f.size() != 6 + n * 3) { out.clear(); return false; }
        Recipe r{f[0], f[1], where, f[2], f[3], {}, box, boxes};
        for (size_t i = 0; i < n; ++i) { Slot v{f[6 + i * 3], What::Count, f[8 + i * 3]}; if (v.path.empty() || !what(f[7 + i * 3], v.what)) { out.clear(); return false; } r.values.push_back(v); }
        out.push_back(std::move(r));
    }
    return true;
}

// 읽는 법 모음. 기억과 같은 암호화 파일(memfile, 현재 Windows 계정의 DPAPI)에 둔다
class Book {
public:
    explicit Book(std::filesystem::path file) : file_(std::move(file)) {}
    bool load() {  // 파일이 없으면 빈 책. 풀지 못하거나 꼴이 틀리면 false 이고 아무것도 읽지 않는다
        std::string plain; const memfile::Read got = memfile::readFile(file_, kMaxBytes, plain); all_.clear();
        if (got == memfile::Read::None) return true;
        return got == memfile::Read::Ok && parse(plain, all_);
    }
    bool save() const { return memfile::writeFile(file_, write(all_)); }
    // 열린 주소의 꼴에 맞는 읽는 법. 여럿이면 배운 질의 열쇠가 많은 것. 사이트 이름이나 화면 종류 낱말로는 찾지 않는다
    const Recipe* find(const std::string& url, const std::vector<std::string>& words = {}) const { const Recipe* best = nullptr; int most = -1; for (const Recipe& r : all_) if (const int n = recipe::fits(r.where, url, words); n > most) { most = n; best = &r; } return best; }
    // 같은 주소 꼴이면 바꾼다. 화면 종류는 호스트(주소 꼴의 호스트)마다 kPerSite 개까지(v11 §3-3, B ⑦: 등록 도메인 하나를 두 곳이 함께 씀): 넘으면 넣지 않고 false
    bool put(const Recipe& r) {
        if (r.where.empty()) return false;
        for (Recipe& x : all_) if (x.where == r.where) { x = r; return true; }
        if (std::count_if(all_.begin(), all_.end(), [&](const Recipe& x) { return hostOf(x.where) == hostOf(r.where); }) >= kPerSite) return false;
        all_.push_back(r); return true;
    }
    static constexpr int kPerSite = 3;
    static std::string hostOf(const std::string& where) { return where.substr(0, where.find_first_of("/?")); }
private:
    static constexpr size_t kMaxBytes = 256 * 1024;
    std::filesystem::path file_; std::vector<Recipe> all_;
};

}  // namespace site
