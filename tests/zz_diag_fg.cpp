// 임시 진단(#175 §6): 원인을 가른 뒤 지운다. GitHub 컴퓨터에서만 돌린다. 창 제목은 길이만 적는다
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <string>
#include "../src/pcwin.hpp"

static DWORD idleMs() { LASTINPUTINFO i{sizeof i, 0}; GetLastInputInfo(&i); return GetTickCount() - i.dwTime; }
static std::string line(HWND h) {
    if (!h) return "(none)";
    DWORD pid = 0; GetWindowThreadProcessId(h, &pid); wchar_t path[1024] = L"?"; DWORD n = 1024; const HANDLE p = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid); if (p) { QueryFullProcessImageNameW(p, 0, path, &n); CloseHandle(p); }
    wchar_t cls[128] = L""; GetClassNameW(h, cls, 128); RECT r{}; GetWindowRect(h, &r); char b[600]; const LONG ex = GetWindowLongW(h, GWL_EXSTYLE);
    std::snprintf(b, sizeof b, "%s/%s pid%lu [%ld,%ld %ldx%ld]%s%s%s%s title%d%s", pcwin::utf8(std::filesystem::path(path).filename().wstring()).c_str(), pcwin::utf8(cls).c_str(), pid, r.left, r.top, r.right - r.left, r.bottom - r.top,
        ex & WS_EX_TOPMOST ? " top" : "", ex & WS_EX_TOOLWINDOW ? " tool" : "", GetWindow(h, GW_OWNER) ? " owned" : "", pcwin::cloaked(h) ? " cloaked" : "", GetWindowTextLengthW(h), IsWindowVisible(h) ? "" : " HIDDEN");
    return b;
}
static void state(const char* what) { DWORD t = 0; SystemParametersInfoW(SPI_GETFOREGROUNDLOCKTIMEOUT, 0, &t, 0); std::printf("[DIAG] %s: lockTimeout %lu ms, lastInput %lu ms ago, front %s\n", what, t, idleMs(), line(GetForegroundWindow()).c_str()); std::fflush(stdout); }
static void nudge() { INPUT in{}; in.type = INPUT_MOUSE; in.mi.dwFlags = MOUSEEVENTF_MOVE; in.mi.dx = 1; const UINT n = SendInput(1, &in, sizeof in); Sleep(200); std::printf("[DIAG] nudge sent %u\n", n); state("after nudge"); }
static void watch(const char* stop) {
    std::string was; const ULONGLONG t0 = GetTickCount64(); int lines = 0;
    while (!std::filesystem::exists(stop) && GetTickCount64() - t0 < 600000) {
        const HWND f = GetForegroundWindow(); std::string now = line(f); int k = 0;
        for (HWND h = GetTopWindow(nullptr); h && k < 6; h = GetWindow(h, GW_HWNDNEXT)) if (IsWindowVisible(h) && !pcwin::cloaked(h)) { RECT r{}; GetWindowRect(h, &r); if (r.right - r.left > 40 && r.bottom - r.top > 40) { now += "\n[DIAG]      z" + std::to_string(k++) + " " + line(h); } }
        if (now != was && lines++ < 300) { std::printf("[DIAG] +%.1fs input %lums front %s\n", (GetTickCount64() - t0) / 1000.0, idleMs(), now.c_str()); std::fflush(stdout); was = now; }
        Sleep(200);
    }
}
static LRESULT CALLBACK proc(HWND h, UINT m, WPARAM w, LPARAM l) { if (m == WM_DESTROY) PostQuitMessage(0); return DefWindowProcW(h, m, w, l); }
static HWND window(const wchar_t* name) { WNDCLASSW c{}; c.lpfnWndProc = proc; c.hInstance = GetModuleHandleW(nullptr); c.lpszClassName = name; RegisterClassW(&c); return CreateWindowExW(0, name, name, WS_OVERLAPPEDWINDOW | WS_VISIBLE, 100, 100, 400, 300, nullptr, nullptr, c.hInstance, nullptr); }
static void pump(int ms) { const ULONGLONG e = GetTickCount64() + ms; do { MSG m; while (PeekMessageW(&m, nullptr, 0, 0, PM_REMOVE)) DispatchMessageW(&m); Sleep(10); } while (GetTickCount64() < e); }
static HWND other(const wchar_t* name, PROCESS_INFORMATION& pi) {
    wchar_t self[MAX_PATH]; GetModuleFileNameW(nullptr, self, MAX_PATH); std::wstring cmd = L"\"" + std::wstring(self) + L"\" win " + name; STARTUPINFOW si{}; si.cb = sizeof si;
    if (!CreateProcessW(self, cmd.data(), nullptr, nullptr, FALSE, 0, nullptr, nullptr, &si, &pi)) return nullptr;
    AllowSetForegroundWindow(pi.dwProcessId); HWND h = nullptr; for (int i = 0; i < 100 && !(h = FindWindowW(name, nullptr)); ++i) Sleep(50); pump(500); return h;
}
// 다른 프로그램의 창 A가 앞에 있을 때 제품의 pullFront 로 창 B를 앞으로 가져온다
static void bring(const char* what, bool input, bool mineFirst) {
    PROCESS_INFORMATION a{}, b{}; const HWND hb = other(L"DiagB", b), ha = other(L"DiagA", a); HWND me = nullptr;
    pcwin::pullFront(ha); pump(300); if (input) nudge(); if (mineFirst) { me = window(L"DiagMine"); pcwin::pullFront(me); pump(300); }
    const std::string was = line(GetForegroundWindow()); pcwin::pullFront(hb); bool ok = false; for (int i = 0; i < 20 && !ok; ++i) { pump(100); ok = GetForegroundWindow() == hb; }
    std::printf("[DIAG] bring %s: before %s -> %s\n", what, was.c_str(), ok ? "OK" : "BLOCKED"); std::fflush(stdout);
    if (me) DestroyWindow(me); for (auto* p : {&a, &b}) { TerminateProcess(p->hProcess, 0); CloseHandle(p->hProcess); CloseHandle(p->hThread); } pump(300);
}
int main(int argc, char** argv) {
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2); const std::string m = argc > 1 ? argv[1] : "";
    if (m == "win" && argc > 2) { const HWND h = window(pcwin::wide(argv[2]).c_str()); SetForegroundWindow(h); MSG g; while (GetMessageW(&g, nullptr, 0, 0) > 0) DispatchMessageW(&g); return 0; }
    if (m == "state") state(argc > 2 ? argv[2] : "state"); if (m == "nudge") nudge(); if (m == "watch" && argc > 2) watch(argv[2]);
    if (m == "bring") { state("bring"); bring("no-new-input", false, false); bring("after-own-input", true, false); bring("after-own-input, mine in front first", true, true); }
    return 0;
}
