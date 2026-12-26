// 지켜보기가 실제 창에서 하는 일(Issue #159, WT-04·WT-11): 깜빡인 앱의 이름, 보고 있는 창, 최소화·숨김·닫힘, 여럿. 창이 뜨므로 window 라벨로 CI 에서만 돈다.
// 자기를 다른 이름으로 복사해 시험 창으로 켠다. 실제 메신저는 켜지 않는다.
#include <winsock2.h>
#include "../src/watchwin.hpp"
#include <cstdio>
#include <filesystem>
#include <mutex>

static int failures = 0;
#define CHECK(c) do { if (!(c)) { ++failures; std::printf("FAILED %s:%d %s\n", __FILE__, __LINE__, #c); } } while (0)
constexpr UINT kBlink = WM_APP + 1, kAllow = WM_APP + 2, kLock = WM_APP + 3;

static LRESULT CALLBACK proc(HWND h, UINT m, WPARAM w, LPARAM l) {
    if (m == kBlink) { FLASHWINFO f{sizeof f, h, FLASHW_ALL, 2, 60}; FlashWindowEx(&f); return 0; }
    if (m == kAllow) return AllowSetForegroundWindow(ASFW_ANY);  // 앞에 선 창이 시험 프로그램에 앞으로 가져올 권한을 넘긴다
    if (m == kLock) return LockSetForegroundWindow(LSFW_LOCK);  // 앞에 선 창이 다른 프로그램의 앞으로 가져오기를 막는다
    if (m == WM_DESTROY) { PostQuitMessage(0); return 0; }
    return DefWindowProcW(h, m, w, l);
}
static int child() {
    WNDCLASSW c{}; c.lpfnWndProc = proc; c.hInstance = GetModuleHandleW(nullptr); c.lpszClassName = L"SuzuneWatchTest"; c.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_WINDOW + 1); RegisterClassW(&c);
    CreateWindowExW(0, c.lpszClassName, L"secret title", WS_OVERLAPPEDWINDOW | WS_VISIBLE, 150, 150, 300, 160, nullptr, nullptr, c.hInstance, nullptr);
    for (MSG m; GetMessageW(&m, nullptr, 0, 0) > 0;) { TranslateMessage(&m); DispatchMessageW(&m); }
    return 0;
}
struct Test {  // 시험 창 하나
    PROCESS_INFORMATION pi{}; HWND h = nullptr;
    explicit Test(const std::wstring& exe) {
        std::wstring line = L"\"" + exe + L"\" --window"; STARTUPINFOW si{sizeof si}; CHECK(CreateProcessW(nullptr, line.data(), nullptr, nullptr, FALSE, 0, nullptr, nullptr, &si, &pi));
        for (int i = 0; i < 200 && !h; ++i) { Sleep(50); for (HWND x = nullptr; (x = FindWindowExW(nullptr, x, L"SuzuneWatchTest", nullptr)) != nullptr;) { DWORD p = 0; GetWindowThreadProcessId(x, &p); if (p == pi.dwProcessId) h = x; } }
        CHECK(h);
    }
    void close() { if (!pi.hProcess) return; PostMessageW(h, WM_CLOSE, 0, 0); if (WaitForSingleObject(pi.hProcess, 5000) != WAIT_OBJECT_0) TerminateProcess(pi.hProcess, 1); CloseHandle(pi.hThread); CloseHandle(pi.hProcess); pi = {}; }
    void blink(int n = 1) const { for (int i = 0; i < n; ++i) { PostMessageW(h, kBlink, 0, 0); Sleep(150); } }
    ~Test() { close(); }
};

int main(int argc, char** argv) {
    if ((argc > 1 && std::string(argv[1]) == "--window") || flash::baseName(flash::pathOf(GetCurrentProcessId())) == L"raba.exe") return child();  // raba 는 앱 켜기로 켜서 인자가 없다
    const std::filesystem::path dir = std::filesystem::temp_directory_path() / (L"suzune-watch-live-" + std::to_wstring(GetCurrentProcessId()));
    std::filesystem::create_directories(dir);
    for (const wchar_t* n : {L"Discord.exe", L"gana.exe", L"raba.exe"}) std::filesystem::copy_file(flash::pathOf(GetCurrentProcessId()), dir / n);
    {
        Test chat((dir / L"Discord.exe").wstring()), app((dir / L"gana.exe").wstring());
        watching::Book book; book.use({true, false, true}); const auto now = [] { return pcstate::Clock::now(); };
        watchwin::Eyes eyes([] { return false; }); std::string front;
        const auto tick = [&] { const auto l = book.tick([] { return pcstate::State{}; }, {}, watchwin::keyOf(GetForegroundWindow()), now()); return l ? l->text : std::string(); };
        const auto names = [&] { return watching::names(book.seen()); };
        const auto of = [&](const Test& t) { return watchwin::appAt(t.h); };
        CHECK(of(chat).name == "디스코드" && of(chat).chat && of(app).name == "gana" && !of(app).chat && watchwin::appAt(nullptr).key.empty());
        // CI 에서는 콘솔이 앞에 있어 Windows 가 보이는 창을 앞으로 가져오지 못하게 막는다. 최소화한 창은 되므로 그것으로 시작한다(실제 앱에서는 스즈네 창이 앞에 있다)
        ShowWindowAsync(app.h, SW_MINIMIZE); Sleep(500); CHECK(eyes.focus(of(app)) && GetForegroundWindow() == app.h); Sleep(1500);  // 켤 때의 깜빡임이 지나간 뒤부터 본다
        CHECK(eyes.listen([&](const watching::App& a, bool viewing) { book.flashed(a, viewing, now()); }, [&](const std::string& k) { book.viewed(k); }));
        chat.blink(20); Sleep(300); CHECK(names() == "디스코드"); CHECK(tick() == "디스코드에 새 알림이 왔어." && tick().empty());
        app.blink(3); Sleep(300); CHECK(names() == "디스코드");  // 보고 있는 창은 넣지 않는다
        // 최소화한 창: 앞으로 오고 새 알림에서 빠진다
        ShowWindowAsync(chat.h, SW_MINIMIZE); Sleep(500); chat.blink(); Sleep(300); const watching::App one = of(chat);
        CHECK(eyes.focus(one) && GetForegroundWindow() == chat.h && !IsIconic(chat.h)); Sleep(500); CHECK(names().empty());
        app.blink(3); Sleep(300); CHECK(names() == "gana"); CHECK(tick().empty());  // 표에 없는 앱은 먼저 말하지 않는다
        CHECK(SendMessageW(chat.h, kAllow, 0, 0) != 0);  // 실제 앱에서는 스즈네 창이 앞에 있어 권한이 있다
        CHECK(eyes.focus(of(app)) && GetForegroundWindow() == app.h); Sleep(500); if (!names().empty()) std::printf("  남은 앱: %s\n", names().c_str()); CHECK(names().empty());  // 보이는 창
        ShowWindowAsync(chat.h, SW_MINIMIZE); Sleep(500); CHECK(eyes.focus(one) && GetForegroundWindow() == chat.h); Sleep(500);
        {   // 막힌 앞으로 가져오기: Windows 가 그 앱을 깜빡이게 한다. 스즈네 때문에 생긴 깜빡임이라 새 알림이 아니다
            std::mutex mu; std::vector<ULONGLONG> at; std::wstring want; ULONGLONG t0 = 0; flash::Signal raw;
            CHECK(raw.start([&](HWND h) { const std::wstring n = flash::baseName(flash::pathOf(flash::processOf(h))); std::lock_guard<std::mutex> lk(mu); if (n == want) at.push_back(GetTickCount64() - t0); }));
            const auto watch = [&](const wchar_t* exe) { std::lock_guard<std::mutex> lk(mu); want = exe; at.clear(); t0 = GetTickCount64(); };
            const auto seen = [&](const char* what, bool done) { std::lock_guard<std::mutex> lk(mu); std::printf("  막힘 재기(%s): 됨 %d, 신호 %zu개:", what, done ? 1 : 0, at.size()); for (const ULONGLONG t : at) std::printf(" %llu", t); std::printf(", 새 알림 '%s'\n", names().c_str()); return at.size(); };
            CHECK(SendMessageW(chat.h, kLock, 0, 0) != 0); watch(L"gana.exe"); const bool moved = eyes.focus(of(app)); Sleep(8500); CHECK(seen("앞으로", moved) > 0 && !moved && names().empty());
            Sleep(1500); app.blink(); Sleep(300); CHECK(names() == "gana");  // 그 뒤에 온 진짜 깜빡임은 센다
            book.viewed(of(app).key); watch(L"raba.exe"); pcwin::WinExecutor pc; const bool up = pc.run(pc::Action::Launch, {"raba", pcwin::utf8((dir / L"raba.exe").wstring()), "", 0, 0}).fail == pc::Failure::None; Sleep(8500); seen("켜기", up); CHECK(up && names().empty());
            raw.stop(); for (HWND x = nullptr; (x = FindWindowExW(nullptr, x, L"SuzuneWatchTest", nullptr)) != nullptr;) if (flash::baseName(flash::pathOf(flash::processOf(x))) == L"raba.exe") { PostMessageW(x, WM_CLOSE, 0, 0); break; }
            Sleep(1000);
        }
        // 숨은 창(트레이)과 닫힌 창: 다른 창을 가져오지 않고, 시작 메뉴에 없는 앱은 켜지 않는다
        const watching::App two = of(app); ShowWindowAsync(app.h, SW_HIDE); Sleep(500); CHECK(!eyes.focus(two) && GetForegroundWindow() == chat.h && !eyes.launch(two));
        chat.close(); app.close(); Sleep(300); CHECK(!eyes.focus(one) && !eyes.focus(two) && !eyes.launch(two));
        eyes.mute(); CHECK(!eyes.on());
    }
    std::error_code ec; std::filesystem::remove_all(dir, ec);
    std::printf(failures ? "실패 %d\n" : "모두 통과\n", failures);
    return failures ? 1 : 0;
}
