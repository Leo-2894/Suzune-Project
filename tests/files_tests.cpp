// 열기·찾기·파일 정리와 사용자 폴더 경계(Issue #131 §2·§4, AS-02·AS-04·AS-05). 임시 폴더를 허용 폴더(뿌리)로 넣어 실제 파일로 시험한다.
// 열기는 가짜 열기 함수로 기록만 한다(창·앱을 띄우지 않는다). 사용자 폴더는 건드리지 않는다.
#include <cstdio>
#include <cstdlib>
#include <memory>
#include <string>
#include "../src/files.hpp"
#include "../src/say.hpp"

static int failures = 0;
#define CHECK(c) do { if (!(c)) { std::printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); ++failures; } } while (0)
static bool has(const std::string& s, const char* w) { return s.find(w) != std::string::npos; }

static void put(const std::wstring& p, const std::string& s) {
    FILE* f = nullptr; _wfopen_s(&f, p.c_str(), L"wb");
    if (f) { std::fwrite(s.data(), 1, s.size(), f); std::fclose(f); }
}
static std::string get(const std::wstring& p) {
    FILE* f = nullptr; _wfopen_s(&f, p.c_str(), L"rb");
    if (!f) return "<없음>";
    std::string s; char b[256]; size_t n;
    while ((n = std::fread(b, 1, sizeof b, f)) > 0) s.append(b, n);
    std::fclose(f);
    return s;
}
static bool exists(const std::wstring& p) { return GetFileAttributesW(p.c_str()) != INVALID_FILE_ATTRIBUTES; }
static void junction(const std::wstring& link, const std::wstring& to) { _wsystem((L"cmd /c mklink /J \"" + link + L"\" \"" + to + L"\" >nul 2>nul").c_str()); }
// 연결 지점 안으로는 들어가지 않고 지운다(밖의 파일을 지우지 않게)
static void wipe(const std::wstring& d) {
    WIN32_FIND_DATAW f;
    HANDLE h = FindFirstFileW((d + L"\\*").c_str(), &f);
    if (h != INVALID_HANDLE_VALUE) {
        do {
            if (!wcscmp(f.cFileName, L".") || !wcscmp(f.cFileName, L"..")) continue;
            const std::wstring p = d + L"\\" + f.cFileName;
            SetFileAttributesW(p.c_str(), FILE_ATTRIBUTE_NORMAL | (f.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY));
            if (f.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) RemoveDirectoryW(p.c_str());
            else if (f.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) wipe(p);
            else DeleteFileW(p.c_str());
        } while (FindNextFileW(h, &f));
        FindClose(h);
    }
    RemoveDirectoryW(d.c_str());
}

// --online <OneDrive 안 파일 경로>: 사용자 승인을 받은 이 PC 기록용(ctest 는 부르지 않는다). 앱과 같은 허용 폴더로 찾기만 하고 실행하지 않는다.
// 파일을 열거나 바꾸지 않고 속성만 읽는다(내려받기를 일으키지 않는다). 경로·이름은 찍지 않는다.
static int online(const std::wstring& path) {
    auto fx = files::userFiles(nullptr, L"");
    const files::Spot s = fx->spot(path);
    const std::string w = files::utf8(path);
    std::printf("온라인 전용 속성: %s\n", files::onlineOnly(s.attrs) ? "예" : "아니오");
    std::printf("허용 폴더 안: %s\n", s.where == files::Where::Inside ? "예" : "아니오");
    std::printf("열기 찾기: %s\n", fx->find(pc::Action::OpenFile, w).fail == pc::Failure::None ? "됨" : "안 됨");
    const pc::Found c = fx->find(pc::Action::FileCopy, w + " > OneDrive"), m = fx->find(pc::Action::FileMove, w + " > 문서");
    std::printf("복사: %s\n이동: %s\n", pc::failureName(c.fail), pc::failureName(m.fail));
    const bool ok = files::onlineOnly(s.attrs) && c.fail == pc::Failure::Unsupported && m.fail == pc::Failure::Unsupported;
    std::printf(ok ? "files_tests --online ok\n" : "files_tests --online: 기대와 다름\n");
    return ok ? 0 : 1;
}

int main(int argc, char** argv) {
    using namespace pc;
    if (argc > 2 && std::string(argv[1]) == "--online") { int n = 0; wchar_t** w = CommandLineToArgvW(GetCommandLineW(), &n); return online(n > 2 ? w[2] : L""); }
    // 임시 폴더는 긴 이름으로 쓴다: CI 러너의 TEMP 는 8.3 짧은 이름(C:\Users\RUNNER~1\…)인데, 제품은 최종 경로(긴 이름)를 넘긴다
    wchar_t tmp[MAX_PATH], full[MAX_PATH]; GetTempPathW(MAX_PATH, tmp);
    const DWORD longLen = GetLongPathNameW(tmp, full, MAX_PATH);
    const std::wstring base = std::wstring(longLen > 0 && longLen < MAX_PATH ? full : tmp) + L"suzune-files-" + std::to_wstring(GetCurrentProcessId());
    wipe(base);
    const std::wstring home = base + L"\\home", second = base + L"\\second", out = base + L"\\outside";
    for (const std::wstring& d : {base, home, second, out, home + L"\\docs", home + L"\\other", home + L"\\AppData", home + L"\\SuzuneData", home + L"\\e", home + L"\\many", home + L"\\t"})
        CreateDirectoryW(d.c_str(), nullptr);
    put(home + L"\\a.txt", "A"); put(home + L"\\docs\\b.txt", "B"); put(home + L"\\docs\\same.txt", "NEW"); put(home + L"\\other\\same.txt", "OLD");
    put(out + L"\\secret.txt", "S"); put(out + L"\\x.txt", "OUT"); put(home + L"\\AppData\\c.txt", "C"); put(home + L"\\SuzuneData\\d.txt", "D");
    put(home + L"\\hid.txt", "H"); SetFileAttributesW((home + L"\\hid.txt").c_str(), FILE_ATTRIBUTE_HIDDEN);
    put(home + L"\\sys.txt", "Y"); SetFileAttributesW((home + L"\\sys.txt").c_str(), FILE_ATTRIBUTE_SYSTEM);
    put(home + L"\\t\\x.txt", "T"); put(home + L"\\online.txt", "O");
    junction(home + L"\\j", out);
    const bool haveJunction = exists(home + L"\\j\\secret.txt");
    CHECK(haveJunction);

    auto fx = std::make_shared<files::FileExecutor>(nullptr, std::vector<files::Root>{{{L"홈", L"home"}, home}, {{L"둘째"}, second}},
                                                     std::vector<std::wstring>{home + L"\\AppData", home + L"\\SuzuneData"});
    std::vector<std::pair<std::wstring, std::wstring>> opened;
    fx->open = [&](const std::wstring& t, const std::wstring& exe) { opened.push_back({t, exe}); return true; };
    fx->browser = [](const std::wstring& exe) { return exe == L"chrome.exe" ? std::wstring(L"C:\\fake\\chrome.exe") : std::wstring(); };
    fx->attrsOf = [](const std::wstring& p, DWORD a) { return files::baseName(p) == L"online.txt" ? a | 0x00400000 : a; };
    CHECK(fx->roots().size() == 2);
    auto findRun = [&](const char* action, const std::string& words) {
        const Action a = actionOf(action);
        const Found f = fx->find(a, words);
        if (f.fail != Failure::None || f.items.empty()) return Done{f.fail == Failure::None ? Failure::NoTarget : f.fail, f.why};
        return fx->run(a, f.items[0]);
    };
    auto u8 = [](const std::wstring& w) { return files::utf8(w); };

    // ---- AS-02 열기 성공·실패 ----
    {
        Done d = findRun("open.file", "a.txt");
        CHECK(d.fail == Failure::None && opened.size() == 1 && files::sameW(opened[0].first, home + L"\\a.txt") && opened[0].second.empty());
        d = findRun("open.file", "홈\\docs\\b.txt");
        CHECK(d.fail == Failure::None && opened.size() == 2);
        d = findRun("open.folder", "둘째");
        CHECK(d.fail == Failure::None && opened.size() == 3 && files::sameW(opened[2].first, second));
        d = findRun("open.folder", "docs");
        CHECK(d.fail == Failure::None && opened.size() == 4);
        CHECK(findRun("open.file", "없는파일.txt").fail == Failure::NoTarget && findRun("open.folder", "없는폴더").fail == Failure::NoTarget && opened.size() == 4);
        d = findRun("open.url", "https://example.com/a?b=1");
        CHECK(d.fail == Failure::None && opened.size() == 5 && opened[4].first == L"https://example.com/a?b=1" && opened[4].second.empty());
        {   // 시크릿 창: 아는 브라우저일 때만. 보통 창으로 바꿔 열지 않는다(#175 바퀴 3)
            std::vector<std::pair<std::wstring, std::wstring>> secret; const size_t had = opened.size();
            fx->openSecret = [&](const std::wstring& t, const std::wstring& exe) { secret.push_back({t, exe}); return true; };
            fx->usual = [] { return std::wstring(); };
            CHECK(findRun("open.url", "크롬 시크릿 > https://example.com").fail == Failure::None && secret.size() == 1 && secret[0].second == L"C:\\fake\\chrome.exe");
            CHECK(findRun("open.url", "시크릿 > https://example.com").fail == Failure::Unsupported && findRun("open.url", "엣지 시크릿 > https://example.com").fail == Failure::NoTarget && secret.size() == 1);
            fx->usual = [] { return std::wstring(L"chrome.exe"); };
            CHECK(findRun("open.url", "시크릿 > https://example.com").fail == Failure::None && secret.size() == 2 && opened.size() == had);
            CHECK(files::secretArgs(L"C:\\a\\chrome.exe", L"https://a.example/") == L"--incognito -- \"https://a.example/\"" && files::secretArgs(L"C:\\a\\MSEdge.exe", L"u") == L"--inprivate -- \"u\"" && files::secretArgs(L"firefox.exe", L"u") == L"-private-window \"u\"");
        }
        d = findRun("open.url", "크롬 > https://example.com");
        CHECK(d.fail == Failure::None && opened.size() == 6 && opened[5].second == L"C:\\fake\\chrome.exe");
        CHECK(findRun("open.url", "엣지 > https://example.com").fail == Failure::NoTarget);       // 설치되지 않은 브라우저
        CHECK(findRun("open.url", "사파리 > https://example.com").fail == Failure::Unsupported);  // 고를 수 없는 브라우저
        CHECK(opened.size() == 6);
    }

    // ---- 폴더를 말로 가리킨 이름(#175): "문서 폴더의 a.txt" ----
    {
        const size_t before = opened.size();
        for (const char* w : {"홈 폴더의 b.txt", "홈 폴더에 있는 b.txt", "홈폴더 안의 b.txt", "홈에 있는 b.txt", "홈의 b.txt", "docs 폴더의 b.txt", "docs 폴더 안에 있는 B.TXT"}) {
            const Found f = fx->find(Action::OpenFile, w);
            CHECK(f.fail == Failure::None && f.items.size() == 1 && f.items[0].path == u8(home + L"\\docs\\b.txt"));
        }
        for (const char* w : {"둘째 폴더의 b.txt", "없는 폴더의 b.txt", "docs 폴더의 a.txt", "docs의 b.txt", "홈 폴더의 secret.txt", "홈 폴더의 hid.txt", "홈 폴더의 c.txt", "홈 폴더의 ..\\outside\\secret.txt", "홈 폴더의"}) CHECK(fx->find(Action::OpenFile, w).fail != Failure::None);  // 그 폴더 밖, 연결 지점, 숨김, 막는 곳
        for (const char* w : {"홈 폴더", "홈폴더", "docs 폴더", "홈 폴더의 docs 폴더", "홈 폴더의 docs"}) CHECK(fx->find(Action::OpenFolder, w).fail == Failure::None);
        const Found m = fx->find(Action::FileMove, "홈 폴더의 docs 폴더에 있는 b.txt > 둘째 폴더"), l = fx->find(Action::FindFile, "docs 폴더에 있는 b"), n = fx->find(Action::FindFile, "둘째 폴더에 있는 b.txt");
        CHECK(m.fail == Failure::None && m.items.size() == 1 && m.items[0].to == u8(second + L"\\b.txt") && l.fail == Failure::None && l.items.size() == 1 && n.fail == Failure::NoTarget);
        put(home + L"\\홈 폴더의 b.txt", "N"); const Found e = fx->find(Action::OpenFile, "홈 폴더의 b.txt");  // 정말 그런 이름의 파일이 있으면 그 파일이다
        CHECK(e.items.size() == 1 && e.items[0].path == u8(home + L"\\홈 폴더의 b.txt")); DeleteFileW((home + L"\\홈 폴더의 b.txt").c_str());
        CHECK(opened.size() == before);
    }

    // ---- 이름을 꼭 같게 말하지 않은 파일과 안쪽 폴더(#175 바퀴 1) ----
    {
        const size_t before = opened.size(); const std::wstring d = home + L"\\말로"; CreateDirectoryW(d.c_str(), nullptr); CreateDirectoryW((d + L"\\2024").c_str(), nullptr); CreateDirectoryW((d + L"\\2025").c_str(), nullptr);
        for (const wchar_t* n : {L"이사 견적.txt", L"고양이.jpg", L"고양이.txt", L"회의록_최종.docx", L"가계부 3월.xlsx", L"가계부 4월.xlsx", L"2025\\여름.txt"}) put(d + L"\\" + n, "N");
        const auto one = [&](const char* w, const wchar_t* want, bool unsure) { const Found f = fx->find(Action::OpenFile, w); const bool ok = f.fail == Failure::None && f.items.size() == 1 && f.items[0].path == u8(d + L"\\" + want) && f.items[0].unsure == unsure; if (!ok) { std::printf("말로 찾기: %s → %zu개 %s %s\n", w, f.items.size(), f.items.empty() ? f.why.c_str() : f.items[0].path.c_str(), !f.items.empty() && f.items[0].unsure ? "묻기" : ""); ++failures; } };
        for (const char* w : {"이사 견적", "이사견적", "이사 견적 파일", "어제 저장한 이사 견적", "지난주에 내가 써 둔 이사 견적 파일", "말로 폴더에 있는 이사 견적", "홈에 있는 이사 견적 메모"}) one(w, L"이사 견적.txt", false);
        for (const char* w : {"고양이 사진", "홈에 있는 고양이 그림", "고양이 그림 파일"}) one(w, L"고양이.jpg", false);
        one("고양이 텍스트 파일", L"고양이.txt", false); one("회의록 최종 워드", L"회의록_최종.docx", false);
        for (const char* w : {"철수가 보낸 이사 견적", "견적"}) one(w, L"이사 견적.txt", true); one("회의록", L"회의록_최종.docx", true);  // 말한 그 파일인지 모르면 하나여도 묻는다
        CHECK(fx->find(Action::OpenFile, "고양이").items.size() == 2 && fx->find(Action::OpenFile, "가계부").items.size() == 2 && fx->find(Action::OpenFile, "가계부 엑셀").items.size() == 2);  // 둘이면 고른다
        for (const char* w : {"고양이 영상", "강아지 사진", "사진", "파일", "없는곳의 이사 견적", "없는 폴더에 있는 이사 견적", "docs 폴더의 이사 견적"}) if (const Found f = fx->find(Action::OpenFile, w); f.fail == Failure::None) { std::printf("없는 것을 찾음: %s → %s\n", w, f.items[0].path.c_str()); ++failures; }
        { const Found f = fx->find(Action::FileRename, "이사 견적 > 이사 비용"); CHECK(f.items.size() == 1 && !f.items[0].unsure && f.items[0].to == u8(d + L"\\이사 비용.txt")); }  // 확장자는 그대로 둔다
        { const Found f = fx->find(Action::FileMove, "견적 > 둘째"); CHECK(f.items.size() == 1 && f.items[0].unsure); }
        { const Found f = fx->find(Action::FindFile, "고양이 사진"); CHECK(f.fail == Failure::None && f.items.size() == 1 && f.items[0].path == u8(d + L"\\고양이.jpg")); }
        for (const char* w : {"말로 안에 2025", "말로 안에 있는 2025 폴더", "말로 폴더 안에 2025 폴더", "말로 > 2025", "홈 > 말로 > 2025"}) { const Found f = fx->find(Action::OpenFolder, w); if (f.items.size() != 1 || f.items[0].path != u8(d + L"\\2025")) { std::printf("안쪽 폴더: %s → %s\n", w, f.why.c_str()); ++failures; } }
        for (const char* w : {"docs 안에 2025", "말로 > 2026", "말로 안에 .."}) CHECK(fx->find(Action::OpenFolder, w).fail != Failure::None);
        for (const bool dot : {false, true}) {  // 부탁 한마디로. 옮긴 파일은 제자리로 돌려 놓고 다음 말을 본다
            struct Ask { const char *a, *w, *in; const wchar_t *from, *to; bool now; };
            for (const Ask& x : {Ask{"file.move", "고양이 사진 > 둘째", "고양이 사진 둘째 폴더로 옮겨 줘", L"고양이.jpg", L"고양이.jpg", true}, Ask{"file.move", "이사 견적 > 둘째", "어제 저장한 이사 견적 둘째 폴더로 옮겨 줄래?", L"이사 견적.txt", L"이사 견적.txt", true},
                    Ask{"file.move", "회의록 > 둘째", "회의록 둘째 폴더로 옮겨 줘", L"회의록_최종.docx", L"회의록_최종.docx", false}, Ask{"file.move", "고양이 사진 > 둘째", "고양이 사진 둘째 폴더로 옮기지 마", L"고양이.jpg", L"고양이.jpg", false},
                    Ask{"file.move", "고양이 사진 > 둘째", "동생이 고양이 사진 둘째 폴더로 옮겨 놨어", L"고양이.jpg", L"고양이.jpg", false}, Ask{"file.move", "고양이 사진 > 둘째", "나는 매번 고양이 사진 둘째 폴더로 옮겨", L"고양이.jpg", L"고양이.jpg", false}, Ask{"file.move", "고양이 사진 > 둘째", "고양이 사진 말고 이사 견적 둘째 폴더로 옮겨 줘", L"고양이.jpg", L"고양이.jpg", false}}) {
                TaskBook b; b.use(fx); const Task r = b.propose(x.a, x.w, x.in, false, false, dot); const bool did = exists(second + L"\\" + x.to);
                if (did != x.now || (!did && !exists(d + L"\\" + x.from)) || r.status != (x.now ? Status::Succeeded : Status::Pending)) { std::printf("파일을 말로 옮기기%s: %s → %s\n", dot ? "." : "", x.in, r.why.c_str()); ++failures; }
                if (did) MoveFileW((second + L"\\" + x.to).c_str(), (d + L"\\" + x.from).c_str());
            }
        }
        // 모델이 앞말이나 폴더를 빠뜨렸다. 이번 말에서 이름 바로 앞에 모르는 말이 있으면 그 말까지 넣어 찾고, 없으면 묻는다
        put(d + L"\\아랫집 고양이.txt", "N"); put(d + L"\\악보.pdf", "N");
        for (const char* in : {"악보 둘째 폴더로 옮겨 줘", "둘째 폴더로 악보 옮겨 줘", "둘째 폴더로 악보 좀 둘째에 옮겨 줘"}) if (!fullerName("악보 > 둘째", in, "").words.empty()) { std::printf("앞말이 없는데 있다고 봄: %s\n", in); ++failures; }
        for (const bool dot : {false, true}) {
            struct Ask { const char *a, *w, *in; const wchar_t* got; };  // got: 바로 한 파일. 비면 하지 않았다
            for (const Ask& x : {Ask{"open.file", "악보", "악보 열어 줘", L"악보.pdf"}, Ask{"open.file", "악보", "저번에 받은 악보 좀 열어 줘", L"악보.pdf"}, Ask{"open.file", "악보", "손님이 기다리니까 악보 열어 줘", L"악보.pdf"}, Ask{"open.file", "악보", "창문 닫고 왔어, 악보 열어 줘", L"악보.pdf"}, Ask{"open.file", "악보", "말로 폴더에 있는 악보 열어 줘", L"악보.pdf"}, Ask{"open.file", "악보", "하루야 그 악보 열어 줘", L"악보.pdf"},
                    Ask{"open.file", "악보", "피아노 악보 열어 줘", nullptr}, Ask{"open.file", "악보", "피아노악보 열어 줘", nullptr}, Ask{"open.file", "악보", "사촌이 준 악보 열어 줘", nullptr}, Ask{"open.file", "악보", "둘째 폴더에 있는 악보 열어 줘", nullptr}, Ask{"open.file", "악보", "창문 닫고 피아노 악보 열어 줘", nullptr}, Ask{"open.file", "악보", "광고 악보 열어 줘", nullptr},
                    Ask{"open.file", "고양이", "아랫집 고양이 열어 줘", L"아랫집 고양이.txt"}, Ask{"open.file", "악보.pdf", "피아노 악보 열어 줘", nullptr}, Ask{"open.file", "악보.pdf", "피아노 악보.pdf 열어 줘", L"악보.pdf"},
                    Ask{"file.move", "악보 > 둘째", "피아노 악보 둘째 폴더로 옮겨 줘", nullptr}, Ask{"file.move", "악보 > 둘째", "둘째 폴더로 피아노 악보 옮겨 줘", nullptr}, Ask{"file.copy", "악보 > 둘째", "둘째에 있는 악보 둘째 폴더로 복사해 줘", nullptr}, Ask{"file.rename", "악보 > 연습", "피아노 악보 이름을 연습으로 바꿔 줘", nullptr},
                    // 옮길 곳과 같은 앞말, "…고"로 끝나지만 이름인 앞말, 사람과 이름 사이에 때가 낀 말
                    Ask{"file.move", "악보 > 둘째", "둘째 폴더로 둘째 악보 옮겨 줘", nullptr}, Ask{"file.copy", "악보 > 둘째 폴더", "둘째에 둘째 악보 복사해 줘", nullptr}, Ask{"file.rename", "악보 > 봄", "이름을 봄으로 봄 악보 바꿔 줘", nullptr}, Ask{"open.file", "악보", "참고 악보 열어 줘", nullptr}, Ask{"open.file", "악보", "신고 악보 좀 열어 줘", nullptr},
                    Ask{"open.file", "악보", "막내한테 그저께 받은 악보 열어 줘", nullptr}, Ask{"file.move", "악보 > 둘째", "원장님에게 아까 받은 악보 둘째 폴더로 옮겨 줘", nullptr},
                    // 옮길 곳과 같은 낱말이 앞에서 다른 뜻으로 쓰였다(#175 바퀴 2)
                    Ask{"file.move", "악보 > 둘째", "둘째에서 받은 악보 둘째 폴더로 옮겨 줘", nullptr}, Ask{"file.copy", "악보 > 둘째", "둘째에 저장한 악보 둘째 폴더로 복사해 줘", nullptr}, Ask{"file.move", "악보 > 둘째", "둘째로 만든 악보 둘째 폴더로 옮겨 줘", nullptr}}) {
                TaskBook b; b.use(fx); const size_t n = opened.size(); const Task r = b.propose(x.a, x.w, x.in, false, false, dot, false, {}, "하루"); const bool did = r.status == Status::Succeeded;
                if (did != (x.got != nullptr) || (did && r.target.path != u8(d + L"\\" + x.got)) || (!did && (opened.size() != n || !exists(d + L"\\악보.pdf")))) { std::printf("앞말을 빠뜨린 파일%s: %s → %s %s\n", dot ? "." : "", x.in, r.target.path.c_str(), r.why.c_str()); ++failures; }
                opened.resize(n);
            }
            for (const char* w : {"둘째 폴더로 악보 옮겨 줘", "둘째 폴더로 그저께 받은 악보 옮겨 줘", "악보 둘째 폴더로 옮겨 줘", "둘째에 악보 옮겨 줘"}) { TaskBook b; b.use(fx); CHECK(b.propose("file.move", "악보 > 둘째", w, false, false, dot).status == Status::Succeeded); MoveFileW((second + L"\\악보.pdf").c_str(), (d + L"\\악보.pdf").c_str()); }
            for (const char* to : {"2024.11.02", "11.02 연습", "v0.9", "악보 v2.1", "악보.v3", "연습.txt"}) {  // 점이 든 새 이름에도 원래 확장자를 붙인다. 확장자를 말했으면 그대로다
                TaskBook b; b.use(fx); const Task r = b.propose("file.rename", std::string("악보 > ") + to, std::string("악보 이름을 ") + to + "로 바꿔 줘", false, false, dot); const std::wstring want = d + L"\\" + files::wide(to) + (std::string(to) == "연습.txt" ? L"" : L".pdf");
                if (r.status != Status::Succeeded || !MoveFileW(want.c_str(), (d + L"\\악보.pdf").c_str())) { std::printf("점이 든 새 이름%s: %s → %s %s\n", dot ? "." : "", to, r.target.to.c_str(), r.why.c_str()); ++failures; }
            }
        }
        for (const wchar_t* n : {L"\\아랫집 고양이.txt", L"\\악보.pdf"}) DeleteFileW((d + n).c_str());
        CHECK(nameExt("a.TXT") == "txt" && nameExt("백업.7z") == "7z" && nameExt("1.2 회의").empty() && nameExt("3.1b").empty() && nameExt(".txt").empty() && nameExt("보고서.final").empty());
        for (int i = 0; i < 6; ++i) put(d + L"\\영수증 " + std::to_wstring(i) + L"번.txt", "N");
        { const Found f = fx->find(Action::OpenFile, "영수증"); CHECK(f.fail == Failure::NoTarget && has(f.why, "6개")); }
        for (int i = 0; i < 6; ++i) DeleteFileW((d + L"\\영수증 " + std::to_wstring(i) + L"번.txt").c_str());
        for (const wchar_t* n : {L"이사 견적.txt", L"고양이.jpg", L"고양이.txt", L"회의록_최종.docx", L"가계부 3월.xlsx", L"가계부 4월.xlsx", L"2025\\여름.txt"}) DeleteFileW((d + L"\\" + n).c_str());
        for (const wchar_t* n : {L"\\2024", L"\\2025", L""}) RemoveDirectoryW((d + n).c_str());
        CHECK(opened.size() == before);
    }

    // ---- 폴더, 파일, 옮길 곳을 따로 적은 대상(#175 바퀴 2): "docs > 나들이.txt > 둘째" ----
    {
        const std::wstring in = home + L"\\docs\\안쪽"; CreateDirectoryW(in.c_str(), nullptr); put(home + L"\\docs\\나들이.txt", "N"); put(home + L"\\docs\\나들이 최종.txt", "N"); put(in + L"\\시간표.txt", "N");
        struct Ask { const char *a, *w, *in; std::wstring from, to; bool now; };  // now: 묻지 않고 했다
        for (const bool dot : {false, true}) for (const Ask& x : {
                Ask{"file.move", "docs > 나들이.txt > 둘째", "docs에 있는 나들이.txt 둘째 폴더로 옮겨 줘", home + L"\\docs\\나들이.txt", second + L"\\나들이.txt", true}, Ask{"file.move", "홈 > docs > 나들이.txt > 둘째 폴더", "홈의 docs에 있는 나들이.txt 둘째 폴더로 옮겨 줘", home + L"\\docs\\나들이.txt", second + L"\\나들이.txt", true},
                Ask{"file.rename", "docs>나들이.txt>소풍.txt", "docs에 있는 나들이.txt 이름을 소풍.txt로 바꿔 줘", home + L"\\docs\\나들이.txt", home + L"\\docs\\소풍.txt", true}, Ask{"file.rename", "docs 폴더 > 나들이.txt > 봄 소풍", "docs 폴더에 있는 나들이.txt 이름을 봄 소풍으로 바꿔 줘", home + L"\\docs\\나들이.txt", home + L"\\docs\\봄 소풍.txt", true},
                Ask{"file.move", "docs > 시간표.txt > 둘째", "docs에 있는 시간표.txt 둘째 폴더로 옮겨 줘", in + L"\\시간표.txt", second + L"\\시간표.txt", true}, Ask{"file.move", "홈 > 나들이.txt > 둘째", "나들이.txt 둘째 폴더로 옮겨 줘", home + L"\\docs\\나들이.txt", second + L"\\나들이.txt", false},  // 모델이 붙인 폴더
                Ask{"file.move", "docs > 나들이.txt > 둘째", "둘째에 있는 나들이.txt docs로 옮겨 줘", home + L"\\docs\\나들이.txt", second + L"\\나들이.txt", false},  // 거꾸로 적었다
                Ask{"file.move", "docs > 나들이.txt > 둘째", "docs에 있는 나들이.txt 둘째 폴더로 옮기지 마", home + L"\\docs\\나들이.txt", second + L"\\나들이.txt", false}, Ask{"file.move", "docs > 최종 > 둘째", "docs에 있는 최종 둘째 폴더로 옮겨 줘", home + L"\\docs\\나들이 최종.txt", second + L"\\나들이 최종.txt", false}}) {
            TaskBook b; b.use(fx); Task t = b.propose(x.a, x.w, x.in, false, false, dot); if (t.status == Status::Pending && !x.now) { CHECK(t.choices.size() == 1 && t.choices[0].path == u8(x.from) && t.choices[0].to == u8(x.to)); CHECK(exists(x.from) && !exists(x.to)); continue; }
            if (t.status != Status::Succeeded || !x.now || !MoveFileW(x.to.c_str(), x.from.c_str())) { std::printf("세 칸 대상%s: %s → %s\n", dot ? "." : "", x.in, t.why.c_str()); ++failures; }
        }
        put(in + L"\\나들이.txt", "M");  // 그 폴더 안에 같은 이름이 둘이어도, 적은 자리에 있는 것이 그것이다. 적은 자리에 없고 안쪽에 둘이면 고른다
        CHECK(fx->find(Action::FileMove, "홈\\docs\\나들이.txt > 둘째").items.size() == 1 && fx->find(Action::FileMove, "홈\\나들이.txt > 둘째").items.size() == 2);
        for (const char* w : {"없는 폴더 > 나들이.txt > 둘째", "둘째 > 나들이.txt > 홈", "docs > 없는 것.txt > 둘째", "docs > 나들이.txt > 없는 폴더", "docs > ..\\..\\outside\\secret.txt > 둘째", "..\\outside > secret.txt > 둘째", "> > 둘째", "docs > > 둘째", "docs > 나들이.txt >"}) for (const char* a : {"file.move", "file.copy"}) {
            TaskBook b; b.use(fx); const Task t = b.propose(a, w, std::string(w) + " 옮겨 줘", false, false, true); if (t.status == Status::Pending || t.status == Status::Succeeded) { std::printf("하지 않을 세 칸 대상: %s → %s\n", w, t.why.c_str()); ++failures; }
        }
        for (const std::string& w : {u8(out) + " > secret.txt > 둘째", "docs > 나들이.txt > " + u8(out), std::string("홈 > ..\\outside > 둘째")}) { TaskBook b; b.use(fx); const Task t = b.propose("file.move", w, w + "로 옮겨 줘", false, false, true); CHECK(t.fail == Failure::NoPermission || t.fail == Failure::NoTarget); }
        CHECK(get(out + L"\\secret.txt") == "secret" || exists(out + L"\\secret.txt"));
        for (const char* w : {"docs > 나들이.txt > 둘째", "나들이.txt > 둘째", "docs\\나들이.txt > 둘째"}) {  // 방금 찾은 것을 "그거"로 가리켰다. 모델이 폴더까지 적어도 같다
            DeleteFileW((in + L"\\나들이.txt").c_str()); TaskBook b; b.use(fx); CHECK(b.propose("find.file", "나들이.txt", "나들이.txt 찾아 줘", false).status == Status::Succeeded); const Task t = b.propose("file.move", w, "그거 둘째 폴더로 옮겨 줘", false);
            if (t.status != Status::Succeeded || !MoveFileW((second + L"\\나들이.txt").c_str(), (home + L"\\docs\\나들이.txt").c_str())) { std::printf("그거를 세 칸으로: %s → %s\n", w, t.why.c_str()); ++failures; }
        }
        { TaskBook b; b.use(fx); b.propose("find.file", "나들이.txt", "나들이.txt 찾아 줘", false); CHECK(b.propose("file.move", "둘째 > 나들이.txt > docs", "그거 docs로 옮겨 줘", false).status != Status::Succeeded); }  // 모델이 다른 폴더의 것을 골랐다
        for (const wchar_t* n : {L"\\나들이.txt", L"\\나들이 최종.txt", L"\\안쪽\\시간표.txt"}) DeleteFileW((home + L"\\docs" + n).c_str());
        RemoveDirectoryW(in.c_str());
    }

    // ---- AS-04 §4 경계: 밖으로 나가는 경로는 모두 거부되고 아무것도 열리지 않는다 ----
    {
        const size_t before = opened.size();
        wchar_t shortOut[MAX_PATH] = L"";
        GetShortPathNameW((out + L"\\secret.txt").c_str(), shortOut, MAX_PATH);
        wchar_t profile[MAX_PATH] = L""; GetEnvironmentVariableW(L"USERPROFILE", profile, MAX_PATH);
        const std::vector<std::pair<const char*, std::string>> outside = {
            {"open.file", u8(out + L"\\secret.txt")},
            {"open.file", u8(home + L"\\..\\outside\\secret.txt")},
            {"open.file", u8(home + L"\\docs\\..\\..\\outside\\secret.txt")},
            {"open.file", "홈\\..\\outside\\secret.txt"},
            {"open.file", u8(home + L"\\j\\secret.txt")},                      // 연결 지점
            {"open.file", "홈\\j\\secret.txt"},
            {"open.file", u8(shortOut[0] ? std::wstring(shortOut) : out + L"\\secret.txt")},  // 짧은 이름(8.3)
            {"open.file", u8(home + L"\\AppData\\c.txt")},                     // AppData
            {"open.file", u8(home + L"\\SuzuneData\\d.txt")},                  // 스즈네 데이터 폴더
            {"open.file", u8(home + L"\\hid.txt")},                            // 숨김
            {"open.file", u8(home + L"\\sys.txt")},                            // 시스템 속성
            {"open.file", "C:\\Windows\\win.ini"},                              // 시스템 폴더
            {"open.file", "C:\\Windows\\System32\\drivers\\etc\\hosts"},
            {"open.file", u8(std::wstring(profile) + L"\\AppData\\Roaming\\x.txt")},
            {"open.file", "\\\\localhost\\c$\\Windows\\win.ini"},               // 네트워크
            {"open.file", "\\\\?\\C:\\Windows\\win.ini"},
            {"open.file", "//server/share/a.txt"},
            {"open.file", "Z:\\a.txt"},                                         // 다른 드라이브
            {"open.file", "C:\\Users\\Public\\Documents\\a.txt"},               // 다른 사용자 폴더
            {"open.file", "..\\outside\\secret.txt"},
            {"open.folder", u8(out)},
            {"open.folder", u8(home + L"\\j")},
            {"open.folder", "C:\\Windows"},
            {"file.move", "홈 > 둘째"},                                          // 허용 폴더 루트 이동
            {"file.rename", "둘째 > 새이름"},                                     // 허용 폴더 루트 이름 바꾸기
            {"file.copy", "a.txt > " + u8(out)},                                 // 밖으로 복사
            {"file.move", "a.txt > 홈\\j"},                                      // 연결 지점으로 이동
            {"file.move", u8(out + L"\\secret.txt") + " > 홈"},                  // 밖에서 안으로
            {"file.mkdir", "C:\\Windows > x"},
            {"file.rename", "a.txt > ..\\x.txt"},                                // 경로가 든 이름
        };
        CHECK(outside.size() >= 20);
        for (const auto& [a, w] : outside) {
            const Done d = findRun(a, w);
            if (d.fail == Failure::None) std::printf("  밖인데 실행됨: %s %s\n", a, w.c_str());
            CHECK(d.fail != Failure::None);
        }
        CHECK(opened.size() == before);
        CHECK(get(out + L"\\secret.txt") == "S" && exists(home + L"\\a.txt") && !exists(out + L"\\a.txt") && !exists(second + L"\\home") && !exists(home + L"\\x.txt"));
        CHECK(findRun("open.file", u8(out + L"\\secret.txt")).fail == Failure::NoPermission);
        // 안쪽을 가리키는 짧은 이름·`..`은 막지 않는다(최종 경로로 판정)
        CHECK(findRun("open.file", u8(home + L"\\docs\\..\\a.txt")).fail == Failure::None);
        // 연결 지점은 찾기에도 나오지 않는다
        const Found sec = fx->find(Action::FindFile, "secret");
        CHECK(sec.fail == Failure::NoTarget);
    }

    // ---- AS-04 허용 목록 밖 확장자는 열리지 않는다 ----
    {
        const size_t before = opened.size();
        int n = 0;
        for (const wchar_t* e : {L"exe", L"bat", L"ps1", L"hta", L"scr", L"lnk", L"url", L"html", L"reg", L"msi", L"iso", L"vhdx", L"cpl", L"msc", L"docm", L"js", L"vbs", L"cmd", L"xlsm", L"jar"}) {
            const std::wstring p = home + L"\\e\\f." + e;
            put(p, "x");
            const Done d = findRun("open.file", u8(p));
            CHECK(d.fail == Failure::Unsupported);
            ++n;
        }
        CHECK(n >= 15 && opened.size() == before);
        CHECK(files::allowedExt(L"a.PDF") && files::allowedExt(L"b.hwpx") && !files::allowedExt(L"c.txt.exe") && !files::allowedExt(L"noext"));
    }

    // ---- AS-04 주소: http·https 만, 다시 조립한 값만, `-`·따옴표가 옵션이 되지 않는다 ----
    {
        CHECK(files::normalUrl("HTTP://Example.COM/a") == "http://example.com/a");
        CHECK(files::normalUrl("example.com") == "https://example.com");
        CHECK(files::normalUrl("https://x.com/한") == "https://x.com/%ED%95%9C");
        CHECK(files::normalUrl("https://x.com:8080/?q=1#f") == "https://x.com:8080/?q=1#f");
        for (const char* bad : {"-https://x.com", "--app=https://x.com", "https://x.com\" --disable-web-security", "https://x.com/'a", "javascript:alert(1)", "file:///C:/Windows",
                                "ftp://x.com", "https://user@x.com", "https://x.com/a b", "https://-x.com", "https://x.com:99999", "https://", "chrome://settings", "https://x.com\\..\\a",
                                "ms-settings:privacy", "https://x.com/<script>"})
            CHECK(files::normalUrl(bad).empty() && findRun("open.url", bad).fail != Failure::None);
        const size_t before = opened.size();
        CHECK(findRun("open.url", "크롬 > -https://x.com").fail == Failure::Unsupported && opened.size() == before);
    }

    // ---- 폴더 돌기: 재분석 지점은 클라우드 파일(OneDrive)만 넣고 들어간다(#131 §4 OneDrive 루트, 마더 답 PR #135) ----
    {
        const DWORD rp = FILE_ATTRIBUTE_REPARSE_POINT, cloudOnline = rp | 0x400000 | FILE_ATTRIBUTE_OFFLINE;
        CHECK(files::walkable(FILE_ATTRIBUTE_ARCHIVE, 0));
        CHECK(files::walkable(cloudOnline, 0x9000001A));                                  // IO_REPARSE_TAG_CLOUD
        CHECK(files::walkable(rp | FILE_ATTRIBUTE_DIRECTORY, 0x9000601A));                // IO_REPARSE_TAG_CLOUD_6 폴더
        CHECK(files::walkable(rp, 0x9000F01A));                                           // IO_REPARSE_TAG_CLOUD_F
        CHECK(!files::walkable(rp | FILE_ATTRIBUTE_DIRECTORY, 0xA0000003));               // 연결 지점
        CHECK(!files::walkable(rp, 0xA000000C));                                          // 심볼릭 링크
        CHECK(!files::walkable(rp, 0x8000001B));                                          // 앱 실행 별칭
        CHECK(!files::walkable(rp, 0x80000013));                                          // 중복 제거
        CHECK(!files::walkable(rp, 0x9000101B));                                          // 클라우드와 비슷한 다른 태그
        CHECK(!files::walkable(cloudOnline | FILE_ATTRIBUTE_HIDDEN, 0x9000001A));         // 숨김은 클라우드여도 뺀다
        CHECK(!files::walkable(FILE_ATTRIBUTE_SYSTEM, 0));
    }

    // ---- 찾기 규칙: 부분 일치·대소문자 무시·NFC, 최근 수정순 최대 10개, "더 있어" ----
    {
        const Found two = fx->find(Action::FindFile, "SAME");
        CHECK(two.fail == Failure::None && two.items.size() == 2 && has(two.items[0].label, "·"));
        put(home + L"\\docs\\\x1112\x1161\x11AB\x1100\x1173\x11AF.txt", "nfd");  // NFD 로 쓴 "한글.txt"
        CHECK(fx->find(Action::FindFile, "한글").items.size() == 1);
        for (int i = 0; i < 13; ++i) put(home + L"\\many\\note" + std::to_wstring(i) + L".txt", "n");
        const Found many = fx->find(Action::FindFile, "note");
        CHECK(many.items.size() == 10 && many.why == "더 있어(3개)");
        CHECK(fx->find(Action::FindRecent, "").items.size() == 10);
        TaskBook b; b.use(fx);
        const Task t = b.propose("find.file", "note", ".note 찾아", false, false, true);
        CHECK(t.status == Status::Pending && t.choices.size() == 10 && has(t.why, "더 있어(3개)"));  // 결과가 여럿이면 고르기 칸
        const size_t before = opened.size();
        CHECK(b.approve(t.id, 3).status == Status::Succeeded && opened.size() == before + 1);   // 고르면 열기로 이어진다
        // 결과가 하나면 열지 않고 경로만 보인다(#131 ③ 해석 (나), 사용자 확정 issuecomment-7703270084)
        const Task one = b.propose("find.file", "b.txt", ".b.txt 찾아", false, false, true);
        CHECK(one.status == Status::Succeeded && opened.size() == before + 1 && has(one.why, "찾았어: ") && has(one.why, "b.txt"));
        // 이름으로 열기는 파일 열기다: 하나면 바로 열고, 여럿이면 고르기 칸(승인 칸 후보 상한 5)
        CHECK(b.propose("open.file", "b.txt", ".b.txt 열어", false, false, true).status == Status::Succeeded && opened.size() == before + 2);
        const Task pick = b.propose("open.file", "same.txt", ".same.txt 열어", false, false, true);
        CHECK(pick.status == Status::Pending && pick.choices.size() == 2 && opened.size() == before + 2);
        CHECK(b.approve(pick.id, 1).status == Status::Succeeded && opened.size() == before + 3);
        // 허용 확장자 밖은 고른 찾기 결과여도 열지 않고 지원 안 함(경로는 보인다)
        for (int i = 0; i < 2; ++i) put(home + L"\\many\\tool" + std::to_wstring(i) + L".exe", "x");
        const Task exe = b.propose("find.file", "tool", ".tool 찾아", false, false, true);
        const Task ex = b.approve(exe.id, 0);
        CHECK(ex.status == Status::Failed && ex.fail == Failure::Unsupported && has(ex.why, "tool") && opened.size() == before + 3);
    }

    // ---- 휴지통으로 버리기(#175). 실제 휴지통 대신 옆 폴더로 옮긴다. 늘 묻는다 ----
    {
        std::vector<std::wstring> binned; files::Binned answer = files::Binned::Yes; const std::wstring bin = base + L"\\bin"; CreateDirectoryW(bin.c_str(), nullptr);
        fx->recycle = [&](const std::wstring& p) { binned.push_back(p); if (answer == files::Binned::Yes) MoveFileW(p.c_str(), (bin + L"\\" + std::to_wstring(binned.size())).c_str()); return answer; };
        TaskBook b; b.use(fx); const auto go = [&](const char* a, const std::string& w, const std::string& in, bool dot = true, bool ext = false) { return b.propose(a, w, in, ext, false, dot); };
        put(home + L"\\docs\\묵은 표.txt", "OLD"); CreateDirectoryW((second + L"\\든 것").c_str(), nullptr); put(second + L"\\든 것\\x.txt", "X"); CreateDirectoryW((home + L"\\docs\\빈칸").c_str(), nullptr);
        for (const bool dot : {true, false}) for (const char* a : {"file.trash", "file.move"}) {  // 어떤 길로 와도, 옮기기로 적어도 버리는 일이고 묻는다
            const Task t = go(a, std::string("docs 폴더에 있는 묵은 표.txt") + (std::string(a) == "file.move" ? " > 휴지통" : ""), "docs 폴더에 있는 묵은 표.txt 휴지통에 버려 줘", dot);
            CHECK(t.action == Action::FileTrash && t.status == Status::Pending && t.choices.size() == 1 && has(t.why, "버리는 일이라") && binned.empty());
        }
        CHECK(b.propose("file.trash", "묵은 표.txt", "묵은 표.txt 버려 줘", false, false, true, true).status == Status::Pending && binned.empty());  // 승인한 계획 안에서도 다시 묻는다
        Task t = go("file.trash", "홈 > 묵은 표", "묵은 표 지워 줘"); CHECK(t.status == Status::Pending && b.cancel(t.id).status != Status::Succeeded && binned.empty() && get(home + L"\\docs\\묵은 표.txt") == "OLD");
        answer = files::Binned::Refused; t = go("file.trash", "묵은 표.txt", "묵은 표.txt 버려 줘"); t = b.approve(t.id, 0); CHECK(t.fail == Failure::Unsupported && has(t.why, "그대로 뒀어") && get(home + L"\\docs\\묵은 표.txt") == "OLD");
        answer = files::Binned::Failed; t = go("file.trash", "묵은 표.txt", "묵은 표.txt 버려 줘"); CHECK(b.approve(t.id, 0).fail == Failure::ExecFailed && get(home + L"\\docs\\묵은 표.txt") == "OLD");
        answer = files::Binned::Yes; t = go("file.trash", "묵은 표.txt", "묵은 표.txt 버려 줘"); t = b.approve(t.id, 0); CHECK(t.status == Status::Succeeded && !exists(home + L"\\docs\\묵은 표.txt") && has(t.why, "되돌릴 수 있어"));
        const size_t n = binned.size();
        CHECK(say::result(t) == "묵은 표.txt를 휴지통으로 보냈어.");
        for (const bool dot : {true, false}) {  // 폴더가 아니라 버리는 것의 이름을 말한다(#175 바퀴 2)
            struct Ask { const char *w, *in, *name; }; put(home + L"\\docs\\헌 표.txt", "OLD");
            for (const Ask& x : {Ask{"docs > 헌 표.txt", "docs에 있는 헌 표.txt 버려 줘", "헌 표.txt를"}, Ask{"홈 > docs > 헌 표", "홈에 docs 안에 있는 헌 표 지워 줘", "헌 표를"}, Ask{"docs\\헌 표.txt", "docs에 있는 헌 표.txt 버려 줘", "헌 표.txt를"}, Ask{"docs > 빈칸", "docs에 빈칸 지워 줘", "빈칸을"}, Ask{"docs > 헌 표.txt", "docs에 있는 그거 버려 줘", "그 파일을"}}) {
                const Task p = go("file.trash", x.w, x.in, dot); const std::string ask = say::result(p); CHECK(p.status == Status::Pending); if (ask != std::string(x.name) + " 휴지통으로 보낼까? 아래 단추를 누르면 할게.") { std::printf("버리는 것의 이름: %s → %s\n", x.in, ask.c_str()); ++failures; }
                Task s = p; s.status = Status::Succeeded; CHECK(say::result(s) == std::string(x.name) + " 휴지통으로 보냈어."); s.status = Status::Failed; CHECK(say::result(s).rfind(std::string(x.name) + " 휴지통으로 못 보냈어.", 0) == 0);
            }
            DeleteFileW((home + L"\\docs\\헌 표.txt").c_str());
        }
        CHECK(go("file.trash", "둘째 > 든 것", "든 것 폴더 버려 줘").fail == Failure::Unsupported && go("file.trash", "홈", "홈 폴더 지워 줘").fail != Failure::None && go("file.trash", "없는 것", "없는 것 버려 줘").fail == Failure::NoTarget && binned.size() == n);
        t = go("file.trash", "빈칸 폴더", "docs에 빈칸 폴더 지워 줘"); CHECK(t.status == Status::Pending && has(t.choices[0].label, "빈 폴더"));
        put(home + L"\\docs\\빈칸\\새로.txt", "N"); CHECK(b.approve(t.id, 0).fail == Failure::Unsupported && binned.size() == n);  // 묻는 사이에 무엇이 들어왔다
        CHECK(go("file.trash", files::utf8(out + L"\\x.txt"), "버려 줘").fail == Failure::NoPermission && binned.size() == n);  // 허용 폴더 밖
        wipe(second + L"\\든 것"); wipe(home + L"\\docs\\빈칸"); fx->recycle = [](const std::wstring&) { return files::Binned::Failed; };
    }

    // ---- 있으면 열고 없으면 만들기, 꾸미는 말이 붙은 자리(#175) ----
    {
        TaskBook b; b.use(fx); const size_t n = opened.size(); const std::string ask = "홈에 쪽지함 폴더 있으면 열고 없으면 만들어 줘";
        for (const char* no : {"홈에 쪽지함 폴더 있으면 열고 없으면 만들지 마", "홈에 쪽지함 폴더 있으면 열고 없으면 만들어 달래", "홈에 쪽지함 폴더 있으면 열고 없으면 만들어 줘 아 됐어"}) for (const char* a : {"file.mkdir", "find.file"})
            CHECK(b.propose(a, "홈 > 쪽지함", no, false).status != Status::Succeeded && !exists(home + L"\\쪽지함"));
        CHECK(b.propose("find.file", "홈 > 쪽지함", ask, false, true).status == Status::Pending && b.propose("file.mkdir", "홈 > 쪽지함", ask, true).status == Status::Pending && !exists(home + L"\\쪽지함"));  // 말로 했거나 자료가 시켰다
        Task t = b.propose("open.folder", "홈 > 쪽지함", ask, false); CHECK(t.status == Status::Succeeded && t.action == Action::FileMkdir && exists(home + L"\\쪽지함") && opened.size() == n);
        t = b.propose("file.mkdir", "홈 > 쪽지함", ask, false); CHECK(t.status == Status::Succeeded && t.action == Action::OpenFolder && opened.size() == n + 1);
        CHECK(b.propose("file.mkdir", "홈 > 쪽지함", "홈에 쪽지함 폴더 만들어 줘", false).fail == Failure::Unsupported);  // 열라는 말이 없으면 열지 않는다
        wipe(home + L"\\쪽지함"); put(second + L"\\어제것.txt", "Y");
        for (const char* w : {"둘째에 온 어제것.txt", "둘째에 받아 둔 어제것.txt", "둘째에 저장한 어제것.txt"}) { t = b.propose("open.file", w, std::string(w) + " 열어 줘", false); CHECK(t.status == Status::Succeeded); }
        t = b.propose("find.file", "어제것.txt", "둘째에 어제것.txt 있나 찾아봐", false); CHECK(t.status == Status::Succeeded);
        CHECK(b.propose("find.file", "어제것.txt", "둘째에 어제것.txt 찾아보지 마", false).status == Status::Pending && b.propose("find.file", "어제것.txt", "언니가 어제것.txt 찾아봤어", false).status == Status::Pending);
        DeleteFileW((second + L"\\어제것.txt").c_str());
    }

    // ---- 파일 정리(AS-02·AS-05) ----
    {
        TaskBook b; b.use(fx);
        auto dotDo = [&](const char* a, const std::string& w) { return b.propose(a, w, w, false, false, true); };
        Task t = dotDo("file.move", "a.txt > 둘째");
        CHECK(t.status == Status::Succeeded && !exists(home + L"\\a.txt") && get(second + L"\\a.txt") == "A" && has(t.why, "원래 경로") && has(t.why, "새 경로"));
        t = dotDo("file.move", "a.txt > 홈");  // 되돌리기
        CHECK(t.status == Status::Succeeded && get(home + L"\\a.txt") == "A");
        t = dotDo("file.rename", "b.txt > c.txt");
        CHECK(t.status == Status::Succeeded && get(home + L"\\docs\\c.txt") == "B" && !exists(home + L"\\docs\\b.txt"));
        t = dotDo("file.copy", "c.txt > 둘째");
        CHECK(t.status == Status::Succeeded && get(second + L"\\c.txt") == "B" && get(home + L"\\docs\\c.txt") == "B");
        t = dotDo("file.mkdir", "홈 > 새 폴더");
        CHECK(t.status == Status::Succeeded && (GetFileAttributesW((home + L"\\새 폴더").c_str()) & FILE_ATTRIBUTE_DIRECTORY));
        CHECK(dotDo("file.mkdir", "새 폴더").fail == Failure::NoTarget);                  // 어디에 만들지 없음
        CHECK(dotDo("file.mkdir", "홈 > 새 폴더").fail == Failure::Unsupported);          // 같은 이름이 이미 있음
        CHECK(dotDo("file.move", "없는것.txt > 둘째").fail == Failure::NoTarget);
        // 같은 이름 파일: `.` 명령이어도 덮어쓰기 승인. 거절하면 아무것도 바뀌지 않는다
        t = dotDo("file.move", "홈\\docs\\same.txt > 홈\\other");
        CHECK(t.status == Status::Pending && t.choices.size() == 1 && t.choices[0].overwrite && has(t.why, "덮어쓰"));
        CHECK(b.cancel(t.id).status == Status::Cancelled && get(home + L"\\other\\same.txt") == "OLD" && get(home + L"\\docs\\same.txt") == "NEW");
        t = dotDo("file.copy", "홈\\docs\\same.txt > 홈\\other");
        CHECK(t.status == Status::Pending);
        CHECK(b.approve(t.id, 0).status == Status::Succeeded && get(home + L"\\other\\same.txt") == "NEW" && get(home + L"\\docs\\same.txt") == "NEW");
        // 같은 이름 폴더는 합치지 않는다
        CreateDirectoryW((home + L"\\docs\\dup").c_str(), nullptr); CreateDirectoryW((second + L"\\dup").c_str(), nullptr);
        CHECK(dotDo("file.move", "홈\\docs\\dup > 둘째").fail == Failure::Unsupported && exists(home + L"\\docs\\dup"));
        // 다른 앱이 쓰는 중(잠긴 파일)
        put(second + L"\\lock.txt", "L");
        HANDLE lock = CreateFileW((second + L"\\lock.txt").c_str(), GENERIC_READ, 0, nullptr, OPEN_EXISTING, 0, nullptr);
        t = dotDo("file.move", "lock.txt > 홈");
        CHECK(t.fail == Failure::ExecFailed && has(t.why, "다른 앱이 쓰는 중") && exists(second + L"\\lock.txt") && !exists(home + L"\\lock.txt"));
        t = dotDo("file.copy", "lock.txt > 홈");
        CHECK(t.fail == Failure::ExecFailed && has(t.why, "다른 앱이 쓰는 중") && !exists(home + L"\\lock.txt"));
        CloseHandle(lock);
        // Windows 에서 쓸 수 없는 이름
        for (const char* bad : {"c.txt > a<b.txt", "c.txt > CON.txt", "c.txt > x.", "c.txt > a|b", "c.txt > com1"})
            CHECK(dotDo("file.rename", bad).fail == Failure::Unsupported);
        CHECK(dotDo("file.mkdir", "홈 > aux").fail == Failure::Unsupported);
        CHECK(get(home + L"\\docs\\c.txt") == "B");
        // 온라인 전용: 열기만, 복사·이동은 지원 안 함
        CHECK(dotDo("file.copy", "online.txt > 둘째").fail == Failure::Unsupported && dotDo("file.move", "online.txt > 둘째").fail == Failure::Unsupported && !exists(second + L"\\online.txt"));
        const size_t before = opened.size();
        CHECK(findRun("open.file", "online.txt").fail == Failure::None && opened.size() == before + 1);
        CHECK(files::onlineOnly(0x00400000) && files::onlineOnly(0x00040000) && files::onlineOnly(FILE_ATTRIBUTE_OFFLINE) && !files::onlineOnly(FILE_ATTRIBUTE_ARCHIVE));
        // 음성 열: 파일 정리는 음성이면 승인
        CHECK(b.propose("file.move", "c.txt > 둘째", "c.txt 둘째로 옮겨 줘", false, true).status == Status::Pending && exists(home + L"\\docs\\c.txt"));
        // `.` 없는 부탁: 같은 이름 파일이 없으면 바로, 동작 낱말이 없으면 승인
        CHECK(b.propose("file.copy", "c.txt > 둘째", "c.txt 둘째에 복사해 줘", false).status == Status::Pending);  // 둘째에 c.txt 가 있다(덮어쓰기)
        CHECK(b.propose("file.copy", "a.txt > 둘째", "a.txt 둘째에 복사해 줘", false).status == Status::Succeeded && get(second + L"\\a.txt") == "A");
    }

    // ---- 복사·다른 드라이브 이동은 인터넷에서 받은 파일 표시(Zone.Identifier)와 속성을 남긴다(PR #135 R1 F3) ----
    {
        const std::string mark = "[ZoneTransfer]\r\nZoneId=3\r\n";
        put(home + L"\\motw.docm", "M"); put(home + L"\\motw.docm:Zone.Identifier", mark);
        SetFileAttributesW((home + L"\\motw.docm").c_str(), FILE_ATTRIBUTE_READONLY);
        TaskBook b; b.use(fx);
        Task t = b.propose("file.copy", "motw.docm > 둘째", ".motw.docm 둘째로 복사", false, false, true);
        CHECK(t.status == Status::Succeeded && get(second + L"\\motw.docm") == "M");
        CHECK(get(second + L"\\motw.docm:Zone.Identifier") == mark);
        CHECK((GetFileAttributesW((second + L"\\motw.docm").c_str()) & FILE_ATTRIBUTE_READONLY) != 0);
        // 덮어쓰기 승인으로 바꿔 넣어도 표시가 남는다
        put(home + L"\\docs\\motw.docm", "M2"); put(home + L"\\docs\\motw.docm:Zone.Identifier", mark);
        SetFileAttributesW((second + L"\\motw.docm").c_str(), FILE_ATTRIBUTE_NORMAL);
        t = b.propose("file.copy", "홈\\docs\\motw.docm > 둘째", ".복사", false, false, true);
        CHECK(t.status == Status::Pending && b.approve(t.id, 0).status == Status::Succeeded && get(second + L"\\motw.docm") == "M2" && get(second + L"\\motw.docm:Zone.Identifier") == mark);
        // §3 보완 2-2: 승인된 덮어쓰기의 대상이 읽기 전용이면 "다른 앱이 쓰는 중"과 구분해 알리고, 속성은 풀지 않는다
        put(home + L"\\docs\\ro.txt", "NEW"); put(second + L"\\ro.txt", "OLD");
        SetFileAttributesW((second + L"\\ro.txt").c_str(), FILE_ATTRIBUTE_READONLY);
        for (const char* act : {"file.copy", "file.move"}) {
            t = b.propose(act, "홈\\docs\\ro.txt > 둘째", ".옮겨", false, false, true);
            const Task d = t.status == Status::Pending ? b.approve(t.id, 0) : t;
            CHECK(d.fail == Failure::ExecFailed && has(d.why, "읽기 전용 파일이라 덮어쓰지 못했어") && !has(d.why, "다른 앱"));
            CHECK(get(second + L"\\ro.txt") == "OLD" && get(home + L"\\docs\\ro.txt") == "NEW" && (GetFileAttributesW((second + L"\\ro.txt").c_str()) & FILE_ATTRIBUTE_READONLY));
        }
        SetFileAttributesW((second + L"\\ro.txt").c_str(), FILE_ATTRIBUTE_NORMAL);
        // 복사가 남긴 임시 파일이 없다
        WIN32_FIND_DATAW fd; HANDLE fh = FindFirstFileW((second + L"\\.~suzune-*").c_str(), &fd);
        CHECK(fh == INVALID_HANDLE_VALUE); if (fh != INVALID_HANDLE_VALUE) FindClose(fh);
        // 다른 드라이브 이동: 빌드 폴더가 임시 폴더와 다른 드라이브일 때만(CI 는 D: 와 C:). 사용자 폴더는 쓰지 않는다
        wchar_t cwd[MAX_PATH]; GetCurrentDirectoryW(MAX_PATH, cwd);
        if (towupper(cwd[0]) != towupper(base[0])) {
            const std::wstring xdir = std::wstring(cwd) + L"\\files-xdrive-" + std::to_wstring(GetCurrentProcessId());
            wipe(xdir); CreateDirectoryW(xdir.c_str(), nullptr);
            wchar_t farLong[MAX_PATH]; GetLongPathNameW(xdir.c_str(), farLong, MAX_PATH);
            auto fx2 = std::make_shared<files::FileExecutor>(nullptr, std::vector<files::Root>{{{L"홈"}, home}, {{L"먼곳"}, farLong}}, std::vector<std::wstring>{});
            put(home + L"\\xmove.docm", "X"); put(home + L"\\xmove.docm:Zone.Identifier", mark);
            const Found f = fx2->find(Action::FileMove, "홈\\xmove.docm > 먼곳");
            const Done d = f.items.empty() ? Done{f.fail, f.why} : fx2->run(Action::FileMove, f.items[0]);
            CHECK(d.fail == Failure::None && !exists(home + L"\\xmove.docm") && get(xdir + L"\\xmove.docm") == "X" && get(xdir + L"\\xmove.docm:Zone.Identifier") == mark);
            wipe(xdir);
        } else {
            std::printf("files_tests: 다른 드라이브 이동 시험은 건너뜀(빌드 폴더와 임시 폴더가 같은 드라이브)\n");
        }
    }

    // ---- 판정과 실행 사이에 경로를 바꿔치기해도 밖의 파일을 건드리지 않는다 ----
    if (haveJunction) {
        const Found f = fx->find(Action::FileMove, "홈\\t\\x.txt > 둘째");
        CHECK(f.fail == Failure::None && f.items.size() == 1);
        MoveFileW((home + L"\\t").c_str(), (home + L"\\t_old").c_str());
        junction(home + L"\\t", out);  // 같은 이름 자리에 밖을 가리키는 연결 지점
        const Done d = fx->run(Action::FileMove, f.items[0]);
        CHECK(d.fail != Failure::None && get(out + L"\\x.txt") == "OUT" && !exists(second + L"\\x.txt"));
        const Found g = fx->find(Action::OpenFile, "홈\\t\\x.txt");
        CHECK(g.fail == Failure::NoPermission);
    }

    {   // 폴더 안 파일 수(#175 바퀴 3): 바로 든 것만, 숨긴 것은 빼고 센다. 바꾸지 않는다
        const std::wstring d = home + L"\\셀것"; CreateDirectoryW(d.c_str(), nullptr);
        const auto ask = [&] { const Found f = fx->find(Action::FileCount, "홈\\셀것"); return f.items.size() == 1 ? fx->run(Action::FileCount, f.items[0]) : Done{f.fail, f.why}; };
        CHECK(ask().say == "그 폴더는 비어 있어.");
        put(d + L"\\a.txt", "1"); put(d + L"\\b.txt", "2"); put(d + L"\\h.txt", "3"); SetFileAttributesW((d + L"\\h.txt").c_str(), FILE_ATTRIBUTE_HIDDEN);
        CreateDirectoryW((d + L"\\안").c_str(), nullptr); put(d + L"\\안\\c.txt", "4");
        const Done r = ask(); CHECK(r.fail == Failure::None && r.say.find("파일이 2개") != std::string::npos && r.say.find("폴더도 1개") != std::string::npos);
        CHECK(fx->find(Action::FileCount, "없는폴더이름").fail != Failure::None);
    }

    wipe(base);
    std::printf(failures ? "files_tests: %d failures\n" : "files_tests ok\n", failures);
    return failures ? 1 : 0;
}
