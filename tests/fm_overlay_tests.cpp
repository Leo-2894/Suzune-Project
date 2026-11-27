// /fm 과 실제 상태 오버레이의 창 순서 검사(Issue #48, PR #49 R3-1): 오버레이를 닫은 채 /fm 을 켰다 끄면 매번 항상 위가 돌아온다.
// 앱(main.cpp)과 같은 방식으로 실제 FmWindow 와 실제 Overlay 를 잇는다. 실제 창을 쓴다(검사 동안 시험 창이 잠깐씩 보인다). 단축키·네트워크·실제 그림을 쓰지 않는다.
#include <windows.h>
#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <functional>
#include <memory>
#include <string>
#include <thread>
#include "../src/fm_window.hpp"
#include "../src/overlay_window.hpp"
#include "zorder_probe.hpp"

// 2×4 불투명 PNG(가짜 그림): 아바타 창이 오버레이와 같은 때에 만들어지고 앞으로 온다.
static const unsigned char kPng[] = {137,80,78,71,13,10,26,10,0,0,0,13,73,72,68,82,0,0,0,2,0,0,0,4,8,6,0,0,0,164,239,238,57,0,0,0,17,73,68,65,84,120,156,99,184,163,81,241,31,132,25,112,51,0,98,127,19,217,87,22,86,140,0,0,0,0,73,69,78,68,174,66,96,130};
static fmwin::FmWindow* app = nullptr;
static LRESULT CALLBACK proc(HWND h, UINT m, WPARAM w, LPARAM l) {  // shell.hpp 의 창 순서 관련 연결과 같다
    if (app && m == WM_ACTIVATE && app->on() && LOWORD(w) != WA_INACTIVE) PostMessageW(h, fmwin::kRaiseMessage, 0, 0);
    if (app && m == fmwin::kRaiseMessage) { app->raiseCompanions(); return 0; }
    if (app && m == WM_TIMER && w == fmwin::kTimerId) { app->place(); return 0; }
    return DefWindowProcW(h, m, w, l);
}
static void pump() { MSG m; while (PeekMessageW(&m, nullptr, 0, 0, PM_REMOVE)) { TranslateMessage(&m); DispatchMessageW(&m); } }
static bool eventually(const std::function<bool()>& ok, int ms) {
    const ULONGLONG end = GetTickCount64() + ms;
    do { pump(); if (ok()) return true; Sleep(2); } while (GetTickCount64() < end);
    return ok();
}

int main(int argc, char** argv) {
    const int rounds = argc > 1 ? std::atoi(argv[1]) : 600;  // 확률적 경합이다. 고치기 전 코드는 600회에서 여러 번 어긋난다(PR #49 라운드 4 댓글)
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    if (FAILED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED))) return 2;
    WNDCLASSEXW wc{}; wc.cbSize = sizeof wc; wc.lpfnWndProc = proc; wc.hInstance = GetModuleHandleW(nullptr); wc.lpszClassName = L"SuzuneFmOverlayTest"; RegisterClassExW(&wc);
    const HWND h = CreateWindowExW(0, wc.lpszClassName, L"fm overlay test", WS_OVERLAPPEDWINDOW | WS_VISIBLE, 120, 120, 700, 500, nullptr, nullptr, wc.hInstance, nullptr);

    // 실제 앱의 입력창은 다른 프로세스(WebView2)의 자식 창을 가진다. 다른 스레드의 자식 창으로 입력 큐가 묶인 상태를 만든다.
    std::atomic<bool> childUp{false}, childStop{false};
    std::thread child([&] {
        const HWND c = CreateWindowExW(0, L"STATIC", L"child", WS_CHILD | WS_VISIBLE, 0, 0, 300, 200, h, nullptr, GetModuleHandleW(nullptr), nullptr);
        childUp = true;
        while (!childStop) { pump(); Sleep(1); }
        DestroyWindow(c);
    });
    eventually([&] { return childUp.load(); }, 5000);

    overlay::Overlay::Options o; o.hotkey = ""; o.mock = true; o.measure = [] { overlay::PcSnapshot p; p.ready = true; return p; };
    overlay::Overlay status(std::move(o)); status.start();

    fmwin::Host host;
    host.link = std::make_shared<fmwin::Link>();
    host.overlayShown = [&] { return status.wanted(); };
    host.showOverlay = [&](bool on) { if (on) status.show(); else status.hide(); };
    host.overlayWindow = [&] { return status.window(); };
    host.overlayTopmost = [&](bool on) { status.setTopmost(on); };
    host.raiseOverlay = [&] { status.raise(); };
    host.avatarOn = [] { return true; };
    host.avatarPng = std::make_shared<const std::string>(reinterpret_cast<const char*>(kPng), sizeof kPng);
    fmwin::FmWindow window;
    app = &window;
    window.attach(h, host, {[] { return true; }, [] {}, [] {}, [](const std::string&) {}});

    const HWND other = otherAppWindow();
    int lost = 0, failures = 0, uncovered = 0;
    for (int i = 0; i < rounds; ++i) {
        if (window.ask(fm::Ask::Toggle) != fm::Outcome::On) { ++failures; break; }
        eventually([] { return false; }, i * 7 % 8);  // 켜고 끄는 간격을 바꾼다(0~7ms)
        // 켜진 동안에는 다른 창이 오버레이를 가릴 수 있어야 한다(몇 회마다 확인).
        if (i % 5 == 0 && eventually([&] { return status.visible() && !topmost(status.window()); }, 400)) {
            eventually([] { return false; }, 30);
            zorder::bringForward(other);
            if (!eventually([&] { return above(other, status.window()); }, 100)) ++uncovered;
        }
        if (window.ask(fm::Ask::Off) != fm::Outcome::Off) { ++failures; break; }
        if (!eventually([&] { return !status.visible() && topmost(status.window()); }, 400)) {
            ++lost;
            zorder::setTopmost(status.window(), false); zorder::setTopmost(status.window(), true);  // 다음 회를 위해 되돌린다
        }
    }
    DestroyWindow(other);
    window.detach(); status.stop();
    childStop = true; eventually([] { return false; }, 50); child.join(); DestroyWindow(h);
    std::printf("/fm 켰다 끄기 %d회: 오버레이의 항상 위가 돌아오지 않은 횟수 %d, 켜진 동안 가려지지 않은 횟수 %d, 전환 실패 %d\n", rounds, lost, uncovered, failures);
    std::printf(lost || uncovered || failures ? "FAILED\n" : "all passed\n");
    return lost || uncovered || failures ? 1 : 0;
}
