// 창 순서 검사(Issue #48 v3): 창 스레드와 오버레이 스레드가 동시에 창을 앞으로 가져와도 항상 위가 남지 않는다.
// 실제 앱에서 해제가 성공을 돌려주고도 반영되지 않는 일이 있었다(아바타에 항상 위가 남음). 실제 창을 쓴다(검사 동안 작은 빈 창이 잠깐 보인다).
// 창 구성이 달라지면 재현되지 않으므로 바꾸지 않는다: 오버레이 같은 창(다른 스레드), 창 스레드의 입력창, 아바타 같은 창이 서로 겹친다.
#include <windows.h>
#include <atomic>
#include <cstdio>
#include <thread>
#include "../src/zorder.hpp"
#include "zorder_probe.hpp"

static void pump() { MSG m; while (PeekMessageW(&m, nullptr, 0, 0, PM_REMOVE)) { TranslateMessage(&m); DispatchMessageW(&m); } }
static HWND make(DWORD ex, int x) { return CreateWindowExW(ex, L"STATIC", L"zorder test", WS_POPUP | WS_VISIBLE, x, 300, 120, 120, nullptr, nullptr, GetModuleHandleW(nullptr), nullptr); }

int main() {
    constexpr DWORD kAvatarStyle = WS_EX_LAYERED | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE;
    std::atomic<bool> stop{false}, up{false};
    std::thread overlayThread([&] {
        const HWND b = make(kAvatarStyle | WS_EX_TRANSPARENT | WS_EX_TOPMOST, 300);
        SetLayeredWindowAttributes(b, 0, 215, LWA_ALPHA);
        zorder::setTopmost(b, false);
        up = true;
        while (!stop) { zorder::bringForward(b); pump(); }
        DestroyWindow(b);
    });
    while (!up) Sleep(1);
    const HWND dock = make(0, 500), avatar = make(kAvatarStyle, 400);
    SetLayeredWindowAttributes(avatar, 0, 255, LWA_ALPHA);
    SetForegroundWindow(dock);
    int stuck = 0;
    for (int i = 0; i < 2000; ++i) { zorder::bringForward(avatar); if (topmost(avatar)) ++stuck; pump(); }
    stop = true; overlayThread.join(); DestroyWindow(avatar); DestroyWindow(dock);
    std::printf("동시 창 올리기 2000회: 항상 위가 남은 횟수 %d\n", stuck);
    std::printf(stuck ? "FAILED\n" : "all passed\n");
    return stuck ? 1 : 0;
}
