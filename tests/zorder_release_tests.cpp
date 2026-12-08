// 항상 위 해제가 끝내 반영되지 않았을 때(Issue #93 PP-09): 버려두지 않고 나중에 다시 풀며, 그 사이 일부러 항상 위로 둔 창은 풀지 않는다.
// 해제를 거부하는 창(WM_WINDOWPOSCHANGING 에서 순서 변경을 막는다)으로 실패를 만든다. 창은 보이지 않는다.
#include <windows.h>
#include <cstdio>
#include "../src/zorder.hpp"

static int failures = 0;
#define CHECK(c) do { if (!(c)) { std::printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); ++failures; } } while (0)

static bool refuse = false;
static int refused = 0;
static LRESULT CALLBACK proc(HWND h, UINT m, WPARAM w, LPARAM l) {
    if (m == WM_WINDOWPOSCHANGING && refuse) {
        auto* p = reinterpret_cast<WINDOWPOS*>(l);
        if (!(p->flags & SWP_NOZORDER) && zorder::isTopmost(h)) { p->flags |= SWP_NOZORDER; ++refused; }  // 이미 항상 위인 창의 순서 변경(=해제)만 막는다
    }
    return DefWindowProcW(h, m, w, l);
}
static void pump(DWORD ms) {
    const ULONGLONG end = GetTickCount64() + ms;
    do { MSG m; while (PeekMessageW(&m, nullptr, 0, 0, PM_REMOVE)) { TranslateMessage(&m); DispatchMessageW(&m); } Sleep(5); } while (GetTickCount64() < end);
}
static double since(const LARGE_INTEGER& a) { LARGE_INTEGER b, f; QueryPerformanceCounter(&b); QueryPerformanceFrequency(&f); return 1000.0 * static_cast<double>(b.QuadPart - a.QuadPart) / static_cast<double>(f.QuadPart); }

int main() {
    WNDCLASSEXW wc{}; wc.cbSize = sizeof wc; wc.lpfnWndProc = proc; wc.hInstance = GetModuleHandleW(nullptr); wc.lpszClassName = L"SuzuneZorderRelease"; RegisterClassExW(&wc);
    const HWND h = CreateWindowExW(WS_EX_TOOLWINDOW, wc.lpszClassName, L"release test", WS_POPUP, 0, 0, 10, 10, nullptr, nullptr, wc.hInstance, nullptr);

    // 해제가 끝내 안 되면: 20번 시도하고 false, 걸린 시간을 적는다. 풀 수 있게 된 뒤에는 나중에 풀린다.
    CHECK(zorder::setTopmost(h, true));
    refuse = true; refused = 0;
    LARGE_INTEGER start; QueryPerformanceCounter(&start);
    CHECK(!zorder::setTopmost(h, false));
    const double ms = since(start);
    std::printf("해제가 끝내 안 될 때: 시도 %d번, %.0f ms\n", refused, ms);
    CHECK(refused == 20 && zorder::isTopmost(h) && ms < 2000);
    refused = 0; CHECK(!zorder::setTopmost(h, false)); CHECK(refused == 1);  // 이미 남은 창의 재시도는 한 번만(오버레이 타이머가 창 스레드를 오래 잡지 않게)
    pump(600); CHECK(zorder::isTopmost(h));          // 거부하는 동안에는 남는다
    refuse = false; pump(800); CHECK(!zorder::isTopmost(h));

    // bringForward 로 남은 것도 나중에 풀린다
    refuse = true; zorder::bringForward(h); CHECK(zorder::isTopmost(h));
    refuse = false; pump(800); CHECK(!zorder::isTopmost(h));

    // 그 사이에 일부러 항상 위로 두면 풀지 않는다
    CHECK(zorder::setTopmost(h, true));
    refuse = true; CHECK(!zorder::setTopmost(h, false));
    refuse = false; CHECK(zorder::setTopmost(h, true));
    pump(800); CHECK(zorder::isTopmost(h));

    CHECK(zorder::setTopmost(h, false));
    DestroyWindow(h);
    std::printf(failures ? "FAILED %d\n" : "all passed\n", failures);
    return failures ? 1 : 0;
}
