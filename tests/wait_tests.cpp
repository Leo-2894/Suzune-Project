// 기다렸다가 이어서 하기(Issue #142 §4-1, A3-02). 조건 판정은 흉내 낸 폴더·프로세스·배터리·시계로만 본다. 실제 다운로드 폴더, 모델, 창, 소리 없음. 파일 이름은 모두 지어낸 것이다.
#include <array>
#include <cstdio>
#include <map>
#include "../src/commands.hpp"
#include "../src/appdesk.hpp"

static int failures = 0;
#define CHECK(c) do { if (!(c)) { std::printf("FAIL wait_tests.cpp:%d %s\n", __LINE__, #c); ++failures; } } while (0)
using namespace waits;

// 흉내 낸 PC. files 는 폴더 안의 이름 → (크기, 쓴 시각), busy 는 아직 쓰는 중인 파일(열 수 없음)
struct Fake : Probe {
    std::map<std::string, std::pair<unsigned long long, long long>> files;
    std::map<std::string, bool> busy;
    std::map<unsigned long, bool> up;
    int pct = -1;
    bool listed = true;
    bool list(const std::string&, std::vector<Entry>& out) override {
        if (!listed) return false;
        out.clear();
        for (const auto& [n, v] : files) out.push_back({n, v.first, v.second, false});
        return true;
    }
    bool idle(const std::string& path) override { const size_t s = path.find_last_of('\\'); return !busy[path.substr(s + 1)]; }
    bool alive(const Proc& p) override { return up[p.pid]; }
    int battery() override { return pct; }
    unsigned long long born(unsigned long pid) override { return up[pid] ? 7 : 0; }
};
static std::vector<Entry> snap(Fake& f) { std::vector<Entry> v; f.list("", v); return v; }
static Watch download(Fake& f, long long t, std::vector<std::string> watched) {
    Cond c; c.kind = Kind::Download; c.folder = "D:\\받은 파일"; c.watched = std::move(watched); c.before = snap(f);
    return Watch(c, t);
}

// 실행기 흉내: 무엇을 어떤 대상으로 했는지 적는다. 창 찾기는 이름에 "메모장"이 들면 창 둘(프로세스 둘), "크롬"이면 하나를 돌려준다
struct Desk : pc::Executor {
    std::vector<std::string> ran; bool playing = true;
    bool supports(pc::Action a) const override { using pc::Action; return a == Action::Focus || a == Action::Launch || a == Action::OpenFile || a == Action::OpenFolder || a == Action::VolumeSet || a == Action::Mute || a == Action::MediaNow || a == Action::MediaToggle; }
    pc::Found find(pc::Action a, const std::string& w) override {
        if (w.find("없는") != std::string::npos) return {pc::Failure::NoTarget, "그런 대상을 찾지 못했어.", {}};
        if (a == pc::Action::Focus && w.find("메모장") != std::string::npos) return {pc::Failure::None, "", {{"메모장 1", "notepad.exe", "가", 21, 1}, {"메모장 2", "notepad.exe", "나", 22, 2}}};
        if (a == pc::Action::Focus) return {pc::Failure::None, "", {{w, "chrome.exe", "다", 31, 3}}};
        if (a == pc::Action::Launch && w == "네이버") return {pc::Failure::None, "", {{w, "site:https://www.naver.com/", "", 0, 0}}};  // 정해 둔 사이트(pcwin)
        return {pc::Failure::None, "", {{w, w.find('\\') == std::string::npos ? "D:\\" + w : w, "", 0, 0}}};
    }
    pc::Done run(pc::Action a, const pc::Target& t) override {
        ran.push_back(std::string(pc::actionCode(a)) + " " + t.path);
        if (a == pc::Action::MediaNow) return {pc::Failure::None, playing ? "재생 중" : "멈춤"};
        if (a == pc::Action::MediaToggle) playing = !playing;
        return {pc::Failure::None, "했어"};
    }
};
struct Model : ChatProvider {
    std::vector<std::string> plans; int calls = 0;
    ChatResult reply(const std::string&) override { ++calls; return {true, "응."}; }
    std::string note;  // 마지막 결정 호출의 지시: 기다리기와 `.` 명령 중 어느 길로 갔는지 본다
    ChatResult decide(const std::string& n, const std::string&) override { note = n; const std::string p = plans.empty() ? std::string() : plans[std::min<size_t>(calls, plans.size() - 1)]; ++calls; return {true, p}; }
    void addContext(const std::string&, const std::string&) override {}
    void noteContext(const std::string&) override {}
};
struct Pc {  // 앱 한 번의 실행
    CommandContext ctx; Model model; std::shared_ptr<Desk> desk = std::make_shared<Desk>(); std::shared_ptr<Fake> f = std::make_shared<Fake>();
    long long now = 0; int powered = 0; bool off = false;
    Pc() {
        ctx.tasks.use(desk);
        ctx.waitMs = [this] { return now; };
        auto w = std::make_shared<CommandContext::WaitPc>();
        w->downloads = "D:\\받은 파일"; w->probe = f; w->power = [this](bool o) { ++powered; off = o; return true; };  // 가짜: 실제로 끄지 않는다
        ctx.waitPc = w;
    }
    ChatResult say(const std::string& in, std::vector<std::string> plans = {}) { model.plans = std::move(plans); model.calls = 0; return handleInput(model, ctx, in, VoiceNote{}); }
    WaitNews tick(long long t, bool full = false) { now = t; return waitTick(ctx, full); }
    ChatResult approve(const ChatResult& r, size_t pick) {
        const long long id = std::stoll(r.taskJson.substr(r.taskJson.find("\"id\":") + 5));
        return afterApproval(model, ctx, ctx.tasks.approve(id, pick));
    }
};
static bool has(const std::string& s, const std::string& w) { return s.find(w) != std::string::npos; }
static std::string all(const WaitNews& n) { std::string s; for (const auto& l : n.lines) s += l + "\n"; return s; }

int main() {
    {  // 크롬: 받는 중 표시가 사라지고, 완성된 파일의 크기가 두 번 같고 열 수 있을 때만 끝났다
        Fake f; f.files["보고서.zip.crdownload"] = {100, 1};
        Watch w = download(f, 0, {"보고서.zip.crdownload"});
        CHECK(w.check(f, 5000).state == State::Waiting);
        f.files["보고서.zip.crdownload"] = {900, 2};
        CHECK(w.check(f, 10000).state == State::Waiting);
        f.files.erase("보고서.zip.crdownload"); f.files["보고서.zip"] = {1000, 3};
        CHECK(w.check(f, 15000).state == State::Waiting);  // 처음 본 크기: 아직 모른다
        const Check c = w.check(f, 20000);
        CHECK(c.state == State::Met);
        CHECK(c.file == "D:\\받은 파일\\보고서.zip");
    }
    {  // 취소: 받는 중 파일이 완성된 파일 없이 사라지면 끝난 것이 아니라 멈춘 것이다. 잠깐은 이름 바꾸는 중일 수 있어 기다린다
        Fake f; f.files["영상.mp4.crdownload"] = {100, 1}; f.files["옛 파일.txt"] = {5, 0};
        Watch w = download(f, 0, {"영상.mp4.crdownload"});
        f.files.erase("영상.mp4.crdownload");
        CHECK(w.check(f, 5000).state == State::Waiting);
        CHECK(w.check(f, 10000).state == State::Waiting);
        CHECK(w.check(f, 16000).state == State::Stopped);
    }
    {  // 크기가 아직 변하는 중이거나, 다른 프로그램이 쓰고 있어 열 수 없으면 끝나지 않았다
        Fake f; f.files["큰파일.iso.part"] = {1, 1};
        Watch w = download(f, 0, {"큰파일.iso.part"});
        f.files.erase("큰파일.iso.part"); f.files["큰파일.iso"] = {10, 2};
        for (long long t = 5000; t <= 30000; t += 5000) { f.files["큰파일.iso"].first += 10; CHECK(w.check(f, t).state == State::Waiting); }
        f.busy["큰파일.iso"] = true;
        CHECK(w.check(f, 35000).state == State::Waiting);
        CHECK(w.check(f, 40000).state == State::Waiting);  // 크기는 같지만 아직 쓰는 중
        f.busy["큰파일.iso"] = false;
        CHECK(w.check(f, 45000).state == State::Met);
    }
    {  // 받는 중 파일의 이름이 바뀌면(크롬 "Unconfirmed 123.crdownload" → "사진.png.crdownload") 바뀐 것을 계속 지켜본다
        Fake f; f.files["Unconfirmed 123.crdownload"] = {1, 1};
        Watch w = download(f, 0, {"Unconfirmed 123.crdownload"});
        f.files.erase("Unconfirmed 123.crdownload"); f.files["사진.png.crdownload"] = {5, 2};
        for (long long t = 5000; t <= 30000; t += 5000) CHECK(w.check(f, t).state == State::Waiting);  // 10초가 지나도 멈춘 것이 아니다
        f.files.erase("사진.png.crdownload"); f.files["사진.png"] = {9, 3};
        CHECK(w.check(f, 35000).state == State::Waiting);
        const Check c = w.check(f, 40000);
        CHECK(c.state == State::Met);
        CHECK(c.file == "D:\\받은 파일\\사진.png");
    }
    {  // 이름을 못 정한 채 끝난 것: 받는 중 파일이 사라진 뒤 새로 생긴 파일이 끝난 파일이다. 전부터 있던 파일은 아니다
        Fake f; f.files["Unconfirmed 9.crdownload"] = {1, 1}; f.files["전부터.pdf"] = {7, 0};
        Watch w = download(f, 0, {"Unconfirmed 9.crdownload"});
        f.files.erase("Unconfirmed 9.crdownload"); f.files["새것.pdf"] = {8, 4};
        CHECK(w.check(f, 5000).state == State::Waiting);
        const Check c = w.check(f, 10000);
        CHECK(c.state == State::Met);
        CHECK(c.file == "D:\\받은 파일\\새것.pdf");
    }
    {  // 파이어폭스: 받는 동안 같은 이름의 빈 파일을 먼저 만들어 둔다. 빈 파일은 끝난 것이 아니고, 취소하면 둘 다 사라진다
        Fake f; f.files["음악.mp3"] = {0, 1}; f.files["음악.mp3.part"] = {50, 1};
        Watch w = download(f, 0, {"음악.mp3.part"});
        f.files.erase("음악.mp3.part");
        CHECK(w.check(f, 5000).state == State::Waiting);
        CHECK(w.check(f, 10000).state == State::Waiting);
        f.files.erase("음악.mp3");
        CHECK(w.check(f, 16000).state == State::Stopped);
        Fake g; g.files["음악.mp3"] = {0, 1}; g.files["음악.mp3.part"] = {50, 1};
        Watch v = download(g, 0, {"음악.mp3.part"});
        g.files.erase("음악.mp3.part"); g.files["음악.mp3"] = {80, 2};
        CHECK(v.check(g, 5000).state == State::Waiting);
        CHECK(v.check(g, 10000).state == State::Met);
    }
    {  // 폴더를 못 읽는 동안은 끝났다고도 멈췄다고도 하지 않는다
        Fake f; f.files["a.zip.crdownload"] = {1, 1};
        Watch w = download(f, 0, {"a.zip.crdownload"});
        f.listed = false; f.files.clear();
        for (long long t = 5000; t <= 60000; t += 5000) CHECK(w.check(f, t).state == State::Waiting);
    }
    const long long hour = 3600LL * 1000;
    {  // 12시간이 지나도록 끝나지 않으면 그만 기다린다. 끝났다고 하지 않는다
        Fake f; f.files["느린.zip.crdownload"] = {1, 1};
        Watch w = download(f, 0, {"느린.zip.crdownload"});
        CHECK(w.check(f, 12 * hour - 1).state == State::Waiting);
        CHECK(w.check(f, 12 * hour).state == State::Expired);
    }
    {  // 앱이 꺼짐: 고른 앱의 프로세스가 모두 끝나야 한다. 같은 번호를 다른 프로세스가 다시 써도 Probe 가 가린다
        Fake f; f.up[10] = f.up[11] = true;
        Cond c; c.kind = Kind::AppExit; c.procs = {{10, 1}, {11, 1}};
        Watch w(c, 0);
        CHECK(w.check(f, 5000).state == State::Waiting);
        f.up[10] = false;
        CHECK(w.check(f, 10000).state == State::Waiting);
        f.up[11] = false;
        CHECK(w.check(f, 15000).state == State::Met);
        Watch x(c, 0); f.up[10] = true;
        CHECK(x.check(f, 12 * hour).state == State::Expired);
    }
    {  // 폴더에 새 파일: 전부터 있던 것, 받는 중 표시, 오피스 임시 파일, 빈 파일은 아니다. 다 써진 뒤에만
        Fake f; f.files["원래.txt"] = {3, 0};
        Cond c; c.kind = Kind::NewFile; c.folder = "D:\\문서"; c.before = snap(f);
        Watch w(c, 0);
        f.files["원래.txt"] = {4, 9};  // 고친 것은 새 파일이 아니다
        f.files["~$보고서.docx"] = {1, 1}; f.files["새것.docx.part"] = {5, 1}; f.files["빈것.txt"] = {0, 1};
        for (long long t = 5000; t <= 30000; t += 5000) CHECK(w.check(f, t).state == State::Waiting);
        f.files["그림.png"] = {100, 5}; f.busy["그림.png"] = true;
        CHECK(w.check(f, 35000).state == State::Waiting);
        CHECK(w.check(f, 40000).state == State::Waiting);
        f.busy["그림.png"] = false;
        const Check k = w.check(f, 45000);
        CHECK(k.state == State::Met);
        CHECK(k.file == "D:\\문서\\그림.png");
    }
    {  // 배터리: 정한 %에 닿았을 때. 못 읽는 동안은 기다린다
        Fake f; f.pct = 50;
        Cond lo; lo.kind = Kind::Battery; lo.pct = 20; lo.below = true;
        Cond hi; hi.kind = Kind::Battery; hi.pct = 80; hi.below = false;
        Watch a(lo, 0), b(hi, 0);
        CHECK(a.check(f, 5000).state == State::Waiting); CHECK(b.check(f, 5000).state == State::Waiting);
        f.pct = -1;
        CHECK(a.check(f, 10000).state == State::Waiting); CHECK(b.check(f, 10000).state == State::Waiting);
        f.pct = 20;
        CHECK(a.check(f, 15000).state == State::Met); CHECK(b.check(f, 15000).state == State::Waiting);
        f.pct = 80;
        CHECK(b.check(f, 20000).state == State::Met);
    }
    {  // 모델 답 읽기: 조건 한 줄과 이어서 할 일 1~3개. 목록 밖의 일과 확인이 필요한 일은 만들지 않는다
        Plan p = parse("when|download|\nnotify|\nopen.folder|@wait");
        CHECK(!p.error && p.cannot.empty());
        CHECK(p.kind == Kind::Download && p.steps.size() == 2);
        CHECK(echo(p) == "다운로드가 끝나면 알려 주고 받은 파일의 폴더를 열게.");
        p = parse("when|app|메모장\nmute|");
        CHECK(!p.error && p.kind == Kind::AppExit && p.value == "메모장");
        CHECK(echo(p) == "메모장이 꺼지면 소리를 끌게.");
        p = parse("when|battery|20-\nnotify|충전기 꽂기\npc.sleep|");
        CHECK(!p.error && p.kind == Kind::Battery && p.value == "20-");
        CHECK(echo(p) == "배터리가 20% 이하가 되면 '충전기 꽂기'라고 알려 주고 PC를 절전 모드로 할게.");
        p = parse("when|file|문서\nopen.file|@wait\nvolume.set|30\nmedia.pause|");
        CHECK(!p.error && p.kind == Kind::NewFile);
        CHECK(echo(p) == "문서에 새 파일이 생기면 그 파일을 열고 볼륨을 30으로 하고 재생을 멈출게.");
        CHECK(parse("when|battery|80+\nlaunch|크롬\npc.off|").steps.size() == 2);
        // 형식 오류(한 번 다시 묻는다)
        CHECK(parse("").error);
        CHECK(parse("notify|\nwhen|download|").error);           // 조건이 첫 줄이 아니다
        CHECK(parse("when|download|").error);                     // 이어서 할 일이 없다
        CHECK(parse("when|app|\nnotify|").error);                 // 앱 이름이 없다
        CHECK(parse("when|battery|120-\nnotify|").error);         // 0~100 밖
        CHECK(parse("when|battery|20\nnotify|").error);           // 방향이 없다
        CHECK(parse("when|download|\nvolume.set|abc").error);
        CHECK(parse("when|download|\nopen.file|").error);         // 대상이 필요한 일
        CHECK(parse("when|app|크롬\nopen.file|@wait").error);    // 앱이 꺼짐에는 받은 파일이 없다
        CHECK(parse("when|download|\nnotify|\nfoo").error);
        // 못 하는 일: 이유를 말하고 만들지 않는다
        CHECK(!parse("none|시각은 알림으로 맞춰 줘").cannot.empty());
        CHECK(!parse("when|download|\nfile.move|@wait > 문서").cannot.empty());  // 확인이 필요한 일
        CHECK(!parse("when|download|\nwindow.close|크롬").cannot.empty());
        CHECK(!parse("when|download|\nnotify|\nmute|\nlaunch|크롬\nmedia.pause|").cannot.empty());  // 4개
        CHECK(!parse("when|download|\npc.sleep|\npc.off|").cannot.empty());  // 끄기는 하나만
        CHECK(!parse("when|download|\npc.off|\nnotify|").cannot.empty());  // 끈 뒤에는 할 수 없다
    }
    {  // 기다리는 것 목록: 동시에 5개, 조건마다 한 번만 실행, 번호로 취소. 앱을 다시 켜면(새 목록) 비어 있다
        Fake f; f.up[1] = f.up[2] = f.up[3] = f.up[4] = f.up[5] = f.up[6] = true;
        Book book;
        auto app = [](unsigned long pid) { Cond c; c.kind = Kind::AppExit; c.procs = {{pid, 1}}; return c; };
        std::vector<int> ids;
        for (unsigned long i = 1; i <= 5; ++i) { std::string why; const int id = book.add(app(i), {{"notify", ""}}, "앱" + std::to_string(i) + "이 꺼지면 알려 줄게.", 0, why); CHECK(id > 0 && why.empty()); ids.push_back(id); }
        std::string why;
        CHECK(book.add(app(6), {{"notify", ""}}, "x", 0, why) == 0);
        CHECK(why.find("5개") != std::string::npos);
        CHECK(book.list().size() == 5);
        CHECK(book.cancel(ids[1]));
        CHECK(!book.cancel(ids[1]));   // 이미 없다
        CHECK(!book.cancel(99));
        CHECK(book.list().size() == 4);
        f.up[1] = false; f.up[2] = false;  // 2번은 취소했으니 실행하지 않는다
        std::vector<Fired> fired = book.tick(f, 5000);
        CHECK(fired.size() == 1 && fired[0].id == ids[0] && fired[0].check.state == State::Met && fired[0].steps.size() == 1);
        CHECK(book.tick(f, 10000).empty());  // 한 번만
        CHECK(book.list().size() == 3);
        fired = book.tick(f, 12 * hour);
        CHECK(fired.size() == 3);
        for (const Fired& x : fired) CHECK(x.check.state == State::Expired);
        CHECK(book.list().empty());
        Book again;  // 앱을 다시 켬: 메모리에만 있었으니 아무것도 남지 않는다
        f.up[3] = false;
        CHECK(again.list().empty() && again.tick(f, 20000).empty());
    }
    {  // 만들기(결정 1회) → 되말하기 → 끝나면 알리고 받은 파일의 폴더를 연다. 때가 되었을 때 모델 호출 0
        Pc pc; pc.f->files["보고서.zip.crdownload"] = {10, 1};
        const ChatResult r = pc.say(".다운로드 끝나면 알려 주고 폴더 열어 줘", {"when|download|\nnotify|\nopen.folder|@wait"});
        CHECK(pc.model.calls == 1);
        CHECK(has(r.text, "다운로드가 끝나면 알려 주고 받은 파일의 폴더를 열게.") && has(r.text, "앱을 끄면"));
        CHECK(pc.ctx.waits.list().size() == 1);
        pc.model.calls = 0;
        CHECK(pc.tick(5000).lines.empty());
        pc.f->files.erase("보고서.zip.crdownload"); pc.f->files["보고서.zip"] = {20, 2};
        CHECK(pc.tick(10000).lines.empty());
        const std::string got = all(pc.tick(15000));
        CHECK(has(got, "다운로드가 끝났어: 보고서.zip") && has(got, "✓ 알림"));
        CHECK(pc.desk->ran.size() == 1 && pc.desk->ran[0] == "open.folder D:\\받은 파일");
        CHECK(pc.model.calls == 0);
        CHECK(pc.ctx.waits.list().empty() && pc.tick(20000).lines.empty());  // 한 번만
    }
    {  // 받는 중인 게 없으면 만들지 않는다
        Pc pc; pc.f->files["끝난것.zip"] = {10, 1};
        const ChatResult r = pc.say(".다운로드 끝나면 알려 줘", {"when|download|\nnotify|"});
        CHECK(has(r.text, "지금 받는 중인 게 안 보여") && pc.ctx.waits.list().empty());
    }
    {  // 취소된 다운로드: 받다가 멈춘 것 같다고 알리고 할 일은 하지 않는다
        Pc pc; pc.f->files["a.zip.crdownload"] = {10, 1};
        pc.say(".다운 끝나면 그 파일 열어", {"when|download|\nopen.file|@wait"});
        pc.f->files.clear();
        CHECK(pc.tick(5000).lines.empty());
        const std::string got = all(pc.tick(16000));
        CHECK(has(got, "받다가 멈춘 것 같아") && pc.desk->ran.empty());
    }
    {  // 받는 중인 것이 둘이면 고르게 한다. 고른 것만 지켜본다
        Pc pc; pc.f->files["가.zip.crdownload"] = {1, 1}; pc.f->files["나.zip.crdownload"] = {1, 1};
        const ChatResult r = pc.say(".다운로드 끝나면 알려 줘", {"when|download|\nnotify|"});
        CHECK(!r.taskJson.empty() && pc.ctx.waits.list().empty());
        const ChatResult a = pc.approve(r, 1);
        CHECK(has(a.text, "다운로드가 끝나면") && pc.ctx.waits.list().size() == 1);
        pc.f->files.erase("가.zip.crdownload"); pc.f->files["가.zip"] = {5, 2};
        pc.tick(5000);
        CHECK(pc.tick(10000).lines.empty() && pc.tick(20000).lines.empty());  // 가.zip 은 고르지 않았다
    }
    {  // 형식 오류는 한 번만 다시 묻는다(결정 최대 2회)
        Pc pc; pc.f->files["a.zip.crdownload"] = {1, 1};
        pc.say(".다운로드 끝나면 알려 줘", {"엉뚱한 답", "when|download|\nnotify|"});
        CHECK(pc.model.calls == 2 && pc.ctx.waits.list().size() == 1);
        Pc q; q.f->files["a.zip.crdownload"] = {1, 1};
        const ChatResult r = q.say(".다운로드 끝나면 알려 줘", {"엉뚱한 답"});
        CHECK(q.model.calls == 2 && q.ctx.waits.list().empty() && has(r.text, "만들지 않았어"));
    }
    {  // 사용자 입력에 없는 대상(모델이 지어낸 앱)은 받지 않는다. 확인이 필요한 일도
        Pc pc; pc.f->files["a.zip.crdownload"] = {1, 1};
        CHECK(has(pc.say(".다운로드 끝나면 메모장 켜 줘", {"when|download|\nlaunch|크롬"}).text, "부탁에 없는 대상"));
        CHECK(has(pc.say(".다운로드 끝나면 네이버랑 사설 토토 사이트 켜 줘", {"when|download|\nlaunch|네이버"}).text, "그런 곳은 가지 않아"));  // #144 R3-1
        CHECK(has(pc.say(".다운로드 끝나면 바탕화면으로 옮겨 줘", {"when|download|\nfile.move|@wait > 바탕화면"}).text, "확인이 필요한 일"));
        CHECK(pc.ctx.waits.list().empty() && pc.desk->ran.empty());
    }
    {  // 앱이 꺼짐: 창이 다른 프로세스 둘이면 고르게 하고, 고른 것이 꺼지면 한다
        Pc pc; pc.f->up[21] = pc.f->up[22] = true;
        const ChatResult r = pc.say(".메모장 꺼지면 음소거해 줘", {"when|app|메모장\nmute|"});
        CHECK(!r.taskJson.empty());
        pc.approve(r, 0);
        pc.f->up[22] = false;
        CHECK(pc.tick(5000).lines.empty());
        pc.f->up[21] = false;
        CHECK(has(all(pc.tick(10000)), "기다리던 앱이 꺼졌어") && pc.desk->ran.size() == 1 && has(pc.desk->ran[0], "mute"));
    }
    {  // PC 끄기: 만들 때 한 번 승인, 때가 되면 60초 세기, 취소하면 끄지 않는다. 가짜 실행기로만
        Pc pc; pc.f->up[31] = true;
        const ChatResult r = pc.say(".크롬 꺼지면 PC 꺼 줘", {"when|app|크롬\npc.off|"});
        CHECK(!r.taskJson.empty() && pc.ctx.waits.list().empty());
        pc.approve(r, 0);
        CHECK(pc.ctx.waits.list().size() == 1);
        pc.f->up[31] = false;
        WaitNews n = pc.tick(5000);
        CHECK(has(all(n), "60초 뒤 PC를 끌게") && has(n.power, "\"left\":60"));
        CHECK(has(pc.tick(35000).power, "\"left\":30") && pc.powered == 0);
        CHECK(has(cancelPower(pc.ctx, 1), "취소했어"));
        CHECK(pc.tick(70000).power.empty() && pc.powered == 0);
        Pc q; q.f->up[31] = true;
        q.approve(q.say(".크롬 꺼지면 PC 꺼 줘", {"when|app|크롬\npc.off|"}), 0);
        q.f->up[31] = false; q.tick(5000);
        CHECK(q.tick(64000).power.size() > 0 && q.powered == 0);
        CHECK(has(all(q.tick(65000)), "PC를 끄라고 Windows에 요청했어") && q.powered == 1 && q.off);
        Pc z; z.f->up[31] = true;  // 승인하지 않으면 만들지 않는다
        const ChatResult c = z.say(".크롬 꺼지면 PC 꺼 줘", {"when|app|크롬\npc.off|"});
        afterApproval(z.model, z.ctx, z.ctx.tasks.cancel(std::stoll(c.taskJson.substr(c.taskJson.find("\"id\":") + 5))));
        CHECK(z.ctx.waits.list().empty());
    }
    {  // 전체 화면이면 창을 여는 일은 끝난 뒤에, 소리는 바로
        Pc pc; pc.f->files["c.zip.crdownload"] = {1, 1};
        pc.say(".다운로드 끝나면 볼륨 20으로 하고 그 파일 열어 줘", {"when|download|\nvolume.set|20\nopen.file|@wait"});
        pc.f->files.clear(); pc.f->files["c.zip"] = {3, 3};
        pc.tick(5000, true);
        CHECK(has(all(pc.tick(10000, true)), "전체 화면이 끝나면"));
        CHECK(pc.desk->ran.size() == 1 && has(pc.desk->ran[0], "volume.set"));
        CHECK(pc.tick(15000, true).lines.empty());
        CHECK(has(all(pc.tick(20000, false)), "미뤄 둔 일") && pc.desk->ran.size() == 2 && pc.desk->ran[1] == "open.file D:\\받은 파일\\c.zip");
    }
    {  // 앱별 재생이 되는 실행기(#144 v18 §6-2): 때를 말한 앱이 아니라 할 일의 앱을 멈춘다
        for (const auto& c : std::vector<std::array<const char*, 3>>{{"크롬 꺼지면 노래 멈춰", "", "재생 spotify.exe 멈춤"}, {"다운로드 끝나면 크롬 멈춰", "크롬", "재생 chrome 멈춤"}, {"크롬 꺼지면 소리 줄여", "", "전체 볼륨 40"}}) {
            Pc pc; auto fake = std::make_shared<appdesk::Fake>(); CHECK(fake->load("재생\tSpotify\tSpotify.exe\t재생\t100\t0\t300\t1\t1\n재생\tGoogle Chrome\tChrome\t재생\t600\t0\t1200\t1\t0\n소리\t스피커\tGoogle Chrome\tchrome.exe\t-\t80\t0\t1\n").empty());
            pc.ctx.tasks.use(appdesk::wrap(nullptr, fake)); const bool sound = std::string(c[2]).rfind("전체", 0) == 0;
            const std::string line = waitStep(pc.ctx, {sound ? "volume.down" : "media.pause", c[1]}, "", c[0]);
            CHECK(line.rfind("✗", 0) != 0 && fake->log() == c[2]);
        }
    }
    {  // 재생 멈춤: 재생 중일 때만 누른다
        Pc pc; pc.f->pct = 50;
        pc.say(".배터리 20 이하로 떨어지면 노래 멈춰", {"when|battery|20-\nmedia.pause|"});
        pc.f->pct = 19;
        pc.tick(5000);
        CHECK(!pc.desk->playing);
        Pc q; q.f->pct = 50; q.desk->playing = false;
        q.say(".배터리 20 이하로 떨어지면 노래 멈춰", {"when|battery|20-\nmedia.pause|"});
        q.f->pct = 10;
        CHECK(has(all(q.tick(5000)), "이미 멈춰") && !q.desk->playing);
        CHECK(has(q.say(".배터리 60 이하 되면 알려 줘", {"when|battery|60-\nnotify|"}).text, "이미 10%"));
    }
    {  // `.기다리는 것` 보기와 취소는 모델을 부르지 않는다. 기다리기가 아닌 `.` 명령은 전과 같다
        Pc pc; pc.f->files["a.zip.crdownload"] = {1, 1}; pc.f->pct = 50;
        pc.say(".다운로드 끝나면 알려 줘", {"when|download|\nnotify|"});
        pc.say(".배터리 90까지 차면 알려 줘", {"when|battery|90+\nnotify|"});
        ChatResult r = pc.say(".기다리는 것");
        CHECK(pc.model.calls == 0 && has(r.notice, "1번 · 다운로드가 끝나면") && has(r.notice, "2번 · 배터리가 90%까지 차면"));
        r = pc.say(".기다리는 것 취소 1");
        CHECK(pc.model.calls == 0 && has(r.text, "1번 기다리기를 취소했어") && pc.ctx.waits.list().size() == 1);
        CHECK(has(pc.say(".기다리는 것 취소 7").text, "목록에 없어"));
        CHECK(has(pc.say(".기다리는 것 다 취소").text, "1개를 모두 취소") && pc.ctx.waits.list().empty());
        pc.say(".볼륨 30");
        CHECK(pc.model.calls == 0 && pc.desk->ran.size() == 1 && has(pc.desk->ran[0], "volume.set"));
    }
    {  // 앱을 다시 켜면 기다리던 것이 없다
        Pc pc; pc.f->files["a.zip.crdownload"] = {1, 1};
        pc.say(".다운로드 끝나면 알려 줘", {"when|download|\nnotify|"});
        Pc again; again.f = pc.f; again.ctx.waitPc->probe = pc.f;
        pc.f->files.clear(); pc.f->files["a.zip"] = {2, 2};
        again.tick(5000);
        CHECK(again.tick(10000).lines.empty() && has(again.say(".기다리는 것").text, "없어"));
    }
    {  // 시각을 말한 부탁은 전처럼 `.` 명령 결정(알림·할 일)으로 간다(PR #150 R1-1). 시각 없는 기다리기 부탁은 그대로 기다리기다
        for (const char* in : {".40분 뒤 세탁기 끝나면 알려 줘", ".3시에 수업 끝나면 알려 줘", ".매일 밤 10시에 일 끝나면 약 먹었는지 챙겨 줘",
                               ".오후 2시 반에 회의 끝나면 알려 줘", ".한 시간 뒤에 게임 끝나면 알려 줘", ".세시에 다운로드 끝나면 알려 줘",
                               ".30초 뒤에 크롬 꺼지면 알려 줘", ".내일 아침에 다운 끝나면 알려 줘", ".매일 메모장 꺼지면 알려 줘", ".12월 25일에 수업 끝나면 알려 줘"}) {
            CHECK(!waits::asks(in));
            Pc pc; pc.f->files["a.zip.crdownload"] = {1, 1};
            pc.say(in, {"none|x"});
            CHECK(pc.model.calls >= 1 && pc.model.note != waits::instruction() && pc.ctx.waits.list().empty());
        }
        for (const char* in : {".다운로드 끝나면 알려 줘", ".다운받는 거 끝나면 받은 파일 실행해 주고 알려 줘", ".크롬 닫히면 볼륨 20으로 낮춰 줘",
                               ".게임 끝나면, 아 그러니까 스팀 꺼지면 디스코드 켜 줘", ".문서 폴더에 새 파일 생기면 알려 줘", ".배터리 20% 이하로 떨어지면 알려 줘",
                               ".배터리 10퍼 남으면 볼륨 내리고 절전해 줘", ".다운로드 끝나면 그 파일 지워 줘", ".파워포인트 꺼지면 노래 멈추고 PC 절전해 줘",
                               ".사진 폴더에 새 파일 저장되면 그 폴더 열어 줘", ".다시 다운 끝나면 알려 줘"})
            CHECK(waits::asks(in));
    }
    // ---- 끄기, 절전, 잠그기와 "10분 뒤에"(#175 바퀴 2). 모델 호출 0 ----
    {   // 말 전체를 알아들었을 때만 답한다
        const auto got = [](const char* in, int now = 9 * 3600) { const later::Order o = later::read(in, "미도리", now); std::string s = o.ok ? std::to_string(o.afterMs / 1000) + (o.tooLong ? "!" : "") : "-"; for (const auto& x : o.steps) s += " " + x.action + (x.words.empty() ? "" : "=" + x.words); return s; };
        CHECK(got("컴퓨터 좀 꺼 줘") == "0 pc.off" && got("미도리야, 노트북 종료해 주실 수 있나요?") == "0 pc.off" && got("PC 절전 모드로 바꿔 줘") == "0 pc.sleep" && got("금방 올 테니까 화면 잠가 줘") == "0 pc.lock");
        CHECK(got("열두 분 뒤에 컴퓨터 꺼 줘") == "-" && got("십이 분 뒤에 컴퓨터 꺼 줘") == "720 pc.off" && got("소리 두 시간 반 뒤에 45로 낮춰 줘") == "9000 volume.set=45" && got("20분 있다가 음악 끄고 컴퓨터 재워 줘") == "1200 media.pause pc.sleep");
        CHECK(got("1분 30초 뒤에 음소거해 줘") == "90 mute" && got("13시간 뒤에 컴퓨터 꺼 줘") == "46800! pc.off" && got("5분 뒤에 컴퓨터 끄고 소리 줄여 줘") == "-");
        CHECK(got("오후 3시에 컴퓨터 꺼 줘") == "21600 pc.off" && got("11시 반에 화면 잠가 줘") == "9000 pc.lock" && got("8시에 컴퓨터 꺼 줘") == "39600 pc.off" && got("밤 11시에 컴퓨터 꺼 줘", 22 * 3600) == "3600 pc.off" && got("새벽 1시에 컴퓨터 꺼 줘", 23 * 3600) == "7200 pc.off" && got("3시에 컴퓨터 꺼 줘", -1) == "-");
        CHECK(later::read("밤 11시 20분에 PC 꺼 줘", "", 22 * 3600).when == "오후 11시 20분에" && later::read("12시에 PC 꺼 줘", "", 9 * 3600).when == "오후 12시에" && later::read("한 시간 반 뒤에 PC 꺼 줘").when == "1시간 30분 뒤에");
        for (const char* no : {"컴퓨터 끄지 말아 줘", "화면 잠가 줘 아 됐어", "형이 컴퓨터 끄래", "형이 한 시간 뒤에 꺼 달라고 했어", "나 어제 컴퓨터 꺼 줬는데", "컴퓨터 꺼?", "컴퓨터 꺼도 될까", "화면 잠그는 법", "보일러 10분 뒤에 꺼 줘", "거실 컴퓨터 꺼 줘",
                               "10분 뒤에 컴퓨터 끄라고 알려 줘", "15분 뒤에 볼륨 20?", "'화면 잠가 줘'가 일본어로 뭐야", "모레 3시에 컴퓨터 꺼 줘", "5분마다 소리 줄여 줘", "5분 뒤에 아니 10분 뒤에 컴퓨터 꺼 줘", "10분 뒤에 볼륨 130으로 해 줘", "소리 줄여 줘", ""}) CHECK(got(no) == "-");
        // 묻는 말, 버릇, 남이 한다는 말은 시킨 말이 아니다. "몇 분 뒤에"도 같다(#175)
        for (const char* lead : {"어떻게 ", "이렇게 ", "왜 ", "뭐 하려고 ", "어디 가는데 ", "누가 보는데 ", "뭐 하게 ", "나는 늘 남이 못 보게 ", "나는 남이 볼 거니까 ", "저는 졸려 ", "시숙은 애들이 만지니까 ", "누구는 못 보게 ", "우리 이모는 피곤해 ", "정우 애들이 못 보게 ", "처제가 남이 못 보게 ", "막내가 자려고 ", "요즘은 애들이 보니까 ", "항상 남이 못 보게 ", "회사 규칙이라서 ", "점심에는 사람이 많은데 ", "보통 자리 비울 거니까 ", "친구가 아무도 못 보게 ", "습관이라서 "})
            for (const char* e : {"화면 잠가", "화면 잠가요", "10분 뒤에 볼륨 줄여", "10분 뒤에 음악 꺼", "한 시간 뒤에 화면 잠가"}) if (got((std::string(lead) + e).c_str()) != "-") { std::printf("FAIL 시킨 말 아님 %s%s\n", lead, e); ++failures; }
        for (const char* lead : {"어떻게 ", "왜 ", "나는 늘 남이 못 보게 ", "시숙은 애들이 만지니까 ", "처제가 남이 못 보게 ", "우리 이모는 피곤해 "}) CHECK(got((std::string(lead) + "화면 잠가 줘").c_str()) == "-");
        for (const char* lead : {"잠깐 나갔다 올게 ", "남이 못 보게 ", "누가 못 보게 ", "누가 볼지도 모르니까 ", "애들이 만지니까 ", "자리 비우니까 ", "나 이제 자려고 ", "오늘은 그만할 거니까 ", "미도리야 졸려 ", "엄마가 오니까 ", "언제 올지 모르니까 ", "보는 사람이 있으니까 "})
            for (const char* e : {"화면 잠가 줘", "화면 잠가", "10분 뒤에 볼륨 줄여 줘"}) if (got((std::string(lead) + e).c_str()) == "-") { std::printf("FAIL 시킨 말 %s%s\n", lead, e); ++failures; }
        CHECK(got("나는 이제 나갈 거니까 화면 잠가 줘") == "0 pc.lock" && got("어디 좀 갔다 올 건데 화면 잠가 줘") == "0 pc.lock");
        for (const char* t : {"이따가 컴퓨터 꺼 줘", "밥 다 되면 컴퓨터 꺼 줘", "30분쯤 뒤 자동으로 꺼지게", "내일 꺼 줘"}) CHECK(later::timed(t));
        for (const char* t : {"컴퓨터 꺼 줘", "이 분위기에 컴퓨터 꺼 줘", "화면 잠가 줘"}) CHECK(!later::timed(t));
    }
    struct Power {  // 앱과 같은 순서로 실행기를 끼운다. 잠그기도 끄기도 가짜다
        Pc pc; int locks = 0; bool sticks = true;
        Power() { pc.ctx.waitPc->lock = [this] { ++locks; return sticks; }; pc.ctx.tasks.use(std::make_shared<PowerExecutor>(pc.desk, pc.ctx)); }
    };
    for (const char* dot : {".", ""}) {
        const std::string d = dot;
        {   // 잠그기는 바로 한다. 시키지 않은 말, 거둔 말, 남의 말이면 앱이 먼저 하지 않는다
            Power p; const ChatResult r = p.pc.say(d + "화면 잠가 줘"); CHECK(p.locks == 1 && p.pc.model.calls == 0 && r.taskJson.empty() && has(r.text, "화면을 잠갔어"));
            p.sticks = false; CHECK(has(p.pc.say(d + "컴퓨터 잠가 줘").text, "못 잠갔어") && p.locks == 2);
            for (const char* no : {"어떻게 화면 잠가", "나는 늘 남이 못 보게 화면 잠가", "시숙은 애들이 만지니까 화면 잠가", "처제가 자려고 화면 잠가"}) for (const char* plan : {"pc.lock|", "none|x"}) { const size_t waits = p.pc.ctx.waits.list().size(); p.pc.say(d + no, {plan}); if (d.empty()) CHECK(p.locks == 2); p.pc.say(d + "나는 늘 졸려 10분 뒤에 볼륨 줄여", {"none|x"}); CHECK(p.pc.ctx.waits.list().size() == waits); }
            p.locks = 2;
            for (const char* no : {"화면 잠그지 마", "화면 잠가 줘 아니다 됐어", "누나가 화면 잠가 달래", "아까 화면 잠갔어"}) p.pc.say(d + no, {"none|x"});
            CHECK(p.locks == 2);
        }
        {   // 끄기는 늘 승인받고, 승인한 뒤에도 60초를 센다. 그사이 취소할 수 있다
            Power p; ChatResult r = p.pc.say(d + "컴퓨터 꺼 줘"); CHECK(p.pc.model.calls == 0 && !r.taskJson.empty() && !p.pc.ctx.powerCount && has(r.text, "PC를 끌까?"));
            CHECK(has(p.pc.approve(r, 0).text, "60초 뒤에 PC를 끌게") && p.pc.ctx.powerCount && p.pc.tick(59000).power != "" && p.pc.powered == 0);
            cancelPower(p.pc.ctx, p.pc.ctx.powerCount->id); p.pc.tick(70000); CHECK(p.pc.powered == 0);
            r = p.pc.say(d + "PC 절전 모드로 해 줘"); p.pc.approve(r, 0); p.pc.tick(131000); CHECK(p.pc.powered == 1 && !p.pc.off);
            r = p.pc.say(d + "노트북 꺼 줘"); p.pc.ctx.tasks.expire(); p.pc.tick(900000); CHECK(p.pc.powered == 1);  // 승인하지 않으면 끄지 않는다
        }
        {   // 때를 말한 일: 소리는 바로 기다리고, 끄기는 승인한 뒤에 기다린다. 때는 부탁한 때부터 센다
            Power p; ChatResult r = p.pc.say(d + "3분 뒤에 볼륨 25로 줄여 줘"); CHECK(p.pc.model.calls == 0 && r.taskJson.empty() && has(r.text, "3분 뒤에 볼륨을 25로 할게.") && p.pc.desk->ran.empty());
            p.pc.tick(179000); CHECK(p.pc.desk->ran.empty()); p.pc.tick(180000); CHECK(p.pc.desk->ran.size() == 1 && has(p.pc.desk->ran[0], "volume.set") && has(p.pc.desk->ran[0], "25")); p.pc.tick(400000); CHECK(p.pc.desk->ran.size() == 1);
            r = p.pc.say(d + "10분 뒤에 컴퓨터 꺼 줘"); CHECK(!r.taskJson.empty() && p.pc.ctx.waits.list().empty()); p.pc.now += 30000; p.pc.approve(r, 0); CHECK(p.pc.ctx.waits.list().size() == 1);
            p.pc.tick(999000); CHECK(!p.pc.ctx.powerCount); p.pc.tick(1000000); CHECK(p.pc.ctx.powerCount && p.pc.powered == 0); p.pc.tick(1060000); CHECK(p.pc.powered == 1 && p.pc.off);
            p.pc.say(d + "2분 뒤에 소리 끄고 화면 잠가 줘"); p.pc.tick(1180000); CHECK(p.locks == 1 && has(p.pc.desk->ran.back(), "mute"));
            p.pc.say(d + "1분 뒤에 소리 꺼 줘"); CHECK(has(p.pc.say(".기다리는 것 다 취소").text, "1개") ); const size_t was = p.pc.desk->ran.size(); p.pc.tick(9000000); CHECK(p.pc.desk->ran.size() == was);
            CHECK(has(p.pc.say(d + "20시간 뒤에 컴퓨터 꺼 줘").text, "12시간 안") && p.pc.ctx.waits.list().empty());
        }
    }
    {   // 모델이 낸 끄기와 잠그기: 때를 빠뜨렸으면 하지 않고, 모르는 말이면 묻는다
        Power p; const ChatResult r = p.pc.say(".밥 다 되면 컴퓨터 꺼", {"pc.off|"}); CHECK(r.taskJson.empty() && has(r.text, "30분 뒤에 컴퓨터 꺼 줘"));
        CHECK(has(p.pc.say(".이따가 노래 멈추고 화면 잠가", {"media.pause|\npc.lock|"}).text, "30분 뒤에") && p.locks == 0 && p.pc.desk->ran.empty());
        const pc::Task t = p.pc.ctx.tasks.propose("pc.lock", "", "자리 비우니까 누가 못 보게 해 줘", false); CHECK(t.status == pc::Status::Pending && p.locks == 0);
        const pc::Task off = p.pc.ctx.tasks.propose("pc.off", "", "컴퓨터 꺼 줘", true); CHECK(off.status == pc::Status::Pending && !p.pc.ctx.powerCount);  // 자료가 시킨 끄기도 묻는다
        CHECK(p.pc.ctx.tasks.propose("pc.off", "", "컴퓨터 꺼 줘", false, false, true, true).status == pc::Status::Pending);  // 승인한 계획 안에서도 다시 묻는다
        Pc plain; plain.say("화면 잠가 줘"); CHECK(plain.model.calls == 1);  // 잠글 수 없는 실행이면 전에 가던 길
    }
    std::printf(failures ? "wait_tests: %d 실패\n" : "wait_tests: 모두 통과\n", failures);
    return failures ? 1 : 0;
}
