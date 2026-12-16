// 유튜브에서 찾아 틀기(Issue #139 §4-1)를 실제 브라우저로 재는 개발용 도구. 제품의 입력 처리(handleInput)와 실행기(youtube.hpp, ytwin.hpp)를 그대로 돌린다.
// 다른 것은 넷뿐이다: 브라우저를 임시 프로필로 띄우고, 그 창만 보고, 기본 브라우저 자리에 목록의 브라우저를 넣고, 부탁마다 이 도구의 작은 창을 먼저 앞에 둔다(Desk).
// 쓰는 법과 안전: tools/youtube-check/README.md. 콘솔과 결과 파일에는 숫자와 이유만 쓴다. --dump 를 줬을 때만 고른 영상의 제목을 --out 폴더에 쓴다(저장소에 올리지 않는다).
#include <winsock2.h>
#include <windows.h>
#include <audiopolicy.h>
#include <powrprof.h>
#include <cstdio>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <iterator>
#include "../../src/chatgpt.hpp"
#include "../../src/evaldesk.hpp"
#include "../../src/syswin.hpp"
#include "../../src/ytwin.hpp"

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
// 화면이 켜져 있는가. 등록하면 지금 상태부터 알려 온다. 꺼지면 브라우저가 그리기를 멈출 수 있어 조건 어김으로 다룬다
static std::atomic<int> g_display{-1};  // 0 꺼짐, 1 켜짐, 2 어두움, -1 모름
static ULONG CALLBACK onPower(PVOID, ULONG type, PVOID p) {
    const auto* s = static_cast<const POWERBROADCAST_SETTING*>(p);
    if (type == PBT_POWERSETTINGCHANGE && s && IsEqualGUID(s->PowerSetting, GUID_CONSOLE_DISPLAY_STATE)) g_display = static_cast<int>(*reinterpret_cast<const DWORD*>(s->Data));
    return 0;
}
static bool watchDisplay() {
    static DEVICE_NOTIFY_SUBSCRIBE_PARAMETERS p{onPower, nullptr}; static HPOWERNOTIFY h = nullptr;
    if (PowerSettingRegisterNotification(&GUID_CONSOLE_DISPLAY_STATE, DEVICE_NOTIFY_CALLBACK, &p, &h) != ERROR_SUCCESS) return false;
    for (int i = 0; i < 20 && g_display < 0; ++i) Sleep(50);
    return g_display >= 0;
}
static bool plugged() { SYSTEM_POWER_STATUS s{}; return GetSystemPowerStatus(&s) && s.ACLineStatus == 1; }
static long long idleMs() { LASTINPUTINFO l{sizeof l, 0}; return GetLastInputInfo(&l) ? static_cast<long long>(GetTickCount() - l.dwTime) : 0; }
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
    Browser(std::wstring exe, int no) : exe_(std::move(exe)), profile_(fs::temp_directory_path() / (L"suzune-yt-check-" + std::to_wstring(GetCurrentProcessId()) + L"-" + std::to_wstring(no))) {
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

struct Eyes : ytwin::WinEyes {  // 제품과 같은 화면 읽기. 기본 브라우저만 목록의 것이다
    std::string def; std::ofstream* log = nullptr; std::string id;  // log: 덮기 시험에서만. 가려진 동안 실제로 몇 개가 읽히는지 1초마다 적는다
    Clock::time_point from = Clock::now(), wrote{};
    std::string defaultBrowser() override { return def; }
    bool installed(const std::string& b) override { return b == def; }
    bool hidden(const std::string& doc) override {
        const bool h = WinEyes::hidden(doc);
        if (log && since(wrote) >= 1000) { wrote = Clock::now(); *log << id << '\t' << since(from) << '\t' << (h ? "가려짐" : "보임") << '\t' << (doc.empty() ? std::string("-") : std::to_string(yt::videos(nodes(doc)).size())) << '\n' << std::flush; }
        return h;
    }
};

// 시험 창을 지켜본다. 1초 넘게 이어서 완전히 가려지면 조건을 어긴 것이다: 하던 일을 멈추게 한다.
// 덮기 시험(--cover)에서는 거꾸로 이 도구의 창으로 시험 창을 덮었다 치운다. 그 창은 자리를 따라가고 입력을 가져가지 않는다.
// 시험이 도는 동안 떠 있는 이 도구의 작은 창. 제품에서는 부탁한 스즈네 창이 맨 앞이라 브라우저가 앞에 열린다. 뒤에서 도는 이 도구가 열면 다른 앱 뒤에 열리기도 해서 같은 처지를 만든다
class Desk {
public:
    Desk() : th_([this] {
        WNDCLASSW c{}; c.lpfnWndProc = DefWindowProcW; c.hInstance = GetModuleHandleW(nullptr); c.hbrBackground = static_cast<HBRUSH>(GetStockObject(WHITE_BRUSH)); c.lpszClassName = L"SuzuneYtDesk"; RegisterClassW(&c);
        h_ = CreateWindowExW(0, c.lpszClassName, L"Suzune 유튜브 시험 중", WS_OVERLAPPED | WS_CAPTION | WS_VISIBLE, 20, 20, 360, 120, nullptr, nullptr, c.hInstance, nullptr); ready_ = true;
        while (!quit_) { MSG m; while (PeekMessageW(&m, nullptr, 0, 0, PM_REMOVE)) DispatchMessageW(&m); nap(20); }
        DestroyWindow(h_);
    }) { while (!ready_) nap(10); }
    ~Desk() { quit_ = true; th_.join(); }
    bool front() { for (int i = 0; i < 20 && GetForegroundWindow() != h_; ++i) { SetForegroundWindow(h_); nap(50); } return GetForegroundWindow() == h_; }
private:
    std::atomic<HWND> h_{nullptr}; std::atomic<bool> ready_{false}, quit_{false}; std::thread th_;
};
struct Cover { bool on = false, watch = false; int sec = 0; };  // watch: 영상을 연 뒤부터. 아니면 검색을 연 뒤부터. sec 0 이면 끝까지
class Watch {
public:
    Watch(const Browser& b, CommandContext& c, Cover v) : b_(b), ctx_(c), cover_(v), th_([this] { loop(); }) {}
    ~Watch() { end(); }
    void end() { if (th_.joinable()) { quit_ = true; th_.join(); } }
    void opened(const std::string& url) { (url.find("/watch") != std::string::npos ? video_ : list_) = ms(); }
    std::atomic<bool> broken{false}, dark{false}, asked{false};  // dark: 화면이 꺼졌다. asked: 창을 보여 달라는 줄이 나왔다
    std::atomic<long long> coveredMs{0};
private:
    static long long ms() { return frame::Job().nowMs(); }
    void loop() {
        HWND top = nullptr; bool shown = false; long long run = 0, last = ms(); const long long began = last;
        while (!quit_) {
            std::vector<HWND> ws; for (HWND h : b_.windows()) if (!(GetWindowLongW(h, GWL_STYLE) & WS_POPUP)) ws.push_back(h);
            const bool hid = !ws.empty() && std::all_of(ws.begin(), ws.end(), pcwin::buried);
            const long long now = ms(); shown = shown || (!ws.empty() && !hid);
            if (hid && (shown || now - began > 5000)) { run += now - last; coveredMs += now - last; } else run = 0;  // 처음 뜨는 동안 아직 그려지지 않은 창은 세지 않는다
            last = now;
            const auto job = ctx_.work(); if (job && job->line() == yt::kHiddenNow) asked = true;
            if (g_display == 0) dark = true;
            if ((!cover_.on && run > 1000) || dark) broken = true;
            if (broken && job) job->stop();
            const long long at = cover_.watch ? video_ : list_;
            if (cover_.on && at && !ws.empty() && (!cover_.sec || now - at < cover_.sec * 1000LL)) {
                RECT r; if (!top) { WNDCLASSW c{}; c.lpfnWndProc = DefWindowProcW; c.hInstance = GetModuleHandleW(nullptr); c.hbrBackground = static_cast<HBRUSH>(GetStockObject(GRAY_BRUSH)); c.lpszClassName = L"SuzuneYtCover"; RegisterClassW(&c);
                    top = CreateWindowExW(WS_EX_TOPMOST | WS_EX_NOACTIVATE, c.lpszClassName, L"Suzune 유튜브 덮기 시험", WS_POPUP, 0, 0, 0, 0, nullptr, nullptr, c.hInstance, nullptr); }
                if (GetWindowRect(ws[0], &r)) SetWindowPos(top, HWND_TOPMOST, r.left, r.top, r.right - r.left, r.bottom - r.top, SWP_NOACTIVATE | SWP_SHOWWINDOW);
            } else if (top) { DestroyWindow(top); top = nullptr; }
            MSG m; while (PeekMessageW(&m, nullptr, 0, 0, PM_REMOVE)) DispatchMessageW(&m);
            nap(100);
        }
        if (top) DestroyWindow(top);
    }
    const Browser& b_; CommandContext& ctx_; const Cover cover_;
    std::atomic<bool> quit_{false}; std::atomic<long long> list_{0}, video_{0};
    std::thread th_;
};

// 부탁 하나: 번호, 브라우저, 부탁("앞 부탁 ⇒ 부탁"이면 이어서), 최소 초, 최대 초, 채널, 있어야 할 말, 있으면 안 되는 말. 없으면 "-"
struct Ask { std::string id, browser; std::vector<std::string> turns; int minSec = 0, maxSec = 0; std::string channel, expect, forbid; };
static std::vector<std::string> split(const std::string& s, const std::string& by) { std::vector<std::string> o; for (size_t a = 0;;) { const size_t e = s.find(by, a); o.push_back(yt::clean(s.substr(a, e == std::string::npos ? e : e - a))); if (e == std::string::npos) return o; a = e + by.size(); } }
static std::wstring norm(NORM_FORM f, const std::wstring& s) { const int n = NormalizeString(f, s.c_str(), static_cast<int>(s.size()), nullptr, 0); if (n <= 0) return s; std::wstring o(n, L'\0'); const int m = NormalizeString(f, s.c_str(), static_cast<int>(s.size()), o.data(), n); if (m <= 0) return s; o.resize(m); return o; }
static std::string fold(const std::string& s) {  // 표기만 다른 글자를 같게: 전각·꾸밈 글자("ＤＯＬ", "𝐃𝐨𝐥")는 보통 글자로, 글자 위아래의 점("İ", "é")은 뗀다
    std::wstring w = norm(NormalizationKD, pcwin::wide(s));
    w.erase(std::remove_if(w.begin(), w.end(), [](wchar_t c) { return c >= 0x300 && c <= 0x36F; }), w.end());
    return pc::squash(pcwin::utf8(norm(NormalizationC, w)));
}
static bool any(const std::string& text, const std::string& words) { const std::string t = fold(text); for (const auto& w : split(words, "|")) if (!w.empty() && t.find(fold(w)) != std::string::npos) return true; return false; }
static bool right(const Ask& a, const yt::Video& v) {  // 시험 전에 정한 기준. 모델의 답과 상관없다. 빈칸과 영문 대소문자는 보지 않는다
    const std::string t = v.title + " " + v.channel;
    if (v.id.empty() || v.out || (a.minSec && v.sec + (v.rough ? 59 : 0) < a.minSec) || (a.maxSec && v.sec > a.maxSec) || (a.channel != "-" && !any(v.channel, a.channel)) || (a.forbid != "-" && any(t, a.forbid))) return false;
    for (const auto& g : split(a.expect, "&")) if (!any(t, g)) return false;
    return true;
}
static std::vector<Ask> asks(const std::string& tsv, std::string& bad) {
    std::vector<Ask> out; std::stringstream ss(tsv); std::string line;
    auto num = [](const std::string& s) { return !s.empty() && s.size() < 6 && s.find_first_not_of("0123456789") == std::string::npos; };
    while (std::getline(ss, line)) {
        if (yt::clean(line).empty() || line[0] == '#') continue;
        const auto f = split(line, "\t");
        if (f.size() != 8 || (f[1] != "chrome" && f[1] != "edge") || !num(f[3]) || !num(f[4]) || f[5].empty() || f[6].empty() || f[7].empty()) { bad = line; return {}; }
        Ask a{f[0], f[1], split(f[2], "⇒"), std::stoi(f[3]), std::stoi(f[4]), f[5], f[6], f[7]};
        for (const auto& t : a.turns) if (dot::classify(t).kind != dot::Kind::Command) { bad = line; return {}; }  // `.` 명령만. 대화 공급자의 인격은 쓰지 않는다
        out.push_back(std::move(a));
    }
    return out;
}

// 이어서 할 부탁: 이미 한 것은 다시 하지 않고, 조건을 어긴 것은 같은 브라우저의 예비("예비…")로 채운다. past 는 번호 → 판정
static std::vector<Ask> todo(const std::vector<Ask>& rows, const std::map<std::string, std::string>& past) {
    auto spare = [](const Ask& a) { return a.id.rfind("예비", 0) == 0; };
    std::map<std::string, int> need; std::vector<Ask> out;
    for (const Ask& a : rows) { need[a.browser] += !spare(a); const auto p = past.find(a.id); if (p != past.end() && p->second != "조건 어김") --need[a.browser]; }
    for (const bool s : {false, true}) for (const Ask& a : rows) if (spare(a) == s && !past.count(a.id) && need[a.browser] > 0) { --need[a.browser]; out.push_back(a); }
    return out;
}
struct Row { std::string id, verdict; long long ms = 0, ad = 0, calls = 0; };
static std::vector<Row> results(const std::string& tsv) {
    std::vector<Row> out; std::stringstream ss(tsv); std::string line; std::getline(ss, line);
    while (std::getline(ss, line)) { const auto f = split(line, "\t"); if (f.size() >= 14) out.push_back({f[0], f[2], std::atoll(f[8].c_str()), std::atoll(f[13].c_str()), std::atoll(f[7].c_str())}); }
    return out;
}

static double middle(std::vector<long long> v) { if (v.empty()) return 0; std::sort(v.begin(), v.end()); const size_t n = v.size(); return n % 2 ? static_cast<double>(v[n / 2]) : (v[n / 2 - 1] + v[n / 2]) / 2.0; }

int main(int argc, char** argv) {
    SetConsoleOutputCP(CP_UTF8);
    bool check = false, restore = false, dump = false; std::string list, outDir, until, coverArg; int budget = 0;
    for (int i = 1; i < argc; ++i) {
        const std::string a = argv[i]; std::string b;
        auto val = [&](const char* k, std::string& v) { const std::string p = std::string(k) + "="; if (a.rfind(p, 0)) return false; v = a.substr(p.size()); return true; };
        if (a == "--check") check = true; else if (a == "--restore") restore = true; else if (a == "--dump") dump = true;
        else if (val("--list", list) || val("--out", outDir) || val("--until", until) || val("--cover", coverArg)) {} else if (val("--budget", b)) budget = std::atoi(b.c_str());
        else { std::printf("모르는 인자: %s\n", a.c_str()); return 2; }
    }
    Cover cover; cover.on = !coverArg.empty(); cover.watch = coverArg.rfind("watch:", 0) == 0;  // list:20 = 검색을 연 뒤 20초 동안, watch:0 = 영상을 연 뒤 끝까지
    if (cover.on && !cover.watch && coverArg.rfind("list:", 0)) { std::puts("--cover 는 list:초 나 watch:초 다."); return 2; }
    if (cover.on) cover.sec = std::atoi(coverArg.c_str() + coverArg.find(':') + 1);
    if (FAILED(CoInitializeEx(nullptr, COINIT_MULTITHREADED))) return 2;
    syswin::WinDevices dev; const fs::path out = fs::u8path(outDir); g_muteNote = out / "muted-by-check.txt";
    if (restore) { std::error_code ec; if (!fs::exists(g_muteNote, ec)) { std::puts("되돌릴 것이 없어."); return 0; } g_unmute = true; restoreMute(); return g_unmute ? 1 : 0; }

    chatgpt::WinHttpWeb web; web.timeoutMs = 20000;
    wchar_t* appdata = nullptr; size_t len = 0; _wdupenv_s(&appdata, &len, L"APPDATA");
    const fs::path root = fs::path(appdata ? appdata : L"") / L"Suzune"; free(appdata);
    chatgpt::Auth auth(web, root / L"chatgpt.dat");
    const bool linked = auth.state() == chatgpt::Auth::State::Stored;
    const int muted = dev.muted(); std::vector<smtc::Session> now; const bool mediaOk = smtc::sessions(now);
    const bool playing = std::any_of(now.begin(), now.end(), [](const smtc::Session& s) { return s.playing; });
    const bool power = plugged(), display = watchDisplay() && g_display == 1;
    std::string bad; const std::vector<Ask> rows = list.empty() ? std::vector<Ask>{} : asks(slurp(fs::u8path(list)), bad);
    if (!bad.empty() || (!list.empty() && rows.empty())) { std::printf("목록의 형식이 틀렸어: %s\n", bad.c_str()); return 2; }
    if (check) {  // 창을 열지 않고 모델도 부르지 않는다
        if (middle({3, 1, 2}) != 2 || middle({4, 1, 3, 2}) != 2.5) { std::puts("중앙값 계산이 틀렸어."); return 2; }
        if (!any("DOLPHİN 노래", "dolphin") || !any("ＡＢＣ 카페́", "abc&|카페") || any("책상 정리", "방정리|방청소")) { std::puts("채점의 글자 맞추기가 틀렸어."); return 2; }
        const std::vector<Ask> t = {{"1", "chrome"}, {"2", "chrome"}, {"3", "edge"}, {"예비1", "chrome"}, {"예비2", "edge"}, {"예비3", "chrome"}};
        auto ids = [&](const std::map<std::string, std::string>& past) { std::string s; for (const Ask& a : todo(t, past)) s += a.id + " "; return s; };
        if (ids({}) != "1 2 3 " || ids({{"1", "실패"}, {"2", "조건 어김"}}) != "3 예비1 " || ids({{"1", "성공"}, {"2", "조건 어김"}, {"예비1", "조건 어김"}, {"3", "조건 어김"}}) != "예비2 예비3 " || ids({{"1", "성공"}, {"2", "성공"}, {"3", "실패"}}) != "") { std::puts("이어서 할 부탁을 고르는 계산이 틀렸어."); return 2; }
        std::printf("Chrome %s, Edge %s\n음소거 %s, 미디어 세션 읽기 %s, 재생 중 %s\nChatGPT 연결 %s\n전원 %s, 화면 %s, 마지막 입력 %lld초 전\n부탁 %zu개\n", browserExe("chrome").empty() ? "없음" : "있음", browserExe("edge").empty() ? "없음" : "있음",
            muted < 0 ? "읽지 못함" : muted ? "켜짐" : "꺼짐", mediaOk ? "됨" : "안 됨", playing ? "있음" : "없음", linked ? "저장됨" : "없음", power ? "연결됨" : "배터리", display ? "켜짐" : "꺼짐", idleMs() / 1000, rows.size());
        return 0;
    }
    int hh = -1, mm = -1; std::time_t end = 0;
    if (sscanf_s(until.c_str(), "%d:%d", &hh, &mm) == 2 && hh >= 0 && hh < 24 && mm >= 0 && mm < 60) { const std::time_t t = std::time(nullptr); std::tm l{}; localtime_s(&l, &t); l.tm_hour = hh; l.tm_min = mm; l.tm_sec = 0; end = std::mktime(&l); if (end <= t) end += 86400; if (end - t > 3 * 3600) end = 0; }
    if (!end || rows.empty() || outDir.empty() || budget <= 0 || budget > 100) { std::puts("--until(3시간 안), --list, --out, --budget(1~100)을 확인해."); return 2; }
    std::error_code ec; fs::create_directories(out, ec);
    if (!linked || !mediaOk || playing || muted < 0) { std::puts(!linked ? "ChatGPT 연결이 없어." : playing ? "다른 앱이 재생 중이라 구분할 수 없어." : muted < 0 ? "음소거 상태를 읽지 못해." : "미디어 세션을 읽지 못해."); std::puts("시작하지 않았어."); return 3; }
    if (!power || !display || idleMs() < 60000) { std::puts(!power ? "전원이 연결되지 않았어. 시작하지 않았어." : !display ? "화면이 꺼져 있어. 시작하지 않았어." : "1분 안에 PC 입력이 있었어. 시작하지 않았어."); return 3; }
    const std::string used0 = slurp(out / "list.tsv"), list0 = slurp(fs::u8path(list));  // 나눠서 할 때 목록이 바뀌면 이어서 하지 않는다
    if (used0.empty()) std::ofstream(out / "list.tsv", std::ios::binary) << list0; else if (used0 != list0) { std::puts("이 폴더에서 시작한 목록과 달라. 시작하지 않았어."); return 3; }
    std::printf("시작 전 음소거: %s\n", muted ? "켜짐" : "꺼짐");
    SetConsoleCtrlHandler(onCtrl, TRUE);
    if (!muted) {
        if (!(std::ofstream(g_muteNote) << "1" << std::flush)) return 3;  // 되돌릴 기록을 먼저 남긴다
        g_unmute = true; dev.setMuted(true);
        if (dev.muted() != 1) { std::puts("음소거하지 못해. 시작하지 않았어."); restoreMute(); return 3; }
    }
    struct Unmute { ~Unmute() { restoreMute(); } } unmute;

    const int spent = std::atoi(slurp(out / "calls.txt").c_str());  // 여러 번 나눠 실행해도 이어서 센다
    auto used = [&] { return spent + static_cast<int>(chatgpt::requestCounter().load()); };
    const fs::path resultFile = out / "result.tsv"; const bool fresh = !fs::exists(resultFile, ec);
    std::ofstream res(resultFile, std::ios::binary | std::ios::app);
    if (fresh) res << "번호\t브라우저\t성공\t앱의 결과\t맞는 영상\t소리 신호\t이유\t호출\t전체 ms\t검색 ms\t고르기 ms\t열기 ms\t재생 확인 ms\t광고 ms\t광고 수\t건너뛰기\t재생 단추\t읽은 영상\t후보\t고른 번호\t앱이 기다린 ms\t덮인 ms\t보여 달라고 함\t도구가 앞\n";
    int done = 0; bool leftover = false; std::string halted;
    std::vector<std::unique_ptr<CommandContext>> keep;  // 버린 모델 요청이 늦게 돌아와도 살아 있게 끝까지 둔다
    std::vector<std::unique_ptr<chatgpt::Provider>> gpts;
    std::map<std::string, std::string> past; for (const Row& r : results(slurp(resultFile))) past[r.id] = r.verdict;
    const std::vector<Ask> left = todo(rows, past);
    std::ofstream log; if (cover.on) { log.open(out / "cover.tsv", std::ios::binary | std::ios::app); log << "번호\tms\t앱이 본 창\t그때 읽히는 영상\n"; }
    Desk desk;
    for (const Ask& a : left) {
        if (g_stop) halted = "중단 요청"; else if (!plugged()) halted = "전원 연결이 끊김"; else if (g_display != 1) halted = "화면이 꺼지거나 어두워짐"; else if (std::time(nullptr) + 90 * static_cast<long long>(a.turns.size()) > end) halted = "허락된 시간이 끝남"; else if (dev.muted() != 1) halted = "음소거가 풀림";
        else if (used() + 4 * static_cast<int>(a.turns.size()) > budget) halted = "호출 상한";
        if (!halted.empty()) break;
        const std::wstring exe = browserExe(a.browser);
        if (exe.empty()) { halted = a.browser + " 없음"; break; }
        {
            const bool front = desk.front(); Browser b(exe, ++done);
            keep.push_back(std::make_unique<CommandContext>()); CommandContext& ctx = *keep.back(); ctx.dub.on = false;
            gpts.push_back(std::make_unique<chatgpt::Provider>(auth, web, PersonaState(), [] { return std::string("gpt-6-luna"); })); chatgpt::Provider& gpt = *gpts.back();
            auto eyes = std::make_shared<Eyes>(); eyes->def = a.browser;
            Watch watch(b, ctx, cover); if (cover.on) { eyes->log = &log; eyes->id = a.id; }
            eyes->openWith = [&](const std::wstring& u, const std::wstring&) { if (dev.muted() != 1 || !b.open(pcwin::utf8(u))) return false; watch.opened(pcwin::utf8(u)); return true; };  // 음소거가 풀렸으면 열지 않는다
            eyes->mine = [&](HWND h) { DWORD pid = 0; GetWindowThreadProcessId(h, &pid); return b.mine(pid); };
            const auto exec = youtubeExecutor(ctx, std::make_shared<evaldesk::Base>(), gpt, eyes); ctx.tasks.use(exec);  // 유튜브가 아닌 동작은 세기만 하는 가짜가 받는다
            ChatResult r; long long ms = 0; int calls = 0; bool ok = true;
            for (const std::string& t : a.turns) {
                if (watch.broken) break;
                const int before = used(); const auto t0 = Clock::now();
                r = handleInput(gpt, ctx, t); ms = since(t0); calls = used() - before;
                std::ofstream(out / "calls.txt", std::ios::trunc) << used();
                const auto l = ctx.tasks.list(); ok = !l.empty() && yt::Executor::mine(l.back().action) && l.back().status == pc::Status::Succeeded;
            }
            const yt::Executor::Trace& x = exec->trace;
            int loud = 0; if (ok) for (int i = 0; i < 6; ++i) { loud += b.sound() > 0.0001f; nap(300); }  // 앱의 판정과 따로 확인한다: 시험이 연 브라우저가 실제로 소리를 내는가
            watch.end(); const bool fit = right(a, x.video), yes = ok && fit && loud >= 2;
            if (dump) std::ofstream(out / "dump.tsv", std::ios::binary | std::ios::app) << a.id << '\t' << yt::clean(x.video.title) << '\t' << yt::clean(x.video.channel) << '\t' << x.video.sec << '\n';
            std::ostringstream line; line << a.id << '\t' << a.browser << '\t' << (watch.broken ? "조건 어김" : yes ? "성공" : "실패") << '\t' << (ok ? "틀었다고 함" : "못 틀었다고 함") << '\t' << (x.video.id.empty() ? "-" : fit ? "예" : "아니오") << '\t' << (ok ? loud >= 2 ? "있음" : "없음" : "-") << '\t'
                << (ok ? "-" : yt::clean(r.text)) << '\t' << calls << '\t' << ms << '\t' << x.searchMs << '\t' << x.pickMs << '\t' << x.openMs << '\t' << x.playMs << '\t' << x.adMs << '\t' << x.ads << '\t' << x.skips << '\t' << (x.pressed ? "누름" : "-") << '\t' << x.seen << '\t' << x.usable << '\t' << x.picked << '\t' << x.hiddenMs << '\t' << watch.coveredMs << '\t' << (watch.asked ? "예" : "-") << '\t' << (front ? "예" : "아니오") << '\n';
            res << line.str() << std::flush; std::fputs(line.str().c_str(), stdout); std::fflush(stdout);
            if (!b.close()) leftover = true;
            if (watch.broken) { halted = watch.dark ? "화면이 꺼짐(조건 어김)" : "시험 창이 완전히 가려짐(조건 어김)"; break; }
        }
    }
    res.close(); std::vector<long long> total, ads, rest, asked; int good = 0, broken = 0;  // 나눠서 한 것까지 모두. 실패도 넣고, 조건을 어긴 것만 뺀다
    for (const Row& r : results(slurp(resultFile))) { if (r.verdict == "조건 어김") { ++broken; continue; } good += r.verdict == "성공"; total.push_back(r.ms); ads.push_back(r.ad); rest.push_back(r.ms - r.ad); asked.push_back(r.calls); }
    std::printf("이번에 %d/%zu%s%s\n모두: 성공 %d/%zu, 조건 어김 %d, 누적 호출 %d\n", done, left.size(), halted.empty() ? "" : ", 멈춤: ", halted.c_str(), good, total.size(), broken, used());
    std::printf("중앙값(%zu개): 광고 뺀 시간 %.0f ms, 전체 %.0f ms, 광고 %.0f ms, 호출 %.1f회\n", total.size(), middle(rest), middle(total), middle(ads), middle(asked));
    if (leftover) std::puts("지우지 못한 임시 프로필이 있어: %TEMP%\\suzune-yt-check-*");
    return 0;
}
