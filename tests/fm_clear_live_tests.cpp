// 투명 모드의 배경만 비치는지(Issue #157, FW-10·12): 실제 앱(suzune.exe --mock, 임시 자료 폴더)을 색을 아는 창 위에 띄우고 화면의 점 색으로 본다.
// 실제 마우스·키 입력을 보낸다. 화면이 앱 창과 시험 창으로 덮이므로 CI 에서만 돌린다. 모델·네트워크·소리를 쓰지 않는다.
#include <windows.h>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <functional>
#include <string>
#include <vector>
#include "../src/fm.hpp"

static int failures = 0;
#define CHECK(c) do { if (!(c)) { std::printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); std::fflush(stdout); ++failures; } } while (0)

static COLORREF behind = RGB(255, 255, 255);
static int presses = 0;  // 뒤 창이 눌린 횟수
static LRESULT CALLBACK proc(HWND h, UINT m, WPARAM w, LPARAM l) {
    if (m == WM_ERASEBKGND) { RECT r; GetClientRect(h, &r); const HBRUSH b = CreateSolidBrush(behind); FillRect(reinterpret_cast<HDC>(w), &r, b); DeleteObject(b); return 1; }
    if (m == WM_LBUTTONDOWN) ++presses;
    return DefWindowProcW(h, m, w, l);
}
static void rest(int ms) {
    const ULONGLONG end = GetTickCount64() + ms;
    do { MSG m; while (PeekMessageW(&m, nullptr, 0, 0, PM_REMOVE)) { TranslateMessage(&m); DispatchMessageW(&m); } Sleep(5); } while (GetTickCount64() < end);
}
static bool eventually(const std::function<bool()>& ok, int ms) {
    for (const ULONGLONG end = GetTickCount64() + ms; GetTickCount64() < end; rest(100)) if (ok()) return true;
    return ok();
}

struct Shot { RECT at{}; int w = 0, h = 0; std::vector<DWORD> px; COLORREF get(int x, int y) const { const DWORD p = px[static_cast<size_t>(y) * w + x]; return RGB(p >> 16 & 255, p >> 8 & 255, p & 255); } };
static Shot shoot(HWND h, const char* name) {  // 화면에 실제로 보이는 것
    Shot s; GetWindowRect(h, &s.at); s.w = s.at.right - s.at.left; s.h = s.at.bottom - s.at.top; s.px.resize(static_cast<size_t>(s.w) * s.h);
    const HDC screen = GetDC(nullptr), memory = CreateCompatibleDC(screen); const HBITMAP bitmap = CreateCompatibleBitmap(screen, s.w, s.h); const HGDIOBJ old = SelectObject(memory, bitmap);
    BitBlt(memory, 0, 0, s.w, s.h, screen, s.at.left, s.at.top, SRCCOPY | CAPTUREBLT);
    SelectObject(memory, old);
    BITMAPINFO info{}; info.bmiHeader = {sizeof(BITMAPINFOHEADER), s.w, -s.h, 1, 32, BI_RGB, 0, 0, 0, 0, 0};
    GetDIBits(memory, bitmap, 0, s.h, s.px.data(), &info, DIB_RGB_COLORS);
    DeleteObject(bitmap); DeleteDC(memory); ReleaseDC(nullptr, screen);
    char dir[MAX_PATH] = {};
    if (GetEnvironmentVariableA("SUZUNE_SHOTS", dir, MAX_PATH)) {
        const DWORD bytes = static_cast<DWORD>(s.px.size() * 4); BITMAPFILEHEADER f{0x4D42, static_cast<DWORD>(sizeof f + sizeof(BITMAPINFOHEADER) + bytes), 0, 0, sizeof f + sizeof(BITMAPINFOHEADER)};
        std::ofstream o(std::filesystem::path(dir) / (std::string(name) + ".bmp"), std::ios::binary);
        o.write(reinterpret_cast<const char*>(&f), sizeof f); o.write(reinterpret_cast<const char*>(&info.bmiHeader), sizeof info.bmiHeader); o.write(reinterpret_cast<const char*>(s.px.data()), bytes);
    }
    return s;
}
static bool near_(COLORREF a, int r, int g, int b, int off = 4) { return std::abs(GetRValue(a) - r) <= off && std::abs(GetGValue(a) - g) <= off && std::abs(GetBValue(a) - b) <= off; }
static void show(const char* what, COLORREF c) { std::printf("[clear] %s rgb(%d,%d,%d)\n", what, GetRValue(c), GetGValue(c), GetBValue(c)); std::fflush(stdout); }

static void mouse(DWORD flags) { INPUT in{}; in.type = INPUT_MOUSE; in.mi.dwFlags = flags; SendInput(1, &in, sizeof in); }
static void press(int x, int y) { SetCursorPos(x, y); rest(100); mouse(MOUSEEVENTF_LEFTDOWN); rest(50); mouse(MOUSEEVENTF_LEFTUP); rest(300); }
static void keys(std::vector<WORD> down) {
    for (const WORD k : down) { INPUT in{}; in.type = INPUT_KEYBOARD; in.ki.wVk = k; SendInput(1, &in, sizeof in); rest(20); }
    for (size_t i = down.size(); i--;) { INPUT in{}; in.type = INPUT_KEYBOARD; in.ki.wVk = down[i]; in.ki.dwFlags = KEYEVENTF_KEYUP; SendInput(1, &in, sizeof in); rest(20); }
}
static void type(const wchar_t* text) {
    for (; *text; ++text) for (const DWORD up : {0ul, static_cast<DWORD>(KEYEVENTF_KEYUP)}) { INPUT in{}; in.type = INPUT_KEYBOARD; in.ki.wScan = *text; in.ki.dwFlags = KEYEVENTF_UNICODE | up; SendInput(1, &in, sizeof in); rest(10); }
    keys({VK_RETURN});
}

// 재현용(머지하지 않음): CI 의 화면 크기와 배율을 바꾼다
static int display(int w, int hgt, int percent) {
    DEVMODEW d{}; d.dmSize = sizeof d; d.dmPelsWidth = w; d.dmPelsHeight = hgt; d.dmFields = DM_PELSWIDTH | DM_PELSHEIGHT;
    std::printf("[proof] 크기 %dx%d -> %ld\n", w, hgt, ChangeDisplaySettingsExW(nullptr, &d, nullptr, 0, nullptr)); Sleep(2000);
    UINT32 np = 0, nm = 0; GetDisplayConfigBufferSizes(QDC_ONLY_ACTIVE_PATHS, &np, &nm); std::vector<DISPLAYCONFIG_PATH_INFO> paths(np); std::vector<DISPLAYCONFIG_MODE_INFO> modes(nm);
    if (QueryDisplayConfig(QDC_ONLY_ACTIVE_PATHS, &np, paths.data(), &nm, modes.data(), nullptr) || !np) { std::puts("[proof] 화면 정보를 읽지 못함"); return 1; }
    struct Get { DISPLAYCONFIG_DEVICE_INFO_HEADER h; INT32 lo, cur, hi; } g{}; g.h.type = static_cast<DISPLAYCONFIG_DEVICE_INFO_TYPE>(-3); g.h.size = sizeof g; g.h.adapterId = paths[0].sourceInfo.adapterId; g.h.id = paths[0].sourceInfo.id;
    const LONG a = DisplayConfigGetDeviceInfo(&g.h);
    const int steps[] = {100, 125, 150, 175, 200, 225, 250, 300, 350, 400, 450, 500}; int want = 0; while (steps[want] != percent) ++want;
    struct Set { DISPLAYCONFIG_DEVICE_INFO_HEADER h; INT32 rel; } s{}; s.h = g.h; s.h.type = static_cast<DISPLAYCONFIG_DEVICE_INFO_TYPE>(-4); s.h.size = sizeof s; s.rel = want + g.lo;
    const LONG b = DisplayConfigSetDeviceInfo(&s.h); Sleep(2000);
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2); UINT dpi = 0; { const HWND t = CreateWindowExW(0, L"STATIC", L"", WS_POPUP, 0, 0, 1, 1, nullptr, nullptr, nullptr, nullptr); dpi = GetDpiForWindow(t); DestroyWindow(t); }
    std::printf("[proof] 배율 %d: 읽기 %ld(%d %d %d) 쓰기 %ld, 지금 dpi %u, 화면 %dx%d\n", percent, a, g.lo, g.cur, g.hi, b, dpi, GetSystemMetrics(SM_CXSCREEN), GetSystemMetrics(SM_CYSCREEN));
    return 0;
}
int main(int argc, char** argv) {
    const std::string mode = argc > 1 ? argv[1] : "";
    if (mode == "display") return display(std::atoi(argv[2]), std::atoi(argv[3]), std::atoi(argv[4]));
    setvbuf(stdout, nullptr, _IONBF, 0);
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    WNDCLASSEXW wc{}; wc.cbSize = sizeof wc; wc.lpfnWndProc = proc; wc.hInstance = GetModuleHandleW(nullptr); wc.hCursor = LoadCursorW(nullptr, MAKEINTRESOURCEW(32512)); wc.lpszClassName = L"SuzuneClearTestBehind"; RegisterClassExW(&wc);
    const HWND back = CreateWindowExW(WS_EX_NOACTIVATE, wc.lpszClassName, L"behind", WS_POPUP | WS_VISIBLE, 0, 0, GetSystemMetrics(SM_CXSCREEN), GetSystemMetrics(SM_CYSCREEN), nullptr, nullptr, wc.hInstance, nullptr);
    auto paintBack = [&](COLORREF c) { behind = c; InvalidateRect(back, nullptr, TRUE); UpdateWindow(back); rest(400); };
    paintBack(RGB(255, 255, 255));

    wchar_t self[MAX_PATH]; GetModuleFileNameW(nullptr, self, MAX_PATH);
    const auto exe = std::filesystem::path(self).parent_path() / L"suzune.exe";
    const auto data = std::filesystem::temp_directory_path() / (L"suzune-clear-" + std::to_wstring(GetCurrentProcessId()));
    std::filesystem::create_directories(data);
    SetEnvironmentVariableW(L"LOCALAPPDATA", data.c_str()); SetEnvironmentVariableW(L"APPDATA", data.c_str());  // 화면의 자료도 임시 폴더에 둔다
    std::wstring command = L"\"" + exe.wstring() + L"\" --mock --persona=suzune --port=8957 \"--data-dir=" + data.wstring() + L"\"";
    STARTUPINFOW si{}; si.cb = sizeof si; PROCESS_INFORMATION pi{};
    if (!CreateProcessW(exe.c_str(), command.data(), nullptr, nullptr, FALSE, 0, nullptr, nullptr, &si, &pi)) { std::printf("FAIL 앱을 켜지 못함 %lu\n", GetLastError()); return 1; }

    HWND h = nullptr;
    auto find = [&] {
        for (HWND w = FindWindowExW(nullptr, nullptr, L"SuzuneShell", nullptr); w; w = FindWindowExW(nullptr, w, L"SuzuneShell", nullptr)) { DWORD pid = 0; GetWindowThreadProcessId(w, &pid); if (pid == pi.dwProcessId && IsWindowVisible(w)) { h = w; return true; } }
        return false;
    };
    CHECK(eventually(find, 30000));
    if (h) {
        auto pixel = [&](int fromRight, int fromTop) { RECT r; GetWindowRect(h, &r); const HDC dc = GetDC(nullptr); const COLORREF c = GetPixel(dc, r.right - fromRight, fromTop < 0 ? (r.top + r.bottom) / 2 : r.top + fromTop); ReleaseDC(nullptr, dc); return c; };
        auto ask = [&](fm::Ask a) { return static_cast<fm::Outcome>(SendMessageW(h, WM_APP + 20, static_cast<WPARAM>(a), 0) - 1); };  // fmwin::kAskMessage
        auto on = [&] { return !(GetWindowLongPtrW(h, GWL_STYLE) & WS_CAPTION); };
        // 화면이 준비되기 전에는 켜지지 않는다(처음 실행은 느리다). 켜질 때까지 기다렸다가 끄고, 원래 창의 어두운 화면이 그려진 뒤에 시작한다
        CHECK(eventually([&] { return ask(fm::Ask::On) == fm::Outcome::On; }, 60000)); rest(2000); CHECK(ask(fm::Ask::Off) == fm::Outcome::Off);
        CHECK(eventually([&] { return GetRValue(pixel(200, -1)) < 60; }, 20000)); rest(2000);
        const UINT dpi = GetDpiForWindow(h);
        auto px = [&](int dip) { return MulDiv(dip, static_cast<int>(dpi), 96); };
        const Shot normal = shoot(h, "normal-before");
        if (mode == "minutes") {  // web/app.js 가 하루의 시계를 차례로 적고 몇 번째 분인지를 왼쪽 위의 네모 12개로 알린다. 분마다 시계 둘레를 그대로 모은다
            RECT box; GetWindowRect(h, &box); POINT o{0, 0}; ClientToScreen(h, &o); RECT c; GetClientRect(h, &c); const int ox = o.x - box.left, oy = o.y - box.top;
            const int x0 = ox + c.right / 2 + px(100), y0 = oy + c.bottom - px(48), w = px(140), hh = px(48); std::vector<char> seen(1440); int got = 0;
            char dir[MAX_PATH] = {}; GetEnvironmentVariableA("SUZUNE_SHOTS", dir, MAX_PATH); SetEnvironmentVariableA("SUZUNE_SHOTS", nullptr); std::ofstream out(std::filesystem::path(dir) / "minutes.bin", std::ios::binary);
            const int head[] = {x0, y0, w, hh}; out.write(reinterpret_cast<const char*>(head), sizeof head);
            for (const ULONGLONG end = GetTickCount64() + 420000; got < 1440 && GetTickCount64() < end; Sleep(5)) {
                const Shot s = shoot(h, "minute"); int n = 0, ones = 0;
                for (int i = 0; i < 12; ++i) { const bool bit = GetGValue(s.get(ox + px(24 + i * 12), oy + px(8))) > 128; if (i < 11) { n |= bit << i; ones += bit; } else if (bit != (ones % 2 == 0)) n = 9999; }
                if (n >= 1440 || seen[n]) continue;
                seen[n] = 1; ++got; out.write(reinterpret_cast<const char*>(&n), sizeof n);
                for (int y = 0; y < hh; ++y) out.write(reinterpret_cast<const char*>(&s.px[static_cast<size_t>(y0 + y) * s.w + x0]), w * 4);
            }
            std::printf("[proof] 모은 분 %d, dpi %u, 창 %dx%d\n", got, dpi, normal.w, normal.h); TerminateProcess(pi.hProcess, 0); return got == 1440 ? 0 : 1;
        }
        const LONG_PTR style = GetWindowLongPtrW(h, GWL_STYLE), exStyle = GetWindowLongPtrW(h, GWL_EXSTYLE);
        std::printf("[clear] 화면 %dx%d dpi %u, 원래 창 %dx%d\n", GetSystemMetrics(SM_CXSCREEN), GetSystemMetrics(SM_CYSCREEN), dpi, normal.w, normal.h);

        // FW-10: 배경은 45%, 단추와 글자는 뒤에 무엇이 있어도 그대로
        CHECK(ask(fm::Ask::On) == fm::Outcome::On); rest(1500);
        CHECK(!(GetWindowLongPtrW(h, GWL_EXSTYLE) & WS_EX_LAYERED));  // 배경만 비치는 방식으로 켜졌다
        struct Seen { Shot s; COLORREF blank, grip, top, button, corner; int brightest = 0; };
        auto look = [&](const char* name) {
            Seen v; v.s = shoot(h, name);
            v.blank = v.s.get(v.s.w / 2, v.s.h / 2); v.grip = v.s.get(px(3), v.s.h / 2); v.top = v.s.get(v.s.w / 2, px(3)); v.corner = v.s.get(0, 0);
            v.button = v.s.get(v.s.w - px(10 + 8 + 1 + 4), v.s.h - px(18 + 7 + 7 + 1) - px(40));  // 보내기 단추의 왼쪽 위가 아닌 안쪽
            for (int y = px(8); y < px(30); ++y) for (int x = px(8); x < px(110); ++x) { const COLORREF c = v.s.get(x, y); v.brightest = (std::max)(v.brightest, (std::min)({(int)GetRValue(c), (int)GetGValue(c), (int)GetBValue(c)})); }  // 제목 글자의 가장 밝은 점
            std::printf("[clear] %s 크기 %dx%d 글자 %d\n", name, v.s.w, v.s.h, v.brightest); show("빈 곳", v.blank); show("왼쪽 띠", v.grip); show("위쪽 띠", v.top); show("단추", v.button); show("모서리", v.corner);
            return v;
        };
        const Seen white = look("clear-white");
        paintBack(RGB(0, 0, 0)); const Seen black = look("clear-black");
        paintBack(RGB(255, 0, 0)); const Seen red = look("clear-red");
        for (const COLORREF c : {white.blank, white.grip}) CHECK(near_(c, 148, 149, 150));
        for (const COLORREF c : {black.blank, black.grip}) CHECK(near_(c, 8, 9, 9));
        for (const COLORREF c : {red.blank, red.grip}) CHECK(near_(c, 148, 9, 9));
        CHECK(white.corner == RGB(255, 255, 255) && black.corner == RGB(0, 0, 0));
        CHECK(white.button == black.button && white.button == red.button);
        CHECK(black.brightest >= 225 && white.brightest >= 225);  // 창 전체를 흐리게 하면 190/255 를 넘지 못한다

        // 빈 곳과 띠를 눌러도 뒤 창이 눌리지 않는다. 띠는 실제 마우스로 끌린다
        const RECT at = white.s.at; presses = 0;
        press(at.left + white.s.w / 2, at.top + white.s.h / 2); press(at.left + px(3), at.top + white.s.h / 2);
        CHECK(presses == 0 && on());
        SetCursorPos(at.left + px(3), at.top + white.s.h / 2); rest(100); mouse(MOUSEEVENTF_LEFTDOWN); rest(50);
        for (int i = 1; i <= 10; ++i) { SetCursorPos(at.left + px(3) - px(6) * i, at.top + white.s.h / 2); rest(40); }
        mouse(MOUSEEVENTF_LEFTUP); rest(600);
        const Seen wide = look("clear-dragged");
        std::printf("[clear] 끌기: 폭 %d -> %d\n", white.s.w, wide.s.w);
        CHECK(std::abs(wide.s.w - white.s.w - px(60)) <= 2 && wide.s.at.right == at.right && presses == 0);
        CHECK(near_(wide.grip, 148, 9, 9) && near_(wide.blank, 148, 9, 9));

        // FW-12: 새로 고침해도 같은 모양
        press(at.left + white.s.w / 2, at.top + white.s.h / 2); keys({VK_F5}); rest(5000);
        CHECK(eventually([&] { return near_(pixel(200, -1), 148, 9, 9); }, 30000)); rest(1000);
        const Seen again = look("clear-reloaded");
        CHECK(near_(again.blank, 148, 9, 9) && near_(again.grip, 148, 9, 9));

        // FW-12: 끄기 다섯 가지. 끌 때마다 원래 창은 전처럼 불투명하다
        const std::pair<const char*, std::function<void()>> ways[] = {
            {"/fm", [] { type(L"/fm"); }}, {"/n", [] { type(L"/n"); }}, {"hotkey", [] { keys({VK_CONTROL, VK_MENU, 'K'}); }},
            {"button", [&] { RECT r; GetWindowRect(h, &r); press(r.right - px(40), r.top + px(6 + 14)); }}, {"alt-f4", [] { keys({VK_MENU, VK_F4}); }}};
        for (const auto& way : ways) {
            if (!on()) CHECK(ask(fm::Ask::On) == fm::Outcome::On);
            CHECK(eventually([&] { RECT r; GetWindowRect(h, &r); return r.top == again.s.at.top; }, 10000)); rest(300);  // 켠 직후에는 성능 오버레이가 커지면서 입력창이 한 번 옮겨진다
            way.second();
            const bool off = eventually([&] { return !on(); }, 5000);
            if (!off) std::printf("  끄기 %s\n", way.first);
            CHECK(off);
            if (!off) ask(fm::Ask::Off);
            CHECK(WaitForSingleObject(pi.hProcess, 0) == WAIT_TIMEOUT);
            rest(500);  // 창 틀을 다시 그리는 동안 Windows 가 원래 창 크기의 영역을 잠깐 둔다
            HRGN region = CreateRectRgn(0, 0, 0, 0); CHECK(GetWindowRgn(h, region) == ERROR); DeleteObject(region);
            CHECK(GetWindowLongPtrW(h, GWL_STYLE) == style && GetWindowLongPtrW(h, GWL_EXSTYLE) == exStyle);
        }
        SetCursorPos(0, 0);
        // 창 아래 시계(시:분)의 글자 자리: 오른쪽 반에서 아래부터 둘째 글자 줄(첫째는 AI 안내). 못 찾으면 빈 자리다
        auto clock = [&](const Shot& s) {
            RECT at{}; int line = 0; bool was = false;
            for (int y = s.h - px(10); y-- > 0;) {
                int left = s.w, right = 0;
                for (int x = s.w / 2; x < s.w - px(10); ++x) if (GetGValue(s.get(x, y)) >= 40) { left = (std::min)(left, x); right = x + 1; }
                const bool lit = right > 0;
                if (lit && !was) ++line;
                if (line == 2 && !lit) break;
                if (line == 2) { const RECT row{left, y, right, y + 1}; UnionRect(&at, &at, &row); }
                was = lit;
            }
            return at;
        };
        // 다른 점의 비율. 화면에 보이지 않는 창 틀(크기를 바꾸는 테두리)과 skip 은 뺀다
        auto differ = [&](const Shot& a, const Shot& b, int from, const RECT& skip) {
            if (a.px.size() != b.px.size()) return 1.;
            size_t n = 0, all = 0; for (int y = px(10); y < a.h - px(10); ++y) for (int x = (std::max)(px(10), from); x < a.w - px(10); ++x) if (!PtInRect(&skip, {x, y})) { ++all; n += a.get(x, y) != b.get(x, y); }
            return static_cast<double>(n) / all;
        };
        paintBack(RGB(255, 255, 255)); rest(1000); const Shot offWhite = shoot(h, "normal-after-white");
        paintBack(RGB(0, 0, 0)); rest(1000); const Shot offBlack = shoot(h, "normal-after-black");
        // 두 화면을 찍는 사이에 분이 바뀔 수 있다. 시계의 글자 자리만 빼고 나머지는 한 점도 다르면 안 된다
        const RECT before = clock(normal), after = clock(offWhite);
        RECT digits; UnionRect(&digits, &before, &after); InflateRect(&digits, px(2), px(2));
        std::printf("[clear] 끈 뒤: 흰 바탕과 검은 바탕의 차이 %.5f, 켜기 전과의 차이(대화가 없는 오른쪽 반, 시계 %ldx%ld 를 뺌) %.5f\n", differ(offWhite, offBlack, 0, RECT{}), digits.right - digits.left, digits.bottom - digits.top, differ(normal, offWhite, normal.w / 2, digits));
        CHECK(differ(offWhite, offBlack, 0, RECT{}) < .001);  // 깜박이는 커서만 다를 수 있다
        CHECK(!IsRectEmpty(&before) && !IsRectEmpty(&after) && digits.right - digits.left <= px(45) && digits.bottom - digits.top <= px(14));  // 뺀 자리는 시계 하나만 하다
        CHECK(differ(normal, offWhite, normal.w / 2, digits) == 0);
        PostMessageW(h, WM_APP + 60, 0, 0);  // shell::kQuitMessage
    }
    if (WaitForSingleObject(pi.hProcess, 10000) != WAIT_OBJECT_0) { CHECK(!"앱이 끝나지 않음"); TerminateProcess(pi.hProcess, 1); WaitForSingleObject(pi.hProcess, 5000); }
    CloseHandle(pi.hThread); CloseHandle(pi.hProcess); DestroyWindow(back);
    std::error_code ec; std::filesystem::remove_all(data, ec);
    std::printf(failures ? "FAILED %d\n" : "all passed\n", failures);
    return failures ? 1 : 0;
}
