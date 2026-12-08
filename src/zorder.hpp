#pragma once
// 창 순서(Issue #48 v3). /fm 의 창들은 항상 위가 아니고, 필요한 순간에만 보통 창들의 앞으로 가져온다.
#include <windows.h>

namespace zorder {

// 반영을 확인하는 횟수. 앞(전경)에 있지 않은 프로세스의 활성화되는 창(입력창)은 몇 번을 해도 받아들여지지 않으므로 짧게 포기한다(간격 약 16ms).
constexpr int kAttempts = 5;
// 해제는 더 본다(Issue #93): 두 스레드가 겹치면 해제의 3분의 1이 첫 번에 밀리고 5번째에야 반영되는 일도 있었다(14,574번 중 2번).
// 5번을 모두 밀려 항상 위가 남는 것이 zorder_tests 간헐 실패의 원인으로 추정한다(그 순간을 직접 보지는 못했다).
constexpr int kReleaseAttempts = 20;

// 창을 항상 위로 두거나(true) 해제한다. 포커스는 옮기지 않는다.
// 창 스레드와 오버레이 스레드가 동시에 창 순서를 바꾸면 SetWindowPos 가 성공을 돌려주고도 반영되지 않는 일이 있어(실측: 아바타에 항상 위가 남음),
// 반영된 것을 확인할 때까지 다시 한다. 잠금으로 줄 세우지 않는 이유: 창 순서를 바꾸는 호출이 다른 스레드를 기다리면 서로 막힐 수 있다.
// 겹친 뒤에는 속성은 꺼졌는데 Windows 가 이미 항상 위로 여겨 지정(HWND_TOPMOST)을 몇 번 해도 반영되지 않는 상태가 남을 수 있다(PR #49 R3-1).
// 그래서 지정을 다시 할 때는 해제를 한 번 거친다. 끝내 반영되지 않으면 false.
inline bool isTopmost(HWND h) { return (GetWindowLongPtrW(h, GWL_EXSTYLE) & WS_EX_TOPMOST) != 0; }
constexpr UINT flags = SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE;
// 끝내 풀리지 않은 창은 표시해 두고 타이머마다 한 번씩만 다시 푼다(창 스레드를 막지 않는다). 그 사이 setTopmost(h, true) 로 일부러 올리면 표시가 지워져 풀지 않는다.
constexpr const wchar_t* kReleasePending = L"SuzuneZorderRelease";
constexpr UINT_PTR kReleaseTimer = 0x5A52;  // 창마다의 다른 타이머 번호와 겹치지 않는 값
constexpr UINT kReleaseTickMs = 250;
inline void CALLBACK releaseLater(HWND h, UINT, UINT_PTR id, DWORD) {
    if (GetPropW(h, kReleasePending)) {
        SetWindowPos(h, HWND_NOTOPMOST, 0, 0, 0, 0, flags);
        if (isTopmost(h)) return;
        RemovePropW(h, kReleasePending);
    }
    KillTimer(h, id);
}
inline bool setTopmost(HWND h, bool on) {
    if (on) RemovePropW(h, kReleasePending);
    const int attempts = on ? kAttempts : GetPropW(h, kReleasePending) ? 1 : kReleaseAttempts;  // 이미 남은 창의 재시도는 한 번만(창 스레드를 오래 잡지 않게)
    for (int attempt = 0; attempt < attempts && IsWindow(h); ++attempt) {
        if (attempt) { Sleep(1); if (on) SetWindowPos(h, HWND_NOTOPMOST, 0, 0, 0, 0, flags); }
        SetWindowPos(h, on ? HWND_TOPMOST : HWND_NOTOPMOST, 0, 0, 0, 0, flags);
        if (isTopmost(h) == on) { if (!on) RemovePropW(h, kReleasePending); return true; }
    }
    // 타이머는 그 창의 스레드에서만 걸린다(제품의 호출은 모두 자기 창이다)
    if (!on && SetPropW(h, kReleasePending, reinterpret_cast<HANDLE>(1))) SetTimer(h, kReleaseTimer, kReleaseTickMs, releaseLater);
    return false;
}

// 항상 위로 두지 않고 보통 창들의 맨 앞에 놓는다.
// HWND_TOP 은 앞(전경)에 있지 않은 프로세스의 창을 올리지 못할 수 있어, 항상 위를 잠깐 거친다.
inline void bringForward(HWND h) {
    setTopmost(h, true);
    setTopmost(h, false);
}

}  // namespace zorder
