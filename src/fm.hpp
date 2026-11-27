#pragma once
// /fm 투명 모드(Issue #48)의 순수 로직: 전환 상태와 복귀, 배치 계산, 안내 문구. Win32 를 쓰지 않아 자동 검사로 확인한다.
// 창은 fm_window.hpp 가 다룬다. 배치의 모양(오른쪽에 위부터 오버레이, 아바타, 입력창)은 CPP_A 의 floating.hpp 를 참고해 새로 썼다.
#include <algorithm>
#include <functional>
#include <string>

namespace fm {

constexpr const char* kDefaultHotkey = "Ctrl+Alt+K";
constexpr const char* kDefaultFocusHotkey = "Ctrl+Enter";  // 켜져 있는 동안에만 등록한다: 세 창을 앞으로 가져와 입력한다
constexpr const char* kUnsupported = "투명 모드는 자체 앱 창에서만 지원해. 브라우저 대체 실행과 --no-open 에서는 쓸 수 없어.";

enum class Ask { Toggle, Off };
enum class Outcome { On, Off, AlreadyOff, Failed, Busy };  // Busy: 창을 바꾸거나 다시 놓는 중이라 아무것도 하지 않았다
struct Reply { Outcome outcome; std::string text; };
inline bool succeeded(Outcome o) { return o != Outcome::Failed && o != Outcome::Busy; }

// 바깥(창·오버레이·화면)을 만지는 일. 모두 같은 스레드(창 스레드)에서 부른다.
struct Ops {
    std::function<bool(std::string& why)> enterWindow;  // 원래 창을 투명 모드 창으로 바꾼다. 중간에 실패해도 된다(바로 leaveWindow 를 부른다)
    std::function<void()> leaveWindow;                  // 원래 창으로 되돌린다. 일부만 바뀐 상태에서도 안전해야 한다
    std::function<bool()> overlayShown;
    std::function<void(bool)> showOverlay;
    std::function<void(bool)> changed;                  // 켜짐·꺼짐이 확정된 뒤 아바타와 화면에 알린다
};

class Mode {
public:
    bool on() const { return on_; }
    Outcome apply(Ask ask, const Ops& ops, std::string& why) {
        // 창을 바꾸는 호출 안에서 다른 스레드가 보낸 요청이 처리될 수 있다. 그때 겹쳐 바꾸면 되돌릴 원래 모양을 잃는다.
        if (busy_) return Outcome::Busy;
        const Hold hold(busy_);
        if (on_) {
            on_ = false;
            ops.leaveWindow();
            ops.showOverlay(overlayBefore_);  // /fm 중에 열고 닫았어도 이전 상태로
            ops.changed(false);
            return Outcome::Off;
        }
        if (ask == Ask::Off) return Outcome::AlreadyOff;
        const bool before = ops.overlayShown();
        if (!ops.enterWindow(why)) { ops.leaveWindow(); return Outcome::Failed; }
        overlayBefore_ = before; on_ = true;
        ops.showOverlay(true);
        ops.changed(true);
        return Outcome::On;
    }
    // 켜져 있는 동안 창을 다시 놓는 일. 창을 옮기는 호출 안에서도 요청이 처리되므로 같은 겹침 방지 안에서 한다.
    // 꺼져 있거나 이미 바꾸거나 놓는 중이면 하지 않고 false.
    bool arrange(const std::function<void()>& work) {
        if (busy_ || !on_) return false;
        const Hold hold(busy_);
        work();
        return true;
    }
private:
    struct Hold { bool& flag; explicit Hold(bool& f) : flag(f) { flag = true; } ~Hold() { flag = false; } };
    bool on_ = false, overlayBefore_ = false, busy_ = false;
};

// hotkey·focusKey: 등록에 성공한 단축키 이름. 등록하지 못했으면 빈 문자열(없는 방법을 안내하지 않는다). focusNote: 앞으로 가져오기 단축키를 등록하지 못한 이유.
inline std::string replyText(Outcome o, const std::string& hotkey, const std::string& why, const std::string& focusKey = {}, const std::string& focusNote = {}) {
    switch (o) {
        case Outcome::On: return "투명 모드를 켰어. 돌아오려면 /fm, /n, \"원래 창\" 단추, Alt+F4" + (hotkey.empty() ? std::string() : ", " + hotkey) + "."
            + (!focusKey.empty() ? " " + focusKey + " 를 누르면 세 창이 앞으로 와(켜져 있는 동안 다른 앱은 " + focusKey + " 를 받지 못해)."
                                 : focusNote.empty() ? std::string() : " " + focusNote);
        case Outcome::Off: return "원래 창으로 돌아왔어.";
        case Outcome::Failed: return "투명 모드를 켜지 못했어: " + why + " 원래 창은 그대로야.";
        case Outcome::Busy: return "창을 바꾸는 중이라 이 요청은 처리하지 않았어. 잠시 뒤 다시 해.";  // 켜기·끄기 어느 쪽도 될 수 있다
        case Outcome::AlreadyOff: break;
    }
    return {};
}

// RegisterHotKey 실패 안내. 1409 = ERROR_HOTKEY_ALREADY_REGISTERED
inline std::string hotkeyFailure(unsigned long error) {
    return error == 1409 ? "는 다른 프로그램(또는 이 앱의 다른 단축키)이 이미 쓰고 있어 등록하지 못했어." : "를 등록하지 못했어(오류 " + std::to_string(error) + ").";
}
inline std::string hotkeyNote(const std::string& name, unsigned long error) {
    return "투명 모드 단축키 " + name + " " + hotkeyFailure(error) + " --fm-hotkey=<조합> 으로 바꿀 수 있어. /fm 명령은 그대로 동작해.";
}
inline std::string focusHotkeyNote(const std::string& name, unsigned long error) {
    return "앞으로 가져오기 단축키 " + name + " " + hotkeyFailure(error) + " --fm-focus-hotkey=<조합> 으로 바꿀 수 있어. 투명 모드는 그대로 동작해.";
}

// ---- 배치 ----
struct Box { int left = 0, top = 0, right = 0, bottom = 0; };
inline bool operator==(const Box& a, const Box& b) { return a.left == b.left && a.top == b.top && a.right == b.right && a.bottom == b.bottom; }
struct Layout { Box dock, avatar; bool avatarShown = false, avatarBeside = false; };
inline bool operator==(const Layout& a, const Layout& b) { return a.dock == b.dock && a.avatar == b.avatar && a.avatarShown == b.avatarShown && a.avatarBeside == b.avatarBeside; }

constexpr int kMarginDip = 14, kGapDip = 10, kOverlayWidthDip = 300;  // 오버레이가 스스로 놓는 자리(overlay::Overlay 의 kWidth·kMargin)와 같다
constexpr int kDockWidthDip = 380, kDockHeightDip = 260, kDockMinHeightDip = 160;
constexpr int kAvatarMaxHeightDip = 640, kAvatarStackMinDip = 220, kAvatarMinWidthDip = 60;

// work: 주 모니터 작업 영역(px). image: 아바타 그림 크기(없으면 0). overlayHeight: 오른쪽 위 오버레이의 높이(px). avatarOn: /2dOn·/2dOff.
inline Layout layout(const Box& work, unsigned dpi, int imageWidth, int imageHeight, int overlayHeight, bool avatarOn = true) {
    auto dip = [dpi](int v) { return static_cast<int>((static_cast<long long>(v) * (dpi ? dpi : 96) + 48) / 96); };
    const int margin = dip(kMarginDip), gap = dip(kGapDip), workW = work.right - work.left, workH = work.bottom - work.top;
    const int overlayBottom = work.top + margin + overlayHeight;
    Layout out;
    int right = work.right - margin;
    int width = (std::min)(dip(kDockWidthDip), workW - 2 * margin);
    int height = (std::min)(dip(kDockHeightDip), workH - 2 * margin);
    const int under = work.bottom - margin - (overlayBottom + gap);  // 오버레이 아래에 남는 높이
    const bool shifted = under < (std::min)(height, dip(kDockMinHeightDip));
    if (shifted) {  // 오버레이 아래에 입력창이 들어가지 않으면 오버레이 열의 왼쪽에 세운다
        right -= dip(kOverlayWidthDip) + gap;
        width = (std::min)(width, right - (work.left + margin));
    } else height = (std::min)(height, under);
    out.dock = {right - width, work.bottom - margin - height, right, work.bottom - margin};
    if (!avatarOn || imageWidth <= 0 || imageHeight <= 0) return out;
    const int tallest = (std::min)({dip(kAvatarMaxHeightDip), workH * 62 / 100, workH - 2 * margin});
    const int room = out.dock.top - gap - (overlayBottom + gap);
    out.avatarBeside = shifted || room < dip(kAvatarStackMinDip);
    int h = out.avatarBeside ? tallest : (std::min)(tallest, room);
    const int avatarRight = out.avatarBeside ? out.dock.left - gap : out.dock.right;
    const int maxW = out.avatarBeside ? avatarRight - (work.left + margin) : width;
    int w = static_cast<int>((static_cast<long long>(h) * imageWidth + imageHeight / 2) / imageHeight);
    if (w > maxW) { w = maxW; h = static_cast<int>((static_cast<long long>(w) * imageHeight + imageWidth / 2) / imageWidth); }
    if (w < dip(kAvatarMinWidthDip) || h <= 0) return out;  // 너무 좁으면 아바타 없이
    const int bottom = out.avatarBeside ? work.bottom - margin : out.dock.top - gap;
    out.avatar = {avatarRight - w, bottom - h, avatarRight, bottom};
    out.avatarShown = true;
    return out;
}

// ---- 끌어 옮긴 아바타 ----
// 옮긴 뒤의 왼쪽 아래(발 위치)와 그때의 크기·배율. 앱을 실행하는 동안만 기억한다.
struct Spot { bool moved = false; int left = 0, bottom = 0, width = 0, height = 0; unsigned dpi = 96; };
// 크기를 유지한 채 작업 영역 안으로 옮긴다. 영역보다 크면 왼쪽 위에 맞춘다.
inline Box keepInside(const Box& box, const Box& work) {
    const int w = box.right - box.left, h = box.bottom - box.top;
    const int left = (std::max)(work.left, (std::min)(box.left, work.right - w)), top = (std::max)(work.top, (std::min)(box.top, work.bottom - h));
    return {left, top, left + w, top + h};
}
// 옮긴 적이 없으면 자동 배치. 옮겼으면 그 자리·크기 그대로다(오버레이 높이가 바뀌어도 따라 바뀌지 않는다). 배율이 바뀌면 크기만 맞춘다.
// 그 크기가 작업 영역에 들어가지 않으면 자동 배치의 크기를 쓴다. 영역 때문에 안으로 맞춰도 기억한 값은 바꾸지 않는다.
inline Box placeAvatar(const Box& automatic, const Spot& spot, const Box& work, unsigned dpi) {
    if (!spot.moved) return automatic;
    auto scaled = [&](int v) { return static_cast<int>((static_cast<long long>(v) * (dpi ? dpi : 96) + (spot.dpi ? spot.dpi : 96) / 2) / (spot.dpi ? spot.dpi : 96)); };
    int w = scaled(spot.width), h = scaled(spot.height);
    if (w > work.right - work.left || h > work.bottom - work.top) { w = automatic.right - automatic.left; h = automatic.bottom - automatic.top; }
    return keepInside({spot.left, spot.bottom - h, spot.left + w, spot.bottom}, work);
}

}  // namespace fm
