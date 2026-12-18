// 작업 환경 묶음의 실제 창 놓기(Issue #142 §4-2). 시험이 만든 창 하나만 옮긴다: 왼쪽 반, 오른쪽 반, 최대, 저장한 위치, 화면 밖 저장 위치.
// 창을 띄우고 옮기므로 window 라벨이다(CI 또는 사용자가 허락한 때만 돈다).
#include <cstdio>
#include "../src/bundlewin.hpp"

static int failures = 0;
#define CHECK(c) do { if (!(c)) { std::printf("FAIL bundle_live_tests.cpp:%d %s\n", __LINE__, #c); ++failures; } } while (0)

static void pump() { MSG m; while (PeekMessageW(&m, nullptr, 0, 0, PM_REMOVE)) { TranslateMessage(&m); DispatchMessageW(&m); } }
static CommandContext::Placed put(const pc::Target& t, const std::string& spot, const bundles::Box& saved = {}) {
    // place 는 다시 재며 기다린다. 이 창의 메시지는 이 스레드가 받으므로 다른 스레드에서 놓는다
    CommandContext::Placed r; bool done = false;
    std::thread th([&] { r = bundlewin::place(t, spot, saved, 4000); done = true; });
    while (!done) { pump(); Sleep(20); }
    th.join();
    return r;
}
static bool close(const RECT& a, const bundles::Box& b) { return labs(a.left - b.left) <= 8 && labs(a.top - b.top) <= 8 && labs(a.right - b.right) <= 8 && labs(a.bottom - b.bottom) <= 8; }

int main() {
    const bundlewin::PixelScope px;  // place 와 같은 실제 픽셀로 잰다
    WNDCLASSW wc{}; wc.lpfnWndProc = DefWindowProcW; wc.hInstance = GetModuleHandleW(nullptr); wc.lpszClassName = L"SuzuneBundleLive";
    RegisterClassW(&wc);
    HWND h = CreateWindowExW(0, wc.lpszClassName, L"묶음 시험 창", WS_OVERLAPPEDWINDOW, 200, 200, 600, 400, nullptr, nullptr, wc.hInstance, nullptr);
    ShowWindow(h, SW_SHOWNORMAL); pump();
    const pc::Target t{"시험", "", "묶음 시험 창", GetCurrentProcessId(), reinterpret_cast<unsigned long long>(h)};
    const bundles::Box work = bundlewin::workOf(MonitorFromWindow(h, MONITOR_DEFAULTTONEAREST)), primary = bundlewin::primary();
    const long mid = work.left + bundles::width(work) / 2;

    CommandContext::Placed r = put(t, "left");
    CHECK(r.ok && close(bundlewin::frame(h), {work.left, work.top, mid, work.bottom}));
    r = put(t, "right");
    CHECK(r.ok && close(bundlewin::frame(h), {mid, work.top, work.right, work.bottom}));
    r = put(t, "max");
    CHECK(r.ok && IsZoomed(h));
    const bundles::Box saved{primary.left + 50, primary.top + 60, primary.left + 650, primary.top + 460};
    r = put(t, "saved", saved);
    CHECK(r.ok && !IsZoomed(h) && close(bundlewin::frame(h), saved));
    const bundles::Box away{-50000, -50000, -49400, -49600};  // 지금 어느 모니터에도 없는 자리: 주 모니터 안에 같은 크기로 놓는다
    r = put(t, "saved", away);
    const RECT got = bundlewin::frame(h);
    CHECK(r.ok && r.why.find("주 모니터") != std::string::npos);
    CHECK(got.left >= primary.left && got.right <= primary.right && got.top >= primary.top && got.bottom <= primary.bottom && labs((got.right - got.left) - 600) <= 8);
    DestroyWindow(h); pump();
    CHECK(!put(t, "left").ok);  // 닫힌 창
    std::printf(failures ? "bundle_live_tests: %d 실패\n" : "bundle_live_tests: 모두 통과\n", failures);
    return failures ? 1 : 0;
}
