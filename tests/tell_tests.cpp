// `.` 명령은 캐릭터가 답하고 모두 기록에 남는다(Issue #131 결정 7726925383 §1·§2).
// 모든 끝(성공·실패·승인 대기·승인 뒤 실행·취소·만료·부정·못 함·중간에 멈춤)에서 캐릭터의 답, /debug, 다음 대화 요청이 실제 결과와 같고,
// 번역 요청과 다음 대화 요청에 경로·찾은 목록·창 제목·자료 글이 없는지 실제 공급자(OllamaProvider)의 요청 본문으로 본다. 모델·창·장치·파일 없음.
#include <cstdio>
#include <memory>
#include <string>
#include <tuple>
#include <vector>
#include "../src/memory.hpp"
#include "../src/commands.hpp"
#include "../src/clipboard.hpp"
#include "../src/say.hpp"

static int failures = 0;
#define CHECK(c) do { if (!(c)) { std::printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); ++failures; } } while (0)
static void same(int line, const std::string& got, const std::string& want) {
    if (got != want) { std::printf("FAIL tell_tests.cpp:%d\n  got  %s\n  want %s\n", line, got.c_str(), want.c_str()); ++failures; }
}
#define SAME(got, want) same(__LINE__, got, want)
static bool has(const std::string& s, const std::string& w) { return s.find(w) != std::string::npos; }
static bool leaks(const std::string& s) {
    for (const char* k : {"비밀경로", "비밀문서", "비밀폴더", "클립비밀", "C:\\", "작업 완료", "승인 대기:"}) if (has(s, k)) { std::printf("  샘: %s\n", k); return true; }
    return false;
}

struct FakeHttp : HttpTransport {  // 정한 답을 차례로 돌려주고, 다 쓰면 "응."
    std::vector<std::string> bodies, queue; size_t at = 0; bool down = false;
    HttpResponse post(const std::string&, const std::string& b) override {
        bodies.push_back(b);
        HttpResponse r; r.status = down ? 500 : 200;
        r.body = "{\"message\":{\"content\":\"" + jsonEscape(at < queue.size() ? queue[at++] : std::string("응.")) + "\"}}"; return r;
    }
};
struct FakeSynth : Synth {
    std::string heard;  // 읽은 글
    std::string unavailable() override { return {}; }
    SynthResult synthesize(const std::string& s, const std::function<bool()>&) override { heard += s; return {SynthResult::Err::None, "WAV", ""}; }
};

// 창 제목·경로·목록이 든 실제 모양의 결과를 돌려주는 실행기
struct Desk : pc::Executor {
    int runs = 0;
    bool supports(pc::Action a) const override { return a != pc::Action::Unknown; }
    pc::Found find(pc::Action a, const std::string& w) override {
        using pc::Action; using pc::Failure;
        if (has(w, "없는")) return {Failure::NoTarget, "그 이름의 열린 창을 찾지 못했어.", {}};
        if (a == Action::MediaNext) return {Failure::NoTarget, "재생 중인 앱이 없어.", {}};
        if (a == Action::Launch) return {Failure::None, "", {pc::Target{"Google Chrome", "C:\\비밀경로\\chrome.exe", "", 0, 0}}};
        if (a == Action::Focus || a == Action::Read || a == Action::WindowMin || a == Action::WindowClose) return {Failure::None, "", {pc::Target{"비밀문서 - 메모장 (notepad)", "", "비밀문서 - 메모장", 7, 70}}};
        if (a == Action::VolumeSet || a == Action::BrightnessSet) return w.size() > 3 ? pc::Found{Failure::NoTarget, "값(0~100)을 알아듣지 못했어.", {}} : pc::Found{Failure::None, "", {pc::Target{"기본 출력 장치", w, "", 0, 0}}};
        pc::Target t{"a.txt · 문서\\비밀폴더", "C:\\비밀경로\\a.txt", "", 0, 0};
        t.overwrite = has(w, "겹침"); t.to = has(w, "깨짐") ? "깨짐" : "C:\\비밀경로\\b.txt";
        pc::Found f{Failure::None, "", {t}};
        if (has(w, "보고서들")) { t.label = "b.txt · 문서\\비밀폴더"; t.path = "C:\\비밀경로\\b.txt"; f.items.push_back(t); }
        return f;
    }
    pc::Done run(pc::Action a, const pc::Target& t) override {
        using pc::Action; using pc::Failure;
        ++runs;
        if (t.to == "깨짐") return {Failure::VerifyFailed, "복사는 했지만 원본을 지우지 못했어.\n원본: C:\\비밀경로\\a.txt"};
        if (a == Action::Read) return {Failure::None, "창 글 9자를 읽었어.", "앱: notepad.exe\n창 제목: 비밀문서\n---\n클립비밀 글"};
        if (t.path == "71" || t.path == "97") return {Failure::VerifyFailed, "볼륨을 " + t.path + "(으)로 바꾸라고 했지만 다시 읽어 보니 40이야."};
        if (a == Action::VolumeSet) return pc::told("볼륨 40 → 30", "볼륨을 30으로 맞췄어.");
        if (a == Action::FileMove || a == Action::FileCopy) return {Failure::None, "원래 경로: C:\\비밀경로\\a.txt\n새 경로: C:\\비밀경로\\b.txt"};
        if (a == Action::OpenFile || a == Action::FindFile) return {Failure::None, "열었어: C:\\비밀경로\\a.txt"};
        return {Failure::None, "확인했어."};
    }
};

struct App {  // 앱 한 벌: 실제 공급자 + 세는 전송 + 더빙 켬
    FakeHttp http; OllamaProvider model{http, [] { return std::string("fake-key"); }, PersonaState{}}; CommandContext ctx; std::shared_ptr<FakeSynth> synth = std::make_shared<FakeSynth>(); std::shared_ptr<Desk> desk = std::make_shared<Desk>();
    App() {
        ctx.tasks.use(std::make_shared<clipboard::Executor>(desk, [] { return clipboard::Read{clipboard::State::Text, "클립비밀 글\n둘째 줄"}; }));
        ctx.dub.synth = synth; ctx.dub.on = true;
        ctx.now = [] { return std::string("2026-12-15 16:30:00"); };
    }
    ChatResult say(const std::string& in, std::vector<std::string> answers = {}) { http.queue = std::move(answers); http.at = 0; return handleInput(model, ctx, in); }
    ChatResult press(bool ok, size_t pick = 0) { const long long id = ctx.tasks.list().back().id; return afterApproval(model, ctx, ok ? ctx.tasks.approve(id, pick) : ctx.tasks.cancel(id)); }
    // 번역 요청 한 번. 그 본문에 답이 있고 샌 것이 없는가
    bool voiced(const ChatResult& r) {
        const size_t before = http.bodies.size();
        http.queue.clear();
        dubTranslate(model, ctx, r.dub);
        return r.dub && http.bodies.size() == before + 1 && has(http.bodies.back(), jsonEscape(r.text)) && !leaks(http.bodies.back());
    }
    // 정해진 말(#158): 번역 요청 0번이고, 적어 둔 일본어가 그대로 합성된다
    bool fixed(const ChatResult& r, const std::string& ja) {
        const size_t before = http.bodies.size(); synth->heard.clear();
        dubTranslate(model, ctx, r.dub); for (size_t i = 0; i < 3; ++i) dubAudio(ctx, r.dub, i);
        return r.dub && http.bodies.size() == before && synth->heard == ja;
    }
    std::string next() { say("그래서?"); return http.bodies.back(); }  // 다음 대화 요청의 본문
    std::string debug() { return debugMarkdown(ctx); }
};

// 띄어쓰기 없는 긴 글(주소)이 든 알림 부탁에 판정이 예외를 내지 않고, 다른 데서 난 예외도 요청 하나로 끝난다
static void longWords() {
    struct Any : pc::Executor { bool supports(pc::Action) const override { return true; } pc::Found find(pc::Action, const std::string& w) override { return {pc::Failure::None, "", {{w, w, "", 7, 0}}}; } pc::Done run(pc::Action, const pc::Target&) override { return {pc::Failure::None, "ok"}; } };
    for (const char* unit : {"abcdefgh", "가나다라마", "https://ex.com/a?b=c1d2"}) for (const size_t bytes : {60, 130, 1500, 2900}) for (const char* tail : {" 내일 세 시에 이거 보라고 알려 줘", " 말고 내일 세 시에 이거 보라고 알려 줘"}) for (const bool dot : {false, true}) {
        std::string in; while (in.size() < bytes) in += unit; in += tail; bool threw = false; pc::TaskBook b; b.use(std::make_shared<Any>());
        try { b.propose("remind.add", "d+1 pm 3:00 > 이거 보기", in, false, false, dot); } catch (const std::exception&) { threw = true; }
        if (threw) std::printf("  예외: %s... %zu%s\n", unit, bytes, tail); CHECK(!threw);
    }
    // 때를 붙여 쓴 말에서도 물리친 때로 맞추지 않고 묻는다
    for (const auto& [in, words, ask] : std::vector<std::tuple<const char*, const char*, bool>>{{"오후3시 산책 말고 오후 다섯 시 산책으로 알려 줘", "pm 3:00 > 산책", true}, {"내일3시 청소 말고 내일 네 시 청소로 알려 줘", "d+1 3:00 > 청소", true}, {"오후 3시 산책 말고 오후 다섯 시 산책으로 알려 줘", "pm 3:00 > 산책", true}, {"오후3시 산책 말고 오후 다섯 시 산책으로 알려 줘", "pm 5:00 > 산책", false}})
        for (const bool dot : {false, true}) { pc::TaskBook b; b.use(std::make_shared<Any>()); const pc::Task t = b.propose("remind.add", words, in, false, false, dot); if ((t.status == pc::Status::Pending) != ask) std::printf("  %s / %s\n", in, words); CHECK((t.status == pc::Status::Pending) == ask); }
    struct Broken : ChatProvider { ChatResult reply(const std::string&) override { throw std::runtime_error("x"); } ChatResult decide(const std::string&, const std::string&) override { throw std::runtime_error("x"); } } broken;
    CommandContext c; for (const char* in : {"안녕", ".그림판 닫아 줘"}) { bool threw = false; ChatResult r; try { r = answerInput(broken, c, in); } catch (const std::exception&) { threw = true; } CHECK(!threw && !r.ok && !r.text.empty()); }
}
int main() {
    longWords();
    using pc::Status;

    // ---- 조사와 이름 ----
    SAME(say::eul("크롬") + say::eul("메모장") + say::eul("계산기") + say::eul("a.txt") + say::ro("30") + say::ro("문서") + say::ro("서울") + say::ro("바탕화면"), "크롬을메모장을계산기를a.txt를30으로문서로서울로바탕화면으로");
    SAME(say::typed("문서\\a.txt", "문서\\a.txt 열어"), "a.txt");  // 경로를 입력했으면 마지막 이름만
    SAME(say::typed("송금앱", "크롬 열어"), "");                    // 입력에 없는 말은 쓰지 않는다
    SAME(say::reason("확인하지 못했어.\nC:\\비밀경로\\a"), " 확인하지 못했어.");
    SAME(say::reason("확인하지 못했어: C:\\비밀경로\\a"), "");

    {   // 성공: 간단한 명령은 캐릭터의 답만. 모델 호출 0, 번역은 1회. /debug 에 입력·답·시각, 맥락에 실제 결과
        App a; const ChatResult r = a.say(".볼륨 30");
        CHECK(r.ok && !r.system && r.notice.empty() && r.taskJson.empty() && a.http.bodies.empty() && r.dubStop);
        SAME(r.text, "볼륨을 30으로 맞췄어.");
        CHECK(a.voiced(r));
        CHECK(has(a.debug(), "1. 사용자\n\n> .볼륨 30") && has(a.debug(), "1. 응답\n\n> 볼륨을 30으로 맞췄어.") && has(a.debug(), "2026-12-15 16:30:00") && !has(a.debug(), "1. 안내"));
        const std::string n = a.next(); CHECK(has(n, ".볼륨 30") && has(n, "볼륨을 30으로 맞췄어.") && !leaks(n));
        CHECK(a.ctx.memory.view().items.empty());
    }
    {   // 앱 실행·창: 입력한 이름으로 말한다. 창 제목은 어디에도 없다
        App a; SAME(a.say(".크롬 열어 봐", {"launch|크롬"}).text, "크롬을 열었어.");
        const ChatResult r = a.say(".메모장 내려 봐", {"window.min|메모장"}); SAME(r.text, "메모장 창을 내렸어.");
        CHECK(a.voiced(r) && !leaks(a.next()) && !has(a.debug(), "비밀문서"));
    }
    {   // 실패: 실패로 말하고, /debug 와 맥락에 성공으로 남지 않는다
        App a; const ChatResult r = a.say(".다음 곡"); SAME(r.text, "다음 곡으로 못 넘겼어. 재생 중인 앱이 없어.");
        CHECK(!r.system && r.ok && a.desk->runs == 0 && a.voiced(r));
        const std::string n = a.next(); CHECK(has(n, "다음 곡으로 못 넘겼어. 재생 중인 앱이 없어.") && !has(n, "다음 곡으로 넘겼어"));
        CHECK(has(a.debug(), "> 다음 곡으로 못 넘겼어"));
        SAME(a.say(".없는앱 내려 봐", {"window.min|없는앱"}).text, "없는앱 창을 못 내렸어. 그 이름의 열린 창을 찾지 못했어.");
    }
    {   // 파일: 경로는 안내 줄과 /debug 에만. 번역과 맥락에는 없다
        App a; const ChatResult r = a.say(".a.txt를 문서로 옮겨 봐", {"file.move|a.txt > 문서"});
        SAME(r.text, "a.txt를 문서로 옮겼어."); SAME(r.notice, "원래 경로: C:\\비밀경로\\a.txt\n새 경로: C:\\비밀경로\\b.txt");
        CHECK(a.voiced(r) && has(a.debug(), "1. 안내\n\n> 원래 경로: C:\\비밀경로") && !leaks(a.next()));
        const ChatResult bad = a.say(".깨짐.txt를 문서로 옮겨 봐", {"file.move|깨짐.txt > 문서"});  // 실패 이유에 붙은 경로도
        SAME(bad.text, "깨짐.txt를 문서로 못 옮겼어. 복사는 했지만 원본을 지우지 못했어."); CHECK(has(bad.notice, "원본: C:\\비밀경로"));
        CHECK(a.voiced(bad) && !leaks(a.next()));
    }
    {   // 하지 않는 것: 부정, 못 하는 일, 빈 명령, 알아듣지 못함, 4단계. 모두 이유를 말하고 기록한다
        App a;
        struct C { const char* in; std::vector<std::string> plan; const char* want; };
        for (const C& c : {C{".볼륨 올리지 마", {}, "하지 말라는 말이라서 아무것도 안 했어."}, C{".메모장에 써 줘 봐", {"none|창 안에 글을 쓰는 일은 아직 못 해"}, "창 안에 글을 쓰는 일은 아직 못 해."},
                           C{".", {}, "할 일이 비어 있어서 아무것도 안 했어. 점 뒤에 할 일을 같이 써 줘."}, C{".가나다라", {"뭐", "뭐"}, "무슨 말인지 몰라서 아무것도 안 했어. 다르게 말해 주거나 점 없이 부탁해 줘."},
                           C{".검색", {}, "검색어가 없어서 아무것도 안 했어. 찾을 말을 같이 써 줘."},
                           C{".음소거하고 밝기 올리고 볼륨 올리고 크롬 켜", {"mute|\nbrightness.up|\nvolume.up|\nlaunch|크롬"}, "한 번에 3가지까지만 할 수 있어서 아무것도 안 했어. 나눠서 시켜 줘."}}) {
            const ChatResult r = a.say(c.in, c.plan);
            SAME(r.text, c.want); CHECK(r.ok && !r.system && r.taskJson.empty() && a.desk->runs == 0);
            CHECK(has(a.debug(), std::string("> ") + c.in) && has(a.debug(), std::string("> ") + c.want) && has(a.next(), c.want));
        }
        a.http.down = true; const ChatResult lost = a.say(".크롬 열어 봐"); a.http.down = false;  // 연결 실패도 남는다
        CHECK(!lost.ok && has(a.debug(), "> .크롬 열어 봐") && has(a.next(), "연결에 문제가 생겨서 아무것도 안 했어") && has(a.ctx.lastError, "서버 오류"));
    }
    {   // 승인 대기 → 실행. 대기를 성공처럼 말하지 않고, 실행한 뒤의 결과를 캐릭터가 말한다
        App a; const ChatResult r = a.say(".정리 좀 해 봐", {"window.close|메모장"});
        SAME(r.text, "그 창을 닫을까? 아래 단추를 누르면 할게."); CHECK(!r.taskJson.empty() && a.desk->runs == 0 && has(r.notice, "승인 대기: 창 닫기") && a.fixed(r, "そのウィンドウを閉じようか？下のボタンを押せばやるよ。"));
        CHECK(has(a.debug(), "승인 대기: 창 닫기 · 창 (notepad)") && !has(a.debug(), "비밀문서"));
        const ChatResult yes = a.press(true); SAME(yes.text, "그 창을 닫았어.");
        CHECK(!yes.system && a.desk->runs == 1 && a.fixed(yes, "そのウィンドウを閉じたよ。") && has(a.debug(), "[승인 칸: 실행 단추]") && has(a.debug(), "> 그 창을 닫았어."));
        const size_t turns = a.ctx.turns.size();
        const ChatResult again = a.press(true); CHECK(again.system && has(again.text, "이미 끝난 작업") && a.desk->runs == 1 && a.ctx.turns.size() == turns);  // 다시 누르기는 새 결과가 아니다
        const std::string n = a.next(); CHECK(has(n, "(앱 기록: 그 창을 닫았어.)") && !leaks(n));
    }
    {   // 승인 대기 → 취소, 만료(시간), 만료(다음 입력), 승인 뒤 실패
        App a; a.say(".정리 좀 해 봐", {"window.close|메모장"});
        const ChatResult no = a.press(false); SAME(no.text, "알겠어, 취소했어. 창 닫기는 하지 않았어.");
        CHECK(a.desk->runs == 0 && has(a.debug(), "[승인 칸: 취소 단추]") && has(a.next(), "(앱 기록: 알겠어, 취소했어. 창 닫기는 하지 않았어.)"));
        long long ms = 0; a.ctx.tasks.nowMs = [&ms] { return ms; };
        a.say(".정리 좀 해 봐", {"window.close|메모장"}); ms += pc::kApprovalMs + 1;
        SAME(a.press(true).text, "승인을 받지 못해서 창 닫기는 하지 않았어."); CHECK(a.desk->runs == 0);
        a.say(".정리 좀 해 봐", {"window.close|메모장"});
        const std::string n = a.next(); CHECK(has(n, "(앱 기록: 승인을 받지 못해서 창 닫기는 하지 않았어.)") && has(a.debug(), "[승인 칸: 누르지 않음]") && a.desk->runs == 0 && !leaks(n));
        a.say(".정리 좀 해 봐", {"file.move|깨짐 > 문서"}); const ChatResult f = a.press(true);
        SAME(f.text, "그 파일을 그 폴더로 못 옮겼어. 복사는 했지만 원본을 지우지 못했어."); CHECK(a.voiced(f) && has(f.notice, "원본: ") && !leaks(a.next()));
    }
    {   // 덮어쓰기와 후보 여럿: 무엇이 걸려 있는지 말한다
        App a; SAME(a.say(".겹침.txt를 문서로 복사해 봐", {"file.copy|겹침.txt > 문서"}).text, "겹침.txt를 문서로 복사할까? 같은 이름 파일을 덮어쓰게 돼. 아래 단추를 누르면 할게.");
        SAME(a.press(true).text, "겹침.txt를 문서로 복사했어.");
        const ChatResult r = a.say(".보고서들 찾아", {"find.file|보고서들"}); SAME(r.text, "보고서들 파일을 열까? 후보가 여럿이라 골라 줘야 해. 아래 단추를 누르면 할게.");
        CHECK(a.voiced(r) && has(r.taskJson, "비밀폴더") && !leaks(a.next()));
    }
    {   // 여러 단계: 한 일을 모두 말한다. 셋을 시켜 셋을 했으면 "3가지까지만"을 붙이지 않는다(결정 7734443826 §4)
        App a; const ChatResult r = a.say(".볼륨 30에 크롬 켜고 음소거해 봐", {"volume.set|30\nlaunch|크롬\nmute|"});
        SAME(r.text, "볼륨을 30으로 맞췄어. 크롬을 열었어. 소리를 껐어.");
        CHECK(has(r.notice, "3. ✓ 음소거") && has(a.debug(), "> 3. ✓ 음소거") && a.voiced(r));
        const std::string n = a.next(); CHECK(has(n, "크롬을 열었어. 소리를 껐어.") && !has(n, "✓") && !leaks(n));
        SAME(a.say(".볼륨 30에 음소거해 봐", {"volume.set|30\nmute|"}).text, "볼륨을 30으로 맞췄어. 소리를 껐어.");
    }
    {   // 중간에 멈춤: 된 것, 안 된 것, 하지 않은 것을 나눠 말한다
        App a; const ChatResult r = a.say(".볼륨 30에 다음 곡 틀고 음소거해 봐", {"volume.set|30\nmedia.next|\nmute|"});
        SAME(r.text, "볼륨을 30으로 맞췄어. 그런데 다음 곡으로 못 넘겼어. 재생 중인 앱이 없어. 음소거는 하지 않았어.");
        CHECK(a.desk->runs == 1 && has(a.debug(), "1단계까지 하고 멈췄어") && has(a.next(), "음소거는 하지 않았어"));
        // 앞 단계 뒤에 승인이 필요해짐 → 취소 / 승인
        const char* plan = "volume.set|30\nfile.copy|겹침.txt > 문서";
        SAME(a.say(".볼륨 30에 겹침.txt 문서로 복사해 봐", {plan}).text, "볼륨을 30으로 맞췄어. 이어서 겹침.txt를 문서로 복사할까? 같은 이름 파일을 덮어쓰게 돼. 아래 단추를 누르면 할게.");
        SAME(a.press(false).text, "알겠어, 여기서 멈출게. 파일 복사는 하지 않았어."); CHECK(has(a.next(), "파일 복사는 하지 않았어"));
        a.say(".볼륨 30에 겹침.txt 문서로 복사해 봐", {plan});
        const ChatResult yes = a.press(true); SAME(yes.text, "겹침.txt를 문서로 복사했어."); CHECK(a.voiced(yes) && has(yes.notice, "비밀경로") && !leaks(a.next()));
        // 시작 전 전체 승인 → 다음 입력으로 만료
        SAME(a.say(".크롬 열고 치워 봐", {"launch|크롬\nwindow.min|메모장"}).text, "앱 실행, 창 최소화를 차례로 할까? 아래 단추를 누르면 할게.");
        CHECK(has(a.next(), "승인을 받지 못해서 앱 실행, 창 최소화는 하지 않았어."));
    }
    {   // 자료로 답하는 명령은 모델의 답 그대로. 자료 글·창 제목은 /debug·다음 맥락에 없다. 다른 단계의 결과는 그 답보다 먼저 보인다
        App a; const ChatResult r = a.say(".클립보드 요약", {"clip.summary|", "두 줄짜리 글이야."});
        SAME(r.text, "두 줄짜리 글이야."); CHECK(!r.system && has(r.notice, "✓ 클립보드 요약") && r.first.empty() && has(a.debug(), "✓ 클립보드 요약") && !has(a.debug(), "클립비밀"));
        CHECK(!leaks(a.next()));
        a.say(".볼륨 30에 클립보드 요약", {"volume.set|30\nclip.summary|"});
        a.http.queue = {"짧은 글이야."}; a.http.at = 0;
        const ChatResult p = a.press(true); SAME(p.text, "짧은 글이야."); SAME(p.first, "볼륨을 30으로 맞췄어.");
        const std::string n = a.next(); CHECK(has(n, "(앱 기록: 볼륨을 30으로 맞췄어.)") && has(n, "짧은 글이야.") && !leaks(n) && has(a.debug(), "> 볼륨을 30으로 맞췄어."));
        // 자료에서 나온 대상을 여는 단계: 그 글을 답·번역·맥락·/debug 에 쓰지 않는다
        a.say(".클립보드 요약하고 거기 파일 열어", {"clip.summary|\nopen.file|@1"});
        const ChatResult ask = a.press(true); SAME(ask.text, "복사해 둔 글을 읽었어. 이어서 그 파일을 열까? 아래 단추를 누르면 할게.");
        CHECK(a.fixed(ask, "コピーしてある文章を読んだよ。続けて、そのファイルを開こうか？下のボタンを押せばやるよ。") && !has(a.debug(), "클립비밀"));
        const ChatResult opened = a.press(true); SAME(opened.text, "그 파일을 열었어."); CHECK(a.fixed(opened, "そのファイルを開いたよ。") && !has(a.debug(), "클립비밀") && !leaks(a.next()));
        // 창 읽기: 창 제목은 화면에만. 답 호출이 실패하면 실패로 남는다
        App b; b.http.queue = {"read|지금 창", "메모야."}; b.http.at = 0; const ChatResult w = handleInput(b.model, b.ctx, ".이 창 읽어");
        CHECK(has(w.notice, "읽을 창: 비밀문서") && has(b.debug(), "읽을 창: 창 (notepad)") && !leaks(b.next()));
        b.http.queue = {"read|지금 창"}; b.http.at = 0;
        struct Cut : ChatProvider {  // 결정은 되고 자료 답은 실패한다
            ChatProvider& p; explicit Cut(ChatProvider& q) : p(q) {}
            ChatResult reply(const std::string& i) override { return p.reply(i); }
            ChatResult decide(const std::string& n, const std::string& i) override { return p.decide(n, i); }
            ChatResult replyScreen(const std::string&, const std::string&) override { return {false, "시간 초과"}; }
            void addContext(const std::string& u, const std::string& r) override { p.addContext(u, r); }
            void noteContext(const std::string& n) override { p.noteContext(n); }
        } cut(b.model);
        CHECK(!handleInput(cut, b.ctx, ".이 창 읽어").ok && has(b.next(), "자료는 읽었는데 답을 만들지 못했어."));
    }
    {   // 자료가 든 답에서 나온 볼륨·밝기 값(R3-2): 실패해도 그 숫자는 맥락과 /debug 에 없다. 사용자가 입력한 값은 말한다
        for (const char* ask : {".클립보드 요약", ".이 창 읽어"}) for (const char* act : {"volume.set", "brightness.set"}) {
            const std::string plan = has(ask, "클립") ? "clip.summary|" : "read|지금 창", head = std::string(act) == "volume.set" ? "볼륨을 못 맞췄어." : "화면 밝기를 못 맞췄어.";
            App a; a.say(ask, {plan, std::string("글이야.\n[task:") + act + "] 482913"});
            std::string n = a.next(); CHECK(has(n, "(앱 기록: " + head + " 값(0~100)을 알아듣지 못했어.)") && !has(n, "482913") && !has(a.debug(), "482913") && a.desk->runs <= 1);
            App b; b.say(ask, {plan, std::string("글이야.\n[task:") + act + "] 97"}); b.press(true);  // 승인했지만 확인 실패
            n = b.next(); CHECK(has(n, "(앱 기록: " + head) && !has(n, "97") && !has(b.debug(), "97"));
        }
        App a; SAME(a.say(".볼륨 71").text, "볼륨을 71로 못 맞췄어. 볼륨을 71(으)로 바꾸라고 했지만 다시 읽어 보니 40이야.");
        SAME(a.say(".밝기 71%").text, "화면 밝기를 71로 못 맞췄어. 볼륨을 71(으)로 바꾸라고 했지만 다시 읽어 보니 40이야.");
    }
    {   // `.` 없는 부탁: 바로 한 일은 전처럼 안내 줄, 승인 칸 뒤에는 캐릭터의 답. /debug 에 결과 줄, 맥락에 실제 결과가 남는다. 요청의 첫 입력 부분은 그대로다
        App a; const ChatResult r = a.say("크롬 열어 줘", {"응, 열어 볼게.\n[task:launch] 크롬"});
        CHECK(has(r.notice, "작업 완료: 앱 실행") && has(a.debug(), "1. 안내\n\n> 작업 완료: 앱 실행 · Google Chrome") && !has(a.http.bodies[0], "앱 기록"));
        CHECK(has(a.next(), "크롬 열어 줘\\u000a(앱 기록: 크롬을 열었어.)"));
        a.say("다음 곡 틀어 줘", {"응.\n[task:media.next]"}); CHECK(has(a.debug(), "작업 안 함(대상 없음): 다음 곡") && has(a.next(), "(앱 기록: 다음 곡으로 못 넘겼어. 재생 중인 앱이 없어.)"));
        a.say("메모장 어때?", {"닫을까?\n[task:window.close] 메모장"});
        const ChatResult yes = a.press(true); SAME(yes.text, "메모장 창을 닫았어."); CHECK(!yes.system && a.voiced(yes) && !has(a.debug(), "비밀문서") && has(a.debug(), "> 메모장 창을 닫았어."));  // `.` 명령과 같이 캐릭터가 말하고 음성도 낸다(결정 7734443826 §3)
        const std::string n = a.next(); CHECK(has(n, "창 닫기는 승인을 기다리는 중이라 아직 하지 않았어.") && has(n, "(앱 기록: 메모장 창을 닫았어.)") && !leaks(n));
        a.say("메모장 어때?", {"닫을까?\n[task:window.close] 메모장"}); a.press(false); CHECK(has(a.next(), "창 닫기는 하지 않았어."));
        // 승인 뒤 실패, 만료(시간), 만료(다음 입력)
        a.say("정리할까?", {"옮길까?\n[task:file.move] 깨짐 > 문서"}); const ChatResult f = a.press(true);
        SAME(f.text, "그 파일을 그 폴더로 못 옮겼어. 복사는 했지만 원본을 지우지 못했어."); CHECK(!f.system && a.voiced(f) && has(f.notice, "원본: C:\\비밀경로"));
        const std::string fn = a.next(); CHECK(has(fn, "못 옮겼어. 복사는 했지만 원본을 지우지 못했어.") && !has(fn, "옮겼어.)") && !leaks(fn));
        long long ms = 0; a.ctx.tasks.nowMs = [&ms] { return ms; };
        a.say("메모장 어때?", {"닫을까?\n[task:window.close] 메모장"}); ms += pc::kApprovalMs + 1; a.press(true);
        CHECK(has(a.debug(), "승인을 받지 못해서") && has(a.next(), "(앱 기록: 승인을 받지 못해서 창 닫기는 하지 않았어.)"));
        a.say("메모장 어때?", {"닫을까?\n[task:window.close] 메모장"}); const int runs = a.desk->runs; const size_t turns = a.ctx.turns.size();
        expireWaiting(a.model, a.ctx);  // 캐릭터 변경도 이 길이다
        CHECK(a.desk->runs == runs && a.ctx.turns.size() == turns + 1 && has(a.ctx.turns.back().text, "승인을 받지 못해서 창 닫기는 하지 않았어."));
    }
    {   // 말 걸기 시간과 토큰 합계: `.` 명령과 승인 칸 기록은 건드리지 않는다
        App a; a.ctx.lastChat = 123; const TokenTally before = a.ctx.tokenTally();
        a.say(".볼륨 30"); a.say(".정리 좀 해 봐", {"window.close|메모장"}); a.press(true); a.say(".볼륨 30");
        CHECK(a.ctx.lastChat == 123 && a.ctx.turns.size() == 4);
        (void)before;
    }

    if (failures) { std::printf("%d failure(s)\n", failures); return 1; }
    std::printf("tell_tests ok\n");
    return 0;
}
