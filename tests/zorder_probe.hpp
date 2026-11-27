#pragma once
// 창 검사 공용: 창 순서를 읽는다.
#include <windows.h>

// a 가 b 보다 앞(위)에 있는가
inline bool above(HWND a, HWND b) {
    for (HWND w = GetWindow(b, GW_HWNDPREV); w; w = GetWindow(w, GW_HWNDPREV)) if (w == a) return true;
    return false;
}
inline bool topmost(HWND h) { return (GetWindowLongPtrW(h, GWL_EXSTYLE) & WS_EX_TOPMOST) != 0; }
// 다른 앱을 대신하는 보통 창(포커스를 가져오지 않는다)
inline HWND otherAppWindow() { return CreateWindowExW(0, L"STATIC", L"other app (test)", WS_OVERLAPPEDWINDOW | WS_VISIBLE, 60, 60, 240, 160, nullptr, nullptr, GetModuleHandleW(nullptr), nullptr); }
