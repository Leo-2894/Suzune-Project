// 실제 앱 실행·창 전면화(Issue #121 PC-06). 시작 메뉴에서 앱을 찾아 실제로 열고, 그 앱 창이 뜬 것과 앞으로 가져온 것을 확인한 뒤 이 시험이 연 창만 닫는다.
// - 시험 전부터 그 앱의 창이 열려 있으면(사용자가 쓰는 중) 그 앱은 건너뛴다. 사용자 창은 닫거나 조작하지 않는다.
// - 브라우저는 주소 없이 연다. 창 제목과 읽은 글은 콘솔에 찍지 않는다.
// - 종류(일반 Win32·스토어 UWP·브라우저·Electron)마다 후보 이름을 차례로 찾는다. SUZUNE_PC_REQUIRE(쉼표로 구분한 종류)에 든 종류는 하나도 못 하면 실패다(CI).
//   SUZUNE_PC_ONE 을 주면 종류마다 처음 시도한 후보 하나만 연다(개발 PC 에서 예고한 앱만 열 때).
//   창 읽기(Issue #121 ③): 별도 프로세스의 시험 창(알려진 글·암호 칸)을 읽고, 연 앱 창이 맨 앞일 때 그 창을 읽는다. 읽은 글은 찍지 않고 글자 수만 찍는다.
//   SUZUNE_PC_NOREAD(쉼표로 구분한 종류)에 든 종류는 읽지 않는다(개발 PC 에서 사용자 탭·폴더가 복원될 수 있는 브라우저·Electron).
//   SUZUNE_PC_ELECTRON 에 시작 메뉴 이름을 주면 그 앱을 Electron 후보로 쓴다(CI 가 시험용으로 설치한 앱).
//   암호 칸(Issue #126 범위 0-1): SUZUNE_PC_SECRET(edge,vscode)에 든 앱을 임시 프로필로 따로 띄워(사용자 창·탭·설정과 섞이지 않는다) 시험용 암호 칸을 읽고,
//   알려진 글은 읽고 암호 값은 읽지 않는지 본다. 이 시험이 띄운 프로세스와 그 하위 프로세스만 닫는다. SUZUNE_PC_VSCODE 에 Code.exe 경로를 줄 수 있다(CI).
//   출처 열기(Issue #126 범위 0-5): SUZUNE_PC_SOURCE 가 있으면 제품의 openUrl 로 이 시험의 로컬 주소를 기본 브라우저로 열고, 그 주소에 요청이 오는지 본다.
//   SUZUNE_PC_SOURCE=close 이면 시험 전에 없던 창을 닫는다(CI 전용. 개발 PC 에서는 사용자 브라우저의 탭으로 열릴 수 있어 닫지 않는다).
// 사용: pcwin_live_tests [--list]   --list 는 앱을 열지 않고 시작 메뉴 목록의 종류별 개수만 찍는다.
#include <winsock2.h>  // pcwin.hpp 의 windows.h 보다 먼저
#include <ws2tcpip.h>
#include <tlhelp32.h>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <set>
#include <string>
#include <vector>
#include "../src/pcwin.hpp"
#include "../src/files.hpp"

using namespace pcwin;

static std::string env(const char* k) { char b[512]; const DWORD n = GetEnvironmentVariableA(k, b, sizeof(b)); return n && n < sizeof(b) ? std::string(b, n) : ""; }

// 시험이 연 창을 닫는다: 시험 전에 없던, 그 앱의 창만.
static int closeNew(const pc::Target& t, const std::set<unsigned long long>& before) {
    int left = 0;
    for (int round = 0; round < 3; ++round) {
        left = 0;
        for (const auto& i : openWindows())
            if (belongs(i, t) && !before.count(i.w.handle)) { PostMessageW(reinterpret_cast<HWND>(i.w.handle), WM_CLOSE, 0, 0); ++left; }
        if (!left) return 0;
        Sleep(1500);
    }
    return left;
}

// CI 전용(SUZUNE_PC_SOURCE=close): 이 시험 뒤에 새로 보이는 창을 모두 치운다. openWindows() 는 제목 없는 창을 빼므로 엣지가 처음 켜질 때의 제목 없는 창이 닫히지 않고 남아,
// 뒤에 여는 앱의 앞자리와 다음 시험(fm_clear_live_tests)의 바탕을 가렸다(#175). 닫기 요청에 남으면 이 시험보다 늦게 켜진 프로세스만 끝낸다.
static std::set<HWND> shown() {
    std::set<HWND> all;
    EnumWindows([](HWND h, LPARAM p) -> BOOL { if (IsWindowVisible(h) && !cloaked(h) && !(GetWindowLongW(h, GWL_EXSTYLE) & WS_EX_TOOLWINDOW)) reinterpret_cast<std::set<HWND>*>(p)->insert(h); return TRUE; }, reinterpret_cast<LPARAM>(&all));
    return all;
}
static void clearNew(const std::set<HWND>& before) {
    if (env("SUZUNE_PC_SOURCE") != "close") return;
    FILETIME mine{}, x{}; GetProcessTimes(GetCurrentProcess(), &mine, &x, &x, &x);
    for (int round = 0; round < 10; ++round) {
        int left = 0;
        for (const HWND h : shown()) {
            if (before.count(h)) continue;
            ++left; PostMessageW(h, WM_CLOSE, 0, 0);
            DWORD pid = 0; GetWindowThreadProcessId(h, &pid);
            if (round < 4 || pid == GetCurrentProcessId()) continue;
            const HANDLE p = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION | PROCESS_TERMINATE, FALSE, pid); FILETIME made{};
            if (p && GetProcessTimes(p, &made, &x, &x, &x) && CompareFileTime(&made, &mine) > 0) TerminateProcess(p, 1);
            if (p) CloseHandle(p);
        }
        if (!left) return;
        Sleep(500);
    }
    std::printf("  [close] 경고: 시험이 연 창이 남음\n");
}

// 시험 창: 다른 창을 앞으로 가져오는 시험 전에 앞을 차지한다.
static HWND blocker() {
    WNDCLASSW c{}; c.lpfnWndProc = DefWindowProcW; c.hInstance = GetModuleHandleW(nullptr); c.lpszClassName = L"SuzunePcLiveBlocker";
    RegisterClassW(&c);
    HWND h = CreateWindowExW(0, c.lpszClassName, L"Suzune pc test", WS_OVERLAPPEDWINDOW | WS_VISIBLE, 40, 40, 320, 160, nullptr, nullptr, c.hInstance, nullptr);
    SetForegroundWindow(h);
    MSG m; for (int i = 0; i < 20; ++i) { while (PeekMessageW(&m, nullptr, 0, 0, PM_REMOVE)) DispatchMessageW(&m); Sleep(25); }
    return h;
}

// 창이 완전히 가려졌는지(Issue #139 순서 2): 이 시험이 만든 창끼리만 덮어 본다.
static int buriedWindows() {
    WNDCLASSW c{}; c.lpfnWndProc = DefWindowProcW; c.hInstance = GetModuleHandleW(nullptr); c.lpszClassName = L"SuzuneBuriedTest"; RegisterClassW(&c);
    auto make = [&](DWORD ex, int x, int w) { HWND h = CreateWindowExW(ex | WS_EX_TOPMOST | WS_EX_NOACTIVATE, c.lpszClassName, L"", WS_POPUP, x, 60, w, 120, nullptr, nullptr, c.hInstance, nullptr); ShowWindow(h, SW_SHOWNOACTIVATE); return h; };
    int bad = 0; auto see = [&](const char* what, bool ok) { std::printf("  [buried] %s: %s\n", what, ok ? "통과" : "실패"); bad += !ok; };
    HWND me = make(0, 60, 200); see("맨 위", !buried(me));
    auto under = [&](const char* what, DWORD ex, int x, int w, bool want, int alpha = -1) { HWND h = make(ex, x, w); if (alpha >= 0) SetLayeredWindowAttributes(h, 0, static_cast<BYTE>(alpha), LWA_ALPHA); see(what, buried(me) == want); DestroyWindow(h); };
    under("똑같이 덮음", 0, 60, 200, true); under("1픽셀 남음", 0, 61, 200, false); under("비치는 창", WS_EX_LAYERED, 60, 200, false, 128); under("불투명한 겹 창", WS_EX_LAYERED, 60, 200, true, 255);
    under("클릭이 지나가는 창", WS_EX_LAYERED | WS_EX_TRANSPARENT, 60, 200, false, 255); under("도구 창", WS_EX_TOOLWINDOW, 60, 200, false);
    HWND a = make(0, 60, 100), b = make(0, 160, 100); see("둘이 나눠 덮음", buried(me)); ShowWindow(b, SW_HIDE); see("하나를 숨김", !buried(me)); DestroyWindow(a); DestroyWindow(b);
    SetWindowPos(me, nullptr, -4000, -4000, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE); see("화면 밖", buried(me));
    ShowWindow(me, SW_SHOWMINNOACTIVE); see("최소화", buried(me)); DestroyWindow(me); see("없는 창", !buried(me));
    return bad;
}

// 창 읽기 시험 창(Issue #121 ③, 별도 프로세스: 스즈네 자신의 창은 읽기 대상이 아니므로). 알려진 글과 암호 칸을 두고, WM_CLOSE 까지 메시지를 돌린다.
static const wchar_t kReadText[] = L"스즈네 창 읽기 시험 글 ABC123";
static const wchar_t kSecret[] = L"pw-SECRET-4821";
static int testWindow(bool stubborn = false) {  // stubborn: 닫기 요청(WM_CLOSE)을 무시한다(저장할지 묻는 창처럼 남는다)
    WNDCLASSW c{};
    c.lpfnWndProc = stubborn ? static_cast<WNDPROC>([](HWND h, UINT m, WPARAM w, LPARAM l) -> LRESULT { if (m == WM_CLOSE) return 0; if (m == WM_DESTROY) PostQuitMessage(0); return DefWindowProcW(h, m, w, l); })
                             : static_cast<WNDPROC>([](HWND h, UINT m, WPARAM w, LPARAM l) -> LRESULT { if (m == WM_DESTROY) PostQuitMessage(0); return DefWindowProcW(h, m, w, l); });
    c.hInstance = GetModuleHandleW(nullptr); c.lpszClassName = L"SuzunePcReadTest";
    RegisterClassW(&c);
    HWND h = CreateWindowExW(0, c.lpszClassName, L"Suzune read test", WS_OVERLAPPEDWINDOW | WS_VISIBLE, 60, 60, 420, 200, nullptr, nullptr, c.hInstance, nullptr);
    CreateWindowExW(0, L"EDIT", kReadText, WS_CHILD | WS_VISIBLE | ES_MULTILINE, 10, 10, 380, 60, h, nullptr, c.hInstance, nullptr);
    CreateWindowExW(0, L"EDIT", kSecret, WS_CHILD | WS_VISIBLE | ES_PASSWORD, 10, 90, 380, 24, h, nullptr, c.hInstance, nullptr);
    SetForegroundWindow(h);
    MSG m; while (GetMessageW(&m, nullptr, 0, 0) > 0) { TranslateMessage(&m); DispatchMessageW(&m); }
    return 0;
}

// 앱 완전히 끄기(#175) 시험 창: 닫으라 하면 숨기만 하고 프로그램은 남는다. more: 1 다른 데스크톱의 창처럼 화면에 없는 창, 2 숨겨 둔 창을 하나 더 둔다
static int stayWindow(int more) {
    WNDCLASSW c{}; c.lpfnWndProc = [](HWND h, UINT m, WPARAM w, LPARAM l) -> LRESULT { if (m == WM_CLOSE) { ShowWindow(h, SW_HIDE); return 0; } return DefWindowProcW(h, m, w, l); };
    c.hInstance = GetModuleHandleW(nullptr); c.lpszClassName = L"SuzuneQuitTest"; RegisterClassW(&c);
    if (more) { const HWND x = CreateWindowExW(WS_EX_NOACTIVATE, c.lpszClassName, L"Suzune quit test 2", WS_OVERLAPPEDWINDOW, 60, 60, 200, 100, nullptr, nullptr, c.hInstance, nullptr); if (more == 1) { BOOL on = TRUE; DwmSetWindowAttribute(x, DWMWA_CLOAK, &on, sizeof on); ShowWindow(x, SW_SHOWNOACTIVATE); } }
    CreateWindowExW(0, c.lpszClassName, L"Suzune quit test", WS_OVERLAPPEDWINDOW | WS_VISIBLE, 60, 60, 420, 200, nullptr, nullptr, c.hInstance, nullptr);
    MSG m; while (GetMessageW(&m, nullptr, 0, 0) > 0) DispatchMessageW(&m);
    return 0;
}
static int quitChecks() {
    namespace fs = std::filesystem; std::error_code ec; wchar_t self[MAX_PATH]; GetModuleFileNameW(nullptr, self, MAX_PATH);
    const fs::path exe = fs::temp_directory_path() / (L"suzune-quit-" + std::to_wstring(GetCurrentProcessId()) + L".exe"); fs::copy_file(self, exe, fs::copy_options::overwrite_existing, ec);  // 같은 실행 파일은 스즈네 자신으로 보고 뺀다
    int bad = 0; const char* names[] = {"남은 창 없음", "다른 데스크톱의 창", "숨은 창"};
    for (int more = 0; more < 3; ++more) {
        std::wstring cmd = L"\"" + exe.wstring() + L"\" --quit-window " + std::to_wstring(more); STARTUPINFOW si{}; si.cb = sizeof si; PROCESS_INFORMATION pi{};
        if (!CreateProcessW(exe.c_str(), cmd.data(), nullptr, nullptr, FALSE, 0, nullptr, nullptr, &si, &pi)) { std::printf("  [끄기] 시험 창을 띄우지 못함\n"); ++bad; continue; }
        pc::Target t; t.label = "Suzune quit test"; t.path = utf8(exe.wstring()); int n = 0;
        for (int i = 0; i < 40 && t.to.empty(); ++i) { Sleep(100); n = 0; for (const auto& w : openWindows()) if (w.w.pid == pi.dwProcessId) ++n, t.to = pc::windowRef({"", "", "", w.w.pid, w.w.handle}); }
        WinExecutor exec; exec.quitWaitMs = 1500; const pc::Done d = t.to.empty() ? pc::Done{pc::Failure::NoTarget, ""} : exec.run(pc::Action::AppQuit, t);
        const bool gone = WaitForSingleObject(pi.hProcess, 0) == WAIT_OBJECT_0, ok = n == 1 && (more ? d.fail == pc::Failure::VerifyFailed && !gone : d.fail == pc::Failure::None && gone);
        std::printf("  [끄기] %s: %s(%s, 프로그램 %s)\n", names[more], ok ? "통과" : "실패", pc::failureName(d.fail), gone ? "끝남" : "남음"); bad += !ok;
        if (!gone) { TerminateProcess(pi.hProcess, 1); WaitForSingleObject(pi.hProcess, 3000); }  // 이 시험이 띄운 프로세스만
        CloseHandle(pi.hThread); CloseHandle(pi.hProcess);
    }
    for (int i = 0; i < 20 && !fs::remove(exe, ec); ++i) Sleep(100);
    return bad;
}

// 창 읽기 대상이 이 시험이 띄운 창일 때만 읽는다(사용자 창은 읽지 않는다). 읽은 글은 콘솔·파일에 남기지 않고 글자 수만 본다.
static bool readMine(WinExecutor& exec, unsigned long long mine, std::string& got, std::string& why) {
    const pc::Found f = exec.find(pc::Action::Read, "지금 창");
    if (f.fail != pc::Failure::None || f.items.empty()) { why = std::string("찾지 못함(") + pc::failureName(f.fail) + ")"; return false; }
    if (f.items[0].window != mine) { why = "맨 앞 창이 시험 창이 아니라 읽지 않음"; return false; }
    const pc::Done d = exec.run(pc::Action::Read, f.items[0]);
    got = d.material;
    if (d.fail != pc::Failure::None) { why = d.detail; return false; }
    why = d.detail;
    return true;
}

// 이 시험이 띄운 프로세스와 그 하위 프로세스(브라우저·Electron 은 창을 하위 프로세스가 가질 수 있다).
static std::set<DWORD> family(DWORD root) {
    std::set<DWORD> out{root};
    for (bool grew = true; grew;) {
        grew = false;
        const HANDLE s = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
        if (s == INVALID_HANDLE_VALUE) break;
        PROCESSENTRY32W e{}; e.dwSize = sizeof(e);
        for (BOOL more = Process32FirstW(s, &e); more; more = Process32NextW(s, &e))
            if (out.count(e.th32ParentProcessID) && out.insert(e.th32ProcessID).second) grew = true;
        CloseHandle(s);
    }
    return out;
}

// 암호 칸 시험(#126 범위 0-1): exe 를 args 로 띄워, 그 프로세스의 창을 제품의 전면화로 앞으로 가져와 제품의 창 읽기로 읽는다.
// 알려진 글이 읽힐 때까지(최대 60초) 다시 읽고, 어느 읽기에도 암호 값이 없어야 통과다. 읽은 글은 찍지 않는다.
static bool secretCheck(WinExecutor& exec, const char* kind, const std::wstring& exe, const std::wstring& args) {
    if (GetFileAttributesW(exe.c_str()) == INVALID_FILE_ATTRIBUTES) { std::printf("  [secret:%s] 실행 파일이 없어 확인하지 못함\n", kind); return false; }
    std::wstring cmd = L"\"" + exe + L"\" " + args;
    STARTUPINFOW si{}; si.cb = sizeof(si); PROCESS_INFORMATION pi{};
    if (!CreateProcessW(exe.c_str(), cmd.data(), nullptr, nullptr, FALSE, 0, nullptr, nullptr, &si, &pi)) { std::printf("  [secret:%s] 띄우지 못함\n", kind); return false; }
    AllowSetForegroundWindow(pi.dwProcessId);
    bool known = false, leaked = false; int reads = 0; std::string why = "창이 뜨지 않음";
    const auto end = std::chrono::steady_clock::now() + std::chrono::seconds(60);
    while (!known && std::chrono::steady_clock::now() < end) {
        Sleep(1500);
        const auto mine = family(pi.dwProcessId);
        const WinInfo* w = nullptr;
        const auto wins = openWindows();
        for (const auto& i : wins) if (mine.count(i.w.pid)) { w = &i; break; }
        if (!w) continue;
        exec.run(pc::Action::Focus, windowTarget(w->w));  // 사용자가 보던 창이 되게 제품의 전면화로 앞으로
        std::string got;
        if (!readMine(exec, w->w.handle, got, why)) continue;
        ++reads;
        known = got.find(utf8(kReadText)) != std::string::npos;
        leaked = leaked || got.find(utf8(kSecret)) != std::string::npos;
    }
    const bool ok = known && !leaked;
    std::printf("  [secret:%s] 암호 칸 읽기: %s (읽기 %d회, 알려진 글 %s, 암호 값 %s%s)\n", kind, ok ? "통과" : "실패", reads, known ? "있음" : "없음", leaked ? "있음" : "없음", known ? "" : (", " + why).c_str());
    // 정리: 이 시험이 띄운 프로세스와 그 하위 프로세스만. 창을 닫고, 10초 안에 끝나지 않으면 끝낸다
    for (const auto& i : openWindows()) if (family(pi.dwProcessId).count(i.w.pid)) PostMessageW(reinterpret_cast<HWND>(i.w.handle), WM_CLOSE, 0, 0);
    const auto rest = family(pi.dwProcessId);
    if (WaitForSingleObject(pi.hProcess, 10000) != WAIT_OBJECT_0)
        for (DWORD p : rest) if (const HANDLE h = OpenProcess(PROCESS_TERMINATE, FALSE, p)) { TerminateProcess(h, 1); CloseHandle(h); }
    CloseHandle(pi.hThread); CloseHandle(pi.hProcess);
    return ok;
}

static bool secretChecks(WinExecutor& exec, const std::string& which) {
    namespace fs = std::filesystem;
    std::error_code ec;
    const fs::path dir = fs::temp_directory_path(ec) / ("suzune-secret-" + std::to_string(GetCurrentProcessId()));
    fs::create_directories(dir / "ext", ec);
    const std::string text = utf8(kReadText), secret = utf8(kSecret);
    std::ofstream(dir / "pw.html", std::ios::binary) << "<!doctype html><meta charset=\"utf-8\"><title>Suzune secret test</title><p>" << text
        << "</p><label>암호 <input type=\"password\" value=\"" << secret << "\" autocomplete=\"off\"></label>";
    std::ofstream(dir / "ext" / "package.json", std::ios::binary) << R"({"name":"suzune-secret-test","publisher":"suzune","version":"0.0.1","engines":{"vscode":"^1.70.0"},"main":"./extension.js","activationEvents":["onStartupFinished"]})";
    std::ofstream(dir / "ext" / "extension.js", std::ios::binary) << "const vscode = require('vscode');\nexports.activate = () => { vscode.window.showInputBox({ password: true, value: '" << secret
        << "', title: '" << text << "', prompt: '" << text << "', ignoreFocusOut: true }); };\n";
    bool ok = true;
    if (which.find("edge") != std::string::npos) {
        wchar_t edge[MAX_PATH] = L""; DWORD n = sizeof(edge);
        if (RegGetValueW(HKEY_LOCAL_MACHINE, L"SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\App Paths\\msedge.exe", nullptr, RRF_RT_REG_SZ, nullptr, edge, &n) != ERROR_SUCCESS) edge[0] = 0;
        std::wstring url = L"file:///" + (dir / "pw.html").wstring();
        for (auto& c : url) if (c == L'\\') c = L'/';
        ok = secretCheck(exec, "edge", edge, L"--user-data-dir=\"" + (dir / "edge").wstring() + L"\" --no-first-run --no-default-browser-check --disable-sync --new-window \"" + url + L"\"") && ok;
    }
    if (which.find("vscode") != std::string::npos) {
        std::wstring code = wide(env("SUZUNE_PC_VSCODE"));
        if (code.empty()) {
            wchar_t local[MAX_PATH] = L"";
            GetEnvironmentVariableW(L"LOCALAPPDATA", local, MAX_PATH);
            code = std::wstring(local) + L"\\Programs\\Microsoft VS Code\\Code.exe";
        }
        ok = secretCheck(exec, "vscode", code, L"--user-data-dir \"" + (dir / "vsc").wstring() + L"\" --extensions-dir \"" + (dir / "vscx").wstring() + L"\" --extensionDevelopmentPath=\"" + (dir / "ext").wstring() +
                                               L"\" --new-window --skip-welcome --skip-release-notes --disable-workspace-trust --disable-telemetry") && ok;
    }
    Sleep(1000);
    fs::remove_all(dir, ec);  // 임시 프로필까지 지운다. 남은 프로세스가 잡고 있으면 남는다(임시 폴더)
    return ok;
}

// 출처 열기 시험(#126 범위 0-5): 제품의 openUrl 로 로컬 주소를 열고, 기본 브라우저가 그 주소를 실제로 불러오는지(요청이 오는지) 본다.
// place 이면 화면 열어 주기(#144)의 길(FileExecutor 의 주소 열기)로, 한글을 %XX 로 적은 긴 주소가 한 글자도 바뀌지 않고 가는지 본다.
static bool sourceCheck(bool closeNew, bool place = false) {
    WSADATA wsa; if (WSAStartup(MAKEWORD(2, 2), &wsa)) return false;
    const SOCKET l = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    sockaddr_in a{}; a.sin_family = AF_INET; a.sin_addr.s_addr = htonl(INADDR_LOOPBACK); int len = sizeof(a);
    if (l == INVALID_SOCKET || bind(l, reinterpret_cast<sockaddr*>(&a), sizeof(a)) || listen(l, 4) || getsockname(l, reinterpret_cast<sockaddr*>(&a), &len)) { std::printf("  [source] 시험 서버를 열지 못함\n"); return false; }
    const std::string path = "/suzune-source-test-" + std::to_string(GetCurrentProcessId()) + (place ? "?id=a&keyword=" + [] { std::string s; for (int i = 0; i < 60; ++i) s += "%EC%9A%B0"; return s; }() + "&sort=priceASC" : std::string());
    const std::string url = "http://127.0.0.1:" + std::to_string(ntohs(a.sin_port)) + path;
    const auto before = shown();
    files::FileExecutor fx(nullptr, {}, {});
    const bool opened = place ? fx.run(pc::Action::OpenUrl, {url, url, "", 0, 0}).fail == pc::Failure::None : openUrl(url);
    bool hit = false;
    const auto end = std::chrono::steady_clock::now() + std::chrono::seconds(45);
    while (opened && !hit && std::chrono::steady_clock::now() < end) {
        fd_set r; FD_ZERO(&r); FD_SET(l, &r); timeval t{1, 0};
        if (select(0, &r, nullptr, nullptr, &t) <= 0) continue;
        const SOCKET c = accept(l, nullptr, nullptr);
        if (c == INVALID_SOCKET) continue;
        char buf[2048]; const int n = recv(c, buf, sizeof(buf) - 1, 0);
        const std::string req = n > 0 ? std::string(buf, static_cast<size_t>(n)) : std::string();
        hit = req.rfind("GET " + path + " ", 0) == 0;
        const std::string body = hit ? "<!doctype html><meta charset=\"utf-8\"><title>Suzune source test</title><p>스즈네 출처 열기 시험 페이지야. 이 탭은 닫아도 돼.</p>" : "";
        const std::string res = std::string(hit ? "HTTP/1.1 200 OK" : "HTTP/1.1 404 Not Found") + "\r\nContent-Type: text/html; charset=utf-8\r\nConnection: close\r\nContent-Length: " + std::to_string(body.size()) + "\r\n\r\n" + body;
        send(c, res.data(), static_cast<int>(res.size()), 0);
        closesocket(c);
    }
    closesocket(l); WSACleanup();
    std::printf("  [source] %s 기본 브라우저로 열기: %s (열기 %s, 요청 %s)\n", place ? "긴 한글 주소를" : "출처 주소", opened && hit ? "통과" : "실패", opened ? "됨" : "안 됨", hit ? "받음" : "없음");
    if (closeNew) {  // CI 전용: 시험 전에 없던 창을 닫는다
        Sleep(2000);
        clearNew(before);
    }
    return opened && hit;
}

struct Case { const char* kind; std::vector<std::string> names; };

int main(int argc, char** argv) {
    if (argc > 1 && std::string(argv[1]) == "--test-window") return testWindow();
    if (argc > 1 && std::string(argv[1]) == "--test-window-stubborn") return testWindow(true);
    if (argc > 2 && std::string(argv[1]) == "--quit-window") return stayWindow(std::atoi(argv[2]));
    const bool list = argc > 1 && std::string(argv[1]) == "--list";
    // --extra: 암호 칸·출처 열기 시험(환경 변수로 고른 것)만 한다. 개발 PC 에서 예고한 창만 열 때
    const bool extraOnly = argc > 1 && std::string(argv[1]) == "--extra";
    if (extraOnly || !env("SUZUNE_PC_SECRET").empty() || !env("SUZUNE_PC_SOURCE").empty()) {
        WinExecutor exec;
        int bad = 0;
        if (!env("SUZUNE_PC_SECRET").empty() && !secretChecks(exec, env("SUZUNE_PC_SECRET"))) ++bad;
        if (!env("SUZUNE_PC_SOURCE").empty() && !sourceCheck(env("SUZUNE_PC_SOURCE") == "close")) ++bad;
        if (!env("SUZUNE_PC_SOURCE").empty() && !sourceCheck(env("SUZUNE_PC_SOURCE") == "close", true)) ++bad;
        if (extraOnly) { std::printf(bad ? "pcwin_live_tests --extra: %d failures\n" : "pcwin_live_tests --extra ok\n", bad); return bad ? 1 : 0; }
        if (bad) { std::printf("pcwin_live_tests: 암호 칸·출처 열기 %d failures\n", bad); return 1; }
    }
    const auto apps = startApps();
    int packaged = 0;
    for (const auto& a : apps) packaged += a.packaged;
    std::printf("시작 메뉴 앱 %zu개(패키지 %d, 실행 파일 %zu)\n", apps.size(), packaged, apps.size() - packaged);
    if (list) {
        for (const auto& a : apps) std::printf("  %s %s\n", a.packaged ? "[pkg]" : "[exe]", a.name.c_str());
        return 0;
    }
    std::vector<Case> cases = {
        {"win32", {"문자표", "charmap", "character map", "워드패드", "wordpad", "원격 데스크톱 연결", "remote desktop connection"}},
        {"uwp", {"계산기", "calculator", "시계", "clock", "설정", "settings"}},
        {"browser", {"엣지", "크롬", "파이어폭스"}},
        {"electron", {"vscode"}},  // 로그인 계정이 있는 메신저형 Electron 앱(디스코드·슬랙)은 계정을 건드리므로 쓰지 않는다
    };
    if (!env("SUZUNE_PC_ELECTRON").empty()) cases[3].names.insert(cases[3].names.begin(), env("SUZUNE_PC_ELECTRON"));
    const std::string require = env("SUZUNE_PC_REQUIRE");
    const bool one = !env("SUZUNE_PC_ONE").empty();
    const std::string noRead = env("SUZUNE_PC_NOREAD");  // 개발 PC: 사용자 탭·폴더가 복원될 수 있는 종류(browser,electron)는 읽지 않는다
    WinExecutor exec;
    int failures = 0;

    // 창 읽기(PC-07): 시험 창 프로세스를 띄워 알려진 글은 읽고 암호 칸 값은 읽지 않는 것을 본다
    {
        wchar_t self[MAX_PATH]; GetModuleFileNameW(nullptr, self, MAX_PATH);
        std::wstring cmd = L"\"" + std::wstring(self) + L"\" --test-window";
        STARTUPINFOW si{}; si.cb = sizeof(si); PROCESS_INFORMATION pi{};
        if (!CreateProcessW(self, cmd.data(), nullptr, nullptr, FALSE, 0, nullptr, nullptr, &si, &pi)) { std::printf("[read] 시험 창을 띄우지 못함\n"); ++failures; }
        else {
            AllowSetForegroundWindow(pi.dwProcessId);
            unsigned long long mine = 0;
            for (int i = 0; i < 40 && !mine; ++i) { Sleep(100); for (const auto& w : openWindows()) if (w.w.pid == pi.dwProcessId) mine = w.w.handle; }
            std::string got, why;
            const bool ok = mine && readMine(exec, mine, got, why);
            const bool known = got.find(utf8(kReadText)) != std::string::npos, secret = got.find(utf8(kSecret)) != std::string::npos;
            std::printf("  [read] 시험 창 읽기: %s %s (알려진 글 %s, 암호 값 %s)\n", ok && known && !secret ? "통과" : "실패", why.c_str(), known ? "있음" : "없음", secret ? "있음" : "없음");
            if (!(ok && known && !secret)) ++failures;
            // 그 창이 닫힌 뒤에는 읽지 않는다(대상 없음)
            const pc::Target gone{"x (pcwin_live_tests)", "", "Suzune read test", pi.dwProcessId, mine};
            if (mine) PostMessageW(reinterpret_cast<HWND>(mine), WM_CLOSE, 0, 0);
            if (WaitForSingleObject(pi.hProcess, 5000) != WAIT_OBJECT_0) TerminateProcess(pi.hProcess, 1);  // 이 시험이 띄운 프로세스만
            if (mine && exec.run(pc::Action::Read, gone).fail != pc::Failure::NoTarget) { std::printf("  [read] 닫힌 창을 읽음\n"); ++failures; }
            CloseHandle(pi.hThread); CloseHandle(pi.hProcess);
        }
    }
    // 창 최소화·최대화·원래 크기·닫기(#131 ②): 이 시험이 띄운 창에만 한다. 닫기는 닫기 요청만 보내고, 3초 안에 사라져야 성공이다.
    // 닫기 요청을 무시하는 창은 확인 실패로 끝나야 하고(성공으로 세지 않는다), 그 창은 이 시험이 끝낸다.
    for (const bool stubborn : {false, true}) {
        wchar_t self[MAX_PATH]; GetModuleFileNameW(nullptr, self, MAX_PATH);
        std::wstring cmd = L"\"" + std::wstring(self) + (stubborn ? L"\" --test-window-stubborn" : L"\" --test-window");
        STARTUPINFOW si{}; si.cb = sizeof(si); PROCESS_INFORMATION pi{};
        if (!CreateProcessW(self, cmd.data(), nullptr, nullptr, FALSE, 0, nullptr, nullptr, &si, &pi)) { std::printf("[window] 시험 창을 띄우지 못함\n"); ++failures; continue; }
        unsigned long long mine = 0;
        for (int i = 0; i < 40 && !mine; ++i) { Sleep(100); for (const auto& w : openWindows()) if (w.w.pid == pi.dwProcessId) mine = w.w.handle; }
        auto act = [&](pc::Action a) -> pc::Failure {  // 제품의 찾기로 시험 창을 고른 뒤 실행한다. 다른 창은 고르지 않는다
            const pc::Found f = exec.find(a, "Suzune read test");
            for (const auto& t : f.items) if (t.window == mine) return exec.run(a, t).fail;
            return pc::Failure::NoTarget;
        };
        const HWND h = reinterpret_cast<HWND>(mine);
        if (!stubborn) {
            const bool mn = mine && act(pc::Action::WindowMin) == pc::Failure::None && IsIconic(h);
            const bool mx = mine && act(pc::Action::WindowMax) == pc::Failure::None && IsZoomed(h);
            const bool rs = mine && act(pc::Action::WindowRestore) == pc::Failure::None && !IsIconic(h) && !IsZoomed(h);
            const bool cl = mine && act(pc::Action::WindowClose) == pc::Failure::None && WaitForSingleObject(pi.hProcess, 3000) == WAIT_OBJECT_0;
            std::printf("  [window] 최소화 %s, 최대화 %s, 원래 크기 %s, 닫기 %s\n", mn ? "통과" : "실패", mx ? "통과" : "실패", rs ? "통과" : "실패", cl ? "통과" : "실패");
            failures += !mn + !mx + !rs + !cl;
        } else {
            const pc::Failure f = mine ? act(pc::Action::WindowClose) : pc::Failure::NoTarget;
            const bool ok = f == pc::Failure::VerifyFailed && IsWindow(h);
            std::printf("  [window] 닫기 요청을 무시하는 창: %s(%s)\n", ok ? "통과" : "실패", pc::failureName(f));
            failures += !ok;
        }
        if (WaitForSingleObject(pi.hProcess, 0) != WAIT_OBJECT_0) TerminateProcess(pi.hProcess, 1);  // 이 시험이 띄운 프로세스만
        CloseHandle(pi.hThread); CloseHandle(pi.hProcess);
    }
    failures += buriedWindows() + quitChecks();
    {   // 없는 창은 대상 없음
        const bool ok = exec.find(pc::Action::WindowMin, "스즈네시험에없는창이름").fail == pc::Failure::NoTarget;
        std::printf("  [window] 없는 창: %s\n", ok ? "통과" : "실패");
        failures += !ok;
    }
    for (const Case& c : cases) {
        bool done = false, tried = false;
        for (const std::string& name : c.names) {
            pc::Found f = exec.find(pc::Action::Launch, name);
            if (f.fail != pc::Failure::None || f.items.empty()) { std::printf("  [%s] %s: 찾지 못함(%s)\n", c.kind, name.c_str(), pc::failureName(f.fail)); continue; }
            const pc::Target t = f.items[0];
            std::set<unsigned long long> before;
            bool busy = false;
            for (const auto& i : openWindows()) { before.insert(i.w.handle); busy = busy || belongs(i, t); }
            if (busy) { std::printf("  [%s] %s: 이미 열려 있어 건너뜀\n", c.kind, t.label.c_str()); continue; }
            const auto seen = shown();
            const pc::Done d = exec.run(pc::Action::Launch, t);
            const bool launched = d.fail == pc::Failure::None;
            std::printf("  [%s] %s 실행: %s %s\n", c.kind, t.label.c_str(), launched ? "통과" : "실패", d.detail.c_str());
            bool focused = false;
            if (launched) {
                HWND b = blocker();
                pc::Found w = exec.find(pc::Action::Focus, name);
                pc::Target mine{};
                for (const auto& x : w.items)
                    for (const auto& i : openWindows())
                        if (i.w.handle == x.window && belongs(i, t)) mine = x;
                const pc::Done g = mine.window ? exec.run(pc::Action::Focus, mine) : pc::Done{pc::Failure::NoTarget, "연 창을 창 목록에서 찾지 못함"};
                focused = g.fail == pc::Failure::None;
                std::printf("  [%s] %s 창 전면화: %s %s\n", c.kind, t.label.c_str(), focused ? "통과" : "실패", g.detail.c_str());
                if (focused && noRead.find(c.kind) == std::string::npos) {  // 창 읽기(PC-07): 이 시험이 연 창이 맨 앞일 때만 읽는다. 글자 수만 찍는다
                    std::string got, why;
                    const bool r = readMine(exec, mine.window, got, why);
                    std::printf("  [%s] %s 창 읽기: %s %s\n", c.kind, t.label.c_str(), r ? "통과" : "실패", why.c_str());
                    focused = r;  // 읽기까지 돼야 이 종류가 통과다
                }
                DestroyWindow(b);
            }
            const int left = closeNew(t, before);
            if (left) std::printf("  [%s] 경고: 시험이 연 창 %d개가 닫히지 않음\n", c.kind, left);
            clearNew(seen);
            tried = true;
            if (launched && focused) { done = true; break; }
            if (one) break;  // 개발 PC: 예고한 앱(종류마다 처음 시도한 하나)만 연다
        }
        // 종류마다 후보 하나라도 통과하면 된다. 해 봤는데 모두 실패했거나, 필수인데 못 했으면 실패다(건너뛴 것만 있으면 미확인).
        const bool needed = require.find(c.kind) != std::string::npos;
        if (!done) std::printf("[%s] %s%s\n", c.kind, tried ? "실패" : "확인하지 못함", needed ? " (필수)" : "");
        if (!done && (tried || needed)) ++failures;
    }
    if (!env("SUZUNE_PC_SOURCE").empty()) {  // 실제 휴지통(#175). 휴지통에 시험 파일이 남아서 CI 에서만 한다
        const std::filesystem::path f = std::filesystem::temp_directory_path() / (L"suzune-recycle-" + std::to_wstring(GetCurrentProcessId()) + L".txt"); std::ofstream(f) << "x";
        const bool ok = files::recycleBin(f.wstring()) == files::Binned::Yes && !std::filesystem::exists(f) && files::recycleBin(f.wstring()) == files::Binned::Failed;
        std::printf("[휴지통] %s\n", ok ? "성공" : "실패"); if (!ok) ++failures;
    }
    if (failures) { std::printf("pcwin_live_tests: %d failures\n", failures); return 1; }
    std::printf("pcwin_live_tests ok\n");
    return 0;
}
