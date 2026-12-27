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
    bool focus(const watching::App& a) { const HWND h = windowOf(a); return h && front(at(a.name, h)); }
    bool shown(const watching::App& a) { return windowOf(a) != nullptr; }  // 열려 있는 창이 있다(최소화한 것도). 닫혔거나 트레이로 숨었으면 거짓
    // 지금의 앱 켜기로 한 번. 그 앱 하나로 정해지지 않으면 켜 보지 않고 빈 값을 돌려준다(다른 앱을 켜지 않는다). 그 앱의 창이 앞에 온 것을 확인했을 때만 참이다
    std::optional<bool> launch(const watching::App& a) {
        const auto t = pcwin::alertApp(pcwin::startApps(), a.key, a.chat ? a.name : std::string(), [](const std::wstring& exe) { return pcwin::needsAdmin(exe); }, watching::callsOf(a), watching::editionsOf(a));
        if (!t) return std::nullopt;
        const pc::Done d = pc_.run(pc::Action::Launch, *t); if (d.fail != pc::Failure::None) return false;
        const auto file = [](const std::string& key) { return key.substr(key.find_last_of("\\/") + 1); };
        const auto mine = [&](HWND h) { const std::string k = keyOf(h); return !k.empty() && (k == a.key || (reinterpret_cast<unsigned long long>(h) == d.opened.window && file(k) == file(a.key))); };  // 켜면서 새 판으로 바뀌면 폴더가 달라진다
        for (int i = 0; i < 10; ++i, Sleep(100)) if (mine(GetForegroundWindow())) return true;
        const HWND h = reinterpret_cast<HWND>(d.opened.window); return mine(h) && front(d.opened);  // 새 창이 뒤에 떴다. 한 번 앞으로 가져온다
    }
private:
    static HWND windowOf(const watching::App& a) {
        const HWND h = reinterpret_cast<HWND>(a.window); if (IsWindow(h) && IsWindowVisible(h) && keyOf(h) == a.key) return h;
        for (const pcwin::WinInfo& i : pcwin::openWindows()) if (const HWND w = reinterpret_cast<HWND>(i.w.handle); keyOf(w) == a.key) return w;
        return nullptr;
    }
    static pc::Target at(const std::string& name, HWND h) { DWORD pid = 0; GetWindowThreadProcessId(h, &pid); return {name, "", "", pid, reinterpret_cast<unsigned long long>(h)}; }
    bool front(const pc::Target& t) { return pc_.run(pc::Action::Focus, t).fail == pc::Failure::None; }
    std::function<bool()> locked_; pcwin::WinExecutor pc_; flash::Signal signal_;
};

}  // namespace watchwin
