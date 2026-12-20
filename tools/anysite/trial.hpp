#pragma once
// 0-2 시험 도구의 부탁 하나(Issue #144 v8 §9). 창 없이 시험하려고 탭은 Eyes 로만 다룬다(실제 탭은 tab.hpp 의 WinTab).
// 하는 일: 가는 곳 규칙 → 열기 → 다 뜰 때까지 기다려 읽기 → 화면 저장 → 2겹·3겹 읽기. 누르지 않고 쓰지 않는다. 모델은 부르지 않는다.
// 3겹의 확인에는 B가 시험 전에 정한 정답으로 답한다. 차례를 못 정할 때 모델이 고르는 자리는 비워 두어 앱의 차례 그대로 간다.
#include "eyes.hpp"
#include "layers.hpp"
#include "safe.hpp"

namespace trial {
using namespace site;
struct Job { std::string id, browser, screen, url; std::vector<std::string> find; Want want; };
// fail: 비면 읽기까지 됨. said: 사용자에게 한 말(여럿이면 " / "). note: 다 뜨지 않았을 수 있음 등 시험 기록
struct Row { std::string id, site, fail, said, note; int layer = 0, asked = 0, calls = 0, cells = 0; long long ms = 0, waitMs = 0; bool opened = false, saved = false; };

inline std::vector<std::string> fields(const std::string& l, char sep) { std::vector<std::string> f; for (size_t a = 0;;) { const size_t b = l.find(sep, a); f.push_back(l.substr(a, b - a)); if (b == std::string::npos) return f; a = b + 1; } }
inline std::string trimEnd(std::string s) { while (!s.empty() && (s.back() == '\r' || s.back() == ' ')) s.pop_back(); return s; }

// 목록: 번호 \t 브라우저(chrome·edge) \t 화면 종류 \t 주소 \t 찾을 말("a|b", 없으면 -) \t 순서("price 작은"처럼, 없으면 -). # 으로 시작하는 줄은 건너뛴다
inline std::vector<Job> jobs(const std::string& tsv, std::string& bad) {
    std::vector<Job> o; std::stringstream ss(tsv); bad.clear();
    for (std::string l; std::getline(ss, l);) {
        l = trimEnd(l); if (clean(l).empty() || l[0] == '#') continue;
        const auto f = fields(l, '\t'); Job j;
        if (f.size() != 6 || f[0].empty() || (f[1] != "chrome" && f[1] != "edge") || f[2].empty() || !parse(f[3]).ok || f[4].empty() || f[5].empty()) { bad = l; return {}; }
        j.id = f[0]; j.browser = f[1]; j.screen = f[2]; j.url = f[3];
        if (f[4] != "-") for (const auto& w : fields(f[4], '|')) if (!clean(w).empty()) j.find.push_back(clean(w));
        if (f[5] != "-") {
            const auto o2 = fields(f[5], ' '); bool known = false;
            for (int i = 0; o2.size() == 2 && i <= static_cast<int>(What::Count); ++i) if (o2[0] == whatName(static_cast<What>(i))) { j.want.sort = static_cast<What>(i); known = true; }
            if (!known || (o2[1] != "큰" && o2[1] != "작은")) { bad = l; return {}; }
            j.want.big = o2[1] == "큰";
        }
        o.push_back(std::move(j));
    }
    if (o.empty() && bad.empty()) bad = "부탁이 없음";
    return o;
}
// B의 정답: 번호 \t 맞는 목록의 첫 칸 이름(맞는 목록이 없으면 "없음"). 한 번호에 여러 줄을 둘 수 있다
inline std::map<std::string, std::vector<std::string>> answers(const std::string& tsv, std::string& bad) {
    std::map<std::string, std::vector<std::string>> o; std::stringstream ss(tsv); bad.clear();
    for (std::string l; std::getline(ss, l);) {
        l = trimEnd(l); if (clean(l).empty() || l[0] == '#') continue;
        const auto f = fields(l, '\t'); if (f.size() != 2 || f[0].empty() || clean(f[1]).empty()) { bad = l; return {}; }
        auto& v = o[f[0]]; if (f[1] != "없음") v.push_back(clean(f[1]));
    }
    return o;
}
// 묻는 곳 목록(화면 저장 꼴, 머리 줄에 "주소"와 "허락" 칸): 허락 칸이 "예"인 줄의 사이트. 처음 한 번 묻는 곳은 여기서 허락한 사이트만 연다(v9)
inline std::set<std::string> allowedSites(const std::string& tsv, std::string& bad) {
    std::set<std::string> o; std::stringstream ss(tsv); bad.clear(); size_t at = std::string::npos, yes = std::string::npos;
    for (std::string l; std::getline(ss, l);) {
        l = trimEnd(l); if (clean(l).empty()) continue;
        if (l[0] == '#') { const auto h = fields(l.substr(1), '\t'); for (size_t i = 0; i < h.size(); ++i) { if (clean(h[i]) == "주소") at = i; if (clean(h[i]) == "허락") yes = i; } continue; }
        const auto f = fields(l, '\t');
        if (f.size() <= (std::max)(at, yes) || !parse(f[at]).ok)  /* 머리 줄에 칸이 없으면 npos 라 늘 틀림 */ { bad = l; return {}; }
        if (f[yes] == "예") o.insert(siteOf(parse(f[at]).host));
    }
    return o;
}
inline bool agrees(const Shown& s, const std::vector<std::string>& names) {  // 보인 칸의 이름이 정답의 이름과 통째로 같은가
    for (const std::string& l : s.lines) { const std::string name = l.substr(0, l.find(" / ")); for (const std::string& n : names) if (name == n) return true; }
    return false;
}

// 다 뜸: 요소 수가 kStillMs 동안 그대로일 때. kGapMs 마다 다시 읽는다. 3초는 연습에서 덜 뜬 화면을 읽은 2~5초보다 길고, 2분 상한 안에서 40번 넘게 볼 수 있는 값
constexpr long long kStillMs = 3000; constexpr int kGapMs = 500;
// capMs: 다 뜨기를 기다리는 상한. 닿으면 그때 화면을 읽고 note 에 남긴다. 확인을 기다린 시간(waitMs)은 ms 에서 뺀다
inline Row one(site::Eyes& eyes, Gate& gate, const Job& j, Book& book, const std::vector<std::string>& answer, const Today& t, const std::function<void(const Page&)>& keep, long long capMs = 120000) {
    Row r; r.id = j.id; const long long t0 = eyes.ms();
    const Verdict v = gate.see(j.url); if (v.place != Place::Normal) { r.fail = "가는 곳 규칙: " + v.why; return r; }
    if (!eyes.open(j.url)) { r.fail = "열지 못함"; return r; }
    Page p; bool got = false, still = false; long long since = 0;
    while (!still && eyes.ms() - t0 < capMs) {
        std::string u; if (eyes.where(u) == See::Ok) { const Verdict w = gate.see(u); if (w.place != Place::Normal) { r.fail = "가는 곳 규칙: " + w.why; r.ms = eyes.ms() - t0; return r; } }
        Page q; if (eyes.read(q) == See::Ok && !q.nodes.empty()) {
            if (!got || q.nodes.size() != p.nodes.size()) since = eyes.ms();
            p = std::move(q); got = true; still = eyes.ms() - since >= kStillMs;
        }
        if (!still) eyes.nap(kGapMs);
    }
    if (!got) { r.fail = "읽지 못함"; r.ms = eyes.ms() - t0; return r; }
    if (!still) r.note = "다 뜨지 않았을 수 있음";
    keep(p); r.site = siteOf(parse(p.url).host);
    Ask3 a; a.confirm = [&](const Shown& s) { return agrees(s, answer); }; a.now = [&] { return eyes.ms(); };
    const Outcome o = readScreen(p, t, r.site, j.screen, j.want, j.find, book, true, a);
    r.layer = o.layer; r.asked = o.asked; r.calls = o.calls; r.cells = static_cast<int>(o.list.cells.size()); r.waitMs = o.waitMs; r.opened = o.opened; r.saved = o.saved;
    for (const std::string& s : o.said) r.said += (r.said.empty() ? "" : " / ") + s;
    r.ms = eyes.ms() - t0 - o.waitMs; return r;
}
}  // namespace trial
