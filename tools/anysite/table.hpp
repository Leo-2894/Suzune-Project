#pragma once
// 되는 일 표(Issue #144 v15 §3-6-1): 자료다. 사이트 이름을 아는 코드는 없다. 표 파일과 그 안의 주소는 저장소 밖에만 둔다.
// 파일: 첫 줄 "suzune-anysite-table 1". # 줄은 건너뛴다. 한 줄 16칸(탭):
//   번호, 할 일(열기·고르기·최신·알려주기·틀기), 값(가격·댓글·조회·추천·시청자·리뷰·평점·날짜·기간·길이·순위, 없으면 -), 주소 틀({말} 자리), 글자(UTF-8·EUC-KR), 찾을 말 자리(예·-), 쪽 자리(주소 뒤에 붙이는 틀, {쪽}, 없으면 -),
//   상세 주소 꼴(recipe::shapeOf 꼴), 배운 날, 배운 화면, 판정(평소·묻기), 까닭, 칸 경로, 이름 자리, 묶음(* 또는 몇째), 값 자리(자리;종류;이름표 를 || 로 이음). 없는 칸은 -
#include "recipe.hpp"

namespace sheet {
using namespace site;

struct Row { std::string id, kind, url, page, detail, learned, screen, why, path, name; What what = What::Count; bool euc = false, ask = false; int box = 0; std::vector<Slot> slots; };  // what: Count 면 견줄 값 없음. box: 0 이면 *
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
        if (no == 1) { if (l != "suzune-anysite-table 1") return wrong("표 파일이 아님"); continue; }
        if (l.empty() || l[0] == '#') continue;
        const auto f = split(l, "\t"); if (f.size() != 16) return wrong("칸 수가 다름");
        auto at = [&](size_t i) { return f[i] == "-" ? std::string() : f[i]; };
        Row r; r.id = f[0]; if (r.id.empty() || !ids.insert(r.id).second) return wrong("번호가 비었거나 겹침");
        const auto k = kinds.find(f[1]); if (k == kinds.end()) return wrong("모르는 할 일"); r.kind = k->second;
        if (f[2] != "-") { const auto w = whats.find(f[2]); if (w == whats.end()) return wrong("모르는 값"); r.what = w->second; }
        r.url = f[3]; const bool word = r.url.find(kWord) != std::string::npos; if (!site::parse(r.url).ok || word != (f[5] == "예")) return wrong("주소 틀이 틀림");
        if (f[4] != "UTF-8" && f[4] != "EUC-KR") return wrong("모르는 글자 방식"); r.euc = f[4] == "EUC-KR";
        r.page = at(6); if (!r.page.empty() && r.page.find(kPage) == std::string::npos) return wrong("쪽 자리가 틀림");
        r.detail = at(7); r.learned = at(8); r.screen = at(9); if (f[10] != "평소" && f[10] != "묻기") return wrong("모르는 판정"); r.ask = f[10] == "묻기"; r.why = at(11);
        r.path = at(12); r.name = at(13); r.box = f[14] == "*" ? 0 : std::atoi(f[14].c_str()); if (f[14] != "*" && r.box < 1) return wrong("묶음이 틀림");
        if (r.path.empty() != r.name.empty()) return wrong("칸 경로와 이름 자리는 함께 있어야 함");
        if (f[15] != "-") for (const std::string& s : split(f[15], "||")) {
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

}  // namespace sheet
