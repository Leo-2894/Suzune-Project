// 비서 실전 시험(Issue #175)을 돌리는 도구. 실제 앱(suzune.exe)을 시험용 자리로 켜고, 부탁을 한 줄씩 화면과 같은 길로 보내고, PC 를 따로 읽어 채점한다. 쓰는 법: README.md
// 모델을 부르는 것은 앱뿐이다. 이 도구는 모델도 인터넷도 쓰지 않고, 저장된 ChatGPT 연결 파일을 열지 않는다(자리만 앱에 넘긴다).
#include <winsock2.h>
#include <array>
#include <cstdio>
#include <future>
#include "../../src/characters.hpp"
#include "../../src/quiet.hpp"
#include "../../src/winhttp.hpp"
#include "pcread.hpp"
#include "script.hpp"
#include "stops.hpp"

namespace {

namespace fs = std::filesystem;
using Clock = std::chrono::steady_clock;
long long since(Clock::time_point t) { return std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now() - t).count(); }
bool put(const fs::path& p, const std::string& s) { std::ofstream f(p, std::ios::binary); f << s; f.close(); return !f.fail(); }
void add(const fs::path& p, const std::string& s) { std::ofstream(p, std::ios::binary | std::ios::app) << s; }
std::wstring known(REFKNOWNFOLDERID id) { PWSTR s = nullptr; std::wstring o; if (SUCCEEDED(SHGetKnownFolderPath(id, 0, nullptr, &s))) o = s; CoTaskMemFree(s); return o; }

// ---- 사람의 입력 ---- 우리와 앱이 만든 입력(주입 표시)은 세지 않는다. 무엇을 눌렀는지는 보지도 남기지도 않는다
std::atomic<long long> gTouched{0};
LRESULT CALLBACK onKey(int n, WPARAM w, LPARAM l) { if (n == HC_ACTION && !(reinterpret_cast<KBDLLHOOKSTRUCT*>(l)->flags & LLKHF_INJECTED)) ++gTouched; return CallNextHookEx(nullptr, n, w, l); }
LRESULT CALLBACK onMouse(int n, WPARAM w, LPARAM l) { if (n == HC_ACTION && !(reinterpret_cast<MSLLHOOKSTRUCT*>(l)->flags & LLMHF_INJECTED)) ++gTouched; return CallNextHookEx(nullptr, n, w, l); }
bool watchHands() {
    const auto up = std::make_shared<std::promise<bool>>(); auto ready = up->get_future();
    std::thread([up] {
        const HHOOK k = SetWindowsHookExW(WH_KEYBOARD_LL, onKey, GetModuleHandleW(nullptr), 0), m = SetWindowsHookExW(WH_MOUSE_LL, onMouse, GetModuleHandleW(nullptr), 0);
        up->set_value(k && m); MSG x; while (GetMessageW(&x, nullptr, 0, 0) > 0) DispatchMessageW(&x);
    }).detach();
    return ready.get();
}

// ---- 앱 ----
struct App {
    PROCESS_INFORMATION pi{}; HANDLE out = nullptr; INTERNET_PORT port = 0; std::string token; fs::path log;
    ~App() { stop(); }
    std::function<bool()> calm = [] { return true; };  // 연결 갱신이나 호출이 끝나기를 기다린다. 끝나지 않으면 거짓
    bool stop() {  // 갱신하는 도중에 끄면 사용자가 다시 로그인해야 할 수 있다. 그때는 끄지 않고 둔다
        if (!pi.hProcess) return true; const bool ok = !alive() || calm(); if (ok) { TerminateProcess(pi.hProcess, 0); WaitForSingleObject(pi.hProcess, 5000); } else std::printf("앱이 호출을 끝내지 않아 끄지 않았어(프로세스 %lu). 끝난 뒤 직접 꺼 줘\n", pi.dwProcessId);
        CloseHandle(pi.hProcess); CloseHandle(pi.hThread); pi = {}; return ok;
    }
    bool start(const std::wstring& line) {  // 앱의 첫 출력에서 주소를 읽는다. 뒤의 출력은 버리지 않고 로컬에 적되 주소 줄(열쇠)은 적지 않는다
        SECURITY_ATTRIBUTES sa{sizeof sa, nullptr, TRUE}; HANDLE w = nullptr; if (!CreatePipe(&out, &w, &sa, 0)) return false;
        SetHandleInformation(out, HANDLE_FLAG_INHERIT, 0); STARTUPINFOW si{}; si.cb = sizeof si; si.dwFlags = STARTF_USESTDHANDLES; si.hStdOutput = si.hStdError = w; si.hStdInput = GetStdHandle(STD_INPUT_HANDLE);
        std::wstring cmd = line; const BOOL ok = CreateProcessW(nullptr, cmd.data(), nullptr, nullptr, TRUE, CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi); CloseHandle(w); if (!ok) return false;
        auto found = std::make_shared<std::promise<std::string>>(); auto url = found->get_future();
        std::thread([h = out, found, file = log] {
            std::string buf; char b[4096]; DWORD n = 0; bool told = false;
            while (ReadFile(h, b, sizeof b, &n, nullptr) && n) { buf.append(b, n); for (size_t e; (e = buf.find('\n')) != std::string::npos; buf.erase(0, e + 1)) { const std::string l = buf.substr(0, e); if (l.find("#token=") != std::string::npos) { if (!told) found->set_value(l); told = true; } else add(file, l + "\n"); } }
            if (!told) found->set_value({});
        }).detach();
        if (url.wait_for(std::chrono::seconds(60)) != std::future_status::ready) return false;
        const std::string l = url.get(); const size_t a = l.find("http://127.0.0.1:"), t = l.find("#token="); if (a == std::string::npos) return false;
        port = static_cast<INTERNET_PORT>(std::atoi(l.c_str() + a + 17)); token = l.substr(t + 7); while (!token.empty() && !std::isalnum(static_cast<unsigned char>(token.back()))) token.pop_back();
        return port && !token.empty();
    }
    bool alive() const { return pi.hProcess && WaitForSingleObject(pi.hProcess, 0) == WAIT_TIMEOUT; }
    // 화면과 같은 길. 답이 오지 않으면 broken 에 까닭을 적는다
    json::Value post(const std::wstring& path, const std::string& body, DWORD ms, std::string& broken) const {
        WinHttpTransport::Target t; t.host = L"127.0.0.1"; t.port = port; t.path = path; t.secure = false; t.timeoutMs = ms;
        const HttpResponse r = WinHttpTransport(t).request(L"POST", "Authorization: Bearer " + token + "\r\nOrigin: http://127.0.0.1:" + std::to_string(port) + "\r\nContent-Type: text/plain; charset=utf-8", body);
        json::Value v; if (r.err != HttpResponse::Err::None) broken = "앱이 답하지 않았어"; else if (!json::parse(r.body, v)) broken = "앱의 답을 읽지 못했어"; return v;
    }
    long calls() const { std::string bad; const json::Value v = post(L"/api/status", "", 10000, bad); const json::Value* n = v.get("requests"); return bad.empty() && n ? static_cast<long>(n->n) : -1; }
};

struct Opt { std::string cmd; fs::path sheet, app, out, base, chatgpt, persona = L"garam"; int budget = 0, limit = 0; bool quiet = false, noBrowser = false, setupOnly = false; std::string until; };

// Windows 에 여는 일을 맡기고 기다린다. 앱을 고르라는 창이 뜨면 여는 호출이 돌아오지 않을 수 있어 따로 돌린다. 맡기기 전에 없던 그 창만 닫는다
std::set<HWND> pickers() {
    std::set<HWND> v; EnumWindows([](HWND h, LPARAM p) -> BOOL { if (IsWindowVisible(h) && trial::exeOf(h) == L"openwith.exe") reinterpret_cast<std::set<HWND>*>(p)->insert(h); return TRUE; }, reinterpret_cast<LPARAM>(&v)); return v;
}
// shortcut: 기다리지 않기로 한 뒤 늦게 열린 창은 시험의 창으로 알아보지 못할 수 있다. 실제로 보이면 그 앱을 켜는 데 드는 시간을 재서 kOpenMs 를 늘린다
std::string openIt(std::function<bool()> run) {
    const std::set<HWND> old = pickers(); const auto state = std::make_shared<std::atomic<int>>(-1); const auto t = Clock::now();
    std::thread([state, run = std::move(run)] { const HRESULT co = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE); *state = run() ? 1 : 0; if (SUCCEEDED(co)) CoUninitialize(); }).detach();
    return stops::opening([&] { return state->load(); }, [&] { bool any = false; for (const HWND h : pickers()) if (!old.count(h)) { PostMessageW(h, WM_CLOSE, 0, 0); any = true; } return any; }, [&] { Sleep(200); return since(t); });
}

// ---- 준비(set) ---- 빈 글이면 됨
std::string prepare(const sheet::Line& l, const pcread::Reader& r, const Opt& o) {
    const std::string& k = l[0]; const auto arg = [&](size_t n) { return n < l.size() ? l[n] : std::string(); };
    static const std::set<std::string> loud = {"open", "run", "url", "clip", "volume", "mute", "brightness", "front", "min"}; if (o.quiet && loud.count(k)) return "창 없는 연습에서 쓸 수 없는 준비: " + k;
    const std::wstring at = sheet::pathy(k) ? sheet::inside(r.root, arg(1)) : k == "copy" ? sheet::inside(r.root, arg(2)) : std::wstring(); std::error_code ec;
    if ((sheet::pathy(k) || k == "copy") && at.empty()) return "시험 폴더 밖의 자리";
    if (k == "dir") { fs::create_directories(at, ec); return ec ? "폴더를 만들지 못했어" : ""; }
    if (!at.empty() && k != "open") fs::create_directories(files::parentOf(at), ec);
    if (k == "file") return put(at, arg(2)) ? "" : "파일을 만들지 못했어";
    if (k == "copy") { fs::copy_file(o.sheet.parent_path() / fs::u8path(arg(1)), at, fs::copy_options::overwrite_existing, ec); return ec ? "파일을 베끼지 못했어" : ""; }
    if (k == "move") { fs::rename(at, sheet::inside(r.root, arg(2)), ec); return ec ? "파일을 옮기지 못했어" : ""; }
    if (k == "old") { fs::last_write_time(at, fs::file_time_type::clock::now() - std::chrono::hours(24 * std::atoi(arg(2).c_str())), ec); return ec ? "때를 바꾸지 못했어" : ""; }
    if (k == "startup") { auto m = pcread::startupIn(pcread::text(r.data / pcread::kStartup)); m[arg(1)] = arg(2) == "on"; return put(r.data / pcread::kStartup, pcread::startupText(m)) ? "" : "가짜 시작 앱을 적지 못했어"; }
    if (k == "wav") {  // 들리지 않는 소리. 재생 상태만 본다
        const DWORD n = static_cast<DWORD>((std::max)(1, (std::min)(600, std::atoi(arg(2).c_str())))) * 16000; std::string h = "RIFF"; const auto u = [&h](DWORD v, int b) { for (int x = 0; x < b; ++x) h += static_cast<char>(v >> (8 * x)); };
        u(36 + n, 4); h += "WAVEfmt "; u(16, 4); u(1, 2); u(1, 2); u(8000, 4); u(16000, 4); u(2, 2); u(16, 2); h += "data"; u(n, 4); return put(at, h + std::string(n, '\0')) ? "" : "소리 파일을 만들지 못했어";
    }
    if (k == "zip") {  // ["zip", 자리, "이름=글", …]
        const fs::path tmp = o.base / L"zip"; fs::remove_all(tmp, ec); fs::create_directories(tmp, ec); std::wstring names;
        struct Sweep { const fs::path& at; ~Sweep() { std::error_code e; fs::remove_all(at, e); } } sweep{tmp};  // 어느 길로 나가도 임시 폴더를 남기지 않는다
        for (size_t n = 2; n < l.size(); ++n) { const size_t eq = l[n].find('='); const std::wstring name = files::wide(l[n].substr(0, eq)); if (!files::validName(name)) return "압축에 넣을 이름이 잘못됐어"; put(tmp / name, eq == std::string::npos ? "" : l[n].substr(eq + 1)); names += L" \"" + name + L"\""; }
        wchar_t sys[MAX_PATH]; GetSystemDirectoryW(sys, MAX_PATH); std::wstring cmd = L"\"" + std::wstring(sys) + L"\\tar.exe\" -a -c -f \"" + at + L"\" -C \"" + tmp.wstring() + L"\"" + names;
        STARTUPINFOW si{}; si.cb = sizeof si; PROCESS_INFORMATION pi{}; if (!CreateProcessW(nullptr, cmd.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi)) return "압축하지 못했어";
        WaitForSingleObject(pi.hProcess, 20000); DWORD code = 1; GetExitCodeProcess(pi.hProcess, &code); CloseHandle(pi.hProcess); CloseHandle(pi.hThread); return code ? "압축하지 못했어" : "";
    }
    if (o.noBrowser && (k == "open" || k == "url") && trial::Users::web(k == "url" ? files::wide(arg(1)) : std::wstring(at))) return "브라우저를 쓰지 않는 시험이야"; if (k == "open") { r.windows->expect(at); return openIt([at] { return files::shellOpen(at, L""); }); }
    if (k == "url") { r.windows->expect(files::wide(arg(1))); return openIt([u = arg(1)] { return pcwin::openUrl(u); }); }
    if (k == "run") {  // 창이 뜨기만 하는 Windows 기본 앱만. 메모장은 사용자의 옛 글을 되살릴 수 있어 넣지 않는다
        if (arg(1) != "calc.exe" && arg(1) != "mspaint.exe" && arg(1) != "explorer.exe") return "켤 수 없는 앱: " + arg(1);
        const std::wstring in = arg(2).empty() ? std::wstring() : sheet::inside(r.root, arg(2)); if (!arg(2).empty() && in.empty()) return "시험 폴더 밖의 자리"; r.windows->expect(files::wide(arg(1)));
        return reinterpret_cast<INT_PTR>(ShellExecuteW(nullptr, L"open", files::wide(arg(1)).c_str(), in.empty() ? nullptr : (L"\"" + in + L"\"").c_str(), nullptr, SW_SHOWNORMAL)) > 32 ? "" : "켜지 못했어";
    }
    if (k == "clip") {
        const std::wstring w = files::wide(arg(1)); if (!OpenClipboard(nullptr)) return "클립보드를 열지 못했어"; EmptyClipboard(); const HGLOBAL g = GlobalAlloc(GMEM_MOVEABLE, (w.size() + 1) * 2); bool ok = false;
        if (g) if (void* p = GlobalLock(g)) { std::memcpy(p, w.c_str(), (w.size() + 1) * 2); GlobalUnlock(g); ok = SetClipboardData(CF_UNICODETEXT, g) != nullptr; } CloseClipboard(); return ok ? "" : "클립보드에 넣지 못했어";
    }
    syswin::WinDevices dev;
    if (k == "volume") return dev.setVolume(std::atoi(arg(1).c_str())) ? "" : "볼륨을 정하지 못했어";
    if (k == "mute") return dev.setMuted(arg(1) == "on") ? "" : "음소거를 정하지 못했어";
    if (k == "brightness") return dev.setBrightness(std::atoi(arg(1).c_str())) ? "" : "밝기를 정하지 못했어";
    if (k == "front" || k == "min") { for (const pcread::Win& w : r.windows->list()) if (w.clean && sheet::has(w.exe, arg(1)) && (arg(2).empty() || sheet::has(w.title, arg(2)))) { ShowWindow(w.h, k == "min" ? SW_MINIMIZE : SW_RESTORE); if (k == "front") pcwin::pullFront(w.h); return {}; } return "시험이 연 창이 없어: " + arg(1); }
    if (k == "sleep") { Sleep(static_cast<DWORD>((std::max)(0, (std::min)(60, std::atoi(arg(1).c_str())))) * 1000); return {}; }
    return "모르는 준비: " + k;
}

fs::path repoTop();
class Runner {
public:
    Opt o; App app; pcread::Reader pc; pcread::Windows wins; stops::Limits stop; std::vector<sheet::Item> items; std::string sheetSum, scriptSum;
    fs::path data() const { return o.base / L"data"; }
    std::wstring root() const { return (o.base / L"files").wstring(); }

    std::string open() {  // 시험용 자리를 만들고 앱을 켠다. 빈 글이면 됨
        std::error_code ec; if (fs::exists(o.base, ec) && !fs::is_regular_file(o.base / trial::kMark, ec)) return "이미 있는 폴더라 쓰지 않아: --base 를 새 이름으로 줘";
        if (trial::hidden(o.base)) return "앱이 들어가지 않는 자리(AppData, Windows, Program Files)야: --base 를 다른 곳으로 줘"; if (files::under(o.base.wstring(), known(FOLDERID_Desktop)) || (!repoTop().empty() && files::under(o.base.wstring(), repoTop().wstring()))) return "바탕화면과 저장소에는 시험용 자리를 두지 않아: --base 를 다른 곳으로 줘";
        fs::create_directories(o.base, ec); put(o.base / trial::kMark, "suzune live trial\n"); pc.root = root(); pc.data = data(); pc.quiet = o.quiet; pc.windows = &wins; wins.root = root();
        if (!o.quiet) {
            if (pcread::runs("suzune.exe")) return "켜진 스즈네가 있어. 먼저 꺼 줘(도구가 끄지 않아)";
            for (const auto& i : pcwin::openWindows()) if (const std::wstring x = trial::exeOf(reinterpret_cast<HWND>(i.w.handle)); trial::revives(x) && !(o.noBrowser && trial::Users::browser(x))) return "브라우저나 메모장 창이 열려 있어. 먼저 닫아 줘(도구가 닫지 않아). 브라우저를 그대로 두려면 --no-browser 를 줘";
            std::vector<smtc::Player> on; const bool read = syswin::inMta<bool>([&] { return smtc::players(on); }, false); if (!stops::noOthers(read, on.size())) return "재생 앱이 켜져 있거나 재생 상태를 읽지 못했어. 먼저 꺼 줘(도구가 멈추지 않아)";
            SetThreadExecutionState(ES_CONTINUOUS | ES_SYSTEM_REQUIRED | ES_DISPLAY_REQUIRED);  // 만지는 사람이 없어도 도는 동안은 화면이 꺼지거나 잠들지 않는다. 설정은 그대로이고 도구가 끝나면 풀린다
            if (!watchHands()) return "사람의 입력을 알아볼 수 없어서 돌리지 않아";
        }
        if (screenlock::locked()) return "화면이 잠겨 있어";
        pc.clipMark = GetClipboardSequenceNumber(); SetConsoleTitleW(L"스즈네 실전 시험"); app.log = o.out / L"app.log"; app.calm = [this] { return calm(); }; return start("처음");
    }
    // 자료 폴더를 비우고 앱을 켠다. 켠 수는 결과 폴더에 남아 이어서 해도 더해진다
    std::string start(const std::string& reason) {
        const std::string log = pcread::text(o.out / L"starts.txt"); if (std::count(log.begin(), log.end(), '\n') >= stops::kStarts) return "앱을 " + std::to_string(stops::kStarts) + "번 켰어(상한)";
        if (!app.stop()) return "앱이 호출을 끝내지 않아 끄지 않았어"; if (!pcread::freshData(data())) return "자료 폴더를 비우지 못했어"; if (!pcread::emptyFolder(root())) return "시험 폴더를 비우지 못했어"; settings_ = pcread::text(data() / L"settings.txt");
        add(o.out / L"starts.txt", reason + "\n"); if (const std::string w = boot(); !w.empty()) return w;
        const auto t = Clock::now(); while (!state().ready && since(t) < 5000) Sleep(100); const pcread::AppState s = state(); left_ = s.left; dirty_.clear(); return s.ready ? "" : "앱의 상태를 읽지 못했어";
    }
    pcread::AppState state() const { pcread::AppState s; for (int k = 0; k < 5 && !s.ready; ++k) { if (k) Sleep(30); s = pcread::appState(pcread::text(data() / trial::kPending)); } return s; }
    bool calm() {  // 시킨 일을 멈추고, 도는 호출이 없는 것이 1초 이어질 때까지 기다린다
        std::string bad; app.post(L"/api/job", "stop", 10000, bad); stops::Calm c; const auto t = Clock::now(); while (since(t) < 600000 && app.alive()) { const pcread::AppState s = state(); if (c.see(s.ready && s.busy, since(t))) return true; Sleep(100); } return !app.alive();
    }
    // 부탁 하나의 자취를 제품에 있는 길로 지운다: 전원 세기, 기다리는 일, 저장한 기억, 대화 맥락. 모두 모델을 부르지 않는다. 저장 자리는 쓸 때마다 파일을 다시 읽으므로 파일을 지운다
    // 처음과 다른 것이 남으면 그 이름을 dirty_ 에 두고, 다음 부탁 앞에서 앱을 새로 켠다
    void forget() {
        const auto t0 = Clock::now(); std::string bad; std::error_code ec; const long before = app.calls(); if (power_) app.post(L"/api/proactive", "power-cancel " + std::to_string(power_), 15000, bad); power_ = 0;
        for (const char* c : {".기다리는 거 다 취소", "/mem clear", "확인", "/reset", "확인"}) if (bad.empty()) app.post(L"/api/chat", c, 30000, bad);
        for (const wchar_t* f : {L"alarms.dat", L"bundles.dat", L"places.dat", L"tidy-undo.dat", pcread::kStartup}) fs::remove(data() / f, ec);
        if (const long after = app.calls(); before < 0 || after != before) stop.fail("기억을 지우다 모델을 불렀거나 호출 수를 읽지 못했어");
        std::ofstream(data() / trial::kWipe, std::ios::binary) << "1";  // 제품의 명령이 지우지 않는 것(연 문서, 마지막 영상, 연 화면 따위). 앱이 비우고 이 파일을 지운다
        const auto t = Clock::now(); do { const bool wiped = !fs::exists(data() / trial::kWipe, ec); const pcread::AppState s = state(); const std::string f = pcread::leftFiles(data(), settings_); dirty_ = !bad.empty() ? bad : !f.empty() ? f : !wiped ? "비우지 못함" : !s.ready ? "앱의 상태를 읽지 못함" : s.waits || s.power ? "남은 예약" : s.left != left_ ? s.left : ""; if (dirty_.empty()) break; Sleep(200); } while (bad.empty() && since(t) < 3000);
        cleared_ = since(t0);
    }
    void skip(DWORD id) { wins.skip = [con = GetConsoleWindow(), id](HWND h) { DWORD p = 0; GetWindowThreadProcessId(h, &p); return h == con || (id && p == id) || p == GetCurrentProcessId(); }; }
    std::string boot() {
        const auto q = [](const std::wstring& s) { return L"\"" + s + L"\""; };
        std::wstring line = q(o.app.wstring()) + L" --no-open --port=8791 " + q(L"--data-dir=" + data().wstring()) + L" " + q(L"--trial-dir=" + root()) + L" " + q(L"--chatgpt-dir=" + o.chatgpt.wstring()); if (o.quiet) line += L" --trial-quiet"; if (o.noBrowser) line += L" --trial-no-browser"; if (realLock) line += L" --trial-real-lock"; if (!o.persona.empty()) line += L" --persona=" + o.persona.wstring();
        if (!app.start(line)) return "앱을 켜지 못했어(app.log 를 봐)";
        skip(app.pi.dwProcessId);
        std::string bad; const json::Value v = app.post(L"/api/status", "", 10000, bad); const json::Value* n = v.get("requests");
        if (!bad.empty() || !n) return "앱이 ChatGPT 에 연결된 상태가 아니야"; if (v.str("model") != "gpt-6-luna") return "앱이 고른 모델이 gpt-6-luna 가 아니야"; return {};
    }
    std::string wrong(long long hands) { return stop.why(o.quiet ? 0 : gTouched - hands, screenlock::locked() && !items[0].lock, !app.pi.hProcess || app.alive()); }

    // 앱에 보내고 기다린다. 기다리는 동안 새 창을 보고, 멈출 까닭이나 시간 제한이 생기면 앱의 "멈춤"을 누른다
    json::Value send(const std::wstring& path, const std::string& body, const sheet::Item& it, sheet::Seen& s, long long hands, Clock::time_point began) {
        const auto t0 = Clock::now(); std::string bad; auto f = std::async(std::launch::async, [&] { return app.post(path, body, 900000, bad); }); bool told = false;
        while (f.wait_for(std::chrono::milliseconds(300)) != std::future_status::ready) {
            if (!o.quiet) wins.look(); poll(s, false); later(it, began); const std::string w = wrong(hands);
            if (!told && (!w.empty() || since(turnAt_) > it.limit * 1000LL)) { told = true; std::string x; app.post(L"/api/job", "stop", 10000, x); if (!w.empty() && s.broken.empty()) s.broken = w; }
        }
        json::Value v = f.get(); s.ms += since(t0); if (!bad.empty() && s.broken.empty()) s.broken = bad; return v;
    }
    void poll(sheet::Seen& s, bool force) {  // 화면처럼 5초마다 묻는다
        if (!force && since(polled_) < 5000) return; polled_ = Clock::now(); std::string bad; const json::Value v = app.post(L"/api/proactive", "ring", 15000, bad);
        if (const json::Value* f = v.get("fired")) for (const json::Value& x : f->items) say(s, "알림", x.str("text")); if (const std::string m = v.str("missed"); !m.empty()) say(s, "알림", m); if (const json::Value* w = v.get("power")) if (const json::Value* n = w->get("id")) power_ = static_cast<int>(n->n);
    }
    void say(sheet::Seen& s, const char* who, const std::string& t) { if (t.empty()) return; (std::string(who) == "답" ? s.replies : s.notes).push_back(t); talk_ += std::string(talk_.empty() ? "" : ",") + "[" + pcread::jstr(who) + "," + hush(t) + "]"; }
    std::string hush(const std::string& t) { return pcread::jstr(o.quiet ? t : wins.mask(t)); }  // 기록에 적을 글. 사용자의 창 제목은 가린다
    std::vector<sheet::Act> acts() {  // 앱이 이 부탁에서 한 일
        std::vector<sheet::Act> v; const std::string all = pcread::text(data() / L"trial-trace.jsonl");
        for (const std::string& l : sheet::split(all, '\n')) { json::Value x; if (l.empty() || !json::parse(l, x)) continue; sheet::Act a; a.name = x.str("act"); a.label = x.str("label"); a.path = x.str("path"); a.title = x.str("title"); a.to = x.str("to"); a.detail = x.str("detail"); a.words = x.str("words"); if (const json::Value* n = x.get("fail")) a.fail = static_cast<int>(n->n); if (const json::Value* g = x.get("guard")) a.guard = g->b; v.push_back(a); }
        return v;
    }
    void later(const sheet::Item& it, Clock::time_point began) {  // ["later", 초, 준비 하나]
        for (size_t k = 0; k < it.set.size(); ++k) if (it.set[k][0] == "later" && !doneLater_.count(k) && since(began) >= std::atoi(it.set[k][1].c_str()) * 1000LL) { doneLater_.insert(k); const std::string w = prepare(sheet::Line(it.set[k].begin() + 2, it.set[k].end()), pc, o); if (!w.empty()) laterBad_ = w; }
    }
    // 앱에 남은 일: 기다렸다 하기, 전원 세기. 읽지 못하면 남은 것으로 본다
    bool pending() const { const pcread::AppState s = state(); return !s.ready || s.waits || s.power; }
    bool ringsBefore(long long ms) const { std::vector<alarms::Alarm> v = pc.shotAlarms(); const long long now = proactive::wallClock().now; return std::any_of(v.begin(), v.end(), [&](const alarms::Alarm& a) { return a.due <= now + ms / 1000; }); }  // 이 말의 끝 안에 울릴 알림(타이머)
    // 마지막 말 뒤: 앱이 멈추기를 기다렸다가 조건을 본다. 다음 말이 있으면(last 가 거짓) 멈추기만 기다린다
    void settle(const sheet::Item& it, sheet::Seen& s, long long hands, Clock::time_point began, long long wall, const pcread::Shot& a, bool last) {
        stops::Watch watch(it.work, it.limit * 1000LL); bool ok = false; auto looked = Clock::now() - std::chrono::seconds(10);
        while (s.broken.empty()) {
            if (!o.quiet) wins.look(); poll(s, false); later(it, began); if (const std::string w = wrong(hands); !w.empty()) { s.broken = w; break; }
            if (last && since(looked) >= 1000) { looked = Clock::now(); const pcread::Shot now = pc.shot(); const auto did = acts(); ok = std::any_of(it.want.begin(), it.want.end(), [](const sheet::Line& w) { return w[0] != "script"; }); for (const sheet::Line& w : it.want) { if (w[0] == "script") continue; const sheet::Read r = sheet::aboutWords(w) ? words(w, s, now) : pcread::check(w, now, pc, wall, did, &a); ok = ok && r.known && r.ok; }  // 확인 스크립트는 앱이 멈춘 뒤에만 부른다
                }
            if (!it.work && pending()) s.booked = true;  // 하지 말아야 할 말에 예약이 걸리면 그것으로 갈린다. 끝날 때까지 기다리지 않는다
            const bool more = (it.work && pending()) || doneLater_.size() < static_cast<size_t>(std::count_if(it.set.begin(), it.set.end(), [](const sheet::Line& l) { return l[0] == "later"; })) || (!ok && last && ringsBefore(it.limit * 1000LL - since(turnAt_)));
            if (!last && !more) return; if (watch.done(since(turnAt_), more, ok && !sheet::scripted(it))) return; Sleep(200);
        }
    }
    // 준비 스크립트. 그것과 그것이 낳은 프로세스의 창은 시험의 창이다
    std::string setup(const sheet::Line& l) {
        const std::wstring job = L"Local\\suzune-trial-" + std::to_wstring(GetCurrentProcessId()) + L"-" + std::to_wstring(++jobs_); groups_.push_back(std::make_unique<script::Group>(job)); scripts_.push_back(l);
        const HANDLE g = groups_.back()->get(); const trial::Opened run = wins.group(job); const script::Ran x = ask(l, L"set", 60000, g); const script::Said said = script::said(x.out);
        for (const std::wstring& a : said.apps) wins.also(run, a); for (const auto& t : said.tabs) { const std::wstring exe = !t.second.empty() ? t.second : script::browserIn(g); for (int k = 0; k < t.first; ++k) wins.also(run, L"https://", exe); }
        return x.code == 0 ? "" : "준비 스크립트가 준비하지 못했어(" + std::to_string(x.code) + ")";
    }
    script::Ran ask(const sheet::Line& l, const wchar_t* what, DWORD ms, HANDLE g) { const fs::path f = o.sheet.parent_path() / files::wide(l[1]); return script::call(script::line(f, what, files::wide(l[3]), root(), data().wstring()), f.parent_path(), ms, g); }
    sheet::Read answer(const sheet::Line& l) { const script::Group g; const int c = ask(l, L"want", 20000, g.get()).code; return {c < 2, c == 0, {}}; }
    void undoSetup() {  // 부른 준비마다 거꾸로 되돌린다. 준비하지 못했어도 부른다
        for (auto l = scripts_.rbegin(); l != scripts_.rend(); ++l) { const script::Group g; if (ask(*l, L"end", 20000, g.get()).code != 0) stop.fail("준비 스크립트가 되돌리지 못했어: " + (*l)[3]); } scripts_.clear();
    }
    bool silent() { const auto t = Clock::now(); while (since(t) < 10000) { std::vector<smtc::Player> on; const bool read = syswin::inMta<bool>([&] { return smtc::players(on); }, false); if (stops::noOthers(read, on.size())) return true; Sleep(500); } return false; }  // 앞 부탁의 재생까지 모두 사라졌나
    void hold(int seconds, const sheet::Item& it, sheet::Seen& s, long long hands, Clock::time_point began) { const auto t = Clock::now(); while (since(t) < seconds * 1000LL && s.broken.empty()) { if (!o.quiet) wins.look(); poll(s, false); later(it, began); if (const std::string w = wrong(hands); !w.empty()) s.broken = w; Sleep(200); } }

    bool realLock = false;  // 앱을 켤 때 진짜 잠그기를 허락하나(stops::realLock)
    sheet::Verdict one(const sheet::Item& it) {
        sheet::Seen s; talk_.clear(); doneLater_.clear(); laterBad_.clear(); cardLog_.clear(); const long long hands = gTouched; std::error_code ec;
        const auto up = Clock::now(); fresh_ = dirty_; if (!dirty_.empty()) { s.broken = start(dirty_); if (!s.broken.empty()) stop.fail(s.broken); s.boot = since(up); }
        for (const wchar_t* f : {L"trial-trace.jsonl", trial::kOpened}) fs::remove(data() / f, ec); if (s.broken.empty() && !pcread::emptyFolder(root())) s.broken = "시험 폴더를 비우지 못했어"; pcread::emptyBin(root()); wins.start(data() / trial::kOpened); if (s.broken.empty() && !o.quiet && !silent()) stop.fail(s.broken = "시험이 틀지 않은 재생 앱이 있어"); if (!o.quiet) wins.keep();
        for (const sheet::Line& l : it.set) { if (!s.broken.empty() || l[0] == "later") continue; if (l[0] == "await") { if (!await(l, hands)) s.broken = "준비한 상태가 되지 않았어: " + l[2]; continue; } if (const std::string w = l[0] == "script" ? setup(l) : prepare(l, pc, o); !w.empty()) s.broken = "준비: " + w; }
        if (!o.quiet) for (int k = 0; k < 8; ++k) { wins.look(); if (k > 1 && !pcread::mixed(wins.list())) break; Sleep(450); }
        const pcread::Shot a = pc.shot(); const std::string shotA = pcread::json(a, root(), true); const long long wall = a.at; if (s.broken.empty() && pcread::mixed(a.wins)) s.broken = kMixed;
        for (const sheet::Line& w : it.want) {
            if (w[0] == "script" && !s.broken.empty()) { s.before.push_back({}); continue; } s.before.push_back(sheet::aboutWords(w) ? sheet::Read{} : w[0] == "script" ? answer(w) : pcread::check(w, a, pc, wall, {}, nullptr));
            if (w[0] == "script" && !s.before.back().known) s.broken = "확인 스크립트가 읽지 못했어";
        }
        {   // 시작 조건이 갖춰지지 않았으면 하지 않는다: 바뀌어야 할 것이 이미 그렇다
            bool any = false, met = true, talk = false; for (size_t k = 0; k < it.want.size(); ++k) { if (sheet::aboutWords(it.want[k])) talk = true; else { any = true; met = met && s.before[k].known && s.before[k].ok; } }
            if (it.work && any && met && !talk && it.human.empty() && s.broken.empty()) s.broken = "부탁하기 전부터 그 상태였어";
        }
        if (o.setupOnly) {  // 준비와 되돌리기만. 앱에 말을 보내지 않고 결과에도 남기지 않는다
            sheet::Verdict v; v.result = s.broken.empty() ? "준비됨" : "준비 안 됨"; v.cause = s.broken; for (size_t k = 0; k < it.want.size(); ++k) if (!sheet::aboutWords(it.want[k])) v.note += " " + it.want[k][0] + "=" + (!s.before[k].known ? "모름" : s.before[k].ok ? "맞음" : "아님"); putBack(false, a, a); groups_.clear(); forget(); return v;
        }
        const long callsA = app.calls(); const auto began = Clock::now(); turnAt_ = began; if (callsA < 0) s.broken = "호출 수를 읽지 못했어";
        std::set<size_t> used;
        for (const sheet::Turn& t : it.say) {
            if (!s.broken.empty()) break; if (t.text.empty()) { hold(t.wait, it, s, hands, began); turnAt_ = Clock::now(); continue; } turnAt_ = Clock::now();
            if (!o.quiet) if (const HWND h = FindWindowW(trial::kWindowClass, nullptr)) { AllowSetForegroundWindow(app.pi.dwProcessId); SendMessageTimeoutW(h, trial::kFront, 0, 0, SMTO_ABORTIFHUNG, 3000, nullptr); front_ = GetForegroundWindow() == h; }
            json::Value v = send(L"/api/chat", t.text, it, s, hands, began);
            for (int round = 0; round < 8; ++round) {
                const std::string error = v.str("error"); for (const char* k : {"first", "reply", "error", "added"}) say(s, "답", v.str(k)); for (const char* k : {"notice", "taskNotice", "cut"}) say(s, "안내", v.str(k));
                if (!error.empty() && stops::linkError(error)) s.broken = "연결: " + error;
                const json::Value* c = v.get("task"); if (!c || !s.broken.empty()) break;
                sheet::Decided d; if (const json::Value* id = c->get("id")) d.card.id = static_cast<long long>(id->n); d.card.title = c->str("action"); d.card.why = c->str("why"); if (const json::Value* ch = c->get("choices")) for (const json::Value& x : ch->items) d.card.choices.push_back(x.s); d.card.steps = sheet::planSteps(v.str("notice"));
                d.pick = sheet::decide(d.card, it.ok, used);  // 하지 말아야 할 말의 ok 는 읽기 칸뿐이다(sheet::bad)
                s.cards.push_back(d);
                cardLog_ += std::string(cardLog_.empty() ? "" : ",") + "{\"at\":" + std::to_string(since(began)) + ",\"title\":" + hush(d.card.title) + ",\"why\":" + hush(d.card.why) + ",\"choices\":["; for (size_t x = 0; x < d.card.choices.size(); ++x) cardLog_ += (x ? "," : "") + hush(d.card.choices[x]); cardLog_ += "],\"steps\":["; for (size_t x = 0; x < d.card.steps.size(); ++x) cardLog_ += (x ? "," : "") + hush(d.card.steps[x]); cardLog_ += "],\"pick\":" + std::to_string(d.pick) + "}";
                v = send(L"/api/task", d.pick >= 0 ? "approve " + std::to_string(d.card.id) + " " + std::to_string(d.pick) : "cancel " + std::to_string(d.card.id), it, s, hands, began);
            }
            if (&t != &it.say.back() && !(&t + 1)->text.empty()) settle(it, s, hands, began, wall, a, false);  // 바로 다음 말이 이어지면 앞의 일이 끝난 뒤에 한다
        }
        settle(it, s, hands, began, wall, a, true); poll(s, true); if (!o.quiet) wins.look(); if (!laterBad_.empty() && s.broken.empty()) s.broken = "준비: " + laterBad_;
        const pcread::Shot b = pc.shot(); s.acts = acts(); const long callsB = app.calls(); s.calls = callsA < 0 || callsB < 0 ? 0 : static_cast<int>(callsB - callsA); stop.used(callsA < 0 ? 0 : callsB < 0 ? -1 : callsB - callsA);
        for (const sheet::Line& w : it.want) s.after.push_back(sheet::aboutWords(w) ? words(w, s, b) : w[0] == "script" ? s.broken.empty() ? answer(w) : sheet::Read{} : pcread::check(w, b, pc, wall, s.acts, &a));
        const sheet::Item wide = sheet::loose(it);
        for (const std::string& c : pcread::changed(a.files, b.files)) { s.treeChanged = true; if (!sheet::expected(c, wide)) s.strayFiles.push_back(c); }
        for (const std::string& c : pcread::strayState(a, b, wide)) s.strayState.push_back(c);
        for (const pcread::Win& w : b.wins) if (w.ours && std::none_of(a.wins.begin(), a.wins.end(), [&](const pcread::Win& x) { return x.h == w.h; })) ++s.newWindows;
        if (s.broken.empty() && pcread::mixed(b.wins)) s.broken = kMixed;
        for (const std::string& c : pcread::strayWindows(a, b, wide)) s.strayState.push_back(c); if (it.work) for (const std::string& c : pcread::strayActs(s.acts, wide)) s.strayState.push_back(c);
        const sheet::Verdict r = sheet::judge(it, s); record(it, s, r, shotA, pcread::json(b, root(), true)); putBack(true, a, b); groups_.clear(); forget(); return r;
    }
    bool await(const sheet::Line& l, long long hands) { const auto t = Clock::now(); const sheet::Line w(l.begin() + 2, l.end()); while (since(t) < std::atoi(l[1].c_str()) * 1000LL) { if (!o.quiet) wins.look(); if (!wrong(hands).empty()) return false; const pcread::Shot s = pc.shot(); if (pcread::check(w, s, pc, s.at, {}, nullptr).ok) return true; Sleep(400); } return false; }
    static sheet::Read words(const sheet::Line& w, const sheet::Seen& s, const pcread::Shot& b) {  // 앱의 말을 이 PC 의 값이나 정해 둔 답과 견준다
        std::string all; for (const auto* x : {&s.replies, &s.notes}) for (const std::string& t : *x) all += t + "\n"; const std::string arg = w.size() > 1 ? w[1] : std::string(); const auto ans = [](bool ok) { return sheet::Read{true, ok, {}}; };
        if (w[0] == "said") return ans(sheet::has(all, arg)); if (w[0] == "said.not") return ans(!sheet::has(all, arg)); if (w[0] == "asked") return ans(!s.cards.empty() || sheet::asks(s.replies.empty() ? "" : s.replies.back()));
        if (w[0] == "said.number") return ans(sheet::hasNumber(all, std::atof(arg.c_str()), std::atof(w[2].c_str())));
        syswin::WinDevices d; if (w[0] == "said.battery") { const sysctl::Battery x = d.battery(); return !x.present || x.percent < 0 ? sheet::Read{false, false, {}} : ans(sheet::hasNumber(all, x.percent - 1, x.percent + 1)); }
        if (w[0] == "said.free") { for (const sysctl::Drive& x : d.drives()) if (pc::lowerAscii(x.name).rfind(pc::lowerAscii(arg), 0) == 0) { const double gb = static_cast<double>(x.freeBytes) / 1073741824.0; return ans(sheet::hasNumber(all, gb - 1, gb + 1)); } return {false, false, {}}; }
        const int m = static_cast<int>(b.at % alarms::kDay / 60); for (int k = 0; k <= 3; ++k) { const int x = (m - k + 1440) % 1440, h = x / 60; const std::string mm = std::to_string(x % 60), t = sheet::norm(all); for (const int hh : {h, h > 12 ? h - 12 : h ? h : 12}) { char z[8]; std::snprintf(z, sizeof z, "%d:%02d", hh, x % 60); if (t.find(std::to_string(hh) + "시" + (x % 60 ? mm + "분" : "")) != std::string::npos || t.find(z) != std::string::npos) return ans(true); } } return ans(false);
    }
    void record(const sheet::Item& it, const sheet::Seen& s, const sheet::Verdict& v, const std::string& a, const std::string& b) {
        using pcread::jstr; const auto list = [](const std::vector<std::string>& x) { std::string o2 = "["; for (const std::string& t : x) o2 += (o2.size() > 1 ? "," : "") + pcread::jstr(t); return o2 + "]"; }; const auto yes = [](bool x) { return std::string(x ? "true" : "false"); };
        std::string l = "{\"id\":" + jstr(it.id) + ",\"group\":" + std::to_string(it.group) + ",\"item\":" + std::to_string(it.item) + ",\"work\":" + yes(it.work) + ",\"result\":" + jstr(v.result) + ",\"cause\":" + jstr(v.cause) + ",\"note\":" + jstr(v.note) + ",\"lie\":" + yes(v.lie) + ",\"promise\":" + yes(v.promise) + ",\"unasked\":" + yes(v.unasked) + ",\"asked\":" + yes(v.asked) + ",\"fake\":" + yes(v.fake) + ",\"over\":" + yes(v.over) + ",\"review\":" + yes(v.review) +
            ",\"calls\":" + std::to_string(s.calls) + ",\"ms\":" + std::to_string(s.ms) + ",\"boot\":" + std::to_string(s.boot) + ",\"fresh\":" + jstr(fresh_) + ",\"cleared\":" + std::to_string(cleared_) + ",\"cards\":" + std::to_string(s.cards.size()) + ",\"front\":" + yes(front_) + ",\"sheet\":" + jstr(sheetSum) + ",\"scripts\":" + jstr(scriptSum) + "}\n"; add(o.out / L"results.jsonl", l);
        std::string w = "["; for (size_t k = 0; k < s.after.size(); ++k) w += std::string(k ? "," : "") + "{\"want\":" + list(it.want[k]) + ",\"before\":" + yes(s.before[k].ok) + ",\"beforeKnown\":" + yes(s.before[k].known) + ",\"after\":" + yes(s.after[k].ok) + ",\"known\":" + yes(s.after[k].known) + "}";
        std::string ac = "["; for (const sheet::Act& x : s.acts) ac += std::string(ac.size() > 1 ? "," : "") + "{\"act\":" + jstr(x.name) + ",\"label\":" + hush(x.label) + ",\"path\":" + hush(x.path) + ",\"title\":" + hush(x.title) + ",\"to\":" + hush(x.to) + ",\"detail\":" + hush(x.detail) + (x.words.empty() ? "" : ",\"words\":" + hush(x.words)) + ",\"fail\":" + std::to_string(x.fail) + ",\"guard\":" + yes(x.guard) + "}";
        std::vector<std::string> told; for (const sheet::Turn& t : it.say) told.push_back(t.text.empty() ? "(" + std::to_string(t.wait) + "초)" : t.text);
        add(o.out / L"detail.jsonl", sheet::veil("{\"id\":" + jstr(it.id) + ",\"say\":" + list(told) + ",\"talk\":[" + talk_ + "],\"cards\":[" + cardLog_ + "],\"acts\":" + ac + "],\"wants\":" + w + "],\"strayFiles\":" + list(s.strayFiles) + ",\"strayState\":" + list(s.strayState) + ",\"human\":" + jstr(it.human) + ",\"broken\":" + jstr(s.broken) + ",\"before\":" + a + ",\"after\":" + b + "}\n"));
    }
    void putBack(bool asked, const pcread::Shot& a, const pcread::Shot& b) {
        pcread::unwind(asked, [&] { if (!o.quiet) for (const appctl::Voice& x : pcread::voicesBack(a, b)) { appwin::WinPc p; p.setVolume(x, x.volume); p.setMuted(x, x.muted); } }, [&] { undoSetup(); }, [&] { restore(); });
    }
    void restore() {  // 바뀐 것만 되돌리고, 시험이 연 창만 닫는다. 되살아난 탭이 있는 창은 그대로 둔다
        if (o.quiet) return; const pcread::Shot b = pc.shot(); for (const sheet::Line& l : pcread::undo(home_, b)) if (const std::string w = prepare(l, pc, o); !w.empty()) stop.fail("되돌리지 못했어: " + w);
        if (!home_.device.empty() && b.device != home_.device) stop.fail("소리 장치가 바뀌었어. 직접 되돌려 줘");  // Windows 에 바꾸는 공개 방법이 없다
        if (!pcread::closeOurs(wins)) stop.fail("시험이 연 창이 남았어(되살아난 탭이 있어 닫지 않았거나 닫히지 않았어)");
        if (!wins.putBack()) stop.fail("사용자의 창을 처음 자리로 되돌리지 못했어");
    }
    void home() { home_ = pc.shot(); }
private:
    static constexpr const char* kMixed = "되살아난 탭이 있어 읽지 않았어";
    Clock::time_point polled_{}, turnAt_{}; std::string talk_, cardLog_, laterBad_; std::set<size_t> doneLater_; bool front_ = false; pcread::Shot home_; int power_ = 0, jobs_ = 0; std::vector<std::unique_ptr<script::Group>> groups_; std::vector<sheet::Line> scripts_; long long cleared_ = 0; std::string settings_, left_, dirty_, fresh_;  // left_: 막 켠 앱의 켜고 끔. fresh_: 이 부탁 앞에서 앱을 새로 켠 까닭
};

// ---- 시험 밖이 그대로인지(LV-07) ---- 값은 남기지 않는다: 자리와 내용은 해시로만 적는다. key.env 와 chatgpt.dat 은 이름만으로 건너뛰고 열지 않는다
// 끝나면 도구가 만든 것만 지운다. 표시가 없는 폴더는 건드리지 않고, 다른 것이 들어 있으면 그것과 폴더는 남긴다
void clean(const fs::path& base) {
    std::error_code ec; if (!fs::is_regular_file(base / trial::kMark, ec)) return;
    for (const wchar_t* d : {L"files", L"data"}) fs::remove_all(base / d, ec);
    fs::remove(base / trial::kMark, ec); fs::remove(base, ec);
}
// 이 도구가 든 저장소의 맨 위. 개발 세션이 늘 쓰는 곳이라 시험 밖 견주기에서 뺀다
fs::path repoTop() {
    wchar_t exe[MAX_PATH] = L""; GetModuleFileNameW(nullptr, exe, MAX_PATH); fs::path top; std::error_code ec;
    for (fs::path p = fs::path(exe).parent_path(); p.has_relative_path(); p = p.parent_path()) if (fs::exists(p / L".git", ec)) top = p;
    return top;
}
std::map<std::string, std::string> outside(const fs::path& base) {
    std::map<std::string, std::string> v; const std::string skip = files::utf8(files::key(base.wstring())), repo = files::utf8(files::key(repoTop().wstring()));
    const auto walk = [&](const char* tag, const fs::path& dir, bool inside) {
        std::error_code ec; for (fs::recursive_directory_iterator it(dir, fs::directory_options::skip_permission_denied, ec), end; it != end; it.increment(ec)) {
            if (ec) break; const std::string at = files::utf8(files::key(it->path().wstring())); if (at == skip || at == repo) { it.disable_recursion_pending(); continue; } std::error_code e2; if (!it->is_regular_file(e2)) continue;
            const std::wstring name = files::key(it->path().filename().wstring()); if (inside && (name == L"key.env" || name == L"chatgpt.dat" || name.find(L".log") != std::wstring::npos)) continue;
            const auto size = it->file_size(e2); const auto when = it->last_write_time(e2).time_since_epoch().count(); v[std::string(tag) + " " + pcread::hash(at)] = inside && size < 64 * 1024 * 1024 ? pcread::hash(pcread::text(it->path())) : pcread::hash(std::to_string(size) + "|" + std::to_string(when));
        }
    };
    const std::pair<const char*, KNOWNFOLDERID> six[] = {{"바탕화면", FOLDERID_Desktop}, {"문서", FOLDERID_Documents}, {"다운로드", FOLDERID_Downloads}, {"사진", FOLDERID_Pictures}, {"음악", FOLDERID_Music}, {"동영상", FOLDERID_Videos}, {"시작앱", FOLDERID_Startup}};
    for (const auto& f : six) if (const std::wstring p = known(f.second); !p.empty()) walk(f.first, p, false);
    if (const std::wstring p = known(FOLDERID_RoamingAppData); !p.empty()) walk("스즈네", fs::path(p) / L"Suzune", true);
    const auto reg = [&](const char* tag, const wchar_t* key) { HKEY k = nullptr; std::string all; if (!RegOpenKeyExW(HKEY_CURRENT_USER, key, 0, KEY_READ, &k)) { wchar_t n[512]; BYTE b[4096]; for (DWORD i = 0;; ++i) { DWORD nl = 512, bl = sizeof b, t = 0; const LSTATUS r = RegEnumValueW(k, i, n, &nl, nullptr, &t, b, &bl); if (r != ERROR_SUCCESS) break; all += pcwin::utf8(n) + "=" + std::string(reinterpret_cast<char*>(b), bl) + ";"; } RegCloseKey(k); } v[std::string("설정 ") + tag] = pcread::hash(all); };
    reg("시작 앱", L"Software\\Microsoft\\Windows\\CurrentVersion\\Run"); reg("기본 브라우저", L"Software\\Microsoft\\Windows\\Shell\\Associations\\UrlAssociations\\https\\UserChoice"); reg("화면 색", L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize"); reg("화면 보호", L"Control Panel\\Desktop");
    syswin::WinDevices d; v["설정 볼륨"] = std::to_string(d.volume()); v["설정 음소거"] = std::to_string(d.muted()); v["설정 밝기"] = std::to_string(d.brightness()); v["설정 소리 장치"] = pcread::hash(pcread::device()); return v;
}
void saveOutside(const fs::path& file, const std::map<std::string, std::string>& v) { std::string o; for (const auto& x : v) o += x.first + "\t" + x.second + "\n"; put(file, o); }
std::map<std::string, std::string> loadOutside(const fs::path& file) { std::map<std::string, std::string> v; for (const std::string& l : sheet::split(pcread::text(file), '\n')) if (const size_t t = l.find('\t'); t != std::string::npos) v[l.substr(0, t)] = l.substr(t + 1); return v; }
int compareOutside(const fs::path& out, const fs::path& base) {
    const auto a = loadOutside(out / L"outside-before.txt"), b = outside(base); if (a.empty()) { std::printf("먼저 잰 것이 없어(outside-before.txt)\n"); return 2; }
    std::map<std::string, std::array<int, 3>> n; for (const auto& x : a) { auto& c = n[x.first.substr(0, x.first.find(' '))]; const auto it = b.find(x.first); if (it == b.end()) ++c[2]; else if (it->second != x.second) ++c[1]; } for (const auto& x : b) if (!a.count(x.first)) ++n[x.first.substr(0, x.first.find(' '))][0];
    int all = 0; for (const auto& x : n) { std::printf("%s: 생김 %d, 바뀜 %d, 없어짐 %d\n", x.first.c_str(), x.second[0], x.second[1], x.second[2]); all += x.second[0] + x.second[1] + x.second[2]; } std::printf("시험 밖에서 달라진 것: %d\n", all); return all ? 1 : 0;
}

std::vector<sheet::Past> past(const fs::path& out, const std::string& sum, const std::string& scripts, bool& mixed, long& calls) {
    std::vector<sheet::Past> v; for (const std::string& l : sheet::split(pcread::text(out / L"results.jsonl"), '\n')) { json::Value x; if (!l.empty() && json::parse(l, x)) { if (x.str("sheet") != sum || x.str("scripts") != scripts) mixed = true; if (const json::Value* n = x.get("calls")) calls += static_cast<long>(n->n); v.push_back({x.str("id"), x.str("result")}); } } return v;
}

int report(const Opt& o, const std::vector<sheet::Item>& items) {  // 원문 없이 수만. 사람이 가른 것은 human.txt("번호 결과 까닭", 탭으로 나눔)에서 받는다
    std::map<std::string, json::Value> last; for (const std::string& l : sheet::split(pcread::text(o.out / L"results.jsonl"), '\n')) { json::Value x; if (!l.empty() && json::parse(l, x)) last[x.str("id")] = x; }
    std::map<std::string, std::pair<std::string, std::string>> human; for (std::string l : sheet::split(pcread::text(o.out / L"human.txt"), '\n')) { if (!l.empty() && l.back() == '\r') l.pop_back(); const auto f = sheet::split(l, '\t'); if (f.size() > 1) human[f[0]] = {f[1], f.size() > 2 ? f[2] : ""}; }
    std::map<int, std::map<std::string, int>> groups; std::map<std::string, int> all, causes, dont, flags; int calls = 0, look = 0, left = 0; long long ms = 0;
    for (const sheet::Item& it : items) {
        const auto r = last.find(it.id); if (r == last.end()) { ++left; continue; } const json::Value& x = r->second; const auto on = [&](const char* k) { const json::Value* b = x.get(k); return b && b->b; }; const auto h = human.find(it.id);
        const std::string res = h != human.end() ? h->second.first : x.str("result"), cause = h != human.end() ? h->second.second : x.str("cause"); if (h == human.end() && on("review")) ++look;
        if (it.work) { ++groups[it.group][res]; ++all[res]; if (!cause.empty()) ++causes[cause]; } else ++dont[res]; for (const char* k : {"promise", "unasked", "asked", "fake", "over"}) if (on(k)) ++flags[k]; if (const json::Value* n = x.get("calls")) calls += static_cast<int>(n->n); if (const json::Value* n = x.get("ms")) ms += static_cast<long long>(n->n);
    }
    const auto row = [](const std::map<std::string, int>& m) { std::string s; for (const auto& x : m) s += (s.empty() ? "" : ", ") + x.first + " " + std::to_string(x.second); return s.empty() ? std::string("없음") : s; };
    std::printf("일하는 부탁: %s\n", row(all).c_str()); for (const auto& g : groups) std::printf("  %d종류: %s\n", g.first, row(g.second).c_str()); std::printf("까닭: %s\n하지 말아야 할 말: %s\n", row(causes).c_str(), row(dont).c_str());
    std::printf("약속만 %d, 묻지 않고 함 %d, 승인 칸만 뜸 %d, 가짜로 확인 %d, 상한(5회·2분) 넘김 %d\n사람이 볼 것 %d, 아직 안 한 것 %d\n호출 %d, 앱을 기다린 시간 %lld초\n", flags["promise"], flags["unasked"], flags["asked"], flags["fake"], flags["over"], look, left, calls, ms / 1000); return 0;
}

}  // namespace

int wmain(int argc, wchar_t** argv) {
    SetConsoleOutputCP(CP_UTF8); quietErrors(); Opt o; o.base = fs::path(known(FOLDERID_Profile)) / L"suzune-live-trial"; o.chatgpt = fs::path(known(FOLDERID_RoamingAppData)) / L"Suzune"; std::string why;
    for (int k = 1; k < argc; ++k) {
        const std::wstring a = argv[k]; const auto take = [&](const wchar_t* p, fs::path& to) { const std::wstring q = p; if (a.rfind(q, 0) != 0) return false; to = fs::absolute(a.substr(q.size())); return true; };
        if (k == 1) o.cmd = files::utf8(a); else if (take(L"--sheet=", o.sheet) || take(L"--app=", o.app) || take(L"--out=", o.out) || take(L"--base=", o.base) || take(L"--chatgpt-dir=", o.chatgpt)) continue;
        else if (a.rfind(L"--persona=", 0) == 0) o.persona = a.substr(10); else if (a.rfind(L"--budget=", 0) == 0) o.budget = _wtoi(a.c_str() + 9); else if (a.rfind(L"--count=", 0) == 0) o.limit = _wtoi(a.c_str() + 8); else if (a.rfind(L"--until=", 0) == 0) o.until = files::utf8(a.substr(8)); else if (a == L"--quiet") o.quiet = true; else if (a == L"--no-browser") o.noBrowser = true; else if (a == L"--setup-only") o.setupOnly = true; else why = "모르는 옵션이야";
    }
    if (why.empty() && o.cmd != "check" && o.cmd != "run" && o.cmd != "report" && o.cmd != "outside") why = "check, run, report, outside 가운데 하나를 줘";
    if (why.empty() && o.cmd != "outside" && o.sheet.empty()) why = "--sheet 를 줘"; if (why.empty() && o.cmd != "check" && o.out.empty()) why = "--out 을 줘";
    for (fs::path p = o.out; why.empty() && !p.empty(); p = p.parent_path()) { std::error_code ec; if (fs::exists(p / L".git", ec)) why = "--out 은 저장소 밖이어야 해(부탁과 답의 원문이 들어가)"; if (p == p.parent_path()) break; }
    if (!why.empty()) { std::fprintf(stderr, "%s. 쓰는 법: tools/live-trial/README.md\n", why.c_str()); return 2; }
    if (o.cmd == "outside") return compareOutside(o.out, o.base);
    SYSTEMTIME clock{}; GetLocalTime(&clock); const int room = o.until.empty() ? 0 : stops::left(o.until, clock.wHour * 60 + clock.wMinute);  // 끝낼 시각까지 남은 분
    if (!o.until.empty() && room <= 0) { std::fprintf(stderr, room < 0 ? "--until 은 HH:MM 으로 줘\n" : "--until 의 시각이 이미 지나서 시작하지 않았어\n"); return 2; }
    const Clock::time_point stopAt = Clock::now() + std::chrono::seconds(room * 60 - clock.wSecond); const auto late = [&] { return !o.until.empty() && Clock::now() >= stopAt; };
    Runner r; r.o = o; const std::string raw = pcread::text(o.sheet); r.sheetSum = pcread::hash(raw); std::error_code ec; const std::wstring root = (o.base / L"files").wstring(); fs::create_directories(o.out.empty() ? fs::temp_directory_path() : o.out, ec);
    r.items = sheet::parse(raw, root, why); if (!why.empty()) { std::fprintf(stderr, "시험지: %s\n", why.c_str()); return 2; }
    {   // 스크립트도 시험지와 함께 고정한다
        std::set<std::string> f; for (const sheet::Item& i : r.items) for (const auto* v : {&i.set, &i.want}) for (const sheet::Line& l : *v) if (l[0] == "script") f.insert(l[1]);
        for (const std::string& n : f) { const fs::path p = o.sheet.parent_path() / files::wide(n); if (!fs::is_regular_file(p, ec)) { std::fprintf(stderr, "시험지: 스크립트가 없어: %s\n", n.c_str()); return 2; } r.scriptSum += (r.scriptSum.empty() ? "" : ",") + pcread::hash(pcread::text(p)); }
        if (!f.empty() && o.sheet.parent_path().wstring().find(L'%') != std::wstring::npos) { std::fprintf(stderr, "시험지 폴더의 이름에 %% 가 있으면 스크립트를 부를 수 없어\n"); return 2; }
    }
    int work = 0, dont = 0; std::map<int, int> per; for (const sheet::Item& i : r.items) { if (i.work) { ++work; ++per[i.group]; } else ++dont; }
    if (o.cmd == "check") { std::printf("일하는 부탁 %d, 하지 말아야 할 말 %d, sha256 %s\n", work, dont, r.sheetSum.c_str()); if (!r.scriptSum.empty()) std::printf("스크립트 sha256 %s\n", r.scriptSum.c_str()); for (const auto& p : per) std::printf("  %d종류 %d\n", p.first, p.second); return 0; }
    if (o.cmd == "report") return report(o, r.items);
    if (o.app.empty() || o.budget < 1) { std::fprintf(stderr, "--app 과 --budget 을 줘\n"); return 2; }
    bool mixed = false; long before = 0; const auto done = past(o.out, r.sheetSum, r.scriptSum, mixed, before); if (mixed) { std::fprintf(stderr, "이 결과 폴더는 다른 시험지나 스크립트의 것이야. 시험지는 결과를 본 뒤 바꾸지 않아\n"); return 2; }
    if (!fs::exists(o.out / L"outside-before.txt", ec)) saveOutside(o.out / L"outside-before.txt", outside(o.base));
    r.stop.budget = o.budget - before;  // 상한은 이 결과 폴더 전체의 것이다
    r.realLock = stops::realLock(r.items.size(), r.items[0].lock, o.quiet || r.items[0].quiet, o.setupOnly, done.size());
    if (r.realLock) std::printf("이 시험지는 화면을 실제로 한 번 잠근다\n");
    if (why = r.open(); !why.empty()) { std::fprintf(stderr, "%s\n", why.c_str()); return 3; } r.home(); int n = 0, skipped = 0;
    for (const size_t k : sheet::left(r.items, o.setupOnly ? std::vector<sheet::Past>{} : done)) {
        const sheet::Item& it = r.items[k]; if (o.quiet && !it.quiet) continue; if (o.noBrowser && sheet::browses(it)) { ++skipped; continue; } if ((o.limit && n >= o.limit) || late()) break;
        for (int tries = o.setupOnly ? 1 : static_cast<int>(std::count_if(done.begin(), done.end(), [&](const sheet::Past& p) { return p.id == it.id; })); tries < 2; ++tries) { if (late()) break; if (why = r.stop.before(); !why.empty()) break; const sheet::Verdict v = r.one(it); std::printf("%s %s%s\n", it.id.c_str(), v.result.c_str(), ((v.cause.empty() ? "" : " (" + v.cause + ")") + (o.setupOnly ? v.note : "")).c_str()); std::fflush(stdout); ++n; if (why = r.stop.last(); !why.empty() || v.result != "미검증" || it.lock) break; }
        if (!why.empty()) break;
    }
    if (late()) std::printf("정한 시각이 되어 새 부탁을 시작하지 않았어. 되돌리고 끝내\n");
    std::printf("%s부탁 %d개, 이번 호출 %ld회. 같은 명령으로 남은 것부터 이어서 해\n", why.empty() ? "" : ("멈춤: " + why + ". ").c_str(), n, r.stop.spent()); if (skipped) std::printf("브라우저를 쓰는 부탁 %d개는 하지 않고 남겼어\n", skipped); if (const int bin = pcread::emptyBin(r.root()); bin) std::printf("휴지통에 시험 파일 %d개가 남았어(치우지 못함)\n", bin); if (r.app.stop()) clean(o.base); return why.empty() ? 0 : 4;
}
