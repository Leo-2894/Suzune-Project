#pragma once
// 비서 실전 시험(Issue #175)의 앱 쪽. --trial-dir 를 준 실행에서만 쓴다. 옵션이 없으면 이 파일의 코드는 하나도 불리지 않는다.
// 하는 일은 넷뿐이다: 파일의 허용 폴더를 시험 폴더로 돌리기(files::userFiles), 절전·끄기·잠그기의 마지막 한 걸음을 가짜로 두기(잠그기만 --trial-real-lock 에서 한 번 진짜다), 시험이 연 창이 아닌 것과 하면 안 되는 일을 실행 직전에 막기, 한 일을 파일에 적기.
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
#include "inappwin.hpp"
#include "pcwin.hpp"
#include "tasks.hpp"
#include "chatgpt.hpp"
#include "watch.hpp"
#include <shlwapi.h>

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

inline std::wstring exeName(const std::wstring& path) { const std::wstring p = pcwin::lowerW(path); return p.substr(p.find_last_of(L"\\/") + 1); }
inline std::wstring exeOf(HWND h) {  // 창을 띄운 실행 파일 이름(소문자)
    DWORD pid = 0; GetWindowThreadProcessId(h, &pid); const HANDLE p = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid); if (!p) return {};
    const std::wstring path = pcwin::processPath(p); CloseHandle(p); return exeName(path);
}
// 창의 탭 요소. 웹 화면(Document) 안의 탭 모양 단추는 뺀다. 읽지 못하면 false. COM 을 연 스레드에서 부른다
inline bool tabItems(IUIAutomation* ua, HWND h, std::vector<Microsoft::WRL::ComPtr<IUIAutomationElement>>& out) {
    using Microsoft::WRL::ComPtr; ComPtr<IUIAutomationElement> root; ComPtr<IUIAutomationCondition> tab; ComPtr<IUIAutomationElementArray> all; ComPtr<IUIAutomationTreeWalker> up; int n = 0; VARIANT v; v.vt = VT_I4; v.lVal = UIA_TabItemControlTypeId;
    if (!ua || FAILED(ua->ElementFromHandle(h, &root)) || !root || FAILED(ua->CreatePropertyCondition(UIA_ControlTypePropertyId, v, &tab)) || FAILED(root->FindAll(TreeScope_Descendants, tab.Get(), &all)) || !all || FAILED(all->get_Length(&n)) || FAILED(ua->get_ControlViewWalker(&up))) return false;
    for (int k = 0; k < n; ++k) {
        ComPtr<IUIAutomationElement> item, e; if (FAILED(all->GetElement(k, &item)) || !item) return false;
        bool web = false; e = item; for (int depth = 0; depth < 40 && e && !web; ++depth) { ComPtr<IUIAutomationElement> p; if (FAILED(up->GetParentElement(e.Get(), &p))) return false; CONTROLTYPEID t = 0; if (p && SUCCEEDED(p->get_CurrentControlType(&t))) web = t == UIA_DocumentControlTypeId; e = p; }
        if (!web) out.push_back(item);
    }
    return true;
}
// 탭이 몇 개인가. 이름은 읽지 않는다(되살아난 탭의 이름에 사용자의 글이 있을 수 있다). 읽지 못하면 -1
inline int tabCount(HWND h) {
    struct Mta { HRESULT hr = CoInitializeEx(nullptr, COINIT_MULTITHREADED); ~Mta() { if (SUCCEEDED(hr)) CoUninitialize(); } } com;
    Microsoft::WRL::ComPtr<IUIAutomation> ua; std::vector<Microsoft::WRL::ComPtr<IUIAutomationElement>> all;
    return SUCCEEDED(CoCreateInstance(__uuidof(CUIAutomation), nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&ua))) && tabItems(ua.Get(), h, all) ? static_cast<int>(all.size()) : -1;
}
// 메모장이 빈 새 탭 하나이거나 시험 파일 하나를 연 것인지. 이름과 글은 읽지 않고 탭 수와 글자 수만 본다. mine: 시험 폴더의 글 파일마다의 글자 수
inline bool freshNote(int tabs, int chars, const std::set<int>& mine) { return tabs >= 0 && tabs <= 1 && (chars == 0 || (chars > 0 && mine.count(chars))); }
inline int noteChars(HWND h) {  // 읽지 못하면 -1
    int n = -1; EnumChildWindows(h, [](HWND c, LPARAM p) -> BOOL { wchar_t k[64] = L""; GetClassNameW(c, k, 64); DWORD_PTR len = 0; if ((!lstrcmpiW(k, L"RichEditD2DPT") || !lstrcmpiW(k, L"Edit")) && SendMessageTimeoutW(c, WM_GETTEXTLENGTH, 0, 0, SMTO_ABORTIFHUNG, 500, &len)) { int& t = *reinterpret_cast<int*>(p); t = (t < 0 ? 0 : t) + static_cast<int>(len); } return TRUE; }, reinterpret_cast<LPARAM>(&n));
    return n;
}
inline std::set<int> noteSizes(const std::wstring& root) {  // 줄바꿈은 한 글자로도 두 글자로도 센다(메모장의 판마다 다르다)
    std::set<int> v; std::error_code ec; for (fs::recursive_directory_iterator it(root, ec), end; !ec && it != end; it.increment(ec)) {
        std::error_code e2; if (!it->is_regular_file(e2) || it->file_size(e2) > 65536) continue; std::ifstream f(it->path(), std::ios::binary); const std::wstring w = files::wide(std::string((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>())); int cr = 0, lf = 0; for (const wchar_t c : w) { cr += c == L'\r'; lf += c == L'\n'; }
        const int bare = static_cast<int>(w.size()) - cr - lf; v.insert(bare + lf); v.insert(bare + 2 * lf); } return v;
}

// 시험이나 앱이 켠 것 하나. 켜기 직전에 적는다: 무엇이 창을 띄울지와, 그때 이미 있던 창
struct Opened { FILETIME since{}; unsigned long root = 0; std::wstring exe, family, appId; std::set<unsigned long long> before; std::wstring job; };  // job: 준비 스크립트가 낳은 프로세스를 묶는 이름
// 시험의 창과 사용자의 창을 가른다. 켠 것과 이어지는 새 창만 시험의 창이고, 나머지는 언제 떴든 모두 사용자의 창이다(저절로 뜬 메신저 알림 창 따위).
// 앱과 시험 도구가 자료 폴더의 같은 파일에 적고 같은 코드로 읽는다. 부탁마다 앱을 새로 켜면서 비운다
class Users {
public:
    Users(fs::path ledger, std::wstring root) : ledger_(std::move(ledger)), root_(std::move(root)) {}
    static bool browser(const std::wstring& exe) { for (const wchar_t* b : {L"msedge.exe", L"chrome.exe", L"whale.exe", L"firefox.exe", L"brave.exe", L"opera.exe"}) if (exe == b) return true; return false; }
    static bool web(const std::wstring& target, const std::wstring& exe = {}) {  // 열면 브라우저가 뜨는가. 기본 브라우저가 위에 없는 것이어도 주소와 html 은 그렇다
        const std::wstring low = pcwin::lowerW(target), x = fs::path(low).extension().wstring();
        return low.rfind(L"http://", 0) == 0 || low.rfind(L"https://", 0) == 0 || low.rfind(L"site:", 0) == 0 || (exe.empty() && (x == L".html" || x == L".htm")) || browser(by(target, exe).exe);
    }
    // target 을 곧 연다. 파일, 폴더, 주소, 실행 파일, "package:앱 ID", "site:주소". exe 를 주면 그 프로그램으로 연다
    void expect(const std::wstring& target, const std::wstring& exe = {}) const {
        Opened o = by(target, exe); o.before = now(); add(o);
    }
    static std::set<unsigned long long> now() { std::set<unsigned long long> v; for (const auto& i : pcwin::openWindows()) v.insert(i.w.handle); return v; }  // 지금 있는 창
    void add(const Opened& o) const {
        std::string l = std::to_string(static_cast<unsigned long long>(o.since.dwHighDateTime) << 32 | o.since.dwLowDateTime) + "\t" + std::to_string(o.root) + "\t" + files::utf8(o.exe) + "\t" + files::utf8(o.family) + "\t" + files::utf8(o.appId) + "\t";
        for (const unsigned long long h : o.before) l += std::to_string(h) + ",";
        std::ofstream(ledger_, std::ios::binary | std::ios::app) << l + "\t" + files::utf8(o.job) + "\n";
    }
    // 무엇이 이것의 창을 띄우나
    static Opened by(std::wstring target, const std::wstring& exe = {}) {
        Opened o; GetSystemTimeAsFileTime(&o.since); o.root = GetCurrentProcessId(); if (target.rfind(L"site:", 0) == 0) target = target.substr(5);
        const std::wstring low = pcwin::lowerW(target); const auto assoc = [&](const wchar_t* what) {
            const auto ask = [&](ASSOCSTR k) { wchar_t b[1024] = L""; DWORD n = 1024; return SUCCEEDED(AssocQueryStringW(ASSOCF_NONE, k, what, L"open", b, &n)) ? pcwin::lowerW(b) : std::wstring(); };
            o.exe = exeName(ask(ASSOCSTR_EXECUTABLE)); if (o.exe == L"openwith.exe") o.exe.clear(); o.appId = ask(ASSOCSTR_APPID); };
        if (!exe.empty()) o.exe = exeName(exe);
        else if (low.rfind(L"package:", 0) == 0) o.appId = low.substr(8);
        else if (low.rfind(L"ms-settings:", 0) == 0) o.family = L"windows.immersivecontrolpanel_cw5n1h2txyewy";
        else if (low.rfind(L"http://", 0) == 0 || low.rfind(L"https://", 0) == 0) assoc(L"https");
        else if (std::error_code ec; fs::is_directory(target, ec)) o.exe = L"explorer.exe";
        else if (const std::wstring x = fs::path(low).extension().wstring(); x == L".exe") o.exe = exeName(low);
        else if (!x.empty()) assoc(x.c_str());
        if (const size_t cut = o.appId.find(L'!'); cut != std::wstring::npos) o.family = o.appId.substr(0, cut);
        // 시작 메뉴의 웹 앱은 msedge_proxy.exe 같은 것이 브라우저를 띄운다. shortcut: 패키지로 깔린 브라우저는 엣지와 파이어폭스만 안다. 다른 것이 나오면 여기에 더한다
        if (const std::wstring p = L"_proxy.exe"; o.exe.size() > p.size() && o.exe.compare(o.exe.size() - p.size(), p.size(), p) == 0) if (const std::wstring real = o.exe.substr(0, o.exe.size() - p.size()) + L".exe"; browser(real)) o.exe = real;
        if (o.exe == L"chrome_pwa_launcher.exe") o.exe = L"chrome.exe"; if (o.appId.rfind(L"microsoft.microsoftedge", 0) == 0) o.exe = L"msedge.exe"; if (o.appId.rfind(L"mozilla.firefox", 0) == 0) o.exe = L"firefox.exe";
        if (o.exe == L"calc.exe") o.family = L"microsoft.windowscalculator_8wekyb3d8bbwe";  // 이름뿐인 시작기다. 창은 스토어 앱이 띄운다
        return o;
    }
    std::vector<Opened> opened() const {
        std::vector<Opened> out; std::ifstream f(ledger_, std::ios::binary);
        for (std::string l; std::getline(f, l);) {
            std::vector<std::string> v(1); for (const char c : l) if (c == '\t') v.emplace_back(); else v.back() += c; if (v.size() != 7) continue;
            Opened o; const unsigned long long t = std::strtoull(v[0].c_str(), nullptr, 10); o.since.dwHighDateTime = static_cast<DWORD>(t >> 32); o.since.dwLowDateTime = static_cast<DWORD>(t); o.root = std::strtoul(v[1].c_str(), nullptr, 10); o.exe = files::wide(v[2]); o.family = files::wide(v[3]); o.appId = files::wide(v[4]); o.job = files::wide(v[6]);
            const char* p = v[5].c_str(); for (char* e = nullptr; *p; p = *e ? e + 1 : e) { const unsigned long long h = std::strtoull(p, &e, 10); if (e == p) break; o.before.insert(h); } out.push_back(o);
        }
        return out;
    }
    static bool within(unsigned long pid, const std::wstring& job) {  // 부모가 먼저 끝나도 묶음은 남는다
        const HANDLE j = OpenJobObjectW(JOB_OBJECT_QUERY, FALSE, job.c_str()), p = j ? OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid) : nullptr; BOOL in = FALSE; if (p) { IsProcessInJob(p, j, &in); CloseHandle(p); } if (j) CloseHandle(j); return in != FALSE;
    }
    // 켠 것과 이어지는 창인가: 켤 때 없던 창이고, 그 프로그램의 창이거나 켠 쪽이 낳은 프로세스의 창이다
    static bool follows(const pcwin::WinInfo& i, const Opened& o) {
        if (o.before.count(i.w.handle)) return false;
        const std::wstring family = pcwin::lowerW(i.family), id = o.family.empty() && o.appId.empty() ? std::wstring() : pcwin::lowerW(pcwin::windowAppId(reinterpret_cast<HWND>(i.w.handle)));
        return (!o.exe.empty() && exeName(i.path) == o.exe) || (!o.family.empty() && (family == o.family || id.rfind(o.family + L"!", 0) == 0)) || (!o.appId.empty() && id == o.appId) || pcwin::launchedBy(i.w.pid, o.root, o.since) || (!o.job.empty() && within(i.w.pid, o.job));
    }
    bool ours(const pcwin::WinInfo& i) const { for (const Opened& o : opened()) if (follows(i, o)) return true; return false; }
    bool mine(unsigned long long h) const { if (h) for (const auto& i : pcwin::openWindows()) if (i.w.handle == h) return !ours(i); return true; }  // 사용자의 창인가. 모르는 창도 그렇다
    // 앱이 단축키로 연 탭(+1)과 닫은 탭(-1). again: 닫은 탭을 다시 연 것이다
    void tab(const std::wstring& exe, int n, bool again = false) const { std::ofstream(ledger_, std::ios::binary | std::ios::app) << "tab\t" + files::utf8(exe) + "\t" + std::to_string(n) + "\t" + (again ? "1" : "0") + "\n"; }
    // 앱이 깨끗한 메모장에 쓰고 난 뒤의 꼴. 글은 적지 않고 탭 수와 글자 수만 적는다
    void note(unsigned long long h, int tabs, int chars) const { std::ofstream(ledger_, std::ios::binary | std::ios::app) << "note\t" + std::to_string(h) + "\t" + std::to_string(tabs) + "\t" + std::to_string(chars) + "\n"; }
    std::vector<std::vector<std::string>> marks(const char* kind) const {
        std::vector<std::vector<std::string>> out; std::ifstream f(ledger_, std::ios::binary); for (std::string l; std::getline(f, l);) { std::vector<std::string> v(1); for (const char c : l) if (c == '\t') v.emplace_back(); else v.back() += c; if (v.size() == 4 && v[0] == kind) out.push_back(v); } return out;
    }
    long long opens(const std::wstring& exe) const { long long n = 0; for (const Opened& o : opened()) n += o.exe == exe; for (const auto& m : marks("tab")) if (files::wide(m[1]) == exe) n += std::atoi(m[2].c_str()); return n; }
    long long shut(const std::wstring& exe) const { long long n = 0; for (const auto& m : marks("tab")) if (files::wide(m[1]) == exe) n += m[2] == "-1" ? 1 : m[3] == "1" ? -1 : 0; return n; }  // 앱이 닫고 아직 다시 열지 않은 탭
    // 앱이 쓰고 난 그대로인가. 탭이 준 것은 도구가 하나씩 닫는 중이다. 는 것은 되살아난 것이다
    bool wrote(unsigned long long h, int tabs, int chars) const { const auto v = marks("note"); for (auto m = v.rbegin(); m != v.rend(); ++m) if (std::strtoull((*m)[1].c_str(), nullptr, 10) == h) { const int t = std::atoi((*m)[2].c_str()), c = std::atoi((*m)[3].c_str()); return tabs == t ? c >= 0 && chars == c : tabs > 0 && tabs < t; } return false; }
    // 되살아난 탭이나 글이 섞이지 않은 창인가. 브라우저는 시험의 창에 든 탭의 수가 그 브라우저로 연 수와 꼭 같아야 한다. 막 켜진 때를 보지 않게 부르는 쪽이 두 번 본다
    // shortcut: 앱이 탭을 여닫는 길은 단축키만 안다(AppDesk). 단추로 여닫는 일이 생기면 그것도 적는다
    bool clean(HWND h) const {
        const std::wstring exe = exeOf(h); if (exe == L"notepad.exe") { const int tabs = tabCount(h), chars = noteChars(h); return freshNote(tabs, chars, noteSizes(root_)) || wrote(reinterpret_cast<unsigned long long>(h), tabs, chars); } if (!browser(exe)) return true;
        const auto all = opened(); int tabs = 0; for (const auto& i : pcwin::openWindows()) { if (exeName(i.path) != exe || std::none_of(all.begin(), all.end(), [&](const Opened& o) { return follows(i, o); })) continue; const int n = tabCount(reinterpret_cast<HWND>(i.w.handle)); if (n < 0) return false; tabs += n; }
        return steady(exe, tabs, opens(exe));  // 연 수는 탭을 센 뒤에 읽는다. 켜기 전에 적으므로 탭이 앞설 수 없다
    }
    static bool whole(int tabs, long long opens) { return tabs > 0 && tabs == opens; }
    // 한 번이라도 연 수보다 많았던 브라우저는 그 부탁이 끝날 때까지 시험의 것으로 보지 않는다. 같은 브라우저를 다시 부른 뒤에야 옛 탭이 한꺼번에 들어오기도 한다
    bool steady(const std::wstring& exe, int tabs, long long opens) const { std::lock_guard<std::mutex> lk(m_); if (tabs > opens) lost_.insert(exe); return !lost_.count(exe) && whole(tabs, opens); }
    bool settled(unsigned long long h) const { const HWND w = reinterpret_cast<HWND>(h); if (!clean(w)) return false; Sleep(400); return clean(w); }
private:
    fs::path ledger_; std::wstring root_; mutable std::mutex m_; mutable std::set<std::wstring> lost_;
};
// 앱 안에서 하기의 손. 제품과 똑같이 누르고, 앱이 스스로 여닫은 탭과 새 문서를 목록에 적는다. 적지 않으면 되살아난 사용자의 탭과 가를 수 없다
class AppDesk : public inappwin::Desk {
public:
    explicit AppDesk(std::shared_ptr<const Users> u) : users_(std::move(u)) {}
    inapp::Window open(const pc::Target& t) override { auto w = inappwin::Desk::open(t); at_ = w.open ? reinterpret_cast<HWND>(w.handle) : nullptr; base_ = -1; news_ = 0; return w; }
    std::string ready(const std::function<bool()>& over) override { const std::string s = inappwin::Desk::ready(over); if (s.empty() && at_ && exeOf(at_) == L"notepad.exe" && users_->clean(at_)) base_ = tabCount(at_); return s; }
    bool keys(const inapp::Window& w, inapp::Keys k) override {
        const HWND h = reinterpret_cast<HWND>(w.handle); const std::wstring exe = exeOf(h); const bool again = k.mods == (inapp::kCtrl | inapp::kShift) && k.vk == 'T', ctrl = k.mods == inapp::kCtrl;
        if (exe == L"notepad.exe" && ctrl && k.vk == 'N') ++news_;
        if (!Users::browser(exe)) return inappwin::Desk::keys(w, k);
        if (again && users_->shut(exe) < 1) return false;  // 앱이 닫은 탭이 없으면 사용자가 전에 닫은 탭이 열린다
        if (again || (ctrl && k.vk == 'T')) users_->tab(exe, 1, again);  // 누르기 전에 적는다. 탭이 연 수를 앞서면 되살아난 것으로 본다
        const bool shuts = ctrl && k.vk == 'W'; const int had = shuts ? tabCount(h) : -1; const bool ok = inappwin::Desk::keys(w, k);
        for (int i = 0; had > 0 && i < 20; ++i) { Sleep(100); if ((IsWindow(h) && IsWindowVisible(h) ? tabCount(h) : 0) == had - 1) { users_->tab(exe, -1); break; } }  // 정말 닫힌 것만 적는다
        return ok;
    }
    void rest() override {  // 일이 끝났다. 시작할 때 깨끗했고, 사람이 만지지 않았고, 탭이 앱이 연 만큼만 늘었을 때만 적는다
        if (at_ && base_ >= 0 && !touched() && IsWindow(at_)) { Sleep(300); if (const int n = tabCount(at_); n == (base_ ? base_ + news_ : 0)) users_->note(reinterpret_cast<unsigned long long>(at_), n, noteChars(at_)); }
        at_ = nullptr; inappwin::Desk::rest();
    }
private:
    std::shared_ptr<const Users> users_; HWND at_ = nullptr; int base_ = -1, news_ = 0;
};
constexpr const wchar_t* kOpened = L"trial-opened.txt";  // 자료 폴더의 "켠 것" 목록(Users)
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
// 창과 소리 없이 하는 연습(--trial-quiet)에서 되는 일. 잠그기·끄기·절전은 시험에서 마지막 한 걸음이 가짜다(main.cpp)
inline bool quietAction(pc::Action a) {
    using A = pc::Action;
    for (A x : {A::Search, A::FindFile, A::FindRecent, A::FileCopy, A::FileMove, A::FileRename, A::FileMkdir, A::FileNew, A::FileAppend, A::FileWrite, A::FileZip, A::FileUnzip, A::FileTrash, A::SysTime, A::SysBattery, A::SysDisk, A::SysMemory, A::SysRead, A::FileCount, A::RemindAdd, A::RemindList, A::RemindDelete, A::DocRead, A::DocAsk, A::DocPair, A::PcLock, A::PcOff, A::PcSleep}) if (a == x) return true;
    return false;
}
// 실행 직전에 막을 까닭. 막지 않으면 빈 글
inline std::string refusal(pc::Action a, const pc::Target& t, bool quiet, const std::function<bool(unsigned long long)>& userWindow, const std::function<bool(unsigned long long)>& settled = [](unsigned long long) { return true; }) {
    if (quiet && !quietAction(a)) return "창 없는 연습이라 하지 않았어.";
    if (a == pc::Action::SteamPlay || (a == pc::Action::Launch && bannedApp(t.label, t.path)) || (a == pc::Action::AppDo && bannedApp(t.title, t.path))) return "시험에서 켜지 않는 앱이야.";
    if ((a == pc::Action::WindowClose || a == pc::Action::Read) && userWindow(t.window)) return "시험이 연 창이 아니라서 건드리지 않았어.";
    if (a == pc::Action::AppQuit) {  // Windows 에 딸린 앱만, 그 앱의 창이 모두 시험이 연 것일 때만 끝낸다
        const std::string p = pc::lowerAscii(t.path); std::istringstream all(t.to); int n = 0;
        for (std::string r; all >> r; ++n) if (const unsigned long long h = pc::windowOf(r).window; userWindow(h) || !settled(h)) return "시험이 연 창이 아니라서 건드리지 않았어.";
        if (!n || (p.rfind("package:microsoft.", 0) != 0 && p.find("\\windows\\") == std::string::npos)) return "시험이 켠 앱인지 알 수 없어서 끝내지 않았어.";
    }
    if (a == pc::Action::AppDo && t.window && userWindow(t.window)) return "시험이 연 창이 아니라서 건드리지 않았어.";
    if (a == pc::Action::WindowPair && (userWindow(t.window) || userWindow(pc::windowOf(t.to).window))) return "시험이 연 창이 아니라서 옮기지 않았어.";
    if ((a == pc::Action::WindowClose || a == pc::Action::Read) && !settled(t.window)) return "되살아난 탭이나 글이 있을 수 있는 창이라 건드리지 않았어.";
    return {};
}

// 한 일을 한 줄씩 적는다(시험 도구가 읽는다). 창 제목과 파일 이름이 들어 있어 자료 폴더 밖으로 내지 않는다
class Trace {
public:
    explicit Trace(fs::path file) : file_(std::move(file)) {}
    void add(const std::string& act, const pc::Target& t, const pc::Done& d, long long ms, bool guard, const std::string& words = {}) {  // words: 모델이 낸 찾을 말(웹 검색만)
        const auto s = [](const char* k, const std::string& v) { return std::string(",\"") + k + "\":\"" + jsonEscape(v) + "\""; };
        std::lock_guard<std::mutex> lk(m_);
        std::ofstream(file_, std::ios::binary | std::ios::app) << "{\"act\":\"" + jsonEscape(act) + "\"" + s("label", t.label) + s("path", t.path) + s("title", t.title) + s("to", t.to) + ",\"fail\":" + std::to_string(static_cast<int>(d.fail)) +
            s("detail", d.detail) + (words.empty() ? "" : s("words", words)) + ",\"ms\":" + std::to_string(ms) + ",\"guard\":" + (guard ? "true" : "false") + "}\n";
    }
private:
    std::mutex m_; fs::path file_;
};

// 앱이 꺼지지 않고 다음 부탁으로 가져갈 수 있는 것 가운데 파일에 없는 것. 시험 도구가 처음 켰을 때의 것과 견준다(CommandContext)
template <class C> std::string leftover(C& c, bool doc, bool video) {  // doc, video: 열어 둔 문서와 마지막에 튼 영상을 들고 있는가
    const auto w = c.watch.settings(); std::lock_guard<std::mutex> lk(c.mu); const auto n = [](size_t x) { return std::to_string(x); };
    return "더빙=" + n(c.dub.on) + " 아바타=" + n(c.avatarOn) + " 지켜보기=" + n(w.on) + n(w.pc) + n(w.chat) + " 앞대화=" + n(c.earlier.size()) + " 켠묶음=" + n(c.active.size()) + " 연화면=" + n(!c.placeLast.url.empty()) + " 정리계획=" + n(c.tidyAsk.has_value()) + " 할일물음=" + n(c.choreAsked) + " 묶음물음=" + n(c.bundleAsk.has_value()) + " 본앱=" + n(c.watch.seen().size()) + " 문서=" + n(doc) + " 영상=" + n(video);
}
constexpr const wchar_t* kWipe = L"trial-wipe.txt";  // 시험 도구가 자료 폴더에 두면, 앱이 메모리에만 있는 것을 비우고 지운다
// 제품의 명령으로는 지울 수 없는 것을 비운다. 켜고 끔(더빙, 아바타, 지켜보기)은 그대로 두므로 바뀌었으면 앱을 새로 켜야 한다
template <class C> void wipe(C& c) {
    std::lock_guard<std::mutex> lk(c.mu); c.placeLast = {}; c.placeAsk.reset(); c.tidyAsk.reset(); c.bundleAsk.reset(); c.waitAsk.reset(); c.plan.reset(); c.active.clear(); c.sources.clear(); c.lastError.clear(); c.watchAsk = 0; c.choreAsked = c.fmBundleTold = false;
}
// 밖으로 나간 요청이 도는 중인가. 연결 갱신도 여기로 간다. 시험 도구는 이것이 없을 때만 앱을 끈다
struct CountedWeb : chatgpt::WinHttpWeb {
    std::atomic<int> out{0};
    struct Out { std::atomic<int>& n; explicit Out(std::atomic<int>& x) : n(x) { ++n; } ~Out() { --n; } };
    HttpResponse send(const std::string& m, const std::string& u, const std::string& h, const std::string& b) override { const Out o(out); return WinHttpWeb::send(m, u, h, b); }
    HttpResponse stream(const std::string& m, const std::string& u, const std::string& h, const std::string& b, Flow& f) override { const Out o(out); return WinHttpWeb::stream(m, u, h, b, f); }
};

// 화면 잠그기의 마지막 한 걸음. 진짜로 하기로 했을 때도 한 번만 잠그고, 그 뒤와 그 밖의 모든 때는 적기만 한다
inline std::function<bool()> lockOnce(bool real, std::function<bool()> lock, std::function<void(bool)> told) {
    return [left = std::make_shared<std::atomic<bool>>(real), lock = std::move(lock), told = std::move(told)] { const bool ok = !left->exchange(false) || lock(); told(ok); return ok; };
}

struct Guard : pc::Executor {
    Guard(std::shared_ptr<pc::Executor> b, std::shared_ptr<Trace> t, bool q, std::function<bool(unsigned long long)> u) : base(std::move(b)), trace(std::move(t)), quiet(q), userWindow(std::move(u)) {}
    std::function<bool(unsigned long long)> settled = [](unsigned long long) { return true; }; std::function<std::string(const std::wstring&)> opening = [](const std::wstring&) { return std::string(); };  // opening: 앱이나 설정 화면을 켜기 직전. 켜면 안 되면 까닭을 돌려준다
    std::function<std::string()> searched = [] { return std::string(); };  // 지금 하는 웹 검색에서 모델이 낸 찾을 말. 나가는 글(path)과 다를 수 있다
    std::shared_ptr<pc::Executor> base; std::shared_ptr<Trace> trace; bool quiet; std::function<bool(unsigned long long)> userWindow;
    bool supports(pc::Action a) const override { return base->supports(a); }
    pc::Found find(pc::Action a, const std::string& w) override { return base->find(a, w); }
    pc::Done run(pc::Action a, const pc::Target& t) override {
        std::string no = refusal(a, t, quiet, userWindow, settled); if (no.empty() && (a == pc::Action::Launch || a == pc::Action::CalendarAdd || (a == pc::Action::AppDo && !t.window))) no = opening(files::wide(t.path)); if (no.empty() && a == pc::Action::SettingsOpen) no = opening(L"ms-settings:"); const auto t0 = std::chrono::steady_clock::now();
        const pc::Done d = no.empty() ? base->run(a, t) : pc::Done{pc::Failure::NoPermission, no};
        trace->add(pc::actionCode(a), t, d, std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - t0).count(), !no.empty(), a == pc::Action::Search ? searched() : std::string());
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
