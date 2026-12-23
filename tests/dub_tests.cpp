// 일본어 더빙(Issue #56) 검사. 가짜 HTTP 계층, 가짜 합성기, 가짜 작업자(--fake-worker 로 띄운 이 실행 파일)만 쓴다. 실제 호출·실제 런타임 없음.
#include "../src/voicevox.hpp"  // winsock2.h 가 windows.h 보다 먼저여야 한다
#include <cstdio>
#include <fstream>
#include <iostream>
#include <thread>
#include "../src/commands.hpp"
#include "../src/kokoro.hpp"

namespace fs = std::filesystem;

static int failures = 0;
#define CHECK(c) do { if (!(c)) { std::printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); ++failures; } } while (0)

static bool has(const std::string& s, const std::string& sub) { return s.find(sub) != std::string::npos; }
static size_t count(const std::string& s, const std::string& sub) { size_t n = 0, p = 0; while ((p = s.find(sub, p)) != std::string::npos) { ++n; p += sub.size(); } return n; }

// ---- 가짜 작업자: 모드에 따라 준비 줄과 응답을 흉내 낸다. 음성 파일 내용에는 환경에 키가 있는지를 적는다 ----
static int fakeWorker(const std::string& mode) {
    if (mode == "hang-start") { Sleep(30000); return 0; }
    if (mode == "slow-start") Sleep(500);
    if (mode == "not-ready") { std::printf("{\"ready\": false, \"error\": \"x\"}\n"); return 2; }
    std::printf("{\"ready\": true}\n"); std::fflush(stdout);
    std::string line;
    while (std::getline(std::cin, line)) {
        const std::string id = kokoro::topValue(line, "id");
        std::string out;  // "out" 은 JSON 이스케이프된 경로라 \\ 를 되돌린다
        const std::string raw = line.substr(line.find("\"out\":\"") + 7);
        for (size_t i = 0; i < raw.size() && raw[i] != '"'; ++i) { if (raw[i] == '\\') ++i; out += raw[i]; }
        if (mode == "exit") return 1;
        if (mode == "hang") { Sleep(30000); return 0; }
        if (mode == "slow") Sleep(500);
        if (mode == "refuse") { std::printf("{\"id\": %s, \"ok\": false, \"error\": \"no phonemes\"}\n", id.c_str()); std::fflush(stdout); continue; }
        const bool key = GetEnvironmentVariableA("OLLAMA_API_KEY", nullptr, 0) != 0;
        const bool other = GetEnvironmentVariableA("SUZUNE_TEST_SECRET", nullptr, 0) != 0;
        if (mode != "no-file") std::ofstream(fs::u8path(out), std::ios::binary) << "RIFF key=" << (key ? "yes" : "no") << " other=" << (other ? "yes" : "no") << (line.find("\"voice\"") == std::string::npos ? std::string() : " voice=" + kokoro::topValue(line, "voice")) << (line.find("\"tempo\"") == std::string::npos ? std::string() : " tempo=" + kokoro::topValue(line, "tempo"));
        std::printf("{\"path\": \"ok\\\\\", \"ms\": 1, \"id\": %s, \"ok\": true}\n", id.c_str()); std::fflush(stdout);
    }
    return 0;
}

// 가짜 합성기: 호출을 기록하고, during 이 있으면 합성하는 동안에 실행한다(늦은 결과 흉내).
struct FakeSynth : Synth {
    std::string why; SynthResult next{SynthResult::Err::None, "WAV", ""}; std::vector<std::string> texts, emotions; std::function<void()> during; int retries = 0, warms = 0;
    SynthResult speakAs(const std::string& t, const std::string& emotion, const std::function<bool()>& stale) override { emotions.push_back(emotion); return synthesize(t, stale); }
    std::string unavailable() override { return why; }
    SynthResult synthesize(const std::string& t, const std::function<bool()>&) override { texts.push_back(t); if (during) during(); return next; }
    void retry() override { ++retries; why.clear(); }
    void warm() override { ++warms; }
};

struct FakeHttp : HttpTransport {
    std::vector<HttpResponse> queue; std::vector<std::string> bodies; std::function<void()> during;
    HttpResponse post(const std::string&, const std::string& b) override {
        bodies.push_back(b); if (during) during();
        if (queue.empty()) return {};
        HttpResponse r = queue.front(); queue.erase(queue.begin()); return r;
    }
};
static HttpResponse said(const std::string& content, const std::string& extra = "") {
    HttpResponse r; r.status = 200; r.body = "{\"message\":{\"content\":\"" + jsonEscape(content) + "\"}" + extra + "}"; return r;
}
static HttpResponse status(int code) { HttpResponse r; r.status = code; return r; }

static const std::string kJa = "これは最初の文です。これは二番目の文です。";

int main(int argc, char** argv) {
    for (int i = 1; i < argc; ++i) { const std::string a = argv[i]; if (a.rfind("--fake-worker=", 0) == 0) return fakeWorker(a.substr(14)); }

    // 문장 나누기
    {
        using dubtext::sentences;
        CHECK(sentences(kJa).size() == 2 && sentences(kJa)[0] == "これは最初の文です。");
        CHECK(sentences("").empty() && sentences(" \n ").empty());
        CHECK(sentences("はい。そうね、分かったわ。").size() == 1);                       // 짧은 조각은 다음에 붙는다
        CHECK(sentences("これは一行目の文だよ\r\nこれは二行目の文だよ").size() == 2);        // 줄바꿈에서도 자르고 줄바꿈은 넘기지 않는다
        CHECK(!has(sentences("これは一行目の文だよ\r\nこれは二行目の文だよ")[0], "\n"));
        std::string longText; for (int i = 0; i < 500; ++i) longText += "あ";
        const auto parts = sentences(longText); std::string joined; for (const auto& p : parts) { CHECK(dubtext::chars(p) <= dubtext::kMaxPartChars); joined += p; }
        CHECK(parts.size() == 5 && joined == longText);                                    // 긴 문장도 잃는 글자 없이 상한 아래로
        std::string spaced; for (int i = 0; i < 200; ++i) spaced += "a    ";
        for (const auto& p : sentences(spaced)) CHECK(dubtext::chars(p) <= dubtext::kMaxPartChars);  // 공백이 많아도 작업자 상한 아래
        std::string many; for (int i = 0; i < 20; ++i) many += "これは長い返事の一文です。";
        CHECK(sentences(many).size() == 20);                                               // 조각 수 상한 없음(뒤가 잘리지 않는다)
        std::string comma; for (int i = 0; i < 100; ++i) comma += "あ"; comma += "、"; for (int i = 0; i < 100; ++i) comma += "い"; comma += "。";
        CHECK(sentences(comma).size() == 2 && has(sentences(comma)[0], "、"));
        CHECK(dubtext::hasHangul("これは한글") && dubtext::hasHangul("ㅋㅋ") && !dubtext::hasHangul(kJa + "ABC 123 漢字 …"));
    }

    // Issue #117 SE-03: 감정 표시는 읽을 글에서 빠진다. 없거나 모르는 표시는 보통이다
    {
        using dubtext::tagged;
        const auto t = tagged("[angry]何してんだよ、ふざけるな！[sad]ごめんなさい、私のせいだ。");
        CHECK(t.size() == 2 && t[0].emotion == "angry" && t[0].text == "何してんだよ、ふざけるな！" && t[1].emotion == "sad" && t[1].text == "ごめんなさい、私のせいだ。");
        CHECK(tagged(kJa).size() == 2 && tagged(kJa)[0].emotion == "normal" && tagged(kJa)[1].emotion == "normal");
        CHECK(tagged("[excited]これは知らない表示の文です。").size() == 1 && tagged("[excited]これは知らない表示の文です。")[0].emotion == "normal" && tagged("[excited]これは知らない表示の文です。")[0].text == "これは知らない表示の文です。");
        CHECK(tagged("［Happy］やったね、すごくうれしい！")[0].emotion == "happy" && tagged("［Happy］やったね、すごくうれしい！")[0].text == "やったね、すごくうれしい！");
        CHECK(tagged("配列[0]の値を確認してください。")[0].text == "配列[0]の値を確認してください。");  // 표시가 아닌 대괄호는 남는다
        CHECK(tagged("[shy] [soft]\n").empty() && tagged("").empty());
        for (const char* tag : {"[normal]", "[angry]", "[happy]", "[sad]", "[shy]", "[soft]"}) CHECK(has(kTranslateInstruction, tag));
    }
    // Issue #117 SE-04: 감정마다 합성 값이 다르다. 목소리 인물은 그대로다
    {
        const char* emotions[] = {"normal", "angry", "happy", "sad", "shy", "soft"};
        auto differ = [](const voices::Params& a, const voices::Params& b) { return a.style != b.style || a.speed != b.speed || a.intonation != b.intonation || a.pitch != b.pitch; };
        for (const voices::Voice& v : voices::kVoices)
            for (int i = 0; i < 6; ++i)
                for (int j = 0; j < i; ++j) CHECK(differ(voices::params(v.key, "", "", "", emotions[i]), voices::params(v.key, "", "", "", emotions[j])));
        auto style = [](const char* voice, const char* emotion) { return voices::params(voice, "", "", "", emotion).style; };
        CHECK(style("metan", "normal") == 2 && style("metan", "angry") == 6 && style("metan", "soft") == 0);   // 스타일이 여럿인 목소리
        CHECK(style("zunda", "sad") == 76 && style("rito", "angry") == 101 && style("rito-serious", "soft") == 99 && style("metan-tsun", "happy") == 2);
        for (const char* e : emotions) CHECK(style("hau", e) == 10 && style("chibi", e) == 42);                 // 하나뿐인 목소리
        const voices::Params plain = voices::params("metan", "", "fast", "small");
        for (const char* e : {"", "normal", "excited"}) CHECK(!differ(voices::params("metan", "", "fast", "small", e), plain));
        CHECK(plain.pitch == 0.0 && voices::params("hau", "", "", "", "angry").speed > 1.3 && voices::params("hau", "", "", "", "sad").speed < 1.3);
        // Issue #162 VP-03: 옛 값(빠름 1.15, 보통 1.0, 느림 0.9 × 감정)의 1.3배이고 1.6배를 넘지 않는다. Kokoro 에도 같은 배수를 보낸다
        const struct { const char* emotion; double fast, normal, slow; } want[] = {{"normal", 1.495, 1.3, 1.17}, {"angry", 1.6, 1.456, 1.3104}, {"happy", 1.59965, 1.391, 1.2519}, {"sad", 1.30065, 1.131, 1.0179}, {"shy", 1.39035, 1.209, 1.0881}, {"soft", 1.36045, 1.183, 1.0647}};
        const auto speed = [](const char* tempo, const char* emotion) { return voices::params("metan", "", tempo, "", emotion).speed; };
        for (const auto& w : want) {
            CHECK(std::fabs(speed("fast", w.emotion) - w.fast) < 0.01 && std::fabs(speed("normal", w.emotion) - w.normal) < 0.01 && std::fabs(speed("slow", w.emotion) - w.slow) < 0.01 && speed("", w.emotion) == speed("normal", w.emotion));
            CHECK(speed("fast", w.emotion) > speed("normal", w.emotion) && speed("normal", w.emotion) > speed("slow", w.emotion) && speed("fast", w.emotion) <= 1.6);
        }
        CHECK(voices::kokoroTempo("fast", "angry") == "1.600" && voices::kokoroTempo("", "") == "1.300" && voices::kokoroTempo("slow", "sad") == "1.018");
    }

    // 인격 파일의 dub 구역(선택). 대화 시스템 메시지에는 들어가지 않는다.
    const std::string base = "== name ==\nN\n== identity ==\nID\n== voice ==\nV\n== conduct ==\nC\n";
    {
        CHECK(parsePersona(base).ok() && parsePersona(base).dub.empty());
        const auto st = parsePersona(base + "== dub ==\nDUB-STYLE\n");
        CHECK(st.ok() && st.dub == "DUB-STYLE" && !has(st.system, "DUB-STYLE"));
        CHECK(parsePersona(base + "== dub ==\na\n== dub ==\nb\n").err == PersonaState::Err::Format);
        const auto shipped = loadPersonaFile(std::filesystem::u8path(REFERENCE_PERSONA));
        CHECK(shipped.ok() && !shipped.dub.empty() && !has(shipped.system, shipped.dub));
    }

    // DUB-01: 번역 요청은 같은 모델 한 번, 말투는 인격 파일에서, 맥락에 없고 토큰 합계에는 들어간다
    {
        FakeHttp f; OllamaProvider p(f, [] { return std::string("sk-test"); }, parsePersona(base + "== dub ==\nDUB-STYLE\n"));
        CommandContext c; auto synth = std::make_shared<FakeSynth>(); c.dub.synth = synth;
        f.queue = {said("한국어 답", ",\"prompt_eval_count\":10,\"eval_count\":2"), said(kJa, ",\"prompt_eval_count\":100,\"eval_count\":20")};
        const auto r = handleInput(p, c, "Q1");
        CHECK(r.ok && r.text == "한국어 답" && r.dub != 0 && r.dubNote.empty() && r.dubStop);
        CHECK(f.bodies.size() == 1);  // 한국어 답을 돌려줄 때까지 번역·합성을 하지 않는다
        CHECK(synth->texts.empty());
        const auto t = dubTranslate(p, c, r.dub);
        CHECK(t.ok && t.parts == 2 && f.bodies.size() == 2);
        CHECK(c.dub.pending().size() == 2 && !c.dub.pending()[0].empty());
        const std::string& b = f.bodies.back();
        CHECK(has(b, "\"model\":\"gpt-oss:120b\"") && has(b, "DUB-STYLE") && has(b, "Japanese") && has(b, "{\"role\":\"user\",\"content\":\"한국어 답\"}"));
        CHECK(count(b, "\"role\"") == 2 && !has(b, "Q1") && !has(b, "\"ID"));  // 대화 맥락·인격 본문 없이 번역 지시와 답만
        CHECK(c.tokens.in == 110 && c.tokens.out == 22 && c.turns.size() == 1);
        CHECK(dubTranslate(p, c, r.dub).cancelled && f.bodies.size() == 2);   // 답변당 한 번
        const auto a0 = c.dub.audio(r.dub, 0), a1 = c.dub.audio(r.dub, 1);
        CHECK(a0.ok && a0.wav == "WAV" && a1.ok && synth->texts.size() == 2 && synth->texts[0] == "これは最初の文です。");
        CHECK(c.dub.audio(r.dub, 0).cancelled && c.dub.audio(r.dub, 2).cancelled && synth->texts.size() == 2);
        // 다음 대화 요청에는 번역 호출의 흔적이 없다
        f.queue = {said("두 번째")}; handleInput(p, c, "Q2");
        CHECK(!has(f.bodies.back(), "これは") && !has(f.bodies.back(), "DUB-STYLE") && !has(f.bodies.back(), "Japanese"));
        // dub 구역이 없는 인격도 기본 번역 지시로 동작한다
        FakeHttp g; OllamaProvider q(g, [] { return std::string("sk-test"); }, parsePersona(base));
        g.queue = {said(kJa)}; CHECK(q.translate("안녕").ok && has(g.bodies.back(), jsonEscape(kTranslateInstruction)));
    }

    // Issue #117 SE-06: 감정이 달라도 번역 호출은 답변당 한 번이고, 감정은 합성기에만 간다
    {
        FakeHttp f; OllamaProvider p(f, [] { return std::string("sk-test"); }, parsePersona(base));
        CommandContext c; auto synth = std::make_shared<FakeSynth>(); c.dub.synth = synth;
        f.queue = {said("한국어 답"), said("[happy]これは最初の文です。[sad]これは二番目の文です。")};
        const auto r = handleInput(p, c, "Q1");
        const auto t = dubTranslate(p, c, r.dub);
        CHECK(t.ok && t.parts == 2 && f.bodies.size() == 2 && c.dub.pending() == std::vector<std::string>({"これは最初の文です。", "これは二番目の文です。"}));
        CHECK(c.dub.audio(r.dub, 0).ok && c.dub.audio(r.dub, 1).ok);
        CHECK(synth->emotions == std::vector<std::string>({"happy", "sad"}) && synth->texts[1] == "これは二番目の文です。");
    }

    // DUB-02: 새 입력, 중단, /reset, /dubOff 는 이전 더빙을 버린다. 늦은 결과는 나가지 않는다.
    {
        CommandContext c; auto synth = std::make_shared<FakeSynth>(); c.dub.synth = synth; MockProvider p(false);
        for (const char* cancelBy : {"새 말", "//새 말", "/reset", "/초기화", "/dubOff"}) {
            c.dub.on = true;
            const auto r = handleInput(p, c, "Q"); CHECK(r.dub != 0 && dubTranslate(p, c, r.dub).ok);
            const auto next = handleInput(p, c, cancelBy); CHECK(next.dubStop);
            CHECK(c.dub.audio(r.dub, 0).cancelled);
            c.resetPending = false;
        }
        c.dub.on = true;
        // 다른 명령은 재생을 끊지 않는다
        auto r = handleInput(p, c, "Q"); CHECK(dubTranslate(p, c, r.dub).ok);
        for (const char* keep : {"/help", "/cm", "/n", "/2dOff", "/fm"}) CHECK(!handleInput(p, c, keep).dubStop);
        CHECK(c.dub.audio(r.dub, 0).ok);
        // 중단 단추(cancel)
        r = handleInput(p, c, "Q"); c.dub.cancel(); CHECK(dubTranslate(p, c, r.dub).cancelled);
        // 합성 중에 취소되면 결과를 버린다
        r = handleInput(p, c, "Q"); CHECK(dubTranslate(p, c, r.dub).ok);
        synth->during = [&] { c.dub.cancel(); };
        auto late = c.dub.audio(r.dub, 0); CHECK(!late.ok && late.cancelled && late.wav.empty()); synth->during = nullptr;
        // 번역 중에 취소되면 결과를 버린다(사용량은 센다)
        FakeHttp f; OllamaProvider q(f, [] { return std::string("sk-test"); });
        f.queue = {said("답")}; r = handleInput(q, c, "Q");
        const int before = c.tokens.responses;
        f.queue = {said(kJa)}; f.during = [&] { c.dub.cancel(); };
        const auto t = dubTranslate(q, c, r.dub); CHECK(!t.ok && t.cancelled && c.tokens.responses == before + 1);
        CHECK(c.dub.audio(r.dub, 0).cancelled);
        // 답을 기다리는 사이에 취소된 입력은 예약하지 않는다
        f.during = [&] { c.dub.cancel(); }; f.queue = {said("답")};
        CHECK(handleInput(q, c, "Q").dub == 0);
    }

    // DUB-03: 번역 실패·합성 실패·런타임 없음·시간 초과를 구분한다. 한국어 답은 그대로이고, 꺼짐·런타임 없음에서는 번역 호출이 0회다
    {
        CommandContext c; auto synth = std::make_shared<FakeSynth>(); c.dub.synth = synth;
        FakeHttp f; OllamaProvider p(f, [] { return std::string("sk-test"); });
        auto fail = [&](HttpResponse tr, const char* want) {
            f.bodies.clear(); f.queue = {said("답"), tr};
            const auto r = handleInput(p, c, "Q"); CHECK(r.ok && r.text == "답");
            const auto t = dubTranslate(p, c, r.dub);
            CHECK(!t.ok && !t.cancelled && has(t.error, "번역 실패") && has(t.error, want) && f.bodies.size() == 2);  // 자동 재시도 없음
        };
        fail(status(429), "한도 초과"); fail(status(402), "잔액 부족"); fail(status(500), "서버 오류");
        { HttpResponse to; to.err = HttpResponse::Err::Timeout; fail(to, "시간 초과"); }
        fail(said(""), "비어"); fail(said("  \n "), "비어"); fail(said("これは 한글 です。"), "한글"); fail(said("途中", ",\"done_reason\":\"length\""), "잘렸어");
        CHECK(synth->texts.empty());
        for (auto kind : {std::make_pair(SynthResult::Err::Failed, "합성 실패"), std::make_pair(SynthResult::Err::Timeout, "합성 시간 초과"), std::make_pair(SynthResult::Err::Missing, "음성 없음")}) {
            f.queue = {said("답"), said(kJa)}; const auto r = handleInput(p, c, "Q"); CHECK(dubTranslate(p, c, r.dub).ok);
            synth->next = {kind.first, "", "이유"}; const auto a = c.dub.audio(r.dub, 0);
            CHECK(!a.ok && !a.cancelled && a.error == std::string(kind.second) + ": 이유");
        }
        // 대화 실패에는 더빙이 없다
        f.queue = {status(500)}; { const auto r = handleInput(p, c, "Q"); CHECK(!r.ok && r.dub == 0 && r.dubNote.empty()); }
        // 런타임 없음: 이유를 알리고 번역하지 않는다
        synth->why = "런타임 없음."; f.bodies.clear(); f.queue = {said("답")};
        { const auto r = handleInput(p, c, "Q"); CHECK(r.ok && r.dub == 0 && r.dubNote == "음성 없음: 런타임 없음." && f.bodies.size() == 1); }
        // 답을 받은 뒤에 합성기가 꺼져도 번역하지 않는다
        synth->why.clear(); f.bodies.clear(); f.queue = {said("답")};
        { const auto r = handleInput(p, c, "Q"); synth->why = "꺼짐"; const auto t = dubTranslate(p, c, r.dub); CHECK(!t.ok && has(t.error, "음성 없음") && f.bodies.size() == 1); }
        synth->why.clear();
        // 합성기가 없는 실행
        { CommandContext n; MockProvider m(false); const auto r = handleInput(m, n, "Q"); CHECK(r.ok && r.dub == 0 && r.dubNote.empty()); }
    }

    // DUB-04: /dubOn·/dubOff. 모델을 부르지 않고, 목록에 있고, 시스템 안내는 더빙하지 않는다
    {
        CommandContext c; auto synth = std::make_shared<FakeSynth>(); c.dub.synth = synth;
        FakeHttp f; OllamaProvider p(f, [] { return std::string("sk-test"); });
        CHECK(c.dub.on);  // 기본 켜짐
        CHECK(has(handleInput(p, c, "/cm").text, "/dubOn") && has(handleInput(p, c, "/cm").text, "/dubOff") && has(handleInput(p, c, "/cm").text, "일본어 더빙: 켜짐"));
        const auto off = handleInput(p, c, "/DUBOFF"); CHECK(off.ok && off.system && off.dub == 0 && !c.dub.on && has(handleInput(p, c, "/help").text, "일본어 더빙: 꺼짐"));
        f.queue = {said("답")};
        const auto r = handleInput(p, c, "Q"); CHECK(r.ok && r.dub == 0 && r.dubNote.empty() && f.bodies.size() == 1);  // 꺼짐: 번역 호출 0회
        CHECK(dubTranslate(p, c, 1).cancelled && f.bodies.size() == 1);
        synth->why = "연속 실패"; const auto on = handleInput(p, c, "/dubOn"); CHECK(on.ok && on.system && c.dub.on && synth->retries == 1);
        for (const char* in : {"/help", "/cm", "/xxx", "/test", "/reset", "확인", "/debug-no"}) { const auto s = handleInput(p, c, in); CHECK(s.system && s.dub == 0 && s.dubNote.empty()); }
        CHECK(f.bodies.size() == 1 && synth->texts.empty());
    }

    // DUB-05: 작업자 프로세스(가짜). 파일은 읽는 즉시 지우고, 환경에 키가 없고, 실패는 구분되며, 앱과 함께 끝난다.
    {
        _putenv_s("OLLAMA_API_KEY", "sk-env-fake"); _putenv_s("SUZUNE_TEST_SECRET", "x");
        wchar_t self[MAX_PATH]; GetModuleFileNameW(nullptr, self, MAX_PATH);
        const fs::path root = fs::temp_directory_path() / L"suzune_dub_테스트"; std::error_code ec; fs::remove_all(root, ec);
        auto make = [&](const std::string& mode, DWORD startMs = 5000, DWORD synthMs = 3000) {
            kokoro::Kokoro::Config cfg; cfg.runtime = root / L"runtime"; cfg.outBase = root / L"out";
            cfg.command = L"\"" + std::wstring(self) + L"\" --fake-worker=" + std::wstring(mode.begin(), mode.end());
            cfg.startupMs = startMs; cfg.synthMs = synthMs;
            return std::make_unique<kokoro::Kokoro>(cfg);
        };
        const fs::path mine = root / L"out" / std::to_wstring(GetCurrentProcessId());
        auto filesLeft = [&] { size_t n = 0; for (const auto& e : fs::directory_iterator(mine, ec)) if (e.path().filename() != L"lock") ++n; return n; };
        const auto never = [] { return false; };
        using E = SynthResult::Err;
        {
            auto k = make("ok");
            const auto a = k->synthesize(kJa, never), b = k->synthesize(kJa, never);
            CHECK(a.err == E::None && a.wav == "RIFF key=no other=no" && b.err == E::None && k->starts() == 1 && filesLeft() == 0);
            CHECK(k->synthesize(kJa, [] { return true; }).err == E::Cancelled);
            k->shutdown(); CHECK(!fs::exists(mine) && k->synthesize(kJa, never).err == E::Cancelled && k->starts() == 1);
        }
        {   // Issue #101: 고른 목소리와 빠르기는 요청마다 실어 보낸다(작업자를 다시 켜지 않는다). 듣기는 지정한 목소리로 만든다
            auto k = make("ok");
            k->setVoice("male-low", "fast");
            CHECK(k->synthesize(kJa, never).wav == "RIFF key=no other=no voice=male-low tempo=fast");
            CHECK(k->speak(kJa, "female-high", "", never).wav == "RIFF key=no other=no voice=female-high");
            k->setVoice("female-low", "");
            CHECK(k->synthesize(kJa, never).wav == "RIFF key=no other=no voice=female-low" && k->starts() == 1);
        }
        {   // 문장 하나를 못 읽은 것은 작업자를 살려 둔다
            auto k = make("refuse");
            for (int i = 0; i < 4; ++i) CHECK(k->synthesize(kJa, never).err == E::Failed);
            CHECK(k->starts() == 1 && k->unavailable().empty());
        }
        {   // 시간 초과는 구분되고, 연속 3회면 끈다. /dubOn(retry) 으로 다시 켠다
            auto k = make("hang", 5000, 300);
            for (int i = 0; i < 3; ++i) { CHECK(k->unavailable().empty()); CHECK(k->synthesize(kJa, never).err == E::Timeout); }
            CHECK(has(k->unavailable(), "연속") && k->synthesize(kJa, never).err == E::Missing && k->starts() == 3 && filesLeft() == 0);
            k->retry(); CHECK(k->unavailable().empty());
        }
        {   // 시작이 멈추면 한 번에 끈다
            auto k = make("hang-start", 300);
            CHECK(k->synthesize(kJa, never).err == E::Timeout && has(k->unavailable(), "연속") && k->starts() == 1);
        }
        for (const char* mode : {"exit", "not-ready", "no-file"}) { auto k = make(mode); const auto r = k->synthesize(kJa, never); CHECK(r.err == E::Failed && r.wav.empty() && !r.detail.empty()); }
        {   // 종료는 합성이 끝나기를 기다리지 않는다
            auto k = make("hang", 5000, 20000);
            SynthResult r; std::thread t([&] { r = k->synthesize(kJa, never); });
            Sleep(500); const ULONGLONG start = GetTickCount64(); k->shutdown(); t.join();
            CHECK(GetTickCount64() - start < 5000 && r.err == E::Cancelled && !fs::exists(mine));
        }
        {   // 런타임이 없으면 작업자를 띄우지 않는다
            kokoro::Kokoro::Config cfg; cfg.runtime = root / L"none"; cfg.worker = root / L"none.py"; cfg.outBase = root / L"out";
            kokoro::Kokoro k(cfg);
            CHECK(has(k.unavailable(), "런타임 없음") && k.synthesize(kJa, never).err == E::Missing && k.starts() == 0);
        }
        {   // 시작할 때 앞선 실행이 남긴 폴더는 지우고, 실행 중인 다른 앱의 폴더는 둔다
            const fs::path stale = root / L"out" / L"1", live = root / L"out" / L"2";
            fs::create_directories(stale); fs::create_directories(live);
            std::ofstream(stale / L"lock") << ""; std::ofstream(stale / L"dub-1.wav") << "old"; std::ofstream(live / L"dub-1.wav") << "busy";
            HANDLE held = CreateFileW((live / L"lock").c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_FLAG_DELETE_ON_CLOSE, nullptr);
            { kokoro::OutDir d(root / L"out"); CHECK(!fs::exists(stale) && fs::exists(live / L"dub-1.wav") && fs::exists(d.path())); }
            CloseHandle(held);
        }
        CHECK(kokoro::topValue(R"({"path":"a\"ok","x":{"ok":false},"ok": true,"id": 7})", "ok") == "true");
        CHECK(kokoro::topValue(R"({"id": 7})", "id") == "7" && kokoro::topValue("garbage", "id").empty());
        fs::remove_all(root, ec);
        _putenv_s("OLLAMA_API_KEY", ""); _putenv_s("SUZUNE_TEST_SECRET", "");
    }

    // CHR-01~03 (Issue #58): 지문은 대화와 같은 호출에서 받아 나눈다. 맥락·/debug 는 원문, 번역·음성은 대사만.
    {
        const std::string withScene = base + "== narration ==\nSCENE-STYLE\n";
        const auto st = parsePersona(withScene);
        CHECK(st.ok() && st.narration == "SCENE-STYLE" && !has(st.system, "SCENE-STYLE"));
        CHECK(parsePersona(base + "== narration ==\na\n== narration ==\nb\n").err == PersonaState::Err::Format);
        const auto shipped = loadPersonaFile(std::filesystem::u8path(REFERENCE_PERSONA));
        CHECK(shipped.ok() && !shipped.narration.empty() && !has(shipped.system, shipped.narration));

        FakeHttp f; OllamaProvider p(f, [] { return std::string("sk-test"); }, st);
        CommandContext c; auto synth = std::make_shared<FakeSynth>(); c.dub.synth = synth;
        const std::string raw = "[scene:shy] 시선이 옆으로 비켜 간다.\n\n뜬금없네.";
        f.queue = {said(raw), said(kJa), said("다음")};
        const auto r = handleInput(p, c, "Q1");
        CHECK(r.ok && r.text == "뜬금없네." && r.scene == "시선이 옆으로 비켜 간다." && r.emotion == "shy" && f.bodies.size() == 1);  // 호출 수는 늘지 않는다
        CHECK(has(f.bodies[0], "SCENE-STYLE") && has(f.bodies[0], "[scene:") && count(f.bodies[0], "\"role\":\"system\"") == 1);
        CHECK(c.turns.back().text == raw);  // /debug 는 모델 원문
        CHECK(dubTranslate(p, c, r.dub).ok && has(f.bodies[1], "{\"role\":\"user\",\"content\":\"뜬금없네.\"}") && !has(f.bodies[1], "비켜") && !has(f.bodies[1], "scene"));
        handleInput(p, c, "Q2"); CHECK(has(f.bodies[2], jsonEscape(raw)));  // 맥락도 원문

        // 지문 구역이 없는 인격: 요청이 전과 같고 응답을 나누지 않는다
        FakeHttp g; OllamaProvider q(g, [] { return std::string("sk-test"); }, parsePersona(base));
        g.queue = {said(raw)}; CommandContext n; const auto plain = handleInput(q, n, "Q");
        CHECK(plain.text == raw && plain.scene.empty() && plain.emotion.empty());
        CHECK(g.bodies[0] == R"({"model":"gpt-oss:120b","stream":false,"messages":[{"role":"system","content":"ID\u000a\u000aV\u000a\u000aC\u000a\u000a)" + jsonEscape(languageLine("ko")) + R"(\u000a\u000a)" + jsonEscape(kBoundaryInstruction) + R"("},{"role":"user","content":"Q"}]})");

        auto split = [](const std::string& t) { ChatResult x{true, t}; splitScene(x); return x; };
        // CHR-02: 형식이 틀리거나 지문만 있거나 모르는 감정이면 원문 그대로가 대사다
        for (const char* bad : {"[scene:shy] 지문만 있어.", "[scene:shy] 지문만 있어.\n  \n", "[scene:angry] 모르는 감정.\n대사", "[scene:Shy] 대문자.\n대사",
                                "[scene:shy]\n지문이 비었어", "[scene:shy 닫지 않음\n대사", "[scene:shy\n] 줄이 갈림\n대사", "대사 먼저\n[scene:shy] 뒤의 지문", "[지문:shy] 다른 표시\n대사", "", "[scene:"}) {
            const auto x = split(bad); CHECK(x.text == bad && x.scene.empty() && x.emotion.empty());
        }
        std::string longScene = "[scene:shy] "; for (int i = 0; i < 161; ++i) longScene += "가"; longScene += "\n대사";
        CHECK(split(longScene).text == longScene);  // 한 줄에 답을 다 쓴 경우 회색으로 삼키지 않는다
        for (const char* name : {"shy", "annoyed", "surprised", "concerned", "pleased", "tired"}) CHECK(split(std::string("[scene:") + name + "] 지문.\n대사").emotion == name);
        const auto none = split("\r\n [scene:none] 등을 편다.\r\n\r\n    들여쓴 코드\n둘째 줄");
        CHECK(none.scene == "등을 편다." && none.emotion.empty() && none.text == "    들여쓴 코드\n둘째 줄");  // 대사의 들여쓰기는 둔다
        const auto html = split("[scene:pleased] <img src=x onerror=1>\n대사");
        CHECK(html.scene == "<img src=x onerror=1>");  // 글자 그대로 넘기고 화면은 textContent 로만 넣는다

        // 모의 응답으로 감정 6종을 시험할 수 있다
        MockProvider mock(false);
        const std::pair<const char*, const char*> cues[] = {{"부끄러움", "shy"}, {"언짢음", "annoyed"}, {"놀람", "surprised"}, {"걱정", "concerned"}, {"누그러짐", "pleased"}, {"지침", "tired"}};
        for (const auto& cue : cues) { CommandContext m; const auto x = handleInput(mock, m, std::string(cue.first) + " 시험"); CHECK(x.ok && x.emotion == cue.second && !x.scene.empty() && !has(x.text, "[scene")); }
        { CommandContext m; const auto x = handleInput(mock, m, "지문 시험"); CHECK(x.emotion.empty() && !x.scene.empty()); }
        { CommandContext m; const auto x = handleInput(mock, m, "안녕"); CHECK(x.scene.empty() && x.emotion.empty()); }
    }

    // LAT-01, LAT-03 (Issue #58): 번역에만 think low. /debug 에는 번역·첫 조각 합성 시간이 숫자로만 남는다.
    {
        FakeHttp f; OllamaProvider p(f, [] { return std::string("sk-test"); }, parsePersona(base));
        CommandContext c; auto synth = std::make_shared<FakeSynth>(); c.dub.synth = synth;
        const fs::path dir = fs::temp_directory_path() / "suzune_dub_debug"; std::error_code ec; fs::remove_all(dir, ec); c.info.debugDir = dir.string();
        auto debug = [&] { const auto d = handleInput(p, c, "/debug"); std::ifstream in(fs::u8path(d.text.substr(d.text.find('\n') + 1)), std::ios::binary); return std::string((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>()); };
        f.queue = {said("답1"), said(kJa)}; f.during = [] { Sleep(30); };
        const auto r = handleInput(p, c, "Q1");
        CHECK(has(debug(), "- 번역 시간(ms): 없음") && has(debug(), "- 첫 조각 합성 시간(ms): 없음"));
        CHECK(dubTranslate(p, c, r.dub).ok);
        CHECK(f.bodies.size() == 2 && !has(f.bodies[0], "\"think\"") && count(f.bodies[1], "\"think\":\"low\"") == 1);
        synth->during = [] { Sleep(30); };
        CHECK(dubAudio(c, r.dub, 1).ok && has(debug(), "- 첫 조각 합성 시간(ms): 없음"));  // 첫 조각만 잰다
        CHECK(dubAudio(c, r.dub, 0).ok);
        CHECK(c.turns[0].translateMs >= 15 && c.turns[0].synthMs >= 15);
        const std::string body = debug();
        CHECK(has(body, "- 번역 시간(ms): " + std::to_string(c.turns[0].translateMs) + "\n") && has(body, "- 첫 조각 합성 시간(ms): " + std::to_string(c.turns[0].synthMs) + "\n"));
        CHECK(!has(body, "これは"));  // 일본어 문장은 남지 않는다
        // 번역 실패도 시간은 남고, 호출하지 않은 취소에는 없다. 답마다 자기 턴에 적힌다
        f.during = nullptr; f.queue = {said("답2"), status(500)}; const auto r2 = handleInput(p, c, "Q2"); CHECK(!dubTranslate(p, c, r2.dub).ok && c.turns[1].translateMs >= 0 && f.bodies.size() == 4);  // 재시도 없음
        f.queue = {said("답3")}; const auto r3 = handleInput(p, c, "Q3"); c.dub.cancel(); CHECK(dubTranslate(p, c, r3.dub).cancelled && c.turns[2].translateMs == -1 && c.turns[0].synthMs >= 15);
        fs::remove_all(dir, ec);
    }

    // LAT-02 (Issue #58): 작업자를 미리 켠다. 꺼짐·런타임 없음에서는 켜지 않고, 시작 실패는 첫 합성의 실패로 전과 같이 보인다.
    {
        CommandContext c; auto synth = std::make_shared<FakeSynth>(); c.dub.synth = synth;
        c.dub.on = false; c.dub.warm(); synth->why = "런타임 없음."; c.dub.on = true; c.dub.warm(); CHECK(synth->warms == 0);
        synth->why.clear(); c.dub.warm(); CHECK(synth->warms == 1 && synth->texts.empty());
        { CommandContext n; n.dub.warm(); }  // 합성기가 없는 실행

        wchar_t self[MAX_PATH]; GetModuleFileNameW(nullptr, self, MAX_PATH);
        const fs::path root = fs::temp_directory_path() / L"suzune_warm_test"; std::error_code ec; fs::remove_all(root, ec);
        auto make = [&](const std::string& mode, DWORD startMs = 5000) {
            kokoro::Kokoro::Config cfg; cfg.runtime = root / L"runtime"; cfg.outBase = root / L"out";
            cfg.command = L"\"" + std::wstring(self) + L"\" --fake-worker=" + std::wstring(mode.begin(), mode.end()); cfg.startupMs = startMs;
            return std::make_unique<kokoro::Kokoro>(cfg);
        };
        const auto never = [] { return false; };
        using E = SynthResult::Err;
        { auto k = make("ok"); k->warm(); k->warm(); CHECK(k->starts() == 1); CHECK(k->synthesize(kJa, never).err == E::None && k->starts() == 1); k->shutdown(); CHECK(!fs::exists(root / L"out" / std::to_wstring(GetCurrentProcessId()))); k->warm(); CHECK(k->starts() == 1); }
        {   // 미리 켜는 중에 온 첫 합성은 같은 작업자를 쓴다
            auto k = make("slow-start"); std::thread t([&] { k->warm(); }); Sleep(100); CHECK(k->unavailable().empty() && k->synthesize(kJa, never).err == E::None); t.join(); CHECK(k->starts() == 1);
        }
        {   // 시작이 멈춤: 첫 합성이 시간 초과를 알리고 끈다. 다시 20초를 기다리지 않는다
            auto k = make("hang-start", 600); k->warm(); CHECK(k->unavailable().empty());
            const ULONGLONG t0 = GetTickCount64(); const auto r = k->synthesize(kJa, never);
            CHECK(r.err == E::Timeout && !r.detail.empty() && GetTickCount64() - t0 < 400 && has(k->unavailable(), "연속") && k->starts() == 1);
        }
        {   // 시작 실패: 첫 합성이 같은 문구를 보이고, 그다음 합성은 다시 시작한다
            auto k = make("not-ready"); k->warm();
            const auto r = k->synthesize(kJa, never); CHECK(r.err == E::Failed && has(r.detail, "준비되지") && k->starts() == 1);
            CHECK(k->synthesize(kJa, never).err == E::Failed && k->starts() == 2);
        }
        {   // 미리 켜기 실패 뒤의 /dubOn(retry): 지난 실패를 알리지 않고 작업자를 새로 켠다
            auto k = make("hang-start", 600); k->warm(); k->retry();
            CHECK(k->synthesize(kJa, never).err == E::Timeout && k->starts() == 2);
        }
        {   // 미리 켜는 중에 온 /dubOn 도 같다
            auto k = make("hang-start", 600); std::thread t([&] { k->warm(); }); Sleep(200); k->retry();
            CHECK(k->synthesize(kJa, never).err == E::Timeout && k->starts() == 2); t.join();
        }
        {   // 종료는 시작이 끝나기를 기다리지 않는다
            auto k = make("hang-start", 20000); std::thread t([&] { k->warm(); }); Sleep(300);
            const ULONGLONG t0 = GetTickCount64(); k->shutdown(); t.join(); CHECK(GetTickCount64() - t0 < 5000 && !fs::exists(root / L"out" / std::to_wstring(GetCurrentProcessId())));
        }
        { kokoro::Kokoro::Config cfg; cfg.runtime = root / L"none"; cfg.worker = root / L"none.py"; cfg.outBase = root / L"out"; kokoro::Kokoro k(cfg); k.warm(); CHECK(k.starts() == 0); }
        fs::remove_all(root, ec);
    }

    // Issue #113 VOICEVOX: 가짜 HTTP 와 아무 일도 안 하는 가짜 엔진 프로세스만 쓴다
    {
        using E = SynthResult::Err;
        CHECK(voicevox::urlEncode("a b&=\xE3\x81\x82") == "a%20b%26%3D%E3%81%82");
        std::string q = "{\"speedScale\":1.0,\"pitchScale\":0.0,\"intonationScale\":1.0}";
        CHECK(voicevox::setNumber(q, "speedScale", 1.15) && voicevox::setNumber(q, "intonationScale", 0.75) && has(q, "\"speedScale\":1.15") && has(q, "\"intonationScale\":0.75}") && !voicevox::setNumber(q, "none", 1));
        CHECK(!voicevox::locate(L"C:\\x", L"C:\\y").installable && voicevox::locate(L"C:\\x", L"C:\\y").dir == L"C:\\x");
        CHECK(voicevox::locate(L"", L"C:\\no-such-dir").installable && voicevox::locate(L"", L"").dir.empty());
        CHECK(voicevox::freePort() != 0);

        std::vector<std::string> paths; std::string sent; int synthStatus = 200;
        voicevox::Engine::Config c;
        c.command = L"C:\\Windows\\System32\\ping.exe -n 60 127.0.0.1";
        c.http = [&](const wchar_t*, const std::string& path, const std::string& body) {
            paths.push_back(path);
            HttpResponse r; r.err = HttpResponse::Err::None; r.status = 200;
            if (path.rfind("/audio_query", 0) == 0) r.body = "{\"speedScale\":1.0,\"pitchScale\":0.0,\"intonationScale\":1.0}";
            else if (path.rfind("/synthesis", 0) == 0) { sent = body; r.status = synthStatus; r.body = "RIFF" + std::string(60, 'x'); }
            return r;
        };
        voicevox::Engine engine(c);
        const auto never = [] { return false; };
        CHECK(engine.speak("あ", {}, [] { return true; }).err == E::Cancelled && paths.empty());
        const SynthResult ok = engine.speak("あ", {40, 1.15, 1.3}, never);
        CHECK(ok.err == E::None && ok.wav.rfind("RIFF", 0) == 0 && engine.port() != 0);
        CHECK(paths.size() == 3 && paths[0] == "/version" && paths[1] == "/audio_query?speaker=40&text=%E3%81%82" && paths[2] == "/synthesis?speaker=40");
        CHECK(has(sent, "\"speedScale\":1.15") && has(sent, "\"intonationScale\":1.30") && has(sent, "\"pitchScale\":0.0,"));
        CHECK(engine.speak("あ", {40, 1.0, 1.0, -0.05}, never).err == E::None && has(sent, "\"pitchScale\":-0.05"));
        synthStatus = 500;
        for (int i = 0; i < 3; ++i) CHECK(engine.speak("あ", {}, never).err == E::Failed);
        CHECK(!engine.unavailable().empty() && engine.speak("あ", {}, never).err == E::Missing);
        engine.retry(); synthStatus = 200;
        CHECK(engine.unavailable().empty() && engine.speak("あ", {}, never).err == E::None);
        engine.shutdown();
        CHECK(engine.speak("あ", {}, never).err == E::Cancelled);

        voicevox::Engine::Config dies; dies.command = L"C:\\Windows\\System32\\cmd.exe /c exit 1"; dies.startupMs = 5000;
        dies.http = [](const wchar_t*, const std::string&, const std::string&) { Sleep(300); return HttpResponse(); };
        voicevox::Engine dead(dies);
        CHECK(dead.speak("あ", {}, never).err == E::Failed && !dead.unavailable().empty());  // 시작 실패는 바로 끈다
        voicevox::Engine::Config none; none.dir = L"C:\\no-such-dir";
        CHECK(!voicevox::Engine(none).installed() && voicevox::Engine(none).speak("あ", {}, never).err == E::Missing);
    }

    std::printf(failures ? "FAILED %d\n" : "all passed\n", failures);
    return failures ? 1 : 0;
}
