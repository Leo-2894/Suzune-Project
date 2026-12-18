#pragma once
// 창 놓기 시제품(Issue #142 순서 0, 4-2). 머지하지 않는다.
// 위치: 왼쪽 반, 오른쪽 반, 최대, 저장한 위치. 성공은 놓은 뒤 다시 잰 창 사각형(보이는 테두리 기준)으로만 정한다.
#include <windows.h>
#include <dwmapi.h>
#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <string>
#include <thread>
#include <vector>

namespace place {

enum class Spot { Left, Right, Max, Saved, Unknown };
inline Spot spotOf(const std::string& w) {
    if (w == "왼쪽" || w == "left") return Spot::Left;
    if (w == "오른쪽" || w == "right") return Spot::Right;
    if (w == "최대" || w == "max") return Spot::Max;
    if (w == "저장" || w == "saved") return Spot::Saved;
    return Spot::Unknown;
}
inline const char* spotName(Spot s) { return s == Spot::Left ? "왼쪽 반" : s == Spot::Right ? "오른쪽 반" : s == Spot::Max ? "최대" : s == Spot::Saved ? "저장한 위치" : "?"; }

inline long width(const RECT& r) { return r.right - r.left; }
inline long height(const RECT& r) { return r.bottom - r.top; }
inline long overlap(const RECT& a, const RECT& b) {
    const long w = (std::min)(a.right, b.right) - (std::max)(a.left, b.left), h = (std::min)(a.bottom, b.bottom) - (std::max)(a.top, b.top);
    return w > 0 && h > 0 ? w * h : 0;
}
// 저장한 위치가 어느 모니터의 작업 영역 안에도 반 이상 보이지 않으면(모니터가 바뀜) 주 모니터 안으로 옮긴다(명세 §4-2). 크기는 작업 영역보다 크지 않게 줄인다
inline RECT fitSaved(const RECT& saved, const std::vector<RECT>& works, const RECT& primary) {
    const long area = width(saved) * height(saved);
    for (const RECT& w : works) if (area > 0 && overlap(saved, w) * 2 >= area) return saved;
    const long w = (std::min)(width(saved), width(primary)), h = (std::min)(height(saved), height(primary));
    long x = saved.left, y = saved.top;
    if (x < primary.left || x + w > primary.right) x = primary.left + (width(primary) - w) / 2;
    if (y < primary.top || y + h > primary.bottom) y = primary.top + (height(primary) - h) / 2;
    return {x, y, x + w, y + h};
}
// 놓을 자리(보이는 테두리 기준). work 는 그 창이 있는 모니터의 작업 영역. 최대는 작업 영역 전체
inline RECT target(Spot s, const RECT& work, const RECT& saved, const std::vector<RECT>& works, const RECT& primary) {
    const long mid = work.left + width(work) / 2;
    if (s == Spot::Left) return {work.left, work.top, mid, work.bottom};
    if (s == Spot::Right) return {mid, work.top, work.right, work.bottom};
    if (s == Spot::Saved) return fitSaved(saved, works, primary);
    return work;
}
// 각 변이 tol 픽셀 안에서 같은가. 최소 크기가 있는 앱은 여기서 걸린다(그대로 실패로 센다)
inline bool matches(const RECT& a, const RECT& b, long tol = 8) {
    return labs(a.left - b.left) <= tol && labs(a.top - b.top) <= tol && labs(a.right - b.right) <= tol && labs(a.bottom - b.bottom) <= tol;
}
inline std::string rectText(const RECT& r) { return std::to_string(r.left) + "," + std::to_string(r.top) + "," + std::to_string(r.right) + "," + std::to_string(r.bottom); }

// ---- Windows ----
inline RECT frame(HWND h) {  // 그림자를 뺀 보이는 테두리
    RECT r{};
    if (FAILED(DwmGetWindowAttribute(h, DWMWA_EXTENDED_FRAME_BOUNDS, &r, sizeof(r)))) GetWindowRect(h, &r);
    return r;
}
inline std::vector<RECT> workAreas() {
    std::vector<RECT> out;
    EnumDisplayMonitors(nullptr, nullptr, [](HMONITOR m, HDC, LPRECT, LPARAM l) -> BOOL {
        MONITORINFO i{sizeof(i)}; if (GetMonitorInfoW(m, &i)) reinterpret_cast<std::vector<RECT>*>(l)->push_back(i.rcWork); return TRUE; }, reinterpret_cast<LPARAM>(&out));
    return out;
}
inline RECT workOf(HMONITOR m) { MONITORINFO i{sizeof(i)}; GetMonitorInfoW(m, &i); return i.rcWork; }

struct Result { bool ok = false; RECT want{}, got{}; std::string said; };
// 창 하나를 놓고 다시 재서 확인한다. 응답 없는 창에 묶이지 않게 비동기로 보내고 최대 waitMs 동안 다시 잰다
inline Result put(HWND h, Spot s, const RECT& saved, int waitMs = 3000) {
    Result r;
    if (!IsWindow(h)) { r.said = "창이 닫혀서 놓지 못했어."; return r; }
    const RECT primary = workOf(MonitorFromPoint({0, 0}, MONITOR_DEFAULTTOPRIMARY));
    const RECT work = s == Spot::Saved ? primary : workOf(MonitorFromWindow(h, MONITOR_DEFAULTTONEAREST));
    r.want = target(s, work, saved, workAreas(), primary);
    if (s == Spot::Max) ShowWindowAsync(h, SW_MAXIMIZE);
    else {
        if (IsZoomed(h) || IsIconic(h)) { ShowWindow(h, SW_RESTORE); }
        RECT outer{}; GetWindowRect(h, &outer); const RECT vis = frame(h);  // 보이지 않는 테두리 두께만큼 바깥 사각형을 넓힌다
        const long dl = vis.left - outer.left, dt = vis.top - outer.top, dr = outer.right - vis.right, db = outer.bottom - vis.bottom;
        SetWindowPos(h, nullptr, r.want.left - dl, r.want.top - dt, width(r.want) + dl + dr, height(r.want) + dt + db, SWP_NOZORDER | SWP_NOACTIVATE | SWP_ASYNCWINDOWPOS);
    }
    const auto end = std::chrono::steady_clock::now() + std::chrono::milliseconds(waitMs);
    do {
        std::this_thread::sleep_for(std::chrono::milliseconds(100));
        r.got = frame(h);
        // 최대화는 IsZoomed 이고 보이는 테두리가 작업 영역을 덮으면 된다(창마다 바깥으로 몇 픽셀 넘친다)
        r.ok = s == Spot::Max ? IsZoomed(h) && r.got.left <= r.want.left + 8 && r.got.top <= r.want.top + 8 && r.got.right >= r.want.right - 8 && r.got.bottom >= r.want.bottom - 8 : matches(r.want, r.got);
    } while (!r.ok && std::chrono::steady_clock::now() < end);
    r.said = r.ok ? std::string(spotName(s)) + "에 놓은 것을 확인했어." : std::string(spotName(s)) + "에 놓지 못했어. 창이 크기나 위치 바꾸기를 막았을 수 있어.";
    return r;
}

}  // namespace place
