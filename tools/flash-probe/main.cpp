// 메신저가 깜빡임 신호를 보내는지 보는 작은 프로그램(Issue #159 순서 0). 제품이 아니다. 창도 소리도 없다.
// 깜빡인 앱의 실행 파일 이름과 시각만 --out 파일에 한 줄씩 적는다. 창 제목, 알림의 내용, 그 밖의 것은 읽지도 적지도 않는다.
// 켜기: flash_probe.exe --out=<파일>   끄기: flash_probe.exe --stop   끄지 않아도 24시간 뒤에 스스로 끝난다
#include <cstdio>
#include <map>
#include "../../src/flash.hpp"

static constexpr wchar_t kStop[] = L"Local\\SuzuneFlashProbeStop", kOne[] = L"Local\\SuzuneFlashProbe";

int wmain(int argc, wchar_t** argv) {
    const std::wstring arg = argc == 2 ? argv[1] : L"";
    if (arg == L"--stop") {
        const HANDLE one = OpenMutexW(SYNCHRONIZE, FALSE, kOne), stop = OpenEventW(EVENT_MODIFY_STATE, FALSE, kStop);
        if (!one || !stop) { std::puts("not running"); return 0; }
        SetEvent(stop);
        const DWORD r = WaitForSingleObject(one, 5000);  // 켜진 것이 끝나면 넘어온다
        std::puts(r == WAIT_TIMEOUT ? "still running" : "stopped"); return r == WAIT_TIMEOUT;
    }
    if (arg.rfind(L"--out=", 0) != 0 || arg.size() < 7) { std::puts("flash_probe.exe --out=<file> | --stop"); return 2; }
    const std::wstring file = arg.substr(6);
    const HANDLE one = CreateMutexW(nullptr, TRUE, kOne);
    if (!one || GetLastError() == ERROR_ALREADY_EXISTS) { std::puts("already running"); return 3; }
    const HANDLE stop = CreateEventW(nullptr, TRUE, FALSE, kStop);
    FILE* out = nullptr;
    if (!stop || _wfopen_s(&out, file.c_str(), L"ab") != 0 || !out) { std::puts("cannot write the file"); return 4; }
    std::map<std::wstring, ULONGLONG> last;
    flash::Signal signal;
    if (!signal.start([&](HWND h) {
            const std::wstring app = flash::baseName(flash::pathOf(flash::processOf(h)));
            const ULONGLONG now = GetTickCount64(); const auto it = last.find(app);
            if (app.empty() || (it != last.end() && now - it->second < 60000)) return;  // 계속 깜빡이는 앱은 1분에 한 줄
            last[app] = now;
            char name[MAX_PATH * 3]{}; WideCharToMultiByte(CP_UTF8, 0, app.c_str(), -1, name, sizeof name, nullptr, nullptr);
            SYSTEMTIME t; GetLocalTime(&t);
            std::fprintf(out, "%04d-%02d-%02d %02d:%02d:%02d\t%s\r\n", t.wYear, t.wMonth, t.wDay, t.wHour, t.wMinute, t.wSecond, name); std::fflush(out);
        })) { std::puts("cannot receive the signal"); return 5; }
    std::puts("running"); std::fflush(stdout);
    WaitForSingleObject(stop, 24 * 60 * 60 * 1000);
    signal.stop(); std::fclose(out); ReleaseMutex(one);
    return 0;
}
