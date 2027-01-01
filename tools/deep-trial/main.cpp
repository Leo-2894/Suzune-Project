// 딥 서치를 재는 개발용 도구(Issue #177). 설치본에 넣지 않는다. 쓰는 법과 시험지의 꼴: tools/deep-trial/README.md
// 앱의 입력 처리(handleInput)와 ChatGPT 공급자를 그대로 쓰고, 그 아래의 연결만 바꿔 요청을 모두 적고 차례마다 가짜나 진짜로 답한다.
// 창, 소리, 포트를 쓰지 않고 사용자의 자료 폴더를 읽지 않는다. 진짜 요청이 있을 때만 저장된 ChatGPT 연결을 제품의 코드로 쓴다.
#include <winsock2.h>
#include <windows.h>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdio>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <mutex>
#include <thread>
#include "../../src/chatgpt.hpp"
#include "../../src/commands.hpp"
#include "../../src/connection.hpp"
#include "../../src/evaldesk.hpp"

namespace fs = std::filesystem;
using json::Value;
using namespace std::chrono_literals;

static std::string slurp(const fs::path& p) { std::ifstream f(p, std::ios::binary); std::string s{std::istreambuf_iterator<char>(f), {}}; return s.rfind("\xEF\xBB\xBF", 0) == 0 ? s.substr(3) : s; }
static std::string q(const std::string& s) { return "\"" + jsonEscape(s) + "\""; }
static std::string arr(const std::vector<std::string>& v) { std::string s = "["; for (size_t i = 0; i < v.size(); ++i) s += (i ? "," : "") + q(v[i]); return s + "]"; }
static long long nowMs() { return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::system_clock::now().time_since_epoch()).count(); }
static std::string clockText(const char* f) { const std::time_t t = std::time(nullptr); std::tm n{}; localtime_s(&n, &t); char b[32]; std::strftime(b, sizeof b, f, &n); return b; }
static const Value* arrayOf(const Value& v, const char* k) { const Value* a = v.get(k); return a && a->type == Value::Type::Array ? a : nullptr; }
static std::vector<std::string> strings(const Value& v, const char* k) { std::vector<std::string> o; if (const Value* a = arrayOf(v, k)) for (const Value& x : a->items) if (x.type == Value::Type::String) o.push_back(x.s); return o; }
static long long number(const Value& v, const char* k, long long d) { const Value* n = v.get(k); return n && n->type == Value::Type::Number ? static_cast<long long>(n->n) : d; }
static bool flag(const Value& v, const char* k) { const Value* b = v.get(k); return b && b->type == Value::Type::Bool && b->b; }

// ---- 진짜 요청의 상한. 보내기 전에 세고, 실패해도 센 채로 둔다. 닿으면 더 보내지 않는다 ----
struct Budget {
    fs::path file; int max = 0, used = 0; std::string until = "23:59"; bool halt = false; std::mutex m;
    bool left() { std::lock_guard<std::mutex> lk(m); return !halt && used < max && clockText("%H:%M") < until; }
    bool take() { std::lock_guard<std::mutex> lk(m); if (halt || used >= max || clockText("%H:%M") >= until) return false; ++used; std::ofstream(file, std::ios::trunc) << used; return true; }
};

// ---- 기록 ----
struct Log {
    std::ofstream out; std::mutex m;
    void line(const std::string& s) { std::lock_guard<std::mutex> lk(m); out << s << "\n"; out.flush(); }
};

// 응답 원문에서 따로 볼 주소들: 검색이 돌려준 목록, 인용, 모델이 스스로 연 것
struct Seen { std::vector<std::string> listed, cited, opened; std::string usage = "null"; };
static Seen seenIn(const std::string& body) {
    Seen s; const auto add = [](std::vector<std::string>& v, const std::string& u) { if (!u.empty() && std::find(v.begin(), v.end(), u) == v.end()) v.push_back(u); };
    std::istringstream in(body);
    for (std::string l; std::getline(in, l);) {
        if (!l.empty() && l.back() == '\r') l.pop_back();
        Value ev; if (l.rfind("data:", 0) != 0 || !json::parse(l.substr(5), ev)) continue;
        if (const Value* a = ev.get("annotation"); a && a->str("type") == "url_citation") add(s.cited, a->str("url"));
        if (const Value* r = ev.get("response")) if (const Value* u = r->get("usage"); u && u->type == Value::Type::Object) { s.usage = "{"; for (const auto& f : u->fields) if (f.second.type == Value::Type::Number) s.usage += (s.usage.size() > 1 ? "," : "") + q(f.first) + ":" + std::to_string(static_cast<long long>(f.second.n)); s.usage += "}"; }
        const Value* it = ev.str("type") == "response.output_item.done" ? ev.get("item") : nullptr; if (!it) continue;
        if (const Value* act = it->get("action")) { add(s.opened, act->str("url")); if (const Value* v = arrayOf(*act, "sources")) for (const Value& x : v->items) add(s.listed, x.str("url")); }
        if (const Value* c = arrayOf(*it, "content")) for (const Value& p : c->items) if (const Value* v = arrayOf(p, "annotations")) for (const Value& a : v->items) if (a.str("type") == "url_citation") add(s.cited, a.str("url"));
    }
    return s;
}
// 짧게 적은 가짜 답을 진짜와 같은 꼴의 응답 원문으로 만든다. 앱의 읽는 코드를 그대로 지나간다
static std::string sse(const Value& f) {
    std::string o; const auto ev = [&](const std::string& s) { o += "data: " + s + "\n\n"; };
    const std::vector<std::string> sources = strings(f, "sources"), queries = strings(f, "queries"), opened = strings(f, "opened"), cited = strings(f, "cited");
    if (!sources.empty() || !queries.empty()) { std::string list; for (const std::string& u : sources) list += (list.empty() ? "" : ",") + std::string("{\"type\":\"url\",\"url\":") + q(u) + "}"; ev("{\"type\":\"response.output_item.done\",\"item\":{\"type\":\"web_search_call\",\"status\":\"completed\",\"action\":{\"type\":\"search\",\"query\":" + q(queries.empty() ? "" : queries[0]) + ",\"queries\":" + arr(queries) + ",\"sources\":[" + list + "]}}}"); }
    for (const std::string& u : opened) ev("{\"type\":\"response.output_item.done\",\"item\":{\"type\":\"web_search_call\",\"status\":\"completed\",\"action\":{\"type\":\"open_page\",\"url\":" + q(u) + "}}}");
    ev("{\"type\":\"response.output_text.delta\",\"delta\":" + q(f.str("text")) + "}");
    for (const std::string& u : cited) ev("{\"type\":\"response.output_text.annotation.added\",\"annotation\":{\"type\":\"url_citation\",\"url\":" + q(u) + "}}");
    ev("{\"type\":\"response.completed\",\"response\":{\"status\":\"completed\",\"usage\":{\"input_tokens\":1,\"output_tokens\":1}}}");
    return o;
}

// ---- 요청 하나하나를 적고 가짜나 진짜로 답하는 연결 ----
constexpr const char *kPlanStep = "나누기", *kFindStep = "찾기", *kCheckStep = "맞춰 보기", *kMoreStep = "더 찾기", *kAnswerStep = "답하기", *kChatStep = "평소 대화", *kQuickFind = "빠른 검색 찾기", *kQuickAnswer = "빠른 검색 답하기", *kDecideStep = "명령 결정", *kScreenStep = "화면 답하기", *kTranslateStep = "번역", *kPlaceStep = "주소 찾기", *kItemStep = "품목 정하기", *kPriceStep = "값 찾기", *kAgainStep = "다시 보기", *kPriceSay = "최저가 답하기", *kPickStep = "고르기", *kOther = "그 밖";
struct Router : chatgpt::Web {
    Log& log; Budget& budget; chatgpt::Web* real; fs::path base;
    std::mutex m; std::condition_variable cv; std::map<std::string, Value> steps; std::map<std::string, size_t> turn; std::string phase = "앞"; int input = 0, next = 0, flying = 0, sentCount = 0; bool checked = false, ended = false, freed = false, spent = false;  // spent: 상한이나 시각에 걸려 진짜 요청을 하나라도 못 보냈다
    std::function<void(const std::string& step)> onStart;
    Router(Log& l, Budget& b, chatgpt::Web* r, fs::path d) : log(l), budget(b), real(r), base(std::move(d)) {}

    void begin(const std::string& p, int i, std::map<std::string, Value> s) { std::lock_guard<std::mutex> lk(m); phase = p; input = i; steps = std::move(s); turn.clear(); checked = ended = freed = false; sentCount = 0; }
    int count() { std::lock_guard<std::mutex> lk(m); return sentCount; }
    void end() { std::lock_guard<std::mutex> lk(m); ended = true; }
    // 풀린 뒤에 남은 요청이 끝나기를 기다린다(늦은 답과 새 요청을 보려고). 돌아오지 않는 가짜는 여기서 놓아 준다
    void settle(long long ms) { std::unique_lock<std::mutex> lk(m); cv.wait_for(lk, std::chrono::milliseconds(ms), [&] { return flying == 0; }); freed = true; cv.notify_all(); cv.wait_for(lk, 125s, [&] { return flying == 0; }); }

    std::string stepOf(const Value& v, bool web) {
        const std::string i = v.str("instructions"); std::string dev; if (const Value* a = arrayOf(v, "input")) for (const Value& x : a->items) if (x.str("role") == "developer") dev += x.str("content") + "\n";
        if (i == deep::kPlanNote) return kPlanStep;
        if (i == deep::kCheckNote) return kCheckStep;
        if (i == deep::kFindNote) return checked ? kMoreStep : kFindStep;
        if (dev.find(deep::kAnswerNote) != std::string::npos) return kAnswerStep;
        if (i == best::kItemNote) return kItemStep;
        if (i == best::kPriceNote) return kPriceStep;
        if (i == best::kAgainNote) return kAgainStep;
        if (dev.find(best::kSayNote) != std::string::npos) return kPriceSay;
        if (i == kSearchInstruction) return kQuickFind;
        if (i == places::kFindNote) return kPlaceStep;
        if (dev.find(kWebNote) != std::string::npos) return kQuickAnswer;
        if (dev.find(kScreenNote) != std::string::npos || dev.find(kClipNote) != std::string::npos) return kScreenStep;
        if (i.rfind("You turn one short Korean PC command", 0) == 0) return kDecideStep;
        if (i.rfind(kTranslateInstruction, 0) == 0) return kTranslateStep;
        return web || dev.empty() ? kOther : kChatStep;
    }
    HttpResponse send(const std::string& method, const std::string& url, const std::string& headers, const std::string& body) override {
        Value v; json::parse(body, v); const Value* tools = arrayOf(v, "tools"); const bool web = tools && !tools->items.empty();
        std::string ask; if (const Value* a = arrayOf(v, "input"); a && !a->items.empty()) ask = a->items.back().str("content");
        int no = 0, in = 0; std::string step, when; Value reply; bool set = false; std::function<void(const std::string&)> start;
        {
            std::lock_guard<std::mutex> lk(m); no = ++next; ++sentCount; ++flying; in = input; step = stepOf(v, web); if (step == kCheckStep) checked = true;
            when = ended ? "풀린 뒤" : phase; start = onStart;
            if (const auto it = steps.find(step); it != steps.end()) {  // 배열이면 match(찾을 말에 든 글)가 맞는 것, 없으면 차례대로
                set = true; reply = it->second;
                if (reply.type == Value::Type::Array) {
                    const Value all = reply; set = false;
                    for (const Value& x : all.items) if (const std::string k = x.str("match"); !k.empty() && ask.find(k) != std::string::npos) { reply = x; set = true; break; }
                    while (!set && turn[step] < all.items.size()) { const Value& x = all.items[turn[step]++]; if (x.str("match").empty()) { reply = x; set = true; } }
                }
            }
        }
        const long long sentAt = nowMs(); const bool wantsReal = set && reply.type == Value::Type::String && reply.s == "진짜";
        std::string from = wantsReal ? "진짜" : set ? "가짜" : "정하지 않음"; HttpResponse r;
        if (start) start(step);
        if (wantsReal) {
            if (!real) { from = "진짜(허락 없음)"; r.err = HttpResponse::Err::Connect; }
            else if (!budget.take()) { from = "진짜(상한이나 시각에 닿음)"; { std::lock_guard<std::mutex> lk(m); spent = true; } r.err = HttpResponse::Err::Connect; }
            else { r = real->send(method, url, headers, body); if (r.err == HttpResponse::Err::None && (r.status == 401 || r.status == 403 || r.status == 429)) { std::lock_guard<std::mutex> lk(budget.m); budget.halt = true; } }
        } else if (set) {
            { std::unique_lock<std::mutex> lk(m); const bool hang = flag(reply, "hang"); if (hang) cv.wait(lk, [&] { return freed; }); else { lk.unlock(); std::this_thread::sleep_for(std::chrono::milliseconds(number(reply, "delayMs", 0))); } if (hang) r.err = HttpResponse::Err::Timeout; }
            r.status = static_cast<int>(number(reply, "status", 200));
            const std::string file = reply.str("sse"); r.body = !file.empty() ? slurp(base / fs::u8path(file)) : r.status == 200 ? sse(reply) : reply.str("body");
        } else r.err = HttpResponse::Err::Connect;  // 시험지가 정하지 않은 요청은 실패로 돌려주고 그렇다고 적는다
        const Seen s = seenIn(r.body); std::string text; ResponseMeta meta; chatgpt::Fail f; if (r.err == HttpResponse::Err::None) chatgpt::readStream(r.body, r.status, text, meta, f);
        bool late = false; { std::lock_guard<std::mutex> lk(m); late = ended || in != input; }
        log.line("{\"kind\":\"요청\",\"no\":" + std::to_string(no) + ",\"phase\":" + q(when) + ",\"input\":" + std::to_string(in) + ",\"step\":" + q(step) + ",\"from\":" + q(from) + ",\"sentAt\":" + std::to_string(sentAt) + ",\"receivedAt\":" + std::to_string(nowMs()) + ",\"late\":" + (late ? "true" : "false")
                 + ",\"web\":" + (web ? "true" : "false") + ",\"ask\":" + q(ask) + ",\"body\":" + q(body) + ",\"error\":" + std::to_string(static_cast<int>(r.err)) + ",\"status\":" + std::to_string(r.err == HttpResponse::Err::None ? r.status : 0) + ",\"queries\":" + arr(chatgpt::searchQueries(r.body)) + ",\"listed\":" + arr(s.listed) + ",\"cited\":" + arr(s.cited) + ",\"opened\":" + arr(s.opened) + ",\"text\":" + q(text) + ",\"usage\":" + s.usage + ",\"response\":" + q(r.body) + "}");
        { std::lock_guard<std::mutex> lk(m); --flying; cv.notify_all(); }
        return r;
    }
};

// 진짜 요청이 없는 시험의 로그인: 지어낸 값으로 저장한 파일과 지어낸 토큰
struct FakeLogin : chatgpt::Web { HttpResponse send(const std::string&, const std::string&, const std::string&, const std::string&) override { HttpResponse r; r.status = 200; r.body = "{\"access_token\":\"fake-access-token\",\"refresh_token\":\"fake-refresh-token\",\"expires_in\":360000}"; return r; } };
struct Ollama : ChatProvider { std::atomic<int> calls{0}; ChatResult reply(const std::string&) override { ++calls; return {true, "(가짜 Ollama 답)"}; } ChatResult decide(const std::string&, const std::string&) override { ++calls; return {true, "none"}; } };

// 웹 검색은 앱처럼 공급자가 한다. 열어 둔 문서는 시험지가 있다고 할 때만 있다(evaldesk 는 늘 있다고 한다)
struct Hands : pc::SearchExecutor {
    bool doc; std::function<void(const std::string&)> opened;  // opened: 앱이 주소를 열려고 했다. 정말로 열지 않는다
    Hands(std::shared_ptr<pc::Executor> b, bool d, std::function<pc::Done(const std::string&)> s, std::function<void(const std::string&)> o) : SearchExecutor(std::move(b), std::move(s)), doc(d), opened(std::move(o)) {}
    pc::Done run(pc::Action a, const pc::Target& t) override { if (a == pc::Action::OpenUrl) opened(t.path.empty() ? t.label : t.path); return SearchExecutor::run(a, t); }
    pc::Found find(pc::Action a, const std::string& w) override { return a == pc::Action::DocAsk && !doc ? pc::Found{pc::Failure::NoTarget, "열어 둔 문서가 없어."} : SearchExecutor::find(a, w); }
};

// 앱 하나. 껐다 켜거나 캐릭터를 바꾸면 새로 만든다. 기억 파일만 이어진다
struct App {
    std::vector<std::string> tried;  // 이 입력에서 열려고 한 주소
    CommandContext ctx; Ollama ollama; std::unique_ptr<connection::Connection> conn; std::unique_ptr<chatgpt::Provider> gpt; std::shared_ptr<evaldesk::Desk> desk;
    App(const Value& paper, const std::string& name, const fs::path& dir, chatgpt::Auth& auth, Router& web, const std::string& provider) {
        PersonaState p; const std::string whole = paper.str("persona"); p = parsePersona(whole); if (!p.ok()) { p = PersonaState(); p.system = whole.empty() ? "너는 시험용 캐릭터다. 짧고 다정한 반말을 쓴다." : whole; }
        p.name = name; ctx.info.persona = name; ctx.dub.on = false;
        const fs::path settings = dir / L"settings.txt"; characters::writeSetting(settings, "provider", provider); characters::writeSetting(settings, "model", paper.str("model").empty() ? "gpt-6-luna" : paper.str("model"));
        conn = std::make_unique<connection::Connection>(settings, &ollama, &auth, [] { return std::string("fake-key-0123456789"); });
        gpt = std::make_unique<chatgpt::Provider>(auth, web, p, [c = conn.get()] { return c->model(); }); conn->gpt = gpt.get();
        if (const std::string day = paper.str("today"); !day.empty()) ctx.memory.today = [day] { return day; };
        ctx.memory.useFile(dir / fs::u8path("memory-" + name + ".dat"));
        if (ctx.memory.view().items.empty()) for (const std::string& s : strings(paper, "memory")) ctx.memory.remember("시험", true, 0, s);
        gpt->memoryPrompt = [this] { const std::string m = ctx.memory.prompt(), t = ctx.tasks.prompt(); return (m.empty() ? t : t.empty() ? m : m + "\n\n" + t) + "\n\n" + proactive::instruction(alarms::todayText(ctx.clock().now)); };  // main.cpp 의 chatNotes 와 같다
        gpt->cannotNote = kCannotInstruction; const std::string state = paper.str("pcState"); gpt->pcState = [state] { return state; };
        if (const std::string lang = paper.str("language"); !lang.empty()) gpt->language = [lang] { return lang; };
        std::error_code ec; fs::create_directories(dir / L"work", ec); desk = std::make_shared<evaldesk::Desk>(ctx, *conn, dir / L"work");
        ctx.tasks.use(std::make_shared<Hands>(desk, flag(paper, "openDoc"), [this](const std::string& w) { return ctx.work()->count() ? webSearch(*conn, w) : pc::Done{pc::Failure::ExecFailed, frame::kCallLimit}; }, [this](const std::string& u) { tried.push_back(u); }));
        ctx.placePc = std::make_shared<CommandContext::PlacePc>(); ctx.placePc->inner = [](const std::string&) { return false; };
    }
};

static std::map<std::string, Value> stepsOf(const Value& v, const Value* common) {
    std::map<std::string, Value> m; for (const Value* s : {common, v.get("steps")}) if (s && s->type == Value::Type::Object) for (const auto& f : s->fields) m[f.first] = f.second;
    return m;
}
static Value text(const std::string& s) { Value v; v.type = Value::Type::String; v.s = s; return v; }
static Value fake(const std::string& t, const std::vector<std::string>& sources = {}) { Value v, a; v.type = Value::Type::Object; a.type = Value::Type::Array; for (const std::string& u : sources) a.items.push_back(text(u)); v.fields = {{"text", text(t)}, {"sources", a}}; return v; }

static const char* statusName(pc::Status s) {
    switch (s) { case pc::Status::Proposed: return "제안"; case pc::Status::Pending: return "묻는 중"; case pc::Status::Approved: return "승인"; case pc::Status::Rejected: return "거절"; case pc::Status::Cancelled: return "취소"; case pc::Status::Expired: return "기한 지남"; case pc::Status::Running: return "하는 중"; case pc::Status::Succeeded: return "함"; default: return "못 함"; }
}

// ---- 최저가 찾기의 기록: 보인 차례대로 한 줄씩. place 는 그 줄이 보인 곳 ----
static std::string rowJson(const best::Row& r, const std::string& place, const std::string& section, const std::string& why = {}) {
    return "{\"place\":" + q(place) + ",\"table\":" + q(section) + ",\"seller\":" + q(r.seller) + ",\"name\":" + q(r.name) + ",\"price\":" + std::to_string(r.price) + ",\"ship\":" + (r.ship ? std::to_string(*r.ship) : "null") + ",\"total\":" + (r.ship ? std::to_string(*r.total()) : "null") + ",\"state\":" + q(best::stateText(r)) + ",\"seen\":" + q(r.seen) + ",\"check\":" + q(best::checkText(r)) + ",\"url\":" + q(r.url) + ",\"kind\":" + q(r.kind) + (why.empty() ? "" : ",\"why\":" + q(why)) + "}";
}
static std::string priceJson(const best::Report& d) {
    std::string rows, gone, buttons; const auto put = [&](const std::vector<best::Row>& v, const char* place, const std::string& title, size_t max, bool first = false) { for (size_t i = 0; i < v.size() && i < max; ++i) rows += (rows.empty() ? "" : ",") + rowJson(v[i], first && !i ? "1위" : place, title); };
    for (const best::Section& s : d.sections) { put(s.rows, "표", s.title, best::kMaxTable, s.first); put(s.cheaper, "따로 보인 더 싼 줄", s.title, best::kMaxOther); put(s.weird, "의심됨", s.title, best::kMaxOther); put(s.unsure, "같은 모델인지 모름", s.title, best::kMaxOther); }
    for (const best::Gone& g : d.gone) gone += (gone.empty() ? "" : ",") + rowJson(g.row, "버림", g.row.section(), g.why);
    for (const best::Button& b : d.buttons) buttons += (buttons.empty() ? "" : ",") + std::string("{\"name\":") + q(b.name) + ",\"url\":" + q(b.url) + "}";
    return "{\"item\":" + q(d.item.label()) + ",\"rows\":[" + rows + "],\"gone\":[" + gone + "],\"buttons\":[" + buttons + "],\"said\":" + q(d.said) + ",\"remark\":" + q(d.remark) + ",\"note\":" + q(d.note) + ",\"screen\":" + q(d.text + "\n" + best::boardText(d, true) + "\n" + d.note) + "}";
}

struct Runner {
    Router& web; chatgpt::Auth& auth; const Value& paper; fs::path dir; std::unique_ptr<App> app; std::string name, provider; int no = 0;
    Runner(Router& w, chatgpt::Auth& a, const Value& p, fs::path d) : web(w), auth(a), paper(p), dir(std::move(d)) { name = p.str("character").empty() ? "하루" : p.str("character"); provider = p.str("connection") == "ollama" ? "ollama" : "chatgpt"; fresh(); }
    void fresh() { app.reset(); app = std::make_unique<App>(paper, name, dir, auth, web, provider); }
    std::string state() { std::string mem; for (const Memory& x : app->ctx.memory.view().items) mem += (mem.empty() ? "" : ",") + q(x.text); return "\"mode\":" + std::string(app->ctx.deep.on ? "\"켜짐\"" : "\"꺼짐\"") + ",\"provider\":" + q(provider) + ",\"character\":" + q(name) + ",\"memory\":[" + mem + "]"; }

    // 고르기 칸이 떴으면 시험지의 "고르기"대로 답한다: 꼴에 맞는 보기 누르기, 직접 적기, 취소, 답하지 않고 두기. waited 는 칸이 떠 있던 시간이다
    std::string choose(ChatResult& r, const std::map<std::string, Value>& steps, const std::string& stopAt, long long& waited, std::atomic<long long>& pressed, std::atomic<int>& before) {
        CommandContext& ctx = app->ctx; std::vector<std::string> shown; long long id = 0;
        { std::lock_guard<std::mutex> lk(ctx.mu); if (!ctx.best.fresh) return {}; for (const best::Item& i : ctx.best.options) shown.push_back(i.label()); id = ctx.best.gate; }
        const auto it = steps.find(kPickStep); const Value none, &how = it == steps.end() ? none : it->second; const long long at = nowMs(); std::string did = "두기", said;
        std::this_thread::sleep_for(std::chrono::milliseconds(number(how, "afterMs", 0))); int pick = -1;
        if (stopAt == kPickStep) { did = "멈춤"; const auto j = ctx.work(); before = web.count(); pressed = nowMs(); said = j->stop() ? "멈춤" : "멈출 일이 없어서 취소"; }
        else if (flag(how, "cancel")) did = "취소";
        else if (!flag(how, "leave")) {
            for (const std::string& p : strings(how, "pick")) for (size_t i = 0; pick < 0 && i < shown.size(); ++i) if (std::regex_search(shown[i], std::regex(p, std::regex::icase))) pick = static_cast<int>(i);
            if (pick >= 0) { did = "보기"; said = shown[static_cast<size_t>(pick)]; } else if (said = how.str("type"); !said.empty()) did = "직접 적기";
        }
        const long long done = nowMs(); waited += done - at;
        if (did == "보기" || did == "취소" || did == "멈춤") { const Working working(ctx.work()); r = afterApproval(*app->conn, ctx, did == "보기" ? ctx.tasks.approve(id, static_cast<size_t>(pick)) : ctx.tasks.cancel(id)); }
        else if (did == "직접 적기") r = handleInput(*app->conn, ctx, said, {}, LiveOut());
        return "{\"options\":" + arr(shown) + ",\"shownAt\":" + std::to_string(at) + ",\"answeredAt\":" + (did == "두기" ? std::string("null") : std::to_string(done)) + ",\"how\":" + q(did) + ",\"answer\":" + q(said) + "}";
    }

    // 입력 하나. 앞에 한 말(phase "앞")도 같은 길을 지난다
    void one(const Value& v, const std::string& phase, const Value* common) {
        const std::string in = v.type == Value::Type::String ? v.s : v.str("input"); const int at = ++no; CommandContext& ctx = app->ctx;
        std::map<std::string, Value> steps = stepsOf(v, common); std::string note;
        if (in == "[앱 다시 켜기]") { fresh(); web.log.line("{\"kind\":\"입력\",\"no\":" + std::to_string(at) + ",\"phase\":" + q(phase) + ",\"text\":" + q(in) + "," + state() + "}"); return; }
        if (in.rfind("[캐릭터 바꾸기] ", 0) == 0) { name = in.substr(std::string("[캐릭터 바꾸기] ").size()); fresh(); web.log.line("{\"kind\":\"입력\",\"no\":" + std::to_string(at) + ",\"phase\":" + q(phase) + ",\"text\":" + q(in) + "," + state() + "}"); return; }
        if (in.rfind("[연결] ", 0) == 0) { provider = in.substr(std::string("[연결] ").size()) == "ollama" ? "ollama" : "chatgpt"; int code = 0; app->conn->handle("/api/connection/provider", provider, code); forgetEarlier(ctx); web.log.line("{\"kind\":\"입력\",\"no\":" + std::to_string(at) + ",\"phase\":" + q(phase) + ",\"text\":" + q(in) + "," + state() + "}"); return; }
        if (in.rfind("[단추] ", 0) == 0) {  // 결과의 단추나 링크를 누른다. 앱의 여는 함수를 지나고, 정말로 열지는 않는다
            const std::string want = in.substr(std::string("[단추] ").size()); std::string url = want.rfind("http", 0) == 0 ? want : std::string(), pushed = want; app->tried.clear();
            for (const best::Button& b : ctx.best.last.buttons) if (url.empty() && b.name.find(want) != std::string::npos) { url = b.url; pushed = b.name; }
            const bool ok = !url.empty() && openSource(ctx, url, [&](const std::string& u) { app->tried.push_back(u); });
            web.log.line("{\"kind\":\"입력\",\"no\":" + std::to_string(at) + ",\"phase\":" + q(phase) + ",\"text\":" + q(in) + ",\"route\":\"단추\",\"button\":" + q(pushed) + ",\"url\":" + q(url) + ",\"ok\":" + (ok ? "true" : "false") + ",\"opened\":" + arr(app->tried) + "," + state() + "}"); return;
        }
        app->tried.clear(); web.begin(phase, at, steps); { std::lock_guard<std::mutex> lk(ctx.mu); ctx.best.last = {}; }
        // 정한 차례가 시작되고 afterMs 뒤에 멈춤을 누른다
        std::atomic<long long> pressed{0}; std::atomic<int> before{0}; std::thread stopper; std::mutex sm; std::condition_variable sc; bool reached = false, over = false; std::string want;
        const Value* stop = v.type == Value::Type::Object ? v.get("stop") : nullptr;
        if (stop && stop->type == Value::Type::Object) {
            want = stop->str("at"); const long long ms = number(*stop, "afterMs", 0);
            { std::lock_guard<std::mutex> lk(web.m); web.onStart = [&](const std::string& s) { if (s == want) { std::lock_guard<std::mutex> k(sm); reached = true; sc.notify_all(); } }; }
            stopper = std::thread([&, ms] { { std::unique_lock<std::mutex> k(sm); sc.wait(k, [&] { return reached || over; }); if (!reached) return; } std::this_thread::sleep_for(std::chrono::milliseconds(ms)); std::shared_ptr<frame::Job> j; { std::lock_guard<std::mutex> k(ctx.mu); j = ctx.job; } before = web.count(); pressed = nowMs(); if (j) j->stop(); });
        }
        std::atomic<bool> running{true}; std::vector<std::string> progress; std::thread watch([&] { std::string last; while (running) { std::shared_ptr<frame::Job> j; { std::lock_guard<std::mutex> k(ctx.mu); j = ctx.job; } const std::string l = j ? j->line() : std::string(); if (!l.empty() && l != last) progress.push_back(last = l); std::this_thread::sleep_for(10ms); } });  // 화면의 진행 한 줄
        const bool was = ctx.deep.on; const long long lastTask = ctx.tasks.lastId(), t0 = nowMs(); ChatResult r; bool asked = false;
        if (in == "[취소]" || in.rfind("[승인", 0) == 0) {
            long long id = 0; for (const pc::Task& t : ctx.tasks.list()) if (t.status == pc::Status::Pending) id = t.id;
            const Working working(ctx.work()); const size_t pick = in.size() > 8 && in[in.size() - 2] >= '1' && in[in.size() - 2] <= '9' ? static_cast<size_t>(in[in.size() - 2] - '1') : 0;
            r = afterApproval(*app->conn, ctx, in == "[취소]" ? ctx.tasks.cancel(id) : ctx.tasks.approve(id, pick));
        } else { VoiceNote voice; voice.on = v.type == Value::Type::Object && flag(v, "voice"); r = handleInput(*app->conn, ctx, in, voice, flag(paper, "live") ? LiveOut([](const LivePiece&) {}) : LiveOut()); }
        long long waited = 0; const std::string picks = choose(r, steps, want, waited, pressed, before);
        const long long t1 = nowMs(); web.end(); running = false; watch.join();
        { std::lock_guard<std::mutex> k(sm); over = true; sc.notify_all(); } if (stopper.joinable()) stopper.join();
        { std::lock_guard<std::mutex> lk(web.m); web.onStart = nullptr; }
        const int atEnd = web.count(); web.settle(number(paper, "settleMs", pressed ? 5000 : 300));
        std::string tasks; for (const pc::Task& t : ctx.tasks.list()) if (t.id > lastTask) { asked = asked || t.status == pc::Status::Pending; tasks += (tasks.empty() ? "" : ",") + std::string("{\"name\":") + q(t.gate ? t.name : pc::actionRow(t.action).code) + ",\"words\":" + q(t.words) + ",\"status\":" + q(statusName(t.status)) + "}"; }
        const bool priced = ctx.best.last.calls > 0, deepRan = !r.callNote.empty() && !priced;
        const std::string route = ctx.deep.on != was ? (ctx.deep.on ? "모드 켜기" : "모드 끄기") : priced ? "최저가 찾기" : deepRan ? "딥 서치" : r.system && r.text.find("딥 서치는 ChatGPT") != std::string::npos ? "켜지 않음" : asked ? "먼저 묻기" : in.rfind("/search ", 0) == 0 || in.rfind("/검색 ", 0) == 0 ? "빠른 검색" : !in.empty() && (in[0] == '/' || in[0] == '.') ? "명령" : in[0] == '[' ? "승인 칸" : !tasks.empty() ? "평소 대화와 작업" : r.system ? "앱이 바로 답함" : "평소 대화";
        web.log.line("{\"kind\":\"입력\",\"no\":" + std::to_string(at) + ",\"phase\":" + q(phase) + ",\"text\":" + q(in) + ",\"startAt\":" + std::to_string(t0) + ",\"endAt\":" + std::to_string(t1) + ",\"ms\":" + std::to_string(t1 - t0) + ",\"route\":" + q(route) + ",\"ok\":" + (r.ok ? "true" : "false") + ",\"first\":" + q(r.first) + ",\"reply\":" + q(r.text) + ",\"notice\":" + q(r.notice) + ",\"sources\":" + arr(r.sources) + ",\"queries\":" + arr(r.queries) + ",\"callNote\":" + q(r.callNote) + ",\"askBox\":" + (r.taskJson.empty() ? "null" : r.taskJson) + ",\"tasks\":[" + tasks + "],\"progress\":" + arr(progress) + ",\"waitMs\":" + std::to_string(waited) + ",\"workMs\":" + std::to_string(t1 - t0 - waited) + ",\"picks\":[" + picks + "],\"opened\":" + arr(app->tried) + (priced ? ",\"price\":" + priceJson(ctx.best.last) : std::string()) + ",\"requests\":" + std::to_string(atEnd)
                     + (pressed ? ",\"stop\":{\"pressedAt\":" + std::to_string(pressed) + ",\"freedMs\":" + std::to_string(t1 - pressed) + ",\"sentAfter\":" + std::to_string(web.count() - before) + "}" : std::string(stop ? ",\"stop\":null" : "")) + "," + state() + "}");
    }
    // 앞에 한 말을 짧게 적은 꼴. 모두 앱의 길을 그대로 지나게 가짜 답으로 바꾼다
    void past(const Value& v) {
        if (const Value* d = v.get("deep")) {
            Value w; w.type = Value::Type::Object; std::string facts, nums; std::vector<std::string> urls; int n = 0;
            if (const Value* a = arrayOf(*d, "facts")) for (const Value& f : a->items) { std::string u; for (const std::string& x : strings(f, "urls")) { u += (u.empty() ? "" : " ") + x; urls.push_back(x); } facts += "사실: " + f.str("text") + " | - | " + u + "\n"; nums += (nums.empty() ? "" : ", ") + std::to_string(++n); }
            Value s; s.type = Value::Type::Object; s.fields = {{kPlanStep, fake("찾을 말: 앞에서 찾은 말")}, {kFindStep, fake(facts, urls)}, {kCheckStep, fake("없음")}, {kAnswerStep, fake("결론: " + d->str("conclusion") + "\n사실: " + nums)}};
            w.fields = {{"input", text(d->str("question"))}, {"steps", s}};
            const bool was = app->ctx.deep.on; app->ctx.deep.on = true; one(w, "앞", nullptr); app->ctx.deep.on = was; return;
        }
        if (!v.str("quick").empty()) { Value w, s; w.type = s.type = Value::Type::Object; s.fields = {{kQuickFind, fake(v.str("result"), strings(v, "sources"))}, {kQuickAnswer, fake(v.str("answer"))}}; w.fields = {{"input", text("/search " + v.str("quick"))}, {"steps", s}}; one(w, "앞", nullptr); return; }
        if (!v.str("screen").empty()) { web.begin("앞", ++no, {{kScreenStep, fake(v.str("answer"))}}); app->conn->replyScreen(v.str("user"), v.str("screen")); web.end(); rememberUser(app->ctx, v.str("user")); return; }
        if (!v.str("task").empty()) { app->conn->addContext(v.str("task"), v.str("result")); rememberUser(app->ctx, v.str("task")); rememberResult(app->ctx, v.str("result")); return; }
        if (!v.str("user").empty()) { const bool was = app->ctx.deep.on; Value w, s; w.type = s.type = Value::Type::Object; s.fields = {{kChatStep, fake(v.str("answer"))}}; w.fields = {{"input", text(v.str("user"))}, {"steps", s}}; app->ctx.deep.on = false; one(w, "앞", nullptr); app->ctx.deep.on = was; return; }
        one(v, "앞", paper.get("steps"));
    }
};

static bool needsReal(const Value& v) { if (v.type == Value::Type::String) return v.s == "진짜"; for (const Value& x : v.items) if (needsReal(x)) return true; for (const auto& f : v.fields) if (f.first != "input" && f.first != "text" && needsReal(f.second)) return true; return false; }

static int runPaper(const fs::path& file, const fs::path& outRoot, Budget& budget, chatgpt::Auth* realAuth, chatgpt::Web* realWeb) {
    Value paper; if (!json::parse(slurp(file), paper) || paper.type != Value::Type::Object || !arrayOf(paper, "inputs")) { std::printf("시험지가 틀렸어: %s\n", file.filename().u8string().c_str()); return 2; }
    const fs::path out = outRoot / file.stem(); if (fs::exists(out / "record.jsonl")) { std::printf("%s: 이미 잰 것이라 건너뜀\n", file.stem().u8string().c_str()); return 0; }  // 처음 잰 것을 바꾸지 않는다
    const bool real = needsReal(paper); if (real && !realWeb) { std::printf("%s: 진짜 요청이 있는데 --real 이 없어서 하지 않음\n", file.stem().u8string().c_str()); return 2; }
    if (real && !budget.left()) { std::printf("%s: 상한이나 시각에 닿아서 하지 않음\n", file.stem().u8string().c_str()); return 5; }
    std::error_code ec; fs::create_directories(out / "data", ec);
    Log log; log.out.open(out / "record.jsonl", std::ios::binary); FakeLogin login; std::unique_ptr<chatgpt::Auth> fakeAuth;
    if (!real) { chatgpt::writeSaved(out / "data" / "fake.dat", {"urn:uuid:00000000-0000-4000-8000-000000000000", "fake-client", "fake-refresh"}); fakeAuth = std::make_unique<chatgpt::Auth>(login, out / "data" / "fake.dat"); }
    Router web(log, budget, realWeb, file.parent_path()); chatgpt::Auth& auth = real ? *realAuth : *fakeAuth;
    Runner run(web, auth, paper, out / "data");
    if (const Value* b = arrayOf(paper, "before")) for (const Value& v : b->items) run.past(v);
    run.app->ctx.deep.on = paper.str("mode") == "켜짐" && run.provider == "chatgpt";
    log.line("{\"kind\":\"시작\",\"paper\":" + q(file.filename().u8string()) + ",\"at\":" + q(clockText("%Y-%m-%dT%H:%M:%S")) + "," + run.state() + "}");
    for (const Value& v : arrayOf(paper, "inputs")->items) run.one(v, "재기", paper.get("steps"));
    std::printf("%s: 끝, 진짜 요청 모두 %d회%s\n", file.stem().u8string().c_str(), budget.used, budget.halt ? ", 연결이나 한도 문제로 멈춤" : ""); std::fflush(stdout);
    run.app.reset(); fs::remove(out / "data" / "fake.dat", ec); log.out.close();
    if (web.spent) {  // 다 재지 못한 것은 잰 것으로 치지 않는다. 다음에 처음부터 다시 한다
        fs::remove(out / "unfinished.jsonl", ec); fs::rename(out / "record.jsonl", out / "unfinished.jsonl", ec); fs::remove_all(out / "data", ec);
        std::printf("%s: 상한이나 시각에 닿아서 다 재지 못함(unfinished.jsonl)\n", file.stem().u8string().c_str()); return budget.halt ? 4 : 5;
    }
    return budget.halt ? 4 : 0;
}

int main(int argc, char** argv) {
    SetConsoleOutputCP(CP_UTF8); SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX); _set_abort_behavior(0, _WRITE_ABORT_MSG | _CALL_REPORTFAULT);
    fs::path papers, out; Budget budget;
    for (int i = 1; i < argc; ++i) { const std::string a = argv[i]; if (a.rfind("--out=", 0) == 0) out = fs::u8path(a.substr(6)); else if (a.rfind("--real=", 0) == 0) budget.max = std::atoi(a.c_str() + 7); else if (a.rfind("--until=", 0) == 0) budget.until = a.substr(8); else papers = fs::u8path(a); }
    if (papers.empty() || out.empty() || budget.max < 0 || budget.max > 200 || !fs::exists(papers)) { std::puts("쓰는 법: deep_trial 시험지.json(또는 폴더) --out=폴더 [--real=진짜 요청의 상한(1~200)] [--until=HH:MM]"); return 2; }
    std::error_code ec; fs::create_directories(out, ec); budget.file = out / "calls.txt"; budget.used = std::atoi(slurp(budget.file).c_str());
    std::vector<fs::path> list; if (fs::is_directory(papers)) { for (const auto& e : fs::directory_iterator(papers)) if (e.path().extension() == ".json") list.push_back(e.path()); } else list.push_back(papers);
    std::sort(list.begin(), list.end());
    chatgpt::WinHttpWeb web; web.timeoutMs = static_cast<unsigned>(deep::kRequestMs); std::unique_ptr<chatgpt::Auth> auth;
    if (budget.max && !budget.left()) budget.halt = true;  // 시각이나 상한이 지났으면 저장된 연결을 보지 않는다
    else if (budget.max) {
        wchar_t* appdata = nullptr; size_t len = 0; _wdupenv_s(&appdata, &len, L"APPDATA"); auth = std::make_unique<chatgpt::Auth>(web, fs::path(appdata ? appdata : L"") / L"Suzune" / L"chatgpt.dat"); free(appdata);
        if (auth->state() != chatgpt::Auth::State::Stored) { std::puts("ChatGPT 연결이 없어. 시작하지 않았어."); return 3; }
    }
    int bad = 0; for (const fs::path& p : list) { const int r = runPaper(p, out, budget, auth.get(), budget.max ? &web : nullptr); if (r) bad = r; if (r == 4) break; }
    return bad;
}
