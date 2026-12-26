// 스스로 깜빡이는 시험 창으로 깜빡임 신호를 확인한다(Issue #159 순서 0, WT-04). 창이 뜨므로 window 라벨로 CI 에서만 돈다.
// flash_probe 를 자식으로 켜서 파일에 적히는 것과 끄기를 본다.
#include <cstdio>
#include <fstream>
#include <iterator>
#include <mutex>
#include <regex>
#include <vector>
#include "../src/flash.hpp"

static int failures = 0;
#define CHECK(c) do { if (!(c)) { ++failures; std::printf("FAILED %s:%d %s\n", __FILE__, __LINE__, #c); } } while (0)

static void pump(int ms) { const ULONGLONG end = GetTickCount64() + ms; do { for (MSG m; PeekMessageW(&m, nullptr, 0, 0, PM_REMOVE);) { TranslateMessage(&m); DispatchMessageW(&m); } Sleep(5); } while (GetTickCount64() < end); }
static HWND window(const wchar_t* title, int x) { return CreateWindowExW(0, L"STATIC", title, WS_OVERLAPPEDWINDOW | WS_VISIBLE, x, 200, 240, 120, nullptr, nullptr, GetModuleHandleW(nullptr), nullptr); }
static void blink(HWND h) { FLASHWINFO f{sizeof f, h, FLASHW_ALL, 2, 100}; FlashWindowEx(&f); }
static std::wstring beside(const wchar_t* name) { const std::wstring me = flash::pathOf(GetCurrentProcessId()); return me.substr(0, me.find_last_of(L"\\/") + 1) + name; }
static HANDLE run(const std::wstring& args) {
    std::wstring line = L"\"" + beside(L"flash_probe.exe") + L"\" " + args; STARTUPINFOW si{sizeof si}; PROCESS_INFORMATION pi{};
    if (!CreateProcessW(nullptr, line.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi)) return nullptr;
    CloseHandle(pi.hThread); return pi.hProcess;
}

int main() {
    const std::wstring file = beside(L"flash-probe-test.txt"); DeleteFileW(file.c_str());
    const HANDLE probe = run(L"\"--out=" + file + L"\""); CHECK(probe);
    const HWND quiet = window(L"secret title one", 100), other = window(L"secret title two", 400);
    std::mutex m; std::vector<HWND> seen;
    flash::Signal s; CHECK(!s.on()); CHECK(s.start([&](HWND h) { std::lock_guard<std::mutex> lk(m); seen.push_back(h); })); CHECK(s.on());
    pump(1500); { std::lock_guard<std::mutex> lk(m); seen.clear(); }  // 새 창이 앞에 서지 못하면 Windows 가 대신 깜빡인다. 그것이 지나간 뒤부터 본다
    pump(1000);
    { std::lock_guard<std::mutex> lk(m); CHECK(seen.empty()); }  // 깜빡이지 않으면 오지 않는다
    blink(quiet); pump(1500);
    size_t got = 0;
    { std::lock_guard<std::mutex> lk(m); got = seen.size(); CHECK(got > 0); for (HWND h : seen) CHECK(h == quiet); }
    CHECK(flash::processOf(quiet) == GetCurrentProcessId());
    s.stop(); CHECK(!s.on()); blink(other); pump(1000);
    { std::lock_guard<std::mutex> lk(m); CHECK(seen.size() == got); }  // 끄면 받지 않는다
    CHECK(s.start([&](HWND) {})); s.stop();  // 다시 켤 수 있다

    const HANDLE off = run(L"--stop"); CHECK(off && WaitForSingleObject(off, 10000) == WAIT_OBJECT_0); CHECK(probe && WaitForSingleObject(probe, 5000) == WAIT_OBJECT_0);
    std::ifstream in(file.c_str(), std::ios::binary); const std::string text((std::istreambuf_iterator<char>(in)), {});
    CHECK(std::regex_match(text, std::regex("\\d{4}-\\d\\d-\\d\\d \\d\\d:\\d\\d:\\d\\d\tflash_live_tests\\.exe\r\n")));  // 이름과 시각 한 줄뿐이다. 1분 안의 두 번째는 적지 않는다
    std::printf("신호 %zu번, 적은 글 %zu바이트\n", got, text.size());
    std::printf(failures ? "실패 %d\n" : "모두 통과\n", failures);
    return failures ? 1 : 0;
}
