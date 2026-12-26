#pragma once
// 가짜 서버와 앱 한 벌: onecall_tests(#158)와 sentence_tests(#168)가 함께 쓴다. 실제 모델·음성 엔진을 부르지 않고 소리를 내지 않는다.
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
// hold: 이 글까지 보낸 뒤 go 가 참이 될 때까지 쉰다. fail: 다 보내고 서버가 실패를 알린다(length: 길이 한도)
struct Play { std::string text; size_t step = 0, bytes = 0; bool cut = false; int pauseMs = 0, status = 200, everyMs = 0, hangMs = 0, waitMs = 0; std::string reason = "stop"; size_t pad = 0; std::string hold; std::shared_ptr<std::atomic<bool>> go; std::string fail; };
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
            if (const size_t at = p.hold.empty() ? std::string::npos : p.text.find(p.hold); at != std::string::npos && i < at + p.hold.size()) {
                e = (std::min)(e, at + p.hold.size());
                if (e == at + p.hold.size()) { piece(p.text.substr(i, e - i)); i = e; while (!*p.go) if (!rest(c, 5)) return; continue; }
            }
            piece(p.text.substr(i, e - i)); i = e;
            if (!rest(c, p.everyMs)) return;
        }
        if (!rest(c, p.hangMs) || p.cut || p.hangMs) return;
        if (!p.fail.empty()) {
            if (sse) flow(p.fail == "length" ? "data: {\"type\":\"response.incomplete\",\"response\":{\"incomplete_details\":{\"reason\":\"max_output_tokens\"}}}\n\n" : "data: {\"type\":\"response.failed\",\"response\":{\"error\":{\"code\":\"server_error\"}}}\n\n");
            else if (p.fail == "length") p.reason = "length"; else flow("{\"error\":\"x\"}\n");
            if (sse || p.fail != "length") { put(c, "0\r\n\r\n"); return; }
        }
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
    // 문장마다 받는 답(Issue #168). 화면이 하는 차례대로: 첫 문장이 오면 바로 읽기 시작한다
    struct Told { ChatResult r; std::string shown, scene, emotion; unsigned dub = 0; size_t pieces = 0, waits = 0; Read read; };
    std::function<void(const LivePiece&)> onPiece;
    Told tell(const std::string& in) {
        Told t; std::thread reading;
        t.r = handleInput(model(), ctx, in, {}, [&](const LivePiece& p) {
            if (p.wait) { ++t.waits; return; }
            if (!t.pieces++) { t.scene = p.scene; t.emotion = p.emotion; }
            t.shown += p.text; if (onPiece) onPiece(p);
            if (p.dub && !t.dub) { t.dub = p.dub; reading = std::thread([&, id = p.dub] { t.read = read(id); }); }
        });
        if (reading.joinable()) reading.join();
        if (t.r.dub && t.r.dub != t.dub) t.read = read(t.r.dub);
        return t;
    }
    std::string voiced() { std::lock_guard<std::mutex> lk(m); std::string s; for (const auto& h : heard) s += h; return s; }
    std::string next() { server.play = [](const std::string&) { return Play{"그래."}; }; say("그래서?"); return server.sent().back(); }  // 다음 대화 요청의 본문
};
static bool translating(const std::string& body) { return has(body, "You are a translator for speech synthesis"); }
static size_t translations(App& a) { size_t n = 0; for (const auto& b : a.server.sent()) n += translating(b); return n; }
static bool settled(App& a, int responses) { for (int i = 0; i < 300 && a.ctx.tokenTally().responses < responses; ++i) Sleep(10); return a.ctx.tokenTally().responses == responses; }
