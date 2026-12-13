// 실제 앱 실행·창 전면화(Issue #121 PC-06). 시작 메뉴에서 앱을 찾아 실제로 열고, 그 앱 창이 뜬 것과 앞으로 가져온 것을 확인한 뒤 이 시험이 연 창만 닫는다.
// - 시험 전부터 그 앱의 창이 열려 있으면(사용자가 쓰는 중) 그 앱은 건너뛴다. 사용자 창은 닫거나 조작하지 않는다.
// - 브라우저는 주소 없이 연다. 창 제목과 읽은 글은 콘솔에 찍지 않는다.
// - 종류(일반 Win32·스토어 UWP·브라우저·Electron)마다 후보 이름을 차례로 찾는다. SUZUNE_PC_REQUIRE(쉼표로 구분한 종류)에 든 종류는 하나도 못 하면 실패다(CI).
//   SUZUNE_PC_ONE 을 주면 종류마다 처음 시도한 후보 하나만 연다(개발 PC 에서 예고한 앱만 열 때).
//   창 읽기(Issue #121 ③): 별도 프로세스의 시험 창(알려진 글·암호 칸)을 읽고, 연 앱 창이 맨 앞일 때 그 창을 읽는다. 읽은 글은 찍지 않고 글자 수만 찍는다.
//   SUZUNE_PC_NOREAD(쉼표로 구분한 종류)에 든 종류는 읽지 않는다(개발 PC 에서 사용자 탭·폴더가 복원될 수 있는 브라우저·Electron).
//   SUZUNE_PC_ELECTRON 에 시작 메뉴 이름을 주면 그 앱을 Electron 후보로 쓴다(CI 가 시험용으로 설치한 앱).
// 사용: pcwin_live_tests [--list]   --list 는 앱을 열지 않고 시작 메뉴 목록의 종류별 개수만 찍는다.
#include <cstdio>
#include <cstdlib>
#include <set>
#include <string>
#include <vector>
#include "../src/pcwin.hpp"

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

// 시험 창: 다른 창을 앞으로 가져오는 시험 전에 앞을 차지한다.
static HWND blocker() {
    WNDCLASSW c{}; c.lpfnWndProc = DefWindowProcW; c.hInstance = GetModuleHandleW(nullptr); c.lpszClassName = L"SuzunePcLiveBlocker";
    RegisterClassW(&c);
    HWND h = CreateWindowExW(0, c.lpszClassName, L"Suzune pc test", WS_OVERLAPPEDWINDOW | WS_VISIBLE, 40, 40, 320, 160, nullptr, nullptr, c.hInstance, nullptr);
    SetForegroundWindow(h);
    MSG m; for (int i = 0; i < 20; ++i) { while (PeekMessageW(&m, nullptr, 0, 0, PM_REMOVE)) DispatchMessageW(&m); Sleep(25); }
    return h;
}

// 창 읽기 시험 창(Issue #121 ③, 별도 프로세스: 스즈네 자신의 창은 읽기 대상이 아니므로). 알려진 글과 암호 칸을 두고, WM_CLOSE 까지 메시지를 돌린다.
static const wchar_t kReadText[] = L"스즈네 창 읽기 시험 글 ABC123";
static const wchar_t kSecret[] = L"pw-SECRET-4821";
static int testWindow() {
    WNDCLASSW c{}; c.lpfnWndProc = [](HWND h, UINT m, WPARAM w, LPARAM l) -> LRESULT { if (m == WM_DESTROY) PostQuitMessage(0); return DefWindowProcW(h, m, w, l); };
    c.hInstance = GetModuleHandleW(nullptr); c.lpszClassName = L"SuzunePcReadTest";
    RegisterClassW(&c);
    HWND h = CreateWindowExW(0, c.lpszClassName, L"Suzune read test", WS_OVERLAPPEDWINDOW | WS_VISIBLE, 60, 60, 420, 200, nullptr, nullptr, c.hInstance, nullptr);
    CreateWindowExW(0, L"EDIT", kReadText, WS_CHILD | WS_VISIBLE | ES_MULTILINE, 10, 10, 380, 60, h, nullptr, c.hInstance, nullptr);
    CreateWindowExW(0, L"EDIT", kSecret, WS_CHILD | WS_VISIBLE | ES_PASSWORD, 10, 90, 380, 24, h, nullptr, c.hInstance, nullptr);
    SetForegroundWindow(h);
    MSG m; while (GetMessageW(&m, nullptr, 0, 0) > 0) { TranslateMessage(&m); DispatchMessageW(&m); }
    return 0;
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

struct Case { const char* kind; std::vector<std::string> names; };

int main(int argc, char** argv) {
    if (argc > 1 && std::string(argv[1]) == "--test-window") return testWindow();
    const bool list = argc > 1 && std::string(argv[1]) == "--list";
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
            tried = true;
            if (launched && focused) { done = true; break; }
            if (one) break;  // 개발 PC: 예고한 앱(종류마다 처음 시도한 하나)만 연다
        }
        // 종류마다 후보 하나라도 통과하면 된다. 해 봤는데 모두 실패했거나, 필수인데 못 했으면 실패다(건너뛴 것만 있으면 미확인).
        const bool needed = require.find(c.kind) != std::string::npos;
        if (!done) std::printf("[%s] %s%s\n", c.kind, tried ? "실패" : "확인하지 못함", needed ? " (필수)" : "");
        if (!done && (tried || needed)) ++failures;
    }
    if (failures) { std::printf("pcwin_live_tests: %d failures\n", failures); return 1; }
    std::printf("pcwin_live_tests ok\n");
    return 0;
}
