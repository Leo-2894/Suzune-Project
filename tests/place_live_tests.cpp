// 창 놓기 시제품(Issue #142 순서 0, 4-2): 이 시험이 만든 창 하나를 네 자리에 놓고 다시 잰다. 창이 뜨므로 window 라벨(CI 에서만)이다. 소리는 없다.
#include <cstdio>
#include "../tools/place-proto/place.hpp"

static int failures = 0;
#define CHECK(c) do { if (!(c)) { std::printf("FAIL place_live_tests.cpp:%d %s\n", __LINE__, #c); ++failures; } } while (0)

static void pump() { MSG m; while (PeekMessageW(&m, nullptr, 0, 0, PM_REMOVE)) { TranslateMessage(&m); DispatchMessageW(&m); } }

int main() {
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);  // 창 사각형을 실제 픽셀로 잰다
    WNDCLASSW c{}; c.lpfnWndProc = DefWindowProcW; c.hInstance = GetModuleHandleW(nullptr); c.lpszClassName = L"PlaceLiveTest";
    RegisterClassW(&c);
    HWND h = CreateWindowExW(0, c.lpszClassName, L"place live test", WS_OVERLAPPEDWINDOW, 200, 200, 500, 400, nullptr, nullptr, c.hInstance, nullptr);
    CHECK(h != nullptr);
    ShowWindow(h, SW_SHOWNORMAL); pump();
    // 메시지를 돌려야 비동기 위치 바꾸기가 적용된다. put 은 기다리는 동안 이 스레드의 메시지를 돌리지 않으므로 다른 스레드에서 부른다
    auto run = [&](place::Spot s, RECT saved) {
        place::Result r; bool done = false;
        std::thread t([&] { r = place::put(h, s, saved); done = true; });
        while (!done) { pump(); Sleep(10); }
        t.join();
        std::printf("%s want %s got %s %s\n", place::spotName(s), place::rectText(r.want).c_str(), place::rectText(r.got).c_str(), r.ok ? "ok" : "FAIL");
        return r;
    };
    CHECK(run(place::Spot::Left, {}).ok);
    CHECK(run(place::Spot::Max, {}).ok && IsZoomed(h));
    CHECK(run(place::Spot::Right, {}).ok && !IsZoomed(h));  // 최대화된 창도 풀고 놓는다
    CHECK(run(place::Spot::Saved, {100, 100, 700, 500}).ok);
    const place::Result off = run(place::Spot::Saved, {-20000, -20000, -19400, -19600});  // 화면 밖 → 주 모니터 안
    CHECK(off.ok && place::overlap(off.got, place::workOf(MonitorFromPoint({0, 0}, MONITOR_DEFAULTTOPRIMARY))) > 0);
    DestroyWindow(h);
    CHECK(!place::put(h, place::Spot::Left, {}, 100).ok);  // 닫힌 창은 실패로 말한다
    if (failures) { std::printf("%d failures\n", failures); return 1; }
    std::puts("place_live_tests: ok");
    return 0;
}
