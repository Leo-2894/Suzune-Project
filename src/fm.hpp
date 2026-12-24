#pragma once
// /fm 투명 모드(Issue #48)의 순수 로직: 전환 상태와 복귀, 배치 계산, 안내 문구. Win32 를 쓰지 않아 자동 검사로 확인한다.
// 창은 fm_window.hpp 가 다룬다. 배치의 모양(오른쪽에 위부터 오버레이, 아바타, 입력창)은 CPP_A 의 floating.hpp 를 참고해 새로 썼다.
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <functional>
#include <optional>
#include <regex>
#include <string>
#include <vector>

namespace fm {

constexpr const char* kDefaultHotkey = "Ctrl+Alt+K";
constexpr const char* kDefaultFocusHotkey = "Ctrl+Enter";  // 켜져 있는 동안에만 등록한다: 세 창을 앞으로 가져와 입력한다
constexpr const char* kUnsupported = "투명 모드는 자체 앱 창에서만 지원해. 브라우저 대체 실행과 --no-open 에서는 쓸 수 없어.";

enum class Ask { Toggle, Off, On };
enum class Outcome { On, Off, AlreadyOff, Failed, Busy, AlreadyOn };  // Busy: 창을 바꾸거나 다시 놓는 중이라 아무것도 하지 않았다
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
            if (ask == Ask::On) return Outcome::AlreadyOn;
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
        case Outcome::On: return "투명 모드를 켰어. 왼쪽이나 위쪽 끝을 끌면 크기가 바뀌어. 돌아오려면 \"투명 모드 꺼 줘\", /fm, /n, \"원래 창\" 단추, Alt+F4" + (hotkey.empty() ? std::string() : ", " + hotkey) + "."
            + (!focusKey.empty() ? " " + focusKey + " 를 누르면 세 창이 앞으로 와(켜져 있는 동안 다른 앱은 " + focusKey + " 를 받지 못해)."
                                 : focusNote.empty() ? std::string() : " " + focusNote);
        case Outcome::Off: return "원래 창으로 돌아왔어.";
        case Outcome::Failed: return "투명 모드를 켜지 못했어: " + why + " 원래 창은 그대로야.";
        case Outcome::Busy: return "창을 바꾸는 중이라 이 요청은 처리하지 않았어. 잠시 뒤 다시 해.";  // 켜기·끄기 어느 쪽도 될 수 있다
        case Outcome::AlreadyOn: return "투명 모드는 이미 켜져 있어.";
        case Outcome::AlreadyOff: return "투명 모드는 이미 꺼져 있어.";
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

// ---- 말로 켜고 끄기(Issue #157) ----
// 입력 전체가 "투명 모드"(또는 /fm)에 켜기·끄기·바꾸기 말이 붙은 꼴일 때만 받는다. 앞의 `.`은 부르는 쪽이 뗀다. 띄어쓰기는 보지 않는다.
// 받는 말을 모두 적어 두고 그 밖은 받지 않는다: "켜지 마", "투명 모드가 뭐야", "투명 모드 켜고 …"는 여기 없으므로 전처럼 처리된다.
inline std::optional<Ask> said(const std::string& input) {
    std::string s;
    for (char c : input) if (c != ' ' && c != '\t' && c != '\r' && c != '\n' && c != ',') s += c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c;
    bool question = false;
    for (bool cut = true; cut;) {  // 끝의 부호와 웃음 글자
        cut = false;
        for (const std::string t : {".", "!", "~", "^", "?", "\xE3\x80\x82", "\xEF\xBC\x81", "\xEF\xBC\x9F", "\xEF\xBD\x9E", "\xE2\x80\xA6", "ㅋ", "ㅎ", "ㅠ", "ㅜ"})
            if (s.size() > t.size() && s.compare(s.size() - t.size(), t.size(), t) == 0) { s.resize(s.size() - t.size()); question = question || t == "?" || t == "\xEF\xBC\x9F"; cut = true; }
    }
    if (s.size() > 150) return std::nullopt;
    static const std::string adverb = "(?:이제|지금|그럼|자|좀|다시|잠깐|바로|빨리|얼른|한번|그냥|제발|당장)*", tail = "(?:제발|부탁해|부탁해요|빨리|얼른|지금|당장|바로|좀)?";
    // 부탁하는 끝말. 물음표가 붙어도 부탁이다("켜 줄래?")
    static const std::string ask = "((?:줘|주라|주세|주십시오|줄래|주실래|(?:줄|주실)수(?:있|없)(?:어|니|나|을까|겠어|겠니)|주겠어|주겠니|주시겠어|주면안(?:돼|될까|되나)|주면(?:좋|고맙)겠어|줬으면(?:해|좋겠어))(?:요|라|봐)?)";
    static const std::string plain = "(?:요|라|봐|봐요|놔|둬|버려)?";
    auto group = [](const std::string& verb, const std::string& stem, const std::string& noun) {  // 켜(줘) · 끄(자·세요·기) · 종료
        return "(?:(?:" + verb + ")(?:" + ask + "|" + plain + ")|(?:" + stem + ")(?:자|세요|십시오|기)|(?:" + noun + "))";
    };
    static const std::string head = adverb + "(?:투명모드|/fm(?:모드)?)";
    static const std::regex off(head + "(?:를|을|는|에서)?" + adverb + group("꺼|닫아|풀어|끝내|나가|나와|빠져나가|빠져나와|(?:종료|해제|중지|중단|정지|취소|비활성화|오프|off|그만)(?:해|시켜)", "끄|닫|풀|끝내|나가|(?:종료|해제|중지|중단|정지|취소|비활성화|그만)하", "종료|해제|중지|중단|정지|취소|비활성화|오프|off|끝|그만") + tail);
    static const std::regex on(head + "(?:"
        "(?:를|을)?" + adverb + group("켜|열어|띄워|틀어|들어가|해|(?:시작|실행|활성화|작동|가동|온|on)(?:해|시켜)", "켜|열|띄우|틀|들어가|(?:시작|실행|활성화|작동|가동)?하", "시작|실행|활성화|작동|가동|온|on") +
        "|(?:으)?로" + adverb + group("켜|열어|띄워|해|가|들어가|바꿔|(?:전환|변경|시작|실행)(?:해|시켜)", "켜|가|들어가|바꾸|(?:전환|변경|시작|실행)?하", "전환|변경|시작|실행") + ")" + tail);
    static const std::regex swap(head + "(?:를|을)?" + adverb + group("바꿔|(?:전환|변경|토글)(?:해|시켜)", "바꾸|(?:전환|변경|토글)하", "전환|변경|토글") + tail);
    std::smatch m;
    std::optional<Ask> want;
    if (std::regex_match(s, m, off)) want = Ask::Off;
    else if (std::regex_match(s, m, on)) want = Ask::On;
    else if (std::regex_match(s, m, swap)) want = Ask::Toggle;
    if (want && question && !std::any_of(m.begin() + 1, m.end(), [](const std::ssub_match& x) { return x.matched; })) return std::nullopt;  // "켜?", "시작?"은 부탁이 아니다
    return want;
}

// ---- 배치 ----
struct Box { int left = 0, top = 0, right = 0, bottom = 0; };
inline bool operator==(const Box& a, const Box& b) { return a.left == b.left && a.top == b.top && a.right == b.right && a.bottom == b.bottom; }
struct Layout { Box dock, avatar; bool avatarShown = false, avatarBeside = false; };
inline bool operator==(const Layout& a, const Layout& b) { return a.dock == b.dock && a.avatar == b.avatar && a.avatarShown == b.avatarShown && a.avatarBeside == b.avatarBeside; }

constexpr int kMarginDip = 14, kGapDip = 10, kOverlayWidthDip = 300;  // 오버레이가 스스로 놓는 자리(overlay::Overlay 의 kWidth·kMargin)와 같다
constexpr int kDockMinHeightDip = 160;
constexpr int kAvatarMaxHeightDip = 640, kAvatarStackMinDip = 220, kAvatarMinWidthDip = 60, kAvatarKeepDip = 220;

// 입력창의 크기(DIP). 끌어 바꿀 수 있고 앱 설정(fmSize)에 "387x560"으로 남는다. 화면이 좁으면 layout() 이 줄여 보일 뿐 이 값은 바꾸지 않는다.
struct Size { int width = 0, height = 0; };
inline bool operator==(const Size& a, const Size& b) { return a.width == b.width && a.height == b.height; }
constexpr Size kDockSmallest{380, 260}, kDockDefault{387, 560};
inline std::string writeSize(const Size& s) { return std::to_string(s.width) + "x" + std::to_string(s.height); }
inline Size readSize(const std::string& text) {  // 없거나 틀리면(글자, 음수, 다섯 자리 이상) 기본 크기, 작으면 가장 작은 크기
    static const std::regex form("([0-9]{1,4})x([0-9]{1,4})");
    std::smatch m;
    if (!std::regex_match(text, m, form)) return kDockDefault;
    return {(std::max)(kDockSmallest.width, std::stoi(m[1])), (std::max)(kDockSmallest.height, std::stoi(m[2]))};
}

// 입력창이 커져 아바타가 가장 작은 입력창(380×260)일 때보다 작아지면 아바타를 입력창 왼쪽에 세운다. 그 자리가 모자라면 입력창의 폭을 줄인다.
// work: 주 모니터 작업 영역(px). image: 아바타 그림 크기(없으면 0). overlayHeight: 오른쪽 위 오버레이의 높이(px). avatarOn: /2dOn·/2dOff.
inline Layout layout(const Box& work, unsigned dpi, int imageWidth, int imageHeight, int overlayHeight, bool avatarOn = true, const Size& size = kDockSmallest) {
    auto dip = [dpi](int v) { return static_cast<int>((static_cast<long long>(v) * (dpi ? dpi : 96) + 48) / 96); };
    const int margin = dip(kMarginDip), gap = dip(kGapDip), workW = work.right - work.left, workH = work.bottom - work.top;
    const int overlayBottom = work.top + margin + overlayHeight;
    Layout out;
    int right = work.right - margin;
    Layout least;  // 가장 작은 입력창일 때
    if (!(size == kDockSmallest)) least = layout(work, dpi, imageWidth, imageHeight, overlayHeight, avatarOn);
    const int smallW = least.avatar.right - least.avatar.left, smallH = least.avatar.bottom - least.avatar.top;
    int width = (std::min)(dip(size.width), workW - 2 * margin);
    int height = (std::min)(dip(size.height), workH - 2 * margin);
    const int under = work.bottom - margin - (overlayBottom + gap);  // 오버레이 아래에 남는 높이
    const bool shifted = under < (std::min)(height, dip(kDockMinHeightDip));
    if (shifted) {  // 오버레이 아래에 입력창이 들어가지 않으면 오버레이 열의 왼쪽에 세운다
        right -= dip(kOverlayWidthDip) + gap;
        width = (std::min)(width, right - (work.left + margin));
    } else height = (std::min)(height, under);
    out.dock = {right - width, work.bottom - margin - height, right, work.bottom - margin};
    if (!avatarOn || imageWidth <= 0 || imageHeight <= 0) return out;
    auto fit = [&](int h, int maxW) {  // 비율을 지켜 높이 h, 폭 maxW 안에
        int w = static_cast<int>((static_cast<long long>(h) * imageWidth + imageHeight / 2) / imageHeight);
        if (w > maxW) { w = maxW; h = static_cast<int>((static_cast<long long>(w) * imageHeight + imageWidth / 2) / imageWidth); }
        return Size{w, h};
    };
    const int tallest = (std::min)({dip(kAvatarMaxHeightDip), workH * 62 / 100, workH - 2 * margin});
    const int room = out.dock.top - gap - (overlayBottom + gap);
    out.avatarBeside = shifted || room < dip(kAvatarStackMinDip) || fit((std::min)(tallest, room), width).height < smallH;
    if (out.avatarBeside && least.avatarShown) {
        const int left = right - gap - (std::min)(smallW, dip(kAvatarKeepDip)) - (work.left + margin);
        out.dock.left = right - (std::max)((std::min)(width, least.dock.right - least.dock.left), (std::min)(width, left));
    }
    const int avatarRight = out.avatarBeside ? out.dock.left - gap : out.dock.right;
    const auto [w, h] = out.avatarBeside ? fit(tallest, avatarRight - (work.left + margin)) : fit((std::min)(tallest, room), width);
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

// 세 창의 자리. 옮긴 아바타는 입력창의 크기와 상관없이 그 자리와 크기이고, 입력창도 그 아바타 때문에 줄지 않는다.
inline Layout arrange(const Box& work, unsigned dpi, int imageWidth, int imageHeight, int overlayHeight, bool avatarOn, const Size& size, const Spot& spot) {
    Layout out = layout(work, dpi, imageWidth, imageHeight, overlayHeight, avatarOn && !spot.moved, size);
    if (!avatarOn || !spot.moved) return out;
    const Layout least = layout(work, dpi, imageWidth, imageHeight, overlayHeight);
    out.avatarShown = least.avatarShown; out.avatarBeside = least.avatarBeside; out.avatar = placeAvatar(least.avatar, spot, work, dpi);
    return out;
}

// ---- 입력창을 끌어 크기 바꾸기(Issue #157) ----
constexpr int kGripDip = 6, kCornerDip = 18;  // 화면(WebView2)이 덮지 않는 왼쪽·위쪽 띠의 두께와, 두 쪽을 함께 잡는 모서리의 길이
struct Edge { bool left = false, top = false; };
// x, y: 입력창 왼쪽 위에서 잰 자리. 띠 밖이면 둘 다 false
inline Edge edgeAt(int x, int y, int grip, int corner) { return {x < grip || (y < grip && x < corner), y < grip || (x < grip && y < corner)}; }
inline int toDip(int px, unsigned dpi) { const long long v = static_cast<long long>(px) * 96, d = dpi ? dpi : 96; return static_cast<int>((v + (v < 0 ? -d : d) / 2) / d); }
struct Drag { Edge edge; int x = 0, y = 0; Size shown, saved; };  // 잡은 쪽, 그때의 커서(px)·보이던 크기·저장한 크기(DIP)
// 커서가 x, y 로 왔을 때 원하는 크기. 움직이지 않은 쪽은 저장한 값 그대로다(좁은 화면에서 줄여 보인 값을 저장하지 않는다)
inline Size dragged(const Drag& d, int x, int y, unsigned dpi) {
    Size s = d.saved;
    if (d.edge.left && x != d.x) s.width = (std::max)(kDockSmallest.width, d.shown.width + toDip(d.x - x, dpi));
    if (d.edge.top && y != d.y) s.height = (std::max)(kDockSmallest.height, d.shown.height + toDip(d.y - y, dpi));
    return s;
}
// 놓았을 때 저장할 크기: 바꾼 쪽은 실제로 보인 크기(작업 영역에서 멈춘 크기), 보이는 크기가 그대로면 저장한 값 그대로
inline Size settled(const Drag& d, const Size& wanted, const Size& shown) {
    auto axis = [](int saved, int before, int want, int now, int least) { return want == saved || now == before ? saved : (std::max)(least, now); };
    return {axis(d.saved.width, d.shown.width, wanted.width, shown.width, kDockSmallest.width), axis(d.saved.height, d.shown.height, wanted.height, shown.height, kDockSmallest.height)};
}

// ---- 비치는 배경(Issue #157, 사용자 결정 2026-12-24) ----
// 배경만 60%로 비치고 글자와 단추는 화면(WebView2)이 그 위에 선명하게 그린다. 둥근 모서리와 테두리도 창이 그려 크기를 바꾸는 띠까지 이어진다.
struct Shade { int r, g, b; double a; };
constexpr Shade kPanel{17, 19, 21, .60}, kPanelTitle{28, 32, 36, .35}, kPanelLine{255, 255, 255, .10}, kPanelEdge{255, 255, 255, .16};
constexpr int kRadiusDip = 12, kTitleDip = 28;  // 제목 줄의 높이는 app.css 의 body.fm .titlebar 와 같다(띠에 같은 색을 이어 칠한다)
// 왼쪽 위부터 한 줄씩, 알파를 미리 곱한 BGRA. 모서리 밖은 0(완전히 비침)이다.
inline std::vector<std::uint32_t> panel(int width, int height, unsigned dpi) {
    auto dip = [dpi](int v) { return (std::max)(1, static_cast<int>((static_cast<long long>(v) * (dpi ? dpi : 96) + 48) / 96)); };
    struct Tint { double r = 0, g = 0, b = 0, a = 0; };
    auto over = [](Tint under, const Shade& s, double cover = 1) {
        const double a = s.a * cover, keep = 1 - a;
        return Tint{s.r * a + under.r * keep, s.g * a + under.g * keep, s.b * a + under.b * keep, a + under.a * keep};
    };
    auto pack = [](const Tint& t, double cover) {
        auto byte = [cover](double v) { return static_cast<std::uint32_t>(v * cover + .5); };
        return byte(t.a * 255) << 24 | byte(t.r) << 16 | byte(t.g) << 8 | byte(t.b);
    };
    const int grip = dip(kGripDip), title = grip + dip(kTitleDip), line = dip(1), radius = (std::min)({dip(kRadiusDip), width / 2, height / 2});
    const Tint plain = over({}, kPanel), head = over(plain, kPanelTitle), rule = over(head, kPanelLine);
    std::vector<std::uint32_t> out(static_cast<std::size_t>(width) * height, pack(plain, 1));
    for (int y = 0; y < height; ++y) for (int x = 0; x < width; ++x) {
        const int nearX = (std::min)(x, width - 1 - x), nearY = (std::min)(y, height - 1 - y);
        const bool strip = y < grip || (x < grip && y < title), corner = nearX < radius && nearY < radius, edge = nearX < line || nearY < line;
        if (!strip && !corner && !edge) { if (y >= title && nearY >= radius && x < width - radius) x = width - radius - 1; continue; }  // 가운데는 이미 칠했다
        double cover = 1, inner = edge ? 0 : 1;
        if (corner) {
            const double away = std::hypot(radius - nearX - .5, radius - nearY - .5);
            cover = (std::min)(1., (std::max)(0., radius - away + .5)); inner = (std::min)(1., (std::max)(0., radius - line - away + .5));
        }
        const Tint& base = !strip ? plain : y >= title - line ? rule : head;
        out[static_cast<std::size_t>(y) * width + x] = pack(over(base, kPanelEdge, 1 - inner), cover);
    }
    return out;
}

}  // namespace fm
