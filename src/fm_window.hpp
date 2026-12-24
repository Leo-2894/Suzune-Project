#pragma once
// /fm 투명 모드(Issue #48)의 창 쪽. 새 채팅 창을 만들지 않고 기존 앱 창을 반투명·테두리 없는 입력창으로 바꿨다가 되돌린다
// (같은 페이지라 대화·답 대기·토큰이 그대로 이어지고 새 주소나 토큰 전달이 없다). 2D 아바타는 픽셀 알파를 쓰는 별도 네이티브 창이다.
// 상태 전환과 배치 계산은 fm.hpp. 여기의 FmWindow 는 앱 창 스레드에서만 부른다. 다른 스레드는 request() 만 쓴다.
#include <windows.h>
#include <dwmapi.h>
#include <wincodec.h>
#include <wrl.h>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include "fm.hpp"
#include "zorder.hpp"

namespace fmwin {

constexpr BYTE kOpacity = 190;                     // 배경만 비치게 하지 못했을 때의 입력창 전체 불투명도(/255)
constexpr UINT kAskMessage = WM_APP + 20;          // wParam = fm::Ask. 결과 = fm::Outcome + 1
constexpr UINT kRaiseMessage = WM_APP + 21;        // 활성화 뒤 아바타·오버레이를 앞으로
constexpr UINT_PTR kTimerId = 20;                  // 켜져 있는 동안 배치·아바타 On/Off 를 맞춘다
constexpr UINT kTickMs = 200;
constexpr int kBusyAttempts = 50;                  // 서버 스레드가 Busy 를 다시 시도하는 횟수와 간격
constexpr DWORD kBusyWaitMs = 20;
constexpr int kHotkeyId = 20;
constexpr int kFocusHotkeyId = 21;                 // 앞으로 가져오기. 켜져 있는 동안에만 등록한다
constexpr const wchar_t* kAvatarClass = L"SuzuneFmAvatar";

// 서버 스레드와 창 스레드가 함께 보는 값.
struct Link {
    std::mutex m;
    std::mutex order;          // 서버 스레드의 전환 요청은 한 번에 하나만 창에 보낸다(창 스레드는 잡지 않는다)
    HWND window = nullptr;     // 앱 창이 있는 동안
    std::string hotkeyName;    // 등록에 성공한 단축키
    std::string note;          // 단축키를 등록하지 못한 이유(화면의 오류 줄)
    std::string focusName;     // 켜져 있는 동안 등록에 성공한 앞으로 가져오기 단축키
    std::string focusNote;     // 켜져 있는데 그 단축키를 등록하지 못한 이유
    std::string why;           // 마지막 전환 실패 이유
};
inline std::string note(Link& link) {
    std::lock_guard<std::mutex> lk(link.m);
    return link.note.empty() || link.focusNote.empty() ? link.note + link.focusNote : link.note + " · " + link.focusNote;
}

// 어느 스레드에서든: 앱 창에 전환을 맡기고 결과를 기다린다. 앱 창이 없으면(대체 실행) 안내만 한다.
inline fm::Reply request(Link& link, fm::Ask ask) {
    std::lock_guard<std::mutex> one(link.order);
    HWND window; { std::lock_guard<std::mutex> lk(link.m); window = link.window; }
    if (!window) return {fm::Outcome::AlreadyOff, fm::kUnsupported};
    DWORD_PTR result = 0;
    fm::Outcome outcome = fm::Outcome::Busy;
    // 창을 바꾸거나 다시 놓는 중이면(Busy) 아무 일도 일어나지 않았으므로 잠깐 뒤에 다시 보낸다(최대 약 1초).
    for (int attempt = 0; attempt < kBusyAttempts && outcome == fm::Outcome::Busy; ++attempt) {
        if (attempt) Sleep(kBusyWaitMs);
        if (!SendMessageTimeoutW(window, kAskMessage, static_cast<WPARAM>(ask), 0, SMTO_NORMAL, 5000, &result) || result == 0)
            return {fm::Outcome::Failed, "앱 창이 응답하지 않아. 잠시 뒤 다시 해."};
        outcome = static_cast<fm::Outcome>(result - 1);
    }
    std::lock_guard<std::mutex> lk(link.m);
    return {outcome, fm::replyText(outcome, link.hotkeyName, link.why, link.focusName, link.focusNote)};
}

// 앱(main)이 채우는 것.
struct Host {
    std::shared_ptr<Link> link;
    std::function<bool()> overlayShown;
    std::function<void(bool)> showOverlay;
    std::function<HWND()> overlayWindow;
    std::function<void(bool)> overlayTopmost;  // /fm 중에는 false
    std::function<void()> raiseOverlay;        // 열려 있으면 앞으로
    std::function<bool()> avatarOn;
    std::shared_ptr<const std::string> avatarPng;  // 검사를 통과한 그림(없으면 빈 값)
    std::function<POINT()> cursor;                 // 시험용: 비어 있으면 GetCursorPos(아바타와 입력창 끌기)
    std::string dockSize;                          // 저장한 입력창 크기(fm::readSize). 없으면 기본 크기
    std::function<bool(const std::string&)> saveDockSize;  // 끌어 바꾼 크기를 저장한다. 비어 있으면 앱을 켠 동안만 기억한다
};

// PNG 의 픽셀 알파를 그대로 띄우는 창. 완전히 투명한 곳의 클릭은 Windows 가 뒤 창으로 보낸다. 포커스를 받지 않고 작업 표시줄에 없다.
// 보이는 부분을 왼쪽 단추로 끌면 주 모니터 작업 영역 안에서 따라 움직인다.
class AvatarWindow {
public:
    AvatarWindow() = default;
    AvatarWindow(const AvatarWindow&) = delete;
    AvatarWindow& operator=(const AvatarWindow&) = delete;
    ~AvatarWindow() { destroy(); }
    HWND window() const { return hwnd_; }
    std::function<POINT()> cursor;                // 비어 있으면 GetCursorPos
    std::function<void(const fm::Box&)> moved;    // 끌어서 자리가 바뀔 때마다
    // 그림 크기. 해석할 수 없으면 false(아바타 없이 /fm 은 동작한다).
    static bool imageSize(const std::string& png, int& w, int& h) {
        Microsoft::WRL::ComPtr<IWICBitmapSource> source;
        UINT uw = 0, uh = 0;
        if (!decode(png, source) || FAILED(source->GetSize(&uw, &uh)) || !uw || !uh) return false;
        w = static_cast<int>(uw); h = static_cast<int>(uh); return true;
    }
    bool show(const std::string& png, const fm::Box& box) {
        const int w = box.right - box.left, h = box.bottom - box.top;
        const bool created = !hwnd_;
        if (RECT now{}; !created && GetWindowRect(hwnd_, &now) && now.right - now.left == w && now.bottom - now.top == h)  // 자리만 바뀌었으면 그림을 다시 풀지 않는다
            return SetWindowPos(hwnd_, nullptr, box.left, box.top, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE) != FALSE;
        if (created) {
            const HINSTANCE instance = GetModuleHandleW(nullptr);
            WNDCLASSEXW wc{}; wc.cbSize = sizeof wc; wc.lpfnWndProc = proc; wc.hInstance = instance; wc.lpszClassName = kAvatarClass;
            wc.hCursor = LoadCursorW(nullptr, MAKEINTRESOURCEW(32512));
            RegisterClassExW(&wc);  // 이미 있으면 실패해도 된다
            hwnd_ = CreateWindowExW(WS_EX_LAYERED | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE, kAvatarClass, L"Suzune 아바타", WS_POPUP,
                                    box.left, box.top, w, h, nullptr, nullptr, instance, nullptr);
            if (!hwnd_) return false;
            SetWindowLongPtrW(hwnd_, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(this));
        }
        if (!paint(png, box.left, box.top, w, h)) { destroy(); return false; }
        if (created) { ShowWindow(hwnd_, SW_SHOWNOACTIVATE); zorder::bringForward(hwnd_); }  // 새로 띄울 때만 앞으로. 다시 그릴 때는 순서를 그대로 둔다
        return true;
    }
    void destroy() { if (hwnd_) { DestroyWindow(hwnd_); hwnd_ = nullptr; } }

private:
    POINT point() const { if (cursor) return cursor(); POINT p{}; GetCursorPos(&p); return p; }
    void release() { if (dragging_) { dragging_ = false; ReleaseCapture(); } }
    void follow() {  // 잡은 곳이 커서를 따라간다
        RECT now{}, area{};
        if (!GetWindowRect(hwnd_, &now) || !SystemParametersInfoW(SPI_GETWORKAREA, 0, &area, 0)) return;
        const POINT c = point();
        const int left = c.x - grab_.x, top = c.y - grab_.y;
        const fm::Box box = fm::keepInside({left, top, left + (now.right - now.left), top + (now.bottom - now.top)}, {area.left, area.top, area.right, area.bottom});
        if (box.left == now.left && box.top == now.top) return;  // 누르기만 한 것은 옮긴 것이 아니다
        SetWindowPos(hwnd_, nullptr, box.left, box.top, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
        if (moved) moved(box);
    }
    static LRESULT CALLBACK proc(HWND h, UINT m, WPARAM w, LPARAM l) {
        if (auto* self = reinterpret_cast<AvatarWindow*>(GetWindowLongPtrW(h, GWLP_USERDATA))) {
            switch (m) {
                case WM_LBUTTONDOWN: {
                    RECT r{}; GetWindowRect(h, &r);
                    const POINT c = self->point();
                    self->grab_ = {c.x - r.left, c.y - r.top}; self->dragging_ = true;
                    SetCapture(h);
                    zorder::bringForward(h);  // 끄는 동안 보이게(포커스는 옮기지 않는다)
                    return 0;
                }
                case WM_MOUSEMOVE: if (self->dragging_) { if (w & MK_LBUTTON) self->follow(); else self->release(); } return 0;  // 단추를 놓친 경우
                case WM_LBUTTONUP: self->release(); return 0;
                case WM_CAPTURECHANGED: self->dragging_ = false; return 0;
            }
        }
        if (m == WM_MOUSEACTIVATE) return MA_NOACTIVATE;
        if (m == WM_CLOSE) return 0;  // 아바타만 따로 닫지 않는다(/2dOff 로 끈다)
        return DefWindowProcW(h, m, w, l);
    }
    // 첫 장을 알파를 곱한 BGRA 로. 파일 검사(avatar.hpp)를 통과해도 압축 데이터가 깨졌으면 여기나 CopyPixels 에서 실패한다.
    static bool decode(const std::string& png, Microsoft::WRL::ComPtr<IWICBitmapSource>& out) {
        using Microsoft::WRL::ComPtr;
        ComPtr<IWICImagingFactory> factory; ComPtr<IWICStream> stream; ComPtr<IWICBitmapDecoder> decoder; ComPtr<IWICBitmapFrameDecode> frame; ComPtr<IWICFormatConverter> converter;
        if (png.empty() || FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&factory))) ||
            FAILED(factory->CreateStream(&stream)) ||
            FAILED(stream->InitializeFromMemory(reinterpret_cast<BYTE*>(const_cast<char*>(png.data())), static_cast<DWORD>(png.size()))) ||
            FAILED(factory->CreateDecoderFromStream(stream.Get(), nullptr, WICDecodeMetadataCacheOnDemand, &decoder)) || FAILED(decoder->GetFrame(0, &frame)) ||
            FAILED(factory->CreateFormatConverter(&converter)) ||
            FAILED(converter->Initialize(frame.Get(), GUID_WICPixelFormat32bppPBGRA, WICBitmapDitherTypeNone, nullptr, 0, WICBitmapPaletteTypeCustom))) return false;
        // 변환기는 원본 스트림(png 의 메모리)을 읽는다. 부른 쪽은 png 가 살아 있는 동안에만 out 을 쓴다.
        return SUCCEEDED(converter.As(&out));
    }
    bool paint(const std::string& png, int x, int y, int w, int h) {
        using Microsoft::WRL::ComPtr;
        ComPtr<IWICBitmapSource> source; ComPtr<IWICImagingFactory> factory; ComPtr<IWICBitmapScaler> scaler;
        if (w <= 0 || h <= 0 || !decode(png, source) ||
            FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&factory))) ||
            FAILED(factory->CreateBitmapScaler(&scaler)) ||
            FAILED(scaler->Initialize(source.Get(), static_cast<UINT>(w), static_cast<UINT>(h), WICBitmapInterpolationModeFant))) return false;
        HDC screen = GetDC(nullptr), memory = CreateCompatibleDC(screen);
        BITMAPINFO info{}; info.bmiHeader.biSize = sizeof info.bmiHeader; info.bmiHeader.biWidth = w; info.bmiHeader.biHeight = -h;
        info.bmiHeader.biPlanes = 1; info.bmiHeader.biBitCount = 32; info.bmiHeader.biCompression = BI_RGB;
        void* bits = nullptr; HBITMAP bitmap = CreateDIBSection(screen, &info, DIB_RGB_COLORS, &bits, nullptr, 0);
        bool ok = false;
        // Windows 의 PNG 해석기는 압축 데이터가 깨져도 성공을 돌려주고 모두 투명한 그림을 준다(실측). 보이는 점이 하나도 없으면 그리지 못한 것으로 본다.
        // shortcut: 일부만 깨진 파일은 읽힌 만큼 보인다. 필요해지면 PNG CRC 검사를 avatar.hpp 에 더한다.
        auto visible = [&] { const BYTE* p = static_cast<const BYTE*>(bits); for (size_t i = 3, n = static_cast<size_t>(w) * h * 4; i < n; i += 4) if (p[i]) return true; return false; };
        if (memory && bitmap && SUCCEEDED(scaler->CopyPixels(nullptr, static_cast<UINT>(w) * 4, static_cast<UINT>(w) * 4 * static_cast<UINT>(h), static_cast<BYTE*>(bits))) && visible()) {
            const HGDIOBJ old = SelectObject(memory, bitmap);
            POINT to{x, y}, from{0, 0}; SIZE size{w, h}; BLENDFUNCTION blend{AC_SRC_OVER, 0, 255, AC_SRC_ALPHA};
            ok = UpdateLayeredWindow(hwnd_, screen, &to, &size, memory, &from, 0, &blend, ULW_ALPHA) != FALSE;
            SelectObject(memory, old);
        }
        if (bitmap) DeleteObject(bitmap);
        if (memory) DeleteDC(memory);
        ReleaseDC(nullptr, screen);
        return ok;
    }
    HWND hwnd_ = nullptr;
    bool dragging_ = false;
    POINT grab_{};  // 창 왼쪽 위에서 잡은 곳까지
};

class FmWindow {
public:
    struct View {  // 화면(WebView2) 쪽 일
        std::function<bool()> ready;
        std::function<void()> fit, focus;
        std::function<void(const std::string&)> tell;  // 페이지에 보내는 알림
        std::function<bool(bool)> clear;               // 화면의 바탕을 비우거나(true) 되돌린다. 비우지 못하면 false. 없으면 비울 수 없는 것으로 본다
    };
    void attach(HWND main, Host host, View view) {
        main_ = main; host_ = std::move(host); view_ = std::move(view);
        avatar_.cursor = host_.cursor;
        size_ = fm::readSize(host_.dockSize);
        avatar_.moved = [this](const fm::Box& b) { spot_ = {true, b.left, b.bottom, b.right - b.left, b.bottom - b.top, GetDpiForWindow(main_)}; };
        if (host_.link) { std::lock_guard<std::mutex> lk(host_.link->m); host_.link->window = main_; }
    }
    // 단축키 등록. 실패하면 이유를 남기고 계속한다(/fm 명령은 동작한다). name 은 해석된 조합 이름, 해석 실패는 호출한 쪽이 note 로 남긴다.
    void registerHotkey(unsigned mods, unsigned vk, const std::string& name) {
        registered_ = RegisterHotKey(main_, kHotkeyId, mods | MOD_NOREPEAT, vk) != FALSE;
        const DWORD error = registered_ ? 0 : GetLastError();
        std::lock_guard<std::mutex> lk(host_.link->m);
        if (registered_) host_.link->hotkeyName = name; else host_.link->note = fm::hotkeyNote(name, error);
    }
    // 앞으로 가져오기 단축키의 조합. 등록은 켜질 때 하고 끌 때 해제한다. 조합을 알 수 없으면 이유만 받는다.
    void setFocusHotkey(unsigned mods, unsigned vk, const std::string& name) { focusMods_ = mods; focusVk_ = vk; focusName_ = name; focusProblem_.clear(); }
    void setFocusHotkeyProblem(const std::string& why) { focusVk_ = 0; focusProblem_ = why; }
    // 화면에 지금 상태를 알린다(전환 때, 새로 고침 뒤).
    void announce() {
        if (!main_) return;
        view_.tell(mode_.on() ? "fm:on" : "fm:off");
        if (mode_.on() && clear_) view_.tell("fm:clear");  // 배경은 창이 그린다. 화면은 글자와 단추만 그린다
        if (!mode_.on() || !host_.link) return;
        std::string name, note; { std::lock_guard<std::mutex> lk(host_.link->m); name = host_.link->focusName; note = host_.link->focusNote; }
        if (!name.empty()) view_.tell("fm:key:" + name);
        if (!note.empty()) view_.tell("fm:key-error:" + note);
    }
    void detach() {  // 앱 창이 사라지기 전에
        if (!main_) return;
        stopSizing();
        unregisterFocusHotkey();
        if (registered_) { UnregisterHotKey(main_, kHotkeyId); registered_ = false; }
        KillTimer(main_, kTimerId);
        avatar_.destroy();
        if (changed_ && host_.overlayTopmost) host_.overlayTopmost(true);
        // 창이 없어지면(종료, 브라우저 대체) 단축키 안내도 지운다: "/fm 은 동작해"가 더는 맞지 않는다.
        if (host_.link) { std::lock_guard<std::mutex> lk(host_.link->m); host_.link->window = nullptr; host_.link->hotkeyName.clear(); host_.link->note.clear(); }
        main_ = nullptr;
    }
    bool on() const { return mode_.on(); }
    bool changed() const { return changed_; }  // 창 모양이 투명 모드로 바뀌어 있다(바꾸는 중 포함)

    // 화면(WebView2)이 덮지 않고 비워 두는 왼쪽·위쪽 띠의 두께(px). 여기를 끌어 크기를 바꾼다. 투명 모드가 아니면 0
    int grip() const { return changed_ ? scale(fm::kGripDip, GetDpiForWindow(main_)) : 0; }
    // 앱 창의 WM_ERASEBKGND: 비치는 배경을 그린다. 그렸으면 true(부른 쪽은 1 을 돌려준다). 화면(WebView2)의 빈 곳에도 이것이 보인다.
    bool erase(UINT m, WPARAM w) const {
        if (m != WM_ERASEBKGND || !clear_) return false;
        RECT r{}; GetClientRect(main_, &r);
        if (r.right <= 0 || r.bottom <= 0) return true;
        const std::vector<std::uint32_t> pixels = fm::panel(r.right, r.bottom, GetDpiForWindow(main_));
        BITMAPINFO info{}; info.bmiHeader = {sizeof(BITMAPINFOHEADER), r.right, -r.bottom, 1, 32, BI_RGB, 0, 0, 0, 0, 0};
        void* bits = nullptr;
        const HDC memory = CreateCompatibleDC(nullptr);
        const HBITMAP bitmap = CreateDIBSection(nullptr, &info, DIB_RGB_COLORS, &bits, nullptr, 0);
        const bool drawn = memory && bitmap && bits;
        if (drawn) {
            memcpy(bits, pixels.data(), pixels.size() * sizeof pixels[0]);
            const HGDIOBJ old = SelectObject(memory, bitmap);
            BitBlt(reinterpret_cast<HDC>(w), 0, 0, r.right, r.bottom, memory, 0, 0, SRCCOPY);  // 알파도 그대로 옮긴다
            SelectObject(memory, old);
        }
        if (bitmap) DeleteObject(bitmap);
        if (memory) DeleteDC(memory);
        return drawn;
    }
    // 앱 창의 메시지 가운데 띠를 끄는 것. 처리했으면 true(부른 쪽은 WM_SETCURSOR 면 TRUE, 아니면 0 을 돌려준다).
    // 끄는 동안에도 0.2초마다의 재배치가 같은 size_ 로 놓으므로 크기를 되돌리지 않는다.
    bool sizing(UINT m, WPARAM w, LPARAM l) {
        if (!mode_.on()) return false;
        switch (m) {
            case WM_SETCURSOR: {
                if (reinterpret_cast<HWND>(w) != main_ || LOWORD(l) != HTCLIENT) return false;
                const fm::Edge e = edge();
                if (!e.left && !e.top) return false;
                SetCursor(LoadCursorW(nullptr, e.left && e.top ? MAKEINTRESOURCEW(32642) : e.left ? MAKEINTRESOURCEW(32644) : MAKEINTRESOURCEW(32645)));  // IDC_SIZENWSE, WE, NS
                return true;
            }
            case WM_LBUTTONDOWN: {
                const fm::Edge e = edge();
                if (!e.left && !e.top) return false;
                const POINT c = point();
                drag_ = {e, c.x, c.y, shownSize(), size_}; sizing_ = true;
                SetCapture(main_);
                return true;
            }
            case WM_MOUSEMOVE: {
                if (!sizing_) return false;
                if (!(w & MK_LBUTTON)) { stopSizing(); return true; }  // 단추를 놓친 경우
                const POINT c = point();
                size_ = fm::dragged(drag_, c.x, c.y, GetDpiForWindow(main_));
                place();
                return true;
            }
            case WM_LBUTTONUP: if (!sizing_) return false; stopSizing(); return true;
            case WM_CAPTURECHANGED: if (!sizing_) return false; stopSizing(); return true;
        }
        return false;
    }

    fm::Outcome ask(fm::Ask a) {
        if (!main_) return fm::Outcome::Failed;
        std::string why;
        fm::Ops ops;
        ops.enterWindow = [this](std::string& w) { return enterWindow(w); };
        ops.leaveWindow = [this] { leaveWindow(); };
        ops.overlayShown = [this] { return host_.overlayShown && host_.overlayShown(); };
        ops.showOverlay = [this](bool v) { if (host_.showOverlay) host_.showOverlay(v); };
        ops.changed = [this](bool v) {
            if (v) { SetTimer(main_, kTimerId, kTickMs, nullptr); placeNow(); registerFocusHotkey(); view_.focus(); }  // 이미 겹침 방지 안이다
            announce();
        };
        const fm::Outcome outcome = mode_.apply(a, ops, why);
        if (outcome == fm::Outcome::Busy) return outcome;  // 진행 중인 전환의 상태를 건드리지 않는다
        if (host_.link) { std::lock_guard<std::mutex> lk(host_.link->m); host_.link->why = why; }
        if (outcome == fm::Outcome::Failed) view_.tell("fm:error:" + fm::replyText(outcome, std::string(), why));  // 단축키로 켜다 실패해도 이유가 보인다
        return outcome;
    }

    // 작업 영역·DPI·오버레이 높이·아바타 On/Off 가 바뀌면 다시 놓는다. 켜져 있을 때만이고, 놓는 동안의 전환 요청은 Busy 다.
    void place() { mode_.arrange([this] { placeNow(); }); }
    // 입력창이 활성화됐을 때(누름, 작업 표시줄): 나머지 두 창도 앞으로.
    void raiseCompanions() { mode_.arrange([this] { raiseCompanionsNow(); }); }
    // 앞으로 가져오기 단축키: 세 창을 앞으로 가져오고 입력칸에 커서를 둔다.
    void front() {
        mode_.arrange([this] {
            if (IsIconic(main_)) ShowWindow(main_, SW_RESTORE);
            // 앞 창이 된 뒤에야 입력창의 순서를 올릴 수 있다(단축키를 받은 직후라 허용된다).
            const bool focused = SetForegroundWindow(main_) != FALSE;
            zorder::bringForward(main_);
            raiseCompanionsNow();
            view_.focus();
            view_.tell("fm:focus");
            if (!focused) view_.tell("fm:key-error:창은 앞으로 가져왔지만 입력 커서를 옮기지 못했어. 입력창을 눌러 줘.");
        });
    }

private:
    POINT point() const { if (host_.cursor) return host_.cursor(); POINT p{}; GetCursorPos(&p); return p; }
    fm::Edge edge() const {
        RECT r{}; GetWindowRect(main_, &r);
        const POINT c = point(); const UINT dpi = GetDpiForWindow(main_);
        return fm::edgeAt(c.x - r.left, c.y - r.top, scale(fm::kGripDip, dpi), scale(fm::kCornerDip, dpi));
    }
    fm::Size shownSize() const { RECT r{}; GetWindowRect(main_, &r); const UINT dpi = GetDpiForWindow(main_); return {fm::toDip(r.right - r.left, dpi), fm::toDip(r.bottom - r.top, dpi)}; }
    void stopSizing() {  // 놓음, 놓침, 끄는 중에 투명 모드가 꺼짐. 창 모양을 되돌리기 전에 부른다
        if (!sizing_) return;
        sizing_ = false;
        if (GetCapture() == main_) ReleaseCapture();
        size_ = fm::settled(drag_, size_, shownSize());
        if (!(size_ == drag_.saved) && host_.saveDockSize && !host_.saveDockSize(fm::writeSize(size_))) view_.tell("fm:error:창 크기를 저장하지 못했어. 앱을 다시 켜면 전의 크기로 돌아가.");
    }
    void registerFocusHotkey() {
        std::string name, note = focusProblem_;
        if (focusVk_) {
            focusRegistered_ = RegisterHotKey(main_, kFocusHotkeyId, focusMods_ | MOD_NOREPEAT, focusVk_) != FALSE;
            if (focusRegistered_) name = focusName_; else note = fm::focusHotkeyNote(focusName_, GetLastError());
        }
        if (host_.link) { std::lock_guard<std::mutex> lk(host_.link->m); host_.link->focusName = name; host_.link->focusNote = note; }
    }
    void unregisterFocusHotkey() {
        if (focusRegistered_) { UnregisterHotKey(main_, kFocusHotkeyId); focusRegistered_ = false; }
        if (host_.link) { std::lock_guard<std::mutex> lk(host_.link->m); host_.link->focusName.clear(); host_.link->focusNote.clear(); }
    }
    void raiseCompanionsNow() {
        if (host_.raiseOverlay) host_.raiseOverlay();
        if (avatar_.window()) zorder::bringForward(avatar_.window());  // 겹쳐 놓았으면 아바타가 위
    }
    void placeNow() {
        if (!main_ || IsIconic(main_)) return;
        RECT area{}; if (!SystemParametersInfoW(SPI_GETWORKAREA, 0, &area, 0)) return;
        const UINT dpi = GetDpiForWindow(main_);
        const HWND overlay = host_.overlayWindow ? host_.overlayWindow() : nullptr;
        RECT o{};
        if (overlay && IsWindowVisible(overlay) && GetWindowRect(overlay, &o) && o.bottom - o.top > scale(40, dpi)) overlayHeight_ = o.bottom - o.top;
        const int reserve = overlayHeight_ ? overlayHeight_ : scale(300, dpi);  // 닫혀 있어도 자리를 남긴다(다시 열 때 겹치지 않게)
        const fm::Layout next = fm::arrange({area.left, area.top, area.right, area.bottom}, dpi, imageW_, imageH_, reserve, host_.avatarOn && host_.avatarOn(), size_, spot_);  // 아바타는 끌어 옮겼으면 그 자리·크기
        auto boxOf = [](HWND h) { RECT r{}; GetWindowRect(h, &r); return fm::Box{r.left, r.top, r.right, r.bottom}; };
        if (!(boxOf(main_) == next.dock)) move(next.dock, SWP_NOACTIVATE);
        if (!next.avatarShown) { avatar_.destroy(); return; }
        if ((!avatar_.window() || !(boxOf(avatar_.window()) == next.avatar)) && !avatar_.show(*host_.avatarPng, next.avatar))
            imageW_ = imageH_ = 0;  // 그릴 수 없는 그림: 다음에 켤 때까지 아바타 없이
    }

    static int scale(int dip, UINT dpi) { return MulDiv(dip, static_cast<int>(dpi ? dpi : 96), 96); }
    BOOL move(const fm::Box& b, UINT flags) {
        if (!SetWindowPos(main_, nullptr, b.left, b.top, b.right - b.left, b.bottom - b.top, flags | SWP_NOZORDER)) return FALSE;
        if (clear_) {
            // 둥근 창 영역: 모서리 밖을 누르면 뒤 창이 눌리고, Chromium 과 pcwin::opaque 가 이 창을 '덮는 창'으로 세지 않는다(네모가 아닌 영역).
            // 그린 모서리의 부드러운 점이 잘리지 않게 조금 작은 반지름을 쓴다
            const int d = scale(fm::kRadiusDip, GetDpiForWindow(main_)) * 3 / 2;
            const HRGN round = CreateRoundRectRgn(0, 0, b.right - b.left + 1, b.bottom - b.top + 1, d, d);
            if (round && !SetWindowRgn(main_, round, TRUE)) DeleteObject(round);  // 성공하면 창이 가진다
            InvalidateRect(main_, nullptr, TRUE);  // 크기가 바뀌면 테두리를 모두 다시 그린다
        }
        return TRUE;
    }
    // 창의 픽셀 알파를 화면에 그대로 쓰게 한다(빈 영역의 blur behind: 흐리게 하는 효과는 없다). WS_EX_LAYERED 와 달리 완전히 비친 곳도 눌림을 받는다
    bool seeThrough(bool on) {
        if (on && (!view_.clear || !view_.clear(true))) return false;
        const HRGN none = on ? CreateRectRgn(0, 0, -1, -1) : nullptr;
        DWM_BLURBEHIND b{}; b.dwFlags = DWM_BB_ENABLE | (on ? DWM_BB_BLURREGION : 0); b.fEnable = on; b.hRgnBlur = none;
        const bool done = SUCCEEDED(DwmEnableBlurBehindWindow(main_, &b));
        if (none) DeleteObject(none);
        if (on && done) return true;
        view_.clear(false);
        return false;
    }
    static bool setLong(HWND h, int index, LONG_PTR value) { SetLastError(0); return SetWindowLongPtrW(h, index, value) != 0 || GetLastError() == 0; }

    bool enterWindow(std::string& why) {
        if (!view_.ready()) { why = "화면이 아직 준비되지 않았어."; return false; }
        placement_ = {}; placement_.length = sizeof placement_;
        if (!GetWindowPlacement(main_, &placement_)) { why = "지금 창의 위치를 읽지 못했어."; return false; }
        if (IsIconic(main_) || IsZoomed(main_)) ShowWindow(main_, SW_SHOWNORMAL);
        style_ = GetWindowLongPtrW(main_, GWL_STYLE); exStyle_ = GetWindowLongPtrW(main_, GWL_EXSTYLE);
        changed_ = true;  // 여기부터는 leaveWindow 가 되돌린다
        if (host_.overlayTopmost) host_.overlayTopmost(false);
        clear_ = seeThrough(true);  // 안 되면 전처럼 창 전체를 반투명하게 한다
        if (!setLong(main_, GWL_STYLE, static_cast<LONG_PTR>(WS_POPUP | WS_VISIBLE | WS_SYSMENU | (clear_ ? 0 : WS_CLIPCHILDREN))) ||  // 비칠 때는 화면(자식 창) 뒤에도 배경을 그린다
            (!clear_ && (!setLong(main_, GWL_EXSTYLE, exStyle_ | WS_EX_LAYERED) || !SetLayeredWindowAttributes(main_, 0, kOpacity, LWA_ALPHA)))) { why = "창을 반투명하게 바꾸지 못했어(오류 " + std::to_string(GetLastError()) + ")."; return false; }
        // 주 모니터로 옮겨 DPI 를 맞춘 뒤 place() 가 다시 계산한다.
        RECT area{}; SystemParametersInfoW(SPI_GETWORKAREA, 0, &area, 0);
        const fm::Layout first = fm::layout({area.left, area.top, area.right, area.bottom}, GetDpiForWindow(main_), 0, 0, scale(300, GetDpiForWindow(main_)), true, size_);
        if (!move(first.dock, SWP_FRAMECHANGED | SWP_SHOWWINDOW)) { why = "창을 옮기지 못했어(오류 " + std::to_string(GetLastError()) + ")."; return false; }
        view_.fit();
        SetForegroundWindow(main_);  // 앞 창이 된 뒤에야 순서를 올릴 수 있다
        zorder::bringForward(main_);
        if (!host_.avatarPng || !AvatarWindow::imageSize(*host_.avatarPng, imageW_, imageH_)) imageW_ = imageH_ = 0;
        return true;
    }
    void leaveWindow() {
        if (!changed_) return;
        stopSizing();
        unregisterFocusHotkey();
        KillTimer(main_, kTimerId);
        avatar_.destroy();
        if (clear_) { clear_ = false; seeThrough(false); SetWindowRgn(main_, nullptr, FALSE); InvalidateRect(main_, nullptr, TRUE); }
        SetWindowLongPtrW(main_, GWL_EXSTYLE, exStyle_);
        SetWindowLongPtrW(main_, GWL_STYLE, style_);
        changed_ = false;
        SetWindowPos(main_, nullptr, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_FRAMECHANGED);
        // 최소화한 채로 켰어도 돌아올 때는 보이게 한다.
        if (placement_.showCmd == SW_SHOWMINIMIZED || placement_.showCmd == SW_SHOWMINNOACTIVE || placement_.showCmd == SW_MINIMIZE)
            placement_.showCmd = (placement_.flags & WPF_RESTORETOMAXIMIZED) ? SW_SHOWMAXIMIZED : SW_SHOWNORMAL;
        SetWindowPlacement(main_, &placement_);
        ShowWindow(main_, static_cast<int>(placement_.showCmd));
        view_.fit();
        SetForegroundWindow(main_);  // 끄면 원래 창이 앞에 온다
        zorder::bringForward(main_);
        if (host_.overlayTopmost) host_.overlayTopmost(true);  // 창 순서를 바꾼 뒤에 오버레이를 항상 위로 되돌린다
        view_.focus();
    }

    HWND main_ = nullptr; Host host_; View view_; fm::Mode mode_; AvatarWindow avatar_;
    bool registered_ = false, changed_ = false, clear_ = false;  // clear_: 배경만 비치는 모양(아니면 창 전체가 반투명)
    LONG_PTR style_ = 0, exStyle_ = 0; WINDOWPLACEMENT placement_{};
    int imageW_ = 0, imageH_ = 0, overlayHeight_ = 0;
    fm::Size size_ = fm::kDockDefault; fm::Drag drag_; bool sizing_ = false;  // 원하는 입력창 크기(DIP)와 끄는 중의 값
    fm::Spot spot_;  // 끌어 옮긴 아바타 자리. 앱을 실행하는 동안만(파일에 저장하지 않는다)
    unsigned focusMods_ = 0, focusVk_ = 0; std::string focusName_, focusProblem_; bool focusRegistered_ = false;
};

}  // namespace fmwin
