// 화면 종류 저장(Issue #144 v11 §9) 준비와 저장 뒤 검사 도구. 망·창·모델이 없다. 목록과 화면은 저장소 밖에만 둔다. 쓰는 법: tools/anysite/README.md
#define _CRT_SECURE_NO_WARNINGS
#include <cstdio>
#include <fstream>
#include <map>
#include "prefix.hpp"
#include "saved.hpp"
#include "table.hpp"

static std::string slurp(const std::string& f) { std::ifstream in(std::filesystem::u8path(f), std::ios::binary); std::stringstream s; s << in.rdbuf(); return s.str(); }
static std::vector<std::vector<std::string>> table(const std::string& tsv) {
    std::vector<std::vector<std::string>> o; std::stringstream ss(tsv);
    for (std::string l; std::getline(ss, l);) { while (!l.empty() && l.back() == '\r') l.pop_back(); if (l.empty()) continue; o.emplace_back(1); for (char c : l) if (c == '\t') o.back().emplace_back(); else o.back().back() += c; }
    return o;
}
static size_t col(const std::vector<std::string>& head, const char* name) { for (size_t i = 0; i < head.size(); ++i) if (head[i] == name || head[i] == std::string("# ") + name) return i; return std::string::npos; }

// 저장 전: 주소마다 §5-2 코드 규칙(robots.txt 는 받지 않는다), 라운드 5 판정 자료, 묻는 곳 허락. 허락 안의 것과 허락 밖의 것을 시험 도구 목록 꼴로 나눠 쓴다
static int places(const std::string& listFile, const std::string& judged, const std::string& asks, const std::string& inFile, const std::string& outFile) {
    std::string bad; const auto ps = saved::pairs(slurp(listFile), bad); if (ps.empty()) { std::printf("저장 목록이 틀림: %s\n", bad.c_str()); return 2; }
    std::map<std::string, std::string> host;  // 라운드 5 에서 판정한 주소의 호스트 → 그때의 판정
    std::set<std::string> allowed, askSite;   // 허락(Issue 7869111345)은 묻는 곳 목록의 주소 하나씩만이다
    for (const auto& r : table(slurp(judged))) if (r.size() > 3 && r[0][0] != '#') host[site::parse(r[3]).host] = "그냥 됨";
    for (const auto& r : table(slurp(asks))) if (r.size() > 3 && r[0][0] != '#') { host[site::parse(r[3]).host] = "처음 한 번 묻기"; allowed.insert(r[3]); askSite.insert(site::siteOf(site::parse(r[3]).host)); }
    if (host.empty() || allowed.empty()) { std::puts("라운드 5 목록이나 묻는 곳 목록을 읽지 못함"); return 2; }
    site::Gate gate;  // robotsOf 는 빈 글(받지 않음), inner 는 이름으로만 본다: 망 0
    std::ofstream in(std::filesystem::u8path(inFile), std::ios::binary), out(std::filesystem::u8path(outFile), std::ios::binary);
    std::printf("번호\t주소\t규칙 판정\t라운드 5 같은 호스트\t묻는 곳 허락\n"); int n = 0, never = 0, outside = 0, unknown = 0; std::set<std::string> unknownHosts;
    for (const saved::Pair& p : ps) for (int k = 0; k < 2; ++k) {
        const std::string& url = k ? p.check : p.learn; const char* which = k ? "확인" : "배우기";
        const site::Verdict v = gate.see(url); const site::Url u = site::parse(url); const auto h = host.find(u.host);
        const bool ask = askSite.count(site::siteOf(u.host)) != 0, ok = !ask || allowed.count(url);
        const char* place = v.place == site::Place::Normal ? "그냥 됨" : v.place == site::Place::Ask ? "처음 한 번 묻기" : v.place == site::Place::OpenOnly ? "열기만" : "가지 않음";
        std::printf("%s\t%s\t%s%s%s\t%s\t%s\n", p.id.c_str(), which, place, v.why.empty() ? "" : ": ", v.why.c_str(), h == host.end() ? "자료 없음" : h->second.c_str(), ask ? (ok ? "허락 안" : "허락 밖") : "-");
        ++n; if (h == host.end()) { ++unknown; unknownHosts.insert(u.host); }
        if (v.place != site::Place::Normal) { ++never; continue; }  // 열기만·가지 않음은 저장하지 않는다
        if (!ok) ++outside;
        (ok ? in : out) << p.id << (k ? "C" : "L") << "\tedge\t" << p.screen << '\t' << url << "\t-\t-\n";
    }
    std::printf("주소 %d개, 규칙에 걸림 %d, 묻는 곳 허락 밖 %d, 라운드 5 판정 자료 없는 주소 %d(호스트 %zu)\n", n, never, outside, unknown, unknownHosts.size());
    std::puts("로봇 안내는 보지 않음(실행 때 판정: 시험 도구가 열기 전과 도착한 주소에서 robots.txt 를 받아 본다)");  // B 저장 R2
    return in && out ? 0 : 1;
}

static std::string firstLine(const std::string& s) { std::string l = s.substr(0, s.find('\n')); if (!l.empty() && l.back() == '\r') l.pop_back(); return l; }
// 저장 뒤: 두 화면 파일이 다름, 알림 없음, 확인 화면의 주소 꼴이 같은 화면 종류(⑩), 확인 칸이 0이 아님, 배운 목록과 칸 이름 겹침이 절반 이하.
// chooseFile(없어도 됨): anysite_recipes 의 고르기.tsv. "<번호>L-1.txt" 줄이 있으면 그 목록 번호만 본다(B 권함 1)
static int check(const site::Today& t, const std::string& listFile, const std::string& dir, const std::string& chooseFile) {
    std::string bad; const auto ps = saved::pairs(slurp(listFile), bad); if (ps.empty()) { std::printf("저장 목록이 틀림: %s\n", bad.c_str()); return 2; }
    std::map<std::string, int> chosen; if (!chooseFile.empty()) { const auto c = table(slurp(chooseFile)); if (c.empty()) { std::puts("고르기 파일을 읽지 못함"); return 2; } for (const auto& r : c) if (r.size() > 2 && r[0][0] != '#') chosen[r[0]] = std::atoi(r[2].c_str()); }
    std::map<std::string, std::string> landed;  // 번호 → 배울 화면 도착 주소(화면 파일 첫 줄, 없으면 목록의 배우기 주소)
    for (const saved::Pair& p : ps) { const std::string l = firstLine(slurp(dir + "/pages/" + p.id + "L-1.txt")); landed[p.id] = site::parse(l).ok ? l : p.learn; }
    const auto rows = table(slurp(dir + "/result.tsv")); if (rows.empty()) { std::puts("result.tsv 를 읽지 못함"); return 2; }
    const size_t cid = col(rows[0], "번호"), cfail = col(rows[0], "실패"), cnote = col(rows[0], "알림");
    if (cid == std::string::npos || cfail == std::string::npos || cnote == std::string::npos) { std::puts("result.tsv 에 번호·실패·알림 칸이 없음"); return 2; }
    std::map<std::string, std::pair<std::string, std::string>> run;  // 번호 → 실패, 알림
    for (size_t i = 1; i < rows.size(); ++i) if (rows[i].size() > (std::max)(cfail, cnote)) { auto dash = [](const std::string& s) { return s == "-" ? std::string() : s; }; run[rows[i][cid]] = {dash(rows[i][cfail]), dash(rows[i][cnote])}; }
    std::printf("번호\t곳\t화면 종류\t목록\t배운 칸\t확인 칸\t겹친 이름\t결과\t확인 목록\n"); int use = 0;  // 확인 목록: 고르기의 "그 화면의 목록 번호"
    for (const saved::Pair& p : ps) {
        std::string fail, note; site::Page a, b; std::string ta, tb;
        for (const char* k : {"L", "C"}) {
            const auto r = run.find(p.id + k); if (r == run.end()) { fail = p.id + k + " 결과 없음"; break; }
            if (!r->second.first.empty()) fail = r->second.first; if (!r->second.second.empty()) note = r->second.second;
        }
        if (fail.empty()) {
            ta = slurp(dir + "/pages/" + p.id + "L-1.txt"); tb = slurp(dir + "/pages/" + p.id + "C-1.txt");
            std::istringstream ia(ta), ib(tb); if (!prefix::load(ia, a) || !prefix::load(ib, b)) fail = "화면 파일을 읽지 못함";
        }
        const auto pick = chosen.find(p.id + "L-1.txt"); const int only = pick == chosen.end() ? -1 : pick->second;
        std::vector<std::string> others; for (const saved::Pair& o : ps) if (o.id != p.id) others.push_back(landed[o.id]);
        const bool shape = !fail.empty() || saved::sameShape(a.url, b.url, others);
        const saved::Fit f = fail.empty() ? saved::best(a, b, t, p.screen, only) : saved::Fit{};
        const std::string why = saved::verdict(fail.empty() && ta == tb, fail, note, f, shape); use += why.empty();
        std::printf("%s\t%s\t%s\t%d\t%zu\t%zu\t%zu\t%s\t%d\n", p.id.c_str(), p.place.c_str(), p.screen.c_str(), f.list, f.learned, f.cells, f.same, why.empty() ? "씀" : why.c_str(), f.seen);
    }
    std::printf("씀 %d / %zu\n", use, ps.size());
    return 0;
}

// v15 0-3a: 되는 일 표의 주소 틀에 말을 넣어 저장 목록을 만든다. A 와 B 가 각자 자기 말 파일로 만들고 서로 보지 않는다. 화면에는 수만 낸다
static int fill(const std::string& tableFile, const std::string& words, const std::string& outFile) {
    std::string bad; const auto t = sheet::parse(slurp(tableFile), bad); if (t.empty()) { std::printf("표가 틀림: %s\n", bad.c_str()); return 2; }
    const std::string jobs = sheet::fill(t, slurp(words), bad); if (jobs.empty()) { std::printf("말 파일이 틀림: %s\n", bad.c_str()); return 2; }
    std::ofstream out(std::filesystem::u8path(outFile), std::ios::binary); out << jobs; std::printf("표 %zu줄, 저장할 화면 %d개\n", t.size(), static_cast<int>(std::count(jobs.begin(), jobs.end(), '\n'))); return out ? 0 : 1;
}

// v15 0-3a: 표의 줄마다 저장 화면을 읽어 칸·이름·값과 뺀 것·까닭을 낸다(B의 줄 확인). 목록 한 줄: <줄 번호> \t <화면 파일>. 칸마다의 결과는 파일에만, 화면에는 줄마다의 수만 낸다
static int readRows(const site::Today& t, const std::string& tableFile, const std::string& listFile, const std::string& outFile) {
    std::string bad; const auto rows = sheet::parse(slurp(tableFile), bad); if (rows.empty()) { std::printf("표가 틀림: %s\n", bad.c_str()); return 2; }
    const auto todo = table(slurp(listFile)); std::ofstream out(std::filesystem::u8path(outFile), std::ios::binary); int wrong = todo.empty();
    out << "줄\t화면\t요소\t칸\t답 후보\t이름\t주소\t값(종류=수 [원래 글] <이름표>, 여럿이면 | 로)\t뺀 까닭\t버린 단위 가격\t상세 주소 꼴\n"; std::printf("줄\t화면\t주소 꼴\t모든 칸\t읽은 칸\t답 후보\t광고\t공지\t단위 가격뿐\t값 없음\t버린 단위 가격\t상세 주소 꼴 아님\t결과\n");
    for (const auto& f : todo) {
        if (f[0][0] == '#') continue;
        const auto r = std::find_if(rows.begin(), rows.end(), [&](const sheet::Row& x) { return x.id == f[0]; }); site::Page p; std::istringstream in(f.size() == 2 ? slurp(f[1]) : std::string());
        if (r == rows.end() || !prefix::load(in, p)) { std::printf("%s\t표에 없는 번호이거나 화면을 읽지 못함\n", f[0].c_str()); ++wrong; continue; }
        const std::string file = std::filesystem::u8path(f[1]).filename().u8string(); const bool at = site::recipe::fits(r->landed.empty() ? site::recipe::shapeOf(sheet::replaced(r->url, sheet::kWord, "%20")) : r->landed, p.url) >= 0;
        if (r->path.empty()) { std::printf("%s\t%s\t%s\t-\t-\t-\t-\t-\t-\t-\t-\t-\t%s\n", r->id.c_str(), file.c_str(), at ? "맞음" : "다름", r->learned.empty() ? "아직 배우지 않은 줄" : "목록을 읽지 않는 줄"); continue; }
        const sheet::Got g = sheet::read(p, *r, t); std::map<std::string, int> why; int other = 0, cand = 0; const int no = static_cast<int>(g.items.size()), all = no + static_cast<int>(g.other.size());
        std::vector<std::pair<const sheet::Item*, int>> cells;  // 칸 번호는 읽은 칸에만 있다(시험 도구의 "고른 칸"과 같은 번호). 뺀 묶음의 칸도 화면 차례로 모두 낸다
        for (int i = 0; i < no; ++i) cells.push_back({&g.items[static_cast<size_t>(i)], i + 1}); for (const sheet::Item& c : g.other) cells.push_back({&c, 0});
        std::sort(cells.begin(), cells.end(), [](const auto& x, const auto& y) { return x.first->node < y.first->node; });
        for (const auto& [cell, k] : cells) {
            const sheet::Item& c = *cell; ++why[c.out]; std::string v;
            for (const site::Value& x : c.values) { char b[40]; std::snprintf(b, sizeof b, "%.15g", x.num); std::string label; for (const site::Slot& sl : r->slots) if (sl.what == x.what && x.label.find(sl.label) != std::string::npos) { label = sl.label; break; } v += (v.empty() ? "" : " | ") + std::string(site::whatName(x.what)) + "=" + b + " [" + x.text + "] <" + (label.empty() ? "-" : label) + ">"; }
            const bool detail = r->detail.empty() || sheet::isDetail(*r, c.url), yes = c.out.empty() && detail; other += c.out.empty() && !detail; cand += yes;
            out << r->id << '\t' << file << '\t' << c.node << '\t' << (k ? std::to_string(k) : "-") << '\t' << (yes ? "예" : "-") << '\t' << (c.name.empty() ? "-" : c.name) << '\t' << (c.url.empty() ? "-" : c.url) << '\t' << (v.empty() ? "-" : v) << '\t' << (!c.out.empty() ? c.out : detail ? "-" : "다른 종류의 화면") << '\t' << c.units << '\t' << (r->detail.empty() ? "-" : detail ? "맞음" : "다름") << '\n';
        }
        std::printf("%s\t%s\t%s\t%d\t%d\t%d\t%d\t%d\t%d\t%d\t%d\t%d\t%s\n", r->id.c_str(), file.c_str(), at ? "맞음" : "다름", all, no, cand, g.ads, g.notices, why["단위 가격뿐"], why["값 없음"], g.units, other, g.changed ? ("모양이 바뀜: " + g.why).c_str() : "읽음");
    }
    return !out ? 1 : wrong ? 2 : 0;
}

int main(int n, char** a) {
    if (n == 5 && std::string(a[1]) == "--fill") return fill(a[2], a[3], a[4]);
    if (n == 7 && std::string(a[1]) == "--places") return places(a[2], a[3], a[4], a[5], a[6]);
    site::Today t; if ((n == 5 || n == 6) && std::string(a[1]) == "--check" && std::sscanf(a[2], "%d-%d-%d", &t.y, &t.m, &t.d) == 3) return check(t, a[3], a[4], n == 6 ? a[5] : "");
    if (n == 6 && std::string(a[1]) == "--read" && std::sscanf(a[2], "%d-%d-%d", &t.y, &t.m, &t.d) == 3) return readRows(t, a[3], a[4], a[5]);
    std::fputs("anysite_saved --read <오늘> <되는 일 표> <줄과 화면.tsv> <칸마다.tsv>\nanysite_saved --places <저장 목록> <라운드 5 목록> <묻는 곳 목록> <저장할 부탁.tsv> <허락 밖 부탁.tsv>\nanysite_saved --check <오늘> <저장 목록> <저장 폴더> [<고르기.tsv>]\nanysite_saved --fill <되는 일 표> <말 파일> <저장할 부탁.tsv>\n", stderr);
    return 2;
}
