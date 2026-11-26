#pragma once
// 창 순서(Issue #48 v3). /fm 의 창들은 항상 위가 아니고, 필요한 순간에만 보통 창들의 앞으로 가져온다.
#include <windows.h>

namespace zorder {

// 반영을 확인하는 횟수. 앞(전경)에 있지 않은 프로세스의 활성화되는 창(입력창)은 몇 번을 해도 받아들여지지 않으므로 짧게 포기한다(간격 약 16ms).
constexpr int kAttempts = 5;

// 창을 항상 위로 두거나(true) 해제한다. 포커스는 옮기지 않는다.
// 창 스레드와 오버레이 스레드가 동시에 창 순서를 바꾸면 SetWindowPos 가 성공을 돌려주고도 반영되지 않는 일이 있어(실측: 아바타에 항상 위가 남음),
// 반영된 것을 확인할 때까지 다시 한다. 잠금으로 줄 세우지 않는 이유: 창 순서를 바꾸는 호출이 다른 스레드를 기다리면 서로 막힐 수 있다.
inline void setTopmost(HWND h, bool on) {
    for (int attempt = 0; attempt < kAttempts && IsWindow(h); ++attempt) {
        if (attempt) Sleep(1);
        SetWindowPos(h, on ? HWND_TOPMOST : HWND_NOTOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
        if (((GetWindowLongPtrW(h, GWL_EXSTYLE) & WS_EX_TOPMOST) != 0) == on) return;
    }
}

// 항상 위로 두지 않고 보통 창들의 맨 앞에 놓는다.
// HWND_TOP 은 앞(전경)에 있지 않은 프로세스의 창을 올리지 못할 수 있어, 항상 위를 잠깐 거친다.
inline void bringForward(HWND h) {
    setTopmost(h, true);
    setTopmost(h, false);
}

}  // namespace zorder
