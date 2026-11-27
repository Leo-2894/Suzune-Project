// 시험 앱에 실제 입력을 보내는 시험 도구(Issue #50 범위 8). 제품이 아니다. 안전 조건과 단계는 driver.hpp, 사용법은 docs/operations/input-tool.md.
//   suzune_input run --pid <시험 프로세스> [--pid ...] [--wait-idle <초>] <동작...>
//   suzune_input window --ms <ms> [--steal-to <hwnd>]     받은 입력을 확인하는 시험 창
//   suzune_input poke --pid <시험 창 프로세스> --after <ms>   "사용자 입력"을 흉내 내 중단 조건을 확인한다
#include <windows.h>
#include <imm.h>
#include <atomic>
#include <cstdio>
#include <future>
#include <string>
#include <thread>
#include <vector>
#include "driver.hpp"

namespace {

constexpr ULONG_PTR kMark = 0x53555A55;  // 이 도구가 보낸 입력의 표시(dwExtraInfo)

std::string utf8(const std::wstring& w) {
    if (w.empty()) return {};
    const int n = WideCharToMultiByte(CP_UTF8, 0, w.data(), static_cast<int>(w.size()), nullptr, 0, nullptr, nullptr);
    std::string s(static_cast<size_t>(n), '\0'); WideCharToMultiByte(CP_UTF8, 0, w.data(), static_cast<int>(w.size()), s.data(), n, nullptr, nullptr); return s;
}
unsigned long long lastInput() {
    LASTINPUTINFO li{}; li.cbSize = sizeof li; GetLastInputInfo(&li);
    const unsigned long long now = GetTickCount64();
    return now - static_cast<DWORD>(static_cast<DWORD>(now) - li.dwTime);  // 같은 now 로 계산해 값이 흔들리지 않는다
}
unsigned long pidOf(HWND h) { DWORD pid = 0; if (h) GetWindowThreadProcessId(h, &pid); return pid; }
bool sendKey(WORD vk, bool up, ULONG_PTR mark) {
    INPUT in{}; in.type = INPUT_KEYBOARD; in.ki.wVk = vk; in.ki.wScan = static_cast<WORD>(MapVirtualKeyW(vk, MAPVK_VK_TO_VSC)); in.ki.dwExtraInfo = mark;
    if ((vk >= VK_PRIOR && vk <= VK_DOWN) || vk == VK_INSERT || vk == VK_DELETE || vk == VK_LWIN) in.ki.dwFlags = KEYEVENTF_EXTENDEDKEY;
    if (up) in.ki.dwFlags |= KEYEVENTF_KEYUP;
    return SendInput(1, &in, sizeof in) == 1;
}
bool send(const inputdriver::Event& e) {
    using inputdriver::Event;
    if (e.kind == Event::KeyDown || e.kind == Event::KeyUp) return sendKey(static_cast<WORD>(e.vk), e.kind == Event::KeyUp, kMark);
    if (e.kind == Event::Char) {
        INPUT in[2]{};
        for (int i = 0; i < 2; ++i) { in[i].type = INPUT_KEYBOARD; in[i].ki.wScan = static_cast<WORD>(e.vk); in[i].ki.dwFlags = KEYEVENTF_UNICODE | (i ? KEYEVENTF_KEYUP : 0); in[i].ki.dwExtraInfo = kMark; }
        return SendInput(2, in, sizeof(INPUT)) == 2;
    }
    INPUT in{}; in.type = INPUT_MOUSE; in.mi.dwExtraInfo = kMark;
    in.mi.dwFlags = MOUSEEVENTF_MOVE | MOUSEEVENTF_ABSOLUTE | MOUSEEVENTF_VIRTUALDESK;
    if (e.kind == Event::ButtonDown) in.mi.dwFlags |= MOUSEEVENTF_LEFTDOWN;
    if (e.kind == Event::ButtonUp) { in.mi.dwFlags = MOUSEEVENTF_LEFTUP; return SendInput(1, &in, sizeof in) == 1; }  // 떼기는 지금 위치에서(중단 뒤에 커서를 옮기지 않는다)
    const long long vx = GetSystemMetrics(SM_XVIRTUALSCREEN), vy = GetSystemMetrics(SM_YVIRTUALSCREEN), vw = GetSystemMetrics(SM_CXVIRTUALSCREEN), vh = GetSystemMetrics(SM_CYVIRTUALSCREEN);
    in.mi.dx = static_cast<LONG>(((e.x - vx) * 65535 + (vw - 1) / 2) / (vw - 1)); in.mi.dy = static_cast<LONG>(((e.y - vy) * 65535 + (vh - 1) / 2) / (vh - 1));
    return SendInput(1, &in, sizeof in) == 1;
}
// 전경 창의 키 입력을 받는 곳의 한/영 상태. 읽지 못하면 -1
int hangulMode() {
    GUITHREADINFO gi{}; gi.cbSize = sizeof gi;
    HWND target = GetGUIThreadInfo(0, &gi) && gi.hwndFocus ? gi.hwndFocus : GetForegroundWindow();
    const HWND ime = target ? ImmGetDefaultIMEWnd(target) : nullptr;
    DWORD_PTR mode = 0;
    if (!ime || !SendMessageTimeoutW(ime, WM_IME_CONTROL, 0x0001 /* IMC_GETCONVERSIONMODE */, 0, SMTO_ABORTIFHUNG, 500, &mode)) return -1;
    return (mode & IME_CMODE_NATIVE) ? 1 : 0;
}

// 시험하는 동안 이 도구의 표시(kMark)가 없는 키보드·마우스 입력이 있었는지만 본다.
// 저수준 훅이 받는 항목에서 표시(dwExtraInfo) 말고는 읽지 않는다: 어떤 키였는지, 어디였는지는 보지도 남기지도 않는다. 시험이 끝나면 해제한다.
std::atomic<bool> foreign{false};
LRESULT CALLBACK onKey(int code, WPARAM w, LPARAM l) { if (code == HC_ACTION && reinterpret_cast<const KBDLLHOOKSTRUCT*>(l)->dwExtraInfo != kMark) foreign = true; return CallNextHookEx(nullptr, code, w, l); }
LRESULT CALLBACK onMouse(int code, WPARAM w, LPARAM l) { if (code == HC_ACTION && reinterpret_cast<const MSLLHOOKSTRUCT*>(l)->dwExtraInfo != kMark) foreign = true; return CallNextHookEx(nullptr, code, w, l); }
class Watch {
public:
    bool start() {  // 훅은 메시지를 받는 전용 스레드에 건다
        std::promise<bool> ready; auto ok = ready.get_future();
        thread_ = std::thread([this, &ready] {
            MSG msg; PeekMessageW(&msg, nullptr, WM_USER, WM_USER, PM_NOREMOVE);
            id_ = GetCurrentThreadId();
            const HHOOK key = SetWindowsHookExW(WH_KEYBOARD_LL, onKey, GetModuleHandleW(nullptr), 0), mouse = SetWindowsHookExW(WH_MOUSE_LL, onMouse, GetModuleHandleW(nullptr), 0);
            ready.set_value(key && mouse);
            while (GetMessageW(&msg, nullptr, 0, 0) > 0) {}
            if (key) UnhookWindowsHookEx(key);
            if (mouse) UnhookWindowsHookEx(mouse);
        });
        return ok.get();
    }
    ~Watch() { if (thread_.joinable()) { PostThreadMessageW(id_, WM_QUIT, 0, 0); thread_.join(); } }
private:
    std::thread thread_; DWORD id_ = 0;
};

inputdriver::Driver* active = nullptr;
BOOL WINAPI onConsoleEnd(DWORD) { if (active) active->releaseAll(); return FALSE; }  // Ctrl+C·콘솔 닫기에도 누른 것을 남기지 않는다

int runCommand(const std::vector<std::string>& args) {
    std::set<unsigned long> pids; int waitIdle = 0; std::vector<std::string> words; size_t i = 0;
    for (; i + 1 < args.size() && (args[i] == "--pid" || args[i] == "--wait-idle"); i += 2) {
        int n = 0; if (!inputdriver::parseNumber(args[i + 1], n) || n <= 0) { std::fprintf(stderr, "%s 의 값이 올바르지 않아\n", args[i].c_str()); return 1; }
        if (args[i] == "--pid") pids.insert(static_cast<unsigned long>(n)); else waitIdle = n;
    }
    words.assign(args.begin() + static_cast<long long>(i), args.end());
    std::vector<inputdriver::Step> steps; std::string why;
    if (pids.empty() || !inputdriver::parseSteps(words, steps, why)) { std::fprintf(stderr, "사용: run --pid <n> [--wait-idle <초>] <동작...>. %s\n", why.c_str()); return 1; }
    // 시작 조건이 될 때까지 기다리기만 한다(아무것도 보내지 않는다).
    for (const ULONGLONG end = GetTickCount64() + 1000ULL * waitIdle; GetTickCount64() - lastInput() < inputdriver::kIdleMs && GetTickCount64() < end;) Sleep(1000);
    Watch watch;
    if (!watch.start()) { std::printf("{\"result\":\"unsupported\",\"step\":0,\"sent\":0,\"imeChanged\":false,\"stuck\":0}\n"); return static_cast<int>(inputdriver::Result::Unsupported); }
    inputdriver::Os os;
    os.foreignInput = [] { return foreign.load(); };
    os.now = [] { return static_cast<unsigned long long>(GetTickCount64()); };
    os.lastInput = lastInput;
    os.foregroundPid = [] { return pidOf(GetForegroundWindow()); };
    os.pidAt = [](int x, int y) { const HWND h = WindowFromPoint(POINT{x, y}); return pidOf(h ? GetAncestor(h, GA_ROOT) : nullptr); };
    os.hangulMode = hangulMode;
    os.sleep = [](unsigned ms) { Sleep(ms); };
    os.send = send;
    inputdriver::Driver driver(os, pids);
    active = &driver; SetConsoleCtrlHandler(onConsoleEnd, TRUE);
    const inputdriver::Report r = driver.run(steps);
    active = nullptr;
    int stuck = 0;  // 이 도구가 다루는 보조 키와 왼쪽 단추가 눌린 채인지(끝난 뒤)
    Sleep(50);
    for (int vk : {VK_SHIFT, VK_CONTROL, VK_MENU, VK_LWIN, VK_LBUTTON}) if (r.sent && (GetAsyncKeyState(vk) & 0x8000)) ++stuck;
    std::printf("{\"result\":\"%s\",\"step\":%zu,\"sent\":%zu,\"imeChanged\":%s,\"stuck\":%d}\n", inputdriver::name(r.result), r.step, r.sent, r.imeChanged ? "true" : "false", stuck);
    return static_cast<int>(r.result);
}

// ---- 시험 창: 이 도구가 보낸 입력만 기록한다. 다른 입력이 오면 수만 세고 글 내용은 출력하지 않는다. ----
HWND edit = nullptr, stealTo = nullptr; WNDPROC editProc = nullptr; int others = 0;
bool mine() { return static_cast<ULONG_PTR>(GetMessageExtraInfo()) == kMark; }
LRESULT CALLBACK editHook(HWND h, UINT m, WPARAM w, LPARAM l) {
    if (m == WM_KEYDOWN || m == WM_KEYUP || m == WM_SYSKEYDOWN || m == WM_SYSKEYUP) {
        const bool down = m == WM_KEYDOWN || m == WM_SYSKEYDOWN;
        // IME 가 글쇠를 가져가면 VK_PROCESSKEY 로 온다
        if (mine()) { std::printf("key %s %llu\n", down ? "down" : "up", static_cast<unsigned long long>(w)); if (down && stealTo && w == VK_CONTROL) SetForegroundWindow(stealTo); }
        else if (down) ++others;
    }
    if (m == WM_LBUTTONDOWN || m == WM_LBUTTONUP) {
        POINT p{static_cast<short>(LOWORD(l)), static_cast<short>(HIWORD(l))}; ClientToScreen(h, &p);
        if (mine()) std::printf("button %s %ld %ld\n", m == WM_LBUTTONDOWN ? "down" : "up", p.x, p.y); else ++others;
    }
    if (m == WM_IME_STARTCOMPOSITION) std::printf("ime composition\n");
    std::fflush(stdout);
    return CallWindowProcW(editProc, h, m, w, l);
}
LRESULT CALLBACK windowProc(HWND h, UINT m, WPARAM w, LPARAM l) {
    if (m == WM_SETFOCUS && edit) { SetFocus(edit); return 0; }
    return DefWindowProcW(h, m, w, l);
}
int windowCommand(const std::vector<std::string>& args) {
    int ms = 0;
    for (size_t i = 0; i + 1 < args.size(); i += 2) {
        if (args[i] == "--ms") ms = std::atoi(args[i + 1].c_str());
        else if (args[i] == "--steal-to") stealTo = reinterpret_cast<HWND>(static_cast<ULONG_PTR>(_strtoui64(args[i + 1].c_str(), nullptr, 10)));
    }
    if (ms <= 0) { std::fprintf(stderr, "사용: window --ms <ms> [--steal-to <hwnd>]\n"); return 1; }
    WNDCLASSEXW wc{}; wc.cbSize = sizeof wc; wc.lpfnWndProc = windowProc; wc.hInstance = GetModuleHandleW(nullptr); wc.lpszClassName = L"SuzuneInputTest"; wc.hCursor = LoadCursorW(nullptr, MAKEINTRESOURCEW(32512));
    RegisterClassExW(&wc);
    const HWND h = CreateWindowExW(0, wc.lpszClassName, L"suzune input test window", WS_OVERLAPPEDWINDOW | WS_VISIBLE, 200, 200, 640, 400, nullptr, nullptr, wc.hInstance, nullptr);
    edit = CreateWindowExW(0, L"EDIT", L"", WS_CHILD | WS_VISIBLE | ES_MULTILINE, 0, 0, 620, 360, h, nullptr, wc.hInstance, nullptr);
    editProc = reinterpret_cast<WNDPROC>(SetWindowLongPtrW(edit, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(editHook)));
    SetForegroundWindow(h); SetFocus(edit);
    RECT r{}; GetWindowRect(edit, &r);
    std::printf("window pid=%lu hwnd=%llu edit=%ld,%ld,%ld,%ld\n", GetCurrentProcessId(), static_cast<unsigned long long>(reinterpret_cast<ULONG_PTR>(h)), r.left, r.top, r.right, r.bottom); std::fflush(stdout);
    const ULONGLONG end = GetTickCount64() + static_cast<ULONGLONG>(ms); MSG msg;
    while (GetTickCount64() < end) { while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) { TranslateMessage(&msg); DispatchMessageW(&msg); } Sleep(5); }
    wchar_t text[512]{}; GetWindowTextW(edit, text, 511);
    if (others) std::printf("other-input %d (text omitted)\n", others); else std::printf("text %s\n", utf8(text).c_str());
    return 0;
}
// 다른 입력이 들어온 상황: 표시 없는 F24 한 번. 지정한 시험 창이 전경일 때만 보낸다.
int pokeCommand(const std::vector<std::string>& args) {
    unsigned long pid = 0; int after = 0;
    for (size_t i = 0; i + 1 < args.size(); i += 2) { if (args[i] == "--pid") pid = std::strtoul(args[i + 1].c_str(), nullptr, 10); else if (args[i] == "--after") after = std::atoi(args[i + 1].c_str()); }
    if (!pid) return 1;
    Sleep(static_cast<DWORD>(after > 0 ? after : 0));
    if (pidOf(GetForegroundWindow()) != pid) { std::printf("poke skipped: not foreground\n"); return 3; }
    const bool ok = sendKey(VK_F24, false, 0) && sendKey(VK_F24, true, 0);
    std::printf("poke %s\n", ok ? "sent" : "failed");
    return ok ? 0 : 5;
}

}  // namespace

int main(int argc, char** argv) {
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    SetConsoleOutputCP(CP_UTF8);
    const std::string command = argc > 1 ? argv[1] : "";
    const std::vector<std::string> rest(argv + (argc > 1 ? 2 : 1), argv + argc);
    if (command == "run") return runCommand(rest);
    if (command == "window") return windowCommand(rest);
    if (command == "poke") return pokeCommand(rest);
    std::fprintf(stderr, "사용: suzune_input run|window|poke ... (docs/operations/input-tool.md)\n");
    return 1;
}
