// 앱 실행·창 전면화(Issue #121 ②)의 이름 맞추기와 관리자 권한 판정. 앱을 실행하거나 창을 바꾸지 않는다.
#include <cstdio>
#include <string>
#include <vector>
#include "../src/pcwin.hpp"
#include "../src/say.hpp"

static int failures = 0;
#define CHECK(c) do { if (!(c)) { std::printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); ++failures; } } while (0)

int main() {
    using namespace pcwin;
    {   // 가려짐: 위의 창들이 다 덮어야 가려진 것이다. 조금이라도 남으면 아니다
        const RECT me{0, 0, 100, 100};
        CHECK(uncovered(me, {}) && !uncovered(me, {{0, 0, 100, 100}}) && !uncovered(me, {{-8, -8, 200, 200}}));
        CHECK(uncovered(me, {{0, 0, 100, 99}}) && uncovered(me, {{1, 0, 100, 100}}) && uncovered(me, {{200, 0, 300, 100}}));
        CHECK(!uncovered(me, {{0, 0, 50, 100}, {50, 0, 100, 100}}) && uncovered(me, {{0, 0, 50, 100}, {51, 0, 100, 100}}));
    }
    // 줄임말 표: 한국어 이름·줄임말이 영어 표시 이름으로도 이어진다
    const auto k = keysFor("크롬 창");
    CHECK(k.size() > 1 && k[0] == "크롬" && std::find(k.begin(), k.end(), std::string("googlechrome")) != k.end());
    CHECK(keysFor("Note Pad")[0] == "notepad" && keysFor("  ").empty());

    // 한국어 Windows 와 영어 Windows 의 시작 메뉴(PC-06: 다른 언어의 PC 에서도 찾는다)
    const std::vector<App> ko = {{"메모장", L"Microsoft.WindowsNotepad_8wekyb3d8bbwe!App", L"", true}, {"Google Chrome", L"Chrome", L"C:\\P\\chrome.exe", false},
                                 {"계산기", L"Microsoft.WindowsCalculator_8wekyb3d8bbwe!App", L"", true}, {"Chrome 원격 데스크톱", L"x", L"C:\\P\\remote.exe", false},
                                 {"Visual Studio Code", L"vsc", L"C:\\U\\Code.exe", false}, {"Google Chrome", L"Chrome2", L"C:\\P\\chrome.exe", false}};
    const std::vector<App> en = {{"Notepad", L"{1AC14E77-02E7-4E5D-B744-2EB1AE5198B7}\\notepad.exe", L"C:\\Windows\\System32\\notepad.exe", false}, {"Microsoft Edge", L"MSEdge", L"C:\\E\\msedge.exe", false},
                                 {"Calculator", L"Microsoft.WindowsCalculator_8wekyb3d8bbwe!App", L"", true}};
    auto names = [](const std::vector<App>& v) { std::string s; for (const auto& a : v) s += a.name + "|"; return s; };
    CHECK(names(matchApps("메모장", ko)) == "메모장|");
    {   // 자주 쓰는 사이트(#131 결정 7726925383 §3-3): 같은 이름의 앱이 없고 표의 이름과 정확히 같을 때만
        const auto never = [](const std::wstring&) { return false; };
        auto first = [&](const char* w, const std::vector<App>& apps) { const pc::Found f = launchTargets(w, apps, never); return f.items.empty() ? std::string(pc::failureName(f.fail)) : f.items[0].label + "=" + f.items[0].path; };
        CHECK(first("유튜브", ko) == "유튜브=site:https://www.youtube.com/" && first("YouTube", ko) == "유튜브=site:https://www.youtube.com/" && first("유튜브 뮤직", ko) == "유튜브 뮤직=site:https://music.youtube.com/");
        CHECK(first("유튜브 노래", ko) == "대상 없음" && first("https://www.youtube.com", ko) == "대상 없음");
        std::vector<App> withApp = ko; App own; own.name = "유튜브"; own.exe = L"C:\\yt\\yt.exe"; withApp.push_back(own);
        CHECK(first("유튜브", withApp) == "유튜브=C:\\yt\\yt.exe");
        CHECK(launchTargets("유튜브", withApp, [](const std::wstring&) { return true; }).fail == pc::Failure::NoPermission);  // 같은 이름의 앱을 못 열면 사이트로 바꾸지 않는다
        CHECK(kSites().size() <= 10);
    }
    {   // 말한 이름 > 원래 이름(#155 §5). 앱 이름은 지어낸 것이다. "연 것"은 바로, "묻기"는 승인 칸
        const auto app = [](const char* n) { App a; a.name = n; a.exe = wide(std::string("C:\\") + n + ".exe"); return a; };
        const auto go = [&](const char* w, std::vector<App> menu, const wchar_t* admin = L"-") {
            const pc::Found f = launchTargets(w, menu, [&](const std::wstring& e) { return e.find(admin) != std::wstring::npos; });
            if (f.fail != pc::Failure::None) return std::string(pc::failureName(f.fail));
            pc::Task t; t.origin = pc::Origin::User; t.action = pc::Action::Launch; t.choices = f.items; std::string s = pc::needsApproval(t) ? "묻기" : "바로";
            for (const auto& x : f.items) s += "|" + x.label;
            return s;
        };
        CHECK(go("가나 매니저 > Gana Manager", {app("Gana Manager"), app("Other")}) == "바로|Gana Manager" && go("가나 매니저 > gana  manager", {app("Gana Manager")}) == "바로|Gana Manager");
        CHECK(go("가나 매니저", {app("Gana Manager")}) == "대상 없음" && go("가나 매니저 > Gana Manager", {app("Other")}) == "대상 없음" && go("가나 매니저 >", {app("Gana Manager")}) == "대상 없음");
        CHECK(go("가나 매니저 > Gana Manager", {app("가나 매니저"), app("Gana Manager")}) == "바로|가나 매니저");                       // 말한 이름이 먼저다
        CHECK(go("가나 매니저 > Gana Manager", {app("Gana Manager Pro")}) == "묻기|Gana Manager Pro");                                 // 일부만 같다
        CHECK(go("가나 매니저 > Dara Gana Manager", {app("Gana Manager")}) == "묻기|Gana Manager");
        CHECK(go("가나 매니저 > Gana Manager", {app("Gana Manager Pro"), app("Gana Manager Lite")}) == "묻기|Gana Manager Pro|Gana Manager Lite");
        CHECK(go("가나 매니저 > Gana Manager", {app("Gana Manager"), app("Gana Manager Uninstall")}) == "바로|Gana Manager");
        for (const char* bad : {"Gana Manager 제거", "Gana 삭제", "Gana 초기화", "Uninstall Gana", "Gana Reset"}) CHECK(go((std::string("가나 > ") + bad).c_str(), {app(bad)}) == std::string("묻기|") + bad);
        CHECK(go("가나 > Gana", {app("가나 뷰어"), app("Gana")}) == "묻기|Gana|가나 뷰어" && go("가나 > Gana", {app("가나 뷰어")}) == "바로|가나 뷰어");  // 말한 이름은 일부만, 원래 이름은 꼭 같은 다른 앱: 어느 것인지 모른다
        CHECK(go("가나 > Gana", {app("Gana")}, L"Gana") == "권한 부족" && go("크롬 > Google Chrome", ko) == "바로|Google Chrome");
        CHECK(go("유튜브 > YouTube", {app("Gana")}) == "바로|유튜브");
        pc::Task t; t.action = pc::Action::Launch; t.status = pc::Status::Succeeded; t.target.label = "Gana Manager"; t.words = "가나 매니저 > Gana Manager"; t.input = "가나 매니저 켜 줘";
        CHECK(say::result(t) == "Gana Manager을 열었어." && pc::shownWords(t.action, t.words) == "가나 매니저");                       // 켠 앱의 이름을 말한다
    }
    {
        for (const Site& s : kSites()) { CHECK(std::string(s.url).rfind("https://", 0) == 0); for (const char* x : s.words) CHECK(pc::squash(x) == x && siteFor(x) == &s); }
        // 승인 판정은 앱 실행과 같다: 부탁한 이름이면 바로, 모델이 먼저 고르면 묻는다
        CHECK(pc::originOf(pc::Action::Launch, "유튜브", "유튜브 열어 줘") == pc::Origin::User && pc::originOf(pc::Action::Launch, "유튜브", "심심해") == pc::Origin::Model);
    }
    {   // 표의 이름(R3-1): 같은 줄의 이름과 정확히 같은 앱만 앱으로 연다. 일부만 같은 앱은 그 사이트가 아니다. 실제로 연 것과 답이 같은가
        struct Menu : pc::Executor {  // 시작 메뉴는 정한 앱들, 연 경로만 적는다
            std::vector<App> apps; std::string opened;
            bool supports(pc::Action a) const override { return a == pc::Action::Launch; }
            pc::Found find(pc::Action, const std::string& w) override { return launchTargets(w, apps, [](const std::wstring& exe) { return exe == L"admin"; }); }
            pc::Done run(pc::Action, const pc::Target& t) override { opened = t.path; return {pc::Failure::None, "열었어."}; }
        };
        auto open = [](const std::string& w, const std::vector<std::pair<const char*, const wchar_t*>>& menu) {  // "연 경로 / 답"
            auto m = std::make_shared<Menu>();
            for (const auto& x : menu) { App a; a.name = x.first; a.exe = x.second; m->apps.push_back(a); }
            pc::TaskBook book; book.use(m);
            const pc::Task t = book.propose("launch", w, w + " 열어 줘", false);
            return m->opened + " / " + say::result(t);
        };
        struct Row { const char *called, *said, *other, *part, *url; };  // other: 표의 같은 줄에 있는 다른 이름의 앱, part: 일부만 같은 앱
        for (const Row& r : {Row{"유튜브", "유튜브를 열었어.", "YouTube", "유튜브 뮤직", "https://www.youtube.com/"}, Row{"유튜브 뮤직", "유튜브 뮤직을 열었어.", "YouTube Music", "유튜브 뮤직 데스크톱", "https://music.youtube.com/"},
                             Row{"네이버", "네이버를 열었어.", "NAVER", "네이버 웨일", "https://www.naver.com/"}, Row{"구글", "구글을 열었어.", "Google", "구글 크롬", "https://www.google.com/"},
                             Row{"지메일", "지메일을 열었어.", "Gmail", "지메일 알리미", "https://mail.google.com/"}, Row{"넷플릭스", "넷플릭스를 열었어.", "Netflix", "넷플릭스 파티", "https://www.netflix.com/"},
                             Row{"인스타", "인스타를 열었어.", "Instagram", "인스타그램 라이트", "https://www.instagram.com/"}, Row{"깃허브", "깃허브를 열었어.", "GitHub", "깃허브 데스크톱", "https://github.com/"},
                             Row{"치지직", "치지직을 열었어.", "CHZZK", "치지직 스튜디오", "https://chzzk.naver.com/"}, Row{"나무위키", "나무위키를 열었어.", "NamuWiki", "나무위키 뷰어", "https://namu.wiki/"}}) {
            const std::string said = std::string(" / ") + r.said, site = std::string("site:") + r.url + said;
            CHECK(open(r.called, {}) == site);
            CHECK(open(r.called, {{r.part, L"part"}}) == site);
            CHECK(open(r.called, {{r.part, L"part"}, {r.called, L"own"}}) == "own" + said);
            CHECK(open(r.called, {{r.part, L"part"}, {r.other, L"other"}}) == "other" + said);
            CHECK(open(r.called, {{r.part, L"part"}, {r.other, L"admin"}}).rfind(" / ", 0) == 0);  // 같은 이름의 앱을 못 열면 사이트로 바꾸지 않는다
        }
        CHECK(open("google", {{"Google Chrome", L"chrome"}}) == "site:https://www.google.com/ / google를 열었어.");
        CHECK(open("유튜브", {{"YouTube Music", L"music"}}) == "site:https://www.youtube.com/ / 유튜브를 열었어." && open("유튜브 뮤직", {{"유튜브", L"yt"}}) == "site:https://music.youtube.com/ / 유튜브 뮤직을 열었어.");
        // 표 밖의 이름은 전처럼 일부만 같아도 찾는다
        CHECK(open("크롬", {{"Google Chrome", L"chrome"}}) == "chrome / 크롬을 열었어." && open("메모장", {{"Notepad", L"note"}}) == "note / 메모장을 열었어." && open("웨일", {{"네이버 웨일", L"whale"}}) == "whale / 웨일을 열었어.");
        CHECK(open("데스크톱", {{"깃허브 데스크톱", L"part"}}) == "part / 데스크톱을 열었어.");
    }
    CHECK(names(matchApps("메모장", en)) == "Notepad|");
    CHECK(names(matchApps("notepad", en)) == "Notepad|");
    CHECK(names(matchApps("계산기", en)) == "Calculator|");
    CHECK(names(matchApps("엣지", en)) == "Microsoft Edge|");
    CHECK(names(matchApps("크롬", ko)) == "Google Chrome|");                 // 같은 실행 파일의 바로 가기 둘은 하나로, 이름이 같은 쪽만
    CHECK(names(matchApps("chrome", ko)) == "Google Chrome|");
    CHECK(names(matchApps("vscode", ko)) == "Visual Studio Code|");
    CHECK(matchApps("원격", ko).size() == 1 && matchApps("없는앱", ko).empty());
    CHECK(matchApps("크롬 원격", ko).empty());                                // 모르는 조합은 찾지 않는다(대상 없음)
    CHECK(appPath(ko[0]) == "package:Microsoft.WindowsNotepad_8wekyb3d8bbwe!App" && appPath(ko[1]) == "C:\\P\\chrome.exe");

    // 열린 창: 제목이나 실행 파일 이름으로
    const std::vector<Win> wins = {{1, 10, "제목 없음 - 메모장", "notepad"}, {2, 20, "새 탭 - Google Chrome", "chrome"}, {3, 30, "README.md - Visual Studio Code", "code"},
                                   {4, 40, "Untitled - Notepad", "notepad"}, {5, 50, "작업 관리자", "taskmgr", true}};
    auto titles = [](const std::vector<Win>& v) { std::string s; for (const auto& w : v) s += std::to_string(w.handle); return s; };
    CHECK(titles(matchWindows("메모장", wins)) == "14");
    CHECK(titles(matchWindows("크롬", wins)) == "2");
    CHECK(titles(matchWindows("vscode", wins)) == "3");
    CHECK(titles(matchWindows("작업관리자", wins)) == "5" && matchWindows("작업관리자", wins)[0].elevated);
    CHECK(matchWindows("없는창", wins).empty());
    const pc::Target t = windowTarget(wins[1]);
    CHECK(t.pid == 20 && t.window == 2 && t.title == "새 탭 - Google Chrome" && t.label == "새 탭 - Google Chrome (크롬)");
    // U-4: 승인 칸에는 사용자가 아는 이름. 시작 메뉴 이름이 먼저, 없으면 이름 표, 둘 다 없으면 실행 파일 이름
    const std::vector<App> menu = {{"Chrome 앱 모음 (긴 이름)", L"", L"C:\\P\\chrome.exe", false}, {"Google Chrome", L"", L"C:\\P\\chrome.exe", false}, {"계산기", L"Calc_x!App", L"", true}, {"도구 (x64)", L"", L"C:\\P\\tool.exe", false}};
    auto called = [&](const Win& w, const wchar_t* path, const wchar_t* family) { return appName({w, path, family}, menu); };
    CHECK(called(wins[1], L"c:\\p\\CHROME.exe", L"") == "Google Chrome" && called({6, 60, "계산기", "applicationframehost"}, L"C:\\W\\ApplicationFrameHost.exe", L"") == "계산기");
    CHECK(called(wins[0], L"C:\\W\\notepad.exe", L"") == "메모장" && called({7, 70, "x", "unknownapp"}, L"C:\\u.exe", L"") == "unknownapp" && called({8, 80, "x", "tool"}, L"C:\\P\\tool.exe", L"") == "도구");
    CHECK(clip(std::string(100, 'a') + "가나다", 101).size() == 100 + std::string("…").size());  // 글자 중간에서 자르지 않는다

    // 관리자 권한 판정: Windows 기본 실행 파일의 매니페스트로 본다(작업 관리자는 autoElevate, 레지스트리 편집기는 highestAvailable, 메모장은 asInvoker)
    wchar_t sys[MAX_PATH]; GetSystemDirectoryW(sys, MAX_PATH);
    const std::wstring dir(sys);
    CHECK(needsAdmin(dir + L"\\Taskmgr.exe") && needsAdmin(dir + L"\\..\\regedit.exe"));
    CHECK(!needsAdmin(dir + L"\\notepad.exe") && !needsAdmin(dir + L"\\없는파일.exe"));

    // 실행기가 지원하는 동작은 앱 실행·창 전면화·창 읽기다(웹 검색은 ④)
    WinExecutor e;
    CHECK(e.supports(pc::Action::Launch) && e.supports(pc::Action::Focus) && e.supports(pc::Action::Read) && !e.supports(pc::Action::Search));
    CHECK(e.run(pc::Action::Search, {}).fail == pc::Failure::Unsupported);
    CHECK(e.run(pc::Action::Read, {"x (y)", "", "x", 1, 0}).fail == pc::Failure::NoTarget);  // 없는 창은 읽지 않는다
    // 창 최소화·최대화·원래 크기·닫기(#131 ②): 없는 창은 대상 없음이다(실제 창으로 하는 성공·확인 대기는 pcwin_live_tests, CI)
    for (pc::Action a : {pc::Action::WindowMin, pc::Action::WindowMax, pc::Action::WindowRestore, pc::Action::WindowClose}) {
        CHECK(e.supports(a));
        CHECK(e.run(a, {"x (y)", "", "x", 1, 0}).fail == pc::Failure::NoTarget);
    }
    const std::string prompt = pc::instruction(e);
    CHECK(prompt.find("launch") != std::string::npos && prompt.find("focus") != std::string::npos && prompt.find("read(") != std::string::npos && prompt.find("search(") == std::string::npos);
    CHECK(prompt.find("window.close(") != std::string::npos && prompt.find("volume.set(") == std::string::npos);  // 소리 등은 sysctl.hpp 실행기가 더한다

    // 창 읽기의 글 모으기: 빈 조각·바로 앞과 같은 조각은 버리고, 상한에서 한글 중간을 자르지 않는다
    {
        std::string out;
        CHECK(appendText(out, "  제목 ") && appendText(out, "제목") && appendText(out, "") && appendText(out, "본문"));
        CHECK(out == "제목\n본문");
        std::string full;
        CHECK(!appendText(full, "가나다라", 7) && full == "가나");  // 3바이트 문자 둘 = 6바이트
        CHECK(screenMaterial("notepad", "메모.txt - 메모장", "본문") == "앱: notepad\n창 제목: 메모.txt - 메모장\n---\n본문");
    }

    {   // 켠 앱의 창 알아보기(Issue #142 순서 2 R1-2). 시작기가 다른 실행 파일을 띄우는 앱도 알아보되, 켜기 전부터 있던 다른 앱 창은 잡지 않는다
        const pc::Target stub{"Chat", "C:\\U\\Chat\\Chat.exe", "", 0, 0};
        auto win = [](unsigned long pid, const wchar_t* path) { WinInfo i; i.w.pid = pid; i.path = path; i.w.exe = "x"; return i; };
        const WinInfo child = win(30, L"C:\\U\\Chat\\app-2\\Chat.exe"), same = win(31, L"C:\\U\\Chat\\Chat.exe"), other = win(40, L"C:\\P\\other.exe");
        // 부모 표: 30 은 켠 시작기 10 의 자식(시작기는 이미 끝남), 32 는 30 의 자식, 40 은 사용자가 그사이 연 다른 앱(부모 5)
        const std::map<unsigned long, unsigned long> parent{{30, 10}, {32, 30}, {40, 5}, {50, 10}};
        auto born = [](unsigned long p) { return p != 50; };  // 50 은 켜기 전부터 있던 프로세스(번호가 다시 쓰인 경우)
        CHECK(descends(30, 10, parent, born) && descends(32, 10, parent, born) && descends(10, 10, parent, born));
        CHECK(!descends(40, 10, parent, born) && !descends(50, 10, parent, born) && !descends(99, 10, parent, born));
        // 새 창: 같은 실행 파일, 켠 프로세스의 자손, 같은 앱 ID 면 그 앱 창이다
        CHECK(launchedWindow(same, stub, L"", true, false) && launchedWindow(child, stub, L"", true, true));
        CHECK(launchedWindow(other, stub, L"Chat.Id", true, false, L"chat.id"));
        // 새 창이어도 자손이 아니고 앱 ID 도 다르면 다른 앱이다
        CHECK(!launchedWindow(other, stub, L"Chat.Id", true, false, L"Other.Id") && !launchedWindow(child, stub, L"", true, false));
        // 켜기 전부터 있던 창(앞에 온 창)은 자손이라는 이유로는 잡지 않는다. 같은 앱(실행 파일·앱 ID)일 때만이다
        CHECK(!launchedWindow(child, stub, L"", false, true) && launchedWindow(same, stub, L"", false, false) && launchedWindow(other, stub, L"Chat.Id", false, false, L"Chat.Id"));
        CHECK(!launchedWindow(other, stub, L"", false, false, L""));  // 앱 ID 가 둘 다 비면 같은 앱이 아니다
        // 바로가기 인자가 다른 시작 메뉴 항목(같은 실행 파일의 웹 앱들)은 서로 다른 앱이다. 같은 실행 파일·같은 인자만 하나로 친다
        const std::vector<App> web = {{"Mail Web", L"Chrome._crx_a", L"C:\\P\\chrome_proxy.exe", false, L"--app-id=a"}, {"Mail Web Beta", L"Chrome._crx_b", L"C:\\P\\chrome_proxy.exe", false, L"--app-id=b"},
                                      {"Mail Web", L"Chrome._crx_a2", L"C:\\P\\chrome_proxy.exe", false, L"--app-id=a"}};
        CHECK(names(matchApps("Mail Web", web)) == "Mail Web|" && names(matchKeys({"mail"}, web, false)) == "Mail Web|Mail Web Beta|");
    }
    if (failures) { std::printf("pcwin_tests: %d failures\n", failures); return 1; }
    std::printf("pcwin_tests ok\n");
    return 0;
}
