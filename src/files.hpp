#pragma once
// 열기·찾기·파일 정리와 사용자 폴더 경계(Issue #131 §2·§4).
// 경계: 경로는 열어 본 핸들의 최종 경로(GetFinalPathNameByHandleW: `..`·8.3·연결 지점·심볼릭 링크를 푼 값)로 판정한다.
// 실행 직전에 같은 경로를 다시 열어 최종 경로가 찾을 때와 같은지 보고, 이동·이름 바꾸기·복사는 그 핸들로 한다(경로 바꿔치기 방지).
// 바로 가기(.lnk)는 따라가지 않는다(허용 확장자가 아니라 열지도 않는다). 네트워크 경로는 열어 보지도 않고 거부한다.
#include <windows.h>
#include <shellapi.h>
#include <shlobj.h>
#include <algorithm>
#include <cctype>
#include <cstring>
#include <functional>
#include <memory>
#include <string>
#include <vector>
#include "tasks.hpp"
#include "recycle.hpp"
#include "zip.hpp"
#include <set>

namespace files {

using pc::Action;
using pc::Failure;

inline std::wstring wide(const std::string& s) {
    if (s.empty()) return {};
    const int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), nullptr, 0);
    std::wstring w(static_cast<size_t>(n), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), w.data(), n);
    return w;
}
inline std::string utf8(const std::wstring& w) {
    if (w.empty()) return {};
    const int n = WideCharToMultiByte(CP_UTF8, 0, w.data(), static_cast<int>(w.size()), nullptr, 0, nullptr, nullptr);
    std::string s(static_cast<size_t>(n), '\0');
    WideCharToMultiByte(CP_UTF8, 0, w.data(), static_cast<int>(w.size()), s.data(), n, nullptr, nullptr);
    return s;
}
inline std::wstring lower(std::wstring s) { if (!s.empty()) CharLowerBuffW(s.data(), static_cast<DWORD>(s.size())); return s; }
inline std::wstring nfc(const std::wstring& s) {  // 찾기 규칙: 한글은 NFC 로 맞춘 뒤 비교한다
    if (s.empty()) return s;
    int n = NormalizeString(NormalizationC, s.c_str(), static_cast<int>(s.size()), nullptr, 0);
    if (n <= 0) return s;
    std::wstring o(static_cast<size_t>(n), L'\0');
    n = NormalizeString(NormalizationC, s.c_str(), static_cast<int>(s.size()), o.data(), n);
    if (n <= 0) return s;
    o.resize(static_cast<size_t>(n));
    return o;
}
inline std::wstring key(const std::wstring& s) { return lower(nfc(s)); }
inline std::wstring trimW(const std::wstring& s) {
    const size_t a = s.find_first_not_of(L" \t\r\n\"'"), b = s.find_last_not_of(L" \t\r\n\"'");
    return a == std::wstring::npos ? std::wstring() : s.substr(a, b - a + 1);
}
inline std::wstring baseName(const std::wstring& p) { const size_t s = p.find_last_of(L"\\/"); return s == std::wstring::npos ? p : p.substr(s + 1); }
inline std::wstring parentOf(const std::wstring& p) { const size_t s = p.find_last_of(L"\\/"); return s == std::wstring::npos ? std::wstring() : p.substr(0, s); }
inline bool sameW(const std::wstring& a, const std::wstring& b) { return lower(a) == lower(b); }

// §2 허용 확장자(파일 열기). 그 밖은 "지원 안 함"
inline std::wstring extOf(const std::wstring& name) {
    const std::wstring b = baseName(name);
    const size_t d = b.rfind(L'.');
    return d == std::wstring::npos || d == 0 ? std::wstring() : lower(b.substr(d + 1));
}
inline bool allowedExt(const std::wstring& name) {
    const std::wstring e = extOf(name);
    for (const wchar_t* k : {L"txt", L"md", L"pdf", L"docx", L"xlsx", L"pptx", L"hwp", L"hwpx", L"csv", L"png", L"jpg", L"jpeg", L"gif", L"bmp", L"webp",
                             L"mp3", L"wav", L"m4a", L"flac", L"mp4", L"mkv", L"avi", L"mov", L"zip"})
        if (e == k) return true;
    return false;
}

// Windows 에서 쓸 수 없는 이름(파일 정리 규칙). 경로 구분자가 든 이름도 여기서 거부한다
inline bool validName(const std::wstring& n) {
    if (n.empty() || n.size() > 255 || n == L"." || n == L"..") return false;
    for (wchar_t c : n) if (c < 32 || wcschr(L"<>:\"/\\|?*", c)) return false;
    if (n.back() == L' ' || n.back() == L'.') return false;
    std::wstring stem = n.substr(0, n.find(L'.'));
    while (!stem.empty() && stem.back() == L' ') stem.pop_back();
    stem = lower(stem);
    for (const wchar_t* r : {L"con", L"prn", L"aux", L"nul", L"com1", L"com2", L"com3", L"com4", L"com5", L"com6", L"com7", L"com8", L"com9",
                             L"lpt1", L"lpt2", L"lpt3", L"lpt4", L"lpt5", L"lpt6", L"lpt7", L"lpt8", L"lpt9", L"conin$", L"conout$"})
        if (stem == r) return false;
    return true;
}

// 로컬에 없는 OneDrive 파일(온라인 전용): 열기만 하고 복사·이동은 "지원 안 함"
inline bool onlineOnly(DWORD a) { return (a & (0x00400000 /*RECALL_ON_DATA_ACCESS*/ | 0x00040000 /*RECALL_ON_OPEN*/ | FILE_ATTRIBUTE_OFFLINE)) != 0; }

// normalUrl 이 못 읽은 주소의 까닭. http 인데 꼴 때문에 못 연 것을 "http 만 연다"고 하지 않는다
inline const char* badUrl(const std::string& s) { return pc::lowerAscii(s).find("http") == std::string::npos ? "http·https 주소만 열어." : "확인할 수 없는 꼴로 적힌 주소야(대괄호 숫자 주소, @, 한글 이름 같은 것)."; }
// §2 웹 주소: http·https 만. 해석한 뒤 다시 조립한 값만 쓴다(빈칸·따옴표·꺾쇠·역슬래시·사용자 정보·비ASCII 호스트는 거부). 실패면 빈 문자열
inline std::string normalUrl(std::string s) {
    const size_t a = s.find_first_not_of(" \t\r\n"), b = s.find_last_not_of(" \t\r\n");
    if (a == std::string::npos) return {};
    s = s.substr(a, b - a + 1);
    std::string low = s;
    for (char& c : low) if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
    std::string scheme;
    if (low.compare(0, 7, "http://") == 0) scheme = "http";
    else if (low.compare(0, 8, "https://") == 0) scheme = "https";
    else if (low.find("://") == std::string::npos && low.find(':') == std::string::npos && !low.empty() && std::isalnum(static_cast<unsigned char>(low[0])) && low.find('.') != std::string::npos) {
        scheme = "https"; s = "https://" + s; low = "https://" + low;  // "youtube.com" 처럼 주소만 쓴 경우
    } else return {};
    const size_t start = scheme.size() + 3;
    for (unsigned char c : s) if (c <= 0x20 || c == 0x7F || std::string("\"'<>\\`{}|^").find(static_cast<char>(c)) != std::string::npos) return {};
    const size_t end = (std::min)(s.find_first_of("/?#", start), s.size());
    std::string host = low.substr(start, end - start), port;
    if (host.find('@') != std::string::npos) return {};
    if (const size_t colon = host.find(':'); colon != std::string::npos) {
        port = host.substr(colon + 1); host.resize(colon);
        if (port.empty() || port.size() > 5 || port.find_first_not_of("0123456789") != std::string::npos || std::stoi(port) > 65535) return {};
    }
    if (host.empty() || host.find_first_not_of("abcdefghijklmnopqrstuvwxyz0123456789.-") != std::string::npos || host.front() == '-' || host.front() == '.' || host.back() == '-') return {};
    std::string rest;
    static const char* hex = "0123456789ABCDEF";
    for (size_t i = end; i < s.size(); ++i) {
        const unsigned char c = static_cast<unsigned char>(s[i]);
        const bool pct = c == '%' && i + 2 < s.size() && std::isxdigit(static_cast<unsigned char>(s[i + 1])) && std::isxdigit(static_cast<unsigned char>(s[i + 2]));
        if (c >= 0x80 || (c == '%' && !pct)) { rest += '%'; rest += hex[c >> 4]; rest += hex[c & 15]; }
        else rest += static_cast<char>(c);
    }
    return scheme + "://" + host + (port.empty() ? "" : ":" + port) + rest;
}

struct Handle {
    HANDLE h = INVALID_HANDLE_VALUE;
    Handle() = default;
    explicit Handle(HANDLE x) : h(x) {}
    Handle(const Handle&) = delete;
    Handle& operator=(const Handle&) = delete;
    Handle(Handle&& o) noexcept : h(o.h) { o.h = INVALID_HANDLE_VALUE; }
    Handle& operator=(Handle&& o) noexcept { if (this != &o) { if (ok()) CloseHandle(h); h = o.h; o.h = INVALID_HANDLE_VALUE; } return *this; }
    ~Handle() { if (ok()) CloseHandle(h); }
    bool ok() const { return h != INVALID_HANDLE_VALUE; }
};
// 폴더 돌기에 넣고 들어갈 항목인가: 숨김·시스템은 빼고, 재분석 지점은 클라우드 파일 태그(IO_REPARSE_TAG_CLOUD 계열, OneDrive)만 넣는다.
// 연결 지점·심볼릭 링크와 모르는 재분석 종류는 §4 밖으로 이어질 수 있어 뺀다. 태그는 목록 읽기 값(dwReserved0)이라 파일 내용을 읽지 않는다
inline bool walkable(DWORD attrs, DWORD tag) {
    if (attrs & (FILE_ATTRIBUTE_HIDDEN | FILE_ATTRIBUTE_SYSTEM)) return false;
    return !(attrs & FILE_ATTRIBUTE_REPARSE_POINT) || (tag & ~0x0000F000u) == 0x9000001Au;
}
// 연결 지점·심볼릭 링크는 따라간다(최종 경로로 판정하려고). 폴더도 열린다
inline Handle openPath(const std::wstring& p, DWORD access, DWORD share) {
    return Handle(CreateFileW(p.c_str(), access, share, nullptr, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS, nullptr));
}
inline std::wstring finalPath(HANDLE h) {
    std::wstring b(1024, L'\0');
    DWORD n = GetFinalPathNameByHandleW(h, b.data(), static_cast<DWORD>(b.size()), FILE_NAME_NORMALIZED | VOLUME_NAME_DOS);
    if (n >= b.size()) { b.resize(n + 1); n = GetFinalPathNameByHandleW(h, b.data(), static_cast<DWORD>(b.size()), FILE_NAME_NORMALIZED | VOLUME_NAME_DOS); }
    if (n == 0 || n >= b.size()) return {};
    b.resize(n);
    if (b.compare(0, 8, L"\\\\?\\UNC\\") == 0) return L"\\\\" + b.substr(8);  // 네트워크
    if (b.compare(0, 4, L"\\\\?\\") == 0) b = b.substr(4);
    while (b.size() > 3 && b.back() == L'\\') b.pop_back();
    return b;
}
inline bool under(const std::wstring& p, const std::wstring& root) {
    const std::wstring a = lower(p), r = lower(root);
    if (a == r) return true;
    if (a.size() <= r.size() || a.compare(0, r.size(), r) != 0) return false;
    return r.back() == L'\\' || a[r.size()] == L'\\';
}
inline bool network(const std::wstring& p) { return p.size() >= 2 && (p[0] == L'\\' || p[0] == L'/') && (p[1] == L'\\' || p[1] == L'/'); }

// 같은 이름이 있을 때의 이름: "a.pdf" → "a (2).pdf". n 이 1 이면 그대로
inline std::wstring numbered(const std::wstring& name, int n) {
    if (n <= 1) return name;
    const size_t dot = name.rfind(L'.');
    const bool ext = dot != std::wstring::npos && dot > 0;
    return (ext ? name.substr(0, dot) : name) + L" (" + std::to_wstring(n) + L")" + (ext ? name.substr(dot) : std::wstring());
}

enum class Where { Inside, Root, Outside, Denied, Hidden, Missing };
struct Spot { Where where = Where::Missing; std::wstring path; DWORD attrs = 0; FILETIME written{}; unsigned long long size = 0; size_t root = 0; };

struct Root { std::vector<std::wstring> names; std::wstring path; };  // 허용 폴더와 그 이름(바탕화면·문서 …)

inline pc::Found refuse(Where w, const char* what = "그 파일") {
    switch (w) {
        case Where::Outside: return {Failure::NoPermission, "허용 폴더(바탕화면·문서·다운로드·사진·음악·동영상·OneDrive) 밖이라 하지 않아.", {}};
        case Where::Denied: return {Failure::NoPermission, "시스템·앱 데이터 폴더라 하지 않아.", {}};
        case Where::Hidden: return {Failure::NoPermission, "숨김·시스템 파일이라 하지 않아.", {}};
        case Where::Root: return {Failure::NoPermission, "허용 폴더 자체는 옮기거나 이름을 바꾸지 않아.", {}};
        default: return {Failure::NoTarget, std::string(what) + "을 찾지 못했어.", {}};
    }
}

// 실제 열기. exe 가 비면 기본 앱(폴더는 탐색기), 있으면 그 브라우저에 `-- "주소"` 로 넘긴다
inline bool shellOpen(const std::wstring& target, const std::wstring& exe) {
    SHELLEXECUTEINFOW s{sizeof s};
    s.fMask = SEE_MASK_NOASYNC | SEE_MASK_FLAG_NO_UI;
    s.lpVerb = L"open";
    s.nShow = SW_SHOWNORMAL;
    const std::wstring args = L"-- \"" + target + L"\"";
    if (exe.empty()) s.lpFile = target.c_str();
    else { s.lpFile = exe.c_str(); s.lpParameters = args.c_str(); }
    return ShellExecuteExW(&s) != FALSE;
}
// 시크릿 창(개인 정보 보호 창)으로 열기(#175 바퀴 3). exe 는 findUrl 이 고른 아는 브라우저다
inline std::wstring secretArgs(const std::wstring& exe, const std::wstring& url) {
    const std::wstring name = lower(exe.substr(exe.find_last_of(L"\\/") + 1));
    return name == L"firefox.exe" ? L"-private-window \"" + url + L"\"" : (name == L"msedge.exe" ? L"--inprivate" : L"--incognito") + std::wstring(L" -- \"") + url + L"\"";
}
inline bool secretOpen(const std::wstring& url, const std::wstring& exe) {
    const std::wstring args = secretArgs(exe, url); SHELLEXECUTEINFOW s{sizeof s};
    s.fMask = SEE_MASK_NOASYNC | SEE_MASK_FLAG_NO_UI; s.lpVerb = L"open"; s.nShow = SW_SHOWNORMAL; s.lpFile = exe.c_str(); s.lpParameters = args.c_str();
    return ShellExecuteExW(&s) != FALSE;
}
inline std::wstring usualBrowser() {  // 기본 브라우저가 아는 넷 가운데 하나면 그 실행 파일 이름
    wchar_t b[256]; DWORD n = sizeof b;
    if (RegGetValueW(HKEY_CURRENT_USER, L"SOFTWARE\\Microsoft\\Windows\\Shell\\Associations\\UrlAssociations\\https\\UserChoice", L"ProgId", RRF_RT_REG_SZ, nullptr, b, &n) != ERROR_SUCCESS) return {};
    const std::wstring id = lower(b);
    for (const auto& x : {std::pair<const wchar_t*, const wchar_t*>{L"chromehtml", L"chrome.exe"}, {L"msedgehtm", L"msedge.exe"}, {L"firefoxurl", L"firefox.exe"}, {L"whale", L"whale.exe"}}) if (id.rfind(x.first, 0) == 0) return x.second;
    return {};
}
// 설치된 브라우저(App Paths 등록). 없으면 빈 값
inline std::wstring installedBrowser(const std::wstring& exeName) {
    for (HKEY hive : {HKEY_CURRENT_USER, HKEY_LOCAL_MACHINE}) {
        wchar_t b[MAX_PATH * 2]; DWORD n = sizeof b;
        const std::wstring k = L"SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\App Paths\\" + exeName;
        if (RegGetValueW(hive, k.c_str(), nullptr, RRF_RT_REG_SZ, nullptr, b, &n) == ERROR_SUCCESS && GetFileAttributesW(b) != INVALID_FILE_ATTRIBUTES) return b;
    }
    return {};
}

constexpr size_t kMaxFound = 10;  // 찾기 규칙: 최근 수정순 최대 10개
constexpr const char* kShowOnly = "show";  // 결과가 하나인 찾기의 대상 표시: 실행하면 열지 않고 경로만 알린다

struct FileExecutor : pc::Executor {
    FileExecutor(std::shared_ptr<pc::Executor> b, std::vector<Root> roots, std::vector<std::wstring> deny) : base(b ? std::move(b) : std::make_shared<pc::Executor>()) {
        for (Root& r : roots) {  // 옮겨진 알려진 폴더도 실제 위치로 쓴다. 없는 폴더는 뺀다
            Handle h = openPath(r.path, FILE_READ_ATTRIBUTES, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE);
            if (!h.ok()) continue;
            r.path = finalPath(h.h);
            if (!r.path.empty() && !network(r.path)) roots_.push_back(r);
        }
        for (const std::wstring& d : deny) {
            Handle h = openPath(d, FILE_READ_ATTRIBUTES, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE);
            deny_.push_back(h.ok() ? finalPath(h.h) : d);
        }
    }
    std::shared_ptr<pc::Executor> base;
    std::function<bool(const std::wstring& target, const std::wstring& exe)> open = shellOpen;
    std::function<bool(const std::wstring& url, const std::wstring& exe)> openSecret = secretOpen;
    std::function<std::wstring()> usual = usualBrowser;
    std::function<std::wstring(const std::wstring& exeName)> browser = installedBrowser;
    std::function<Binned(const std::wstring& path)> recycle = recycleBin;
    std::function<DWORD(const std::wstring& path, DWORD attrs)> attrsOf = [](const std::wstring&, DWORD a) { return a; };  // 시험용: 온라인 전용 흉내
    size_t walkLimit = 50000;

    static bool mine(Action a) {
        return a == Action::OpenFile || a == Action::OpenFolder || a == Action::OpenUrl || a == Action::FindFile || a == Action::FindRecent || a == Action::FileCopy ||
               a == Action::FileMove || a == Action::FileRename || a == Action::FileMkdir || a == Action::FileNew || a == Action::FileWrite || a == Action::FileAppend || a == Action::FileZip || a == Action::FileUnzip || a == Action::FileTrash || a == Action::FileCount;
    }
    bool supports(Action a) const override { return mine(a) || base->supports(a); }
    const std::vector<Root>& roots() const { return roots_; }

    // 있는 대상의 최종 경로와 경계 판정
    Spot spot(const std::wstring& p) const {
        Spot s;
        if (p.empty() || network(p)) { s.where = p.empty() ? Where::Missing : Where::Outside; return s; }
        Handle h = openPath(p, FILE_READ_ATTRIBUTES, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE);
        if (!h.ok()) return s;
        BY_HANDLE_FILE_INFORMATION info{};
        if (!GetFileInformationByHandle(h.h, &info)) return s;
        s.path = finalPath(h.h);
        s.attrs = attrsOf(s.path, info.dwFileAttributes);
        s.written = info.ftLastWriteTime;
        s.size = (static_cast<unsigned long long>(info.nFileSizeHigh) << 32) | info.nFileSizeLow;
        s.where = judge(s.path, &s.root);
        return s;
    }
    Where judge(const std::wstring& p, size_t* rootAt = nullptr) const {
        if (p.empty() || network(p)) return Where::Outside;
        for (const std::wstring& d : deny_) if (under(p, d)) return Where::Denied;
        size_t best = roots_.size();
        for (size_t i = 0; i < roots_.size(); ++i) if (under(p, roots_[i].path) && (best == roots_.size() || roots_[i].path.size() > roots_[best].path.size())) best = i;
        if (best == roots_.size()) return Where::Outside;
        if (rootAt) *rootAt = best;
        const std::wstring& r = roots_[best].path;
        if (sameW(p, r)) return Where::Root;
        for (size_t i = r.size() + 1; i <= p.size(); ++i) {  // 뿌리 아래의 모든 단계가 숨김·시스템이 아니어야 한다
            if (i < p.size() && p[i] != L'\\') continue;
            const DWORD a = GetFileAttributesW(p.substr(0, i).c_str());
            if (a != INVALID_FILE_ATTRIBUTES && (a & (FILE_ATTRIBUTE_HIDDEN | FILE_ATTRIBUTE_SYSTEM))) return Where::Hidden;
        }
        return Where::Inside;
    }

    // 사용자 글을 경로 후보로: 절대 경로, "문서\a.txt"처럼 허용 폴더 이름으로 시작하는 경로, 허용 폴더 이름 자체, 아니면 이름으로 찾기(정확히 같은 이름)
    // 그런 것이 없으면 폴더를 말로 가리킨 이름으로 본다: "문서 폴더의 a.txt" → 문서 안(하위 폴더 포함)의 a.txt, "문서 폴더" → 문서
    // sure 를 주면 파일은 꼭 같지 않은 이름으로도 찾는다(loose). 그렇게 찾은 것이 말한 그 파일인지 모르면 false 를 적는다
    std::vector<std::wstring> paths(const std::wstring& raw, bool dirs, bool files, bool* sure = nullptr) const {
        std::vector<std::wstring> out = named(raw, dirs, files);
        const size_t sep = raw.find_last_of(L"\\/"); const bool part = sep != std::wstring::npos && raw.find(L':') == std::wstring::npos && !network(trimW(raw)) && (out.empty() || (files && GetFileAttributesW(out[0].c_str()) == INVALID_FILE_ATTRIBUTES));  // "여행\a.txt": 그 자리에 없으면 그 폴더 안에서 이름으로 찾는다
        if (!out.empty() && !part) return out;
        const auto [folder, name] = part ? std::pair<std::wstring, std::wstring>{trimW(raw.substr(0, sep)), trimW(raw.substr(sep + 1))} : inFolder(raw);
        out.clear();
        if (folder.empty()) return files && sure ? loose(raw, {}, *sure) : out;
        const std::vector<std::wstring> bases = paths(folder, true, false);  // 앞말도 "문서 폴더의 여행"일 수 있다. 부를 때마다 글이 짧아진다
        if (name.empty()) return dirs ? bases : out;
        walk([&](const std::wstring& p, const WIN32_FIND_DATAW& d) {
            if (((d.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) ? dirs : files) && key(d.cFileName) == key(name) && within(p, bases)) out.push_back(p);
        });
        return out.empty() && files && sure && !bases.empty() ? loose(name, bases, *sure) : out;
    }
    // 파일의 종류를 부르는 말
    static const std::vector<const wchar_t*>* kindOf(const std::wstring& w) {
        struct Kind { std::vector<const wchar_t*> names, exts; };
        static const std::vector<Kind> kinds = {
            {{L"파일"}, {}}, {{L"그림", L"이미지", L"사진", L"캡처", L"캡쳐", L"스크린샷"}, {L"png", L"jpg", L"jpeg", L"gif", L"bmp", L"webp"}}, {{L"영상", L"동영상", L"비디오"}, {L"mp4", L"mkv", L"avi", L"mov"}},
            {{L"노래", L"음악", L"음원", L"녹음"}, {L"mp3", L"wav", L"m4a", L"flac"}}, {{L"엑셀", L"표"}, {L"xlsx", L"csv"}}, {{L"워드"}, {L"docx"}}, {{L"피피티", L"ppt", L"파워포인트"}, {L"pptx"}}, {{L"한글"}, {L"hwp", L"hwpx"}},
            {{L"pdf", L"피디에프"}, {L"pdf"}}, {{L"메모", L"텍스트"}, {L"txt", L"md"}}, {{L"문서"}, {L"txt", L"md", L"pdf", L"docx", L"xlsx", L"pptx", L"hwp", L"hwpx"}}, {{L"압축", L"zip"}, {L"zip"}}};
        for (const Kind& k : kinds) for (const wchar_t* n : k.names) if (w == n) return &k.exts;
        return nullptr;
    }
    // 꼭 같은 이름이 없을 때: 확장자를 빼고 부른 이름, 끝에 종류를 붙인 이름("화분 사진"), 앞에 때나 "적어 둔"을 붙인 이름. 찾는 차례는 앞의 것부터고, 나온 것이 둘 이상이면 부른 쪽이 고르게 한다
    // 앞의 모르는 말을 떼거나 낱말만 모두 든 이름으로 찾았으면 그 파일인지 모른다(sure = false: 하나여도 묻는다)
    std::vector<std::wstring> loose(const std::wstring& raw, const std::vector<std::wstring>& bases, bool& sure) const {
        static const std::set<std::wstring> lead = [] { std::set<std::wstring> s; for (const std::string& k : pc::leadWords()) s.insert(wide(k)); return s; }();
        const auto bare = [](const std::wstring& s) { std::wstring o; for (const wchar_t c : key(s)) if (c != L' ' && c != L'_' && c != L'-') o += c; return o; };
        const auto join = [](const std::vector<std::wstring>& v, size_t a, size_t b) { std::wstring s; for (size_t i = a; i < b; ++i) s += v[i]; return s; };
        std::vector<std::wstring> w; { std::wstring x; for (const wchar_t c : key(trimW(raw)) + L" ") if (c == L' ') { if (!x.empty()) w.push_back(x); x.clear(); } else x += c; }
        if (w.empty() || w.size() > 12 || raw.find_first_of(L"\\/:") != std::wstring::npos) return {};
        struct One { std::wstring path, stem, whole, ext; }; std::vector<One> all;
        walk([&](const std::wstring& p, const WIN32_FIND_DATAW& d) {
            if ((d.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) || (!bases.empty() && !within(p, bases))) return;
            const std::wstring n = d.cFileName, e = extOf(n); all.push_back({p, bare(e.empty() ? n : n.substr(0, n.size() - e.size() - 1)), bare(n), e});
        });
        std::vector<std::wstring> out; size_t end = w.size(); std::vector<const std::vector<const wchar_t*>*> kinds;
        const auto fits = [&](const One& o) { return std::all_of(kinds.begin(), kinds.end(), [&](const auto* k) { return k->empty() || std::any_of(k->begin(), k->end(), [&](const wchar_t* e) { return o.ext == e; }); }); };
        for (;; --end) {
            for (size_t i = 0; i < end; ++i) {
                const std::wstring n = bare(join(w, i, end)); if (n.size() < 2 && i) break;
                if (i && !lead.count(w[i - 1]) && (w[i - 1].back() == L'의' || w[i - 1].back() == L'에' || w[i - 1].back() == L'서')) break;  // 모르는 곳을 말했다("docs의 b.txt"). 다른 곳의 것을 대신 찾지 않는다
                for (const One& o : all) if (fits(o) && (o.stem == n || o.whole == n)) out.push_back(o.path);
                if (!out.empty()) { sure = std::all_of(w.begin(), w.begin() + static_cast<std::ptrdiff_t>(i), [&](const std::wstring& x) { return lead.count(x) > 0; }); return out; }
            }
            const auto* k = end > 1 ? kindOf(w[end - 1]) : nullptr; if (!k) break;
            kinds.push_back(k);
        }
        std::vector<std::wstring> must; for (size_t i = 0; i < end; ++i) if (!lead.count(w[i])) must.push_back(bare(w[i]));
        if (must.empty() || join(must, 0, must.size()).size() < 2) return {};
        for (const One& o : all) if (fits(o) && std::all_of(must.begin(), must.end(), [&](const std::wstring& x) { return o.stem.find(x) != std::wstring::npos; })) out.push_back(o.path);
        sure = out.empty(); return out;
    }
    static bool within(const std::wstring& p, const std::vector<std::wstring>& bases) { return std::any_of(bases.begin(), bases.end(), [&](const std::wstring& b) { return under(p, b); }); }
    // 말을 폴더와 그 안의 이름으로 나눈다. "폴더"라는 말이 없으면 허용 폴더의 이름 뒤에서만 나눈다("docs의 b.txt"는 나누지 않는다). 나눌 수 없으면 둘 다 빈 글
    std::pair<std::wstring, std::wstring> inFolder(const std::wstring& raw) const {
        const std::wstring w = trimW(raw), word = L"폴더";
        if (w.find_first_of(L"\\/:") != std::wstring::npos) return {};
        const auto rest = [](std::wstring s, bool must) -> std::wstring {  // 이음말을 뗀 뒤의 이름
            s = trimW(s);
            for (const wchar_t* v : {L"온 ", L"받은 ", L"받아 둔 ", L"받아둔 ", L"둔 ", L"저장한 ", L"저장된 ", L"저장해 둔 ", L"넣은 ", L"넣어 둔 ", L"만든 ", L"만들어 둔 ", L"들어 있는 ", L"들어온 "}) for (const wchar_t* j : {L"에 ", L"안에 ", L"로 "}) if (const std::wstring k = std::wstring(j) + v; s.rfind(k, 0) == 0) return trimW(s.substr(k.size()));  // "다운로드에 온 a.zip"
            for (const wchar_t* j : {L"안에 있는 ", L"속에 있는 ", L"에 있는 ", L"안에서 ", L"안에 ", L"속에 ", L"에서 ", L"안의 ", L"속의 ", L"의 ", L"에 ", L"안 "}) if (s.rfind(j, 0) == 0) return trimW(s.substr(wcslen(j)));
            return must ? std::wstring() : s;
        };
        if (const size_t p = w.rfind(word); p != std::wstring::npos && p > 0) {  // 마지막 "폴더"에서 나눈다: "홈 폴더의 docs 폴더에 있는 b.txt"
            const std::wstring left = trimW(w.substr(0, p)), tail = w.substr(p + word.size());
            if (tail.empty()) return {left, {}};
            if (const std::wstring name = rest(tail, tail[0] != L' '); !name.empty()) return {left, name};
        }
        for (const wchar_t* in : {L" 안에 있는 ", L" 안에 ", L" 안의 ", L" 속에 있는 ", L" 속에 ", L" 밑에 있는 ", L" 밑에 "})  // "여행 안에 2026"
            if (const size_t p = w.rfind(in); p != std::wstring::npos && p > 0) return {trimW(w.substr(0, p)), trimW(w.substr(p + wcslen(in)))};
        for (const Root& r : roots_)
            for (const std::wstring& n : r.names)
                if (w.size() > n.size() && key(w.substr(0, n.size())) == key(n)) if (const std::wstring name = rest(w.substr(n.size()), w[n.size()] != L' '); !name.empty()) return {n, name};
        return {};
    }
    std::vector<std::wstring> named(const std::wstring& raw, bool dirs, bool files) const {
        const std::wstring w = trimW(raw);
        if (w.empty()) return {};
        if (network(w) || (w.size() >= 2 && w[1] == L':')) return {w};
        const size_t sep = w.find_first_of(L"\\/");
        const std::wstring head = key(trimW(w.substr(0, sep)));
        for (const Root& r : roots_)
            for (const std::wstring& n : r.names)
                if (key(n) == head) return {sep == std::wstring::npos ? r.path : r.path + L"\\" + w.substr(sep + 1)};
        if (sep != std::wstring::npos) return {};
        std::vector<std::wstring> out;
        walk([&](const std::wstring& p, const WIN32_FIND_DATAW& d) {
            const bool dir = (d.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
            if ((dir ? dirs : files) && key(d.cFileName) == key(w)) out.push_back(p);
        });
        return out;
    }
    // 허용 폴더 안을 돈다. 숨김·시스템 항목과, 클라우드 파일이 아닌 재분석 지점(연결 지점·링크 등)은 넣지도 들어가지도 않는다
    void walk(const std::function<void(const std::wstring&, const WIN32_FIND_DATAW&)>& f) const {
        size_t seen = 0;
        for (const Root& r : roots_) {
            std::vector<std::pair<std::wstring, int>> todo{{r.path, 0}};
            while (!todo.empty() && seen < walkLimit) {
                const auto [dir, depth] = todo.back(); todo.pop_back();
                WIN32_FIND_DATAW d;
                HANDLE h = FindFirstFileExW((dir + L"\\*").c_str(), FindExInfoBasic, &d, FindExSearchNameMatch, nullptr, FIND_FIRST_EX_LARGE_FETCH);
                if (h == INVALID_HANDLE_VALUE) continue;
                do {
                    if (!wcscmp(d.cFileName, L".") || !wcscmp(d.cFileName, L"..")) continue;
                    if (!walkable(d.dwFileAttributes, d.dwReserved0)) continue;
                    if (++seen > walkLimit) break;
                    const std::wstring p = dir + L"\\" + d.cFileName;
                    f(p, d);
                    if ((d.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) && depth < 16) todo.push_back({p, depth + 1});
                } while (FindNextFileW(h, &d));
                FindClose(h);
            }
        }
    }
    std::wstring shown(const Spot& s) const {  // "a.txt · 문서\폴더" (허용 폴더 이름으로 줄인 위치)
        const Root& r = roots_[s.root];
        std::wstring where = r.names.empty() ? r.path : r.names[0];
        const std::wstring dir = parentOf(s.path);
        if (dir.size() > r.path.size()) where += dir.substr(r.path.size());
        return baseName(s.path) + L" · " + where;
    }
    static pc::Target target(const std::wstring& label, const std::wstring& path, const std::wstring& to = {}, bool overwrite = false) {
        pc::Target t{utf8(label), utf8(path), "", 0, 0};
        t.to = utf8(to); t.overwrite = overwrite;
        return t;
    }

    pc::Found find(Action a, const std::string& words) override {
        if (!mine(a)) return base->find(a, words);
        const std::wstring w = wide(words);
        switch (a) {
            case Action::OpenUrl: return findUrl(w);
            case Action::FindFile: case Action::FindRecent: return findList(a == Action::FindRecent ? std::wstring() : trimW(w));
            case Action::OpenFile: case Action::OpenFolder: return findOpen(a == Action::OpenFolder, w);
            case Action::FileCount: return findOpen(true, w);
            case Action::FileMkdir: case Action::FileNew: return findMkdir(w, a == Action::FileNew);
            case Action::FileWrite: return findWrite(words);
            case Action::FileAppend: return findAppend(words);
            case Action::FileZip: case Action::FileUnzip: return findZip(w, a == Action::FileUnzip);
            case Action::FileTrash: return findTrash(w);
            default: return findMove(a, w);
        }
    }

    pc::Found findUrl(const std::wstring& w) const {
        std::wstring exe, label, url = w, plain; bool secret = false;
        if (const size_t gt = w.find(L'>'); gt != std::wstring::npos) {
            std::wstring who = key(trimW(w.substr(0, gt)));
            url = w.substr(gt + 1);
            if (const std::wstring mark = L"시크릿"; who.size() >= mark.size() && who.compare(who.size() - mark.size(), mark.size(), mark) == 0) {  // "크롬 시크릿 > 주소", "시크릿 > 주소"(#175 바퀴 3). 앱만 적는다
                secret = true; who = trimW(who.substr(0, who.size() - mark.size()));
                if (who.empty() && (plain = usual()).empty()) return {Failure::Unsupported, "기본 브라우저의 시크릿 창을 여는 방법을 몰라. 크롬, 엣지, 파이어폭스, 웨일 가운데 하나를 같이 말해 줘.", {}};
            }
            if (!secret && pc::anyBrowser(pc::squash(utf8(who)))) return findUrl(url);
            const wchar_t* file = plain.empty() ? nullptr : plain.c_str();
            for (const auto& b : {std::pair<const wchar_t*, const wchar_t*>{L"크롬|chrome|구글크롬", L"chrome.exe"}, {L"엣지|edge|msedge|마이크로소프트엣지", L"msedge.exe"},
                                  {L"파이어폭스|firefox", L"firefox.exe"}, {L"웨일|whale|네이버웨일", L"whale.exe"}}) {
                std::wstring names = std::wstring(L"|") + b.first + L"|", w2 = who;
                w2.erase(std::remove(w2.begin(), w2.end(), L' '), w2.end());
                if (names.find(L"|" + w2 + L"|") != std::wstring::npos) file = b.second;
            }
            if (!file) return {Failure::Unsupported, "크롬·엣지·파이어폭스·웨일만 골라 열 수 있어.", {}};
            exe = browser(file);
            if (exe.empty()) return {Failure::NoTarget, "그 브라우저가 이 PC에 없어.", {}};
            label = L" · " + trimW(w.substr(0, gt));
        }
        const std::string u = normalUrl(utf8(trimW(url)));
        if (u.empty()) return {Failure::Unsupported, badUrl(utf8(url)), {}};
        pc::Target t{u + utf8(label), u, utf8(exe), 0, 0}; if (secret) t.to = "secret";
        return {Failure::None, "", {t}};
    }

    pc::Found findList(const std::wstring& name) const {
        struct Hit { std::wstring path; FILETIME t; };
        std::vector<Hit> hits;
        const std::wstring k = key(name);
        walk([&](const std::wstring& p, const WIN32_FIND_DATAW& d) {
            if (d.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) return;
            if (k.empty() || key(d.cFileName).find(k) != std::wstring::npos) hits.push_back({p, d.ftLastWriteTime});  // 이름 부분 일치, 대소문자 무시. 내용은 찾지 않는다
        });
        if (const auto [folder, part] = inFolder(name); hits.empty() && !part.empty()) {  // "문서 폴더에 있는 보고서"
            const std::vector<std::wstring> bases = paths(folder, true, false); const std::wstring in = key(part);
            walk([&](const std::wstring& p, const WIN32_FIND_DATAW& d) { if (!(d.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) && key(d.cFileName).find(in) != std::wstring::npos && within(p, bases)) hits.push_back({p, d.ftLastWriteTime}); });
        }
        if (hits.empty() && !k.empty()) { bool sure = true; for (const std::wstring& p : paths(name, false, true, &sure)) hits.push_back({p, spot(p).written}); }
        if (hits.empty()) return {Failure::NoTarget, k.empty() ? "허용 폴더에 파일이 없어." : "그 이름의 파일을 찾지 못했어.", {}};
        std::sort(hits.begin(), hits.end(), [](const Hit& x, const Hit& y) { return CompareFileTime(&x.t, &y.t) > 0; });
        pc::Found f;
        for (const Hit& h : hits) {
            if (f.items.size() == kMaxFound) break;
            const Spot s = spot(h.path);
            if (s.where == Where::Inside) f.items.push_back(target(shown(s), s.path));
        }
        if (f.items.empty()) return {Failure::NoTarget, "그 이름의 파일을 찾지 못했어.", {}};
        if (hits.size() > kMaxFound) f.why = "더 있어(" + std::to_string(hits.size() - kMaxFound) + "개)";
        if (f.items.size() == 1 && hits.size() == 1) f.items[0].to = kShowOnly;  // 하나면 열지 않고 경로만 보인다(#131 ③ 해석 (나), issuecomment-7703270084)
        return f;
    }

    static std::wstring inside(std::wstring w) { for (size_t p; (p = w.find(L'>')) != std::wstring::npos;) w = trimW(w.substr(0, p)) + L" 안에 " + trimW(w.substr(p + 1)); return w; }  // "여행 > 2026"
    pc::Found findOpen(bool folder, std::wstring w) const {
        w = inside(w);
        pc::Found f; bool sure = true;
        Where worst = Where::Missing;
        bool wrongExt = false;
        for (const std::wstring& p : paths(w, folder, !folder, &sure)) {
            const Spot s = spot(p);
            if (s.where != Where::Inside && !(folder && s.where == Where::Root)) { if (s.where != Where::Missing) worst = s.where; continue; }
            if (((s.attrs & FILE_ATTRIBUTE_DIRECTORY) != 0) != folder) continue;
            if (!folder && !allowedExt(s.path)) { wrongExt = true; continue; }
            f.items.push_back(target(s.where == Where::Root ? roots_[s.root].names[0] : shown(s), s.path)); f.items.back().unsure = !sure;
        }
        if (!f.items.empty()) return few(f);
        if (worst != Where::Missing) return refuse(worst);
        if (wrongExt) return {Failure::Unsupported, "이 종류의 파일은 열지 않아(허용 확장자 밖).", {}};
        return refuse(Where::Missing, folder ? "그 폴더" : "그 파일");
    }

    // 휴지통으로 버리기(#175, 늘 승인). 파일과 빈 폴더만이다. 든 것이 있는 폴더는 무엇이 함께 가는지 승인 칸에 다 보일 수 없다
    static bool emptyDir(const std::wstring& p) {
        WIN32_FIND_DATAW d; HANDLE h = FindFirstFileW((p + L"\\*").c_str(), &d); if (h == INVALID_HANDLE_VALUE) return false;
        bool none = true; do none = !wcscmp(d.cFileName, L".") || !wcscmp(d.cFileName, L".."); while (none && FindNextFileW(h, &d));
        FindClose(h); return none;
    }
    pc::Done unfitForBin(const Spot& s) const {
        if (onlineOnly(s.attrs)) return {Failure::Unsupported, "온라인 전용 파일이라 휴지통에 넣지 않아."};
        if ((s.attrs & FILE_ATTRIBUTE_DIRECTORY) && !emptyDir(s.path)) return {Failure::Unsupported, "안에 든 것이 있는 폴더는 버리지 않아. 파일과 빈 폴더만 버릴 수 있어."};
        return {};
    }
    pc::Found findTrash(const std::wstring& w) const {
        pc::Found f; bool sure = true; Where worst = Where::Missing; pc::Done no;
        for (const std::wstring& p : paths(inside(w), true, true, &sure)) {
            const Spot s = spot(p);
            if (s.where != Where::Inside) { if (s.where != Where::Missing) worst = s.where; continue; }
            if (const pc::Done d = unfitForBin(s); d.fail != Failure::None) { no = d; continue; }
            f.items.push_back(target(shown(s) + ((s.attrs & FILE_ATTRIBUTE_DIRECTORY) ? L" (빈 폴더)" : L""), s.path)); f.items.back().unsure = !sure;
        }
        if (!f.items.empty()) return few(f);
        if (no.fail != Failure::None) return {no.fail, no.detail, {}};
        return refuse(worst);
    }
    pc::Done trash(const std::wstring& p) {
        const Spot s = spot(p);
        if (!sameW(s.path, p) || s.where != Where::Inside) return changed(s);
        if (const pc::Done d = unfitForBin(s); d.fail != Failure::None) return d;
        const Binned b = recycle(p);
        if (b == Binned::Refused) return {Failure::Unsupported, "휴지통에 넣을 수 없는 자리나 크기라 그대로 뒀어."};
        if (GetFileAttributesW(p.c_str()) != INVALID_FILE_ATTRIBUTES) return {Failure::ExecFailed, "휴지통으로 보내지 못했어. 다른 앱이 쓰는 중일 수 있어."};
        if (b != Binned::Yes) return {Failure::VerifyFailed, "휴지통에 들어간 것을 확인하지 못했어. 휴지통을 열어 봐 줘."};
        return {Failure::None, "휴지통으로 보냈어: " + utf8(p) + "\n휴지통에서 되돌릴 수 있어."};
    }

    // 새 폴더와 새 텍스트 파일(#131 결정 7734443826 §6): "넣을 폴더 > 이름". 파일은 빈 .txt 만이고, 확장자가 없으면 붙인다
    pc::Found findMkdir(const std::wstring& w, bool file = false) const {
        const size_t gt = w.find(L'>');
        if (gt == std::wstring::npos) return {Failure::NoTarget, std::string("어느 폴더 안에 만들지 같이 알려 줘. 예: 문서 > ") + (file ? "메모" : "새 폴더"), {}};
        std::wstring name = trimW(w.substr(gt + 1));
        if (file && validName(name)) {
            const size_t dot = name.rfind(L'.');
            if (dot == std::wstring::npos) name += L".txt";
            else if (dot == 0 || lower(name.substr(dot)) != L".txt") return {Failure::Unsupported, "빈 텍스트 파일(.txt)만 만들 수 있어.", {}};
        }
        if (!validName(name)) return {Failure::Unsupported, "Windows에서 쓸 수 없는 이름이야.", {}};
        pc::Found f;
        Where worst = Where::Missing;
        for (const std::wstring& p : paths(w.substr(0, gt), true, false)) {
            const Spot s = spot(p);
            if (s.where != Where::Inside && s.where != Where::Root) { if (s.where != Where::Missing) worst = s.where; continue; }
            if (!(s.attrs & FILE_ATTRIBUTE_DIRECTORY)) continue;
            const std::wstring to = s.path + L"\\" + name;
            if (GetFileAttributesW(to.c_str()) != INVALID_FILE_ATTRIBUTES) return {Failure::Unsupported, "같은 이름이 이미 있어.", {}};
            f.items.push_back(target(name + L" · " + (s.where == Where::Root ? roots_[s.root].names[0] : shown(s)), s.path, to));
        }
        if (f.items.empty()) return worst != Where::Missing ? refuse(worst) : refuse(Where::Missing, "그 폴더");
        return f;
    }

    // 복사·이동: "원본 > 대상 폴더", 이름 바꾸기: "원본 > 새 이름"
    pc::Found findMove(Action a, const std::wstring& w) const {
        const size_t gt = w.find(L'>');
        if (gt == std::wstring::npos) return {Failure::NoTarget, a == Action::FileRename ? "새 이름을 같이 알려 줘. 예: a.txt > b.txt" : "어디로 옮길지 같이 알려 줘. 예: a.txt > 문서", {}};
        const std::wstring from = w.substr(0, gt), to = trimW(w.substr(gt + 1));
        if (a == Action::FileRename && !validName(to)) return {Failure::Unsupported, "Windows에서 쓸 수 없는 이름이야.", {}};
        pc::Found f; bool sure = true;
        Where worst = Where::Missing;
        std::string why;
        for (const std::wstring& p : paths(from, a != Action::FileCopy, true, &sure)) {
            const Spot s = spot(p);
            if (s.where != Where::Inside) { if (s.where != Where::Missing) worst = s.where; continue; }
            const bool dir = (s.attrs & FILE_ATTRIBUTE_DIRECTORY) != 0;
            if (a == Action::FileCopy && dir) { why = "폴더 복사는 아직 못 해."; continue; }
            if (a != Action::FileRename && onlineOnly(s.attrs)) { why = "온라인 전용 파일이라 복사·이동하지 않아. 열기만 할 수 있어."; continue; }
            std::vector<std::wstring> dests;
            if (a == Action::FileRename) dests.push_back(parentOf(s.path));
            else dests = paths(to, true, false);
            for (const std::wstring& dp : dests) {
                const Spot d = spot(dp);
                if (d.where != Where::Inside && d.where != Where::Root) { if (d.where != Where::Missing) worst = d.where; continue; }
                if (!(d.attrs & FILE_ATTRIBUTE_DIRECTORY)) continue;
                if (dir && under(d.path, s.path)) { why = "폴더를 그 안으로 옮길 수 없어."; continue; }
                const std::wstring name = to + (a == Action::FileRename && !dir && pc::nameExt(utf8(to)).empty() && !extOf(s.path).empty() ? s.path.substr(s.path.rfind(L'.')) : std::wstring());  // 새 이름에 확장자를 말하지 않았으면 전의 것을 그대로 둔다
                const std::wstring dest = d.path + L"\\" + (a == Action::FileRename ? name : baseName(s.path));
                if (sameW(dest, s.path)) { why = "이미 그 자리에 있어."; continue; }
                bool overwrite = false;
                const DWORD da = GetFileAttributesW(dest.c_str());
                if (da != INVALID_FILE_ATTRIBUTES) {
                    if ((da & FILE_ATTRIBUTE_DIRECTORY) || dir) { why = "같은 이름 폴더가 있어 합치지 않아."; continue; }
                    const Spot e = spot(dest);
                    if (e.where != Where::Inside) { worst = e.where == Where::Missing ? Where::Denied : e.where; continue; }
                    overwrite = true;  // 같은 이름 파일: 덮어쓰기 승인을 받는다
                }
                const std::wstring place = d.where == Where::Root ? roots_[d.root].names[0] : shown(d);
                f.items.push_back(target(shown(s) + L" → " + (a == Action::FileRename ? name : place) + (overwrite ? L" (같은 이름 파일 덮어쓰기)" : L""), s.path, dest, overwrite)); f.items.back().unsure = !sure;
            }
        }
        if (!f.items.empty()) return few(f);
        if (worst != Where::Missing) return refuse(worst);
        if (!why.empty()) return {Failure::Unsupported, why, {}};
        return refuse(Where::Missing);
    }
    // 비슷한 이름이 승인 칸에 다 보이지 않을 만큼 많으면 고르게 하지 않고 이름을 더 묻는다
    static pc::Found few(const pc::Found& f) { return f.items.size() > pc::kMaxChoices && f.items[0].unsure ? pc::Found{Failure::NoTarget, "비슷한 이름이 " + std::to_string(f.items.size()) + "개야. 이름을 더 말해 줘.", {}} : f; }

    // 글 저장: "폴더 > 파일 이름 > 적을 글"(#175). 폴더를 말하지 않았으면 문서 폴더, 이름은 "메모". 같은 이름이 있으면 번호를 붙인다. 적을 글은 Target::title 에 둔다
    pc::Found findWrite(const std::string& words) const {
        const pc::Written w = pc::writtenOf(Action::FileWrite, words);
        if (w.text.empty()) return {Failure::NoTarget, "적을 글이 없어.", {}};
        std::wstring name = w.name.empty() ? L"메모" : wide(w.name); const std::string ext = pc::nameExt(utf8(name));
        if (ext.empty()) name += L".txt"; else if (ext != "txt" && ext != "md") return {Failure::Unsupported, "글은 .txt나 .md 파일로만 저장할 수 있어.", {}};
        if (!validName(name)) return {Failure::Unsupported, "Windows에서 쓸 수 없는 이름이야.", {}};
        pc::Found f; Where worst = Where::Missing;
        for (const std::wstring& p : paths(w.folder.empty() ? L"문서" : wide(w.folder), true, false)) {
            const Spot s = spot(p);
            if (s.where != Where::Inside && s.where != Where::Root) { if (s.where != Where::Missing) worst = s.where; continue; }
            if (!(s.attrs & FILE_ATTRIBUTE_DIRECTORY)) continue;
            for (int n = 1; n < 100; ++n) if (const std::wstring to = s.path + L"\\" + numbered(name, n); GetFileAttributesW(to.c_str()) == INVALID_FILE_ATTRIBUTES) {
                pc::Target t = target(numbered(name, n) + L" · " + (s.where == Where::Root ? roots_[s.root].names[0] : shown(s)), s.path, to); t.title = w.text; f.items.push_back(t); break;
            }
        }
        if (f.items.empty()) return worst != Where::Missing ? refuse(worst) : refuse(Where::Missing, "그 폴더");
        f.why = pc::shownBody("적을 글", w.text); return f;
    }

    // 메모에 더하기: "파일 > 더할 글"(#175). 물을 때와 실행할 때의 크기와 고친 시각이 같은지 Target::to 로 본다. 더할 글은 Target::title 에 둔다
    static constexpr DWORD kMaxMemoBytes = 1 << 20;
    pc::Found findAppend(const std::string& words) const {
        const pc::Written w = pc::writtenOf(Action::FileAppend, words);
        if (w.name.empty() || w.text.empty()) return {Failure::NoTarget, w.name.empty() ? "어느 파일에 더할지 같이 알려 줘." : "더할 글이 없어.", {}};
        std::vector<std::wstring> found; for (const wchar_t* tail : {L"", L".txt", L".md"}) for (const std::wstring& p : paths(wide(w.name) + tail, false, true)) if (std::find(found.begin(), found.end(), p) == found.end()) found.push_back(p);
        pc::Found f; Where worst = Where::Missing; pc::Done why;
        for (const std::wstring& p : found) {
            const Spot s = spot(p); const std::wstring ext = extOf(s.path);
            if (s.where != Where::Inside) { if (s.where != Where::Missing) worst = s.where; continue; }
            if ((s.attrs & FILE_ATTRIBUTE_DIRECTORY) || (ext != L"txt" && ext != L"md")) { why = {Failure::Unsupported, "글은 .txt나 .md 파일에만 더할 수 있어."}; continue; }
            if (onlineOnly(s.attrs)) { why = {Failure::Unsupported, "온라인 전용 파일이라 하지 않아."}; continue; }
            Handle h = openPath(s.path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE); std::string tail;
            if (pc::Done d = h.ok() ? tailOf(h.h, w.text, tail) : busy(GetLastError(), "읽지"); d.fail != Failure::None) { why = d; continue; }
            pc::Target t = target(shown(s), s.path); t.title = w.text; t.to = stampOf(s); f.items.push_back(t);
        }
        if (!f.items.empty()) { f.why = pc::shownBody("더할 글", w.text); return f; }
        if (why.fail != Failure::None) return {why.fail, why.detail, {}};
        return refuse(worst);
    }
    static std::string stampOf(const Spot& s) { return std::to_string(s.size) + ":" + std::to_string(static_cast<unsigned long long>(s.written.dwHighDateTime) << 32 | s.written.dwLowDateTime); }

    // 압축하기 "파일이나 폴더", 풀기 "압축 파일"(#175). 뒤에 "> 둘 폴더"나 (압축할 때만) "> 새 이름"을 붙일 수 있다. 만든 것은 원본 옆에, 같은 이름이 있으면 번호를 붙여 둔다
    pc::Found findZip(const std::wstring& w, bool unzip) const {
        const size_t gt = w.find(L'>'); const std::wstring from = trimW(w.substr(0, gt)), rest = gt == std::wstring::npos ? std::wstring() : trimW(w.substr(gt + 1));
        std::vector<std::wstring> found = paths(from, !unzip, true), dests; std::wstring name;
        if (unzip && found.empty()) found = paths(from + L".zip", false, true);  // "보고서 압축 풀어 줘"
        if (!rest.empty()) {
            dests = paths(rest, true, false);
            if (dests.empty()) {
                if (unzip || !validName(rest)) return refuse(Where::Missing, "그 폴더");
                name = extOf(rest) == L"zip" ? rest : rest + L".zip";
            }
        }
        pc::Found f; Where worst = Where::Missing; std::string why;
        for (const std::wstring& p : found) {
            const Spot s = spot(p); const bool dir = (s.attrs & FILE_ATTRIBUTE_DIRECTORY) != 0;
            if (s.where == Where::Root && !unzip) { why = "허용 폴더 전체는 압축하지 않아. 그 안의 폴더를 말해 줘."; continue; }
            if (s.where != Where::Inside) { if (s.where != Where::Missing) worst = s.where; continue; }
            if (unzip && (dir || extOf(s.path) != L"zip")) { why = dir ? "폴더라서 풀 것이 없어." : "zip 파일만 풀 수 있어."; continue; }
            if (onlineOnly(s.attrs)) { why = "온라인 전용 파일이라 하지 않아."; continue; }
            const std::wstring whole = baseName(s.path), stem = dir || whole.rfind(L'.') == 0 ? whole : whole.substr(0, whole.rfind(L'.'));
            for (const std::wstring& dp : dests.empty() ? std::vector<std::wstring>{parentOf(s.path)} : dests) {
                const Spot d = spot(dp);
                if (d.where != Where::Inside && d.where != Where::Root) { if (d.where != Where::Missing) worst = d.where; continue; }
                if (!(d.attrs & FILE_ATTRIBUTE_DIRECTORY)) continue;
                if (dir && under(d.path, s.path)) { why = "압축할 폴더 안에는 만들 수 없어."; continue; }
                std::wstring to;
                for (int n = 1; n < 100 && to.empty(); ++n) if (const std::wstring t = d.path + L"\\" + (unzip ? stem + (n > 1 ? L" (" + std::to_wstring(n) + L")" : L"") : numbered(!name.empty() ? name : stem + L".zip", n)); GetFileAttributesW(t.c_str()) == INVALID_FILE_ATTRIBUTES) to = t;
                if (to.empty() || !validName(baseName(to))) { why = "같은 이름이 너무 많아서 만들지 않았어."; continue; }
                f.items.push_back(target(shown(s) + L" → " + baseName(to) + (sameW(d.path, parentOf(s.path)) ? L"" : L" · " + (d.where == Where::Root ? roots_[d.root].names[0] : shown(d))), s.path, to));
            }
        }
        if (!f.items.empty()) return f;
        if (worst != Where::Missing) return refuse(worst);
        if (!why.empty()) return {Failure::Unsupported, why, {}};
        return refuse(Where::Missing);
    }

    // ---- 실행: 같은 경로를 다시 열어 최종 경로가 찾을 때와 같아야 한다 ----
    pc::Done run(Action a, const pc::Target& t) override {
        if (!mine(a)) return base->run(a, t);
        if (a == Action::OpenUrl) {
            const std::string u = normalUrl(t.path);
            if (u.empty() || u != t.path) return {Failure::NoTarget, "주소를 다시 확인하지 못해 열지 않았어."};
            if (!(t.to == "secret" ? openSecret(wide(u), wide(t.title)) : open(wide(u), wide(t.title)))) return {Failure::ExecFailed, "주소를 열지 못했어."};
            return {Failure::None, "열었어: " + u};
        }
        const std::wstring p = wide(t.path);
        if (a == Action::FileMkdir) return mkdir(p, wide(t.to));
        if (a == Action::FileNew) return newFile(p, wide(t.to));
        if (a == Action::FileAppend) return append(p, t);
        if (a == Action::FileWrite) { pc::Done d = putNew(wide(t.to), windowsLines(t.title)); if (d.fail == Failure::None) d.detail += "\n적은 글: " + pc::briefBody(t.title); return d; }
        if (a == Action::FileZip || a == Action::FileUnzip) return pack(p, wide(t.to), a == Action::FileUnzip);
        if (a == Action::FileTrash) return trash(p);
        if (a == Action::FileCopy) return copy(p, wide(t.to), t.overwrite);
        if (a == Action::FileMove || a == Action::FileRename) return move(p, wide(t.to), t.overwrite);
        const Spot s = spot(p);
        const bool folder = a == Action::OpenFolder || a == Action::FileCount;
        if (!sameW(s.path, p) || !(s.where == Where::Inside || (folder && s.where == Where::Root))) return changed(s);
        if (a == Action::FileCount) return count(s.path);
        if (t.to == kShowOnly) return {Failure::None, "찾았어: " + utf8(s.path)};  // 말할 문장은 say.hpp 의 "찾았어"
        if (!folder && !allowedExt(s.path)) return {Failure::Unsupported, "이 종류의 파일은 열지 않아(허용 확장자 밖).\n" + utf8(s.path)};
        if (!open(s.path, L"")) return {Failure::ExecFailed, "열지 못했어."};
        pc::Done d; d.detail = "열었어: " + utf8(s.path);
        if (a == Action::FindFile || a == Action::FindRecent) d.say = "고른 파일을 열었어.";
        return d;
    }

    static pc::Done count(const std::wstring& dir) {  // 그 폴더에 바로 든 것만 센다. 숨긴 파일은 탐색기에 보이지 않아 뺀다
        size_t files = 0, folders = 0; WIN32_FIND_DATAW d; const HANDLE h = FindFirstFileW((dir + L"\\*").c_str(), &d); if (h == INVALID_HANDLE_VALUE) return {Failure::ExecFailed, "폴더를 읽지 못했어."};
        do { if (!wcscmp(d.cFileName, L".") || !wcscmp(d.cFileName, L"..") || (d.dwFileAttributes & FILE_ATTRIBUTE_HIDDEN)) continue; ++(d.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY ? folders : files); } while (FindNextFileW(h, &d));
        const DWORD end = GetLastError(); FindClose(h); if (end != ERROR_NO_MORE_FILES) return {Failure::ExecFailed, "폴더를 끝까지 읽지 못했어."};
        const std::string n = std::to_string(files), m = std::to_string(folders);
        return pc::told("파일 " + n + "개, 폴더 " + m + "개", files || folders ? "그 폴더에는 파일이 " + n + "개 있어." + (folders ? " 폴더도 " + m + "개 있는데 그 안은 세지 않았어." : "") : "그 폴더는 비어 있어.");
    }

    pc::Done changed(const Spot& s) const {
        if (s.where == Where::Missing) return {Failure::NoTarget, "대상을 다시 찾지 못해 하지 않았어."};
        if (s.where != Where::Inside && s.where != Where::Root) return {Failure::NoPermission, refuse(s.where).why};
        return {Failure::NoTarget, "대상 경로가 바뀌어 하지 않았어. 다시 시켜 줘."};
    }
    static pc::Done busy(DWORD e, const char* what) {
        if (e == ERROR_SHARING_VIOLATION || e == ERROR_LOCK_VIOLATION || e == ERROR_ACCESS_DENIED) return {Failure::ExecFailed, "다른 앱이 쓰는 중이라 하지 못했어."};
        return {Failure::ExecFailed, std::string(what) + " 못했어(오류 " + std::to_string(e) + ")."};
    }
    // 대상 폴더를 열어 잡아 둔다(지우거나 이름을 바꿀 수 없게). 최종 경로가 dir 과 같고 경계 안이어야 한다
    Handle holdDir(const std::wstring& dir) const {
        Handle h = openPath(dir, FILE_READ_ATTRIBUTES, FILE_SHARE_READ | FILE_SHARE_WRITE);
        if (!h.ok()) return h;
        const std::wstring f = finalPath(h.h);
        const Where w = judge(f);
        if (!sameW(f, dir) || (w != Where::Inside && w != Where::Root)) return Handle();
        return h;
    }
    static bool renameTo(HANDLE h, const std::wstring& to, bool replace) {
        std::vector<unsigned char> buf(sizeof(FILE_RENAME_INFO) + to.size() * sizeof(wchar_t));
        auto* info = reinterpret_cast<FILE_RENAME_INFO*>(buf.data());
        info->ReplaceIfExists = replace ? TRUE : FALSE;
        info->RootDirectory = nullptr;
        info->FileNameLength = static_cast<DWORD>(to.size() * sizeof(wchar_t));
        memcpy(info->FileName, to.c_str(), to.size() * sizeof(wchar_t));
        return SetFileInformationByHandle(h, FileRenameInfo, info, static_cast<DWORD>(buf.size())) != FALSE;
    }
    // 읽기 전용 파일도 지운다(복사본·다른 드라이브 이동의 원본은 원본 속성을 따른다). 오래된 Windows 는 보통 지우기로
    static bool dropFile(HANDLE h) {
        FILE_DISPOSITION_INFO_EX x{FILE_DISPOSITION_FLAG_DELETE | FILE_DISPOSITION_FLAG_IGNORE_READONLY_ATTRIBUTE};
        if (SetFileInformationByHandle(h, FileDispositionInfoEx, &x, sizeof x)) return true;
        FILE_DISPOSITION_INFO d{TRUE}; return SetFileInformationByHandle(h, FileDispositionInfo, &d, sizeof d) != FALSE;
    }
    // path 가 지금도 info 와 같은 파일인가(볼륨 일련번호·파일 번호)
    static bool sameFile(const std::wstring& path, const BY_HANDLE_FILE_INFORMATION& info) {
        Handle h = openPath(path, FILE_READ_ATTRIBUTES, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE);
        BY_HANDLE_FILE_INFORMATION n{};
        return h.ok() && GetFileInformationByHandle(h.h, &n) && n.dwVolumeSerialNumber == info.dwVolumeSerialNumber &&
               n.nFileIndexHigh == info.nFileIndexHigh && n.nFileIndexLow == info.nFileIndexLow;
    }
    // 실행 중에 같은 이름이 새로 생겼는가(승인받지 않은 덮어쓰기는 하지 않는다)
    pc::Done destCheck(const std::wstring& to, bool overwrite) const {
        const DWORD da = GetFileAttributesW(to.c_str());
        if (da == INVALID_FILE_ATTRIBUTES) return {};
        if (da & FILE_ATTRIBUTE_DIRECTORY) return {Failure::Unsupported, "같은 이름 폴더가 있어 합치지 않아."};
        if (!overwrite) return {Failure::ExecFailed, "그사이 같은 이름 파일이 생겨서 하지 않았어. 다시 시켜 줘."};
        if (spot(to).where != Where::Inside) return {Failure::NoPermission, "덮어쓸 파일이 허용 범위 밖이라 하지 않았어."};
        // §3 보완 2(7719823883) 2: 읽기 전용은 "다른 앱이 쓰는 중"과 구분해 알리고, 속성을 풀지 않는다
        if (da & FILE_ATTRIBUTE_READONLY) return {Failure::ExecFailed, "읽기 전용 파일이라 덮어쓰지 못했어."};
        return {};
    }

    pc::Done move(const std::wstring& from, const std::wstring& to, bool overwrite) {
        Handle h = openPath(from, DELETE | SYNCHRONIZE | FILE_READ_ATTRIBUTES, FILE_SHARE_READ | FILE_SHARE_WRITE);
        if (!h.ok()) { const DWORD e = GetLastError(); return e == ERROR_FILE_NOT_FOUND || e == ERROR_PATH_NOT_FOUND ? changed(Spot{}) : busy(e, "옮기지"); }
        const std::wstring now = finalPath(h.h);
        if (!sameW(now, from) || judge(now) != Where::Inside) return changed(spot(from));
        BY_HANDLE_FILE_INFORMATION info{};
        GetFileInformationByHandle(h.h, &info);
        if (onlineOnly(attrsOf(now, info.dwFileAttributes)) && !sameW(parentOf(from), parentOf(to))) return {Failure::Unsupported, "온라인 전용 파일이라 옮기지 않아."};
        Handle dir = holdDir(parentOf(to));
        if (!dir.ok()) return {Failure::NoPermission, "옮길 폴더를 다시 확인하지 못해 하지 않았어."};
        if (pc::Done d = destCheck(to, overwrite); d.fail != Failure::None) return d;
        if (!renameTo(h.h, to, overwrite)) {
            const DWORD e = GetLastError();
            if (e != ERROR_NOT_SAME_DEVICE) return busy(e, "옮기지");
            if (info.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) return {Failure::Unsupported, "다른 드라이브로 폴더를 옮기는 건 아직 못 해."};
            h = Handle();  // 다른 드라이브: 복사한 뒤 원본을 지운다(원본은 다시 열어 같은 파일인지 본다)
            pc::Done c = copy(from, to, overwrite);
            if (c.fail != Failure::None) return c;
            Handle again = openPath(from, DELETE | FILE_READ_ATTRIBUTES, FILE_SHARE_READ);
            if (!again.ok() || !sameW(finalPath(again.h), from) || !dropFile(again.h)) return {Failure::VerifyFailed, "복사는 했지만 원본을 지우지 못했어.\n원본: " + utf8(from) + "\n사본: " + utf8(to)};
            return {Failure::None, "원래 경로: " + utf8(from) + "\n새 경로: " + utf8(to)};
        }
        const std::wstring after = finalPath(h.h);
        if (!sameW(after, to) || judge(after) != Where::Inside) return {Failure::VerifyFailed, "옮긴 위치를 확인하지 못했어.\n" + utf8(after)};
        return {Failure::None, "원래 경로: " + utf8(from) + "\n새 경로: " + utf8(after)};
    }

    pc::Done copy(const std::wstring& from, const std::wstring& to, bool overwrite) {
        Handle src = openPath(from, GENERIC_READ, FILE_SHARE_READ);
        if (!src.ok()) { const DWORD e = GetLastError(); return e == ERROR_FILE_NOT_FOUND || e == ERROR_PATH_NOT_FOUND ? changed(Spot{}) : busy(e, "복사하지"); }
        const std::wstring now = finalPath(src.h);
        if (!sameW(now, from) || judge(now) != Where::Inside) return changed(spot(from));
        BY_HANDLE_FILE_INFORMATION info{};
        GetFileInformationByHandle(src.h, &info);
        if (info.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) return {Failure::Unsupported, "폴더 복사는 아직 못 해."};
        if (onlineOnly(attrsOf(now, info.dwFileAttributes))) return {Failure::Unsupported, "온라인 전용 파일이라 복사하지 않아."};
        Handle dir = holdDir(parentOf(to));
        if (!dir.ok()) return {Failure::NoPermission, "복사할 폴더를 다시 확인하지 못해 하지 않았어."};
        if (pc::Done d = destCheck(to, overwrite); d.fail != Failure::None) return d;
        // 임시 파일에 다 복사한 뒤 이름을 바꾼다(덮어쓰기면 그때 바꿔 넣는다). 중간에 실패하면 임시 파일만 지운다.
        // CopyFile2 는 대체 스트림(인터넷에서 받은 파일 표시 Zone.Identifier)·속성·EFS 암호화를 함께 옮긴다(PR #135 R1 F3).
        // 원본은 경로로 다시 열리지만, 위 핸들이 지우기·쓰기 공유 없이 잡혀 있어 그사이 바뀌거나 옮겨지지 않고, 복사 뒤 같은 파일인지 다시 본다
        const std::wstring tmp = parentOf(to) + L"\\.~suzune-" + std::to_wstring(GetCurrentProcessId()) + L"-" + std::to_wstring(GetTickCount64()) + L".tmp";
        COPYFILE2_EXTENDED_PARAMETERS cp{sizeof cp, COPY_FILE_FAIL_IF_EXISTS, nullptr, nullptr, nullptr};
        if (const HRESULT hr = CopyFile2(now.c_str(), tmp.c_str(), &cp); FAILED(hr)) {
            const DWORD e = HRESULT_FACILITY(hr) == FACILITY_WIN32 ? HRESULT_CODE(hr) : static_cast<DWORD>(hr);
            return e == ERROR_FILE_EXISTS || e == ERROR_ALREADY_EXISTS ? pc::Done{Failure::ExecFailed, "임시 파일 이름이 겹쳐 하지 않았어. 다시 시켜 줘."} : busy(e, "복사하지");
        }
        // 임시 파일은 연결을 따라가지 않고 연다: 그사이 링크로 바뀌었으면 밖의 파일을 옮기거나 지우지 않는다
        Handle out(CreateFileW(tmp.c_str(), DELETE | FILE_READ_ATTRIBUTES | SYNCHRONIZE, 0, nullptr, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OPEN_REPARSE_POINT, nullptr));
        if (!out.ok()) return busy(GetLastError(), "복사하지");
        BY_HANDLE_FILE_INFORMATION oi{};
        if (!GetFileInformationByHandle(out.h, &oi) || (oi.dwFileAttributes & (FILE_ATTRIBUTE_REPARSE_POINT | FILE_ATTRIBUTE_DIRECTORY)))
            return {Failure::NoPermission, "복사한 임시 파일이 바뀌어 하지 않았어."};
        if (!sameW(parentOf(finalPath(out.h)), parentOf(to))) { dropFile(out.h); return {Failure::NoPermission, "복사할 폴더가 바뀌어 하지 않았어."}; }
        if (!sameFile(now, info)) { dropFile(out.h); return {Failure::NoTarget, "복사하는 사이 원본이 바뀌어 하지 않았어. 다시 시켜 줘."}; }
        if (oi.nFileSizeHigh != info.nFileSizeHigh || oi.nFileSizeLow != info.nFileSizeLow) { dropFile(out.h); return {Failure::VerifyFailed, "복사한 크기가 원본과 달라 지웠어."}; }
        if (!renameTo(out.h, to, overwrite)) { const DWORD e = GetLastError(); dropFile(out.h); return e == ERROR_ALREADY_EXISTS ? pc::Done{Failure::ExecFailed, "그사이 같은 이름 파일이 생겨서 하지 않았어."} : busy(e, "복사하지"); }
        const std::wstring after = finalPath(out.h);
        if (!sameW(after, to)) return {Failure::VerifyFailed, "복사한 위치를 확인하지 못했어.\n" + utf8(after)};
        return {Failure::None, "원래 경로: " + utf8(from) + "\n새 경로: " + utf8(after)};
    }

    pc::Done mkdir(const std::wstring& parent, const std::wstring& to) {
        Handle dir = holdDir(parent);
        if (!dir.ok() || !sameW(parentOf(to), parent)) return {Failure::NoPermission, "만들 폴더 위치를 다시 확인하지 못해 하지 않았어."};
        if (!CreateDirectoryW(to.c_str(), nullptr)) {
            const DWORD e = GetLastError();
            return e == ERROR_ALREADY_EXISTS ? pc::Done{Failure::Unsupported, "같은 이름이 이미 있어."} : busy(e, "폴더를 만들지");
        }
        const Spot s = spot(to);
        if (!sameW(s.path, to) || s.where != Where::Inside || !(s.attrs & FILE_ATTRIBUTE_DIRECTORY)) return {Failure::VerifyFailed, "만든 폴더를 확인하지 못했어."};
        return {Failure::None, "새 폴더: " + utf8(s.path)};
    }

    // 빈 텍스트 파일. CREATE_NEW 라 같은 이름이 있으면(그사이 생겨도) 건드리지 않는다
    pc::Done newFile(const std::wstring& parent, const std::wstring& to) {
        Handle dir = holdDir(parent);
        if (!dir.ok() || !sameW(parentOf(to), parent) || extOf(to) != L"txt") return {Failure::NoPermission, "만들 폴더 위치를 다시 확인하지 못해 하지 않았어."};
        Handle h(CreateFileW(to.c_str(), GENERIC_WRITE | FILE_READ_ATTRIBUTES, 0, nullptr, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr));
        if (!h.ok()) {
            const DWORD e = GetLastError();
            return e == ERROR_FILE_EXISTS || e == ERROR_ALREADY_EXISTS ? pc::Done{Failure::Unsupported, "같은 이름이 이미 있어."} : e == ERROR_ACCESS_DENIED ? pc::Done{Failure::NoPermission, "그 폴더에 파일을 만들 권한이 없어."} : busy(e, "파일을 만들지");
        }
        const std::wstring at = finalPath(h.h); LARGE_INTEGER size{};
        if (!sameW(at, to) || judge(at) != Where::Inside || !GetFileSizeEx(h.h, &size) || size.QuadPart) return {Failure::VerifyFailed, "만든 파일을 확인하지 못했어."};
        return {Failure::None, "새 파일: " + utf8(at)};
    }

    // 글이 든 새 파일. CREATE_NEW 라 같은 이름이 있으면(그사이 생겨도) 건드리지 않는다. 다 적지 못하면 만든 파일을 지운다
    pc::Done putNew(const std::wstring& to, const std::string& bytes) {
        Handle dir = holdDir(parentOf(to));
        if (!dir.ok()) return {Failure::NoPermission, "저장할 폴더를 다시 확인하지 못해 하지 않았어."};
        Handle h(CreateFileW(to.c_str(), GENERIC_READ | GENERIC_WRITE | DELETE, 0, nullptr, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr));
        if (!h.ok()) { const DWORD e = GetLastError(); return e == ERROR_FILE_EXISTS || e == ERROR_ALREADY_EXISTS ? pc::Done{Failure::ExecFailed, "그사이 같은 이름이 생겨서 하지 않았어. 다시 시켜 줘."} : busy(e, "파일을 만들지"); }
        const std::wstring at = finalPath(h.h);
        if (sameW(at, to) && judge(at) == Where::Inside && writeAt(h.h, 0, bytes)) return {Failure::None, "적은 파일: " + utf8(at)};
        FILE_DISPOSITION_INFO gone{TRUE}; SetFileInformationByHandle(h.h, FileDispositionInfo, &gone, sizeof gone);
        return {Failure::ExecFailed, "파일에 다 적지 못해서 만든 파일을 지웠어. 디스크 공간을 확인해 줘."};
    }
    // 파일 끝에 적을 바이트. 글자 방식(UTF-8, UTF-16, 옛 한국어 949)과 줄바꿈은 파일에 있던 것을 따른다. 글 파일이 아니거나 그 방식으로 적을 수 없는 글자면 하지 않는다
    static pc::Done tailOf(HANDLE h, const std::string& text, std::string& tail) {
        LARGE_INTEGER size{}, zero{}; DWORD k = 0;
        if (!GetFileSizeEx(h, &size) || size.QuadPart > kMaxMemoBytes) return {Failure::Unsupported, "파일이 너무 커서 더하지 않아(1MB까지)."};
        std::string all(static_cast<size_t>(size.QuadPart), 0);
        if (!SetFilePointerEx(h, zero, nullptr, FILE_BEGIN) || (!all.empty() && (!ReadFile(h, all.data(), static_cast<DWORD>(all.size()), &k, nullptr) || k != all.size()))) return busy(GetLastError(), "읽지");
        const auto valid = [&all](UINT page) { return all.empty() || MultiByteToWideChar(page, MB_ERR_INVALID_CHARS, all.data(), static_cast<int>(all.size()), nullptr, 0) > 0; };
        const bool broad = all.size() % 2 == 0 && all.compare(0, 2, "\xFF\xFE") == 0;
        if (broad) { std::wstring w(all.size() / 2, 0); memcpy(w.data(), all.data(), all.size()); all = utf8(w.substr(1)); }
        const UINT page = broad || valid(CP_UTF8) ? CP_UTF8 : 949;
        if (all.find('\0') != std::string::npos || !(broad || valid(page))) return {Failure::Unsupported, "글 파일로 읽을 수 없어서 더하지 않았어."};
        const bool dos = all.find("\r\n") != std::string::npos || all.find('\n') == std::string::npos, ended = !all.empty() && all.back() == '\n'; const std::string nl = dos ? "\r\n" : "\n";
        std::string s = (all.empty() || ended ? "" : nl) + (dos ? windowsLines(text) : text) + (ended ? nl : ""); const std::wstring w = wide(s);
        if (broad) { tail.assign(reinterpret_cast<const char*>(w.data()), w.size() * sizeof(wchar_t)); return {}; }
        if (page == CP_UTF8) { tail = s; return {}; }
        BOOL lost = FALSE; const int n = WideCharToMultiByte(page, WC_NO_BEST_FIT_CHARS, w.data(), static_cast<int>(w.size()), nullptr, 0, nullptr, &lost);
        if (n <= 0 || lost) return {Failure::Unsupported, "그 파일의 옛 글자 방식으로는 적을 수 없는 글자가 있어서 더하지 않았어."};
        tail.resize(static_cast<size_t>(n)); WideCharToMultiByte(page, WC_NO_BEST_FIT_CHARS, w.data(), static_cast<int>(w.size()), tail.data(), n, nullptr, nullptr); return {};
    }
    pc::Done append(const std::wstring& p, const pc::Target& t) {
        Handle h = openPath(p, GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ);
        if (!h.ok()) return busy(GetLastError(), "파일에 더하지");
        const Spot s = spot(p); std::string tail; LARGE_INTEGER size{};
        if (!sameW(finalPath(h.h), p) || s.where != Where::Inside) return changed(s);
        if (stampOf(s) != t.to || !GetFileSizeEx(h.h, &size)) return {Failure::NoTarget, "그사이 파일이 바뀌어 하지 않았어. 다시 시켜 줘."};
        if (pc::Done d = tailOf(h.h, t.title, tail); d.fail != Failure::None) return d;
        if (writeAt(h.h, size.QuadPart, tail)) return {Failure::None, "더한 파일: " + utf8(p)};
        const bool back = SetFilePointerEx(h.h, size, nullptr, FILE_BEGIN) && SetEndOfFile(h.h);  // 적다 만 것을 지워 처음 크기로 되돌린다
        return {Failure::ExecFailed, back ? "파일에 다 적지 못해서 처음대로 되돌렸어. 디스크 공간을 확인해 줘." : "파일에 다 적지 못했어. 파일 끝을 확인해 줘."};
    }
    static bool writeAt(HANDLE h, long long at, const std::string& s) {  // 적은 뒤 다시 읽어 같은지 본다
        LARGE_INTEGER p{}; p.QuadPart = at; DWORD k = 0; std::string back(s.size(), 0);
        return SetFilePointerEx(h, p, nullptr, FILE_BEGIN) && WriteFile(h, s.data(), static_cast<DWORD>(s.size()), &k, nullptr) && k == s.size() && FlushFileBuffers(h) &&
               SetFilePointerEx(h, p, nullptr, FILE_BEGIN) && ReadFile(h, back.data(), static_cast<DWORD>(back.size()), &k, nullptr) && k == s.size() && back == s;
    }
    static std::string windowsLines(const std::string& s) { std::string o; for (const char c : s) { if (c == '\r') continue; if (c == '\n') o += '\r'; o += c; } return o; }

    // ---- 압축(#175). 임시 이름으로 다 만든 뒤에만 이름을 바꾼다. 중간에 그만두면 임시 것만 지운다 ----
    uint64_t zipBytes = 2ull << 30; size_t zipFiles = 10000; unsigned long long zipMs = 110000;  // 넣거나 풀 크기의 합, 항목 수, 걸리는 시간의 상한(시험이 줄인다)
    static std::wstring longPath(const std::wstring& p) { return L"\\\\?\\" + p; }  // 임시 이름 안에서는 260자를 넘을 수 있다
    struct Scrap {  // 만들다 만 것. 다 만들면 made 를 비운다. 남아 있으면 만든 것만 거꾸로 지운다
        std::vector<std::pair<std::wstring, bool>> made; ~Scrap() { for (auto it = made.rbegin(); it != made.rend(); ++it) it->second ? RemoveDirectoryW(longPath(it->first).c_str()) : DeleteFileW(longPath(it->first).c_str()); }
    };
    pc::Done pack(const std::wstring& from, const std::wstring& to, bool unzip) {
        Handle dir = holdDir(parentOf(to));
        if (!dir.ok()) return {Failure::NoPermission, "둘 폴더를 다시 확인하지 못해 하지 않았어."};
        const Spot s = spot(from);
        if (!sameW(s.path, from) || s.where != Where::Inside) return changed(s);
        if (onlineOnly(s.attrs)) return {Failure::Unsupported, "온라인 전용 파일이라 하지 않아."};
        if (GetFileAttributesW(to.c_str()) != INVALID_FILE_ATTRIBUTES) return {Failure::ExecFailed, "그사이 같은 이름이 생겨서 하지 않았어. 다시 시켜 줘."};
        const std::wstring tmp = parentOf(to) + L"\\.~suzune-" + std::to_wstring(GetCurrentProcessId()) + L"-" + std::to_wstring(GetTickCount64()) + L".tmp";
        Scrap scrap; std::string note;
        if (pc::Done d = unzip ? unpackTo(s, tmp, scrap, note) : packTo(s, tmp, scrap, note); d.fail != Failure::None) return d;
        Handle h = openPath(tmp, DELETE | SYNCHRONIZE | FILE_READ_ATTRIBUTES, FILE_SHARE_READ | FILE_SHARE_WRITE);
        if (!h.ok() || !sameW(finalPath(h.h), tmp)) return {Failure::NoPermission, "만든 것의 자리를 다시 확인하지 못해 하지 않았어."};
        bool moved = renameTo(h.h, to, false);
        for (int i = 0; i < 10 && !moved && (GetLastError() == ERROR_ACCESS_DENIED || GetLastError() == ERROR_SHARING_VIOLATION); ++i) { Sleep(200); moved = renameTo(h.h, to, false); }  // 백신이 방금 만든 파일을 보는 동안은 폴더 이름을 못 바꾼다
        if (!moved) return busy(GetLastError(), unzip ? "풀지" : "압축하지");
        scrap.made.clear();
        const Spot e = spot(to);
        if (!sameW(e.path, to) || e.where != Where::Inside || ((e.attrs & FILE_ATTRIBUTE_DIRECTORY) != 0) != unzip) return {Failure::VerifyFailed, "만든 것을 확인하지 못했어."};
        return {Failure::None, (unzip ? "푼 폴더: " : "압축 파일: ") + utf8(e.path) + note};
    }

private:
    pc::Done tooBig(const char* what) const { return {Failure::Unsupported, std::string(what) + " 너무 커서 하지 않았어(" + std::to_string(zipBytes >> 30) + "GB, " + std::to_string(zipFiles) + "개까지)."}; }
    pc::Done packTo(const Spot& s, const std::wstring& tmp, Scrap& scrap, std::string& note) const {
        struct Item { std::wstring path, name; bool dir; FILETIME at; };
        const bool folder = (s.attrs & FILE_ATTRIBUTE_DIRECTORY) != 0; const std::wstring top = baseName(s.path);
        std::vector<Item> items{{s.path, top, folder, s.written}}; uint64_t total = folder ? 0 : s.size; size_t left = 0;
        for (size_t i = 0; i < items.size() && folder; ++i) {  // 폴더 안. 찾기와 같은 잣대로 숨김·시스템·링크는 넣지도 들어가지도 않는다
            if (!items[i].dir) continue;
            const std::wstring at = items[i].path, name = items[i].name; WIN32_FIND_DATAW d;
            HANDLE h = FindFirstFileExW((at + L"\\*").c_str(), FindExInfoBasic, &d, FindExSearchNameMatch, nullptr, 0);
            if (h == INVALID_HANDLE_VALUE) return busy(GetLastError(), "압축할 폴더를 읽지");
            do {
                if (!wcscmp(d.cFileName, L".") || !wcscmp(d.cFileName, L"..")) continue;
                const std::wstring p = at + L"\\" + d.cFileName;
                if (!walkable(d.dwFileAttributes, d.dwReserved0) || judge(p) != Where::Inside) { ++left; continue; }
                const bool sub = (d.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
                if (!sub && onlineOnly(attrsOf(p, d.dwFileAttributes))) { FindClose(h); return {Failure::Unsupported, "온라인 전용 파일이 들어 있어서 압축하지 않아."}; }
                if (!sub) total += static_cast<uint64_t>(d.nFileSizeHigh) << 32 | d.nFileSizeLow;
                items.push_back({p, name + L"/" + d.cFileName, sub, d.ftLastWriteTime});
                if (items.size() > zipFiles || total > zipBytes) { FindClose(h); return tooBig("압축할 것이"); }
            } while (FindNextFileW(h, &d));
            FindClose(h);
        }
        if (total > zipBytes) return tooBig("압축할 것이");
        Handle out(CreateFileW(longPath(tmp).c_str(), GENERIC_WRITE | FILE_READ_ATTRIBUTES, 0, nullptr, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr));
        if (!out.ok()) return busy(GetLastError(), "압축 파일을 만들지");
        scrap.made.push_back({tmp, false});
        const unsigned long long until = GetTickCount64() + zipMs;
        zip::Writer z([&](const unsigned char* p, size_t n) { DWORD k = 0; return WriteFile(out.h, p, static_cast<DWORD>(n), &k, nullptr) && k == n; });
        zip::Bytes buf(1 << 20);
        for (const Item& it : items) {
            FILETIME local{}; WORD day = 0x21, time = 0; if (!FileTimeToLocalFileTime(&it.at, &local) || !FileTimeToDosDateTime(&local, &day, &time)) { day = 0x21; time = 0; }
            Handle in;
            if (!it.dir) {
                in = openPath(it.path, GENERIC_READ, FILE_SHARE_READ);
                if (!in.ok()) return busy(GetLastError(), "압축하지");
                const std::wstring now = finalPath(in.h);
                if (!sameW(now, it.path) || judge(now) != Where::Inside) return {Failure::NoTarget, "압축하는 사이 파일이 바뀌어 하지 않았어. 다시 시켜 줘."};
            }
            bool ok = z.open(utf8(it.name) + (it.dir ? "/" : ""), it.dir, time, day);
            for (DWORD n = 1; ok && !it.dir && n;) {
                if (GetTickCount64() > until) return {Failure::ExecFailed, "너무 오래 걸려서 그만뒀어."};
                if (!ReadFile(in.h, buf.data(), static_cast<DWORD>(buf.size()), &n, nullptr)) return busy(GetLastError(), "압축할 파일을 읽지");
                if (n) ok = z.write(buf.data(), n);
            }
            if (!ok || !z.close()) return {Failure::ExecFailed, "압축 파일에 쓰지 못했어. 디스크 공간을 확인해 줘."};
        }
        if (!z.end()) return {Failure::ExecFailed, "압축 파일에 쓰지 못했어. 디스크 공간을 확인해 줘."};
        if (left) note = "\n숨김 파일과 링크 " + std::to_string(left) + "개는 뺐어.";
        return {};
    }
    // 묶음 속 이름을 풀 자리의 상대 경로로. 밖으로 나가거나 Windows 에서 쓸 수 없는 이름이면 빈 글. UTF-8 이라는 표시가 없으면 한국어 Windows 의 옛 묶음으로 읽는다
    static std::wstring innerName(const zip::Entry& e) {
        const UINT page = e.utf8 ? CP_UTF8 : 949; const int size = static_cast<int>(e.name.size());
        int n = size ? MultiByteToWideChar(page, MB_ERR_INVALID_CHARS, e.name.data(), size, nullptr, 0) : 0;
        if (n <= 0) return {};
        std::wstring w(static_cast<size_t>(n), L'\0'), out; MultiByteToWideChar(page, 0, e.name.data(), size, w.data(), n);
        for (wchar_t& c : w) if (c == L'/') c = L'\\';
        if (e.folder) w.pop_back();
        for (size_t p = 0; p <= w.size();) { const size_t q = (std::min)(w.find(L'\\', p), w.size()); if (!validName(w.substr(p, q - p))) return {}; p = q + 1; }
        return w.size() > 1000 ? std::wstring() : w;
    }
    pc::Done unpackTo(const Spot& s, const std::wstring& tmp, Scrap& scrap, std::string&) const {
        Handle in = openPath(s.path, GENERIC_READ, FILE_SHARE_READ); LARGE_INTEGER size{};
        if (!in.ok() || !GetFileSizeEx(in.h, &size)) return busy(GetLastError(), "압축 파일을 읽지");
        if (!sameW(finalPath(in.h), s.path)) return changed(spot(s.path));
        const zip::ReadAt read = [&](uint64_t at, unsigned char* p, size_t n) { OVERLAPPED o{}; o.Offset = static_cast<DWORD>(at); o.OffsetHigh = static_cast<DWORD>(at >> 32); DWORD k = 0; return ReadFile(in.h, p, static_cast<DWORD>(n), &k, &o) && k == n; };
        const uint64_t whole = static_cast<uint64_t>(size.QuadPart); std::vector<zip::Entry> v;
        if (!zip::list(whole, read, v, zipFiles)) return {Failure::Unsupported, "zip 파일이 아니거나 망가져서 풀지 못했어."};
        if (v.empty()) return {Failure::Unsupported, "안이 비어 있는 압축 파일이야."};
        uint64_t total = 0; std::vector<std::wstring> names; std::set<std::wstring> seen;  // 하나라도 걸리면 아무것도 풀지 않는다
        for (const zip::Entry& e : v) {
            if (e.locked) return {Failure::Unsupported, "암호가 걸린 압축 파일이라 풀지 못해."};
            if (!e.folder && e.method != 0 && e.method != 8) return {Failure::Unsupported, "모르는 방식으로 압축돼 있어서 풀지 못해."};
            const std::wstring n = innerName(e);
            if (e.link || n.empty()) return {Failure::Unsupported, "폴더 밖을 가리키거나 Windows에서 쓸 수 없는 이름이 들어 있어서 풀지 않았어."};
            if (!seen.insert(key(n)).second && !e.folder) return {Failure::Unsupported, "같은 이름의 파일이 두 번 들어 있어서 풀지 않았어."};
            names.push_back(n); total += e.size;
        }
        if (v.size() > zipFiles || total > zipBytes || (total > (100ull << 20) && total / 200 > whole)) return tooBig("풀면");  // 200배 넘게 커지는 것은 압축 폭탄으로 본다
        char zone[4096]; DWORD zoned = 0;  // 인터넷에서 받은 파일이라는 표시는 푼 파일에도 붙인다
        if (Handle z = openPath(s.path + L":Zone.Identifier", GENERIC_READ, FILE_SHARE_READ); z.ok() && !ReadFile(z.h, zone, sizeof zone, &zoned, nullptr)) zoned = 0;
        const unsigned long long until = GetTickCount64() + zipMs; bool late = false; std::set<std::wstring> dirs;
        const auto folder = [&](const std::wstring& rel) {  // 상위 폴더부터 하나씩
            for (size_t p = 0; p <= rel.size();) {
                const size_t q = (std::min)(rel.find(L'\\', p), rel.size()); const std::wstring one = rel.substr(0, q); p = q + 1;
                if (one.empty() || dirs.count(key(one))) continue;
                if (!CreateDirectoryW(longPath(tmp + L"\\" + one).c_str(), nullptr)) return false;
                dirs.insert(key(one)); scrap.made.push_back({tmp + L"\\" + one, true});
            }
            return true;
        };
        if (!CreateDirectoryW(tmp.c_str(), nullptr)) return busy(GetLastError(), "폴더를 만들지");
        scrap.made.push_back({tmp, true});
        for (size_t i = 0; i < v.size(); ++i) {
            if (!folder(v[i].folder ? names[i] : parentOf(names[i]))) return {Failure::ExecFailed, "폴더를 만들지 못해서 풀지 않았어."};
            if (v[i].folder) continue;
            const std::wstring p = tmp + L"\\" + names[i];
            Handle out(CreateFileW(longPath(p).c_str(), GENERIC_WRITE | FILE_READ_ATTRIBUTES, 0, nullptr, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr));
            if (!out.ok()) return busy(GetLastError(), "파일을 만들지");
            scrap.made.push_back({p, false});
            const bool ok = zip::extract(whole, read, v[i], [&](const unsigned char* b, size_t n) { DWORD k = 0; late = late || GetTickCount64() > until; return !late && WriteFile(out.h, b, static_cast<DWORD>(n), &k, nullptr) && k == n; });
            if (!ok) return late ? pc::Done{Failure::ExecFailed, "너무 오래 걸려서 그만뒀어."} : pc::Done{Failure::ExecFailed, "압축 파일이 망가졌거나 디스크 공간이 모자라서 풀지 못했어."};
            FILETIME local{}, at{}; if (DosDateTimeToFileTime(v[i].date, v[i].time, &local) && LocalFileTimeToFileTime(&local, &at)) SetFileTime(out.h, nullptr, nullptr, &at);
            out = Handle();
            if (zoned) { DWORD k = 0; Handle z(CreateFileW(longPath(p + L":Zone.Identifier").c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, 0, nullptr)); if (z.ok()) WriteFile(z.h, zone, zoned, &k, nullptr); }
        }
        return {};
    }

    std::vector<Root> roots_;
    std::vector<std::wstring> deny_;
};

inline std::wstring knownFolder(const KNOWNFOLDERID& id) {
    PWSTR p = nullptr;
    if (FAILED(SHGetKnownFolderPath(id, KF_FLAG_DEFAULT, nullptr, &p))) return {};
    std::wstring out(p);
    CoTaskMemFree(p);
    return out;
}
// §4 허용 위치: 현재 사용자의 알려진 폴더(옮겨져 있으면 실제 위치)와 OneDrive 루트. 막는 곳: 시스템 폴더, AppData, 스즈네 데이터 폴더
// trialDir: 실전 시험(Issue #175)에서만 준다. 허용 폴더를 그 안의 같은 이름 폴더로 바꾼다
inline std::shared_ptr<FileExecutor> userFiles(std::shared_ptr<pc::Executor> base, const std::wstring& dataDir, const std::wstring& trialDir = {}) {
    std::vector<Root> roots = {
        {{L"바탕화면", L"바탕 화면", L"desktop"}, knownFolder(FOLDERID_Desktop)},
        {{L"문서", L"내 문서", L"documents"}, knownFolder(FOLDERID_Documents)},
        {{L"다운로드", L"downloads"}, knownFolder(FOLDERID_Downloads)},
        {{L"사진", L"그림", L"pictures"}, knownFolder(FOLDERID_Pictures)},
        {{L"음악", L"music"}, knownFolder(FOLDERID_Music)},
        {{L"동영상", L"비디오", L"videos"}, knownFolder(FOLDERID_Videos)},
        {{L"OneDrive", L"원드라이브"}, knownFolder(FOLDERID_SkyDrive)},
    };
    if (!trialDir.empty()) { roots.pop_back(); for (Root& r : roots) r.path = trialDir + L"\\" + r.names[0]; }
    std::vector<std::wstring> deny;
    for (const KNOWNFOLDERID* id : {&FOLDERID_Windows, &FOLDERID_ProgramFiles, &FOLDERID_ProgramFilesX86, &FOLDERID_ProgramData, &FOLDERID_RoamingAppData, &FOLDERID_LocalAppData, &FOLDERID_LocalAppDataLow})
        if (std::wstring p = knownFolder(*id); !p.empty()) deny.push_back(p);
    if (std::wstring home = knownFolder(FOLDERID_Profile); !home.empty()) deny.push_back(home + L"\\AppData");
    if (!dataDir.empty()) deny.push_back(dataDir);
    return std::make_shared<FileExecutor>(std::move(base), std::move(roots), std::move(deny));
}

}  // namespace files
