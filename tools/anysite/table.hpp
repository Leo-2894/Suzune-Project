#pragma once
// 되는 일 표(Issue #144 v15 §3-6-1): 자료다. 사이트 이름을 아는 코드는 없다. 표 파일과 그 안의 이름·주소는 저장소 밖에만 둔다.
// 파일: 첫 줄 "suzune-anysite-table 2". # 줄은 건너뛴다. 한 줄 19칸(탭), 없는 칸은 -:
//   번호, 사이트(부르는 이름을 | 로), 목록 이름(정해진 목록의 이름을 | 로. * 는 그 사이트 전체), 할 일(열기·고르기·최신·알려주기·틀기), 값(가격·댓글·조회·추천·시청자·리뷰·평점·날짜·기간·길이·순위),
//   주소 틀({말} 자리), 글자(UTF-8·EUC-KR), 찾을 말 자리(예·-, 주소: 그 말의 것만 모은 꼬리표 화면이라 칸에 말이 없어도 도착한 주소로 확인), 쪽 자리(주소 뒤에 붙이는 틀, {쪽}), 도착 주소 꼴(주소 틀과 다른 주소로 넘어갈 때만), 상세 주소 꼴(둘 다 recipe::shapeOf 꼴), 배운 날, 배운 화면, 판정(평소·묻기), 까닭,
//   칸 경로, 이름 자리(경로#몇째, 또는 경로+ : 그 아래 글을 이음. 끝에 @2 처럼 @수 를 붙이면 쉼표로 나눈 그 조각), 묶음(* 또는 몇째), 값 자리(경로#몇째;종류;이름표 를 || 로 이음. 몇째: 앞에서 0부터, 뒤에서 -1부터, * 는 모두(색·용량마다 값이 있는 칸). 같은 종류가 둘이면 앞의 것부터)
#include <map>
#include "ask.hpp"
#include "rules.hpp"
#include "recipe.hpp"

namespace sheet {
using namespace site;

struct Row { std::string id, kind, sites, list, url, landed, page, detail, learned, screen, why, path, name; What what = What::Count; bool euc = false, ask = false, byUrl = false; int box = 0; std::vector<Slot> slots; };  // what: Count 면 견줄 값 없음. box: 0 이면 *
inline std::vector<std::string> split(const std::string& l, const std::string& sep) { std::vector<std::string> f; for (size_t a = 0;;) { const size_t b = l.find(sep, a); f.push_back(l.substr(a, b - a)); if (b == std::string::npos) return f; a = b + sep.size(); } }
inline std::string replaced(std::string s, const std::string& mark, const std::string& with) { const size_t a = s.find(mark); if (a != std::string::npos) s.replace(a, mark.size(), with); return s; }
constexpr const char* kWord = "{말}"; constexpr const char* kPage = "{쪽}";

// 한 줄이라도 틀리면 하나도 읽지 않는다. bad 는 줄 번호와 까닭(주소는 넣지 않는다)
inline std::vector<Row> parse(const std::string& tsv, std::string& bad) {
    static const std::map<std::string, std::string> kinds = {{"열기", "open"}, {"고르기", "pick"}, {"최신", "latest"}, {"알려주기", "tell"}, {"틀기", "play"}};
    static const std::map<std::string, What> whats = {{"가격", What::Price}, {"댓글", What::Comments}, {"조회", What::Views}, {"추천", What::Likes}, {"시청자", What::Viewers}, {"리뷰", What::Reviews}, {"평점", What::Rating}, {"날짜", What::Date}, {"기간", What::Period}, {"길이", What::Length}, {"순위", What::Rank}};
    std::vector<Row> o; std::set<std::string> ids; std::stringstream ss(tsv); std::string l; int no = 0; bad.clear();
    auto wrong = [&](const std::string& w) { bad = std::to_string(no) + "째 줄: " + w; return std::vector<Row>{}; };
    while (std::getline(ss, l)) {
        ++no; while (!l.empty() && (l.back() == '\r' || l.back() == ' ')) l.pop_back();
        if (no == 1) { if (l != "suzune-anysite-table 2") return wrong("표 파일이 아님"); continue; }
        if (l.empty() || l[0] == '#') continue;
        const auto f = split(l, "\t"); if (f.size() != 19) return wrong("칸 수가 다름");
        auto at = [&](size_t i) { return f[i] == "-" ? std::string() : f[i]; };
        Row r; r.id = f[0]; if (r.id.empty() || !ids.insert(r.id).second) return wrong("번호가 비었거나 겹침");
        r.sites = f[1]; r.list = at(2); r.landed = at(9); if (rules::norm(r.sites).empty()) return wrong("사이트 이름이 없음");
        const auto k = kinds.find(f[3]); if (k == kinds.end()) return wrong("모르는 할 일"); r.kind = k->second;
        if (f[4] != "-") { const auto w = whats.find(f[4]); if (w == whats.end()) return wrong("모르는 값"); r.what = w->second; }
        r.url = f[5]; const bool word = r.url.find(kWord) != std::string::npos; if (!site::parse(r.url).ok || word != (f[7] == "예" || f[7] == "주소")) return wrong("주소 틀이 틀림"); r.byUrl = f[7] == "주소"; if (!word && r.list.empty()) return wrong("찾을 말 자리가 없으면 목록 이름이 있어야 함");
        if (f[6] != "UTF-8" && f[6] != "EUC-KR") return wrong("모르는 글자 방식"); r.euc = f[6] == "EUC-KR";
        r.page = at(8); if (!r.page.empty() && r.page.find(kPage) == std::string::npos) return wrong("쪽 자리가 틀림");
        r.detail = at(10); r.learned = at(11); r.screen = at(12); if (f[13] != "평소" && f[13] != "묻기") return wrong("모르는 판정"); r.ask = f[13] == "묻기"; r.why = at(14);
        r.path = at(15); r.name = at(16); r.box = f[17] == "*" ? 0 : std::atoi(f[17].c_str()); if (f[17] != "*" && r.box < 1) return wrong("묶음이 틀림");
        if (r.path.empty() != r.name.empty()) return wrong("칸 경로와 이름 자리는 함께 있어야 함");
        if (f[18] != "-") for (const std::string& s : split(f[18], "||")) {
            const auto v = split(s, ";"); if (v.size() != 3 || v[0].find('#') == std::string::npos) return wrong("값 자리가 틀림");
            Slot x{v[0], What::Count, v[2]}; for (int i = 0; i < static_cast<int>(What::Count); ++i) if (v[1] == whatName(static_cast<What>(i))) x.what = static_cast<What>(i);
            if (x.what == What::Count) return wrong("모르는 값 종류"); r.slots.push_back(x);
        }
        // 필요한 값의 자리가 없는 일은 표에 넣지 않는다(§3-6-1). 배울 화면이 아직 없는 줄(배운 날 -)은 저장 목록을 만드는 데만 쓴다
        if (!r.learned.empty() && r.what != What::Count && std::none_of(r.slots.begin(), r.slots.end(), [&](const Slot& s) { return s.what == r.what; })) return wrong("필요한 값의 자리가 없음");
        o.push_back(std::move(r));
    }
    if (o.empty() && bad.empty()) bad = "줄이 없음";
    return o;
}

// 찾을 말을 그 글자 방식의 %XX 로. 주소에서 뜻이 있는 기호도 모두 바꾸므로 찾을 말이 주소의 다른 자리를 바꾸지 못한다. 쓸 수 없는 글자가 있으면 빈 글
inline std::string encoded(const std::string& word, bool euc) {
    std::string raw = word;
    if (euc) {
        const int n = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, word.c_str(), static_cast<int>(word.size()), nullptr, 0); if (n <= 0) return {};
        std::wstring w(static_cast<size_t>(n), 0); MultiByteToWideChar(CP_UTF8, 0, word.c_str(), static_cast<int>(word.size()), w.data(), n);
        BOOL lost = FALSE; const int m = WideCharToMultiByte(949, WC_NO_BEST_FIT_CHARS, w.c_str(), n, nullptr, 0, nullptr, &lost); if (m <= 0 || lost) return {};
        raw.assign(static_cast<size_t>(m), 0); WideCharToMultiByte(949, WC_NO_BEST_FIT_CHARS, w.c_str(), n, raw.data(), m, nullptr, nullptr);
    }
    std::string o; char b[4]; for (unsigned char c : raw) { if ((c < 0x80 && std::isalnum(c)) || c == '-' || c == '_' || c == '.' || c == '~') o += static_cast<char>(c); else { std::snprintf(b, sizeof b, "%%%02X", c); o += b; } }
    return o;
}
// 표의 주소 틀로 여는 주소를 만든다(모델 0회). 말 자리와 준 말이 맞지 않거나 쪽 자리가 없는데 둘째 쪽부터면 빈 글
inline std::string address(const Row& r, const std::string& word, int page = 1) {
    const std::string w = clean(word); std::string u = r.url; const size_t a = u.find(kWord);
    if ((a == std::string::npos) != (w.empty() || w == " ")) return {};
    if (a != std::string::npos) { const std::string e = encoded(w, r.euc); if (e.empty()) return {}; u = replaced(u, kWord, e); }
    if (page > 1) { if (r.page.empty()) return {}; u += replaced(r.page, kPage, std::to_string(page)); }
    return u;
}
inline std::vector<std::string> wordsOf(const std::string& q) { std::vector<std::string> o; for (const std::string& w : split(clean(q), " ")) if (!w.empty()) o.push_back(w); return o; }
// 도착한 주소가 그 줄의 화면인가. 다른 화면으로 넘어갔으면 읽지 않는다. 상세 화면(열 것·연 것)은 표의 상세 주소 꼴로 가른다(§3-5 "화면 종류도 조건")
inline bool arrived(const Row& r, const std::string& url, const std::string& word) {
    std::vector<std::string> find = wordsOf(word); if (find.size() > 1) find.push_back(clean(word));
    return recipe::fits(r.landed.empty() ? recipe::shapeOf(replaced(r.url, kWord, encoded(word, r.euc)), find) : r.landed, url, find) >= 0;
}
inline bool wordInUrl(const Row& r, const std::string& url, const std::string& word) { const std::string u = lower(url); return u.find("=" + lower(encoded(clean(word), r.euc))) != std::string::npos || u.find("=" + lower(clean(word))) != std::string::npos; }
inline bool isDetail(const Row& r, const std::string& url) {  // * 자리는 무엇이든 된다(글자로만 된 이름도). 질의는 적힌 열쇠가 다 있으면 된다
    const Url u = site::parse(url); if (!u.ok || r.detail.empty()) return false;
    const auto cut = [](const std::string& s, bool query) { const size_t q = s.find('?'); return query ? q == std::string::npos ? std::string() : s.substr(q + 1) : s.substr(0, q); };
    const auto parts = [](const std::string& s) { std::vector<std::string> o; for (const std::string& x : split(s, "/")) if (!x.empty()) o.push_back(lower(x)); return o; };
    const auto want = parts(cut(r.detail, false)), got = parts(u.host + cut(u.path, false)); if (want.size() != got.size()) return false;
    for (size_t i = 0; i < want.size(); ++i) if (want[i] != "*" && want[i] != got[i]) return false;
    std::set<std::string> keys; for (const std::string& kv : split(cut(u.path, true), "&")) keys.insert(kv.substr(0, kv.find('=')));
    for (const std::string& kv : split(cut(r.detail, true), "&")) if (!kv.empty() && !keys.count(kv.substr(0, kv.find('=')))) return false;
    return true;
}
// 확인·배우기 화면 저장 목록: 말 파일 한 줄 "줄 번호 \t 찾을 말"(말 자리가 없는 줄은 -) → 시험 도구 --list 꼴. 작업 번호는 "<줄 번호>_<그 줄의 몇째 말>"
inline std::string fill(const std::vector<Row>& t, const std::string& words, std::string& bad) {
    std::string o; std::map<std::string, int> seen; std::stringstream ss(words); int no = 0; bad.clear();
    for (std::string l; std::getline(ss, l);) {
        ++no; while (!l.empty() && (l.back() == '\r' || l.back() == ' ')) l.pop_back(); if (l.empty() || l[0] == '#') continue;
        const auto f = split(l, "\t"); const auto r = std::find_if(t.begin(), t.end(), [&](const Row& x) { return x.id == f[0]; });
        const std::string u = f.size() == 2 && r != t.end() ? address(*r, f[1] == "-" ? "" : f[1]) : std::string();
        if (u.empty()) { bad = std::to_string(no) + "째 줄: 표에 없는 번호이거나 찾을 말이 맞지 않음"; return {}; }
        o += f[0] + "_" + std::to_string(++seen[f[0]]) + "\tedge\t표\t" + u + "\t-\t-\n";
    }
    if (o.empty()) bad = "줄이 없음";
    return o;
}

// ---- 표의 읽는 법으로 읽기(§3-3 2겹)와 답에서 빼기(§3-4 v15) ----
struct Item : Cell { std::string text, out; int units = 0; };  // text: 칸의 글 전부. out: 뺀 까닭(비면 답 후보). units: 버린 단위 가격
struct Got { std::vector<Item> items, other; bool changed = false; std::string why; int ads = 0, notices = 0, units = 0; };  // other: 읽지 않은 묶음의 칸과 이름 없는 칸(까닭은 out. 줄마다 재는 도구가 모두 낸다). changed: 칸이 0이거나 필요한 값이 반 넘게 빔. 다른 읽기로 넘어가지 않는다

inline std::string squeezed(const std::string& s) { std::string o; for (char c : lower(clean(s))) if (c != ' ') o += c; return o; }
inline bool adMark(const std::string& s) { static const std::set<std::string> k = {"광고표기", "광고상품", "광고안내", "광고영역", "ad표시", "광고ad"}; return adText(s) || k.count(squeezed(s)) != 0; }
inline bool noticeMark(const std::string& s) {  // 그 글 전부가 표시이거나 "[이벤트] …"처럼 앞에 묶여 있을 때만. 제목 속의 "이벤트"는 표시가 아니다
    static const std::set<std::string> k = {"이벤트", "event", "안내", "공지/이벤트", "공지·이벤트", "이벤트/공지"}; static const std::regex head("^\\s*[\\[(<]\\s*([^\\])>]+?)\\s*[\\])>]"), edge("^[\\[(<]+|[\\])>]+$");
    std::smatch m; const std::string c = clean(s); return noticeText(c) || k.count(squeezed(std::regex_replace(c, edge, ""))) != 0 || (std::regex_search(c, m, head) && (noticeText(m[1]) || k.count(squeezed(m[1])) != 0));
}
// 단위 가격: "100g당", "1개당", "원/kg", "단위 가격". "담당"은 아니다
inline bool perUnit(const std::string& s) { static const std::regex r("(?:kg|mg|g|ml|l|cm|m|킬로|그램|리터|개|매|장|팩|포|병|캔|구|입|롤|봉|봉지|정|켤레|세트|박스|인분|회|미터)\\s*당(?![^ -~])|/\\s*[0-9]*\\s*(?:kg|mg|g|ml|l|m|개|매|장)(?![a-z])|단위 ?가격"); return hit(lower(s), r); }

// 값 자리의 글 하나를 수로. before·after: 칸 안에서 바로 앞·뒤의 글. unit: 단위 가격이라 버림
inline std::optional<Value> valueAt(const std::string& text, const std::string& before, const std::string& after, const Slot& sl, const Today& t, bool& unit) {
    using namespace cellrule; std::smatch m; Value v; v.what = sl.what; v.text = text;
    switch (sl.what) {
    case What::Price: {
        const bool won = after.rfind("원", 0) == 0 && whole(text, number); const std::string low = lower(text); static const std::regex per("당\\s*:?$");
        if (std::regex_search(text, m, money)) v.num = numberOf(m.str()); else if (won) v.num = numberOf(text); else return std::nullopt;
        if (perUnit(text) || ((won || after[0] == '/') && perUnit(after)) || (hit(before, per) && perUnit(before))) { unit = true; return std::nullopt; }
        if (hit(low, card) || hit(low, ship) || hit(low, old) || hit(low, rent) || hit(low, save)) return std::nullopt;
        break;
    }
    case What::Date: { const auto d = dateOf(text, t); if (!d) return std::nullopt; v.num = *d; break; }
    case What::Period: { const size_t k = text.find('~'); const auto a = dateOf(text.substr(0, k), t); if (!a) return std::nullopt; const auto b = k == std::string::npos ? a : dateOf(text.substr(k + 1), t); v.num = *a; v.end = b ? *b : *a; return v; }
    case What::Rank: if (std::regex_search(text, m, rank)) v.num = std::atof((m[1].matched ? m[1] : m[2]).str().c_str()); else if (whole(text, std::regex("[0-9]{1,3}"))) v.num = std::atof(text.c_str()); else return std::nullopt; break;
    case What::Length: v.num = secondsOf(text); if (v.num <= 0) return std::nullopt; break;
    default: {
        const size_t l = sl.label.empty() ? std::string::npos : text.find(sl.label); const std::string s = l == std::string::npos || text.find_first_of("0123456789", l) == std::string::npos ? text : text.substr(l);  // "조회수 300"은 뒤, "300명"은 앞의 수
        static const std::regex notCount("[0-9]{1,2}:[0-9]{2}|[0-9]\\s*[./-]\\s*[0-9]+\\s*[./-]\\s*[0-9]|^[0-9]{1,2}[/-][0-9]{1,2}$|[0-9]\\s-\\s[0-9]");  // 시각, 날짜, 추천-비추천
        const size_t d = s.find_first_of("0123456789"); if (d == std::string::npos || hit(clean(s), notCount)) return std::nullopt;
        v.num = numberOf(s.substr(d));
    } }
    v.end = v.num; return v;
}
inline Got read(const Page& p, const Row& r, const Today& t, bool wantNotice = false) {
    using namespace recipe; Got o; o.why = "칸 0"; o.changed = true; if (r.path.empty()) return o;
    const size_t cut = r.name.rfind('@'); const std::string where = r.name.substr(0, cut); const size_t piece = cut == std::string::npos ? 0 : static_cast<size_t>(std::atoi(r.name.c_str() + cut + 1));
    const auto ps = paths(p); const auto end = ends(p); const int n = static_cast<int>(p.nodes.size());
    auto said = [&](int i) { return p.at(i).shown && !clean(p.at(i).name).empty(); };
    std::vector<int> leaf; std::vector<char> holds(p.nodes.size(), 0);  // holds: 아래에 보이는 글이 있음(그 요소의 글은 아래 글의 되풀이)
    for (int i = n; i-- > 0;) if (p.at(i).parent >= 0 && (holds[static_cast<size_t>(i)] || said(i))) holds[static_cast<size_t>(p.at(i).parent)] = 1;
    for (int i = 0; i < n; ++i) if (said(i) && !holds[static_cast<size_t>(i)]) leaf.push_back(i);
    std::map<int, std::vector<int>> boxes; for (int i = 0; i < n; ++i) if (p.at(i).shown && ps[static_cast<size_t>(i)] == r.path) boxes[p.at(i).parent].push_back(i);
    // 광고 묶음: 묶음의 이름이나, 같은 자리에서 묶음 바로 앞(제목 자리)에 광고 표시가 있음. 앞의 다른 묶음은 넘지 않는다
    auto adBox = [&](int b) {
        if (hit(clean(p.at(b).name), std::regex("광고")) || adMark(p.at(b).name)) return true;
        int from = p.at(b).parent, seen = 0; if (from < 0) return false; for (const auto& x : boxes) if (x.first < b) from = (std::max)(from, end[static_cast<size_t>(x.first)] - 1);
        for (int i = b - 1; i > from && seen < 8; --i) if (said(i) && !holds[static_cast<size_t>(i)]) { ++seen; if (adMark(p.at(i).name)) return true; }
        return false;
    };
    const bool goods = std::any_of(r.slots.begin(), r.slots.end(), [](const Slot& s) { return s.what == What::Price; }); int filled = 0; bool any = false;
    for (const auto& b : boxes) {
        std::vector<Item> cs; size_t full = 0, count = 0; const bool ad = adBox(b.first);
        for (int at : b.second) {
            const int stop = end[static_cast<size_t>(at)]; Item c; c.node = at; int nm = -1;
            if (where.back() == '+') { const std::string under = where.substr(0, where.size() - 1); for (int i : leaf) if (i >= at && i < stop && (below(ps, at, i) + "/").rfind(under + "/", 0) == 0) { if (nm < 0) nm = i; c.name += (c.name.empty() ? "" : " ") + clean(p.at(i).name); } }
            else if (nm = recipe::find(p, ps, end, at, where, false); nm >= 0) c.name = clean(p.at(nm).name);
            const auto nameless = [&] { c.out = "이름 없음"; o.other.push_back(c); }; if (nm < 0) { nameless(); continue; }
            if (piece) { const auto parts = split(c.name, ","); if (piece > parts.size()) { nameless(); continue; } c.name = clean(parts[piece - 1]); }
            for (int i = nm; i >= at && c.url.empty(); i = p.at(i).parent) if (p.at(i).kind == Kind::Link && site::parse(p.at(i).url).ok) c.url = p.at(i).url;
            for (int i = at; i < stop && c.url.empty(); ++i) if (p.at(i).kind == Kind::Link && site::parse(p.at(i).url).ok) c.url = p.at(i).url;
            std::vector<int> in; for (auto k = std::lower_bound(leaf.begin(), leaf.end(), at); k != leaf.end() && *k < stop; ++k) in.push_back(*k);
            for (int i : in) { const std::string x = clean(p.at(i).name); c.text += (c.text.empty() ? "" : " ") + x; c.ad = c.ad || adMark(x); c.notice = c.notice || (!goods && noticeMark(x)); }
            c.ad = c.ad || ad;
            for (const Slot& sl : r.slots) {
                if (valueOf(c, sl.what)) continue;
                const size_t h = sl.path.rfind('#'); const std::string rel = sl.path.substr(0, h), nth = sl.path.substr(h + 1); std::vector<Value> got; int last = at - 1;
                for (int i = at; i < stop; ++i) {
                    if (!said(i) || below(ps, at, i) != rel) continue;
                    const auto next = std::lower_bound(in.begin(), in.end(), end[static_cast<size_t>(i)]), own = std::lower_bound(in.begin(), in.end(), i);
                    auto before = own; std::string word; while (before != in.begin() && !readable(word)) word = clean(p.at(*--before).name);  // "(" 같은 부호는 건너뜀
                    const std::string text = clean(p.at(i).name); if (!sl.label.empty() && text.find(sl.label) == std::string::npos && word.find(sl.label) == std::string::npos) continue;
                    bool unit = false; auto v = valueAt(text, word, next == in.end() ? "" : clean(p.at(*next).name), sl, t, unit); c.units += unit; if (!v) continue;
                    for (auto k = own - (std::min)(own - in.begin(), static_cast<std::ptrdiff_t>(3)); k != own; ++k) if (*k > last) v->label += clean(p.at(*k).name) + " ";  // 고르는 것(색·용량)의 글: 앞 값 다음부터 세 글까지와 그 값의 글
                    v->label += text; last = i; got.push_back(*v);
                }
                const int k = std::atoi(nth.c_str()), m = static_cast<int>(got.size());
                if (nth == "*") c.values.insert(c.values.end(), got.begin(), got.end()); else if (k < m && k >= -m) c.values.push_back(got[static_cast<size_t>(k < 0 ? m + k : k)]);
            }
            const bool have = r.what == What::Count || valueOf(c, r.what); ++count; full += have || c.units > 0;
            c.out = c.ad ? (ad ? "광고 묶음" : "광고 칸") : c.notice && !wantNotice ? "공지" : have ? "" : c.units ? "단위 가격뿐" : "값 없음";
            cs.push_back(std::move(c));
        }
        any = any || count > 0; const char* skip = full * 2 <= count ? "값이 빈 묶음" : r.box && ++filled != r.box ? "다른 묶음" : nullptr;
        if (skip) { for (Item& c : cs) { c.out = skip; o.other.push_back(std::move(c)); } continue; }
        for (Item& c : cs) { o.ads += c.ad; o.notices += !c.ad && c.out == "공지"; o.units += c.units; o.items.push_back(std::move(c)); }
    }
    o.changed = o.items.empty(); o.why = !o.changed ? "" : any ? "필요한 값이 빔" : "칸 0"; return o;
}

// ---- 부탁의 수와 단위(§3-4 v15): 같은 수와 같은 단위가 있을 때만 맞다 ----
// counted: 개·매·구 같은 세는 단위도 본다(찾을 말에 붙은 것). 문장 전체에서는 "3개 보여 줘"가 섞이므로 재는 단위만 본다. 가격·시간·날짜·순위 단위는 조건으로 따로 다룬다
inline const std::regex measure("([0-9][0-9,]*(?:\\.[0-9]+)?)\\s*(킬로그램|킬로|그램|리터|밀리리터|센티미터|센티|미터|테라바이트|테라|기가바이트|기가|인치|㎏|㎖|㎝|㎜|kg|mg|g|ml|l|cm|mm|m|tb|gb|mb|mah|w|hz|inch|개입|개|매입|매|구|장|팩|포|병|캔|롤|봉|인용|인분|평|단|켤레)");
inline bool unitAt(const std::string& l, const std::smatch& m, size_t at) {  // 앞뒤에 영문·숫자가 붙으면 이름의 일부다("S24g", "1tbx"). "100g당"은 단위 가격의 단위다
    const size_t after = at + static_cast<size_t>(m.length()); auto an = [&](size_t i) { return i < l.size() && std::isalnum(static_cast<unsigned char>(l[i])); };
    return !(at > 0 && (an(at - 1) || l[at - 1] == '.')) && !(static_cast<unsigned char>(m[2].str().back()) < 0x80 && an(after)) && l.compare(after, 3, "당") != 0;
}
inline std::set<std::pair<double, std::string>> measures(const std::string& s, bool counted) {
    static const std::map<std::string, std::string> same = {{"킬로그램", "kg"}, {"킬로", "kg"}, {"㎏", "kg"}, {"그램", "g"}, {"리터", "l"}, {"밀리리터", "ml"}, {"㎖", "ml"}, {"센티미터", "cm"}, {"센티", "cm"}, {"㎝", "cm"}, {"㎜", "mm"}, {"미터", "m"}, {"테라바이트", "tb"}, {"테라", "tb"}, {"기가바이트", "gb"}, {"기가", "gb"}, {"inch", "인치"}, {"개입", "개"}, {"매입", "매"}};
    static const std::set<std::string> count = {"개", "매", "구", "장", "팩", "포", "병", "캔", "롤", "봉", "인용", "인분", "평", "단", "켤레"};
    std::set<std::pair<double, std::string>> o; const std::string l = lower(s);
    for (std::sregex_iterator i(l.begin(), l.end(), measure), e; i != e; ++i) {
        std::string u = (*i)[2]; if (!unitAt(l, *i, static_cast<size_t>(i->position()))) continue;
        if (const auto k = same.find(u); k != same.end()) u = k->second; if (!counted && count.count(u)) continue;
        std::string n = (*i)[1]; n.erase(std::remove(n.begin(), n.end(), ','), n.end()); o.insert({std::atof(n.c_str()), u});
    }
    return o;
}
inline bool measured(const std::string& text, const std::set<std::pair<double, std::string>>& need) { const auto have = measures(text, true); return std::includes(have.begin(), have.end(), need.begin(), need.end()); }

// ---- 부탁 → 표의 줄 ----
using Size = std::pair<double, std::string>;
// 문장에 든 "○○어판"(§3-5 v15: 나누기가 담지 못해도 앱이 조건으로 더한다): 말과 언어 부호
inline std::pair<std::string, std::string> edition(const std::string& text) {
    static const std::map<std::string, std::string> code = {{"한국어", "ko"}, {"조선어", "ko"}, {"일본어", "ja"}, {"영어", "en"}, {"중국어", "zh"}, {"프랑스어", "fr"}, {"독일어", "de"}, {"스페인어", "es"}, {"러시아어", "ru"}, {"이탈리아어", "it"}, {"포르투갈어", "pt"}, {"베트남어", "vi"}, {"태국어", "th"}, {"아랍어", "ar"},
        {"인도네시아어", "id"}, {"말레이어", "ms"}, {"네덜란드어", "nl"}, {"튀르키예어", "tr"}, {"터키어", "tr"}, {"라틴어", "la"}, {"힌디어", "hi"}, {"그리스어", "el"}, {"폴란드어", "pl"}, {"스웨덴어", "sv"}, {"우크라이나어", "uk"}, {"몽골어", "mn"}, {"히브리어", "he"}, {"페르시아어", "fa"}, {"영문", "en"}, {"한글", "ko"}, {"국문", "ko"}};
    for (const auto& c : code) for (const char* tail : {"판", " 판"}) if (text.find(c.first + tail) != std::string::npos) return {c.first + "판", c.second};
    return {};
}
inline std::string editionOf(const std::string& text) { return edition(text).second; }
// shortcut: 도착한 주소의 이름·경로·질의 값에 언어 부호가 있을 때만 확인된 것으로 본다. 주소에 드러나지 않는 사이트는 "확인 못 함"이 된다
inline bool inEdition(const std::string& url, const std::string& code) {
    const Url u = site::parse(url); std::string w; if (!u.ok) return false;
    for (char c : lower(u.host + u.path) + "/") { if (std::isalnum(static_cast<unsigned char>(c)) || c == '-' || c == '_') { w += c; continue; } if (w == code || w.rfind(code + "-", 0) == 0 || w.rfind(code + "_", 0) == 0) return true; w.clear(); }
    return false;
}
inline std::vector<std::string> placesIn(const std::string& names) { std::vector<std::string> o; for (const std::string& n : split(names, "|")) o.push_back(n == "*" ? n : rules::norm(n)); return o; }
// 부른 이름이 그 줄의 사이트인가. rest: 이름 뒤에 남은 말(게시판 이름). 품기만 해서는 같은 곳이 아니다("가게랜드"는 "가게"가 아님): 남은 말은 부르는 쪽에서 목록 이름과 맞는지 본다
inline bool sameSite(const Row& r, const std::string& site, std::string& rest) {
    static const std::set<std::string> plain = {"", "사이트", "홈페이지", "웹사이트", "앱"};
    std::string said = ask::dropEdition(site); if (const auto e = edition(site); !e.first.empty()) said = replaced(said, e.first, ""); const std::string n = rules::norm(said); size_t best = 0; bool any = false;
    for (const std::string& x : placesIn(r.sites)) if (!x.empty() && n.rfind(x, 0) == 0 && x.size() >= best) { best = x.size(); any = true; rest = n.substr(best); }
    if (plain.count(rest)) rest.clear(); return any;
}
// 기간으로 고르는 정해진 목록(행사): 목록 이름을 뗀 나머지 말과 문장의 "○○에서"·시도 이름은 칸에서 확인할 조건이다. 칸에 없으면 확인하지 못한 것으로 남긴다(다른 값의 목록은 찾을 말 그대로)
inline bool festive(const Row& r) { return r.what == What::Period && r.url.find(kWord) == std::string::npos; }
inline bool listName(const Row& r, const std::string& word) { const auto l = placesIn(r.list); return std::find(l.begin(), l.end(), rules::norm(word)) != l.end(); }
inline std::vector<std::string> whereSaid(const Row& r, const std::string& query, const std::string& text) {
    static const std::set<std::string> areas = {"서울", "부산", "대구", "인천", "광주", "대전", "울산", "세종", "경기", "강원", "충북", "충남", "전북", "전남", "경북", "경남", "제주"}, plain = {"중", "그중", "가운데", "여기", "거기", "사이트", "홈페이지", "앱", "목록", "화면"};
    std::vector<std::string> o; const auto add = [&](const std::string& w) { if (!w.empty() && !listName(r, w) && std::find(o.begin(), o.end(), w) == o.end()) o.push_back(w); };
    for (const std::string& w : wordsOf(query)) add(w);
    for (const std::string& w : wordsOf(text)) { std::string x = w, rest; const std::string tail = "에서"; const bool at = w.size() > tail.size() && ask::endsWith(w, tail); if (at) x = w.substr(0, w.size() - tail.size()); if (areas.count(x) || (at && !plain.count(x) && !sameSite(r, x, rest))) add(x); }
    return o;
}
inline bool sameWhat(What a, What b) { auto k = [](What w) { return w == What::Period ? What::Date : w; }; return k(a) == k(b); }
// 찾을 말이 찾을 이름이 아니라 그 사이트의 자리(게시판, 신문의 면)나 "최신 글" 같은 말인가. 그 자리의 줄이 표에 없으면 표에 없는 일이고, 그 말로 검색하면 다른 일을 한 것이 된다
// 게시판을 물건으로 파는 가게(가격이 있는 줄)와 이름으로 문서를 바로 여는 줄은 보지 않는다. shortcut: 흔한 말만 안다. "모두의 광장"처럼 이름만으로 자리인지 모르는 것은 검색으로 간다
inline bool spot(const Row& r, const ask::Ask& a) {
    if (r.path.empty() || std::any_of(r.slots.begin(), r.slots.end(), [](const Slot& s) { return s.what == What::Price; })) return false;
    static const std::regex plain("(?:최신|최근|인기|오늘|새)?(?:글|게시글|게시물|기사|뉴스|소식)|(?:정치|경제|사회|국제|문화|연예|스포츠|오피니언)(?:면|란|섹션)"), name("(?:정치|경제|사회|국제|문화|연예|스포츠|오피니언)(?:면|란|섹션)?(?:최신|최근|인기|오늘|새)?(?:글|기사|뉴스|소식)?");  // name: 고르기에서는 찾을 말일 수 있어 열기만
    const auto w = wordsOf(a.query); const std::string q = rules::norm(a.query);
    return std::any_of(w.begin(), w.end(), [](const std::string& x) { return ask::endsWith(x, "게시판"); }) || std::regex_match(q, plain) || (a.kind == "open" && std::regex_match(q, name));
}
// 그 일이 표에 있으면 그 줄, 없으면 nullptr. 견줄 값은 모두 같은 화면의 줄로 표에 있어야 한다(B가 확인한 값만 쓴다)
inline const Row* choose(const std::vector<Row>& t, const ask::Ask& a, const std::string& text) {
    std::vector<What> need; What w; if (!a.orderWhat.empty()) { if (!rules::whatOf(a.orderWhat, w)) return nullptr; need.push_back(w); } for (const ask::Cond& c : a.conds) { if (!rules::whatOf(c.what, w)) return nullptr; need.push_back(w); }
    const bool order = a.kind == "pick" || a.kind == "latest"; const std::string lang = editionOf(text + " " + a.site), q = rules::norm(a.query);
    const auto listed = [&](const Row& r, const std::string& name) { if (festive(r) && !name.empty()) { const auto w = wordsOf(a.query); if (std::any_of(w.begin(), w.end(), [&](const std::string& x) { return listName(r, x); })) return true; } const auto l = placesIn(r.list); return std::find(l.begin(), l.end(), name.empty() ? "*" : name) != l.end(); };
    const bool place = std::any_of(t.begin(), t.end(), [&](const Row& r) { std::string rest; return r.url.find(kWord) == std::string::npos && !r.learned.empty() && !q.empty() && sameSite(r, a.site, rest) && listed(r, q); });  // 찾을 말이 정해진 목록의 이름
    for (int pass = 0; pass < 2; ++pass) for (const Row& r : t) {  // 찾을 말로 여는 줄을 먼저, 정해진 목록에서 말로 거르는 것은 다음
        std::string rest; if (r.learned.empty() || !sameSite(r, a.site, rest)) continue;
        if (order && !need.empty() ? !((r.kind == "pick" || r.kind == "latest") && sameWhat(r.what, need[0])) : order ? r.kind != "open" : r.kind != a.kind) continue;
        if (!std::all_of(need.begin(), need.end(), [&](What n) { return std::any_of(t.begin(), t.end(), [&](const Row& x) { return x.url == r.url && !x.learned.empty() && sameWhat(x.what, n); }); })) continue;
        if (!lang.empty() && !inEdition(r.url, lang)) continue;
        const bool word = r.url.find(kWord) != std::string::npos;
        if (pass == 0 ? word && !place && !q.empty() && !spot(r, a) && (rest.empty() || listed(r, rest)) && !address(r, a.query).empty() : !word && (rest.empty() ? listed(r, q) : listed(r, rest))) return &r;
    }
    return nullptr;
}
inline std::string addressFor(const Row& r, const ask::Ask& a) { return address(r, r.url.find(kWord) == std::string::npos ? "" : a.query); }

// ---- 말한 조건(§3-5 v15) ----
struct Need { std::vector<std::string> words, where; std::set<Size> sizes; std::string lang; bool notice = false; };
inline Need needOf(const Row& r, const ask::Ask& a, const std::string& text) {
    Need n; n.lang = editionOf(text + " " + a.site); n.sizes = measures(text, false); for (const std::string& s : {a.query, [&] { std::string m; for (const std::string& x : a.must) m += x + " "; return m; }()}) { const auto k = measures(s, true); n.sizes.insert(k.begin(), k.end()); }
    static const std::regex notice("공지|이벤트|안내\\s*(?:글|문|사항)"); n.notice = hit(text + " " + a.query, notice);
    if (festive(r)) { n.where = whereSaid(r, a.query, text); return n; }
    const auto l = placesIn(r.list); if (r.byUrl || std::find(l.begin(), l.end(), rules::norm(a.query)) != l.end()) return n;  // 목록 이름은 찾을 말이 아니다
    std::string q = lower(a.query), left; std::smatch m;  // 수와 단위는 sizes 로 본다
    while (std::regex_search(q, m, measure)) { const std::string all = q; const size_t at = static_cast<size_t>(m.position()); left += all.substr(0, at) + (unitAt(all, m, at) ? " " : m.str()); q = m.suffix(); }
    n.words = wordsOf(left + q); return n;
}

}  // namespace sheet
