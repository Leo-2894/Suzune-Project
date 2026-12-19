#pragma once
// 우리가 연 탭 하나만 읽고 누르기(Issue #144 순서 0 시제품, PR #145 e6ec4f2 에서 가져옴. 바꾼 것은 include 뿐). 크롬·엣지의 접근성 정보만 쓴다. 화면 캡처, 브라우저 안 스크립트, 원격 조종은 쓰지 않는다.
//
// 우리 탭을 알아보는 법(창 제목과 사이트 이름에 기대지 않는다)
// 1. 이 PC 안의 주소에 한 번만 쓰는 임의의 값을 넣어(http://127.0.0.1:포트/open/<128비트>) 새 탭으로 연다.
// 2. 주소가 그 값과 "정확히 같은 문서"를 찾아 달라고만 한다. 맞는 것 하나만 돌려받으므로 다른 탭의 주소·제목·글은 우리 쪽에 오지 않는다.
// 3. 그 창의 탭 줄에서 그때 골라져 있던 탭의 번호(RuntimeId)를 기억한다. 탭의 이름(=제목)은 요청하지도 않는다.
// 4. 확인되면 그 탭이 부탁한 주소로 옮겨 간다. 탭의 번호는 다른 사이트로 옮겨 가도 그대로다(문서의 번호는 바뀐다).
// 5. 읽을 때마다 그 번호의 탭이 골라져 있는지 먼저 본다. 아니면 문서를 건드리지 않는다.
// 6. 탭 줄을 본 때와 문서를 잡은 때 사이에 탭이 두 번 바뀌면 남의 문서를 잡을 수 있다(CI 의 크롬에서 0.035초마다 바꿔 실제로 생겼다). 그래서 읽기 전에 "우리 탭이 골라짐 → 지금 문서가 잡은 그 문서 → 우리 탭이 골라짐"을
//    0.02초 간격으로 세 번 맞춰 본 뒤에만 읽는다. 잡은 문서는 바뀌지 않으므로, 그 뒤에 탭을 바꿔도 우리 것만 읽힌다.
// 7. 크롬은 뒤로 간 탭의 문서를 창 바로 아래에 잠시 남긴다. 그래서 처음 확인한 본문 자리에 있는 문서만 본다. 번역 풍선 같은 것에도 탭이 있어, 본문과 가장 가까운 묶음의 탭만 탭 줄로 본다.
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <bcrypt.h>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <memory>
#include <mutex>
#include <thread>
#include "../../src/pcwin.hpp"
#include "../../src/smtc.hpp"
#include "../../src/winhttp.hpp"
#include "eyes.hpp"
#include "safe.hpp"

namespace site {

using Microsoft::WRL::ComPtr;

// 이 PC 안(127.0.0.1)에서만 답하는 작은 서버. 표시 주소와 시험용 사이트가 쓴다
class Local {
public:
    struct Reply { int status = 200; std::string type = "text/html; charset=utf-8", body, extra; };
    using Handler = std::function<Reply(const std::string& path, const std::string& host)>;
    bool start(Handler h) {
        handler_ = std::move(h); WSADATA w; if (WSAStartup(MAKEWORD(2, 2), &w)) return false;
        listen_ = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP); sockaddr_in a{}; a.sin_family = AF_INET; a.sin_addr.s_addr = htonl(INADDR_LOOPBACK); int n = sizeof a;
        if (listen_ == INVALID_SOCKET || bind(listen_, reinterpret_cast<sockaddr*>(&a), n) || listen(listen_, 16) || getsockname(listen_, reinterpret_cast<sockaddr*>(&a), &n)) return false;
        port = ntohs(a.sin_port);
        th_ = std::thread([this] { for (;;) { const SOCKET s = accept(listen_, nullptr, nullptr); if (s == INVALID_SOCKET) return; ++busy_; std::thread([this, s] { serve(s); closesocket(s); --busy_; }).detach(); } });
        return true;
    }
    ~Local() { if (listen_ != INVALID_SOCKET) closesocket(listen_); if (th_.joinable()) th_.join(); while (busy_) std::this_thread::sleep_for(std::chrono::milliseconds(10)); }
    int port = 0;
private:
    void serve(SOCKET s) {
        DWORD wait = 5000; setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, reinterpret_cast<const char*>(&wait), sizeof wait);
        std::string in; char b[2048]; while (in.size() < 32768 && in.find("\r\n\r\n") == std::string::npos) { const int n = recv(s, b, sizeof b, 0); if (n <= 0) return; in.append(b, static_cast<size_t>(n)); }
        if (in.rfind("GET ", 0) != 0) return;
        const size_t e = in.find(' ', 4), h = lower(in).find("\r\nhost:"); const std::string host = h == std::string::npos ? "" : clean(in.substr(h + 7, in.find("\r\n", h + 2) - h - 7));
        const Reply r = handler_(in.substr(4, e - 4), host);
        const std::string out = "HTTP/1.1 " + std::to_string(r.status) + " X\r\nContent-Type: " + r.type + "\r\nCache-Control: no-store\r\nReferrer-Policy: no-referrer\r\n" + r.extra + "Content-Length: " + std::to_string(r.body.size()) + "\r\nConnection: close\r\n\r\n" + r.body;
        for (size_t at = 0; at < out.size();) { const int n = send(s, out.data() + at, static_cast<int>(out.size() - at), 0); if (n <= 0) return; at += static_cast<size_t>(n); }
        shutdown(s, SD_SEND); while (recv(s, b, sizeof b, 0) > 0) {}
    }
    Handler handler_; SOCKET listen_ = INVALID_SOCKET; std::thread th_; std::atomic<int> busy_{0};
};

// 이름을 푼 주소가 내부망인가. 풀리지 않으면 어차피 열리지 않는다
inline bool innerHost(const Url& u) {
    if (innerName(u.host)) return true;
    WSADATA w; if (WSAStartup(MAKEWORD(2, 2), &w)) return true;
    addrinfo hint{}, *list = nullptr; hint.ai_socktype = SOCK_STREAM; bool in = false;
    if (getaddrinfo(u.host.c_str(), nullptr, &hint, &list) == 0) for (const addrinfo* a = list; a; a = a->ai_next) {
        unsigned long v = 0;
        if (a->ai_family == AF_INET) v = ntohl(reinterpret_cast<const sockaddr_in*>(a->ai_addr)->sin_addr.s_addr);
        else if (a->ai_family == AF_INET6) { const unsigned char* b = reinterpret_cast<const sockaddr_in6*>(a->ai_addr)->sin6_addr.s6_addr; static const unsigned char map[12] = {0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0xFF, 0xFF}; if (memcmp(b, map, 12) == 0) v = (static_cast<unsigned long>(b[12]) << 24) | (b[13] << 16) | (b[14] << 8) | b[15]; else { in = in || (b[0] & 0xE0) != 0x20; continue; } }  // 2000::/3 만 공개 주소다
        else continue;
        const unsigned long a8 = v >> 24, a16 = v >> 16; in = in || a8 == 0 || a8 == 10 || a8 == 127 || a8 >= 224 || a16 == 0xA9FE || a16 == 0xC0A8 || (a16 >= 0xAC10 && a16 <= 0xAC1F) || (a16 >= 0x6440 && a16 <= 0x647F);
    }
    if (list) freeaddrinfo(list);
    WSACleanup(); return in;
}
// robots.txt. 다른 곳으로 보내면 5번까지 따라간다(RFC 9309 2.3.1.2). 없거나 읽지 못하면 빈 글
inline std::string fetchRobots(const Url& from, const std::function<bool(const Url&)>& inner) {
    Url u = from; u.path = "/robots.txt";
    for (int i = 0; i < 6; ++i) {
        if (inner(u)) return {};
        WinHttpTransport::Target t; t.host = pcwin::wide(u.host); t.port = static_cast<INTERNET_PORT>(u.port); t.path = pcwin::wide(u.path); t.secure = u.scheme == "https"; t.timeoutMs = 8000;
        const HttpResponse r = WinHttpTransport(t).request(L"GET", "", "");
        if (r.status == 200) return r.body;
        if (r.status < 300 || r.status >= 400 || r.location.empty()) return {};
        const std::string to = r.location[0] == '/' ? u.scheme + "://" + u.host + ":" + std::to_string(u.port) + r.location : r.location;
        if (!(u = parse(to)).ok) return {};
    }
    return {};
}

class WinTab : public Eyes {
public:
    std::function<bool(const std::string& url)> openWith;                  // 새 탭으로 연다
    std::function<bool(HWND)> mine = [](HWND) { return true; };            // 시험 도구는 자기가 띄운 브라우저만 보게 한 겹 더 막는다
    struct Act { bool done = false, same = false, frontBefore = false, frontAfter = false, input = false; long long ms = 0; } last;  // 마지막 누르기: 시험 브라우저가 맨 앞이었나, 누른 뒤 앞으로 나왔나, 그사이 입력이 생겼나
    std::function<bool()> halt = [] { return false; };                     // 여는 동안에도 멈출 수 있게
    int confirm = 3, caught = 0;                                           // 읽기 전에 맞춰 보는 횟수(0 은 시험에서 견줄 때만), 거기서 걸러 낸 수
    int freshTabs = 0; bool freshInput = false;                             // 우리 탭이 안 골라졌을 때: 누른 뒤 새로 생긴 탭의 수, 그사이 입력
    int frames = 0, looks = 0; long long lookMs = 0;                       // 뺀 다른 사이트의 끼워 넣은 칸, 탭 줄을 본 횟수와 시간

    WinTab() { com_ = CoInitializeEx(nullptr, COINIT_MULTITHREADED); }
    ~WinTab() override { el_.clear(); tab_.Reset(); ua_.Reset(); if (SUCCEEDED(com_)) CoUninitialize(); }
    HWND window() const { return win_; }

    bool open(const std::string& url) override {
        win_ = nullptr; tab_.Reset(); tabId_.clear(); pane_.clear(); el_.clear(); pressAt_ = -100000;
        unsigned char r[16]; if (!ready() || BCryptGenRandom(nullptr, r, sizeof r, BCRYPT_USE_SYSTEM_PREFERRED_RNG)) return false;
        std::string key; for (unsigned char c : r) { char h[3]; sprintf_s(h, "%02x", c); key += h; }
        struct Go { std::mutex m; std::condition_variable cv; bool ok = false, over = false; }; auto go = std::make_shared<Go>();
        Local door;
        if (!door.start([=](const std::string& path, const std::string&) {
            Local::Reply a; if (path == "/open/" + key) { a.body = "<!doctype html><meta charset=utf-8><title>스즈네</title><p>여는 중<script>fetch('/go/" + key + "').then(r=>r.ok?r.text():'').then(u=>{if(u)location.replace(u)})</script>"; return a; }
            a.status = 404; a.type = "text/plain"; if (path != "/go/" + key) return a;
            std::unique_lock<std::mutex> lk(go->m); go->cv.wait_for(lk, std::chrono::seconds(25), [&] { return go->ok || go->over; }); if (go->ok) { a.status = 200; a.body = url; } return a; })) return false;
        const std::string mark = "http://127.0.0.1:" + std::to_string(door.port) + "/open/" + key; bool found = false;
        if (openWith(mark)) for (const long long from = ms(); !found && !halt() && ms() - from < 20000; nap(200)) found = bind(mark);
        { std::lock_guard<std::mutex> lk(go->m); go->ok = found; go->over = true; } go->cv.notify_all();
        if (!found) return false;
        for (const long long from = ms(); !halt() && ms() - from < 20000; nap(200)) { std::string u; const See s = where(u); if (s == See::Lost) return false; if (s == See::Ok && !u.empty() && u != mark) return true; }
        return false;
    }
    See where(std::string& url) override { ComPtr<IUIAutomationElement> d; const See s = pick(d); if (s == See::Ok) { url = text(d.Get(), UIA_ValueValuePropertyId, false); if (url.empty()) return See::Wait; } return s; }
    See read(Page& p) override {
        ComPtr<IUIAutomationElement> d, all; ComPtr<IUIAutomationCacheRequest> c; ComPtr<IUIAutomationCondition> raw; const See s = pick(d); if (s != See::Ok) return s;
        if (FAILED(ua_->CreateCacheRequest(&c)) || FAILED(c->put_TreeScope(TreeScope_Subtree)) || FAILED(ua_->get_RawViewCondition(&raw)) || FAILED(c->put_TreeFilter(raw.Get()))) return See::Wait;  // 목록 칸 안의 글(가격)은 raw 에만 나온다
        for (PROPERTYID x : {UIA_NamePropertyId, UIA_ControlTypePropertyId, UIA_IsPasswordPropertyId, UIA_ValueValuePropertyId, UIA_ValueIsReadOnlyPropertyId, UIA_IsTextPatternAvailablePropertyId, UIA_IsEnabledPropertyId, UIA_BoundingRectanglePropertyId, UIA_AriaRolePropertyId, UIA_ToggleToggleStatePropertyId, UIA_SelectionItemIsSelectedPropertyId, UIA_IsInvokePatternAvailablePropertyId}) c->AddProperty(x);
        if (FAILED(d->BuildUpdatedCache(c.Get(), &all)) || !all) return See::Wait;
        p = {}; el_.clear(); frames = 0; p.url = text(all.Get(), UIA_ValueValuePropertyId, true); p.title = text(all.Get(), UIA_NamePropertyId, true);
        walk(p, all.Get(), -1, 0, false); labels(p); seen_ = p.nodes; doc_ = d; return See::Ok;
    }
    bool press(size_t i, bool again) override {
        IUIAutomationElement* e = same(i); if (!e) return false;
        before(i); bool ok = false;
        ComPtr<IUIAutomationInvokePattern> in; ComPtr<IUIAutomationSelectionItemPattern> sel; ComPtr<IUIAutomationTogglePattern> tog; ComPtr<IUIAutomationLegacyIAccessiblePattern> old;
        if (again) ok = SUCCEEDED(e->GetCurrentPatternAs(UIA_LegacyIAccessiblePatternId, IID_PPV_ARGS(&old))) && old && SUCCEEDED(old->DoDefaultAction());
        else if ((seen_[i].kind == Kind::Tab || seen_[i].kind == Kind::Radio) && SUCCEEDED(e->GetCurrentPatternAs(UIA_SelectionItemPatternId, IID_PPV_ARGS(&sel))) && sel) ok = SUCCEEDED(sel->Select());
        else if (seen_[i].kind == Kind::Check && SUCCEEDED(e->GetCurrentPatternAs(UIA_TogglePatternId, IID_PPV_ARGS(&tog))) && tog) ok = SUCCEEDED(tog->Toggle());
        else ok = SUCCEEDED(e->GetCurrentPatternAs(UIA_InvokePatternId, IID_PPV_ARGS(&in))) && in && SUCCEEDED(in->Invoke());
        after(); return ok;
    }
    bool write(size_t i, const std::string& s) override {
        IUIAutomationElement* e = same(i); ComPtr<IUIAutomationValuePattern> v; if (!e) return false;
        before(i); e->SetFocus(); BSTR b = SysAllocString(pcwin::wide(s).c_str());
        const bool ok = SUCCEEDED(e->GetCurrentPatternAs(UIA_ValuePatternId, IID_PPV_ARGS(&v))) && v && SUCCEEDED(v->SetValue(b)); SysFreeString(b);
        for (int k = 0; ok && k < 10 && text(e, UIA_ValueValuePropertyId, false) != s; ++k) nap(50);
        after(); return ok && text(e, UIA_ValueValuePropertyId, false) == s;
    }
    // Enter 는 우리 창에만 보낸다(다른 창의 입력이 되지 않는다). 우리 탭이 골라져 있고 그 칸에 글자가 들어갈 자리일 때만
    bool enter(size_t i) override {
        if (i >= el_.size() || !el_[i] || !selected()) return false;
        BOOL on = FALSE; if (FAILED(el_[i]->get_CurrentHasKeyboardFocus(&on)) || !on) return false;
        before(i); PostMessageW(win_, WM_KEYDOWN, VK_RETURN, 0x001C0001); PostMessageW(win_, WM_CHAR, L'\r', 0x001C0001); PostMessageW(win_, WM_KEYUP, VK_RETURN, static_cast<LPARAM>(0xC01C0001)); after(); return true;
    }
    bool choose(size_t i, const std::string& value) override {  // 닫힌 목록에는 고를 것이 없을 때가 있어 펼쳐서 다시 본다
        if (pickOption(i, value)) return true;
        ComPtr<IUIAutomationExpandCollapsePattern> x; IUIAutomationElement* e = same(i);
        if (!e || FAILED(e->GetCurrentPatternAs(UIA_ExpandCollapsePatternId, IID_PPV_ARGS(&x))) || !x || FAILED(x->Expand())) return false;
        for (int k = 0; k < 6; ++k) { nap(200); if (pickOption(i, value)) return true; }
        x->Collapse(); return false;
    }
    bool back() override { if (!selected()) return false; PostMessageW(win_, WM_APPCOMMAND, reinterpret_cast<WPARAM>(win_), MAKELPARAM(0, APPCOMMAND_BROWSER_BACKWARD)); return true; }
    void scroll(size_t i) override { ComPtr<IUIAutomationScrollItemPattern> s; if (i < el_.size() && el_[i] && selected() && SUCCEEDED(el_[i]->GetCurrentPatternAs(UIA_ScrollItemPatternId, IID_PPV_ARGS(&s))) && s) s->ScrollIntoView(); }
    std::string playing() override {
        std::vector<smtc::Session> all; if (!smtc::sessions(all)) return {};
        for (const auto& s : all) { const std::string a = lower(s.app); if (s.playing && (a.find("chrome") != std::string::npos || a.find("edge") != std::string::npos)) return s.title.empty() ? "-" : s.title; }
        return {};
    }
    long long ms() override { return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count(); }
    void nap(int n) override { std::this_thread::sleep_for(std::chrono::milliseconds(n)); }

protected:
    bool pickOption(size_t i, const std::string& value) {
        IUIAutomationElement* e = same(i); if (!e) return false;
        ComPtr<IUIAutomationCondition> c; ComPtr<IUIAutomationElementArray> all; int n = 0; VARIANT v; v.vt = VT_I4; v.lVal = UIA_ListItemControlTypeId;
        if (FAILED(ua_->CreatePropertyCondition(UIA_ControlTypePropertyId, v, &c)) || FAILED(e->FindAll(TreeScope_Descendants, c.Get(), &all)) || !all) return false;
        all->get_Length(&n);
        for (int k = 0; k < n && k < 300; ++k) {
            ComPtr<IUIAutomationElement> o; ComPtr<IUIAutomationSelectionItemPattern> s; if (FAILED(all->GetElement(k, &o)) || squash(text(o.Get(), UIA_NamePropertyId, false)) != squash(value)) continue;
            before(i); const bool ok = SUCCEEDED(o->GetCurrentPatternAs(UIA_SelectionItemPatternId, IID_PPV_ARGS(&s))) && s && SUCCEEDED(s->Select()); after(); return ok;
        }
        return false;
    }
    struct Tab { std::string id; size_t in = 0; bool on = false; ComPtr<IUIAutomationElement> el; };
    struct Doc { std::string pane; ComPtr<IUIAutomationElement> el, in; };
    struct Shape { std::vector<Tab> tabs; std::vector<Doc> docs; };

    bool ready() { if (!ua_ && SUCCEEDED(CoCreateInstance(__uuidof(CUIAutomation8), nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&ua_)))) { ua_->put_ConnectionTimeout(3000); ua_->put_TransactionTimeout(8000); } return ua_ != nullptr; }
    static std::string text(IUIAutomationElement* e, PROPERTYID p, bool cached) {
        VARIANT v; VariantInit(&v); std::string s;
        if (SUCCEEDED(cached ? e->GetCachedPropertyValue(p, &v) : e->GetCurrentPropertyValue(p, &v)) && v.vt == VT_BSTR && v.bstrVal) s = pcwin::utf8(std::wstring(v.bstrVal, SysStringLen(v.bstrVal)));
        VariantClear(&v); return s;
    }
    static long number(IUIAutomationElement* e, PROPERTYID p) { VARIANT v; VariantInit(&v); long n = 0; if (SUCCEEDED(e->GetCachedPropertyValue(p, &v))) n = v.vt == VT_I4 ? v.lVal : v.vt == VT_BOOL ? (v.boolVal ? 1 : 0) : 0; VariantClear(&v); return n; }
    static std::string idOf(IUIAutomationElement* e) {
        SAFEARRAY* a = nullptr; std::string s; LONG lo = 0, hi = -1; if (FAILED(e->GetRuntimeId(&a)) || !a) return s;
        SafeArrayGetLBound(a, 1, &lo); SafeArrayGetUBound(a, 1, &hi);
        for (LONG i = lo; i <= hi; ++i) { int x = 0; if (SUCCEEDED(SafeArrayGetElement(a, &i, &x))) s += std::to_string(x) + "."; }
        SafeArrayDestroy(a); return s;
    }
    static bool browser(HWND h) {  // 같은 창 이름을 쓰는 다른 앱은 뺀다
        wchar_t cls[64] = L""; GetClassNameW(h, cls, 64); if (!IsWindowVisible(h) || std::wstring(cls) != L"Chrome_WidgetWin_1") return false;
        DWORD pid = 0; GetWindowThreadProcessId(h, &pid); HANDLE p = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid); if (!p) return false;
        const std::string exe = lower(pcwin::utf8(pcwin::processPath(p))); CloseHandle(p); const std::string name = exe.substr(exe.find_last_of("\\/") + 1);
        return name == "chrome.exe" || name == "msedge.exe";
    }
    // 창의 겉모양: 탭 줄의 탭(번호와 골라짐만)과 맨 위 문서. 문서 안으로는 들어가지 않고 이름은 요청하지 않는다
    Shape shape(HWND h) {
        Shape out; ComPtr<IUIAutomationElement> root; ComPtr<IUIAutomationCacheRequest> c; ComPtr<IUIAutomationCondition> any; const long long from = ms(); ++looks;
        if (!ready() || FAILED(ua_->ElementFromHandle(h, &root)) || !root || FAILED(ua_->CreateCacheRequest(&c)) || FAILED(ua_->get_ControlViewCondition(&any))) return out;
        c->AddProperty(UIA_ControlTypePropertyId); c->AddProperty(UIA_RuntimeIdPropertyId); c->AddProperty(UIA_SelectionItemIsSelectedPropertyId);
        std::vector<ComPtr<IUIAutomationElement>> todo{root}; std::vector<size_t> up{0}; size_t body = 0;  // up: 부모의 자리
        for (size_t at = 0; at < todo.size() && at < 1500; ++at) {
            ComPtr<IUIAutomationElementArray> kids; int n = 0; if (FAILED(todo[at]->FindAllBuildCache(TreeScope_Children, any.Get(), c.Get(), &kids)) || !kids) continue;
            kids->get_Length(&n);
            for (int i = 0; i < n; ++i) {
                ComPtr<IUIAutomationElement> e; if (FAILED(kids->GetElement(i, &e)) || !e) continue;
                const long t = number(e.Get(), UIA_ControlTypePropertyId);
                if (t == UIA_DocumentControlTypeId) { if (!at) continue; body = at; out.docs.push_back({idOf(todo[at].Get()), e, todo[at]}); }
                else if (t == UIA_TabItemControlTypeId) out.tabs.push_back({idOf(e.Get()), at, number(e.Get(), UIA_SelectionItemIsSelectedPropertyId) != 0, e});
                else { todo.push_back(e); up.push_back(at); }
            }
        }
        // 본문에서 위로 올라가며 처음으로 탭을 품은 자리를 찾는다. 자리 번호는 위에 있을수록 작으므로 함께 품은 자리는 번호를 견주며 오르면 나온다
        auto meet = [&](size_t a) { size_t b = body; while (a != b) (a > b ? a : b) = up[(std::max)(a, b)]; return a; };
        size_t best = 0; for (const Tab& t : out.tabs) best = (std::max)(best, meet(t.in));
        out.tabs.erase(std::remove_if(out.tabs.begin(), out.tabs.end(), [&](const Tab& t) { return !body || meet(t.in) != best; }), out.tabs.end());
        lookMs += ms() - from; return out;
    }
    ComPtr<IUIAutomationElement> exact(HWND h, const std::string& url) {  // 주소가 정확히 같은 문서. 다른 문서의 주소는 돌려받지 않는다
        ComPtr<IUIAutomationElement> root, d; ComPtr<IUIAutomationCondition> a, b, both; VARIANT t, u; t.vt = VT_I4; t.lVal = UIA_DocumentControlTypeId; u.vt = VT_BSTR; u.bstrVal = SysAllocString(pcwin::wide(url).c_str());
        const bool ok = SUCCEEDED(ua_->ElementFromHandle(h, &root)) && root && SUCCEEDED(ua_->CreatePropertyCondition(UIA_ControlTypePropertyId, t, &a)) && SUCCEEDED(ua_->CreatePropertyCondition(UIA_ValueValuePropertyId, u, &b)) && SUCCEEDED(ua_->CreateAndCondition(a.Get(), b.Get(), &both));
        VariantClear(&u); return ok && SUCCEEDED(root->FindFirst(TreeScope_Descendants, both.Get(), &d)) ? d : nullptr;
    }
    bool bind(const std::string& mark) {
        struct Ctx { const WinTab* me; std::vector<HWND> out; } c{this, {}};
        EnumWindows([](HWND h, LPARAM p) -> BOOL { Ctx& x = *reinterpret_cast<Ctx*>(p); if (browser(h) && x.me->mine(h)) x.out.push_back(h); return TRUE; }, reinterpret_cast<LPARAM>(&c));  // 위에 있는 창부터
        for (HWND h : c.out) {
            const auto d = exact(h, mark); if (!d) continue;
            const Shape s = shape(h); const std::string id = idOf(d.Get()); const Tab* on = nullptr; int n = 0; for (const Tab& t : s.tabs) if (t.on) { on = &t; ++n; }
            const auto at = std::find_if(s.docs.begin(), s.docs.end(), [&](const Doc& x) { return idOf(x.el.Get()) == id; });
            if (n != 1 || at == s.docs.end() || !exact(h, mark)) return false;  // 표시 문서가 지금 골라진 탭의 것이 아니면 다시 본다
            win_ = h; tab_ = on->el; tabId_ = on->id; pane_ = at->pane; return selected();
        }
        return false;
    }
    bool selected() { VARIANT v; VariantInit(&v); const bool on = tab_ && SUCCEEDED(tab_->GetCurrentPropertyValue(UIA_SelectionItemIsSelectedPropertyId, &v)) && v.vt == VT_BOOL && v.boolVal; VariantClear(&v); return on && IsWindow(win_); }
    See pick(ComPtr<IUIAutomationElement>& d) {
        if (!win_ || !IsWindow(win_)) return See::Lost;
        if (pcwin::buried(win_)) return See::Hidden;
        const Shape s = shape(win_); if (s.tabs.empty()) return IsWindow(win_) ? See::Wait : See::Lost;
        auto us = std::find_if(s.tabs.begin(), s.tabs.end(), [&](const Tab& t) { return t.id == tabId_; });
        if (us == s.tabs.end() || !us->on) {  // 우리가 누른 링크가 새 탭을 열었는가: 누른 지 10초 안, 새 탭이 꼭 하나, 그것이 골라짐, 그사이 사용자 입력이 없거나 주소가 누른 링크와 정확히 같음
            const Tab* fresh = nullptr; int n = 0; for (const Tab& t : s.tabs) if (!before_.count(t.id)) { fresh = &t; ++n; }
            freshTabs = n; freshInput = tick() != pressTick_;
            if (ms() - pressAt_ < 10000 && n == 1 && fresh->on && (tick() == pressTick_ || (!pressUrl_.empty() && exact(win_, pressUrl_)))) { tab_ = fresh->el; tabId_ = fresh->id; before_.insert(tabId_); return See::Wait; }
            return us == s.tabs.end() ? See::Lost : See::Away;
        }
        tab_ = us->el; const Doc* hit = nullptr; int n = 0;
        for (const Doc& x : s.docs) if (x.pane == pane_) { hit = &x; ++n; }
        if (n != 1) return See::Wait;                                // 본문 자리에 문서가 없거나 어느 것인지 모르면 읽지 않는다
        BOOL off = TRUE; if (FAILED(hit->el->get_CurrentIsOffscreen(&off)) || off || !selected()) return See::Wait;  // 지금 보이는 문서이고, 그때도 우리 탭이 골라져 있어야 한다
        const std::string id = idOf(hit->el.Get()); if (id.empty()) return See::Wait;
        for (int k = 0; k < confirm; ++k) { if (k) nap(20); if (!selected() || docIn(hit->in.Get()) != id || !selected()) { ++caught; return See::Wait; } }
        d = hit->el; return See::Ok;
    }
    std::string docIn(IUIAutomationElement* pane) {  // 그 자리에 지금 있는 문서의 번호
        ComPtr<IUIAutomationCondition> c; ComPtr<IUIAutomationElement> d; VARIANT v; v.vt = VT_I4; v.lVal = UIA_DocumentControlTypeId;
        return SUCCEEDED(ua_->CreatePropertyCondition(UIA_ControlTypePropertyId, v, &c)) && SUCCEEDED(pane->FindFirst(TreeScope_Children, c.Get(), &d)) && d ? idOf(d.Get()) : std::string();
    }
    void walk(Page& p, IUIAutomationElement* e, int parent, int depth, bool combo) {
        ComPtr<IUIAutomationElementArray> kids; int n = 0; if (depth > 200 || FAILED(e->GetCachedChildren(&kids)) || !kids) return;
        kids->get_Length(&n);
        for (int i = 0; i < n && p.nodes.size() < 20000; ++i) {
            ComPtr<IUIAutomationElement> k; BOOL pw = TRUE, on = FALSE; CONTROLTYPEID t = 0; RECT r{}; if (FAILED(kids->GetElement(i, &k)) || !k) continue;
            k->get_CachedIsPassword(&pw); k->get_CachedControlType(&t); k->get_CachedIsEnabled(&on); k->get_CachedBoundingRectangle(&r);
            Node x; x.parent = parent; x.enabled = on != FALSE; x.shown = r.right > r.left && r.bottom > r.top; x.y = r.top; x.role = lower(text(k.Get(), UIA_AriaRolePropertyId, true));
            x.click = number(k.Get(), UIA_IsInvokePatternAvailablePropertyId) != 0;  // 누르는 처리가 붙은 칸. 기본 동작의 이름은 브라우저 말에 따라 달라서 이것으로 본다
            if (pw) x.kind = Kind::Password;
            else {
                x.name = text(k.Get(), UIA_NamePropertyId, true); x.value = text(k.Get(), UIA_ValueValuePropertyId, true);
                if (t == UIA_DocumentControlTypeId && parse(x.value).ok && parse(x.value).host != parse(p.url).host) { ++frames; continue; }  // 다른 사이트를 끼워 넣은 칸(광고, 지도)은 읽지 않는다
                x.on = number(k.Get(), UIA_ToggleToggleStatePropertyId) == 1 || number(k.Get(), UIA_SelectionItemIsSelectedPropertyId) != 0;
                const bool typed = number(k.Get(), UIA_IsTextPatternAvailablePropertyId) != 0 && number(k.Get(), UIA_ValueIsReadOnlyPropertyId) == 0;
                switch (t) {
                case UIA_HyperlinkControlTypeId: x.kind = Kind::Link; break;
                case UIA_ButtonControlTypeId: case UIA_SplitButtonControlTypeId: case UIA_MenuItemControlTypeId: x.kind = parse(x.value).ok ? Kind::Link : Kind::Button; break;
                case UIA_EditControlTypeId: x.kind = Kind::Edit; break;
                case UIA_ComboBoxControlTypeId: x.kind = typed ? Kind::Edit : Kind::Combo; break;
                case UIA_CheckBoxControlTypeId: x.kind = Kind::Check; break;
                case UIA_RadioButtonControlTypeId: x.kind = Kind::Radio; break;
                case UIA_TabItemControlTypeId: x.kind = Kind::Tab; break;
                case UIA_TextControlTypeId: x.kind = Kind::Text; if (x.role == "heading") x.kind = Kind::Heading; break;
                case UIA_ListItemControlTypeId: x.kind = combo ? Kind::Option : Kind::Item; break;
                case UIA_DataItemControlTypeId: x.kind = x.role == "row" || x.role.empty() ? Kind::Row : Kind::Text; break;  // 표의 칸은 글, 줄만 묶음
                case UIA_DocumentControlTypeId: x.kind = Kind::Doc; break;
                default: if (x.role == "article") x.kind = Kind::Item; else if (x.role == "row") x.kind = Kind::Row; else if (x.role == "heading") x.kind = Kind::Heading; break;
                }
                if (x.kind == Kind::Link) x.url = x.value;
            }
            const int at = static_cast<int>(p.nodes.size()); p.nodes.push_back(x); el_.push_back(k); walk(p, k.Get(), at, depth + 1, combo || t == UIA_ComboBoxControlTypeId);
            if (t == UIA_DataItemControlTypeId && x.kind == Kind::Text && static_cast<int>(p.nodes.size()) > at + 1) p.nodes[static_cast<size_t>(at)].kind = Kind::Other;  // 안에 글이 따로 있으면 두 번 세지 않는다
        }
    }
    std::string inside(IUIAutomationElement* e) {  // 눌리는 칸의 지금 글. 읽을 때와 같은 방법으로 잇는다
        ComPtr<IUIAutomationCacheRequest> c; ComPtr<IUIAutomationCondition> raw; ComPtr<IUIAutomationElement> all; WinTab w; Page q;
        if (FAILED(ua_->CreateCacheRequest(&c)) || FAILED(c->put_TreeScope(TreeScope_Subtree)) || FAILED(ua_->get_RawViewCondition(&raw)) || FAILED(c->put_TreeFilter(raw.Get()))) return {};
        for (PROPERTYID x : {UIA_NamePropertyId, UIA_ControlTypePropertyId, UIA_IsPasswordPropertyId, UIA_AriaRolePropertyId}) c->AddProperty(x);
        if (FAILED(e->BuildUpdatedCache(c.Get(), &all)) || !all) return {};
        q.nodes.push_back({}); q.nodes[0].click = true; w.walk(q, all.Get(), 0, 0, false); for (size_t i = 1; i < q.nodes.size(); ++i) q.nodes[i].click = false;
        labels(q); return q.nodes[0].label;
    }
    IUIAutomationElement* same(size_t i) {  // 판정한 것과 지금 누를 것이 같은가
        last = {}; last.done = true;
        if (i >= el_.size() || i >= seen_.size() || !el_[i] || !selected()) return nullptr;
        IUIAutomationElement* e = el_[i].Get(); BOOL on = FALSE;
        return SUCCEEDED(e->get_CurrentIsEnabled(&on)) && on && text(e, UIA_NamePropertyId, false) == seen_[i].name && (seen_[i].kind != Kind::Link || text(e, UIA_ValueValuePropertyId, false) == seen_[i].url) && (canPress(seen_[i].kind) || inside(e) == seen_[i].label) ? e : nullptr;
    }
    static DWORD tick() { LASTINPUTINFO l{sizeof l, 0}; return GetLastInputInfo(&l) ? l.dwTime : 0; }
    void before(size_t i) { last = {}; last.done = last.same = true; last.frontBefore = GetForegroundWindow() == win_; before_.clear(); for (const Tab& t : shape(win_).tabs) before_.insert(t.id); pressUrl_ = seen_[i].url; pressTick_ = tick(); pressAt_ = ms(); }
    void after() { last.ms = ms() - pressAt_; for (int k = 0; k < 10 && !last.input; ++k) { nap(30); last.input = tick() != pressTick_; } last.frontAfter = GetForegroundWindow() == win_; }

    HRESULT com_ = E_FAIL; ComPtr<IUIAutomation2> ua_; HWND win_ = nullptr; ComPtr<IUIAutomationElement> tab_, doc_; std::string tabId_, pane_, pressUrl_;
    std::vector<ComPtr<IUIAutomationElement>> el_; std::vector<Node> seen_; std::set<std::string> before_; DWORD pressTick_ = 0; long long pressAt_ = -100000;
};

}  // namespace site
