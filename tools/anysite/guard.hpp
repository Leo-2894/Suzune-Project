#pragma once
// 시험하는 동안 사용자가 돌아왔는지 보기와, 시험 창을 덮을 창 내려 두기(Issue #144, PR #145 보완). 시험 도구만 쓴다.
// 입력은 "왔다"와 "장치가 있는가"만 본다(RID_HEADER). 어떤 글쇠인지, 마우스가 어디로 갔는지는 읽지도 적지도 않는다.
#include <windows.h>
#include <dwmapi.h>
#include <atomic>
#include <filesystem>
#include <fstream>
#include <functional>
#include <mutex>
#include <string>
#include <thread>
#include <vector>
#pragma comment(lib, "dwmapi.lib")
#pragma comment(lib, "user32.lib")

namespace guard {

enum class Src { Device, None, Unknown };
// 사용자가 허락한 멈춤 기준(PR #143 댓글 7771448782). 1초 안에 이어진 것은 한 번으로 본다. 돌려주는 값: 멈출 이유. 빈 글이면 계속
struct InputRule {
    int device = 0, none = 0, unknown = 0; long long first = 0, last = 0; bool any = false;
    std::string feed(Src s, long long ms) {
        if (s == Src::Device) { ++device; return "실제 장치의 입력"; }
        if (s == Src::Unknown) { ++unknown; return "출처를 알 수 없는 입력"; }
        ++none; const bool again = any && ms - first > 1000 && ms - last <= 5000;
        if (!any || ms - last > 5000) first = ms;
        any = true; last = ms; return again ? "장치 없는 입력이 되풀이됨" : "";
    }
};

class InputWatch {
public:
    // strict: 장치 없는 입력도 실제 장치로 본다. CI 에서 만든 입력으로 얼마나 빨리 멈추는지 잴 때만
    explicit InputWatch(bool strict = false) : strict_(strict), th_([this] { loop(); }) { while (!state_) Sleep(5); }
    ~InputWatch() { quit_ = true; th_.join(); }
    bool ok() const { return state_ == 1; }
    bool tripped() const { return trip_; }
    std::string why() { std::lock_guard<std::mutex> lk(m_); return why_; }
    InputRule seen() { std::lock_guard<std::mutex> lk(m_); return rule_; }
    void cut(std::function<void()> f) { std::lock_guard<std::mutex> lk(m_); cut_ = std::move(f); }  // 멈출 때 감시 스레드에서 바로, 그 뒤에도 치울 때까지 되풀이해 부른다
private:
    void feed(Src s) { std::lock_guard<std::mutex> lk(m_); const std::string w = rule_.feed(s == Src::None && strict_ ? Src::Device : s, static_cast<long long>(GetTickCount64())); if (!w.empty() && !trip_) { why_ = w; trip_ = true; if (cut_) cut_(); } }
    static DWORD tick() { LASTINPUTINFO l{sizeof l, 0}; return GetLastInputInfo(&l) ? l.dwTime : 0; }
    void loop() {
        SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_TIME_CRITICAL);
        const HWND h = CreateWindowExW(0, L"STATIC", L"", 0, 0, 0, 0, 0, HWND_MESSAGE, nullptr, GetModuleHandleW(nullptr), nullptr);  // 보이지 않는 창
        RAWINPUTDEVICE d[] = {{1, 2, RIDEV_INPUTSINK, h}, {1, 6, RIDEV_INPUTSINK, h}, {13, 2, RIDEV_INPUTSINK, h}, {13, 4, RIDEV_INPUTSINK, h}, {13, 5, RIDEV_INPUTSINK, h}};  // 마우스, 키보드, 펜, 터치, 터치패드
        if (!h || !RegisterRawInputDevices(d, 5, sizeof d[0])) { state_ = 2; if (h) DestroyWindow(h); return; }
        DWORD known = tick(), raw = known; state_ = 1;
        while (!quit_) {
            MsgWaitForMultipleObjects(0, nullptr, FALSE, 20, QS_ALLINPUT); MSG m;
            while (PeekMessageW(&m, nullptr, 0, 0, PM_REMOVE)) {
                if (m.message == WM_INPUT) { RAWINPUTHEADER r{}; UINT n = sizeof r; const bool got = GetRawInputData(reinterpret_cast<HRAWINPUT>(m.lParam), RID_HEADER, &r, &n, sizeof r) == sizeof r; raw = m.time; feed(!got ? Src::Unknown : r.hDevice ? Src::Device : Src::None); }
                DefWindowProcW(m.hwnd, m.message, m.wParam, m.lParam);
            }
            // 마지막 입력 시각은 바뀌었는데 위로는 오지 않은 것. 늦게 올 수 있어 0.25초 기다린다
            if (const DWORD t = tick(); t != known && static_cast<int>(GetTickCount() - t) > 250) { known = t; if (static_cast<int>(t - raw) > 250) feed(Src::Unknown); }
            if (trip_) { std::lock_guard<std::mutex> lk(m_); if (cut_) cut_(); }
        }
        for (auto& x : d) { x.dwFlags = RIDEV_REMOVE; x.hwndTarget = nullptr; }
        RegisterRawInputDevices(d, 5, sizeof d[0]); DestroyWindow(h);
    }
    const bool strict_; std::atomic<int> state_{0}; std::atomic<bool> quit_{false}, trip_{false}; std::mutex m_; std::string why_; InputRule rule_; std::function<void()> cut_; std::thread th_;
};

// 덮을 수 있는 창을 내려 두었다가 되돌린다. 닫지 않는다. 적는 것은 창 번호뿐이고(갑자기 끝났을 때 --restore 로 되돌리려고) 이름은 읽지 않는다
class Windows {
public:
    struct One { HWND h; DWORD pid; bool zoomed; };
    std::filesystem::path note; int failed = 0;
    size_t count() { std::lock_guard<std::mutex> lk(m_); return down_.size(); }
    bool minimize(const std::function<bool(HWND)>& keep) {
        std::lock_guard<std::mutex> lk(m_); if (!down_.empty()) return false;
        front_ = GetForegroundWindow(); struct Ctx { const std::function<bool(HWND)>& keep; std::vector<One>& out; } c{keep, down_};
        EnumWindows([](HWND h, LPARAM p) -> BOOL {  // 위에 있는 창부터
            Ctx& x = *reinterpret_cast<Ctx*>(p); wchar_t cls[64] = L""; GetClassNameW(h, cls, 64); const std::wstring k = cls; RECT r{}; DWORD cloaked = 0, pid = 0; const LONG st = GetWindowLongW(h, GWL_STYLE);
            DwmGetWindowAttribute(h, DWMWA_CLOAKED, &cloaked, sizeof cloaked); GetWindowThreadProcessId(h, &pid);
            if (!IsWindowVisible(h) || IsIconic(h) || cloaked || !(st & WS_MINIMIZEBOX) || !GetWindowRect(h, &r) || r.right <= r.left || r.bottom <= r.top || k == L"Progman" || k == L"WorkerW" || k == L"Shell_TrayWnd" || k == L"Shell_SecondaryTrayWnd" || x.keep(h)) return TRUE;
            x.out.push_back({h, pid, IsZoomed(h) != FALSE}); return TRUE;
        }, reinterpret_cast<LPARAM>(&c));
        if (!note.empty() && !down_.empty()) { std::ofstream f(note); for (const One& w : down_) f << reinterpret_cast<unsigned long long>(w.h) << ' ' << w.pid << ' ' << w.zoomed << '\n'; f.flush(); if (!f) { down_.clear(); return false; } }  // 되돌릴 기록을 먼저 남긴다
        for (const One& w : down_) ShowWindowAsync(w.h, SW_SHOWMINNOACTIVE);
        auto up = [&] { int n = 0; for (const One& w : down_) n += IsWindow(w.h) && !IsIconic(w.h); return n; };
        for (int i = 0; i < 40 && up(); ++i) Sleep(50);
        failed = up(); return true;
    }
    void restore() {  // 아래에 있던 창부터 올려 앞뒤 차례를 지킨다. 그사이 사용자가 올리거나 닫은 창은 건드리지 않는다
        std::lock_guard<std::mutex> lk(m_); bool left = false;
        for (auto w = down_.rbegin(); w != down_.rend(); ++w) {
            DWORD pid = 0; GetWindowThreadProcessId(w->h, &pid); if (pid != w->pid || !IsIconic(w->h)) continue;
            ShowWindowAsync(w->h, w->zoomed ? SW_RESTORE : SW_SHOWNOACTIVATE);
            for (int i = 0; i < 20 && IsIconic(w->h); ++i) Sleep(25);
            if (IsIconic(w->h)) left = true; else SetWindowPos(w->h, HWND_TOP, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_ASYNCWINDOWPOS);
        }
        if (!down_.empty() && front_) SetForegroundWindow(front_);
        down_.clear(); if (!left && !note.empty()) { std::error_code ec; std::filesystem::remove(note, ec); }
    }
    bool load() { std::lock_guard<std::mutex> lk(m_); std::ifstream f(note); unsigned long long h; DWORD pid; bool z; while (f >> h >> pid >> z) down_.push_back({reinterpret_cast<HWND>(h), pid, z}); return !down_.empty(); }
private:
    std::mutex m_; std::vector<One> down_; HWND front_ = nullptr;
};

}  // namespace guard
