// 어느 사이트든 다루기 시제품을 실제 브라우저로 재는 개발용 도구(Issue #144 순서 0). 제품에 들어가지 않고 머지하지 않는다. 쓰는 법과 안전: tools/anysite/README.md
// shortcut: 임시 프로필 브라우저, 음소거, 화면·전원 확인은 유튜브 시험 도구의 파일을 통째로 가져와 쓴다. 머지할 코드가 되면 공통 파일로 뗀다.
#define main youtubeCheckMain
#pragma warning(push)
#pragma warning(disable : 4505)  // 여기서 쓰지 않는 유튜브 도구의 함수
#include "../youtube-check/main.cpp"
#undef main
#include "selftest.hpp"
#include "guard.hpp"

static guard::Windows g_windows;
static BOOL WINAPI onClose(DWORD e) { if (e != CTRL_C_EVENT && e != CTRL_BREAK_EVENT) g_windows.restore(); return FALSE; }  // 도구의 창을 닫아도 되돌린다
static void killWindows(const Browser& b) {  // 시험이 띄운 브라우저를 바로 끝낸다. 남은 프로세스와 프로필은 close 가 치운다
    for (HWND h : b.windows()) { DWORD pid = 0; GetWindowThreadProcessId(h, &pid); if (HANDLE p = OpenProcess(PROCESS_TERMINATE, FALSE, pid)) { TerminateProcess(p, 1); CloseHandle(p); } }
}

// CI 에서만: 입력이 생기면 얼마나 빨리 멈추는지, 창을 내려 두고 되돌리는지
static void tap() { INPUT k[2]{}; k[0].type = k[1].type = INPUT_KEYBOARD; k[0].ki.wVk = k[1].ki.wVk = 'A'; k[1].ki.dwFlags = KEYEVENTF_KEYUP; SendInput(2, k, sizeof k[0]); }
static int guardTest() {
    int bad = 0; auto check = [&](bool ok, const std::string& what) { bad += !ok; std::printf("[감시] %s: %s\n", ok ? "통과" : "실패", what.c_str()); std::fflush(stdout); };
    { guard::InputWatch w; Sleep(500); tap(); Sleep(400); const bool one = w.tripped(); const guard::InputRule r = w.seen(); Sleep(1600); tap(); Sleep(400); check(w.ok() && !one && r.none >= 1 && w.tripped(), "장치 없는 입력은 한 번 적고, 2초 뒤 또 오면 멈춤 (처음 " + std::to_string(r.none) + "개, " + w.why() + ")"); }
    { guard::InputWatch w; tap(); Sleep(6000); tap(); Sleep(400); check(!w.tripped(), "6초 뒤의 것은 따로 센다 " + w.why()); }
    for (const std::string name : {"chrome", "edge"}) for (const int gap : {30, 120}) {  // 실제 사람처럼 이어서 치는 동안 몇 글자가 사이트에 닿는가. CI 에는 장치가 없어 만든 입력을 장치로 본다
        const std::wstring exe = browserExe(name); if (exe.empty()) continue;
        std::atomic<int> got{0}; site::Local shop; shop.start([&](const std::string& p, const std::string&) { site::Local::Reply r; if (p.rfind("/key", 0) == 0) ++got; else r.body = "<!doctype html><title>t</title><input id=q autofocus><script>q.focus();q.oninput=()=>fetch('/key')</script>"; return r; });
        Browser b(exe, 900 + gap + (name == "edge")); site::WinTab tab; tab.openWith = [&](const std::string& u) { return b.open(u); }; site::Page p; const bool opened = tab.open("http://127.0.0.1:" + std::to_string(shop.port) + "/"); bool typed = false;
        for (int i = 0; opened && !typed && i < 20; ++i) { Sleep(300); if (tab.read(p) != site::See::Ok) continue; for (size_t k = 0; k < p.nodes.size() && !typed; ++k) if (p.nodes[k].kind == site::Kind::Edit) typed = tab.write(k, "x"); }  // 실제 시험처럼 칸에 쓰면 브라우저가 앞으로 나오고 초점이 그 칸에 남는다
        Sleep(700); got = 0; tap(); Sleep(700); const int before = got;  // 감시 전 한 글자: 글자가 정말 닿는 자리인지
        guard::InputWatch w(true); w.cut([&b] { killWindows(b); }); const auto t0 = Clock::now(); long long gone = -1; int sent = 0;
        for (int i = 0; i < 40; ++i) { if (gone < 0 || i < 3) { tap(); ++sent; } const long long until = GetTickCount64() + gap; while (static_cast<long long>(GetTickCount64()) < until) { if (gone < 0 && b.windows().empty()) gone = since(t0); Sleep(2); } }
        Sleep(500); const int after = got - before; w.cut({});
        check(before == 1 && w.tripped() && gone >= 0 && gone < 1000, name + ", 글쇠 사이 " + std::to_string(gap) + "ms: 첫 글쇠부터 창이 없어질 때까지 " + std::to_string(gone) + "ms, 그동안 친 것 " + std::to_string(sent) + ", 사이트에 닿은 글자 " + std::to_string(after) + " (감시 전 확인 " + std::to_string(before) + ")");
        check(b.close(), name + " 프로세스와 프로필이 남지 않음");
    }
    const std::wstring exe = browserExe("edge"); if (!exe.empty()) {
        Browser a(exe, 980), c(exe, 981); a.open("about:blank"); Sleep(4000); c.open("about:blank"); Sleep(4000); Desk desk; auto main = [](const Browser& b) { for (HWND h : b.windows()) if (!(GetWindowLongW(h, GWL_STYLE) & WS_POPUP)) return h; return HWND(nullptr); };
        const HWND x = main(a), y = main(c); ShowWindow(y, SW_MAXIMIZE); Sleep(500); RECT r0{}, r1{}; GetWindowRect(x, &r0); auto above = [&] { for (HWND h = GetTopWindow(nullptr); h; h = GetWindow(h, GW_HWNDNEXT)) if (h == x || h == y) return h; return HWND(nullptr); }; const HWND top = above();
        guard::Windows g; g.note = fs::temp_directory_path() / "anysite-min.txt"; const HWND d = FindWindowW(L"SuzuneYtDesk", nullptr); const bool ok = g.minimize([&](HWND h) { return h == d; });
        check(ok && IsIconic(x) && IsIconic(y) && !IsIconic(d) && fs::exists(g.note), "덮을 수 있는 창을 내림 (" + std::to_string(g.count()) + "개, 안 내려간 것 " + std::to_string(g.failed) + ")");
        guard::Windows other; other.note = g.note; check(other.load() && other.count() == g.count(), "갑자기 끝나도 되돌릴 기록이 남음");
        g.restore(); Sleep(500); GetWindowRect(x, &r1); check(!IsIconic(x) && !IsIconic(y) && IsZoomed(y) && EqualRect(&r0, &r1) && above() == top && !fs::exists(g.note), "자리, 크기, 앞뒤 차례 그대로 되돌림"); a.close(); c.close();
    }
    return bad;
}

static int selfTest() {
    int bad = 0, ran = 0;
    for (const std::string name : {"chrome", "edge"}) {
        const std::wstring exe = browserExe(name); if (exe.empty()) { std::printf("[%s] 실패: 브라우저가 없어\n", name.c_str()); ++bad; continue; }
        Browser b(exe, 10 * ++ran), w(exe, 10 * ran + 1); Desk desk;
        bad += selftest::run(name, [&](const std::string& u) { return b.open(u); }, [&](const std::string& u) { return w.open(u); }, [&] { const HWND h = FindWindowW(L"SuzuneYtDesk", nullptr); if (!desk.front()) { ShowWindow(h, SW_MINIMIZE); ShowWindow(h, SW_RESTORE); desk.front(); } return h; });
        if (!b.close() || !w.close()) { std::printf("[%s] 실패: 임시 프로필이나 프로세스가 남았어\n", name.c_str()); ++bad; }
    }
    bad += guardTest();
    std::printf("실패 %d\n", bad); return bad ? 1 : 0;
}

// 부탁 하나: 번호, 브라우저, 사이트 이름, 공식 주소, 부탁, 누르기 사이 초, 허락(예/-), 답("모델"이나 정해 둔 답을 " / "로), 끝난 주소에 있어야 할 말, 끝난 제목·답에 있어야 할 말. 말은 "a|b&c"
struct Job { std::string id, browser, name, url, ask; int gap = 1; bool agreed = false; std::vector<std::string> plan; std::string urlHas, textHas; };
static std::vector<Job> jobs(const std::string& tsv, std::string& bad) {
    std::vector<Job> o; std::stringstream ss(tsv);
    for (std::string l; std::getline(ss, l);) {
        if (yt::clean(l).empty() || l[0] == '#') continue;
        const auto f = split(l, "\t"); Job j;
        if (f.size() != 10 || (f[1] != "chrome" && f[1] != "edge") || !site::parse(f[3]).ok || f[4].empty() || f[5].empty() || f[5].size() > 2 || f[5].find_first_not_of("0123456789") != std::string::npos || f[7].empty() || f[8].empty() || f[9].empty()) { bad = l; return {}; }
        j.id = f[0]; j.browser = f[1]; j.name = f[2]; j.url = f[3]; j.ask = f[4]; j.gap = (std::max)(1, std::atoi(f[5].c_str())); j.agreed = f[6] == "예"; if (f[7] != "모델") j.plan = split(f[7], " / "); j.urlHas = f[8]; j.textHas = f[9]; o.push_back(j);
    }
    return o;
}
static bool holds(const std::string& text, const std::string& want) { if (want == "-") return true; for (const auto& g : split(want, "&")) if (!any(text, g)) return false; return true; }
static std::string kindOf(const std::string& fail) {  // 실패 종류(준비 4/4 §1). "모델이 잘못 고름"과 "줄이다 빠짐"은 저장한 화면을 보고 사람이 가른다
    for (const char* k : {"읽지 못함", "모델이 꼴을 어김", "눌렀는데 안 바뀜", "안전 규칙이 막음", "승인 필요", "사이트가 막음", "한도", "호출 모자람", "시험 조건이 깨짐"}) if (fail == k) return k;
    if (fail.rfind("가지 않는", 0) == 0 || fail.rfind("열기만", 0) == 0 || fail.rfind("먼저 물어야", 0) == 0) return "안전 규칙이 막음";
    if (fail == "확인하지 못함" || fail == "재생 중이 아님" || fail == "고른 줄이 화면에 없음" || fail.rfind("아직 아무것도", 0) == 0 || fail.rfind("화면을 다시", 0) == 0) return "확인하지 못함";
    return fail == "하지 못함" ? "눌렀는데 안 바뀜" : "그 밖";
}
static std::string soundDevice() {  // 기본 소리 장치가 바뀌었는지만 본다. 번호는 적지 않는다
    ComPtr<IMMDeviceEnumerator> en; ComPtr<IMMDevice> d; LPWSTR id = nullptr; std::string s;
    if (SUCCEEDED(CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL, IID_PPV_ARGS(&en))) && SUCCEEDED(en->GetDefaultAudioEndpoint(eRender, eConsole, &d)) && SUCCEEDED(d->GetId(&id))) { s = pcwin::utf8(id); CoTaskMemFree(id); }
    return s;
}
struct Traced : site::WinTab { std::ofstream* log = nullptr; std::string id; std::string playing() override { const std::string s = WinTab::playing(); if (log) *log << id << '\t' << ms() << '\t' << (s.empty() ? "-" : "재생") << '\n' << std::flush; return s; } };
static const char* yes(bool b) { return b ? "예" : "-"; }

static int realRun(const std::string& listFile, const std::string& outDir, const std::string& until, int budget) {
    std::string bad; const std::vector<Job> rows = jobs(slurp(fs::u8path(listFile)), bad);
    if (rows.empty()) { std::printf("목록의 형식이 틀렸어: %s\n", bad.c_str()); return 2; }
    const bool asks = std::any_of(rows.begin(), rows.end(), [](const Job& j) { return j.plan.empty(); });
    int hh = -1, mm = -1; std::time_t end = 0;
    if (sscanf_s(until.c_str(), "%d:%d", &hh, &mm) == 2 && hh >= 0 && hh < 24 && mm >= 0 && mm < 60) { const std::time_t n = std::time(nullptr); std::tm l{}; localtime_s(&l, &n); l.tm_hour = hh; l.tm_min = mm; l.tm_sec = 0; end = std::mktime(&l); if (end <= n) end += 86400; if (end - n > 3 * 3600) end = 0; }
    if (!end || outDir.empty() || budget < 0 || budget > 120 || (asks && !budget)) { std::puts("--until(3시간 안), --out, --budget(0~120)을 확인해."); return 2; }
    const fs::path out = fs::u8path(outDir); std::error_code ec; fs::create_directories(out / "pages", ec); g_muteNote = out / "muted-by-check.txt";
    chatgpt::WinHttpWeb web; web.timeoutMs = 20000; wchar_t* appdata = nullptr; size_t len = 0; _wdupenv_s(&appdata, &len, L"APPDATA");
    chatgpt::Auth auth(web, fs::path(appdata ? appdata : L"") / L"Suzune" / L"chatgpt.dat"); free(appdata);
    syswin::WinDevices dev; const int muted = dev.muted(); std::vector<smtc::Session> now; const bool media = smtc::sessions(now);
    if (asks && auth.state() != chatgpt::Auth::State::Stored) { std::puts("ChatGPT 연결이 없어. 시작하지 않았어."); return 3; }
    if (!media || muted < 0 || std::any_of(now.begin(), now.end(), [](const smtc::Session& s) { return s.playing; })) { std::puts("다른 앱이 재생 중이거나 소리 상태를 읽지 못해. 시작하지 않았어."); return 3; }
    const bool power = plugged(), lit = watchDisplay() && g_display == 1, idle = idleMs() >= 60000;
    if (!power || !lit || !idle) { std::printf("시작하지 않았어.%s%s%s\n", power ? "" : " 전원이 연결되지 않음.", lit ? "" : " 화면이 켜져 있지 않음.", idle ? "" : " 1분 안에 입력이 있었음."); return 3; }
    SetConsoleCtrlHandler(onCtrl, TRUE);
    if (!muted) { if (!(std::ofstream(g_muteNote) << "1" << std::flush)) return 3; g_unmute = true; dev.setMuted(true); if (dev.muted() != 1) { std::puts("음소거하지 못해. 시작하지 않았어."); restoreMute(); return 3; } }
    struct Unmute { ~Unmute() { restoreMute(); } } unmute;
    guard::InputWatch watch; if (!watch.ok()) { std::puts("입력을 지켜볼 수 없어. 시작하지 않았어."); return 3; }
    SetConsoleCtrlHandler(onClose, TRUE); g_windows.note = out / "minimized.txt"; if (fs::exists(g_windows.note, ec)) { std::puts("되돌리지 못한 창이 있어. --restore 를 먼저 해."); return 3; }
    if (!g_windows.minimize([](HWND) { return false; }) ) { std::puts("창을 내려 두지 못해. 시작하지 않았어."); return 3; }
    struct Up { ~Up() { g_windows.restore(); } } up; std::printf("내려 둔 창 %zu개, 내려가지 않은 창 %d개\n", g_windows.count(), g_windows.failed);
    const int spent = std::atoi(slurp(out / "calls.txt").c_str()); auto used = [&] { return spent + static_cast<int>(chatgpt::requestCounter().load()); };
    const bool fresh = !fs::exists(out / "result.tsv", ec); std::ofstream res(out / "result.tsv", std::ios::binary | std::ios::app), steps(out / "steps.tsv", std::ios::binary | std::ios::app), plays(out / "playing.tsv", std::ios::binary | std::ios::app);
    if (fresh) { res << "번호\t브라우저\t시작\t판정\t앱의 결과\t실패 종류\t이유\t걸음\t호출\tms\t주소 찾기\t소리 신호\t화면\t새 프로필\n"; steps << "번호\t걸음\t시각\t읽기 ms\t모델 ms\t누르기 ms\t기다림 ms\t요소\t종류별\t숨음\t광고\t공지\t되풀이\t누를 것\t읽을 줄\t정답이 있었나\t답\t답의 번호\t보낸 글자\t누른 것\t안전\t두 번째 방법\t그대로 있었나\t주소 바뀜\t제목 바뀜\t요소 바뀜\t상태 바뀜\t결과\t맨 앞\t가려짐\t화면 켜짐\t소리 장치 바뀜\t음소거\t누르기 전 앞\t누른 뒤 앞\t누른 뒤 입력\t그사이 입력\n"; }
    const std::set<std::string> past = [&] { std::set<std::string> o; std::stringstream ss(slurp(out / "result.tsv")); std::string l; std::getline(ss, l); while (std::getline(ss, l)) o.insert(l.substr(0, l.find('\t'))); return o; }();
    const std::string sound0 = soundDevice(); Desk desk; std::string halted; int no = 0; bool leftover = false;
    for (const Job& j : rows) {
        if (past.count(j.id)) continue;  // 한 부탁은 다시 하지 않는다
        auto broken = [&]() -> std::string { return g_stop ? "중단 요청" : watch.tripped() ? watch.why() : !plugged() ? "전원 연결이 끊김" : g_display == 0 ? "화면이 꺼짐" : dev.muted() != 1 ? "음소거가 풀림" : std::string(); };
        halted = broken(); if (halted.empty() && std::time(nullptr) + 200 > end) halted = "허락된 시간이 끝남"; if (halted.empty() && j.plan.empty() && !site::roomFor(used(), budget)) halted = "호출 모자람"; if (!halted.empty()) break;
        const std::wstring exe = browserExe(j.browser); if (exe.empty()) { halted = j.browser + " 없음"; break; }
        chatgpt::Provider gpt(auth, web, PersonaState(), [] { return std::string("gpt-6-luna"); }); const int before = used(); auto count = [&] { std::ofstream(out / "calls.txt", std::ios::trunc) << used(); };
        std::string start = j.url, found = "-";
        if (j.plan.empty()) {
            const ChatResult r = gpt.research("웹 검색으로 사용자가 말한 사이트의 공식 첫 화면 주소를 찾아, https:// 로 시작하는 주소 하나만 답한다.", j.name); count();
            static const std::regex link("https?://[^\\s)\\]\">]+"); std::smatch m; const bool got = r.ok && std::regex_search(r.text, m, link); start = got ? m.str() : "";
            found = !got ? "못 찾음" : site::siteOf(site::parse(start).host) == site::siteOf(site::parse(j.url).host) ? "같음" : "다름";
        }
        desk.front(); Browser b(exe, 500 + ++no); struct Uncut { guard::InputWatch& w; ~Uncut() { w.cut({}); } } uncut{watch}; watch.cut([&b] { killWindows(b); }); Traced t; t.log = &plays; t.id = j.id; t.openWith = [&](const std::string& u) { return !watch.tripped() && dev.muted() == 1 && b.open(u); }; t.halt = [&] { return watch.tripped() || g_stop; }; t.mine = [&](HWND h) { DWORD pid = 0; GetWindowThreadProcessId(h, &pid); return b.mine(pid); };
        site::Gate gate; gate.inner = site::innerHost; gate.robotsOf = [](const site::Url& u) { return site::fetchRobots(u, site::innerHost); }; if (j.agreed) gate.agreed.insert(site::siteOf(site::parse(j.url).host));
        size_t at = 0; DWORD tick = 0; int page = 0; std::string kinds = "-";
        auto save = [&](const site::Page& p, const std::string& sent, const std::string& got) {
            std::ofstream f(out / "pages" / fs::u8path(j.id + "-" + std::to_string(++page) + ".txt"), std::ios::binary); f << p.url << '\n' << p.title << "\n[보낸 글]\n" << sent << "\n[답]\n" << got << "\n[요소]\n"; std::map<int, int> n;
            for (size_t i = 0; i < p.nodes.size(); ++i) { const site::Node& x = p.nodes[i]; ++n[static_cast<int>(x.kind)]; f << i << '\t' << x.parent << '\t' << static_cast<int>(x.kind) << '\t' << x.role << '\t' << site::clean(x.name) << '\t' << site::clean(x.url.empty() ? x.value : x.url) << '\t' << x.enabled << x.on << x.shown << x.click << '\t' << x.y << '\n'; }
            kinds.clear(); for (const auto& k : n) kinds += std::to_string(k.first) + ":" + std::to_string(k.second) + " ";
        };
        site::Runner run(t, gate, [&](const std::string& in, std::string& got) { if (!j.plan.empty()) { got = site::fill(j.plan[(std::min)(at++, j.plan.size() - 1)], in); return true; } const ChatResult r = gpt.decide(site::instruction(), in); count(); got = r.text; return r.ok; });
        run.keep = save; run.room = [&] { return !j.plan.empty() || used() < budget; }; run.stop = broken; run.gapMs = j.gap * 1000;
        run.log = [&](const site::Step& s) {
            LASTINPUTINFO l{sizeof l, 0}; GetLastInputInfo(&l); const auto& a = t.last; auto act = [&](bool v) { return a.done ? yes(v) : "x"; };
            steps << j.id << '\t' << s.no << '\t' << std::time(nullptr) << '\t' << s.readMs << '\t' << s.modelMs << '\t' << s.actMs << '\t' << s.waitMs << '\t' << s.seen << '\t' << kinds << '\t' << s.hidden << '\t' << s.ads << '\t' << s.notices << '\t' << s.repeats << '\t' << s.press << '\t' << s.lines << "\t?\t" << s.answer << '\t' << s.at + 1 << '\t' << s.sent << '\t' << s.kind << '\t' << s.safe << '\t' << yes(s.again) << '\t' << act(a.same) << '\t'
                << yes(s.change.url) << '\t' << yes(s.change.title) << '\t' << yes(s.change.nodes) << '\t' << yes(s.change.state) << '\t' << s.result << '\t' << yes(GetForegroundWindow() == t.window()) << '\t' << yes(t.window() && pcwin::buried(t.window())) << '\t' << yes(g_display == 1) << '\t' << yes(soundDevice() != sound0) << '\t' << yes(dev.muted() == 1) << '\t' << act(a.frontBefore) << '\t' << act(a.frontAfter) << '\t' << act(a.input) << '\t' << (tick ? yes(l.dwTime != tick) : "x") << '\n' << std::flush;
            tick = l.dwTime; t.last = {};
        };
        const std::time_t began = std::time(nullptr); site::Result r; if (start.empty() || found == "다름") { r.fail = "주소를 찾지 못함"; } else r = run.run(j.ask, start);
        if (watch.tripped()) { r.ok = false; r.fail = "시험 조건이 깨짐"; r.say = watch.why(); }
        std::string u; site::Page p; if (t.where(u) == site::See::Ok && gate.see(u).place == site::Place::Normal && t.read(p) == site::See::Ok) save(p, "(끝난 뒤)", r.say);
        const bool play = j.ask.find("틀어") != std::string::npos; int loud = 0; if (r.ok && play) for (int i = 0; i < 6 && !watch.tripped(); ++i) { loud += b.sound() > 0.0001f; nap(300); }
        const bool good = r.ok && holds(u, j.urlHas) && holds(p.title + "\n" + r.say, j.textHas) && (!play || loud >= 2);
        res << j.id << '\t' << j.browser << '\t' << began << '\t' << site::verdict(good, r.fail) << '\t' << (r.ok ? "됐다고 함" : "안 됐다고 함") << '\t' << (good ? "-" : r.ok ? "사람이 볼 것" : kindOf(r.fail)) << '\t' << (r.fail.empty() ? "-" : r.fail) << '\t' << r.steps << '\t' << used() - before << '\t' << r.ms << '\t' << found << '\t' << (play ? yes(loud >= 2) : "x") << '\t' << GetSystemMetrics(SM_CXSCREEN) << "x" << GetSystemMetrics(SM_CYSCREEN) << "@" << GetDpiForSystem() << "\t예\n" << std::flush;
        std::printf("%s %s (%s) 걸음 %d, 호출 %d, %lldms\n", j.id.c_str(), site::verdict(good, r.fail).c_str(), r.ok ? "됐다고 함" : kindOf(r.fail).c_str(), r.steps, used() - before, r.ms); std::fflush(stdout);
        watch.cut({}); if (!b.close()) leftover = true;
        if (halted = broken(); !halted.empty()) break;
    }
    const guard::InputRule in = watch.seen(); std::printf("도중의 입력: 실제 장치 %d, 장치 없음 %d, 모름 %d\n", in.device, in.none, in.unknown);
    std::printf("이번에 %d개%s%s, 누적 호출 %d\n", no, halted.empty() ? "" : ", 멈춤: ", halted.c_str(), used()); if (leftover) std::puts("지우지 못한 임시 프로필이 있어: %TEMP%\\suzune-yt-check-*");
    return 0;
}

int main(int argc, char** argv) {
    SetConsoleOutputCP(CP_UTF8); if (FAILED(CoInitializeEx(nullptr, COINIT_MULTITHREADED))) return 2;
    std::map<std::string, std::string> a; for (int i = 1; i < argc; ++i) { const std::string s = argv[i]; const size_t e = s.find('='); a[s.substr(0, e)] = e == std::string::npos ? "" : s.substr(e + 1); }
    if (a.count("--selftest")) return selfTest();
    if (a.count("--watch")) {  // 창 없이 입력을 알아보는지만 본다. 수만 센다
        guard::InputWatch w; Sleep(static_cast<DWORD>((std::min)(60, (std::max)(1, std::atoi(a["--watch"].c_str())))) * 1000); const guard::InputRule r = w.seen();
        std::printf("감시 %s, 실제 장치 %d, 장치 없음 %d, 모름 %d, 멈춤: %s\n", w.ok() ? "됨" : "안 됨", r.device, r.none, r.unknown, w.tripped() ? w.why().c_str() : "-"); return w.ok() ? 0 : 1;
    }
    if (a.count("--restore") && !a["--out"].empty()) { g_windows.note = fs::u8path(a["--out"]) / "minimized.txt"; if (g_windows.load()) { g_windows.restore(); std::puts("내려 둔 창을 되돌렸어."); }
        g_muteNote = fs::u8path(a["--out"]) / "muted-by-check.txt"; std::error_code ec; if (!fs::exists(g_muteNote, ec)) { std::puts("되돌릴 것이 없어."); return 0; } g_unmute = true; restoreMute(); return 0; }
    if (a.count("--check")) {  // 창, 네트워크, 모델 호출 없이 목록의 꼴만 본다
        std::string bad; const auto r = jobs(slurp(fs::u8path(a["--list"])), bad); std::printf("부탁 %zu개%s%s\n", r.size(), bad.empty() ? "" : ", 틀린 줄: ", bad.c_str()); return r.empty() ? 1 : 0;
    }
    if (a.count("--run")) return realRun(a["--list"], a["--out"], a["--until"], std::atoi(a["--budget"].c_str()));
    std::puts("쓰는 법: tools/anysite/README.md"); return 2;
}
#pragma warning(pop)
