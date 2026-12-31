// 앱 실행·창 전면화(Issue #121 ②)의 이름 맞추기와 관리자 권한 판정. 앱을 실행하거나 창을 바꾸지 않는다.
#include <algorithm>
#include <cstdio>
#include <string>
#include <vector>
#include "../src/pcwin.hpp"
#include "../src/say.hpp"
#include "../src/watch.hpp"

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
    {   // 알림 온 앱을 켤 항목(#159, R1-4): 그 앱 하나로 정해질 때만. 다른 항목을 켜지 않는다
        const auto item = [](const char* name, const wchar_t* exe, const wchar_t* args = L"") { App a; a.name = name; a.exe = exe; a.args = args; return a; };
        const auto pick = [](const std::vector<App>& apps, const char* messenger = "") { const auto t = alertApp(apps, "c:\\g\\gana.exe", messenger, [](const std::wstring&) { return false; }); return t ? t->label + "=" + t->path : std::string("-"); };
        const wchar_t* exe = L"C:\\G\\Gana.exe"; const std::string gana = "가나=C:\\G\\Gana.exe";
        const App plain = item("가나", exe), safe = item("가나 안전 모드", exe, L"--safe"), tools = item("추가 도구 설치", exe, L"install.js"), undo = item("가나 제거", exe), reset = item("가나 초기화", exe, L"/reset");
        CHECK(pick({plain}) == gana && pick({safe, tools, plain, reset}) == gana && pick({undo, plain}) == gana && pick({plain, plain}) == gana);  // 순서와 상관없이 인자 없는 항목 하나
        CHECK(pick({safe}) == "-" && pick({safe, tools}) == "-" && pick({undo}) == "-" && pick({}) == "-" && pick({plain, item("가나 2", exe)}) == "-");
        CHECK(pick({item("가나", exe, L"--safe"), plain}) == "-");  // 켜기는 이름과 파일이 같은 첫 항목의 인자를 쓴다
        App store = plain; store.packaged = true; store.id = L"G!App"; CHECK(pick({store}) == "-");
        // 표의 메신저는 켜는 파일이 달라도(시작기) 그 이름의 항목 하나면 켠다. 이름이 일부만 같거나 사이트면 켜지 않는다
        const App starter = item("디스코드", L"C:\\d\\Update.exe", L"--start"); CHECK(pick({starter}, "디스코드") == "디스코드=C:\\d\\Update.exe" && pick({starter}) == "-");
        CHECK(pick({item("온라인 게임", L"C:\\o\\o.exe")}, "라인") == "-" && pick({item("디스코드 제거", L"C:\\d\\u.exe")}, "디스코드") == "-" && pick({}, "디스코드") == "-" && pick({safe, starter}, "디스코드") == "-");
    }
    {   // 한 이름에 실행 파일이 여럿인 메신저(R2-2): 깜빡인 그 판을 여는 것이 분명할 때만 켠다. 순서와 상관없다
        const auto item = [](const char* name, const wchar_t* exe, const wchar_t* args = L"") { App a; a.name = name; a.exe = exe; a.args = args; return a; };
        const auto store = [](const char* name, const wchar_t* id) { App a; a.name = name; a.id = id; a.packaged = true; return a; };
        const auto pick = [](std::vector<App> apps, const char* path) {
            const auto one = [&] { const watching::App a = watching::appOf(path, "x"); const auto t = alertApp(apps, a.key, a.name, [](const std::wstring&) { return false; }, watching::callsOf(a), watching::editionsOf(a)); return t ? t->label : std::string("-"); };
            const std::string first = one(); std::reverse(apps.begin(), apps.end()); CHECK(one() == first); return first;
        };
        const char *dc = "C:\\U\\Discord\\app-1\\Discord.exe", *ptb = "C:\\U\\DiscordPTB\\app-1\\DiscordPTB.exe", *canary = "C:\\U\\DiscordCanary\\app-1\\DiscordCanary.exe";
        const App d = item("Discord", L"C:\\U\\Discord\\Update.exe", L"--processStart Discord.exe"), p = item("Discord PTB", L"C:\\U\\DiscordPTB\\Update.exe", L"--processStart DiscordPTB.exe"), plain = item("Discord", L"C:\\U\\Discord\\Update.exe");
        CHECK(pick({d}, dc) == "Discord" && pick({d, p}, dc) == "Discord" && pick({plain, p}, dc) == "Discord" && pick({p}, dc) == "-");
        for (const char* other : {ptb, canary}) CHECK(pick({d}, other) == "-" && pick({d, p}, other) == "-" && pick({plain}, other) == "-" && pick({plain, p}, other) == "-");
        CHECK(pick({d, item("Discord", L"C:\\U\\Discord\\Update.exe", L"--processStart DiscordPTB.exe")}, dc) == "-");  // 이름이 같은 항목 가운데 어느 것이 켜질지 모른다
        const char *old = "C:\\U\\Teams\\current\\Teams.exe", *now = "C:\\Program Files\\WindowsApps\\MSTeams_24.1.2.3_x64__8wekyb3d8bbwe\\ms-teams.exe";
        const App classic = item("Microsoft Teams", L"C:\\U\\Teams\\Update.exe", L"--processStart \"Teams.exe\" --process-start-args \"x\""), fresh = store("Microsoft Teams", L"MSTeams_8wekyb3d8bbwe!MSTeams");
        CHECK(pick({classic}, old) == "Microsoft Teams" && pick({fresh}, now) == "Microsoft Teams" && pick({fresh}, old) == "-" && pick({classic}, now) == "-" && pick({classic, fresh}, old) == "-" && pick({classic, fresh}, now) == "-");
        CHECK(pick({item("Microsoft Teams", L"C:\\U\\Teams\\Update.exe")}, old) == "-");
        // 영어 이름으로 된 항목도 찾는다. 이름이 일부만 같은 앱은 아니다
        const char* line = "C:\\U\\LINE\\bin\\current\\LINE.exe"; const App l = item("LINE", L"C:\\U\\LINE\\bin\\LineLauncher.exe");
        CHECK(pick({l, item("온라인 게임", L"C:\\o\\o.exe"), item("Online Game", L"C:\\o\\n.exe")}, line) == "LINE" && pick({item("온라인 게임", L"C:\\o\\o.exe"), item("Online Game", L"C:\\o\\n.exe")}, line) == "-");
        CHECK(pick({l, item("라인", L"C:\\x\\x.exe")}, line) == "-" && pick({item("Slack", L"C:\\s\\slack.exe")}, "C:\\s\\app-4\\slack.exe") == "Slack");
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
    {   // 앱 완전히 끄기(#175): 이름이 맞는 켜진 앱만. 창 제목에 그 말이 든 다른 앱은 건드리지 않는다. 이름은 지어낸 것이다
        const auto app = [](const char* n, const wchar_t* exe, const wchar_t* args = L"") { App a; a.name = n; a.exe = exe; a.args = args; return a; };
        const auto win = [](unsigned long long h, unsigned long pid, const char* title, const wchar_t* path, const wchar_t* family = L"") { WinInfo i; i.w.handle = h; i.w.pid = pid; i.w.title = title; i.path = path; i.family = family; i.w.exe = stemOf(path); return i; };
        App store; store.name = "가나 셈틀"; store.id = L"Gana.Calc_1!App"; store.packaged = true;
        const std::vector<App> menu = {app("Gana Paint", L"C:\\g\\gpaint.exe"), app("Dara", L"C:\\d\\Update.exe", L"--start dara.exe"), app("탐색 창", L"C:\\Windows\\explorer.exe"), app("Gana Paint 제거", L"C:\\g\\un.exe"), store};
        const std::vector<Running> procs = {{11, L"C:\\g\\GPaint.exe", L"", false}, {12, L"C:\\g\\gpaint.exe", L"", false}, {21, L"C:\\d\\app-2\\dara.exe", L"", false}, {31, L"C:\\Windows\\explorer.exe", L"", false}, {41, L"C:\\w\\calc.exe", L"Gana.Calc_1", false}, {51, L"C:\\n\\note.exe", L"", false}, {61, L"C:\\u\\upper.exe", L"", true}};
        const std::vector<WinInfo> wins = {win(1, 11, "그림 - Gana Paint", L"C:\\g\\gpaint.exe"), win(2, 12, "다른 그림", L"C:\\g\\gpaint.exe"), win(3, 51, "Gana Paint 쓰는 법", L"C:\\n\\note.exe"), win(4, 41, "셈", L"C:\\w\\calc.exe", L"Gana.Calc_1")};
        const auto quit = [&](const char* w) { const pc::Found f = quitTargets(w, menu, procs, wins); if (f.items.empty()) return std::string(pc::failureName(f.fail)); std::string s; for (const auto& t : f.items) s += t.label + "=" + t.to + ";"; return s; };
        CHECK(quit("가나 페인트 > Gana Paint") == "Gana Paint (창 2개)=window:1:11 window:2:12;" && quit("가나 셈틀") == "가나 셈틀=window:4:41;" && quit("다라 > Dara") == "dara (창 없이 켜져 있음)=;");
        CHECK(quit("없는 앱") == "대상 없음" && quit("탐색 창") == "대상 없음" && quit("upper") == "권한 부족" && quit("쓰는 법") == "대상 없음" && quit("") == "대상 없음");
        CHECK(ownedBy(L"C:\\G\\gpaint.exe", L"", "C:\\g\\GPAINT.exe") && !ownedBy(L"C:\\g\\gpaint.exe", L"", "package:Gana.Calc_1!App") && !ownedBy(L"", L"", "C:\\g\\gpaint.exe") && !ownedBy(L"", L"", "package:"));
        {   // 끝내기 직전에 남은 창: 다른 데스크톱의 창(보이게 두었지만 화면에 없다)이나 숨겨 둔 창이 있으면 끝내지 않는다. {visible, framed, asked, parked}
            const auto stops = [](std::vector<Remnant> v) { return std::any_of(v.begin(), v.end(), holdsQuit); };
            CHECK(stops({{true, true, false, false}}) && stops({{true, false, false, false}}) && stops({{true, true, true, false}}));  // 다른 데스크톱의 창, 틀 없는 창, 닫으라 했는데 남은 창
            CHECK(stops({{false, true, false, false}}) && stops({{false, false, false, false}, {false, true, false, false}}));  // 숨겨 둔 창
            CHECK(!stops({}) && !stops({{false, false, false, false}}) && !stops({{false, true, true, false}}) && !stops({{true, true, false, true}, {true, false, false, true}}));  // 분명히 끝낼 수 있는 때: 창이 없음, 틀 없는 숨은 창만, 닫기 요청을 받고 숨은 창, 잠든 스토어 앱
        }
        CHECK(under(L"C:\\Windows\\System32\\a.exe", L"C:\\WINDOWS") && !under(L"C:\\WindowsApps\\a.exe", L"C:\\Windows") && !under(L"C:\\a.exe", L""));
        pc::Task t; t.origin = pc::Origin::User; t.dot = true; t.action = pc::Action::AppQuit; t.choices = {pc::Target{}}; CHECK(pc::needsApproval(t) && pc::needsApproval(t, true));  // 어떤 길로 와도 묻는다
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
    {   // #155 라운드 7(사용자 결정 7948191209): 앱 켜기와 창 앞으로 가져오기는 여는 말이 어떤 꼴로든 있고 정확히 같은 앱이 하나면 묻지 않는다. 여는 자리는 가짜다
        struct Menu : pc::Executor {
            std::vector<App> apps; std::string opened;
            bool supports(pc::Action a) const override { return a == pc::Action::Launch || a == pc::Action::Focus || a == pc::Action::OpenFolder || a == pc::Action::OpenFile; }
            pc::Found find(pc::Action a, const std::string& w) override { if (a == pc::Action::Launch || a == pc::Action::Focus) return launchTargets(w, apps, [](const std::wstring&) { return false; }); return {pc::Failure::None, "", {{w, w, "", 0, 0}}}; }
            pc::Done run(pc::Action, const pc::Target& t) override { opened = t.label; return {pc::Failure::None, "열었어."}; }
        };
        const std::vector<const char*> menu = {"Slack", "PC Manager", "Discord", "계산기", "Google Chrome", "메모장", "Notion", "사진", "사전", "가나 뷰어", "가나 뷰어 2", "다라마 스튜디오 프로", "바사아 초기화", "KakaoTalk"};
        const auto go = [&](const char* name, const std::string& words, const std::string& input, bool external = false) {  // "연 앱" 또는 "묻기: 까닭"
            auto m = std::make_shared<Menu>(); for (const char* x : menu) { App a; a.name = x; a.exe = wide(x); m->apps.push_back(a); }
            pc::TaskBook book; book.use(m); const pc::Task t = book.propose(name, words, input, external);
            return !m->opened.empty() ? m->opened : t.status == pc::Status::Pending ? "묻기: " + t.why : "안 함: " + t.why;
        };
        const auto is = [&](const std::string& got, const std::string& want, const std::string& input) { const bool ok = want == "묻기" ? got.rfind("묻기", 0) == 0 : got == want; if (!ok) std::printf("  %s → %s (바라는 것: %s)\n", input.c_str(), got.c_str(), want.c_str()); CHECK(ok); };
        for (const char* act : {"launch", "focus"}) {
            // R7-1: 이어지는 말, 여는 말의 여러 낱말과 끝말
            for (const char* v : {"열고 설정 단추 눌러 봐", "열어서 새 글 있나 봐 줘", "켜고 소리 줄여 줘", "켜서 확인해 줘", "키고 나서 알려 줘", "띄우고 최대화해 줘", "띄워서 보여 줘", "실행하고 로그인해 줘", "실행시킨 다음에 불러 줘", "켠 다음 새 창 하나 만들어 줘", "연 뒤에 저장해 줘", "앞으로 가져와서 읽어 줘", "앞으로 가져오고 메모해 줘",
                                  "켜면 돼", "켜가지고 봐 줘", "열자", "켤래", "켜 놔", "켜 두고 음악 틀어 줘", "열 수 있어?", "켜야 해", "열고 싶어", "켤까?", "앱 열고 예약 취소해 줘", "창 띄우고 필요 없는 탭 닫아 줘", "켜고 듣기 싫은 곡 넘겨 줘", "실행 좀 하고 기다려", "열고 숙제는 나중에 할게", "전환하고 글 써 줘"})
                is(go(act, "계산기", std::string("계산기 ") + v), "계산기", v);
            is(go(act, "PC Manager", "PC Manager 앱 켜고 검사 단추 눌러 줘"), "PC Manager", "PC Manager 앱 켜고"); is(go(act, "계산기", "숙제 하려고 했는데 계산기켜고 이거 풀어 줘"), "계산기", "계산기켜고");
            is(go(act, "디스코드", "디스코드에 누가 부른 것 같은데 켜서 봐 줘"), "Discord", "디스코드에 … 켜서");
            // R7-2: 조금 틀리게 적은 이름. 모델이 적는 세 꼴
            for (const char* w : {"디스코트", "디스코드", "Discord"}) is(go(act, w, "디스코트 켜고 누가 있나 봐 줘"), std::string(w) == "디스코트" ? "안 함: 시작 메뉴에서 그 이름의 앱을 찾지 못했어." : "Discord", w);
            for (const char* s : {"슬렉 열어 줘", "슬렉에 답장 왔나 열어서 봐 줘", "슬렉을 켜 줘", "슬랙 켜고 기다려", "slakc 켜 줘", "슬렉켜 줘"}) is(go(act, "Slack", s), "Slack", s);
            is(go(act, "카카오톡", "카카우톡 열고 답장 써 줘"), "KakaoTalk", "카카우톡"); is(go(act, "PC Manager", "pc maneger 켜고 검사해 줘"), "PC Manager", "pc maneger");
            // 다른 앱의 이름과 꼭 같거나, 짧은 이름이 다른 낱말이거나, 숫자가 다르거나, 이름이 없으면 묻는다
            for (const auto& x : std::vector<std::pair<const char*, const char*>>{{"사진", "사전 열고 낱말 찾아 줘"}, {"메모장", "계산기 열고 더해 줘"}, {"노션", "노선 열고 봐 줘"}, {"가나 뷰어 2", "가나 뷰어 3 켜고 봐 줘"}, {"가나 뷰어 2", "가나 뷰어 켜고 봐 줘"}, {"Slack", "그 앱 열고 답장 써 줘"}, {"계산기", "심심한데 창문 열고 놀까"}}) is(go(act, x.first, x.second), "묻기", x.second);
            // R7-3: 하지 말라고 했거나 거둔 말. 여러 앱 가운데 하지 말라고 한 쪽
            for (const char* v : {"열지 말고 기다려", "열고 싶지 않아", "열고 싶진 않아", "열고 싶은 마음이 없어", "켜서 하지 말고 그냥 해 줘", "열려고 했는데 됐어", "켤까 하다가 말았어", "켤까 말까", "켜고 싶었는데 됐어", "켜는 거 싫어", "켜기 귀찮아", "안 켜고 할래", "못 켜고 있어", "켜고 나서 아니다 됐어", "켜서 보려고 했는데 됐어", "열고 아니다 취소", "켜고 싶은데 그냥 안 할래", "켜면 안 돼", "켜고 있을 필요 없어",
                                  "켜자는 말 아니야", "켜라고 한 적 없어", "실행하지 않고 해 줘", "열고 아니야 내가 할게", "끄고 메모장 켜고 써 줘", "말고 메모장 열고 써 줘", "대신 메모장 켜서 써 줘", "안 열고 메모장 열고 써 줘", "켤 필요 없고 메모장 켜서 써 줘", "안 키고 메모장 키고 써 줘", "앞으로 가져오지 말고 둬"})
                is(go(act, "계산기", std::string("계산기 ") + v), "묻기", v);
            for (const char* v : {"열지 말고 기다려", "안 켜고 할래", "켜고 아니다 됐어", "말고 메모장 켜서 써 줘"}) is(go(act, "슬랙", std::string("슬렉 ") + v), "묻기", v);
            is(go(act, "메모장", "계산기 말고 메모장 열고 써 줘"), "메모장", "말고의 뒤"); is(go(act, "메모장", "계산기 끄고 메모장 켜고 써 줘"), "메모장", "끄고의 뒤");
            // 여는 말이 부탁이 아닌 꼴과, 이어진 일을 거둔 말
            for (const char* v : {"켜는 건 됐어", "켤 일 없어 이제", "켜 봤자 소용없어", "켜느니 손으로 할게", "켤 필요가 있을까", "켜기 전에 물어봐", "켜 달라고 하려다 말았어", "켜고 숙제하려고 했는데 졸려", "켜서 풀까 싶다가 그냥 뒀어", "켤까 하다가 관뒀어", "켤 뻔했네", "나중에 켤게", "왜 켜고 있어", "켜고 싶은데 참을래", "켜 줘 아니다 취소", "켜고 들으라는데 싫어", "켜 줘 아 잘못 말했다 메모장", "켤래 물어봤지 응 아니야"})
                is(go(act, "계산기", std::string("계산기 ") + v), "묻기", v);
            // 앱이 둘 나오는 말: 여는 말은 바로 앞의 앱에 한 말이다
            for (const auto& x : std::vector<std::pair<const char*, const char*>>{{"노션", "노션에서 메모장으로 전환해서 써 줘"}, {"노션", "메모장 열고 노션은 꺼 줘"}, {"노션", "노션 그만 띄우고 메모장 켜 줘"}, {"노션", "노션 닫고 메모장 띄워서 써 줘"}, {"노션", "메모장 켜고 적어 줘 노션 말고"}, {"노션", "노션은 놔두고 메모장 켜고 써 줘"}, {"노션", "노션끄고메모장켜고 써 줘"}, {"사진", "가나 사진 말고 계산기 켜고 봐 줘"}}) is(go(act, x.first, x.second), "묻기", x.second);
            for (const auto& x : std::vector<std::pair<const char*, const char*>>{{"메모장", "노션이랑 메모장 켜고 정리해 줘"}, {"노션", "노션이랑 메모장 켜고 정리해 줘"}, {"메모장", "켜 줘 메모장 빨리"}, {"메모장", "메모장 꺼져 있는데 켜 줘"}, {"메모장", "메모장 말고 필요한 거 없어 메모장 켜 줘"}, {"메모장", "메모장에 새 글 열어서 보여 줘"}}) is(go(act, x.first, x.second), std::string(x.first) == "노션" ? "Notion" : x.first, x.second);
            // 다른 앱 이름의 한 조각인 이름
            is(go(act, "가나 뷰어", "가나 뷰어 2 켜고 봐 줘"), "묻기", "이름의 한 조각");
            // 계속 묻는 것: 여는 말이 없는 말, 자료가 든 호출, 상태를 말하는 말
            for (const char* v : {"너무 무거워", "켜져 있네", "열려 있어", "실행 중이야", "보여 줘", "켜려고"}) is(go(act, "계산기", std::string("계산기 ") + v), "묻기", v);
            is(go(act, "계산기", "계산기 켜고 이거 풀어 줘", true), "묻기", "자료가 든 호출");
            // R7-4: 묻는 까닭
            const auto why = [&](const std::string& words, const std::string& input, const char* want, bool external = false) { const std::string got = go(act, words, input, external); if (got.rfind(std::string("묻기: ") + want, 0) != 0) std::printf("  까닭 %s → %s\n", input.c_str(), got.c_str()); CHECK(got.rfind(std::string("묻기: ") + want, 0) == 0); };
            why("계산기", "오늘 심심하다", "먼저 제안한 작업이라"); why("계산기", "계산기 너무 무거워", "먼저 제안한 작업이라"); why("계산기", "계산기 켜져 있네", "먼저 제안한 작업이라"); why("계산기", "심심한데 노래 추천해 줘", "먼저 제안한 작업이라");
            why("계산기", "계산기 열지 마", "열어 달라는 말인지 확실하지 않아서"); why("사진", "사전 열고 낱말 찾아 줘", "이번 말에 없는 이름이라"); why("계산기", "계산기 보여 줘", "열어 달라는 말인지 확실하지 않아서"); why("계산기", "메모장 켜고 써 줘", "화면·웹 자료가", true); why("계산기", "계산기 켜고 써 줘", "화면·웹 자료가", true);
        }
        // #155 라운드 8(사용자 결정 7950903085)
        const auto many = [](const std::string& x, size_t bytes) { std::string r; while (r.size() + x.size() <= bytes) r += x; return r; };
        for (const char* act : {"launch", "focus"}) {
            // R8-1: 빈칸 없는 글, 되풀이되는 글, 긴 글. regex_error 가 나지 않고 판정한다
            for (const char* x : {"ㅋ", "가나다라", "켜고", "켜는거", "켜고싶", "면", "a"}) { const size_t n = 240;
                CHECK(!go(act, "계산기", "계산기 켜고" + many(x, n)).empty());
                CHECK(!go(act, "계산기", many(x, n) + " 계산기 켜고 " + many(x, n) + " 봐 줘").empty());
            }
            is(go(act, "계산기", "계산기 켜고" + many("ㅋ", 240) + " 더해 줘"), "계산기", "켜고ㅋㅋㅋ…"); is(go(act, "계산기", "계산기 켜고" + many("가나다라", 3900)), "계산기", "켜고가나다라…");
            CHECK(!go(act, "계산기", many("누가 계산기 ", 2300) + "켜 줘").empty()); CHECK(!go(act, "계산기", many("켜고싶", 1800) + " 계산기 켜고 봐 줘").empty());
            is(go(act, "계산기", "계산기 켜고 이거 더해 줘 " + many("어제 만든 표를 보니까 합계가 이상하더라. ", 1000)), "계산기", "보통의 긴 글");
            is(go(act, "계산기", "계산기 켜고 창 크게 해 줘 " + many("어제 만든 표를 보니까 합계가 이상하더라. ", 1000) + "이것도 더해 줘 아 취소"), "묻기", "긴 글 끝의 거둔 말");
            // R8-2: "…는지 말해 줘"는 부정이 아니다. "켜지 말…"은 그대로 부정이다
            for (const char* v : {"켜고 뭐가 보이는지 말해 줘", "켜서 되는지 말해 봐", "열고 몇 개 있는지 말해 줄래", "켜고 누가 있는지 말해 줄래?", "켜고 소리가 나는지 말하고 꺼 줘", "켜 줘 제대로 뜨는지 말해줘"}) is(go(act, "계산기", std::string("계산기 ") + v), "계산기", v);
            for (const char* v : {"켜지 말고 되는지 말해 줘", "켜지 말아 줘", "켜지 말라고", "켜고 뭐가 보이는지 말하지 마", "안 켜고 되는지 말해 줘"}) is(go(act, "계산기", std::string("계산기 ") + v), "묻기", v);
            // R8-3: 여는 말과 사이에 다른 부탁이 낀 거둔 말. 다른 일을 취소해 달라는 부탁은 그대로 한다
            for (const char* v : {"켜고", "열어서", "띄우고", "켠 다음", "켜 줘"}) for (const char* y : {"창 크게 해 줘", "이거 더해 줄래?", "단추 눌러 봐", "새 창 하나 만들어", "소리 줄여"}) for (const char* x : {"아 취소 취소", "취소", "아니다 됐어", "그냥 놔둬", "방금 말한 거 취소해 줘", "필요 없어"}) {
                const std::string t = std::string("계산기 ") + v + " " + y + " " + x; is(go(act, "계산기", t), "묻기", t);
            }
            for (const char* v : {"열고 예약 취소해 줘", "켜고 창 크게 해 줘 그리고 예약 취소해 줘", "켜고 메일 확인하고 알람은 취소해 줘", "켜 줘 별일 아니야", "켜고 노래 틀어 줘 메모장은 안 띄워도 괜찮아", "켜고 창 크게 해 줘 아 취소 아니 계산기 켜 줘"}) is(go(act, "계산기", std::string("계산기 ") + v), "계산기", v);
            // R8-6(사용자 결정 7952615689): "이따"는 "이따가"와 같다. "이따 켜 줘"와 다른 일을 이따 한다는 말은 그대로 한다
            for (const char* x : {"이따", "이따가"}) {
                for (const char* v : {"@ 켤게", "@ 내가 켤게", "켜 줘 @ 할래", "켜 줘 @ 할게", "켜 줘 @ 하자", "켜 줘 됐어 @ 볼게", "켜 줘 고마워 됐어 @ 할게", "켜고 창 크게 해 줘 @ 할래", "열어서 이거 더해 줘 @할게"}) { std::string t = std::string("계산기 ") + v; t.replace(t.find('@'), 1, x); is(go(act, "계산기", t), "묻기", t); }
                for (const char* v : {"@ 켜 줘", "켜 줘 @ 볼 거야", "켜고 창 크게 해 줘 @ 쓸 거야", "켜 줘 숙제는 @ 할게", "켜 줘 @ 할 일 있어"}) { std::string t = std::string("계산기 ") + v; t.replace(t.find('@'), 1, x); is(go(act, "계산기", t), "계산기", t); }
            }
            is(go(act, "계산기", "계산기 켜고 이따금 소리 나는지 봐 줘"), "계산기", "이따금");
            // R8-3 보완(댓글 7953694609): 청유·다짐·바람·물음으로 끝난 부탁 뒤의 거둔 말, 이름 뒤라도 "아니야"로 시작하는 거둔 말
            for (const char* v : {"켜고", "켜 줘"}) for (const char* y : {"노래 듣자", "가계부 정리하자", "그림 그리자", "이거 더해 보자", "표 짜자", "가계부 쓸게", "계산해야지", "영상 볼 거야", "문서 고쳐야 돼", "표 만들고 싶어", "창 키울까", "같이 봅시다"}) for (const char* x : {"취소해 줘", "됐어", "아니야 그냥 둬", "필요 없어"}) {
                const std::string t = std::string("계산기 ") + v + " " + y + " " + x; is(go(act, "계산기", t), "묻기", t);
            }
            for (const char* v : {"메일 확인 아니야 그냥 둬", "환율 계산 아니다 됐어", "음악 재생 아냐 취소"}) is(go(act, "계산기", std::string("계산기 켜고 ") + v), "묻기", v);
            for (const char* n : {"문자", "숫자", "감자", "의자", "관리자", "후보자", "배우자", "참가자", "면접자", "가게", "노래", "거래", "보일러", "컨트롤러", "메일 확인"}) is(go(act, "계산기", std::string("계산기 켜고 ") + n + " 취소해 줘"), "계산기", n);
            for (const char* v : {"노래 듣자 알람은 필요 없어", "가계부 쓸게 예약 취소해 줘", "메일 봐 줘 별일 아니야 고마워", "메일 봐 줘 급한 거 아니야 괜찮아", "메일 봐 줘 취소 단추 눌러 줘", "메일 봐 줘 안 해도 되는 거 지워 줘", "노래 듣자 취소하는 법 알려 줘"}) is(go(act, "계산기", std::string("계산기 켜고 ") + v), "계산기", v);
            // R8-4: 여는 말이 없어도 부탁한 말이면 "먼저 제안한 작업"이라고 하지 않는다. 묻는 것은 그대로다
            for (const char* v : {"디스코드 꺼내 줘", "디스코드 맨 위로 올려 줘 얼른", "디스코드 틀어 줘", "디스코드 좀 보여 줄 수 있어?", "디스코트 틀어 줘"}) for (const char* w : {"디스코드", "Discord"}) is(go(act, w, v), "묻기: 열어 달라는 말인지 확실하지 않아서 승인이 필요해.", v);
            for (const char* v : {"디스코드 요즘 재미있어", "디스코드 고장 났나 봐", "오늘 심심하다", "노래 틀어 줘"}) is(go(act, "디스코드", v), "묻기: 먼저 제안한 작업이라 승인이 필요해.", v);
        }
        // 일부만 같은 이름과 초기화 항목은 새로 부탁으로 보는 꼴에서 묻는다. 전부터 바로 하던 꼴은 그대로다
        is(go("launch", "다라마", "다라마 켜고 새로 만들어 줘"), "묻기: 말한 이름과 꼭 같은 앱이 아니라서 승인이 필요해.", "일부만"); is(go("launch", "다라마", "다라마 켜 줘"), "다라마 스튜디오 프로", "전부터 하던 것"); is(go("launch", "바사아 초기화", "바사아 초기화 켜고 봐 줘"), "묻기", "초기화");
        // 다른 동작의 판정은 그대로다: 여는 말이 이어지는 꼴도, 조금 틀린 이름도 묻는다
        for (const char* s : {"음악 폴더 열고 봐 줘", "음악 폴더 열어서 봐 줘", "음앋 폴더 열어 줘"}) is(go("open.folder", "음악 폴더", s), "묻기: 먼저 제안한 작업이라 승인이 필요해.", s);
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
    {  // 켜진 앱 알려 주기(#175): 같은 앱은 한 번, 이름을 모르는 창은 수만. 이름은 material 에만 있다
        const pc::Done d = openApps({"메모장", "Google Chrome", "메모장", "", "applicationframehost"});
        CHECK(d.fail == pc::Failure::None && d.material == "메모장, Google Chrome\n이름을 알 수 없는 창 2개" && d.detail == "켜진 앱 2개" && d.say.find("메모장") == std::string::npos);
        CHECK(openApps({}).fail == pc::Failure::NoTarget && openApps({"", ""}).material == "이름을 알 수 없는 창 2개");
    }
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
        {   // 닫을 창: 제목에 이름만 든 다른 앱의 창은 그 앱의 창이 아니다(#175)
            const std::vector<App> installed = {{"메모장", L"M!App", L"", true}, {"그림판", L"", L"C:\\P\\paint.exe"}};
            WinInfo memo = win(1, L"C:\\W\\Notepad.exe"), paint = win(2, L"C:\\P\\paint.exe"), page = win(3, L"C:\\P\\web.exe"); memo.family = L"M"; memo.w.title = "할 일"; page.w.title = "메모장 단축키 정리";
            CHECK(ownWindow(memo, "메모장", "Notepad", installed) && ownWindow(paint, "그림판", "Paint", installed) && ownWindow(paint, "Paint", "그림판", installed));
            CHECK(!ownWindow(page, "메모장", "Notepad", installed) && !ownWindow(paint, "메모장", "그림판", installed) && !ownWindow(memo, "메모", "Notepad", installed) && !ownWindow(paint, "창", "Paint", installed));
        }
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
