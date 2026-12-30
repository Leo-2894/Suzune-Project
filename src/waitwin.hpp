#pragma once
// 기다렸다가 이어서 하기(Issue #142 §4-1)가 이 PC의 실제 값을 읽는 곳: 폴더 목록, 쓰는 중인 파일인지, 프로세스가 살아 있는지, 배터리.
// 판정 규칙은 waits.hpp 이고 여기는 값만 읽는다. PC 절전·끄기 요청도 여기 있다(강제로 끄지 않는다). 시험은 흉내 낸 Probe 를 쓴다.
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <shlobj.h>
#include <string>
#include <vector>
#include "screenlock.hpp"
#include "waits.hpp"

namespace waitwin {

inline std::wstring wide(const std::string& s) {
    if (s.empty()) return {};
    const int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), nullptr, 0);
    std::wstring w(static_cast<size_t>(n > 0 ? n : 0), L'\0');
    if (n > 0) MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), w.data(), n);
    return w;
}
inline std::string narrow(const std::wstring& w) {
    if (w.empty()) return {};
    const int n = WideCharToMultiByte(CP_UTF8, 0, w.data(), static_cast<int>(w.size()), nullptr, 0, nullptr, nullptr);
    std::string s(static_cast<size_t>(n > 0 ? n : 0), '\0');
    if (n > 0) WideCharToMultiByte(CP_UTF8, 0, w.data(), static_cast<int>(w.size()), s.data(), n, nullptr, nullptr);
    return s;
}
inline unsigned long long ticks(const FILETIME& t) { return (static_cast<unsigned long long>(t.dwHighDateTime) << 32) | t.dwLowDateTime; }

// Windows 의 다운로드 폴더(§11: 브라우저마다 바꾼 폴더는 아직 보지 않는다)
inline std::string downloads() {
    PWSTR p = nullptr;
    std::string s;
    if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_Downloads, 0, nullptr, &p)) && p) s = narrow(p);
    CoTaskMemFree(p);
    return s;
}

struct WinProbe : waits::Probe {
    bool list(const std::string& folder, std::vector<waits::Entry>& out) override {
        out.clear();
        WIN32_FIND_DATAW d{};
        HANDLE h = FindFirstFileExW((wide(folder) + L"\\*").c_str(), FindExInfoBasic, &d, FindExSearchNameMatch, nullptr, FIND_FIRST_EX_LARGE_FETCH);
        if (h == INVALID_HANDLE_VALUE) return GetLastError() == ERROR_FILE_NOT_FOUND;  // 빈 폴더
        do {
            if (!wcscmp(d.cFileName, L".") || !wcscmp(d.cFileName, L"..")) continue;
            out.push_back({narrow(d.cFileName), (static_cast<unsigned long long>(d.nFileSizeHigh) << 32) | d.nFileSizeLow, static_cast<long long>(ticks(d.ftLastWriteTime)), (d.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0});
        } while (FindNextFileW(h, &d));
        FindClose(h);
        return true;
    }
    // 쓰기를 함께 허락하지 않고 열린다면 지금 쓰는 프로그램이 없다
    bool idle(const std::string& path) override {
        HANDLE h = CreateFileW(wide(path).c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (h == INVALID_HANDLE_VALUE) return false;
        CloseHandle(h);
        return true;
    }
    unsigned long long born(unsigned long pid) override {
        HANDLE h = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION | SYNCHRONIZE, FALSE, pid);
        if (!h) return 0;
        FILETIME c{}, e{}, k{}, u{};
        const bool live = WaitForSingleObject(h, 0) == WAIT_TIMEOUT;
        const unsigned long long t = live && GetProcessTimes(h, &c, &e, &k, &u) ? ticks(c) : 0;
        CloseHandle(h);
        return t;
    }
    // 같은 번호에 시작 시각까지 같은 프로세스가 아직 끝나지 않았다. 열 권한이 없으면 끝났다고 하지 않는다
    bool alive(const waits::Proc& p) override {
        HANDLE h = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION | SYNCHRONIZE, FALSE, p.pid);
        if (!h) return GetLastError() == ERROR_ACCESS_DENIED;
        FILETIME c{}, e{}, k{}, u{};
        const bool same = GetProcessTimes(h, &c, &e, &k, &u) && ticks(c) == p.born;
        const bool live = same && WaitForSingleObject(h, 0) == WAIT_TIMEOUT;
        CloseHandle(h);
        return live;
    }
    int battery() override {
        SYSTEM_POWER_STATUS s{};
        if (!GetSystemPowerStatus(&s) || (s.BatteryFlag & 128) || s.BatteryFlag == 255 || s.BatteryLifePercent > 100) return -1;
        return s.BatteryLifePercent;
    }
};

// 화면 잠그기(#175). 요청이 받아들여진 뒤 실제로 잠긴 것까지 본다
inline bool lock() {
    if (!LockWorkStation()) return false;
    for (int i = 0; i < 30; ++i) { if (screenlock::locked()) return true; Sleep(100); }
    return false;
}

// PC 끄기(off)·절전을 Windows 에 요청한다. 강제로 끄지 않는다(EWX_FORCE 없음): 저장하지 않은 문서가 있는 앱이 막으면 꺼지지 않는다
inline bool power(bool off) {
    if (!off) {
        HMODULE m = LoadLibraryW(L"powrprof.dll");
        using Suspend = BOOLEAN(WINAPI*)(BOOLEAN, BOOLEAN, BOOLEAN);
        const auto f = m ? reinterpret_cast<Suspend>(reinterpret_cast<void*>(GetProcAddress(m, "SetSuspendState"))) : nullptr;
        const bool ok = f && f(FALSE, FALSE, FALSE);
        if (m) FreeLibrary(m);
        return ok;
    }
    HANDLE token = nullptr;
    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_ADJUST_PRIVILEGES | TOKEN_QUERY, &token)) return false;
    TOKEN_PRIVILEGES tp{};
    tp.PrivilegeCount = 1; tp.Privileges[0].Attributes = SE_PRIVILEGE_ENABLED;
    const bool got = LookupPrivilegeValueW(nullptr, L"SeShutdownPrivilege", &tp.Privileges[0].Luid) && AdjustTokenPrivileges(token, FALSE, &tp, 0, nullptr, nullptr) && GetLastError() == ERROR_SUCCESS;
    CloseHandle(token);
    return got && ExitWindowsEx(EWX_SHUTDOWN | EWX_POWEROFF, SHTDN_REASON_MAJOR_OTHER | SHTDN_REASON_MINOR_OTHER | SHTDN_REASON_FLAG_PLANNED);
}

}  // namespace waitwin
