#pragma once
// 작업 환경 묶음의 Windows 쪽(Issue #142 §4-2): 지금 화면의 앱 창 모으기와 창 놓기. 순서 0 시제품(PR #149 tools/place-proto)의 놓기를 옮겼다.
// 모으기는 창 제목·브라우저 주소·문서 이름을 읽지 않고 앱 이름과 자리만 담는다. 놓기의 성공은 놓은 뒤 다시 잰 창 사각형으로만 정한다.
#include <windows.h>
#include <dwmapi.h>
#include <chrono>
#include <cstdlib>
#include <thread>
#include <vector>
#include "bundles.hpp"
#include "commands.hpp"
#include "pcwin.hpp"

namespace bundlewin {

inline bundles::Box box(const RECT& r) { return {r.left, r.top, r.right, r.bottom}; }
inline RECT rect(const bundles::Box& b) { return {b.left, b.top, b.right, b.bottom}; }
// 창 사각형을 실제 픽셀로 재고 놓는다. 앱 전체가 아니라 이 스레드의 이 호출 동안만 바꾼다(안 하면 DWM 테두리와 SetWindowPos 좌표가 배율만큼 어긋난다)
struct PixelScope {
    DPI_AWARENESS_CONTEXT old = SetThreadDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    PixelScope() = default; PixelScope(const PixelScope&) = delete; PixelScope& operator=(const PixelScope&) = delete;
    ~PixelScope() { if (old) SetThreadDpiAwarenessContext(old); }
};
inline RECT frame(HWND h) {  // 그림자를 뺀 보이는 테두리
    RECT r{};
    if (FAILED(DwmGetWindowAttribute(h, DWMWA_EXTENDED_FRAME_BOUNDS, &r, sizeof(r)))) GetWindowRect(h, &r);
    return r;
}
inline std::vector<bundles::Box> workAreas() {
    std::vector<bundles::Box> out;
    EnumDisplayMonitors(nullptr, nullptr, [](HMONITOR m, HDC, LPRECT, LPARAM l) -> BOOL {
        MONITORINFO i{sizeof(i)}; if (GetMonitorInfoW(m, &i)) reinterpret_cast<std::vector<bundles::Box>*>(l)->push_back(box(i.rcWork)); return TRUE; }, reinterpret_cast<LPARAM>(&out));
    return out;
}
inline bundles::Box workOf(HMONITOR m) { MONITORINFO i{sizeof(i)}; GetMonitorInfoW(m, &i); return box(i.rcWork); }
inline bundles::Box primary() { return workOf(MonitorFromPoint({0, 0}, MONITOR_DEFAULTTOPRIMARY)); }

// 놓을 자리(보이는 테두리 기준). 왼쪽·오른쪽 반은 그 창이 있는 모니터, 저장한 위치는 화면 밖이면 주 모니터 안(§4-2)
inline bundles::Box target(const std::string& spot, const bundles::Box& work, const bundles::Box& saved) {
    const long mid = work.left + bundles::width(work) / 2;
    if (spot == "left") return {work.left, work.top, mid, work.bottom};
    if (spot == "right") return {mid, work.top, work.right, work.bottom};
    if (spot == "saved") return bundles::fit(saved, workAreas(), primary());
    return work;
}
inline bool fits(const bundles::Box& a, const RECT& b, long tol = 8) { return labs(a.left - b.left) <= tol && labs(a.top - b.top) <= tol && labs(a.right - b.right) <= tol && labs(a.bottom - b.bottom) <= tol; }

// 그 창을 놓을 자리(보이는 테두리)와, 지금 그 자리에 있는가. 놓을 때와 나중에 다시 잴 때 같이 쓴다
inline bundles::Box aim(HWND h, const std::string& spot, const bundles::Box& saved) {
    return target(spot, spot == "saved" ? primary() : workOf(MonitorFromWindow(h, MONITOR_DEFAULTTONEAREST)), saved);
}
inline bool sits(HWND h, const std::string& spot, const bundles::Box& want) {
    const RECT got = frame(h);
    // 최대화는 IsZoomed 이고 보이는 테두리가 작업 영역을 덮으면 된다(창마다 바깥으로 몇 픽셀 넘친다)
    return spot == "max" ? IsZoomed(h) && got.left <= want.left + 8 && got.top <= want.top + 8 && got.right >= want.right - 8 && got.bottom >= want.bottom - 8 : fits(want, got);
}

// 창 하나를 놓고 다시 잰다. 응답 없는 창에 묶이지 않게 비동기로 보내고 최대 waitMs 동안 다시 잰다
inline CommandContext::Placed place(const pc::Target& t, const std::string& spot, const bundles::Box& saved, int waitMs = 3000) {
    const PixelScope px;
    HWND h = reinterpret_cast<HWND>(t.window);
    DWORD pid = 0;
    if (!IsWindow(h) || (GetWindowThreadProcessId(h, &pid), pid != t.pid)) return {false, "창이 닫혀서 자리를 맞추지 못했어."};
    if (HANDLE p = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid)) {
        const bool up = !pcwin::selfElevated() && pcwin::elevated(p);
        CloseHandle(p);
        if (up) return {false, "관리자 권한으로 실행 중인 창이라 옮길 수 없어."};
    }
    if (spot == "saved" && bundles::width(saved) <= 0) return {false, "저장한 위치가 잘못돼서 옮기지 않았어."};
    const bundles::Box want = aim(h, spot, saved);
    if (spot == "max") ShowWindowAsync(h, SW_MAXIMIZE);
    else {
        if (IsZoomed(h) || IsIconic(h)) ShowWindow(h, SW_RESTORE);
        RECT outer{}; GetWindowRect(h, &outer); const RECT vis = frame(h);  // 보이지 않는 테두리 두께만큼 바깥 사각형을 넓힌다
        const long dl = vis.left - outer.left, dt = vis.top - outer.top, dr = outer.right - vis.right, db = outer.bottom - vis.bottom;
        SetWindowPos(h, nullptr, want.left - dl, want.top - dt, bundles::width(want) + dl + dr, bundles::height(want) + dt + db, SWP_NOZORDER | SWP_NOACTIVATE | SWP_ASYNCWINDOWPOS);
    }
    const auto end = std::chrono::steady_clock::now() + std::chrono::milliseconds(waitMs);
    bool ok = false;
    do {
        std::this_thread::sleep_for(std::chrono::milliseconds(100));
        ok = sits(h, spot, want);
    } while (!ok && std::chrono::steady_clock::now() < end);
    const std::string where = spot == "left" ? "왼쪽 반" : spot == "right" ? "오른쪽 반" : spot == "max" ? "최대" : "저장한 위치";
    const bool moved = spot == "saved" && (want.left != saved.left || want.top != saved.top);
    if (!ok) return {false, where + "에 놓지 못했어. 창이 크기나 위치 바꾸기를 막았을 수 있어."};
    return {true, moved ? "저장한 위치가 지금 화면 밖이라 주 모니터 안에 놓았어." : where + "에 놓은 것을 확인했어."};
}

// 지금 화면의 앱 창(맨 앞부터). 최소화한 창과 스즈네 창은 뺀다. 이름은 시작 메뉴의 앱 이름이다
inline std::vector<CommandContext::Shot> capture() {
    const PixelScope px;  // 저장한 위치를 놓을 때와 같은 실제 픽셀로 잰다
    std::vector<CommandContext::Shot> out;
    const auto apps = pcwin::startApps();
    for (const auto& i : pcwin::openWindows()) {
        HWND h = reinterpret_cast<HWND>(i.w.handle);
        if (IsIconic(h)) continue;
        out.push_back({pcwin::appName(i, apps), box(frame(h)), IsZoomed(h) != 0});
    }
    return out;
}

}  // namespace bundlewin
