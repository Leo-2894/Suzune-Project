#pragma once
// 이 PC 의 앱 실행·창 전면화 실행기(Issue #121 ②). 무엇을 언제 실행해도 되는지는 tasks.hpp(TaskBook)가 정하고, 이 파일은 찾기·실행·확인만 한다.
// - 앱 실행: 시작 메뉴(사용자 계정과 모든 사용자, Windows 의 AppsFolder)에 등록된 앱만. 인자·파일·주소 없이 앱만 연다.
//   실행 파일(.exe)이 아닌 항목(인터넷 바로 가기·문서), 제거 프로그램, 관리자 권한을 요구하는 앱, 스즈네 자신은 목록에서 뺀다.
// - 창 전면화: 지금 열린 일반 창(보이고, 제목이 있고, 소유 창이 아닌 창). 스즈네 창과 관리자 권한으로 실행 중인 창은 뺀다.
// - 성공은 실제 상태로만 본다: 앱 실행은 그 앱의 창이 새로 생겼거나 앞에 왔을 때, 창 전면화는 그 창이 실제로 앞에 왔을 때.
// 이름 비교는 표시 이름(Windows 언어에 따라 다름)과 줄임말 표(kNames)를 함께 본다. 그래서 "메모장"은 한국어 Windows 의 "메모장"과 영어 Windows 의 "Notepad"를 모두 찾는다.
#include <windows.h>
#include <shlobj.h>
#include <shobjidl.h>
#include <dwmapi.h>
#include <appmodel.h>
#include <userenv.h>
#include <uiautomation.h>
#include <propsys.h>
#include <tlhelp32.h>
#include <wrl/client.h>
#include <algorithm>
#include <chrono>
#include <functional>
#include <map>
#include <mutex>
#include <set>
#include <sstream>
#include <string>
#include <thread>
#include <vector>
#include "tasks.hpp"

namespace pcwin {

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
inline std::wstring lowerW(std::wstring s) { CharLowerBuffW(s.data(), static_cast<DWORD>(s.size())); return s; }
inline std::string clip(const std::string& s, size_t bytes) {  // UTF-8 글자 중간에서 자르지 않는다
    if (s.size() <= bytes) return s;
    size_t n = bytes;
    while (n > 0 && (static_cast<unsigned char>(s[n]) & 0xC0) == 0x80) --n;
    return s.substr(0, n) + "…";
}

using pc::kNames; using pc::Name;  // 이름 표는 승인 판정도 써서 tasks.hpp 에 있다

// 찾을 말들: 사용자가 쓴 말과, 그 말이 표의 한 줄에 있으면 그 줄의 모든 말.
inline std::vector<std::string> keysFor(const std::string& words) {
    std::string w = pc::squash(words);
    for (const char* tail : {"앱", "창", "프로그램"}) {  // "크롬 창", "메모장 앱"
        const std::string t(tail);
        if (w.size() > t.size() && w.compare(w.size() - t.size(), t.size(), t) == 0) { w.resize(w.size() - t.size()); break; }
    }
    std::vector<std::string> keys;
    if (w.empty()) return keys;
    keys.push_back(w);
    for (const Name& n : kNames())
        if (std::any_of(n.words.begin(), n.words.end(), [&](const char* x) { return w == x; }))
            for (const char* x : n.words) if (w != x) keys.push_back(x);
    return keys;
}

// 시작 메뉴의 앱 하나.
struct App {
    std::string name;      // 표시 이름(UTF-8)
    std::wstring id;       // AppsFolder 의 파싱 이름(패키지 앱은 AppUserModelID)
    std::wstring exe;      // 일반 앱의 실행 파일(패키지 앱은 비어 있음)
    bool packaged = false;
    std::wstring args;     // 바로 가기의 인자(시작 메뉴가 여는 그대로 연다. 웹 앱·시작기 앱은 인자가 있어야 그 앱이 뜬다)
};
inline std::string appPath(const App& a) { return a.packaged ? "package:" + utf8(a.id) : utf8(a.exe); }

// 앱 후보를 고른다. 표시 이름이 찾는 말과 같으면 그것만, 아니면 찾는 말이 이름에 들어 있는 앱들(sameOnly 면 없음).
inline std::vector<App> matchKeys(const std::vector<std::string>& keys, const std::vector<App>& apps, bool sameOnly) {
    std::vector<App> exact, partial;
    for (const App& a : apps) {
        const std::string n = pc::squash(a.name);
        bool same = false, part = false;
        for (const auto& k : keys) {
            if (n == k) same = true;
            else if (!sameOnly && k.size() >= 3 && n.find(k) != std::string::npos) part = true;
        }
        if (same) exact.push_back(a); else if (part) partial.push_back(a);
    }
    std::vector<App>& out = exact.empty() ? partial : exact;
    std::stable_sort(out.begin(), out.end(), [](const App& a, const App& b) { return a.name.size() < b.name.size(); });  // 짧은 이름(본 앱)이 먼저
    std::vector<App> unique;
    for (const App& a : out)
        if (std::none_of(unique.begin(), unique.end(), [&](const App& u) { return appPath(u) == appPath(a) && u.args == a.args; })) unique.push_back(a);  // 같은 실행 파일이라도 인자가 다르면 다른 앱이다
    return unique;
}
// 이름으로 앱 후보를 고른다(순수 함수, 시험 대상).
inline std::vector<App> matchApps(const std::string& words, const std::vector<App>& apps) { return matchKeys(keysFor(words), apps, false); }

using pc::Site; using pc::kSites;  // 사이트 표는 승인 판정도 써서 tasks.hpp 에 있다
// 이름이 표와 정확히 같을 때만(빈칸·대소문자 무시). 아니면 nullptr
inline const Site* siteFor(const std::string& words) {
    const std::string w = pc::squash(words);
    for (const Site& s : kSites()) for (const char* x : s.words) if (w == x) return &s;
    return nullptr;
}
// 앱 실행의 대상: 시작 메뉴의 앱이 먼저, 없으면 사이트(경로 "site:주소"). 순수 함수, 시험 대상
// 사이트 표의 이름이면 같은 줄의 이름과 정확히 같은 앱만 본다: "네이버 웨일"은 네이버가 아니고 "YouTube"는 유튜브다
// 대상이 "말한 이름 > 원래 이름"이면(#155 §5) 말한 이름으로 먼저 찾고, 없으면 원래 이름으로 시작 메뉴에서 찾는다. 원래 이름은 모델이 적은 것이라 정확히 같은 앱 하나일 때만 바로 켜고, 나머지는 묻는다(unsure)
inline bool undoing(const std::string& name) { const std::string n = pc::squash(name); for (const char* k : {"제거", "삭제", "초기화", "uninstall", "reset"}) if (n.find(k) != std::string::npos) return true; return false; }
inline pc::Found launchTargets(const std::string& words, const std::vector<App>& apps, const std::function<bool(const std::wstring&)>& needsAdmin) {
    if (const size_t gt = words.find('>'); gt != std::string::npos) {
        const std::string real = pc::squash(words.substr(gt + 1));
        pc::Found f = launchTargets(pc::saidName(words), apps, needsAdmin);
        if (real.empty() || f.fail == pc::Failure::NoPermission || pc::opensSite(pc::Action::Launch, f)) return f;
        std::vector<App> hits = matchKeys({real}, apps, false);
        if (hits.empty() && real.size() >= 4) for (const App& a : apps) if (const std::string n = pc::squash(a.name); n.size() >= 4 && real.find(n) != std::string::npos) hits.push_back(a);  // 모델이 회사 이름까지 적었다("Microsoft Excel")
        const bool same = hits.size() == 1 && pc::squash(hits[0].name) == real;
        if (f.fail == pc::Failure::None) {  // 말한 이름이 일부만 같은 앱 하나인데 원래 이름과 꼭 같은 앱이 따로 있으면 어느 것인지 모른다: 둘을 보이고 묻는다
            const auto keys = keysFor(pc::saidName(words));
            if (!same || f.items.size() != 1 || f.items[0].path == appPath(hits[0]) || std::find(keys.begin(), keys.end(), pc::squash(f.items[0].label)) != keys.end()) return f;
        }
        if (hits.empty()) return f;
        pc::Found g; for (const App& x : hits) if (x.packaged || !needsAdmin(x.exe)) g.items.push_back({x.name, appPath(x), "", 0, 0, "", false, !same || undoing(x.name)});
        if (g.items.empty()) return {pc::Failure::NoPermission, "관리자 권한이 필요한 앱이라 열지 않아.", {}};
        if (f.fail == pc::Failure::None) g.items.push_back(f.items[0]);
        return g;
    }
    const Site* s = siteFor(words);
    const auto hits = s ? matchKeys({s->words.begin(), s->words.end()}, apps, true) : matchApps(words, apps);
    if (hits.empty()) {
        if (s) return {pc::Failure::None, "", {pc::Target{s->name, std::string("site:") + s->url, "", 0, 0}}};
        pc::Found none{pc::Failure::NoTarget, "시작 메뉴에서 그 이름의 앱을 찾지 못했어.", {}};  // 문장 부호만 다른 앱은 켜지 않고 이름만 알린다(pc::fitApp 이 앱을 말했는지 볼 때 쓴다)
        for (const App& x : apps) if (pc::bareSame(x.name, words)) none.items.push_back({x.name, appPath(x), "", 0, 0});
        return none;
    }
    pc::Found f;
    const std::vector<std::string> keys = s ? std::vector<std::string>(s->words.begin(), s->words.end()) : keysFor(words);
    for (const App& x : hits) if (x.packaged || !needsAdmin(x.exe)) f.items.push_back({x.name, appPath(x), "", 0, 0, "", false, false, undoing(x.name) || std::find(keys.begin(), keys.end(), pc::squash(x.name)) == keys.end()});
    if (f.items.empty()) return {pc::Failure::NoPermission, "관리자 권한이 필요한 앱이라 열지 않아.", {}};
    return f;
}

// 이 항목이 여는 것이 실행 파일 key(소문자 경로)인가. 시작기(Update.exe)로 여는 앱은 인자에 적힌 실행 파일로, 스토어 앱은 key 가 든 패키지 폴더로 본다. 둘 다 없으면 항목의 이름이 그 파일의 이름과 같을 때만이다("Discord"와 discord.exe)
inline bool opensFile(const App& x, const std::string& key) {
    const std::string file = key.substr(key.find_last_of("\\/") + 1), stem = file.substr(0, file.rfind('.'));
    if (x.packaged) { const std::string id = pc::lowerAscii(utf8(x.id)); const size_t cut = id.find('_'); return cut != std::string::npos && key.find("\\" + id.substr(0, cut) + "_") != std::string::npos; }
    static const std::regex exe("([^ \"\\\\/=]+\\.exe)"); std::smatch m; const std::string args = pc::lowerAscii(utf8(x.args));
    if (std::regex_search(args, m, exe)) return m[1].str() == file;
    return pc::squash(pc::lowerAscii(x.name)) == stem;
}
// 알림 온 앱(실행 파일 key)을 켤 시작 메뉴 항목(#159). 그 앱 하나로 정해질 때만이다: 그 파일을 인자 없이 여는 항목이 하나이거나, 그 파일의 항목이 없는 표의 메신저(messenger)이고 이름이 꼭 같은 항목이 하나
// calls: 그 메신저를 부르는 다른 이름("LINE"). editions: 같은 이름을 쓰는 실행 파일이 여럿인 메신저(디스코드와 그 시험판, 옛 팀즈와 새 팀즈)다. 이때는 그 항목이 깜빡인 판을 여는 것이 분명해야 한다
inline std::optional<pc::Target> alertApp(const std::vector<App>& apps, const std::string& key, const std::string& messenger, const std::function<bool(const std::wstring&)>& needsAdmin, const std::vector<std::string>& calls = {}, bool editions = false) {
    bool known = false; std::vector<App> own;
    for (const App& x : apps) if (!x.packaged && pc::lowerAscii(utf8(x.exe)) == key) {
        known = true;
        if (x.args.empty() && !undoing(x.name) && std::none_of(own.begin(), own.end(), [&](const App& o) { return o.name == x.name; })) own.push_back(x);
    }
    if (known) {
        if (own.size() != 1) return std::nullopt;
        for (const App& x : apps) if (x.name == own[0].name && !x.packaged && pc::lowerAscii(utf8(x.exe)) == key && !x.args.empty()) return std::nullopt;  // 켜기(launch)는 이름과 파일로 항목을 다시 찾아 그 인자를 쓴다
        return pc::Target{own[0].name, appPath(own[0]), "", 0, 0};
    }
    if (messenger.empty()) return std::nullopt;
    std::vector<std::string> names = {messenger}; names.insert(names.end(), calls.begin(), calls.end());
    std::vector<pc::Target> hits;
    for (const std::string& n : names) {
        const pc::Found f = launchTargets(n, apps, needsAdmin); if (f.fail != pc::Failure::None || pc::opensSite(pc::Action::Launch, f) || f.items[0].partly) continue;  // 꼭 같은 이름이 있으면 그것만 온다
        if (f.items.size() != 1 || f.items[0].unsure) return std::nullopt;
        if (hits.empty() || hits[0].label != f.items[0].label || hits[0].path != f.items[0].path) hits.push_back(f.items[0]);
    }
    if (hits.size() != 1) return std::nullopt;
    if (editions) for (const App& x : apps) if (x.name == hits[0].label && appPath(x) == hits[0].path && !opensFile(x, key)) return std::nullopt;
    return hits[0];
}

// 지금 열린 창 하나.
struct Win {
    unsigned long long handle = 0;
    unsigned long pid = 0;
    std::string title;     // 창 제목(UTF-8)
    std::string exe;       // 실행 파일 이름(확장자 없이, 소문자)
    bool elevated = false; // 관리자 권한으로 실행 중(스즈네가 다룰 수 없다)
};

// 이름으로 창 후보를 고른다(순수 함수, 시험 대상). 창 제목에 찾는 말이 들어 있거나 실행 파일 이름이 찾는 말과 같은 창.
inline std::vector<Win> matchWindows(const std::string& words, const std::vector<Win>& wins) {
    const auto keys = keysFor(words);
    std::vector<Win> out;
    if (words.rfind("window:", 0) == 0) {  // 앞 단계가 확인한 바로 그 창(pc::windowRef)
        for (const Win& w : wins) if (words == pc::windowRef({"", "", "", w.pid, w.handle})) out.push_back(w);
        return out;
    }
    for (const Win& w : wins) {
        const std::string t = pc::squash(w.title);
        for (const auto& k : keys)
            if ((k.size() >= 3 && t.find(k) != std::string::npos) || w.exe == k) { out.push_back(w); break; }
    }
    return out;
}
inline std::string knownName(const std::string& exe) {  // 이름 표의 첫 이름, 없으면 실행 파일 이름
    for (const Name& n : kNames()) for (const char* x : n.words) if (exe == x) return n.words[0];
    return exe;
}
// 승인 칸에 보이는 이름은 "창 제목 (앱 이름)"이다(U-4). app 은 시작 메뉴의 이름(appName)
inline pc::Target windowTarget(const Win& w, const std::string& app = {}) {
    return {clip(w.title, 80) + " (" + (app.empty() ? knownName(w.exe) : app) + ")", "", clip(w.title, 200), w.pid, w.handle};
}

// ---- 창 읽기(Issue #121 ③) ----
constexpr size_t kMaxScreenBytes = 6000;  // 한 번에 읽는 글의 상한(UTF-8). 넘으면 자른다
// 읽은 조각을 줄로 잇는다. 빈 조각과 바로 앞과 같은 조각은 버리고, 상한에서 UTF-8 문자 중간을 자르지 않는다. 다 찼으면 false.
inline bool appendText(std::string& out, std::string s, size_t cap = kMaxScreenBytes) {
    const size_t a = s.find_first_not_of(" \t\r\n"), b = s.find_last_not_of(" \t\r\n");
    if (a == std::string::npos) return out.size() < cap;
    s = s.substr(a, b - a + 1);
    const size_t last = out.rfind('\n', out.size() ? out.size() - 1 : 0);
    if (out.compare(last == std::string::npos ? 0 : last + 1, std::string::npos, s) == 0) return out.size() < cap;
    if (!out.empty()) s = "\n" + s;
    if (out.size() + s.size() > cap) {
        size_t n = cap - out.size();
        while (n > 0 && (static_cast<unsigned char>(s[n]) & 0xC0) == 0x80) --n;
        out += s.substr(0, n);
        return false;
    }
    out += s;
    return out.size() < cap;
}
// 화면 자료 글: 앱·제목 머리와 본문. 대화 호출에 그대로 들어간다(chat.hpp kScreenNote 가 앞에 붙는다).
inline std::string screenMaterial(const std::string& exe, const std::string& title, const std::string& text) {
    return "앱: " + exe + "\n창 제목: " + clip(title, 200) + "\n---\n" + text;
}

// ---- Windows 에서 읽고 실행하는 부분 ----

struct ComScope {
    HRESULT hr;
    ComScope() : hr(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED)) {}
    ~ComScope() { if (SUCCEEDED(hr)) CoUninitialize(); }
};

// 실행 파일의 매니페스트가 관리자 권한을 요구하는가(requireAdministrator·highestAvailable, 또는 작업 관리자처럼 스스로 높이는 autoElevate). 그런 앱은 관리자 권한으로 돌아서 열지 않는다.
inline bool needsAdmin(const std::wstring& exe) {
    HMODULE m = LoadLibraryExW(exe.c_str(), nullptr, LOAD_LIBRARY_AS_DATAFILE | LOAD_LIBRARY_AS_IMAGE_RESOURCE);
    if (!m) return false;
    bool admin = false;
    if (HRSRC r = FindResourceW(m, MAKEINTRESOURCEW(1), MAKEINTRESOURCEW(24))) {  // 24 = RT_MANIFEST
        if (HGLOBAL g = LoadResource(m, r)) {
            const char* p = static_cast<const char*>(LockResource(g));
            const std::string text(p ? p : "", p ? SizeofResource(m, r) : 0);
            admin = text.find("requireAdministrator") != std::string::npos || text.find("highestAvailable") != std::string::npos || text.find("autoElevate>true") != std::string::npos || text.find("autoElevate>True") != std::string::npos;
        }
    }
    FreeLibrary(m);
    return admin;
}

inline std::wstring ownExe() { wchar_t b[MAX_PATH * 4]; const DWORD n = GetModuleFileNameW(nullptr, b, MAX_PATH * 4); return lowerW(std::wstring(b, n)); }

// AppsFolder 의 "{알려진 폴더 GUID}\경로" 꼴 파싱 이름을 실제 경로로 바꾼다.
inline std::wstring knownFolderPath(const std::wstring& id) {
    if (id.size() < 39 || id[0] != L'{' || id[37] != L'}') return id;
    GUID g{};
    if (FAILED(CLSIDFromString(id.substr(0, 38).c_str(), &g))) return id;
    PWSTR base = nullptr;
    if (FAILED(SHGetKnownFolderPath(g, KF_FLAG_DEFAULT, nullptr, &base))) return id;
    std::wstring out = std::wstring(base) + id.substr(38);
    CoTaskMemFree(base);
    return out;
}

inline bool endsWithI(const std::wstring& s, const wchar_t* tail) {
    const std::wstring t = lowerW(tail), l = lowerW(s);
    return l.size() >= t.size() && l.compare(l.size() - t.size(), t.size(), t) == 0;
}

// 시작 메뉴의 앱 목록. 실행 파일이 아닌 항목, 제거 프로그램, 스즈네 자신은 뺀다. 관리자 권한 판정은 후보에만 한다(파일을 여는 비용).
inline std::vector<App> startApps() {
    using Microsoft::WRL::ComPtr;
    ComScope com;
    std::vector<App> apps;
    ComPtr<IShellItem> folder;
    if (FAILED(SHGetKnownFolderItem(FOLDERID_AppsFolder, KF_FLAG_DEFAULT, nullptr, IID_PPV_ARGS(&folder)))) return apps;
    ComPtr<IEnumShellItems> items;
    if (FAILED(folder->BindToHandler(nullptr, BHID_EnumItems, IID_PPV_ARGS(&items)))) return apps;
    static const PROPERTYKEY kTarget = {{0xB9B4B3FC, 0x2B51, 0x4A42, {0xB5, 0xD8, 0x32, 0x41, 0x46, 0xAF, 0xCF, 0x25}}, 2};  // System.Link.TargetParsingPath
    static const PROPERTYKEY kArgs = {{0x436F2667, 0x14E2, 0x4FEB, {0xB3, 0x0A, 0x14, 0x6C, 0x53, 0xB5, 0xB6, 0x74}}, 100};  // System.Link.Arguments
    const std::wstring self = ownExe();
    ComPtr<IShellItem> item;
    while (items->Next(1, &item, nullptr) == S_OK) {
        PWSTR name = nullptr, id = nullptr;
        App a;
        if (SUCCEEDED(item->GetDisplayName(SIGDN_NORMALDISPLAY, &name))) { a.name = utf8(name); CoTaskMemFree(name); }
        if (SUCCEEDED(item->GetDisplayName(SIGDN_PARENTRELATIVEPARSING, &id))) { a.id = id; CoTaskMemFree(id); }
        std::wstring exe;
        ComPtr<IShellItem2> two;  // 바로 가기의 대상 경로는 IShellItem2 의 속성으로 읽는다
        if (SUCCEEDED(item.As(&two))) {
            PWSTR target = nullptr;
            if (SUCCEEDED(two->GetString(kTarget, &target)) && target) { exe = target; CoTaskMemFree(target); }
            PWSTR args = nullptr;
            if (SUCCEEDED(two->GetString(kArgs, &args)) && args) { a.args = args; CoTaskMemFree(args); }
        }
        two.Reset(); item.Reset();
        if (a.name.empty() || a.id.empty()) continue;
        const std::string low = pc::squash(a.name);
        if (low.find("uninstall") != std::string::npos || low.find("제거") != std::string::npos || low.find("언인스톨") != std::string::npos) continue;
        if (a.id.find(L'!') != std::wstring::npos) { a.packaged = true; apps.push_back(a); continue; }
        if (exe.empty()) exe = knownFolderPath(a.id);
        if (!endsWithI(exe, L".exe") || GetFileAttributesW(exe.c_str()) == INVALID_FILE_ATTRIBUTES) continue;  // 문서·주소·없는 파일은 앱이 아니다
        if (lowerW(exe) == self) continue;
        a.exe = exe;
        apps.push_back(a);
    }
    return apps;
}

inline std::wstring processPath(HANDLE p) {
    wchar_t b[MAX_PATH * 4]; DWORD n = MAX_PATH * 4;
    return QueryFullProcessImageNameW(p, 0, b, &n) ? std::wstring(b, n) : std::wstring();
}
inline std::wstring packageFamily(HANDLE p) {
    wchar_t b[PACKAGE_FAMILY_NAME_MAX_LENGTH + 1]; UINT32 n = PACKAGE_FAMILY_NAME_MAX_LENGTH + 1;
    return GetPackageFamilyName(p, &n, b) == ERROR_SUCCESS ? std::wstring(b) : std::wstring();
}
inline bool elevated(HANDLE p) {
    HANDLE token = nullptr;
    if (!OpenProcessToken(p, TOKEN_QUERY, &token)) return false;
    TOKEN_ELEVATION e{}; DWORD n = 0;
    const bool up = GetTokenInformation(token, TokenElevation, &e, sizeof(e), &n) && e.TokenIsElevated;
    CloseHandle(token);
    return up;
}
inline bool selfElevated() { return elevated(GetCurrentProcess()); }

inline bool cloaked(HWND h) { DWORD c = 0; return SUCCEEDED(DwmGetWindowAttribute(h, DWMWA_CLOAKED, &c, sizeof(c))) && c; }  // 다른 가상 데스크톱에 있거나 그려지지 않는 창
inline bool normalWindow(HWND h) {
    if (!IsWindowVisible(h) || GetWindow(h, GW_OWNER) || (GetWindowLongW(h, GWL_EXSTYLE) & WS_EX_TOOLWINDOW)) return false;
    return !cloaked(h) && GetWindowTextLengthW(h) > 0;
}

// 창이 완전히 가려졌는가(최소화와 다른 가상 데스크톱 포함). 크롬·엣지가 그리기를 멈추는 기준을 그대로 따른다(Chromium native_window_occlusion_tracker_win.cc, hwnd_util.cc):
// 위에 있는 불투명한 창들이 화면 안의 자리를 다 덮어야 가려진 것이고, 조금이라도 남으면 아니다. 비치는 창, 클릭이 지나가는 창, 도구 창, 다른 데스크톱의 창은 세지 않는다.
// 스즈네 창도 똑같이 센다: 대화 창은 정말로 덮고, 캐릭터 창은 비치는 도구 창이라 빠진다
inline bool uncovered(const RECT& me, const std::vector<RECT>& above) {
    HRGN left = CreateRectRgnIndirect(&me); int kind = IsRectEmpty(&me) ? NULLREGION : SIMPLEREGION;
    for (const RECT& r : above) { HRGN x = CreateRectRgnIndirect(&r); kind = CombineRgn(left, left, x, RGN_DIFF); DeleteObject(x); if (kind == NULLREGION) break; }
    DeleteObject(left);
    return kind != NULLREGION;
}
inline bool opaque(HWND h) {
    if (!IsWindowVisible(h) || IsIconic(h)) return false;
    const LONG ex = GetWindowLongW(h, GWL_EXSTYLE); wchar_t cls[64] = L""; BYTE alpha = 255; DWORD flags = 0; RECT box;
    if (ex & WS_EX_TRANSPARENT) return false;
    if ((ex & WS_EX_TOOLWINDOW) && (GetClassNameW(h, cls, 64), std::wstring(cls) != L"Shell_TrayWnd")) return false;
    if ((ex & WS_EX_LAYERED) && (!GetLayeredWindowAttributes(h, nullptr, &alpha, &flags) || (flags & LWA_COLORKEY) || ((flags & LWA_ALPHA) && alpha < 255))) return false;
    return GetWindowRgnBox(h, &box) != COMPLEXREGION && !cloaked(h);
}
inline bool buried(HWND h) {
    if (!IsWindow(h)) return false;
    if (IsIconic(h) || cloaked(h)) return true;
    struct Ctx { HWND me; bool found; std::vector<RECT> above; } c{h, false, {}};
    EnumWindows([](HWND x, LPARAM l) -> BOOL {  // 위에 있는 창부터 온다
        Ctx& o = *reinterpret_cast<Ctx*>(l); RECT r;
        if (x == o.me) { o.found = true; return FALSE; }
        if (opaque(x) && GetWindowRect(x, &r)) o.above.push_back(r);
        return TRUE;
    }, reinterpret_cast<LPARAM>(&c));
    const int x = GetSystemMetrics(SM_XVIRTUALSCREEN), y = GetSystemMetrics(SM_YVIRTUALSCREEN);
    const RECT screen{x, y, x + GetSystemMetrics(SM_CXVIRTUALSCREEN), y + GetSystemMetrics(SM_CYVIRTUALSCREEN)}; RECT me, in;
    if (!c.found || !GetWindowRect(h, &me)) return false;
    return !IntersectRect(&in, &me, &screen) || !uncovered(in, c.above);
}

struct WinInfo { Win w; std::wstring path, family; };
inline std::vector<WinInfo> openWindows() {
    std::vector<HWND> hs;
    EnumWindows([](HWND h, LPARAM l) -> BOOL { reinterpret_cast<std::vector<HWND>*>(l)->push_back(h); return TRUE; }, reinterpret_cast<LPARAM>(&hs));
    const DWORD me = GetCurrentProcessId();
    const bool meUp = selfElevated();
    std::vector<WinInfo> out;
    for (HWND h : hs) {
        if (!normalWindow(h)) continue;
        WinInfo i;
        DWORD pid = 0; GetWindowThreadProcessId(h, &pid);
        if (pid == me) continue;  // 스즈네 창
        wchar_t t[512]; const int n = GetWindowTextW(h, t, 512);
        i.w.handle = reinterpret_cast<unsigned long long>(h); i.w.pid = pid; i.w.title = utf8(std::wstring(t, static_cast<size_t>(n)));
        if (HANDLE p = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid)) {
            i.path = processPath(p); i.family = packageFamily(p);
            i.w.elevated = !meUp && elevated(p);
            CloseHandle(p);
        } else i.w.elevated = true;  // 열어 보지도 못하는 프로세스(시스템·보호 프로세스)는 다루지 않는다
        std::wstring base = i.path.substr(i.path.find_last_of(L"\\/") + 1);
        if (endsWithI(base, L".exe")) base.resize(base.size() - 4);
        i.w.exe = pc::squash(utf8(lowerW(base)));
        out.push_back(i);
    }
    return out;
}

// 실행한 앱의 창인가: 같은 실행 파일, 같은 패키지, 또는 UWP 틀 창(ApplicationFrameHost)의 제목이 앱 이름을 담는다.
inline bool belongs(const WinInfo& i, const pc::Target& t) {
    if (t.path.rfind("package:", 0) == 0) {
        const std::wstring aumid = wide(t.path.substr(8)), family = aumid.substr(0, aumid.find(L'!'));
        if (!i.family.empty() && lowerW(i.family) == lowerW(family)) return true;
        return i.w.exe == "applicationframehost" && pc::squash(i.w.title).find(pc::squash(t.label)) != std::string::npos;
    }
    return !i.path.empty() && lowerW(i.path) == lowerW(wide(t.path));
}

// 말한 이름과 꼭 같은 앱의 창인가, 그런 앱이 없으면 원래 이름과 꼭 같은 앱의 창인가(#175). 제목에 그 이름이 들었을 뿐인 다른 앱의 창은 아니다
inline bool ownWindow(const WinInfo& i, const std::string& said, const std::string& real, const std::vector<App>& menu) {
    std::vector<App> apps = matchKeys(keysFor(said), menu, true); if (apps.empty()) apps = matchKeys({pc::squash(real)}, menu, true);
    return std::any_of(apps.begin(), apps.end(), [&](const App& x) { return belongs(i, {x.name, appPath(x), "", 0, 0}); });
}

// 프로세스 p 가 켠 프로세스 root 의 자손인가(순수 함수). parent 는 프로세스 → 부모, born 은 켠 뒤에 생긴 프로세스인가.
// 켠 뒤에 생긴 프로세스만 따라 올라간다: 켜기 전부터 있던 프로세스(번호가 다시 쓰인 것 포함)는 자손이 아니다. 시작기가 먼저 끝나도 자식의 부모 번호는 남는다
inline bool descends(unsigned long p, unsigned long root, const std::map<unsigned long, unsigned long>& parent, const std::function<bool(unsigned long)>& born) {
    for (int depth = 0; depth < 8 && p; ++depth) {
        if (p == root) return true;
        if (!born(p)) return false;
        const auto it = parent.find(p);
        if (it == parent.end()) return false;
        p = it->second;
    }
    return false;
}

// 켠 앱의 창인가(순수 함수). 같은 앱(belongs)이거나, 창이 밝힌 앱 ID 가 시작 메뉴 항목의 ID 와 같으면 된다.
// 켠 뒤 새로 생긴 창이면 켠 프로세스나 그 자손(kin)의 창도 된다(시작기가 다른 실행 파일을 띄우는 앱). 켜기 전부터 있던 창은 자손이라는 이유로 잡지 않는다
inline bool launchedWindow(const WinInfo& i, const pc::Target& t, const std::wstring& appId, bool fresh, bool kin, const std::wstring& winAppId = L"") {
    if (belongs(i, t)) return true;
    if (!appId.empty() && !winAppId.empty() && lowerW(appId) == lowerW(winAppId)) return true;
    return fresh && kin;
}

// 창이 스스로 밝힌 앱 ID(System.AppUserModel.ID). 없으면 빈 문자열
inline std::wstring windowAppId(HWND h) {
    Microsoft::WRL::ComPtr<IPropertyStore> store;
    if (FAILED(SHGetPropertyStoreForWindow(h, IID_PPV_ARGS(&store)))) return L"";
    static const PROPERTYKEY kId = {{0x9F4C2855, 0x9F79, 0x4B39, {0xA8, 0xD0, 0xE1, 0xD4, 0x2D, 0xE1, 0xD5, 0xF3}}, 5};  // System.AppUserModel.ID
    PROPVARIANT v; PropVariantInit(&v);
    std::wstring out;
    if (SUCCEEDED(store->GetValue(kId, &v)) && v.vt == VT_LPWSTR && v.pwszVal) out = v.pwszVal;
    PropVariantClear(&v);
    return out;
}
// 창 프로세스가 since 뒤에 켠 root 의 자손인가(지금 프로세스 표로)
inline bool launchedBy(unsigned long p, unsigned long root, const FILETIME& since) {
    if (!root) return false;
    std::map<unsigned long, unsigned long> parent;
    const HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snap == INVALID_HANDLE_VALUE) return false;
    PROCESSENTRY32W e{}; e.dwSize = sizeof(e);
    for (BOOL ok = Process32FirstW(snap, &e); ok; ok = Process32NextW(snap, &e)) parent[e.th32ProcessID] = e.th32ParentProcessID;
    CloseHandle(snap);
    return descends(p, root, parent, [&since](unsigned long x) {
        const HANDLE h = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, x);
        if (!h) return false;
        FILETIME made{}, a{}, b{}, c{};
        const bool after = GetProcessTimes(h, &made, &a, &b, &c) && CompareFileTime(&made, &since) >= 0;
        CloseHandle(h);
        return after;
    });
}

// 사용자가 아는 앱 이름: 그 창의 시작 메뉴 이름(여럿이면 짧은 것), 없으면 이름 표. 이름 안의 괄호는 뗀다(say::windowName 이 마지막 괄호를 앱 이름으로 본다)
inline std::string appName(const WinInfo& i, const std::vector<App>& apps) {
    std::string best;
    for (const App& x : apps) if ((best.empty() || x.name.size() < best.size()) && belongs(i, {x.name, appPath(x), "", 0, 0})) best = x.name;
    best = best.substr(0, best.find(" ("));
    return best.empty() ? knownName(i.w.exe) : best;
}

// ---- 앱 완전히 끄기(#175) ----
struct Running { unsigned long pid = 0; std::wstring path, family; bool elevated = false; };
inline std::string stemOf(const std::wstring& path) { std::wstring b = lowerW(path.substr(path.find_last_of(L"\\/") + 1)); if (endsWithI(b, L".exe")) b.resize(b.size() - 4); return pc::squash(utf8(b)); }
inline bool ownedBy(const std::wstring& path, const std::wstring& family, const std::string& target) {  // target: Target::path 와 같은 꼴
    if (target.rfind("package:", 0) != 0) return !path.empty() && lowerW(path) == lowerW(wide(target));
    const std::wstring id = wide(target.substr(8)); return !family.empty() && lowerW(family) == lowerW(id.substr(0, id.find(L'!')));
}
// 여러 앱이 함께 쓰는 실행 파일과 Windows 의 것. 이름으로 골라도 그 앱 하나가 아니라서 끝내지 않는다
inline bool sharedHost(const std::wstring& path) {
    const std::string s = stemOf(path);
    for (const char* k : {"explorer", "applicationframehost", "svchost", "dwm", "rundll32", "dllhost", "conhost", "java", "javaw", "python", "pythonw", "node", "electron", "wscript", "cscript", "mshta", "msedgewebview2"}) if (s == k) return true;
    return false;
}
inline bool under(const std::wstring& path, const std::wstring& dir) { const std::wstring d = lowerW(dir) + L"\\"; return !dir.empty() && lowerW(path).compare(0, d.size(), d) == 0; }
// 끝내려는 프로그램에 남은 창 하나(#175). openWindows 는 다른 가상 데스크톱의 창, 제목이 없는 창, 숨은 창을 빼므로 끝내기 직전에는 이것으로 따로 본다
struct Remnant {
    bool visible = false;  // WS_VISIBLE. 다른 가상 데스크톱의 창도 그렇다
    bool framed = false;   // 제목 글이 있고, 제목 줄, 크기 조절 테두리, 최소화 단추 가운데 하나라도 있다
    bool asked = false;    // 우리가 닫기 요청을 보낸 창이다
    bool parked = false;   // 스토어 앱의 틀이나 속 창인데 어느 데스크톱에도 없다(잠든 앱)
};
// 이 창이 있으면 끝내지 않는가(순수 함수). 저장하지 않은 글이 있을 수 있는데 물을 틈을 주지 않았거나 아직 답을 못 받은 창이다.
// 숨은 창은 틀과 제목이 있으면 끝내지 않는다: 늘 그런 창을 두는 앱과 창을 숨겨 둔 앱을 가를 수 없다. 제목이 없는 숨은 창은 프로그램이 신호를 받으려고 두는 것이라 세지 않는다. 닫기 요청을 받고 스스로 숨은 창은 물을 틈이 있었으므로 끝낸다
inline bool holdsQuit(const Remnant& w) { return w.visible ? !w.parked : w.framed && !w.asked; }
inline std::vector<Remnant> remnants(const std::vector<Running>& procs, const pc::Target& t, const std::vector<HWND>& asked) {
    ComScope com; Microsoft::WRL::ComPtr<IVirtualDesktopManager> desks; CoCreateInstance(CLSID_VirtualDesktopManager, nullptr, CLSCTX_ALL, IID_PPV_ARGS(&desks));
    std::vector<HWND> hs; EnumWindows([](HWND h, LPARAM l) -> BOOL { reinterpret_cast<std::vector<HWND>*>(l)->push_back(h); return TRUE; }, reinterpret_cast<LPARAM>(&hs));
    std::vector<Remnant> out;
    for (HWND h : hs) {
        DWORD pid = 0; GetWindowThreadProcessId(h, &pid); wchar_t cls[64] = L""; GetClassNameW(h, cls, 64); const bool frame = std::wstring(cls) == L"ApplicationFrameWindow";
        // 스토어 앱의 틀 창은 다른 프로세스(ApplicationFrameHost)의 것이라 밝힌 앱 ID 로 잇는다
        if (std::none_of(procs.begin(), procs.end(), [&](const Running& r) { return r.pid == pid; }) && !(frame && t.path.rfind("package:", 0) == 0 && ownedBy(L"", [&] { const std::wstring id = windowAppId(h); return id.substr(0, id.find(L'!')); }(), t.path))) continue;
        Remnant r; const LONG style = GetWindowLongW(h, GWL_STYLE); GUID desk{};
        r.visible = (style & WS_VISIBLE) != 0; r.framed = GetWindowTextLengthW(h) > 0 && ((style & WS_CAPTION) == WS_CAPTION || (style & (WS_THICKFRAME | WS_MINIMIZEBOX))); r.asked = std::find(asked.begin(), asked.end(), h) != asked.end();
        r.parked = (frame || std::wstring(cls) == L"Windows.UI.Core.CoreWindow") && cloaked(h) && desks && SUCCEEDED(desks->GetWindowDesktopId(h, &desk)) && desk == GUID{};
        out.push_back(r);
    }
    return out;
}

// "계산기 > Calculator"가 가리키는 켜진 앱(순수 함수, 시험 대상). 시작 메뉴의 이름이나 실행 파일 이름으로만 고른다: 창 제목에 그 말이 들었다고 다른 앱의 문서 창을 닫지 않는다.
// 대상의 to 는 닫을 창들이다. 승인한 뒤 창이 늘거나 줄면 다시 묻는다
inline pc::Found quitTargets(const std::string& words, const std::vector<App>& menu, const std::vector<Running>& procs, const std::vector<WinInfo>& windows) {
    pc::Found f; bool shared = false, up = false;
    const auto add = [&](const std::string& label, const std::string& path) {
        if (std::any_of(f.items.begin(), f.items.end(), [&](const pc::Target& t) { return pc::lowerAscii(t.path) == pc::lowerAscii(path); })) return;
        bool on = false; for (const Running& r : procs) if (ownedBy(r.path, r.family, path)) { on = true; up = up || r.elevated; }
        if (!on) return;
        if (path.rfind("package:", 0) != 0 && sharedHost(wide(path))) { shared = true; return; }
        pc::Target t; t.path = path; int n = 0;
        for (const WinInfo& i : windows) if (belongs(i, {label, path, "", 0, 0})) { if (!n++) t.window = i.w.handle; t.to += (t.to.empty() ? "" : " ") + pc::windowRef({"", "", "", i.w.pid, i.w.handle}); }
        t.label = label + (n > 1 ? " (창 " + std::to_string(n) + "개)" : n ? "" : " (창 없이 켜져 있음)");
        f.items.push_back(t);
    };
    for (size_t p = 0; p <= words.size() && f.items.empty(); ) {
        const size_t q = (std::min)(words.find('>', p), words.size()); const std::string one = words.substr(p, q - p); p = q + 1;
        for (const App& a : matchApps(one, menu)) if (!undoing(a.name) && a.args.empty()) add(a.name, appPath(a));
        const auto keys = keysFor(one);
        if (f.items.empty()) for (const Running& r : procs) if (const std::string s = stemOf(r.path); !r.path.empty() && std::find(keys.begin(), keys.end(), s) != keys.end()) add(knownName(s), utf8(r.path));
    }
    if (up) return {pc::Failure::NoPermission, "관리자 권한으로 실행 중인 앱이라 끌 수 없어.", {}};
    if (f.items.empty()) return {pc::Failure::NoTarget, shared ? "Windows나 여러 앱이 함께 쓰는 프로그램이라 완전히 끄지 않아. 창을 닫는 건 할 수 있어." : "그 앱은 지금 켜져 있지 않아.", {}};
    f.why = "창을 모두 닫고, 뒤에 남은 프로그램까지 끝내. 저장할지 묻는 창이 뜨거나 보이지 않는 창이 남아 있으면 거기서 멈춰.";
    return f;
}
inline std::vector<Running> running() {  // 이 로그인 세션의 프로세스. 스즈네 자신은 뺀다
    std::vector<Running> out; const std::wstring self = ownExe(); const bool meUp = selfElevated(); DWORD mine = 0; ProcessIdToSessionId(GetCurrentProcessId(), &mine);
    const HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0); if (snap == INVALID_HANDLE_VALUE) return out;
    PROCESSENTRY32W e{}; e.dwSize = sizeof e;
    for (BOOL ok = Process32FirstW(snap, &e); ok; ok = Process32NextW(snap, &e)) {
        DWORD session = 0; if (!ProcessIdToSessionId(e.th32ProcessID, &session) || session != mine) continue;
        const HANDLE p = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, e.th32ProcessID); if (!p) continue;
        Running r{e.th32ProcessID, processPath(p), packageFamily(p), !meUp && elevated(p)}; CloseHandle(p);
        if (!r.path.empty() && lowerW(r.path) != self) out.push_back(r);
    }
    CloseHandle(snap); return out;
}

// 켜진 앱의 이름들(창마다 하나, 앞에 있는 창부터)로 답을 만든다(#175). 이름은 material 에만 넣는다: 화면의 안내 줄에만 보이고 모델과 /debug 로는 가지 않는다(pc::shownOnly)
inline pc::Done openApps(const std::vector<std::string>& windows) {
    std::vector<std::string> names; int unknown = 0;
    for (const std::string& n : windows) { if (n.empty() || n == "applicationframehost") ++unknown; else if (std::find(names.begin(), names.end(), n) == names.end()) names.push_back(n); }
    if (windows.empty()) return {pc::Failure::NoTarget, "창이 열린 앱이 없어."};
    std::string s; for (const std::string& n : names) s += (s.empty() ? "" : ", ") + n;
    if (unknown) s += (s.empty() ? "" : "\n") + std::string("이름을 알 수 없는 창 ") + std::to_string(unknown) + "개";
    pc::Done d = pc::told("켜진 앱 " + std::to_string(names.size()) + "개", "켜진 앱을 아래에 적어 뒀어. 창이 없는 앱은 빠져 있어."); d.material = s; return d;
}

// 스즈네가 앞으로 가져오려 했거나 켠 창. Windows 가 막으면 그 창을 작업 표시줄에서 몇 번 깜빡이게 하는데(CI 에서 잰 것: 약 1초마다 8번), 그것은 새 알림이 아니다. 지켜보기(#159)가 본다
struct Pulled { std::mutex m; std::map<HWND, ULONGLONG> until; int launching = 0; };
inline Pulled& pulled() { static Pulled p; return p; }
inline void pulling(HWND h) {
    UINT count = 0; SystemParametersInfoW(SPI_GETFOREGROUNDFLASHCOUNT, 0, &count, 0); if (count < 1 || count > 20) count = 7;
    UINT blink = GetCaretBlinkTime(); if (blink == 0 || blink == INFINITE) blink = 530;
    Pulled& p = pulled(); std::lock_guard<std::mutex> lk(p.m); const ULONGLONG now = GetTickCount64();
    for (auto it = p.until.begin(); it != p.until.end();) it = it->second < now ? p.until.erase(it) : std::next(it);
    p.until[h] = now + (count + 2) * 2ull * blink;
}
inline void pullOver(HWND h) { Pulled& p = pulled(); std::lock_guard<std::mutex> lk(p.m); p.until.erase(h); }  // 그 창이 앞에 왔다. 그 뒤의 깜빡임은 그 앱의 것이다
inline bool ownFlash(HWND h) {  // 켜는 중이면 새 창을 찾아 적을 때까지 잠시 기다린다
    for (int i = 0;; ++i) {
        { Pulled& p = pulled(); std::lock_guard<std::mutex> lk(p.m); const auto it = p.until.find(h); if (it != p.until.end() && GetTickCount64() < it->second) return true; if (!p.launching || i >= 30) return false; }
        Sleep(50);
    }
}
struct Launching { Launching() { Pulled& p = pulled(); std::lock_guard<std::mutex> lk(p.m); ++p.launching; } ~Launching() { Pulled& p = pulled(); std::lock_guard<std::mutex> lk(p.m); --p.launching; } };

inline void pullFront(HWND h) {
    pulling(h);
    if (IsIconic(h)) ShowWindow(h, SW_RESTORE);
    if (SetForegroundWindow(h)) return;  // 스즈네가 앞에 있지 않으면 Windows 가 막는다. 앞 창의 입력 스레드에 잠시 붙어 다시 시도한다
    const DWORD fg = GetWindowThreadProcessId(GetForegroundWindow(), nullptr), mine = GetCurrentThreadId();
    if (fg && fg != mine && AttachThreadInput(mine, fg, TRUE)) { SetForegroundWindow(h); AttachThreadInput(mine, fg, FALSE); }
}

// 출처 주소를 기본 브라우저로 연다(/api/open, Issue #121 ④). 주소 검사(검색 결과로 받은 http(s) 주소만)는 부르는 쪽(openSource)이 한다.
inline bool openUrl(const std::string& u) {
    return reinterpret_cast<INT_PTR>(ShellExecuteW(nullptr, L"open", wide(u).c_str(), nullptr, nullptr, SW_SHOWNORMAL)) > 32;
}

// 창의 글자를 접근성 정보(UI Automation)로 한 번 읽는다. 그림·화면 캡처는 쓰지 않는다. 암호 칸(IsPassword)은 이름·값·하위 요소 모두 읽지 않는다.
// 요소 수·시간·글 양에 상한을 둔다. 컨트롤 보기 순서(문서 순서)로 이름, 값, 문서·편집 칸의 본문을 모은다.
// shortcut: 요소마다 프로세스 간 호출을 해서 큰 웹 문서는 상한(요소 3000개·5초)에서 끊긴다. 느리면 CacheRequest 로 묶는다.
inline std::string readWindowText(HWND h) {
    using Microsoft::WRL::ComPtr;
    struct Mta { HRESULT hr = CoInitializeEx(nullptr, COINIT_MULTITHREADED); ~Mta() { if (SUCCEEDED(hr)) CoUninitialize(); } } com;  // UIA 클라이언트는 MTA 를 권한다
    ComPtr<IUIAutomation> ua;
    if (FAILED(CoCreateInstance(__uuidof(CUIAutomation), nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&ua)))) return {};
    ComPtr<IUIAutomationElement> root; ComPtr<IUIAutomationTreeWalker> walker;
    if (FAILED(ua->ElementFromHandle(h, &root)) || !root || FAILED(ua->get_ControlViewWalker(&walker))) return {};
    auto take = [](BSTR b) { std::string s = b ? utf8(std::wstring(b, SysStringLen(b))) : std::string(); SysFreeString(b); return s; };
    std::string out;
    std::vector<ComPtr<IUIAutomationElement>> stack{root};
    const auto end = std::chrono::steady_clock::now() + std::chrono::seconds(5);
    for (int seen = 0; !stack.empty() && seen < 3000 && std::chrono::steady_clock::now() < end; ++seen) {
        ComPtr<IUIAutomationElement> e = stack.back(); stack.pop_back();
        BOOL pw = FALSE;
        if (SUCCEEDED(e->get_CurrentIsPassword(&pw)) && pw) continue;  // 암호 칸과 그 안은 읽지 않는다
        BSTR b = nullptr;
        std::string name = SUCCEEDED(e->get_CurrentName(&b)) ? take(b) : std::string();
        bool more = appendText(out, name);
        CONTROLTYPEID type = 0; e->get_CurrentControlType(&type);
        ComPtr<IUIAutomationTextPattern> text;
        if ((type == UIA_DocumentControlTypeId || type == UIA_EditControlTypeId) && SUCCEEDED(e->GetCurrentPatternAs(UIA_TextPatternId, IID_PPV_ARGS(&text))) && text) {
            ComPtr<IUIAutomationTextRange> all; b = nullptr;
            if (SUCCEEDED(text->get_DocumentRange(&all)) && all && SUCCEEDED(all->GetText(static_cast<int>(kMaxScreenBytes), &b))) more = appendText(out, take(b)) && more;
        } else {
            ComPtr<IUIAutomationValuePattern> value; b = nullptr;
            if (SUCCEEDED(e->GetCurrentPatternAs(UIA_ValuePatternId, IID_PPV_ARGS(&value))) && value && SUCCEEDED(value->get_CurrentValue(&b))) {
                const std::string v = take(b);
                if (v != name) more = appendText(out, v) && more;
            }
        }
        if (!more) break;
        std::vector<ComPtr<IUIAutomationElement>> kids;  // 문서 순서를 지키려고 자식을 모아 거꾸로 쌓는다
        ComPtr<IUIAutomationElement> c;
        if (SUCCEEDED(walker->GetFirstChildElement(e.Get(), &c)))
            while (c && kids.size() < 500) { kids.push_back(c); ComPtr<IUIAutomationElement> n; if (FAILED(walker->GetNextSiblingElement(c.Get(), &n))) break; c = n; }
        for (auto it = kids.rbegin(); it != kids.rend(); ++it) stack.push_back(*it);
    }
    return out;
}

class WinExecutor : public pc::Executor {
    std::mutex menuLock_; std::vector<App> menu_; std::chrono::steady_clock::time_point readAt_{};
    std::vector<App> recentApps() {  // 한 부탁을 판정하며 앱을 여러 번 찾는다. 시작 메뉴 읽기는 0.3초쯤 걸려서 3초 안에 읽은 것은 다시 쓴다
        std::lock_guard<std::mutex> lock(menuLock_); const auto now = std::chrono::steady_clock::now();
        if (menu_.empty() || now - readAt_ > std::chrono::seconds(3)) { menu_ = startApps(); readAt_ = std::chrono::steady_clock::now(); }
        return menu_;
    }
public:
    int waitMs = 15000;  // 앱 창이 뜨기를 기다리는 시간
    int quitWaitMs = 5000;  // 앱 완전히 끄기: 창이 닫히기를 기다리는 시간. 남은 프로그램이 스스로 끝나기도 그 절반만큼 기다린다
    int closeWaitMs = 3000;  // 창 닫기: 닫으라는 요청 뒤 창이 사라지기를 기다리는 시간(#131 ②)
    static bool sizing(pc::Action a) { return a == pc::Action::WindowMin || a == pc::Action::WindowMax || a == pc::Action::WindowRestore || a == pc::Action::WindowClose; }
    bool supports(pc::Action a) const override { return a == pc::Action::Launch || a == pc::Action::Focus || a == pc::Action::Read || a == pc::Action::WindowList || a == pc::Action::AppQuit || sizing(a); }

    pc::Found find(pc::Action a, const std::string& words) override {
        const std::string sq = pc::squash(words);
        if (a == pc::Action::WindowList) return {pc::Failure::None, "", {pc::Target{}}};
        if (a == pc::Action::AppQuit) return quitTargets(words, startApps(), running(), openWindows());
        if (a == pc::Action::Read || (sizing(a) && (sq == "지금창" || sq == "이창" || sq == "현재창" || sq == "지금보는창" || sq == "앞창"))) {
            // 사용자가 마지막으로 보던 창: 스즈네 창을 뺀 일반 창 중 Z 순서가 가장 앞인 창. 항상 위 창(작은 떠 있는 창)은 다른 창이 없을 때만 고른다.
            const auto infos = openWindows();
            const WinInfo* top = nullptr;
            for (const auto& i : infos) if (!(GetWindowLongW(reinterpret_cast<HWND>(i.w.handle), GWL_EXSTYLE) & WS_EX_TOPMOST)) { top = &i; break; }
            if (!top && !infos.empty()) top = &infos[0];
            if (!top) return {pc::Failure::NoTarget, a == pc::Action::Read ? "읽을 창이 없어." : "다룰 창이 없어.", {}};
            if (top->w.elevated) return {pc::Failure::NoPermission, a == pc::Action::Read ? "관리자 권한으로 실행 중인 창이라 읽을 수 없어." : "관리자 권한으로 실행 중인 창이라 다룰 수 없어.", {}};
            return {pc::Failure::None, "", {windowTarget(top->w, knownName(top->w.exe) == top->w.exe ? appName(*top, startApps()) : std::string())}};  // 시작 메뉴 읽기는 0.3초쯤 걸려서 이름 표에 없을 때만 한다
        }
        if (a == pc::Action::Focus || sizing(a)) {
            const auto infos = openWindows();
            std::vector<Win> wins;
            for (const auto& i : infos) wins.push_back(i.w);
            const size_t gt = words.find('>'); const std::string said = gt == std::string::npos ? words : pc::trimmed(words.substr(0, gt)), real = gt == std::string::npos ? std::string() : pc::trimmed(words.substr(gt + 1));  // "말한 이름 > 원래 이름"(#155 §5)
            auto hits = matchWindows(said, wins);
            // 창 제목에 앱 이름이 없는 앱(예: 제목이 문서 이름뿐인 Electron 앱)도 찾게, 그 이름의 시작 메뉴 앱과 같은 실행 파일·패키지의 창을 더한다
            const auto menu = startApps();
            const auto grow = [&](const std::vector<App>& apps) { for (const auto& i : infos) {
                if (std::any_of(hits.begin(), hits.end(), [&](const Win& h) { return h.handle == i.w.handle; })) continue;
                if (std::any_of(apps.begin(), apps.end(), [&](const App& x) { return belongs(i, {x.name, appPath(x), "", 0, 0}); })) hits.push_back(i.w);
            } };
            grow(matchApps(said, menu)); bool guess = false;
            if (hits.empty() && !real.empty()) { grow(matchKeys({pc::squash(real)}, menu, true)); guess = true; }  // 원래 이름은 모델이 적은 것이라 정확히 같은 앱의 창만 본다. 창 제목은 보지 않는다
            if (hits.empty()) return {pc::Failure::NoTarget, "그 이름의 열린 창을 찾지 못했어.", {}};
            pc::Found f;
            for (const Win& w : hits) if (!w.elevated) f.items.push_back(windowTarget(w, appName(*std::find_if(infos.begin(), infos.end(), [&](const WinInfo& i) { return i.w.handle == w.handle; }), menu))), f.items.back().unsure = a == pc::Action::WindowClose && (guess || (!real.empty() && !ownWindow(*std::find_if(infos.begin(), infos.end(), [&](const WinInfo& i) { return i.w.handle == w.handle; }), said, real, menu)));
            if (f.items.empty()) return {pc::Failure::NoPermission, a == pc::Action::Focus ? "관리자 권한으로 실행 중인 창이라 앞으로 가져올 수 없어." : "관리자 권한으로 실행 중인 창이라 다룰 수 없어.", {}};
            return f;
        }
        if (a != pc::Action::Launch) return {pc::Failure::Unsupported, "이 동작은 아직 지원하지 않아.", {}};
        return launchTargets(words, recentApps(), [](const std::wstring& exe) { return needsAdmin(exe); });
    }

    pc::Done run(pc::Action a, const pc::Target& t) override {
        if (a == pc::Action::Focus) return focus(t);
        if (a == pc::Action::Launch) return launch(t);
        if (a == pc::Action::Read) return read(t);
        if (a == pc::Action::WindowList) { std::vector<std::string> names; const auto menu = startApps(); for (const auto& i : openWindows()) names.push_back(appName(i, menu)); return openApps(names); }
        if (a == pc::Action::AppQuit) return quit(t);
        if (sizing(a)) return size(a, t);
        return {pc::Failure::Unsupported, "이 동작은 아직 지원하지 않아."};
    }

private:
    // 창 최소화·최대화·원래 크기·닫기(#131 ②). 닫기는 보통의 닫기 요청(WM_CLOSE)만 보내고 강제로 끝내지 않는다.
    // 성공은 다시 읽은 창 상태로만 정한다: 최소화 IsIconic, 최대화 IsZoomed, 원래 크기 둘 다 아님, 닫기 closeWaitMs 안에 창이 사라짐.
    pc::Done size(pc::Action a, const pc::Target& t) {
        HWND h = reinterpret_cast<HWND>(t.window);
        DWORD pid = 0;
        if (!IsWindow(h) || (GetWindowThreadProcessId(h, &pid), pid != t.pid)) return {pc::Failure::NoTarget, "그 창이 이미 닫혀 있어."};
        if (a == pc::Action::WindowClose) {
            if (!PostMessageW(h, WM_CLOSE, 0, 0)) return {pc::Failure::ExecFailed, "창에 닫기 요청을 보내지 못했어."};
            const auto end = std::chrono::steady_clock::now() + std::chrono::milliseconds(closeWaitMs);
            do {
                std::this_thread::sleep_for(std::chrono::milliseconds(100));
                if (!IsWindow(h) || !IsWindowVisible(h)) return {pc::Failure::None, "창이 닫힌 것을 확인했어."};
            } while (std::chrono::steady_clock::now() < end);
            return {pc::Failure::VerifyFailed, "창이 확인을 기다리고 있어. 저장할지 묻는 창이면 직접 답해 줘."};
        }
        ShowWindowAsync(h, a == pc::Action::WindowMin ? SW_MINIMIZE : a == pc::Action::WindowMax ? SW_MAXIMIZE : SW_RESTORE);  // 응답 없는 창에 묶이지 않는다
        for (int i = 0; i < 20; ++i) {
            const bool ok = a == pc::Action::WindowMin ? IsIconic(h) != 0 : a == pc::Action::WindowMax ? IsZoomed(h) != 0 : !IsIconic(h) && !IsZoomed(h);
            if (ok) return {pc::Failure::None, a == pc::Action::WindowMin ? "창이 최소화된 것을 확인했어." : a == pc::Action::WindowMax ? "창이 최대화된 것을 확인했어." : "창이 원래 크기로 돌아온 것을 확인했어."};
            std::this_thread::sleep_for(std::chrono::milliseconds(100));
        }
        return {pc::Failure::VerifyFailed, "창 크기가 바뀌지 않았어. 그 창이 크기 바꾸기를 막았을 수 있어."};
    }

    // 앱 완전히 끄기(#175, 늘 승인 뒤): 승인할 때 있던 창에 보통의 닫기 요청을 보내고, 창이 모두 닫혔을 때만 뒤에 남은 프로그램을 끝낸다. 저장할지 묻는 창이 남아 있으면 끝내지 않는다.
    // 성공은 그 앱의 프로세스가 하나도 없는 것으로만 정한다
    pc::Done quit(const pc::Target& t) {
        const auto pause = [] { std::this_thread::sleep_for(std::chrono::milliseconds(100)); };
        const auto mine = [&] { std::vector<Running> v = running(); v.erase(std::remove_if(v.begin(), v.end(), [&](const Running& r) { return !ownedBy(r.path, r.family, t.path); }), v.end()); return v; };
        std::vector<HWND> hs; { std::istringstream in(t.to); for (std::string r; in >> r;) { const pc::Target w = pc::windowOf(r); const HWND h = reinterpret_cast<HWND>(w.window); DWORD pid = 0; if (h && IsWindow(h) && (GetWindowThreadProcessId(h, &pid), pid == w.pid)) hs.push_back(h); } }
        for (HWND h : hs) PostMessageW(h, WM_CLOSE, 0, 0);
        const auto shown = [&] { return std::any_of(hs.begin(), hs.end(), [](HWND h) { return IsWindow(h) && IsWindowVisible(h) && !cloaked(h); }); };
        for (int i = 0; shown() && i < quitWaitMs / 100; ++i) pause();
        const auto open = [&] { const auto all = openWindows(); return std::any_of(all.begin(), all.end(), [&](const WinInfo& i) { return belongs(i, {t.label.substr(0, t.label.find(" (")), t.path, "", 0, 0}); }); };
        if (shown() || open()) return {pc::Failure::VerifyFailed, "창이 아직 남아 있어서 끝내지 않았어. 저장할지 묻는 창이면 직접 답해 줘."};
        std::vector<Running> left = mine();
        for (int i = 0; !left.empty() && i < quitWaitMs / 200; ++i) { pause(); left = mine(); }
        wchar_t win[MAX_PATH] = L""; GetWindowsDirectoryW(win, MAX_PATH);
        for (const Running& r : left) if (under(r.path, win)) return {pc::Failure::VerifyFailed, "창은 모두 닫았는데, Windows에 든 프로그램이라 남은 것은 끝내지 않았어."};
        if (!left.empty() && open()) return {pc::Failure::VerifyFailed, "창이 아직 남아 있어서 끝내지 않았어. 저장할지 묻는 창이면 직접 답해 줘."};
        const auto held = [&] { const auto all = remnants(left, t, hs); return std::any_of(all.begin(), all.end(), holdsQuit); };
        for (int i = 0; !left.empty() && held(); ++i, left = mine()) { if (i >= quitWaitMs / 100) return {pc::Failure::VerifyFailed, "보이지 않는 창이 남아 있어서 끝내지 않았어. 다른 데스크톱에 있거나 숨어 있는 창일 수 있어. 저장할 것이 있는지 보고 직접 꺼 줘."}; pause(); }
        for (const Running& r : left) if (const HANDLE p = OpenProcess(PROCESS_TERMINATE | PROCESS_QUERY_LIMITED_INFORMATION, FALSE, r.pid)) { if (ownedBy(processPath(p), packageFamily(p), t.path)) TerminateProcess(p, 0); CloseHandle(p); }  // 번호가 다른 프로그램에 다시 쓰였으면 두어야 한다
        for (int i = 0; !left.empty() && i < 20; ++i) { pause(); left = mine(); }
        if (!left.empty()) return {pc::Failure::VerifyFailed, "창은 모두 닫았는데 프로그램이 아직 남아 있어."};
        return {pc::Failure::None, "앱이 하나도 남지 않은 것을 확인했어."};
    }

    pc::Done read(const pc::Target& t) {
        HWND h = reinterpret_cast<HWND>(t.window);
        DWORD pid = 0;
        if (!IsWindow(h) || (GetWindowThreadProcessId(h, &pid), pid != t.pid)) return {pc::Failure::NoTarget, "그 창이 닫혀서 읽지 못했어."};
        std::string text = readWindowText(h);
        if (text.empty()) { std::this_thread::sleep_for(std::chrono::milliseconds(800)); text = readWindowText(h); }  // 브라우저는 첫 질의 뒤에 접근성 정보를 켠다
        if (text.empty()) return {pc::Failure::VerifyFailed, "창에서 읽을 글을 찾지 못했어."};
        size_t chars = 0; for (unsigned char c : text) chars += (c & 0xC0) != 0x80;
        const std::string exe = t.label.substr(t.label.rfind(" (") == std::string::npos ? 0 : t.label.rfind(" (") + 2);
        return {pc::Failure::None, "창 글 " + std::to_string(chars) + "자를 읽었어.", screenMaterial(exe.empty() ? exe : exe.substr(0, exe.size() - 1), t.title, text)};
    }
    pc::Done focus(const pc::Target& t) {
        HWND h = reinterpret_cast<HWND>(t.window);
        DWORD pid = 0;
        if (!IsWindow(h) || (GetWindowThreadProcessId(h, &pid), pid != t.pid)) return {pc::Failure::NoTarget, "그 창이 닫혀서 앞으로 가져오지 못했어."};
        pullFront(h);
        for (int i = 0; i < 20; ++i) {
            if (GetAncestor(GetForegroundWindow(), GA_ROOTOWNER) == h || GetForegroundWindow() == h) { pullOver(h); return {pc::Failure::None, "창이 앞에 온 것을 확인했어."}; }
            std::this_thread::sleep_for(std::chrono::milliseconds(100));
        }
        return {pc::Failure::VerifyFailed, "창을 앞으로 가져오지 못했어. Windows 가 막았을 수 있어."};
    }

    pc::Done launch(const pc::Target& t) {
        if (t.path.rfind("site:", 0) == 0) return openUrl(t.path.substr(5)) ? pc::Done{pc::Failure::None, "기본 브라우저로 첫 화면을 열었어."} : pc::Done{pc::Failure::ExecFailed, "브라우저를 열지 못했어."};
        const Launching mark; std::set<unsigned long long> before;
        for (const auto& i : openWindows()) before.insert(i.w.handle);
        const HWND front = GetForegroundWindow();  // 켜기 전에 앞에 있던 창은 "앞에 왔다"고 치지 않는다(새 창이 뜨기 전에 사용자 창을 잡지 않게)
        FILETIME since{}; GetSystemTimeAsFileTime(&since);
        DWORD pid = 0;
        std::wstring appId = t.path.rfind("package:", 0) == 0 ? wide(t.path.substr(8)) : L"", args;
        if (appId.empty())  // 시작 메뉴의 그 항목(이름과 실행 파일이 같은 것)의 인자와 앱 ID
            for (const App& a : startApps()) if (!a.packaged && a.name == t.label && lowerW(a.exe) == lowerW(wide(t.path))) { appId = a.id; args = a.args; break; }
        if (t.path.rfind("package:", 0) == 0) {
            ComScope com;
            const std::wstring file = L"shell:AppsFolder\\" + wide(t.path.substr(8));
            SHELLEXECUTEINFOW s{}; s.cbSize = sizeof(s); s.fMask = SEE_MASK_NOCLOSEPROCESS | SEE_MASK_FLAG_NO_UI | SEE_MASK_NOASYNC; s.lpFile = file.c_str(); s.nShow = SW_SHOWNORMAL;
            if (!ShellExecuteExW(&s)) return {GetLastError() == ERROR_CANCELLED ? pc::Failure::NoPermission : pc::Failure::ExecFailed, "앱을 실행하지 못했어."};
            if (s.hProcess) { pid = GetProcessId(s.hProcess); CloseHandle(s.hProcess); }
        } else {
            // 사용자 기본 환경으로, 시작 메뉴 바로 가기의 인자와 함께 연다. CreateProcess 는 관리자 권한이 필요하면 UAC 창 없이 실패한다(740).
            const std::wstring exe = wide(t.path), dir = exe.substr(0, exe.find_last_of(L"\\/"));
            std::wstring cmd = L"\"" + exe + L"\"";
            if (!args.empty()) {
                wchar_t full[4096]; const DWORD n = ExpandEnvironmentStringsW(args.c_str(), full, 4096);
                cmd += L" " + (n && n <= 4096 ? std::wstring(full) : args);
            }
            void* env = nullptr; HANDLE token = nullptr;
            if (OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY | TOKEN_DUPLICATE, &token)) { if (!CreateEnvironmentBlock(&env, token, FALSE)) env = nullptr; CloseHandle(token); }
            STARTUPINFOW si{}; si.cb = sizeof(si); si.dwFlags = STARTF_USESHOWWINDOW; si.wShowWindow = SW_SHOWNORMAL;
            PROCESS_INFORMATION pi{};
            const BOOL ok = CreateProcessW(exe.c_str(), cmd.data(), nullptr, nullptr, FALSE, env ? CREATE_UNICODE_ENVIRONMENT : 0, env, dir.c_str(), &si, &pi);
            const DWORD err = GetLastError();
            if (env) DestroyEnvironmentBlock(env);
            if (!ok) return {err == ERROR_ELEVATION_REQUIRED ? pc::Failure::NoPermission : pc::Failure::ExecFailed, err == ERROR_ELEVATION_REQUIRED ? "관리자 권한이 필요한 앱이라 열지 않았어." : "앱을 실행하지 못했어."};
            pid = pi.dwProcessId;
            AllowSetForegroundWindow(pid);
            CloseHandle(pi.hThread); CloseHandle(pi.hProcess);
        }
        // 확인: 그 앱의 창이 새로 생겼거나(이미 켜져 있던 앱은) 그 앱의 창이 앞에 왔다. 다른 실행 파일이 창을 띄우는 앱은 켠 프로세스의 자손이나 앱 ID 로 알아본다
        ComScope com;
        const auto end = std::chrono::steady_clock::now() + std::chrono::milliseconds(waitMs);
        do {
            std::this_thread::sleep_for(std::chrono::milliseconds(250));
            const HWND fg = GetForegroundWindow();
            for (const auto& i : openWindows()) {
                const bool fresh = !before.count(i.w.handle);
                if (!fresh && (reinterpret_cast<HWND>(i.w.handle) != fg || fg == front)) continue;
                const bool kin = fresh && (i.w.pid == pid || (!belongs(i, t) && launchedBy(i.w.pid, pid, since)));
                if (!launchedWindow(i, t, appId, fresh, kin, belongs(i, t) || kin ? L"" : windowAppId(reinterpret_cast<HWND>(i.w.handle)))) continue;
                if (fresh && reinterpret_cast<HWND>(i.w.handle) != fg) pulling(reinterpret_cast<HWND>(i.w.handle));
                pc::Done d = fresh ? pc::told("새 창이 열린 것을 확인했어.", "") : pc::told("이미 열려 있던 앱 창이 앞에 온 것을 확인했어.", "이미 열려 있어서 그 창을 앞으로 가져왔어.");
                d.opened = windowTarget(i.w, t.label);
                return d;
            }
        } while (std::chrono::steady_clock::now() < end);
        return {pc::Failure::VerifyFailed, "실행을 요청했지만 앱 창이 뜨는 것을 확인하지 못했어."};
    }
};

}  // namespace pcwin
