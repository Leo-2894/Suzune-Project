// 기다리기(Issue #142 §4-1, A3-02)의 실제 값 읽기: 임시 폴더의 실제 파일과 창 없는 실제 프로세스로 waits.hpp 판정을 돌린다.
// 사용자 폴더·다운로드 폴더를 건드리지 않고, 창·소리 없음. 시계는 넘겨주는 값이라 기다리지 않는다. 파일 이름은 지어낸 것이다.
#include <cstdio>
#include <filesystem>
#include <fstream>
#include "../src/waitwin.hpp"

static int failures = 0;
#define CHECK(c) do { if (!(c)) { std::printf("FAIL wait_live_tests.cpp:%d %s\n", __LINE__, #c); ++failures; } } while (0)
namespace fs = std::filesystem;
using namespace waits;

static void put(const fs::path& p, size_t n) { std::ofstream o(p, std::ios::binary | std::ios::app); o << std::string(n, 'x'); }

int main() {
    const fs::path dir = fs::temp_directory_path() / (L"suzune-wait-live-" + std::to_wstring(GetCurrentProcessId()));
    fs::create_directories(dir);
    waitwin::WinProbe probe;
    const std::string folder = dir.u8string();
    {  // 다운로드: 받는 중 → 이름 바꿈 → 아직 쓰는 중이면 끝나지 않았다 → 다 쓰고 닫으면 끝
        put(dir / L"자료.zip.crdownload", 100);
        Cond c; c.kind = Kind::Download; c.folder = folder; c.watched = {"자료.zip.crdownload"};
        CHECK(probe.list(folder, c.before) && c.before.size() == 1);
        Watch w(c, 0);
        CHECK(w.check(probe, 5000).state == State::Waiting);
        fs::rename(dir / L"자료.zip.crdownload", dir / L"자료.zip");
        HANDLE h = CreateFileW((dir / L"자료.zip").c_str(), GENERIC_WRITE, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);  // 다른 프로그램이 아직 쓰는 중
        CHECK(h != INVALID_HANDLE_VALUE);
        CHECK(w.check(probe, 10000).state == State::Waiting);
        CHECK(w.check(probe, 15000).state == State::Waiting);
        CloseHandle(h);
        const Check k = w.check(probe, 20000);
        CHECK(k.state == State::Met);
        CHECK(k.file == folder + "\\자료.zip");
    }
    {  // 취소: 완성된 파일 없이 받는 중 파일이 지워졌다
        put(dir / L"영상.mp4.part", 50);
        Cond c; c.kind = Kind::Download; c.folder = folder; c.watched = {"영상.mp4.part"};
        probe.list(folder, c.before);
        Watch w(c, 0);
        fs::remove(dir / L"영상.mp4.part");
        CHECK(w.check(probe, 5000).state == State::Waiting);
        CHECK(w.check(probe, 16000).state == State::Stopped);
    }
    {  // 폴더에 새 파일: 쓰는 동안은 아니고, 닫은 뒤 크기가 그대로면 끝
        Cond c; c.kind = Kind::NewFile; c.folder = folder;
        probe.list(folder, c.before);
        Watch w(c, 0);
        HANDLE h = CreateFileW((dir / L"새 그림.png").c_str(), GENERIC_WRITE, FILE_SHARE_READ, nullptr, CREATE_NEW, 0, nullptr);
        DWORD n = 0; WriteFile(h, "abcdef", 6, &n, nullptr);
        CHECK(w.check(probe, 5000).state == State::Waiting);
        CHECK(w.check(probe, 10000).state == State::Waiting);
        CloseHandle(h);  // 쓴 뒤 닫으면 쓴 시각이 바뀌어 한 번 더 본다
        CHECK(w.check(probe, 15000).state == State::Waiting);
        const Check k = w.check(probe, 20000);
        CHECK(k.state == State::Met && k.file == folder + "\\새 그림.png");
    }
    {  // 앱이 꺼짐: 창 없는 실제 프로세스. 시작 시각이 다르면(번호를 다시 쓴 다른 프로세스) 살아 있다고 보지 않는다
        STARTUPINFOW si{sizeof si}; PROCESS_INFORMATION pi{};
        wchar_t line[] = L"ping.exe -n 30 127.0.0.1";
        CHECK(CreateProcessW(nullptr, line, nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi));
        const unsigned long long born = probe.born(pi.dwProcessId);
        CHECK(born != 0);
        Cond c; c.kind = Kind::AppExit; c.procs = {{pi.dwProcessId, born}};
        Watch w(c, 0);
        CHECK(w.check(probe, 5000).state == State::Waiting);
        CHECK(!probe.alive({pi.dwProcessId, born + 1}));
        TerminateProcess(pi.hProcess, 0); WaitForSingleObject(pi.hProcess, 5000);
        CloseHandle(pi.hThread); CloseHandle(pi.hProcess);
        CHECK(w.check(probe, 10000).state == State::Met);
        CHECK(probe.born(pi.dwProcessId) == 0);
    }
    {  // 배터리는 읽기만 한다: 없는 PC 는 -1
        const int b = probe.battery();
        CHECK(b >= -1 && b <= 100);
        std::printf("배터리: %d\n", b);
    }
    std::error_code ec; fs::remove_all(dir, ec);
    CHECK(!waitwin::downloads().empty());  // 폴더 위치만 읽는다(안을 보지 않는다)
    std::printf(failures ? "wait_live_tests: %d 실패\n" : "wait_live_tests: 모두 통과\n", failures);
    return failures ? 1 : 0;
}
