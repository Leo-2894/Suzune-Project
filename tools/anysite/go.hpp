#pragma once
// 되는 일 표로 하는 부탁 하나(Issue #144 v15 §3-2~§3-5). 표에 있으면 그 줄의 읽는 법으로만 읽고, 없으면 화면을 열어 주고 끝낸다. 3겹으로 가지 않고 모델을 부르지 않는다.
// 말한 조건을 모두 화면에서 확인했을 때만 "됐어"라고 한다. 하나라도 못 하면 "여기까지 열었어"와 확인하지 못한 것을 말한다.
#include "plan.hpp"

namespace go {
using namespace site; using sheet::Item; using sheet::Need;
constexpr const char *kDone = "됐다", *kSofar = "여기까지";

struct Cand { const Item* cell; const Value* shown; };  // shown: 차례를 정한 값(없으면 nullptr)
struct Found { std::vector<Cand> v; int seen = 0, unknown = 0; std::string miss, unseen; };  // miss: 후보가 없어진 조건. unseen: 어느 칸에도 없어 걸지 못한 말(지역 등). unknown: 필요한 값을 읽지 못해 견주지 못한 칸

// 그 종류의 값 가운데 조건과 수·단위에 맞는 것. 색·용량마다 값이 있으면 고르는 글(label)의 단위를 본다. 차례가 큰 것이면 가장 큰 것, 아니면 가장 작은 것
inline const Value* valueFor(const Item& c, What w, const Want& want, const std::set<sheet::Size>& sizes) {
    const Value* best = nullptr;
    for (const Value& v : c.values) {
        if (!sheet::sameWhat(v.what, w)) continue;
        const auto own = sheet::measures(v.label, true); bool ok = true;
        for (const sheet::Size& s : sizes) if (!own.count(s) && std::any_of(own.begin(), own.end(), [&](const sheet::Size& o) { return o.second == s.second; })) ok = false;  // 같은 단위의 다른 수
        for (const Limit& x : want.limits) if (sheet::sameWhat(x.what, w)) ok = ok && (v.what == What::Period ? v.num <= x.to && v.end + 1439 >= x.from : v.num >= x.from && v.num <= x.to);
        if (ok && (!best || (want.big ? v.num > best->num : v.num < best->num))) best = &v;
    }
    return best;
}
// 읽은 칸 → 말한 조건을 모두 채운 것을 차례대로. 조건을 하나씩 걸어, 후보가 없어진 자리를 miss 에 남긴다
inline Found pick(const std::vector<Item>& items, const sheet::Row& r, const Need& need, const Want& want) {
    Found f; std::vector<Cand> v; for (const Item& c : items) if (c.out.empty()) v.push_back({&c, nullptr});
    f.seen = static_cast<int>(v.size()); const bool exact = r.kind == "open" || r.kind == "tell";
    const auto keep = [&](const char* what, const std::function<bool(Cand&)>& ok) { if (v.empty()) return; std::vector<Cand> o; for (Cand c : v) if (ok(c)) o.push_back(c); v = std::move(o); if (v.empty()) f.miss = what; };
    if (need.notice) keep("공지·이벤트", [](Cand& c) { return c.cell->notice || c.cell->name.find("공지") != std::string::npos || c.cell->name.find("이벤트") != std::string::npos; });
    keep("찾을 말", [&](Cand& c) { return std::all_of(need.words.begin(), need.words.end(), [&](const std::string& w) { return wordIn(c.cell->name, w) || (!exact && wordIn(c.cell->text, w)); }); });
    keep("꼭 들어갈 말과 뺄 말", [&](Cand& c) { const auto in = [&](const std::string& w) { return wordIn(c.cell->name, w) || (!sheet::measures(w, true).empty() && sheet::measured(c.cell->name, sheet::measures(w, true))); }; return std::all_of(want.must.begin(), want.must.end(), in) && std::none_of(want.mustNot.begin(), want.mustNot.end(), in); });
    if (!need.sizes.empty()) keep("수와 단위", [&](Cand& c) { std::string all = c.cell->name; for (const Value& x : c.cell->values) all += " " + x.label; return sheet::measured(all, need.sizes); });
    std::vector<What> whats; if (want.sort) whats.push_back(*want.sort); for (const Limit& x : want.limits) whats.push_back(x.what);
    for (size_t i = 0; i < whats.size(); ++i) keep("값 조건", [&](Cand& c) { const Value* x = valueFor(*c.cell, whats[i], want, need.sizes); if (!x && !std::any_of(c.cell->values.begin(), c.cell->values.end(), [&](const Value& y) { return sheet::sameWhat(y.what, whats[i]); })) ++f.unknown; if (i == 0) c.shown = x; return x != nullptr; });
    if (!r.detail.empty()) keep("화면 종류", [&](Cand& c) { return sheet::isDetail(r, c.cell->url); });
    for (const std::string& w : need.where) { std::vector<Cand> o; for (const Cand& c : v) if (wordIn(c.cell->text, w)) o.push_back(c); if (o.empty()) f.unseen += (f.unseen.empty() ? "" : ", ") + w; else v = std::move(o); }
    std::string all; for (const std::string& w : need.words) all += w; all = rules::norm(all);
    if (want.sort) std::stable_sort(v.begin(), v.end(), [&](const Cand& a, const Cand& b) { return want.big ? a.shown->num > b.shown->num : a.shown->num < b.shown->num; });
    else if (!all.empty()) std::stable_partition(v.begin(), v.end(), [&](const Cand& c) { return rules::norm(c.cell->name) == all; });  // 이름이 똑같은 것을 먼저
    f.v = std::move(v); return f;
}

// 화면이 스스로 밝힌 것: 없는 화면, 뜻이 여럿인 이름을 모은 문서. 큰 제목은 찾은 이름과 같아서 제목만으로는 가르지 못한다. 보통 문서의 "다른 뜻은 ○○ (동음이의) 문서"는 걸지 않는다
// shortcut: 한국어와 영어의 흔한 말만 안다. 다른 말로 알리는 사이트가 표에 들면 늘린다
inline std::string confess(const Page& p) {
    std::vector<char> holds(p.nodes.size(), 0); std::string all; for (size_t i = p.nodes.size(); i-- > 0;) if (p.nodes[i].parent >= 0 && (holds[i] || !clean(p.nodes[i].name).empty())) holds[static_cast<size_t>(p.nodes[i].parent)] = 1;
    for (size_t i = 0; i < p.nodes.size(); ++i) if (!holds[i] && p.nodes[i].shown) all += sheet::squeezed(p.nodes[i].name);
    const auto has = [&](std::initializer_list<const char*> k) { return std::any_of(k.begin(), k.end(), [&](const char* x) { return all.find(x) != std::string::npos; }); };
    if (has({"이름의문서가없습니다", "문서가존재하지않습니다", "문서를찾을수없습니다", "페이지를찾을수없습니다", "존재하지않는페이지", "존재하지않는문서", "pagenotfound", "doesnothaveanarticlewiththisexactname"})) return "없는 화면";
    return has({"동음이의어문서입니다", "동음이의문서입니다", "disambiguationpage"}) ? "뜻이 여럿인 이름" : "";
}
inline trial::Row one(site::Eyes& eyes, Gate& gate, const trial::Job& j, const std::vector<sheet::Row>& table, const Today& t, const std::function<void(const Page&)>& keep, long long capMs = 120000) {
    trial::Row r; r.id = j.id; const long long t0 = eyes.ms(); std::string head; std::vector<std::string> miss;
    const auto end = [&] {
        r.done = miss.empty() ? kDone : kSofar; r.said = head;
        if (miss.empty()) r.said = "됐어. " + head; else { r.said += std::string(head.empty() ? "" : " ") + "여기까지 열었어. 확인하지 못한 것: " + trial::joinOf(miss, ", ", [](const std::string& s) { return s; }); r.opened = true; }
        r.ms = eyes.ms() - t0; return r;
    };
    const auto row = std::find_if(table.begin(), table.end(), [&](const sheet::Row& x) { return !j.row.empty() && x.id == j.row; });
    if (!j.row.empty() && row == table.end()) { r.fail = "표에 없는 줄"; return r; }
    const Verdict v = gate.see(j.url); if (v.place != Place::Normal) { r.fail = trial::ruleFail(v); if (v.why == kRobotsUnread) r.said = kRobotsUnreadSay; return r; }
    if (!eyes.open(j.url)) { r.fail = "열지 못함"; return r; }
    Page p; if (!trial::settle(eyes, gate, t0, capMs, p, r.fail, r.note)) { r.ms = eyes.ms() - t0; return r; }
    keep(p); r.site = siteOf(parse(p.url).host); std::string at = p.url; eyes.where(at);
    if (row == table.end()) { r.did = "열기"; miss.push_back("표에 없는 일이라 화면만 엶"); return end(); }
    const Need need = sheet::needOf(*row, j.ask, j.text); const Want want = plan::wantOf(j.ask);
    const auto lang = [&] { if (!need.lang.empty() && !sheet::inEdition(at, need.lang)) miss.push_back("언어판"); };
    const auto heading = [&] {
        const std::string h = trial::headsOf(p), n = rules::norm(h);
        if (!std::all_of(need.words.begin(), need.words.end(), [&](const std::string& w) { return n.find(rules::norm(w)) != std::string::npos; }) || !sheet::measured(h, need.sizes)) miss.push_back("큰 제목의 이름");
        if (const std::string own = confess(p); !own.empty()) miss.push_back(own);
    };
    r.layer = 2; r.did = j.ask.kind == "tell" ? "알려 주기(화면까지)" : j.ask.kind == "play" ? "틀기" : "열기";
    if (!sheet::arrived(*row, at, j.ask.query) || (row->byUrl && !sheet::wordInUrl(*row, at, j.ask.query))) { miss.push_back("화면 종류"); lang(); return end(); }
    if (row->path.empty()) { heading(); lang(); if (j.ask.kind == "tell") miss.push_back("알아낼 것"); return end(); }  // 문서를 바로 여는 줄
    const sheet::Got g = sheet::read(p, *row, t, need.notice); r.cells = static_cast<int>(g.items.size());
    r.note += (r.note.empty() ? "" : ", ") + ("뺀 칸 광고 " + std::to_string(g.ads) + " 공지 " + std::to_string(g.notices)) + ", 버린 단위 가격 " + std::to_string(g.units);
    if (g.changed) { r.miss2 = g.why; head = "이 사이트 모양이 바뀐 것 같아."; miss.push_back("목록"); return end(); }
    Found f = pick(g.items, *row, need, want); if (f.v.empty()) { miss.push_back(f.miss.empty() ? "답 후보" : f.miss); return end(); }
    const bool list = j.ask.kind == "pick" || j.ask.kind == "latest", many = list && want.count > 1; const size_t got = f.v.size(); f.v.resize((std::min)(got, static_cast<size_t>(many ? want.count : 1)));
    r.picked = trial::joinOf(f.v, ",", [&](const Cand& c) { return std::to_string(c.cell - g.items.data() + 1); });
    head = (row->url.find(sheet::kWord) == std::string::npos ? "그 화면에 나온 " : "검색 결과 첫 쪽 ") + std::to_string(f.seen) + "칸 가운데" + (f.unknown ? "(값을 못 읽은 " + std::to_string(f.unknown) + "칸은 빼고)" : "") + ": " + trial::joinOf(f.v, " / ", [](const Cand& c) { return clean(c.cell->name) + (c.shown ? " (" + clean(c.shown->text) + ")" : ""); }) + ".";
    if (!f.unseen.empty()) miss.push_back("칸에 없는 조건(" + f.unseen + ")");
    if (many || (list && row->detail.empty())) { r.did = "보여 주기"; if (many && f.v.size() < static_cast<size_t>(want.count)) miss.push_back("개수(" + std::to_string(f.v.size()) + "개만 찾음)"); lang(); return end(); }
    const Item& c = *f.v[0].cell; if (!parse(c.url).ok) { miss.push_back("고른 칸의 주소"); return end(); }
    const Verdict w = gate.see(c.url); if (w.place != Place::Normal) { miss.push_back(trial::ruleFail(w)); return end(); }
    const long long t1 = eyes.ms(); if (!eyes.open(c.url)) { miss.push_back("고른 것을 열지 못함"); return end(); }
    std::string fail, note; if (!trial::settle(eyes, gate, t1, capMs, p, fail, note)) { miss.push_back(fail); return end(); }
    keep(p); at = p.url; eyes.where(at);
    if (!sheet::isDetail(*row, at)) miss.push_back("화면 종류"); else if (!trial::sameAddress(c.url, at)) miss.push_back("고른 것의 주소");
    if (j.ask.kind == "open" || j.ask.kind == "tell") heading();
    lang(); if (j.ask.kind == "tell") miss.push_back("알아낼 것");
    if (j.ask.kind == "play" && miss.empty() && !trial::playNow(eyes, p)) miss.push_back("재생");
    return end();
}
}  // namespace go
