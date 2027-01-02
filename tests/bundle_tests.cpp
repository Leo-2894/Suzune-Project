// 작업 환경 묶음(Issue #142 §4-2). 흉내 낸 실행기·창·소리·모델만 쓴다. 창을 띄우거나 옮기지 않고, 볼륨·밝기를 바꾸지 않는다. 앱 이름은 모두 지어낸 것이다.
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <set>
#include "../src/commands.hpp"

static int failures = 0;
#define CHECK(c) do { if (!(c)) { std::printf("FAIL bundle_tests.cpp:%d %s\n", __LINE__, #c); ++failures; } } while (0)
using namespace bundles;
struct NoProbe : waits::Probe { bool list(const std::string&, std::vector<waits::Entry>&) override { return true; } bool idle(const std::string&) override { return true; } bool alive(const waits::Proc&) override { return false; } int battery() override { return -1; } unsigned long long born(unsigned long) override { return 0; } };

// 실행기 흉내. open: 이미 열린 앱(창 찾기에 나온다), admin: 관리자 권한 창, broken: 실행하면 실패하는 앱. vol·light 는 흉내 낸 볼륨·밝기
struct Desk : pc::Executor {
    std::vector<std::string> ran; std::set<std::string> open, admin, broken; int vol = 70, light = 50;
    std::function<void(const std::string&)> during;  // 실행 중에 할 일(멈춤 단추 흉내)
    bool supports(pc::Action a) const override { using pc::Action; return a == Action::Focus || a == Action::Launch || a == Action::OpenFile || a == Action::OpenFolder || a == Action::OpenUrl || a == Action::VolumeSet || a == Action::BrightnessSet; }
    pc::Found find(pc::Action a, const std::string& w) override {
        if (w.find("없는") != std::string::npos) return {pc::Failure::NoTarget, "그런 대상을 찾지 못했어.", {}};
        if (a == pc::Action::Focus) {
            for (const auto& x : admin) if (w.find(x) != std::string::npos) return {pc::Failure::NoPermission, "관리자 권한으로 실행 중인 창이라 다룰 수 없어.", {}};
            for (const auto& x : open) if (w.find(x) != std::string::npos) return {pc::Failure::None, "", {{x, "", x + " 창", 40, 4}}};
            return {pc::Failure::NoTarget, "그 이름의 열린 창을 찾지 못했어.", {}};
        }
        if (a == pc::Action::VolumeSet || a == pc::Action::BrightnessSet) return {pc::Failure::None, "", {{w, w, "", 0, 0}}};
        return {pc::Failure::None, "", {{w, "D:\\" + w, "", 0, 0}}};
    }
    pc::Done run(pc::Action a, const pc::Target& t) override {
        ran.push_back(std::string(pc::actionCode(a)) + " " + t.label);
        if (during) during(t.label);
        if (broken.count(t.label)) return {pc::Failure::VerifyFailed, "앱 창이 뜨는 것을 확인하지 못했어."};
        if (a == pc::Action::VolumeSet) vol = std::stoi(t.label);
        if (a == pc::Action::BrightnessSet) light = std::stoi(t.label);
        pc::Done d{pc::Failure::None, "했어"};
        if (a == pc::Action::Launch) d.opened = {t.label, "", t.label + " 창", 50, 5};
        return d;
    }
};
struct Model : ChatProvider {
    std::vector<std::string> plans; int calls = 0; std::string note;
    ChatResult reply(const std::string&) override { ++calls; return {true, "응."}; }
    ChatResult decide(const std::string& n, const std::string&) override { note = n; const std::string p = plans.empty() ? std::string("none|x") : plans[std::min<size_t>(calls, plans.size() - 1)]; ++calls; return {true, p}; }
    void addContext(const std::string&, const std::string&) override {}
    void noteContext(const std::string&) override {}
};
struct Pc {  // 앱 한 번의 실행. 저장 파일은 시험용 임시 폴더
    CommandContext ctx; Model model; std::shared_ptr<Desk> desk = std::make_shared<Desk>();
    std::vector<CommandContext::Shot> shots; std::vector<std::string> placed; long long now = 0;
    explicit Pc(const std::filesystem::path& file) {
        ctx.tasks.use(desk);
        ctx.waitMs = [this] { return now; };
        auto w = std::make_shared<CommandContext::WaitPc>(); w->probe = std::make_shared<NoProbe>(); ctx.waitPc = w;
        auto b = std::make_shared<CommandContext::BundlePc>();
        b->volume = [this] { return desk->vol; }; b->brightness = [this] { return desk->light; };
        b->capture = [this] { return shots; };
        b->place = [this](const pc::Target& t, const std::string& spot, const Box& box) {
            placed.push_back(t.title + " " + spot + (spot == "saved" ? " " + std::to_string(box.left) + "," + std::to_string(box.top) : ""));
            return CommandContext::Placed{true, spotText(spot) + "에 놓은 것을 확인했어."};
        };
        ctx.bundlePc = b;
        ctx.bundles.useFile(file);
    }
    ChatResult say(const std::string& in, std::vector<std::string> plans = {}) { model.plans = std::move(plans); model.calls = 0; return handleInput(model, ctx, in, VoiceNote{}); }
    ChatResult approve(const ChatResult& r, size_t pick = 0) { return afterApproval(model, ctx, ctx.tasks.approve(std::stoll(r.taskJson.substr(r.taskJson.find("\"id\":") + 5)), pick)); }
    ChatResult cancel(const ChatResult& r) { return afterApproval(model, ctx, ctx.tasks.cancel(std::stoll(r.taskJson.substr(r.taskJson.find("\"id\":") + 5)))); }
    std::string all(const ChatResult& r) { return r.text + "\n" + r.notice; }
};
static bool has(const std::string& s, const std::string& w) { return s.find(w) != std::string::npos; }
static size_t count(const std::vector<std::string>& v, const std::string& w) { size_t n = 0; for (const auto& x : v) n += has(x, w) ? 1 : 0; return n; }
static bool same(const Box& a, const Box& b) { return a.left == b.left && a.top == b.top && a.right == b.right && a.bottom == b.bottom; }

int main() {
    {  // 끝낼 때: 묶음이 맞춘 값 그대로면 처음 값으로, 사용자가 그사이 바꿨으면 그대로 둔다
        CHECK(restoreTo(70, 40, 40) == 70);
        CHECK(restoreTo(70, 40, 41) == 70);              // 1 차이는 장치가 반올림한 것
        CHECK(!restoreTo(70, 40, 55));                   // 사용자가 바꿨다
        CHECK(!restoreTo(70, 40, 70));                   // 사용자가 처음 값으로 돌려놓았다: 할 일 없음
        CHECK(!restoreTo(40, 40, 40));                   // 묶음이 바꾼 것이 없다
        CHECK(!restoreTo(-1, 40, 40) && !restoreTo(70, -1, 40) && !restoreTo(70, 40, -1));  // 읽지 못한 값이 있으면 건드리지 않는다
    }
    {  // 저장한 위치: 화면 안이면 그대로, 화면 밖이면 주 모니터 안으로
        const Box primary{0, 0, 1920, 1040}, second{1920, 0, 3840, 1040};
        // 최소 크기 때문에만 커졌으면 제자리다(결정 #142 7860312828): 왼쪽 위가 맞고, 원한 크기가 최소보다 작은 축만 최소 크기로 커졌다
        CHECK(atMinimum({200, 150, 900, 650}, {200, 150, 900, 673}, 300, 523));           // 높이 500 을 원했는데 최소 523
        CHECK(atMinimum({200, 150, 900, 650}, {203, 146, 1000, 650}, 800, 200));          // 너비만 최소, 8픽셀 안
        CHECK(!atMinimum({200, 150, 900, 650}, {200, 150, 900, 673}, 300, 400));          // 최소가 더 작으면 23픽셀은 그냥 어긋남
        CHECK(!atMinimum({200, 150, 900, 650}, {260, 150, 960, 673}, 300, 523));          // 자리가 다르면 아니다
        CHECK(!atMinimum({200, 150, 900, 650}, {200, 150, 900, 700}, 300, 523));          // 최소보다 더 커졌으면 아니다
        CHECK(!atMinimum({200, 150, 900, 650}, {200, 150, 900, 650}, 300, 400));          // 그대로 맞으면 최소 때문이 아니다(그냥 제자리)
        CHECK(same(fit({100, 100, 900, 700}, {primary}, primary), {100, 100, 900, 700}));
        CHECK(same(fit({2000, 100, 2800, 700}, {primary, second}, primary), {2000, 100, 2800, 700}));       // 둘째 모니터가 있으면 그대로
        const Box moved = fit({2000, 100, 2800, 700}, {primary}, primary);                                  // 둘째 모니터를 뺐다
        CHECK(moved.left >= 0 && moved.right <= 1920 && moved.top >= 0 && moved.bottom <= 1040 && width(moved) == 800 && height(moved) == 600);
        const Box big = fit({-3000, -200, 1000, 2000}, {primary}, primary);                                 // 화면보다 크고 밖에 걸침
        CHECK(same(big, primary));
        const Box half = fit({1500, 100, 2300, 700}, {primary}, primary);                                   // 반쯤 걸침(400/800): 반 넘게 보이지 않으면 옮긴다
        CHECK(same(half, {1500, 100, 2300, 700}));                                                          // 정확히 반이면 보이는 것으로 본다
        const Box most = fit({1700, 100, 2500, 700}, {primary}, primary);
        CHECK(most.right <= 1920 && most.left >= 0 && width(most) == 800);
    }
    {  // 모델 답 읽기: 이름 한 줄과 1~8개 항목. 틀리면 무엇이 틀렸는지 적는다
        Plan p = parse("name|게임\nlaunch|디스코드|left\nvolume|40\ntimer|50");
        CHECK(!p.error && p.cannot.empty() && p.name == "게임" && p.items.size() == 3);
        CHECK(p.items[0].kind == "launch" && p.items[0].target == "디스코드" && p.items[0].spot == "left");
        CHECK(p.items[1].kind == "volume" && p.items[1].target == "40" && p.items[2].kind == "timer" && p.items[2].target == "50");
        CHECK(parse("```\nname|공부\nopen.folder|문서\nbrightness|30\n```").items.size() == 2);       // 코드 울타리는 뗀다
        CHECK(!parse("none|묶음에 넣을 수 없는 일이야").cannot.empty());
        CHECK(parse("launch|메모장").error);                                                       // 이름 없음
        CHECK(parse("name|공부").error);                                                           // 항목 없음
        CHECK(parse("name|공부\nfile.move|a > b").error);                                          // 표에 없는 일
        CHECK(parse("name|공부\nvolume|120").error && parse("name|공부\nbrightness|abc").error);
        CHECK(parse("name|공부\ntimer|0").error && parse("name|공부\ntimer|721").error && !parse("name|공부\ntimer|720").error);
        CHECK(parse("name|공부\nlaunch|메모장|위쪽").error && parse("name|공부\nlaunch|메모장|saved").error);  // 저장한 위치는 지금 화면으로 만들 때만
        CHECK(parse("name|공부\nvolume|30\nvolume|40").error);                                    // 같은 일 두 번
        std::string nine = "name|공부";
        for (int i = 0; i < 9; ++i) nine += "\nlaunch|앱" + std::to_string(i);
        CHECK(parse(nine).error);                                                                  // 8개까지
    }
    {  // 길 나누기(코드로, 모델 호출 0). 이름은 사용자가 친 글에서 뗀다
        CHECK(route("게임 모드 만들어 줘. 디스코드 켜고 볼륨 40").kind == Route::Make);
        CHECK(route("공부 묶음 만들어 줘, 메모장이랑 볼륨 20").kind == Route::Make);
        Route r = route("지금 이대로 공부 모드로 저장해 줘");
        CHECK(r.kind == Route::Capture && r.name == "공부");
        r = route("지금 열린 창으로 코딩모드 만들어");
        CHECK(r.kind == Route::Capture && r.name == "코딩");
        r = route("지금 이대로 공부로 저장해 줘");
        CHECK(r.kind == Route::Capture && r.name == "공부");
        CHECK(route("묶음").kind == Route::List && route("묶음 목록").kind == Route::List && route("모드 목록").kind == Route::List);
        r = route("공부 모드 지워 줘");
        CHECK(r.kind == Route::Delete && r.name == "공부");
        CHECK(route("공부 모드 다시 만들어 줘. 메모장 지우고 계산기만").kind == Route::Make);
        CHECK(route("공부 묶음 없애 줘").kind == Route::Delete);
        r = route("공부 시작");
        CHECK(r.kind == Route::Named && r.name == "공부" && !r.end && !r.mode);
        r = route("게임 모드");
        CHECK(r.kind == Route::Named && r.name == "게임" && r.mode && !r.end);
        r = route("공부 끝");
        CHECK(r.kind == Route::Named && r.name == "공부" && r.end);
        r = route("공부 모드 끝내 줘");
        CHECK(r.kind == Route::Named && r.name == "공부" && r.end && r.mode);
        for (const char* other : {"볼륨 30", "메모장 켜 줘", "다운로드 끝나면 알려 줘", "검색 날씨", "게임 끝나면 알려 줘", "모드", "끝"}) CHECK(route(other).kind != Route::Make && route(other).kind != Route::Capture && (route(other).kind != Route::Named || !route(other).name.empty()));
        CHECK(route("볼륨 30").kind == Route::Named);                                               // 이름으로 보이지만 저장한 묶음이 없으면 부르는 쪽이 전처럼 넘긴다
        CHECK(key("공부 모드") == key("공부") && key("Game Mode") == key("game mode"));
    }
    {  // 이미 있는 명령과 같은 이름은 받지 않는다
        for (const char* bad : {"볼륨", "음소거", "기다리는 것", "묶음", "검색", "알림", "", "모드", "투명", "투명 모드", "/fm", "/fm 모드", "/공부"}) CHECK(reserved(bad));
        for (const char* ok : {"공부", "게임", "코딩 모드", "주말", "투명 필름"}) CHECK(!reserved(ok));
    }
    {  // 저장: 10개까지, 암호화 파일, 다시 읽어 같아야 성공. 같은 이름은 바꿔 쓴다
        const auto dir = std::filesystem::temp_directory_path() / L"suzune-bundle-tests";
        std::filesystem::remove_all(dir); std::filesystem::create_directories(dir);
        Store st; st.useFile(dir / L"bundles.dat");
        Bundle b{"공부", {{"launch", "메모장", "saved", {10, 20, 810, 620}}, {"volume", "20", "", {}}}};
        std::string why;
        CHECK(st.put(b, why) && st.list().size() == 1);
        Store again; again.useFile(dir / L"bundles.dat");                                          // 다시 켜도(캐릭터를 바꿔도) 남는다
        const auto got = again.find("공부 모드");
        CHECK(got && got->items.size() == 2 && got->items[0].box.right == 810 && got->items[0].spot == "saved");
        std::ifstream rf(dir / L"bundles.dat", std::ios::binary); const std::string raw((std::istreambuf_iterator<char>(rf)), {}); rf.close();
        CHECK(!raw.empty() && raw.find("메모장") == std::string::npos);                             // 평문이 없다
        b.items.pop_back();
        CHECK(again.put(b, why) && again.list().size() == 1 && again.find("공부")->items.size() == 1);  // 다시 저장
        for (int i = 0; i < 9; ++i) CHECK(again.put({"묶음" + std::to_string(i) + "번", {{"volume", "10", "", {}}}}, why));
        CHECK(!again.put({"열한째", {{"volume", "10", "", {}}}}, why) && !why.empty());               // 10개까지
        CHECK(again.remove("공부", why) && !again.find("공부") && !again.remove("공부", why));
        Bundle tab{"탭\t이름", {{"open.folder", "a\tb\nc", "", {}}}};
        CHECK(again.put(tab, why) && again.find("탭 이름"));                                        // 칸 나눔 글자는 빈칸으로 바꾼다
        std::filesystem::remove_all(dir);
    }
    const auto dir = std::filesystem::temp_directory_path() / L"suzune-bundle-cmd-tests";
    auto fresh = [&dir] { std::filesystem::remove_all(dir); std::filesystem::create_directories(dir); return dir / L"bundles.dat"; };
    {  // 말로 만들기: 결정 1회, 저장 전에 전체 목록과 승인 한 번. 그 뒤 이름만 말하면 묻지 않고 하고 모델은 부르지 않는다
        Pc pc(fresh());
        ChatResult r = pc.say(".게임 모드 만들어 줘. 디스코드 켜고 볼륨 40", {"name|게임\nlaunch|디스코드|left\nvolume|40"});
        CHECK(pc.model.calls == 1 && has(pc.model.note, "work-environment") && has(pc.all(r), "1. 앱 · 디스코드 (왼쪽 반)") && has(pc.all(r), "2. 볼륨 40") && !r.taskJson.empty());
        CHECK(pc.desk->ran.empty() && pc.ctx.bundles.list().empty());                          // 승인 전에는 저장도 실행도 없다
        r = pc.approve(r);
        CHECK(has(r.text, "저장했어") && pc.ctx.bundles.list().size() == 1 && pc.desk->ran.empty());
        r = pc.say(".게임 시작");
        CHECK(pc.model.calls == 0 && r.taskJson.empty() && count(pc.desk->ran, "launch 디스코드") == 1 && count(pc.desk->ran, "volume.set 40") == 1);
        CHECK(pc.placed.size() == 1 && has(pc.placed[0], "디스코드 창 left") && has(r.text, "2개를 다 했어"));
        r = pc.say(".게임 끝");                                                                  // 묶음이 맞춘 40 그대로라 70으로 되돌린다
        CHECK(pc.model.calls == 0 && pc.desk->vol == 70 && has(pc.all(r), "볼륨을 70으로 되돌렸어") && has(pc.all(r), "창은 닫지 않았어"));
        CHECK(has(pc.say(".게임 끝").text, "켜져 있는 '게임' 묶음이 없어"));
    }
    {  // 끝낼 때 사용자가 그사이 바꾼 볼륨·밝기는 그대로 둔다
        Pc pc(fresh());
        pc.approve(pc.say(".공부 모드 만들어 줘. 볼륨 20, 밝기 30", {"name|공부\nvolume|20\nbrightness|30"}));
        pc.say(".공부 시작");
        CHECK(pc.desk->vol == 20 && pc.desk->light == 30);
        pc.desk->vol = 55;                                                                     // 사용자가 직접 바꿨다
        const size_t before = pc.desk->ran.size();
        const ChatResult r = pc.say(".공부 끝");
        CHECK(pc.desk->vol == 55 && pc.desk->light == 50 && has(pc.all(r), "볼륨은 그사이 바꿔서 그대로 뒀어") && has(pc.all(r), "밝기를 50으로 되돌렸어"));
        CHECK(pc.desk->ran.size() == before + 1);                                              // 밝기만 되돌렸다
    }
    {  // 타이머: 순서 1 기다리기에 조건을 더한 것. 때가 되면 알리고 되돌린다. 실행할 때 모델 0회
        Pc pc(fresh());
        pc.approve(pc.say(".집중 모드 만들어 줘. 볼륨 10, 50분 타이머", {"name|집중\nvolume|10\ntimer|50"}));
        const ChatResult r = pc.say(".집중 시작");
        CHECK(pc.ctx.waits.list().size() == 1 && has(pc.all(r), "50분 뒤에 끝낼게"));
        pc.now = 49 * 60 * 1000; CHECK(waitTick(pc.ctx, false).lines.empty());
        pc.now = 50 * 60 * 1000;
        const WaitNews n = waitTick(pc.ctx, false);
        CHECK(n.lines.size() == 1 && has(n.lines[0], "타이머가 끝났어") && has(n.lines[0], "볼륨을 70으로 되돌렸어") && pc.desk->vol == 70 && pc.ctx.waits.list().empty() && pc.model.calls == 0);
        pc.say(".집중 시작"); CHECK(pc.ctx.waits.list().size() == 1);
        pc.say(".집중 끝"); CHECK(pc.ctx.waits.list().empty());                               // 먼저 끝내면 타이머도 지운다
    }
    {  // 이미 열린 앱은 새로 켜지 않고 그 창을 옮긴다. 관리자 권한 창은 옮길 수 없다고 말한다
        Pc pc(fresh());
        pc.approve(pc.say(".코딩 모드 만들어 줘. 메모장 왼쪽, 터미널 오른쪽, 크롬 최대로", {"name|코딩\nlaunch|메모장|left\nlaunch|터미널|right\nlaunch|크롬|max"}));
        pc.desk->open = {"메모장"}; pc.desk->admin = {"터미널"};
        ChatResult r = pc.say(".코딩 시작");                                                     // 실행 전 검사에서 터미널이 걸린다: 아무것도 하기 전에 묻는다
        CHECK(pc.desk->ran.empty() && has(pc.all(r), "관리자 권한") && has(r.text, "빼고 할까") && !r.taskJson.empty());
        r = pc.approve(r);
        CHECK(count(pc.desk->ran, "launch 메모장") == 0 && count(pc.desk->ran, "launch 크롬") == 1 && pc.placed.size() == 2 && has(pc.placed[0], "메모장 창 left"));
        CHECK(has(pc.all(r), "이미 열려 있어서 새로 켜지 않았어") && has(r.text, "뺀 1개"));
        pc.desk->ran.clear();
        r = pc.say(".코딩 시작"); CHECK(pc.cancel(r).text.find("아무것도 하지 않았어") != std::string::npos && pc.desk->ran.empty());
    }
    {  // 한 항목이 실패해도 나머지를 하고, 된 것과 안 된 것을 나눠 말한다(§3-3·§3-4)
        Pc pc(fresh());
        pc.approve(pc.say(".아침 모드 만들어 줘. 메모장, 계산기, 볼륨 30", {"name|아침\nlaunch|메모장\nlaunch|계산기\nvolume|30"}));
        pc.desk->broken = {"메모장"};
        const ChatResult r = pc.say(".아침 시작");
        CHECK(count(pc.desk->ran, "launch 계산기") == 1 && count(pc.desk->ran, "volume.set 30") == 1 && has(r.text, "3개 중 2개 했어") && has(r.text, "메모장은 못 했어") && has(pc.all(r), "✗ 앱 · 메모장"));
    }
    {  // 멈춤 단추: 멈춘 뒤의 항목은 하지 않고 하지 않았다고 말한다
        Pc pc(fresh());
        pc.approve(pc.say(".저녁 모드 만들어 줘. 메모장, 계산기, 볼륨 30", {"name|저녁\nlaunch|메모장\nlaunch|계산기\nvolume|30"}));
        pc.desk->during = [&pc](const std::string& what) { if (what == "메모장") pc.ctx.work()->stop(); };
        const ChatResult r = pc.say(".저녁 시작");
        CHECK(count(pc.desk->ran, "계산기") == 0 && count(pc.desk->ran, "volume") == 0 && has(pc.all(r), "멈춰서 하지 않았어") && has(r.text, "3개 중 1개 했어"));
    }
    {  // 만들 때 막는 것: 입력에 없는 대상·주소, 이미 있는 명령과 같은 이름, 못 하는 일, 형식 오류는 한 번만 다시 묻는다
        Pc pc(fresh());
        CHECK(has(pc.say(".게임 모드 만들어 줘. 디스코드 켜 줘", {"name|게임\nlaunch|스팀"}).text, "부탁에 없는 대상") && pc.ctx.bundles.list().empty());
        CHECK(has(pc.say(".회의 모드 만들어 줘. 회의 사이트 열어 줘", {"name|회의\nopen.url|https://meet.example.com"}).text, "부탁에 없는 대상"));
        CHECK(has(pc.say(".회의 모드 만들어 줘. example.com 열어 줘", {"name|회의\nopen.url|example.com"}).text, "담을게"));
        CHECK(has(pc.say(".볼륨 모드 만들어 줘. 볼륨 30", {"name|볼륨\nvolume|30"}).text, "이미 있는 명령과 겹쳐서"));
        CHECK(has(pc.say(".퇴근 모드 만들어 줘. 창 다 닫아", {"none|창 닫기는 묶음에 넣을 수 없어."}).text, "창 닫기는 묶음에 넣을 수 없어"));
        ChatResult r = pc.say(".게임 모드 만들어 줘. 디스코드", {"launch|디스코드", "name|게임\nlaunch|디스코드"});
        CHECK(pc.model.calls == 2 && has(r.text, "담을게"));
        r = pc.say(".게임 모드 만들어 줘. 디스코드", {"launch|디스코드"});
        CHECK(pc.model.calls == 2 && has(r.text, "무슨 말인지 몰라서") && pc.ctx.bundles.list().empty());
        CHECK(has(pc.say(".게임 모드 만들어 줘. 없는앱 켜", {"name|게임\nlaunch|없는앱"}).text, "만들지 않았어"));
    }
    {  // 지금 화면으로 만들기: 모델 0회, 앱 이름과 자리만 담고(창 제목 없음), 번호로 빼고, 저장한 위치로 놓는다
        Pc pc(fresh());
        pc.shots = {{"메모장", {10, 20, 810, 620}, false}, {"크롬", {0, 0, 1920, 1040}, true}, {"메모장", {900, 20, 1500, 620}, false}, {"계산기", {1600, 100, 1900, 600}, false}};
        ChatResult r = pc.say(".지금 이대로 공부 모드로 저장해 줘");
        CHECK(pc.model.calls == 0 && has(pc.all(r), "1. 앱 · 메모장 (저장한 위치)") && has(pc.all(r), "2. 앱 · 크롬 (최대)") && has(pc.all(r), "3. 앱 · 계산기") && !has(pc.all(r), "4."));
        r = pc.say(".지금 이대로 공부 모드로 저장, 2 빼고");
        CHECK(pc.model.calls == 0 && has(pc.all(r), "2. 앱 · 계산기") && !has(pc.all(r), "크롬"));
        CHECK(has(pc.approve(r).text, "저장했어"));
        pc.say(".공부 모드");
        CHECK(pc.placed.size() == 2 && has(pc.placed[0], "메모장 창 saved 10,20") && has(pc.placed[1], "계산기 창 saved 1600,100"));
        pc.shots.clear();
        CHECK(has(pc.say(".지금 이대로 빈 모드로 저장해 줘").text, "저장할 앱 창이 없어"));
    }
    {  // 없는 이름: "~ 모드"면 지금 열린 창으로 만들지 묻고, 그냥 이름이면 전처럼 `.` 명령으로 간다
        Pc pc(fresh());
        pc.shots = {{"메모장", {10, 20, 810, 620}, false}};
        ChatResult r = pc.say(".수학 모드");
        CHECK(pc.model.calls == 0 && has(r.text, "아직 없는 묶음이야. 지금 열린 창으로 만들까?") && pc.desk->ran.empty());
        r = pc.approve(r);
        CHECK(has(pc.all(r), "1. 앱 · 메모장") && has(pc.approve(r).text, "저장했어") && pc.ctx.bundles.find("수학"));
        pc.say(".메모장 시작", {"launch|메모장"});
        CHECK(pc.model.calls == 1 && !has(pc.model.note, "work-environment"));                    // 저장한 묶음이 아니면 전과 같다
        pc.say(".볼륨 30");
        CHECK(pc.model.calls == 0 && count(pc.desk->ran, "volume.set 30") == 1);
    }
    {  // 보기·지우기·다시 저장. 앱을 다시 켜도(캐릭터를 바꿔도) 남고, 실행 중이던 것은 남지 않는다
        const auto file = fresh();
        {
            Pc pc(file);
            pc.approve(pc.say(".게임 모드 만들어 줘. 디스코드 켜고 볼륨 40", {"name|게임\nlaunch|디스코드\nvolume|40"}));
            pc.say(".게임 시작");
            CHECK(has(pc.all(pc.say(".묶음")), "게임: 앱 · 디스코드, 볼륨 40") && pc.model.calls == 0);
            ChatResult r = pc.say(".게임 모드 만들어 줘. 디스코드 켜고 볼륨 20", {"name|게임\nlaunch|디스코드\nvolume|20"});
            CHECK(has(pc.all(r), "바꿔 저장") && has(pc.approve(r).text, "저장했어") && pc.ctx.bundles.list().size() == 1 && pc.ctx.bundles.find("게임")->items[1].target == "20");
            // 만들기·다시 만들기 말 안의 "지우·없애"는 묶음을 지우라는 말이 아니다(R1-1). 저장한 묶음은 승인 전까지 그대로다
            pc.say(".게임 모드 다시 만들어 줘. 볼륨 지우고 디스코드만", {"name|게임\nlaunch|디스코드"});
            pc.say(".게임 모드 만들어 줘. 디스코드 켜고 쓸데없는 알림 없애 줘", {"name|게임\nlaunch|디스코드"});
            pc.say(".게임 묶음 저장해 줘, 볼륨은 삭제하고", {"name|게임\nlaunch|디스코드"});
            CHECK(pc.ctx.bundles.find("게임") && pc.ctx.bundles.find("게임")->items.size() == 2);
        }
        Pc again(file);
        CHECK(again.ctx.bundles.find("게임") && has(again.say(".게임 끝").text, "켜져 있는 '게임' 묶음이 없어"));
        CHECK(has(again.say(".게임 모드 지워 줘").text, "지웠어") && again.ctx.bundles.list().empty() && again.model.calls == 0);
    }
    {  // FW-06(Issue #157): 투명 모드와 이름이 같은 묶음. 새로 만들지 않고, 있던 묶음은 남으며, 투명 모드가 먼저이고, 지우는 방법은 한 번만 알린다
        const auto file = fresh();
        {
            Pc pc(file);
            pc.shots = {{"메모장", {10, 20, 810, 620}, false}};
            for (const char* in : {".투명 모드 만들어 줘. 메모장", "./fm 모드 만들어 줘. 메모장", ".지금 이대로 투명 모드로 저장해 줘", ".지금 이대로 /fm 모드로 저장해 줘", ".지금 이대로 /공부 모드로 저장해 줘", ".투명 모드"}) {
                const ChatResult r = pc.say(in, {"name|투명\nlaunch|메모장", "name|투명\nlaunch|메모장"});
                CHECK(r.taskJson.empty() && pc.ctx.bundles.list().empty());
            }
            CHECK(has(pc.say(".투명 모드").text, "투명 모드 켜 줘") && pc.model.calls == 0);
            std::string why;
            for (const char* name : {"투명", "/fm"}) CHECK(pc.ctx.bundles.put(bundles::Bundle{name, {bundles::Item{"volume", "20", "", {}}}}, why));
        }
        for (const char* name : {"투명", "/fm"}) {
            Pc pc(file); int asked = 0;
            pc.ctx.fm = [&](fm::Ask) { ++asked; return fm::Reply{fm::Outcome::On, "켰어"}; };
            ChatResult r = pc.say(name[0] == '/' ? "/fm 켜 줘" : "투명 모드 켜 줘");
            CHECK(asked == 1 && r.text == "켰어" && has(r.notice, "모드 지워 줘") && pc.desk->ran.empty() && pc.model.calls == 0);
            r = pc.say(".투명 모드 켜 줘"); CHECK(asked == 2 && r.notice.empty() && pc.ctx.bundles.list().size() == (name[0] == '/' ? 1u : 2u));
            // 알려 준 말 그대로 하면 실행되고 지워진다
            pc.say(std::string(".") + name + " 묶음 시작"); CHECK(asked == 2 && count(pc.desk->ran, "volume.set 20") == 1);
            CHECK(has(pc.say(std::string(".") + name + " 모드 지워 줘").text, "지웠어") && !pc.ctx.bundles.find(name) && asked == 2);
        }
    }
    {  // 점 없이 쓴 말(#175 바퀴 3): 저장한 이름의 묶음만 켜고 끝내고, 만들기는 `.` 명령처럼 저장하기 전에 묻는다
        Pc pc(fresh()); std::string why; CHECK(pc.ctx.bundles.put(bundles::Bundle{"회의", {bundles::Item{"volume", "20", "", {}}}}, why));
        pc.say("자, 이제 회의 모드 켜 줘"); CHECK(pc.model.calls == 0 && count(pc.desk->ran, "volume.set 20") == 1);
        CHECK(has(pc.say("회의 모드 꺼 줘").text, "회의") && pc.model.calls == 0);
        for (const char* q : {"회의 모드 켜 줘야 하나", "이따가 회의 모드 켜 줘", "회의 모드 켜지 마", "회의 모드 켰어", "팀장님이 회의 모드 켜 달래", "비행기 모드 켜 줘", "긴급 회의 모드 켜 줘"}) { pc.say(q); CHECK(count(pc.desk->ran, "volume.set 20") == 1); }
        pc.shots = {{"메모장", {10, 20, 810, 620}, false}};
        ChatResult r = pc.say("지금 켜 둔 창들을 주간 회의 모드로 저장해 줘"); CHECK(pc.model.calls == 0 && !r.taskJson.empty() && has(pc.all(r), "메모장") && pc.ctx.bundles.list().size() == 1);
        CHECK(nameIn("지금 이대로 회의 모드로 저장해 줘") == "회의" && nameIn("공부의 모드로 저장해 줘") == "공부");
        r = pc.say("집중 모드 만들어 줘. 볼륨 20", {"name|집중\nvolume|20"}); CHECK(!r.taskJson.empty() && !pc.ctx.bundles.find("집중")); CHECK(has(pc.approve(r).text, "저장했어") && pc.ctx.bundles.find("집중"));
        for (const char* q : {"게임을 이지 모드로 저장해 줘", "카메라 야간 모드로 저장해 줘", "집중 모드 만들어 줘", "집중 모드 지워 줘"}) CHECK(pc.say(q).taskJson.empty() && pc.ctx.bundles.list().size() == 2);
    }
    std::filesystem::remove_all(dir);
    std::printf(failures ? "bundle_tests: %d 실패\n" : "bundle_tests: 모두 통과\n", failures);
    return failures ? 1 : 0;
}
