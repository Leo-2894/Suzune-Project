#pragma once
// 목록 읽기와 견주기(Issue #144 v5 §3-3, §3-4). 사이트 이름을 모르고, 모델을 부르지 않고, 화면을 직접 읽지 않는다.
// 1. 문서 뿌리부터의 길과 속 꼴이 같은 요소가 4개 이상 되풀이되는 곳을 칸으로 본다.
// 2. 겹치면 물건 하나를 온전히 담은 바깥쪽을 쓴다. 바깥쪽이 여러 물건을 담은 구역이면 안쪽을 쓴다.
// 3. 칸마다 이름, 주소, 값을 뽑는다. 값의 뜻은 옆의 이름표, 표의 머리, 값의 꼴로만 정한다.
// 4(v9 0-1e). 같은 꼴 칸이 이웃한 여러 묶음에 나뉘면 하나로 합친다: 넘기는 쪽("1 / 3"), 같은 표의 날짜 칸, 한 글자 색인 제목으로만 나뉜 것. 그 밖의 이웃 묶음은 v5대로 따로다.
//    목록 항목(listitem)은 2칸부터 목록으로 본다. 값이 없는 목록도 메뉴 자리가 아니면 읽는다(이름으로 열기에 쓴다).
#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <map>
#include <optional>
#include <regex>
#include <set>
#include <string>
#include <vector>
#include "site.hpp"

namespace site {

enum class What { Price, OldPrice, OtherMoney, Comments, Views, Likes, Viewers, Reviews, Rating, Date, Period, Length, Rank, Count };
inline const char* whatName(What w) {
    static const char* const n[] = {"price", "old_price", "other_money", "comments", "views", "likes", "viewers", "reviews", "rating", "date", "period", "length", "rank", "count"};
    return n[static_cast<size_t>(w)];
}
// num: 견줄 수. 날짜는 1970년부터의 분, 길이는 초. end: 기간의 끝
struct Value { What what = What::Count; std::string text, label; double num = 0, end = 0; };
struct Cell { int node = -1; std::string name, url; std::vector<Value> values; bool ad = false, notice = false; };
struct List { std::string title; std::vector<Cell> cells; int ads = 0, notices = 0; bool side = false, joined = false; };  // side: 메뉴 자리에 있음. joined: 여러 묶음(넘기는 쪽·날짜 칸·색인)을 합친 목록
struct Today { int y = 1970, m = 1, d = 1, minute = 0; };

// ---- 수와 날짜 ----
inline long long daysOf(int y, int m, int d) {  // 1970-01-01 이 0
    y -= m <= 2; const long long era = y / 400; const int yoe = y - static_cast<int>(era) * 400, doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
    return era * 146097 + yoe * 365 + yoe / 4 - yoe / 100 + doy - 719468;
}
inline double numberOf(const std::string& s) {  // 1,234 / 1.2만 / 3만 5천 / 1.5K
    static const std::regex r("([0-9][0-9,]*(?:\\.[0-9]+)?)\\s*(억|만|천|[kKmM](?![a-zA-Z]))?"); double sum = 0; bool unit = false;
    for (std::sregex_iterator i(s.begin(), s.end(), r), e; i != e; ++i) {
        std::string n = (*i)[1].str(); n.erase(std::remove(n.begin(), n.end(), ','), n.end()); const std::string u = lower((*i)[2].str());
        const double v = std::atof(n.c_str()) * (u == "억" ? 1e8 : u == "만" ? 1e4 : u == "천" || u == "k" ? 1e3 : u == "m" ? 1e6 : 1);
        if (!sum) sum = v; else if (unit) sum += v; else break;
        unit = u == "억" || u == "만" || u == "천"; if (!unit) break;
    }
    return sum;
}
inline std::optional<double> dateOf(const std::string& s, const Today& t) {
    static const std::regex full("((?:19|20)[0-9]{2}|[0-9]{2})\\s*(?:[./-]|년)\\s*([0-9]{1,2})\\s*(?:[./-]|월)\\s*([0-9]{1,2})"), month("((?:19|20)[0-9]{2})\\s*(?:[./-]|년)\\s*([0-9]{1,2})"),
        md("([0-9]{1,2})\\s*(?:[./-]|월)\\s*([0-9]{1,2})"), clock("([0-9]{1,2}):([0-9]{2})"), ago("([0-9]+)\\s*(초|분|시간|일|주|주일|개월|달|년)\\s*(전|후)"), agoEn("([0-9]+|an?)\\s*(second|minute|hour|day|week|month|year)s? ago");
    std::smatch m; const double now = static_cast<double>(daysOf(t.y, t.m, t.d) * 1440); auto at = [](const std::ssub_match& x) { return std::atoi(x.str().c_str()); };
    const std::string low = lower(s); double time = 0; if (std::regex_search(s, m, clock)) time = at(m[1]) * 60 + at(m[2]);
    auto ok = [](int mo, int d) { return mo >= 1 && mo <= 12 && d >= 1 && d <= 31; };
    if (std::regex_search(s, m, ago)) {
        const std::string u = m[2]; const double k = u == "초" ? 0 : u == "분" ? 1 : u == "시간" ? 60 : u == "일" ? 1440 : u == "주" || u == "주일" ? 10080 : u == "년" ? 525600 : 43200;
        return now + t.minute + (m[3] == "전" ? -1 : 1) * at(m[1]) * k;
    }
    if (std::regex_search(low, m, agoEn)) {
        const std::string u = m[2]; const double k = u == "second" ? 0 : u == "minute" ? 1 : u == "hour" ? 60 : u == "day" ? 1440 : u == "week" ? 10080 : u == "month" ? 43200 : 525600;
        return now + t.minute - (std::isdigit(static_cast<unsigned char>(m[1].str()[0])) ? at(m[1]) : 1) * k;
    }
    if (low.find("방금") != std::string::npos || low.find("just now") != std::string::npos) return now + t.minute;
    if (std::regex_search(s, m, full) && ok(at(m[2]), at(m[3]))) { const int y = at(m[1]); return static_cast<double>(daysOf(y < 100 ? 2000 + y : y, at(m[2]), at(m[3])) * 1440) + time; }
    if (std::regex_search(s, m, month) && ok(at(m[2]), 1)) return static_cast<double>(daysOf(at(m[1]), at(m[2]), 1) * 1440);
    if (s.find("그제") != std::string::npos) return now - 2880 + time;
    if (s.find("어제") != std::string::npos || low.find("yesterday") != std::string::npos) return now - 1440 + time;
    if (s.find("내일") != std::string::npos) return now + 1440 + time;
    if (s.find("오늘") != std::string::npos) return now + time;
    if (std::regex_search(s, m, md) && ok(at(m[1]), at(m[2]))) return static_cast<double>(daysOf(t.y, at(m[1]), at(m[2])) * 1440) + time;  // shortcut: 해가 없으면 올해로 본다, 해를 넘기는 목록을 다룰 때 이웃 칸과 맞춘다
    if (time > 0 || std::regex_search(s, m, clock)) return now + time;
    return std::nullopt;
}
inline double secondsOf(const std::string& s) {  // 1:02:03 / 12:34 / 2시간 33분
    static const std::regex clock("(?:([0-9]+):)?([0-9]{1,2}):([0-9]{2})"), word("([0-9]+)\\s*(시간|분|초)"); std::smatch m;
    if (std::regex_search(s, m, clock)) return std::atof(m[1].str().c_str()) * 3600 + std::atof(m[2].str().c_str()) * 60 + std::atof(m[3].str().c_str());
    double o = 0; for (std::sregex_iterator i(s.begin(), s.end(), word), e; i != e; ++i) o += std::atof((*i)[1].str().c_str()) * ((*i)[2] == "시간" ? 3600 : (*i)[2] == "분" ? 60 : 1);
    return o;
}

// ---- 칸 속의 글 ----
namespace cellrule {
// 여러 조각으로 나뉜 글을 잇는다: "267,590"+"원", "("+"815"+")", "2026.11.01"+"~"+"2026.12.31"
inline const std::regex number("[0-9][0-9,]*(?:\\.[0-9]+)?\\+?"), sign("₩|￦|\\$|KRW"), unit("(?:원|만원|만|천|억|위|%|개|명|건|점|회|분|초|시간|일|권|화|편|장)(?:\\s?(?:전|후|이내|시청|시청 중|참여))?"), open("[(\\[]"), shut("[)\\]]");
inline const std::regex money("(?:₩|￦|\\$|KRW)\\s*[0-9][0-9,.]*|[0-9][0-9,]*(?:\\.[0-9]+)?\\s*(?:만\\s*(?:[0-9]+\\s*천\\s*)?)?원(?![^ -~])"), percent("[0-9.]+\\s*%");
inline const std::string sep1 = "\\s*(?:[./-]|년)\\s*", sep2 = "\\s*(?:[./-]|월)\\s*";  // 한글은 바이트로 나뉘므로 [ ] 안에 넣지 않는다. 4.9 같은 별점과 섞이지 않게 해가 없는 날짜는 두 자리씩이거나 점으로 끝날 때만 본다
inline const std::string day = "(?:(?:(?:19|20)[0-9]{2}|[0-9]{2})" + sep1 + "[0-9]{1,2}" + sep2 + "[0-9]{1,2}(?:\\s*일|\\.)?|[0-9]{1,2}\\s*월\\s*[0-9]{1,2}\\s*일|(?:0[1-9]|1[0-2])[./-](?:0[1-9]|[12][0-9]|3[01])\\.?|(?:0?[1-9]|1[0-2])\\.\\s?(?:3[01]|[0-2]?[0-9])\\.)(?:\\s*\\(?(?:월|화|수|목|금|토|일)\\)?)?";
inline const std::regex date("(?:^|[^0-9.,/:-])(" + day + "(?:\\s*,?\\s*[0-9]{1,2}:[0-9]{2}(?::[0-9]{2})?)?)(?![0-9,/:])"), period(day + "\\s*(?:~|–|—|-|부터)\\s*(?:" + day + "|[0-9]{1,2}\\s*(?:일)?)"), openEnd(day + "\\s*~"),
    ago("[0-9]+\\s*(?:초|분|시간|일|주일|주|개월|달|년)\\s*(?:전|후)(?![^ -~])|(?:[0-9]+|an?) (?:second|minute|hour|day|week|month|year)s? ago|방금(?: ?전)?|(?:오늘|어제|그제|내일)(?:\\s*[0-9]{1,2}:[0-9]{2}|$)"), yearMonth("(?:19|20)[0-9]{2}\\s*[./-]\\s*(?:0[1-9]|1[0-2])(?![0-9.])");
inline const std::regex clock("[0-9]{1,2}:[0-9]{2}"), longClock("[0-9]{1,2}:[0-9]{2}:[0-9]{2}"), hours("(?:[0-9]+\\s*시간\\s*)?[0-9]+\\s*분(?:\\s*[0-9]+\\s*초)?|[0-9]+\\s*시간"), rank("([0-9]+)\\s*위|#([0-9]{1,3})"), star("[0-5]\\.[0-9]{1,2}\\s*(?:점)?|[0-5]\\s*점");
inline const std::regex counter("명|개|건|회|권|화|편");
inline const std::regex bracket("\\s*[(\\[]\\s*([0-9][0-9,.]*(?:만|천|[kK])?\\+?)\\s*[)\\]]\\s*"), bare("\\+?\\s*[0-9][0-9,]*(?:\\.[0-9]+)?\\s*(?:만|천|억|[kKmM])?\\+?\\s*(?:개|명|건|회|권|화|편|장|\\.)?");
// 이름표. 한국어와 영어의 일반 낱말만 쓴다
inline const std::regex comments("댓글|답글|덧글|리플|코멘트|reply|replies|comment"), views("조회|읽음|재생 ?수|view|\\bhits?\\b"), likes("추천|좋아요|공감|찜|like|vote|하트|♥|♡|❤"), viewers("시청|보는 중|관람 중|watching|viewer"), reviews("리뷰|후기|상품평|구매평|평가|review|rating"),
    rating("평점|별점|만점"), when("날짜|등록|작성|일시|일자|게시일|시간|출시|발매|date|posted|time"), idno("^(?:번호|no\\.?|id|#)$"), length("재생 ?시간|러닝 ?타임|소요|조리|이내|길이|duration|runtime");
inline const std::regex old("기존|정가|원가|원래|이전 ?가|할인 ?전|출시가|소비자가|was|list price|original"), ship("배송|운임|shipping|delivery"), rent("월 |렌탈|약정|할부|개월|/월|per month"), card("카드|페이|첫 ?구매|쿠폰|회원|멤버십"), save("적립|포인트|캐시백|혜택|절약|할인 ?금액|할인액|save"), each("당$|당 |/ ?[0-9]*(?:g|ml|kg|l|개|매|장)\\b");
}  // namespace cellrule

struct Piece { std::string text; int node = -1, col = -1; };  // col: 표의 칸
class Reader {
public:
    Reader(const Page& p, const Today& t) : p_(p), t_(t) {}
    std::vector<List> read() {
        prepare(); std::vector<Found> all = repeats(); std::vector<Found> good;
        for (Found& f : all) if (fill(f, {}, f.least)) good.push_back(std::move(f));
        std::stable_sort(good.begin(), good.end(), [&](const Found& a, const Found& b) { return depth_[u(a.at[0])] < depth_[u(b.at[0])]; });
        std::vector<char> taken(p_.nodes.size(), 0), gone(good.size(), 0); std::vector<size_t> keep;
        for (size_t i = 0; i < good.size(); ++i) {
            Found& f = good[i]; if (std::any_of(f.at.begin(), f.at.end(), [&](int x) { return inside(x, taken); })) continue;
            if (section(f, good, i)) continue;
            for (int x : f.at) taken[u(x)] = 1;
            keep.push_back(i);
        }
        std::sort(keep.begin(), keep.end(), [&](size_t a, size_t b) { return good[a].at[0] < good[b].at[0]; });
        std::vector<List> out; for (size_t i : keep) out.push_back(std::move(good[i].list));
        return out;
    }

private:
    struct Found { std::vector<int> at; List list; size_t least = 4; bool bare = false, joined = false; };  // least: 목록으로 볼 가장 적은 칸 수. bare: 값이 없는 목록. joined: 여러 묶음을 합친 목록
    static bool digits(const std::string& s) { return s.find_first_of("0123456789") != std::string::npos; }
    static size_t u(int i) { return static_cast<size_t>(i); }
    const Node& n(int i) const { return p_.nodes[u(i)]; }

    void prepare() {
        const size_t c = p_.nodes.size(); depth_.assign(c, 0); end_.assign(c, 0); way_.assign(c, 0); off_.assign(c, 0); texts_.assign(c, 0); bare_.assign(c, 0); kids_.assign(c, {});
        for (size_t i = 0; i < c; ++i) {
            const Node& x = p_.nodes[i]; const std::string tag = std::to_string(static_cast<int>(x.kind)) + x.role; tag_.push_back(std::hash<std::string>{}(tag)); end_[i] = static_cast<int>(i) + 1;
            off_[i] = x.role == "radiogroup" || x.kind == Kind::Combo;
            if (x.parent >= 0) { const size_t a = u(x.parent); depth_[i] = depth_[a] + 1; way_[i] = way_[a] * 1000003u ^ tag_[i]; off_[i] = off_[i] || off_[a]; kids_[a].push_back(static_cast<int>(i)); } else way_[i] = tag_[i];
        }
        for (size_t i = c; i-- > 0;) {
            const Node& x = p_.nodes[i]; if (x.kind == Kind::Text && x.shown && !clean(x.name).empty()) ++texts_[i];
            if (x.kind == Kind::Link && x.shown && !texts_[i] && readable(clean(x.name))) { ++texts_[i]; bare_[i] = 1; }  // 글 없이 이름만 있는 링크
            if (x.parent >= 0) { const size_t a = u(x.parent); end_[a] = (std::max)(end_[a], end_[i]); texts_[a] += texts_[i]; }
        }
    }
    bool inside(int x, const std::vector<char>& in) const { for (; x >= 0; x = n(x).parent) if (in[u(x)]) return true; return false; }

    // 속 꼴: 안에 있는 요소의 길(칸에서부터 7단계까지)의 모음
    std::set<size_t> shape(int at) const {
        std::set<size_t> o; std::vector<std::pair<int, size_t>> todo{{at, 1}};
        while (!todo.empty() && o.size() < 300) {
            const auto [x, way] = todo.back(); todo.pop_back(); if (depth_[u(x)] - depth_[u(at)] >= 7) continue;
            for (int k : kids_[u(x)]) if (n(k).shown) { const size_t w = way * 1000003u ^ tag_[u(k)]; o.insert(w); todo.push_back({k, w}); }
        }
        return o;
    }
    static bool alike(const std::set<size_t>& a, const std::set<size_t>& b) {
        size_t both = 0; for (size_t x : a) both += b.count(x); const size_t any = a.size() + b.size() - both;
        return any == 0 || both * 10 >= any * 4 || both * 10 >= (std::min)(a.size(), b.size()) * 8;
    }
    std::vector<Found> repeats() const {
        std::map<size_t, std::vector<int>> same; std::vector<Found> out;
        for (size_t i = 0; i < p_.nodes.size(); ++i) if (!off_[i] && p_.nodes[i].shown && texts_[i] && texts_[i] <= 400 && p_.nodes[i].kind != Kind::Text) same[way_[i]].push_back(static_cast<int>(i));
        for (const auto& g : same) {
            if (g.second.size() < 2) continue;
            std::vector<std::pair<std::set<size_t>, std::vector<int>>> kinds;
            for (int x : g.second) {
                const std::set<size_t> s = shape(x); if (s.empty()) continue;
                auto k = std::find_if(kinds.begin(), kinds.end(), [&](const auto& y) { return alike(y.first, s); });
                if (k == kinds.end()) { kinds.push_back({s, {x}}); continue; }
                k->second.push_back(x); if (s.size() > k->first.size()) k->first = s;
            }
            for (auto& k : kinds) if (k.second.size() >= 2) runs(k.second, out);
        }
        return out;
    }
    bool item(int x) const { return n(x).kind == Kind::Item || n(x).role == "listitem" || n(x).role == "article"; }
    int up(int x, int most, bool (*is)(const Node&)) const { for (int k = 0; x >= 0 && k <= most; x = n(x).parent, ++k) if (is(n(x))) return x; return -1; }
    static bool slide(const Node& x) { static const std::regex r("\\s*[0-9]+\\s*/\\s*[0-9]+\\s*"); return std::regex_match(clean(x.name), r); }  // 넘기는 쪽의 이름표 "1 / 3"
    static bool gridCell(const Node& x) { return x.role == "gridcell" || x.role == "cell"; }
    bool joinable(int a, int b) const {  // 다른 묶음에 든 이웃한 두 칸이 한 목록인가: 넘기는 쪽, 같은 표의 날짜 칸, 한 글자 색인 제목으로만 나뉨
        const int pa = n(a).parent, pb = n(b).parent;
        const int sa = up(pa, 3, slide), sb = up(pb, 3, slide); if (sa >= 0 && sb >= 0 && sa != sb && n(sa).parent == n(sb).parent) return true;
        const int ca = up(pa, 3, gridCell), cb = up(pb, 3, gridCell); if (ca >= 0 && cb >= 0 && ca != cb && (n(ca).parent == n(cb).parent || n(n(ca).parent).parent == n(n(cb).parent).parent)) return true;
        size_t heads = 0;
        for (int i = end_[u(a)]; i < b; ++i) if (n(i).kind == Kind::Heading && n(i).shown) { const std::string t = clean(n(i).name); size_t chars = 0; for (char ch : t) chars += (static_cast<unsigned char>(ch) & 0xC0) != 0x80; if (chars > 1) return false; ++heads; }
        return heads > 0;
    }
    void runs(const std::vector<int>& all, std::vector<Found>& out) const {  // 여러 묶음에 나뉜 한 목록은 합친다. 나머지는 v5 그대로 나눈다
        std::vector<int> rest;
        for (size_t from = 0; from < all.size();) {
            size_t to = from + 1; bool joined = false;
            while (to < all.size() && (n(all[to]).parent == n(all[to - 1]).parent || joinable(all[to - 1], all[to]))) { joined = joined || n(all[to]).parent != n(all[to - 1]).parent; ++to; }
            const std::vector<int> run(all.begin() + static_cast<std::ptrdiff_t>(from), all.begin() + static_cast<std::ptrdiff_t>(to)); from = to;
            if (joined) { Found f; f.at = run; f.joined = true; f.least = std::all_of(run.begin(), run.end(), [&](int x) { return item(x); }) ? 2 : 4; if (run.size() >= f.least) out.push_back(std::move(f)); }
            else rest.insert(rest.end(), run.begin(), run.end());
        }
        const size_t before = out.size(); if (rest.size() >= 4) split(rest, out);
        std::set<int> used; for (size_t k = before; k < out.size(); ++k) used.insert(out[k].at.begin(), out[k].at.end());
        std::map<int, std::vector<int>> by; for (int x : rest) if (!used.count(x)) by[n(x).parent].push_back(x);
        for (auto& g : by) if (g.second.size() >= 2 && g.second.size() < 4 && std::all_of(g.second.begin(), g.second.end(), [&](int x) { return item(x); })) { Found f; f.at = g.second; f.least = 2; out.push_back(std::move(f)); }  // 4칸보다 작은 목록 항목 묶음
    }
    void split(const std::vector<int>& all, std::vector<Found>& out) const {  // 같은 자리에 놓인 것끼리. 한 줄에 몇 개씩 놓인 것은 위의 자리에서 모은다
        std::vector<int> left = all;
        for (int up = 1; up <= 4 && left.size() >= 4; ++up) {
            std::map<int, std::vector<int>> by; for (int x : left) { int a = x; for (int k = 0; k < up && a >= 0; ++k) a = n(a).parent; by[a].push_back(x); }
            std::vector<int> rest;
            for (auto& g : by) {
                bool lonely = false;  // 옆자리에 4개가 안 되는 것이 있으면 한 단계 위에서 함께 본다
                if (up < 3 && g.first >= 0) for (const auto& h : by) lonely = lonely || (h.first != g.first && h.first >= 0 && h.second.size() < 4 && n(h.first).parent == n(g.first).parent);
                if (g.second.size() >= 4 && !lonely) { Found f; f.at = g.second; out.push_back(std::move(f)); } else rest.insert(rest.end(), g.second.begin(), g.second.end());
            }
            std::sort(rest.begin(), rest.end()); left.swap(rest);
        }
    }
    static size_t middle(std::vector<size_t> v) { if (v.empty()) return 0; std::nth_element(v.begin(), v.begin() + static_cast<std::ptrdiff_t>(v.size() / 2), v.end()); return v[v.size() / 2]; }
    bool section(const Found& f, const std::vector<Found>& all, size_t from) {  // 칸이 아니라 여러 칸을 담은 구역인가: 안의 목록이 칸마다 둘 이상이고, 그 이름들이 구역의 이름보다 길다
        std::vector<char> mine(p_.nodes.size(), 0); for (int x : f.at) mine[u(x)] = 1;
        for (size_t j = from + 1; j < all.size(); ++j) {
            const Found& g = all[j]; if (depth_[u(g.at[0])] <= depth_[u(f.at[0])] || (g.bare && !g.joined)) continue;  // 값 없는 안쪽 목록은 여러 묶음(날짜 칸 등)을 합친 것일 때만 바깥을 구역으로 만든다. 칸 안의 링크·묶음끼리 모인 것이 칸을 쪼개지 않게
            std::vector<char> in(p_.nodes.size(), 0); size_t c = 0; std::set<int> hold; std::vector<size_t> inner, outer;
            for (const Cell& x : g.list.cells) { int a = x.node; while (a >= 0 && !mine[u(a)]) a = n(a).parent; if (a < 0) continue; ++c; hold.insert(a); in[u(x.node)] = 1; inner.push_back(x.name.size()); }
            if (c < hold.size() * 3 / 2 || c < 4 || hold.empty()) continue;
            Found rest; rest.at.assign(hold.begin(), hold.end()); fill(rest, in, 4); for (const Cell& x : rest.list.cells) outer.push_back(x.name.size());
            if (outer.size() * 2 < hold.size() || middle(outer) < middle(inner)) return true;
        }
        return false;
    }

    // ---- 칸 하나 ----
    std::vector<Piece> pieces(int at, const std::vector<char>& skip) const {
        std::vector<Piece> raw, o; int cell = -1;
        for (int i = at; i < end_[u(at)]; ++i) {
            if (!skip.empty() && skip[u(i)]) { i = end_[u(i)] - 1; continue; }
            const Node& x = n(i); if (!x.shown) continue;
            if (n(i).role == "gridcell" || n(i).role == "cell") cell = i;
            std::string t = clean(x.name);
            if (bare_[u(i)]) {}  // 글 없이 이름만 있는 링크는 그 이름이 글이다
            else if (x.kind != Kind::Text) {  // 글로 따로 오지 않는 이름: 그림의 "평점 4.9점" 같은 것은 아래에 글이 없을 때만
                if (texts_[u(i)] || t.empty() || t.size() > 60 || x.kind == Kind::Check || x.kind == Kind::Radio || x.kind == Kind::Button || x.kind == Kind::Edit) continue;
                if (!digits(t)) continue;
            }
            if (!t.empty() && t != "·" && t != "|") raw.push_back({t, i, cell >= 0 && i < end_[u(cell)] ? cell : -1});
        }
        using namespace cellrule;
        static const std::regex tilde("~|–|—|-"), onlyDay(day + "(?:\\s*[0-9]{1,2}:[0-9]{2})?"), numUnit("[0-9][0-9,.]*\\s*(?:만|천|억)?");
        for (size_t i = 0; i < raw.size(); ++i) {
            Piece x = raw[i]; auto next = [&](size_t k) { return i + k < raw.size() ? raw[i + k].text : std::string(); };
            if (x.text.size() > 45) {}
            else if (whole(x.text, sign) && digits(next(1))) { x.text += next(1); ++i; }
            else if (whole(x.text, open) && whole(next(1), number) && whole(next(2), shut)) { x.text += next(1) + next(2); i += 2; }
            else if (!digits(x.text)) {}
            else if (next(1).size() < 4 && whole(next(1), tilde) && whole(x.text, onlyDay) && whole(next(2), onlyDay)) { x.text += " ~ " + next(2); i += 2; }
            else if (whole(x.text, numUnit)) while (next(1).size() < 24 && whole(next(1), unit)) { x.text += next(1); ++i; }
            o.push_back(x);
        }
        return o;
    }
    std::string header(int cell) const {  // 표의 칸이면 같은 차례의 머리글
        if (cell < 0) return {};
        const int row = n(cell).parent; if (row < 0) return {};
        const auto& ks = kids_[u(row)]; const size_t at = static_cast<size_t>(std::find(ks.begin(), ks.end(), cell) - ks.begin());
        for (int a = n(row).parent, up = 0; a >= 0 && up < 3; a = n(a).parent, ++up) for (int i = a + 1; i < row; ++i) if (n(i).role == "columnheader") {
            const auto& hs = kids_[u(n(i).parent)]; if (hs.size() != ks.size()) return {};
            return clean(n(hs[at]).name);
        }
        return {};
    }
    static bool labelOnly(const std::string& s) { using namespace cellrule; const std::string l = lower(s); return s.size() <= 45 && !digits(s) && (hit(l, comments) || hit(l, views) || hit(l, likes) || hit(l, viewers) || hit(l, reviews) || hit(l, rating) || hit(l, when) || hit(l, length) || hit(l, old) || hit(l, ship) || hit(l, rent) || hit(l, card) || hit(l, save)); }
    std::optional<What> meaning(const std::string& label) const {
        using namespace cellrule; const std::string l = lower(label); if (l.empty()) return std::nullopt;
        if (hit(l, comments)) return What::Comments;
        if (hit(l, viewers)) return What::Viewers;
        if (hit(l, views)) return What::Views;
        if (hit(l, reviews)) return What::Reviews;
        if (hit(l, likes)) return What::Likes;
        return std::nullopt;
    }
    void values(std::vector<Piece> ps, size_t i, size_t title, const std::string& url, std::vector<Value>& out) const {  // 한 글에 값이 여럿이면 하나씩 떼며 본다: "2026.12.16 조회 1,234 댓글 5"
        const size_t from = out.size(); value(ps, i, title, url, out); if (out.size() != from + 1 || ps[i].text.size() > 90) return;
        const size_t at = ps[i].text.find(out.back().text), n = out.back().text.size(); if (at == std::string::npos) return;
        std::string lead = clean(ps[i].text.substr(0, at)), rest = clean(ps[i].text.substr(at + n)); if (digits(lead)) std::swap(lead, rest);
        if (digits(rest) && rest.find_first_not_of("0123456789.,:-~()[]+ ") != std::string::npos) { ps[i].text = rest; values(std::move(ps), i, title, url, out); }
    }
    void value(const std::vector<Piece>& ps, size_t i, size_t title, const std::string& url, std::vector<Value>& out) const {
        using namespace cellrule; const std::string& s = ps[i].text; if (!digits(s) && (s.size() > 30 || !hit(s, ago))) return;
        if (s.size() > 90 && s.find("원") == std::string::npos) return;
        const std::string head = lower(header(ps[i].col)), low = lower(s); if (whole(head, idno)) return;
        const std::string before = i && i - 1 != title ? ps[i - 1].text : std::string(), after = i + 1 < ps.size() && i + 1 != title ? ps[i + 1].text : std::string();
        const bool prose = s.size() > 90; std::smatch m; auto add = [&](What w, const std::string& t, double v, double e = 0) { out.push_back({w, clean(t), head.empty() ? clean(before) : head, v, e}); };
        bool any = false;
        if (!prose) for (std::sregex_iterator k(s.begin(), s.end(), money), e; k != e; ++k) {  // 돈. 무슨 돈인지는 바로 앞뒤의 말로 본다
            const std::string lead = lower(s.substr(0, static_cast<size_t>(k->position()))), tail = lower(k->suffix().str()), near = lead + " " + (labelOnly(before) ? lower(before) : "");
            What w = What::Price;
            if (hit(near, old)) w = What::OldPrice;
            else if (hit(near, ship) || hit(near, rent) || hit(near, save) || hit(near, card) || hit(tail, each) || hit(near, each) || hit(tail, save) || hit(tail, ship) || (after.size() <= 30 && (hit(lower(after), card) || hit(lower(after), save)) && !digits(after))) w = What::OtherMoney;
            add(w, k->str(), numberOf(k->str())); any = true;
        }
        if (any || whole(s, percent)) return;
        if (!prose && std::regex_search(s, m, period)) { const std::string t = m.str(); const size_t c = t.find_first_of("~") != std::string::npos ? t.find('~') : std::string::npos; const std::string a = c == std::string::npos ? t.substr(0, t.size() / 2) : t.substr(0, c), b = c == std::string::npos ? t.substr(t.size() / 2) : t.substr(c + 1); if (const auto x = dateOf(a, t_)) { const auto y = dateOf(b, t_); add(What::Period, t, *x, y ? *y : *x); return; } }
        if (!prose && std::regex_search(s, m, openEnd)) if (const auto x = dateOf(m.str(), t_)) { add(What::Period, m.str(), *x, 1e18); return; }
        if (whole(s, longClock)) { add(What::Length, s, secondsOf(s)); return; }
        if (whole(s, clock)) { const bool asDate = ps[i].col >= 0 || hit(head, when) || hit(lower(before), when); if (asDate) add(What::Date, s, *dateOf(s, t_)); else add(What::Length, s, secondsOf(s)); return; }
        if (s.size() <= 60 && std::regex_search(s, m, cellrule::date)) if (const auto x = dateOf(m[1].str(), t_)) { add(What::Date, m[1].str(), *x); return; }
        if (s.size() <= 60 && std::regex_search(low, m, ago)) { const std::string t = s.substr(static_cast<size_t>(m.position()), static_cast<size_t>(m.length())); add(What::Date, t, *dateOf(lower(t), t_)); return; }
        if (s.size() <= 60 && std::regex_search(s, m, yearMonth)) { add(What::Date, m.str(), *dateOf(m.str(), t_)); return; }
        if (s.size() <= 40 && std::regex_search(s, m, hours)) { add(What::Length, m.str(), secondsOf(m.str())); return; }
        if (s.size() <= 30 && std::regex_search(s, m, rank)) { add(What::Rank, m.str(), numberOf(m.str())); return; }
        if (std::regex_match(s, m, bracket)) {  // 제목 바로 뒤의 [7]은 댓글 수, 별점 뒤의 (815)는 리뷰 수
            const bool rated = i && i - 1 != title && (hit(ps[i - 1].text, rating) || whole(ps[i - 1].text, star)); const auto w = meaning(before);
            add(rated ? What::Reviews : w ? *w : i == title + 1 || (i && noFragment(linkOf(ps[i].node)) == noFragment(url) && !url.empty()) ? What::Comments : What::Count, m[1].str(), numberOf(m[1].str())); return;
        }
        if (s.size() > 60) return;
        static const std::regex num("[0-9][0-9,]*(?:\\.[0-9]+)?\\s*(?:만|천|억|[kK](?![a-zA-Z]))?\\+?");
        if (!std::regex_search(s, m, num)) return;
        const std::string t = clean(m.str()), tail = m.suffix().str(), own = clean(lower(m.prefix().str() + " " + (digits(tail) && readable(m.prefix().str()) ? std::string() : std::regex_replace(tail, num, " ")))); std::optional<What> w = own.size() <= 24 ? meaning(own) : std::nullopt;  // 이름표는 같은 글, 표의 머리, 감싼 요소의 이름, 바로 앞 글 차례로 본다
        if (hit(own, rating) && !w) { add(What::Rating, t, numberOf(t)); return; }
        if (!w && (whole(s, bare) || whole(s, number))) {
            w = meaning(head); for (int a = n(ps[i].node).parent, k = 0; !w && a >= 0 && k < 2; a = n(a).parent, ++k) if (n(a).name.size() < 40 && clean(n(a).name) != s) w = meaning(n(a).name);
            if (!w && labelOnly(before)) w = meaning(before);
            if (!w && i && whole(ps[i - 1].text, star)) w = What::Reviews;
            if (!w && whole(s, star) && s.find('.') != std::string::npos) w = What::Rating;
            if (!w) w = What::Count;
        }
        if (w) add(*w, t, numberOf(t));
        else if (s.size() <= 36 && hit(own, counter)) add(What::Count, t, numberOf(t));
    }
    std::string linkOf(int i) const { for (; i >= 0; i = n(i).parent) if (n(i).kind == Kind::Link) return n(i).url; return {}; }
    static bool real(const std::string& url) { return parse(url).ok; }

    bool fill(Found& f, const std::vector<char>& skip, size_t least) {
        std::map<std::string, int> seen; f.list = {};  // 여러 칸에 되풀이되는 주소는 분류나 글쓴이 링크다
        for (int at : f.at) { std::set<std::string> one; for (int i = at; i < end_[u(at)]; ++i) if (n(i).kind == Kind::Link && real(n(i).url)) one.insert(noFragment(n(i).url)); for (const auto& x : one) ++seen[x]; }
        const int many = (std::max)(1, static_cast<int>(f.at.size()) / 5); size_t valued = 0; std::set<std::string> names;
        for (int at : f.at) { Cell c = cell(at, skip, seen, many); if (c.name.empty()) continue; names.insert(c.name); valued += std::any_of(c.values.begin(), c.values.end(), [](const Value& v) { return v.what != What::Rating && v.what != What::OldPrice; }); f.list.cells.push_back(std::move(c)); }
        bool top = false; for (int a = f.at[0]; a >= 0; a = n(a).parent) { f.list.side = f.list.side || n(a).role == "navigation" || n(a).role == "complementary" || n(a).role == "contentinfo"; top = top || n(a).role == "banner"; }
        auto& cs = f.list.cells; f.bare = valued * 2 < cs.size(); const size_t open = static_cast<size_t>(std::count_if(cs.begin(), cs.end(), [&](const Cell& c) { return !c.url.empty() || item(c.node); }));
        if (cs.size() < least || cs.size() * 10 < f.at.size() * 6 || names.size() * 10 < cs.size() * 6 || (f.bare && (f.list.side || top || open * 10 < cs.size() * 6))) return false;  // 값이 없는 목록은 메뉴 자리가 아니고 칸이 열 수 있는 것(주소나 목록 항목)일 때만
        ranks(cs); f.list.joined = f.joined; for (const Cell& c : cs) { f.list.ads += c.ad; f.list.notices += c.notice; }
        for (int i = f.at[0]; i >= 0 && f.list.title.empty() && f.at[0] - i < 60; --i) if (n(i).kind == Kind::Heading && end_[u(i)] <= f.at[0]) f.list.title = clean(n(i).name);
        return true;
    }
    static void ranks(std::vector<Cell>& cs) {  // 순위 이름표가 없어도 칸의 첫 수가 하나씩 커지면 순위다
        size_t up = 0, have = 0; double last = -1;
        for (const Cell& c : cs) if (!c.values.empty() && c.values[0].what == What::Count) { ++have; up += last >= 0 && c.values[0].num == last + 1; last = c.values[0].num; }
        if (have * 10 >= cs.size() * 7 && up * 10 >= (have - 1) * 8) for (Cell& c : cs) if (!c.values.empty() && c.values[0].what == What::Count) c.values[0].what = What::Rank;
    }
    bool plain(const std::string& s) const {  // 이름이 될 수 있는 글: 값이나 표시가 아닌 것
        using namespace cellrule; static const std::regex badge("^(?:광고|ad|new|n|hot|live|공지|베스트|best|무료배송|더보기)$");
        const auto f = plain_.find(s); if (f != plain_.end()) return f->second;
        bool ok = readable(s); if (ok && s.size() < 60) ok = !whole(lower(s), badge) && !(digits(s) && (whole(s, bare) || whole(s, bracket) || whole(s, money) || whole(s, clock) || whole(s, longClock) || (s.size() < 40 && (!readable(std::regex_replace(s, cellrule::date, "")) || whole(s, percent) || whole(s, star))))) && !(s.size() < 40 && whole(lower(s), ago));
        return plain_[s] = ok;
    }
    Cell cell(int at, const std::vector<char>& skip, const std::map<std::string, int>& seen, int many) const {
        Cell c; c.node = at; const std::vector<Piece> ps = pieces(at, skip); if (ps.empty()) return c;
        auto off = [&](int i) { for (; i >= at; i = n(i).parent) if (!skip.empty() && skip[u(i)]) return true; return false; };
        std::string alt;  // 그림의 설명에도 있는 글이면 홍보 문구가 아니라 이름이다
        for (int i = at; i < end_[u(at)]; ++i) if (n(i).role == "img" && n(i).shown && !off(i)) { const std::string a = clean(n(i).name); for (const Piece& x : ps) if (n(x.node).kind == Kind::Text && x.text.size() >= 6 && x.text.size() > alt.size() && x.text.size() * 2 >= a.size() && a.find(x.text) != std::string::npos && plain(x.text)) alt = x.text; }
        bool bareOk = false;  // 글 없이 이름만 있는 링크는 칸에 글이 있는 링크가 없을 때만 이름으로 쓴다
        auto longest = [&](int from) { std::string best; for (int i = from; i < end_[u(from)]; ++i) if ((n(i).kind == Kind::Text || (bareOk && bare_[u(i)])) && n(i).shown) { const std::string t = clean(n(i).name); if (!alt.empty() && t == alt) return t; if (t.size() > best.size() && plain(t)) best = t; } return best; };
        auto joined = [&](int from) { std::string o; for (int i = from; i < end_[u(from)]; ++i) if (n(i).kind == Kind::Text && n(i).shown) { const std::string t = clean(n(i).name); if (t.empty()) continue; if (!plain(t) || whole(t, cellrule::rank)) return std::string(); o += (o.empty() ? "" : " ") + t; } return o; };  // 이름 조각을 잇는다. 순위 같은 값 조각이 있으면 잇지 않는다
        std::map<std::string, int> here; for (int i = at; i < end_[u(at)]; ++i) if (n(i).kind == Kind::Link && n(i).shown && !off(i) && real(n(i).url)) { const auto k = seen.find(noFragment(n(i).url)); if (k == seen.end() || k->second <= many) ++here[noFragment(n(i).url)]; }
        std::string lead; int most = 1; for (const auto& h : here) if (h.second > most) { most = h.second; lead = h.first; } else if (h.second == most) lead.clear();  // 대표 링크: 그림·제목·가격이 함께 가리키는 곳. 둘이 같으면 정하지 않는다
        int from = -1; size_t size = 0;
        for (int i = at; i < end_[u(at)]; ++i) if (n(i).kind == Kind::Heading && n(i).shown && !off(i)) { const std::string t = clean(n(i).name); if (plain(t) && t.size() > size) { size = t.size(); from = i; c.name = t; } }
        for (int pass = 0; pass < 2 && from < 0; ++pass, bareOk = true) for (int i = at; i < end_[u(at)]; ++i) if (n(i).kind == Kind::Link && n(i).shown && !off(i) && real(n(i).url)) {  // 제목이 없으면 이 칸에만 있는 주소로 가는 가장 긴 링크
            const auto k = seen.find(noFragment(n(i).url)); if ((k != seen.end() && k->second > many) || (!lead.empty() && noFragment(n(i).url) != lead)) continue;
            const std::string t = longest(i); if (t.size() > size || (!t.empty() && t == alt && c.name != alt)) { size = t.size(); from = i; c.name = t; }
        }
        if (from >= 0 && n(from).kind == Kind::Link && (clean(n(from).name).size() <= c.name.size() * 2 || clean(n(from).name) == joined(from)) && !hit(n(from).name, cellrule::money) && c.name != alt && plain(clean(n(from).name))) c.name = clean(n(from).name);
        if (from < 0) {  // 링크의 글이 없으면 그림의 설명과 같은 글, 그것도 없으면 첫 긴 글
            c.name = alt;
            for (const Piece& x : ps) if (c.name.empty() && x.text.size() >= 9 && plain(x.text)) c.name = x.text;
            for (const Piece& x : ps) if (c.name.empty() && plain(x.text)) c.name = x.text;
        }
        if (from >= 0) { c.url = linkOf(from); for (int i = from; i < end_[u(from)] && !real(c.url); ++i) if (n(i).kind == Kind::Link) c.url = n(i).url; }
        if (!real(c.url)) { c.url.clear(); for (int i = at; i < end_[u(at)] && c.url.empty(); ++i) if (n(i).kind == Kind::Link && real(n(i).url) && !off(i)) { const auto k = seen.find(noFragment(n(i).url)); if (k == seen.end() || k->second <= many) c.url = n(i).url; } }
        if (c.url.empty() && real(linkOf(at))) c.url = linkOf(at);  // 칸이 통째로 링크 안에 있는 것
        size_t title = ps.size() + 1; for (size_t i = 0; i < ps.size(); ++i) if (from >= 0 ? ps[i].node >= from && ps[i].node < end_[u(from)] && c.name.find(ps[i].text) != std::string::npos : ps[i].text == c.name) title = i;
        for (size_t i = 0; i < ps.size(); ++i) {
            const std::string& s = ps[i].text; c.ad = c.ad || adText(s); c.notice = c.notice || noticeText(s);
            const bool named = from >= 0 ? ps[i].node >= from && ps[i].node < end_[u(from)] && c.name.find(s) != std::string::npos : false;
            if (!named && i != title && s != c.name) values(ps, i, title, c.url, c.values);
        }
        best(c.values); return c;
    }
    static void best(std::vector<Value>& vs) {  // 같은 종류는 하나만 남긴다. 파는 값은 가장 작은 것, 나머지는 먼저 나온 것. 뜻을 모르는 수는 모두 둔다
        const auto low = std::min_element(vs.begin(), vs.end(), [](const Value& a, const Value& b) { return std::make_pair(a.what != What::Price, a.num) < std::make_pair(b.what != What::Price, b.num); });
        const double price = low == vs.end() || low->what != What::Price ? -1 : low->num; std::set<What> done; std::vector<Value> o;
        for (Value& v : vs) { if (v.what == What::Price && v.num != price) continue; if (v.what != What::Count && v.what != What::OtherMoney && !done.insert(v.what).second) continue; o.push_back(std::move(v)); }
        vs.swap(o);
    }

    const Page& p_; Today t_; mutable std::map<std::string, bool> plain_;  // plain_: 이름이 될 수 있는 글인지 본 것
    std::vector<int> depth_, end_; std::vector<size_t> way_, tag_; std::vector<char> off_, bare_; std::vector<int> texts_; std::vector<std::vector<int>> kids_;
};
inline std::vector<List> readLists(const Page& p, const Today& t) { return Reader(p, t).read(); }


// ---- 거르고 견주기 ----
struct Limit { What what = What::Price; double from = -1e18, to = 1e18; };  // 양 끝을 넣는다. 날짜는 분
struct Want { std::vector<std::string> must, mustNot; std::vector<Limit> limits; std::optional<What> sort; bool big = false; int count = 1; };
struct Picked { std::vector<const Cell*> cells; int seen = 0, unknown = 0; };  // seen: 견준 칸. unknown: 필요한 값이 없어 견주지 못한 칸

inline const Value* valueOf(const Cell& c, What w) {
    for (const Value& v : c.values) if (v.what == w || (w == What::Date && v.what == What::Period)) return &v;
    return nullptr;
}
inline bool wordIn(const std::string& name, const std::string& word) {  // 영문과 숫자는 낱말이 끊긴 자리에서만: "5070"은 "15070"에 없다
    const std::string a = lower(clean(name)), b = lower(clean(word)); auto an = [](char c) { return std::isalnum(static_cast<unsigned char>(c)) != 0; };
    if (b.empty()) return false;
    for (size_t i = a.find(b); i != std::string::npos; i = a.find(b, i + 1)) if ((i == 0 || !an(b.front()) || !an(a[i - 1])) && (i + b.size() == a.size() || !an(b.back()) || !an(a[i + b.size()]))) return true;
    std::string sa, sb; for (char c : a) if (c != ' ') sa += c; for (char c : b) if (c != ' ') sb += c;
    return std::none_of(sb.begin(), sb.end(), an) && sa.find(sb) != std::string::npos;  // 한글은 띄어쓰기가 달라도 같다
}
inline Picked arrange(const List& l, const Want& w) {  // 광고와 공지를 빼고 거른 뒤 차례로 놓는다. 개수로 자르지 않는다: 종류가 맞는지 모델이 볼 때 더 필요하다
    Picked o;
    for (const Cell& c : l.cells) {
        if (c.ad || c.notice) continue;
        ++o.seen; auto in = [&](const std::string& x) { return wordIn(c.name, x); };
        if (!std::all_of(w.must.begin(), w.must.end(), in) || std::any_of(w.mustNot.begin(), w.mustNot.end(), in)) continue;
        bool ok = true, known = !w.sort || valueOf(c, *w.sort);
        for (const Limit& x : w.limits) { const Value* v = valueOf(c, x.what); if (!v) known = false; else ok = ok && (v->what == What::Period ? v->num <= x.to && v->end + 1439 >= x.from : v->num >= x.from && v->num <= x.to); }
        if (!known) { ++o.unknown; continue; }
        if (ok) o.cells.push_back(&c);
    }
    if (w.sort) std::stable_sort(o.cells.begin(), o.cells.end(), [&](const Cell* a, const Cell* b) { const double x = valueOf(*a, *w.sort)->num, y = valueOf(*b, *w.sort)->num; return w.big ? x > y : x < y; });
    return o;
}
inline int chooseList(const std::vector<List>& ls, const Want& w, const std::vector<std::string>& find) {  // 찾을 말과 필요한 값이 많이 든 목록. 없거나 둘이 비슷하면 -1
    std::vector<std::pair<double, int>> s;
    for (size_t i = 0; i < ls.size(); ++i) {
        const size_t n = ls[i].cells.size(); double have = 0, words = 0; std::set<What> need; if (w.sort) need.insert(*w.sort); for (const Limit& x : w.limits) need.insert(x.what);
        for (const Cell& c : ls[i].cells) { have += std::all_of(need.begin(), need.end(), [&](What x) { return valueOf(c, x) != nullptr; }); words += std::any_of(find.begin(), find.end(), [&](const std::string& x) { return wordIn(c.name, x); }); }
        if (!n || (!need.empty() && have * 2 < static_cast<double>(n))) continue;
        s.push_back({(have + 2 * words) * (ls[i].side ? 0.2 : 1), static_cast<int>(i)});
    }
    std::sort(s.rbegin(), s.rend()); return s.empty() || (s.size() > 1 && s[1].first * 10 >= s[0].first * 8) ? -1 : s[0].second;
}
// 3겹 후보(v8 §3-3): 찾을 말과 필요한 값이 많이 든 차례로 최대 3개. 그다음은 값이 든 칸이 많은 차례. 메뉴 자리는 0.2배.
// 광고·공지만 있는 묶음과 필요한 값이 절반도 없는 묶음은 후보가 아니다. unsure: 셋째와 넷째가 비슷해 앱이 차례를 못 정함(모델이 목록 이름과 첫 칸만 보고 고를 자리)
struct Candidates { std::vector<int> lists; bool unsure = false; };
inline Candidates candidates(const std::vector<List>& ls, const Want& w, const std::vector<std::string>& find, size_t most = 3) {
    std::set<What> need; if (w.sort) need.insert(*w.sort); for (const Limit& x : w.limits) need.insert(x.what);
    struct S { double ask, rich; bool titled; int i; };  // titled(v9): 값이 같으면 제목이 붙은 묶음이 먼저. 제목 없는 탭·메뉴보다 앞
    std::vector<S> s;
    for (size_t i = 0; i < ls.size(); ++i) {
        double n = 0, have = 0, words = 0, rich = 0;
        for (const Cell& c : ls[i].cells) {
            if (c.ad || c.notice) continue;
            ++n; rich += !c.values.empty();
            have += std::all_of(need.begin(), need.end(), [&](What x) { return valueOf(c, x) != nullptr; });
            words += std::any_of(find.begin(), find.end(), [&](const std::string& x) { return wordIn(c.name, x); });
        }
        if (!n || (!need.empty() && have * 2 < n)) continue;
        if (need.empty() && rich * 2 < n && !ls[i].joined) have = 0;  // v9: 부탁이 값을 바라지 않아도 값이 없는 목록은 찾을 말로만 앞선다. 여러 묶음을 합친 목록은 그 자체로 목록이다
        const double k = ls[i].side ? 0.2 : 1;
        s.push_back({(have + 2 * words) * k, rich * k, !ls[i].title.empty(), static_cast<int>(i)});
    }
    std::stable_sort(s.begin(), s.end(), [](const S& a, const S& b) { return a.ask != b.ask ? a.ask > b.ask : a.rich != b.rich ? a.rich > b.rich : a.titled > b.titled; });
    Candidates o;
    for (size_t k = 0; k < s.size() && k < most; ++k) o.lists.push_back(s[k].i);
    if (s.size() > most) { const S& a = s[most - 1]; const S& b = s[most]; o.unsure = a.ask > 0 ? b.ask * 10 >= a.ask * 8 : b.rich * 10 >= a.rich * 8; }
    return o;
}
inline bool inOrder(const List& l, What w, bool big, size_t first = 10) {  // 앞의 칸들이 정말 그 차례인가. 값이 없는 칸이 있으면 모르는 것이므로 아니다
    double last = big ? 1e300 : -1e300; size_t n = 0;
    for (const Cell& c : l.cells) { if (c.ad || c.notice) continue; const Value* v = valueOf(c, w); if (!v || (big ? v->num > last : v->num < last)) return false; last = v->num; if (++n == first) break; }
    return n > 1;
}
inline std::optional<Limit> daysIn(const std::string& s, const Today& t) {  // 부탁의 때를 날짜 범위로. 일요일에서 끝나는 한 주로 본다
    const long long now = daysOf(t.y, t.m, t.d), monday = now - (now + 3) % 7; long long a = now, b = now; static const char* const day[] = {"월", "화", "수", "목", "금", "토", "일"};
    const long long week = s.find("다음 주") != std::string::npos ? 7 : 0; int on = -1; for (int i = 0; i < 7; ++i) if (s.find(std::string(day[i]) + "요일") != std::string::npos) on = i;
    auto month = [&](int y, int m) { if (m > 12) { ++y; m -= 12; } a = daysOf(y, m, 1); b = (m == 12 ? daysOf(y + 1, 1, 1) : daysOf(y, m + 1, 1)) - 1; };
    static const std::regex only("([0-9]{1,2})월(?! ?[0-9])"); std::smatch m;
    if (on >= 0) { a = b = monday + week + on; if (!week && s.find("이번") == std::string::npos && a < now) a = b = a + 7; }
    else if (s.find("주말") != std::string::npos) { a = monday + week + 5; b = a + 1; }
    else if (week || s.find("이번 주") != std::string::npos) { a = monday + week; b = a + 6; }
    else if (s.find("이번 달") != std::string::npos || s.find("이달") != std::string::npos) month(t.y, t.m);
    else if (s.find("다음 달") != std::string::npos) month(t.y, t.m + 1);
    else if (std::regex_search(s, m, only)) month(t.y, std::atoi(m[1].str().c_str()));
    else if (s.find("지금") != std::string::npos || s.find("현재") != std::string::npos) {}
    else if (const auto d = dateOf(s, t)) a = b = static_cast<long long>(*d) / 1440;
    else return std::nullopt;
    return Limit{What::Date, static_cast<double>(a * 1440), static_cast<double>(b * 1440 + 1439)};
}
inline std::string rangeSaid(const Picked& p, int pages, bool more) {  // 견준 범위. 다 읽지 못했으면 그렇게 말한다
    std::string o = more ? "첫 " + std::to_string(pages) + "쪽의 " : "읽은 "; o += std::to_string(p.seen) + "개 중에서";
    return p.unknown ? o + "(값이 없는 " + std::to_string(p.unknown) + "개는 빼고)" : o;
}

}  // namespace site
