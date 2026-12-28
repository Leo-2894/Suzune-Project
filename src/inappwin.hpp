#pragma once
// 이 PC 의 앱 안에서 키를 누르고 글을 쓰고 단추를 누른다(Issue #175 §6). 무엇을 해도 되는지와 차례는 inapp.hpp 가 정한다.
// - 앱 찾기·켜기·앞으로 가져오기는 pcwin.hpp 의 것이다. 단추는 UI Automation 으로만 찾고 누른다(#160 시제품에서 옮겼다). 마우스 입력, 화면 캡처, 클립보드는 쓰지 않는다
// - 창의 글은 바뀌었는지 견주는 데만 읽고 버린다(state). 밖으로 나가는 것은 inapp.hpp 가 고른 단추 이름뿐이다. 브라우저에서는 탭의 수와 창 제목만 본다
// - 사용자의 손: 저수준 훅에서 입력의 표시(dwExtraInfo)만 본다. 어떤 키인지, 어디인지는 읽지 않는다. 훅은 일하는 동안만 건다
#include <atomic>
#include <future>
#include <optional>
#include "inapp.hpp"
#include "pcwin.hpp"
#include <exdisp.h>
#include <shlguid.h>

namespace inappwin {
using Microsoft::WRL::ComPtr;
constexpr ULONG_PTR kMark = 0x535A4150;  // 스즈네가 앱 안에 보낸 입력의 표시

class Hands {  // 스즈네가 보내지 않은 입력이 있었는가
    static std::atomic<bool>& foreign() { static std::atomic<bool> f{false}; return f; }
    static std::atomic<long>& own() { static std::atomic<long> n{0}; return n; }
    static void note(ULONG_PTR mark) { if (mark == kMark) ++own(); else foreign() = true; }
    static LRESULT CALLBACK onKey(int c, WPARAM w, LPARAM l) { if (c == HC_ACTION) note(reinterpret_cast<const KBDLLHOOKSTRUCT*>(l)->dwExtraInfo); return CallNextHookEx(nullptr, c, w, l); }
    static LRESULT CALLBACK onMouse(int c, WPARAM w, LPARAM l) { if (c == HC_ACTION) note(reinterpret_cast<const MSLLHOOKSTRUCT*>(l)->dwExtraInfo); return CallNextHookEx(nullptr, c, w, l); }
    std::thread thread_; DWORD id_ = 0;
public:
    bool start() {  // 훅은 메시지를 받는 전용 스레드에 건다
        std::promise<bool> up; auto ok = up.get_future();
        thread_ = std::thread([this, &up] {
            MSG m; PeekMessageW(&m, nullptr, WM_USER, WM_USER, PM_NOREMOVE); id_ = GetCurrentThreadId();
            const HHOOK key = SetWindowsHookExW(WH_KEYBOARD_LL, onKey, GetModuleHandleW(nullptr), 0), mouse = SetWindowsHookExW(WH_MOUSE_LL, onMouse, GetModuleHandleW(nullptr), 0);
            up.set_value(key && mouse); while (GetMessageW(&m, nullptr, 0, 0) > 0) {}
            if (key) UnhookWindowsHookEx(key); if (mouse) UnhookWindowsHookEx(mouse);
        });
        return ok.get();
    }
    ~Hands() { if (thread_.joinable()) { PostThreadMessageW(id_, WM_QUIT, 0, 0); thread_.join(); } }
    static bool touched() { return foreign(); }
    static void forget() { foreign() = false; }
    // 보낸 입력을 훅이 모두 보았는가. Windows 가 훅을 떼었으면 사용자의 손도 보지 못하므로 멈춘다
    static bool send(std::vector<INPUT>& in) {
        const long want = own() + static_cast<long>(in.size()); if (SendInput(static_cast<UINT>(in.size()), in.data(), sizeof(INPUT)) != in.size()) return false;
        for (int i = 0; i < 50 && own() < want; ++i) Sleep(10); return own() >= want;
    }
};
inline INPUT keyInput(WORD vk, bool up) {
    INPUT in{}; in.type = INPUT_KEYBOARD; in.ki.wVk = vk; in.ki.wScan = static_cast<WORD>(MapVirtualKeyW(vk, MAPVK_VK_TO_VSC)); in.ki.dwExtraInfo = kMark; in.ki.dwFlags = up ? KEYEVENTF_KEYUP : 0;
    for (const int e : {VK_LEFT, VK_RIGHT, VK_UP, VK_DOWN, VK_HOME, VK_END, VK_PRIOR, VK_NEXT}) if (vk == e) in.ki.dwFlags |= KEYEVENTF_EXTENDEDKEY; return in;
}
inline bool held() { for (const int vk : {VK_CONTROL, VK_SHIFT, VK_MENU, VK_LWIN, VK_RWIN, VK_LBUTTON, VK_RBUTTON, VK_MBUTTON}) if (GetAsyncKeyState(vk) & 0x8000) return true; return false; }

class Desk : public inapp::Desk {
    struct Mta { HRESULT hr = CoInitializeEx(nullptr, COINIT_MULTITHREADED); ~Mta() { if (SUCCEEDED(hr)) CoUninitialize(); } };
    struct Session { Mta com; ComPtr<IUIAutomation> ua; std::map<std::string, ComPtr<IUIAutomationElement>> found; std::unique_ptr<Hands> hands; };  // 한 부탁 동안만. 만든 스레드에서 없앤다
    std::unique_ptr<Session> s_; pcwin::WinExecutor pc_;
    using Window = inapp::Window; using Item = inapp::Item; using Kind = inapp::Kind;
    static HWND hwnd(const Window& w) { return reinterpret_cast<HWND>(w.handle); }
    static bool alive(const Window& w) { DWORD pid = 0; return IsWindow(hwnd(w)) && IsWindowVisible(hwnd(w)) && (GetWindowThreadProcessId(hwnd(w), &pid), pid == w.pid); }
    static bool ours(HWND f, HWND h) { return f && (f == h || GetAncestor(f, GA_ROOTOWNER) == h); }
    static std::string take(BSTR b) { std::string s = b ? pcwin::utf8(std::wstring(b, SysStringLen(b))) : std::string(); SysFreeString(b); return s; }
    static std::string titleOf(HWND h) { wchar_t t[512]; const int n = GetWindowTextW(h, t, 512); return pcwin::utf8(std::wstring(t, static_cast<size_t>(n))); }
    // Windows 가 게임으로 알고 있는 실행 파일인가(게임 표시줄의 기록). 이름만으로는 모든 게임을 알 수 없다. 견주기만 하고 적지 않는다
    static bool knownGame(const std::wstring& exe) {
        HKEY k = nullptr; bool hit = false; if (exe.empty() || RegOpenKeyExW(HKEY_CURRENT_USER, L"System\\GameConfigStore\\Children", 0, KEY_READ, &k) != ERROR_SUCCESS) return false;
        for (DWORD i = 0; !hit; ++i) { wchar_t name[128]; DWORD n = 128; if (RegEnumKeyExW(k, i, name, &n, nullptr, nullptr, nullptr, nullptr) != ERROR_SUCCESS) break; wchar_t path[1024] = {}; DWORD size = sizeof path; hit = RegGetValueW(k, name, L"MatchedExeFullPath", RRF_RT_REG_SZ, nullptr, path, &size) == ERROR_SUCCESS && pcwin::lowerW(path) == pcwin::lowerW(exe); }
        RegCloseKey(k); return hit;
    }
    // Windows 에 브라우저로 등록된 실행 파일인가. 읽기만 하고 적지 않는다
    static bool registered(const std::wstring& exe) {
        bool hit = false; const std::wstring me = pcwin::lowerW(exe); if (me.empty()) return false;
        for (const HKEY root : {HKEY_CURRENT_USER, HKEY_LOCAL_MACHINE}) for (const REGSAM view : {KEY_WOW64_64KEY, KEY_WOW64_32KEY}) {
            HKEY k = nullptr; if (hit || RegOpenKeyExW(root, L"SOFTWARE\\Clients\\StartMenuInternet", 0, KEY_READ | view, &k) != ERROR_SUCCESS) continue;
            for (DWORD i = 0; !hit; ++i) { wchar_t name[256]; DWORD n = 256; if (RegEnumKeyExW(k, i, name, &n, nullptr, nullptr, nullptr, nullptr) != ERROR_SUCCESS) break; wchar_t cmd[1024] = {}; DWORD size = sizeof cmd; hit = RegGetValueW(k, (std::wstring(name) + L"\\shell\\open\\command").c_str(), nullptr, RRF_RT_REG_SZ | RRF_RT_REG_EXPAND_SZ, nullptr, cmd, &size) == ERROR_SUCCESS && pcwin::lowerW(cmd).find(me) != std::wstring::npos; }
            RegCloseKey(k);
        }
        return hit;
    }
    // 이름표에 없는 브라우저는 다루지 않는다. 있는 것은 탭만 다룬다(Room::Web)
    static std::string strange(const std::string& name, const std::string& path) { return path.rfind("package:", 0) != 0 && registered(pcwin::wide(path)) && inapp::appKind(name, path) != inapp::AppKind::Browser ? inapp::refuseApp(inapp::AppKind::Page) : std::string(); }
    static bool webAddress(const std::string& v) { const std::string s = pc::lowerAscii(v.substr(0, 8)); return s.rfind("http://", 0) == 0 || s.rfind("https://", 0) == 0; }
public:
    // 이름으로 앱을 먼저 정하고 그 앱의 창만 고른다. 창 제목에 앱 이름이 든 다른 창(예: 웹 문서)은 고르지 않는다
    pc::Found find(const std::string& said, const std::string& real) override {
        const auto windows = pcwin::openWindows(); pc::Found out;
        pc::Found app = pc_.find(pc::Action::Launch, real.empty() ? said : said + " > " + real); if (app.fail == pc::Failure::NoTarget && (inapp::callsExplorer(said) || inapp::callsExplorer(real))) { wchar_t dir[MAX_PATH] = {}; GetWindowsDirectoryW(dir, MAX_PATH); app = {pc::Failure::None, "", {pc::Target{"파일 탐색기", pcwin::utf8(dir) + "\\explorer.exe", "", 0, 0}}}; }
        if (app.fail != pc::Failure::None) return app;
        if (pc::opensSite(pc::Action::Launch, app)) return {pc::Failure::NoTarget, "“" + said + "” 앱을 찾지 못했어.", {}};
        for (const pc::Target& a : app.items) if (const std::string why = strange(a.label, a.path); !why.empty()) return {pc::Failure::NoPermission, why, {}};
        bool admin = false;
        for (const pc::Target& a : app.items) {
            bool any = false; for (const auto& i : windows) if (pcwin::belongs(i, a)) { admin = admin || i.w.elevated; if (i.w.elevated) continue; any = true; pc::Target t = a; t.title = pcwin::clip(i.w.title, 80); t.pid = i.w.pid; t.window = i.w.handle; out.items.push_back(t); }
            if (!any && !admin) { pc::Target t = a; t.title.clear(); out.items.push_back(t); }
        }
        if (out.items.empty()) return {pc::Failure::NoPermission, "관리자 권한으로 실행 중인 창이라 다룰 수 없어.", {}};
        return out;
    }
    size_t front(unsigned long long window) override { const std::string s = titleOf(reinterpret_cast<HWND>(window)); return s.empty() ? 0 : std::hash<std::string>{}(s); }
    Window open(const pc::Target& t) override {
        s_ = std::make_unique<Session>(); Window w; ComPtr<IUIAutomation2> two;
        if (FAILED(CoCreateInstance(__uuidof(CUIAutomation8), nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&two))) || !two) { w.why = "앱 안을 볼 수 없어서 시작하지 않았어."; return w; }
        two->put_ConnectionTimeout(3000); two->put_TransactionTimeout(5000); two.As(&s_->ua);  // 응답 없는 앱에 묶이지 않는다
        unsigned long long h = t.window; if (!h) { const pc::Done d = pc_.run(pc::Action::Launch, {t.title, t.path, "", 0, 0}); if (d.fail != pc::Failure::None) { w.why = d.detail; return w; } h = d.opened.window; }
        for (const auto& i : pcwin::openWindows()) if (i.w.handle == h) {
            if (i.w.elevated || (t.window && i.w.pid != t.pid)) break;
            w.exe = pcwin::utf8(i.path); if (knownGame(i.path)) { w.why = inapp::refuseApp(inapp::AppKind::Game); return w; } if ((w.why = strange(t.title, w.exe)) != "") return w;
            const pc::Done d = pc_.run(pc::Action::Focus, {t.title, "", "", i.w.pid, h}); if (d.fail != pc::Failure::None) { w.why = d.detail; return w; }
            w.open = true; w.name = t.title; w.pid = i.w.pid; w.handle = h; w.path = t.path.rfind("package:", 0) == 0 ? t.path : pcwin::utf8(i.path); return w;
        }
        w.why = "앱 창이 사라져서 멈췄어."; return w;
    }
    std::string ready(const std::function<bool()>& over) override {
        if (!s_) return "앱 안을 볼 수 없어서 시작하지 않았어."; s_->hands = std::make_unique<Hands>(); if (!s_->hands->start()) { s_->hands.reset(); return "마우스와 키보드를 만지는지 볼 수 없어서 시작하지 않았어."; }
        for (int calm = 0, i = 0; i < 60 && !over(); ++i) { Hands::forget(); Sleep(100); calm = Hands::touched() || held() ? 0 : calm + 1; if (calm >= 7) return {}; }  // 0.7초 동안 손이 없으면 시작한다. 6초까지 기다린다
        return "네가 마우스나 키보드를 쓰고 있어서 시작하지 않았어.";
    }
    bool touched() override { return Hands::touched(); }
    void rest() override { s_.reset(); }
    std::string changed(const Window& w) override {
        if (!alive(w)) return "창이 닫혀서 멈췄어."; if (IsIconic(hwnd(w)) || !ours(GetForegroundWindow(), hwnd(w))) return "다른 창이 앞에 와서 멈췄어.";
        return IsWindowEnabled(hwnd(w)) ? "" : inapp::kAsking;
    }
    inapp::Spot spot(const Window& w) override {
        inapp::Spot s; const auto e = focus(w, &s.web); if (!e) return s; BOOL pw = TRUE, on = FALSE; CONTROLTYPEID type = 0;
        if (FAILED(e->get_CurrentIsPassword(&pw)) || FAILED(e->get_CurrentControlType(&type)) || FAILED(e->get_CurrentIsEnabled(&on))) return s;
        s.known = true; s.password = pw != FALSE; s.doc = type == UIA_DocumentControlTypeId; if (!on || (type != UIA_EditControlTypeId && type != UIA_DocumentControlTypeId && type != UIA_ComboBoxControlTypeId)) return s;
        ComPtr<IUIAutomationValuePattern> value; BOOL ro = FALSE; if (SUCCEEDED(e->GetCurrentPatternAs(UIA_ValuePatternId, IID_PPV_ARGS(&value))) && value) s.edit = SUCCEEDED(value->get_CurrentIsReadOnly(&ro)) && !ro; else s.edit = type != UIA_ComboBoxControlTypeId; return s;
    }
    long chars(const Window& w) override { const auto t = text(w, 200000); if (!t) return -1; std::string s = *t; while (!s.empty() && (s.back() == '\r' || s.back() == '\n')) s.pop_back(); return static_cast<long>(inapp::letters(s)); }
    bool keys(const Window& w, inapp::Keys k) override {
        std::vector<WORD> down; if (k.mods & inapp::kCtrl) down.push_back(VK_CONTROL); if (k.mods & inapp::kShift) down.push_back(VK_SHIFT); if (k.mods & inapp::kAlt) down.push_back(VK_MENU); down.push_back(k.vk);
        std::vector<INPUT> in; for (const WORD v : down) in.push_back(keyInput(v, false)); for (auto it = down.rbegin(); it != down.rend(); ++it) in.push_back(keyInput(*it, true));
        return send(w, in);
    }
    bool type(const Window& w, const std::string& piece) override {
        std::vector<INPUT> in; if (piece == "\n") { in = {keyInput(VK_RETURN, false), keyInput(VK_RETURN, true)}; return send(w, in); }
        for (const wchar_t c : pcwin::wide(piece)) for (const bool up : {false, true}) { INPUT i{}; i.type = INPUT_KEYBOARD; i.ki.wScan = c; i.ki.dwFlags = KEYEVENTF_UNICODE | (up ? KEYEVENTF_KEYUP : 0); i.ki.dwExtraInfo = kMark; in.push_back(i); }
        const bool ok = send(w, in); Sleep(20); return ok;
    }
    inapp::Page look(const Window& w) override {
        std::string was, now; inapp::Page p = scan(w, was); const auto end = std::chrono::steady_clock::now() + std::chrono::milliseconds(2500);
        for (int calm = 0; (calm < 1 || !p.ok) && std::chrono::steady_clock::now() < end;) { Sleep(300); p = scan(w, now); calm = now == was ? calm + 1 : 0; was = now; }  // 막 뜬 창과 막 들어간 폴더는 목록이 늦게 찬다
        if (p.ok && pc::endsWith(pc::lowerAscii(w.path), "\\explorer.exe")) folders(w, p); return p;
    }
    inapp::Pressed press(const Window& w, const Item& i) override {
        using inapp::Pressed; const auto done = [](HRESULT r) { return SUCCEEDED(r) ? Pressed::Yes : r == static_cast<HRESULT>(UIA_E_ELEMENTNOTAVAILABLE) || r == static_cast<HRESULT>(UIA_E_ELEMENTNOTENABLED) || r == static_cast<HRESULT>(UIA_E_NOTSUPPORTED) ? Pressed::No : Pressed::Unsure; };  // 창을 띄우는 단추는 그 창이 닫힐 때까지 답하지 않기도 한다
        if (!s_) return Pressed::No; const auto it = s_->found.find(i.key); if (it == s_->found.end() || touched() || !changed(w).empty()) return Pressed::No;
        IUIAutomationElement* e = it->second.Get(); BSTR b = nullptr; BOOL on = FALSE, off = TRUE;
        if (FAILED(e->get_CurrentName(&b)) || take(b) != i.name || FAILED(e->get_CurrentIsEnabled(&on)) || !on || FAILED(e->get_CurrentIsOffscreen(&off)) || off) return Pressed::No;
        const auto get = [&](PATTERNID id, auto& out) { return SUCCEEDED(e->GetCurrentPatternAs(id, IID_PPV_ARGS(&out))) && out; };
        ComPtr<IUIAutomationInvokePattern> invoke; ComPtr<IUIAutomationTogglePattern> toggle; ComPtr<IUIAutomationSelectionItemPattern> select; ComPtr<IUIAutomationExpandCollapsePattern> expand;
        if ((i.kind == Kind::Tab || i.kind == Kind::Radio) && get(UIA_SelectionItemPatternId, select)) return done(select->Select());
        if (i.kind == Kind::Check && get(UIA_TogglePatternId, toggle)) return done(toggle->Toggle());
        if (get(UIA_InvokePatternId, invoke)) return done(invoke->Invoke()); if (get(UIA_TogglePatternId, toggle)) return done(toggle->Toggle());
        if (i.kind == Kind::List && get(UIA_SelectionItemPatternId, select)) return done(select->Select());
        return get(UIA_ExpandCollapsePatternId, expand) ? done(expand->Expand()) : Pressed::No;
    }
    std::string state(const Window& w) override {
        const std::string s = titleOf(hwnd(w)) + "|"; if (inapp::roomOf(w.name, w.path) == inapp::Room::Web) { const std::string t = tabs(w); return t.empty() ? t : s + t; }  // 웹 화면의 글은 읽지 않는다
        std::string names; if (!scan(w, names).ok) return {}; const auto t = text(w, 20000); return s + std::to_string(std::hash<std::string>{}(names + "|" + (t ? *t : "")));
    }
    std::string answer(const Window& w) override {
        ComPtr<IUIAutomationElement> root, e; if (!s_ || FAILED(s_->ua->ElementFromHandle(hwnd(w), &root)) || !root) return {}; Sleep(200);
        VARIANT v; VariantInit(&v); v.vt = VT_BSTR; v.bstrVal = SysAllocString(L"CalculatorResults"); ComPtr<IUIAutomationCondition> c; s_->ua->CreatePropertyCondition(UIA_AutomationIdPropertyId, v, &c); VariantClear(&v);
        BSTR b = nullptr; if (!c || FAILED(root->FindFirst(TreeScope_Descendants, c.Get(), &e)) || !e || FAILED(e->get_CurrentName(&b))) return {}; return inapp::shownNumber(take(b));
    }
private:
    // 보내기 직전에 한 번 더 본다. 사용자가 누르고 있는 Ctrl 과 섞이면 다른 단축키가 된다
    bool send(const Window& w, std::vector<INPUT>& in) { return s_ && s_->hands && !touched() && !held() && changed(w).empty() && Hands::send(in) && (Sleep(30), true); }
    // 지금 글이 들어갈 칸. 이 창 안의 것이 아니면 빈 값이다. web: 웹 화면 안이다
    ComPtr<IUIAutomationElement> focus(const Window& w, bool* web) {
        ComPtr<IUIAutomationElement> e, at; ComPtr<IUIAutomationTreeWalker> up; if (!s_ || FAILED(s_->ua->GetFocusedElement(&e)) || !e || FAILED(s_->ua->get_ControlViewWalker(&up))) return nullptr; at = e;
        for (int i = 0; at && i < 80; ++i) {
            CONTROLTYPEID type = 0; at->get_CurrentControlType(&type); UIA_HWND h = nullptr; at->get_CurrentNativeWindowHandle(&h); if (web && type == UIA_DocumentControlTypeId && webPage(at.Get())) *web = true;
            if (h && ours(reinterpret_cast<HWND>(h), hwnd(w))) return e; ComPtr<IUIAutomationElement> n; if (FAILED(up->GetParentElement(at.Get(), &n))) return nullptr; at = n;
        }
        return nullptr;
    }
    static bool webPage(IUIAutomationElement* e) { ComPtr<IUIAutomationValuePattern> v; BSTR b = nullptr; if (FAILED(e->GetCurrentPatternAs(UIA_ValuePatternId, IID_PPV_ARGS(&v)))) return true; return v && (FAILED(v->get_CurrentValue(&b)) || webAddress(take(b))); }  // 주소를 읽지 못했으면 웹 화면으로 본다
    std::optional<std::string> text(const Window& w, int cap) {
        const auto e = focus(w, nullptr); BOOL pw = TRUE; if (!e || FAILED(e->get_CurrentIsPassword(&pw)) || pw) return std::nullopt;
        ComPtr<IUIAutomationTextPattern> t; ComPtr<IUIAutomationTextRange> all; BSTR b = nullptr; if (SUCCEEDED(e->GetCurrentPatternAs(UIA_TextPatternId, IID_PPV_ARGS(&t))) && t) return SUCCEEDED(t->get_DocumentRange(&all)) && all && SUCCEEDED(all->GetText(cap, &b)) ? std::optional<std::string>(take(b)) : std::nullopt;
        ComPtr<IUIAutomationValuePattern> v; return SUCCEEDED(e->GetCurrentPatternAs(UIA_ValuePatternId, IID_PPV_ARGS(&v))) && v && SUCCEEDED(v->get_CurrentValue(&b)) ? std::optional<std::string>(take(b)) : std::nullopt;
    }
    std::string tabs(const Window& w) {  // 브라우저 틀의 탭 수와 고른 탭의 자리. 웹 화면(문서) 안으로는 들어가지 않는다
        ComPtr<IUIAutomationElement> root; ComPtr<IUIAutomationTreeWalker> walk; if (!s_ || FAILED(s_->ua->ElementFromHandle(hwnd(w), &root)) || !root || FAILED(s_->ua->get_ControlViewWalker(&walk))) return {};
        std::vector<ComPtr<IUIAutomationElement>> todo{root}; int n = 0, chosen = -1; const auto end = std::chrono::steady_clock::now() + std::chrono::seconds(3);
        for (size_t i = 0; i < todo.size() && i < 600; ++i) {
            CONTROLTYPEID type = 0; if (std::chrono::steady_clock::now() > end || FAILED(todo[i]->get_CurrentControlType(&type))) return {}; if (type == UIA_DocumentControlTypeId) continue;
            if (type == UIA_TabItemControlTypeId) { ComPtr<IUIAutomationSelectionItemPattern> p; BOOL on = FALSE; if (SUCCEEDED(todo[i]->GetCurrentPatternAs(UIA_SelectionItemPatternId, IID_PPV_ARGS(&p))) && p && SUCCEEDED(p->get_CurrentIsSelected(&on)) && on) chosen = n; ++n; continue; }
            ComPtr<IUIAutomationElement> c; if (FAILED(walk->GetFirstChildElement(todo[i].Get(), &c))) return {}; while (c && todo.size() < 600) { todo.push_back(c); ComPtr<IUIAutomationElement> x; if (FAILED(walk->GetNextSiblingElement(c.Get(), &x))) return {}; c = x; }
        }
        return std::to_string(n) + "," + std::to_string(chosen);
    }
    ComPtr<IUIAutomationCondition> is(PROPERTYID id, long v, bool flag) { VARIANT x; VariantInit(&x); x.vt = static_cast<VARTYPE>(flag ? VT_BOOL : VT_I4); if (flag) x.boolVal = v ? VARIANT_TRUE : VARIANT_FALSE; else x.lVal = v; ComPtr<IUIAutomationCondition> c; s_->ua->CreatePropertyCondition(id, x, &c); return c; }
    // 창과 그 앱이 띄운 메뉴의 누를 수 있는 것을 모두 읽는다. names 에는 견줄 글을 담는다(밖으로 내지 않는다)
    inapp::Page scan(const Window& w, std::string& names) {
        inapp::Page p; names.clear(); if (!s_ || !alive(w)) return p; s_->found.clear();
        struct Pop { HWND h; DWORD pid; std::vector<HWND> out; } pop{hwnd(w), w.pid, {hwnd(w)}};
        EnumWindows([](HWND h, LPARAM l) -> BOOL { Pop& q = *reinterpret_cast<Pop*>(l); DWORD pid = 0; GetWindowThreadProcessId(h, &pid); wchar_t c[64] = {}; GetClassNameW(h, c, 64); if (h != q.h && pid == q.pid && IsWindowVisible(h) && (wcscmp(c, L"#32768") == 0 || GetAncestor(h, GA_ROOTOWNER) == q.h)) q.out.push_back(h); return TRUE; }, reinterpret_cast<LPARAM>(&pop));
        for (const HWND h : pop.out) if (!part(h, p, names)) { if (h == hwnd(w)) { p.items.clear(); return p; } }  // 사라진 메뉴는 넘어간다
        p.ok = true; return p;
    }
    bool part(HWND h, inapp::Page& p, std::string& names) {
        IUIAutomation* ua = s_->ua.Get(); ComPtr<IUIAutomationElement> root, secret; if (FAILED(ua->ElementFromHandle(h, &root)) || !root) return false; RECT box{}; GetWindowRect(h, &box);
        ComPtr<IUIAutomationCondition> hidden; if (FAILED(ua->CreateAndCondition(is(UIA_IsPasswordPropertyId, 1, true).Get(), is(UIA_IsOffscreenPropertyId, 0, true).Get(), &hidden)) || FAILED(root->FindFirst(TreeScope_Subtree, hidden.Get(), &secret))) return false;  // 암호 칸이 있는지 모르면 다루지 않는다
        p.password = p.password || secret != nullptr;
        ComPtr<IUIAutomationCacheRequest> cache; if (FAILED(ua->CreateCacheRequest(&cache))) return false;
        for (const PROPERTYID id : {UIA_NamePropertyId, UIA_HelpTextPropertyId, UIA_AutomationIdPropertyId, UIA_ControlTypePropertyId, UIA_IsEnabledPropertyId, UIA_IsOffscreenPropertyId, UIA_BoundingRectanglePropertyId, UIA_RuntimeIdPropertyId, UIA_IsPasswordPropertyId, UIA_IsInvokePatternAvailablePropertyId, UIA_IsTogglePatternAvailablePropertyId, UIA_IsSelectionItemPatternAvailablePropertyId, UIA_IsExpandCollapsePatternAvailablePropertyId, UIA_ToggleToggleStatePropertyId, UIA_SelectionItemIsSelectedPropertyId}) cache->AddProperty(id);
        const auto key = [](IUIAutomationElement* e) { std::string k; VARIANT id; VariantInit(&id); if (SUCCEEDED(e->GetCachedPropertyValue(UIA_RuntimeIdPropertyId, &id)) && id.vt == (VT_I4 | VT_ARRAY)) { long lo = 0, hi = -1; SafeArrayGetLBound(id.parray, 1, &lo); SafeArrayGetUBound(id.parray, 1, &hi); for (; lo <= hi; ++lo) { int x = 0; SafeArrayGetElement(id.parray, &lo, &x); k += std::to_string(x) + "."; } } VariantClear(&id); return k; };
        const auto all = [&](IUIAutomationElement* from, IUIAutomationCondition* c, const std::function<bool(IUIAutomationElement*)>& each) { ComPtr<IUIAutomationElementArray> v; int n = 0; if (!c || FAILED(from->FindAllBuildCache(TreeScope_Descendants, c, cache.Get(), &v)) || !v || FAILED(v->get_Length(&n)) || n > 8000) return false; for (int k = 0; k < n; ++k) { ComPtr<IUIAutomationElement> e; if (FAILED(v->GetElement(k, &e)) || !e || !each(e.Get())) return false; } return true; };
        ComPtr<IUIAutomationCondition> any; if (FAILED(ua->get_ControlViewCondition(&any))) return false; std::set<std::string> web;  // 웹 화면 안의 것은 뺀다
        if (!all(root.Get(), is(UIA_ControlTypePropertyId, UIA_DocumentControlTypeId, false).Get(), [&](IUIAutomationElement* d) { return !webPage(d) || all(d, any.Get(), [&](IUIAutomationElement* e) { web.insert(key(e)); return true; }); })) return false;
        return all(root.Get(), any.Get(), [&](IUIAutomationElement* e) {
            Item i; i.key = key(e); if (web.count(i.key)) return true; BSTR b = nullptr; CONTROLTYPEID t = 0; BOOL on = FALSE, off = TRUE, pw = TRUE; RECT r{}, cross{};
            if (FAILED(e->get_CachedIsPassword(&pw)) || pw) return true; if (SUCCEEDED(e->get_CachedName(&b))) i.name = take(b); b = nullptr; if (SUCCEEDED(e->get_CachedHelpText(&b))) i.help = take(b); b = nullptr; if (SUCCEEDED(e->get_CachedAutomationId(&b))) i.id = take(b);
            e->get_CachedControlType(&t); e->get_CachedIsEnabled(&on); e->get_CachedIsOffscreen(&off); e->get_CachedBoundingRectangle(&r);
            const auto num = [&](PROPERTYID id) { VARIANT v; VariantInit(&v); long out = -1; if (SUCCEEDED(e->GetCachedPropertyValue(id, &v))) out = v.vt == VT_BOOL ? (v.boolVal != VARIANT_FALSE) : v.vt == VT_I4 ? v.lVal : -1; VariantClear(&v); return out; };
            const bool toggles = num(UIA_IsTogglePatternAvailablePropertyId) == 1, selects = num(UIA_IsSelectionItemPatternAvailablePropertyId) == 1;
            names += i.name + "\t" + std::to_string(on) + std::to_string(off) + (toggles ? std::to_string(num(UIA_ToggleToggleStatePropertyId)) : "") + (selects ? std::to_string(num(UIA_SelectionItemIsSelectedPropertyId)) : "") + "\n";
            switch (t) { case UIA_ButtonControlTypeId: case UIA_SplitButtonControlTypeId: case UIA_HyperlinkControlTypeId: i.kind = Kind::Button; break; case UIA_MenuItemControlTypeId: i.kind = Kind::Menu; break; case UIA_TabItemControlTypeId: i.kind = Kind::Tab; break; case UIA_CheckBoxControlTypeId: i.kind = Kind::Check; break; case UIA_RadioButtonControlTypeId: i.kind = Kind::Radio; break; case UIA_ListItemControlTypeId: case UIA_TreeItemControlTypeId: i.kind = Kind::List; break; default: return true; }
            i.folder = t == UIA_TreeItemControlTypeId; i.enabled = on != FALSE; i.visible = !off && IntersectRect(&cross, &r, &box);
            i.can = !i.key.empty() && (toggles || selects || num(UIA_IsInvokePatternAvailablePropertyId) == 1 || num(UIA_IsExpandCollapsePatternAvailablePropertyId) == 1);
            if (i.can) s_->found[i.key] = e; p.items.push_back(std::move(i)); return true;
        });
    }
    // 탐색기의 목록 항목 가운데 폴더인 것에 표시한다. 폴더인지는 탐색기가 보이는 폴더에서 직접 묻는다. 왼쪽 나무의 항목은 폴더로 치고, 이름이 겹치면 목록의 것과 먼저 나온 것만 남긴다
    void folders(const Window& w, inapp::Page& p) {
        std::multiset<std::string> dirs, others; std::set<std::string> tree; for (const Item& i : p.items) if (i.folder) tree.insert(i.key); ComPtr<IShellWindows> all; long n = 0; if (SUCCEEDED(CoCreateInstance(CLSID_ShellWindows, nullptr, CLSCTX_ALL, IID_PPV_ARGS(&all))) && all) all->get_Count(&n);
        for (long k = 0; k < n; ++k) {
            VARIANT v; VariantInit(&v); v.vt = VT_I4; v.lVal = k; ComPtr<IDispatch> d; ComPtr<IWebBrowserApp> app; SHANDLE_PTR h = 0; ComPtr<IServiceProvider> sp; ComPtr<IShellBrowser> br; ComPtr<IShellView> view; HWND vh = nullptr;
            if (FAILED(all->Item(v, &d)) || !d || FAILED(d.As(&app)) || FAILED(app->get_HWND(&h)) || reinterpret_cast<HWND>(h) != hwnd(w)) continue;
            if (FAILED(d.As(&sp)) || FAILED(sp->QueryService(SID_STopLevelBrowser, IID_PPV_ARGS(&br))) || FAILED(br->QueryActiveShellView(&view)) || !view || FAILED(view->GetWindow(&vh)) || !IsWindowVisible(vh)) continue;  // 탭이 여럿이면 보이는 탭의 것만
            ComPtr<IFolderView2> fv; ComPtr<IShellItemArray> items; DWORD count = 0; if (FAILED(view.As(&fv)) || FAILED(fv->Items(SVGIO_ALLVIEW, IID_PPV_ARGS(&items))) || !items || FAILED(items->GetCount(&count))) continue;
            for (DWORD i = 0; i < count && i < 5000; ++i) { ComPtr<IShellItem> x; LPWSTR name = nullptr; SFGAOF a = 0; if (FAILED(items->GetItemAt(i, &x)) || FAILED(x->GetDisplayName(SIGDN_NORMALDISPLAY, &name))) continue; const bool dir = SUCCEEDED(x->GetAttributes(SFGAO_FOLDER | SFGAO_STREAM, &a)) && (a & SFGAO_FOLDER) && !(a & SFGAO_STREAM); (dir ? dirs : others).insert(pcwin::utf8(name)); CoTaskMemFree(name); }
        }
        std::set<std::string> have; for (Item& i : p.items) if (i.kind == Kind::List && !i.folder) { i.folder = dirs.count(i.name) == 1 && !others.count(i.name); have.insert(inapp::bare(i.name)); }
        p.items.erase(std::remove_if(p.items.begin(), p.items.end(), [&, seen = std::set<std::string>()](const Item& i) mutable { return tree.count(i.key) && (have.count(inapp::bare(i.name)) || !seen.insert(inapp::bare(i.name)).second); }), p.items.end());
    }
};

}  // namespace inappwin
