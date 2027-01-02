#pragma once
// WebView2 자체 앱 창. 로컬 서버(127.0.0.1)의 화면을 그대로 보여 준다. SDK 는 CMake 가 빌드 때 받아 정적으로 링크한다(저장소에는 없다).
// 토큰은 명령줄·주소(#fragment)에 싣지 않고 페이지가 만들어질 때 스크립트로 넣는다(window.__suzuneToken).
#include <windows.h>
#include <wrl.h>
#include <filesystem>
#include <string>
#pragma warning(push, 0)  // 외부 SDK 헤더의 경고는 이 프로젝트의 /W4 /WX 대상이 아니다
#include "WebView2.h"
#include "WebView2EnvironmentOptions.h"
#pragma warning(pop)
#include "shellopts.hpp"
#include "fm_window.hpp"
#include "overlay_model.hpp"  // parseHotkey
#include "voiceinput.hpp"     // 음성 입력 단축키 안내
#include "layout.hpp"         // 처음 여는 창의 크기
#include "zorder.hpp"         // 호출되면 창을 앞으로

namespace shell {

using Microsoft::WRL::Callback;
using Microsoft::WRL::ComPtr;

struct Options {
    unsigned port = 0; std::string token; bool devtools = false; fmwin::Host fm; std::string fmHotkey = fm::kDefaultHotkey, fmFocusHotkey = fm::kDefaultFocusHotkey; std::function<void(HWND)> created;
    std::string micHotkey = voiceinput::kDefaultMicHotkey; std::shared_ptr<voiceinput::MicHotkey> mic;  // 등록 결과를 화면(상태·MIC 단추)에 넘긴다
    // 호출 대기(Issue #126 범위 2): 켜고 끄는 단축키와, 호출됐을 때 넘길 부탁(이름 뒤에 이어 말한 것, 없으면 빈 값)
    std::string listenHotkey = voiceinput::kDefaultListenHotkey; std::shared_ptr<voiceinput::MicHotkey> listenKey;
    std::function<void()> listenToggle; std::function<std::string()> takeCall;
};
constexpr UINT kQuitMessage = WM_APP + 60;  // 다시 시작: 투명 모드여도 창을 닫아 앱을 끝낸다
constexpr UINT kCallMessage = WM_APP + 61;  // 호출 대기가 이름을 들었다: 창을 앞으로 가져오고 화면에 알린다

struct State {
    Options opt; HWND hwnd = nullptr;
    ComPtr<ICoreWebView2Controller> ctl; ComPtr<ICoreWebView2> wv;
    bool ready = false, failed = false, minimized = false; std::string reason;
    fmwin::FmWindow fm;  // /fm 투명 모드
    COREWEBVIEW2_COLOR back{}; bool backKnown = false;  // 화면의 원래 바탕색
};

inline std::wstring widen(const std::string& s) {
    if (s.empty()) return {};
    int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), nullptr, 0);
    std::wstring w(static_cast<size_t>(n), L'\0'); MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), w.data(), n); return w;
}
inline std::string narrow(const wchar_t* w) {
    if (!w) return {};
    int n = WideCharToMultiByte(CP_UTF8, 0, w, -1, nullptr, 0, nullptr, nullptr);
    if (n <= 1) return {};
    std::string s(static_cast<size_t>(n - 1), '\0'); WideCharToMultiByte(CP_UTF8, 0, w, -1, s.data(), n, nullptr, nullptr); return s;
}

// 런타임이 있으면 true 와 버전. 없으면 false.
inline bool runtimeAvailable(std::string& version) {
    LPWSTR v = nullptr;
    HRESULT hr = GetAvailableCoreWebView2BrowserVersionString(nullptr, &v);
    if (FAILED(hr) || !v) { if (v) CoTaskMemFree(v); return false; }
    version = narrow(v); CoTaskMemFree(v);
    return !version.empty();
}

inline void fail(State* st, const std::string& why) { if (!st->failed) { st->failed = true; st->reason = why; } PostMessageW(st->hwnd, WM_CLOSE, 0, 0); }

inline void fitBounds(State* st) {
    if (!st->ctl) return;
    RECT rc; GetClientRect(st->hwnd, &rc);
    rc.left += st->fm.grip(); rc.top += st->fm.grip();  // 투명 모드: 크기를 바꾸는 띠를 비운다
    st->ctl->put_Bounds(rc);
}
// 투명 모드: 화면(WebView2)의 바탕을 비워 창이 그린 배경이 보이게 하거나, 원래 바탕색으로 되돌린다. 못 하면 false
inline bool clearPage(State* st, bool on) {
    ComPtr<ICoreWebView2Controller2> ctl;
    if (!st->ctl || FAILED(st->ctl.As(&ctl))) return false;
    if (on && !st->backKnown) { if (FAILED(ctl->get_DefaultBackgroundColor(&st->back))) return false; st->backKnown = true; }
    return st->backKnown && SUCCEEDED(ctl->put_DefaultBackgroundColor(on ? COREWEBVIEW2_COLOR{0, 0, 0, 0} : st->back));
}
inline void tellPage(State* st, const std::string& message) { if (st->ready && st->wv) st->wv->PostWebMessageAsString(widen(message).c_str()); }

constexpr int kMicHotkeyId = 30;  // 누르고 말하기(Issue #126): 기본 Ctrl+Alt+J(--mic-hotkey). 투명 모드 단축키(Ctrl+Alt+K)·상태 오버레이(Ctrl+Alt+O)와 겹치지 않는다
constexpr int kListenHotkeyId = 31;  // 호출 대기 켜기·끄기: 기본 Ctrl+Alt+L(--listen-hotkey)
// 알림·먼저 말 걸기를 묻는 간격. 창을 최소화하거나 가리면 화면의 setInterval 이 1분까지 늦춰질 수 있어(PR #132 R1 F2), 창의 타이머가 화면을 깨운다
constexpr UINT_PTR kTalkTimerId = 40;
constexpr UINT kTalkPollMs = 5000;

// 호출되면 창이 앞으로 나온다: 투명 모드면 아바타·입력창을 함께, 아니면 최소화를 풀고 다른 창 위로(VO-07).
// 다른 앱을 쓰는 중에는 Windows 가 포커스 이동을 막을 수 있어, 포커스와 따로 창 순서를 올린다.
inline void callFront(State* st) {
    if (st->fm.on()) { st->fm.front(); return; }
    if (IsIconic(st->hwnd)) ShowWindow(st->hwnd, SW_RESTORE);
    SetForegroundWindow(st->hwnd);
    zorder::bringForward(st->hwnd);
}
// 단축키 하나를 등록하고 결과(조합 또는 못 한 이유)를 상태로 넘긴다
inline void registerKey(HWND h, int id, const std::string& combo, const std::shared_ptr<voiceinput::MicHotkey>& out, const char* what,
                        std::string (*noteOf)(const std::string&, const std::string&, unsigned long)) {
    overlay::Hotkey key; std::string why, name, note;
    if (!overlay::parseHotkey(combo, key, why)) note = noteOf(combo, why, 0);
    else if (!RegisterHotKey(h, id, key.mods | MOD_NOREPEAT, key.vk)) note = noteOf(key.name, "", GetLastError());
    else name = key.name;
    if (!note.empty()) { std::fprintf(stderr, "%s\n", note.c_str()); std::fflush(stderr); }
    else { std::printf("%s 단축키 %s 등록\n", what, name.c_str()); std::fflush(stdout); }
    if (out) { std::lock_guard<std::mutex> lk(out->m); out->name = name; out->note = note; }
}

inline LRESULT CALLBACK wndProc(HWND h, UINT m, WPARAM w, LPARAM l) {
    State* st = reinterpret_cast<State*>(GetWindowLongPtrW(h, GWLP_USERDATA));
    if (st && st->fm.sizing(m, w, l)) return m == WM_SETCURSOR ? TRUE : 0;  // 투명 모드에서 입력창의 왼쪽·위쪽 끝을 끌기
    if (st && st->fm.erase(m, w)) return 1;  // 투명 모드의 비치는 배경
    switch (m) {
        case WM_NCCREATE: SetWindowLongPtrW(h, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(reinterpret_cast<CREATESTRUCTW*>(l)->lpCreateParams)); break;
        case WM_SIZE:
            if (st) fitBounds(st);
            if (st && st->minimized != (w == SIZE_MINIMIZED)) { st->minimized = !st->minimized; tellPage(st, st->minimized ? "view:min" : "view:back"); }  // 최소화한 동안 아바타를 그리지 않는다(Issue #161)
            return 0;
        case WM_GETMINMAXINFO: { if (st && st->fm.changed()) break; auto* mm = reinterpret_cast<MINMAXINFO*>(l); mm->ptMinTrackSize.x = 480; mm->ptMinTrackSize.y = 520; return 0; }
        // 투명 모드에서 창 닫기(Alt+F4, 작업 표시줄의 닫기)는 앱 종료가 아니라 원래 창 복귀다.
        case WM_CLOSE: if (st && st->fm.changed() && !st->failed) { st->fm.ask(fm::Ask::Off); return 0; } break;  // 바꾸는 중에 와도 앱을 끝내지 않는다
        case fmwin::kAskMessage: return st ? static_cast<LRESULT>(st->fm.ask(static_cast<fm::Ask>(w))) + 1 : 0;
        case WM_HOTKEY:
            if (st && w == fmwin::kHotkeyId) { st->fm.ask(fm::Ask::Toggle); return 0; }
            if (st && w == fmwin::kFocusHotkeyId) { st->fm.front(); return 0; }
            if (st && w == kMicHotkeyId) {  // 창을 앞으로 가져오지 않는다: 다른 앱을 쓰면서 말할 수 있다
                std::printf("음성 입력 단축키: 화면에 듣기 시작을 알림\n"); std::fflush(stdout);  // 실행 기록(시험이 단축키 → 듣기를 확인한다)
                tellPage(st, "mic:start"); return 0;
            }
            if (st && w == kListenHotkeyId) {  // 호출 대기 켜기·끄기. 창을 앞으로 가져오지 않는다
                std::printf("호출 대기 단축키: 켜기·끄기\n"); std::fflush(stdout);
                if (st->opt.listenToggle) st->opt.listenToggle();
                tellPage(st, "listen:changed"); return 0;
            }
            break;
        case kCallMessage:
            if (st) {
                const std::string request = st->opt.takeCall ? st->opt.takeCall() : std::string();
                callFront(st);
                tellPage(st, "listen:call:" + request);
            }
            return 0;
        case WM_TIMER:
            if (st && w == fmwin::kTimerId) { st->fm.place(); return 0; }
            if (st && w == kTalkTimerId) { tellPage(st, "talk:poll"); return 0; }
            break;
        case WM_DPICHANGED: case WM_DISPLAYCHANGE: case WM_SETTINGCHANGE: if (st) st->fm.place(); break;
        // 투명 모드에서 입력창을 누르거나 작업 표시줄에서 고르면 나머지 두 창도 함께 앞으로 온다(활성화가 끝난 뒤에 올린다).
        case WM_ACTIVATE:
            if (st && st->fm.on() && LOWORD(w) != WA_INACTIVE) {
                PostMessageW(h, fmwin::kRaiseMessage, 0, 0);
                if (st->ctl) { st->ctl->MoveFocus(COREWEBVIEW2_MOVE_FOCUS_REASON_PROGRAMMATIC); return 0; }
            }
            break;
        case fmwin::kRaiseMessage: if (st) st->fm.raiseCompanions(); return 0;
        case kQuitMessage: DestroyWindow(h); return 0;
        case WM_DESTROY: if (st) st->fm.detach(); PostQuitMessage(0); return 0;
    }
    return DefWindowProcW(h, m, w, l);
}

// 창을 만들고 닫힐 때까지 메시지를 돌린다. 반환: true 면 정상 종료(창을 닫음), false 면 창을 못 만들었거나 WebView2 설정 실패(reason 에 이유).
inline bool run(const Options& opt, std::string& reason) {
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);  // 고해상도 화면에서 흐려지지 않게 한다(실패해도 동작은 같다)
    if (FAILED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED))) { reason = "COM 초기화 실패"; return false; }
    State st; st.opt = opt;
    WNDCLASSEXW wc{}; wc.cbSize = sizeof wc; wc.lpfnWndProc = wndProc; wc.hInstance = GetModuleHandleW(nullptr);
    wc.hCursor = LoadCursorW(nullptr, MAKEINTRESOURCEW(32512)); wc.hbrBackground = reinterpret_cast<HBRUSH>(GetStockObject(BLACK_BRUSH)); wc.lpszClassName = L"SuzuneShell";
    if (!RegisterClassExW(&wc)) { reason = "창 클래스 등록 실패"; return false; }
    st.hwnd = CreateWindowExW(0, wc.lpszClassName, L"Suzune", WS_OVERLAPPEDWINDOW, CW_USEDEFAULT, CW_USEDEFAULT, 1180, 800, nullptr, nullptr, wc.hInstance, &st);
    if (!st.hwnd) { reason = "창 만들기 실패"; return false; }
    {   // 아직 보이지 않는 창이라 깜빡임 없이 그 화면의 배율에 맞춘다
        RECT at{}; MONITORINFO m{}; m.cbSize = sizeof m;
        if (GetWindowRect(st.hwnd, &at) && GetMonitorInfoW(MonitorFromWindow(st.hwnd, MONITOR_DEFAULTTONEAREST), &m)) {
            const layout::Box b = layout::firstWindow(at.left, at.top, GetDpiForWindow(st.hwnd), {m.rcWork.left, m.rcWork.top, m.rcWork.right - m.rcWork.left, m.rcWork.bottom - m.rcWork.top});
            SetWindowPos(st.hwnd, nullptr, b.x, b.y, b.w, b.h, SWP_NOZORDER | SWP_NOACTIVATE);
        }
    }
    if (opt.created) opt.created(st.hwnd);
    SetTimer(st.hwnd, kTalkTimerId, kTalkPollMs, nullptr);  // 화면이 뜨기 전에는 tellPage 가 버린다
    // 음성 입력·호출 대기 단축키: 등록한 조합 또는 못 한 이유를 상태로 넘긴다(화면의 안내 줄과 단추 이름이 실제와 맞는다)
    registerKey(st.hwnd, kMicHotkeyId, opt.micHotkey, opt.mic, "음성 입력", voiceinput::micHotkeyNote);
    registerKey(st.hwnd, kListenHotkeyId, opt.listenHotkey, opt.listenKey, "호출 대기", voiceinput::listenHotkeyNote);
    if (opt.fm.link) {  // /fm: 앱 창을 알리고 단축키를 등록한다. 조합을 알 수 없거나 이미 쓰이면 이유만 남긴다(/fm 명령은 동작한다).
        State* s = &st;
        st.fm.attach(st.hwnd, opt.fm, {[s] { return s->ready; }, [s] { fitBounds(s); },
                                       [s] { if (s->ctl) s->ctl->MoveFocus(COREWEBVIEW2_MOVE_FOCUS_REASON_PROGRAMMATIC); },
                                       [s](const std::string& m) { tellPage(s, m); }, [s](bool on) { return clearPage(s, on); }});
        overlay::Hotkey key; std::string why;
        if (overlay::parseHotkey(opt.fmHotkey, key, why)) st.fm.registerHotkey(key.mods, key.vk, key.name);
        else { std::lock_guard<std::mutex> lk(opt.fm.link->m); opt.fm.link->note = "투명 모드 단축키 조합을 알 수 없어 등록하지 않았어: " + why + " /fm 명령은 그대로 동작해."; }
        // 앞으로 가져오기 단축키는 켜질 때 등록한다. 여기서는 조합만 해석한다.
        overlay::Hotkey focus; std::string focusWhy;
        if (overlay::parseHotkey(opt.fmFocusHotkey, focus, focusWhy)) st.fm.setFocusHotkey(focus.mods, focus.vk, focus.name);
        else st.fm.setFocusHotkeyProblem("앞으로 가져오기 단축키 조합을 알 수 없어 등록하지 않았어: " + focusWhy + " 투명 모드는 그대로 동작해.");
    }

    // 사용자 데이터 폴더: %LOCALAPPDATA%\Suzune\WebView2 (화면이 쓰는 값만. 앱은 대화를 저장하지 않는다)
    std::wstring udf;
    wchar_t buf[MAX_PATH]; DWORD n = GetEnvironmentVariableW(L"LOCALAPPDATA", buf, MAX_PATH);
    if (n > 0 && n < MAX_PATH) { std::filesystem::path p = std::filesystem::path(buf) / L"Suzune" / L"WebView2"; std::error_code ec; std::filesystem::create_directories(p, ec); udf = p.wstring(); }

    const std::string url = "http://127.0.0.1:" + std::to_string(opt.port) + "/";
    State* sp = &st;
    // 더빙 음성은 답을 보낸 몇 초 뒤에 재생을 시작하므로 자동 재생 제한을 끈다(이 창은 앱 화면만 연다).
    auto options = Microsoft::WRL::Make<CoreWebView2EnvironmentOptions>();
    if (options) options->put_AdditionalBrowserArguments(L"--autoplay-policy=no-user-gesture-required");
    HRESULT hr = CreateCoreWebView2EnvironmentWithOptions(nullptr, udf.empty() ? nullptr : udf.c_str(), options.Get(),
        Callback<ICoreWebView2CreateCoreWebView2EnvironmentCompletedHandler>([sp, url](HRESULT hr1, ICoreWebView2Environment* env) -> HRESULT {
            if (FAILED(hr1) || !env) { fail(sp, "WebView2 환경을 만들지 못했어"); return S_OK; }
            return env->CreateCoreWebView2Controller(sp->hwnd, Callback<ICoreWebView2CreateCoreWebView2ControllerCompletedHandler>(
                [sp, url](HRESULT hr2, ICoreWebView2Controller* ctl) -> HRESULT {
                    if (FAILED(hr2) || !ctl) { fail(sp, "WebView2 컨트롤러를 만들지 못했어"); return S_OK; }
                    sp->ctl = ctl; ctl->get_CoreWebView2(&sp->wv);
                    if (!sp->wv) { fail(sp, "WebView2 를 얻지 못했어"); return S_OK; }
                    ComPtr<ICoreWebView2Settings> set; sp->wv->get_Settings(&set);
                    if (set) { set->put_AreDevToolsEnabled(sp->opt.devtools ? TRUE : FALSE); set->put_IsStatusBarEnabled(FALSE); }
                    // 앱 주소 밖으로의 이동과 새 창을 막는다.
                    EventRegistrationToken t1, t2;
                    const unsigned port = sp->opt.port;
                    sp->wv->add_NavigationStarting(Callback<ICoreWebView2NavigationStartingEventHandler>([port](ICoreWebView2*, ICoreWebView2NavigationStartingEventArgs* a) -> HRESULT {
                        LPWSTR u = nullptr; a->get_Uri(&u);
                        if (!isAppUri(narrow(u), port)) a->put_Cancel(TRUE);
                        if (u) CoTaskMemFree(u);
                        return S_OK; }).Get(), &t1);
                    sp->wv->add_NewWindowRequested(Callback<ICoreWebView2NewWindowRequestedEventHandler>([](ICoreWebView2*, ICoreWebView2NewWindowRequestedEventArgs* a) -> HRESULT {
                        a->put_Handled(TRUE); return S_OK; }).Get(), &t2);
                    // 브라우저 쪽 프로세스가 죽으면 화면의 "원래 창" 단추가 없어지므로 투명 모드를 끈다.
                    EventRegistrationToken t3, t4;
                    sp->wv->add_ProcessFailed(Callback<ICoreWebView2ProcessFailedEventHandler>([sp](ICoreWebView2*, ICoreWebView2ProcessFailedEventArgs*) -> HRESULT {
                        if (sp->fm.on()) PostMessageW(sp->hwnd, fmwin::kAskMessage, static_cast<WPARAM>(fm::Ask::Off), 0);
                        return S_OK; }).Get(), &t3);
                    // 새로 고침한 화면에도 지금 상태를 알린다.
                    sp->wv->add_NavigationCompleted(Callback<ICoreWebView2NavigationCompletedEventHandler>([sp](ICoreWebView2*, ICoreWebView2NavigationCompletedEventArgs*) -> HRESULT {
                        sp->fm.announce(); return S_OK; }).Get(), &t4);
                    fitBounds(sp); sp->ctl->put_IsVisible(TRUE);
                    // 토큰은 주소가 아니라 문서가 만들어질 때 넣는 스크립트로 전달한다(명령줄·주소에 남지 않는다).
                    std::wstring script = isHexToken(sp->opt.token) ? L"window.__suzuneToken=\"" + widen(sp->opt.token) + L"\";" : L"";
                    return sp->wv->AddScriptToExecuteOnDocumentCreated(script.c_str(), Callback<ICoreWebView2AddScriptToExecuteOnDocumentCreatedCompletedHandler>(
                        [sp, url](HRESULT, LPCWSTR) -> HRESULT {
                            sp->ready = true; sp->wv->Navigate(widen(url).c_str()); sp->ctl->MoveFocus(COREWEBVIEW2_MOVE_FOCUS_REASON_PROGRAMMATIC); return S_OK; }).Get());
                }).Get());
        }).Get());
    if (FAILED(hr)) { DestroyWindow(st.hwnd); reason = "WebView2 환경 요청 실패"; return false; }

    ShowWindow(st.hwnd, SW_SHOWDEFAULT); UpdateWindow(st.hwnd);
    MSG msg; while (GetMessageW(&msg, nullptr, 0, 0) > 0) { TranslateMessage(&msg); DispatchMessageW(&msg); }
    if (st.ctl) st.ctl->Close();
    st.wv.Reset(); st.ctl.Reset();
    if (st.failed) { reason = st.reason; return false; }
    return true;
}

}  // namespace shell
