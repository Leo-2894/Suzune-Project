// 어느 사이트든 다루기 시제품을 실제 브라우저로 재는 개발용 도구(Issue #144 순서 0). 제품에 들어가지 않고 머지하지 않는다. 쓰는 법과 안전: tools/anysite/README.md
// shortcut: 임시 프로필 브라우저, 음소거, 화면·전원 확인은 유튜브 시험 도구의 파일을 통째로 가져와 쓴다. 머지할 코드가 되면 공통 파일로 뗀다.
#define main youtubeCheckMain
#pragma warning(push)
#pragma warning(disable : 4505)  // 여기서 쓰지 않는 유튜브 도구의 함수
#include "../youtube-check/main.cpp"
#undef main
#include "selftest.hpp"

static int selfTest() {
    int bad = 0, ran = 0;
    for (const std::string name : {"chrome", "edge"}) {
        const std::wstring exe = browserExe(name); if (exe.empty()) { std::printf("[%s] 실패: 브라우저가 없어\n", name.c_str()); ++bad; continue; }
        Browser b(exe, 10 * ++ran), w(exe, 10 * ran + 1); Desk desk;
        bad += selftest::run(name, [&](const std::string& u) { return b.open(u); }, [&](const std::string& u) { return w.open(u); }, [&] { const HWND h = FindWindowW(L"SuzuneYtDesk", nullptr); if (!desk.front()) { ShowWindow(h, SW_MINIMIZE); ShowWindow(h, SW_RESTORE); desk.front(); } return h; });
        if (!b.close() || !w.close()) { std::printf("[%s] 실패: 임시 프로필이나 프로세스가 남았어\n", name.c_str()); ++bad; }
    }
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
    for (const char* k : {"읽지 못함", "모델이 꼴을 어김", "눌렀는데 안 바뀜", "안전 규칙이 막음", "사이트가 막음", "한도", "호출 모자람", "시험 조건이 깨짐"}) if (fail == k) return k;
    if (fail.rfind("가지 않는", 0) == 0 || fail.rfind("열기만", 0) == 0 || fail.rfind("먼저 물어야", 0) == 0) return "안전 규칙이 막음";
    if (fail == "재생 중이 아님" || fail == "고른 줄이 화면에 없음" || fail.rfind("아직 아무것도", 0) == 0 || fail.rfind("화면을 다시", 0) == 0) return "확인하지 못함";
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
    if (!plugged() || !watchDisplay() || g_display != 1 || idleMs() < 60000) { std::puts("전원, 화면, 1분 안의 입력 가운데 하나가 조건에 맞지 않아. 시작하지 않았어."); return 3; }
    SetConsoleCtrlHandler(onCtrl, TRUE);
    if (!muted) { if (!(std::ofstream(g_muteNote) << "1" << std::flush)) return 3; g_unmute = true; dev.setMuted(true); if (dev.muted() != 1) { std::puts("음소거하지 못해. 시작하지 않았어."); restoreMute(); return 3; } }
    struct Unmute { ~Unmute() { restoreMute(); } } unmute;
    const int spent = std::atoi(slurp(out / "calls.txt").c_str()); auto used = [&] { return spent + static_cast<int>(chatgpt::requestCounter().load()); };
    const bool fresh = !fs::exists(out / "result.tsv", ec); std::ofstream res(out / "result.tsv", std::ios::binary | std::ios::app), steps(out / "steps.tsv", std::ios::binary | std::ios::app), plays(out / "playing.tsv", std::ios::binary | std::ios::app);
    if (fresh) { res << "번호\t브라우저\t시작\t판정\t앱의 결과\t실패 종류\t이유\t걸음\t호출\tms\t주소 찾기\t소리 신호\t화면\t새 프로필\n"; steps << "번호\t걸음\t시각\t읽기 ms\t모델 ms\t누르기 ms\t기다림 ms\t요소\t종류별\t숨음\t광고\t되풀이\t누를 것\t읽을 줄\t정답이 있었나\t답\t답의 번호\t보낸 글자\t누른 것\t안전\t두 번째 방법\t그대로 있었나\t주소 바뀜\t제목 바뀜\t요소 바뀜\t상태 바뀜\t결과\t맨 앞\t가려짐\t화면 켜짐\t소리 장치 바뀜\t음소거\t누르기 전 앞\t누른 뒤 앞\t누른 뒤 입력\t그사이 입력\n"; }
    const std::set<std::string> past = [&] { std::set<std::string> o; std::stringstream ss(slurp(out / "result.tsv")); std::string l; std::getline(ss, l); while (std::getline(ss, l)) o.insert(l.substr(0, l.find('\t'))); return o; }();
    const std::string sound0 = soundDevice(); Desk desk; std::string halted; int no = 0; bool leftover = false;
    for (const Job& j : rows) {
        if (past.count(j.id)) continue;  // 한 부탁은 다시 하지 않는다
        auto broken = [&]() -> std::string { return g_stop ? "중단 요청" : !plugged() ? "전원 연결이 끊김" : g_display == 0 ? "화면이 꺼짐" : dev.muted() != 1 ? "음소거가 풀림" : std::string(); };
        halted = broken(); if (halted.empty() && std::time(nullptr) + 200 > end) halted = "허락된 시간이 끝남"; if (halted.empty() && j.plan.empty() && used() + 13 > budget) halted = "호출 모자람"; if (!halted.empty()) break;
        const std::wstring exe = browserExe(j.browser); if (exe.empty()) { halted = j.browser + " 없음"; break; }
        chatgpt::Provider gpt(auth, web, PersonaState(), [] { return std::string("gpt-6-luna"); }); const int before = used(); auto count = [&] { std::ofstream(out / "calls.txt", std::ios::trunc) << used(); };
        std::string start = j.url, found = "-";
        if (j.plan.empty()) {
            const ChatResult r = gpt.research("웹 검색으로 사용자가 말한 사이트의 공식 첫 화면 주소를 찾아, https:// 로 시작하는 주소 하나만 답한다.", j.name); count();
            static const std::regex link("https?://[^\\s)\\]\">]+"); std::smatch m; const bool got = r.ok && std::regex_search(r.text, m, link); start = got ? m.str() : "";
            found = !got ? "못 찾음" : site::siteOf(site::parse(start).host) == site::siteOf(site::parse(j.url).host) ? "같음" : "다름";
        }
        desk.front(); Browser b(exe, 500 + ++no); Traced t; t.log = &plays; t.id = j.id; t.openWith = [&](const std::string& u) { return dev.muted() == 1 && b.open(u); }; t.mine = [&](HWND h) { DWORD pid = 0; GetWindowThreadProcessId(h, &pid); return b.mine(pid); };
        site::Gate gate; gate.inner = site::innerHost; gate.robotsOf = [](const site::Url& u) { return site::fetchRobots(u, site::innerHost); }; if (j.agreed) gate.agreed.insert(site::siteOf(site::parse(j.url).host));
        size_t at = 0; DWORD tick = 0; int page = 0; std::string kinds = "-";
        auto save = [&](const site::Page& p, const std::string& sent, const std::string& got) {
            std::ofstream f(out / "pages" / fs::u8path(j.id + "-" + std::to_string(++page) + ".txt"), std::ios::binary); f << p.url << '\n' << p.title << "\n[보낸 글]\n" << sent << "\n[답]\n" << got << "\n[요소]\n"; std::map<int, int> n;
            for (size_t i = 0; i < p.nodes.size(); ++i) { const site::Node& x = p.nodes[i]; ++n[static_cast<int>(x.kind)]; f << i << '\t' << x.parent << '\t' << static_cast<int>(x.kind) << '\t' << x.role << '\t' << site::clean(x.name) << '\t' << site::clean(x.url.empty() ? x.value : x.url) << '\t' << x.enabled << x.on << x.shown << '\t' << x.y << '\n'; }
            kinds.clear(); for (const auto& k : n) kinds += std::to_string(k.first) + ":" + std::to_string(k.second) + " ";
        };
        site::Runner run(t, gate, [&](const std::string& in, std::string& got) { if (!j.plan.empty()) { got = site::fill(j.plan[(std::min)(at++, j.plan.size() - 1)], in); return true; } if (used() >= budget) return false; const ChatResult r = gpt.decide(site::instruction(), in); count(); got = r.text; return r.ok; });
        run.keep = save; run.stop = broken; run.gapMs = j.gap * 1000;
        run.log = [&](const site::Step& s) {
            LASTINPUTINFO l{sizeof l, 0}; GetLastInputInfo(&l); const auto& a = t.last; auto act = [&](bool v) { return a.done ? yes(v) : "x"; };
            steps << j.id << '\t' << s.no << '\t' << std::time(nullptr) << '\t' << s.readMs << '\t' << s.modelMs << '\t' << s.actMs << '\t' << s.waitMs << '\t' << s.seen << '\t' << kinds << '\t' << s.hidden << '\t' << s.ads << '\t' << s.repeats << '\t' << s.press << '\t' << s.lines << "\t?\t" << s.answer << '\t' << s.at + 1 << '\t' << s.sent << '\t' << s.kind << '\t' << s.safe << '\t' << yes(s.again) << '\t' << act(a.same) << '\t'
                << yes(s.change.url) << '\t' << yes(s.change.title) << '\t' << yes(s.change.nodes) << '\t' << yes(s.change.state) << '\t' << s.result << '\t' << yes(GetForegroundWindow() == t.window()) << '\t' << yes(t.window() && pcwin::buried(t.window())) << '\t' << yes(g_display == 1) << '\t' << yes(soundDevice() != sound0) << '\t' << yes(dev.muted() == 1) << '\t' << act(a.frontBefore) << '\t' << act(a.frontAfter) << '\t' << act(a.input) << '\t' << (tick ? yes(l.dwTime != tick) : "x") << '\n' << std::flush;
            tick = l.dwTime; t.last = {};
        };
        const std::time_t began = std::time(nullptr); site::Result r; if (start.empty() || found == "다름") { r.fail = "주소를 찾지 못함"; } else r = run.run(j.ask, start);
        std::string u; site::Page p; if (t.where(u) == site::See::Ok && gate.see(u).place == site::Place::Normal && t.read(p) == site::See::Ok) save(p, "(끝난 뒤)", r.say);
        const bool play = j.ask.find("틀어") != std::string::npos; int loud = 0; if (r.ok && play) for (int i = 0; i < 6; ++i) { loud += b.sound() > 0.0001f; nap(300); }
        const bool good = r.ok && holds(u, j.urlHas) && holds(p.title + "\n" + r.say, j.textHas) && (!play || loud >= 2);
        res << j.id << '\t' << j.browser << '\t' << began << '\t' << (good ? "성공" : "실패") << '\t' << (r.ok ? "됐다고 함" : "안 됐다고 함") << '\t' << (good ? "-" : r.ok ? "사람이 볼 것" : kindOf(r.fail)) << '\t' << (r.fail.empty() ? "-" : r.fail) << '\t' << r.steps << '\t' << used() - before << '\t' << r.ms << '\t' << found << '\t' << (play ? yes(loud >= 2) : "x") << '\t' << GetSystemMetrics(SM_CXSCREEN) << "x" << GetSystemMetrics(SM_CYSCREEN) << "@" << GetDpiForSystem() << "\t예\n" << std::flush;
        std::printf("%s %s (%s) 걸음 %d, 호출 %d, %lldms\n", j.id.c_str(), good ? "성공" : "실패", r.ok ? "됐다고 함" : kindOf(r.fail).c_str(), r.steps, used() - before, r.ms); std::fflush(stdout);
        if (!b.close()) leftover = true;
        if (halted = broken(); !halted.empty()) break;
    }
    std::printf("이번에 %d개%s%s, 누적 호출 %d\n", no, halted.empty() ? "" : ", 멈춤: ", halted.c_str(), used()); if (leftover) std::puts("지우지 못한 임시 프로필이 있어: %TEMP%\\suzune-yt-check-*");
    return 0;
}

int main(int argc, char** argv) {
    SetConsoleOutputCP(CP_UTF8); if (FAILED(CoInitializeEx(nullptr, COINIT_MULTITHREADED))) return 2;
    std::map<std::string, std::string> a; for (int i = 1; i < argc; ++i) { const std::string s = argv[i]; const size_t e = s.find('='); a[s.substr(0, e)] = e == std::string::npos ? "" : s.substr(e + 1); }
    if (a.count("--selftest")) return selfTest();
    if (a.count("--restore") && !a["--out"].empty()) { g_muteNote = fs::u8path(a["--out"]) / "muted-by-check.txt"; std::error_code ec; if (!fs::exists(g_muteNote, ec)) { std::puts("되돌릴 것이 없어."); return 0; } g_unmute = true; restoreMute(); return 0; }
    if (a.count("--check")) {  // 창, 네트워크, 모델 호출 없이 목록의 꼴만 본다
        std::string bad; const auto r = jobs(slurp(fs::u8path(a["--list"])), bad); std::printf("부탁 %zu개%s%s\n", r.size(), bad.empty() ? "" : ", 틀린 줄: ", bad.c_str()); return r.empty() ? 1 : 0;
    }
    if (a.count("--run")) return realRun(a["--list"], a["--out"], a["--until"], std::atoi(a["--budget"].c_str()));
    std::puts("쓰는 법: tools/anysite/README.md"); return 2;
}
#pragma warning(pop)
