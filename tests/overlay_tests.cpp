// 상태 오버레이의 순수 로직 검사(Issue #46): 잔액 해석, 조회 주기, 상태 구분, 토큰 합계, 행 구성, 단축키 해석. 가짜 키·가짜 HTTP·가짜 시계만 쓴다.
#include <cstdio>
#include <string>
#include <vector>
#include "../src/chat.hpp"
#include "../src/commands.hpp"
#include "../src/overlay_model.hpp"

static int failures = 0;
#define CHECK(c) do { if (!(c)) { std::printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); ++failures; } } while (0)

using namespace overlay;

static bool has(const std::string& s, const std::string& t) { return s.find(t) != std::string::npos; }
static HttpResponse http(int status, const std::string& body, long retry = -1) { HttpResponse r; r.status = status; r.body = body; r.retryAfterSec = retry; return r; }
static HttpResponse netErr(HttpResponse::Err e) { HttpResponse r; r.err = e; return r; }
static std::string all(const std::vector<Row>& rows) { std::string s; for (const auto& r : rows) s += r.label + "|" + r.value + "\n"; return s; }
static Level levelOf(const std::vector<Row>& rows, const std::string& label) { for (const auto& r : rows) if (r.label == label) return r.level; return Level::Dim; }

// 문서(docs.ollama.com/api/balance.md)의 예시 형식(값은 예시): 현재 플랜과 구 플랜
static const char* kCurrent = R"({"included":{"balance_usd":72.5,"allowance_usd":100,"period":{"from":"2026-09-15T09:30:00Z","until":"2026-10-15T09:30:00Z"}},"purchased":{"balance_usd":25}})";
static const char* kLegacy = R"({"included":{"session":{"remaining_percent":75,"resets_at":"2026-10-01T07:00:00Z"},"weekly":{"remaining_percent":40,"resets_at":"2026-10-05T00:00:00Z"}},"purchased":{"balance_usd":25}})";

int main() {
    // ---- OVL-04: 잔액 해석 ----
    {
        BalanceData d;
        CHECK(parseBalance(kCurrent, d) && !d.legacy && d.purchased.has && d.purchased.value == 25 && d.included.has && d.included.value == 72.5 && d.allowance.has && d.allowance.value == 100 && !d.session.has);
        BalanceData l;
        CHECK(parseBalance(kLegacy, l) && l.legacy && l.session.has && l.session.value == 75 && l.weekly.has && l.weekly.value == 40 && l.purchased.value == 25 && !l.included.has);
        BalanceData z;  // 0 은 정상값이다
        CHECK(parseBalance(R"({"included":{"balance_usd":0,"allowance_usd":100},"purchased":{"balance_usd":0}})", z) && z.purchased.has && z.purchased.value == 0 && z.included.has && z.included.value == 0);
        BalanceData m;  // 누락 필드는 만들지 않는다
        CHECK(parseBalance(R"({"purchased":{"balance_usd":3.25}})", m) && m.purchased.has && !m.included.has && !m.allowance.has && !m.session.has && !m.weekly.has);
        BalanceData m2;
        CHECK(parseBalance(R"({"included":{"session":{"remaining_percent":10}},"purchased":{}})", m2) && m2.legacy && m2.session.has && !m2.weekly.has && !m2.purchased.has);
        BalanceData ty;  // 형이 다른 값·범위를 벗어난 비율·무한대는 없는 값으로 본다
        CHECK(parseBalance(R"({"included":{"balance_usd":"5","allowance_usd":null},"purchased":{"balance_usd":1}})", ty) && !ty.included.has && !ty.allowance.has && ty.purchased.has);
        BalanceData rg; CHECK(parseBalance(R"({"included":{"session":{"remaining_percent":140},"weekly":{"remaining_percent":-1}},"purchased":{"balance_usd":2}})", rg) && !rg.session.has && !rg.weekly.has);
        BalanceData inf; CHECK(!parseBalance(R"({"purchased":{"balance_usd":1e999}})", inf));
        BalanceData dec; CHECK(parseBalance("{ \"purchased\" : { \"balance_usd\" : 1.5e1 , \"extra\": [1,{\"a\":\"\\\"b\\u00e9\"},true,false,null] } , \"unknown\": -3 }", dec) && dec.purchased.value == 15);
        // 잘못된 본문
        for (const char* bad : {"", "   ", "not json", "[]", "42", "{", "{\"purchased\":", "{}", "{\"error\":\"x\"}", "{\"purchased\":{\"balance_usd\":1}} trailing",
                                "{\"purchased\":{\"balance_usd\":01}}", "{\"purchased\":{\"balance_usd\":+1}}", "{\"purchased\":{\"balance_usd\":.5}}", "{\"purchased\":{\"balance_usd\":1,}}",
                                "{\"purchased\":5,\"included\":\"x\"}"}) { BalanceData b; CHECK(!parseBalance(bad, b)); }
        BalanceData deep; CHECK(!parseBalance(std::string(5000, '['), deep) && !parseBalance("{\"a\":" + std::string(5000, '['), deep));  // 깊은 중첩에도 스택이 넘치지 않는다
    }
    // ---- OVL-04/05: 상태 구분 ----
    {
        CHECK(interpretBalance(http(200, kCurrent)).err == BalanceError::None);
        CHECK(interpretBalance(http(200, "garbage")).err == BalanceError::Format);
        CHECK(interpretBalance(http(200, "")).err == BalanceError::Format);
        CHECK(interpretBalance(http(401, "{\"error\":\"SECRETBODY\"}")).err == BalanceError::Auth);
        CHECK(interpretBalance(http(403, "")).err == BalanceError::Suspended);
        auto rl = interpretBalance(http(429, "", 120)); CHECK(rl.err == BalanceError::RateLimited && rl.retryAfterSec == 120);
        CHECK(interpretBalance(http(503, "")).err == BalanceError::Server && interpretBalance(http(500, "")).err == BalanceError::Server && interpretBalance(http(502, "")).err == BalanceError::Server);
        CHECK(interpretBalance(http(400, "")).err == BalanceError::Format && interpretBalance(http(302, "")).err == BalanceError::Format && interpretBalance(http(402, "")).err == BalanceError::Format);
        CHECK(interpretBalance(netErr(HttpResponse::Err::Connect)).err == BalanceError::Network && interpretBalance(netErr(HttpResponse::Err::Timeout)).err == BalanceError::Network);
        // 상태마다 문구가 다르고 서버 본문이 들어가지 않는다
        std::vector<std::string> texts;
        for (auto e : {BalanceError::NoKey, BalanceError::BadKey, BalanceError::Auth, BalanceError::Suspended, BalanceError::RateLimited, BalanceError::Server, BalanceError::Network, BalanceError::Format}) {
            const std::string t = balanceErrorText(e); CHECK(!t.empty() && !has(t, "SECRET"));
            for (const auto& o : texts) CHECK(o != t);
            texts.push_back(t);
        }
        // 조회: 키 확인 뒤에만 HTTP 를 부른다. 요청의 인증 값은 "Bearer <키>" 이고 결과에 키·본문이 없다.
        int calls = 0; std::string auth;
        auto get = [&](const std::string& a) { ++calls; auth = a; return http(200, kCurrent); };
        CHECK(queryBalance([] { return std::string(); }, get).err == BalanceError::NoKey && calls == 0);
        CHECK(queryBalance([] { return std::string("abc\r\nX: 1"); }, get).err == BalanceError::BadKey && calls == 0);
        CHECK(queryBalance([] { return std::string(" "); }, get).err == BalanceError::BadKey && calls == 0);  // 키 파일 형식 오류
        CHECK(queryBalance([] { return std::string(kMaxKeyBytes + 1, 'k'); }, get).err == BalanceError::BadKey && calls == 0);
        CHECK(queryBalance([] { return std::string("sk-FAKE"); }, get).err == BalanceError::None && calls == 1 && auth == "Bearer sk-FAKE");
        auto boom = queryBalance([] { return std::string("sk-FAKE"); }, [](const std::string&) -> HttpResponse { throw std::runtime_error("sk-FAKE"); });
        CHECK(boom.err == BalanceError::Network);  // 조회 계층의 예외가 앱을 멈추지 않는다
    }
    // ---- OVL-05: 조회 주기(가짜 시계) ----
    {
        BalanceTracker t; int calls = 0;
        auto step = [&](long long now, bool visible, BalanceResult res = BalanceResult{}) {
            if (!t.due(now, visible)) return false;
            t.begin(now); ++calls; t.finish(res, now + 10, "T" + std::to_string(now)); return true;
        };
        CHECK(!step(0, false) && calls == 0);                       // 숨겨진 동안에는 조회하지 않는다
        CHECK(step(1000, true) && calls == 1);                      // 보이면 바로 한 번
        for (long long n = 1000; n < 61000; n += 100) { step(n, true); step(n, false); step(n, true); }  // 반복 켜고 끄기
        CHECK(calls == 1);
        CHECK(step(61000, true) && calls == 2);                     // 1분이 지나면 한 번 더
        CHECK(!step(120999, true) && step(121000, true) && calls == 3);
        CHECK(!step(500000, false) && calls == 3);                  // 숨기면 시간이 지나도 부르지 않는다
        // 진행 중에는 새로 부르지 않는다
        BalanceTracker f; CHECK(f.due(0, true)); f.begin(0); CHECK(!f.due(1000000, true));
        // 429: Retry-After 만큼 쉰다(1분보다 짧아도 1분은 지킨다). 아주 큰 값은 하루로 제한한다.
        BalanceTracker r; r.begin(0); BalanceResult lim; lim.err = BalanceError::RateLimited; lim.retryAfterSec = 300; r.finish(lim, 1000, "T");
        CHECK(!r.due(60000, true) && !r.due(300999, true) && r.due(301000, true));
        BalanceTracker s; s.begin(0); lim.retryAfterSec = 5; s.finish(lim, 100, "T"); CHECK(!s.due(59999, true) && s.due(60000, true));
        BalanceTracker h; h.begin(0); lim.retryAfterSec = 2000000000L; h.finish(lim, 0, "T"); CHECK(h.due(86400LL * 1000, true) && !h.due(86400LL * 1000 - 1, true));
        // 실패해도 마지막 성공값과 시각은 남고 실패가 표시된다. 다음 성공이면 실패 표시가 사라진다.
        BalanceTracker k; BalanceResult good = interpretBalance(http(200, kCurrent));
        k.begin(0); k.finish(good, 1, "10:00"); CHECK(k.hasData && k.error == BalanceError::None && k.successTime == "10:00");
        BalanceResult net; net.err = BalanceError::Network; k.begin(60000); k.finish(net, 60001, "10:01");
        CHECK(k.hasData && k.error == BalanceError::Network && k.successTime == "10:00" && k.data.purchased.value == 25);
        k.begin(120000); k.finish(good, 120001, "10:02"); CHECK(k.error == BalanceError::None && k.successTime == "10:02");
    }
    // ---- OVL-07: 토큰 합계 ----
    {
        TokenTally t; ResponseMeta a; a.promptEvalCount = 100; a.evalCount = 20; t.add(a); ResponseMeta b; b.promptEvalCount = 1; b.evalCount = 2; t.add(b);
        CHECK(t.in == 101 && t.out == 22 && t.missing == 0 && t.responses == 2);
        ResponseMeta none; t.add(none); CHECK(t.in == 101 && t.out == 22 && t.missing == 1);            // 값이 없으면 합산하지 않고 센다
        ResponseMeta half; half.promptEvalCount = 5; t.add(half); CHECK(t.in == 106 && t.out == 22 && t.missing == 2);
        // 앱 입력 처리: 성공한 모델 응답만 센다. 명령·실패·/debug 는 세지 않는다.
        struct P : ChatProvider { bool ok = true; ChatResult reply(const std::string&) override { if (!ok) return {false, "x"}; ChatResult r{true, "y"}; r.meta.promptEvalCount = 7; r.meta.evalCount = 3; return r; } } p;
        CommandContext c; c.now = [] { return std::string("T"); };
        handleInput(p, c, "a"); handleInput(p, c, "b"); CHECK(c.tokens.in == 14 && c.tokens.out == 6 && c.tokens.responses == 2);
        handleInput(p, c, "/help"); p.ok = false; handleInput(p, c, "c"); handleInput(p, c, ""); CHECK(c.tokens.responses == 2 && c.tokens.in == 14);
        MockProvider mp(false); handleInput(mp, c, "d"); CHECK(c.tokens.responses == 3 && c.tokens.missing == 1 && c.tokens.in == 14);
        CHECK(c.tokenTally().in == 14);
    }
    // ---- OVL-02/03: 지표 계산과 색 구분 ----
    {
        CHECK(cpuPercent(50, 80, 20) == 50);      // kernel 에 idle 이 포함된다: 전체 100, 바쁨 50
        CHECK(cpuPercent(100, 100, 0) == 0 && cpuPercent(0, 60, 40) == 100 && cpuPercent(0, 0, 0) == -1 && cpuPercent(200, 100, 0) == 0);
        CHECK(loadLevel(69) == Level::Normal && loadLevel(70) == Level::Warm && loadLevel(89) == Level::Warm && loadLevel(90) == Level::Hot);
        CHECK(tempLevel(74) == Level::Normal && tempLevel(75) == Level::Warm && tempLevel(84) == Level::Warm && tempLevel(85) == Level::Hot);
        CHECK(diskLevel(20.0) == Level::Normal && diskLevel(19.99) == Level::Warm);
        CHECK(formatCount(0) == "0" && formatCount(999) == "999" && formatCount(1000) == "1,000" && formatCount(1234567) == "1,234,567");
        CHECK(formatUsd(0) == "$0.00" && formatUsd(25) == "$25.00" && formatUsd(72.5) == "$72.50" && formatUsd(0.004) == "<$0.01" && formatUsd(-1.5) == "-$1.50");
    }
    // ---- OVL-02/03/05/07: 행 구성 ----
    {
        PcSnapshot pc; BalanceTracker t; TokenTally tk;
        auto rows = overlayRows(pc, t, tk, false);
        CHECK(has(all(rows), "측정 중…") && has(all(rows), "크레딧|조회 중…") && has(all(rows), "이번 실행 토큰(추정)") && has(all(rows), "입력 0 · 출력 0"));
        pc.ready = true; pc.cpu = 12; pc.ramPercent = 93; pc.ramUsedGb = 14.8; pc.ramTotalGb = 15.9; pc.gpu = PcSnapshot::Gpu::Ok; pc.gpuTemp = 76; pc.diskFreeGb = 12; pc.drive = 'C';
        rows = overlayRows(pc, t, tk, false);
        CHECK(has(all(rows), "CPU|12%") && has(all(rows), "RAM|93%   14.8 / 15.9 GB") && has(all(rows), "GPU|76°C") && has(all(rows), "DISK|C: 12 GB 남음"));
        CHECK(levelOf(rows, "CPU") == Level::Normal && levelOf(rows, "RAM") == Level::Hot && levelOf(rows, "GPU") == Level::Warm && levelOf(rows, "DISK") == Level::Warm);
        CHECK(!has(all(rows), "측정 중"));
        pc.gpu = PcSnapshot::Gpu::NoSensor; CHECK(has(all(overlayRows(pc, t, tk, false)), "GPU|센서 없음\n"));
        pc.gpu = PcSnapshot::Gpu::ReadFail; CHECK(has(all(overlayRows(pc, t, tk, false)), "GPU|센서 없음(읽기 실패)"));
        pc.cpu = -1; pc.ramPercent = -1; pc.diskFreeGb = -1;
        auto failRows = all(overlayRows(pc, t, tk, false)); CHECK(has(failRows, "CPU|읽기 실패") && has(failRows, "RAM|읽기 실패") && has(failRows, "DISK|읽기 실패"));
        // 크레딧: 현재 플랜
        t.begin(0); t.finish(interpretBalance(http(200, kCurrent)), 1, "14:32");
        auto c = all(overlayRows(pc, t, tk, false)); CHECK(has(c, "크레딧|구매 $25.00") && has(c, "|포함 $72.50 / $100.00") && has(c, "마지막 확인 14:32") && !has(c, "갱신 실패") && !has(c, "모의"));
        // 오래된 값: 마지막 성공값 + 시각 + 갱신 실패와 사유
        BalanceResult net; net.err = BalanceError::RateLimited; t.begin(60000); t.finish(net, 60001, "14:33");
        c = all(overlayRows(pc, t, tk, false)); CHECK(has(c, "구매 $25.00") && has(c, "마지막 확인 14:32") && has(c, "갱신 실패(이전 값)") && has(c, balanceErrorText(BalanceError::RateLimited)));
        // 구 플랜과 0, 누락
        BalanceTracker l; l.begin(0); l.finish(interpretBalance(http(200, kLegacy)), 1, "T"); c = all(overlayRows(pc, l, tk, false)); CHECK(has(c, "구매 $25.00") && has(c, "세션 75% · 주간 40% 남음") && !has(c, "포함 $"));
        BalanceTracker z; z.begin(0); z.finish(interpretBalance(http(200, R"({"included":{"balance_usd":0},"purchased":{"balance_usd":0}})")), 1, "T"); c = all(overlayRows(pc, z, tk, false)); CHECK(has(c, "구매 $0.00") && has(c, "포함 $0.00") && !has(c, " / $") && !has(c, "조회 불가"));
        BalanceTracker mi; mi.begin(0); mi.finish(interpretBalance(http(200, R"({"purchased":{"balance_usd":1}})")), 1, "T"); CHECK(has(all(overlayRows(pc, mi, tk, false)), "포함: 응답에 없음"));
        BalanceTracker mp; mp.begin(0); mp.finish(interpretBalance(http(200, R"({"included":{"balance_usd":2}})")), 1, "T"); CHECK(has(all(overlayRows(pc, mp, tk, false)), "구매: 응답에 없음"));
        BalanceTracker hl; hl.begin(0); hl.finish(interpretBalance(http(200, R"({"included":{"weekly":{"remaining_percent":8}},"purchased":{"balance_usd":2}})")), 1, "T"); c = all(overlayRows(pc, hl, tk, false)); CHECK(has(c, "세션 응답에 없음 · 주간 8% 남음"));
        // 조회 불가: 값이 없으면 상태만
        for (auto e : {BalanceError::NoKey, BalanceError::Auth, BalanceError::Suspended, BalanceError::RateLimited, BalanceError::Server, BalanceError::Network, BalanceError::Format}) {
            BalanceTracker u; u.begin(0); BalanceResult res; res.err = e; u.finish(res, 1, "T");
            c = all(overlayRows(pc, u, tk, false)); CHECK(has(c, "크레딧|조회 불가") && has(c, balanceErrorText(e)) && !has(c, "$") && !has(c, "마지막 확인"));
        }
        // 토큰: 값 없는 응답 구분
        tk.in = 1234; tk.out = 56; tk.missing = 2; c = all(overlayRows(pc, t, tk, false)); CHECK(has(c, "입력 1,234 · 출력 56") && has(c, "값 없는 응답 2건(합산 제외)"));
        // 모의 표시
        BalanceTracker mk; mk.begin(0); mk.finish(mockBalance(false), 1, "T"); c = all(overlayRows(pc, mk, tk, true)); CHECK(has(c, "크레딧|[모의] 구매 $"));
        BalanceTracker mf; mf.begin(0); mf.finish(mockBalance(true), 1, "T"); c = all(overlayRows(pc, mf, tk, true)); CHECK(has(c, "크레딧|[모의] 조회 불가"));
        BalanceTracker m0; CHECK(has(all(overlayRows(pc, m0, tk, true)), "[모의]"));
    }
    // ---- OVL-11: PC 지표의 마지막 측정 시각(가짜 시계) ----
    {
        PcSnapshot before;  // 첫 측정 전
        CHECK(before.at.empty() && !has(all(overlayRows(before, BalanceTracker{}, TokenTally{}, false)), "측정|"));
        PcSnapshot ok; ok.ready = true; ok.cpu = 5; ok.ramPercent = 10; ok.diskFreeGb = 100; ok.gpu = PcSnapshot::Gpu::Ok; ok.gpuTemp = 40;
        PcSnapshot a = stampMeasurement(ok, before, "11:00:00"); CHECK(a.at == "11:00:00" && has(all(overlayRows(a, BalanceTracker{}, TokenTally{}, false)), "측정|11:00:00"));
        PcSnapshot b = stampMeasurement(ok, a, "11:00:02"); CHECK(b.at == "11:00:02");                      // 갱신마다 바뀐다
        PcSnapshot part; part.ready = true; part.cpu = 7;  // 일부만 성공(나머지는 읽기 실패): 성공한 측정이 있으니 시각이 바뀐다
        CHECK(stampMeasurement(part, b, "11:00:04").at == "11:00:04");
        for (int only = 0; only < 3; ++only) { PcSnapshot p; p.ready = true; if (only == 0) p.ramPercent = 1; if (only == 1) p.diskFreeGb = 0; if (only == 2) p.gpu = PcSnapshot::Gpu::Ok; CHECK(stampMeasurement(p, b, "T2").at == "T2"); }
        PcSnapshot none; none.ready = true; none.gpu = PcSnapshot::Gpu::ReadFail;  // 전부 실패: 마지막 성공 시각이 남는다(멈춰 보인다)
        PcSnapshot c = stampMeasurement(none, b, "11:00:06"); CHECK(c.at == "11:00:02" && has(all(overlayRows(c, BalanceTracker{}, TokenTally{}, false)), "측정|11:00:02"));
        PcSnapshot first = stampMeasurement(none, PcSnapshot{}, "11:00:08"); CHECK(first.at.empty() && !has(all(overlayRows(first, BalanceTracker{}, TokenTally{}, false)), "측정|"));  // 성공한 적이 없으면 만들지 않는다
        // 크레딧의 "마지막 확인"과 구분된다
        BalanceTracker t; t.begin(0); t.finish(interpretBalance(http(200, kCurrent)), 1, "10:59");
        const std::string s = all(overlayRows(a, t, TokenTally{}, false)); CHECK(has(s, "측정|11:00:00") && has(s, "마지막 확인 10:59"));
    }
    // ---- OVL-13: null 이 섞인 응답과 weekly 없는 구 플랜 ----
    {
        BalanceData d; CHECK(parseBalance(R"({"included":{"balance_usd":72.5,"allowance_usd":100,"session":null,"weekly":null},"purchased":{"balance_usd":25}})", d) && !d.legacy && d.included.has && !d.session.has);
        BalanceData o; CHECK(parseBalance(R"({"included":{"balance_usd":5,"session":7,"weekly":"x"},"purchased":{"balance_usd":1}})", o) && !o.legacy);
        auto rowsFor = [](const char* body) { BalanceTracker t; t.begin(0); t.finish(interpretBalance(http(200, body)), 1, "T"); return all(overlayRows(PcSnapshot{}, t, TokenTally{}, false)); };
        std::string c = rowsFor(R"({"included":{"balance_usd":72.5,"allowance_usd":100,"session":null},"purchased":{"balance_usd":25}})");
        CHECK(has(c, "포함 $72.50 / $100.00") && !has(c, "세션") && !has(c, "주간"));
        c = rowsFor(R"({"included":{"session":{"remaining_percent":10}},"purchased":{"balance_usd":2}})"); CHECK(has(c, "세션 10% 남음 · 주간 응답에 없음"));
        c = rowsFor(R"({"included":{"weekly":{"remaining_percent":8}},"purchased":{"balance_usd":2}})"); CHECK(has(c, "세션 응답에 없음 · 주간 8% 남음"));
        c = rowsFor(kLegacy); CHECK(has(c, "세션 75% · 주간 40% 남음"));
        c = rowsFor(R"({"included":{"session":{},"weekly":{}},"purchased":{"balance_usd":2}})"); CHECK(has(c, "세션 응답에 없음 · 주간 응답에 없음") && !has(c, "남음") && !has(c, "%"));
        c = rowsFor(R"({"included":{"balance_usd":3,"session":{"remaining_percent":50}},"purchased":{"balance_usd":2}})"); CHECK(has(c, "세션 50% 남음") && has(c, "포함 $3.00"));  // 있는 값은 숨기지 않는다
    }
    // ---- OVL-14: 오래 숨겼다 연 경우(가짜 시계) ----
    {
        auto rows = [](const BalanceTracker& t) { return all(overlayRows(PcSnapshot{}, t, TokenTally{}, false)); };
        const std::string stale = "오래된 값(새로 확인 중)";
        BalanceTracker t; t.shown(0); CHECK(!t.stale() && !has(rows(t), stale));                       // 값이 없으면 표시하지 않는다
        t.begin(0); t.finish(interpretBalance(http(200, kCurrent)), 100, "10:00"); CHECK(!t.stale());     // 이번에 받은 값
        CHECK(t.due(60100, true)); t.begin(60100); CHECK(!t.stale() && !has(rows(t), stale));             // 계속 보이는 동안의 갱신 중에는 표시하지 않는다
        t.finish(interpretBalance(http(200, kCurrent)), 60200, "10:01");
        t.shown(90000); CHECK(!t.stale());                                                              // 1분 안에 다시 열면 새 값이다
        t.shown(60200 + 59999); CHECK(!t.stale());
        t.shown(60200 + 60000); CHECK(t.stale() && has(rows(t), stale) && has(rows(t), "구매 $25.00") && has(rows(t), "마지막 확인 10:01"));
        // 새 조회는 여전히 1분에 한 번 이하이고, 새 값이 오면 표시가 사라진다
        const long long open = 3600000; t.shown(open); CHECK(t.due(open, true)); t.begin(open); CHECK(t.stale() && !t.due(open + 1, true));
        t.finish(interpretBalance(http(200, kCurrent)), open + 300, "11:00"); CHECK(!t.stale() && !has(rows(t), stale) && !t.due(open + 59999, true));
        // 새 조회가 실패하면 갱신 실패 표시로 구분한다(이중 표시하지 않는다)
        t.shown(open * 2); CHECK(t.stale()); t.begin(open * 2); BalanceResult net; net.err = BalanceError::Network; t.finish(net, open * 2 + 5, "12:00");
        CHECK(!t.stale() && has(rows(t), "갱신 실패(이전 값)") && !has(rows(t), stale));
        // 429 대기 중에 오래 지나 다시 열면 조회하지 않고 실패 표시가 남는다
        BalanceTracker r; r.shown(0); r.begin(0); r.finish(interpretBalance(http(200, kCurrent)), 1, "T"); r.begin(60000); BalanceResult lim; lim.err = BalanceError::RateLimited; lim.retryAfterSec = 7200; r.finish(lim, 60001, "T");
        r.shown(600000); CHECK(!r.due(600000, true) && has(rows(r), "갱신 실패(이전 값)") && !has(rows(r), stale));
    }
    // ---- OVL-06: 키와 서버 본문이 화면 행과 /debug 에 없다 ----
    {
        for (int status : {200, 401, 403, 429, 503, 400}) {
            BalanceTracker t; t.begin(0);
            t.finish(queryBalance([] { return std::string("sk-FAKE-SECRETKEY"); },
                                  [status](const std::string&) { return http(status, R"({"purchased":{"balance_usd":1},"note":"SERVERBODY","error":"SERVERBODY sk-FAKE-SECRETKEY"})"); }), 1, "T");
            const std::string shown = all(overlayRows(PcSnapshot{}, t, TokenTally{}, false));
            CHECK(!has(shown, "SECRETKEY") && !has(shown, "SERVERBODY") && !has(shown, "Bearer"));
        }
        CommandContext c; c.now = [] { return std::string("T"); };
        CHECK(!has(debugMarkdown(c), "balance") && !has(debugMarkdown(c), "크레딧"));  // 잔액은 /debug 에 쓰지 않는다
    }
    // ---- OVL-08: 단축키 해석 ----
    {
        Hotkey k; std::string why;
        CHECK(parseHotkey("Ctrl+Alt+O", k, why) && k.mods == (kModControl | kModAlt) && k.vk == 'O' && k.name == "Ctrl+Alt+O");
        CHECK(parseHotkey(" control + SHIFT + alt + f9 ", k, why) && k.mods == (kModControl | kModShift | kModAlt) && k.vk == 0x78 && k.name == "Ctrl+Alt+Shift+F9");
        CHECK(parseHotkey("win+7", k, why) && k.mods == kModWin && k.vk == '7');
        CHECK(parseHotkey("alt+F24", k, why) && k.vk == 0x87);
        CHECK(std::string(kDefaultHotkey) == "Ctrl+Alt+O" && parseHotkey(kDefaultHotkey, k, why));
        for (const char* bad : {"", "O", "Shift+O", "Ctrl", "Ctrl+Alt", "Ctrl+", "+O", "Ctrl++O", "Ctrl+Ctrl+O", "Ctrl+O+P", "Ctrl+Foo+O", "Ctrl+F0", "Ctrl+F25", "Ctrl+OO", "Ctrl+!", "Ctrl+한", "Ctrl+F1x"}) {
            Hotkey b; std::string w; CHECK(!parseHotkey(bad, b, w) && !w.empty());
        }
        CHECK(has(hotkeyFailureMessage("Ctrl+Alt+O", 1409), "다른 프로그램") && has(hotkeyFailureMessage("Ctrl+Alt+O", 1409), "Ctrl+Alt+O"));
        CHECK(has(hotkeyFailureMessage("Ctrl+Alt+O", 5), "5") && !has(hotkeyFailureMessage("Ctrl+Alt+O", 5), "다른 프로그램"));
    }
    std::printf(failures ? "FAILED %d\n" : "all passed\n", failures);
    return failures ? 1 : 0;
}
