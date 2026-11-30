#pragma once
// 앱 다시 시작(캐릭터 전환, Issue #64). 새 프로세스는 같은 실행 옵션에 새 --persona 를 받고, 이전 프로세스가 끝난 뒤(포트·단축키를 놓은 뒤) 뜬다.
#include <windows.h>
#include <filesystem>
#include <functional>
#include <string>
#include <vector>

namespace relaunch {

constexpr const wchar_t* kFrom = L"--restart-from=";  // 이전 프로세스 번호. 앱이 스스로 붙인다
constexpr DWORD kWaitMs = 20000;                      // 이전 프로세스가 끝나기를 기다리는 상한

// --persona·--avatar 는 새 선택으로 바뀌고 나머지 실행 옵션은 남는다.
inline std::vector<std::wstring> args(const std::vector<std::wstring>& before, const std::wstring& persona, unsigned long pid) {
    std::vector<std::wstring> out;
    for (const auto& a : before)
        if (a.rfind(L"--persona=", 0) != 0 && a.rfind(L"--avatar=", 0) != 0 && a.rfind(kFrom, 0) != 0) out.push_back(a);
    out.push_back(L"--persona=" + persona);
    out.push_back(kFrom + std::to_wstring(pid));
    return out;
}

// CommandLineToArgvW 의 규칙: 따옴표 앞의 역슬래시는 두 배, 따옴표는 \" 로 적는다.
inline std::wstring quote(const std::wstring& a) {
    if (!a.empty() && a.find_first_of(L" \t\n\v\"") == std::wstring::npos) return a;
    std::wstring out = L"\"";
    size_t slashes = 0;
    for (const wchar_t c : a) {
        if (c == L'\\') { ++slashes; continue; }
        out.append(c == L'"' ? slashes * 2 + 1 : slashes, L'\\'); slashes = 0; out += c;
    }
    out.append(slashes * 2, L'\\'); return out + L"\"";
}

inline std::wstring commandLine(const std::wstring& exe, const std::vector<std::wstring>& list) {
    std::wstring s = L"\"" + exe + L"\"";
    for (const auto& a : list) s += L" " + quote(a);
    return s;
}

// 새 프로세스를 멈춘 채 만들고 commit 이 true 일 때만 이어 간다. 파일·파이프로 돌린 표준 출력만 물려준다(서버 소켓은 물려주지 않는다).
inline bool start(const std::filesystem::path& exe, const std::vector<std::wstring>& list, const std::function<bool()>& commit) {
    HANDLE inherit[2] = {}; DWORD n = 0;
    STARTUPINFOEXW si{}; si.StartupInfo.cb = sizeof si.StartupInfo;
    const DWORD ids[2] = {STD_OUTPUT_HANDLE, STD_ERROR_HANDLE};
    HANDLE std_[2] = {};
    for (int i = 0; i < 2; ++i) {
        const HANDLE h = GetStdHandle(ids[i]);
        const DWORD type = h && h != INVALID_HANDLE_VALUE ? GetFileType(h) : FILE_TYPE_UNKNOWN;
        if ((type == FILE_TYPE_DISK || type == FILE_TYPE_PIPE) && DuplicateHandle(GetCurrentProcess(), h, GetCurrentProcess(), &std_[i], 0, TRUE, DUPLICATE_SAME_ACCESS)) inherit[n++] = std_[i];
    }
    std::string attrs;
    bool listed = false;
    DWORD flags = CREATE_SUSPENDED;
    if (n) {
        SIZE_T size = 0; InitializeProcThreadAttributeList(nullptr, 1, 0, &size);
        attrs.assign(size, '\0');
        si.lpAttributeList = reinterpret_cast<LPPROC_THREAD_ATTRIBUTE_LIST>(attrs.data());
        listed = InitializeProcThreadAttributeList(si.lpAttributeList, 1, 0, &size) != 0;
        if (listed && UpdateProcThreadAttribute(si.lpAttributeList, 0, PROC_THREAD_ATTRIBUTE_HANDLE_LIST, inherit, n * sizeof(HANDLE), nullptr, nullptr)) {
            si.StartupInfo.cb = sizeof si; si.StartupInfo.dwFlags = STARTF_USESTDHANDLES; si.StartupInfo.hStdOutput = std_[0]; si.StartupInfo.hStdError = std_[1];
            flags |= EXTENDED_STARTUPINFO_PRESENT;
        }
    }
    std::wstring line = commandLine(exe.wstring(), list);
    PROCESS_INFORMATION pi{};
    const bool made = CreateProcessW(exe.c_str(), line.data(), nullptr, nullptr, (flags & EXTENDED_STARTUPINFO_PRESENT) != 0, flags, nullptr, nullptr, &si.StartupInfo, &pi) != 0;
    if (listed) DeleteProcThreadAttributeList(si.lpAttributeList);
    for (HANDLE h : std_) if (h) CloseHandle(h);
    if (!made) return false;
    const bool go = commit() && ResumeThread(pi.hThread) != static_cast<DWORD>(-1);
    if (!go) TerminateProcess(pi.hProcess, 1);
    CloseHandle(pi.hThread); CloseHandle(pi.hProcess);
    return go;
}

inline void waitForPrevious(unsigned long pid) {
    const HANDLE h = OpenProcess(SYNCHRONIZE, FALSE, pid);
    if (!h) return;  // 이미 끝났다
    WaitForSingleObject(h, kWaitMs); CloseHandle(h);
}

}  // namespace relaunch
