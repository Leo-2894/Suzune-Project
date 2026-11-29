// 시험 앱에 실제 입력을 보내는 시험 도구(Issue #50 범위 8). 제품이 아니다. 안전 조건과 단계는 driver.hpp, 사용법은 docs/operations/input-tool.md.
//   suzune_input run --pid <시험 프로세스> [--pid ...] [--wait-idle <초>] <동작...>
//   suzune_input window --ms <ms> [--steal-to <hwnd>]     받은 입력을 확인하는 시험 창
//   suzune_input poke --pid <시험 창 프로세스> --after <ms>   "사용자 입력"을 흉내 내 중단 조건을 확인한다
//   suzune_input user-check                                    사용자가 직접 마우스·키보드를 써서 중단을 확인한다(Issue #52 INP-02)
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
bool lastInput(unsigned long long& out) {
    LASTINPUTINFO li{}; li.cbSize = sizeof li;
    if (!GetLastInputInfo(&li)) return false;
    out = inputdriver::tickTime(GetTickCount64(), li.dwTime);
    return true;
}
// 시작 조건이 될 때까지(최대 seconds) 기다리기만 한다(아무것도 보내지 않는다). 읽지 못하면 바로 돌아가 run 이 거절한다.
void waitIdle(int seconds) {
    unsigned long long last = 0;
    for (const ULONGLONG end = GetTickCount64() + 1000ULL * seconds; lastInput(last) && GetTickCount64() - last < inputdriver::kIdleMs && GetTickCount64() < end;) Sleep(1000);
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

// 시험하는 동안 이 도구의 표시(kMark)가 없는 키보드·마우스 입력이 있었는지와, 감시가 마지막으로 입력을 본 시각만 남긴다.
// 저수준 훅이 받는 항목에서 표시(dwExtraInfo) 말고는 읽지 않는다: 어떤 키였는지, 어디였는지는 보지도 남기지도 않는다. 시험이 끝나면 해제한다.
std::atomic<bool> foreign{false};
std::atomic<unsigned long long> seen{0};
void note(ULONG_PTR mark) { if (mark != kMark) foreign = true; seen = GetTickCount64(); }  // 다른 입력을 먼저 알리고 본 시각을 바꾼다
LRESULT CALLBACK onKey(int code, WPARAM w, LPARAM l) { if (code == HC_ACTION) note(reinterpret_cast<const KBDLLHOOKSTRUCT*>(l)->dwExtraInfo); return CallNextHookEx(nullptr, code, w, l); }
LRESULT CALLBACK onMouse(int code, WPARAM w, LPARAM l) { if (code == HC_ACTION) note(reinterpret_cast<const MSLLHOOKSTRUCT*>(l)->dwExtraInfo); return CallNextHookEx(nullptr, code, w, l); }
class Watch {
public:
    bool start() {  // 훅은 메시지를 받는 전용 스레드에 건다
        std::promise<bool> ready; auto ok = ready.get_future();
        thread_ = std::thread([this, &ready] {
            MSG msg; PeekMessageW(&msg, nullptr, WM_USER, WM_USER, PM_NOREMOVE);
            id_ = GetCurrentThreadId();
            const HHOOK key = SetWindowsHookExW(WH_KEYBOARD_LL, onKey, GetModuleHandleW(nullptr), 0), mouse = SetWindowsHookExW(WH_MOUSE_LL, onMouse, GetModuleHandleW(nullptr), 0);
            seen = GetTickCount64();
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

std::atomic<inputdriver::Driver*> active{nullptr};
BOOL WINAPI onConsoleEnd(DWORD) { if (inputdriver::Driver* d = active.load()) d->stop(); return FALSE; }  // Ctrl+C·콘솔 닫기: 누른 것을 떼고 다시 보내지 않는다

// 감시를 걸고 단계를 실행해 결과 한 줄(JSON)을 낸다. 한 프로세스에서 한 번만 부른다.
inputdriver::Report execute(const std::set<unsigned long>& pids, const std::vector<inputdriver::Step>& steps) {
    inputdriver::Report r;
    Watch watch;
    if (!watch.start()) r.result = inputdriver::Result::Unsupported;
    else {
        inputdriver::Os os;
        os.foreignInput = [] { return foreign.load(); };
        os.now = [] { return static_cast<unsigned long long>(GetTickCount64()); };
        os.lastInput = lastInput;
        os.lastSeen = [] { return seen.load(); };
        os.foregroundPid = [] { return pidOf(GetForegroundWindow()); };
        os.pidAt = [](int x, int y) { const HWND h = WindowFromPoint(POINT{x, y}); return pidOf(h ? GetAncestor(h, GA_ROOT) : nullptr); };
        os.onScreen = [](int x, int y) { return MonitorFromPoint(POINT{x, y}, MONITOR_DEFAULTTONULL) != nullptr; };
        os.down = [](const inputdriver::Event& e) { return (GetAsyncKeyState(e.kind == inputdriver::Event::ButtonDown ? VK_LBUTTON : static_cast<int>(e.vk)) & 0x8000) != 0; };
        os.hangulMode = hangulMode;
        os.sleep = [](unsigned ms) { Sleep(ms); };
        os.send = send;
        static inputdriver::Driver driver(os, pids);  // 종료 처리 스레드가 늦게 불러도 살아 있게 static
        active = &driver; SetConsoleCtrlHandler(onConsoleEnd, TRUE);
        r = driver.run(steps);
        active = nullptr;
    }
    std::printf("{\"result\":\"%s\",\"step\":%zu,\"sent\":%zu,\"imeChanged\":%s,\"stuck\":%u", inputdriver::name(r.result), r.step, r.sent, r.imeChanged ? "true" : "false", r.stuck);
    if (r.stuck) std::printf(",\"cause\":\"%s\"", inputdriver::name(r.cause));
    std::printf("}\n"); std::fflush(stdout);
    return r;
}

int runCommand(const std::vector<std::string>& args) {
    std::set<unsigned long> pids; int wait = 0; std::vector<std::string> words; size_t i = 0;
    for (; i + 1 < args.size() && (args[i] == "--pid" || args[i] == "--wait-idle"); i += 2) {
        int n = 0; if (!inputdriver::parseNumber(args[i + 1], n) || n <= 0) { std::fprintf(stderr, "%s 의 값이 올바르지 않아\n", args[i].c_str()); return 1; }
        if (args[i] == "--pid") pids.insert(static_cast<unsigned long>(n)); else wait = n;
    }
    words.assign(args.begin() + static_cast<long long>(i), args.end());
    std::vector<inputdriver::Step> steps; std::string why;
    if (pids.empty() || !inputdriver::parseSteps(words, steps, why)) { std::fprintf(stderr, "사용: run --pid <n> [--wait-idle <초>] <동작...>. %s\n", why.c_str()); return 1; }
    waitIdle(wait);
    return static_cast<int>(execute(pids, steps).result);
}

// ---- 시험 창: 이 도구가 보낸 입력만 기록한다. 다른 입력이 오면 수만 세고 글 내용은 출력하지 않는다. ----
HWND edit = nullptr, stealTo = nullptr; WNDPROC editProc = nullptr; int others = 0; bool quiet = false;  // quiet: 받은 입력을 출력하지 않는다(user-check)
bool mine() { return static_cast<ULONG_PTR>(GetMessageExtraInfo()) == kMark; }
LRESULT CALLBACK editHook(HWND h, UINT m, WPARAM w, LPARAM l) {
    if (m == WM_KEYDOWN || m == WM_KEYUP || m == WM_SYSKEYDOWN || m == WM_SYSKEYUP) {
        const bool down = m == WM_KEYDOWN || m == WM_SYSKEYDOWN;
        // IME 가 글쇠를 가져가면 VK_PROCESSKEY 로 온다
        if (mine()) { if (!quiet) std::printf("key %s %llu\n", down ? "down" : "up", static_cast<unsigned long long>(w)); if (down && stealTo && w == VK_CONTROL) SetForegroundWindow(stealTo); }
        else if (down) ++others;
    }
    if (m == WM_LBUTTONDOWN || m == WM_LBUTTONUP) {
        POINT p{static_cast<short>(LOWORD(l)), static_cast<short>(HIWORD(l))}; ClientToScreen(h, &p);
        if (!mine()) ++others; else if (!quiet) std::printf("button %s %ld %ld\n", m == WM_LBUTTONDOWN ? "down" : "up", p.x, p.y);
    }
    if (m == WM_IME_STARTCOMPOSITION && !quiet) std::printf("ime composition\n");
    std::fflush(stdout);
    return CallWindowProcW(editProc, h, m, w, l);
}
LRESULT CALLBACK windowProc(HWND h, UINT m, WPARAM w, LPARAM l) {
    if (m == WM_SETFOCUS && edit) { SetFocus(edit); return 0; }
    return DefWindowProcW(h, m, w, l);
}
// 시험 창을 만들어 앞으로 가져오고 입력칸의 화면 자리를 돌려준다. 만든 스레드가 메시지를 받아야 한다.
HWND createTestWindow(RECT& editRect) {
    WNDCLASSEXW wc{}; wc.cbSize = sizeof wc; wc.lpfnWndProc = windowProc; wc.hInstance = GetModuleHandleW(nullptr); wc.lpszClassName = L"SuzuneInputTest"; wc.hCursor = LoadCursorW(nullptr, MAKEINTRESOURCEW(32512));
    RegisterClassExW(&wc);
    const HWND h = CreateWindowExW(0, wc.lpszClassName, L"suzune input test window", WS_OVERLAPPEDWINDOW | WS_VISIBLE, 200, 200, 640, 400, nullptr, nullptr, wc.hInstance, nullptr);
    edit = CreateWindowExW(0, L"EDIT", L"", WS_CHILD | WS_VISIBLE | ES_MULTILINE, 0, 0, 620, 360, h, nullptr, wc.hInstance, nullptr);
    editProc = reinterpret_cast<WNDPROC>(SetWindowLongPtrW(edit, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(editHook)));
    SetForegroundWindow(h); SetFocus(edit);
    GetWindowRect(edit, &editRect);
    return h;
}
void pumpFor(ULONGLONG ms, const std::atomic<bool>* done = nullptr) {
    const ULONGLONG end = GetTickCount64() + ms; MSG msg;
    while (GetTickCount64() < end && !(done && *done)) { while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) { TranslateMessage(&msg); DispatchMessageW(&msg); } Sleep(5); }
}
int windowCommand(const std::vector<std::string>& args) {
    int ms = 0;
    for (size_t i = 0; i + 1 < args.size(); i += 2) {
        if (args[i] == "--ms") ms = std::atoi(args[i + 1].c_str());
        else if (args[i] == "--steal-to") stealTo = reinterpret_cast<HWND>(static_cast<ULONG_PTR>(_strtoui64(args[i + 1].c_str(), nullptr, 10)));
    }
    if (ms <= 0) { std::fprintf(stderr, "사용: window --ms <ms> [--steal-to <hwnd>]\n"); return 1; }
    RECT r{}; const HWND h = createTestWindow(r);
    std::printf("window pid=%lu hwnd=%llu edit=%ld,%ld,%ld,%ld\n", GetCurrentProcessId(), static_cast<unsigned long long>(reinterpret_cast<ULONG_PTR>(h)), r.left, r.top, r.right, r.bottom); std::fflush(stdout);
    pumpFor(static_cast<ULONGLONG>(ms));
    wchar_t text[512]{}; GetWindowTextW(edit, text, 511);
    if (others) std::printf("other-input %d (text omitted)\n", others); else std::printf("text %s\n", utf8(text).c_str());
    return 0;
}
// 사용자 확인: 자기 시험 창을 띄우고, 5분 쉰 뒤에 끌기·단축키·글자를 약 1분 되풀이한다. 사용자가 마우스나 키를 쓰면 멈춰야 한다.
// 창은 실행 직후에 띄운다: 몇 분 뒤에 새로 만든 창은 전경 잠금 때문에 앞으로 나오지 못할 수 있다(실측).
int userCheckCommand() {
    quiet = true;
    std::atomic<bool> done{false};
    std::promise<HWND> ready; auto window = ready.get_future();
    std::thread ui([&] { RECT r{}; ready.set_value(createTestWindow(r)); pumpFor(3600 * 1000, &done); });  // 창의 메시지는 만든 스레드가 받는다
    const HWND h = window.get();
    std::printf("시험 창(suzune input test window)이 맨 앞에 보이지 않으면 지금 한 번 클릭해.\n"
                "그다음 PC를 만지지 마. 마우스와 키보드가 5분 동안 조용하면 시험 창에 입력이 시작돼.\n"
                "입력이 보이면 마우스를 움직이거나(첫 번째 확인), 아무 글자 키를 눌러(두 번째 확인).\n");
    std::fflush(stdout);
    waitIdle(30 * 60);
    SetForegroundWindow(h);
    RECT r{}; GetWindowRect(edit, &r);
    const std::string left = std::to_string(r.left + 40), right = std::to_string(r.right - 40), y = std::to_string((r.top + r.bottom) / 2);
    std::vector<std::string> words;
    for (int i = 0; i < 40; ++i) words.insert(words.end(), {"drag", left, y, right, y, "hotkey", "Shift+F13", "text", "suzune ", "wait", "300"});
    std::vector<inputdriver::Step> steps; std::string why;
    inputdriver::parseSteps(words, steps, why);
    const inputdriver::Report result = execute({GetCurrentProcessId()}, steps);
    done = true; ui.join();
    using inputdriver::Result;
    if (result.result == Result::UserInput) std::printf("\n정상: 네 입력을 알아채고 멈췄어. 눌린 채 남은 키·단추는 0개야.\n");
    else if (result.result == Result::Done) std::printf("\n확인 안 됨: 입력을 끝까지 보냈어. 마우스나 키를 썼는데 이 줄이 보이면 실패야.\n");
    else if (result.result == Result::NotIdle) std::printf("\n확인 안 됨: 30분 안에 5분 동안 조용한 때가 없어 보내지 않았어. 다시 실행해 줘.\n");
    else if (result.result == Result::NotForeground) std::printf("\n확인 안 됨: 시험 창이 맨 앞이 아니라 멈췄어. 다시 실행해 줘.\n");
    else std::printf("\n통과 아님: %s (눌린 채 %u개). 위의 결과 줄을 알려 줘.\n", inputdriver::name(result.result), result.stuck);
    return static_cast<int>(result.result);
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
    if (command == "user-check" && rest.empty()) return userCheckCommand();
    std::fprintf(stderr, "사용: suzune_input run|window|poke|user-check ... (docs/operations/input-tool.md)\n");
    return 1;
}
