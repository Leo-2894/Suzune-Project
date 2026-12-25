#pragma once
// 재는 일(Issue #168 순서 0, 머지하지 않음): 말마다 두 방법을 붙여 부르고, 시간 기록과 B 에게 줄 가린 자료를 파일로 만든다.
// "지금 방법"은 제품의 공급자, onecall::Voice, Dub 를 그대로 지난다. "문장마다"는 같은 요청에서 일본어 지시만 바꾸고 답을 interleave::Reader 로 읽는다.
// 작업·기억·알림 줄은 해석만 한다. 실행하거나 저장하는 코드를 부르지 않는다. 콘솔에는 id 와 수만 낸다.
#include <filesystem>
#include <fstream>
#include <optional>
#include <random>
#include <set>
#include "../../src/chatgpt.hpp"
#include "../../src/dub.hpp"
#include "../../src/memory.hpp"
#include "../../src/nameread.hpp"
#include "../../src/pcstate.hpp"
#include "../../src/proactive.hpp"
#include "../../src/tasks.hpp"
#include "interleave.hpp"

namespace measure {

namespace fs = std::filesystem;
using Clock = std::chrono::steady_clock;
using Speak = std::function<SynthResult(const std::string& japanese, const std::string& emotion)>;

enum class Set { Effort, Pairs, Sentence };  // 묶음 가, 나, 다
struct Caps { int main, spare; };
inline Caps caps(Set s) { return s == Set::Effort ? Caps{3, 0} : Caps{50, 0}; }  // spare: 일본어가 빠졌을 때의 번역. 다시 재기에는 예비가 없어 부르지 않고 적는다

// ---- 말 목록 ----
struct Item { std::string id, text; bool pair = false; std::vector<std::pair<std::string, std::string>> history; std::vector<std::string> memory; };

// 대화 요청에 붙는 형식 지시를 앱의 chatNotes 와 같게 만든다: 기억(번호는 1부터) + 작업 + 알림. 기억을 그대로 담지 못하면 false. now 는 제품과 같은 지역 시각이고, 두 곳의 오늘을 모두 여기서 만든다
inline bool notes(const Item& it, const proactive::Clock& now, std::string& out) {
    MemoryStore store;  // 파일을 쓰지 않는다
    store.today = [day = alarms::todayText(now.now)] { return day.substr(0, 10); };
    for (size_t i = 0; i < it.memory.size(); ++i) {
        store.remember("", true, 0, it.memory[i]);
        const auto have = store.view().items;
        if (have.size() != i + 1 || have.back().id != static_cast<long long>(i + 1) || have.back().text != it.memory[i]) return false;
    }
    out = store.prompt() + "\n\n" + pc::instruction(pc::FakeExecutor()) + "\n\n" + proactive::instruction(alarms::todayText(now.now));
    return true;
}
// 틀리면 까닭을 돌려준다(글은 담지 않는다)
inline std::string parseItems(const std::string& text, std::vector<Item>& out) {
    using T = json::Value::Type;
    out.clear();
    json::Value v; if (!json::parse(text.rfind("\xEF\xBB\xBF", 0) == 0 ? text.substr(3) : text, v) || v.type != T::Array || v.items.empty()) return "JSON 배열이 아니야.";
    std::set<std::string> ids;
    for (const json::Value& o : v.items) {
        Item it; it.id = o.str("id"); it.text = o.str("text");
        const std::string at = std::to_string(out.size() + 1) + "번째 말: ";
        if (it.id.empty() || it.id.size() > 32 || it.id.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789-_") != std::string::npos || !ids.insert(pc::lowerAscii(it.id)).second) return at + "id 가 비었거나 겹치거나 쓸 수 없는 글자가 있어.";
        if (it.text.empty() || it.text.size() > kMaxInputBytes) return at + "text 가 비었거나 너무 길어.";
        const json::Value* pair = o.get("pair"); if (!pair || pair->type != T::Bool) return at + "pair 는 참·거짓이어야 해.";
        it.pair = pair->b;
        if (const json::Value* c = o.get("context"); c && c->type != T::Null) {
            if (c->type != T::Object) return at + "context 가 객체가 아니야.";
            const json::Value* h = c->get("history"); const json::Value* m = c->get("memory");
            if ((h && h->type != T::Array) || (m && m->type != T::Array)) return at + "history 와 memory 는 배열이어야 해.";
            if (h) for (const json::Value& t : h->items) {
                if ((t.str("role") != "user" && t.str("role") != "assistant") || t.str("text").empty()) return at + "history 의 꼴이 달라.";
                it.history.emplace_back(t.str("role"), t.str("text"));
            }
            if (it.history.size() % 2) return at + "history 는 사용자와 답의 짝이어야 해.";  // 공급자는 오래된 것부터 두 개씩 뺀다
            if (m) for (const json::Value& t : m->items) { if (t.type != T::String) return at + "memory 는 글이어야 해."; it.memory.push_back(t.s); }
        }
        std::string prompt; if (!notes(it, proactive::wallClock(), prompt)) return at + "memory 를 제품의 기억에 그대로 담지 못해.";
        out.push_back(std::move(it));
    }
    return {};
}
// 묶음에 맞는 목록인가: 나는 말 20개가 모두 짝, 다는 말 40개에 짝 10개
inline std::string fits(Set set, const std::vector<Item>& items) {
    const auto pairs = std::count_if(items.begin(), items.end(), [](const Item& i) { return i.pair; });
    if (set == Set::Pairs && (items.size() != 20 || pairs != 20)) return "묶음 나는 말 20개이고 pair 가 모두 참이어야 해.";
    if (set == Set::Sentence && (items.size() != 40 || pairs != 10)) return "묶음 다는 말 40개이고 pair 가 참인 것이 10개여야 해.";
    return {};
}

// ---- 실제로 보낸 호출 하나 ----
struct Call {
    std::string kind, request, text, failure; Clock::time_point sent; int status = 0;
    double posted = -1, first = -1, end = -1; std::vector<std::pair<double, std::string>> deltas;  // 모두 sent(요청을 만들기 시작한 때)부터의 ms. posted: 전송을 시작한 때
    ResponseMeta meta; long long thought = -1, cached = -1; std::atomic<bool> completed{false}, dropped{false}; bool failed = false;  // dropped: 앱이 스스로 끊었다(읽을 대사가 없거나 답을 버림). 응답은 도구가 끝까지 받아 적는다
    double since() const { return std::chrono::duration<double, std::milli>(Clock::now() - sent).count(); }
    std::string why() const { return dropped ? "앱이 끊음" : completed ? "완료" : failure.empty() ? "완료 신호 없이 끝남" : failure; }
};

// 공급자와 실제 전송 사이에 끼는 층. 호출을 세고 막고, 온 때를 적는다. 제품의 코드는 고치지 않는다
class Tap : public chatgpt::Web {
public:
    Tap(chatgpt::Web& inner, std::string responses, Caps limit) : inner_(inner), url_(std::move(responses)), caps_(limit) {}

    // 다음 대화 호출의 계획
    std::string effort;                                      // 비면 요청에 아무것도 더하지 않는다
    std::string swapFrom, swapTo;                            // 요청 속의 일본어 지시를 바꾼다("문장마다")
    std::function<void(const std::string& delta)> onText;    // 있으면 답을 제품에 주지 않고 여기로 준다("문장마다")
    std::function<void(bool whole)> onEnd;
    bool translation = false;                                // 번역을 불러도 되는가
    Clock::time_point start;                                 // 요청을 만들기 시작한 때. 모든 때를 여기서부터 잰다
    void plan() {
        if (rest_.joinable()) rest_.join();
        std::lock_guard<std::mutex> lk(m_); blocked = refused = rechecked = false; replying = true; chat = tr = nullptr; onText = nullptr; onEnd = nullptr; swapFrom.clear(); swapTo.clear(); translation = false;
    }
    ~Tap() override { if (rest_.joinable()) rest_.join(); }

    int calls = 0, spare = 0, streak = 0;                    // 보낸 호출, 그 가운데 번역, 이어서 실패한 수
    std::atomic<bool> replying{true};                        // 제품이 답을 받는 중이다. 이때 온 둘째 호출은 번역이 아니라 다시 부르기다
    bool blocked = false, rechecked = false, refused = false;  // blocked: 제품이 답을 다시 받으려 해서 막았다(rechecked: 답 점검 때문에. 아니면 빈 답이나 망가진 답). refused: 번역할 예비가 없었다
    std::shared_ptr<Call> chat, tr;                          // 이번 말의 대화 호출과 번역 호출

    HttpResponse send(const std::string& method, const std::string& url, const std::string& headers, const std::string& body) override {
        if (url != url_) return inner_.send(method, url, headers, body);  // 토큰 갱신은 모델 호출이 아니다
        std::shared_ptr<Call> c;
        {
            std::lock_guard<std::mutex> lk(m_);
            if (alone_) { if (chat || calls - spare >= caps_.main) return no(); chat = c = std::make_shared<Call>(); c->kind = "확인"; }
            else if (replying) { blocked = true; return no(); }  // 빈 답이나 망가진 답을 일본어 없이 다시 받기
            else { if (!translation || tr) return no(); if (spare >= caps_.spare) { refused = true; return no(); } ++spare; tr = c = std::make_shared<Call>(); c->kind = "번역"; }
            ++calls;
        }
        Flow flow; flow.firstMs = flow.idleMs = flow.totalMs = WinHttpTransport::kTimeoutMs;  // 제품의 번역처럼 모두 60초
        return perform(*c, method, headers, alone_ ? lowered(body) : body, flow, nullptr);
    }
    HttpResponse stream(const std::string& method, const std::string&, const std::string& headers, const std::string& body, Flow& flow) override {
        std::shared_ptr<Call> c; std::string out = body;
        {
            std::lock_guard<std::mutex> lk(m_);
            if (chat) { blocked = rechecked = true; return no(); }  // 답 점검의 다시 받기. 부르지 않고 적는다
            if (!swapFrom.empty()) {
                const std::string from = jsonEscape(swapFrom); const size_t at = out.find(from);
                if (at == std::string::npos || out.find(from, at + 1) != std::string::npos) return no();
                out.replace(at, from.size(), jsonEscape(swapTo));
            }
            if (calls - spare >= caps_.main) return no();
            ++calls; chat = c = std::make_shared<Call>(); c->kind = "대화";
        }
        if (onText) { flow.onData = nullptr; perform(*c, method, headers, lowered(out), flow, onText); if (onEnd) onEnd(c->completed); return no(); }
        // 앱이 끊으면 앱에는 바로 끊긴 것으로 돌려주고, 남은 응답은 뒤에서 끝까지 받아 적는다. 버린 답도 거르기 전의 글이 온전히 남는다
        struct Gate { std::mutex m; std::condition_variable cv; std::function<void(int, const std::string&)> to; bool over = false; HttpResponse res; };
        const auto gate = std::make_shared<Gate>(); gate->to = flow.onData;
        rest_ = std::thread([this, gate, c, method, headers, body = lowered(out), first = flow.firstMs, idle = flow.idleMs, total = flow.totalMs] {
            Flow own; own.firstMs = first; own.idleMs = idle; own.totalMs = total;
            own.onData = [gate](int status, const std::string& bytes) { std::lock_guard<std::mutex> lk(gate->m); if (gate->to) gate->to(status, bytes); };
            const HttpResponse r = perform(*c, method, headers, body, own, nullptr);
            { std::lock_guard<std::mutex> lk(gate->m); gate->res = r; gate->over = true; } gate->cv.notify_all();
        });
        std::unique_lock<std::mutex> lk(gate->m);
        while (!gate->over) {
            if (flow.stop && !c->completed) { c->dropped = true; gate->to = nullptr; HttpResponse r; r.err = HttpResponse::Err::Timeout; return r; }
            gate->cv.wait_for(lk, std::chrono::milliseconds(5));
        }
        return gate->res;
    }
    // 인격 없이 짧은 글만 보내는 호출은 send 로 온다
    void alone(bool on) { std::lock_guard<std::mutex> lk(m_); alone_ = on; }
    // 토큰 수가 든 끝까지 다 받기를 기다린다
    void settle() { std::unique_lock<std::mutex> lk(m_); cv_.wait(lk, [&] { return (!chat || chat->end >= 0) && (!tr || tr->end >= 0); }); }

private:
    static HttpResponse no() { HttpResponse r; r.err = HttpResponse::Err::Connect; return r; }
    std::string lowered(const std::string& body) const {
        if (effort.empty()) return body;
        std::string s = body; const std::string key = "\"instructions\":"; s.insert(s.find(key), "\"reasoning\":{\"effort\":\"" + jsonEscape(effort) + "\"},"); return s;
    }
    HttpResponse perform(Call& c, const std::string& method, const std::string& headers, const std::string& body, Flow& flow, const std::function<void(const std::string&)>& text) {
        const auto given = flow.onData; std::string buffer;
        const auto block = [&](const std::string& b) {
            std::string delta; chatgpt::Fail f; ResponseMeta meta = c.meta;
            const bool done = chatgpt::readStream(b, 200, delta, meta, f); delta = chatgpt::printable(delta);
            c.meta = meta;
            if (!delta.empty()) { const double at = c.since(); if (c.first < 0) c.first = at; c.deltas.emplace_back(at, delta); c.text += delta; flow.begun = true; if (text) text(delta); }
            if (done) { c.completed = true; usage(b, c); }
            else if (f.reason != "stream_incomplete" && !f.reason.empty()) { c.failed = true; c.failure = f.reason + (f.code.empty() ? "" : "/" + f.code); }
        };
        flow.onData = [&](int status, const std::string& bytes) {
            if (status == 200 && !c.completed && !c.failed) {
                for (const char ch : bytes) if (ch != '\r') buffer += ch;
                for (size_t at; !c.completed && !c.failed && (at = buffer.find("\n\n")) != std::string::npos;) { const std::string b = buffer.substr(0, at + 2); buffer.erase(0, at + 2); block(b); }
            }
            if (given) given(status, bytes);
        };
        c.request = body; c.sent = start; c.posted = c.since();
        const HttpResponse r = inner_.stream(method, url_, headers, body, flow);
        c.status = r.err == HttpResponse::Err::None ? r.status : 0;
        if (r.err == HttpResponse::Err::None && r.status == 200 && !c.completed && !c.failed && !buffer.empty()) block(buffer);
        if (c.failure.empty() && !c.completed) {
            if (r.err != HttpResponse::Err::None) c.failure = r.err == HttpResponse::Err::Timeout ? "시간 초과" : "연결 실패";
            else if (r.status != 200) { const chatgpt::Fail f = chatgpt::httpFail("http", r); c.failure = "HTTP " + std::to_string(r.status) + (f.code.empty() ? "" : "/" + f.code); }
        }
        flow.onData = given;
        { std::lock_guard<std::mutex> lk(m_); c.end = c.since(); streak = c.completed || c.dropped ? 0 : streak + 1; }
        cv_.notify_all();
        return r;
    }
    static void usage(const std::string& b, Call& c) {
        json::Value v; const size_t at = b.find("data:"); if (at == std::string::npos || !json::parse(b.substr(at + 5), v)) return;
        const json::Value* r = v.get("response"); const json::Value* u = r ? r->get("usage") : nullptr; if (!u) return;
        const auto num = [&](const char* group, const char* name, long long& to) { if (const json::Value* g = u->get(group)) if (const json::Value* n = g->get(name); n && n->type == json::Value::Type::Number) to = static_cast<long long>(n->n); };
        num("output_tokens_details", "reasoning_tokens", c.thought); num("input_tokens_details", "cached_tokens", c.cached);
    }
    chatgpt::Web& inner_; const std::string url_; const Caps caps_; bool alone_ = false; std::mutex m_; std::condition_variable cv_; std::thread rest_;
};

// ---- 한 방법의 결과 ----
struct Piece { std::string text, emotion; int block = 0; double came = -1, made = -1, seconds = 0; bool ok = false; };  // block: 몇째 한국어 묶음의 것인가(따로 번역한 것은 -1), came: 그 조각의 마지막 글자가 온 때, made: 음성이 만들어진 때, seconds: 소리의 길이
struct Shown { double at; std::string text; size_t block = 0; };
struct Quiet { double seconds; int turn; };             // 빈 시간 한 곳. turn: 한국어 묶음이 바뀌는 자리면 1, 아니면 0, 따로 번역한 글 안이라 모르면 -1
struct Lot { double began = -1, ended = -1; };          // 일본어 묶음의 첫 글과 마지막 글이 온 때
struct Side {
    std::string id, method; bool ran = false, ok = false, mute = false; int order = 0, calls = 0;  // mute: 번역이 필요했지만 부르지 않았다
    double done = -1, all = -1;  // done: 한국어 답이 다 보이는 때, all: 전부 끝난 때(음성까지)
    std::vector<Shown> sentences; std::vector<Piece> pieces; std::vector<interleave::Block> blocks; std::vector<Lot> lots; std::string synth, when;  // when: 부른 날짜와 시각(알림의 때를 풀 때 쓴다)
    std::shared_ptr<Side> bare;  // 답 점검에 걸린 답의 거르기 전 글, 줄, 일본어. 견주는 자료에만 쓴다
    std::string text, scene, emotion, mem, task, taskWords, guard; long long memNo = 0; std::vector<std::string> remind, odd; std::vector<interleave::Reader::Kana> kana;  // kana: 앱이 가타카나로 바꿔 읽은 한글
    std::shared_ptr<Call> chat, tr;
    bool need() const { return tr || mute; }  // 번역이 필요했다. 부르지 않으면 mute 다
    double sound() const { for (const Piece& p : pieces) if (p.ok) return p.made; return -1; }
    // 조각마다 앞 소리가 끝난 뒤 다음 소리가 시작될 때까지(초). 다음은 앞 소리가 끝난 때와 만들어진 때 가운데 늦은 때에 시작한다
    std::vector<Quiet> silences() const {
        std::vector<Quiet> v; double end = -1; int block = 0;
        for (const Piece& p : pieces) if (p.ok) { const double start = (std::max)(p.made, end); if (end >= 0) v.push_back({(start - end) / 1000, p.block != block ? 1 : p.block < 0 ? -1 : 0}); end = start + p.seconds * 1000; block = p.block; }
        return v;
    }
};

inline double wavSeconds(const std::string& w) {
    const auto u32 = [&](size_t i) { return i + 4 <= w.size() ? static_cast<unsigned char>(w[i]) | static_cast<unsigned char>(w[i + 1]) << 8 | static_cast<unsigned char>(w[i + 2]) << 16 | static_cast<unsigned>(static_cast<unsigned char>(w[i + 3])) << 24 : 0u; };
    unsigned rate = 0;
    for (size_t at = 12; at + 8 <= w.size();) { const unsigned n = u32(at + 4); if (w.compare(at, 4, "fmt ") == 0) rate = u32(at + 16); if (w.compare(at, 4, "data") == 0) return rate ? static_cast<double>((std::min)(static_cast<size_t>(n), w.size() - at - 8)) / rate : 0; at += 8 + static_cast<size_t>(n) + n % 2; }
    return 0;
}
inline std::string trimmed(std::string s) {  // 앞뒤의 빈칸(전각 포함)과 줄바꿈
    for (bool more = true; more;) { more = false; for (const char* w : {" ", "\t", "\r", "\n", "　"}) { const size_t n = std::strlen(w); if (!s.empty() && s.compare(0, n, w) == 0) { s.erase(0, n); more = true; } if (s.size() >= n && s.compare(s.size() - n, n, w) == 0) { s.erase(s.size() - n); more = true; } } }
    return s;
}
inline std::string hex(const std::string& bytes) { std::string s; char b[3]; for (const unsigned char c : bytes) { std::snprintf(b, sizeof b, "%02x", c); s += b; } return s; }
inline std::string shaOf(const std::string& data) { return hex(chatgpt::sha256(data)); }

// 두 방법에 똑같이 싣는 PC 상태. 지어낸 보기 값이고 이 PC 에서 재지 않는다. 잰 시각만 부르는 때와 맞춘다
inline std::string samplePc(const proactive::Clock& now) {
    char at[16]; std::snprintf(at, sizeof at, "%02d:%02d:%02d", now.secOfDay / 3600, now.secOfDay / 60 % 60, now.secOfDay % 60);
    pcstate::State s; s.pc.ready = true; s.pc.cpu = 14; s.pc.ramPercent = 48; s.pc.ramUsedGb = 15.4; s.pc.ramTotalGb = 32.0;
    s.pc.gpu = overlay::PcSnapshot::Gpu::Ok; s.pc.gpuTemp = 46; s.pc.at = at; s.disks = {{"C:", 210.5}}; s.battery.state = pcstate::Battery::State::None; s.when = pcstate::Clock::now();
    return pcstate::note(s, s.when);
}

struct Setup { chatgpt::Auth& auth; Tap& tap; std::string model; PersonaState persona; nameread::Name reading; std::string personaSha; Speak voice; fs::path out; std::vector<std::string> efforts; std::function<proactive::Clock()> clock = proactive::wallClock; };
constexpr const char* kShort = "한국어로 짧게 답해.";  // "짧은 글만"의 지시. 인격, 도구 설명, 기억이 없다

class Runner {
public:
    explicit Runner(const Setup& s) : s_(s) {}
    std::string note() const { return nameread::translateNote(s_.reading); }

    // 지금 방법: 제품의 한 번에 받기 그대로. translate 가 거짓이면 일본어가 빠져도 번역을 부르지 않는다
    Side today(const Item& it, const std::string& effort, bool translate) {
        Side d; const auto model = prepare(it, effort, d, translate);
        dubtext::Splitter split; dubtext::Unmark clean; dubtext::Addresses address; dubtext::Pieces cutter; std::vector<Piece> came;  // 조각이 온 때만 따로 센다. 제품과 같은 규칙이다
        s_.tap.start = Clock::now(); ChatResult r = model->reply(it.text); const auto shownAt = Clock::now();
        Tap& tap = s_.tap; tap.replying = false; if (!tap.chat) return d;
        d.chat = tap.chat;
        if (tap.blocked) {  // 제품이 버리고 다시 받는 답. 다시 부르지 않는다. 화면에 나가지 않았으므로 첫 답의 글은 bare 에만 남긴다
            tap.settle(); split.feed(d.chat->text); split.finish();
            ChatResult f{true, dubtext::withoutTags(split.korean, asked(it))}; splitMemory(f);
            d.guard = tap.rechecked ? "답 점검(막았음)" : f.text.empty() && f.taskName.empty() ? "빈 답(막았음)" : "망가진 답(막았음)"; if (!s_.persona.narration.empty()) splitScene(f);
            d.bare = std::make_shared<Side>(); take(*d.bare, f); split = {}; r = {false, ""};
        }
        if (r.ok && r.scened) splitScene(r);
        d.ok = r.ok; take(d, r); if (r.ok) { d.done = std::chrono::duration<double, std::milli>(shownAt - d.chat->sent).count(); d.sentences.push_back({d.done, d.text}); }
        Dub dub; dub.synth = std::make_shared<Voice>([&](const std::string& ja, const std::string& emotion) { return say(d, {ja, emotion, 0}); });
        unsigned id = 0; std::string why;
        if (r.ok && !r.text.empty()) dub.offer(dub.cancel(), r.text, id, why, r.voice);
        if (id && dub.translate(id, *model, {}).ok) for (size_t i = 0; i < 1000 && !dub.audio(id, i).cancelled; ++i) {}
        tap.settle(); d.tr = tap.tr; d.mute = tap.refused; d.all = d.chat->since();
        const auto feed = [&](const std::string& ja, bool last, double at) { for (auto& p : cutter.feed(address.feed(clean.feed(ja)) + (last ? address.feed(clean.finish()) + address.finish() : std::string()), last)) came.push_back({p.text, p.emotion, 0, at}); };
        for (const auto& x : d.chat->deltas) { const bool had = split.marked; const size_t n = split.japanese.size(); split.feed(x.second); if (split.marked) { if (d.lots.empty()) d.lots.push_back({x.first, x.first}); d.lots[0].ended = x.first; } if (split.marked) feed(split.japanese.substr(had ? n : 0), false, x.first); }
        if (split.marked && d.chat->completed) feed("", true, d.chat->end);
        if (!d.tr) for (size_t i = 0; i < d.pieces.size() && i < came.size() && came[i].text == d.pieces[i].text; ++i) d.pieces[i].came = came[i].came;
        if (d.bare && speakable(d.bare->text)) d.bare->pieces = came;  // 대사가 없으면 읽을 것도 없다
        d.blocks.push_back({d.text, trimmed(split.japanese), d.tr ? 0 : d.pieces.size(), d.need()});
        request(d); return d;
    }

    // 문장마다
    Side sentence(const Item& it, const std::string& effort) {
        Side d; const auto model = prepare(it, effort, d, true); Tap& tap = s_.tap;
        tap.swapFrom = onecall::instruction(s_.persona, note()); tap.swapTo = interleave::instruction(s_.persona, note());
        std::vector<std::string> recent{it.text}; for (const auto& h : it.history) if (h.first == "user") recent.push_back(h.second);
        interleave::Rules rules; rules.check = checkContext(detectPersonaStrip(it.text), s_.persona.nonhuman, recent); rules.said = askedNow(recent);
        rules.scened = !s_.persona.narration.empty(); rules.hold = rules.check.crisis || rules.check.probedIdentity || rules.check.probedSettings;
        interleave::Reader reader(rules); std::mutex m; std::condition_variable cv; std::deque<Piece> queue; bool over = false;
        reader.onShow = [&](const std::string& t, size_t block) { d.done = tap.chat->since(); d.sentences.push_back({d.done, t, block}); };
        reader.onSpeak = [&](const dubtext::Part& p, size_t block) { { std::lock_guard<std::mutex> lk(m); queue.push_back({p.text, p.emotion, static_cast<int>(block), tap.chat->since()}); } cv.notify_all(); };
        std::vector<size_t> sizes;  // 묶음마다 지금까지 온 일본어의 길이. 늘어난 때를 적는다
        tap.onText = [&](const std::string& t) {
            reader.feed(t); d.lots.resize(reader.blocks.size()); sizes.resize(reader.blocks.size());
            for (size_t i = 0; i < sizes.size(); ++i) if (reader.blocks[i].japanese.size() > sizes[i]) { sizes[i] = reader.blocks[i].japanese.size(); d.lots[i].ended = tap.chat->since(); if (d.lots[i].began < 0) d.lots[i].began = d.lots[i].ended; }
        };
        tap.onEnd = [&](bool whole) { reader.finish(whole); };
        tap.start = Clock::now(); std::thread ask([&] { try { model->reply(it.text); } catch (const std::exception&) {} { std::lock_guard<std::mutex> lk(m); over = true; } cv.notify_all(); });
        for (;;) {
            Piece p; { std::unique_lock<std::mutex> lk(m); cv.wait(lk, [&] { return over || !queue.empty(); }); if (queue.empty()) break; p = std::move(queue.front()); queue.pop_front(); }
            say(d, std::move(p));
        }
        ask.join(); tap.replying = false; if (!tap.chat) return d;
        d.chat = tap.chat; d.ok = d.chat->completed || !reader.shown.empty();
        if (const std::string rest = reader.rest(); !rest.empty()) {  // 일본어가 빠졌다: 읽지 않은 문장부터 한 번 번역한다. 검사는 제품(Dub)과 같다
            ChatResult t{false, ""}; try { t = model->translate(rest); } catch (const std::exception&) {}
            if (t.ok && t.meta.doneReason != "length" && !dubtext::hasHangul(t.text)) for (const auto& p : dubtext::tagged(dubtext::withoutAddresses(t.text))) say(d, {p.text, p.emotion, -1, tap.tr->end});
            d.tr = tap.tr; d.mute = tap.refused;
        }
        ChatResult r = reader.lines; r.text = reader.shown; r.scene = reader.scene; r.emotion = reader.emotion; take(d, r);
        d.blocks = reader.blocks; d.odd = reader.odd; d.kana = reader.kana; d.lots.resize(d.blocks.size());
        if (reader.tripped) {
            d.guard = reader.tripped; interleave::Rules open = rules; open.unchecked = true; open.hold = false; interleave::Reader again(open); d.bare = std::make_shared<Side>();
            again.onSpeak = [&](const dubtext::Part& p, size_t block) { d.bare->pieces.push_back({p.text, p.emotion, static_cast<int>(block)}); };
            again.feed(d.chat->text); again.finish(d.chat->completed);
            ChatResult f = again.lines; f.text = again.shown; f.scene = again.scene; f.emotion = again.emotion; take(*d.bare, f);
        }
        if (reader.lines.ok && squeezed(reader.lines.text) != squeezed(reader.shown)) d.odd.push_back("제품이 한 번에 나눈 대사와 다름");
        d.all = d.chat->since(); request(d); return d;
    }

    // 인격, 도구 설명, 기억 없이 아주 짧은 지시와 새 말만. effort 가 있으면 그 값을 받아 주는지도 본다
    Side alone(const std::string& id, const std::string& text, const std::string& effort) {
        Item it; it.id = id; it.text = text; Side d; const auto model = prepare(it, effort, d, false);
        s_.tap.alone(true); s_.tap.start = Clock::now(); ChatResult r{false, ""}; try { r = model->complete(kShort, text); } catch (const std::exception&) {} s_.tap.alone(false);
        d.chat = s_.tap.chat; if (!d.chat) return d;
        d.ok = r.ok; d.text = r.ok ? r.text : ""; d.done = d.all = d.chat->end; request(d); return d;
    }
    static std::string squeezed(const std::string& s) { std::string o; for (const char c : s) if (!std::strchr(" \t\r\n", c)) o += c; return o; }

private:
    struct Voice : Synth {
        Speak go; explicit Voice(Speak f) : go(std::move(f)) {}
        std::string unavailable() override { return {}; }
        SynthResult synthesize(const std::string& ja, const std::function<bool()>&) override { return go(ja, "normal"); }
        SynthResult speakAs(const std::string& ja, const std::string& emotion, const std::function<bool()>&) override { return go(ja, emotion); }
    };
    std::string asked(const Item& it) const { std::vector<std::string> recent{it.text}; for (const auto& h : it.history) if (h.first == "user") recent.push_back(h.second); return askedNow(recent); }
    std::unique_ptr<chatgpt::Provider> prepare(const Item& it, const std::string& effort, Side& d, bool translate) {
        d.ran = true; d.id = it.id; s_.tap.plan(); s_.tap.effort = effort; s_.tap.translation = translate;
        auto model = std::make_unique<chatgpt::Provider>(s_.auth, s_.tap, s_.persona, [name = s_.model] { return name; });
        if (sys_.first != it.id) { sys_.first = it.id; now_ = s_.clock(); notes(it, now_, sys_.second); }  // 오늘 날짜와 시각이 든다. 같은 말의 두 요청에 같은 글을 싣는다
        const std::string sys = sys_.second; char at[40]; const std::time_t t = std::time(nullptr); std::tm lt{}; localtime_s(&lt, &t); std::strftime(at, sizeof at, "%Y-%m-%d %H:%M:%S %z", &lt); d.when = at;
        model->memoryPrompt = [sys] { return sys; }; model->cannotNote = kCannotInstruction; model->pcState = [now = now_] { return samplePc(now); }; model->nameNote = [n = note()] { return n; }; model->dubbing = [] { return true; };
        model->setHistory(it.history); return model;
    }
    static void take(Side& d, const ChatResult& r) { d.text = r.text; d.scene = r.scene; d.emotion = r.emotion; d.mem = r.mem; d.memNo = r.memNo; d.task = r.taskName; d.taskWords = r.taskWords; d.remind = r.remind; }
    SynthResult say(Side& d, Piece p) {
        SynthResult w; try { w = s_.voice(p.text, p.emotion); } catch (const std::exception&) { w.err = SynthResult::Err::Failed; w.detail = "합성 중 오류"; }
        p.made = s_.tap.chat->since(); p.ok = w.err == SynthResult::Err::None;
        if (p.ok) { p.seconds = wavSeconds(w.wav); std::ofstream(s_.out / "wav" / fs::u8path(d.id + "-" + d.method + std::to_string(++wavs_) + ".wav"), std::ios::binary | std::ios::trunc) << w.wav; }
        else if (d.synth.empty()) d.synth = w.detail.empty() ? "합성 실패" : w.detail;
        d.pieces.push_back(std::move(p)); return w;
    }
    void request(const Side& d) const {  // 주소와 인증 머리글은 담지 않는다
        std::ofstream f(s_.out / "requests.txt", std::ios::binary | std::ios::app);
        for (const auto& c : {d.chat, d.tr}) if (c) f << "== " << d.id << " " << c->kind << " ==\n" << c->request << "\n";
    }
    const Setup& s_; int wavs_ = 0; std::pair<std::string, std::string> sys_; proactive::Clock now_;
};

// ---- 파일 ----
inline std::string q(const std::string& s) { return "\"" + jsonEscape(s) + "\""; }
inline std::string num(double v) { if (v < 0) return "null"; char b[32]; std::snprintf(b, sizeof b, "%.1f", v); return b; }
template <class V, class F> std::string list(const V& v, F f) { std::string s; for (const auto& x : v) s += (s.empty() ? "" : ",") + f(x); return "[" + s + "]"; }

inline std::string linesOf(const Side& d) {
    return "\"지문\":{\"감정\":" + q(d.emotion) + ",\"글\":" + q(d.scene) + "},\"작업\":{\"동작\":" + q(d.task) + ",\"대상\":" + q(d.taskWords) + "},\"기억\":{\"번호\":" + std::to_string(d.memNo) + ",\"글\":" + q(d.mem) + "},\"알림\":" + list(d.remind, q);
}
inline std::string spoken(const Side& d) { std::string s; for (const Piece& p : d.pieces) s += trimmed(p.text); return s; }  // 음성으로 보낸 일본어를 이은 것. 조각과 덩어리의 경계가 남지 않는다
// 남은 `[ja]`, `[ko]`, 감정 표시를 [표시]로 바꾼다. 어느 표시가 남았는지로 방법이 드러나지 않게
inline std::string veiled(const std::string& s) {
    std::string out;
    for (size_t i = 0; i < s.size();) {
        size_t open = 0; for (const char* w : {"[", "［", "【"}) if (s.compare(i, std::strlen(w), w) == 0) open = std::strlen(w);
        size_t end = std::string::npos, close = 0; if (open) for (const char* w : {"]", "］", "】"}) if (const size_t e = s.find(w, i + open); e < end) { end = e; close = std::strlen(w); }
        bool mark = false; if (end != std::string::npos && end - i < 24) { const std::string word = dubtext::lower(trimmed(s.substr(i + open, end - i - open))); for (const char* w : {"ja", "jp", "jpn", "japanese", "일본어", "日本語", "ko", "kr", "kor", "korean", "한국어", "韓国語", "normal", "angry", "happy", "sad", "shy", "soft"}) mark = mark || word == w; }
        if (mark) { out += "[표시]"; i = end + close; } else out += s[i++];
    }
    return out;
}
// 견주는 자료의 대사: 코드와 표만 줄을 지키고, 그 밖의 줄바꿈과 겹친 빈칸은 빈칸 하나로 만든다. 줄바꿈으로 방법이 드러나지 않게 두 방법에 똑같이 한다
inline std::string evened(const std::string& text) {
    std::string out; bool fenced = false, keep = false;
    for (size_t at = 0; at < text.size();) {
        const size_t nl = text.find('\n', at), next = nl == std::string::npos ? text.size() : nl + 1; const std::string raw = text.substr(at, (nl == std::string::npos ? text.size() : nl) - at), line = trimmed(raw); at = next;
        const bool fence = line.compare(0, 3, "```") == 0, code = fenced || fence, own = code || line[0] == '|';
        if (fence) fenced = !fenced;
        if (!code && line.empty()) continue;
        std::string body; if (code) body = raw; else for (const char c : line) if (c != ' ' || body.empty() || body.back() != ' ') body += c;
        out += (out.empty() ? "" : own || keep ? "\n" : " ") + body; keep = own;
    }
    return veiled(out);
}
// B 가 보는 한 쪽. 두 방법이 같은 꼴이다. 시간, 호출 수, 방법, 생각하는 정도, 점검에 걸렸는지, 번역을 불렀는지는 없다. 걸린 답은 거르기 전의 글이다
inline std::string shown(const Side& side) {
    const Side& d = side.bare ? *side.bare : side; Side v; v.emotion = d.emotion; v.scene = evened(d.scene); v.task = d.task; v.taskWords = evened(d.taskWords); v.mem = evened(d.mem); v.memNo = d.memNo; for (const auto& r : d.remind) v.remind.push_back(evened(r));
    return "{\"대사\":" + q(evened(d.text)) + "," + linesOf(v) + ",\"일본어\":" + q(evened(spoken(d))) + "}";
}
inline std::string partsOf(const Side& d, int block) { std::vector<Piece> v; for (const Piece& p : d.pieces) if (p.block == block) v.push_back(p); return list(v, [](const Piece& p) { return "{\"글\":" + q(p.text) + ",\"감정\":" + q(p.emotion) + "}"; }); }
// 번역이 필요했는지: 답 하나와 그 묶음마다. "지금 방법"은 묶음이 하나다
inline std::string needOf(const Side& d) { return std::string("{\"답\":") + (d.need() ? "true" : "false") + ",\"묶음\":" + list(d.blocks, [](const interleave::Block& b) { return std::string(b.left ? "true" : "false"); }) + "}"; }
// B 가 10쌍의 표를 고정한 뒤에 보는 한 답. 걸린 시간과 이 프로그램이 센 것은 없다
inline std::string answer(const Side& d) {
    std::string blocks; for (size_t i = 0; i < d.blocks.size(); ++i) blocks += (i ? "," : "") + ("{\"한국어\":" + q(d.blocks[i].korean)) + ",\"모델이 보낸 일본어\":" + q(d.blocks[i].japanese) + ",\"음성으로 보낸 일본어\":" + partsOf(d, static_cast<int>(i)) + ",\"번역이 필요했음\":" + (d.blocks[i].left ? "true" : "false") + "}";
    return "{\"id\":" + q(d.id) + ",\"부른 날짜와 시각\":" + q(d.when) + ",\"받은 글\":" + q(d.chat ? d.chat->text : "") + ",\"화면에 이어 붙인 글\":" + list(d.sentences, [](const Shown& s) { return q(s.text); }) + "," + linesOf(d) +
           ",\"묶음\":[" + blocks + "],\"번역이 필요했음\":" + (d.need() ? "true" : "false") + ",\"번역\":" + (d.tr ? "\"불렀음\"" : "\"부르지 않음\"") + ",\"번역에서 음성으로 보낸 일본어\":" + partsOf(d, -1) +
           ",\"끝난 까닭\":" + q(d.chat ? d.chat->why() : "요청을 보내지 못함") + ",\"앱이 거른 것\":" + q(d.guard) + "}";
}
// 요청에 실제로 든 값을 다시 읽는다. 없으면 보내지 않은 것(모델의 기본값)이다
inline std::string effortOf(const Side& d) { json::Value v; if (!d.chat || !json::parse(d.chat->request, v)) return ""; const json::Value* r = v.get("reasoning"); return r ? r->str("effort") : ""; }
inline std::string fixed(double v) { char b[32]; std::snprintf(b, sizeof b, "%.2f", v); return b; }
inline std::string gapsOf(const Side& d) { return list(d.silences(), [](const Quiet& g) { return "{\"초\":" + fixed(g.seconds) + ",\"묶음이 바뀌는 자리\":" + (g.turn < 0 ? "null" : g.turn ? "true" : "false") + "}"; }); }
// B 가 모든 표를 고정한 뒤에 보는 시간. 요청을 만들기 시작한 때부터의 ms 이고, 묶음은 0부터 센다(따로 번역한 것은 -1)
inline std::string timesOf(const Side& d) {
    std::string lots; for (size_t i = 0; i < d.lots.size(); ++i) if (d.lots[i].began >= 0) lots += (lots.empty() ? "" : ",") + ("{\"묶음\":" + std::to_string(i)) + ",\"첫 글\":" + num(d.lots[i].began) + ",\"마지막 글\":" + num(d.lots[i].ended) + "}";
    return "{\"id\":" + q(d.id) + ",\"방법\":" + q(d.method) + ",\"부른 차례\":" + std::to_string(d.order) + ",\"보낸 생각하는 정도\":" + (effortOf(d).empty() ? "null" : q(effortOf(d))) + ",\"보낸 때\":" + num(d.chat ? d.chat->posted : -1) + ",\"첫 글자\":" + num(d.chat ? d.chat->first : -1) + ",\"다 받은 때\":" + num(d.chat ? d.chat->end : -1) +
           ",\"한국어를 이어 붙인 때\":" + list(d.sentences, [](const Shown& s) { return "{\"묶음\":" + std::to_string(s.block) + ",\"때\":" + num(s.at) + "}"; }) + ",\"일본어 묶음이 온 때\":[" + lots + "],\"음성 조각\":" +
           list(d.pieces, [](const Piece& p) { return "{\"묶음\":" + std::to_string(p.block) + ",\"다 만들어진 때\":" + (p.ok ? num(p.made) : std::string("null")) + ",\"길이(초)\":" + fixed(p.seconds) + "}"; }) +
           ",\"첫 소리\":" + num(d.sound()) + ",\"빈 시간\":" + gapsOf(d) + ",\"생각 토큰\":" + std::to_string(d.chat ? d.chat->thought : -1) + ",\"번역을 보낸 때\":" + num(d.tr ? d.tr->posted : -1) + ",\"번역이 온 때\":" + num(d.tr ? d.tr->end : -1) + ",\"끝난 까닭\":" + q(d.chat ? d.chat->why() : "요청을 보내지 못함") + "}";
}
inline std::string callOf(const std::shared_ptr<Call>& c) {
    if (!c) return "null";
    return "{\"종류\":" + q(c->kind) + ",\"HTTP\":" + std::to_string(c->status) + ",\"끝난 까닭\":" + q(c->why()) + ",\"보낸 때\":" + num(c->posted) + ",\"첫 글자\":" + num(c->first) + ",\"다 받음\":" + num(c->end) + ",\"보낸 토큰\":" + std::to_string(c->meta.promptEvalCount) + ",\"그중 저장된 토큰\":" + std::to_string(c->cached) +
           ",\"받은 토큰\":" + std::to_string(c->meta.evalCount) + ",\"그중 생각 토큰\":" + std::to_string(c->thought) + "}";
}
inline std::string record(const Side& d) {
    return "{\"id\":" + q(d.id) + ",\"방법\":" + q(d.method) + ",\"차례\":" + std::to_string(d.order) + ",\"호출\":" + std::to_string(d.calls) + ",\"성공\":" + (d.ok ? "true" : "false") + ",\"대화\":" + callOf(d.chat) + ",\"번역\":" + callOf(d.tr) +
           ",\"소리 없음\":" + (d.mute ? "true" : "false") + ",\"번역이 필요했음\":" + needOf(d) + ",\"첫 소리\":" + num(d.sound()) + ",\"한국어가 다 보임\":" + num(d.done) + ",\"전부 끝\":" + num(d.all) + ",\"빈 시간(초)\":" + gapsOf(d) +
           ",\"문장\":" + list(d.sentences, [](const Shown& s) { return "{\"화면에 잇는 때\":" + num(s.at) + ",\"글\":" + q(s.text) + "}"; }) +
           ",\"음성\":" + list(d.pieces, [](const Piece& p) { return "{\"묶음\":" + std::to_string(p.block) + ",\"글\":" + q(p.text) + ",\"감정\":" + q(p.emotion) + ",\"온 때\":" + num(p.came) + ",\"만들어진 때\":" + num(p.made) + ",\"길이(초)\":" + fixed(p.seconds) + ",\"성공\":" + (p.ok ? "true" : "false") + "}"; }) +
           ",\"답 점검\":" + q(d.guard) + ",\"꼴이 다른 것\":" + list(d.odd, q) + ",\"가타카나로 바꿔 읽은 한글\":" + list(d.kana, [](const interleave::Reader::Kana& k) { return "{\"묶음\":" + std::to_string(k.block) + ",\"한글\":" + q(k.korean) + ",\"읽기\":" + q(k.read) + "}"; }) + ",\"합성 실패\":" + q(d.synth) + ",\"대사\":" + q(d.text) + "," + linesOf(d) + ",\"받은 글\":" + q(d.chat ? d.chat->text : "") + "}";
}
inline std::string arrivals(const Side& d) {
    const auto of = [](const std::shared_ptr<Call>& c) { return c ? list(c->deltas, [](const std::pair<double, std::string>& x) { return "[" + num(x.first) + "," + q(x.second) + "]"; }) : std::string("[]"); };
    return "{\"id\":" + q(d.id) + ",\"방법\":" + q(d.method) + ",\"글\":" + of(d.chat) + ",\"번역\":" + of(d.tr) + "}";
}
inline double median(std::vector<double> v) { if (v.empty()) return -1; std::sort(v.begin(), v.end()); const size_t n = v.size(); return n % 2 ? v[n / 2] : (v[n / 2 - 1] + v[n / 2]) / 2; }
inline std::string stats(const char* name, const std::vector<double>& v, const char* unit = "ms") {
    char b[256]; if (v.empty()) return std::string(name) + ": 없음\n";
    const bool ms = std::string(unit) == "ms"; std::snprintf(b, sizeof b, ms ? "%s: %zu개, 가운데값 %.0f%s, 가장 긴 값 %.0f%s\n" : "%s: %zu개, 가운데값 %.2f%s, 가장 긴 값 %.2f%s\n", name, v.size(), median(v), unit, *std::max_element(v.begin(), v.end()), unit); return b;
}

// 가린 쌍의 자리. 무작위이고, 두 방법이 "가"에 같은 수만큼 놓인다
inline std::vector<char> seats(size_t pairs) {
    std::vector<char> v(pairs); for (size_t i = 0; i < pairs; ++i) v[i] = i % 2 == 0;
    std::random_device dice; std::shuffle(v.begin(), v.end(), dice); return v;
}

// 끝까지 한 번 돈다. 0 다 돎, 3 이어서 세 번 실패했거나 호출 수가 모자라 멈춤, 4 파일을 쓰지 못함. onlyShort: 묶음 나에서 "짧은 글만" 10회만
inline int run(Set set, const std::vector<Item>& items, const Setup& s, bool onlyShort, std::string& report) {
    std::error_code ec; fs::create_directories(s.out / "wav", ec); for (const char* d : {"first", "second", "later"}) fs::create_directories(s.out / d, ec);  // B 에게 주는 차례
    Runner runner(s); std::vector<Side> all; all.reserve(items.size() * 3 + 3); bool stopped = false; Tap& tap = s.tap;
    const std::string low = s.efforts.empty() ? "" : s.efforts[0];
    const auto step = [&](const char* method, const std::function<Side()>& go) -> Side* {
        if (stopped) return nullptr;
        const int had = tap.calls; Side d = go(); d.method = method; d.calls = tap.calls - had; d.order = static_cast<int>(all.size()) + 1;
        if (!d.chat || tap.streak >= 3) stopped = true;
        std::printf("%s %s: 호출 %d회째%s\n", d.id.c_str(), method, tap.calls, d.chat && d.chat->completed && !d.chat->dropped ? "" : (" (" + (d.chat ? d.chat->why() : std::string("보내지 못함")) + ")").c_str()); std::fflush(stdout);
        all.push_back(std::move(d)); return &all.back();
    };
    std::string accepted;
    if (set == Set::Effort) {  // 낮은 값부터. 받아 주면 남은 호출로 같은 값을 되풀이해 늘 받는지 본다
        size_t v = 0;
        for (int i = 0; i < caps(set).main && v < s.efforts.size(); ++i) {
            const std::string value = s.efforts[v]; const Side* d = step(value.c_str(), [&] { return runner.alone("e" + std::to_string(i + 1), "안녕.", value); });
            if (!d) break;
            if (d->chat && d->chat->completed) accepted = value; else if (d->chat && d->chat->status == 400) { if (accepted == value) accepted.clear(); ++v; }
        }
    } else {
        int pairs = 0;
        for (size_t i = 0; i < items.size() && !stopped; ++i) {
            const Item& it = items[i];
            if (set == Set::Pairs) {
                if (!onlyShort) for (const bool plain : {i % 2 == 0, i % 2 != 0}) step(plain ? "기본값" : "낮은 값", [&] { return runner.today(it, plain ? "" : low, false); });
                if (i < 10) step("짧은 글만", [&] { return runner.alone(it.id, it.text, ""); });
                continue;
            }
            if (!it.pair) { step("문장마다", [&] { return runner.sentence(it, low); }); continue; }
            const bool first = pairs++ % 2 == 0;  // 같은 말의 두 방법은 붙여 부르고 앞뒤를 번갈아 바꾼다
            for (const bool fresh : {first, !first}) step(fresh ? "문장마다" : "지금 방법", [&] { return fresh ? runner.sentence(it, low) : runner.today(it, low, true); });
        }
    }

    const auto of = [&](const std::string& id, const char* method) -> const Side* { for (const Side& d : all) if (d.id == id && d.method == method) return &d; return nullptr; };
    const char *a = set == Set::Pairs ? "기본값" : "지금 방법", *b = set == Set::Pairs ? "낮은 값" : "문장마다";
    std::string pairsOut, key, answers;
    const auto add = [](std::string& to, const std::string& one) { to += (to.empty() ? "" : ",\n") + one; };
    const std::vector<char> seat = seats(static_cast<size_t>(std::count_if(items.begin(), items.end(), [&](const Item& it) { return of(it.id, a) && of(it.id, b); }))); size_t pair = 0;
    if (set != Set::Effort) for (const Item& it : items) {
        const Side *x = of(it.id, a), *y = of(it.id, b);
        if (x && y) { const bool swap = seat[pair++] != 0; add(pairsOut, "{\"id\":" + q(it.id) + ",\"가\":" + shown(swap ? *y : *x) + ",\"나\":" + shown(swap ? *x : *y) + "}"); add(key, "{\"id\":" + q(it.id) + ",\"가\":" + q(swap ? b : a) + ",\"나\":" + q(swap ? a : b) + ",\"번역이 필요했음\":{\"가\":" + needOf(swap ? *y : *x) + ",\"나\":" + needOf(swap ? *x : *y) + "}}"); }
        if (set == Set::Sentence && y) add(answers, answer(*y));
    }
    std::string shas; bool wrote = true;
    const auto put = [&](const fs::path& at, const std::string& text) { std::ofstream f(s.out / at, std::ios::binary | std::ios::trunc); f << text; f.close(); wrote = wrote && f.good(); shas += at.filename().u8string() + " sha256 " + shaOf(text) + "\n"; };
    std::string records, times, clocks; for (const Side& d : all) { add(records, record(d)); add(times, arrivals(d)); add(clocks, timesOf(d)); }
    if (set != Set::Effort) { const std::string name = set == Set::Pairs ? "effort" : "sentence"; put(fs::path("first") / ("pairs-" + name + ".json"), "[\n" + pairsOut + "\n]\n"); put(fs::path("later") / ("key-" + name + ".json"), "[\n" + key + "\n]\n"); put(fs::path("later") / ("times-" + name + ".json"), "[\n" + clocks + "\n]\n"); }
    if (set == Set::Sentence) put(fs::path("second") / "answers-sentence.json", "[\n" + answers + "\n]\n");
    put("records.json", "{\"캐릭터 파일 sha256\":" + q(s.personaSha) + ",\"모델\":" + q(s.model) + ",\"생각하는 정도\":" + q(low) + ",\"말\":[\n" + records + "\n]}\n"); put("arrivals.json", "[\n" + times + "\n]\n");

    // 공개해도 되는 표: id, 방법, 시간. 일본어의 꼴, 빠진 줄, 샌 표시는 여기 적지 않는다(records.json 에 있다)
    char line[512]; report = "id\t방법\t첫 글자\t첫 소리\t한국어가 다 보임\t전부 끝\t대사 글자 수\t생각 토큰\t끝난 까닭\n";
    for (const Side& d : all) { std::snprintf(line, sizeof line, "%s\t%s\t%.0f\t%.0f\t%.0f\t%.0f\t%zu\t%lld\t", d.id.c_str(), d.method.c_str(), d.chat ? d.chat->first : -1, d.sound(), d.done, d.all, dubtext::letters(d.text), d.chat ? d.chat->thought : -1); report += line + (d.chat ? d.chat->why() : std::string("보내지 못함")) + "\n"; }
    std::set<std::string> methods; for (const Side& d : all) methods.insert(d.method);
    for (const std::string& m : methods) {
        std::vector<double> first, sound, done, quiet, turns; int mute = 0; const auto fine = [](const std::vector<double>& v) { return std::to_string(std::count_if(v.begin(), v.end(), [](double x) { return x <= 1.0; })) + "/" + std::to_string(v.size()) + "곳"; };
        for (const Side& d : all) if (d.method == m) { if (d.chat && d.chat->first >= 0) first.push_back(d.chat->first); if (d.sound() >= 0) sound.push_back(d.sound()); else ++mute; if (d.done >= 0) done.push_back(d.done); for (const Quiet& g : d.silences()) { quiet.push_back(g.seconds); if (g.turn > 0) turns.push_back(g.seconds); } }
        report += "[" + m + "]\n" + stats("첫 글자", first); if (sound.empty()) continue;
        report += stats("첫 소리", sound) + "첫 소리가 없는 말: " + std::to_string(mute) + "개\n" + stats("한국어가 다 보임", done) + stats("빈 시간", quiet, "초") + "빈 시간 1.0초 이하: " + fine(quiet) + ", 묶음이 바뀌는 자리만 " + fine(turns) + "\n";
    }
    const auto differ = [&](const char* what, const char* x, const char* y, const std::function<double(const Side&)>& f) {
        std::vector<double> p, r, each; for (const Item& it : items) { const Side *m = of(it.id, x), *n = of(it.id, y); if (m && n && f(*m) >= 0 && f(*n) >= 0) { p.push_back(f(*m)); r.push_back(f(*n)); each.push_back(f(*m) - f(*n)); } }
        if (each.empty()) return;
        std::snprintf(line, sizeof line, "%s, %s에서 %s를 뺀 것(같은 말 %zu개): 가운데값끼리 %.0fms, 말마다 뺀 것의 가운데값 %.0fms\n", what, x, y, each.size(), median(p) - median(r), median(each)); report += line;
    };
    const auto firstOf = [](const Side& d) { return d.chat ? d.chat->first : -1; };
    if (set == Set::Pairs) { differ("첫 글자", "기본값", "낮은 값", firstOf); differ("첫 글자", "기본값", "짧은 글만", firstOf); }
    if (set == Set::Sentence) { differ("한국어가 다 보임", "문장마다", "지금 방법", [](const Side& d) { return d.done; }); differ("첫 소리", "지금 방법", "문장마다", [](const Side& d) { return d.sound(); }); }
    if (set == Set::Effort) report += "받아 준 값: " + (accepted.empty() ? std::string("없음") : accepted) + "\n";
    report += "모델 호출 " + std::to_string(tap.calls) + "회(그중 번역 " + std::to_string(tap.spare) + "회)\n";
    if (stopped) report += tap.streak >= 3 ? "이어서 세 번 실패해 멈췄어.\n" : "호출을 보낼 수 없어 멈췄어.\n";
    report += shas; std::ofstream(s.out / "summary.txt", std::ios::binary | std::ios::trunc) << report;
    return !wrote ? 4 : stopped ? 3 : 0;
}

}  // namespace measure
