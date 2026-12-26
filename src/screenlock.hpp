#pragma once
// 화면 잠금 읽기(Issue #126 범위 3). 이 로그인 세션의 상태를 Windows 에 묻기만 한다. 잠그거나 풀지 않는다.
// 값의 뜻: https://learn.microsoft.com/windows/win32/api/wtsapi32/ns-wtsapi32-wtsinfoex_level1_w (Windows 7 은 잠김과 안 잠김이 거꾸로라고 적혀 있다. 앱은 Windows 10·11 만 쓴다)
#include <windows.h>
#include <wtsapi32.h>

namespace screenlock {

// "안 잠김"이라고 분명히 나온 때만 false. 읽지 못했거나(null) 잘렸거나 모르는 값이면 잠긴 것으로 본다
inline bool locked(const WTSINFOEXW* info, DWORD bytes) {
    return !info || bytes < sizeof *info || info->Level != 1 || info->Data.WTSInfoExLevel1.SessionFlags != WTS_SESSIONSTATE_UNLOCK;
}
inline bool locked() {
    LPWSTR raw = nullptr; DWORD bytes = 0;
    if (!WTSQuerySessionInformationW(WTS_CURRENT_SERVER_HANDLE, WTS_CURRENT_SESSION, WTSSessionInfoEx, &raw, &bytes)) return true;
    const bool on = locked(reinterpret_cast<const WTSINFOEXW*>(raw), bytes);
    WTSFreeMemory(raw); return on;
}

}  // namespace screenlock
