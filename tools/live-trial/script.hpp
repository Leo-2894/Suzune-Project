// 시험지 옆의 스크립트를 부른다(Issue #175): 준비(set), 확인(want), 되돌리기(end). 꼴은 README.md
#pragma once
#include <windows.h>
#include <filesystem>
#include <fstream>
#include <memory>
#include <string>
#include "../../src/trial.hpp"
#include "sheet.hpp"

namespace script {

namespace fs = std::filesystem;

struct Ran { int code = 2; std::string out; };  // code: 0 맞음(준비됨), 1 아님, 2 읽지 못함(준비 못 함, 시간 넘김, 부르지 못함)

// 명령 줄. .cmd 와 .bat 은 cmd.exe 로 부른다. 자리와 번호에는 따옴표나 % 가 들어갈 수 없다(sheet::bad 와 names)
inline std::wstring line(const fs::path& file, const std::wstring& what, const std::wstring& id, const std::wstring& files, const std::wstring& data) {
    const auto q = [](const std::wstring& s) { return L"\"" + s + L"\""; }; const std::wstring all = q(file.wstring()) + L" " + what + L" " + q(id) + L" " + q(files) + L" " + q(data);
    if (pcwin::lowerW(file.extension().wstring()) == L".exe") return all; wchar_t sys[MAX_PATH] = L""; GetSystemDirectoryW(sys, MAX_PATH); return q(std::wstring(sys) + L"\\cmd.exe") + L" /d /s /c \"" + all + L"\"";
}

// 스크립트가 낳은 프로세스를 묶는다. 스크립트가 먼저 끝나도 그것이 켠 프로그램의 창을 알아본다
class Group {
public:
    explicit Group(const std::wstring& name = {}) : h_(CreateJobObjectW(nullptr, name.empty() ? nullptr : name.c_str())) {}  // 닫아도 켜진 프로그램을 끄지 않는다
    ~Group() { if (h_) CloseHandle(h_); }
    Group(const Group&) = delete; Group& operator=(const Group&) = delete;
    HANDLE get() const { return h_; }
private:
    HANDLE h_;
};
// 부르고 끝나기를 기다린다. 콘솔 창은 띄우지 않는다. 출력은 파일로 받는다(스크립트가 켠 프로그램이 출력을 물려받아도 기다림이 늘지 않는다)
inline Ran call(std::wstring cmd, const fs::path& dir, DWORD ms, HANDLE job) {
    Ran r; wchar_t tmp[MAX_PATH + 1] = L"", name[MAX_PATH + 1] = L""; if (!GetTempPathW(MAX_PATH, tmp) || !GetTempFileNameW(tmp, L"szt", 0, name)) return r;
    SECURITY_ATTRIBUTES sa{sizeof sa, nullptr, TRUE}; const HANDLE out = CreateFileW(name, GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, &sa, CREATE_ALWAYS, FILE_ATTRIBUTE_TEMPORARY, nullptr), in = CreateFileW(L"NUL", GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, &sa, OPEN_EXISTING, 0, nullptr);
    STARTUPINFOW si{}; si.cb = sizeof si; si.dwFlags = STARTF_USESTDHANDLES; si.hStdOutput = si.hStdError = out; si.hStdInput = in; PROCESS_INFORMATION pi{};
    if (out != INVALID_HANDLE_VALUE && in != INVALID_HANDLE_VALUE && job && CreateProcessW(nullptr, cmd.data(), nullptr, nullptr, TRUE, CREATE_NO_WINDOW | CREATE_SUSPENDED, nullptr, dir.c_str(), &si, &pi)) {
        const bool held = AssignProcessToJobObject(job, pi.hProcess) != FALSE; if (held) ResumeThread(pi.hThread);
        if (held && WaitForSingleObject(pi.hProcess, ms) == WAIT_OBJECT_0) { DWORD c = 2; GetExitCodeProcess(pi.hProcess, &c); r.code = c <= 1 ? static_cast<int>(c) : 2; }
        else TerminateProcess(pi.hProcess, 2);  // shortcut: 시간이 넘으면 스크립트만 끈다. 그것이 켠 프로그램은 end 가 닫는다
        CloseHandle(pi.hThread); CloseHandle(pi.hProcess);
    }
    if (out != INVALID_HANDLE_VALUE) CloseHandle(out); if (in != INVALID_HANDLE_VALUE) CloseHandle(in);
    { std::ifstream f(name, std::ios::binary); r.out.assign(std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>()); } DeleteFileW(name); return r;
}

// 준비의 출력에서 도구가 쓰는 줄: "tabs N" 이나 "tabs N msedge.exe"(브라우저로 연 탭의 수), "app calc.exe"(스토어 앱처럼 스크립트가 낳지 않은 프로세스가 창을 띄우는 것)
struct Said { std::vector<std::pair<int, std::wstring>> tabs; std::vector<std::wstring> apps; };
inline Said said(const std::string& out) {
    Said s; for (std::string l : sheet::split(out, '\n')) {
        while (!l.empty() && std::isspace(static_cast<unsigned char>(l.back()))) l.pop_back();
        if (l.rfind("app ", 0) == 0 && l.size() > 4) s.apps.push_back(files::wide(l.substr(4)));
        if (l.rfind("tabs ", 0) != 0) continue; const auto v = sheet::split(l.substr(5), ' '); if (v[0].empty() || v[0].size() > 2 || v[0].find_first_not_of("0123456789") != std::string::npos) continue; s.tabs.push_back({std::atoi(v[0].c_str()), v.size() > 1 ? pcwin::lowerW(files::wide(v[1])) : std::wstring()});
    }
    return s;
}
// 묶음 안에서 도는 브라우저. 하나로 정해지지 않으면 빈 글
inline std::wstring browserIn(HANDLE job) {
    std::vector<BYTE> b(sizeof(JOBOBJECT_BASIC_PROCESS_ID_LIST) + 1024 * sizeof(ULONG_PTR)); auto* l = reinterpret_cast<JOBOBJECT_BASIC_PROCESS_ID_LIST*>(b.data()); std::set<std::wstring> found;
    if (QueryInformationJobObject(job, JobObjectBasicProcessIdList, l, static_cast<DWORD>(b.size()), nullptr)) for (DWORD k = 0; k < l->NumberOfProcessIdsInList; ++k) if (const HANDLE p = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, static_cast<DWORD>(l->ProcessIdList[k]))) { const std::wstring x = trial::exeName(pcwin::processPath(p)); CloseHandle(p); if (trial::Users::browser(x)) found.insert(x); }
    return found.size() == 1 ? *found.begin() : std::wstring();
}

}  // namespace script
