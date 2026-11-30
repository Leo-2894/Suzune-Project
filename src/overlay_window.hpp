#pragma once
// 상태 오버레이 창(Issue #46). 모양은 CPP_A 의 overlay.hpp 를 참고해 새로 썼다: 오른쪽 위, 항상 위(/fm 중에는 아님), 클릭 통과, 포커스를 뺏지 않는 작은 반투명 창.
// 스레드 셋을 따로 둔다. 창(메시지 루프·단축키), PC 지표 측정(2초), 잔액 조회(HTTP). 느린 측정이나 느린 네트워크가 창·단축키·채팅을 멈추지 않게 하기 위해서다.
// 채팅 창(WebView2)이나 브라우저 대체 실행의 메시지 루프에 얹지 않는다. 그래서 두 방식과 --no-open 에서 똑같이 동작한다.
#include <windows.h>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <functional>
#include <future>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>
#include "overlay_model.hpp"
#include "zorder.hpp"

namespace overlay {

inline std::wstring wide(const std::string& s) {
    if (s.empty()) return {};
    const int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), nullptr, 0);
    std::wstring w(static_cast<size_t>(n), L'\0'); MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), w.data(), n); return w;
}

// ---- PC 지표: CPU·RAM·DISK 는 Windows 기본 API, GPU 온도는 그래픽 드라이버가 설치한 NVML(nvml.dll, System32 에서만 찾는다) ----
class PcSampler {
public:
    PcSampler() = default;
    PcSampler(const PcSampler&) = delete;
    PcSampler& operator=(const PcSampler&) = delete;
    ~PcSampler() { if (nvmlReady_ && shutdown_) shutdown_(); if (nvml_) FreeLibrary(nvml_); }
    void baseline() { uint64_t i, k, u; if (times(i, k, u)) { idle_ = i; kernel_ = k; user_ = u; haveTimes_ = true; } else haveTimes_ = false; }
    PcSnapshot sample() {
        PcSnapshot s; s.ready = true;
        uint64_t i, k, u;
        if (times(i, k, u)) {
            if (haveTimes_) s.cpu = cpuPercent(i - idle_, k - kernel_, u - user_);
            idle_ = i; kernel_ = k; user_ = u; haveTimes_ = true;
        } else haveTimes_ = false;
        MEMORYSTATUSEX m{}; m.dwLength = sizeof m;
        constexpr double kGb = 1024.0 * 1024.0 * 1024.0;
        if (GlobalMemoryStatusEx(&m) && m.ullTotalPhys) {
            const uint64_t used = m.ullTotalPhys - m.ullAvailPhys;
            s.ramPercent = static_cast<int>((used * 100 + m.ullTotalPhys / 2) / m.ullTotalPhys);
            s.ramUsedGb = static_cast<double>(used) / kGb; s.ramTotalGb = static_cast<double>(m.ullTotalPhys) / kGb;
        }
        wchar_t dir[MAX_PATH]{}; ULARGE_INTEGER freeBytes{};
        const UINT n = GetSystemWindowsDirectoryW(dir, MAX_PATH);
        if (n >= 3 && n < MAX_PATH) {
            const wchar_t root[4] = {dir[0], L':', L'\\', 0};
            if (GetDiskFreeSpaceExW(root, &freeBytes, nullptr, nullptr)) { s.drive = static_cast<char>(dir[0]); s.diskFreeGb = static_cast<double>(freeBytes.QuadPart) / kGb; }
        }
        gpu(s);
        return s;
    }
private:
    using InitFn = int (*)(); using HandleFn = int (*)(unsigned, void**); using TempFn = int (*)(void*, int, unsigned*);
    static bool times(uint64_t& i, uint64_t& k, uint64_t& u) {
        FILETIME fi, fk, fu; if (!GetSystemTimes(&fi, &fk, &fu)) return false;
        auto v = [](const FILETIME& f) { return (static_cast<uint64_t>(f.dwHighDateTime) << 32) | f.dwLowDateTime; };
        i = v(fi); k = v(fk); u = v(fu); return true;
    }
    template <class F> F proc(const char* name) { return reinterpret_cast<F>(reinterpret_cast<void*>(GetProcAddress(nvml_, name))); }
    void gpu(PcSnapshot& s) {  // 첫 번째 NVIDIA GPU 의 온도만 읽는다. 라이브러리가 없으면 "센서 없음", 있는데 읽지 못하면 "읽기 실패"를 구분한다.
        if (!tried_) {
            tried_ = true;
            nvml_ = LoadLibraryExW(L"nvml.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
        }
        if (!nvml_) { s.gpu = PcSnapshot::Gpu::NoSensor; return; }
        s.gpu = PcSnapshot::Gpu::ReadFail;
        const auto init = proc<InitFn>("nvmlInit_v2"); const auto handle = proc<HandleFn>("nvmlDeviceGetHandleByIndex_v2");
        const auto temp = proc<TempFn>("nvmlDeviceGetTemperature"); shutdown_ = proc<InitFn>("nvmlShutdown");
        if (!init || !handle || !temp) return;
        if (!nvmlReady_) nvmlReady_ = init() == 0;
        void* device = nullptr; unsigned celsius = 0;
        if (nvmlReady_ && handle(0, &device) == 0 && temp(device, 0 /* NVML_TEMPERATURE_GPU */, &celsius) == 0) { s.gpu = PcSnapshot::Gpu::Ok; s.gpuTemp = static_cast<int>(celsius); }
    }
    HMODULE nvml_ = nullptr; InitFn shutdown_ = nullptr; bool tried_ = false, nvmlReady_ = false, haveTimes_ = false;
    uint64_t idle_ = 0, kernel_ = 0, user_ = 0;
};

// ---- 창 ----
class Overlay {
public:
    static constexpr int kWidth = 300, kRow = 21, kMargin = 14;  // DIP
    static constexpr BYTE kOpacity = 215;
    static constexpr const wchar_t* kClass = L"SuzuneStatusOverlay";
    struct Options {
        std::string hotkey = kDefaultHotkey;
        bool mock = false, mockFail = false;
        std::function<BalanceResult()> query;   // 실제 조회(모의 모드에서는 부르지 않는다). 별도 스레드에서 부른다
        std::function<TokenTally()> tokens;     // 이번 실행 토큰 합계
        std::function<PcSnapshot()> measure;    // 시험용: 비어 있으면 PcSampler 로 실제 PC 를 잰다
    };

    explicit Overlay(Options o) : s_(std::make_shared<Shared>()) { s_->opt = std::move(o); }
    Overlay(const Overlay&) = delete;
    Overlay& operator=(const Overlay&) = delete;
    ~Overlay() { stop(); }

    // 창·스레드를 만들고 단축키를 등록한다. 반환: 사용자에게 보일 안내(정상이면 빈 문자열). 실패해도 앱은 계속 동작한다.
    std::string start() {
        std::promise<std::string> ready; auto note = ready.get_future();
        ui_ = std::thread(uiThread, s_, std::move(ready));
        const std::string text = note.get();
        sampler_ = std::thread(samplerThread, s_);
        balance_ = std::thread(balanceThread, s_);
        return text;
    }
    // 단축키 처리와 분리한 켜기·끄기(다음 작업 /fm 이 같은 창을 부른다). 어느 스레드에서든 부를 수 있다.
    void toggle() { post(kToggle); }
    void show() { want(true); post(kShow); }
    void hide() { want(false); post(kHide); }
    // /fm 중에는 항상 위가 아니다(false). 그동안 열면 보통 창들 앞에 뜨고, raise() 로 열려 있는 창을 다시 앞에 가져온다. 포커스는 옮기지 않는다.
    void setTopmost(bool on) { post(kTopmost, on ? 1 : 0); }
    void raise() { post(kRaise); }
    HWND window() const { return s_->window; }
    bool visible() const { std::lock_guard<std::mutex> lk(s_->m); return s_->visible; }
    // 마지막으로 정해진 켜짐·꺼짐. show()·hide() 직후, 창 스레드가 아직 처리하기 전에도 그 값이다(/fm 이 이전 상태를 기억할 때 쓴다).
    bool wanted() const { std::lock_guard<std::mutex> lk(s_->m); return s_->wanted; }

    // 창·단축키·스레드를 정리한다. 조회가 진행 중이면 그 스레드는 놓아 준다(공유 상태가 살아 있어 안전하고, 앱은 곧 끝난다).
    // PC 측정이 kStopWaitMs 안에 끝나지 않으면(센서 호출이 돌아오지 않음) 그 스레드도 놓아 두고 false 를 돌려준다.
    // 그때는 프로세스를 exitAfterStop 으로 끝낸다(막힌 호출이 남은 상태에서 DLL 정리를 돌리지 않는다).
    bool stop() {
        {
            std::lock_guard<std::mutex> lk(s_->m);
            if (s_->stop) return clean_;
            s_->stop = true;
        }
        s_->cv.notify_all();
        post(kQuit);
        if (ui_.joinable()) ui_.join();
        if (sampler_.joinable()) {
            bool done;
            { std::unique_lock<std::mutex> lk(s_->m); done = s_->cv.wait_for(lk, std::chrono::milliseconds(kStopWaitMs), [&] { return s_->samplerDone; }); }
            if (done) sampler_.join(); else { sampler_.detach(); clean_ = false; }
        }
        if (balance_.joinable()) {
            bool busy; { std::lock_guard<std::mutex> lk(s_->m); busy = s_->balance.inFlight; }
            if (busy) balance_.detach(); else balance_.join();
        }
        return clean_;
    }

private:
    static constexpr UINT kToggle = WM_APP + 1, kShow = WM_APP + 2, kHide = WM_APP + 3, kQuit = WM_APP + 4, kTopmost = WM_APP + 5, kRaise = WM_APP + 6;
    static constexpr int kHotkeyId = 1;
    static constexpr UINT_PTR kRefreshTimer = 1, kOrderTimer = 2;
    static constexpr int kStopWaitMs = 1000;  // 종료 때 PC 측정 스레드를 기다리는 상한
    struct Shared {
        Options opt;
        mutable std::mutex m; std::condition_variable cv;
        bool stop = false, visible = false, wanted = false, samplerDone = false;
        PcSnapshot pc; BalanceTracker balance;
        std::atomic<HWND> window{nullptr};
        int rows = 0;         // 창 스레드만 쓴다
        bool topmost = true;  // 창 스레드만 쓴다
    };
    void post(UINT message, WPARAM value = 0) { if (HWND h = s_->window) PostMessageW(h, message, value, 0); }
    void want(bool on) { std::lock_guard<std::mutex> lk(s_->m); s_->wanted = on; }

    static long long nowMs() { return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count(); }
    static std::string clockText(bool seconds = false) {
        SYSTEMTIME t; GetLocalTime(&t); char b[16];
        if (seconds) std::snprintf(b, sizeof b, "%02u:%02u:%02u", t.wHour, t.wMinute, t.wSecond);
        else std::snprintf(b, sizeof b, "%02u:%02u", t.wHour, t.wMinute);
        return b;
    }

    static void samplerThread(std::shared_ptr<Shared> s) {
        sampleLoop(*s);  // PcSampler 의 정리(nvmlShutdown 포함)까지 끝난 뒤에 완료를 알린다
        { std::lock_guard<std::mutex> lk(s->m); s->samplerDone = true; }
        s->cv.notify_all();
    }
    static void sampleLoop(Shared& shared) {
        Shared* s = &shared;
        PcSampler sampler;
        std::unique_lock<std::mutex> lk(s->m);
        for (;;) {
            s->cv.wait(lk, [&] { return s->stop || s->visible; });
            if (s->stop) return;
            lk.unlock(); sampler.baseline(); lk.lock();
            auto wait = std::chrono::milliseconds(1000);  // 첫 값은 1초 뒤, 그다음부터 2초마다
            while (!s->cv.wait_for(lk, wait, [&] { return s->stop || !s->visible; })) {
                lk.unlock(); const PcSnapshot pc = s->opt.measure ? s->opt.measure() : sampler.sample(); lk.lock();
                if (!s->visible || s->stop) break;
                s->pc = stampMeasurement(pc, s->pc, clockText(true)); wait = std::chrono::milliseconds(2000);
            }
            s->pc = PcSnapshot{};  // 다시 열면 "측정 중…"부터
        }
    }
    static void balanceThread(std::shared_ptr<Shared> s) {
        std::unique_lock<std::mutex> lk(s->m);
        while (!s->stop) {
            if (s->balance.due(nowMs(), s->visible)) {
                s->balance.begin(nowMs());
                lk.unlock();
                BalanceResult r;
                if (s->opt.mock) r = mockBalance(s->opt.mockFail);
                else if (s->opt.query) r = s->opt.query();
                else r.err = BalanceError::NoKey;
                const std::string at = clockText();
                lk.lock();
                s->balance.finish(r, nowMs(), at);
            }
            s->cv.wait_for(lk, std::chrono::milliseconds(500), [&] { return s->stop; });
        }
    }

    static void uiThread(std::shared_ptr<Shared> s, std::promise<std::string> ready) {
        SetThreadDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
        const HINSTANCE instance = GetModuleHandleW(nullptr);
        WNDCLASSEXW wc{}; wc.cbSize = sizeof wc; wc.lpfnWndProc = proc; wc.hInstance = instance; wc.lpszClassName = kClass;
        RegisterClassExW(&wc);  // 이미 있으면 실패해도 된다
        HWND h = CreateWindowExW(WS_EX_TOPMOST | WS_EX_LAYERED | WS_EX_TRANSPARENT | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE,
                                 kClass, L"Suzune 상태", WS_POPUP, 0, 0, 10, 10, nullptr, nullptr, instance, s.get());
        if (!h) { ready.set_value("상태 오버레이 창을 만들지 못했어. 채팅은 그대로 동작해."); return; }
        SetLayeredWindowAttributes(h, 0, kOpacity, LWA_ALPHA);
        s->window = h;
        std::string note, why; Hotkey key; bool registered = false;
        if (!parseHotkey(s->opt.hotkey, key, why)) note = "오버레이 단축키 조합을 알 수 없어 등록하지 않았어: " + why + " 채팅은 그대로 동작해.";
        else if (!(registered = RegisterHotKey(h, kHotkeyId, key.mods | MOD_NOREPEAT, key.vk) != FALSE)) note = hotkeyFailureMessage(key.name, GetLastError());
        ready.set_value(note);
        MSG msg;
        while (GetMessageW(&msg, nullptr, 0, 0) > 0) { TranslateMessage(&msg); DispatchMessageW(&msg); }
        if (registered) UnregisterHotKey(h, kHotkeyId);
        s->window = nullptr;
        DestroyWindow(h);
    }

    static int scale(HWND h, int dip) { const UINT dpi = GetDpiForWindow(h); return MulDiv(dip, static_cast<int>(dpi ? dpi : 96), 96); }
    static std::vector<Row> rowsNow(Shared& s) {
        const TokenTally tokens = s.opt.tokens ? s.opt.tokens() : TokenTally{};  // 채팅 쪽 잠금은 s.m 밖에서 잡는다
        std::lock_guard<std::mutex> lk(s.m);
        return overlayRows(s.pc, s.balance, tokens, s.opt.mock);
    }
    // 주 모니터 작업 영역의 오른쪽 위. 높이는 행 수에 맞춘다.
    static void place(HWND h, Shared& s) {
        RECT area{}; SystemParametersInfoW(SPI_GETWORKAREA, 0, &area, 0);
        s.rows = static_cast<int>(rowsNow(s).size());
        const int w = scale(h, kWidth), height = scale(h, 8 + 20 + s.rows * kRow + 6), margin = scale(h, kMargin);
        SetWindowPos(h, s.topmost ? HWND_TOPMOST : nullptr, area.right - w - margin, area.top + margin, w, height, SWP_NOACTIVATE | (s.topmost ? 0u : static_cast<UINT>(SWP_NOZORDER)));
    }
    // 항상 위 여부를 s.topmost 에 맞춘다. 반영되지 않으면 조용히 두지 않고 맞을 때까지 타이머로 다시 한다(창이 숨겨져 있어도).
    static void applyOrder(HWND h, Shared& s) {
        if (zorder::setTopmost(h, s.topmost)) KillTimer(h, kOrderTimer); else SetTimer(h, kOrderTimer, 250, nullptr);
    }
    static void setVisible(HWND h, Shared& s, bool on) {
        { std::lock_guard<std::mutex> lk(s.m); if (on && !s.visible) s.balance.shown(nowMs()); s.visible = on; if (!on) s.pc = PcSnapshot{}; }
        s.cv.notify_all();
        if (on) {
            place(h, s);  // 먼저 주 모니터로 옮겨 DPI 를 맞춘 뒤 크기를 다시 계산한다
            place(h, s);
            ShowWindow(h, SW_SHOWNOACTIVATE);
            if (!s.topmost) zorder::bringForward(h);  // /fm 중에 열어도 보이게
            else if (!zorder::isTopmost(h)) applyOrder(h, s);  // 열 때도 어긋나 있으면 맞춘다
            SetTimer(h, kRefreshTimer, 250, nullptr);  // 행이 늘면 이 주기 안에 창 높이를 맞춘다
            InvalidateRect(h, nullptr, FALSE);
        } else { KillTimer(h, kRefreshTimer); ShowWindow(h, SW_HIDE); }
    }
    static void paint(HWND h, Shared& s, HDC target) {
        RECT box{}; GetClientRect(h, &box);
        HDC dc = CreateCompatibleDC(target);
        HBITMAP canvas = CreateCompatibleBitmap(target, box.right, box.bottom);
        const auto oldBitmap = SelectObject(dc, canvas);
        HBRUSH back = CreateSolidBrush(RGB(14, 18, 20)); FillRect(dc, &box, back); DeleteObject(back);
        HBRUSH edge = CreateSolidBrush(RGB(58, 72, 68)); FrameRect(dc, &box, edge); DeleteObject(edge);
        auto font = [&](int px, int weight) { return CreateFontW(-scale(h, px), 0, 0, 0, weight, 0, 0, 0, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, L"Malgun Gothic"); };
        HFONT heading = font(11, FW_BOLD), body = font(13, FW_NORMAL);
        const auto oldFont = SelectObject(dc, heading);
        SetBkMode(dc, TRANSPARENT);
        auto text = [&](int x, int y, const std::string& v, COLORREF color) {
            const std::wstring w = wide(v); RECT r{x, y, box.right - scale(h, 8), y + scale(h, kRow)};
            SetTextColor(dc, color); DrawTextW(dc, w.c_str(), static_cast<int>(w.size()), &r, DT_SINGLELINE | DT_NOPREFIX | DT_END_ELLIPSIS);
        };
        const int left = scale(h, 12); int y = scale(h, 8);
        text(left, y, "SUZUNE · PC 상태", RGB(127, 212, 160)); y += scale(h, 20);
        SelectObject(dc, body);
        for (const Row& row : rowsNow(s)) {
            const COLORREF color = row.level == Level::Hot ? RGB(242, 110, 104) : row.level == Level::Warm ? RGB(240, 163, 94)
                                 : row.level == Level::Dim ? RGB(150, 160, 156) : RGB(214, 225, 219);
            if (!row.label.empty()) text(left, y, row.label, RGB(128, 143, 138));
            const bool wideLine = row.value == "측정 중…";  // 항목명이 없는 한 줄
            text(wideLine ? left : left + scale(h, 56), y, row.value, color);
            y += scale(h, kRow);
        }
        BitBlt(target, 0, 0, box.right, box.bottom, dc, 0, 0, SRCCOPY);
        SelectObject(dc, oldFont); DeleteObject(heading); DeleteObject(body);
        SelectObject(dc, oldBitmap); DeleteObject(canvas); DeleteDC(dc);
    }
    static LRESULT CALLBACK proc(HWND h, UINT m, WPARAM w, LPARAM l) {
        if (m == WM_NCCREATE) SetWindowLongPtrW(h, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(reinterpret_cast<CREATESTRUCTW*>(l)->lpCreateParams));
        auto* s = reinterpret_cast<Shared*>(GetWindowLongPtrW(h, GWLP_USERDATA));
        if (s) {
            switch (m) {
                case WM_HOTKEY: case kToggle: { bool on; { std::lock_guard<std::mutex> lk(s->m); on = !s->visible; s->wanted = on; } setVisible(h, *s, on); return 0; }
                case kShow: setVisible(h, *s, true); return 0;
                case kHide: setVisible(h, *s, false); return 0;
                case kTopmost: s->topmost = w != 0; applyOrder(h, *s); return 0;
                case kRaise: if (!s->topmost && IsWindowVisible(h)) zorder::bringForward(h); return 0;
                case kQuit: setVisible(h, *s, false); PostQuitMessage(0); return 0;
                case WM_TIMER:
                    if (w == kOrderTimer) { applyOrder(h, *s); return 0; }
                    if (static_cast<int>(rowsNow(*s).size()) != s->rows) place(h, *s);
                    if (s->topmost && !zorder::isTopmost(h)) applyOrder(h, *s);
                    InvalidateRect(h, nullptr, FALSE); return 0;
                case WM_PAINT: { PAINTSTRUCT ps{}; HDC dc = BeginPaint(h, &ps); paint(h, *s, dc); EndPaint(h, &ps); return 0; }
                case WM_ERASEBKGND: return 1;
                case WM_DPICHANGED: case WM_DISPLAYCHANGE: case WM_SETTINGCHANGE: { bool on; { std::lock_guard<std::mutex> lk(s->m); on = s->visible; } if (on) { place(h, *s); InvalidateRect(h, nullptr, FALSE); } return 0; }
                case WM_NCHITTEST: return HTTRANSPARENT;
                case WM_MOUSEACTIVATE: return MA_NOACTIVATE;
                case WM_CLOSE: { { std::lock_guard<std::mutex> lk(s->m); s->wanted = false; } setVisible(h, *s, false); return 0; }  // 창을 닫는 요청은 숨기기다
            }
        }
        return DefWindowProcW(h, m, w, l);
    }

    std::shared_ptr<Shared> s_;
    std::thread ui_, sampler_, balance_;
    bool clean_ = true;
};

// stop() 뒤에 프로세스를 끝낸다. 놓아 둔 측정 스레드가 있으면 ExitProcess 의 DLL 정리가 막힌 호출의 잠금에 걸릴 수 있어 TerminateProcess 로 끝낸다.
// 이 앱은 종료 때 저장하는 상태가 없다(/debug 파일은 명령 때 바로 쓴다). 커널에서 돌아오지 않는 드라이버 호출은 Windows 가 끝날 때까지 프로세스를 붙잡을 수 있다.
[[noreturn]] inline void exitAfterStop(bool clean, UINT code) {
    if (!clean) TerminateProcess(GetCurrentProcess(), code);
    ExitProcess(code);
}

}  // namespace overlay
