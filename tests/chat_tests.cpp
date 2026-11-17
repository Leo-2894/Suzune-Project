#include <cstdio>
#include <filesystem>
#include <fstream>
#include <stdexcept>
#include "../src/chat.hpp"
#include "../src/guard.hpp"
#include "../src/keyfile.hpp"
#include "../src/status.hpp"

static int failures = 0;
#define CHECK(c) do { if (!(c)) { std::printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); ++failures; } } while (0)

struct Throwing : ChatProvider { ChatResult reply(const std::string&) override { throw std::runtime_error("x"); } };

// 가짜 HTTP 계층: 받은 요청을 기록하고 미리 정한 응답을 돌려준다. 실제 네트워크는 쓰지 않는다.
struct FakeHttp : HttpTransport {
    HttpResponse resp; int calls = 0; std::string auth, body;
    HttpResponse post(const std::string& a, const std::string& b) override { ++calls; auth = a; body = b; return resp; }
};
static HttpResponse http(int status, const std::string& body) { HttpResponse r; r.status = status; r.body = body; return r; }
static HttpResponse httpErr(HttpResponse::Err e) { HttpResponse r; r.err = e; return r; }
static const std::string kKey = "sk-test-SECRET-123";
static bool leaks(const ChatResult& r) { return r.text.find("SECRET") != std::string::npos; }

static Request req(const std::string& host, const std::string& origin, const std::string& auth) {
    Request r; r.method = "POST"; r.path = "/api/chat";
    r.headers["host"] = host;
    if (!origin.empty()) r.headers["origin"] = origin;
    if (!auth.empty()) r.headers["authorization"] = auth;
    return r;
}

int main() {
    // CHAT-04: 정상 응답(공급자 주입)
    MockProvider ok(false);
    auto r = handleChat(ok, "안녕, 오늘 뭐 해?");
    CHECK(r.ok);
    CHECK(r.text == "(모의 응답) \"안녕, 오늘 뭐 해?\"을 받았어.");
    // CHAT-04: 모의 실패
    MockProvider bad(true);
    r = handleChat(bad, "안녕");
    CHECK(!r.ok && !r.text.empty());
    // 입력 검증과 공급자 예외
    CHECK(!handleChat(ok, "").ok);
    CHECK(!handleChat(ok, std::string(kMaxInputBytes + 1, 'a')).ok);
    Throwing t;
    CHECK(!handleChat(t, "안녕").ok);

    // CHAT-05: 토큰·Origin·Host 검사
    const std::string a = "127.0.0.1:8765", o = "http://" + a, bearer = "Bearer tok123";
    CHECK(apiAllowed(req(a, o, bearer), a, "tok123"));
    CHECK(!apiAllowed(req(a, o, ""), a, "tok123"));                        // 토큰 없음
    CHECK(!apiAllowed(req(a, o, "Bearer wrong"), a, "tok123"));            // 틀린 토큰
    CHECK(!apiAllowed(req(a, "http://evil.example", bearer), a, "tok123")); // 다른 Origin
    CHECK(!apiAllowed(req(a, "", bearer), a, "tok123"));                   // Origin 없음
    CHECK(!apiAllowed(req("evil.example:8765", o, bearer), a, "tok123"));  // 다른 Host
    auto cross = req(a, o, bearer); cross.headers["sec-fetch-site"] = "cross-site";
    CHECK(!apiAllowed(cross, a, "tok123"));

    // NET-02, NET-03: 실패 구분. 재시도 없이 호출은 한 번뿐이고 오류 문구에 키가 없다.
    {
        FakeHttp f; OllamaProvider noKey(f, [] { return std::string(); });
        auto n = handleChat(noKey, "안녕");
        CHECK(!n.ok && n.text.find("키 없음") != std::string::npos && f.calls == 0);  // 키가 없으면 네트워크를 부르지 않는다
        OllamaProvider p(f, [] { return kKey; });
        struct Case { HttpResponse r; const char* want; } cases[] = {
            {http(401, R"({"error":"unauthorized"})"), "인증 실패"}, {http(403, ""), "인증 실패"},
            {http(429, R"({"error":"limit"})"), "한도 초과"}, {httpErr(HttpResponse::Err::Connect), "연결 실패"},
            {httpErr(HttpResponse::Err::Timeout), "시간 초과"}, {http(500, "x"), "서버 오류"},
            {http(404, R"({"error":"model not found"})"), "서버 오류"},
            {http(200, "not json"), "응답 형식 오류"}, {http(200, R"({"message":{"role":"assistant"}})"), "응답 형식 오류"}};
        for (auto& c : cases) {
            f.calls = 0; f.resp = c.r;
            auto x = handleChat(p, "안녕");
            CHECK(!x.ok && x.text.find(c.want) != std::string::npos);
            CHECK(f.calls == 1);  // 재시도·대체 호출 없음
            CHECK(!leaks(x));
        }
        f.resp = http(500, "echo " + kKey); CHECK(!leaks(handleChat(p, "안녕")));  // 서버 본문을 화면에 내보내지 않는다
        OllamaProvider badKey(f, [] { return std::string("abc\r\nX-Evil: 1"); });  // 헤더 주입 방지
        f.calls = 0; CHECK(!handleChat(badKey, "안녕").ok && f.calls == 0);
    }
    // NET-01(가짜 계층): 요청 형태, thinking 을 무시하고 content 만 꺼내기, 이스케이프, 길이 상한
    {
        FakeHttp f; OllamaProvider p(f, [] { return kKey; });
        f.resp = http(200, R"({"model":"gpt-oss:120b","message":{"role":"assistant","thinking":"생각 \"content\":\"가짜\"","content":"안녕!\n😀 é"},"done":true})");
        auto x = handleChat(p, "그는 \"안녕\"이라고 했다\n");
        CHECK(x.ok && x.text == "안녕!\n\xF0\x9F\x98\x80 \xC3\xA9");
        CHECK(f.auth == "Bearer " + kKey);
        CHECK(f.body == R"({"model":"gpt-oss:120b","stream":false,"messages":[{"role":"user","content":"그는 \"안녕\"이라고 했다\u000a"}]})");
        CHECK(f.body.find("SECRET") == std::string::npos);  // 요청 본문에 키가 없다
        f.resp = http(200, R"({"message":{"content":"가","role":"assistant"}})");  // 키 순서 무관
        CHECK(handleChat(p, "a").text == "가");
        f.resp = http(200, "{\"message\":{\"content\":\"" + std::string(kMaxReplyBytes + 500, '\xEA') + "\"}}");
        x = handleChat(p, "a"); CHECK(x.ok && x.text.size() <= kMaxReplyBytes);
        // 3바이트 한글로 8000바이트 경계가 문자 중간에 걸려도(8000 = 3*2666+2) 온전한 문자만 남긴다
        std::string han; for (int k = 0; k < 3000; ++k) han += "\xEA\xB0\x80";  // "가"
        f.resp = http(200, "{\"message\":{\"content\":\"" + han + "\"}}");
        x = handleChat(p, "a"); CHECK(x.ok && x.text.size() == 3 * 2666 && x.text.compare(0, 3, "\xEA\xB0\x80") == 0);
        // 너무 긴 키는 "키 없음"이 아니라 형식 오류, 호출 없음
        OllamaProvider longKey(f, [] { return std::string(kMaxKeyBytes + 1, 'k'); });
        f.calls = 0; x = handleChat(longKey, "a"); CHECK(!x.ok && x.text.find("형식") != std::string::npos && f.calls == 0);
    }

    // KEY-01~04: 환경 값과 파일 경로를 주입한다. 임시 폴더의 가짜 파일만 쓰고 실제 키 파일 경로는 쓰지 않는다.
    {
        namespace fs = std::filesystem;
        fs::path dir = fs::temp_directory_path() / "suzune_keyfile_test"; fs::create_directories(dir);
        auto put = [&](const char* name, const std::string& content) { auto p = (dir / name).string(); std::ofstream(p, std::ios::binary) << content; return p; };
        const std::string FAKE = "fake-KEYVALUE-123";
        auto env = put("env.env", "OLLAMA_API_KEY=file-should-not-be-read");
        CHECK(loadApiKey(FAKE, env) == FAKE);                                     // KEY-01 환경 변수 우선
        CHECK(loadApiKey("", env) == "file-should-not-be-read");                  // KEY-02 기본 형식
        CHECK(loadApiKey("", put("a.env", "\xEF\xBB\xBF# 주석\r\n\r\n  OLLAMA_API_KEY = \"" + FAKE + "\"  \r\n")) == FAKE);  // BOM, 주석, CRLF, 공백, 따옴표
        CHECK(loadApiKey("", put("b.env", "OLLAMA_API_KEY='" + FAKE + "'")) == FAKE);  // 작은따옴표, 끝 줄바꿈 없음
        CHECK(loadApiKey("", (dir / "none.env").string()).empty());              // KEY-03 파일 없음
        CHECK(loadApiKey("", "").empty());                                        // 경로 없음(APPDATA 없음)
        const std::string badFiles[] = {"", "# 주석만\n", "OTHER=x\n", "OLLAMA_API_KEY\n", "OLLAMA_API_KEY=\n", "OLLAMA_API_KEY=\"\"\n",
                                   "OLLAMA_API_KEY=\"abc\n", "OLLAMA_API_KEY=abc\"\n", "OLLAMA_API_KEY='abc\"\n", "OLLAMA_API_KEY=\"\n",  // 짝이 맞지 않는 따옴표
                                   "OLLAMA_API_KEY=" + std::string(kMaxKeyFileBytes, 'k')};  // 마지막은 크기 상한 초과
        for (auto& c : badFiles) CHECK(loadApiKey("", put("bad.env", c)) == kBadKeyFile);
        // 파일에서 읽은 키도 같은 형식 검사를 받고, 오류·응답 문구에 키 값이 없다(KEY-04).
        FakeHttp f; f.resp = http(401, "{}");
        auto pf = [&](const std::string& file) { OllamaProvider p(f, [file] { return loadApiKey("", file); }); return handleChat(p, "안녕"); };
        f.calls = 0; auto x = pf(put("bad.env", "OLLAMA_API_KEY=ab\tcd-KEYVALUE"));
        CHECK(!x.ok && x.text.find("형식") != std::string::npos && f.calls == 0 && x.text.find("KEYVALUE") == std::string::npos);
        f.calls = 0; x = pf(put("bad.env", "OLLAMA_API_KEY=" + std::string(kMaxKeyBytes + 1, 'k')));
        CHECK(!x.ok && x.text.find("형식") != std::string::npos && f.calls == 0);
        f.calls = 0; x = pf(put("bad.env", std::string(kMaxKeyFileBytes + 1, 'k')));
        CHECK(!x.ok && x.text.find("형식") != std::string::npos && f.calls == 0);
        f.calls = 0; x = pf((dir / "none.env").string());
        CHECK(!x.ok && x.text.find("키 없음") != std::string::npos && x.text.find("key.env") != std::string::npos && f.calls == 0);
        f.calls = 0; x = pf(put("ok.env", "OLLAMA_API_KEY=" + FAKE));
        CHECK(!x.ok && x.text.find("인증 실패") != std::string::npos && f.calls == 1 && x.text.find("KEYVALUE") == std::string::npos);
        CHECK(f.auth == "Bearer " + FAKE);
        std::error_code ec; fs::remove_all(dir, ec);
    }

    // PER-01~04: 인격 파일 읽기와 요청 구성. 가짜 인격 글, 가짜 키, 가짜 HTTP 계층만 쓴다.
    {
        auto count = [](const std::string& s, const std::string& sub) { size_t n = 0, p = 0; while ((p = s.find(sub, p)) != std::string::npos) { ++n; p += sub.size(); } return n; };
        const std::string P = "== name ==\nN1\n== identity ==\nID-ONE\n== voice ==\nVOICE-ONE\n== conduct ==\nCONDUCT-ONE\n";
        auto st = parsePersona("# 설명\n\n" + P);
        CHECK(st.ok() && st.name == "N1" && st.system == "ID-ONE\n\nVOICE-ONE\n\nCONDUCT-ONE");
        // PER-04: 허용 구역 밖은 무시된다(내용도 시스템에 안 들어간다). CRLF·BOM 허용, 본문 안의 "== 한글 ==" 줄은 구역이 아니다.
        auto st2 = parsePersona("\xEF\xBB\xBF# c\r\n== identity ==\r\nA\r\n== toolRules ==\r\nTOOL-SECRET\r\n== voice ==\r\nB\r\n== 한글 ==\r\nC\r\n== conduct ==\r\nD\r\n== name ==\r\nN2\r\n");
        CHECK(st2.ok() && st2.name == "N2" && st2.system == "A\n\nB\n== 한글 ==\nC\n\nD" && st2.system.find("TOOL-SECRET") == std::string::npos);
        // PER-03: 형식 오류, 구역 누락은 서로 다른 상태
        CHECK(parsePersona("").err == PersonaState::Err::Format);
        CHECK(parsePersona("그냥 글").err == PersonaState::Err::Format);                       // 구역 표시가 없다
        CHECK(parsePersona("본문\n== name ==\nx\n").err == PersonaState::Err::Format);          // 첫 구역 앞에 설명이 아닌 글
        CHECK(parsePersona(P + "== voice ==\nagain\n").err == PersonaState::Err::Format);       // 같은 구역이 둘
        CHECK(parsePersona(std::string(kMaxPersonaFileBytes + 1, 'a')).err == PersonaState::Err::Format);
        // UTF-8 이 아니면 형식 오류: CP949 "한글"(C7 D1 B1 DB), 잘린 3바이트 문자, 과잉 길이, 서로게이트, 범위 밖
        const std::string V = "== identity ==\nA\n== voice ==\nB\n== conduct ==\nC\n";
        CHECK(parsePersona("== name ==\n\xC7\xD1\xB1\xDB\n" + V).err == PersonaState::Err::Format);
        CHECK(parsePersona("== name ==\nx\n" + V + "\xEA\xB0").err == PersonaState::Err::Format);       // 끝에서 잘린 "가"
        CHECK(parsePersona("== name ==\nx\n" + V + "\xEA\xB0" "\n").err == PersonaState::Err::Format);  // 중간에서 잘린 "가"
        CHECK(parsePersona("== name ==\nx\n" + V + "\xC0\x80").err == PersonaState::Err::Format);       // 과잉 길이
        CHECK(parsePersona("== name ==\nx\n" + V + "\xE0\x80\x80").err == PersonaState::Err::Format);   // 과잉 길이(3바이트)
        CHECK(parsePersona("== name ==\nx\n" + V + "\xED\xA0\x80").err == PersonaState::Err::Format);   // 서로게이트
        CHECK(parsePersona("== name ==\nx\n" + V + "\xF4\x90\x80\x80").err == PersonaState::Err::Format);  // U+10FFFF 초과
        CHECK(parsePersona("== name ==\nx\n" + V + "\xFF").err == PersonaState::Err::Format);          // 잘못된 시작 바이트
        CHECK(parsePersona("\xEF\xBB\xBF== name ==\n\xEA\xB0\x80\n" + V).ok());                          // BOM + 한글 "가"는 정상
        CHECK(parsePersona("== name ==\n\xF0\x9F\x98\x80\n" + V).ok());                                // 4바이트 문자도 정상
        CHECK(parsePersona("== name ==\nx\n== identity ==\ny\n== voice ==\nz\n").err == PersonaState::Err::Missing);   // conduct 없음
        CHECK(parsePersona("== name ==\nx\n== identity ==\n\n== voice ==\nz\n== conduct ==\nw\n").err == PersonaState::Err::Missing);  // 빈 구역
        CHECK(personaErrorText(PersonaState::Err::NotFound) != personaErrorText(PersonaState::Err::Format) && personaErrorText(PersonaState::Err::Format) != personaErrorText(PersonaState::Err::Missing));
        // 이름은 personas 밖을 가리킬 수 없다
        CHECK(validPersonaName("suzune") && validPersonaName("아리아") && !validPersonaName("") && !validPersonaName("../x") && !validPersonaName("a\\b") && !validPersonaName("C:x") && !validPersonaName("a.b"));
        // 파일 읽기: 없음 / 정상 / 배포하는 suzune.txt
        namespace fs = std::filesystem;
        fs::path dir = fs::temp_directory_path() / "suzune_persona_test"; fs::create_directories(dir);
        { std::ofstream(dir / "a.txt", std::ios::binary) << P; std::ofstream(dir / "b.txt", std::ios::binary) << "== name ==\nN3\n== identity ==\nID-TWO\n== voice ==\nV\n== conduct ==\nC\n"; }
        CHECK(loadPersona(dir.string(), "none").err == PersonaState::Err::NotFound);
        CHECK(loadPersona(dir.string(), "../a").err == PersonaState::Err::Format);
        auto shipped = loadPersona(PERSONAS_DIR, "suzune");
        CHECK(shipped.ok() && !shipped.name.empty() && shipped.system.find("== ") == std::string::npos);  // PER-01 기본 인격이 읽힌다
        // PER-02: 요청에 시스템 메시지, 최근 맥락, 새 입력이 순서대로 들어간다
        FakeHttp f; f.resp = http(200, R"({"message":{"content":"R1"}})");
        OllamaProvider p(f, [] { return kKey; }, loadPersona(dir.string(), "a"));
        CHECK(handleChat(p, "Q1").ok);
        CHECK(f.body == R"({"model":"gpt-oss:120b","stream":false,"messages":[{"role":"system","content":"ID-ONE\u000a\u000aVOICE-ONE\u000a\u000aCONDUCT-ONE"},{"role":"user","content":"Q1"}]})");
        f.resp = http(200, R"({"message":{"content":"R2"}})");
        CHECK(handleChat(p, "Q2").ok);
        CHECK(f.body == R"({"model":"gpt-oss:120b","stream":false,"messages":[{"role":"system","content":"ID-ONE\u000a\u000aVOICE-ONE\u000a\u000aCONDUCT-ONE"},{"role":"user","content":"Q1"},{"role":"assistant","content":"R1"},{"role":"user","content":"Q2"}]})");
        // 실패한 호출은 맥락에 들어가지 않는다
        f.resp = http(500, ""); CHECK(!handleChat(p, "QF").ok);
        f.resp = http(200, R"({"message":{"content":"R3"}})"); CHECK(handleChat(p, "Q3").ok);
        CHECK(f.body.find("QF") == std::string::npos && f.body.find("\"Q3\"") != std::string::npos);
        // 맥락은 최근 10개 메시지까지(새 입력 제외). 오래된 것부터 빠진다.
        for (int i = 4; i <= 12; ++i) { f.resp = http(200, "{\"message\":{\"content\":\"R" + std::to_string(i) + "\"}}"); CHECK(handleChat(p, "Q" + std::to_string(i)).ok); }
        CHECK(count(f.body, "\"role\":\"user\"") == 6 && count(f.body, "\"role\":\"assistant\"") == 5 && count(f.body, "\"role\":\"system\"") == 1);  // 이전 10개 + 새 입력 1개
        CHECK(f.body.find("\"Q1\"") == std::string::npos && f.body.find("\"R7\"") != std::string::npos && f.body.find("\"Q12\"") != std::string::npos);
        // 크기 상한: 맥락 + 새 입력의 합이 kMaxContextBytes 를 넘으면 오래된 쌍부터 뺀다
        {
            FakeHttp g; OllamaProvider q(g, [] { return kKey; });
            g.resp = http(200, "{\"message\":{\"content\":\"" + std::string(kMaxReplyBytes, 'Z') + "\"}}");
            for (int i = 0; i < 6; ++i) CHECK(handleChat(q, std::string(kMaxInputBytes, 'Q')).ok);
            size_t bytes = 0; for (char c : g.body) bytes += (c == 'Q' || c == 'Z'); // 'Q'·'Z' 글자 수로 합계를 센다
            CHECK(bytes <= kMaxContextBytes && count(g.body, "\"role\":\"user\"") >= 2);
        }
        // PER-03: 인격 상태가 실패면 호출하지 않고 구분된 실패 문구를 낸다
        for (auto e : {PersonaState::Err::NotFound, PersonaState::Err::Format, PersonaState::Err::Missing}) {
            FakeHttp g; PersonaState badP; badP.err = e; OllamaProvider q(g, [] { return kKey; }, badP);
            auto x = handleChat(q, "안녕"); CHECK(!x.ok && x.text == personaErrorText(e) && g.calls == 0);
        }
        // PER-04: 파일만 바꾸면 코드 수정 없이 시스템 내용이 바뀐다
        { FakeHttp g; g.resp = http(200, R"({"message":{"content":"x"}})"); OllamaProvider q(g, [] { return kKey; }, loadPersona(dir.string(), "b"));
          CHECK(handleChat(q, "a").ok && g.body.find("ID-TWO\\u000a\\u000aV\\u000a\\u000aC") != std::string::npos && g.body.find("ID-ONE") == std::string::npos); }
        std::error_code ec2; fs::remove_all(dir, ec2);
    }

    // UI-04, UI-05: 상태 응답은 실제 실행 모드·모델·인격 상태를 그대로 알리고, 입력 상한은 서버 상한과 같다.
    {
        PersonaState okP; okP.name = "N\"1"; okP.system = "s";
        PersonaState badP; badP.err = PersonaState::Err::NotFound;
        const std::string lim = "\"maxInputBytes\":" + std::to_string(kMaxInputBytes);
        CHECK(lim == "\"maxInputBytes\":4000");  // 화면 카운터 기본값(4,000)과 같다
        auto live = statusJson("live", okP);
        CHECK(live == "{\"ok\":true,\"mode\":\"live\",\"model\":\"gpt-oss:120b\"," + lim + ",\"persona\":\"N\\\"1\",\"personaError\":\"\"}");
        auto liveBad = statusJson("live", badP);
        CHECK(liveBad.find("\"persona\":\"\"") != std::string::npos && liveBad.find("인격 파일 없음") != std::string::npos);
        CHECK(statusJson("mock", okP) == "{\"ok\":true,\"mode\":\"mock\",\"model\":\"mock\"," + lim + ",\"persona\":\"\",\"personaError\":\"\"}");  // 모의 모드는 인격을 쓰지 않는다
        CHECK(statusJson("mock-fail", badP).find("\"mode\":\"mock-fail\"") != std::string::npos && statusJson("mock-fail", badP).find("personaError\":\"\"") != std::string::npos);
        // 서버 상한: 4000바이트까지 통과, 그 이상은 막힌다(화면 카운터와 같은 바이트 기준)
        MockProvider okM(false);
        CHECK(handleChat(okM, std::string(kMaxInputBytes, 'a')).ok && !handleChat(okM, std::string(kMaxInputBytes + 1, 'a')).ok);
        std::string han1333, han1334; for (int k = 0; k < 1334; ++k) { if (k < 1333) han1333 += "\xEA\xB0\x80"; han1334 += "\xEA\xB0\x80"; }  // "가" 3바이트
        CHECK(han1333.size() == 3999 && handleChat(okM, han1333).ok);   // 한글은 글자 수가 아니라 바이트로 센다(화면 카운터는 TextEncoder 바이트)
        CHECK(han1334.size() == 4002 && !handleChat(okM, han1334).ok);
    }

    std::printf(failures ? "FAILED %d\n" : "all passed\n", failures);
    return failures ? 1 : 0;
}
