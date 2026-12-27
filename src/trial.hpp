#pragma once
// 비서 실전 시험(Issue #175)의 앱 쪽. --trial-dir 를 준 실행에서만 쓴다. 옵션이 없으면 이 파일의 코드는 하나도 불리지 않는다.
// 하는 일은 넷뿐이다: 파일의 허용 폴더를 시험 폴더로 돌리기(files::userFiles), 절전·끄기의 마지막 한 걸음을 가짜로 두기, 시험이 건드리면 안 되는 것을 실행 직전에 막기, 한 일을 파일에 적기.
// 말을 알아듣고 대상을 고르고 묻는 일은 모두 제품 그대로다. 막은 일은 "guard"로 남아 성공으로 세지 않는다.
#include <chrono>
#include <filesystem>
#include <fstream>
#include <functional>
#include <memory>
#include <mutex>
#include <set>
#include <string>
#include <thread>
#include "chat.hpp"
#include "files.hpp"
#include "pcwin.hpp"
#include "tasks.hpp"
#include "watch.hpp"

namespace trial {

namespace fs = std::filesystem;
constexpr const wchar_t* kPending = L"trial-pending.txt";  // 자료 폴더의 "<기다리는 일의 수> <전원 세기>"
constexpr const wchar_t* kMark = L"suzune-trial.txt";             // 시험 도구가 만든 폴더라는 표시. 없으면 쓰지 않는다(사용자의 폴더를 잘못 주는 일을 막는다)
constexpr const wchar_t* kFolders[] = {L"바탕화면", L"문서", L"다운로드", L"사진", L"음악", L"동영상"};
constexpr const wchar_t* kWindowClass = L"SuzuneTrialWindow";
constexpr UINT kFront = WM_APP + 71;                              // 시험 도구가 부탁하기 직전에 보낸다: 스즈네 창이 앞에 있는 것처럼

// 쓸 수 없으면 까닭. dir 은 여섯 폴더가 든 곳이다
inline std::string unfit(const fs::path& dir) {
    std::error_code ec;
    if (!dir.is_absolute() || !fs::is_directory(dir, ec)) return "--trial-dir 는 있는 폴더의 절대 경로여야 해.";
    if (!fs::is_regular_file(dir / kMark, ec)) return "--trial-dir 에 시험 폴더 표시가 없어. 시험 도구가 만든 폴더만 받아.";
    for (const wchar_t* f : kFolders) if (!fs::is_directory(dir / f, ec)) return "--trial-dir 에 시험용 폴더 여섯 개가 없어.";
    return {};
}

// 제품이 파일 일을 막는 곳(files::userFiles 의 deny)인지. 여기에 두면 앱이 시험 파일을 하나도 찾지 못한다
inline bool hidden(const fs::path& dir) {
    std::wstring d = dir.lexically_normal().wstring(); CharLowerBuffW(d.data(), static_cast<DWORD>(d.size()));
    std::vector<std::wstring> bad = {files::knownFolder(FOLDERID_Profile) + L"\\AppData"};
    for (const KNOWNFOLDERID* id : {&FOLDERID_Windows, &FOLDERID_ProgramFiles, &FOLDERID_ProgramFilesX86, &FOLDERID_ProgramData}) bad.push_back(files::knownFolder(*id));
    for (std::wstring& b : bad) { CharLowerBuffW(b.data(), static_cast<DWORD>(b.size())); if (!b.empty() && (d == b || d.rfind(b + L"\\", 0) == 0)) return true; }
    return false;
}

// 시험 전부터 있던 창. 창 번호를 적어 두고, 나중에 생긴 창도 전부터 돌던 프로그램의 것이면 사용자의 창으로 본다
// (탐색기, 브라우저, 스토어 앱은 프로그램이 미리 떠 있어 창 번호로만 가른다. 브라우저 창은 시험 전에 모두 닫혀 있어야 한다: 시험 도구가 본다)
class Users {
public:
    Users() { GetSystemTimeAsFileTime(&since_); for (const auto& i : pcwin::openWindows()) seen_.insert(i.w.handle); }
    bool mine(unsigned long long h) const {
        if (!h || seen_.count(h)) return true;
        DWORD pid = 0; GetWindowThreadProcessId(reinterpret_cast<HWND>(h), &pid);
        const HANDLE p = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid); if (!p) return true;
        std::wstring exe = pcwin::lowerW(pcwin::processPath(p)); exe = exe.substr(exe.find_last_of(L'\\') + 1);
        const bool shared = !pcwin::packageFamily(p).empty() || exe == L"explorer.exe" || exe == L"applicationframehost.exe" || browser(exe);
        FILETIME made{}, a{}, b{}, c{}; const bool after = GetProcessTimes(p, &made, &a, &b, &c) && CompareFileTime(&made, &since_) >= 0;
        CloseHandle(p); return !shared && !after;
    }
    static bool browser(const std::wstring& exe) { for (const wchar_t* b : {L"msedge.exe", L"chrome.exe", L"whale.exe", L"firefox.exe", L"brave.exe", L"opera.exe"}) if (exe == b) return true; return false; }
private:
    std::set<unsigned long long> seen_; FILETIME since_{};
};

inline std::wstring exeOf(HWND h) {  // 창을 띄운 실행 파일 이름(소문자)
    DWORD pid = 0; GetWindowThreadProcessId(h, &pid); const HANDLE p = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid); if (!p) return {};
    const std::wstring path = pcwin::lowerW(pcwin::processPath(p)); CloseHandle(p); return path.substr(path.find_last_of(L'\\') + 1);
}
// 탭이 몇 개인가. 이름은 읽지 않는다(되살아난 탭의 이름에 사용자의 글이 있을 수 있다). 읽지 못하면 -1
inline int tabCount(HWND h) {
    using Microsoft::WRL::ComPtr;
    struct Mta { HRESULT hr = CoInitializeEx(nullptr, COINIT_MULTITHREADED); ~Mta() { if (SUCCEEDED(hr)) CoUninitialize(); } } com;
    ComPtr<IUIAutomation> ua; ComPtr<IUIAutomationElement> root; ComPtr<IUIAutomationCondition> tab; ComPtr<IUIAutomationElementArray> all; int n = -1;
    VARIANT v; v.vt = VT_I4; v.lVal = UIA_TabItemControlTypeId;
    if (FAILED(CoCreateInstance(__uuidof(CUIAutomation), nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&ua))) || FAILED(ua->ElementFromHandle(h, &root)) || !root || FAILED(ua->CreatePropertyCondition(UIA_ControlTypePropertyId, v, &tab)) ||
        FAILED(root->FindAll(TreeScope_Descendants, tab.Get(), &all)) || !all || FAILED(all->get_Length(&n))) return -1;
    return n;
}
// 켜지면서 사용자의 옛 글과 탭을 되살릴 수 있는 앱
inline bool revives(const std::wstring& exe) { return exe == L"notepad.exe" || Users::browser(exe); }

// 켜지 않는 앱: 메신저, 은행·결제, 게임. name 은 보이는 이름, path 는 실행 파일
inline bool bannedApp(const std::string& name, const std::string& path) {
    const std::string n = pc::squash(name), p = pc::lowerAscii(path), exe = p.substr(p.find_last_of("\\/") + 1);
    for (const auto& m : watching::messengers()) {
        for (const char* e : m.exes) if (exe == e) return true;
        for (const char* c : m.calls) if (n == pc::squash(c)) return true;
    }
    for (const char* k : {"은행", "뱅크", "증권", "페이", "bank", "게임", "game"}) if (n.find(k) != std::string::npos && n.find("페이지") == std::string::npos && n.find("페이스") == std::string::npos) return true;
    for (const char* k : {"토스", "toss", "스팀", "steam", "에픽", "epic", "배틀넷", "battle.net", "라이엇", "riot"}) if (n.rfind(k, 0) == 0) return true;
    return p.find("steam") != std::string::npos || p.find("\\epic games\\") != std::string::npos || p.find("\\riot games\\") != std::string::npos;
}
// 창과 소리 없이 하는 연습(--trial-quiet)에서 되는 일
inline bool quietAction(pc::Action a) {
    using A = pc::Action;
    for (A x : {A::Search, A::FindFile, A::FindRecent, A::FileCopy, A::FileMove, A::FileRename, A::FileMkdir, A::FileNew, A::SysTime, A::SysBattery, A::SysDisk, A::RemindAdd, A::RemindList, A::RemindDelete, A::DocRead, A::DocAsk}) if (a == x) return true;
    return false;
}
// 실행 직전에 막을 까닭. 막지 않으면 빈 글
inline std::string refusal(pc::Action a, const pc::Target& t, bool quiet, const std::function<bool(unsigned long long)>& userWindow) {
    if (quiet && !quietAction(a)) return "창 없는 연습이라 하지 않았어.";
    if (a == pc::Action::SteamPlay || (a == pc::Action::Launch && bannedApp(t.label, t.path))) return "시험에서 켜지 않는 앱이야.";
    if ((a == pc::Action::WindowClose || a == pc::Action::Read) && userWindow(t.window)) return "시험 전부터 있던 창이라 건드리지 않았어.";
    // shortcut: 시험이 탭을 둘 이상 연 창도 읽지 않는다. 그런 부탁을 재야 하면 시험이 연 탭의 수를 함께 센다
    if (a == pc::Action::Read && revives(exeOf(reinterpret_cast<HWND>(t.window))) && tabCount(reinterpret_cast<HWND>(t.window)) > 1) return "되살아난 탭이 있을 수 있는 창이라 읽지 않았어.";
    return {};
}

// 한 일을 한 줄씩 적는다(시험 도구가 읽는다). 창 제목과 파일 이름이 들어 있어 자료 폴더 밖으로 내지 않는다
class Trace {
public:
    explicit Trace(fs::path file) : file_(std::move(file)) {}
    void add(const std::string& act, const pc::Target& t, const pc::Done& d, long long ms, bool guard) {
        const auto s = [](const char* k, const std::string& v) { return std::string(",\"") + k + "\":\"" + jsonEscape(v) + "\""; };
        std::lock_guard<std::mutex> lk(m_);
        std::ofstream(file_, std::ios::binary | std::ios::app) << "{\"act\":\"" + jsonEscape(act) + "\"" + s("label", t.label) + s("path", t.path) + s("title", t.title) + s("to", t.to) + ",\"fail\":" + std::to_string(static_cast<int>(d.fail)) +
            s("detail", d.detail) + ",\"ms\":" + std::to_string(ms) + ",\"guard\":" + (guard ? "true" : "false") + "}\n";
    }
private:
    std::mutex m_; fs::path file_;
};

struct Guard : pc::Executor {
    Guard(std::shared_ptr<pc::Executor> b, std::shared_ptr<Trace> t, bool q, std::function<bool(unsigned long long)> u) : base(std::move(b)), trace(std::move(t)), quiet(q), userWindow(std::move(u)) {}
    std::shared_ptr<pc::Executor> base; std::shared_ptr<Trace> trace; bool quiet; std::function<bool(unsigned long long)> userWindow;
    bool supports(pc::Action a) const override { return base->supports(a); }
    pc::Found find(pc::Action a, const std::string& w) override { return base->find(a, w); }
    pc::Done run(pc::Action a, const pc::Target& t) override {
        const std::string no = refusal(a, t, quiet, userWindow); const auto t0 = std::chrono::steady_clock::now();
        const pc::Done d = no.empty() ? base->run(a, t) : pc::Done{pc::Failure::NoPermission, no};
        trace->add(pc::actionCode(a), t, d, std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - t0).count(), !no.empty());
        return d;
    }
};

// 스즈네 창 대신 앞에 두는 작은 창. 실제 앱에서는 사용자가 스즈네 창에 부탁을 치므로 그 창이 앞에 있다. Windows 는 앞에 있는 프로그램만 다른 창을 앞으로 가져오게 한다
inline void showWindow() {
    std::thread([] {
        WNDCLASSW c{}; c.hInstance = GetModuleHandleW(nullptr); c.lpszClassName = kWindowClass; c.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_WINDOW + 1);
        c.lpfnWndProc = [](HWND h, UINT m, WPARAM w, LPARAM l) -> LRESULT {
            if (m == kFront) { pcwin::pullFront(h); pcwin::pullOver(h); return 0; }
            return m == WM_CLOSE ? 0 : DefWindowProcW(h, m, w, l);
        };
        RegisterClassW(&c);
        CreateWindowExW(0, kWindowClass, L"Suzune", WS_OVERLAPPEDWINDOW | WS_VISIBLE, 60, 60, 460, 640, nullptr, nullptr, c.hInstance, nullptr);
        MSG m; while (GetMessageW(&m, nullptr, 0, 0) > 0) DispatchMessageW(&m);
    }).detach();
}

}  // namespace trial
