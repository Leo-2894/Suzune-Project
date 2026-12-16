#pragma once
// 유튜브에서 찾아 틀기(Issue #139 §4-1)의 실제 화면: 크롬·엣지 창의 접근성 정보와 미디어 세션. 화면 캡처와 브라우저 안 스크립트는 쓰지 않는다.
// 제목에 YouTube 가 든 창의 지금 탭만 본다. 그 밖의 창은 문서를 읽지 않는다. 암호 칸은 이름을 읽지 않는다.
// 누르는 것은 플레이어의 재생 단추와, 유튜브가 보여 주는 건너뛰기 단추뿐이다.
#include <windows.h>
#include <shlwapi.h>
#include <map>
#include <string>
#include <vector>
#include "files.hpp"
#include "pcwin.hpp"
#include "smtc.hpp"
#include "youtube.hpp"

namespace ytwin {

using Microsoft::WRL::ComPtr;

class WinEyes : public yt::Eyes {
public:
    std::function<bool(const std::wstring& target, const std::wstring& exe)> openWith = files::shellOpen;  // 시험 도구는 임시 프로필로 바꿔 넣는다
    std::function<bool(HWND)> mine = [](HWND) { return true; };                                            // 시험 도구는 자기 창만 본다

    void begin() override { com_ = CoInitializeEx(nullptr, COINIT_MULTITHREADED); }
    void end() override { found_.clear(); ua_.Reset(); if (SUCCEEDED(com_)) CoUninitialize(); com_ = E_FAIL; }

    std::string defaultBrowser() override {
        wchar_t b[MAX_PATH * 2]; DWORD n = static_cast<DWORD>(std::size(b));
        if (FAILED(AssocQueryStringW(ASSOCF_NONE, ASSOCSTR_EXECUTABLE, L"https", L"open", b, &n))) return "other";
        const std::string exe = pc::lowerAscii(pcwin::utf8(b)), name = exe.substr(exe.find_last_of("\\/") + 1);
        for (const auto& x : kExe) if (name == pcwin::utf8(x.second)) return x.first;
        return "other";
    }
    bool installed(const std::string& browser) override { return !exeOf(browser).empty(); }
    bool open(const std::string& url, const std::string& browser) override { return openWith(pcwin::wide(url), browser.empty() ? std::wstring() : exeOf(browser)); }

    std::vector<yt::Doc> docs() override {
        std::vector<yt::Doc> out; ComPtr<IUIAutomationCondition> doc; ComPtr<IUIAutomationCacheRequest> cache;
        VARIANT v; v.vt = VT_I4; v.lVal = UIA_DocumentControlTypeId;
        if (!ok() || FAILED(ua_->CreatePropertyCondition(UIA_ControlTypePropertyId, v, &doc)) || FAILED(ua_->CreateCacheRequest(&cache))) return out;
        cache->AddProperty(UIA_ValueValuePropertyId); cache->AddProperty(UIA_RuntimeIdPropertyId);
        std::map<std::string, Seen> now;
        for (HWND h : windows()) {
            ComPtr<IUIAutomationElement> root; ComPtr<IUIAutomationElementArray> all; int n = 0;
            if (FAILED(ua_->ElementFromHandle(h, &root)) || !root || FAILED(root->FindAllBuildCache(TreeScope_Descendants, doc.Get(), cache.Get(), &all)) || !all) continue;
            all->get_Length(&n);
            for (int i = 0; i < n; ++i) {
                ComPtr<IUIAutomationElement> e; if (FAILED(all->GetElement(i, &e)) || !e) continue;
                const std::string u = value(e.Get(), true), id = idOf(e.Get());
                if (u.empty() || id.empty()) continue;
                now[id] = {e, h}; out.push_back({id, u});
            }
        }
        found_.swap(now);
        return out;
    }
    std::string url(const std::string& id) override { IUIAutomationElement* e = get(id); return e ? value(e, false) : std::string(); }
    std::vector<yt::Node> nodes(const std::string& id) override { std::vector<yt::Node> out; IUIAutomationElement* e = get(id); if (e) scan(e, [&](const yt::Node& n, const yt::Control&, IUIAutomationElement*) { out.push_back(n); }); return out; }

    bool hidden(const std::string& id) override {
        if (!id.empty()) { const auto it = found_.find(id); return it != found_.end() && pcwin::buried(it->second.window); }
        const std::vector<HWND> all = windows();
        return !all.empty() && std::all_of(all.begin(), all.end(), pcwin::buried);
    }

    yt::Press skip(const std::string& id) override {
        ComPtr<IUIAutomationElement> p = player(id); if (!p) return yt::Press::None;
        std::vector<yt::Control> cs; std::vector<ComPtr<IUIAutomationElement>> es;
        scan(p.Get(), [&](const yt::Node&, const yt::Control& c, IUIAutomationElement* e) { cs.push_back(c); es.push_back(e); });
        const int at = yt::skipTarget(cs);
        return at < 0 ? yt::Press::None : invoke(es[static_cast<size_t>(at)].Get()) ? yt::Press::Done : yt::Press::Failed;
    }
    bool play(const std::string& id) override {
        ComPtr<IUIAutomationElement> p = player(id), hit; if (!p) return false;
        scan(p.Get(), [&](const yt::Node&, const yt::Control& c, IUIAutomationElement* e) { if (!hit && c.button && c.enabled && yt::playButton(yt::clean(c.name))) hit = e; });
        return hit && invoke(hit.Get());
    }
    bool media(std::vector<yt::Session>& out) override {
        std::vector<smtc::Session> all; out.clear();
        if (!smtc::sessions(all)) return false;
        for (const auto& s : all) out.push_back({s.app, s.title, s.playing, s.endSec});
        return true;
    }
    bool pause(const yt::Session& s) override { return smtc::pause(s.app, s.title); }

private:
    static inline const std::vector<std::pair<std::string, std::wstring>> kExe = {{"chrome", L"chrome.exe"}, {"edge", L"msedge.exe"}, {"firefox", L"firefox.exe"}, {"whale", L"whale.exe"}};
    static std::wstring exeOf(const std::string& browser) { for (const auto& x : kExe) if (x.first == browser) return files::installedBrowser(x.second); return {}; }

    bool ok() {
        if (ua_) return true;
        if (FAILED(CoCreateInstance(__uuidof(CUIAutomation8), nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&ua_)))) return false;
        ua_->put_ConnectionTimeout(3000); ua_->put_TransactionTimeout(5000);  // 멈춘 브라우저가 앱을 붙잡지 않게
        return true;
    }
    std::vector<HWND> windows() const {  // 제목에 YouTube 가 든 크롬·엣지 창(읽어 들이는 중에는 제목이 주소다). 로봇 확인 화면의 제목은 google.com/sorry 주소다
        struct Ctx { const WinEyes* me; std::vector<HWND> out; } c{this, {}};
        EnumWindows([](HWND h, LPARAM p) -> BOOL {
            Ctx& x = *reinterpret_cast<Ctx*>(p); wchar_t cls[64] = L"", t[512] = L""; GetClassNameW(h, cls, 64);
            if (!IsWindowVisible(h) || std::wstring(cls) != L"Chrome_WidgetWin_1" || !GetWindowTextW(h, t, 512)) return TRUE;
            const std::string title = pc::lowerAscii(pcwin::utf8(t));
            if (title.find("youtube") == std::string::npos && title.find("google.com/sorry") == std::string::npos) return TRUE;
            if (browser(h) && x.me->mine(h)) x.out.push_back(h);
            return TRUE;
        }, reinterpret_cast<LPARAM>(&c));
        return c.out;
    }
    static bool browser(HWND h) {  // 같은 창 이름을 쓰는 다른 앱(VS Code, Discord …)은 뺀다
        DWORD pid = 0; GetWindowThreadProcessId(h, &pid);
        HANDLE p = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid); if (!p) return false;
        wchar_t b[MAX_PATH * 2]; DWORD n = static_cast<DWORD>(std::size(b)); const bool got = QueryFullProcessImageNameW(p, 0, b, &n) != FALSE; CloseHandle(p);
        const std::string exe = got ? pc::lowerAscii(pcwin::utf8(b)) : std::string(), name = exe.substr(exe.find_last_of("\\/") + 1);
        return name == "chrome.exe" || name == "msedge.exe";
    }
    IUIAutomationElement* get(const std::string& id) { const auto it = found_.find(id); return it == found_.end() ? nullptr : it->second.doc.Get(); }
    static std::string text(BSTR b) { std::string s = b ? pcwin::utf8(std::wstring(b, SysStringLen(b))) : std::string(); SysFreeString(b); return s; }
    static std::string value(IUIAutomationElement* e, bool cached) {
        VARIANT v; VariantInit(&v); std::string s;
        if (SUCCEEDED(cached ? e->GetCachedPropertyValue(UIA_ValueValuePropertyId, &v) : e->GetCurrentPropertyValue(UIA_ValueValuePropertyId, &v)) && v.vt == VT_BSTR && v.bstrVal) s = pcwin::utf8(std::wstring(v.bstrVal, SysStringLen(v.bstrVal)));
        VariantClear(&v); return s;
    }
    static std::string idOf(IUIAutomationElement* e) {
        SAFEARRAY* a = nullptr; std::string s; LONG lo = 0, hi = -1;
        if (FAILED(e->GetRuntimeId(&a)) || !a) return s;
        SafeArrayGetLBound(a, 1, &lo); SafeArrayGetUBound(a, 1, &hi);
        for (LONG i = lo; i <= hi; ++i) { int x = 0; if (SUCCEEDED(SafeArrayGetElement(a, &i, &x))) s += std::to_string(x) + "."; }
        SafeArrayDestroy(a); return s;
    }
    static bool invoke(IUIAutomationElement* e) { ComPtr<IUIAutomationInvokePattern> p; return SUCCEEDED(e->GetCurrentPatternAs(UIA_InvokePatternId, IID_PPV_ARGS(&p))) && p && SUCCEEDED(p->Invoke()); }
    ComPtr<IUIAutomationElement> player(const std::string& id) {  // 문서 안의 movie_player
        ComPtr<IUIAutomationElement> p; ComPtr<IUIAutomationCondition> c; IUIAutomationElement* doc = get(id); if (!doc) return nullptr;
        VARIANT v; v.vt = VT_BSTR; v.bstrVal = SysAllocString(L"movie_player");
        const HRESULT made = ua_->CreatePropertyCondition(UIA_AutomationIdPropertyId, v, &c); VariantClear(&v);
        return FAILED(made) || FAILED(doc->FindFirst(TreeScope_Descendants, c.Get(), &p)) ? nullptr : p;
    }
    template <class F> void scan(IUIAutomationElement* top, F f) {  // 문서 순서. 한 번의 호출로 묶어 읽는다
        ComPtr<IUIAutomationCacheRequest> cache; ComPtr<IUIAutomationCondition> view; ComPtr<IUIAutomationElementArray> all; int n = 0;
        if (FAILED(ua_->CreateCacheRequest(&cache)) || FAILED(ua_->get_ControlViewCondition(&view))) return;
        for (PROPERTYID p : {UIA_NamePropertyId, UIA_ControlTypePropertyId, UIA_IsPasswordPropertyId, UIA_ValueValuePropertyId, UIA_IsEnabledPropertyId, UIA_IsOffscreenPropertyId, UIA_BoundingRectanglePropertyId}) cache->AddProperty(p);
        if (FAILED(top->FindAllBuildCache(TreeScope_Descendants, view.Get(), cache.Get(), &all)) || !all) return;
        all->get_Length(&n);
        for (int i = 0; i < n && i < 20000; ++i) {
            ComPtr<IUIAutomationElement> e; BOOL pw = TRUE, on = FALSE, off = TRUE; CONTROLTYPEID t = 0; RECT r{}; BSTR b = nullptr;
            if (FAILED(all->GetElement(i, &e)) || !e || FAILED(e->get_CachedIsPassword(&pw)) || pw) continue;
            e->get_CachedControlType(&t); e->get_CachedIsEnabled(&on); e->get_CachedIsOffscreen(&off); e->get_CachedBoundingRectangle(&r);
            yt::Node x; if (SUCCEEDED(e->get_CachedName(&b))) x.name = text(b);
            x.kind = t == UIA_HyperlinkControlTypeId ? yt::Kind::Link : t == UIA_ButtonControlTypeId ? yt::Kind::Button : t == UIA_TextControlTypeId ? yt::Kind::Text : yt::Kind::Other;
            if (x.kind == yt::Kind::Link) x.url = value(e.Get(), true);
            f(x, yt::Control{x.name, x.kind == yt::Kind::Button, !off && r.right > r.left && r.bottom > r.top, on != FALSE}, e.Get());
        }
    }
    HRESULT com_ = E_FAIL;
    ComPtr<IUIAutomation2> ua_;
    struct Seen { ComPtr<IUIAutomationElement> doc; HWND window = nullptr; };
    std::map<std::string, Seen> found_;  // 마지막 docs() 가 본 문서
};

}  // namespace ytwin
