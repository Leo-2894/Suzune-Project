#pragma once
// /fm 투명 모드(Issue #48)의 창 쪽. 새 채팅 창을 만들지 않고 기존 앱 창을 항상 위·반투명·테두리 없는 입력창으로 바꿨다가 되돌린다
// (같은 페이지라 대화·답 대기·토큰이 그대로 이어지고 새 주소나 토큰 전달이 없다). 2D 아바타는 픽셀 알파를 쓰는 별도 네이티브 창이다.
// 상태 전환과 배치 계산은 fm.hpp. 여기의 FmWindow 는 앱 창 스레드에서만 부른다. 다른 스레드는 request() 만 쓴다.
#include <windows.h>
#include <wincodec.h>
#include <wrl.h>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include "fm.hpp"

namespace fmwin {

constexpr BYTE kOpacity = 190;                     // 입력창 전체 불투명도(/255)
constexpr UINT kAskMessage = WM_APP + 20;          // wParam = fm::Ask. 결과 = fm::Outcome + 1
constexpr UINT_PTR kTimerId = 20;                  // 켜져 있는 동안 배치·아바타 On/Off 를 맞춘다
constexpr UINT kTickMs = 200;
constexpr int kBusyAttempts = 50;                  // 서버 스레드가 Busy 를 다시 시도하는 횟수와 간격
constexpr DWORD kBusyWaitMs = 20;
constexpr int kHotkeyId = 20;
constexpr const wchar_t* kAvatarClass = L"SuzuneFmAvatar";

// 서버 스레드와 창 스레드가 함께 보는 값.
struct Link {
    std::mutex m;
    std::mutex order;          // 서버 스레드의 전환 요청은 한 번에 하나만 창에 보낸다(창 스레드는 잡지 않는다)
    HWND window = nullptr;     // 앱 창이 있는 동안
    std::string hotkeyName;    // 등록에 성공한 단축키
    std::string note;          // 단축키를 등록하지 못한 이유(화면의 오류 줄)
    std::string why;           // 마지막 전환 실패 이유
};
inline std::string note(Link& link) { std::lock_guard<std::mutex> lk(link.m); return link.note; }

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
    return {outcome, fm::replyText(outcome, link.hotkeyName, link.why)};
}

// 앱(main)이 채우는 것.
struct Host {
    std::shared_ptr<Link> link;
    std::function<bool()> overlayShown;
    std::function<void(bool)> showOverlay;
    std::function<HWND()> overlayWindow;
    std::function<bool()> avatarOn;
    std::shared_ptr<const std::string> avatarPng;  // 검사를 통과한 그림(없으면 빈 값)
};

// PNG 의 픽셀 알파를 그대로 띄우는 창. 완전히 투명한 곳의 클릭은 Windows 가 뒤 창으로 보낸다. 포커스를 받지 않고 작업 표시줄에 없다.
class AvatarWindow {
public:
    AvatarWindow() = default;
    AvatarWindow(const AvatarWindow&) = delete;
    AvatarWindow& operator=(const AvatarWindow&) = delete;
    ~AvatarWindow() { destroy(); }
    HWND window() const { return hwnd_; }
    // 그림 크기. 해석할 수 없으면 false(아바타 없이 /fm 은 동작한다).
    static bool imageSize(const std::string& png, int& w, int& h) {
        Microsoft::WRL::ComPtr<IWICBitmapSource> source;
        UINT uw = 0, uh = 0;
        if (!decode(png, source) || FAILED(source->GetSize(&uw, &uh)) || !uw || !uh) return false;
        w = static_cast<int>(uw); h = static_cast<int>(uh); return true;
    }
    bool show(const std::string& png, const fm::Box& box) {
        const int w = box.right - box.left, h = box.bottom - box.top;
        if (!hwnd_) {
            const HINSTANCE instance = GetModuleHandleW(nullptr);
            WNDCLASSEXW wc{}; wc.cbSize = sizeof wc; wc.lpfnWndProc = proc; wc.hInstance = instance; wc.lpszClassName = kAvatarClass;
            wc.hCursor = LoadCursorW(nullptr, MAKEINTRESOURCEW(32512));
            RegisterClassExW(&wc);  // 이미 있으면 실패해도 된다
            hwnd_ = CreateWindowExW(WS_EX_TOPMOST | WS_EX_LAYERED | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE, kAvatarClass, L"스즈네 아바타", WS_POPUP,
                                    box.left, box.top, w, h, nullptr, nullptr, instance, nullptr);
            if (!hwnd_) return false;
        }
        if (!paint(png, box.left, box.top, w, h)) { destroy(); return false; }
        SetWindowPos(hwnd_, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_SHOWWINDOW);
        return true;
    }
    void destroy() { if (hwnd_) { DestroyWindow(hwnd_); hwnd_ = nullptr; } }

private:
    static LRESULT CALLBACK proc(HWND h, UINT m, WPARAM w, LPARAM l) {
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
};

class FmWindow {
public:
    struct View {  // 화면(WebView2) 쪽 일
        std::function<bool()> ready;
        std::function<void()> fit, focus;
        std::function<void(const std::string&)> tell;  // 페이지에 보내는 알림
    };
    void attach(HWND main, Host host, View view) {
        main_ = main; host_ = std::move(host); view_ = std::move(view);
        if (host_.link) { std::lock_guard<std::mutex> lk(host_.link->m); host_.link->window = main_; }
    }
    // 단축키 등록. 실패하면 이유를 남기고 계속한다(/fm 명령은 동작한다). name 은 해석된 조합 이름, 해석 실패는 호출한 쪽이 note 로 남긴다.
    void registerHotkey(unsigned mods, unsigned vk, const std::string& name) {
        registered_ = RegisterHotKey(main_, kHotkeyId, mods | MOD_NOREPEAT, vk) != FALSE;
        const DWORD error = registered_ ? 0 : GetLastError();
        std::lock_guard<std::mutex> lk(host_.link->m);
        if (registered_) host_.link->hotkeyName = name; else host_.link->note = fm::hotkeyNote(name, error);
    }
    void detach() {  // 앱 창이 사라지기 전에
        if (!main_) return;
        if (registered_) { UnregisterHotKey(main_, kHotkeyId); registered_ = false; }
        KillTimer(main_, kTimerId);
        avatar_.destroy();
        // 창이 없어지면(종료, 브라우저 대체) 단축키 안내도 지운다: "/fm 은 동작해"가 더는 맞지 않는다.
        if (host_.link) { std::lock_guard<std::mutex> lk(host_.link->m); host_.link->window = nullptr; host_.link->hotkeyName.clear(); host_.link->note.clear(); }
        main_ = nullptr;
    }
    bool on() const { return mode_.on(); }
    bool changed() const { return changed_; }  // 창 모양이 투명 모드로 바뀌어 있다(바꾸는 중 포함)

    fm::Outcome ask(fm::Ask a) {
        if (!main_) return fm::Outcome::Failed;
        std::string why;
        fm::Ops ops;
        ops.enterWindow = [this](std::string& w) { return enterWindow(w); };
        ops.leaveWindow = [this] { leaveWindow(); };
        ops.overlayShown = [this] { return host_.overlayShown && host_.overlayShown(); };
        ops.showOverlay = [this](bool v) { if (host_.showOverlay) host_.showOverlay(v); };
        ops.changed = [this](bool v) {
            if (v) { SetTimer(main_, kTimerId, kTickMs, nullptr); placeNow(); view_.focus(); }  // 이미 겹침 방지 안이다
            view_.tell(v ? "fm:on" : "fm:off");
        };
        const fm::Outcome outcome = mode_.apply(a, ops, why);
        if (outcome == fm::Outcome::Busy) return outcome;  // 진행 중인 전환의 상태를 건드리지 않는다
        if (host_.link) { std::lock_guard<std::mutex> lk(host_.link->m); host_.link->why = why; }
        if (outcome == fm::Outcome::Failed) view_.tell("fm:error:" + fm::replyText(outcome, std::string(), why));  // 단축키로 켜다 실패해도 이유가 보인다
        return outcome;
    }

    // 작업 영역·DPI·오버레이 높이·아바타 On/Off 가 바뀌면 다시 놓는다. 켜져 있을 때만이고, 놓는 동안의 전환 요청은 Busy 다.
    void place() { mode_.arrange([this] { placeNow(); }); }

private:
    void placeNow() {
        if (!main_ || IsIconic(main_)) return;
        RECT area{}; if (!SystemParametersInfoW(SPI_GETWORKAREA, 0, &area, 0)) return;
        const UINT dpi = GetDpiForWindow(main_);
        const HWND overlay = host_.overlayWindow ? host_.overlayWindow() : nullptr;
        RECT o{};
        if (overlay && IsWindowVisible(overlay) && GetWindowRect(overlay, &o) && o.bottom - o.top > scale(40, dpi)) overlayHeight_ = o.bottom - o.top;
        const int reserve = overlayHeight_ ? overlayHeight_ : scale(300, dpi);  // 닫혀 있어도 자리를 남긴다(다시 열 때 겹치지 않게)
        const fm::Layout next = fm::layout({area.left, area.top, area.right, area.bottom}, dpi, imageW_, imageH_, reserve, host_.avatarOn && host_.avatarOn());
        RECT now{}; GetWindowRect(main_, &now);
        if (!(fm::Box{now.left, now.top, now.right, now.bottom} == next.dock)) move(next.dock, SWP_NOACTIVATE);
        const bool shown = avatar_.window() != nullptr;
        if (!next.avatarShown) avatar_.destroy();
        else if (!shown || !(next.avatar == avatarBox_)) {
            if (avatar_.show(*host_.avatarPng, next.avatar)) avatarBox_ = next.avatar;
            else imageW_ = imageH_ = 0;  // 그릴 수 없는 그림: 다음에 켤 때까지 아바타 없이
        }
    }

    static int scale(int dip, UINT dpi) { return MulDiv(dip, static_cast<int>(dpi ? dpi : 96), 96); }
    BOOL move(const fm::Box& b, UINT flags) { return SetWindowPos(main_, HWND_TOPMOST, b.left, b.top, b.right - b.left, b.bottom - b.top, flags); }
    static bool setLong(HWND h, int index, LONG_PTR value) { SetLastError(0); return SetWindowLongPtrW(h, index, value) != 0 || GetLastError() == 0; }

    bool enterWindow(std::string& why) {
        if (!view_.ready()) { why = "화면이 아직 준비되지 않았어."; return false; }
        placement_ = {}; placement_.length = sizeof placement_;
        if (!GetWindowPlacement(main_, &placement_)) { why = "지금 창의 위치를 읽지 못했어."; return false; }
        if (IsIconic(main_) || IsZoomed(main_)) ShowWindow(main_, SW_SHOWNORMAL);
        style_ = GetWindowLongPtrW(main_, GWL_STYLE); exStyle_ = GetWindowLongPtrW(main_, GWL_EXSTYLE);
        changed_ = true;  // 여기부터는 leaveWindow 가 되돌린다
        if (!setLong(main_, GWL_STYLE, static_cast<LONG_PTR>(WS_POPUP | WS_VISIBLE | WS_CLIPCHILDREN | WS_SYSMENU)) || !setLong(main_, GWL_EXSTYLE, exStyle_ | WS_EX_LAYERED) ||
            !SetLayeredWindowAttributes(main_, 0, kOpacity, LWA_ALPHA)) { why = "창을 반투명하게 바꾸지 못했어(오류 " + std::to_string(GetLastError()) + ")."; return false; }
        // 주 모니터로 옮겨 DPI 를 맞춘 뒤 place() 가 다시 계산한다.
        RECT area{}; SystemParametersInfoW(SPI_GETWORKAREA, 0, &area, 0);
        const fm::Layout first = fm::layout({area.left, area.top, area.right, area.bottom}, GetDpiForWindow(main_), 0, 0, scale(300, GetDpiForWindow(main_)));
        if (!move(first.dock, SWP_FRAMECHANGED | SWP_SHOWWINDOW)) { why = "창을 항상 위로 옮기지 못했어(오류 " + std::to_string(GetLastError()) + ")."; return false; }
        view_.fit();
        SetForegroundWindow(main_);
        avatarBox_ = {};
        if (!host_.avatarPng || !AvatarWindow::imageSize(*host_.avatarPng, imageW_, imageH_)) imageW_ = imageH_ = 0;
        return true;
    }
    void leaveWindow() {
        if (!changed_) return;
        KillTimer(main_, kTimerId);
        avatar_.destroy();
        SetWindowPos(main_, HWND_NOTOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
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
        SetForegroundWindow(main_);
        view_.focus();
    }

    HWND main_ = nullptr; Host host_; View view_; fm::Mode mode_; AvatarWindow avatar_;
    bool registered_ = false, changed_ = false;
    LONG_PTR style_ = 0, exStyle_ = 0; WINDOWPLACEMENT placement_{};
    int imageW_ = 0, imageH_ = 0, overlayHeight_ = 0;
    fm::Box avatarBox_;
};

}  // namespace fmwin
