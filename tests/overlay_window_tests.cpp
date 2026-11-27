// 종료가 막히지 않는지 검사(OVL-12): PC 측정 호출이 돌아오지 않아도 stop() 이 정해진 시간 안에 끝나고 프로세스가 남지 않는다.
// 실제 창·스레드를 쓴다(검사 동안 오버레이 창이 잠깐 보인다). 단축키는 등록하지 않고, 키·네트워크·센서를 쓰지 않는다.
#include <windows.h>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <functional>
#include <future>
#include <string>
#include <thread>
#include "../src/overlay_window.hpp"
#include "zorder_probe.hpp"

static int failures = 0;
#define CHECK(c) do { if (!(c)) { std::printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); std::fflush(stdout); ++failures; } } while (0)

static std::atomic<bool> entered{false};

// 돌아오지 않는 측정(센서 호출이 막힌 상황)
static overlay::Overlay::Options hungOptions() {
    overlay::Overlay::Options o;
    o.hotkey = "";  // 등록하지 않는다
    o.mock = true;
    o.measure = []() -> overlay::PcSnapshot { entered = true; Sleep(INFINITE); return {}; };
    return o;
}

// 오버레이 창 스레드가 게시 메시지를 처리할 때까지 기다린다.
static bool eventually(const std::function<bool()>& ok) {
    for (int i = 0; i < 300; ++i) { MSG msg; while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) DispatchMessageW(&msg); if (ok()) return true; Sleep(10); }
    return false;
}

static bool waitEntered() { for (int i = 0; i < 500 && !entered; ++i) Sleep(10); return entered; }

int main(int argc, char** argv) {
    // 자식 프로세스: 막힌 측정을 만든 뒤 앱(main.cpp)과 같은 방식으로 끝낸다.
    if (argc > 1 && std::string(argv[1]) == "child") {
        static overlay::Overlay o(hungOptions());
        o.start(); o.show();
        if (!waitEntered()) return 3;
        const bool clean = o.stop();
        overlay::exitAfterStop(clean, clean ? 4u : 0u);  // 막힌 측정이 있으면 clean 이 아니어야 0 으로 끝난다
    }
    using clock = std::chrono::steady_clock;
    // 같은 프로세스: stop() 이 2초 안에 돌아오고, 놓아 둔 스레드가 있음을 알린다.
    {
        static overlay::Overlay o(hungOptions());
        o.start(); o.show();
        CHECK(waitEntered());
        const auto t0 = clock::now();
        auto done = std::async(std::launch::async, [] { return o.stop(); });
        if (done.wait_for(std::chrono::seconds(3)) != std::future_status::ready) {
            std::printf("FAIL stop() 이 3초 안에 돌아오지 않아(막힌 측정 스레드를 기다림)\n"); std::fflush(stdout);
            TerminateProcess(GetCurrentProcess(), 1);
        }
        const bool clean = done.get();
        const long long ms = std::chrono::duration_cast<std::chrono::milliseconds>(clock::now() - t0).count();
        std::printf("막힌 측정에서 stop(): %lldms, clean=%d\n", ms, clean ? 1 : 0);
        CHECK(ms < 2000 && !clean);
        CHECK(o.window() == nullptr);  // 창·단축키는 정리됐다
    }
    // 측정이 정상이면 stop() 이 깨끗하게 끝난다.
    {
        overlay::Overlay::Options n; n.hotkey = ""; n.mock = true; n.measure = [] { overlay::PcSnapshot p; p.ready = true; return p; };
        overlay::Overlay o(std::move(n)); o.start();
        // /fm 이 이전 상태를 기억할 때 쓰는 값: 창 스레드가 처리하기 전에도 마지막 요청을 따른다.
        CHECK(!o.wanted()); o.show(); CHECK(o.wanted()); o.hide(); CHECK(!o.wanted()); o.show(); CHECK(o.wanted()); Sleep(1500);
        // 단축키와 창 닫기 요청으로 바뀐 상태도 wanted() 가 따른다(SendMessage 는 창 스레드가 처리한 뒤 돌아온다).
        SendMessageW(o.window(), WM_HOTKEY, 1, 0); CHECK(!o.wanted() && !o.visible());
        SendMessageW(o.window(), WM_HOTKEY, 1, 0); CHECK(o.wanted() && o.visible());
        SendMessageW(o.window(), WM_CLOSE, 0, 0); CHECK(!o.wanted() && !o.visible());
        // FM-13(Issue #48 v3): /fm 중에는 항상 위가 아니다. 열 때는 보통 창들 앞에 뜨고, 다시 놓기만 할 때는 앞으로 나오지 않는다.
        const HWND mine = o.window(), other = otherAppWindow();
        CHECK(other && topmost(mine));
        o.setTopmost(false); o.show();
        CHECK(eventually([&] { return o.visible() && !topmost(mine); }));
        o.hide(); CHECK(eventually([&] { return !o.visible(); }));
        zorder::bringForward(other); CHECK(above(other, mine));
        // bringForward 는 두 번의 호출이라, 끝난 상태(앞에 있고 항상 위가 아님)를 한 조건으로 기다린다.
        const auto front = [&] { return above(mine, other) && !topmost(mine); };
        o.show(); CHECK(eventually(front));
        zorder::bringForward(other); CHECK(above(other, mine));
        SendMessageW(mine, WM_DISPLAYCHANGE, 0, 0); Sleep(300); CHECK(above(other, mine) && !topmost(mine));  // 재배치는 순서를 바꾸지 않는다
        o.raise(); CHECK(eventually(front));
        SendMessageW(mine, WM_HOTKEY, 1, 0); CHECK(!o.visible());
        zorder::bringForward(other);
        SendMessageW(mine, WM_HOTKEY, 1, 0); CHECK(o.visible() && eventually(front));  // 단축키로 열면 앞에 뜬다
        o.hide(); CHECK(eventually([&] { return !o.visible(); }));
        zorder::bringForward(other); o.raise(); Sleep(200); CHECK(!o.visible() && above(other, mine));  // 닫힌 창은 올리지 않는다
        o.setTopmost(true); CHECK(eventually([&] { return topmost(mine); }));  // /fm 을 끄면 평소의 항상 위
        o.show(); CHECK(eventually([&] { return o.visible(); }) && topmost(mine) && above(mine, other));
        DestroyWindow(other);
        const auto t0 = clock::now(); const bool clean = o.stop();
        CHECK(clean && std::chrono::duration_cast<std::chrono::milliseconds>(clock::now() - t0).count() < 1000);
    }
    // 별도 프로세스: 정해진 시간(5초) 안에 끝나고 남지 않는다.
    {
        char exe[MAX_PATH]; GetModuleFileNameA(nullptr, exe, MAX_PATH);
        std::string cmd = std::string("\"") + exe + "\" child";
        STARTUPINFOA si{}; si.cb = sizeof si; PROCESS_INFORMATION pi{};
        const auto t0 = clock::now();
        const bool started = CreateProcessA(nullptr, cmd.data(), nullptr, nullptr, FALSE, 0, nullptr, nullptr, &si, &pi) != FALSE;
        CHECK(started);
        if (started) {
            const DWORD w = WaitForSingleObject(pi.hProcess, 8000);
            DWORD code = 99; GetExitCodeProcess(pi.hProcess, &code);
            std::printf("막힌 측정의 자식 프로세스: %lldms 뒤 종료 코드 %lu\n", static_cast<long long>(std::chrono::duration_cast<std::chrono::milliseconds>(clock::now() - t0).count()), code);
            CHECK(w == WAIT_OBJECT_0 && code == 0);
            if (w != WAIT_OBJECT_0) TerminateProcess(pi.hProcess, 1);
            CloseHandle(pi.hThread); CloseHandle(pi.hProcess);
        }
    }
    std::printf(failures ? "FAILED %d\n" : "all passed\n", failures);
    std::fflush(stdout);
    TerminateProcess(GetCurrentProcess(), failures ? 1u : 0u);  // 첫 검사에서 놓아 둔 스레드가 남아 있다
    return 0;
}
