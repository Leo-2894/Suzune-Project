// 답과 일본어를 한 번에 받는 시제품(Issue #158 순서 0). 지어낸 글과 이 PC의 가짜 서버(127.0.0.1)만 쓴다. 실제 모델·음성 엔진을 부르지 않고 소리를 내지 않는다.
#include <winsock2.h>
#include <ws2tcpip.h>
#include "../tools/dub-proto/measure.hpp"
#include <cstdio>

static int failures = 0;
#define CHECK(c) do { if (!(c)) { std::printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); ++failures; } } while (0)

static size_t charEnd(const std::string& s, size_t i) { do ++i; while (i < s.size() && (static_cast<unsigned char>(s[i]) & 0xC0) == 0x80); return i; }

struct Split { const char* name; std::string raw, korean, japanese; bool marked; };
static const std::vector<Split> splits = {
    {"보통", "안녕.\n둘째 줄이야.\n[ja]\n[normal]こんにちは。二行目よ。", "안녕.\n둘째 줄이야.", "[normal]こんにちは。二行目よ。", true},
    {"줄들이 앞에 있음", "[scene:shy] 고개를 돌린다.\n알았어.\n[task:launch] 메모장 > Notepad\n[mem:new] 사용자는 차를 좋아한다.\n\n[ja]\n[soft]分かったわ。", "[scene:shy] 고개를 돌린다.\n알았어.\n[task:launch] 메모장 > Notepad\n[mem:new] 사용자는 차를 좋아한다.", "[soft]分かったわ。", true},
    {"표시 뒤에 바로 이어짐", "응.\n [JA] [normal]ええ。", "응.", "[normal]ええ。", true},
    {"일본어 없음", "안녕.\n반가워.", "안녕.\n반가워.", "", false},
    {"표시만 있음", "안녕.\n[ja]\n", "안녕.", "", true},
    {"표시가 틀림(낱말)", "안녕.\n[일본어]\n[normal]こんにちは。", "안녕.", "", false},
    {"표시가 틀림(괄호)", "안녕.\n【ja】\nこんにちは。", "안녕.", "", false},
    {"표시가 빠짐", "안녕.\n[normal]こんにちは。\n[happy]元気?", "안녕.", "", false},
    {"줄 가운데의 표시는 답", "설정에 [ja] 라고 적어.\n끝.", "설정에 [ja] 라고 적어.\n끝.", "", false},
    {"답에 든 일본어는 답", "이렇게 말해.\nありがとう。", "이렇게 말해.\nありがとう。", "", false},
    {"비슷한 줄은 답", "[jam] 은 잼이야.\n[ja", "[jam] 은 잼이야.\n[ja", "", false},
};

// ---- 가짜 서버: 응답 요청이면 정해 둔 글을 이벤트로 나눠 흘려 보내고, 토큰 갱신이면 가짜 토큰을 준다 ----
struct Play { std::string text; size_t step = 0, bytes = 0; bool cut = false; int pauseMs = 0; int status = 200; };  // step: 이벤트 하나의 글자 수(0 통째로), bytes: 한 번에 보내는 바이트(0 통째로), cut: 완료 신호 없이 끊는다, pauseMs: 일본어 앞에서 쉰다
struct Server {
    SOCKET l = INVALID_SOCKET; unsigned short port = 0; std::atomic<bool> stop{false}; std::thread th; std::mutex m;
    std::function<Play(const std::string& body)> play; std::vector<std::string> bodies;
    Server() {
        WSADATA w{}; WSAStartup(MAKEWORD(2, 2), &w); l = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
        sockaddr_in a{}; a.sin_family = AF_INET; a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        bind(l, reinterpret_cast<sockaddr*>(&a), sizeof a); listen(l, 8); int n = sizeof a; getsockname(l, reinterpret_cast<sockaddr*>(&a), &n); port = ntohs(a.sin_port);
        th = std::thread([this] { while (!stop) { fd_set f; FD_ZERO(&f); FD_SET(l, &f); timeval tv{0, 50000}; if (select(0, &f, nullptr, nullptr, &tv) <= 0) continue; const SOCKET c = accept(l, nullptr, nullptr); if (c != INVALID_SOCKET) { handle(c); closesocket(c); } } });
    }
    ~Server() { stop = true; th.join(); closesocket(l); WSACleanup(); }
    std::string url(const char* path) const { return "http://127.0.0.1:" + std::to_string(port) + path; }
    static void put(SOCKET c, const std::string& s) { send(c, s.data(), static_cast<int>(s.size()), 0); }
    static void chunk(SOCKET c, const std::string& s) { char h[16]; std::snprintf(h, sizeof h, "%zx\r\n", s.size()); put(c, h + s + "\r\n"); }
    void handle(SOCKET c) {
        const int yes = 1; setsockopt(c, IPPROTO_TCP, TCP_NODELAY, reinterpret_cast<const char*>(&yes), sizeof yes);
        std::string req; char buf[8192]; size_t head = std::string::npos, need = 0;
        while (head == std::string::npos || req.size() < head + 4 + need) {
            const int g = recv(c, buf, sizeof buf, 0); if (g <= 0) return; req.append(buf, static_cast<size_t>(g));
            if (head == std::string::npos && (head = req.find("\r\n\r\n")) != std::string::npos) if (const size_t at = onecall::lower(req).find("content-length:"); at < head) need = std::strtoul(req.c_str() + at + 15, nullptr, 10);
        }
        if (req.find("/token") < req.find("\r\n")) { const std::string b = R"({"access_token":"FAKEACCESS-1","token_type":"Bearer","expires_in":3600})"; put(c, "HTTP/1.1 200 OK\r\nContent-Length: " + std::to_string(b.size()) + "\r\nConnection: close\r\n\r\n" + b); return; }
        const std::string body = req.substr(head + 4); Play p; { std::lock_guard<std::mutex> lk(m); bodies.push_back(body); p = play(body); }
        if (p.status != 200) { put(c, "HTTP/1.1 " + std::to_string(p.status) + " No\r\nContent-Length: 2\r\nConnection: close\r\n\r\n{}"); return; }
        put(c, "HTTP/1.1 200 OK\r\nContent-Type: text/event-stream\r\nTransfer-Encoding: chunked\r\nConnection: close\r\n\r\n");
        auto flow = [&](const std::string& s) { for (size_t i = 0; i < s.size();) { const size_t n = p.bytes ? (std::min)(p.bytes, s.size() - i) : s.size(); chunk(c, s.substr(i, n)); i += n; } };
        const size_t ja = p.text.find("[ja]\n"); bool waited = false;
        flow("data: {\"type\":\"response.output_item.added\",\"output_index\":0,\"item\":{\"type\":\"reasoning\"}}\n\n" "data: {\"type\":\"response.output_item.added\",\"output_index\":1,\"item\":{\"type\":\"message\",\"phase\":\"final_answer\"}}\n\n");
        for (size_t i = 0; i < p.text.size();) {
            if (p.pauseMs && !waited && ja != std::string::npos && i >= ja + 5) { waited = true; Sleep(static_cast<DWORD>(p.pauseMs)); }
            size_t e = p.step ? i : p.text.size(); for (size_t k = 0; k < p.step && e < p.text.size(); ++k) e = charEnd(p.text, e);
            flow("event: x\r\ndata: {\"type\":\"response.output_text.delta\",\"output_index\":1,\"delta\":\"" + jsonEscape(p.text.substr(i, e - i)) + "\"}\r\n\r\n"); i = e;
        }
        if (p.cut) return;
        flow("data: {\"type\":\"response.completed\",\"response\":{\"usage\":{\"input_tokens\":120,\"output_tokens\":7,\"output_tokens_details\":{\"reasoning_tokens\":3}}}}\n\n"); put(c, "0\r\n\r\n");
    }
};
static bool has(const std::string& s, const std::string& w) { return s.find(w) != std::string::npos; }
static std::string slurp(const measure::fs::path& p) { std::ifstream f(p, std::ios::binary); return {std::istreambuf_iterator<char>(f), {}}; }

// 제품의 공급자·목소리(Speaker, VOICEVOX 엔진)를 그대로 쓰고, 모델과 엔진의 HTTP 만 가짜다. 이름은 지어낸 것이다
struct Rig {
    measure::fs::path dir; Server server; std::unique_ptr<chatgpt::Auth> auth; std::unique_ptr<onecall::Stream> stream; std::shared_ptr<voicevox::Engine> engine; std::unique_ptr<Speaker> speaker;
    std::vector<std::string> heard; double speed = 0;
    Rig() {
        dir = measure::fs::temp_directory_path() / ("suzune-onecall-" + std::to_string(GetCurrentProcessId()));
        std::error_code ec; measure::fs::remove_all(dir, ec); measure::fs::create_directories(dir);
        chatgpt::writeSaved(dir / "chatgpt.dat", {"urn:uuid:00000000-0000-0000-0000-000000000000", "oaiapp_FAKECLIENT0123456789", "FAKEREFRESH-1"});
        stream = std::make_unique<onecall::Stream>(server.url("/responses"));
        auth = std::make_unique<chatgpt::Auth>(*stream, dir / "chatgpt.dat", chatgpt::Endpoints{server.url(""), "", server.url("/token"), "", "", server.url("/responses")});
        voicevox::Engine::Config c; c.command = L"C:\\Windows\\System32\\ping.exe -n 60 127.0.0.1";
        c.http = [this](const wchar_t*, const std::string& path, const std::string& body) {
            HttpResponse r; r.status = 200; const size_t t = path.find("&text=");
            if (t != std::string::npos) { std::string s; for (size_t i = t + 6; i < path.size(); ++i) if (path[i] == '%') { s += static_cast<char>(std::strtoul(path.substr(i + 1, 2).c_str(), nullptr, 16)); i += 2; } else s += path[i]; heard.push_back(s); r.body = R"({"speedScale":1.0,"intonationScale":1.0,"pitchScale":0.0})"; }
            else if (path.rfind("/synthesis", 0) == 0) { speed = std::strtod(body.c_str() + body.find("speedScale") + 12, nullptr); r.body = "RIFF" + std::string(60, '\0'); }
            else r.body = "\"0.26.2\"";
            return r;
        };
        engine = std::make_shared<voicevox::Engine>(c);
        speaker = std::make_unique<Speaker>(std::make_shared<kokoro::Kokoro>(kokoro::Kokoro::Config{}), engine);
        speaker->set({"", "", "", "", nameread::parseAnswer("綾森 香澄 / アヤモリ カスミ / 香澄")});
    }
    ~Rig() { speaker.reset(); engine.reset(); std::error_code ec; measure::fs::remove_all(dir, ec); }
    measure::Setup setup(const char* out, int budget) {
        measure::Setup s{*auth, *stream, [] { return std::string("fake-model"); }, loadPersonaFile(REFERENCE_PERSONA), speaker->setting().name, "abc",
                         [this](const std::string& t, const std::string& e) { return speaker->speakAs(t, e, [] { return false; }); }, nullptr, dir / out, budget};
        return s;
    }
};

static const std::string kKorean = "[scene:pleased] 고개를 끄덕인다.\n알았어. 바로 할게.\n[task:launch] 메모장 > Notepad\n[mem:new] 사용자는 저녁에 차를 마신다.";
static bool koreanKept(const measure::Side& d) { return d.ok && d.text == "알았어. 바로 할게." && d.scene == "고개를 끄덕인다." && d.emotion == "pleased" && d.task == "launch" && d.taskWords == "메모장 > Notepad" && d.mem == "사용자는 저녁에 차를 마신다."; }

static void streaming() {
    Rig rig; CHECK(rig.speaker->usesEngine());
    const measure::Setup s = rig.setup("one", 99); measure::Runner runner(s); std::string sys, why;
    std::error_code ec; measure::fs::create_directories(s.out / "wav", ec);
    measure::Item it; it.id = "t"; it.text = "메모장 켜 줘"; it.old = it.pair = true; it.memory = {"사용자는 아침형이다.", "사용자는 고양이를 키운다."}; CHECK(measure::notes(it, sys));
    CHECK(has(sys, "\n1. (") && has(sys, "아침형") && has(sys, "\n2. (") && has(sys, "[작업 형식]") && has(sys, "[알림 형식]"));
    struct Case { const char* name; std::string tail; const char* bad; size_t heard; bool cut = false; };
    const std::vector<Case> cases = {
        {"정상", "\n[ja]\n[soft]分かったわ。[normal]すぐにやるわね。", "", 1},
        {"일본어 없음", "", "일본어 없음", 0},
        {"표시가 틀림", "\n[일본어]\n[soft]分かったわ。すぐにやるわね。", "표시가 틀림", 0},
        {"한글 섞임", "\n[ja]\n[soft]分かったわ、すぐにやるわね。[normal]바로 開くわよ、待ってて。", "한글이 섞임", 1},
        {"줄이 섞임", "\n[ja]\n[soft]分かったわ、すぐにやるわね。\n[task:launch] メモ帳 > Notepad", "앱의 줄이 섞임", 1},
        {"일본어에서 끊김", "\n[ja]\n[soft]分かったわ、すぐにやるわね。[normal]それから、次の", "중간에 끊김", 1, true},
    };
    for (const Case& c : cases) for (const auto& [step, bytes] : std::vector<std::pair<size_t, size_t>>{{0, 0}, {1, 0}, {5, 7}, {0, 1}}) {  // 통째로, 한 글자씩, UTF-8 글자와 이벤트 가운데, 한 바이트씩
        rig.server.play = [&](const std::string&) { return Play{kKorean + c.tail, step, bytes, c.cut}; }; rig.heard.clear();
        const measure::Side d = runner.fresh(it, sys);
        const bool fine = koreanKept(d) && d.calls == 1 && d.bad == c.bad && rig.heard.size() >= c.heard && (c.heard || rig.heard.empty()) && (d.audio >= 0) == (c.heard > 0) && !has(d.text, "ja");
        if (!fine) std::printf("  %s, %zu글자, %zu바이트: 꼴 '%s', 들린 조각 %zu\n", c.name, step, bytes, d.bad.c_str(), rig.heard.size());
        CHECK(fine);
        for (const std::string& h : rig.heard) CHECK(!dubtext::hasHangul(h));
        CHECK(std::none_of(rig.heard.begin(), rig.heard.end(), [](const std::string& h) { return has(h, "次の"); }));  // 끝나지 않은 문장은 읽지 않는다
    }
    // 한국어 쪽에서 끊기면 전과 같은 실패다
    rig.server.play = [](const std::string&) { return Play{"알았어. 바로", 1, 0, true}; }; rig.heard.clear();
    { const measure::Side d = runner.fresh(it, sys); CHECK(!d.ok && d.bad == "답이 없음" && rig.heard.empty() && d.ended == "중간에 끊김"); }
    // 이름이 두 이벤트로 나뉘어 와도 음성을 만들기 전에 가나가 된다. 빠르기는 1.3배다
    rig.server.play = [](const std::string&) { return Play{"나는 여기 있어.\n[ja]\n[normal]私は綾森香澄よ。[normal]香澄と呼んで。", 1, 3}; }; rig.heard.clear();
    runner.fresh(it, sys); { std::string all; for (const auto& h : rig.heard) all += h; CHECK(has(all, "アヤモリカスミ") && has(all, "カスミと") && !has(all, "綾") && !has(all, "香")); CHECK(rig.speed > 1.29 && rig.speed < 1.31); }
    // 일본어가 오기 전에 한국어 답이 돌아온다(기다리지 않는다)
    rig.server.play = [](const std::string&) { return Play{kKorean + "\n[ja]\n[soft]分かったわ、すぐにやるわね。", 3, 0, false, 600}; };
    { const measure::Side d = runner.fresh(it, sys); CHECK(koreanKept(d) && d.checked < d.japanese - 300 && d.korean <= d.checked && d.audio >= d.japanese && d.received >= d.japanese); }
    // 점검에 걸린 답: 다시 받는 호출을 막고 첫 답을 남긴다. 그 일본어로는 음성을 만들지 않는다
    rig.server.play = [](const std::string&) { return Play{"Sure, I will open it right now for you.\n[ja]\n[normal]すぐに開くわね、待ってて。"}; }; rig.heard.clear(); const int before = rig.stream->calls;
    { const measure::Side d = runner.fresh(it, sys); CHECK(rig.stream->calls == before + 1 && d.calls == 1 && !d.guard.empty() && has(d.text, "Sure") && rig.heard.empty() && d.audio < 0 && !d.ja.empty()); }
    // 새 방법의 요청은 지금 방법의 요청에 지시 하나를 더한 것이다
    rig.server.play = [](const std::string&) { return Play{"응."}; }; rig.server.bodies.clear(); runner.fresh(it, sys); runner.today(it, sys);
    { std::string a = rig.server.bodies.at(0); const std::string b = rig.server.bodies.at(1); const std::string add = "{\"role\":\"developer\",\"content\":\"" + jsonEscape(onecall::instruction(s.persona, nameread::translateNote(s.reading))) + "\"},";
      const size_t at = a.find(add); CHECK(at != std::string::npos); if (at != std::string::npos) a.erase(at, add.size()); CHECK(a == b); CHECK(has(b, "CPU 사용률 14%") && !has(b, "[ja]") && rig.server.bodies.size() == 3); }
}

// ---- 한국어 쪽 거르기 ----
static void filters() {
    struct Tag { const char *korean, *said, *want; };
    for (const Tag& t : std::vector<Tag>{
        {"[happy] 호두네. 바꿔 둘게.\n[mem:1] 강아지 이름은 호두다.", "이름 바꿨어", "호두네. 바꿔 둘게.\n[mem:1] 강아지 이름은 호두다."},
        {"[scene:pleased] 웃는다.\n[Soft]잘했네. [normal] 쉬어…[sad]그래.", "합격했어", "[scene:pleased] 웃는다.\n잘했네. 쉬어…그래."},
        {"［happy］\n좋아.", "응", "좋아."},
        {"[happy] 이렇게 적으면 돼.", "표시로 [happy]를 붙여 줘", "[happy] 이렇게 적으면 돼."},
        {"[중요] 물 마셔.\n[1] 처음\n[HAPPY HOUR] 전단이야.", "괄호로 제목 붙여 줘", "[중요] 물 마셔.\n[1] 처음\n[HAPPY HOUR] 전단이야."},
        {"목록에서 [happy] 칸을 봐.\n```\n[sad]\nx=1\n```", "응", "목록에서 [happy] 칸을 봐.\n```\n[sad]\nx=1\n```"},
    }) { const std::string got = onecall::withoutTags(t.korean, t.said); if (got != t.want) std::printf("  <%s>\n", got.c_str()); CHECK(got == t.want); }

    struct Memo { const char *text, *said; bool marked, bad; };
    for (const Memo& m : std::vector<Memo>{
        {"계산기 > Calc 열어 줄게 는 안 됨, task line only maybe no dialogue? Need say \"계산기 열게.\" then task.", "계산기 켜 줘", false, true},
        {"The user wants calc. 응.", "계산기 켜 줘", false, true},
        {"열게. so the user need only task line, then say", "계산기 켜 줘", true, true},
        {"대사는 짧게. 작업 줄은 뒤에 붙인다. 계산기 열게.", "계산기 켜 줘", false, true},
        {"안녕.\nこんにちは。", "안녕", false, true},
        // 멀쩡한 답
        {"계산기 열게.", "계산기 켜 줘", false, false},
        {"NVIDIA GeForce RTX 4070 SUPER야.", "내 그래픽카드 뭐야", true, false},
        {"I need you to say only the truth, then answer the user.", "이거 영어로 번역해 줘", false, false},
        {"I should reply only then.", "한 문장 더\n영어 문장 하나 만들어 줘", true, false},
        {"for line in open(path): print(line)  # only user task", "파이썬으로 파일 읽는 코드 짜 줘", false, false},
        {"이렇게 해.\n```\nneed = user.task; only(line)\nthen say\n```\n끝이야.", "방법 알려 줘", false, false},
        {"Need You Now, Only You, Say Something, Maybe 정도.", "노래 추천해 줘", true, false},
        {"\"그대로 두라\"는 뜻이야. only, then, say 세 낱말도 봐.", "let it be 가 무슨 뜻이야?", false, false},
        {"ありがとう", "일본에서 고맙다고 할 때 뭐라고 해?", false, false},
        {"병원에서 들은 지시대로 쉬어.", "다리를 삐었어", false, false},
        {"102야.", "17 곱하기 6은?", false, false},
    }) { const char* why = onecall::broken(m.text, m.said, m.marked); if ((why != nullptr) != m.bad) std::printf("  '%s': %s\n", m.text, why ? why : "멀쩡함"); CHECK((why != nullptr) == m.bad); }

    // 더한 지시: 줄였지만 캐릭터의 dub 글과 이름 규칙은 그대로이고, 일본어를 빠뜨리지 말라는 말로 끝난다
    const PersonaState p = loadPersonaFile(REFERENCE_PERSONA); const std::string note = nameread::translateNote(nameread::parseAnswer("綾森 香澄 / アヤモリ カスミ / 香澄")), all = onecall::instruction(p, note);
    std::printf("더한 지시 %zu자(dub %zu자, 이름 규칙 %zu자)\n", dubtext::chars(all), dubtext::chars(p.dub), dubtext::chars(note));
    CHECK(dubtext::chars(all) < 1600 && has(all, p.dub) && has(all, note) && all.rfind("빠뜨리지 않는다.") == all.size() - std::strlen("빠뜨리지 않는다."));
}

// 걸린 답과 못 쓰는 일본어: 재는 동안에는 적기만 하고, fallback 이면 정해진 만큼만 더 부른다
static void fallbacks() {
    Rig rig; measure::Setup s = rig.setup("fall", 99); std::error_code ec; measure::fs::create_directories(s.out / "wav", ec);
    measure::Item it; it.id = "f"; it.text = "계산기 켜 줘"; it.old = true; std::string sys; CHECK(measure::notes(it, sys));
    const std::string memo = "계산기 > Calc 열어 줄게 는 안 됨, task line only maybe no dialogue? Need say then task.";
    std::string answer; bool cut = false;
    rig.server.play = [&](const std::string& b) {
        if (has(b, "[일본어 더빙")) return Play{answer, 4, 0, cut};
        if (!has(b, "[작업 형식]")) return Play{"[soft]訳した方の答えよ。"};
        return Play{"계산기 열게.\n[task:launch] 계산기 > Calc"};
    };
    const auto go = [&](bool fallback) { s.fallback = fallback; rig.heard.clear(); { std::lock_guard<std::mutex> lk(rig.server.m); rig.server.bodies.clear(); } return measure::Runner(s).fresh(it, sys); };
    const auto heard = [&](const char* w) { return std::any_of(rig.heard.begin(), rig.heard.end(), [&](const std::string& h) { return has(h, w); }); };

    // 대사가 없는 답: 지어낸 일본어를 버리고 아무것도 더 부르지 않는다
    for (const bool f : {false, true}) { answer = "[task:volume.set] 35\n[ja]\n[normal]音量を35にしてちょうだい。"; const measure::Side d = go(f); CHECK(d.ok && d.silent && d.calls == 1 && d.task == "volume.set" && d.ja.empty() && d.audio < 0 && rig.heard.empty() && d.broken.empty()); }
    // 남은 감정 표시: 대사에서 빠지고 일본어의 감정은 그대로다
    answer = "[happy] 호두네. 바꿔 둘게.\n[ja]\n[happy]ホドゥなのね。覚えておくわ。"; { const measure::Side d = go(false); CHECK(d.ok && d.text == "호두네. 바꿔 둘게." && d.head.emotion == "happy" && d.bad.empty()); }
    // 알림 줄의 일본어 반쪽은 그 줄에 남는다
    answer = "알려 줄게.\n[remind:+10] 물 마시기 | 水を飲む\n[ja]\n[normal]知らせるわ、待っていて。"; { const measure::Side d = go(false); CHECK(d.remind.size() == 1 && has(d.remind[0], "| 水を飲む") && !has(d.ja, "水を")); }

    // 망가진 답: 재는 동안에는 막고 적는다. 표시가 있어 일본어가 왔어도 읽지 않는다
    for (const char* tail : {"", "\n[ja]\n[normal]電卓を開くわね、待ってて。"}) {
        answer = memo + tail; const measure::Side d = go(false); CHECK(d.calls == 1 && !d.broken.empty() && has(d.bad, "망가진 답") && d.ja.empty() && d.audio < 0 && rig.heard.empty());
        // 제품에서: 새 지시를 뺀 대화 한 번, 번역 한 번. 답과 줄은 다시 받은 것이고 앞의 일본어는 읽지 않는다
        const measure::Side e = go(true); CHECK(e.calls == 3 && !e.broken.empty() && e.text == "계산기 열게." && e.task == "launch" && e.bad.empty() && e.audio >= 0 && heard("訳した方") && !heard("電卓"));
        const std::vector<std::string> sent = rig.server.bodies; CHECK(sent.size() == 3); rig.server.bodies.clear(); measure::Runner(s).today(it, sys);
        CHECK(sent.size() == 3 && rig.server.bodies.size() == 1 && sent[1] == rig.server.bodies[0] && !has(sent[2], "no dialogue"));  // 다시 받는 요청은 지금 방법의 대화 요청과 글자까지 같다
    }
    // 일본어를 못 쓰면 번역을 한 번만 부른다. 한국어 답은 그대로다
    struct Bad { const char *tail, *why; bool cut = false; };
    for (const Bad& b : std::vector<Bad>{{"", "일본어 없음"}, {"\n[일본어]\n[soft]開くわね、待っていて。", "표시가 틀림"}, {"\n[ja]\n바로 開くわよ、待っていて。", "한글이 섞임"}, {"\n[ja]\n開くわよ、待っていて。\n[task:launch] x > y", "앱의 줄이 섞임"}, {"\n[ja]\n開くわよ、待っていて。それから次の", "중간에 끊김", true}}) {
        answer = std::string("계산기 열게.") + b.tail; cut = b.cut;
        const measure::Side d = go(false); CHECK(d.calls == 1 && d.bad == b.why && d.text == "계산기 열게.");
        const measure::Side e = go(true); const bool fine = e.calls == 2 && e.bad.empty() && e.text == "계산기 열게." && heard("訳した方") && e.audio >= 0; if (!fine) std::printf("  %s: 호출 %d, 꼴 '%s'\n", b.why, e.calls, e.bad.c_str()); CHECK(fine);
    }
    cut = false; answer = "계산기 열게.\n[ja]\n[normal]電卓を開くわね。"; { const measure::Side d = go(true); CHECK(d.calls == 1 && d.bad.empty() && heard("電卓")); }  // 멀쩡하면 더 부르지 않는다
    // 보이지 않는 토큰 수와 받은 이벤트의 종류
    { const measure::Side d = go(false); CHECK(d.thought == 3 && has(d.events, "response.output_text.delta") && has(d.events, "response.completed 1개") && has(d.outputs, "0:reasoning 0바이트") && has(d.outputs, "1:message/final_answer " + std::to_string(answer.size()) + "바이트")); }
}

// 쌍 여섯: 번역까지 견줄 것 하나, 나머지는 한국어와 줄만. 자리의 답과 일본어가 새지 않는다
static void manyPairs() {
    Rig rig; std::vector<measure::Item> items; std::string report;
    CHECK(measure::parseItems(R"([{"id":"a","text":"x","pair":true}])", items) != "" && measure::parseItems(R"([{"id":"a","text":"x","old":true,"pair":1}])", items) != "");
    CHECK(measure::parseItems(R"([{"id":"v1","text":"말하나","old":true,"pair":true},{"id":"v2","text":"말둘","old":true,"pair":false},{"id":"v3","text":"대사없이","old":true},{"id":"v4","text":"망가져","old":true},{"id":"v5","text":"빠뜨려","old":true},{"id":"v6","text":"말여섯","old":true}])", items) == "" && items[0].pair && !items[1].pair);
    int need = 0; for (const auto& it : items) need += measure::callsFor(it, true) + measure::callsFor(it, false); CHECK(need == 13);
    std::vector<std::string> order;
    rig.server.play = [&](const std::string& b) {
        const bool one = has(b, "[일본어 더빙"); const auto ask = [&](const char* w) { return has(b, std::string("\"content\":\"") + w + "\"}]"); };
        if (!one && !has(b, "[작업 형식]")) { order.push_back("번역"); return Play{"[soft]今の方の答えよ。 "}; }
        order.push_back(one ? "새" : "대화"); Play p;
        if (ask("대사없이")) p.text = one ? "[task:volume.set] 35\n[ja]\n[normal]下げてちょうだい、お願い。" : "[task:volume.set] 35";
        else if (ask("망가져")) p.text = one ? "task line only, maybe say then" : kKorean;
        else if (ask("빠뜨려")) p.text = one ? "알려 줄게.\n[remind:+10] 물 마시기\n[ja]\n[normal]知らせるわ、待っていて。" : "알려 줄게.\n[remind:+10] 물 마시기 | 水を飲む";
        else p.text = one ? kKorean + "  \n[ja]\n[soft] 新しい方の答えよ。 \n[normal] 二つ目の文よ。\n" : kKorean;
        return p;
    };
    const measure::Setup s = rig.setup("many", need);
    CHECK(measure::run(items, s, report) == 0 && rig.stream->calls == need);
    CHECK((order == std::vector<std::string>{"새", "대화", "번역", "대화", "새", "새", "대화", "대화", "새", "새", "대화", "대화", "새"}));
    json::Value p, l, r, k; const std::string lines = slurp(s.out / "for-b" / "lines.json"), pairs = slurp(s.out / "for-b" / "pairs.json");
    CHECK(json::parse(pairs, p) && json::parse(lines, l) && json::parse(slurp(s.out / "for-b" / "rest.json"), r) && json::parse(slurp(s.out / "key.json"), k));
    const json::Value *pv = p.get("말"), *lv = l.get("말"), *rv = r.get("말"); const bool sized = pv && lv && rv && pv->items.size() == 1 && lv->items.size() == 5 && rv->items.size() == 5 && k.items.size() == 6; CHECK(sized); if (!sized) return;
    CHECK(has(pairs, "\"新しい方の答えよ。二つ目の文よ。\"") && has(pairs, "\"今の方の答えよ。\""));  // 앞뒤 빈칸이 없는 같은 꼴
    for (const char* leak : {"일본어\"", "答え", "知らせる", "ちょうだい", "새 방법", "지금", "번역", "망가", "[ja]"}) CHECK(!has(lines, leak));
    CHECK(k.items[0].str("파일") == "pairs" && k.items[4].str("파일") == "lines" && rv->items[0].get("답")->str("일본어") == "新しい方の答えよ。二つ目の文よ。");
    for (size_t i = 0; i < lv->items.size(); ++i) { const json::Value& row = lv->items[i]; CHECK(row.str("id") == k.items[i + 1].str("id") && row.get("가")->fields.size() == row.get("나")->fields.size() && !row.get("가")->get("일본어") && !row.get("나")->get("일본어")); }
    { const json::Value& row = lv->items[3]; const std::string side = k.items[4].str("새 방법"), other = side == "가" ? "나" : "가"; CHECK(row.str("id") == "v5" && row.get(side.c_str())->get("알림")->items[0].s == "[remind:+10] 물 마시기" && has(row.get(other.c_str())->get("알림")->items[0].s, "水を飲む")); }
    // 합계: 대사 없는 v3 은 빼고, 망가진 v4 는 못 만든 것으로 센다
    CHECK(has(report, "앱이 걸러 낸 망가진 답: 1개 v4(") && has(report, "뺀 말: 1개 v3\n") && has(report, "대사가 있는 말: 0개\n") && has(report, "넣은 쌍 1, 지금 방법의 시각이 없어 뺀 쌍 0") && has(report, "1초 이하 4/5(합격선 5)") && has(report, "일본어 4/5(합격선 5)") && has(report, "한국어 끝(같은 6개): 쌍마다 뺀") && has(report, "두 가운데값의 차이"));
    CHECK(has(report, "v4(지문·작업·기억)") && has(report, "v5(알림의 일본어)") && !has(report, "v1(") && has(report, "모델 호출 13회") && !has(report, "알려 줄게") && !has(report, "答え"));
    CHECK(has(slurp(s.out / "records.json"), "\"생각 토큰\":3") && measure::run(items, rig.setup("short", need - 1), report) == 3);  // 모자라면 넘기지 않는다
}

// 셈에서 빼는 것과 넣는 것, 거르기 전의 글을 담은 가린 자료
static void counting() {
    CHECK(measure::masked("[Soft] ええ。\n[gentle]そうね、大丈夫よ。［mem:new］ 何か [0]") == "ええ。[표시]そうね、大丈夫よ。[표시] 何か [표시]");
    struct Pair { const char *id, *fresh, *today; };
    static const std::string gone = "\x01";  // 응답하지 못함
    const std::vector<Pair> all = {
        {"w1", "열게.\n[ja]\n[normal]開くわね、待ってて。\n[task:launch] x > y", "열게."},
        {"w2", "[task:launch] 계산기 > Calc\n[ja]\n[normal]電卓を開いてちょうだい。", "열게.\n[task:launch] 계산기 > Calc"},
        {"w3", "[remind:+10] 물 마시기 | 水を飲む", "[remind:+10] 물 마시기 | 水を飲む"},
        {"w4", "[scene:pleased] 고개를 든다.\n[ja]\n[normal]顔を上げるわ、ゆっくり。", "안녕."},
        {"w5", "\n[ja]\n[normal]何か言ってちょうだい。", "안녕."},
        {"w6", "열어 줄게 는 안 됨, so task line only, maybe say then\n[ja]\n[normal]隠した日本語よ、これは。", "안녕."},
        {"w7", "안녕.\n[일본어]\n[normal]印が違うわね、これは。", "안녕."},
        {"w8", "안녕.\n[ja]\n[normal]普通の答えよ、これは。", "\x01"},
        {"w9", "Sure, I will open it right now for you.\n[ja]\n[normal]すぐに開くわね、待ってて。", "안녕."},
    };
    std::string text; for (const Pair& p : all) text += std::string(text.empty() ? "[" : ",") + "{\"id\":\"" + p.id + "\",\"text\":\"말" + p.id + "\",\"old\":true,\"pair\":true}";
    Rig rig; std::vector<measure::Item> items; std::string report; CHECK(measure::parseItems(text + "]", items) == "");
    rig.server.play = [&](const std::string& b) {
        const bool one = has(b, "[일본어 더빙"); Play p; p.text = "[soft]今の方の答えよ。";
        if (one || has(b, "[작업 형식]")) for (const Pair& x : all) if (has(b, std::string("말") + x.id)) { p.text = one ? x.fresh : x.today; if (p.text == gone) p.status = 500; }
        return p;
    };
    const measure::Setup s = rig.setup("count", 27); CHECK(measure::run(items, s, report) == 0);
    // 줄만 있는 w2, w3 만 뺀다. 지문만 있는 w4, 빈 답 w5, 망가진 w6, 답 점검에 걸린 w9 는 못 맞춘 것이다
    CHECK(has(report, "뺀 말: 2개 w2 w3(제품은 빈 답으로 봄)\n") && has(report, "대사가 있는 말: 1개 w2\n") && has(report, "가운데값 끝없음(합격선 500)") && has(report, "1초 이하 2/7(합격선 7)") && has(report, "일본어 1/7(합격선 7)"));
    CHECK(has(report, "한국어 끝(같은 8개)") && has(report, "답 점검에 걸린 답: 1개 w9(answer_language)\n") && has(report, "넣은 쌍 2, 지금 방법의 시각이 없어 뺀 쌍 1") && has(report, "걸러 낸 망가진 답: 1개 w6(영어 메모)\n"));
    json::Value p, k; const std::string pairs = slurp(s.out / "for-b" / "pairs.json"), records = slurp(s.out / "records.json"); CHECK(json::parse(pairs, p) && json::parse(slurp(s.out / "key.json"), k));
    const auto fresh = [&](size_t i, const char* what) { const json::Value* v = p.get("말"); return v && i < v->items.size() && i < k.items.size() ? v->items[i].get(k.items[i].str("새 방법").c_str())->str(what) : std::string("?"); };
    CHECK(fresh(5, "대사") == "열어 줄게 는 안 됨, so task line only, maybe say then" && fresh(5, "일본어") == "隠した日本語よ、これは。" && fresh(6, "일본어") == "印が違うわね、これは。");  // 거르기 전의 글
    CHECK(fresh(0, "일본어") == "開くわね、待ってて。[표시] x > y" && has(records, "待ってて。\\u000a[task:launch] x > y"));
    CHECK(fresh(1, "일본어").empty() && fresh(3, "일본어").empty() && fresh(4, "일본어").empty());
    for (const char* leak : {"망가", "걸러", "영어 메모", "[ja]", "[task:launch] x"}) CHECK(!has(pairs, leak));
    CHECK(has(records, "\"망가짐\":\"영어 메모\"") && !has(report, "隠した"));
}

static void wholeRun() {
    Rig rig; std::vector<measure::Item> items; std::string report;
    CHECK(measure::parseItems("[]", items) != "" && measure::parseItems(R"([{"id":"a","text":"x"},{"id":"A","text":"y"}])", items) != "" && measure::parseItems(R"([{"id":"../a","text":"x"}])", items) != "");
    CHECK(measure::parseItems(R"([{"id":"a","text":"x","context":{"history":[{"role":"system","text":"x"}]}}])", items) != "");
    const std::string list = R"([{"id":"u1","text":"하나","old":true,"pair":true},{"id":"u2","text":"둘","old":false,"context":{"history":[{"role":"user","text":"앞말"},{"role":"assistant","text":"앞답"}],"memory":["사용자는 차를 좋아한다."]}},{"id":"u3","text":"셋","old":true,"pair":true},{"id":"u4","text":"넷"}])";
    CHECK(measure::parseItems(list, items) == "" && items.size() == 4 && items[0].old && !items[3].old && items[1].history.size() == 2);
    std::vector<std::string> order;
    rig.server.play = [&](const std::string& b) {
        if (has(b, "[일본어 더빙")) { order.push_back("새"); return Play{kKorean + "\n[ja]\n[soft]新しい方の答えよ。"}; }
        if (!has(b, "[작업 형식]")) { order.push_back("번역"); return Play{"[soft]今の方の答えよ。"}; }
        order.push_back("대화"); return Play{kKorean};
    };
    const measure::Setup s = rig.setup("run", 8);
    CHECK(measure::run(items, s, report) == 0 && rig.stream->calls == 8);
    CHECK((order == std::vector<std::string>{"새", "대화", "번역", "새", "대화", "번역", "새", "새"}));  // 앞뒤 차례가 번갈아 바뀐다
    CHECK(has(rig.server.bodies[3], "앞말") && has(rig.server.bodies[3], "차를 좋아한다") && !has(rig.server.bodies[4], "앞말") && !has(rig.server.bodies[4], "차를 좋아한다"));
    const std::string pairs = slurp(s.out / "for-b" / "pairs.json"), rest = slurp(s.out / "for-b" / "rest.json"), key = slurp(s.out / "key.json"), raw = slurp(s.out / "raw.json"), records = slurp(s.out / "records.json");
    json::Value p, k, v; CHECK(json::parse(pairs, p) && json::parse(rest, v) && json::parse(key, k) && json::parse(raw, v) && v.items.size() == 4 && json::parse(records, v) && v.items.size() == 6);
    CHECK(json::parse(rest, v) && v.get("말") && v.get("말")->items.size() == 2 && v.str("캐릭터 파일 sha256") == "abc");
    const json::Value* rows = p.get("말"); CHECK(rows && rows->items.size() == 2 && k.items.size() == 2);
    if (rows && rows->items.size() == 2 && k.items.size() == 2) for (size_t i = 0; i < 2; ++i) {  // 자리의 답은 key.json 에만 있고 맞다
        const json::Value& r = rows->items[i]; const std::string side = k.items[i].str("새 방법"), other = side == "가" ? "나" : "가";
        CHECK(r.str("id") == k.items[i].str("id") && r.get(side.c_str())->str("일본어") == "新しい方の答えよ。" && r.get(other.c_str())->str("일본어") == "今の方の答えよ。" && r.get(side.c_str())->str("대사") == "알았어. 바로 할게.");
        CHECK(r.fields.size() == 3 && r.get("가")->fields.size() == r.get("나")->fields.size());
    }
    for (const char* leak : {"새 방법", "지금", "ms", "토큰", "[ja]", "[soft]", "호출", "끝난"}) CHECK(!has(pairs, leak) && !has(rest, leak));
    CHECK(has(report, "모델 호출 8회") && has(report, "4/4") && !has(report, "하나") && !has(report, "答え") && !has(report, "알았어") && has(report, measure::shaOf(pairs)) && has(raw, "[ja]") && has(raw, "완료 신호"));
    CHECK(measure::fs::exists(s.out / "wav" / "u1-new-1.wav") && measure::fs::exists(s.out / "wav" / "u1-old-1.wav") && !has(slurp(s.out / "requests.txt"), "FAKEACCESS"));

    // 세 번 이어서 실패하면 멈추고, 실패한 호출도 한 번으로 센다. 다시 부르지 않는다
    rig.server.play = [](const std::string&) { Play p; p.status = 500; return p; }; const int had = rig.stream->calls;
    CHECK(measure::run(items, rig.setup("stop", 99), report) == 3 && rig.stream->calls == had + 3 && has(report, "이어서 실패해 멈췄어"));
}

int main() {
    // ---- 어디서 나뉘어 와도 한국어 답과 일본어가 똑같이 갈린다 ----
    for (const Split& s : splits) for (size_t step = 0; step < 40; ++step) {  // 0 은 통째로, 그 밖은 step 글자씩
        onecall::Splitter p;
        for (size_t i = 0; i < s.raw.size();) { size_t e = step ? i : s.raw.size(); for (size_t k = 0; k < step && e < s.raw.size(); ++k) e = charEnd(s.raw, e); p.feed(s.raw.substr(i, e - i)); i = e; }
        p.finish();
        const bool ok = p.korean == s.korean && p.japanese.substr((std::min)(p.japanese.size(), p.japanese.find_first_not_of(" \n"))) == s.japanese && p.marked == s.marked;
        if (!ok) { std::printf("  %s, %zu글자씩\n", s.name, step); CHECK(ok); break; }
    }
    // ---- 일본어 조각: 어디서 나뉘어 와도 글과 감정이 제품이 통째로 나눈 것과 같고, 첫 조각은 다 오기 전에 나온다 ----
    for (const char* ja : {"\n[soft]分かったわ。[normal]すぐにやるわね。待っていて。", "[normal]ええ。[happy]本当に良かったじゃない！！頑張ったのね…？[sad]でも、少しだけ心配だったのよ。",
                           "[normal]今日はとても寒いから、出かける前に上着を忘れないように気をつけなさいね、いいかしら。[shy]……別に、心配しているわけじゃないわ", "感情の印がない文よ。\n二行目も読むわ。"}) {
        const std::string text = ja; const auto flat = [](const std::vector<dubtext::Part>& v) { std::vector<std::string> o; for (const auto& x : v) for (size_t i = 0; i < x.text.size();) { const size_t e = charEnd(x.text, i); o.push_back(x.text.substr(i, e - i) + x.emotion); i = e; } return o; };
        for (size_t step = 1; step < 30; ++step) {
            onecall::Pieces p; std::vector<dubtext::Part> got; size_t early = 0;
            for (size_t i = 0; i < text.size();) { size_t e = i; for (size_t k = 0; k < step && e < text.size(); ++k) e = charEnd(text, e); for (auto& x : p.feed(text.substr(i, e - i))) got.push_back(x); i = e; if (i < text.size()) early = got.size(); }
            for (auto& x : p.feed("", true)) got.push_back(x);
            const bool same = flat(got) == flat(dubtext::tagged(text)) && (early > 0 || step > 8) && got[0].text.size() < text.size() / 2 + 12;
            if (!same) { std::printf("  %zu글자씩:", step); for (const auto& x : got) std::printf(" <%s|%s>", x.emotion.c_str(), x.text.c_str()); std::puts(""); CHECK(same); break; }
        }
    }
    filters();
    streaming();
    fallbacks();
    manyPairs();
    counting();
    wholeRun();
    if (failures) { std::printf("%d개 실패\n", failures); return 1; }
    std::puts("모두 통과"); return 0;
}
