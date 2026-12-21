#pragma once
// 0-2 시험 도구의 부탁 하나(Issue #144 v8 §9). 창 없이 시험하려고 탭은 Eyes 로만 다룬다(실제 탭은 tab.hpp 의 WinTab).
// 하는 일: 가는 곳 규칙 → 열기 → 다 뜰 때까지 기다려 읽기 → 화면 저장 → 2겹·3겹 읽기. 누르지 않고 쓰지 않는다. 모델은 부르지 않는다.
// 3겹의 확인에는 B가 시험 전에 정한 답 규칙(rules.hpp)으로 답한다(v12). 차례를 못 정할 때 모델이 고르는 자리는 비워 두어 앱의 차례 그대로 간다.
#include "ask.hpp"
#include "eyes.hpp"
#include "layers.hpp"
#include "rules.hpp"
#include "safe.hpp"

namespace trial {
using namespace site;
// kind: 읽은 뒤 할 일(부탁 나누기의 종류 open·pick·latest·tell·play, 없으면 "-": 읽기까지만)
// row: 되는 일 표의 줄(비면 표에 없는 일). text·ask: 부탁 문장과 나눈 칸(v15, go.hpp 가 쓴다)
struct Job { std::string id, browser, screen, url, kind = "-"; std::vector<std::string> find; Want want; std::string row, text; ask::Ask ask; };
// 물은 후보 하나: 묻는 차례(1부터), 답, 맞은 조건 번호
struct Asked { int no = 0; bool yes = false; std::vector<int> met; };
// fail: 비면 읽기까지 됨. said: 사용자에게 한 말(여럿이면 " / "). note: 다 뜨지 않았을 수 있음 등 시험 기록
// asks: 물은 후보마다. fitting: 물을 후보 가운데 규칙에 맞은 것의 차례(묻지 않은 것도 셈). ruled: 이 부탁에 규칙이 있음. miss2: 2겹을 못 쓴 까닭
// did·picked·done: 이은 일, 고른 칸(목록 안 차례), 끝 확인(follow)
struct Row { std::string id, site, fail, said, note, miss2, did = "-", picked = "-", done = "-"; int layer = 0, asked = 0, calls = 0, cells = 0; long long ms = 0, waitMs = 0; bool opened = false, saved = false, ruled = false; std::vector<Asked> asks; std::vector<int> fitting; };

inline std::vector<std::string> fields(const std::string& l, char sep) { std::vector<std::string> f; for (size_t a = 0;;) { const size_t b = l.find(sep, a); f.push_back(l.substr(a, b - a)); if (b == std::string::npos) return f; a = b + 1; } }
inline std::string trimEnd(std::string s) { while (!s.empty() && (s.back() == '\r' || s.back() == ' ')) s.pop_back(); return s; }

// 목록: 번호 \t 브라우저(chrome·edge) \t 화면 종류 \t 주소 \t 찾을 말("a|b", 없으면 -) \t 순서("price 작은"처럼, 없으면 -) [\t 할 일(open·pick·latest·tell·play·-, 없으면 -)]. # 으로 시작하는 줄은 건너뛴다
inline std::vector<Job> jobs(const std::string& tsv, std::string& bad) {
    std::vector<Job> o; std::stringstream ss(tsv); bad.clear();
    for (std::string l; std::getline(ss, l);) {
        l = trimEnd(l); if (clean(l).empty() || l[0] == '#') continue;
        const auto f = fields(l, '\t'); Job j;
        static const std::set<std::string> kinds = {"open", "pick", "latest", "tell", "play", "-"};
        if ((f.size() != 6 && (f.size() != 7 || !kinds.count(f[6]))) || f[0].empty() || (f[1] != "chrome" && f[1] != "edge") || f[2].empty() || !parse(f[3]).ok || f[4].empty() || f[5].empty()) { bad = l; return {}; }
        j.id = f[0]; j.browser = f[1]; j.screen = f[2]; j.url = f[3]; if (f.size() == 7) j.kind = f[6];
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
// 가는 곳 규칙에 걸린 실패 글. 로봇 안내는 판정 종류까지 적는다(B 저장 R1): 검색·학습 로봇이나 * 만 막음 → 처음 한 번 묻기, 사용자가 시킨 AI 이름을 막음 → 열기만
inline std::string ruleFail(const Verdict& v) { return "가는 곳 규칙: " + v.why + (v.why != "로봇 안내" ? "" : v.place == Place::Ask ? "(처음 한 번 묻기)" : "(열기만)"); }
template <class T, class F> std::string joinOf(const std::vector<T>& v, const char* sep, F f) { std::string o; for (const T& x : v) o += (o.empty() ? "" : sep) + f(x); return o.empty() ? "-" : o; }
// result.tsv 의 답 규칙 칸 넷: 물은 차례, 답, 맞은 조건(후보마다 "1+3", 하나도 없으면 0. 규칙이 없으면 "규칙 없음"), 규칙에 맞은 후보. 규칙 글과 화면 글은 넣지 않는다
inline std::string cols(const Row& r) {
    const auto num = [](int n) { return std::to_string(n); };
    const std::string met = r.asks.empty() ? "-" : !r.ruled ? "규칙 없음" : joinOf(r.asks, ",", [&](const Asked& a) { return a.met.empty() ? std::string("0") : joinOf(a.met, "+", num); });
    return joinOf(r.asks, ",", [&](const Asked& a) { return num(a.no); }) + "\t" + joinOf(r.asks, ",", [](const Asked& a) { return std::string(a.yes ? "맞아" : "아니야"); }) + "\t" + met + "\t" + joinOf(r.fitting, ",", num);
}

// 다 뜸: 요소 수가 kStillMs 동안 그대로일 때. kGapMs 마다 다시 읽는다. 3초는 연습에서 덜 뜬 화면을 읽은 2~5초보다 길고, 2분 상한 안에서 40번 넘게 볼 수 있는 값
constexpr long long kStillMs = 3000; constexpr int kGapMs = 500;
// 연 탭이 다 뜰 때까지 읽는다. 넘어간 주소도 가는 곳 규칙을 거친다. 못 읽으면 false 와 fail
inline bool settle(site::Eyes& eyes, Gate& gate, long long t0, long long capMs, Page& p, std::string& fail, std::string& note) {
    bool got = false, still = false; long long since = 0;
    while (!still && eyes.ms() - t0 < capMs) {
        std::string u; if (eyes.where(u) == See::Ok) { const Verdict w = gate.see(u); if (w.place != Place::Normal) { fail = ruleFail(w); return false; } }
        Page q; if (eyes.read(q) == See::Ok && !q.nodes.empty()) {
            if (!got || q.nodes.size() != p.nodes.size()) since = eyes.ms();
            p = std::move(q); got = true; still = eyes.ms() - since >= kStillMs;
        }
        if (!still) eyes.nap(kGapMs);
    }
    if (!got) { fail = "읽지 못함"; return false; }
    if (!still) note = "다 뜨지 않았을 수 있음";
    return true;
}
// 고른 것의 주소: 호스트(www. 뗌)와 경로가 같고, 고른 주소의 질의 열쇠·값이 열린 주소에 다 있다(사이트가 붙이는 열쇠는 된다)
inline bool sameAddress(const std::string& chosen, const std::string& landed) {
    const Url a = parse(chosen), b = parse(landed); if (!a.ok || !b.ok) return false;
    auto host = [](const std::string& h) { return h.rfind("www.", 0) == 0 ? h.substr(4) : h; };
    auto base = [](const std::string& p) { std::string x = p.substr(0, p.find('?')); while (x.size() > 1 && x.back() == '/') x.pop_back(); return x; };
    auto query = [](const std::string& p) { std::set<std::string> o; const size_t q = p.find('?'); if (q != std::string::npos) for (const std::string& kv : fields(p.substr(q + 1), '&')) if (!kv.empty()) o.insert(kv); return o; };
    const auto qa = query(a.path), qb = query(b.path);
    return host(a.host) == host(b.host) && base(a.path) == base(b.path) && std::includes(qb.begin(), qb.end(), qa.begin(), qa.end());
}
// shortcut: 재생 단추는 이름(정규화)으로만 알아본다. 사이트마다 다른 이름이 나오면 늘린다
inline bool playWord(const std::string& name) { static const std::set<std::string> k = {"재생", "재생하기", "동영상재생", "영상재생", "play", "playvideo"}; return k.count(rules::norm(name)) != 0; }
inline std::string headsOf(const Page& p) { std::string o = p.title; for (const Node& n : p.nodes) if (n.kind == Kind::Heading) o += " " + n.name; return o; }
// 재생 중인지 10초 보고, 아니면 안전 판정이 묻지 않는 재생 단추를 한 번만 누르고 다시 10초 본다
inline bool playNow(site::Eyes& eyes, const Page& p) {
    auto wait = [&] { for (int k = 0; k < 20; ++k) { if (!eyes.playing().empty()) return true; eyes.nap(kGapMs); } return false; };
    if (wait()) return true;
    for (size_t i = 0; i < p.nodes.size(); ++i) if ((p.nodes[i].kind == Kind::Button || p.nodes[i].click) && p.nodes[i].enabled && playWord(p.nodes[i].name) && judge(p, i) == Safe::Free) return eyes.press(i, false) && wait();
    return false;
}
struct Follow { std::string did = "-", picked = "-", done = "-"; };
// 읽은 목록에서 할 일을 잇는다(§3-5 끝 확인). open: 찾을 말이 다 든 첫 칸을 열고 제목·큰 제목에 그 말이 있나. pick·latest: 차례의 앞 칸(1개면 열고 고른 것의 주소인가, 여럿이면 열지 않고 보여 줌).
// play: 차례의 첫 칸을 열고 재생 중인가(아니면 안전 판정이 묻지 않는 재생 단추를 한 번만 누름). tell: 모델이 줄을 고르는 일이라 하지 않는다. 연 화면도 keep 으로 저장한다
inline Follow follow(site::Eyes& eyes, Gate& gate, const Job& j, const List& l, const std::function<void(const Page&)>& keep, long long capMs = 120000) {
    Follow f; if (j.kind == "-" || j.kind.empty()) return f;
    if (j.kind == "tell") { f.did = "알려 주기"; f.done = "이 도구는 하지 않음"; return f; }
    const Picked pk = arrange(l, j.want); std::vector<const Cell*> cs;
    for (const Cell* c : pk.cells) if (j.kind != "open" || std::all_of(j.find.begin(), j.find.end(), [&](const std::string& w) { return wordIn(c->name, w); })) cs.push_back(c);
    const bool many = (j.kind == "pick" || j.kind == "latest") && j.want.count > 1;
    f.did = many ? "보여 주기" : j.kind == "play" ? "틀기" : "열기";
    if (cs.empty()) { f.done = "맞는 칸 없음"; return f; }
    if (many) cs.resize((std::min)(cs.size(), static_cast<size_t>(j.want.count)));
    else cs.resize(1);
    f.picked = joinOf(cs, ",", [&](const Cell* c) { return std::to_string(c - l.cells.data() + 1); });
    if (many) { f.done = "됨"; return f; }
    const Cell& c = *cs[0]; if (!parse(c.url).ok) { f.done = "고른 칸에 주소 없음"; return f; }
    const Verdict v = gate.see(c.url); if (v.place != Place::Normal) { f.done = ruleFail(v); return f; }
    const long long t0 = eyes.ms(); if (!eyes.open(c.url)) { f.done = "열지 못함"; return f; }
    Page p; std::string fail, note; if (!settle(eyes, gate, t0, capMs, p, fail, note)) { f.done = fail; return f; }
    keep(p); std::string at = p.url; eyes.where(at);
    if (!sameAddress(c.url, at)) { f.done = "고른 것의 주소가 아님"; return f; }
    if (j.kind == "open") {
        const std::string h = rules::norm(headsOf(p)); const bool named = std::all_of(j.find.begin(), j.find.end(), [&](const std::string& w) { return h.find(rules::norm(w)) != std::string::npos; });
        f.done = named ? "됨" : "제목에 이름 없음"; return f;
    }
    if (j.kind == "play") { f.done = playNow(eyes, p) ? "됨" : "재생 중이 아님"; return f; }
    f.done = "됨"; return f;
}

// capMs: 다 뜨기를 기다리는 상한. 닿으면 그때 화면을 읽고 note 에 남긴다. 확인을 기다린 시간(waitMs)은 ms 에서 뺀다
// rule: 이 부탁의 답 규칙. 없으면(nullptr) 늘 아니야. 규칙이 둘 이상 후보에 맞으면 묻는 차례의 첫째에 맞아 하고, 맞은 후보를 모두 fitting 에 적는다
inline Row one(site::Eyes& eyes, Gate& gate, const Job& j, Book& book, const rules::Rule* rule, const Today& t, const std::function<void(const Page&)>& keep, long long capMs = 120000) {
    Row r; r.id = j.id; const long long t0 = eyes.ms();
    const Verdict v = gate.see(j.url); if (v.place != Place::Normal) { r.fail = ruleFail(v); if (v.why == kRobotsUnread) r.said = kRobotsUnreadSay; return r; }
    if (!eyes.open(j.url)) { r.fail = "열지 못함"; return r; }
    Page p; if (!settle(eyes, gate, t0, capMs, p, r.fail, r.note)) { r.ms = eyes.ms() - t0; return r; }
    keep(p); r.site = siteOf(parse(p.url).host);
    r.ruled = rule != nullptr; Ask3 a; a.now = [&] { return eyes.ms(); };
    a.before = [&](const std::vector<Shown>& all) { if (rule) for (const Shown& s : all) if (rules::fits(*rule, s)) r.fitting.push_back(s.no); };
    a.confirm = [&](const Shown& s) { Asked k; k.no = s.no; if (rule) { k.met = rules::met(*rule, s); k.yes = rules::fits(*rule, s); } r.asks.push_back(k); return k.yes; };
    const Outcome o = readScreen(p, t, r.site, j.screen, j.want, j.find, book, true, a);
    r.layer = o.layer; r.miss2 = o.miss2; r.asked = o.asked; r.calls = o.calls; r.cells = static_cast<int>(o.list.cells.size()); r.waitMs = o.waitMs; r.opened = o.opened; r.saved = o.saved;
    for (const std::string& s : o.said) r.said += (r.said.empty() ? "" : " / ") + s;
    if (o.layer == 2 || o.layer == 3) { const Follow f = follow(eyes, gate, j, o.list, keep, capMs); r.did = f.did; r.picked = f.picked; r.done = f.done; }  // "맞아" 다음의 일을 실제로 이어서 한다
    r.ms = eyes.ms() - t0 - o.waitMs; return r;
}
}  // namespace trial
