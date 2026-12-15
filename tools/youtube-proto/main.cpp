// 시제품(Issue #139 순서 0, 머지 안 함): 유튜브 검색 화면 읽기 → 거르고 번호 고르기 → 영상 열기 → 재생 확인을 실제 브라우저로 잰다.
// 쓰는 법: youtube_proto --check                                              창을 열지 않고 준비 상태만 본다
//          youtube_proto --list=<tsv> --out=<폴더> --until=HH:MM --budget=N [--no-model] [--dump]
//          youtube_proto --restore --out=<폴더>                                 비정상 종료 뒤 음소거를 되돌린다
// 안전: 임시 프로필만 쓴다. 브라우저는 작업 개체(job)에 넣어 띄우고, 그 안의 창만 읽고 닫는다. 누르는 것은 플레이어의 재생 단추 한 번과 유튜브가 보여 주는 건너뛰기 단추(같은 광고에서 한 번, 한 회차에 세 번까지)뿐이다.
// 콘솔과 결과 파일에는 숫자와 이유만 쓴다. 화면 글은 --dump 를 줬을 때만 --out 폴더에 쓰고 저장소에 올리지 않는다.
#include <winsock2.h>
#include <windows.h>
#include <audiopolicy.h>
#include <cstdio>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <iterator>
#include "../../src/chatgpt.hpp"
#include "../../src/pcwin.hpp"
#include "../../src/syswin.hpp"
#include "media.hpp"
#include "youtube.hpp"

namespace fs = std::filesystem;
using Microsoft::WRL::ComPtr;
using Clock = std::chrono::steady_clock;

static std::atomic<bool> g_stop{false}, g_unmute{false};
static fs::path g_muteNote;
static void restoreMute() {  // 우리가 음소거했을 때만 푼다
    if (!g_unmute.exchange(false)) return;
    syswin::WinDevices d; const bool ok = d.setMuted(false) && d.muted() == 0;
    std::puts(ok ? "음소거를 원래대로 풀었어." : "음소거를 풀지 못했어. --restore 로 다시 해.");
    if (ok) { std::error_code ec; fs::remove(g_muteNote, ec); }
}
static BOOL WINAPI onCtrl(DWORD e) { g_stop = true; if (e != CTRL_C_EVENT && e != CTRL_BREAK_EVENT) restoreMute(); return TRUE; }
static long long since(Clock::time_point t) { return std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now() - t).count(); }
static void nap(int ms) { std::this_thread::sleep_for(std::chrono::milliseconds(ms)); }
static std::string slurp(const fs::path& p) { std::ifstream f(p, std::ios::binary); return {std::istreambuf_iterator<char>(f), {}}; }

static std::wstring browserExe(const std::string& name) {
    const std::wstring key = L"SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\App Paths\\" + std::wstring(name == "edge" ? L"msedge.exe" : L"chrome.exe");
    wchar_t b[MAX_PATH]; DWORD n = sizeof b;
    if (RegGetValueW(HKEY_LOCAL_MACHINE, key.c_str(), nullptr, RRF_RT_REG_SZ, nullptr, b, &n) != ERROR_SUCCESS) return {};
    std::wstring s(b); if (s.size() > 1 && s.front() == L'"') s = s.substr(1, s.size() - 2);
    std::error_code ec; return fs::exists(s, ec) ? s : std::wstring();
}

// 시험용 브라우저 하나. 프로필은 새 임시 폴더, 프로세스는 모두 job 안이다. 이 프로그램이 죽어도 job 이 닫히며 함께 끝난다.
class Browser {
public:
    Browser(std::wstring exe, int no) : exe_(std::move(exe)), profile_(fs::temp_directory_path() / (L"suzune-yt-proto-" + std::to_wstring(GetCurrentProcessId()) + L"-" + std::to_wstring(no))) {
        job_ = CreateJobObjectW(nullptr, nullptr);
        JOBOBJECT_EXTENDED_LIMIT_INFORMATION l{}; l.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
        if (job_ && !SetInformationJobObject(job_, JobObjectExtendedLimitInformation, &l, sizeof l)) { CloseHandle(job_); job_ = nullptr; }
    }
    Browser(const Browser&) = delete; Browser& operator=(const Browser&) = delete;
    ~Browser() { close(); }
    bool open(const std::string& url) {  // 첫 번은 새 창, 다음은 같은 프로필의 새 탭
        if (!job_) return false;
        std::wstring cmd = L"\"" + exe_ + L"\" --user-data-dir=\"" + profile_.wstring() + L"\" --no-first-run --no-default-browser-check --disable-sync --disable-features=msImplicitSignin \"" + pcwin::wide(url) + L"\"";
        STARTUPINFOW si{}; si.cb = sizeof si; PROCESS_INFORMATION pi{};
        if (!CreateProcessW(exe_.c_str(), cmd.data(), nullptr, nullptr, FALSE, CREATE_SUSPENDED, nullptr, nullptr, &si, &pi)) return false;
        const bool ok = AssignProcessToJobObject(job_, pi.hProcess) != 0;  // 넣지 못하면 창을 구분할 수 없으니 시작하지 않는다
        if (ok) ResumeThread(pi.hThread); else TerminateProcess(pi.hProcess, 1);
        CloseHandle(pi.hThread); CloseHandle(pi.hProcess);
        return ok;
    }
    bool mine(DWORD pid) const {
        HANDLE p = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid); if (!p) return false;
        BOOL in = FALSE; const bool ok = IsProcessInJob(p, job_, &in) && in; CloseHandle(p); return ok;
    }
    std::vector<HWND> windows() const {
        struct Ctx { const Browser* b; std::vector<HWND> out; } c{this, {}};
        EnumWindows([](HWND h, LPARAM p) -> BOOL {
            Ctx& x = *reinterpret_cast<Ctx*>(p); wchar_t cls[64] = L""; GetClassNameW(h, cls, 64);
            DWORD pid = 0; GetWindowThreadProcessId(h, &pid);
            if (IsWindowVisible(h) && std::wstring(cls) == L"Chrome_WidgetWin_1" && x.b->mine(pid)) x.out.push_back(h);
            return TRUE;
        }, reinterpret_cast<LPARAM>(&c));
        return c.out;
    }
    size_t frames() const { size_t n = 0; for (HWND h : windows()) n += !(GetWindowLongW(h, GWL_STYLE) & WS_POPUP); return n; }  // 말풍선·도움말을 뺀 브라우저 창의 수
    bool close() {  // 우리 창에만 닫기를 보내고, 남은 우리 프로세스만 끝낸 뒤 임시 프로필을 지운다
        if (job_) {
            for (HWND h : windows()) PostMessageW(h, WM_CLOSE, 0, 0);
            for (int i = 0; i < 50 && alive(); ++i) nap(100);
            if (alive()) TerminateJobObject(job_, 0);
            for (int i = 0; i < 50 && alive(); ++i) nap(100);
            CloseHandle(job_); job_ = nullptr;
        }
        std::error_code ec;
        for (int i = 0; i < 20 && fs::exists(profile_, ec); ++i) { fs::remove_all(profile_, ec); if (fs::exists(profile_, ec)) nap(250); }
        return !fs::exists(profile_, ec);
    }
    float sound() const {  // 우리 브라우저 프로세스가 지금 내는 소리의 크기. 시스템 음소거와 상관없이 잡힌다
        float top = 0;
        ComPtr<IMMDeviceEnumerator> en; ComPtr<IMMDevice> dev; ComPtr<IAudioSessionManager2> mgr; ComPtr<IAudioSessionEnumerator> list; int n = 0;
        if (FAILED(CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL, IID_PPV_ARGS(&en))) || FAILED(en->GetDefaultAudioEndpoint(eRender, eConsole, &dev)) ||
            FAILED(dev->Activate(__uuidof(IAudioSessionManager2), CLSCTX_ALL, nullptr, reinterpret_cast<void**>(mgr.GetAddressOf()))) || FAILED(mgr->GetSessionEnumerator(&list)) || FAILED(list->GetCount(&n))) return 0;
        for (int i = 0; i < n; ++i) {
            ComPtr<IAudioSessionControl> c; ComPtr<IAudioSessionControl2> c2; ComPtr<IAudioMeterInformation> m; DWORD pid = 0; float v = 0;
            if (SUCCEEDED(list->GetSession(i, &c)) && SUCCEEDED(c.As(&c2)) && SUCCEEDED(c2->GetProcessId(&pid)) && pid && mine(pid) && SUCCEEDED(c.As(&m)) && SUCCEEDED(m->GetPeakValue(&v)) && v > top) top = v;
        }
        return top;
    }
private:
    bool alive() const { JOBOBJECT_BASIC_ACCOUNTING_INFORMATION a{}; return QueryInformationJobObject(job_, JobObjectBasicAccountingInformation, &a, sizeof a, nullptr) && a.ActiveProcesses > 0; }
    std::wstring exe_; fs::path profile_; HANDLE job_ = nullptr;
};

// 우리 브라우저의 지금 탭을 접근성 정보로 읽는다. 화면 캡처는 없다. 암호 칸의 이름은 읽지 않는다.
class Reader {
public:
    bool ok() {
        if (ua_) return true;
        if (FAILED(CoCreateInstance(__uuidof(CUIAutomation8), nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&ua_)))) return false;
        ua_->put_ConnectionTimeout(5000); ua_->put_TransactionTimeout(10000);
        return true;
    }
    ComPtr<IUIAutomationElement> page(const Browser& b, std::string& url) {  // 유튜브 문서를 먼저, 없으면 첫 문서
        ComPtr<IUIAutomationElement> first; std::string firstUrl; url.clear();
        VARIANT v; v.vt = VT_I4; v.lVal = UIA_DocumentControlTypeId; ComPtr<IUIAutomationCondition> doc;
        if (!ok() || FAILED(ua_->CreatePropertyCondition(UIA_ControlTypePropertyId, v, &doc))) return nullptr;
        for (HWND h : b.windows()) {
            ComPtr<IUIAutomationElement> root; ComPtr<IUIAutomationElementArray> found; int n = 0;
            if (FAILED(ua_->ElementFromHandle(h, &root)) || !root || FAILED(root->FindAll(TreeScope_Descendants, doc.Get(), &found)) || !found) continue;
            found->get_Length(&n);
            for (int i = 0; i < n; ++i) {
                ComPtr<IUIAutomationElement> e; if (FAILED(found->GetElement(i, &e)) || !e) continue;
                const std::string u = value(e.Get(), false);
                if (!yt::pathOf(u).empty()) { url = u; return e; }
                if (!first && !u.empty()) { first = e; firstUrl = u; }
            }
        }
        url = firstUrl; return first;
    }
    std::vector<yt::Node> nodes(IUIAutomationElement* doc, std::vector<ComPtr<IUIAutomationElement>>* buttons = nullptr) {  // 문서 순서. 한 번의 호출로 묶어 읽는다
        std::vector<yt::Node> out; ComPtr<IUIAutomationCacheRequest> cache; ComPtr<IUIAutomationCondition> all; ComPtr<IUIAutomationElementArray> found; int n = 0;
        if (!doc || FAILED(ua_->CreateCacheRequest(&cache)) || FAILED(ua_->get_ControlViewCondition(&all))) return out;
        for (PROPERTYID p : {UIA_NamePropertyId, UIA_ControlTypePropertyId, UIA_IsPasswordPropertyId, UIA_ValueValuePropertyId}) cache->AddProperty(p);
        if (FAILED(doc->FindAllBuildCache(TreeScope_Descendants, all.Get(), cache.Get(), &found)) || !found) return out;
        found->get_Length(&n);
        for (int i = 0; i < n && i < 20000; ++i) {
            ComPtr<IUIAutomationElement> e; BOOL pw = FALSE; CONTROLTYPEID t = 0; BSTR b = nullptr;
            if (FAILED(found->GetElement(i, &e)) || !e || FAILED(e->get_CachedIsPassword(&pw)) || pw) continue;
            e->get_CachedControlType(&t); yt::Node x;
            if (SUCCEEDED(e->get_CachedName(&b)) && b) x.name = pcwin::utf8(std::wstring(b, SysStringLen(b)));
            SysFreeString(b);
            x.kind = t == UIA_HyperlinkControlTypeId ? yt::Kind::Link : t == UIA_ButtonControlTypeId ? yt::Kind::Button : t == UIA_TextControlTypeId ? yt::Kind::Text : yt::Kind::Other;
            if (x.kind == yt::Kind::Link) x.url = value(e.Get(), true);
            if (x.kind == yt::Kind::Button && buttons) buttons->push_back(e);
            out.push_back(std::move(x));
        }
        return out;
    }
    int tabs(const Browser& b) {  // 열린 탭의 수. 페이지 안의 탭 모양은 세지 않는다. 읽지 못하면 0
        VARIANT v; v.vt = VT_I4; v.lVal = UIA_TabItemControlTypeId; ComPtr<IUIAutomationCondition> tab; int total = 0;
        if (!ok() || FAILED(ua_->CreatePropertyCondition(UIA_ControlTypePropertyId, v, &tab))) return 0;
        for (HWND h : b.windows()) {
            ComPtr<IUIAutomationElement> root; ComPtr<IUIAutomationElementArray> found; int n = 0;
            if (FAILED(ua_->ElementFromHandle(h, &root)) || !root || FAILED(root->FindAll(TreeScope_Descendants, tab.Get(), &found)) || !found) continue;
            found->get_Length(&n);
            for (int i = 0; i < n; ++i) {
                ComPtr<IUIAutomationElement> e; BSTR c = nullptr; if (FAILED(found->GetElement(i, &e)) || !e) continue;
                if (SUCCEEDED(e->get_CurrentClassName(&c)) && c) { const std::wstring s(c, SysStringLen(c)); total += s == L"Tab" || s == L"EdgeTab"; }
                SysFreeString(c);
            }
        }
        return total;
    }
    // 플레이어(movie_player) 안에서 보이고 누를 수 있는 건너뛰기 단추 하나를 찾는다. 좌표나 스크립트는 쓰지 않는다. 없으면 빈 값
    ComPtr<IUIAutomationElement> skipButton(IUIAutomationElement* doc, std::ostream* log) {
        ComPtr<IUIAutomationElement> player; ComPtr<IUIAutomationCondition> id, all; ComPtr<IUIAutomationCacheRequest> cache; ComPtr<IUIAutomationElementArray> found; int n = 0;
        VARIANT v; v.vt = VT_BSTR; v.bstrVal = SysAllocString(L"movie_player");
        const HRESULT made = ua_->CreatePropertyCondition(UIA_AutomationIdPropertyId, v, &id); VariantClear(&v);
        if (FAILED(made) || FAILED(doc->FindFirst(TreeScope_Descendants, id.Get(), &player)) || !player) { if (log) *log << "플레이어 없음\n"; return nullptr; }
        if (FAILED(ua_->CreateCacheRequest(&cache)) || FAILED(ua_->get_ControlViewCondition(&all))) return nullptr;
        for (PROPERTYID p : {UIA_NamePropertyId, UIA_ControlTypePropertyId, UIA_IsEnabledPropertyId, UIA_IsOffscreenPropertyId, UIA_BoundingRectanglePropertyId}) cache->AddProperty(p);
        if (FAILED(player->FindAllBuildCache(TreeScope_Descendants, all.Get(), cache.Get(), &found)) || !found) return nullptr;
        found->get_Length(&n); std::vector<yt::Control> cs; std::vector<ComPtr<IUIAutomationElement>> es;
        for (int i = 0; i < n && i < 5000; ++i) {
            ComPtr<IUIAutomationElement> e; CONTROLTYPEID t = 0; BSTR name = nullptr; BOOL on = FALSE, off = TRUE; RECT r{};
            if (FAILED(found->GetElement(i, &e)) || !e) continue;
            e->get_CachedControlType(&t); e->get_CachedIsEnabled(&on); e->get_CachedIsOffscreen(&off); e->get_CachedBoundingRectangle(&r);
            yt::Control c; if (SUCCEEDED(e->get_CachedName(&name)) && name) c.name = pcwin::utf8(std::wstring(name, SysStringLen(name)));
            SysFreeString(name);
            c.button = t == UIA_ButtonControlTypeId; c.inPlayer = true; c.enabled = on != FALSE; c.visible = !off && r.right > r.left && r.bottom > r.top;
            if (log && !c.name.empty()) *log << t << '\t' << c.enabled << c.visible << '\t' << yt::clean(c.name) << '\n';
            cs.push_back(std::move(c)); es.push_back(e);
        }
        const int at = yt::skipTarget(cs); return at < 0 ? nullptr : es[static_cast<size_t>(at)];
    }
    static bool invoke(IUIAutomationElement* e) { ComPtr<IUIAutomationInvokePattern> p; return SUCCEEDED(e->GetCurrentPatternAs(UIA_InvokePatternId, IID_PPV_ARGS(&p))) && p && SUCCEEDED(p->Invoke()); }
    bool pressPlay(IUIAutomationElement* doc) {
        std::vector<ComPtr<IUIAutomationElement>> buttons; const auto all = nodes(doc, &buttons); size_t k = 0;
        for (const auto& n : all) {
            if (n.kind != yt::Kind::Button) continue;
            const auto& e = buttons[k++];
            if (yt::playButton(yt::clean(n.name))) return invoke(e.Get());
        }
        return false;
    }
private:
    static std::string value(IUIAutomationElement* e, bool cached) {
        VARIANT v; VariantInit(&v); std::string s;
        if (SUCCEEDED(cached ? e->GetCachedPropertyValue(UIA_ValueValuePropertyId, &v) : e->GetCurrentPropertyValue(UIA_ValueValuePropertyId, &v)) && v.vt == VT_BSTR && v.bstrVal) s = pcwin::utf8(std::wstring(v.bstrVal, SysStringLen(v.bstrVal)));
        VariantClear(&v); return s;
    }
    ComPtr<IUIAutomation2> ua_;
};

struct Row { bool ok = false, pressed = false, pickRight = false, rightThere = false, opened = false, mainSeen = false, strayed = false; int ads = 0, skips = 0, skipFails = 0; std::string stage, why; size_t nodes = 0, seen = 0, usable = 0; int pick = -1, calls = 0; long long ms = 0, searchMs = 0, modelMs = 0, playMs = 0; };
constexpr int kLimitMs = 60000;  // 일 하나의 상한(명세 §3-5)

int main(int argc, char** argv) {
    SetConsoleOutputCP(CP_UTF8);
    bool check = false, restore = false, noModel = false, dump = false; std::string list, outDir, until; int budget = 0;
    for (int i = 1; i < argc; ++i) {
        const std::string a = argv[i]; auto val = [&](const char* k, std::string& v) { const std::string p = std::string(k) + "="; if (a.rfind(p, 0)) return false; v = a.substr(p.size()); return true; }; std::string b;
        if (a == "--check") check = true; else if (a == "--restore") restore = true; else if (a == "--no-model") noModel = true; else if (a == "--dump") dump = true;
        else if (val("--list", list) || val("--out", outDir) || val("--until", until)) {} else if (val("--budget", b)) budget = std::atoi(b.c_str());
        else { std::printf("모르는 인자: %s\n", a.c_str()); return 2; }
    }
    if (FAILED(CoInitializeEx(nullptr, COINIT_MULTITHREADED))) return 2;
    syswin::WinDevices dev; const fs::path out = fs::u8path(outDir); g_muteNote = out / "muted-by-proto.txt";
    if (restore) { std::error_code ec; if (!fs::exists(g_muteNote, ec)) { std::puts("되돌릴 것이 없어."); return 0; } g_unmute = true; restoreMute(); return g_unmute ? 1 : 0; }

    chatgpt::WinHttpWeb web; web.timeoutMs = 20000;
    wchar_t* appdata = nullptr; size_t len = 0; _wdupenv_s(&appdata, &len, L"APPDATA");
    const fs::path root = fs::path(appdata ? appdata : L"") / L"Suzune"; free(appdata);
    chatgpt::Auth auth(web, root / L"chatgpt.dat");
    chatgpt::Provider gpt(auth, web, PersonaState(), [] { return std::string("gpt-6-luna"); });
    const bool linked = auth.state() == chatgpt::Auth::State::Stored;
    const int muted = dev.muted(); std::vector<media::Session> now; const bool mediaOk = media::sessions(now);
    const auto playing = std::count_if(now.begin(), now.end(), [](const media::Session& s) { return s.playing; });
    if (check) {  // 창을 열지 않고 모델도 부르지 않는다
        std::printf("Chrome %s, Edge %s\n음소거 %s, 미디어 세션 읽기 %s(재생 중 %d개)\nChatGPT 연결 %s\n", browserExe("chrome").empty() ? "없음" : "있음", browserExe("edge").empty() ? "없음" : "있음",
            muted < 0 ? "읽지 못함" : muted ? "켜짐" : "꺼짐", mediaOk ? "됨" : "안 됨", static_cast<int>(playing), linked ? "저장됨" : "없음");
        return 0;
    }

    int hh = -1, mm = -1; std::time_t end = 0;
    if (sscanf_s(until.c_str(), "%d:%d", &hh, &mm) == 2 && hh >= 0 && hh < 24 && mm >= 0 && mm < 60) { const std::time_t t = std::time(nullptr); std::tm l{}; localtime_s(&l, &t); l.tm_hour = hh; l.tm_min = mm; l.tm_sec = 0; end = std::mktime(&l); if (end <= t) end += 86400; if (end - t > 3 * 3600) end = 0; }
    std::string bad; const auto asks = yt::asks(slurp(fs::u8path(list)), bad);
    if (!end || asks.empty() || outDir.empty() || (!noModel && (budget <= 0 || budget > 30))) { std::printf("--until(3시간 안), --list, --out, --budget(1~30)을 확인해. %s\n", bad.empty() ? "" : "목록의 형식이 틀렸어."); return 2; }
    std::error_code ec; fs::create_directories(out, ec);
    if (!noModel && !linked) { std::puts("ChatGPT 연결이 없어. 시작하지 않았어."); return 3; }
    if (!mediaOk || playing) { std::puts(playing ? "다른 앱이 재생 중이라 구분할 수 없어. 시작하지 않았어." : "미디어 세션을 읽지 못해. 시작하지 않았어."); return 3; }
    if (muted < 0) { std::puts("음소거 상태를 읽지 못해. 시작하지 않았어."); return 3; }
    std::printf("시작 전 음소거: %s\n", muted ? "켜짐" : "꺼짐");
    SetConsoleCtrlHandler(onCtrl, TRUE);
    if (!muted) {
        if (!(std::ofstream(g_muteNote) << "1" << std::flush)) return 3;  // 되돌릴 기록을 먼저 남긴다
        g_unmute = true; dev.setMuted(true);
        if (dev.muted() != 1) { std::puts("음소거하지 못해. 시작하지 않았어."); restoreMute(); return 3; }
    }
    struct Unmute { ~Unmute() { restoreMute(); } } unmute;

    int used = std::atoi(slurp(out / "calls.txt").c_str());  // 여러 번 나눠 실행해도 이어서 센다
    const fs::path resultFile = out / "result.tsv"; const bool fresh = !fs::exists(resultFile, ec);
    std::ofstream res(resultFile, std::ios::binary | std::ios::app);
    if (fresh) res << "번호\t브라우저\t성공\t단계\t원인\t읽은 요소\t영상\t후보\t맞는 후보 있음\t고른 번호\t고르기 맞음\t재생 단추\t호출\t전체 ms\t검색 ms\t모델 ms\t재생 ms\t맞는 번호 열림\t본영상 보임\t광고 수\t건너뛰기 누름\t누르기 실패\n";
    Reader reader; int good = 0, done = 0; bool leftover = false; std::string halted;
    for (const yt::Ask& a : asks) {
        if (g_stop) halted = "중단 요청"; else if (std::time(nullptr) + 80 > end) halted = "허락된 시간이 끝남"; else if (dev.muted() != 1) halted = "음소거가 풀림";
        else if (!noModel && used >= budget) halted = "호출 상한";
        if (!halted.empty()) break;
        Row r; const auto t0 = Clock::now(); auto over = [&] { return g_stop || since(t0) > kLimitMs || std::time(nullptr) >= end; };
        auto fail = [&](const char* stage, const std::string& why) { r.stage = stage; r.why = why; };
        std::vector<media::Session> before; media::sessions(before);
        {
            Browser b(browserExe(a.browser), ++done); std::string url; std::vector<yt::Video> all; std::vector<yt::Node> nodes;
            [&] {
                if (browserExe(a.browser).empty() || !b.open("https://www.youtube.com/results?search_query=" + chatgpt::urlEncode(a.query))) return fail("열기", "브라우저를 띄우지 못함");
                // 읽기: 영상 수가 두 번 같고 5개 이상이면 다 뜬 것으로 본다. 10초가 지나면 있는 것으로 한다
                for (size_t last = 0;;) {
                    nap(500); if (over() || since(t0) > 20000) break;
                    auto doc = reader.page(b, url); if (!doc) continue;
                    if (const char* w = yt::blocked(url, {})) return fail("읽기", w);
                    if (!yt::isSearchPage(url)) continue;
                    nodes = reader.nodes(doc.Get()); all = yt::videos(nodes); r.nodes = nodes.size(); r.seen = all.size();
                    if (const char* w = yt::blocked(url, nodes)) return fail("읽기", w);
                    if ((all.size() >= 5 && all.size() == last) || (since(t0) > 10000 && !all.empty())) break;
                    last = all.size();
                }
                r.searchMs = since(t0);
                if (dump) { std::ofstream d(out / ("dump-" + a.id + ".tsv"), std::ios::binary); for (const auto& n : nodes) d << static_cast<int>(n.kind) << '\t' << yt::clean(n.name) << '\t' << n.url << '\n'; }
                if (all.empty()) return fail("읽기", url.empty() ? "문서를 찾지 못함" : !yt::isSearchPage(url) ? "검색 화면이 아님" : "영상을 찾지 못함");
                const auto cand = yt::pickable(all, a.want); r.usable = cand.size();
                if (cand.empty()) return fail("거르기", "조건에 맞는 후보 없음");
                for (const auto& v : cand) r.rightThere = r.rightThere || yt::right(a, v);
                if (noModel) { for (size_t i = 0; i < cand.size() && r.pick < 1; ++i) if (yt::right(a, cand[i])) r.pick = static_cast<int>(i) + 1; if (r.pick < 1) r.pick = 1; }
                else {
                    std::ofstream(out / "calls.txt", std::ios::trunc) << ++used; r.calls = 1;  // 부르기 전에 센다
                    const auto t1 = Clock::now(); const ChatResult c = gpt.decide(yt::kPickNote, yt::pickInput(a.text, cand)); r.modelMs = since(t1);
                    if (!c.ok) return fail("고르기", "모델 호출 실패");
                    r.pick = yt::choice(c.text, cand.size());
                    if (r.pick < 0) return fail("고르기", "번호가 아닌 답");
                }
                r.pickRight = r.pick == 0 ? !r.rightThere : yt::right(a, cand[static_cast<size_t>(r.pick) - 1]);
                if (r.pick == 0) return fail("고르기", "맞는 것이 없다고 답함");
                const yt::Video v = cand[static_cast<size_t>(r.pick) - 1];
                if (over()) return fail("고르기", "시간 초과");
                if (dev.muted() != 1) return fail("재생", "음소거가 풀려 열지 않음");
                const auto t2 = Clock::now(); if (!b.open(yt::watchUrl(v.id))) return fail("재생", "영상을 열지 못함");
                std::vector<yt::Beat> beats; const char* fault = "영상 화면이 뜨지 않음"; Clock::time_point shown{}; bool tried = false; yt::Skips skips; std::set<std::string> ads; size_t frames = 0; int tabs = 0;
                while (!over()) {
                    const auto tick = Clock::now(); auto doc = reader.page(b, url);
                    if (const char* w = yt::blocked(url, {})) return fail("재생", w);
                    if (!skips.done.empty() && (b.frames() > frames || reader.tabs(b) > tabs || (!url.empty() && yt::videoId(url) != v.id))) { r.strayed = true; return fail("재생", "건너뛰기를 누른 뒤 다른 화면이 열림"); }
                    if (yt::videoId(url) == v.id) {
                        r.opened = true;
                        if (shown == Clock::time_point{}) shown = Clock::now();
                        yt::Beat x; x.url = url; x.sound = b.sound(); std::vector<media::Session> ss; media::sessions(ss);
                        for (const auto& s : ss) {  // 시험 전부터 있던 세션은 우리 것이 아니다
                            if (std::any_of(before.begin(), before.end(), [&](const media::Session& o) { return o.app == s.app && o.title == s.title; })) continue;
                            if (x.title.empty() || (s.playing && !x.playing)) { x.title = s.title; x.playing = s.playing; x.endSec = s.endSec; }
                        }
                        if (dump) std::ofstream(out / ("beats-" + a.id + ".tsv"), std::ios::binary | std::ios::app) << since(t2) << '\t' << x.playing << '\t' << x.endSec << '/' << v.sec << '\t' << x.sound << '\t' << yt::clean(x.title) << '\t' << v.title << '\n';
                        beats.push_back(x); if (beats.size() > 10) beats.erase(beats.begin());
                        if (x.playing && yt::sameVideo(x, v)) r.mainSeen = true;
                        else if (x.playing && !x.title.empty() && !yt::titleOk(x, v)) { ads.insert(x.title); r.ads = static_cast<int>(ads.size()); }
                        fault = yt::playFault(beats, v);
                        if (!fault) { r.ok = yt::right(a, v); r.playMs = since(t2); if (!r.ok) fail("고르기", "부탁과 다른 영상"); return; }
                        if (skips.may(x, v)) {
                            std::ofstream log; if (dump) { log.open(out / ("player-" + a.id + ".tsv"), std::ios::binary | std::ios::app); log << "-- " << since(t2) << '\n'; }
                            if (auto e = reader.skipButton(doc.Get(), dump ? &log : nullptr)) {
                                if (skips.done.empty()) { frames = b.frames(); tabs = reader.tabs(b); }
                                if (!frames || !tabs) return fail("재생", "창과 탭의 수를 읽지 못해 건너뛰기를 누르지 않음");  // 다른 화면이 열렸는지 알 수 없으면 누르지 않는다
                                skips.pressed(x); const bool did = Reader::invoke(e.Get()); (did ? r.skips : r.skipFails)++;
                                if (dump) log << (did ? "누름" : "누르기 실패") << ", 탭 " << tabs << ", 창 " << frames << '\n';
                            }
                        }
                        if (!tried && !x.playing && since(shown) > 5000) {  // 자동 재생이 막혔으면 재생을 한 번만 누른다
                            const auto ns = reader.nodes(doc.Get()); if (const char* w = yt::blocked(url, ns)) return fail("재생", w);
                            tried = true; r.pressed = reader.pressPlay(doc.Get());
                        }
                    }
                    const long long spent = since(tick); if (spent < 500) nap(static_cast<int>(500 - spent));
                }
                r.playMs = since(t2); fail("재생", g_stop ? "중단 요청" : fault);
            }();
            r.ms = since(t0);
            if (!b.close()) leftover = true;
        }
        good += r.ok;
        std::ostringstream line; line << a.id << '\t' << a.browser << '\t' << (r.ok ? "성공" : "실패") << '\t' << (r.stage.empty() ? "-" : r.stage) << '\t' << (r.why.empty() ? "-" : r.why) << '\t' << r.nodes << '\t' << r.seen << '\t' << r.usable << '\t'
            << (r.rightThere ? "예" : "아니오") << '\t' << r.pick << '\t' << (r.pickRight ? "예" : "아니오") << '\t' << (r.pressed ? "누름" : "-") << '\t' << r.calls << '\t' << r.ms << '\t' << r.searchMs << '\t' << r.modelMs << '\t' << r.playMs << '\t' << (r.opened ? "예" : "아니오") << '\t' << (r.mainSeen ? "예" : "아니오") << '\t' << r.ads << '\t' << r.skips << '\t' << r.skipFails << '\n';
        res << line.str() << std::flush; std::fputs(line.str().c_str(), stdout); std::fflush(stdout);
        if (r.strayed) { halted = "건너뛰기를 누른 뒤 다른 화면이 열림"; break; }
    }
    std::printf("성공 %d, 실행 %d/%zu%s%s, 누적 호출 %d\n", good, done, asks.size(), halted.empty() ? "" : ", 멈춤: ", halted.c_str(), used);
    if (leftover) std::puts("지우지 못한 임시 프로필이 있어: %TEMP%\\suzune-yt-proto-*");
    return 0;
}
