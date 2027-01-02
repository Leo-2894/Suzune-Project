#pragma once
// 폴더 정리와 되돌리기(Issue #142 §4-3). 나누기는 코드로만 한다(확장자, 고친 달). 파일 이름과 내용은 모델에 보내지 않는다. 지우기는 없다.
// 옮기기와 하위 폴더 만들기는 1차의 파일 실행기(files::FileExecutor::move·mkdir: 최종 경로를 다시 확인하고 덮어쓰지 않는다)로 한다.
// 되돌리기 기록: 파일 하나를 옮기기 전에 그 파일을 기록에 더해 쓴다(DPAPI, 임시 파일에 다 쓴 뒤 바꿔 끼우기). 그래서 앱이 중간에 꺼져도
// 옮긴 파일은 모두 기록에 있다. 되돌릴 때는 파일 번호·크기·고친 시각이 기록과 같은 것만 원래 자리로 옮기고, 원래 자리에 무엇이 있으면 덮어쓰지 않는다.
#include "memory.hpp"  // windows.h 를 NOMINMAX 로 먼저 넣는다. memfile(DPAPI 파일)
#include <algorithm>
#include <ctime>
#include <filesystem>
#include <regex>
#include <functional>
#include <map>
#include <sstream>
#include <string>
#include <vector>
#include "dot.hpp"
#include "files.hpp"

namespace tidy {

using files::utf8;
using files::wide;

enum class By { Type, Month };
constexpr size_t kMaxFiles = 300;                 // 한 번에 다루는 파일(§4-3). 더 많으면 나눠서 한다
constexpr long long kKeepSec = 7LL * 24 * 3600;   // 가장 최근 정리를 되돌릴 수 있는 기간
constexpr long long kMoveMs = 5LL * 60 * 1000;    // 파일 이동의 시간 상한(§3-6)
constexpr size_t kMaxLogBytes = 1024 * 1024;      // 되돌리기 기록의 크기 상한(OpenJarvis file_write 의 크기 상한을 가져옴)

// ---- 나누기(코드로만) ----
inline const wchar_t* const kKinds[] = {L"문서", L"사진", L"영상", L"음악", L"압축", L"설치 파일", L"기타"};
inline std::wstring kindOf(const std::wstring& name) {
    static const wchar_t* const lists[] = {
        L"|txt|md|pdf|doc|docx|xls|xlsx|xlsm|ppt|pptx|hwp|hwpx|csv|rtf|odt|ods|odp|epub|",
        L"|jpg|jpeg|png|gif|bmp|webp|heic|heif|tif|tiff|svg|ico|raw|dng|cr2|cr3|nef|arw|",
        L"|mp4|mkv|avi|mov|wmv|webm|flv|m4v|mpg|mpeg|3gp|",
        L"|mp3|wav|m4a|flac|aac|ogg|oga|wma|opus|mid|midi|",
        L"|zip|7z|rar|tar|gz|tgz|bz2|xz|zst|cab|alz|egg|",
        L"|exe|msi|msix|msixbundle|appx|appxbundle|iso|img|apk|",
    };
    const std::wstring e = files::extOf(name);
    if (!e.empty()) for (size_t i = 0; i < 6; ++i) if (std::wstring(lists[i]).find(L"|" + e + L"|") != std::wstring::npos) return kKinds[i];
    return kKinds[6];
}
// 고친 시각(UTC)의 이 PC 시간대 달: "2026-12"
inline std::wstring monthOf(unsigned long long written) {
    FILETIME ft{static_cast<DWORD>(written), static_cast<DWORD>(written >> 32)};
    SYSTEMTIME utc{}, local{};
    if (!FileTimeToSystemTime(&ft, &utc) || !SystemTimeToTzSpecificLocalTime(nullptr, &utc, &local)) return L"날짜 모름";
    wchar_t b[16]; swprintf_s(b, L"%04u-%02u", local.wYear, local.wMonth);
    return b;
}
// 같은 이름이 있을 때의 이름: "a.pdf" → "a (2).pdf". n 이 1 이면 그대로
using files::numbered;

// ---- 만들 때의 결정(모델 1회, 형식 오류면 한 번 더). 모델에는 사용자의 부탁 글만 간다 ----
struct Ask { std::string folder; By by = By::Type; bool error = false; std::string why, cannot; };
inline Ask parse(const std::string& answer) {
    Ask a; bool sawBy = false;
    auto bad = [&a](const std::string& why) { a.error = true; a.why = why; a.folder.clear(); return a; };
    std::istringstream in(answer);
    std::string line;
    while (std::getline(in, line)) {
        line = dot::trim(line);
        if (line.empty() || line.rfind("```", 0) == 0) continue;
        const size_t bar = line.find('|');
        const std::string k = dot::trim(line.substr(0, bar)), v = bar == std::string::npos ? std::string() : dot::trim(line.substr(bar + 1));
        if (k == "none") { a.cannot = v.empty() ? "그건 폴더 정리로 할 수 없어." : v; a.folder.clear(); return a; }
        if (k == "folder") { if (v.empty() || !a.folder.empty()) return bad("one folder line with a value"); a.folder = v; continue; }
        if (k == "by") { if (sawBy || (v != "type" && v != "month")) return bad("by is type or month, once"); a.by = v == "month" ? By::Month : By::Type; sawBy = true; continue; }
        return bad("unknown line `" + k + "`");
    }
    if (a.folder.empty()) return bad("the first line must be folder|<folder>");
    return a;
}
inline std::string instruction() {
    return "You turn one short Korean command that asks to tidy up one folder into two lines. Answer ONLY the lines, nothing else.\n"
           "Line 1: folder|<the folder exactly as the user wrote it, e.g. 다운로드, 바탕화면, 문서\\보고서>\n"
           "Line 2: by|type  : sort the files into kind folders (documents, pictures, videos, music, archives, installers, other). Use this when the user names no way to sort, or says 종류별, 확장자별, 종류대로\n"
           "        by|month : sort the files into one folder per month of the file date. Use this when the user says 달별, 월별, 달마다, 날짜별\n"
           "If the user asks to delete files, to sort by what is inside the files, by topic or by the meaning of names, by size, to move files into another folder, or names no folder, answer exactly one line `none|<short reason in Korean>`.\n"
           "Examples:\n"
           "다운로드 폴더 정리해 줘 ->\nfolder|다운로드\nby|type\n"
           "바탕화면 달별로 정리해 줘 ->\nfolder|바탕화면\nby|month\n"
           "문서\\보고서 폴더 종류별로 정리 ->\nfolder|문서\\보고서\nby|type\n"
           "사진 폴더를 찍은 장소별로 정리해 줘 ->\nnone|장소나 내용으로는 나누지 않아. 종류별이나 달별로만 정리해.";
}

// ---- `.` 명령 가르기(코드로, 모델 0회) ----
enum class Route { None, Make, Undo, Drop };
inline Route route(const std::string& body) {
    const std::string s = pc::squash(body);
    auto has = [&s](const char* k) { return s.find(k) != std::string::npos; };
    for (const char* u : {"되돌려줘", "되돌려", "되돌리기", "되돌려줄래", "정리되돌려줘", "정리되돌려", "정리한거되돌려줘", "정리한것되돌려줘", "정리취소", "정리취소해줘", "원래대로해줘", "원래대로돌려줘", "원래대로"})
        if (s == u) return Route::Undo;
    if (s.rfind("정리", 0) == 0 && has("빼")) return Route::Drop;  // ".정리 3 7 빼고": 방금 보인 계획에서 뺀다
    // "세 시에 다운로드 폴더 정리하라고 알려 줘"는 알림이고, "바탕화면 정리하는 방법 알려 줘"는 물음이다(#175 R1-1). 그 둘만 빼고 정리를 시킨 말로 본다: "정리 좀 하고 알려 줘", "정리 계획 말해 줘"(R2-2)
    static const std::regex later("(?:(?:하|보|치우|챙기|나누|옮기|시작하|끝내)라고|자고|야(?:한|된|겠)다고|거라고)(?:좀|꼭|다시|나한테)*(?:알려|말해|얘기해|깨워|해줘|해주|부탁)|(?:거|야하|야되)니까(?:좀|꼭|다시|나한테)*(?:알려|말해|얘기해|깨워)|정리리마인드|(?:까먹지|잊지)않게(?:알려|말해|해줘|해주)"),
        about("정리(?!(?:좀|다|싹)?(?:하고(?!싶)|하구|한다음|한뒤|해(?!야|주는|두는|놓는)))[^.!?]*(?:방법|는법|요령|추천|사람|책)(?:좀|을|를|하나|도|이|들)*(?:알려|말해|추천|찾아|가르쳐|설명|소개|골라|해줘|해주)");
    const std::string first = s.substr(0, 400); if (std::regex_search(first, later) || std::regex_search(first, about)) return Route::None;
    if (!has("정리") || has("모드") || has("묶음") || has("문서로") || has("되돌")) return Route::None;
    for (const char* w : {"폴더", "다운로드", "바탕화면", "사진", "그림", "음악", "동영상", "비디오", "원드라이브", "onedrive", "desktop", "download", "종류별", "달별", "월별", "확장자별", "종류대로"})
        if (has(w)) return Route::Make;
    return Route::None;
}
// 지우라는 말이 든 정리 부탁은 모델에 묻지 않고 거절한다(지우기는 없다)
inline bool deletes(const std::string& body) {
    const std::string s = pc::squash(body);
    for (const char* k : {"지워", "지우", "삭제", "없애", "버려", "delete"}) if (s.find(k) != std::string::npos) return true;
    return false;
}
// "3 7 빼고", "3번이랑 120번 빼고": 뺄 번호(1부터). "빼"가 없으면 빈 목록
inline std::vector<size_t> dropped(const std::string& body) {
    std::vector<size_t> out;
    const size_t cut = body.find("빼");
    if (cut == std::string::npos) return out;
    for (size_t i = 0; i < cut;) {
        if (body[i] < '0' || body[i] > '9') { ++i; continue; }
        size_t j = i; while (j < cut && body[j] >= '0' && body[j] <= '9') ++j;
        if (j - i <= 3) out.push_back(std::stoul(body.substr(i, j - i)));
        i = j;
    }
    return out;
}

// ---- 폴더 보기와 계획 ----
struct File { std::wstring name, group; unsigned long long size = 0, written = 0; };
struct Scan {
    std::wstring folder;                   // 최종 경로
    By by = By::Type;
    std::vector<File> files;               // 이름 순서, 최대 kMaxFiles
    size_t more = 0;                       // 상한을 넘어 이번에 빼 둔 파일 수
    std::map<std::string, size_t> skipped; // 건너뛴 까닭과 수
    std::string fail;                      // 폴더를 정하지 못한 까닭
};
inline unsigned long long ull(const FILETIME& f) { return (static_cast<unsigned long long>(f.dwHighDateTime) << 32) | f.dwLowDateTime; }
inline bool downloading(const std::wstring& name) {  // 브라우저·받기 프로그램이 받는 동안 쓰는 이름
    const std::wstring e = files::extOf(name);
    for (const wchar_t* x : {L"crdownload", L"part", L"partial", L"download", L"opdownload", L"tmp", L"!ut", L"bc!", L"aria2"}) if (e == x) return true;
    return false;
}
// 다른 앱이 지우기·옮기기를 막고 연 파일(쓰는 중)
inline bool busy(const std::wstring& path) {
    files::Handle h(CreateFileW(path.c_str(), DELETE | FILE_READ_ATTRIBUTES, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OPEN_REPARSE_POINT, nullptr));
    return !h.ok() && (GetLastError() == ERROR_SHARING_VIOLATION || GetLastError() == ERROR_LOCK_VIOLATION);
}
// 폴더를 정하고 바로 안의 파일을 나눈다. 하위 폴더·바로 가기·숨김·온라인 전용·받는 중·쓰는 중인 파일은 건너뛴다
inline Scan look(const files::FileExecutor& fx, const std::string& words, By by) {
    Scan s; s.by = by;
    std::vector<files::Spot> dirs;
    files::Where worst = files::Where::Missing;
    for (const std::wstring& p : fx.paths(wide(words), true, false)) {
        const files::Spot sp = fx.spot(p);
        if (sp.where != files::Where::Inside && sp.where != files::Where::Root) { if (sp.where != files::Where::Missing) worst = sp.where; continue; }
        if (!(sp.attrs & FILE_ATTRIBUTE_DIRECTORY)) continue;
        if (std::none_of(dirs.begin(), dirs.end(), [&](const files::Spot& d) { return files::sameW(d.path, sp.path); })) dirs.push_back(sp);
    }
    if (dirs.empty()) { s.fail = worst != files::Where::Missing ? files::refuse(worst).why : "그 폴더를 찾지 못했어."; return s; }
    if (dirs.size() > 1) { s.fail = "그 이름의 폴더가 " + std::to_string(dirs.size()) + "곳에 있어. `다운로드\\폴더 이름`처럼 위치를 같이 말해 줘."; return s; }
    s.folder = dirs[0].path;
    WIN32_FIND_DATAW d;
    HANDLE h = FindFirstFileExW((s.folder + L"\\*").c_str(), FindExInfoBasic, &d, FindExSearchNameMatch, nullptr, FIND_FIRST_EX_LARGE_FETCH);
    if (h == INVALID_HANDLE_VALUE) { s.fail = "그 폴더를 읽지 못했어."; return s; }
    do {
        if (!wcscmp(d.cFileName, L".") || !wcscmp(d.cFileName, L"..")) continue;
        const DWORD a = d.dwFileAttributes;
        const std::wstring name = d.cFileName, path = s.folder + L"\\" + name, e = files::extOf(name);
        const char* skip = nullptr;
        if (a & FILE_ATTRIBUTE_DIRECTORY) skip = "하위 폴더";
        else if (a & (FILE_ATTRIBUTE_HIDDEN | FILE_ATTRIBUTE_SYSTEM)) skip = "숨김 파일";
        else if (e == L"lnk" || e == L"url" || !files::walkable(a, d.dwReserved0)) skip = "바로 가기";
        else if (files::onlineOnly(fx.attrsOf(path, a))) skip = "온라인 전용 파일";
        else if (downloading(name)) skip = "받는 중인 파일";
        else if (busy(path)) skip = "쓰는 중인 파일";
        if (skip) { ++s.skipped[skip]; continue; }
        const unsigned long long w = ull(d.ftLastWriteTime);
        s.files.push_back({name, by == By::Month ? monthOf(w) : kindOf(name), (static_cast<unsigned long long>(d.nFileSizeHigh) << 32) | d.nFileSizeLow, w});
    } while (FindNextFileW(h, &d));
    FindClose(h);
    std::sort(s.files.begin(), s.files.end(), [](const File& x, const File& y) { return files::key(x.name) < files::key(y.name); });
    if (s.files.size() > kMaxFiles) { s.more = s.files.size() - kMaxFiles; s.files.resize(kMaxFiles); }
    return s;
}
// 묶음별 수: "문서 23개, 사진 41개". skip 은 뺀 파일 번호(0부터)
inline std::string counts(const Scan& s, const std::vector<size_t>& skip = {}) {
    std::map<std::wstring, size_t> n;
    for (size_t i = 0; i < s.files.size(); ++i) if (std::find(skip.begin(), skip.end(), i) == skip.end()) ++n[s.files[i].group];
    std::vector<std::wstring> order;
    if (s.by == By::Type) { for (const wchar_t* k : kKinds) if (n.count(k)) order.push_back(k); }
    else for (const auto& [k, c] : n) order.push_back(k);
    std::string out;
    for (const std::wstring& k : order) out += (out.empty() ? "" : ", ") + utf8(k) + " " + std::to_string(n[k]) + "개";
    return out;
}
inline std::string skippedText(const Scan& s) {
    size_t all = 0; std::string parts;
    for (const auto& [why, c] : s.skipped) { all += c; parts += (parts.empty() ? "" : ", ") + why + " " + std::to_string(c) + "개"; }
    return all ? "건너뛸 것 " + std::to_string(all) + "개(" + parts + ")" : std::string();
}

// ---- 되돌리기 기록 ----
struct Moved { std::wstring from, to; unsigned long vol = 0; unsigned long long id = 0, size = 0, written = 0; };
struct Log { long long at = 0; std::wstring folder; std::vector<std::wstring> dirs; std::vector<Moved> moves; };
inline std::string writeLog(const Log& l) {
    std::string out = "suzune-tidy 1\nat\t" + std::to_string(l.at) + "\nfolder\t" + utf8(l.folder) + "\n";
    for (const std::wstring& d : l.dirs) out += "d\t" + utf8(d) + "\n";
    for (const Moved& m : l.moves)
        out += "m\t" + utf8(m.from) + "\t" + utf8(m.to) + "\t" + std::to_string(m.vol) + "\t" + std::to_string(m.id) + "\t" + std::to_string(m.size) + "\t" + std::to_string(m.written) + "\n";
    return out;
}
inline bool readLog(const std::string& text, Log& out) {  // 한 줄이라도 어긋나면 false(일부만 읽어 되돌리지 않는다)
    std::istringstream in(text);
    std::string line;
    Log l;
    if (!std::getline(in, line) || line != "suzune-tidy 1") return false;
    try {
        while (std::getline(in, line)) {
            std::vector<std::string> f;
            for (size_t at = 0;;) { const size_t t = line.find('\t', at); f.push_back(line.substr(at, t - at)); if (t == std::string::npos) break; at = t + 1; }
            if (f[0] == "at" && f.size() == 2) l.at = std::stoll(f[1]);
            else if (f[0] == "folder" && f.size() == 2 && !f[1].empty()) l.folder = wide(f[1]);
            else if (f[0] == "d" && f.size() == 2 && !f[1].empty()) l.dirs.push_back(wide(f[1]));
            else if (f[0] == "m" && f.size() == 7 && !f[1].empty() && !f[2].empty()) l.moves.push_back({wide(f[1]), wide(f[2]), std::stoul(f[3]), std::stoull(f[4]), std::stoull(f[5]), std::stoull(f[6])});
            else return false;
        }
    } catch (...) { return false; }
    if (l.folder.empty() || l.at <= 0) return false;
    out = std::move(l);
    return true;
}
// 파일의 정체(볼륨·파일 번호·크기·고친 시각). 연결을 따라가지 않는다
struct Id { bool ok = false, dir = false; unsigned long vol = 0; unsigned long long id = 0, size = 0, written = 0; };
inline Id idOf(const std::wstring& p) {
    Id r;
    files::Handle h(CreateFileW(p.c_str(), FILE_READ_ATTRIBUTES, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OPEN_REPARSE_POINT, nullptr));
    BY_HANDLE_FILE_INFORMATION i{};
    if (!h.ok() || !GetFileInformationByHandle(h.h, &i)) return r;
    r.ok = true; r.dir = (i.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0; r.vol = i.dwVolumeSerialNumber;
    r.id = (static_cast<unsigned long long>(i.nFileIndexHigh) << 32) | i.nFileIndexLow;
    r.size = (static_cast<unsigned long long>(i.nFileSizeHigh) << 32) | i.nFileSizeLow;
    r.written = ull(i.ftLastWriteTime);
    return r;
}
inline bool same(const Id& a, const Moved& m) { return a.ok && !a.dir && a.vol == m.vol && a.id == m.id && a.size == m.size && a.written == m.written; }
inline bool taken(const std::wstring& p) { return GetFileAttributesW(p.c_str()) != INVALID_FILE_ATTRIBUTES; }
inline bool realDir(DWORD a) { return a != INVALID_FILE_ATTRIBUTES && (a & FILE_ATTRIBUTE_DIRECTORY) && !(a & (FILE_ATTRIBUTE_REPARSE_POINT | FILE_ATTRIBUTE_HIDDEN | FILE_ATTRIBUTE_SYSTEM)); }

// ---- 실행 전 전체 검사(§3-1): 파일마다 못 옮기는 까닭. 비면 옮길 수 있다 ----
inline std::vector<std::string> check(const Scan& s) {
    std::vector<std::string> out(s.files.size());
    for (size_t i = 0; i < s.files.size(); ++i) {
        const File& f = s.files[i];
        const std::wstring path = s.folder + L"\\" + f.name, dir = s.folder + L"\\" + f.group;
        const Id id = idOf(path);
        const DWORD da = GetFileAttributesW(dir.c_str());
        if (!id.ok || id.dir) out[i] = "없어졌어.";
        else if (id.size != f.size || id.written != f.written) out[i] = "그사이 바뀌었어.";
        else if (busy(path)) out[i] = "다른 앱이 쓰는 중이야.";
        else if (da != INVALID_FILE_ATTRIBUTES && !realDir(da)) out[i] = "'" + utf8(f.group) + "' 이름의 파일·바로 가기가 있어서 그 폴더로 옮길 수 없어.";
    }
    return out;
}

// ---- 옮기기 ----
struct Hooks {
    std::function<std::string(size_t at, size_t of)> before;  // 파일마다 옮기기 전에. 비지 않은 글을 돌려주면 거기서 멈춘다(멈춤·시간 상한)
    std::function<void(size_t at)> logged;                      // 기록을 쓴 뒤 옮기기 전(시험: 그 순간 앱이 꺼진 경우)
};
struct Done {
    size_t moved = 0, tried = 0;
    std::string fail, failName;   // 멈춘 까닭(파일 이름 없음)과 그 파일
    std::string stopped;          // 멈춤·시간 상한
    std::vector<std::string> lines;
};
inline bool saveLog(const std::filesystem::path& journal, const Log& l) {
    const std::string text = writeLog(l);
    return text.size() <= kMaxLogBytes && memfile::writeFile(journal, text);
}
// 계획대로 옮긴다. skip 은 뺀 파일 번호(0부터). 실패하면 그 자리에서 멈춘다(§3-4). 첫 기록을 쓰면 앞의 정리 기록은 바뀐다(가장 최근 정리만 되돌린다)
inline Done run(files::FileExecutor& fx, const std::filesystem::path& journal, const Scan& s, const std::vector<size_t>& skip, long long now, const Hooks& h = {}) {
    Done d;
    Log log; log.at = now; log.folder = s.folder;
    std::vector<size_t> todo;
    for (size_t i = 0; i < s.files.size(); ++i) if (std::find(skip.begin(), skip.end(), i) == skip.end()) todo.push_back(i);
    for (size_t k = 0; k < todo.size(); ++k) {
        const File& f = s.files[todo[k]];
        if (h.before) if (std::string why = h.before(k, todo.size()); !why.empty()) { d.stopped = why; break; }
        ++d.tried;
        auto stop = [&](const std::string& why) { d.fail = why; d.failName = utf8(f.name); d.lines.push_back("✗ " + utf8(f.name) + " — " + why); };
        const std::wstring from = s.folder + L"\\" + f.name, dir = s.folder + L"\\" + f.group;
        const DWORD da = GetFileAttributesW(dir.c_str());
        if (da == INVALID_FILE_ATTRIBUTES) {
            log.dirs.push_back(dir);  // 만들기 전에 적는다(되돌릴 때 비어 있으면 없앤다)
            if (!saveLog(journal, log)) { stop("되돌리기 기록을 쓰지 못했어."); break; }
            const pc::Done m = fx.mkdir(s.folder, dir);
            if (m.fail != pc::Failure::None) { stop("'" + utf8(f.group) + "' 폴더를 만들지 못했어. " + m.detail.substr(0, m.detail.find('\n'))); break; }
        } else if (!realDir(da)) { stop("'" + utf8(f.group) + "' 이름의 파일·바로 가기가 있어서 그 폴더로 옮길 수 없어."); break; }
        const Id id = idOf(from);
        if (!id.ok || id.dir) { stop("없어졌어."); break; }
        if (id.size != f.size || id.written != f.written) { stop("그사이 바뀌어서 옮기지 않았어."); break; }
        std::wstring to;
        for (int n = 1; n < 1000 && to.empty(); ++n) if (!taken(dir + L"\\" + numbered(f.name, n))) to = dir + L"\\" + numbered(f.name, n);
        if (to.empty()) { stop("같은 이름이 너무 많아서 옮기지 않았어."); break; }
        log.moves.push_back({from, to, id.vol, id.id, id.size, id.written});
        if (!saveLog(journal, log)) { stop("되돌리기 기록을 쓰지 못해서 옮기지 않았어."); break; }
        if (h.logged) h.logged(k);
        const pc::Done m = fx.move(from, to, false);  // 덮어쓰지 않는다. 그사이 같은 이름이 생겼으면 실패한다
        if (m.fail != pc::Failure::None) { stop(m.detail.substr(0, m.detail.find('\n'))); break; }
        ++d.moved;
        d.lines.push_back("✓ " + utf8(f.name) + " → " + utf8(f.group) + (files::baseName(to) == f.name ? "" : " (" + utf8(files::baseName(to)) + ")"));
    }
    return d;
}

// ---- 되돌리기 ----
struct Back {
    bool none = false;            // 되돌릴 정리가 없다
    std::string fail;             // 기록을 못 읽음·기간 지남
    std::string stopped;
    size_t restored = 0, already = 0;
    std::vector<std::string> problems;  // 그대로 둔 파일과 까닭(파일 이름 있음)
};
inline Back undo(files::FileExecutor& fx, const std::filesystem::path& journal, long long now, const std::function<std::string(size_t, size_t)>& before = {}) {
    Back b;
    std::string plain; Log log;
    const memfile::Read r = journal.empty() ? memfile::Read::None : memfile::readFile(journal, kMaxLogBytes, plain);
    if (r == memfile::Read::None) { b.none = true; return b; }
    if (r == memfile::Read::Broken || !readLog(plain, log)) { b.fail = "되돌리기 기록을 읽지 못해서 아무것도 옮기지 않았어. 기록은 그대로 뒀어."; return b; }
    if (now - log.at > kKeepSec) { b.fail = "정리한 지 7일이 지나서 되돌리지 않아."; return b; }
    for (size_t k = 0; k < log.moves.size(); ++k) {
        const Moved& m = log.moves[log.moves.size() - 1 - k];  // 나중에 옮긴 것부터
        if (before) if (std::string why = before(k, log.moves.size()); !why.empty()) { b.stopped = why; break; }
        const std::string name = utf8(files::baseName(m.from));
        const Id at = idOf(m.to);
        if (!at.ok) {
            if (same(idOf(m.from), m)) ++b.already;  // 옮기기 전에 꺼졌거나 이미 되돌렸다
            else b.problems.push_back(name + " — 옮긴 자리에 없어서(지워졌거나 다른 곳으로 옮겨져서) 건드리지 않았어.");
            continue;
        }
        if (!same(at, m)) { b.problems.push_back(name + " — 옮긴 뒤 바뀐 파일이라 그대로 뒀어."); continue; }
        if (taken(m.from)) { b.problems.push_back(name + " — 원래 자리에 같은 이름이 있어서 덮어쓰지 않았어."); continue; }
        const pc::Done d = fx.move(m.to, m.from, false);
        if (d.fail != pc::Failure::None) b.problems.push_back(name + " — " + d.detail.substr(0, d.detail.find('\n')));
        else ++b.restored;
    }
    if (b.stopped.empty()) for (size_t k = log.dirs.size(); k-- > 0;) RemoveDirectoryW(log.dirs[k].c_str());  // 정리가 만든 폴더만, 비어 있을 때만 없어진다
    if (b.stopped.empty() && b.problems.empty()) DeleteFileW(journal.c_str());  // 다 끝났다. 남은 것이 있으면 다시 되돌릴 수 있게 둔다
    return b;
}
// 지금 되돌릴 수 있는 정리가 있는가(새로 정리하면 이 기록은 바뀐다)
inline bool pending(const std::filesystem::path& journal, long long now) {
    std::string plain; Log log;
    return !journal.empty() && memfile::readFile(journal, kMaxLogBytes, plain) == memfile::Read::Ok && readLog(plain, log) && now - log.at <= kKeepSec && !log.moves.empty();
}

}  // namespace tidy
