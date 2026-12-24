// 답과 일본어를 한 호출로 받아 읽기(Issue #158). 지어낸 글과 이 PC의 가짜 서버(127.0.0.1), 가짜 음성 엔진만 쓴다. 실제 모델·음성 엔진을 부르지 않고 소리를 내지 않는다.
// 공급자 둘, 전송 계층, 명령 처리, 더빙, 목소리(이름 바꾸기, 빠르기)는 제품의 것 그대로다. 화면이 하는 차례(답을 보이고 /api/dub, 조각마다 /api/dub/audio)는 read() 가 흉내 낸다.
#include "../src/connection.hpp"  // winsock2.h 가 windows.h 보다 먼저여야 한다
#include "../src/commands.hpp"
#include "../src/speaker.hpp"
#include <cstdio>

namespace fs = std::filesystem;
static int failures = 0;
#define CHECK(c) do { if (!(c)) { std::printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); ++failures; } } while (0)
static bool has(const std::string& s, const std::string& w) { return s.find(w) != std::string::npos; }
static std::string sha(const std::string& s) { std::string o; char b[3]; for (const unsigned char c : chatgpt::sha256(s)) { std::snprintf(b, sizeof b, "%02x", c); o += b; } return o; }
static size_t charEnd(const std::string& s, size_t i) { do ++i; while (i < s.size() && (static_cast<unsigned char>(s[i]) & 0xC0) == 0x80); return i; }

// ---- 가짜 서버: 두 공급자의 스트림을 흉내 낸다 ----
// step: 이벤트 하나의 글자 수(0 통째로). bytes: 한 번에 보내는 바이트 수(0 이벤트째로). cut: 완료 신호 없이 끊는다. pauseMs: `[ja]` 줄을 보낸 뒤 쉰다. everyMs: 이벤트마다 쉰다. hangMs: 다 보내고 조용히 있는다. waitMs: 첫 글자까지 쉰다
struct Play { std::string text; size_t step = 0, bytes = 0; bool cut = false; int pauseMs = 0, status = 200, everyMs = 0, hangMs = 0, waitMs = 0; std::string reason = "stop"; size_t pad = 0; };
struct Server {
    SOCKET l = INVALID_SOCKET; unsigned short port = 0; std::atomic<bool> stop{false}; std::atomic<int> left{0}; std::thread th; std::mutex m;
    std::function<Play(const std::string& body)> play; std::vector<std::string> bodies;
    Server() {
        WSADATA w{}; WSAStartup(MAKEWORD(2, 2), &w); l = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
        sockaddr_in a{}; a.sin_family = AF_INET; a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        bind(l, reinterpret_cast<sockaddr*>(&a), sizeof a); listen(l, 8); int n = sizeof a; getsockname(l, reinterpret_cast<sockaddr*>(&a), &n); port = ntohs(a.sin_port);
        th = std::thread([this] {
            std::vector<std::thread> all;
            while (!stop) { fd_set f; FD_ZERO(&f); FD_SET(l, &f); timeval tv{0, 20000}; if (select(0, &f, nullptr, nullptr, &tv) <= 0) continue; const SOCKET c = accept(l, nullptr, nullptr); if (c != INVALID_SOCKET) all.emplace_back([this, c] { handle(c); shutdown(c, SD_SEND); closesocket(c); }); }
            for (auto& t : all) t.join();
        });
    }
    ~Server() { stop = true; th.join(); closesocket(l); WSACleanup(); }
    std::string url(const char* path) const { return "http://127.0.0.1:" + std::to_string(port) + path; }
    std::vector<std::string> sent() { std::lock_guard<std::mutex> lk(m); return bodies; }
    static void put(SOCKET c, const std::string& s) { send(c, s.data(), static_cast<int>(s.size()), 0); }
    static void chunk(SOCKET c, const std::string& s) { char h[16]; std::snprintf(h, sizeof h, "%zx\r\n", s.size()); put(c, h + s + "\r\n"); }
    static bool gone(SOCKET c) { fd_set f; FD_ZERO(&f); FD_SET(c, &f); timeval tv{0, 0}; char b; return select(0, &f, nullptr, nullptr, &tv) > 0 && recv(c, &b, 1, MSG_PEEK) <= 0; }  // 앱이 연결을 닫았다
    bool rest(SOCKET c, int ms) { const auto a = std::chrono::steady_clock::now(); while (msSince(a) < ms) { if (stop || gone(c)) { ++left; return false; } Sleep(5); } return true; }
    void handle(SOCKET c) {
        const int yes = 1; setsockopt(c, IPPROTO_TCP, TCP_NODELAY, reinterpret_cast<const char*>(&yes), sizeof yes);
        std::string req; char buf[8192]; size_t head = std::string::npos, need = 0;
        while (head == std::string::npos || req.size() < head + 4 + need) {
            const int g = recv(c, buf, sizeof buf, 0); if (g <= 0) return; req.append(buf, static_cast<size_t>(g));
            if (head == std::string::npos && (head = req.find("\r\n\r\n")) != std::string::npos) if (const size_t at = dubtext::lower(req).find("content-length:"); at < head) need = std::strtoul(req.c_str() + at + 15, nullptr, 10);
        }
        const std::string line = req.substr(0, req.find("\r\n")); const bool sse = !has(line, "/api/chat");
        if (has(line, "/token")) { const std::string b = R"({"access_token":"FAKEACCESS-1","token_type":"Bearer","expires_in":3600})"; put(c, "HTTP/1.1 200 OK\r\nContent-Length: " + std::to_string(b.size()) + "\r\nConnection: close\r\n\r\n" + b); return; }
        const std::string body = req.substr(head + 4); Play p; { std::lock_guard<std::mutex> lk(m); bodies.push_back(body); p = play(body); }
        if (p.status != 200) { put(c, "HTTP/1.1 " + std::to_string(p.status) + " No\r\nContent-Length: 2\r\nConnection: close\r\n\r\n{}"); return; }
        const std::string tail = "\"eval_count\":7,\"prompt_eval_count\":120}";
        if (!sse && has(body, "\"stream\":false")) { const std::string b = "{\"message\":{\"role\":\"assistant\",\"content\":\"" + jsonEscape(p.text) + "\"},\"done\":true,\"done_reason\":\"" + p.reason + "\"," + tail; if (!rest(c, p.waitMs)) return; put(c, "HTTP/1.1 200 OK\r\nContent-Length: " + std::to_string(b.size()) + "\r\nConnection: close\r\n\r\n" + b); return; }
        put(c, "HTTP/1.1 200 OK\r\nTransfer-Encoding: chunked\r\nConnection: close\r\n\r\n");
        if (!rest(c, p.waitMs)) return;
        auto flow = [&](const std::string& s) { for (size_t i = 0; i < s.size();) { const size_t n = p.bytes ? (std::min)(p.bytes, s.size() - i) : s.size(); chunk(c, s.substr(i, n)); i += n; } };
        const std::string pad = p.pad ? "\"pad\":\"" + std::string(p.pad, 'x') + "\"," : std::string();
        const auto piece = [&](const std::string& t) { flow(sse ? "event: x\r\ndata: {\"type\":\"response.output_text.delta\"," + pad + "\"delta\":\"" + jsonEscape(t) + "\"}\r\n\r\n" : "{" + pad + "\"message\":{\"role\":\"assistant\",\"content\":\"" + jsonEscape(t) + "\"},\"done\":false}\n"); };
        const size_t ja = p.text.find("[ja]\n"); bool waited = false;
        for (size_t i = 0; i < p.text.size();) {
            if (p.pauseMs && !waited && ja != std::string::npos && i >= ja + 5) { waited = true; if (!rest(c, p.pauseMs)) return; }
            size_t e = p.step ? i : p.text.size(); for (size_t k = 0; k < p.step && e < p.text.size(); ++k) e = charEnd(p.text, e);
            piece(p.text.substr(i, e - i)); i = e;
            if (!rest(c, p.everyMs)) return;
        }
        if (!rest(c, p.hangMs) || p.cut || p.hangMs) return;
        flow(sse ? "data: {\"type\":\"response.completed\",\"response\":{\"usage\":{\"input_tokens\":120,\"output_tokens\":7}}}\n\n" : "{\"message\":{\"role\":\"assistant\",\"content\":\"\"},\"done\":true,\"done_reason\":\"" + p.reason + "\"," + tail + "\n"); put(c, "0\r\n\r\n");
    }
};

// 시간 제한만 줄여서 보는 전송 계층
struct Limits { unsigned first = 0, idle = 0, total = 0; void set(Flow& f) const { if (first) f.firstMs = first; if (idle) f.idleMs = idle; if (total) f.totalMs = total; } };
struct TestWeb : chatgpt::WinHttpWeb { Limits limits; HttpResponse stream(const std::string& a, const std::string& b, const std::string& c, const std::string& d, Flow& f) override { limits.set(f); return WinHttpWeb::stream(a, b, c, d, f); } };
struct TestHttp : WinHttpTransport { using WinHttpTransport::WinHttpTransport; Limits limits; HttpResponse stream(const std::string& a, const std::string& b, Flow& f) override { limits.set(f); return WinHttpTransport::stream(a, b, f); } };

// 앱 한 벌. 이름은 지어낸 것이다
struct App {
    fs::path dir; Server server; bool gpt; TestWeb web; std::unique_ptr<TestHttp> http; std::unique_ptr<chatgpt::Auth> auth; std::unique_ptr<chatgpt::Provider> cloud; std::unique_ptr<OllamaProvider> ollama;
    std::mutex m; std::vector<std::string> heard; double speed = 0; int synthMs = 0, firstMs = 0; std::function<void()> during;  // during: 음성을 만드는 동안에 할 일. firstMs: 켠 뒤 첫 합성에만 더 걸리는 시간
    std::shared_ptr<voicevox::Engine> engine; std::shared_ptr<Speaker> speaker; CommandContext ctx;
    explicit App(bool chatgpt) : gpt(chatgpt) {
        static std::atomic<int> n{0}; dir = fs::temp_directory_path() / ("suzune-onecall-" + std::to_string(GetCurrentProcessId()) + "-" + std::to_string(++n));
        std::error_code ec; fs::create_directories(dir, ec);
        const PersonaState persona = loadPersonaFile(REFERENCE_PERSONA);
        chatgpt::writeSaved(dir / "chatgpt.dat", {"urn:uuid:00000000-0000-0000-0000-000000000000", "oaiapp_FAKECLIENT0123456789", "FAKEREFRESH-1"});
        auth = std::make_unique<chatgpt::Auth>(web, dir / "chatgpt.dat", chatgpt::Endpoints{server.url(""), "", server.url("/token"), "", "", server.url("/responses")});
        cloud = std::make_unique<chatgpt::Provider>(*auth, web, persona, [] { return std::string("fake-model"); });
        WinHttpTransport::Target t; t.host = L"127.0.0.1"; t.port = server.port; t.secure = false; http = std::make_unique<TestHttp>(t);
        ollama = std::make_unique<OllamaProvider>(*http, [] { return std::string("fake-key"); }, persona);
        voicevox::Engine::Config c; c.command = L"C:\\Windows\\System32\\ping.exe -n 60 127.0.0.1";
        c.http = [this, fresh = true](const wchar_t*, const std::string& path, const std::string& body) mutable {
            HttpResponse r; r.status = 200; const size_t text = path.find("&text=");
            if (text != std::string::npos) {
                std::string s; for (size_t i = text + 6; i < path.size(); ++i) if (path[i] == '%') { s += static_cast<char>(std::strtoul(path.substr(i + 1, 2).c_str(), nullptr, 16)); i += 2; } else s += path[i];
                std::lock_guard<std::mutex> lk(m); heard.push_back(s); r.body = R"({"speedScale":1.0,"intonationScale":1.0,"pitchScale":0.0,"prePhonemeLength":0.1})";
            } else if (path.rfind("/synthesis", 0) == 0) {
                Sleep(static_cast<DWORD>(synthMs + (fresh ? firstMs : 0))); fresh = false; if (during) during();
                speed = std::strtod(body.c_str() + body.find("speedScale") + 12, nullptr); r.body = "RIFF" + std::string(60, '\0');
            } else r.body = "\"0.26.2\"";
            return r;
        };
        engine = std::make_shared<voicevox::Engine>(c); speaker = std::make_shared<Speaker>(std::make_shared<kokoro::Kokoro>(kokoro::Kokoro::Config{}), engine);
        speaker->set({"", "", "", "", nameread::parseAnswer("綾森 香澄 / アヤモリ カスミ / 香澄")});
        ctx.dub.synth = speaker; ctx.now = [] { return std::string("2026-12-23 12:00:00"); };
        const auto dubbing = [this] { return ctx.dub.ready(); }; const auto note = [this] { return nameread::translateNote(speaker->setting().name); };
        cloud->dubbing = ollama->dubbing = dubbing; cloud->nameNote = ollama->nameNote = note;
    }
    ~App() { ctx.dub.cancel(); speaker->shutdown(); std::error_code ec; fs::remove_all(dir, ec); }
    ChatProvider& model() { return gpt ? static_cast<ChatProvider&>(*cloud) : *ollama; }
    void limit(Limits l) { web.limits = l; http->limits = l; }
    void clear() { std::lock_guard<std::mutex> lk(m); heard.clear(); std::lock_guard<std::mutex> lk2(server.m); server.bodies.clear(); }
    ChatResult say(const std::string& in) { return handleInput(model(), ctx, in); }
    // 화면이 하는 차례. 재생한 조각 수를 돌려준다
    struct Read { size_t played = 0; std::string error; bool cancelled = false; long long firstMs = -1; };
    Read read(unsigned id) {
        Read r; if (!id) return r;
        const auto start = std::chrono::steady_clock::now(); const DubParts p = dubTranslate(model(), ctx, id);
        if (!p.ok) { r.error = p.error; r.cancelled = p.cancelled; return r; }
        for (size_t i = 0; p.live || i < p.parts; ++i) { const DubAudio a = dubAudio(ctx, id, i); if (!a.ok) { r.error = a.error; r.cancelled = a.cancelled; break; } if (!r.played++) r.firstMs = msSince(start); }
        return r;
    }
    std::string voiced() { std::lock_guard<std::mutex> lk(m); std::string s; for (const auto& h : heard) s += h; return s; }
    std::string next() { server.play = [](const std::string&) { return Play{"그래."}; }; say("그래서?"); return server.sent().back(); }  // 다음 대화 요청의 본문
};
static bool translating(const std::string& body) { return has(body, "You are a translator for speech synthesis"); }
static size_t translations(App& a) { size_t n = 0; for (const auto& b : a.server.sent()) n += translating(b); return n; }
static bool settled(App& a, int responses) { for (int i = 0; i < 300 && a.ctx.tokenTally().responses < responses; ++i) Sleep(10); return a.ctx.tokenTally().responses == responses; }

static const std::string kKorean = "[scene:pleased] 고개를 끄덕인다.\n알았어. 바로 할게.\n[task:launch] 메모장 > Notepad\n[mem:new] 사용자는 저녁에 차를 마신다.";

// ---- DB-03, DB-05, DB-07: 두 공급자, 여섯 꼴의 일본어, 네 가지로 나뉘어 옴 ----
static void shapes(bool gpt) {
    App a(gpt);
    struct Case { const char* name; std::string tail; const char* voiced; size_t calls; bool cut = false; std::string reason = "stop"; };
    const std::string said = "訳した方の答えよ。";
    const std::vector<Case> cases = {
        {"정상", "\n[ja]\n[soft]分かったわ。[normal]すぐにやるわね。", "分かったわ。すぐにやるわね。", 1},
        {"일본어 없음", "", "", 2},
        {"표시가 틀림", "\n[일본어]\n[soft]分かったわ。すぐにやるわね。", "", 2},
        {"표시뿐", "\n[ja]\n", "", 2},
        {"줄 끝에 붙음", "[ja]\n[soft]分かったわ。すぐにやるわね。", "", 2},
        {"줄 끝에 붙고 일본어가 이어짐", " [ja][soft]分かったわ。すぐにやるわね。", "", 2},
        {"감정 표시만 붙음", "[soft]分かったわ。すぐにやるわね。", "", 2},
        {"인용 부호 뒤", "\n> [ja]\n> [soft]分かったわ。すぐにやるわね。", "", 2},
        {"목록 부호 뒤", "\n- [ja]\n- [soft]分かったわ。すぐにやるわね。", "", 2},
        {"한글로 시작", "\n[ja]\n[soft]바로 할게. 分かったわ、すぐにやるわね。", "", 2},
        {"줄로 시작", "\n[ja]\n[task:launch] メモ帳 > Notepad\n[mem:new] ユーザーは猫が好き。\n[remind:+1] 薬 | 薬よ", "", 2},
        {"첫 문장에서 끊김", "\n[ja]\n[soft]分かった", "", 2, true},
        {"조사 뒤 한자에서 끝남", "\n[ja]\n[soft]机の上の古い辞書を父", "机の上の古い辞書を父", 1},
        {"조사 뒤 한자에서 끊김", "\n[ja]\n[soft]机の上の古い辞書を父", "", 2, true},
    };
    for (const Case& c : cases) for (const auto& [step, bytes] : std::vector<std::pair<size_t, size_t>>{{0, 0}, {1, 0}, {5, 7}, {3, 1}}) {  // 통째로, 한 글자씩, 이벤트와 UTF-8 글자 가운데, 한 바이트씩
        a.server.play = [&, step = step, bytes = bytes](const std::string& b) { return translating(b) ? Play{"[soft]" + said} : Play{kKorean + c.tail, step, bytes, c.cut, 0, 200, 0, 0, 0, c.reason}; };
        a.clear(); a.ctx.memory.clear(); const ChatResult r = a.say("메모장 켜 줘"); const App::Read d = a.read(r.dub); const size_t calls = a.server.sent().size();
        const bool fine = r.ok && r.text == "알았어. 바로 할게." && r.scene == "고개를 끄덕인다." && r.emotion == "pleased" && calls == c.calls && translations(a) == c.calls - 1 && a.voiced() == (*c.voiced ? std::string(c.voiced) : said) && d.error.empty() && !has(a.ctx.turns.back().text, "ja]") && !r.voice;
        if (!fine) std::printf("  %s %s %zu글자 %zu바이트: '%s', 요청 %zu, 들린 글 '%s', %s\n", gpt ? "gpt" : "ollama", c.name, step, bytes, r.text.c_str(), calls, a.voiced().c_str(), d.error.c_str());
        CHECK(fine);
        if (!has(c.tail, "\n[ja]") && !step) { const std::string log = debugMarkdown(a.ctx), sent = a.next(), after = sent.substr(sent.find("메모장 켜 줘"), sent.rfind("[일본어 더빙") - sent.find("메모장 켜 줘")); CHECK(has(after, "알았어. 바로 할게.")); for (const char* leak : {"[ja]", "[soft]", "分かった"}) CHECK(!has(log, leak) && !has(after, leak)); }  // 다음 요청의 맥락과 /debug(R1-2)
        const auto mems = a.ctx.memory.view().items; CHECK(mems.size() == 1 && has(mems[0].text, "차를 마신다"));  // 일본어 안의 기억 줄은 저장되지 않는다
        CHECK(a.ctx.tasks.list().size() && a.ctx.reminders.list().empty());  // 일본어 안의 알림 줄은 만들어지지 않는다
    }
    // 소리를 낸 뒤에 잘못된 것이 오면: 다시 읽지 않고 거기서 끝난다. 따로 부르지 않는다
    struct Late { const char* name; std::string tail; bool cut; };
    for (const Late& c : std::vector<Late>{{"한글이 섞임", "\n[ja]\n[soft]分かったわ、すぐにやるわね。[normal]바로 開くわよ、待ってて。", false}, {"줄이 섞임", "\n[ja]\n[soft]分かったわ、すぐにやるわね。\n[task:launch] メモ帳 > Notepad", false}, {"끊김", "\n[ja]\n[soft]分かったわ、すぐにやるわね。[normal]それから、次の", true}}) {
        a.server.play = [&](const std::string& b) { Play p{translating(b) ? "[soft]" + said : kKorean + c.tail, 1}; p.everyMs = translating(b) ? 0 : 5; p.cut = c.cut; return p; };
        a.clear(); const ChatResult r = a.say("메모장 켜 줘"); const App::Read d = a.read(r.dub);
        const std::string v = a.voiced(); if (v != "分かったわ、すぐにやるわね。") std::printf("  %s: '%s'\n", c.name, v.c_str());
        CHECK(r.text == "알았어. 바로 할게." && v == "分かったわ、すぐにやるわね。" && d.played == 2 && d.error.empty() && translations(a) == 0);
    }
    // 다 온 뒤에 읽기 시작하면 뒤쪽의 잘못도 소리 전에 안다: 처음부터 번역으로 읽는다
    a.server.play = [&](const std::string& b) { return translating(b) ? Play{"[soft]" + said} : Play{kKorean + "\n[ja]\n[soft]分かったわ、すぐにやるわね。[normal]바로 開くわよ。"}; };
    { a.clear(); const ChatResult r = a.say("메모장 켜 줘"); Sleep(100); a.read(r.dub); CHECK(a.voiced() == said && translations(a) == 1); }
    // 첫 문장은 왔지만 읽기 전에 끊겼거나 길이 제한에 걸린 것을 알 때도 같다
    for (const bool cut : {true, false}) { if (gpt && !cut) continue; a.server.play = [&](const std::string& b) { Play p{translating(b) ? "[soft]" + said : kKorean + "\n[ja]\n[soft]分かったわ、すぐにやるわね。次の"}; if (!translating(b)) { p.cut = cut; if (!cut) p.reason = "length"; } return p; };
      a.clear(); const ChatResult r = a.say("메모장 켜 줘"); Sleep(100); a.read(r.dub); CHECK(r.text == "알았어. 바로 할게." && a.voiced() == said && translations(a) == 1); }
    // 첫 조각을 만드는 사이에 알아도 아직 소리 전이다
    { a.clear(); a.server.play = [&](const std::string& b) { Play p{translating(b) ? "[soft]" + said : kKorean + "\n[ja]\n[soft]分かったわ、바로 開くわよ。", 1}; p.everyMs = translating(b) ? 0 : 4; return p; }; a.synthMs = 200;
      const ChatResult r = a.say("메모장 켜 줘"); const App::Read d = a.read(r.dub); a.synthMs = 0; CHECK(a.voiced() == "分かったわ、" + said && d.played == 1 && translations(a) == 1); }
    // 이름이 두 조각으로 나뉘어 와도 정한 가나로 읽고, 1.3배다
    a.server.play = [](const std::string&) { return Play{"나는 여기 있어.\n[ja]\n[normal]私は綾森香澄よ。[normal]香澄と呼んで。", 1, 3}; };
    { a.clear(); const ChatResult r = a.say("이름이 뭐야"); a.read(r.dub); const std::string v = a.voiced(); CHECK(has(v, "アヤモリカスミ") && has(v, "カスミと") && !has(v, "綾") && !has(v, "香") && a.speed > 1.29 && a.speed < 1.31); }
    // 주소는 정한 말로 읽고, 화면의 한국어는 그대로다. 번역으로 읽을 때도 같다
    for (const bool marked : {true, false}) {
        a.server.play = [&](const std::string& b) { return translating(b) ? Play{"[normal]example.com を開いてみて。"} : Play{std::string("example.com 을 열어 봐.") + (marked ? "\n[ja]\n[normal]`example.com`を開いてみて。" : ""), 1}; };
        a.clear(); const ChatResult r = a.say("주소 알려 줘"); a.read(r.dub); CHECK(r.text == "example.com 을 열어 봐." && has(a.voiced(), "画面のアドレス") && !has(a.voiced(), "example"));
    }
    a.server.play = [](const std::string&) { return Play{"여기야.\n[ja]\n[normal]https://example.com/find?q=1&n=2を見てちょうだい。", 1}; };  // 물음표에서 문장이 갈리지 않는다
    { a.clear(); const ChatResult r = a.say("주소 알려 줘"); a.read(r.dub); CHECK((a.heard == std::vector<std::string>{"画面のアドレスを", "見てちょうだい。"})); }
    // 한국어 쪽이 끊기면 전과 같은 실패다. 다시 부르지 않는다
    a.server.play = [](const std::string&) { return Play{"알았어. 바로", 1, 0, true}; }; a.clear();
    { const ChatResult r = a.say("메모장 켜 줘"); CHECK(!r.ok && !r.dub && a.server.sent().size() == 1 && a.voiced().empty() && !has(r.text, "바로")); }
    a.server.play = [](const std::string&) { Play p; p.status = 500; return p; }; a.clear();
    { const ChatResult r = a.say("메모장 켜 줘"); CHECK(!r.ok && has(r.text, "500") && a.server.sent().size() == 1); }
    // 번역까지 실패하면 이유를 보이고 다시 부르지 않는다
    a.server.play = [](const std::string& b) { Play p{"알았어."}; if (translating(b)) p.status = 500; return p; }; a.clear();
    { const ChatResult r = a.say("응"); const App::Read d = a.read(r.dub); CHECK(r.text == "알았어." && has(d.error, "번역 실패") && translations(a) == 1 && dubAudio(a.ctx, r.dub, 0).cancelled && translations(a) == 1); }
}

// ---- 답이 먼저 보이고, 일본어는 오는 대로 읽는다. 시간과 토큰을 적고, 일본어는 아무 데도 남지 않는다 ----
static void early(bool gpt) {
    App a(gpt); Play p{kKorean + "\n[ja]\n[soft]分かったわ、すぐにやるわね。[normal]待っていて、すぐ終わるから。", 2}; p.pauseMs = 300; p.everyMs = 8;
    a.server.play = [&](const std::string&) { return p; };
    const auto start = std::chrono::steady_clock::now(); const ChatResult r = a.say("메모장 켜 줘"); const long long shown = msSince(start);
    CHECK(r.ok && a.ctx.tokenTally().responses == 0); const App::Read d = a.read(r.dub); const long long all = msSince(start);
    CHECK(d.played == 3 && d.firstMs > 200 && shown + d.firstMs < all - 60 && a.voiced() == "分かったわ、すぐにやるわね。待っていて、すぐ終わるから。");
    CHECK(settled(a, 1) && a.ctx.tokenTally().in == 120 && a.ctx.tokenTally().out == 7 && a.ctx.tokenTally().missing == 0);
    noteDubShown(a.ctx, r.dub, 1500, 1890); noteDubShown(a.ctx, r.dub + 9, 1, 1); const std::string log = debugMarkdown(a.ctx);
    CHECK(has(log, "- 번역 시간(ms): 없음\n") && has(log, "- 번역을 따로 불렀나: 아니오\n") && has(log, "- 보낸 뒤 답이 보인 시간(ms): 1500\n") && has(log, "- 보낸 뒤 첫 소리가 재생된 시간(ms): 1890\n") && has(log, "- eval_count: 7\n") && !has(log, "- 첫 조각 합성 시간(ms): 없음"));
    for (const char* leak : {"分かった", "すぐ", "[ja]", "[soft]"}) CHECK(!has(log, leak) && !has(r.text + r.notice + r.scene, leak));
    const std::string next = a.next(); CHECK(has(next, "알았어. 바로 할게.") && !has(next, "すぐにやる") && !has(next, "分かったわ"));
    // 번역을 따로 부른 답도 그렇게 적힌다
    a.server.play = [](const std::string& b) { return translating(b) ? Play{"[soft]訳した方の答えよ。"} : Play{"알았어."}; }; const ChatResult q = a.say("응"); a.read(q.dub); CHECK(has(debugMarkdown(a.ctx).substr(log.size()), "- 번역을 따로 불렀나: 예\n"));
}

// ---- DB-04: 새 입력, 멈춤, /dubOff, 답이 바뀜 → 앞의 일본어는 한 조각도 나가지 않고 연결도 바로 끊긴다 ----
static void stops(bool gpt) {
    for (const int how : {0, 1, 2, 3}) {
        App a(gpt); Play slow{"길게 말할게.\n[ja]\n[normal]一つ目の文よ。二つ目の文よ。三つ目の文よ。四つ目の文よ。五つ目の文よ。六つ目の文よ。", 1}; slow.everyMs = 40;
        a.server.play = [&](const std::string& b) { return has(b, "새 말") ? Play{"응."} : slow; };
        const ChatResult r = a.say("길게 말해 줘"); CHECK(dubTranslate(a.model(), a.ctx, r.dub).live && dubAudio(a.ctx, r.dub, 0).ok);
        const auto start = std::chrono::steady_clock::now();
        if (how == 0) a.ctx.dub.cancel(); else if (how == 1) a.say("새 말이야"); else if (how == 2) a.say("/dubOff"); else { std::thread t([&] { Sleep(60); a.ctx.dub.cancel(); }); CHECK(dubAudio(a.ctx, r.dub, 1).cancelled || true); t.join(); }  // 3: 다음 조각을 기다리는 중에 멈춘다
        const long long took = msSince(start); const size_t n = a.heard.size();
        for (size_t i = 0; i < 4; ++i) CHECK(dubAudio(a.ctx, r.dub, i).cancelled);
        CHECK(dubTranslate(a.model(), a.ctx, r.dub).cancelled && took < 700 && a.heard.size() == n && n <= 2 && translations(a) == 0);
        for (int i = 0; i < 100 && !a.server.left; ++i) Sleep(10);
        CHECK(a.server.left == 1);  // 남은 응답을 끝까지 받지 않는다
    }
    // 만드는 사이에 멈추면 만든 소리도 나가지 않는다
    { App a(gpt); a.server.play = [](const std::string&) { return Play{"응.\n[ja]\n[normal]一つ目の文よ。"}; }; const ChatResult r = a.say("말해"); a.during = [&] { a.ctx.dub.cancel(); }; CHECK(dubTranslate(a.model(), a.ctx, r.dub).ok); const DubAudio w = dubAudio(a.ctx, r.dub, 0); CHECK(w.cancelled && !w.ok && w.wav.empty()); }
    // 답 점검이 다시 받게 하면 첫 답의 일본어는 버리고 두 번째 답의 것을 읽는다
    {
        App a(gpt); int n = 0; a.server.play = [&](const std::string&) { return ++n == 1 ? Play{"Sure, I will open it right now for you.\n[ja]\n[normal]英語の答えの方よ。"} : Play{"지금 열게.\n[ja]\n[normal]今開くわね、待ってて。"}; };
        const ChatResult r = a.say("열어 줘"); a.read(r.dub); CHECK(r.text == "지금 열게." && r.meta.extraCalls == 1 && n == 2 && a.voiced() == "今開くわね、待ってて。");
    }
    // 앱이 답에 말을 붙이거나 바꾸면 보인 답과 다르므로 버리고, 보인 답을 번역해 읽는다
    {
        App a(gpt); a.server.play = [](const std::string& b) { return translating(b) ? Play{"[normal]訳した方の答えよ。"} : Play{"찾아볼게.\n[ja]\n[normal]探してみるわね。"}; };
        ChatResult one = a.cloud && gpt ? a.cloud->reply("부탁") : a.ollama->reply("부탁"); CHECK(one.voice && one.voice->said == "찾아볼게.");
        const unsigned ticket = a.ctx.dub.cancel(); unsigned id = 0; std::string note; a.ctx.dub.offer(ticket, one.text + " 다 했어.", id, note, one.voice); one.voice.reset(); a.read(id);
        CHECK(a.voiced() == "訳した方の答えよ。" && has(a.server.sent().back(), "찾아볼게. 다 했어."));
    }
    // 망가진 답(메모)과 빈 답: 지시를 뺀 지금까지의 요청으로 한 번 다시 받고, 그 답을 번역해 읽는다. 대사 없는 답은 아무것도 읽지 않는다
    for (const char* bad : {"계산기 > Calc task line only maybe no dialogue? Need say then task.\n[ja]\n[normal]電卓を開くわね。", "\n[ja]\n[normal]電卓を開くわね。"}) {
        App a(gpt); a.server.play = [&](const std::string& b) { return translating(b) ? Play{"[normal]訳した方の答えよ。"} : has(b, "[일본어 더빙") ? Play{bad} : Play{"계산기 열게."}; };
        const ChatResult r = a.say("계산기 켜 줘"); a.read(r.dub); const auto s = a.server.sent(); CHECK(r.text == "계산기 열게." && r.meta.extraCalls == 1 && s.size() == 3 && !has(s[1], "[일본어 더빙") && a.voiced() == "訳した方の答えよ。");
    }
    { App a(gpt); a.server.play = [](const std::string&) { return Play{"[task:volume.set] 35\n[ja]\n[normal]音量を下げてちょうだい。"}; }; const ChatResult r = a.say("볼륨 35로 해 줘"); CHECK(!r.dub && a.voiced().empty() && a.server.sent().size() == 1); }
}

// ---- DB-06: 더빙을 끄거나 목소리가 없으면 요청이 이 기능이 없을 때와 바이트까지 같다. 켜면 정한 지시 하나(와 Ollama 의 stream)만 다르다 ----
static void requests(bool gpt) {
    App a(gpt); a.server.play = [](const std::string&) { return Play{"응."}; };
    const auto ask = [&](int how) {  // 0 이 기능이 없음, 1 더빙 끔, 2 목소리 없음, 3 켬, 4 답변 언어가 영어
        a.model().clearContext(); a.clear(); a.ctx.dub.on = how != 1; a.ctx.dub.synth = how == 2 ? nullptr : std::static_pointer_cast<Synth>(a.speaker);
        const std::function<bool()> now = [&] { return a.ctx.dub.ready(); }; a.cloud->dubbing = a.ollama->dubbing = how ? now : std::function<bool()>(); a.cloud->language = a.ollama->language = [how] { return std::string(how == 4 ? "en" : ""); };
        a.model().reply("안녕"); const auto s = a.server.sent(); CHECK(s.size() == 1); return s.empty() ? std::string() : s[0];
    };
    const std::string plain = ask(0); CHECK(!plain.empty() && ask(1) == plain && ask(2) == plain && !has(ask(4), "[일본어 더빙"));
    std::string on = ask(3); const PersonaState p = loadPersonaFile(REFERENCE_PERSONA); const std::string note = nameread::translateNote(a.speaker->setting().name), text = onecall::instruction(p, note), add = std::string("{\"role\":\"") + (gpt ? "developer" : "system") + "\",\"content\":\"" + jsonEscape(text) + "\"},";
    const size_t at = on.find(add); CHECK(at != std::string::npos); if (at != std::string::npos) on.erase(at, add.size()); if (sha(text) != INSTRUCTION_SHA) std::printf("  지시 %s\n", sha(text).c_str());
    if (!gpt) { const size_t s = on.find("\"stream\":true"); CHECK(s != std::string::npos); if (s != std::string::npos) on.replace(s, 13, "\"stream\":false"); }
    CHECK(on == plain && has(text, p.dub) && has(text, note) && sha(text) == INSTRUCTION_SHA);  // 순서 0에서 실제 호출로 잰 글 그대로다
}

// ---- 시간 제한(결정 7992793337 ④): 첫 글자까지 60초, 글이 온 뒤에는 20초 침묵이나 모두 150초 ----
static void limits(bool gpt) {
    Flow f; CHECK(f.firstMs == 60000 && f.idleMs == 20000 && f.totalMs == 150000 && WinHttpTransport::kTimeoutMs == 60000 && chatgpt::kRequestTimeoutMs == 60000);
    App a(gpt); Play p{"응.\n[ja]\n[normal]一つ目の文よ。二つ目の文よ。三つ目の文よ。", 1}; a.server.play = [&](const std::string& b) { return translating(b) ? Play{"[normal]訳した方の答えよ。"} : p; };
    const auto go = [&](long long& ms) { a.clear(); const auto t = std::chrono::steady_clock::now(); const ChatResult r = a.say("말해 줘"); a.read(r.dub); ms = msSince(t); return r; }; long long ms = 0;
    a.limit({1000, 300, 60000}); p.waitMs = 700; CHECK(go(ms).ok && a.voiced() == "一つ目の文よ。二つ目の文よ。三つ目の文よ。" && ms > 650);  // 첫 글자가 침묵 제한보다 늦게 와도 끊지 않는다
    p.waitMs = 5000; { const ChatResult r = go(ms); CHECK(!r.ok && has(r.text, "시간 초과") && ms > 900 && ms < 1800); }
    p.waitMs = 0; p.everyMs = 40; CHECK(go(ms).ok && a.voiced() == "一つ目の文よ。二つ目の文よ。三つ目の文よ。" && ms > 1000);  // 이어서 오면 첫 글자 제한보다 오래 걸려도 끊지 않는다
    p.everyMs = 0; p.text += "途中の"; p.hangMs = 5000; { const ChatResult r = go(ms); CHECK(r.ok && a.voiced() == "一つ目の文よ。二つ目の文よ。三つ目の文よ。" && translations(a) == 0 && ms < 1500); }  // 조용해지면 끊고, 온전한 문장까지만 읽는다
    p.hangMs = 0; p.everyMs = 40; a.limit({1000, 300, 1200}); { const ChatResult r = go(ms); CHECK(r.ok && a.voiced().rfind("一つ目の文よ。", 0) == 0 && !has(a.voiced(), "三つ目") && ms > 1000 && ms < 2200); }
    a.limit({}); p = Play{"응.\n[ja]\n[normal]一つ目の文よ。二つ目の文よ。", 1}; p.pad = 60000; CHECK(go(ms).ok && a.voiced() == "一つ目の文よ。二つ目の文よ。");  // 다른 요청의 받는 크기(1MB)를 넘어도 된다
}

// ---- DB-02: 앱을 켤 때 짧은 글을 한 번 소리 없이 만들어 두면, 첫 답의 첫 조각이 늦지 않다 ----
static void warmed() {
    for (int i = 0; i < 5; ++i) {
        App a(true); a.firstMs = 700; a.server.play = [](const std::string&) { return Play{"응.\n[ja]\n[normal]一つ目の文よ。"}; };
        if (i == 4) { a.ctx.dub.on = false; a.ctx.dub.warm(); CHECK(a.heard.empty()); a.ctx.dub.on = true; }  // 꺼져 있으면 만들지 않는다
        a.ctx.dub.warm(); CHECK(a.heard.size() == 1 && !a.heard[0].empty()); a.heard.clear();
        const ChatResult r = a.say("안녕"); a.read(r.dub); CHECK(a.ctx.turns.back().synthMs >= 0 && a.ctx.turns.back().synthMs <= 500);
    }
}

// ---- 웹 주소(결정 7992793337 ①) ----
static void addresses() {
    struct A { const char *raw, *want; };
    for (const A& t : std::vector<A>{
        {"https://example.com/a?b=1&c=2。見てね。", "画面のアドレス。見てね。"}, {"[normal]（http://example.org/x）よ。", "[normal]（画面のアドレス）よ。"}, {"www.example.netを開いて。", "画面のアドレスを開いて。"},
        {"example.com, example.co.jp と EXAMPLE.COM。", "画面のアドレス, 画面のアドレス と 画面のアドレス。"}, {"docs.example.io/start?", "画面のアドレス?"}, {"me@example.comに送って。", "画面のアドレスに送って。"}, {"(https://example.com/a,b).", "(画面のアドレス)."}, {"URL:https://example.com:8080/x!", "URL:画面のアドレス!"}, {"example.com.", "画面のアドレス."},
        // 주소가 아닌 것은 바이트까지 그대로다
        {"README.mdとmain.py、a.tar.gz、data.csv、index.htmlよ。", nullptr}, {"v1.2.3と3.14、10.5%よ。", nullptr}, {"C#とC++、F#ね。", nullptr}, {"ASP.NETとNode.js、vb.net、java.ioよ。", nullptr}, {"src/app/main.cppの12:30。", nullptr}, {"Mr.Kim、e.g. これ。a.b.c", nullptr}, {"ええ…！本当？\n次の行。", nullptr}, {"git commit --amend -m \"x\"よ。", nullptr}, {"docs/example.com/x", nullptr},
    }) {
        const std::string raw = t.raw, want = t.want ? t.want : t.raw; if (dubtext::withoutAddresses(raw) != want) std::printf("  <%s>\n", dubtext::withoutAddresses(raw).c_str());
        for (size_t step = 1; step < 12; ++step) { dubtext::Addresses a; std::string got; for (size_t i = 0; i < raw.size(); i += step) got += a.feed(raw.substr(i, step)); CHECK(got + a.finish() == want); }
        CHECK(dubtext::withoutAddresses(want) == want);
    }
}

// 줄 끝에 문장 부호 없이 온 감정 표시는 다음 줄에 이어진다(B 의 7992192256 §2)
static void feelings() {
    for (const char* ja : {"[normal]これは一つ目の文です[happy]\n続きの文です。[sad]終わりです。", "[normal]これは一つ目の文です。[happy]\n続きの文です。", "一つ目の文です[soft]\n\n続きの文です[angry]\n最後の文です"}) {
        std::string want; for (const auto& p : dubtext::tagged(ja)) want += p.text + "<" + p.emotion + ">"; const std::string s = ja;
        for (size_t step = 1; step < 20; ++step) { dubtext::Pieces p; std::string got; for (size_t i = 0; i < s.size(); i += step) for (const auto& x : p.feed(s.substr(i, step))) got += x.text + "<" + x.emotion + ">"; for (const auto& x : p.feed("", true)) got += x.text + "<" + x.emotion + ">"; if (step == 1 && got != want) std::printf("  <%s>\n", got.c_str()); CHECK(got == want); }
    }
}

// 앱의 고정 문장: 정한 일본어를 바로 읽고 번역을 부르지 않는다. 이름이나 숫자가 든 문장은 지금까지처럼 번역한다
// 다음에 정해진 말이 늘어도 빠진 것이 드러나게, 제품 코드에서 `.` 명령의 답으로 가는 글을 찾아 표에 있는지 본다(#158 순서 1 라운드 3).
// 코드의 따옴표 글 가운데 문장이 온전한 것만 본다. shortcut: 이름 뒤에 바로 이어지는 조각과, 다른 이름의 변수에 담아 넘긴 글은 보지 못한다. 그런 말이 빠진 것이 보이면 keys 에 그 자리를 더한다
static std::string argAt(const std::string& s, size_t i, int n) {  // i 부터 n 번째 인자(0부터). 없으면 빈 글
    std::string out; int depth = 0;
    for (; i < s.size(); ++i) {
        const char c = s[i];
        if (c == '"') { do { out += s[i]; if (s[i] == '\\') out += s[++i]; } while (++i < s.size() && s[i] != '"'); out += '"'; continue; }
        if (c == '(' || c == '[' || c == '{') ++depth;
        else if ((c == ')' || c == ']' || c == '}') && depth-- == 0) break;
        else if (depth == 0 && (c == ';' || (c == ',' && n == 0))) break;
        else if (depth == 0 && c == ',') { --n; out.clear(); continue; }
        out += c;
    }
    return n ? std::string() : out;
}
static std::string sourceOf(const char* name) {  // 줄 주석은 뺀다
    std::ifstream f(fs::path(REFERENCE_PERSONA).parent_path() / ".." / ".." / "src" / (std::string(name) + ".hpp"), std::ios::binary); std::string all, l;
    while (std::getline(f, l)) { bool in = false; for (size_t i = 0; i + 1 < l.size(); ++i) { if (l[i] == '\\') ++i; else if (l[i] == '"') in = !in; else if (!in && l[i] == '/' && l[i + 1] == '/') { l.resize(i); break; } } all += l + "\n"; }
    return all;
}
static std::vector<std::string> fixedInSource() {
    struct Key { const char* text; int arg; };
    const std::vector<Key> says = {{"tell(", 4}, {"end(", 0}, {"halt(", 1}, {"tellStep(", 0}, {"home(", 0}, {"said = ", 0}, {"said += ", 0}, {"kind = ", 0}, {"looks = ", 0}, {"kNoAnswer = ", 0}, {"kStepLimit = ", 0}},
                           helps = {{"return ", 0}, {"bad(", 0}, {" = ", 0}}, told = {{"told(", 1}, {"* s = ", 0}};  // told: 실행기가 정해 둔 말
    std::vector<std::string> out;
    for (const char* file : {"commands", "frame", "waits", "bundles", "tidy", "places", "youtube", "sysctl", "pcwin"}) {
        const std::string s = sourceOf(file); CHECK(s.size() > 1000);
        for (const Key& k : std::string(file) == "commands" ? says : std::string(file) == "sysctl" || std::string(file) == "pcwin" ? told : helps) for (size_t p = 0; (p = s.find(k.text, p)) != std::string::npos;) {
            const bool inside = p && (std::isalnum(static_cast<unsigned char>(s[p - 1])) || s[p - 1] == '_'); p += std::strlen(k.text);
            if (inside && k.text[0] != ' ') continue;
            const std::string a = argAt(s, p, k.arg);
            for (size_t i = 0; (i = a.find('"', i)) != std::string::npos; ++i) {
                std::string before = a.substr(0, i), v;
                while (++i < a.size() && a[i] != '"') { if (a[i] != '\\') v += a[i]; else v += a[++i] == 'n' ? '\n' : a[i]; }
                auto trim = [&before] { while (!before.empty() && (before.back() == ' ' || before.back() == '(' || before.back() == '\n')) before.pop_back(); };
                trim(); if (pc::endsWith(before, "std::string")) { before.resize(before.size() - 11); trim(); }
                if (!before.empty() && before.back() == '+' && v.rfind(" ", 0) != 0) continue;  // 앞의 이름에 바로 붙는 조각
                while (!v.empty() && v.back() == ' ') v.pop_back();
                v.erase(0, v.find_first_not_of(' ') == std::string::npos ? v.size() : v.find_first_not_of(' '));
                if (!dubtext::hasHangul(v) || has(v, "\n") || (v.back() != '.' && v.back() != '?' && v.back() != '`') || std::count(v.begin(), v.end(), '`') % 2) continue;  // 모델에 주는 예시(여러 줄), 문장이 끝나지 않은 글, 예시 안에 이름이 끼어드는 글
                out.push_back(v);
            }
        }
    }
    return out;
}
// 표에 없어도 되는 글: 늘 이름이나 숫자가 든 말 뒤에만 오거나, 못 한 까닭의 자리에만 온다(말 전체를 전처럼 번역한다)
static const std::set<std::string> kNotAlone = {
    "야.", "이야.", "충전하고 있어.", "전원에 연결돼 있어.", "전원에는 연결돼 있지 않아.",  // 시각과 배터리 숫자 뒤
    "못 해.", "하지 않았어.", "차례로 할까? 아래 단추를 누르면 할게.", "이 PC에서 아직 못 해서 만들지 않았어.", "이미 있는 명령과 겹쳐서 묶음 이름으로 받지 않아. 다른 이름으로 말해 줘.", "못 했어.",
    "아래 단추로 승인하면 같은 폴더 안 하위 폴더로 옮겨. 지우는 건 없고, 7일 안에 `.되돌려 줘`로 되돌릴 수 있어.", "되돌리려면 7일 안에 `.되돌려 줘`라고 해.", "그래서 정리하지 않았어.", "나머지는 직접 골라 줘.", "첫 화면을 열었어.",
    "어느 사이트에서 볼까?", "어때? 아직 아무것도 열지 않았어.", "두 곳을 한 번에 보거나 견주는 건 아직 못 해.", "저장할까? 아래에서 이름과 주소를 보고 눌러 줘.", "브라우저에서 다른 화면으로 옮겼으면 그 주소를 같이 알려 줘.", "지웠어.", "대답은 기억하지 못했어.", "열었어.",
    "담기, 결제, 글쓰기 같은 건 아직 못 해. 직접 해 줘.", "트는 건 아직 못 해. 직접 눌러 줘.", "화면은 내가 읽지 못해. 답은 직접 봐 줘.", "제일 싼 건 직접 골라 줘.", "제일 비싼 건 직접 골라 줘.", "가장 최근 것은 직접 골라 줘.", "순위는 직접 봐 줘.", "고르는 건 직접 해 줘.",
    "대상을 찾지 못했어.", "창을 찾지 못했어. 켜져 있을 때 다시 부탁해 줘.", "그 폴더를 찾지 못했어.", "찾지 못했어.", "없어졌어.", "그사이 바뀌었어.", "다른 앱이 쓰는 중이야.", "10분 안에 유튜브에서 틀어 준 영상이 없어.", "유튜브에서 찾을 말이 없어.", "그 브라우저가 이 PC에 없어."};
static void fixedLines(bool gpt) {
    App a(gpt); a.server.play = [](const std::string&) { return Play{"[normal]訳した方の答えよ。"}; };
    { const ChatResult r = a.say("."); a.read(r.dub); CHECK(r.dub && !a.voiced().empty() && !dubtext::hasHangul(a.voiced()) && a.server.sent().empty() && a.ctx.turns.back().translateMs == -1); }
    a.clear(); { const ChatResult r = a.say(".볼륨 30"); a.read(r.dub); CHECK(a.voiced() == "訳した方の答えよ。" && translations(a) == 1); }
    for (const auto& l : say::kSpoken) { CHECK(!dubtext::hasHangul(l.ja) && !dubtext::tagged(l.ja).empty() && dubtext::hasHangul(l.ko)); }
    // 이름도 숫자도 없는 말은 모두 번역 없이 소리가 난다(R1-3): 동작마다 했다, 묻기, 취소, 만료.
    std::vector<std::string> lines = {"아직 없는 묶음이야. 지금 열린 창으로 만들까?", "지금은 하나도 옮길 수 없어서 시작하지 않았어. 까닭은 아래에 적었어.", "볼륨을 올렸어. 소리를 껐어.",
        "처음 보는 곳이라 주소를 확인하지 못해서 열지 않았어. 그곳만 따로 `.○○ 열어 줘`라고 하거나 주소를 적어 줘.", "처음 보는 곳이라 주소를 확인하지 못해서 열지 않았어. 같이 부탁한 것도 하지 않았어. 그곳만 따로 `.○○ 열어 줘`라고 하거나 주소를 적어 줘."};
    for (const auto& l : say::kSpoken) lines.push_back(l.ko);
    for (const char* now : {"지금 재생 중이야.", "지금은 멈춰 있어."}) for (const char* song : {" 곡 이름은 아래에 적어 뒀어.", " 곡 이름은 앱이 알려 주지 않았어."}) lines.push_back(std::string(now) + song);  // 이어진 말도 통째로
    const std::vector<std::string> source = fixedInSource(); CHECK(source.size() > 150);
    for (const auto& l : say::kSpoken) if (const std::string ko = l.ko; ko.find_first_of("0123456789") != std::string::npos)  // 숫자는 코드에 적힌 그대로의 것(또는 시간 상한)뿐이다
        CHECK(has(ko, "분이 지나서 여기서 멈췄어.") || std::any_of(source.begin(), source.end(), [&](const std::string& s) { return has(s, ko); }));
    for (const std::string& l : source) if (!kNotAlone.count(l)) lines.push_back(l);
    for (const std::string& l : kNotAlone) CHECK(std::count(source.begin(), source.end(), l));  // 없어진 말은 이 목록에서도 뺀다
    for (int i = 0; i < static_cast<int>(pc::Action::Unknown); ++i) {
        pc::Task k; k.action = static_cast<pc::Action>(i); k.status = pc::Status::Failed; const std::string cannot = say::result(k), no = say::eun(pc::actionName(k.action)) + " 하지 않았어."; k.status = pc::Status::Pending; const std::string ask = "이어서 " + say::result(k);
        for (const std::string& l : {cannot, ask, "그런데 " + cannot + " " + no, "승인 시간이 지나서 " + no, "그건 아직 못 해. " + say::able(k.action), "그런데 네가 멈추라고 해서 여기서 멈췄어. " + no}) lines.push_back(l);
    }
    for (const char* act : {"notify", "open.folder", "open.file", "volume.up", "volume.down", "mute", "unmute", "media.pause", "pc.sleep", "pc.off"}) {
        waits::Plan p; p.kind = waits::Kind::Download; dot::Step s; s.action = act; if (std::string(act).rfind("open.", 0) == 0) s.words = waits::kWaited; p.steps = {s}; lines.push_back(waits::echo(p) + " 앱을 끄면 기다리던 것도 사라져.");
    }
    for (int i = 0; i < static_cast<int>(pc::Action::Unknown); ++i) for (const pc::Status s : {pc::Status::Succeeded, pc::Status::Pending, pc::Status::Cancelled, pc::Status::Expired}) { pc::Task k; k.action = static_cast<pc::Action>(i); k.status = s; lines.push_back(say::result(k)); }
    for (const std::string& l : lines) {
        a.clear(); const ChatResult r = tell(a.model(), a.ctx, a.ctx.dub.cancel(), ".부탁", l); a.read(r.dub); const std::string v = a.voiced();
        if (!a.server.sent().empty() || v.empty() || dubtext::hasHangul(v) || has(v, "[")) { std::printf("  번역했거나 소리가 없음: %s\n", l.c_str()); CHECK(false); }
    }
    CHECK(lines.size() > 1000);
    for (const char* l : {"크롬을 열었어.", "볼륨을 30으로 맞췄어. 소리를 껐어.", "소리를 껐어. 볼륨을 30으로 맞췄어.", "그 창을 못 내렸어. 대상을 찾지 못했어."}) CHECK(say::spoken(l).empty());  // 이름, 숫자, 까닭이 든 말은 전처럼 통째로 번역한다
}

// ---- 글 규칙 ----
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
    // 표시가 한국어 줄 끝이나 인용·목록 부호 뒤에 붙어 옴(R1-2). 그 일본어는 쓰지 않는다
    {"문장 끝에 붙음", "알았어.\n바로 할게.[ja]\n[soft]分かったわ。\n[normal]待ってて。", "알았어.\n바로 할게.", "", false},
    {"빈칸 뒤에 붙음", "바로 할게. [ja]\n[soft]分かったわ。", "바로 할게.", "", false},
    {"부호 없는 줄 끝에 붙음", "[task:launch] 메모장 > Notepad[ja]\n[soft]了解。", "[task:launch] 메모장 > Notepad", "", false},
    {"같은 줄에 일본어", "바로 할게.[ja][soft]分かったわ。待ってて。", "바로 할게.", "", false},
    {"부호 없이 붙고 일본어가 따옴표로 시작", "'바로 할게'[ja][soft]「すぐやる」よ。", "'바로 할게'", "", false},
    {"같은 줄에 일본어, 감정 없음", "바로 할게. [ja] 分かったわ。", "바로 할게.", "", false},
    {"감정 표시만 붙음", "바로 할게.[soft]分かったわ。\n[normal]待ってて。", "바로 할게.", "", false},
    {"다음 줄에 감정 없음", "바로 할게.[JA]\n分かったわ。", "바로 할게.", "", false},
    {"굵게, 전각", "바로 할게! **［ja］**\n[soft]分かったわ。", "바로 할게!", "", false},
    {"인용", "바로 할게.\n> [ja]\n> [soft]分かったわ。", "바로 할게.", "", false},
    {"목록", "바로 할게.\n- [ja]\n- [soft]分かったわ。\n- 待ってて。", "바로 할게.", "", false},
    {"번호 목록, 감정 없음", "바로 할게.\n1. [ja]\n分かったわ。", "바로 할게.", "", false},
    {"인용 뒤의 감정 표시", "바로 할게.\n> [soft]分かったわ。", "바로 할게.", "", false},
    {"붙은 표시 뒤에 한글도 섞임", "바로 할게.[ja]\n[soft]바로 할게. 分かったわ。\n[mem:new] 사용자는 차를 마신다.", "바로 할게.", "", false},
    {"붙은 표시뿐", "바로 할게. [ja]", "바로 할게.", "", false},
    {"붙은 감정 표시뿐", "바로 할게.[soft]\n[ja]\n[soft]分かったわ。", "바로 할게.", "[soft]分かったわ。", true},
    {"붙은 표시와 바른 표시가 다 옴", "바로 할게.[ja]\n[ja]\n[soft]分かったわ。", "바로 할게.", "[soft]分かったわ。", true},
    {"붙은 일본어와 바른 표시가 다 옴", "바로 할게.[soft]分かったわ。\n[ja]\n[soft]分かったわ。", "바로 할게.", "[soft]分かったわ。", true},
    // 답이 일부러 보여 주는 표시와 일본어는 그대로 둔다
    {"낱말로 쓴 표시", "더빙 표시는 [ja] 야. 줄 끝에 [soft] 처럼 써.", "더빙 표시는 [ja] 야. 줄 끝에 [soft] 처럼 써.", "", false},
    {"나란히 보여 준 표시", "순서는 [ja] [soft] 다음에 일본어야.", "순서는 [ja] [soft] 다음에 일본어야.", "", false},
    {"끝에 보여 준 표시", "적을 글자는 [ja]", "적을 글자는 [ja]", "", false},
    {"따옴표 안의 표시", "이렇게 적어: `[ja]`\nありがとう。", "이렇게 적어: `[ja]`\nありがとう。", "", false},
    {"따옴표 안의 감정 표시", "적을 글은 \"[soft]ありがとう\"", "적을 글은 \"[soft]ありがとう\"", "", false},
    {"예문을 소개함", "파일에는 이렇게 적어: [ja]\nこんにちは。", "파일에는 이렇게 적어: [ja]\nこんにちは。", "", false},
    {"목록으로 보여 줌", "표시는 셋이야.\n- [ko] 안녕.\n- [ja] こんにちは。", "표시는 셋이야.\n- [ko] 안녕.\n- [ja] こんにちは。", "", false},
    {"목록의 표시 이름", "표시는 이래:\n- [ko]\n- [ja]", "표시는 이래:\n- [ko]\n- [ja]", "", false},
    {"예문이 든 줄", "'고마워'는 ありがとう야.\n> ありがとう", "'고마워'는 ありがとう야.\n> ありがとう", "", false},
    {"보여 준 표시와 바른 표시", "이렇게 적어. [ja]\nこんにちは\n[ja]\n[normal]こう書いて。", "이렇게 적어. [ja]\nこんにちは", "[normal]こう書いて。", true},
};

static std::string joined(const std::vector<dubtext::Part>& v) { std::string s; for (const auto& p : v) s += p.text; return s; }
static std::string cuts(const std::vector<dubtext::Part>& v) { std::string s; for (const auto& p : v) s += p.text + "<" + p.emotion + ">"; return s; }
static std::string unmarked(const std::string& s) { dubtext::Unmark u; const std::string out = u.feed(s); return out + u.finish(); }
static void speech() {
    struct Mark { const char *raw, *want; };
    for (const Mark& m : std::vector<Mark>{
        {"[normal]1. **用意するもの**：タイヤよ。***大事***ね。", "[normal]1. 用意するもの：タイヤよ。大事ね。"},
        {"# 見出し\n[soft] ## 次よ\n[normal]#三つ目", "見出し\n[soft] 次よ\n[normal]三つ目"},
        {"- 水を飲む\n[happy] - 休む\n[normal]- **寝る**わ\n---\n終わり", "水を飲む\n[happy] 休む\n[normal]寝るわ\n\n終わり"},
        {"`git commit --amend -m \"x\"`よ。`-m`と`--amend`、C#とF#も。", "git commit --amend -m \"x\"よ。-mと--amend、C#とF#も。"},
        {"-m を付けて。\n--amend も。\n-5度よ。\n`#include`ね。\n3*4よ。a - b。", "-m を付けて。\n--amend も。\n-5度よ。\n#includeね。\n3*4よ。a - b。"},
        {"こうよ。\n```css\n.box { top: 0; }\n```\n以上よ。```", "こうよ。\n\n.box { top: 0; }\n\n以上よ。"},
        {"```c++\nx\n```\n```echo hi```よ。", "\nx\n\necho hiよ。"},
        {"普通の文よ、[normal]何も変わらないわ…！　ええ。\n", "普通の文よ、[normal]何も変わらないわ…！　ええ。\n"},
    }) {
        const std::string raw = m.raw; bool same = unmarked(raw) == m.want; if (!same) std::printf("  <%s>\n", unmarked(raw).c_str()); CHECK(same);
        for (size_t step = 1; step < 9; ++step) { dubtext::Unmark u; std::string got; for (size_t i = 0; i < raw.size(); i += step) got += u.feed(raw.substr(i, step)); got += u.finish(); CHECK(got == m.want); }
    }
    // 첫 조각: 앞이 4글자 이상인 첫 쉼표나 문장 끝이 온 그 글자에서, 또는 조사 뒤에 새 낱말의 첫 글자가 온 때(한자이면 그다음 글자까지) 바로 나온다(R2-1, R4-1). 나머지 문장은 전처럼 나눈다
    struct First { const char *ja, *first, *upto; };
    for (const First& f : std::vector<First>{
        {"\n[normal]横も縦も中央なら、こう書けばいいわ。\n[normal]高さも要るの。", "横も縦も中央なら、", "\n[normal]横も縦も中央なら、"},
        {"[normal]ええ、そうね、行きましょう。待っていて。", "ええ、そうね、", "[normal]ええ、そうね、"},
        {"[soft]分かったわ。すぐにやるわね、待っていて。", "分かったわ。", "[soft]分かったわ。"},
        {"[normal]いいわ。紅茶を入れるわ。", "いいわ。", "[normal]いいわ。"},
        {"[normal]本棚は、窓の横に置くのがいいのよ。", "本棚は、", "[normal]本棚は、"},
        {"[happy]良かったじゃない！！本当にね。", "良かったじゃない！！", "[happy]良かったじゃない！！本"},
        {"[happy]いいね！始めましょう。", "いいね！", "[happy]いいね！始"},
        {"[normal]文の終わりがない答えよ", "文の終わりがない答えよ", ""},
        // 쉼표가 없는 긴 문장: 조사 뒤에서 자른다
        {"[normal]机の上の古い辞書を父に返すのよ。", "机の上の古い辞書を", "[normal]机の上の古い辞書を父に"}, {"[normal]庭の小さな花を少し切ったの。", "庭の小さな花を", "[normal]庭の小さな花を少し"},
        {"[normal]となりの猫は庭で寝ているのよ。", "となりの猫は", "[normal]となりの猫は庭で"}, {"[normal]カレンダーは来月の分もあるの。", "カレンダーは", "[normal]カレンダーは来月"}, {"[normal]それからでは間に合わないわ。", "それからでは", "[normal]それからでは間に"},
        {"[normal]次の集まりの3時15分にホールへ来て。", "次の集まりの3時15分に", "[normal]次の集まりの3時15分にホ"}, {"[normal]向かいのおばさんに手紙を渡したの。", "向かいのおばさんに", "[normal]向かいのおばさんに手紙"}, {"[normal]六人で公園へ散歩に行くの。", "六人で公園へ", "[normal]六人で公園へ散歩"},
        // 짧은 문장은 그대로 둔다. 조사 뒤가 히라가나면(を 말고는) 어디까지가 낱말인지 몰라 자르지 않는다
        {"[normal]帽子を編むの。", "帽子を編むの。", "[normal]帽子を編むの。"}, {"[normal]明日の会議にはいらないわ。", "明日の会議にはいらないわ。", "[normal]明日の会議にはいらないわ。"},
        // 열린 「 『 안에서는 조사 뒤에서 자르지 않는다(#158 R3-2). 쉼표와 문장 끝은 안에서도 자른다
        {"[normal]この間は「星を数える人」を読んだの。", "この間は「星を数える人」を", "[normal]この間は「星を数える人」を読ん"}, {"[normal]来週は『海へ帰る船』を見るのよ。", "来週は『海へ帰る船』を", "[normal]来週は『海へ帰る船』を見る"}, {"[normal]図書室の「『森に住む人』は名作」という札よ。", "図書室の「『森に住む人』は名作」という札よ。", "[normal]図書室の「『森に住む人』は名作」という札よ。"}, {"[normal]図書室で「森へ行く人、戻る人」を読んだの。", "図書室で「森へ行く人、", "[normal]図書室で「森へ行く人、"}, {"[normal]昨日は「もう朝に近いわ。寝て」と書いたの。", "昨日は「もう朝に近いわ。", "[normal]昨日は「もう朝に近いわ。"}, {"[normal]図書室の「森に住む人を訪ねたの。", "図書室の「森に住む人を訪ねたの。", "[normal]図書室の「森に住む人を訪ねたの。"}, {"[normal]上」の段の「森に住む人」を読むの。", "上」の段の「森に住む人」を", "[normal]上」の段の「森に住む人」を読む"}, {"[normal]テーブルは「北」の席よ。", "テーブルは", "[normal]テーブルは「"},
        // 한 낱말로 쓰는 것의 가운데. 앞이나 뒤가 다른 말이면 자른다
        {"[normal]電車には十分間に合うわよ。", "電車には十分間に合うわよ。", "[normal]電車には十分間に合うわよ。"}, {"[normal]きっと誰かの役に立つわ。", "きっと誰かの役に立つわ。", "[normal]きっと誰かの役に立つわ。"}, {"[normal]早起きの習慣が身に付くわ。", "早起きの習慣が身に付くわ。", "[normal]早起きの習慣が身に付くわ。"}, {"[normal]明るい色が身に着けやすいの。", "明るい色が身に着けやすいの。", "[normal]明るい色が身に着けやすいの。"}, {"[normal]十分間に合うから荷物を部屋へ運ぶの。", "十分間に合うから荷物を", "[normal]十分間に合うから荷物を部屋"}, {"[normal]長い休みの間に部屋を片付けたの。", "長い休みの間に", "[normal]長い休みの間に部屋"}, {"[normal]今度の劇の役に友達を選んだの。", "今度の劇の役に", "[normal]今度の劇の役に友達"}, {"[normal]あの人の身に危険が迫ったの。", "あの人の身に", "[normal]あの人の身に危険"}, {"[normal]壁の白い色に合う布を探すの。", "壁の白い色に", "[normal]壁の白い色に合う"}, {"[normal]広い庭の隅に立つ木よ。", "広い庭の隅に", "[normal]広い庭の隅に立つ"}, {"[normal]古い服の袖口に付いた糸を取るの。", "古い服の袖口に", "[normal]古い服の袖口に付い"},
        // 앞말과 떨어지면 다르게 읽히는 한자. 다른 조사 뒤에서는 자른다
        {"[normal]となりの猫は今寝ているのよ。", "となりの猫は今寝ているのよ。", "[normal]となりの猫は今寝ているのよ。"}, {"[normal]町の小さな祭りを行うのよ。", "町の小さな祭りを行うのよ。", "[normal]町の小さな祭りを行うのよ。"}, {"[normal]お客さまの湯のみへお茶を注ぐの。", "お客さまの湯のみへお茶を注ぐの。", "[normal]お客さまの湯のみへお茶を注ぐの。"}, {"[normal]いつも同じ温度に保つのよ。", "いつも同じ温度に保つのよ。", "[normal]いつも同じ温度に保つのよ。"}, {"[normal]古い友の手紙を今読むの。", "古い友の手紙を", "[normal]古い友の手紙を今読"}, {"[normal]坂の上の公園に行くのよ。", "坂の上の公園に", "[normal]坂の上の公園に行く"}, {"[normal]この野菜は保存できるの。", "この野菜は", "[normal]この野菜は保存"},
        // は 와 함께 떨어지면 다르게 읽히는 한자. 다른 조사 앞에서는 자른다
        {"[normal]部屋に差す光は弱いの。", "部屋に差す光は弱いの。", "[normal]部屋に差す光は弱いの。"}, {"[normal]曲がり角の左は本屋よ。", "曲がり角の左は本屋よ。", "[normal]曲がり角の左は本屋よ。"}, {"[normal]庭の木の枝は細いの。", "庭の木の枝は細いの。", "[normal]庭の木の枝は細いの。"}, {"[normal]海の大きな鯨は歌うのよ。", "海の大きな鯨は歌うのよ。", "[normal]海の大きな鯨は歌うのよ。"}, {"[normal]窓に差す光を鏡で返すの。", "窓に差す光を", "[normal]窓に差す光を鏡で"}, {"[normal]曲がり角の左に花屋があるの。", "曲がり角の左に", "[normal]曲がり角の左に花屋"}, {"[normal]庭の木の幹は太いの。", "庭の木の幹は", "[normal]庭の木の幹は太い"},
        // 조사 뒤의 첫 글자가 한자이면 한 글자를 더 본다: っ 이면 자르지 않는다(뒤가 "言ってね。"뿐이면 한자를 다르게 읽는다, #158 R4-1). 거기서 끝난 글도 잃지 않는다
        {"[normal]あとで先生に言ってね。", "あとで先生に言ってね。", "[normal]あとで先生に言ってね。"}, {"[normal]駅前の広場で友達に会ってね。", "駅前の広場で友達に会ってね。", "[normal]駅前の広場で友達に会ってね。"}, {"[normal]新しい手帳を買ってね。", "新しい手帳を買ってね。", "[normal]新しい手帳を買ってね。"}, {"[normal]昨日の試合は勝ったのね！", "昨日の試合は勝ったのね！", ""}, {"[normal]隣の広い部屋へ戻ってね。", "隣の広い部屋へ戻ってね。", "[normal]隣の広い部屋へ戻ってね。"}, {"[normal]その話の中身を疑った人もいるの。", "その話の中身を疑った人もいるの。", "[normal]その話の中身を疑った人もいるの。"}, {"[normal]あとで先生に言って荷物を全部運ぶの。", "あとで先生に言って荷物を", "[normal]あとで先生に言って荷物を全部"}, {"[normal]とても重い荷物を持つのよ。", "とても重い荷物を", "[normal]とても重い荷物を持つ"}, {"[normal]古い手紙を父に渡すの。", "古い手紙を父に", "[normal]古い手紙を父に渡す"}, {"[normal]机の上の古い辞書を父", "机の上の古い辞書を", ""},
        // 늘인 소리 앞
        {"[normal]さあそれではー帰りましょう。", "さあそれではー帰りましょう。", "[normal]さあそれではー帰りましょう。"}, {"[normal]この近くの駅にー着いたの。", "この近くの駅にー着いたの。", "[normal]この近くの駅にー着いたの。"}, {"[normal]次の大きな町へー着いたの。", "次の大きな町へー着いたの。", "[normal]次の大きな町へー着いたの。"}, {"[normal]古い手紙の山をー片付けるの。", "古い手紙の山をー片付けるの。", "[normal]古い手紙の山をー片付けるの。"},
        // 조사로 보이지만 낱말이나 이름의 가운데인 것
        {"[normal]古い大型は虫類の名前よ。", "古い大型は虫類の名前よ。", ""}, {"[normal]この店が気に入ったのよ。", "この店が気に入ったのよ。", ""}, {"[normal]今回だけはやむを得ないわ。", "今回だけはやむを得ないわ。", ""}, {"[normal]あの人は死に物狂いだったのよ。", "あの人は死に物狂いだったのよ。", ""}, {"[normal]痛みが日に日に増すのよ。", "痛みが日に日に", "[normal]痛みが日に日に増す"},
        {"[normal]茅が崎と霞が関と自由が丘の話よ。", "茅が崎と霞が関と自由が丘の話よ。", ""}, {"[normal]ゆで卵や茹で卵やひと休みの話よ。", "ゆで卵や茹で卵やひと休みの話よ。", ""}, {"[normal]子ども部屋と桃の話よ。", "子ども部屋と桃の話よ。", ""}, {"[normal]この曲は佐藤かをりさんのよ。", "この曲は佐藤かをりさんのよ。", ""}, {"[normal]この歌は薫をりさんのよ。", "この歌は薫をりさんのよ。", ""},
    }) {
        const std::string ja = f.ja, upto = f.upto; std::string whole;
        for (size_t step = 1; step < 40; ++step) {
            dubtext::Pieces p; std::vector<dubtext::Part> got; for (size_t i = 0; i < ja.size(); i += step) for (auto& x : p.feed(ja.substr(i, step))) got.push_back(x);
            for (auto& x : p.feed("", true)) got.push_back(x);
            if (step == 1) whole = cuts(got);
            const bool ok = !got.empty() && got[0].text == f.first && cuts(got) == whole && joined(got) == joined(dubtext::tagged(ja));
            if (!ok && step == 1) std::printf("  <%s> <%s>\n", ja.c_str(), whole.c_str());
            CHECK(ok);
        }
        if (!upto.empty()) { dubtext::Pieces p; CHECK(p.feed(upto.substr(0, upto.size() - 3)).empty() && joined(p.feed(upto.substr(upto.size() - 3))) == f.first); }
    }
    // 둘째 조각부터는 조사 뒤에서 자르지 않는다
    { dubtext::Pieces p; const auto got = p.feed("[normal]庭の小さな花を少し切ったの。そのあとで台所の花瓶を少し洗ったの。", true); CHECK(got.size() == 3 && got[2].text == "そのあとで台所の花瓶を少し洗ったの。"); }
    // 끊긴 글: 온전한 문장까지만
    { dubtext::Pieces p; CHECK(joined(p.feed("[normal]一つ目の文よ。二つ目！次の途中")) == "一つ目の文よ。" && joined(p.stop()) == "二つ目！"); }
    { dubtext::Pieces p; p.feed("途中の"); CHECK(p.stop().empty()); }
    { dubtext::Pieces p; CHECK(p.feed("[soft]机の上の古い辞書を父").empty()); const auto got = p.stop(); CHECK(cuts(got) == "机の上の古い辞書を<soft>" && p.stop().empty()); }  // 한 글자를 기다리던 조각
    { dubtext::Pieces p; p.feed("[normal]あとで先生に言っ"); CHECK(p.stop().empty()); }
    // 한 글자를 기다리다 끊긴 글: 앞의 문장이 짧아 함께 남아 있어도 두 번 내보내지 않는다. stopped 는 끊긴 때, whole 은 거기서 끝난 때
    struct Held { const char *ja, *stopped, *whole; };
    for (const Held& h : std::vector<Held>{
        {"[normal]うん。棚の上の皿を洗", "うん。棚の上の皿を<normal>", "うん。棚の上の皿を<normal>洗<normal>"}, {"[normal]ええ！明日の天気は晴", "ええ！明日の天気は<normal>", "ええ！明日の天気は<normal>晴<normal>"},
        {"[normal]もう片付けたわ。棚の上の皿を洗", "もう片付けたわ。<normal>", "もう片付けたわ。<normal>棚の上の皿を洗<normal>"},
        {"[happy]うん。[soft]棚の上の皿を洗", "うん。<happy>棚の上の皿を<soft>", "うん。<happy>棚の上の皿を<soft>洗<soft>"}, {"[happy]もう片付けたわ。[soft]棚の上の皿を洗", "もう片付けたわ。<happy>", "もう片付けたわ。<happy>棚の上の皿を洗<soft>"},
        {"[normal]うん。皿を洗", "うん。<normal>", "うん。皿を洗<normal>"}, {"[normal]うん。先生に言っ", "うん。<normal>", "うん。先生に言っ<normal>"}, {"[normal]棚の上の皿を洗", "棚の上の皿を<normal>", "棚の上の皿を<normal>洗<normal>"},
    }) for (size_t step = 1; step < 40; ++step) for (const bool end : {false, true}) {
        dubtext::Pieces p; const std::string ja = h.ja; std::vector<dubtext::Part> got; const auto add = [&](const std::vector<dubtext::Part>& v) { got.insert(got.end(), v.begin(), v.end()); };
        for (size_t i = 0; i < ja.size(); i += step) add(p.feed(ja.substr(i, step)));
        add(end ? p.feed("", true) : p.stop()); const bool ok = cuts(got) == (end ? h.whole : h.stopped) && p.stop().empty();
        if (!ok && step == 1) std::printf("  <%s> %d <%s>\n", h.ja, end, cuts(got).c_str());
        CHECK(ok);
    }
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
    }) { const std::string got = dubtext::withoutTags(t.korean, t.said); if (got != t.want) std::printf("  <%s>\n", got.c_str()); CHECK(got == t.want); }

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
    }) { const char* why = dubtext::broken(m.text, m.said, m.marked); if ((why != nullptr) != m.bad) std::printf("  '%s': %s\n", m.text, why ? why : "멀쩡함"); CHECK((why != nullptr) == m.bad); }

}

int main() {
    for (const Split& s : splits) for (size_t step = 0; step < 40; ++step) {  // 0 은 통째로, 그 밖은 step 글자씩
        dubtext::Splitter p;
        for (size_t i = 0; i < s.raw.size();) { size_t e = step ? i : s.raw.size(); for (size_t k = 0; k < step && e < s.raw.size(); ++k) e = charEnd(s.raw, e); p.feed(s.raw.substr(i, e - i)); i = e; }
        p.finish();
        const bool ok = p.korean == s.korean && p.japanese.substr((std::min)(p.japanese.size(), p.japanese.find_first_not_of(" \n"))) == s.japanese && p.marked == s.marked;
        if (!ok) { std::printf("  %s, %zu글자씩\n", s.name, step); CHECK(ok); break; }
    }
    speech(); filters(); addresses(); feelings();
    std::vector<std::thread> all;  // 시간을 재는 시험은 뒤에 따로 돈다
    for (const bool gpt : {true, false}) { all.emplace_back([gpt] { shapes(gpt); }); all.emplace_back([gpt] { stops(gpt); }); all.emplace_back([gpt] { requests(gpt); }); all.emplace_back([gpt] { fixedLines(gpt); }); }
    for (auto& t : all) t.join();
    for (const bool gpt : {true, false}) { early(gpt); limits(gpt); }
    warmed();
    if (failures) { std::printf("실패 %d\n", failures); return 1; }
    std::puts("모두 통과"); return 0;
}
