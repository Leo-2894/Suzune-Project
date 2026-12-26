#pragma once
// 이 PC의 창에서 단추 하나를 찾아 누르고 글을 읽는다(Issue #160 순서 0, 시제품). 무엇을 눌러도 되는지는 press.hpp 가 정한다.
// 앱 찾기·켜기·앞으로 가져오기·글 읽기는 pcwin.hpp 의 것이다. 단추는 UI Automation 으로만 찾고 누른다. 마우스와 키 입력, 화면 캡처는 쓰지 않는다
#include "pcwin.hpp"
#include "press.hpp"

namespace presswin {
using Microsoft::WRL::ComPtr;

// 읽은 글이 창 틀(제목, 최소화·최대화·닫기)뿐인가. 접근성 정보를 주지 않는 앱이 이렇다
inline bool frameOnly(const std::string& material, const std::string& title) {
    const size_t at = material.find("\n---\n"); std::istringstream in(at == std::string::npos ? material : material.substr(at + 5));
    for (std::string line; std::getline(in, line);) { const std::string s = pc::squash(line); if (!s.empty() && s != pc::squash(title) && !press::oneOf(s, {"시스템", "최소화", "최대화", "이전크기로복원", "복원", "닫기", "시스템메뉴모음", "system", "systemmenubar", "minimize", "maximize", "restore", "close", "システム", "最小化", "最大化", "閉じる"})) return false; }
    return true;
}
struct Processes {  // 지금 도는 프로세스의 실행 파일과 패키지
    std::set<std::wstring> paths, families;
    Processes() {
        const HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0); if (snap == INVALID_HANDLE_VALUE) return; PROCESSENTRY32W e{}; e.dwSize = sizeof(e);
        for (BOOL ok = Process32FirstW(snap, &e); ok; ok = Process32NextW(snap, &e)) if (const HANDLE p = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, e.th32ProcessID)) { paths.insert(pcwin::lowerW(pcwin::processPath(p))); const std::wstring f = pcwin::packageFamily(p); if (!f.empty()) families.insert(pcwin::lowerW(f)); CloseHandle(p); }
        CloseHandle(snap);
    }
    bool has(const std::string& path) const { if (path.rfind("package:", 0) != 0) return paths.count(pcwin::lowerW(pcwin::wide(path))) != 0; const std::wstring id = pcwin::wide(path.substr(8)); return families.count(pcwin::lowerW(id.substr(0, id.find(L'!')))) != 0; }
};

class Desk : public press::Desk {
    struct Mta { HRESULT hr = CoInitializeEx(nullptr, COINIT_MULTITHREADED); ~Mta() { if (SUCCEEDED(hr)) CoUninitialize(); } } com_;
    ComPtr<IUIAutomation> ua_; pcwin::WinExecutor pc_; std::function<bool()> locked_; std::vector<pcwin::App> menu_; std::map<std::string, ComPtr<IUIAutomationElement>> found_; std::set<unsigned long long> before_; std::string target_;
    static HWND hwnd(const press::Window& w) { return reinterpret_cast<HWND>(w.handle); }
    static bool alive(const press::Window& w) { DWORD pid = 0; return IsWindow(hwnd(w)) && IsWindowVisible(hwnd(w)) && (GetWindowThreadProcessId(hwnd(w), &pid), pid == w.pid); }
    static std::string take(BSTR b) { std::string s = b ? pcwin::utf8(std::wstring(b, SysStringLen(b))) : std::string(); SysFreeString(b); return s; }
    static bool inFront(HWND h) { const HWND f = GetForegroundWindow(); return f == h || (f && GetAncestor(f, GA_ROOTOWNER) == h); }
    static press::Window made(const pcwin::WinInfo& i) { press::Window w; w.open = true; w.title = i.w.title; w.handle = i.w.handle; w.pid = i.w.pid; w.path = pcwin::utf8(i.path); return w; }
    static pc::Target target(const press::Window& w, const std::string& label) { return {label, "", w.title, w.pid, w.handle}; }
    void toFront(press::Window& w, const std::string& label) { w.front = inFront(hwnd(w)) && !IsIconic(hwnd(w)); if (!w.front) w.front = pc_.run(pc::Action::Focus, target(w, label)).fail == pc::Failure::None; }
public:
    std::string testWindow;  // 재는 도구에만 있는 길: 시작 메뉴에 없는 시험용 창의 제목(--eval-window). 제품에는 넣지 않는다
    explicit Desk(std::function<bool()> locked) : locked_(std::move(locked)) {
        ComPtr<IUIAutomation2> two; if (SUCCEEDED(CoCreateInstance(__uuidof(CUIAutomation8), nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&two))) && two) { two->put_ConnectionTimeout(3000); two->put_TransactionTimeout(6000); two.As(&ua_); }  // 응답 없는 앱에 묶이지 않는다
    }
    bool ready() const { return ua_ != nullptr; }
    bool locked() override { return locked_ && locked_(); }

    press::App find(const std::string& said, const std::string& real) override {
        const auto windows = pcwin::openWindows();
        if (!testWindow.empty() && pc::squash(said) == pc::squash(testWindow)) {
            const pcwin::WinInfo* one = nullptr; size_t n = 0; for (const auto& i : windows) if (i.w.title == testWindow) { one = &i; ++n; }
            return n == 1 && !one->w.elevated ? press::App{one->w.title, pcwin::utf8(one->path), false, one->w.handle, ""} : press::App{"", "", false, 0, "“" + said + "” 창을 하나로 정하지 못했어."};
        }
        if (menu_.empty()) menu_ = pcwin::startApps();
        const pc::Found f = pcwin::launchTargets(real.empty() ? said : said + " > " + real, menu_, [](const std::wstring& e) { return pcwin::needsAdmin(e); });
        const bool got = f.fail == pc::Failure::None && !pc::opensSite(pc::Action::Launch, f);
        if (!got) return {"", "", false, 0, f.fail == pc::Failure::NoPermission ? "관리자 권한이 필요한 앱이라 열지 않아." : "“" + said + "” 앱을 찾지 못했어."};
        if (f.items.size() != 1 || f.items[0].unsure) { std::string names; for (size_t i = 0; i < f.items.size() && i < 4; ++i) names += (i ? ", " : "") + f.items[i].label; return {"", "", false, 0, "“" + said + "”이 어느 앱인지 확실하지 않아서 열지 않았어. 혹시 " + names + " 중에 있어?"}; }
        press::App a{f.items[0].label, f.items[0].path, f.items[0].partly, 0, ""};
        for (const auto& i : windows) if (!i.w.elevated && pcwin::belongs(i, f.items[0])) { a.window = i.w.handle; break; }  // 여럿이면 가장 위의 창(사용자가 마지막에 본 것)
        return a;
    }
    press::Window open(const press::App& a) override {
        found_.clear(); before_.clear(); target_ = a.path; const auto windows = pcwin::openWindows(); for (const auto& i : windows) before_.insert(i.w.handle);
        if (a.window) for (const auto& i : windows) if (i.w.handle == a.window) { press::Window w = made(i); toFront(w, a.label); if (IsIconic(hwnd(w))) { w.open = false; w.why = "창이 최소화돼 있는데 다시 펼치지 못해서 멈췄어."; } return w; }
        const Processes was; const pc::Done d = pc_.run(pc::Action::Launch, {a.label, a.path, "", 0, 0}); press::Window w; if (d.fail != pc::Failure::None) { w.why = d.detail; return w; }
        for (const auto& i : pcwin::openWindows()) if (i.w.handle == d.opened.window) {
            w = made(i); const bool shared = i.w.exe == "applicationframehost"; w.launched = !before_.count(w.handle) && !was.has(a.path) && (shared || !was.paths.count(pcwin::lowerW(i.path)));  // 켜기 전에 돌던 앱이면 도구가 켠 것이 아니다
            toFront(w, a.label); return w;
        }
        w.why = "앱 창이 떴다가 사라져서 멈췄어."; return w;
    }
    press::Page look(const press::Window& w, bool wait) override {
        press::Page p = once(w); const auto end = std::chrono::steady_clock::now() + std::chrono::milliseconds(wait ? 10000 : 2500);
        const auto thin = [](const press::Page& x) { size_t n = 0; for (const auto& i : x.items) n += press::usable(i) && !press::acts(i.name); return n < 4; };  // 창 틀의 단추뿐이다. 브라우저 틀을 쓰는 앱은 첫 질의 뒤에야 정보를 낸다
        for (int calm = 0; p.open && (!p.why.empty() || thin(p) || (wait && calm < 2)) && std::chrono::steady_clock::now() < end;) { Sleep(500); press::Page n = once(w); calm = press::fingerprint(n) == press::fingerprint(p) ? calm + 1 : 0; p = std::move(n); }
        return p;
    }
    press::Pressed press(const press::Window& w, const press::Item& i) override {
        const auto it = found_.find(i.key); if (!alive(w) || !IsWindowEnabled(hwnd(w)) || it == found_.end()) return press::Pressed::Gone;
        IUIAutomationElement* e = it->second.Get(); BSTR b = nullptr; BOOL on = FALSE, off = TRUE;
        if (FAILED(e->get_CurrentName(&b)) || take(b) != i.name || FAILED(e->get_CurrentIsEnabled(&on)) || !on || FAILED(e->get_CurrentIsOffscreen(&off)) || off) return press::Pressed::Gone;
        const auto get = [&](PATTERNID id, auto& out) { return SUCCEEDED(e->GetCurrentPatternAs(id, IID_PPV_ARGS(&out))) && out; };
        ComPtr<IUIAutomationInvokePattern> invoke; ComPtr<IUIAutomationTogglePattern> toggle; ComPtr<IUIAutomationSelectionItemPattern> select; ComPtr<IUIAutomationExpandCollapsePattern> expand; HRESULT r = UIA_E_NOTSUPPORTED;
        const bool pick = i.kind == press::Kind::Tab || i.kind == press::Kind::Radio;
        if (pick && get(UIA_SelectionItemPatternId, select)) r = select->Select();
        else if (i.kind == press::Kind::Check && get(UIA_TogglePatternId, toggle)) r = toggle->Toggle();
        else if (get(UIA_InvokePatternId, invoke)) r = invoke->Invoke();
        else if (get(UIA_TogglePatternId, toggle)) r = toggle->Toggle();
        else if (get(UIA_ExpandCollapsePatternId, expand)) { ExpandCollapseState s{}; expand->get_CurrentExpandCollapseState(&s); r = s == ExpandCollapseState_Expanded ? expand->Collapse() : expand->Expand(); }
        else return press::Pressed::NoWay;
        Sleep(600); if (SUCCEEDED(r)) return press::Pressed::Yes;
        return r == static_cast<HRESULT>(UIA_E_ELEMENTNOTAVAILABLE) || r == static_cast<HRESULT>(UIA_E_ELEMENTNOTENABLED) ? press::Pressed::Gone : r == static_cast<HRESULT>(UIA_E_NOTSUPPORTED) ? press::Pressed::NoWay : press::Pressed::Unsure;
    }
    std::string read(const press::Window& w) override {
        const std::string name = w.path.substr(w.path.find_last_of('\\') + 1); const pc::Done d = pc_.run(pc::Action::Read, target(w, w.title + " (" + name + ")"));
        return d.fail != pc::Failure::None || frameOnly(d.material, w.title) ? std::string() : d.material;
    }
    // 도구가 켠 앱의 창만 닫는다. 닫으라는 요청만 보내고 강제로 끝내지 않는다. 저장할지 묻는 창은 그대로 둔다
    std::string close(const press::Window& w) {
        if (!w.launched) return "닫지 않음(전부터 돌던 앱)"; const bool shared = pc::endsWith(pc::lowerAscii(w.path), "applicationframehost.exe");
        for (int round = 0; round < 4; ++round) {
            std::vector<HWND> left; for (const auto& i : pcwin::openWindows()) if (i.w.handle == w.handle || (!shared && i.w.pid == w.pid && !before_.count(i.w.handle))) left.push_back(reinterpret_cast<HWND>(i.w.handle));
            if (left.empty()) return target_.empty() || !Processes().has(target_) ? "닫음" : "창은 닫음(앱은 뒤에서 돌고 있음)"; if (round < 3) for (const HWND h : left) PostMessageW(h, WM_CLOSE, 0, 0); Sleep(1200);
        }
        return "닫히지 않음(저장할지 묻는 창이 있을 수 있음)";
    }
private:
    press::Page once(const press::Window& w) {
        press::Page p; if (!alive(w)) { p.open = false; return p; } p.busy = !IsWindowEnabled(hwnd(w)); const auto fail = [&] { p.items.clear(); p.why = "이 앱의 단추를 읽지 못했어."; return p; };
        ComPtr<IUIAutomationElement> root, secret; if (!ua_ || FAILED(ua_->ElementFromHandle(hwnd(w), &root)) || !root) return fail();
        const auto is = [&](PROPERTYID id, long v, bool flag) { VARIANT x; VariantInit(&x); x.vt = static_cast<VARTYPE>(flag ? VT_BOOL : VT_I4); if (flag) x.boolVal = v ? VARIANT_TRUE : VARIANT_FALSE; else x.lVal = v; ComPtr<IUIAutomationCondition> c; ua_->CreatePropertyCondition(id, x, &c); return c; };
        ComPtr<IUIAutomationCondition> hidden; if (FAILED(ua_->CreateAndCondition(is(UIA_IsPasswordPropertyId, 1, true).Get(), is(UIA_IsOffscreenPropertyId, 0, true).Get(), &hidden)) || FAILED(root->FindFirst(TreeScope_Subtree, hidden.Get(), &secret))) return fail();  // 암호 칸이 있는지 모르면 다루지 않는다
        p.password = secret != nullptr;
        ComPtr<IUIAutomationCondition> kinds; for (const long t : {UIA_ButtonControlTypeId, UIA_SplitButtonControlTypeId, UIA_MenuItemControlTypeId, UIA_TabItemControlTypeId, UIA_CheckBoxControlTypeId, UIA_RadioButtonControlTypeId}) { const auto c = is(UIA_ControlTypePropertyId, t, false); if (!kinds) { kinds = c; continue; } ComPtr<IUIAutomationCondition> either; if (FAILED(ua_->CreateOrCondition(kinds.Get(), c.Get(), &either))) return fail(); kinds = either; }
        ComPtr<IUIAutomationCacheRequest> cache; ComPtr<IUIAutomationElementArray> all; int n = 0; if (FAILED(ua_->CreateCacheRequest(&cache))) return fail();
        for (const PROPERTYID id : {UIA_NamePropertyId, UIA_HelpTextPropertyId, UIA_AutomationIdPropertyId, UIA_ControlTypePropertyId, UIA_IsEnabledPropertyId, UIA_IsOffscreenPropertyId, UIA_BoundingRectanglePropertyId, UIA_RuntimeIdPropertyId, UIA_IsInvokePatternAvailablePropertyId, UIA_IsTogglePatternAvailablePropertyId, UIA_IsSelectionItemPatternAvailablePropertyId, UIA_IsExpandCollapsePatternAvailablePropertyId, UIA_ToggleToggleStatePropertyId, UIA_SelectionItemIsSelectedPropertyId}) cache->AddProperty(id);
        if (FAILED(root->FindAllBuildCache(TreeScope_Descendants, kinds.Get(), cache.Get(), &all)) || !all || FAILED(all->get_Length(&n))) return fail();
        RECT box{}; GetWindowRect(hwnd(w), &box); found_.clear();
        for (int k = 0; k < n && k < 5000; ++k) {
            ComPtr<IUIAutomationElement> e; if (FAILED(all->GetElement(k, &e)) || !e) return fail(); press::Item i; BSTR b = nullptr; CONTROLTYPEID t = 0; BOOL on = FALSE, off = TRUE; RECT r{}, cross{};
            if (SUCCEEDED(e->get_CachedName(&b))) i.name = take(b); b = nullptr; if (SUCCEEDED(e->get_CachedHelpText(&b))) i.help = take(b); b = nullptr; if (SUCCEEDED(e->get_CachedAutomationId(&b))) i.id = take(b);
            e->get_CachedControlType(&t); e->get_CachedIsEnabled(&on); e->get_CachedIsOffscreen(&off); e->get_CachedBoundingRectangle(&r);
            i.kind = t == UIA_MenuItemControlTypeId ? press::Kind::Menu : t == UIA_TabItemControlTypeId ? press::Kind::Tab : t == UIA_CheckBoxControlTypeId ? press::Kind::Check : t == UIA_RadioButtonControlTypeId ? press::Kind::Radio : press::Kind::Button;
            i.enabled = on != FALSE; i.visible = !off && IntersectRect(&cross, &r, &box); i.l = r.left; i.t = r.top; i.r = r.right; i.b = r.bottom;
            const auto value = [&](PROPERTYID id) { VARIANT v; VariantInit(&v); long out = -1; if (SUCCEEDED(e->GetCachedPropertyValue(id, &v))) out = v.vt == VT_BOOL ? (v.boolVal != VARIANT_FALSE) : v.vt == VT_I4 ? v.lVal : -1; VariantClear(&v); return out; };
            const bool toggles = value(UIA_IsTogglePatternAvailablePropertyId) == 1, selects = value(UIA_IsSelectionItemPatternAvailablePropertyId) == 1;
            i.can = toggles || value(UIA_IsInvokePatternAvailablePropertyId) == 1 || value(UIA_IsExpandCollapsePatternAvailablePropertyId) == 1 || (selects && (i.kind == press::Kind::Tab || i.kind == press::Kind::Radio));
            if (toggles) { const long s = value(UIA_ToggleToggleStatePropertyId); i.on = s == 0 || s == 1 ? static_cast<int>(s) : -1; } else if (selects) i.on = static_cast<int>(value(UIA_SelectionItemIsSelectedPropertyId));
            VARIANT id; VariantInit(&id); if (SUCCEEDED(e->GetCachedPropertyValue(UIA_RuntimeIdPropertyId, &id)) && id.vt == (VT_I4 | VT_ARRAY)) { long lo = 0, hi = -1; SafeArrayGetLBound(id.parray, 1, &lo); SafeArrayGetUBound(id.parray, 1, &hi); for (; lo <= hi; ++lo) { int x = 0; SafeArrayGetElement(id.parray, &lo, &x); i.key += std::to_string(x) + "."; } } VariantClear(&id);
            if (i.key.empty()) i.can = false; else found_[i.key] = e; p.items.push_back(std::move(i));
        }
        return p;
    }
};

}  // namespace presswin
