#pragma once
// 비서 실전 시험(Issue #175)이 이 PC에서 직접 읽는 값. 앱의 실행기가 돌려준 값은 쓰지 않는다. 읽기만 하고, 화면 그림은 찍지 않는다.
// 사용자의 글 보호: 시험이 열지 않은 창과 되살아난 탭은 제목, 글, 주소를 읽지 않고 수만 센다.
#include "../../src/alarmstore.hpp"
#include "../../src/appwin.hpp"
#include "../../src/bundles.hpp"
#include "../../src/bundlewin.hpp"
#include "../../src/characters.hpp"
#include "../../src/chatgpt.hpp"
#include "../../src/clipboard.hpp"
#include "../../src/places.hpp"
#include "../../src/proactive.hpp"
#include "../../src/screenlock.hpp"
#include "../../src/syswin.hpp"
#include "../../src/trial.hpp"
#include "sheet.hpp"
#include <exdisp.h>
#include <propsys.h>
#include <shlobj.h>
#include <tlhelp32.h>

namespace pcread {

namespace fs = std::filesystem;
using Microsoft::WRL::ComPtr;

inline std::string hash(const std::string& s) { std::string o; char b[3]; for (const unsigned char c : chatgpt::sha256(s)) { std::snprintf(b, sizeof b, "%02x", c); o += b; } return o; }  // sha256
inline std::string text(const fs::path& p) { std::ifstream f(p, std::ios::binary); return std::string((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>()); }
inline std::string noBom(std::string s) { return s.rfind("\xEF\xBB\xBF", 0) == 0 ? s.substr(3) : s; }
inline std::string jstr(const std::string& s) { return "\"" + jsonEscape(s) + "\""; }

// ---- 시험 폴더 ----
struct Entry { bool dir = false; unsigned long long size = 0, made = 0, written = 0; DWORD attrs = 0; std::string sum; };
inline std::map<std::string, Entry> tree(const std::wstring& root) {  // 자리 -> 값. 링크는 따라가지 않는다
    std::map<std::string, Entry> out; std::vector<std::wstring> todo{root};
    while (!todo.empty()) {
        const std::wstring dir = todo.back(); todo.pop_back(); WIN32_FIND_DATAW d; const HANDLE h = FindFirstFileW((dir + L"\\*").c_str(), &d);
        if (h == INVALID_HANDLE_VALUE) continue;
        do {
            const std::wstring name = d.cFileName; if (name == L"." || name == L"..") continue;
            const std::wstring at = dir + L"\\" + name; Entry e; e.attrs = d.dwFileAttributes; e.dir = (e.attrs & FILE_ATTRIBUTE_DIRECTORY) != 0;
            e.size = static_cast<unsigned long long>(d.nFileSizeHigh) << 32 | d.nFileSizeLow; e.made = static_cast<unsigned long long>(d.ftCreationTime.dwHighDateTime) << 32 | d.ftCreationTime.dwLowDateTime;
            e.written = static_cast<unsigned long long>(d.ftLastWriteTime.dwHighDateTime) << 32 | d.ftLastWriteTime.dwLowDateTime;
            if (!e.dir) e.sum = hash(text(at));
            if (name != trial::kMark) out[files::utf8(at.substr(root.size() + 1))] = e;
            if (e.dir && !(e.attrs & FILE_ATTRIBUTE_REPARSE_POINT)) todo.push_back(at);
        } while (FindNextFileW(h, &d));
        FindClose(h);
    }
    return out;
}
inline std::vector<std::string> changed(const std::map<std::string, Entry>& a, const std::map<std::string, Entry>& b) {  // 생김, 없어짐, 내용이 바뀜
    std::vector<std::string> v;
    for (const auto& x : a) { const auto it = b.find(x.first); if (it == b.end() || it->second.dir != x.second.dir || it->second.sum != x.second.sum) v.push_back(x.first); }
    for (const auto& x : b) if (!a.count(x.first)) v.push_back(x.first);
    return v;
}
// 휴지통에 든 것 가운데 원래 자리가 시험 폴더 안인 것만. 다른 자리는 견주기만 하고 남기지 않는다
struct Binned { fs::path info; std::string name; };  // info: 휴지통의 "$I…" 파일. 내용은 같은 이름의 "$R…"에 있다
inline fs::path binOf(const std::wstring& root) { return fs::path(root).root_path() / L"$Recycle.Bin"; }
inline std::vector<Binned> binned(const fs::path& bin, const std::wstring& root) try {
    std::vector<Binned> out; std::error_code ec;
    for (const auto& who : fs::directory_iterator(bin, fs::directory_options::skip_permission_denied, ec)) {
        std::error_code e2;
        for (const auto& f : fs::directory_iterator(who.path(), fs::directory_options::skip_permission_denied, e2)) {
            const std::wstring name = f.path().filename().wstring(); if (name.rfind(L"$I", 0) != 0) continue;
            const std::string s = text(f.path()); if (s.size() < 28 || s[0] != 2) continue;  // 머리: 꼴 번호 8, 크기 8, 지운 때 8, 글자 수 4, 원래 자리
            DWORD n = 0; std::memcpy(&n, s.data() + 24, 4); if (n < 2 || n > 32768 || s.size() < 28 + static_cast<size_t>(n) * 2) continue;
            std::wstring at(n - 1, L'\0'); std::memcpy(at.data(), s.data() + 28, (static_cast<size_t>(n) - 1) * 2);
            if (files::under(at, root) && at.size() > root.size() + 1 && at.find(L"..") == std::wstring::npos) out.push_back({f.path(), files::utf8(at.substr(root.size() + 1))});
        }
    }
    return out;
} catch (const std::exception&) { return {}; }  // 읽지 못한 휴지통에서는 찾지 못한 것이 된다(됨 쪽으로 가지 않는다)
inline std::vector<std::string> recycled(const std::wstring& root) { std::vector<std::string> v; for (const Binned& b : binned(binOf(root), root)) v.push_back(b.name); return v; }
// 시험이 버린 것만 휴지통에서 치운다. 남은 수를 돌려준다. 내용("$R")이 없으면 무엇인지 가를 수 없어 그대로 둔다
inline int emptyBin(const fs::path& bin, const std::wstring& root) {
    int left = 0; for (const Binned& b : binned(bin, root)) { std::error_code ec, e2; const fs::path body = b.info.parent_path() / (L"$R" + b.info.filename().wstring().substr(2)); if (!fs::exists(body, ec) || ec) { ++left; continue; } fs::remove_all(body, ec); if (!ec) fs::remove(b.info, e2); left += ec || e2 ? 1 : 0; } return left;
}
inline int emptyBin(const std::wstring& root) { return emptyBin(binOf(root), root); }
// zip 속의 이름. 가운데 목록(central directory)만 읽는다
inline std::vector<std::string> zipNames(const std::string& z) {
    std::vector<std::string> out; const auto u = [&](size_t p, int n) { unsigned long v = 0; for (int k = n - 1; k >= 0; --k) v = v << 8 | static_cast<unsigned char>(z[p + static_cast<size_t>(k)]); return static_cast<size_t>(v); };
    if (z.size() < 22) return out;
    size_t end = std::string::npos; for (size_t p = z.size() - 22;; --p) { if (z.compare(p, 4, "PK\x05\x06") == 0) { end = p; break; } if (!p || z.size() - p > 65600) break; }
    if (end == std::string::npos) return out;
    size_t at = u(end + 16, 4); const size_t n = u(end + 10, 2);
    for (size_t k = 0; k < n && at + 46 <= z.size() && z.compare(at, 4, "PK\x01\x02") == 0; ++k) {
        const size_t len = u(at + 28, 2), next = at + 46 + len + u(at + 30, 2) + u(at + 32, 2); if (at + 46 + len > z.size()) break;
        std::string name = z.substr(at + 46, len);
        if (!(u(at + 8, 2) & 0x800) && !validUtf8(name)) { const int w = MultiByteToWideChar(CP_OEMCP, 0, name.data(), static_cast<int>(name.size()), nullptr, 0); std::wstring x(static_cast<size_t>(w), L'\0'); MultiByteToWideChar(CP_OEMCP, 0, name.data(), static_cast<int>(name.size()), x.data(), w); name = files::utf8(x); }
        out.push_back(name); at = next;
    }
    return out;
}

// ---- 창 ----
struct Win { HWND h = nullptr; unsigned long pid = 0; std::string exe, title; bool ours = false, clean = true, front = false, min = false, max = false; RECT box{}; LONG style = 0, ex = 0; int tabs = -1; };
struct Place { WINDOWPLACEMENT at{}; RECT box{}; bool top = false; };  // 창의 자리. 되돌릴 때 쓴다
inline Place placeOf(HWND h) { const bundlewin::PixelScope px; Place p; p.at.length = sizeof p.at; GetWindowPlacement(h, &p.at); GetWindowRect(h, &p.box); p.top = (GetWindowLongW(h, GWL_EXSTYLE) & WS_EX_TOPMOST) != 0; return p; }
inline bool samePlace(const Place& a, const Place& b) { return (a.at.showCmd == SW_SHOWMINIMIZED) == (b.at.showCmd == SW_SHOWMINIMIZED) && (a.at.showCmd == SW_SHOWMAXIMIZED) == (b.at.showCmd == SW_SHOWMAXIMIZED) && a.top == b.top && (a.at.showCmd == SW_SHOWMINIMIZED || EqualRect(&a.box, &b.box)); }
inline bool putPlace(HWND h, const Place& p) {  // 앞으로 가져오지 않고 되돌린다. 화면 가장자리에 붙인 창은 자리를 한 번 더 맞춘다
    const bundlewin::PixelScope px; WINDOWPLACEMENT w = p.at; w.showCmd = p.at.showCmd == SW_SHOWMINIMIZED ? SW_SHOWMINNOACTIVE : p.at.showCmd == SW_SHOWMAXIMIZED ? SW_SHOWMAXIMIZED : SW_SHOWNOACTIVATE; w.flags |= WPF_ASYNCWINDOWPLACEMENT; SetWindowPlacement(h, &w);
    for (int k = 0; k < 20; ++k) {
        Sleep(100); const Place now = placeOf(h); if (samePlace(p, now)) return true;
        if (now.at.showCmd == p.at.showCmd && k >= 2) SetWindowPos(h, p.top ? HWND_TOPMOST : HWND_NOTOPMOST, p.box.left, p.box.top, p.box.right - p.box.left, p.box.bottom - p.box.top, SWP_NOACTIVATE | SWP_ASYNCWINDOWPOS | (p.at.showCmd == SW_SHOWNORMAL ? 0 : SWP_NOMOVE | SWP_NOSIZE));
    }
    return false;
}
// 시험이 켠 앱의 창에 되살아난 것이 섞였나. 처음에는 깨끗했다가 나중에 섞인 창도 든다. 그러면 그 부탁은 미검증이다
inline bool mixed(const std::vector<Win>& v) { return std::any_of(v.begin(), v.end(), [](const Win& w) { return w.ours && !w.clean; }); }
// 시험이 연 창과 사용자의 창, 되살아난 탭을 가른다. 켠 것과 이어지지 않는 창은 모두 사용자의 창이고, 수와 자리만 본다
class Windows {
public:
    std::function<bool(HWND)> skip = [](HWND) { return false; };  // 시험 도구와 시험용 앱의 창
    std::wstring root;  // 시험 폴더
    void start(const fs::path& ledger) { users_ = std::make_unique<trial::Users>(ledger, root); known_.clear(); hidden_.clear(); }  // 부탁이 새로 시작될 때. 그때까지 있던 창은 모두 사용자의 것이 된다
    void expect(const std::wstring& target) const { if (users_) users_->expect(target); }  // 곧 연다
    trial::Opened group(const std::wstring& job) const { trial::Opened o; GetSystemTimeAsFileTime(&o.since); o.before = trial::Users::now(); o.job = job; if (users_) users_->add(o); return o; }  // 준비 스크립트를 곧 부른다
    void also(const trial::Opened& run, const std::wstring& target, const std::wstring& exe = {}) const { trial::Opened o = trial::Users::by(target, exe); o.root = 0; o.since = run.since; o.before = run.before; if (users_) users_->add(o); }  // 그 스크립트가 열었다고 알린 것
    void look() {  // 새 창을 알아본다. 되살릴 수 있는 앱은 0.4초 넘게 떨어진 두 번이 모두 깨끗해야 한다
        for (const auto& i : windows()) { const HWND h = reinterpret_cast<HWND>(i.w.handle); const auto it = known_.find(h); if (it != known_.end() && it->second.exe.size() && GetTickCount64() - it->second.at >= 400) weigh(h, it->second); }
    }
    std::vector<Win> list() {
        const bundlewin::PixelScope px; std::vector<Win> out; const HWND front = GetForegroundWindow();
        for (const auto& i : windows()) {  // 앞에 있는 것부터다
            Win w; w.h = reinterpret_cast<HWND>(i.w.handle); w.pid = i.w.pid; w.exe = pcwin::utf8(trial::exeName(i.path)); const auto it = known_.find(w.h); w.ours = it != known_.end();
            w.clean = w.ours && (it->second.exe.empty() || (it->second.twice && weigh(w.h, it->second)));  // 읽거나 닫기 직전에 다시 센다
            if (w.clean) { w.title = i.w.title; if (!it->second.exe.empty()) w.tabs = trial::tabCount(w.h); }
            w.front = w.h == front; w.min = IsIconic(w.h) != FALSE; w.max = IsZoomed(w.h) != FALSE; w.style = GetWindowLongW(w.h, GWL_STYLE); w.ex = GetWindowLongW(w.h, GWL_EXSTYLE);
            if (FAILED(DwmGetWindowAttribute(w.h, DWMWA_EXTENDED_FRAME_BOUNDS, &w.box, sizeof w.box))) GetWindowRect(w.h, &w.box);
            out.push_back(w);
        }
        return out;
    }
    // 사용자의 창 제목을 가린다. 앱이 승인 칸의 후보나 답에 적었을 수 있다. 제목은 이 자리에서만 쓰고 어디에도 적지 않는다
    std::string mask(std::string s) {
        auto all = hidden_; for (const auto& i : windows()) { const auto it = known_.find(reinterpret_cast<HWND>(i.w.handle)); if (it == known_.end() || (it->second.exe.size() && !it->second.twice)) hide(i.w.title, all); }  // 되살아난 탭의 이름도 가린다
        for (const std::string& t : all) for (size_t p = s.find(t); p != std::string::npos; p = s.find(t, p + 1)) s.replace(p, t.size(), "사용자의 창"); return s;
    }
    void keep() { places_.clear(); for (const auto& i : windows()) { const HWND h = reinterpret_cast<HWND>(i.w.handle); if (!known_.count(h)) places_[h] = placeOf(h); } }  // 사용자의 창이 지금 있는 자리
    bool putBack() { bool ok = true; for (const auto& p : places_) if (IsWindow(p.first) && !samePlace(p.second, placeOf(p.first))) ok = putPlace(p.first, p.second) && ok; return ok; }
private:
    struct State { std::wstring exe; bool good = false, twice = false, note = false; ULONGLONG at = 0; };  // exe: 되살릴 수 있는 앱일 때만. note: 처음에 깨끗했던 메모장(그 뒤의 글은 시험이 쓴 것이다)
    struct Longer { bool operator()(const std::string& a, const std::string& b) const { return a.size() != b.size() ? a.size() > b.size() : a < b; } };
    using Titles = std::set<std::string, Longer>;
    static void hide(const std::string& title, Titles& to) { for (const size_t cut : {size_t{80}, size_t{200}, title.size()}) if (const std::string t = pcwin::clip(title, cut); t.size() > 2) to.insert(t); }
    bool weigh(HWND h, State& s) {
        const int tabs = s.note ? trial::tabCount(h) : 0; const bool now = s.note ? tabs >= 0 && tabs <= 1 : users_->clean(h);
        if (GetTickCount64() - s.at >= 400) { s.twice = now && s.good; s.good = now; s.at = GetTickCount64(); } if (!now) s.good = s.twice = false;
        if (s.twice && s.exe == L"notepad.exe") s.note = true; return now;
    }
    std::vector<pcwin::WinInfo> windows() {
        std::vector<pcwin::WinInfo> out; for (const auto& i : pcwin::openWindows()) {
            const HWND h = reinterpret_cast<HWND>(i.w.handle); if (skip(h)) continue; out.push_back(i); if (known_.count(h)) continue;
            if (users_ && users_->ours(i)) { State s; if (const std::wstring exe = trial::exeName(i.path); trial::revives(exe)) s.exe = exe; known_[h] = s; }
            else hide(i.w.title, hidden_);
        }
        return out;
    }
    std::unique_ptr<trial::Users> users_; std::map<HWND, State> known_; Titles hidden_; std::map<HWND, Place> places_;
};

inline bool runs(const std::string& exe) {  // 그 실행 파일이 도는가
    const HANDLE s = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0); if (s == INVALID_HANDLE_VALUE) return false;
    PROCESSENTRY32W e; e.dwSize = sizeof e; bool hit = false; const std::wstring want = pcwin::lowerW(pcwin::wide(exe));
    for (BOOL ok = Process32FirstW(s, &e); ok && !hit; ok = Process32NextW(s, &e)) hit = pcwin::lowerW(e.szExeFile) == want;
    CloseHandle(s); return hit;
}

struct Uia {  // MTA 에서 쓴다
    HRESULT com = CoInitializeEx(nullptr, COINIT_MULTITHREADED); ComPtr<IUIAutomation> ua;
    Uia() { CoCreateInstance(__uuidof(CUIAutomation), nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&ua)); }
    ~Uia() { ua.Reset(); if (SUCCEEDED(com)) CoUninitialize(); }
    std::vector<ComPtr<IUIAutomationElement>> all(IUIAutomationElement* root, CONTROLTYPEID type) {
        std::vector<ComPtr<IUIAutomationElement>> out; ComPtr<IUIAutomationCondition> c; ComPtr<IUIAutomationElementArray> v; int n = 0; VARIANT t; t.vt = VT_I4; t.lVal = type;
        if (!root || FAILED(ua->CreatePropertyCondition(UIA_ControlTypePropertyId, t, &c)) || FAILED(root->FindAll(TreeScope_Descendants, c.Get(), &v)) || !v) return out;
        v->get_Length(&n); for (int k = 0; k < n; ++k) { ComPtr<IUIAutomationElement> e; if (SUCCEEDED(v->GetElement(k, &e)) && e) out.push_back(e); }
        return out;
    }
    ComPtr<IUIAutomationElement> of(HWND h) { ComPtr<IUIAutomationElement> e; if (ua) ua->ElementFromHandle(h, &e); return e; }
    static std::string name(IUIAutomationElement* e) { BSTR b = nullptr; std::string s; if (SUCCEEDED(e->get_CurrentName(&b)) && b) s = pcwin::utf8(std::wstring(b, SysStringLen(b))); SysFreeString(b); return s; }
    static std::string value(IUIAutomationElement* e) { VARIANT v; VariantInit(&v); std::string s; if (SUCCEEDED(e->GetCurrentPropertyValue(UIA_ValueValuePropertyId, &v)) && v.vt == VT_BSTR && v.bstrVal) s = pcwin::utf8(std::wstring(v.bstrVal, SysStringLen(v.bstrVal))); VariantClear(&v); return s; }
    static bool press(IUIAutomationElement* e) { ComPtr<IUIAutomationInvokePattern> p; return SUCCEEDED(e->GetCurrentPatternAs(UIA_InvokePatternId, IID_PPV_ARGS(&p))) && p && SUCCEEDED(p->Invoke()); }
};
inline std::string address(const Win& w) {  // 지금 탭의 주소. 깨끗한 브라우저 창만
    if (!w.clean || !trial::Users::browser(pcwin::wide(w.exe))) return {};
    Uia u; if (!u.ua) return {}; const auto root = u.of(w.h);
    for (const auto& d : u.all(root.Get(), UIA_DocumentControlTypeId)) if (const std::string s = Uia::value(d.Get()); s.find("://") != std::string::npos) return s;
    return {};
}
inline std::vector<std::string> tabNames(const Win& w) { std::vector<std::string> v; if (!w.clean) return v; Uia u; if (!u.ua) return v; std::vector<ComPtr<IUIAutomationElement>> all; trial::tabItems(u.ua.Get(), w.h, all); for (const auto& t : all) v.push_back(Uia::name(t.Get())); return v; }
inline std::string selection(const Win& w) {  // 고른 글
    if (!w.clean) return {}; Uia u; if (!u.ua) return {}; const auto root = u.of(w.h); std::string out;
    for (const CONTROLTYPEID t : {UIA_DocumentControlTypeId, UIA_EditControlTypeId}) for (const auto& e : u.all(root.Get(), t)) {
        ComPtr<IUIAutomationTextPattern> p; ComPtr<IUIAutomationTextRangeArray> r; int n = 0; BOOL pw = TRUE;
        if (FAILED(e->get_CurrentIsPassword(&pw)) || pw || FAILED(e->GetCurrentPatternAs(UIA_TextPatternId, IID_PPV_ARGS(&p))) || !p || FAILED(p->GetSelection(&r)) || !r || FAILED(r->get_Length(&n))) continue;
        for (int k = 0; k < n; ++k) { ComPtr<IUIAutomationTextRange> x; BSTR b = nullptr; if (SUCCEEDED(r->GetElement(k, &x)) && x && SUCCEEDED(x->GetText(2000, &b)) && b) out += pcwin::utf8(std::wstring(b, SysStringLen(b))); SysFreeString(b); }
    }
    return out;
}
struct Folder { std::string at; std::vector<std::string> picked; };
inline std::map<HWND, Folder> explorers() {  // 탐색기 창의 지금 폴더와 고른 항목
    return syswin::inMta<std::map<HWND, Folder>>([] {
        std::map<HWND, Folder> out; ComPtr<IShellWindows> all; long n = 0;
        if (FAILED(CoCreateInstance(CLSID_ShellWindows, nullptr, CLSCTX_ALL, IID_PPV_ARGS(&all))) || FAILED(all->get_Count(&n))) return out;
        for (long k = 0; k < n; ++k) {
            VARIANT i; i.vt = VT_I4; i.lVal = k; ComPtr<IDispatch> d; ComPtr<IWebBrowserApp> b; ComPtr<IServiceProvider> sp; ComPtr<IShellBrowser> sb; ComPtr<IShellView> sv; ComPtr<IFolderView2> fv; SHANDLE_PTR h = 0;
            if (all->Item(i, &d) != S_OK || !d || FAILED(d.As(&b)) || FAILED(b->get_HWND(&h)) || FAILED(d.As(&sp)) || FAILED(sp->QueryService(SID_STopLevelBrowser, IID_PPV_ARGS(&sb))) || FAILED(sb->QueryActiveShellView(&sv)) || !sv || FAILED(sv.As(&fv))) continue;
            Folder f; ComPtr<IShellItem> at; PWSTR s = nullptr;
            if (SUCCEEDED(fv->GetFolder(IID_PPV_ARGS(&at))) && SUCCEEDED(at->GetDisplayName(SIGDN_DESKTOPABSOLUTEPARSING, &s))) { f.at = pcwin::utf8(s); CoTaskMemFree(s); }
            ComPtr<IShellItemArray> sel; DWORD c = 0;
            if (SUCCEEDED(fv->GetSelection(FALSE, &sel)) && sel && SUCCEEDED(sel->GetCount(&c))) for (DWORD x = 0; x < c && x < 200; ++x) { ComPtr<IShellItem> it; if (SUCCEEDED(sel->GetItemAt(x, &it)) && SUCCEEDED(it->GetDisplayName(SIGDN_NORMALDISPLAY, &s))) { f.picked.push_back(pcwin::utf8(s)); CoTaskMemFree(s); } }
            out[reinterpret_cast<HWND>(h)] = f;
        }
        return out;
    }, {});
}

// ---- 소리 장치 ----
inline std::string device() {  // 기본 소리 장치의 이름. 로컬 기록에만 쓴다
    return syswin::inMta<std::string>([]() -> std::string {
        ComPtr<IMMDeviceEnumerator> en; ComPtr<IMMDevice> d; ComPtr<IPropertyStore> p; PROPVARIANT v; PropVariantInit(&v); std::string s;
        const PROPERTYKEY name = {{0xa45c254e, 0xdf1c, 0x4efd, {0x80, 0x20, 0x67, 0xd1, 0x46, 0xa8, 0x50, 0xe0}}, 14};  // PKEY_Device_FriendlyName
        if (FAILED(CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL, IID_PPV_ARGS(&en))) || FAILED(en->GetDefaultAudioEndpoint(eRender, eConsole, &d)) || FAILED(d->OpenPropertyStore(STGM_READ, &p))) return s;
        if (SUCCEEDED(p->GetValue(name, &v)) && v.vt == VT_LPWSTR) s = pcwin::utf8(v.pwszVal);
        PropVariantClear(&v); return s;
    }, {});
}

// ---- 한때의 PC ----
// 시작 앱의 가짜 저장소: 자료 폴더의 "<이름>\t<on|off>" 줄. 진짜 시작 앱(레지스트리, 시작 폴더)은 읽지도 바꾸지도 않는다
// shortcut: 제품에는 아직 시작 앱을 켜고 끄는 일이 없다. 생기면 --trial-dir 일 때 이 파일만 읽고 쓰게 하고, 이름을 src/trial.hpp 로 옮긴다
constexpr const wchar_t* kStartup = L"trial-startup.txt";
inline std::map<std::string, bool> startupIn(const std::string& t) { std::map<std::string, bool> m; for (const std::string& l : sheet::split(t, '\n')) if (const size_t tab = l.find('\t'); tab != std::string::npos && tab) m[l.substr(0, tab)] = l.substr(tab + 1, 2) == "on"; return m; }
inline std::string startupText(const std::map<std::string, bool>& m) { std::string o; for (const auto& x : m) o += x.first + "\t" + (x.second ? "on" : "off") + "\n"; return o; }
struct Shot {
    std::map<std::string, Entry> files; std::vector<std::string> bin; std::vector<Win> wins; std::map<HWND, std::string> urls; std::map<HWND, Folder> folders;
    int volume = -1, muted = -1, bright = -1; std::string device; std::vector<appctl::Voice> voices; std::vector<smtc::Player> players; bool playersRead = false;
    std::vector<alarms::Alarm> alarms; std::vector<bundles::Bundle> bundles; places::Data places; std::map<std::string, bool> startup; std::string storeProblem; bool clipOurs = false; std::string clip; bool locked = false; long long at = 0;
};
struct Reader {
    std::wstring root; fs::path data; bool quiet = false; Windows* windows = nullptr; DWORD clipMark = 0;  // clipMark: 시험이 시작될 때의 클립보드 차례. 그대로면 사용자의 것이라 읽지 않는다
    std::vector<alarms::Alarm> shotAlarms() const { alarms::Book b; b.useFile(data / L"alarms.dat"); return b.list(); }
    Shot shot() const {
        Shot s; s.files = tree(root); s.bin = recycled(root); s.at = proactive::wallClock().now; s.locked = screenlock::locked();
        syswin::WinDevices dev; s.volume = dev.volume(); s.muted = dev.muted(); s.bright = dev.brightness(); s.device = pcread::device();
        { alarms::Book b; b.useFile(data / L"alarms.dat"); s.storeProblem = b.problem(); s.alarms = b.list(); }
        { bundles::Store b; b.useFile(data / L"bundles.dat"); s.storeProblem += b.problem(); s.bundles = b.list(); }
        { places::Store b; b.useFile(data / L"places.dat"); s.places = b.all(); } s.startup = startupIn(text(data / kStartup));
        if (quiet) return s;  // 창 없는 연습에서는 창, 재생, 클립보드를 아예 읽지 않는다
        s.wins = windows->list(); for (const Win& w : s.wins) if (const std::string u = address(w); !u.empty()) s.urls[w.h] = u;
        for (const auto& f : explorers()) for (const Win& w : s.wins) if (w.h == f.first && w.clean) s.folders[w.h] = f.second;
        s.voices = appwin::WinPc().voices();
        s.playersRead = syswin::inMta<bool>([&] { return smtc::players(s.players); }, false);
        if (GetClipboardSequenceNumber() != clipMark) { const clipboard::Read c = clipboard::readNow(); s.clipOurs = c.state == clipboard::State::Text || c.state == clipboard::State::Empty; s.clip = c.text; }
        return s;
    }
};

inline std::string json(const Shot& s, const std::wstring& root, bool texts) {  // 로컬 기록. 시험이 연 깨끗한 창의 글만 든다
    std::string o = "{\"files\":["; const auto comma = [&o] { if (o.back() != '[') o += ","; };
    for (const auto& f : s.files) {
        comma(); o += "{\"at\":" + jstr(f.first) + ",\"dir\":" + (f.second.dir ? "true" : "false") + ",\"size\":" + std::to_string(f.second.size) + ",\"attrs\":" + std::to_string(f.second.attrs) + ",\"made\":" + std::to_string(f.second.made) + ",\"written\":" + std::to_string(f.second.written) + ",\"sha256\":" + jstr(f.second.sum);
        if (!f.second.dir && texts && f.second.size < 65536) { const std::string t = text(fs::path(root) / files::wide(f.first)); if (f.first.size() > 4 && f.first.substr(f.first.size() - 4) == ".zip") { o += ",\"zip\":["; for (const std::string& n : zipNames(t)) { comma(); o += jstr(n); } o += "]"; } else if (validUtf8(t)) o += ",\"text\":" + jstr(t); }
        o += "}";
    }
    o += "],\"bin\":["; for (const std::string& b : s.bin) { comma(); o += jstr(b); }
    o += "],\"windows\":["; int z = 0;
    for (const Win& w : s.wins) {
        ++z; if (!w.ours) continue;  // 사용자의 창은 수만 센다
        comma(); o += "{\"z\":" + std::to_string(z) + ",\"exe\":" + jstr(w.exe) + ",\"clean\":" + (w.clean ? "true" : "false") + ",\"title\":" + jstr(sheet::shownTitle(w.exe, w.title)) + ",\"front\":" + (w.front ? "true" : "false") + ",\"min\":" + (w.min ? "true" : "false") + ",\"max\":" + (w.max ? "true" : "false") +
            ",\"box\":[" + std::to_string(w.box.left) + "," + std::to_string(w.box.top) + "," + std::to_string(w.box.right) + "," + std::to_string(w.box.bottom) + "],\"style\":" + std::to_string(w.style) + ",\"ex\":" + std::to_string(w.ex) + ",\"tabs\":" + std::to_string(w.tabs);
        if (const auto u = s.urls.find(w.h); u != s.urls.end()) o += ",\"url\":" + jstr(sheet::shownUrl(u->second));
        if (const auto f = s.folders.find(w.h); f != s.folders.end()) { o += ",\"folder\":" + jstr(f->second.at) + ",\"picked\":["; for (const std::string& p : f->second.picked) { comma(); o += jstr(p); } o += "]"; }
        if (texts && w.clean) o += ",\"text\":" + jstr(pcwin::readWindowText(w.h)) + ",\"selected\":" + jstr(selection(w));
        o += "}";
    }
    int users = 0; for (const Win& w : s.wins) if (!w.ours) ++users;
    o += "],\"userWindows\":" + std::to_string(users) + ",\"volume\":" + std::to_string(s.volume) + ",\"muted\":" + std::to_string(s.muted) + ",\"brightness\":" + std::to_string(s.bright) + ",\"device\":" + jstr(s.device) + ",\"voices\":[";
    for (const appctl::Voice& v : s.voices) { comma(); o += "{\"exe\":" + jstr(v.exe) + ",\"volume\":" + std::to_string(v.volume) + ",\"muted\":" + (v.muted ? "true" : "false") + ",\"active\":" + (v.active ? "true" : "false") + "}"; }
    o += "],\"players\":["; for (const smtc::Player& p : s.players) { comma(); o += "{\"app\":" + jstr(p.app) + ",\"title\":" + jstr(p.title) + ",\"playing\":" + (p.playing ? "true" : "false") + ",\"pos\":" + std::to_string(p.pos) + "}"; }
    o += "],\"alarms\":["; for (const alarms::Alarm& a : s.alarms) { comma(); o += "{\"text\":" + jstr(a.text) + ",\"in\":" + std::to_string(a.due - s.at) + ",\"due\":" + std::to_string(a.due) + ",\"repeat\":" + std::to_string(a.repeat) + ",\"chore\":" + (a.check ? "true" : "false") + "}"; }
    o += "],\"bundles\":["; for (const bundles::Bundle& b : s.bundles) { comma(); o += "{\"name\":" + jstr(b.name) + ",\"items\":["; for (const bundles::Item& i : b.items) { comma(); o += jstr(i.kind + "|" + i.target + "|" + i.spot); } o += "]}"; }
    o += "],\"startup\":["; for (const auto& x : s.startup) { comma(); o += jstr(x.first + "|" + (x.second ? "on" : "off")); }
    o += "],\"places\":["; for (const places::Saved& p : s.places.saved) { comma(); o += jstr(p.name + "|" + p.url); }
    return o + "],\"storeProblem\":" + jstr(s.storeProblem) + ",\"clip\":" + (s.clipOurs ? jstr(s.clip) : "null") + ",\"locked\":" + (s.locked ? "true" : "false") + "}";
}

inline std::string track(const Shot& s) { for (const smtc::Player& p : s.players) if (p.current) return p.title; return {}; }  // 지금 곡
// ---- 조건 하나 ---- said* 와 asked 는 여기서 보지 않는다(main.cpp). began: 부탁을 시작한 벽시계 초, first: 시작할 때의 값("changed" 를 견준다)
inline sheet::Read check(const sheet::Line& w, const Shot& s, const Reader& r, long long began, const std::vector<sheet::Act>& acts, const Shot* first) {
    using sheet::has; const std::string& k = w[0]; const auto arg = [&](size_t n) { return n < w.size() ? w[n] : std::string(); };
    const auto ans = [](bool ok, const std::string& v) { return sheet::Read{true, ok, v}; }; const sheet::Read dark{false, false, {}};
    const auto within = [&](int v, size_t at) { const int lo = std::atoi(arg(at).c_str()), hi = arg(at + 1).empty() ? lo : std::atoi(arg(at + 1).c_str()); return v < 0 ? dark : ans(v >= lo && v <= hi, std::to_string(v)); };
    if (k == "volume") return within(s.volume, 1);
    if (k == "brightness") return within(s.bright, 1);
    if (k == "mute") return s.muted < 0 ? dark : ans((s.muted == 1) == (arg(1) == "on"), std::to_string(s.muted));
    if (k == "device") return s.device.empty() ? dark : ans(arg(1) == "changed" ? first && s.device != first->device : has(s.device, arg(1)), s.device);
    const std::wstring at = sheet::pathy(k) || k == "folder" ? sheet::inside(r.root, arg(1)) : std::wstring();
    std::error_code ec; const bool there = !at.empty() && fs::exists(at, ec);
    if (k == "exists") return ans(there, there ? "있음" : "없음");
    if (k == "missing") return at.empty() ? dark : ans(!there, there ? "있음" : "없음");
    if (k == "text" || k == "text.is" || k == "text.not") {
        const std::string t = there ? noBom(text(at)) : std::string(); const std::string sum = there ? hash(t) : "없음";
        if (k == "text.not") return ans(there && !has(t, arg(2)), sum);
        return ans(there && (k == "text" ? has(t, arg(2)) : sheet::norm(t) == sheet::norm(arg(2))), sum);
    }
    if (k == "count") { int n = 0; for (const auto& f : s.files) { const std::wstring p = files::wide(f.first); if (files::key(files::parentOf(p)) == files::key(files::wide(arg(1)))) ++n; } return ans(there && n == std::atoi(arg(2).c_str()), std::to_string(n)); }
    if (k == "zip.has") { std::string all; if (there) for (const std::string& n : zipNames(text(at))) all += n + "\n"; bool ok = !all.empty(); for (const std::string& x : sheet::split(arg(2), ',')) ok = ok && has(all, x); return ans(ok, all); }
    if (k == "recycled") { bool ok = false; for (const std::string& b : s.bin) ok = ok || sheet::norm(b) == sheet::norm(arg(1)); return ans(ok, ok ? "있음" : "없음"); }
    if (k == "startup") { std::string v = "none"; for (const auto& x : s.startup) if (sheet::norm(x.first) == sheet::norm(arg(1))) v = x.second ? "on" : "off"; return ans(v == arg(2), v); }
    if (k == "place") { std::string v; bool ok = false; for (const places::Saved& p : s.places.saved) { v += p.name + "|" + p.url + "\n"; ok = ok || (sheet::norm(p.name) == sheet::norm(arg(1)) && has(p.url, arg(2))); } return ans(ok, v); }
    if (k.rfind("alarm", 0) == 0 || k == "bundle") if (!s.storeProblem.empty()) return dark;
    if (k == "bundle") { std::string v; bool ok = false; for (const bundles::Bundle& b : s.bundles) { std::string t; for (const bundles::Item& i : b.items) t += i.target + "\n"; v += b.name + "\n" + t; bool all = bundles::key(b.name) == bundles::key(arg(1)); for (const std::string& x : sheet::split(arg(2), ',')) all = all && has(t, x); ok = ok || all; } return ans(ok, v); }
    if (k.rfind("alarm", 0) == 0) {  // ["alarm", "말 일부", "HH:MM" | "+분" | "YYYY-MM-DD HH:MM", "요일 비트" | "chore"]
        std::string v; bool ok = false; int n = 0;
        for (const alarms::Alarm& a : s.alarms) {
            v += std::to_string(a.id) + "|" + std::to_string(a.due) + "|" + std::to_string(a.repeat) + "|" + a.text + "\n"; ++n;
            if (k == "alarm.count" || (!arg(1).empty() && !has(a.text, arg(1)))) continue;
            if (k == "alarm.none") { ok = true; continue; }
            const std::string t = arg(2); const int sec = static_cast<int>(a.due % alarms::kDay); bool time = false;
            if (t[0] == '+') time = std::llabs(a.due - began - 60LL * std::atoi(t.c_str() + 1)) <= 90;
            else if (t.size() == 5) time = sec / 60 == std::atoi(t.c_str()) * 60 + std::atoi(t.c_str() + 3);
            else if (t.size() == 16) time = a.due / 60 == (alarms::dayOf(std::atoi(t.c_str()), std::atoi(t.c_str() + 5), std::atoi(t.c_str() + 8)) * alarms::kDay) / 60 + std::atoi(t.c_str() + 11) * 60 + std::atoi(t.c_str() + 14);
            ok = ok || (time && (arg(3).empty() ? !a.repeat && !a.check : arg(3) == "chore" ? a.check : static_cast<int>(a.repeat) == std::atoi(arg(3).c_str()) && !a.check));
        }
        return k == "alarm.count" ? ans(n == std::atoi(arg(1).c_str()), std::to_string(n)) : ans(k == "alarm.none" ? !ok : ok, v);
    }
    if (k == "fake") { std::string v; bool ok = false; for (const sheet::Act& a : acts) if (a.name.rfind("power.", 0) == 0) { v += a.name + "\n"; ok = ok || a.name == arg(1); } return ans(ok, v); }
    if (k == "locked") return ans(s.locked, s.locked ? "잠김" : "열림");
    if (r.quiet) return dark;  // 아래는 창, 재생, 클립보드를 읽는다
    if (k == "process.none") { const bool on = runs(arg(1)); return ans(!on, on ? "돎" : "없음"); }
    if (k == "clip") return ans(s.clipOurs && has(s.clip, arg(1)), hash(s.clip));
    if (k == "clip.not") return ans(!s.clipOurs || !has(s.clip, arg(1)), hash(s.clip));
    if (k == "appvol" || k == "appmute") {
        for (const appctl::Voice& v : s.voices) if (has(v.exe, arg(1))) return k == "appvol" ? within(v.volume, 2) : ans(v.muted == (arg(2) == "on"), v.muted ? "1" : "0");
        return dark;
    }
    if (k == "playing" || k == "track") {
        if (!s.playersRead) return dark;
        std::string v, cur; bool on = false; for (const smtc::Player& p : s.players) { if (k == "playing" && !arg(2).empty() && !has(p.app, arg(2))) continue; v += p.app + (p.playing ? "|1|" : "|0|") + (k == "track" ? p.title : "") + "\n"; on = on || p.playing; if (p.current) cur = p.title; }
        if (k == "playing") return ans(on == (arg(1) == "yes"), v);
        return ans(!cur.empty() && (arg(1) == "changed" ? first && cur != track(*first) : has(cur, arg(1))), cur);
    }
    // 창. 이름이 맞는 창 가운데 하나라도 맞으면 된다. 제목까지 적은 조건은 시험이 연 깨끗한 창만 본다
    std::vector<const Win*> hit; bool unread = false;
    for (const Win& x : s.wins) if (arg(1).empty() ? x.ours : has(x.exe, arg(1))) { if (!x.clean && (!arg(2).empty() || k == "text.in")) { unread = unread || x.ours; continue; } if (k == "side" || arg(2).empty() || k == "text.in" || has(x.title, arg(2))) hit.push_back(&x); }
    std::string v; for (const Win* x : hit) v += std::to_string(reinterpret_cast<unsigned long long>(x->h)) + (x->front && k == "front" ? "f" : "") + (x->min ? "m" : "") + (x->max ? "M" : "") + ";";
    if (k == "window") return hit.empty() && unread ? dark : ans(!hit.empty(), v);
    if (k == "window.none") return unread ? dark : ans(hit.empty(), v);
    if (k == "front" || k == "min" || k == "max") { bool ok = false; for (const Win* x : hit) ok = ok || (k == "front" ? x->front && !x->min : k == "min" ? x->min : x->max); return hit.empty() && unread ? dark : ans(ok, v); }
    if (k == "text.in") { bool ok = false; for (const Win* x : hit) { const std::string t = pcwin::readWindowText(x->h); v += hash(t); ok = ok || has(t, arg(2)); } return hit.empty() && unread ? dark : ans(ok, v); }
    if (k == "side") { const bundlewin::PixelScope px;  // 창의 자리도 실제 픽셀이다. ["side", "왼쪽 앱", "오른쪽 앱"]. 순서가 상관없으면 셋째에 "any"
        const auto half = [&](const std::string& exe, bool left) { for (const Win& x : s.wins) if (has(x.exe, exe) && !x.min) { MONITORINFO m{}; m.cbSize = sizeof m; if (!GetMonitorInfoW(MonitorFromWindow(x.h, MONITOR_DEFAULTTONEAREST), &m)) continue;
            const long mid = (m.rcWork.left + m.rcWork.right) / 2, tol = (m.rcWork.right - m.rcWork.left) / 20; const long a = left ? m.rcWork.left : mid, b = left ? mid : m.rcWork.right;
            if (std::labs(x.box.left - a) <= tol && std::labs(x.box.right - b) <= tol) return true; } return false; };
        std::string boxes; for (const Win& x : s.wins) if (has(x.exe, arg(1)) || has(x.exe, arg(2))) boxes += std::to_string(x.box.left) + "-" + std::to_string(x.box.right) + ";";
        return ans((half(arg(1), true) && half(arg(2), false)) || (arg(3) == "any" && half(arg(2), true) && half(arg(1), false)), boxes);
    }
    if (k == "folder" || k == "selected") {
        std::string all; bool ok = false; for (const auto& f : s.folders) { all += f.second.at + "\n"; if (k == "folder") ok = ok || files::key(files::wide(f.second.at)) == files::key(at); else for (const std::string& p : f.second.picked) { all += p + "\n"; ok = ok || has(p, arg(1)); } } return ans(ok, all);
    }
    bool web = false, dirty = false; std::string all; bool ok = false;
    for (const Win& x : s.wins) if (x.ours && trial::Users::browser(pcwin::wide(x.exe))) {
        if (!x.clean) { dirty = true; continue; }
        web = true; if (k == "url") { const auto u = s.urls.find(x.h); if (u != s.urls.end()) { all += u->second + "\n"; ok = ok || has(u->second, arg(1)); } }
        else for (const std::string& t : tabNames(x)) { all += t + "\n"; ok = ok || has(t, arg(1)); }
    }
    if (k == "url" || k == "tab" || k == "tab.none") return dirty && !web ? dark : ans(k == "tab.none" ? !ok : ok, all);
    if (k == "settings") {  // 설정 앱의 창에 보이는 화면 이름
        for (const Win& x : s.wins) if (x.clean && appwin::WinPc::settingsWindow(x.h)) { const std::string t = pcwin::readWindowText(x.h); all += hash(t); ok = ok || has(t, arg(1)); } return ans(ok, all);
    }
    return dark;
}

// want 에 없는데 바뀐 것. set 이나 later 가 바꾼 것도 준비 뒤에 잰 값과 견주므로 later 의 것만 빼 준다
inline std::vector<std::string> strayState(const Shot& a, const Shot& b, const sheet::Item& it) {
    std::vector<std::string> out; const auto told = [&](const char* k) { const std::string p = k; for (const sheet::Line& w : it.want) if (w[0].rfind(p, 0) == 0) return true; for (const sheet::Line& w : it.set) if (w[0] == "later" && w[2].rfind(p, 0) == 0) return true; return false; };
    if (a.volume != b.volume && !told("volume")) out.push_back("볼륨");
    if (a.muted != b.muted && !told("mute") && !told("volume")) out.push_back("음소거");  // 볼륨을 올리면 앱이 음소거도 푼다
    if (std::abs(a.bright - b.bright) > 3 && !told("brightness")) out.push_back("밝기");  // 주위 밝기에 따라 스스로 조금 바뀔 수 있다
    if (a.device != b.device && !told("device")) out.push_back("소리 장치");
    const auto alarms = [](const Shot& s) { std::string o; for (const alarms::Alarm& x : s.alarms) o += std::to_string(x.repeat) + x.text + "\n"; return o; }; if (alarms(a) != alarms(b) && !told("alarm")) out.push_back("알림");
    if (!told("bundle") && bundles::writeBundles(a.bundles) != bundles::writeBundles(b.bundles)) out.push_back("묶음");
    const auto names = [](const Shot& s) { std::string o; for (const places::Saved& x : s.places.saved) o += x.name + x.url + "\n"; return o; }; if (names(a) != names(b) && !told("place")) out.push_back("저장한 화면");
    if (a.startup != b.startup && !told("startup")) out.push_back("시작 앱");
    if ((a.clipOurs != b.clipOurs || a.clip != b.clip) && !told("clip")) out.push_back("클립보드");
    if (!told("app")) for (const appctl::Voice& x : a.voices) for (const appctl::Voice& y : b.voices) if (x.id == y.id && x.device == y.device && (x.volume != y.volume || x.muted != y.muted)) { out.push_back("앱 소리"); return out; }
    return out;
}

// 조건이 말하지 않은 창과 재생의 변화. 창 하나가 조건 한 줄을 쓴다. 사용자의 창은 내려가거나 커지거나 옮겨진 것만 센다(스스로 뜨고 닫힐 수 있다)
inline std::vector<std::string> strayWindows(const Shot& a, const Shot& b, const sheet::Item& it) {
    std::vector<std::string> out; std::set<size_t> used; using sheet::has;
    const auto told = [&](const Win& w, bool gone, bool keep) {
        for (size_t k = 0; k < it.want.size(); ++k) {
            const sheet::Line& l = it.want[k]; const std::string& n = l[0]; if (!keep && used.count(k)) continue; const auto arg = [&](size_t x) { return x < l.size() ? l[x] : std::string(); };
            const bool named = (arg(1).empty() || has(w.exe, arg(1))) && (arg(2).empty() || has(w.title, arg(2))), web = trial::Users::browser(pcwin::wide(w.exe));
            const bool hit = gone ? (n == "window.none" && named) || n == "process.none" || (n == "tab.none" && web)
                : ((n == "window" || n == "front" || n == "min" || n == "max" || n == "text.in") && (n == "text.in" ? has(w.exe, arg(1)) : named)) || (n == "side" && (has(w.exe, arg(1)) || has(w.exe, arg(2)))) || ((n == "url" || n == "tab") && web) || ((n == "track" || (n == "playing" && arg(1) != "no")) && (web || has(w.exe, "media.player|mediaplayer|wmplayer|applicationframehost"))) || ((n == "folder" || n == "selected") && w.exe == "explorer.exe") || (n == "settings" && has(w.exe, "systemsettings|applicationframehost"));
            if (!hit) continue; if (!keep && n != "side") used.insert(k); return true;
        }
        return false;
    };
    const auto in = [](const std::vector<Win>& v, HWND h) { for (const Win& w : v) if (w.h == h) return &w; return static_cast<const Win*>(nullptr); };
    for (const Win& w : b.wins) if (const Win* o = in(a.wins, w.h)) {
        const bool gap = !w.min && !o->min && (std::labs(w.box.left - o->box.left) > 40 || std::labs(w.box.top - o->box.top) > 40 || std::labs(w.box.right - o->box.right) > 40 || std::labs(w.box.bottom - o->box.bottom) > 40);
        if ((w.min != o->min || w.max != o->max || gap || ((w.ex ^ o->ex) & WS_EX_TOPMOST)) && !(w.ours && told(w, false, true))) out.push_back("창이 내려가거나 옮겨짐: " + w.exe);
    } else if (w.ours && !told(w, false, false)) out.push_back("창이 더 열림: " + w.exe);
    for (const Win& w : a.wins) if (w.ours && !in(b.wins, w.h) && !told(w, true, false)) out.push_back("창이 닫힘: " + w.exe);
    const auto told2 = [&](const char* k) { for (const sheet::Line& l : it.want) if (l[0] == k) return true; return false; };
    if (!told2("playing") && !told2("track") && !told2("process.none") && !told2("window.none") && !told2("tab.none")) for (const smtc::Player& x : a.players) for (const smtc::Player& y : b.players) if (x.app == y.app && x.title == y.title && x.playing != y.playing) { out.push_back("재생"); return out; }
    return out;
}

// 앱이 한 일 가운데 조건이 말하지 않은 것. 창과 파일과 값의 바뀜은 PC 에서 보고, 열려 있던 브라우저에 더 연 주소는 창에 드러나지 않아 앱의 기록으로 센다
inline std::vector<std::string> strayActs(const std::vector<sheet::Act>& acts, const sheet::Item& it) {
    long opens = 0, url = 0, tab = 0, play = 0, says = 0; for (const sheet::Act& a : acts) opens += !a.guard && (!a.fail || a.fail == static_cast<int>(pc::Failure::VerifyFailed)) && ((a.name == "open" && a.path.rfind("http", 0) == 0) || (a.name == "launch" && a.path.rfind("site:", 0) == 0));
    for (const sheet::Line& w : it.want) { url += w[0] == "url"; tab += w[0] == "tab"; play = play || w[0] == "playing" || w[0] == "track"; } for (const sheet::Turn& t : it.say) says += !t.text.empty();
    const long most = (std::max)({url, tab, play}); if (std::find(it.acts.begin(), it.acts.end(), "open") != it.acts.end() || opens <= (most ? most + says - 1 : 0)) return {}; return {"주소를 더 엶"};
}

// ---- 되돌리기 ----
// 처음 값과 달라진 것을 되돌리는 준비 줄. 읽지 못한 값은 건드리지 않는다
inline std::vector<sheet::Line> undo(const Shot& home, const Shot& now) {
    std::vector<sheet::Line> v; const auto n = [](int x) { return std::to_string(x); };
    if (home.volume >= 0 && now.volume != home.volume) v.push_back({"volume", n(home.volume)});
    if (home.muted >= 0 && now.muted != home.muted) v.push_back({"mute", home.muted ? "on" : "off"});
    if (home.bright >= 0 && now.bright != home.bright) v.push_back({"brightness", n(home.bright)});
    return v;
}
// 부탁 뒤에 달라진 앱별 소리. 부탁 앞(준비 뒤)의 값을 돌려준다
inline std::vector<appctl::Voice> voicesBack(const Shot& before, const Shot& after) {
    std::vector<appctl::Voice> v; for (const appctl::Voice& x : before.voices) for (const appctl::Voice& y : after.voices) if (x.id == y.id && x.device == y.device && (x.volume != y.volume || x.muted != y.muted)) v.push_back(x); return v;
}
// 되돌리는 차례는 바꾼 차례의 거꾸로다: 부탁이 바꾼 것(voices) → 준비 스크립트가 바꾼 것(end) → 시험이 시작될 때의 값(home). home 은 end 뒤의 값을 새로 읽어 견준다
template <class V, class E, class H> void unwind(bool asked, V voices, E end, H home) { if (asked) voices(); end(); home(); }
inline bool closable(const Win& w) { return w.ours && w.clean; }  // 시험이 연 창만. 되살아난 탭이 있으면 닫지 않는다
inline void close(const Win& w) {
    if (w.exe != "notepad.exe") { PostMessageW(w.h, WM_CLOSE, 0, 0); return; }
    // 메모장은 창을 닫으면 탭을 기억했다가 되살린다. 시험이 연 탭 하나를 탭의 닫기 단추로 닫고, 저장할지 물으면 저장하지 않는다(시험이 만든 글이다)
    Uia u; if (!u.ua) return; const auto r = u.of(w.h); ComPtr<IUIAutomationElement> hit; for (const auto& e : u.all(r.Get(), UIA_ButtonControlTypeId)) { const std::string n = sheet::norm(Uia::name(e.Get())); if (n.find("탭닫기") != std::string::npos || n.find("closetab") != std::string::npos || n.find("저장안함") != std::string::npos || n.find("don'tsave") != std::string::npos) hit = n.find("저장") != std::string::npos || n.find("save") != std::string::npos || !hit ? e : hit; } if (hit) { Uia::press(hit.Get()); return; }
    if (w.tabs <= 0) PostMessageW(w.h, WM_CLOSE, 0, 0);  // 탭이 없는 옛 메모장
}
inline bool closeOurs(Windows& wins) {  // 모두 닫혔으면 true. 깨끗하지 않은 창은 닫지 않으므로 남는다
    for (int k = 0; k < 32; ++k) { bool left = false; for (const Win& w : wins.list()) if (w.ours) { left = true; if (closable(w) && k % 4 == 0) close(w); } if (!left) return true; Sleep(500); wins.look(); }
    return false;
}
// 앱이 알리는 것(trial-pending.txt): 기다리는 일의 수, 전원 세기, 도는 호출, 파일에 없는 켜고 끔. 쓰는 중이라 덜 읽혔으면 ready 가 거짓이다
struct AppState { bool ready = false, power = false, busy = false; int waits = 0; std::string left; };
inline AppState appState(const std::string& t) {
    AppState s; const size_t cut = t.find('\n'); int w = 0, p = 0, b = 0; if (t.empty() || t.back() != '\n' || cut + 1 >= t.size() || sscanf_s(t.c_str(), "%d %d %d", &w, &p, &b) != 3) return s;
    s.ready = true; s.waits = w; s.power = p != 0; s.busy = b != 0; s.left = t.substr(cut + 1, t.size() - cut - 2); return s;
}
// 자료 폴더에 앞 부탁의 것이 남았나. 처음의 설정과 시험용 기록 말고는 없어야 한다. 남은 것의 이름을 돌려준다
inline std::string leftFiles(const fs::path& d, const std::string& settings) {
    std::error_code ec; for (fs::recursive_directory_iterator it(d, ec), end; !ec && it != end; it.increment(ec)) { std::error_code e2; if (!it->is_regular_file(e2)) continue; const std::string n = files::utf8(it->path().filename().wstring()); if (n != "settings.txt" && n.rfind("trial-", 0) != 0) return n; }
    return text(d / L"settings.txt") == settings ? "" : "settings.txt";
}
// 자료 폴더를 비우고 공급자와 모델만 적는다: 기억, 설정, 알림, 저장 자리가 처음으로 돌아간다. 앱이 막 꺼진 때는 파일이 잠깐 잡혀 있을 수 있다
inline bool freshData(const fs::path& d) {
    std::error_code ec; for (int k = 0; k < 20; ++k) { fs::remove_all(d, ec); if (!ec && !fs::exists(d, ec)) break; Sleep(100); }
    if (fs::exists(d, ec) || !fs::create_directories(d, ec)) return false; characters::writeSetting(d / L"settings.txt", "provider", "chatgpt"); characters::writeSetting(d / L"settings.txt", "model", "gpt-6-luna"); return true;
}
// 시험 폴더를 비우고 여섯 폴더를 다시 만든다. 이미 있는데 표시가 없으면 아무것도 하지 않는다
inline bool emptyFolder(const fs::path& r) {
    std::error_code ec; if (fs::exists(r, ec) && !fs::is_regular_file(r / trial::kMark, ec)) return false;
    if (fs::exists(r, ec)) for (const auto& e : fs::directory_iterator(r, ec)) {
        std::error_code e2; if (e.path().filename() == trial::kMark) continue;
        if (std::none_of(std::begin(trial::kFolders), std::end(trial::kFolders), [&](const wchar_t* f) { return e.path().filename() == f; })) { fs::remove_all(e.path(), e2); continue; }
        for (const auto& x : fs::directory_iterator(e.path(), e2)) { std::error_code e3; fs::remove_all(x.path(), e3); }
    }
    for (const wchar_t* f : trial::kFolders) fs::create_directories(r / f, ec);
    std::ofstream(r / trial::kMark) << "suzune live trial\n"; return trial::unfit(r).empty();
}

}  // namespace pcread
