// 폴더 정리와 되돌리기(Issue #142 §4-3, A3-06). 임시 폴더를 허용 폴더(뿌리)로 넣어 실제 파일로 시험한다. 사용자 폴더는 건드리지 않는다.
// 앱이 중간에 꺼진 경우는 이 시험 파일을 자식 프로세스로 다시 띄워, 기록을 쓴 순간이나 옮기기 전에 TerminateProcess 로 끊는다(소멸자·정리 없이 끝난다).
// 되돌린 뒤 처음과 같은지는 모든 파일의 상대 경로와 내용 해시(SHA-256), 폴더 목록으로 대조한다. 파일 이름은 모두 지어낸 것이다.
#include <cstdio>
#include <map>
#include <set>
#include "../src/commands.hpp"
#include <bcrypt.h>
#pragma comment(lib, "bcrypt")

static int failures = 0;
#define CHECK(c) do { if (!(c)) { std::printf("FAIL tidy_tests.cpp:%d %s\n", __LINE__, #c); ++failures; } } while (0)
static bool has(const std::string& s, const std::string& w) { return s.find(w) != std::string::npos; }

static void put(const std::wstring& p, const std::string& s) { FILE* f = nullptr; _wfopen_s(&f, p.c_str(), L"wb"); if (f) { std::fwrite(s.data(), 1, s.size(), f); std::fclose(f); } }
static std::string get(const std::wstring& p) {
    FILE* f = nullptr; _wfopen_s(&f, p.c_str(), L"rb");
    if (!f) return "<없음>";
    std::string s; char b[4096]; size_t n;
    while ((n = std::fread(b, 1, sizeof b, f)) > 0) s.append(b, n);
    std::fclose(f); return s;
}
static bool exists(const std::wstring& p) { return GetFileAttributesW(p.c_str()) != INVALID_FILE_ATTRIBUTES; }
static std::string sha(const std::string& data) {
    BCRYPT_ALG_HANDLE a = nullptr; BCRYPT_HASH_HANDLE h = nullptr; unsigned char out[32] = {};
    BCryptOpenAlgorithmProvider(&a, BCRYPT_SHA256_ALGORITHM, nullptr, 0);
    BCryptCreateHash(a, &h, nullptr, 0, nullptr, 0, 0);
    BCryptHashData(h, reinterpret_cast<PUCHAR>(const_cast<char*>(data.data())), static_cast<ULONG>(data.size()), 0);
    BCryptFinishHash(h, out, 32, 0); BCryptDestroyHash(h); BCryptCloseAlgorithmProvider(a, 0);
    std::string s; char b[3]; for (unsigned char c : out) { std::snprintf(b, sizeof b, "%02x", c); s += b; } return s;
}
// 폴더 아래 모든 파일(상대 경로 → 내용 해시)과 폴더(상대 경로). 연결 지점 안으로는 들어가지 않는다
struct Tree { std::map<std::wstring, std::string> files; std::set<std::wstring> dirs; };
static void walk(const std::wstring& root, const std::wstring& rel, Tree& t) {
    WIN32_FIND_DATAW f; HANDLE h = FindFirstFileW((root + rel + L"\\*").c_str(), &f);
    if (h == INVALID_HANDLE_VALUE) return;
    do {
        if (!wcscmp(f.cFileName, L".") || !wcscmp(f.cFileName, L"..")) continue;
        const std::wstring r = rel + L"\\" + f.cFileName;
        if (f.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) { t.dirs.insert(r); if (!(f.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT)) walk(root, r, t); }
        else t.files[r] = sha(get(root + r));
    } while (FindNextFileW(h, &f));
    FindClose(h);
}
static Tree tree(const std::wstring& root) { Tree t; walk(root, L"", t); return t; }
static std::multiset<std::string> hashes(const Tree& t) { std::multiset<std::string> m; for (const auto& [p, h] : t.files) m.insert(h); return m; }
static void wipe(const std::wstring& d) {
    WIN32_FIND_DATAW f; HANDLE h = FindFirstFileW((d + L"\\*").c_str(), &f);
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
static std::shared_ptr<files::FileExecutor> desk(const std::wstring& home) { return std::make_shared<files::FileExecutor>(nullptr, std::vector<files::Root>{{{L"다운로드", L"downloads"}, home}}, std::vector<std::wstring>{}); }
static void setTime(const std::wstring& p, int year, int month) {
    SYSTEMTIME st{}; st.wYear = static_cast<WORD>(year); st.wMonth = static_cast<WORD>(month); st.wDay = 15; st.wHour = 12;
    FILETIME ft; SystemTimeToFileTime(&st, &ft);
    HANDLE h = CreateFileW(p.c_str(), FILE_WRITE_ATTRIBUTES, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, 0, nullptr);
    SetFileTime(h, nullptr, nullptr, &ft); CloseHandle(h);
}
static const wchar_t* const kExts[] = {L"pdf", L"jpg", L"mp4", L"mp3", L"zip", L"exe", L"xyz", L"txt", L"png", L"docx", L"7z", L"flac"};
// 시험용 파일 300개와, 이름이 겹치게 미리 있는 하위 폴더. 같은 내용의 파일도 섞는다
static void fill300(const std::wstring& home) {
    for (int i = 1; i <= 300; ++i) {
        wchar_t n[32]; swprintf_s(n, L"f%03d.%s", i, kExts[i % 12]);
        put(home + L"\\" + n, i % 50 == 0 ? std::string("같은 내용") : "내용 " + std::to_string(i) + std::string(static_cast<size_t>(i % 7) * 100, 'x'));
    }
    CreateDirectoryW((home + L"\\사진").c_str(), nullptr);  // f001.jpg 가 겹치고 "f001 (2).jpg" 도 이미 있다 → "f001 (3).jpg"
    put(home + L"\\사진\\f001.jpg", "먼저 있던 사진"); put(home + L"\\사진\\f001 (2).jpg", "먼저 있던 사진 2");
    CreateDirectoryW((home + L"\\문서").c_str(), nullptr);
    put(home + L"\\문서\\f012.pdf", "먼저 있던 문서");
}
static int child(const std::wstring& home, const std::wstring& journal, size_t killAt, bool logged) {
    auto fx = desk(home);
    const tidy::Scan s = tidy::look(*fx, "다운로드", tidy::By::Type);
    tidy::Hooks h;
    if (logged) h.logged = [killAt](size_t k) { if (k == killAt) TerminateProcess(GetCurrentProcess(), 9); };
    else h.before = [killAt](size_t k, size_t) { if (k == killAt) TerminateProcess(GetCurrentProcess(), 9); return std::string(); };
    tidy::run(*fx, journal, s, {}, 1000, h);
    return 0;  // 끊기지 않았다(시험 실패)
}
static DWORD spawn(const std::wstring& home, const std::wstring& journal, size_t killAt, bool logged) {
    wchar_t self[MAX_PATH]; GetModuleFileNameW(nullptr, self, MAX_PATH);
    std::wstring cmd = L"\"" + std::wstring(self) + L"\" --child \"" + home + L"\" \"" + journal + L"\" " + std::to_wstring(killAt) + (logged ? L" logged" : L" before");
    STARTUPINFOW si{sizeof si}; PROCESS_INFORMATION pi{};
    if (!CreateProcessW(nullptr, cmd.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi)) return 1;
    WaitForSingleObject(pi.hProcess, 120000);
    DWORD code = 1; GetExitCodeProcess(pi.hProcess, &code);
    CloseHandle(pi.hThread); CloseHandle(pi.hProcess);
    return code;
}

struct Model : ChatProvider {
    std::vector<std::string> plans; int calls = 0; std::string note, asked;
    ChatResult reply(const std::string&) override { ++calls; return {true, "응."}; }
    ChatResult decide(const std::string& n, const std::string& a) override { note = n; asked = a; const std::string p = plans.empty() ? std::string("none|x") : plans[std::min<size_t>(calls, plans.size() - 1)]; ++calls; return {true, p}; }
    void addContext(const std::string&, const std::string&) override {}
    void noteContext(const std::string&) override {}
};
struct App {  // 앱 한 번의 실행
    CommandContext ctx; Model model; long long now = 1000;
    App(const std::wstring& home, const std::filesystem::path& journal) {
        ctx.clock = [this] { return proactive::Clock{now, 0}; };
        auto t = std::make_shared<CommandContext::TidyPc>(); t->files = desk(home); t->journal = journal; ctx.tidyPc = t;
    }
    ChatResult say(const std::string& in, std::vector<std::string> plans = {}) { model.plans = std::move(plans); model.calls = 0; return handleInput(model, ctx, in, VoiceNote{}); }
    ChatResult approve(const ChatResult& r) { return afterApproval(model, ctx, ctx.tasks.approve(std::stoll(r.taskJson.substr(r.taskJson.find("\"id\":") + 5)), 0)); }
    ChatResult cancel(const ChatResult& r) { return afterApproval(model, ctx, ctx.tasks.cancel(std::stoll(r.taskJson.substr(r.taskJson.find("\"id\":") + 5)))); }
};

int main(int argc, char** argv) {
    if (argc > 1 && std::string(argv[1]) == "--child") { int n = 0; wchar_t** w = CommandLineToArgvW(GetCommandLineW(), &n); return n > 5 ? child(w[2], w[3], std::wcstoul(w[4], nullptr, 10), std::wstring(w[5]) == L"logged") : 2; }
    using namespace tidy;
    {  // 나누기는 확장자로만 한다
        CHECK(kindOf(L"a.PDF") == L"문서" && kindOf(L"b.jpeg") == L"사진" && kindOf(L"c.mkv") == L"영상" && kindOf(L"d.flac") == L"음악");
        CHECK(kindOf(L"e.7z") == L"압축" && kindOf(L"setup.msi") == L"설치 파일" && kindOf(L"f.xyz") == L"기타" && kindOf(L"README") == L"기타" && kindOf(L".bashrc") == L"기타");
        CHECK(numbered(L"a.pdf", 1) == L"a.pdf" && numbered(L"a.pdf", 2) == L"a (2).pdf" && numbered(L"a.tar.gz", 3) == L"a.tar (3).gz" && numbered(L"README", 2) == L"README (2)" && numbered(L".env", 2) == L".env (2)");
        SYSTEMTIME st{}; st.wYear = 2026; st.wMonth = 3; st.wDay = 15; st.wHour = 12; FILETIME ft; SystemTimeToFileTime(&st, &ft);
        CHECK(monthOf(ull(ft)) == L"2026-03");
    }
    {  // 모델 답 읽기
        Ask a = parse("folder|다운로드\nby|month");
        CHECK(!a.error && a.folder == "다운로드" && a.by == By::Month);
        a = parse("```\nfolder|바탕화면\n```"); CHECK(!a.error && a.by == By::Type);  // 기준을 말하지 않으면 종류별
        CHECK(parse("none|지우기는 안 해").cannot == "지우기는 안 해");
        CHECK(parse("by|type").error && parse("folder|a\nby|size").error && parse("folder|a\nfolder|b").error && parse("folder|a\nmove|x").error && parse("").error);
    }
    {  // `.` 명령 가르기(모델 0회)
        CHECK(route("다운로드 폴더 정리해 줘") == Route::Make && route("바탕화면 정리") == Route::Make && route("사진 달별로 정리해") == Route::Make);
        CHECK(route("문서 폴더 정리해 줘") == Route::Make && route("다운로드\\과제 폴더 종류대로 정리해 줘") == Route::Make);
        CHECK(route("되돌려 줘") == Route::Undo && route("정리 되돌려 줘") == Route::Undo && route("정리 취소") == Route::Undo);
        CHECK(route("정리 3 120 빼고") == Route::Drop);
        CHECK(route("무선 마우스 3개 비교해서 문서로 정리해 줘") == Route::None);  // 조사 문서(4-4)
        CHECK(route("이 문서 정리해 줘") == Route::None && route("오늘 할 일 정리해 줘") == Route::None && route("정리 모드 만들어 줘") == Route::None);
        CHECK(deletes("다운로드 폴더 정리하고 오래된 건 지워 줘") && !deletes("다운로드 폴더 정리해 줘"));
        const auto d = dropped("정리 3번이랑 120 빼고 7"); CHECK(d.size() == 2 && d[0] == 3 && d[1] == 120);
    }
    {  // 점 없이 쓴 말(#175 바퀴 3): 폴더를 가리키는 말과 시키는 말만 있을 때만이다
        using chain::Feature;
        for (const char* q : {"다운로드 폴더 정리해 줘", "바탕화면 종류별로 싹 나눠 줄래?", "사진들 달마다 따로 모아 주세요", "과제 폴더 확장자별로 분류해 줘", "문서 폴더 너무 지저분해, 유형별로 치워 줘"}) CHECK(chain::orders(Feature::Tidy, q));
        for (const char* q : {"문서 정리해 줘", "사진 찍는 법 종류별로 정리해 줘", "다운로드 속도 느린 까닭 정리해 줘", "이따가 다운로드 폴더 정리해 줘", "엄마가 다운로드 폴더 정리해 달래", "다운로드 폴더 정리했어", "바탕화면 꾸미는 법 유형별로 정리해 줘", "다운로드 폴더 만드는 법 정리해 줘", "다운로드 폴더 정리할까", "회의 내용 종류별로 나눠 줘"}) CHECK(!chain::orders(Feature::Tidy, q));
        CHECK(chain::orders(Feature::TidyBack, "아까 정리한 거 되돌려 줘") && !chain::orders(Feature::TidyBack, "되돌려 줘") && !chain::orders(Feature::TidyBack, "정리한 글 되돌려 줘"));
    }
    {  // 기록은 쓴 그대로 읽고, 어긋난 기록은 읽지 않는다
        Log l; l.at = 77; l.folder = L"C:\\x"; l.dirs = {L"C:\\x\\문서"}; l.moves = {{L"C:\\x\\a.pdf", L"C:\\x\\문서\\a (2).pdf", 5, 123456789012ULL, 42, 99}};
        Log r; CHECK(readLog(writeLog(l), r) && r.at == 77 && r.dirs.size() == 1 && r.moves.size() == 1 && r.moves[0].to == L"C:\\x\\문서\\a (2).pdf" && r.moves[0].id == 123456789012ULL);
        CHECK(!readLog("suzune-tidy 1\nat\t1\nfolder\tC:\\x\nm\ta\tb\t1\n", r) && !readLog("other\n", r));
    }
    {  // 옮기기 한도는 늘릴 수만 있다(§3-6)
        frame::Job job; long long t = 0; job.nowMs = [&t] { return t; };
        job.run(); t = 30000; job.more(kMoveMs); t = 200000; CHECK(job.over().empty()); t = 340000; CHECK(has(job.over(), "5분이 지나서"));
    }

    wchar_t tmp[MAX_PATH], full[MAX_PATH]; GetTempPathW(MAX_PATH, tmp);
    const DWORD longLen = GetLongPathNameW(tmp, full, MAX_PATH);
    const std::wstring base = std::wstring(longLen > 0 && longLen < MAX_PATH ? full : tmp) + L"suzune-tidy-" + std::to_wstring(GetCurrentProcessId());
    wipe(base); CreateDirectoryW(base.c_str(), nullptr);
    int round = 0;
    auto fresh = [&](std::wstring& home, std::filesystem::path& journal) {
        const std::wstring d = base + L"\\r" + std::to_wstring(++round);
        CreateDirectoryW(d.c_str(), nullptr); home = d + L"\\home"; CreateDirectoryW(home.c_str(), nullptr);
        journal = std::filesystem::path(d) / L"data" / L"tidy-undo.dat";
    };
    std::wstring home; std::filesystem::path journal;

    {  // 점 없이 시켜도 `.` 명령과 같은 길이다: 옮기기 전에 묻고, 승인해야 옮기고, 말로 되돌린다
        fresh(home, journal); put(home + L"\\a.pdf", "A"); App app(home, journal);
        const ChatResult r = app.say("다운로드 폴더 정리해 줘", {"folder|다운로드\nby|type"});
        CHECK(!r.taskJson.empty() && exists(home + L"\\a.pdf"));
        app.approve(r); CHECK(!exists(home + L"\\a.pdf") && exists(home + L"\\문서\\a.pdf"));
        app.say("정리한 거 되돌려 줘"); CHECK(exists(home + L"\\a.pdf") && app.model.calls == 0);
        app.say("다운로드 폴더 정리하지 마"); app.say("다운로드 폴더 정리하고 오래된 건 지워 줘"); CHECK(exists(home + L"\\a.pdf"));
    }
    {  // 폴더 바로 안의 파일만 다루고, 건너뛸 것은 까닭별로 센다
        fresh(home, journal);
        put(home + L"\\a.pdf", "A"); put(home + L"\\b.jpg", "B"); put(home + L"\\c.lnk", "L"); put(home + L"\\d.crdownload", "D"); put(home + L"\\cloud.pdf", "C");
        put(home + L"\\h.txt", "H"); SetFileAttributesW((home + L"\\h.txt").c_str(), FILE_ATTRIBUTE_HIDDEN);
        CreateDirectoryW((home + L"\\sub").c_str(), nullptr); put(home + L"\\sub\\inner.pdf", "I");
        put(home + L"\\busy.pdf", "W");
        HANDLE lock = CreateFileW((home + L"\\busy.pdf").c_str(), GENERIC_WRITE, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);  // 쓰는 중(지우기·옮기기를 막고 연다)
        auto fx = desk(home);
        fx->attrsOf = [](const std::wstring& p, DWORD a) { return files::baseName(p) == L"cloud.pdf" ? a | 0x00400000 : a; };
        const Scan s = look(*fx, "다운로드", By::Type);
        CHECK(s.fail.empty() && s.files.size() == 2 && s.files[0].name == L"a.pdf" && s.files[0].group == L"문서" && s.files[1].group == L"사진");
        CHECK(s.skipped.at("하위 폴더") == 1 && s.skipped.at("바로 가기") == 1 && s.skipped.at("받는 중인 파일") == 1 && s.skipped.at("숨김 파일") == 1 && s.skipped.at("온라인 전용 파일") == 1 && s.skipped.at("쓰는 중인 파일") == 1);
        CHECK(counts(s) == "문서 1개, 사진 1개" && has(skippedText(s), "건너뛸 것 6개"));
        CloseHandle(lock);
        CHECK(!look(*fx, "없는 폴더", By::Type).fail.empty());
        setTime(home + L"\\a.pdf", 2025, 11); setTime(home + L"\\b.jpg", 2026, 2);
        const Scan m = look(*fx, "다운로드", By::Month);
        CHECK(m.files.size() == 3 && counts(m) == "2025-11 1개, 2026-02 1개, " + files::utf8(monthOf(m.files[2].written)) + " 1개");  // busy.pdf 는 이제 쓰는 중이 아니다
    }
    {  // 한 번에 300개까지. 나머지는 나눠서 한다
        fresh(home, journal);
        for (int i = 0; i < 305; ++i) put(home + L"\\n" + std::to_wstring(1000 + i) + L".txt", "x");
        const Scan s = look(*desk(home), "다운로드", By::Type);
        CHECK(s.files.size() == 300 && s.more == 5);
    }
    {  // A3-06: 300개를 옮기고 되돌린다. 이름이 겹치면 "이름 (2)"로, 끝나면 처음과 같다
        fresh(home, journal); fill300(home);
        const Tree before = tree(home);
        auto fx = desk(home);
        const Scan s = look(*fx, "다운로드", By::Type);
        CHECK(s.files.size() == 300);
        const Done d = run(*fx, journal, s, {}, 1000);
        CHECK(d.fail.empty() && d.moved == 300);
        const Tree mid = tree(home);
        CHECK(mid.files.size() == before.files.size() && hashes(mid) == hashes(before));  // 잃거나 덮어쓴 파일 0
        CHECK(get(home + L"\\사진\\f001.jpg") == "먼저 있던 사진" && get(home + L"\\사진\\f001 (2).jpg") == "먼저 있던 사진 2" && exists(home + L"\\사진\\f001 (3).jpg"));
        CHECK(get(home + L"\\문서\\f012.pdf") == "먼저 있던 문서" && exists(home + L"\\문서\\f012 (2).pdf"));
        CHECK(exists(home + L"\\설치 파일\\f005.exe") && exists(home + L"\\기타\\f006.xyz"));
        const Back b = undo(*fx, journal, 2000);
        CHECK(b.fail.empty() && b.restored == 300 && b.problems.empty());
        const Tree after = tree(home);
        CHECK(after.files == before.files && after.dirs == before.dirs);  // 처음과 같다(만든 빈 폴더도 없어지고, 먼저 있던 폴더는 남는다)
        CHECK(!exists(journal.wstring()) && undo(*fx, journal, 2000).none);  // 다 되돌리면 기록이 없어진다
    }
    for (const bool logged : {true, false}) {  // A3-06: 옮기는 도중 앱이 강제로 꺼진 뒤 다시 켜서 되돌린다
        fresh(home, journal); fill300(home);
        const Tree before = tree(home);
        const size_t killAt = logged ? 137 : 200;
        CHECK(spawn(home, journal.wstring(), killAt, logged) == 9);
        const Tree mid = tree(home);
        CHECK(mid.files.size() == before.files.size() && hashes(mid) == hashes(before));
        App app(home, journal); app.now = 1500;  // 다시 켠 앱
        const ChatResult r = app.say(".되돌려 줘");
        CHECK(app.model.calls == 0 && has(r.text, "파일 " + std::to_string(killAt) + "개를 원래 자리로 되돌렸어."));
        CHECK(logged == has(r.text, "1개는 이미 제자리에 있었어."));  // 기록만 쓰고 옮기기 전에 꺼진 파일
        const Tree after = tree(home);
        CHECK(after.files == before.files && after.dirs == before.dirs);
    }
    {  // 되돌릴 때: 원래 자리에 새 파일이 있거나, 옮긴 파일이 바뀌거나 없어졌으면 건드리지 않고 알린다
        fresh(home, journal);
        for (const wchar_t* n : {L"a.pdf", L"b.pdf", L"c.pdf", L"d.pdf"}) put(home + L"\\" + n, files::utf8(n));
        auto fx = desk(home);
        CHECK(run(*fx, journal, look(*fx, "다운로드", By::Type), {}, 1000).moved == 4);
        put(home + L"\\a.pdf", "새로 받은 a");               // 원래 자리에 새 파일
        put(home + L"\\문서\\b.pdf", "고친 b 의 내용은 더 길다");  // 옮긴 뒤 바뀜
        DeleteFileW((home + L"\\문서\\c.pdf").c_str());       // 옮긴 뒤 지워짐
        Back b = undo(*fx, journal, 2000);
        CHECK(b.restored == 1 && b.problems.size() == 3 && get(home + L"\\d.pdf") == "d.pdf");
        CHECK(get(home + L"\\a.pdf") == "새로 받은 a" && get(home + L"\\문서\\a.pdf") == "a.pdf" && get(home + L"\\문서\\b.pdf") == "고친 b 의 내용은 더 길다");
        CHECK(has(b.problems[0] + b.problems[1] + b.problems[2], "덮어쓰지 않았어") && has(b.problems[0] + b.problems[1] + b.problems[2], "바뀐 파일") && has(b.problems[0] + b.problems[1] + b.problems[2], "옮긴 자리에 없어서"));
        CHECK(exists(home + L"\\문서") && exists(journal.wstring()));  // 남은 파일이 있는 폴더와, 다시 되돌릴 기록은 남는다
        DeleteFileW((home + L"\\a.pdf").c_str());
        b = undo(*fx, journal, 2000);  // 자리를 비우면 다시 되돌릴 수 있다
        CHECK(b.restored == 1 && b.already == 1 && get(home + L"\\a.pdf") == "a.pdf");
        CHECK(undo(*fx, journal, 1000 + kKeepSec + 1).fail == "정리한 지 7일이 지나서 되돌리지 않아.");
    }
    {  // 옮길 하위 폴더 이름이 파일·연결 지점이면 실행 전 검사에서 알고, 그 폴더로 옮기지 않는다
        fresh(home, journal);
        const std::wstring out = base + L"\\outside" + std::to_wstring(round); CreateDirectoryW(out.c_str(), nullptr);
        put(home + L"\\a.jpg", "A"); put(home + L"\\b.pdf", "B"); put(home + L"\\영상", "영상이라는 이름의 파일"); put(home + L"\\c.mp4", "C");
        _wsystem((L"cmd /c mklink /J \"" + home + L"\\사진\" \"" + out + L"\" >nul 2>nul").c_str());
        CHECK(exists(home + L"\\사진"));
        auto fx = desk(home);
        const Scan s = look(*fx, "다운로드", By::Type);
        CHECK(s.files.size() == 4);  // a.jpg, b.pdf, c.mp4, 영상(기타)
        const std::vector<std::string> why = check(s);
        CHECK(!why[0].empty() && why[1].empty() && !why[2].empty());
        const Done d = run(*fx, journal, s, {}, 1000);
        CHECK(d.moved == 0 && !d.fail.empty() && d.failName == "a.jpg" && !exists(out + L"\\a.jpg") && exists(home + L"\\a.jpg"));  // 실패하면 멈춘다
    }
    {  // 명령으로: 계획 보이기 → 빼기 → 승인 → 옮김 → 되돌리기. 모델에는 부탁 글만 간다
        fresh(home, journal);
        for (const wchar_t* n : {L"견적서-초안.pdf", L"여행-사진.jpg", L"설치기.exe", L"메모.txt"}) put(home + L"\\" + n, files::utf8(n));
        App app(home, journal);
        ChatResult r = app.say(".다운로드 폴더 정리해 줘", {"folder|다운로드\nby|type"});
        CHECK(app.model.calls == 1 && app.model.asked == "다운로드 폴더 정리해 줘" && !has(app.model.note + app.model.asked, "견적서") && !has(app.model.note, "여행"));
        CHECK(has(r.text, "파일 4개를 종류별로 나눌게: 문서 2개, 사진 1개, 설치 파일 1개.") && !has(r.text, "견적서") && !has(r.text, "여행"));  // 말에는 파일 이름이 없다
        CHECK(has(r.notice, "▼ 파일별로 보기 (파일 4개)") && has(r.notice, "2. 메모.txt → 문서") && !r.taskJson.empty());
        CHECK(exists(home + L"\\메모.txt") && !exists(home + L"\\문서"));  // 승인 전에는 아무것도 옮기지 않는다
        r = app.say(".정리 2 빼고");
        CHECK(app.model.calls == 0 && has(r.text, "파일 3개를") && has(r.text, "뺀 1개는 그대로 둬.") && has(r.notice, "2. 메모.txt → (뺌)"));
        r = app.approve(r);
        CHECK(has(r.text, "파일 3개를 다 옮겼어.") && exists(home + L"\\메모.txt") && exists(home + L"\\문서\\견적서-초안.pdf") && exists(home + L"\\설치 파일\\설치기.exe"));
        r = app.say(".되돌려 줘");
        CHECK(app.model.calls == 0 && has(r.text, "파일 3개를 원래 자리로 되돌렸어.") && exists(home + L"\\여행-사진.jpg") && !exists(home + L"\\사진"));
        r = app.say(".되돌려 줘"); CHECK(has(r.text, "되돌릴 정리가 없어."));
        r = app.say(".다운로드 폴더 정리하고 오래된 건 지워 줘"); CHECK(app.model.calls == 0 && has(r.text, "파일은 지우지 않아"));
        r = app.say(".다운로드 폴더 정리해 줘", {"folder|문서\nby|type"}); CHECK(has(r.text, "부탁에 없는 폴더"));  // 모델이 지어낸 폴더는 쓰지 않는다
        r = app.say(".다운로드 폴더 정리해 줘", {"folder|다운로드\nby|type"}); r = app.cancel(r);
        CHECK(has(r.text, "아무것도 옮기지 않았어") && exists(home + L"\\메모.txt"));
        r = app.say(".다운로드 폴더 정리해 줘", {"bad", "folder|다운로드\nby|type"}); CHECK(app.model.calls == 2 && !r.taskJson.empty());  // 형식 오류면 한 번 더
        put(home + L"\\메모.txt", "그사이 고친 메모");  // 승인 전에 바뀐 파일: 실행 전 검사에서 알리고 빼고 할지 묻는다
        r = app.approve(r);
        CHECK(has(r.text, "4개 중 1개는 지금 옮길 수 없어. 빼고 할까?") && exists(home + L"\\견적서-초안.pdf") && !r.taskJson.empty());
        r = app.approve(r);
        CHECK(has(r.text, "파일 3개를 다 옮겼어.") && get(home + L"\\메모.txt") == "그사이 고친 메모");
        r = app.say(".되돌려 줘"); CHECK(has(r.text, "3개를 원래 자리로"));
    }
    {  // 멈춤 단추: 옮기는 중에 멈추면 거기서 멈추고, 옮긴 것은 되돌릴 수 있다
        fresh(home, journal);
        for (int i = 0; i < 10; ++i) put(home + L"\\s" + std::to_wstring(i) + L".pdf", "x" + std::to_string(i));
        App app(home, journal);
        ChatResult r = app.say(".다운로드 폴더 정리해 줘", {"folder|다운로드\nby|type"});
        auto fx = app.ctx.tidyPc->files;
        int moves = 0;
        fx->attrsOf = [&](const std::wstring& p, DWORD a) { if (files::sameW(files::parentOf(p), home) && files::extOf(p) == L"pdf" && ++moves == 4) app.ctx.work()->stop(); return a; };  // 네 번째 파일을 옮기는 중에 멈춤 단추
        { const Working w(app.ctx.work()); r = app.approve(r); }
        CHECK(has(r.text, "10개 중 4개 옮겼어. 네가 멈추라고 해서 여기서 멈췄어.") && has(r.text, "남은 6개는 그대로 뒀어."));
        fx->attrsOf = [](const std::wstring&, DWORD a) { return a; };
        r = app.say(".되돌려 줘"); CHECK(has(r.text, "파일 4개를 원래 자리로 되돌렸어."));
    }
    wipe(base);
    if (failures) { std::printf("%d failure(s)\n", failures); return 1; }
    for (const char* s : {"세 시에 다운로드 폴더 정리하라고 알려 줘", "내일 아침 아홉 시에 바탕화면 정리해야 한다고 알려 줘", "바탕화면 정리 잘하는 방법 알려 줘", "세 시에 바탕화면 정리하라고 해 줘", "바탕화면 정리에 좋은 책 추천해 줘"}) CHECK(tidy::route(s) == tidy::Route::None);  // 알림과 물음(#175 R1-1)
    for (const char* s : {"다운로드 폴더 정리해 줘", "바탕화면 종류별로 정리하고 알려 줘", "다운로드 폴더 정리해 줘 다 되면 말해 줘", "사진 폴더 달별로 정리", "바탕화면 정리 좀 하고 알려 줘", "바탕화면 정리 계획 말해 줘", "다운로드 폴더 정리 다 했다고 말해 줘", "다운로드 폴더 정리 시작해 주고 끝나면 알려 줘", "바탕화면 정리 결과 알려 줘"}) CHECK(tidy::route(s) == tidy::Route::Make);
    if (failures) { std::printf("%d failure(s)\n", failures); return 1; }
    std::printf("tidy_tests ok\n");
    return 0;
}
