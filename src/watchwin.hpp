#pragma once
// 지켜보기(Issue #159)가 이 PC 에서 하는 일: 깜빡임 신호, 앞에 있는 앱, 알림 온 앱의 창을 앞으로 가져오기와 앱 켜기. 창 제목은 앱을 정하는 데 쓰지 않는다.
#include "appwin.hpp"
#include "flash.hpp"
#include "watch.hpp"

namespace watchwin {

inline std::wstring pathOf(HWND h) { return h ? flash::pathOf(flash::processOf(h)) : std::wstring(); }
inline std::string keyOf(HWND h) { return pc::lowerAscii(pcwin::utf8(pathOf(h))); }
inline watching::App appAt(HWND h) {  // 이름을 모르는(이미 닫힌) 창과 스즈네 자신은 빈 앱이다
    const std::wstring path = pathOf(h); DWORD pid = 0; GetWindowThreadProcessId(h, &pid);
    if (path.empty() || _wcsicmp(path.c_str(), flash::pathOf(GetCurrentProcessId()).c_str()) == 0) return {};
    return watching::appOf(pcwin::utf8(path), appwin::described(path), pid, reinterpret_cast<unsigned long long>(h));
}

class Eyes {
public:
    explicit Eyes(std::function<bool()> locked) : locked_(std::move(locked)) {}
    bool listen(std::function<void(const watching::App&, bool)> flashed, std::function<void(const std::string&)> viewed) {
        return signal_.start([this, flashed = std::move(flashed)](HWND h) {
            const watching::App a = appAt(h);
            if (!a.key.empty() && !pcwin::ownFlash(h)) flashed(a, !locked_() && keyOf(GetForegroundWindow()) == a.key);
        }, [this, viewed = std::move(viewed)](HWND h) { pcwin::pullOver(h); if (!locked_()) if (const std::string k = keyOf(h); !k.empty()) viewed(k); });
    }
    void mute() { signal_.stop(); }
    bool on() const { return signal_.on(); }
    // 깜빡인 창, 없어졌거나 숨었으면 그 앱의 다른 열린 창
    bool focus(const watching::App& a) {
        const HWND h = reinterpret_cast<HWND>(a.window);
        if (IsWindow(h) && IsWindowVisible(h) && keyOf(h) == a.key) return front({a.name, "", "", a.pid, a.window});
        for (const pcwin::WinInfo& i : pcwin::openWindows()) if (keyOf(reinterpret_cast<HWND>(i.w.handle)) == a.key) return front({a.name, "", "", i.w.pid, i.w.handle});
        return false;
    }
    // 지금의 앱 켜기로 한 번. 그 앱 하나로 정해지지 않으면 켜 보지 않고 빈 값을 돌려준다(다른 앱을 켜지 않는다)
    std::optional<bool> launch(const watching::App& a) {
        const auto t = pcwin::alertApp(pcwin::startApps(), a.key, a.chat ? a.name : std::string(), [](const std::wstring& exe) { return pcwin::needsAdmin(exe); });
        if (!t) return std::nullopt;
        return pc_.run(pc::Action::Launch, *t).fail == pc::Failure::None;
    }
private:
    bool front(const pc::Target& t) { return pc_.run(pc::Action::Focus, t).fail == pc::Failure::None; }
    std::function<bool()> locked_; pcwin::WinExecutor pc_; flash::Signal signal_;
};

}  // namespace watchwin
