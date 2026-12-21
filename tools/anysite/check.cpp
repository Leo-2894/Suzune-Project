// 0-2 시험 도구(Issue #144 v8 §9): 실제 브라우저로 목록 화면을 열어 2겹·3겹으로 읽는다. 제품에 들어가지 않고 머지하지 않는다. 쓰는 법과 안전: tools/anysite/README.md
// PR #145(e6ec4f2)의 tools/anysite/main.cpp 에서 시작 전 확인(전원·화면·입력·재생·음소거), 입력 감시, 창 내려 두기, 화면 저장을 가져왔다.
// 걸음마다 모델에 묻는 부분(Runner)은 쓰지 않는다. 누르지 않고 쓰지 않는다. 목록(--list)으로 돌면 모델 호출 0, 부탁 문장(--text)으로 돌면 나누기·주소 찾기·종류 확인에만 부른다. 3겹의 확인은 B가 정한 답 규칙(--rules, rules.hpp)으로 답하고, 맞아면 고른 칸 열기·틀기·끝 확인을 잇는다(v12).
// shortcut: 임시 프로필 브라우저, 음소거, 화면·전원 확인은 유튜브 시험 도구의 파일을 통째로 가져와 쓴다(PR #145 와 같음). 머지할 코드가 되면 공통 파일로 뗀다.
#define main youtubeCheckMain
#pragma warning(push)
#pragma warning(disable : 4505)  // 여기서 쓰지 않는 유튜브 도구의 함수
#include "../youtube-check/main.cpp"
#undef main
#pragma push_macro("near")
#undef near  // windows.h 의 빈 매크로가 list.hpp 의 낱말을 지운다
#include "trial.hpp"  // safe.hpp 의 bare 보다 list.hpp 를 먼저 읽는다
#include "plan.hpp"
#include "go.hpp"
#pragma pop_macro("near")
#include "guard.hpp"
#include "tab.hpp"
#include "robotsplace.hpp"  // 가는 곳 판정의 robots.txt 는 anysite_meta --robots 와 같은 받기(fetch.hpp Robots)

static guard::Windows g_windows;
static BOOL WINAPI onClose(DWORD e) { if (e != CTRL_C_EVENT && e != CTRL_BREAK_EVENT) g_windows.restore(); return FALSE; }  // 도구의 창을 닫아도 되돌린다
static void killWindows(const Browser& b) {  // 시험이 띄운 브라우저를 바로 끝낸다. 남은 프로세스와 프로필은 close 가 치운다
    for (HWND h : b.windows()) { DWORD pid = 0; GetWindowThreadProcessId(h, &pid); if (HANDLE p = OpenProcess(PROCESS_TERMINATE, FALSE, pid)) { TerminateProcess(p, 1); CloseHandle(p); } }
}
static const char* yes(bool b) { return b ? "예" : "-"; }
static site::Today today() { const std::time_t n = std::time(nullptr); std::tm l{}; localtime_s(&l, &n); return {l.tm_year + 1900, l.tm_mon + 1, l.tm_mday, l.tm_hour * 60 + l.tm_min}; }

static std::string hex(const std::string& raw) { std::string o; char b[3]; for (unsigned char c : raw) { std::snprintf(b, sizeof b, "%02x", c); o += b; } return o; }
// 답 규칙 파일을 읽는다. none: --no-rules(모든 확인에 아니야). 틀리거나 읽지 못하면 빈 글 대신 bad. 시작할 때 sha256 한 줄을 낸다(규칙 글은 내지 않음)
static bool loadRules(const std::string& file, bool none, std::map<std::string, rules::Rule>& out, const std::set<std::string>& ids) {
    if (none) { std::puts("답 규칙 없음(--no-rules): 모든 확인에 아니야"); return true; }
    std::error_code ec; if (file.empty() || !fs::is_regular_file(fs::u8path(file), ec)) { std::puts("답 규칙 파일(--rules)을 읽지 못해. 시작하지 않았어."); return false; }
    const std::string text = slurp(fs::u8path(file)); std::string bad; out = rules::read(text, bad, &ids);
    std::printf("답 규칙 파일 sha256 %s\n", hex(chatgpt::sha256(text)).c_str());
    if (!bad.empty()) { std::printf("답 규칙 파일의 꼴이 틀렸어(%s). 시작하지 않았어.\n", bad.c_str()); return false; }
    const size_t without = static_cast<size_t>(std::count_if(ids.begin(), ids.end(), [&](const std::string& id) { return !out.count(id); }));
    std::printf("규칙 %zu개, 규칙 없는 부탁 %zu개(늘 아니야)\n", out.size(), without); return true;
}

template <class T> static std::set<std::string> idsOf(const std::vector<T>& v) { std::set<std::string> o; for (const T& x : v) o.insert(x.id); return o; }
// 부탁 파일(--text), 되는 일 표(--table, 꼭), 곳 표(--sites, 없어도 됨)를 읽는다. 부탁 문장으로 도는 길은 표로만 한다: 3겹으로 가지 않는다(v15). 호출 상한(--budget)은 1~60(0-3b)
static bool readText(std::map<std::string, std::string>& a, std::vector<plan::Line>& ls, std::vector<plan::Place>& ps, std::vector<sheet::Row>& table, int& budget) {
    std::string bad; ls = plan::lines(slurp(fs::u8path(a["--text"])), bad); if (ls.empty()) { std::printf("부탁 파일의 형식이 틀렸어: %s\n", bad.c_str()); return false; }
    if (!a["--sites"].empty()) { ps = plan::places(slurp(fs::u8path(a["--sites"])), bad); if (!bad.empty() || ps.empty()) { std::printf("곳 표의 형식이 틀렸어: %s\n", bad.c_str()); return false; } }
    const std::string raw = a["--table"].empty() ? std::string() : slurp(fs::u8path(a["--table"])); table = sheet::parse(raw, bad); if (table.empty()) { std::printf("되는 일 표(--table)를 읽지 못했어: %s\n", bad.c_str()); return false; }
    budget = std::atoi(a["--budget"].c_str()); if (budget < 1 || budget > plan::kTotal) { std::printf("--budget(1~%d)을 확인해.\n", plan::kTotal); return false; }
    std::printf("부탁 %zu개, 되는 일 표 %zu줄(sha256 %s), 곳 표 %zu줄, 호출 상한 %d(부탁마다 %d)\n", ls.size(), table.size(), hex(chatgpt::sha256(raw)).c_str(), ps.size(), budget, plan::kPerAsk); return true;
}
// 창이 필요 없는 시작 확인(재생, 소리 읽기, 전원, 화면, 1분 안의 입력 없음). 비면 됨. 작업 목록을 만들기 전과 창을 띄우기 전에 본다(B r3 ⑬)
static std::string pcReady() {
    syswin::WinDevices dev; std::vector<smtc::Session> now; const bool media = smtc::sessions(now); const int muted = dev.muted();
    if (!media || muted < 0 || std::any_of(now.begin(), now.end(), [](const smtc::Session& s) { return s.playing; })) return " 다른 앱이 재생 중이거나 소리 상태를 읽지 못함.";
    const bool power = plugged(), lit = (g_display >= 0 || watchDisplay()) && g_display == 1, idle = idleMs() >= 60000;
    return std::string(power ? "" : " 전원이 연결되지 않음.") + (lit ? "" : " 화면이 켜져 있지 않음.") + (idle ? "" : " 1분 안에 입력이 있었음.");
}
// 부탁 문장으로 작업 목록을 만든다(v11 §9). 모델은 gpt-6-luna 하나이고 부탁마다 나누기 1회, 주소 찾기(웹 검색) 1회. 결과는 <out>\plan.tsv 와 모델 답 기록 plan-replies.tsv(저장 위치에만)
// 같은 --out 에 plan.tsv 가 있으면 모델을 부르지 않고 그 기록과 만들 때의 읽는 법 사본(plan-recipes.dat)으로 이어 한다(plan::obtainAt). ready: 시작 확인(--plan-only 는 창을 띄우지 않으므로 늘 됨). 끝 코드 0 이면 됨
// 연결은 앱 코드로만 연다. 작업 목록을 만들 때와 종류를 확인할 때(go.hpp) 같은 것을 쓴다
struct Luna {
    std::optional<chatgpt::WinHttpWeb> web; std::optional<chatgpt::Auth> auth; std::optional<chatgpt::Provider> gpt; plan::Model m;
    const plan::Model* connect() {
        if (gpt) return &m;
        web.emplace(); web->timeoutMs = 120000;
        wchar_t* appdata = nullptr; size_t len = 0; _wdupenv_s(&appdata, &len, L"APPDATA"); const fs::path root = fs::path(appdata ? appdata : L"") / L"Suzune"; free(appdata);
        auth.emplace(*web, root / L"chatgpt.dat"); if (auth->state() != chatgpt::Auth::State::Stored) return nullptr;
        gpt.emplace(*auth, *web, PersonaState(), [] { return std::string("gpt-6-luna"); });
        m.split = [this](const std::string& text) { const ChatResult r = gpt->decide(ask::kNote, "부탁: " + text); return plan::Reply{r.ok, r.text}; };
        m.find = [this](const std::string& s, const std::string& q, const std::string& k) { const ChatResult r = gpt->research(plan::kFindNote, "사이트: " + s + "\n찾을 말: " + (q.empty() ? "-" : q) + "\n종류: " + k); return plan::Reply{r.ok, r.text}; };
        return &m;
    }
};
static int makePlan(Luna& luna, const std::vector<plan::Line>& ls, const std::vector<plan::Place>& ps, const std::vector<sheet::Row>& table, int budget, const std::string& stamp, const fs::path& out, const std::function<std::string()>& ready, std::vector<trial::Job>& rows, std::vector<plan::Made>& made, int& calls) {
    const auto connect = [&] { return static_cast<const plan::Model*>(luna.connect()); };  // 새로 만들 때만 연결을 연다
    const site::Today day = today(); const auto t0 = std::chrono::steady_clock::now();
    const plan::Got g = plan::obtainAt(out, ready, ls, ps, connect, day, budget, stamp, [](const std::string& s) { return hex(chatgpt::sha256(s)); }, calls, &table);
    const double sec = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
    if (!g.ready) { std::printf("시작하지 않았어.%s 모델 호출 0\n", g.why.c_str()); return 3; }
    if (!g.why.empty()) { std::printf("시작하지 않았어: %s. 모델 호출 %d\n", g.why.c_str(), calls); return 2; }
    for (const plan::Made& d : g.made) if (d.made) rows.push_back(d.job);
    std::printf("작업 %zu개 / 부탁 %zu개, 모델 호출 %d%s, 작업 목록 %.1f초\n", rows.size(), g.made.size(), calls, g.resumed ? "(만든 작업 목록을 이어 함)" : "", sec);
    made = g.made; return rows.empty() ? 2 : 0;
}

static int realRun(std::map<std::string, std::string>& args) {
    const std::string rulesFile = args["--rules"], outDir = args["--out"], until = args["--until"], askFile = args["--asks"]; const bool noRules = args.count("--no-rules") != 0;
    std::string bad; std::vector<trial::Job> rows; std::set<std::string> ids; int calls = 0, budget = 0; std::vector<plan::Line> ls; std::vector<plan::Place> ps; std::vector<sheet::Row> table; Luna luna; std::vector<plan::Made> made;
    if (args["--text"].empty()) { rows = trial::jobs(slurp(fs::u8path(args["--list"])), bad); ids = idsOf(rows); if (rows.empty()) { std::printf("목록의 형식이 틀렸어: %s\n", bad.c_str()); return 2; } }
    else { if (outDir.empty() || !readText(args, ls, ps, table, budget)) return 2; ids = idsOf(ls); }
    const bool planOnly = args.count("--plan-only") != 0;  // 작업 목록만 만들고 창을 띄우지 않는다. 같은 --out 으로 --run 하면 호출 0으로 이어 한다
    if (planOnly && args["--text"].empty()) { std::puts("--plan-only 는 --text 와 함께 써."); return 2; }
    // 처음 한 번 묻는 곳은 묻는 곳 목록(--asks)의 허락 칸이 "예"인 사이트만 연다. 없으면 묻는 곳은 하나도 열지 않는다
    const std::set<std::string> allowed = askFile.empty() ? std::set<std::string>{} : trial::allowedSites(slurp(fs::u8path(askFile)), bad);
    if (!askFile.empty() && !bad.empty()) { std::printf("묻는 곳 목록의 형식이 틀렸어: %s\n", bad.c_str()); return 2; }
    std::map<std::string, rules::Rule> rule; if (args["--text"].empty() && !loadRules(rulesFile, noRules, rule, ids)) return 2;  // 표로 하는 길에는 확인이 없어 답 규칙도 없다
    int hh = -1, mm = -1; std::time_t end = 0;
    if (sscanf_s(until.c_str(), "%d:%d", &hh, &mm) == 2 && hh >= 0 && hh < 24 && mm >= 0 && mm < 60) { const std::time_t n = std::time(nullptr); std::tm l{}; localtime_s(&l, &n); l.tm_hour = hh; l.tm_min = mm; l.tm_sec = 0; end = std::mktime(&l); if (end <= n) end += 86400; if (end - n > 3 * 3600) end = 0; }
    if ((!end && !planOnly) || outDir.empty()) { std::puts("--until(3시간 안), --out 을 확인해."); return 2; }
    if (!args["--text"].empty()) {  // 모델 호출은 시작 확인 뒤, 창을 띄우기 전에 끝낸다
        std::error_code ec0; fs::create_directories(fs::u8path(outDir), ec0);
        const std::string stamp = hex(chatgpt::sha256(slurp(fs::u8path(args["--text"])))) + "/" + hex(chatgpt::sha256(args["--sites"].empty() ? std::string() : slurp(fs::u8path(args["--sites"])))) + "/" + hex(chatgpt::sha256(slurp(fs::u8path(args["--table"]))));
        const auto ready = planOnly ? std::function<std::string()>([] { return std::string(); }) : std::function<std::string()>(pcReady);
        if (const int c = makePlan(luna, ls, ps, table, budget, stamp, fs::u8path(outDir), ready, rows, made, calls)) return c;
        if (planOnly) return 0;
        if (!luna.connect()) { std::puts("시작하지 않았어: ChatGPT 연결이 없음(고른 것의 종류를 확인할 때 써)."); return 2; }
        luna.web->timeoutMs = 30000;  // 창을 띄운 뒤에는 오래 기다리지 않는다. 답이 없으면 그 부탁은 "여기까지"
    }
    const fs::path out = fs::u8path(outDir); std::error_code ec; fs::create_directories(out / "pages", ec); g_muteNote = out / "muted-by-check.txt";
    if (const std::string why = pcReady(); !why.empty()) { std::printf("시작하지 않았어.%s\n", why.c_str()); return 3; }  // 작업 목록을 만드는 동안 바뀌었을 수 있어 다시 본다
    syswin::WinDevices dev; const int muted = dev.muted();
    SetConsoleCtrlHandler(onCtrl, TRUE);
    if (!muted) { if (!(std::ofstream(g_muteNote) << "1" << std::flush)) return 3; g_unmute = true; dev.setMuted(true); if (dev.muted() != 1) { std::puts("음소거하지 못해. 시작하지 않았어."); restoreMute(); return 3; } }
    struct Unmute { ~Unmute() { restoreMute(); } } unmute;
    guard::InputWatch watch; if (!watch.ok()) { std::puts("입력을 지켜볼 수 없어. 시작하지 않았어."); return 3; }
    SetConsoleCtrlHandler(onClose, TRUE); g_windows.note = out / "minimized.txt"; if (fs::exists(g_windows.note, ec)) { std::puts("되돌리지 못한 창이 있어. --restore 를 먼저 해."); return 3; }
    if (!g_windows.minimize([](HWND) { return false; })) { std::puts("창을 내려 두지 못해. 시작하지 않았어."); return 3; }
    struct Up { ~Up() { g_windows.restore(); } } up; std::printf("내려 둔 창 %zu개, 내려가지 않은 창 %d개\n", g_windows.count(), g_windows.failed);
    site::Book book(out / "recipes.dat"); if (!book.load()) { std::puts("읽는 법 파일을 풀지 못해. 시작하지 않았어."); return 3; }
    const bool fresh = !fs::exists(out / "result.tsv", ec); std::ofstream res(out / "result.tsv", std::ios::binary | std::ios::app);
    if (fresh) res << "번호\t브라우저\t시작\t사이트\t겹\t2겹 못 씀\t물은 수\t물은 차례\t답\t맞은 조건\t규칙에 맞은 후보\t호출\t칸\tms\t확인 기다림 ms\t열기만\t저장\t이은 일\t고른 칸\t끝 확인\t실패\t한 말\t알림\n";
    const std::set<std::string> past = [&] { std::set<std::string> o; std::stringstream ss(slurp(out / "result.tsv")); std::string l; std::getline(ss, l); while (std::getline(ss, l)) o.insert(l.substr(0, l.find('\t'))); return o; }();
    const site::Today day = today(); go::Tally tally(out / "kind-replies.tsv", made, budget); Desk desk; std::string halted; int no = 0, many = 0; bool leftover = false;
    for (const trial::Job& j : rows) {
        if (past.count(j.id)) continue;  // 한 부탁은 다시 하지 않는다
        auto broken = [&]() -> std::string { return g_stop ? "중단 요청" : watch.tripped() ? watch.why() : !plugged() ? "전원 연결이 끊김" : g_display == 0 ? "화면이 꺼짐" : dev.muted() != 1 ? "음소거가 풀림" : std::string(); };
        halted = broken(); if (halted.empty() && std::time(nullptr) + 200 > end) halted = "허락된 시간이 끝남"; if (!halted.empty()) break;
        const std::wstring exe = browserExe(j.browser); if (exe.empty()) { halted = j.browser + " 없음"; break; }
        desk.front(); Browser b(exe, 500 + ++no); struct Uncut { guard::InputWatch& w; ~Uncut() { w.cut({}); } } uncut{watch}; watch.cut([&b] { killWindows(b); });
        site::WinTab t; t.openWith = [&](const std::string& u) { return !watch.tripped() && dev.muted() == 1 && b.open(u); }; t.halt = [&] { return watch.tripped() || g_stop; }; t.mine = [&](HWND h) { DWORD pid = 0; GetWindowThreadProcessId(h, &pid); return b.mine(pid); };
        web::RobotsBoth judge{web::Policy()}; site::Gate& gate = judge.gate; gate.agreed = allowed; gate.inner = site::innerHost;  // 부탁마다 새로: 받지 못함은 물론 받은 글도 다음 부탁에 넘기지 않는다
        int page = 0; auto keep = [&](const site::Page& p) {  // 화면은 저장 위치에만 둔다(규칙 9)
            std::ofstream f(out / "pages" / fs::u8path(j.id + "-" + std::to_string(++page) + ".txt"), std::ios::binary); f << p.url << '\n' << p.title << "\n[요소]\n";
            for (size_t i = 0; i < p.nodes.size(); ++i) { const site::Node& x = p.nodes[i]; f << i << '\t' << x.parent << '\t' << static_cast<int>(x.kind) << '\t' << x.role << '\t' << site::clean(x.name) << '\t' << site::clean(x.url.empty() ? x.value : x.url) << '\t' << x.enabled << x.on << x.shown << x.click << '\t' << x.y << '\n'; }
        };
        const auto a = rule.find(j.id); const std::time_t began = std::time(nullptr);
        trial::Row r = !table.empty() ? go::one(t, gate, j, table, day, keep, [&](const std::string& note, const std::string& input) { if (watch.tripped() || g_stop || !tally.take(j.id, input)) return plan::Reply{}; ++calls; const ChatResult c = luna.gpt->decide(note, input); const plan::Reply x{c.ok, c.text}; tally.reply(j.id, x); return x; }) : trial::one(t, gate, j, book, a == rule.end() ? nullptr : &a->second, day, keep); many += r.fitting.size() > 1;
        if (watch.tripped()) { r.fail = "시험 조건이 깨짐"; r.said = watch.why(); }
        res << j.id << '\t' << j.browser << '\t' << began << '\t' << (r.site.empty() ? "-" : r.site) << '\t' << r.layer << '\t' << (r.miss2.empty() ? "-" : r.miss2) << '\t' << r.asked << '\t' << trial::cols(r) << '\t' << r.calls << '\t' << r.cells << '\t' << r.ms << '\t' << r.waitMs << '\t' << yes(r.opened) << '\t' << yes(r.saved) << '\t' << r.did << '\t' << r.picked << '\t' << r.done << '\t' << (r.fail.empty() ? "-" : r.fail) << '\t' << (r.said.empty() ? "-" : r.said) << '\t' << (r.note.empty() ? "-" : r.note) << '\n' << std::flush;
        std::printf("%s 겹 %d, 물음 %d, 칸 %d, %lldms%s%s%s%s\n", j.id.c_str(), r.layer, r.asked, r.cells, r.ms, r.fail.empty() ? "" : ", ", r.fail.c_str(), r.note.empty() ? "" : ", ", r.note.c_str()); std::fflush(stdout);
        watch.cut({}); if (!b.close()) leftover = true;
        if (halted = broken(); !halted.empty()) break;
    }
    const guard::InputRule in = watch.seen(); std::printf("도중의 입력: 실제 장치 %d, 장치 없음 %d, 모름 %d\n", in.device, in.none, in.unknown);
    std::printf("규칙이 둘 이상 후보에 맞은 부탁 %d개(묻는 차례의 첫째에 맞아)\n", many); std::printf("이번에 %d개%s%s, 이번 모델 호출 %d, 모두 %d\n", no, halted.empty() ? "" : ", 멈춤: ", halted.c_str(), calls, tally.used()); if (leftover) std::puts("지우지 못한 임시 프로필이 있어: %TEMP%\\suzune-yt-check-*");
    return 0;
}

int main(int argc, char** argv) {
    SetConsoleOutputCP(CP_UTF8); if (FAILED(CoInitializeEx(nullptr, COINIT_MULTITHREADED))) return 2;
    std::map<std::string, std::string> a; for (int i = 1; i < argc; ++i) { const std::string s = argv[i]; const size_t e = s.find('='); a[s.substr(0, e)] = e == std::string::npos ? "" : s.substr(e + 1); }
    if (a.count("--restore") && !a["--out"].empty()) { g_windows.note = fs::u8path(a["--out"]) / "minimized.txt"; if (g_windows.load()) { g_windows.restore(); std::puts("내려 둔 창을 되돌렸어."); }
        g_muteNote = fs::u8path(a["--out"]) / "muted-by-check.txt"; std::error_code ec; if (!fs::exists(g_muteNote, ec)) { std::puts("되돌릴 것이 없어."); return 0; } g_unmute = true; restoreMute(); return 0; }
    if (a.count("--check")) {  // 창, 네트워크, 모델 호출 없이 목록과 답 규칙 파일의 꼴만 본다
        if (!a["--text"].empty()) { std::vector<plan::Line> ls; std::vector<plan::Place> ps; std::vector<sheet::Row> table; int budget = 0; return readText(a, ls, ps, table, budget) ? 0 : 1; }
        std::string bad, bad3; const auto r = trial::jobs(slurp(fs::u8path(a["--list"])), bad);
        const auto k = a["--asks"].empty() ? std::set<std::string>{} : trial::allowedSites(slurp(fs::u8path(a["--asks"])), bad3);
        std::printf("부탁 %zu개%s%s, 허락한 묻는 곳 %zu곳%s%s\n", r.size(), bad.empty() ? "" : ", 틀린 줄: ", bad.c_str(), k.size(), bad3.empty() ? "" : ", 틀린 줄: ", bad3.c_str());
        std::map<std::string, rules::Rule> rule; const bool ok = loadRules(a["--rules"], a.count("--no-rules") != 0, rule, idsOf(r));
        return r.empty() || !ok || !bad3.empty() ? 1 : 0;
    }
    if (a.count("--run")) return realRun(a);
    std::puts("쓰는 법: tools/anysite/README.md"); return 2;
}
#pragma warning(pop)
