#pragma once
// appctl.hpp 의 실제 PC(Issue #144 v18 §6). Windows 기본 기능만 쓴다.
// 소리: 볼륨 믹서의 앱별 값(IAudioSessionManager2, 켜져 있는 모든 출력 장치). 재생: Windows 미디어 조작(smtc.cpp). 설정: 표의 ms-settings: 주소. 스팀: 설치 목록 파일과 steam://rungameid/<번호>.
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <audiopolicy.h>
#include <mutex>
#include "appctl.hpp"
#include "pcwin.hpp"
#include "steamlib.hpp"
#include "syswin.hpp"

namespace appwin {

// 스즈네가 자체 창 대신 Edge·Chrome 앱 창으로 떠 있는가(WebView2 가 없는 PC). 그때는 그 브라우저가 스즈네의 목소리를 낸다
inline std::atomic<bool>& borrowedWindow() { static std::atomic<bool> on{false}; return on; }

struct Proc { unsigned long parent = 0; std::wstring exe; };  // exe 는 파일 이름
inline std::map<unsigned long, Proc> processes() {
    std::map<unsigned long, Proc> all; const HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snap == INVALID_HANDLE_VALUE) return all;
    PROCESSENTRY32W e{}; e.dwSize = sizeof(e);
    for (BOOL ok = Process32FirstW(snap, &e); ok; ok = Process32NextW(snap, &e)) all[e.th32ProcessID] = {e.th32ParentProcessID, pcwin::lowerW(e.szExeFile)};
    CloseHandle(snap); return all;
}
struct Opened { std::wstring path, family; unsigned long long made = 0; };
inline Opened opened(unsigned long pid) {
    Opened o; const HANDLE h = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid); if (!h) return o;
    FILETIME a{}, b{}, c{}, d{}; if (GetProcessTimes(h, &a, &b, &c, &d)) o.made = (static_cast<unsigned long long>(a.dwHighDateTime) << 32) | a.dwLowDateTime;
    o.path = pcwin::processPath(h); o.family = pcwin::packageFamily(h); CloseHandle(h); return o;
}
// 이 프로세스를 켠 다른 실행 파일의 프로세스(같은 실행 파일끼리는 건너뛴다). 번호가 다시 쓰인 부모는 자식보다 늦게 만들어져서 가려진다
inline unsigned long keeper(unsigned long pid, const std::map<unsigned long, Proc>& all) {
    auto me = all.find(pid); if (me == all.end()) return 0;
    for (int i = 0; i < 8; ++i) {
        const auto up = all.find(me->second.parent); if (up == all.end() || !up->first || opened(up->first).made > opened(me->first).made) return 0;
        if (up->second.exe != me->second.exe) return up->first;
        me = up;
    }
    return 0;
}
inline std::string described(const std::wstring& path) {  // 실행 파일에 적힌 설명. 볼륨 믹서에 보이는 이름이다
    DWORD no = 0; const DWORD n = GetFileVersionInfoSizeW(path.c_str(), &no); if (!n) return {};
    std::vector<BYTE> b(n); if (!GetFileVersionInfoW(path.c_str(), 0, n, b.data())) return {};
    struct Lang { WORD lang, page; }* l = nullptr; UINT size = 0; if (!VerQueryValueW(b.data(), L"\\VarFileInfo\\Translation", reinterpret_cast<void**>(&l), &size) || size < sizeof(Lang)) return {};
    wchar_t key[64]; swprintf_s(key, L"\\StringFileInfo\\%04x%04x\\FileDescription", l->lang, l->page);
    wchar_t* s = nullptr; return VerQueryValueW(b.data(), key, reinterpret_cast<void**>(&s), &size) && size > 1 ? pcwin::utf8(s) : std::string();
}

struct WinPc : appctl::Pc {
    // ---- 소리 ----
    // 켜져 있는 출력 장치마다 앱 소리를 f(장치 이름표, 소리)로 넘긴다. false 를 돌려주면 그만둔다
    template <class F> static bool each(F f) {
        using syswin::Com;
        Com<IMMDeviceEnumerator> en; if (FAILED(CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL, __uuidof(IMMDeviceEnumerator), reinterpret_cast<void**>(en.put())))) return false;
        Com<IMMDeviceCollection> all; UINT n = 0; if (FAILED(en->EnumAudioEndpoints(eRender, DEVICE_STATE_ACTIVE, all.put())) || FAILED(all->GetCount(&n))) return false;
        for (UINT i = 0; i < n; ++i) {
            Com<IMMDevice> dev; LPWSTR raw = nullptr; if (FAILED(all->Item(i, dev.put())) || FAILED(dev->GetId(&raw))) continue;
            const std::string device = pcwin::utf8(raw); CoTaskMemFree(raw);
            Com<IAudioSessionManager2> mgr; if (FAILED(dev->Activate(__uuidof(IAudioSessionManager2), CLSCTX_ALL, nullptr, reinterpret_cast<void**>(mgr.put())))) continue;
            Com<IAudioSessionEnumerator> list; int count = 0; if (FAILED(mgr->GetSessionEnumerator(list.put())) || FAILED(list->GetCount(&count))) continue;
            for (int k = 0; k < count; ++k) {
                Com<IAudioSessionControl> one; Com<IAudioSessionControl2> two; Com<ISimpleAudioVolume> vol; LPWSTR id = nullptr;
                if (FAILED(list->GetSession(k, one.put())) || FAILED(one->QueryInterface(__uuidof(IAudioSessionControl2), reinterpret_cast<void**>(two.put()))) || FAILED(one->QueryInterface(__uuidof(ISimpleAudioVolume), reinterpret_cast<void**>(vol.put())))) continue;
                if (two->IsSystemSoundsSession() == S_OK || FAILED(two->GetSessionInstanceIdentifier(&id))) continue;
                const std::string name = pcwin::utf8(id); CoTaskMemFree(id);
                if (!f(device, name, two.p, vol.p)) return true;
            }
        }
        return true;
    }
    std::vector<appctl::Voice> voices() override {
        std::vector<appctl::Voice> out = syswin::inMta<std::vector<appctl::Voice>>([] {
            std::vector<appctl::Voice> v;
            each([&](const std::string& device, const std::string& id, IAudioSessionControl2* s, ISimpleAudioVolume* vol) {
                appctl::Voice x; x.device = device; x.id = id; DWORD pid = 0; AudioSessionState state = AudioSessionStateExpired; float level = 0; BOOL muted = FALSE;
                if (FAILED(s->GetState(&state)) || state == AudioSessionStateExpired || FAILED(s->GetProcessId(&pid)) || !pid || FAILED(vol->GetMasterVolume(&level)) || FAILED(vol->GetMute(&muted))) return true;
                x.active = state == AudioSessionStateActive; x.volume = static_cast<int>(level * 100.0f + 0.5f); x.muted = muted != FALSE; x.path = std::to_string(pid);  // 아래에서 경로로 바꾼다
                v.push_back(x); return true;
            });
            return v;
        }, {});
        const auto all = out.empty() ? std::map<unsigned long, Proc>{} : processes();
        std::vector<appctl::Voice> known;
        for (appctl::Voice& v : out) {
            const unsigned long pid = std::stoul(v.path); const auto me = all.find(pid); if (me == all.end()) continue;
            v.exe = pcwin::utf8(me->second.exe); Opened o = opened(pid); const bool web = v.exe == "msedgewebview2.exe";
            // shortcut: 자체 창 없이 뜬 PC에서 사용자의 브라우저가 이미 켜져 있었으면 스즈네의 목소리도 그 브라우저의 소리에 섞여 나뉘지 않는다. WebView2 없는 PC를 정식으로 지원할 때 다시 본다
            if (web || (borrowedWindow() && (v.exe == "msedge.exe" || v.exe == "chrome.exe"))) if (const unsigned long up = keeper(pid, all)) { v.parent = pcwin::utf8(all.at(up).exe); if (web) o = opened(up); }
            v.path = pcwin::utf8(o.path); if (!v.path.empty()) v.names = names(o); known.push_back(v);
        }
        return known;
    }
    template <class F> static bool change(const appctl::Voice& x, F f) {
        return syswin::inMta<bool>([&] { bool ok = false; each([&](const std::string& device, const std::string& id, IAudioSessionControl2*, ISimpleAudioVolume* vol) { if (device != x.device || id != x.id) return true; ok = SUCCEEDED(f(vol)); return false; }); return ok; }, false);
    }
    bool setVolume(const appctl::Voice& x, int n) override { return change(x, [n](ISimpleAudioVolume* v) { return v->SetMasterVolume(static_cast<float>(sysctl::clamp100(n)) / 100.0f, nullptr); }); }
    bool setMuted(const appctl::Voice& x, bool on) override { return change(x, [on](ISimpleAudioVolume* v) { return v->SetMute(on ? TRUE : FALSE, nullptr); }); }

    // ---- 재생 ----
    std::vector<appctl::Player> players() override {
        std::vector<smtc::Player> raw = syswin::inMta<std::vector<smtc::Player>>([] { std::vector<smtc::Player> v; smtc::players(v); return v; }, {});
        std::vector<appctl::Player> out; std::map<std::string, int> twins; const std::vector<pcwin::App> apps = raw.empty() ? std::vector<pcwin::App>{} : menu();
        for (const smtc::Player& r : raw) {
            const std::string s = appctl::stem(r.app); if (s == "suzune" || s == "msedgewebview2") continue;  // 스즈네의 목소리
            appctl::Player p; p.app = r.app; p.track = r.title + "\n" + r.artist; p.playing = r.playing; p.seekable = r.seekable; p.current = r.current; p.pos = r.pos; p.at = clock() - r.age; p.start = r.start; p.end = r.end; p.rate = r.rate;
            const std::string key = r.app + "#" + std::to_string(std::hash<std::string>{}(p.track)); p.id = key + "#" + std::to_string(twins[key]++);  // 제목은 남기지 않고 견주기만 한다
            for (const pcwin::App& a : apps) if (pcwin::lowerW(a.id) == pcwin::lowerW(pcwin::wide(r.app))) p.names.push_back(a.name);
            out.push_back(p);
        }
        return out;
    }
    bool send(const appctl::Player& x, pc::Action a, double to) override {
        using pc::Action; const size_t nl = x.track.find('\n'); smtc::Player p; p.app = x.app; p.title = x.track.substr(0, nl); p.artist = nl == std::string::npos ? "" : x.track.substr(nl + 1);
        const int nth = std::atoi(x.id.substr(x.id.rfind('#') + 1).c_str());
        return syswin::inMta<bool>([&] { return smtc::act(p, nth, a == Action::MediaPlay ? smtc::Do::Play : a == Action::MediaPause ? smtc::Do::Pause : a == Action::MediaNext ? smtc::Do::Next : a == Action::MediaPrev ? smtc::Do::Prev : smtc::Do::Seek, to); }, false);
    }
    double clock() override { return static_cast<double>(GetTickCount64()) / 1000.0; }

    // ---- 설정 화면 ----
    static HWND settingsWindow(HWND h) {  // 이 창이 설정 앱의 창인가. 틀(ApplicationFrameWindow)에 적힌 앱 이름표로 본다: 화면이 꺼져 있으면 안쪽 창이 틀에 붙지 않는다
        wchar_t cls[64] = L""; if (!h || !GetClassNameW(h, cls, 64) || std::wstring(cls) != L"ApplicationFrameWindow") return nullptr;
        return pcwin::lowerW(pcwin::windowAppId(h)).rfind(L"windows.immersivecontrolpanel_", 0) == 0 ? h : nullptr;
    }
    bool openSettings(const std::string& uri) override {
        const auto& rows = pc::kSettings(); if (std::none_of(rows.begin(), rows.end(), [&](const pc::Setting& r) { return uri == r.uri; })) return false;
        AllowSetForegroundWindow(ASFW_ANY); pulled_ = false; return pcwin::openUrl(uri);
    }
    bool settingsFront() override {
        if (settingsWindow(GetForegroundWindow())) return true;
        if (!pulled_) for (const pcwin::WinInfo& i : pcwin::openWindows()) if (const HWND h = settingsWindow(reinterpret_cast<HWND>(i.w.handle))) { pulled_ = true; pcwin::pullFront(h); break; }  // 뒤에서 열렸으면 한 번만 앞으로 가져온다
        return settingsWindow(GetForegroundWindow()) != nullptr;
    }

    // ---- 스팀 ----
    bool games(std::vector<appctl::Game>& out) override {
        wchar_t b[MAX_PATH] = L""; DWORD n = sizeof(b); if (RegGetValueW(HKEY_CURRENT_USER, L"Software\\Valve\\Steam", L"SteamPath", RRF_RT_REG_SZ, nullptr, b, &n) != ERROR_SUCCESS) return false;
        std::vector<steamlib::Game> all; if (!steamlib::installed(b, all)) return false;
        { std::lock_guard<std::recursive_mutex> g(lock_); games_ = all; }
        for (const steamlib::Game& g : all) out.push_back({g.id, g.name});
        return true;
    }
    bool startGame(const std::string& id) override {
        const auto all = listed(); if (!steamlib::digits(id) || std::none_of(all.begin(), all.end(), [&](const steamlib::Game& g) { return g.id == id; })) return false;
        AllowSetForegroundWindow(ASFW_ANY); return pcwin::openUrl("steam://rungameid/" + id);
    }
    bool gameRunning(const std::string& id) override {  // 설치한 폴더 안의 프로그램이 돌고 있는가
        for (const steamlib::Game& g : listed()) if (g.id == id) {
            std::wstring dir = pcwin::lowerW(g.dir.wstring()); std::replace(dir.begin(), dir.end(), L'/', L'\\'); if (dir.back() != L'\\') dir += L'\\';
            for (const auto& p : processes()) if (pcwin::lowerW(opened(p.first).path).rfind(dir, 0) == 0) return true;
        }
        return false;
    }
    void wait(int ms) override { Sleep(static_cast<DWORD>(ms)); }

private:
    std::recursive_mutex lock_;  // 대화와 기다리던 일이 함께 찾을 수 있다. 아래 값들을 지킨다
    std::atomic<bool> pulled_{false}; std::vector<steamlib::Game> games_; std::vector<pcwin::App> menu_; std::chrono::steady_clock::time_point menuAt_{}; std::map<std::wstring, std::vector<std::string>> names_;
    std::vector<steamlib::Game> listed() { std::lock_guard<std::recursive_mutex> g(lock_); return games_; }
    std::vector<pcwin::App> menu() {  // 시작 메뉴 읽기는 0.3초쯤 걸린다. 새로 설치한 앱은 1분 안에 보인다
        std::lock_guard<std::recursive_mutex> g(lock_); const auto now = std::chrono::steady_clock::now(); if (menu_.empty() || now - menuAt_ > std::chrono::minutes(1)) { menu_ = pcwin::startApps(); menuAt_ = now; names_.clear(); }
        return menu_;
    }
    std::vector<std::string> names(const Opened& o) {  // 시작 메뉴 이름, 실행 파일의 설명
        std::lock_guard<std::recursive_mutex> g(lock_); const std::vector<pcwin::App> apps = menu(); const auto it = names_.find(o.path); if (it != names_.end()) return it->second;
        std::vector<std::string> v; pcwin::WinInfo w; w.w.exe = pcwin::utf8(o.path.substr(o.path.find_last_of(L'\\') + 1)); w.path = o.path; w.family = o.family;
        for (const pcwin::App& a : apps) if (pcwin::belongs(w, {a.name, pcwin::appPath(a), "", 0, 0})) v.push_back(a.name);
        std::sort(v.begin(), v.end(), [](const std::string& x, const std::string& y) { return x.size() < y.size(); });
        if (const std::string d = described(o.path); !d.empty()) v.push_back(d);
        return names_[o.path] = v;
    }
};

}  // namespace appwin
