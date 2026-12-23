#pragma once
// 재는 일(Issue #158 순서 0, 머지하지 않음): 말마다 새 방법(호출 하나)과 지금 방법(대화 + 번역)을 재고, B 에게 줄 자료와 시간 기록을 파일로 만든다.
// 작업·기억·알림 줄은 해석만 한다. 실행하는 코드와 저장하는 코드를 부르지 않는다. 콘솔에는 id 와 수만 낸다.
#include <cmath>
#include <filesystem>
#include <fstream>
#include <random>
#include <set>
#include "../../src/memory.hpp"
#include "../../src/pcstate.hpp"
#include "../../src/proactive.hpp"
#include "../../src/speaker.hpp"
#include "../../src/tasks.hpp"
#include "onecall.hpp"

namespace measure {

namespace fs = std::filesystem;
using Speak = std::function<SynthResult(const std::string& japanese, const std::string& emotion)>;

// ---- 말 목록 ----
struct Item { std::string id, text; bool old = false, pair = false; std::vector<std::pair<std::string, std::string>> history; std::vector<std::string> memory; };

// 대화 요청에 붙는 형식 지시를 제품과 같게 만든다: 기억(번호는 1부터) + 작업 + 알림. 기억을 그대로 담지 못하면 false
inline bool notes(const Item& it, std::string& out) {
    MemoryStore store;  // 파일을 쓰지 않는다
    for (size_t i = 0; i < it.memory.size(); ++i) {
        store.remember("", true, 0, it.memory[i]);
        const auto have = store.view().items;
        if (have.size() != i + 1 || have.back().id != static_cast<long long>(i + 1) || have.back().text != it.memory[i]) return false;
    }
    out = store.prompt() + "\n\n" + pc::instruction(pc::FakeExecutor()) + "\n\n" + proactive::instruction(alarms::todayText(static_cast<long long>(std::time(nullptr))));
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
        if (const json::Value* b = o.get("old")) { if (b->type != T::Bool) return at + "old 는 참·거짓이어야 해."; it.old = b->b; }
        if (const json::Value* b = o.get("pair")) { if (b->type != T::Bool || (b->b && !it.old)) return at + "pair 는 참·거짓이고, old 가 참일 때만 참이어야 해."; it.pair = b->b; }
        const json::Value* c = o.get("context");
        if (c && c->type != T::Null) {
            if (c->type != T::Object) return at + "context 가 객체가 아니야.";
            const json::Value* h = c->get("history"); const json::Value* m = c->get("memory");
            if ((h && h->type != T::Array) || (m && m->type != T::Array)) return at + "history 와 memory 는 배열이어야 해.";
            if (h) for (const json::Value& t : h->items) {
                if ((t.str("role") != "user" && t.str("role") != "assistant") || t.str("text").empty()) return at + "history 의 꼴이 달라.";
                it.history.emplace_back(t.str("role"), t.str("text"));
            }
            size_t bytes = it.text.size(); for (const auto& t : it.history) bytes += t.second.size();
            if (it.history.size() % 2 && (it.history.size() > kMaxHistoryMessages || bytes > kMaxContextBytes)) return at + "history 가 홀수 개인데 너무 길어.";  // 공급자는 오래된 것부터 두 개씩 뺀다
            if (m) for (const json::Value& t : m->items) { if (t.type != T::String) return at + "memory 는 글이어야 해."; it.memory.push_back(t.s); }
        }
        std::string prompt; if (!notes(it, prompt)) return at + "memory 를 제품의 기억에 그대로 담지 못해.";
        out.push_back(std::move(it));
    }
    return {};
}

inline int callsFor(const Item& it, bool one) { return one ? 1 : 1 + it.pair; }  // 지금 방법의 번역은 pair 일 때만 부른다

// ---- 한 방법의 결과 ----
struct Side {
    bool ran = false, ok = false; int calls = 0;
    double sent = -1, first = -1, korean = -1, checked = -1, japanese = -1, audio = -1, received = -1, done = -1;  // 보낸 때부터의 ms(sent 만 준비에 든 시간)
    std::string guard, ended, text, scene, emotion, mem, task, taskWords, ja, seen, bad, raw, broken; bool silent = false, voiceless = false, checkHit = false; long long memNo = 0; std::vector<std::string> remind;
    // ja: 앱이 쓴 일본어. seen: 망가진 답으로 거르기 전의 일본어(B 에게 줄 자료). silent: 작업·알림·기억 줄만 있는 답(셈에서 뺀다). voiceless: 말할 대사가 없는 답 모두. checkHit: 제품에 원래 있는 답 점검에 걸림
    size_t pieces = 0, made = 0; std::string synth; long long in = -1, out = -1; dubtext::Part head;  // synth: 합성 실패의 까닭
    double synthMs = -1, lightMs = -1; long long thought = -1; std::string events, outputs;
    std::vector<dubtext::Part> said; std::vector<std::pair<double, std::string>> deltas; std::string at; int code = 0;  // said: 음성으로 보낸 조각(기호를 뗀 뒤). deltas: 글이 온 때와 그 글. at: 답을 받은 시각. code: 울타리 안에 있던 코드의 줄 수
};

inline std::string trimmed(std::string s) {  // 앞뒤의 빈칸(전각 포함)과 줄바꿈
    for (bool more = true; more;) { more = false; for (const char* w : {" ", "\t", "\r", "\n", "　"}) { const size_t n = std::strlen(w); if (s.compare(0, n, w) == 0 && !s.empty()) { s.erase(0, n); more = true; } if (s.size() >= n && s.compare(s.size() - n, n, w) == 0) { s.erase(s.size() - n); more = true; } } }
    return s;
}
inline std::string plain(const std::string& tagged) { std::string s; for (const auto& p : dubtext::tagged(tagged)) s += trimmed(p.text); return s; }  // 감정 표시와 조각 앞뒤의 빈칸을 뗀 일본어

struct Setup {
    chatgpt::Auth& auth; onecall::Stream& stream; std::function<std::string()> model;
    PersonaState persona; nameread::Name reading; std::string personaSha;
    Speak voice, light; fs::path out; int budget = 0;
    bool fallback = false;  // 새 방법의 답이 망가졌으면 대화를, 일본어를 못 쓰면 번역을 한 번 더 부른다. 재는 동안은 끄고 적기만 한다
};

inline std::string hex(const std::string& bytes) { std::string s; char b[3]; for (const unsigned char c : bytes) { std::snprintf(b, sizeof b, "%02x", c); s += b; } return s; }
inline std::string shaOf(const std::string& data) { return hex(chatgpt::sha256(data)); }

// 두 방법에 똑같이 싣는 PC 상태. 지어낸 보기 값이고 이 PC 에서 재지 않는다
inline std::string samplePc() {
    pcstate::State s; s.pc.ready = true; s.pc.cpu = 14; s.pc.ramPercent = 48; s.pc.ramUsedGb = 15.4; s.pc.ramTotalGb = 32.0;
    s.pc.gpu = overlay::PcSnapshot::Gpu::Ok; s.pc.gpuTemp = 46; s.pc.at = "21:00:00"; s.disks = {{"C:", 210.5}}; s.battery.state = pcstate::Battery::State::None; s.when = pcstate::Clock::now();
    return pcstate::note(s, s.when);
}

class Runner {
public:
    explicit Runner(Setup s) : s_(std::move(s)) { s_.stream.refetch = s_.fallback; }

    // 새 방법: 호출 하나. 한국어 쪽이 끝나면 reply 가 돌아오고(제품의 점검까지 끝난 때), 일본어는 뒤에서 계속 온다
    Side fresh(const Item& it, const std::string& sys) {
        PersonaState p = s_.persona; p.tailNote = onecall::instruction(p, nameread::translateNote(s_.reading));
        return ask(it, sys, p, true);
    }
    // 지금 방법: 대화 호출이 다 온 뒤 대사만 번역 호출로 보낸다(pair 일 때만). 지시와 처리는 제품 그대로다
    Side today(const Item& it, const std::string& sys) { return ask(it, sys, s_.persona, false); }

private:
    Side ask(const Item& it, const std::string& sys, const PersonaState& persona, bool one) {
        Side d; d.ran = true;
        chatgpt::Provider model(s_.auth, s_.stream, persona, s_.model);
        model.memoryPrompt = [&] { return sys; }; model.cannotNote = kCannotInstruction;
        model.pcState = samplePc; model.nameNote = [this] { return nameread::translateNote(s_.reading); };
        model.setHistory(it.history);
        std::string said = it.text; for (size_t i = it.history.size(); i-- > 0;) if (it.history[i].first == "user") { said = it.history[i].second + "\n" + said; break; }
        const int had = s_.stream.calls; const auto mark = onecall::Clock::now();
        auto now = [mark] { return std::chrono::duration<double, std::milli>(onecall::Clock::now() - mark).count(); };
        s_.stream.allow(one, mark, said, persona.tailNote);
        ChatResult r{false, ""};
        try { r = model.reply(it.text); } catch (const std::exception&) {}
        d.checked = now(); d.at = minuteNow();
        const auto first = s_.stream.first, chat = s_.stream.call;  // 망가진 답을 다시 받았으면 둘이 다르다
        if (!chat) { d.ended = "요청을 보내지 못함"; d.bad = "답이 없음"; return d; }
        const bool blocked = s_.stream.blocked, again = chat != first;
        if (blocked) {  // 점검에 걸린 답. 다시 받는 호출은 막았으므로 첫 답을 남기고 걸린 것을 적는다
            d.checkHit = true; d.guard = r.meta.guard.empty() ? "answer_check" : r.meta.guard;
            std::lock_guard<std::mutex> lk(chat->m);
            r = ChatResult{true, one ? onecall::withoutTags(chat->split.korean, said) : chat->text}; splitMemory(r); r.scened = !persona.narration.empty();
        }
        if (!r.ok && !again && (one ? chat->split.marked || chat->completed : chat->completed)) {  // 알림·기억 줄만 온 답은 제품이 빈 답으로 보고 실패라고 한다. 줄은 적어 두고 그렇게 된 것을 남긴다
            std::lock_guard<std::mutex> lk(chat->m); ChatResult only{true, one ? onecall::withoutTags(chat->split.korean, said) : chat->text}; splitMemory(only);
            if (only.text.empty() && (!only.mem.empty() || !only.remind.empty())) { r = only; d.guard = "대사 없이 줄만 옴(제품은 빈 답으로 봄)"; }
        }
        d.ok = r.ok; d.broken = s_.stream.broken; d.voiceless = !onecall::speakable(r.ok ? r.text : std::string());
        d.silent = r.ok && r.text.empty() && (!r.taskName.empty() || !r.mem.empty() || !r.remind.empty());
        if (r.ok && r.scened) splitScene(r);
        if (r.ok) { d.text = r.text; d.scene = r.scene; d.emotion = r.emotion; d.mem = r.mem; d.memNo = r.memNo; d.task = r.taskName; d.taskWords = r.taskWords; d.remind = r.remind; }
        auto say = [&](const dubtext::Part& p) {  // 제품처럼 조각을 하나씩 차례로 만든다
            ++d.pieces; if (d.japanese < 0) d.japanese = now();
            if (d.head.text.empty()) d.head = p;
            if (dubtext::hasHangul(p.text)) return;
            d.said.push_back(p);
            const auto a = onecall::Clock::now();
            SynthResult w; try { w = s_.voice(p.text, p.emotion); } catch (const std::exception&) { w.err = SynthResult::Err::Failed; w.detail = "합성 중 오류"; }
            if (w.err != SynthResult::Err::None) { if (d.synth.empty()) d.synth = w.detail.empty() ? "합성 실패" : w.detail; return; }
            if (!d.made++) { d.audio = now(); d.synthMs = std::chrono::duration<double, std::milli>(onecall::Clock::now() - a).count(); }
            save(it.id + (one ? "-new-" : "-old-") + std::to_string(d.pieces) + ".wav", w.wav);
        };
        // 일본어의 꼴. 바로 읽을 수 있으면 빈 글이다
        auto shape = [&](bool stray, bool whole, const char* none) -> std::string {
            if (!r.ok) return "답이 없음";
            if (one ? d.voiceless : d.text.empty()) return "대사가 없음";
            if (stray) return "표시가 틀림";
            if (!whole && !d.ja.empty()) return "중간에 끊김";
            if (plain(d.ja).empty()) return none;
            const char* why = onecall::unreadable(d.ja); return why ? why : "";
        };
        const bool joined = one && !again;  // 일본어가 답과 함께 오는 호출
        if (joined) {
            for (dubtext::Part p; r.ok && s_.stream.next(p);) say(p);
            s_.stream.settle();
            const bool dropped = !d.broken.empty() || s_.stream.silent;
            if (!dropped) d.ja = chat->split.japanese;
            if (!s_.stream.silent) d.seen = chat->split.stray ? chat->split.aside : chat->split.japanese;
            if (!dropped && chat->japanese >= 0) d.japanese = chat->japanese;
            d.bad = d.broken.empty() ? shape(chat->split.stray, chat->completed, "일본어 없음") : "망가진 답(" + d.broken + ")";
        } else s_.stream.settle();
        std::shared_ptr<onecall::Call> tr;
        // shortcut: 앞 문장을 읽은 뒤에 꼴이 틀린 것을 알면 번역을 처음부터 다시 읽는다. 순서 1에서 이어 읽을지 정한다
        if (r.ok && (one ? !d.voiceless : !r.text.empty()) && (joined ? s_.fallback && !blocked && !d.bad.empty() : one || it.pair)) {
            s_.stream.allow(false, mark);
            ChatResult t{false, ""};
            try { t = model.translate(r.text); } catch (const std::exception&) {}
            s_.stream.settle(); tr = s_.stream.call;
            d.ja = d.seen = t.ok ? t.text : std::string();
            d.bad = shape(false, tr && !tr->failed(), tr && !tr->failed() ? "일본어 없음" : "번역 실패");
            if (d.bad.empty()) for (const auto& p : dubtext::tagged(onecall::unmarked(d.ja))) say(p);
        } else if (!joined) d.bad = !r.ok ? "답이 없음" : r.text.empty() ? "대사가 없음" : "번역을 부르지 않음";
        d.calls = s_.stream.calls - had;
        d.sent = first->sent; d.first = chat->first; d.korean = chat->korean; d.ended = chat->why(); d.raw = first->text;
        d.received = tr ? tr->end : chat->end; d.in = chat->meta.promptEvalCount; d.out = chat->meta.evalCount; d.thought = chat->thought;
        for (const auto& e : chat->events) d.events += (d.events.empty() ? "" : ", ") + e.type + " " + std::to_string(e.count) + "개(" + std::to_string(static_cast<long long>(e.at - first->sent)) + "ms)";
        for (const auto& o : chat->outputs) d.outputs += (d.outputs.empty() ? "" : ", ") + std::to_string(o.index) + ":" + o.type + (o.phase.empty() ? "" : "/" + o.phase) + " " + std::to_string(o.bytes) + "바이트";
        d.deltas = first->deltas; d.code = onecall::codeLines(d.ja);
        d.done = now();
        for (double* t : {&d.first, &d.korean, &d.checked, &d.japanese, &d.audio, &d.received, &d.done}) if (*t >= 0) *t -= d.sent;
        for (auto& x : d.deltas) x.first -= d.sent;
        request(it.id + (one ? " 새" : " 지금"), first->request); if (again) request(it.id + " 새 다시", chat->request); if (tr) request(it.id + " 번역", tr->request);
        return d;
    }
    static std::string minuteNow() { SYSTEMTIME t; GetLocalTime(&t); char b[8]; std::snprintf(b, sizeof b, "%02d:%02d", t.wHour, t.wMinute); return b; }
    void save(const std::string& name, const std::string& bytes) const { std::ofstream(s_.out / "wav" / fs::u8path(name), std::ios::binary | std::ios::trunc) << bytes; }
    void request(const std::string& name, const std::string& body) const { std::ofstream(s_.out / "requests.txt", std::ios::binary | std::ios::app) << "== " << name << " ==\n" << body << "\n"; }  // 주소와 인증 머리글은 담지 않는다
    Setup s_;
};

// ---- 파일 ----
inline std::string q(const std::string& s) { return "\"" + jsonEscape(s) + "\""; }
// 견주는 자료의 일본어: 여섯 감정 표시는 떼고, 그 밖의 대괄호 표시는 두 방법 모두 [표시]로 바꾼다. 어떤 표시였는지로 방법이 드러나지 않게
inline std::string masked(const std::string& ja) {
    std::string s;
    for (size_t i = 0; i < ja.size();) {
        const size_t open = ja[i] == '[' ? 1 : ja.compare(i, 3, "［") == 0 ? 3 : 0; size_t end = std::string::npos, shut = 0;
        if (open) for (size_t j = i + open; j < ja.size() && ja[j] != '\n' && !shut; ++j) if (ja[j] == ']' || ja.compare(j, 3, "］") == 0) { end = j; shut = ja[j] == ']' ? 1 : 3; }
        if (!shut) { s += ja[i++]; continue; }
        const std::string word = onecall::lower(ja.substr(i + open, end - i - open)); bool known = false;
        for (const char* w : {"normal", "angry", "happy", "sad", "shy", "soft"}) known = known || word == w;
        s += known ? "[" + word + "]" : "[표시]"; i = end + shut;
    }
    return plain(s);
}
// B 가 보는 한 쪽: 두 방법이 같은 꼴이다. 시간, 호출 수, 방법, 받은 원문은 없다. japanese 가 거짓이면 일본어 칸이 없다(lines.json)
inline std::string shown(const Side& d, bool japanese) {
    std::string remind; for (const auto& r : d.remind) remind += (remind.empty() ? "" : ",") + q(r);
    return "{\"대사\":" + q(trimmed(d.text)) + (japanese ? ",\"일본어\":" + q(masked(d.seen)) : std::string()) + ",\"지문\":{\"감정\":" + q(d.emotion) + ",\"글\":" + q(d.scene) + "},\"작업\":{\"동작\":" + q(d.task) + ",\"대상\":" + q(d.taskWords) +
           "},\"기억\":{\"번호\":" + std::to_string(d.memNo) + ",\"글\":" + q(d.mem) + "},\"알림\":[" + remind + "]}";
}
// 지금 방법에는 있는데 새 방법에는 없는 줄의 종류. 어느 쪽이 맞는지는 여기서 정하지 않는다
inline std::string lost(const Side& n, const Side& o) {
    const auto voiced = [](const Side& d) { return std::count_if(d.remind.begin(), d.remind.end(), [](const std::string& r) { const size_t bar = r.find('|'); return bar != std::string::npos && !trimmed(r.substr(bar + 1)).empty(); }); };
    std::string s; const auto add = [&](bool gone, const char* kind) { if (gone) s += (s.empty() ? "" : "·") + std::string(kind); };
    add(n.scene.empty() && !o.scene.empty(), "지문"); add(n.task.empty() && !o.task.empty(), "작업"); add(n.mem.empty() && !o.mem.empty(), "기억");
    add(n.remind.size() < o.remind.size(), "알림"); add(n.remind.size() >= o.remind.size() && voiced(n) < voiced(o), "알림의 일본어");
    return s;
}
inline std::string num(double v) { if (v < 0) return "null"; char b[32]; std::snprintf(b, sizeof b, "%.1f", v); return b; }
inline std::string record(const Item& it, const Side& d, bool one, int order) {
    return "{\"id\":" + q(it.id) + ",\"방법\":" + (one ? "\"새\"" : "\"지금\"") + ",\"차례\":" + std::to_string(order) + ",\"호출\":" + std::to_string(d.calls) + ",\"성공\":" + (d.ok ? "true" : "false") + ",\"끝난 까닭\":" + q(d.ended) +
           ",\"준비 ms\":" + num(d.sent) + ",\"첫 글자\":" + num(d.first) + ",\"한국어 끝\":" + num(d.korean) + ",\"점검 끝\":" + num(d.checked) + ",\"일본어 첫 문장\":" + num(d.japanese) + ",\"첫 음성\":" + num(d.audio) +
           ",\"다 받음\":" + num(d.received) + ",\"전부 끝\":" + num(d.done) + ",\"검사\":" + q(d.guard) + ",\"망가짐\":" + q(d.broken) + ",\"일본어 꼴\":" + q(d.bad.empty() ? "읽을 수 있음" : d.bad) + ",\"조각\":" + std::to_string(d.pieces) + ",\"만든 조각\":" + std::to_string(d.made) +
           ",\"합성 실패\":" + q(d.synth) + ",\"첫 합성 ms\":" + num(d.synthMs) + ",\"Kokoro 첫 합성 ms\":" + num(d.lightMs) + ",\"받은 토큰\":" + std::to_string(d.out) + ",\"보낸 토큰\":" + std::to_string(d.in) + ",\"생각 토큰\":" + std::to_string(d.thought) + ",\"이벤트\":" + q(d.events) + ",\"항목\":" + q(d.outputs) + ",\"받은 시각\":" + q(d.at) + ",\"코드 줄\":" + std::to_string(d.code) + ",\"일본어 원문\":" + q(d.seen) + ",\"해석\":" + shown(d, true) + "}";
}
// B 가 표를 고정하기 전에 보는 한 답. 시간, 이 프로그램이 센 것, 앱이 걸러 냈는지는 넣지 않는다(records.json 에 있다)
inline std::string answer(const Item& it, const Side& d) {
    std::string said; for (const auto& p : d.said) said += (said.empty() ? "" : ",") + ("{\"글\":" + q(p.text) + ",\"감정\":" + q(p.emotion) + "}");
    return "{\"id\":" + q(it.id) + ",\"받은 글\":" + q(d.raw) + ",\"한국어\":" + shown(d, false) + ",\"음성 조각\":[" + said + "],\"끝난 까닭\":" + q(d.ended) + "}";
}
inline std::string arrivals(const Item& it, const Side& d) {
    std::string s; for (const auto& x : d.deltas) s += (s.empty() ? "" : ",") + ("[" + num(x.first) + "," + q(x.second) + "]");
    return "{\"id\":" + q(it.id) + ",\"글\":[" + s + "]}";
}
inline double median(std::vector<double> v) { if (v.empty()) return -1; std::sort(v.begin(), v.end()); const size_t n = v.size(); return n % 2 ? v[n / 2] : (v[n / 2 - 1] + v[n / 2]) / 2; }

// 끝까지 한 번 돈다. 0 다 돎, 3 이어서 세 번 실패해 멈춤, 4 파일을 쓰지 못함
inline int run(const std::vector<Item>& items, const Setup& s, std::string& report) {
    struct Row { Side fresh, today; int freshAt = 0, todayAt = 0; };
    std::vector<Row> rows(items.size());
    std::error_code ec; fs::create_directories(s.out / "wav", ec); fs::create_directories(s.out / "for-b", ec);
    Runner runner(s); int turn = 0, pairs = 0, failed = 0; bool stopped = false;
    auto step = [&](size_t i, bool one) {
        std::string sys; notes(items[i], sys);
        Row& r = rows[i]; Side& d = one ? r.fresh : r.today; const int need = callsFor(items[i], one);
        if (stopped || s.stream.calls + need > s.budget) { stopped = true; return; }
        (one ? r.freshAt : r.todayAt) = ++turn; d = one ? runner.fresh(items[i], sys) : runner.today(items[i], sys);
        failed = d.ended == "요청을 보내지 못함" ? 3 : s.stream.streak;
        std::printf("%s %s: 호출 %d회째, 첫 음성까지 %.0fms%s\n", items[i].id.c_str(), one ? "새 방법" : "지금 방법", s.stream.calls, d.audio, d.bad.empty() ? "" : (" (" + d.bad + ")").c_str());
        std::fflush(stdout);
        if (failed >= 3) stopped = true;
    };
    for (size_t i = 0; i < items.size(); ++i) {
        if (!items[i].old) { step(i, true); continue; }
        const bool first = pairs++ % 2 == 0; step(i, first); step(i, !first);  // 같은 말의 두 방법은 붙여 부르고 앞뒤를 번갈아 바꾼다
    }
    // 같은 첫 문장을 Kokoro 로도 만든다. 다 잰 뒤에 해서 앞의 시간에 끼어들지 않게 한다
    if (s.light) for (size_t i = 0; i < rows.size(); ++i) if (Side& d = rows[i].fresh; d.made && !dubtext::hasHangul(d.head.text)) {
        const auto a = onecall::Clock::now(); const SynthResult w = s.light(d.head.text, d.head.emotion);
        if (w.err == SynthResult::Err::None) { d.lightMs = std::chrono::duration<double, std::milli>(onecall::Clock::now() - a).count(); std::ofstream(s.out / "wav" / fs::u8path(items[i].id + "-kokoro.wav"), std::ios::binary | std::ios::trunc) << w.wav; }
    }

    std::random_device dice; std::string pair, lines, key, rest, raw, records, answers, times; std::vector<std::string> caught, checked, gone, silentIds, onlyNew, coded; std::vector<double> wait, late, had, apart, light, thought[2];
    int within = 0, readable = 0, asked = 0, untimed = 0; double longest = -1;
    auto add = [](std::string& to, const std::string& one) { to += (to.empty() ? "" : ",\n") + one; };
    char line[512]; std::string table = "id\t한국어 끝→첫 음성(새)\t한국어 끝(새)\t한국어 끝(지금)\t보낸 때→첫 음성(새)\t보낸 때→첫 음성(지금)\t생각 토큰(새)\t생각 토큰(지금)\t일본어 꼴(새)\n";
    for (size_t i = 0; i < items.size(); ++i) {
        const Row& r = rows[i]; const Side &n = r.fresh, &o = r.today; const std::string& id = items[i].id;
        if (n.ran) { add(raw, "{\"id\":" + q(id) + ",\"끝난 까닭\":" + q(n.ended) + ",\"답\":" + q(n.raw) + "}"); add(records, record(items[i], n, true, r.freshAt)); if (n.thought >= 0) thought[0].push_back(static_cast<double>(n.thought)); }
        if (o.ran) { add(records, record(items[i], o, false, r.todayAt)); if (o.thought >= 0) thought[1].push_back(static_cast<double>(o.thought)); }
        if (n.ran && o.ran) {
            const bool freshFirst = dice() & 1, whole = items[i].pair;  // 번역이 없는 쌍에 일본어를 넣으면 방법이 드러난다
            add(whole ? pair : lines, "{\"id\":" + q(id) + ",\"가\":" + shown(freshFirst ? n : o, whole) + ",\"나\":" + shown(freshFirst ? o : n, whole) + "}");
            add(key, "{\"id\":" + q(id) + ",\"파일\":" + (whole ? "\"pairs\"" : "\"lines\"") + ",\"새 방법\":" + (freshFirst ? "\"가\"" : "\"나\"") + "}");
            // 새 방법이 답을 못 냈거나 망가졌으면 다시 받는 시간을 잴 수 없어 끝없이 늦은 것으로 넣는다. 지금 방법만 시각이 없으면 뺀다
            const bool useless = !n.ok || !n.broken.empty() || n.korean < 0;
            if (useless || (o.ok && o.korean >= 0)) { late.push_back(useless ? INFINITY : n.korean); if (o.ok && o.korean >= 0) had.push_back(o.korean); apart.push_back(useless ? INFINITY : n.korean - o.korean); }
            else ++untimed;
            if (n.silent && o.ok && !o.voiceless) onlyNew.push_back(id);
            if (const std::string what = lost(n, o); n.ok && o.ok && !what.empty()) gone.push_back(id + "(" + what + ")");
        }
        if (n.ran) { add(answers, answer(items[i], n)); add(times, arrivals(items[i], n)); if (n.code >= 2) coded.push_back(id); }
        if (n.ran && !(o.ran && items[i].pair)) add(rest, "{\"id\":" + q(id) + ",\"답\":" + shown(n, true) + "}");
        if (!n.ran) continue;
        if (!n.broken.empty()) caught.push_back(id + "(" + n.broken + ")");
        if (n.checkHit) checked.push_back(id + "(" + n.guard + ")");
        const double gap = n.audio >= 0 && n.korean >= 0 ? n.audio - n.korean : INFINITY;  // 음성을 만들지 못한 말은 끝없이 늦은 것으로 센다
        if (n.silent && n.audio < 0) silentIds.push_back(id + (n.guard.empty() ? "" : "(제품은 빈 답으로 봄)"));  // 줄만 있고 대사가 없어 말할 것이 없다. 첫 음성과 일본어의 꼴에서 뺀다
        else { ++asked; wait.push_back(gap); within += gap <= 1000; readable += n.bad.empty() && !n.checkHit; longest = (std::max)(longest, gap); if (n.lightMs >= 0) light.push_back(n.lightMs); }
        std::snprintf(line, sizeof line, "%s\t%.0f\t%.0f\t%.0f\t%.0f\t%.0f\t%lld\t%lld\t", id.c_str(), gap, n.korean, o.korean, n.audio, o.audio, n.thought, o.thought);
        table += line + (n.bad.empty() ? std::string("읽을 수 있음") : n.bad) + "\n";
    }
    const std::string head = "{\"캐릭터 파일 sha256\":" + q(s.personaSha) + ",\"말\":[\n", tail = "\n]}\n";
    std::string shas; bool wrote = true;
    auto put = [&](const fs::path& at, const std::string& text) {
        std::ofstream f(s.out / at, std::ios::binary | std::ios::trunc); f << text; f.close(); wrote = wrote && f.good();
        shas += at.filename().u8string() + " sha256 " + shaOf(text) + "\n";
    };
    put(fs::path("for-b") / "pairs.json", head + pair + tail); put(fs::path("for-b") / "rest.json", head + rest + tail);
    put(fs::path("for-b") / "lines.json", head + lines + tail);
    put(fs::path("for-b") / "answers.json", "[\n" + answers + "\n]\n"); put("arrivals.json", "[\n" + times + "\n]\n");
    put("key.json", "[\n" + key + "\n]\n"); put("raw.json", "[\n" + raw + "\n]\n"); put("records.json", "[\n" + records + "\n]\n");
    report = table;
    const auto say = [&](const char* what, const std::vector<std::string>& ids) { report += std::string(what) + ": " + std::to_string(ids.size()) + "개"; for (const auto& x : ids) report += " " + x; report += "\n"; };
    const auto ms = [](double v) { return std::isfinite(v) ? std::to_string(std::lround(v)) + "ms" : std::string("끝없음"); };
    say("앱이 걸러 낸 망가진 답", caught); say("지금 방법에만 있는 줄", gone); say("답 점검에 걸린 답", checked); say("대사 없이 줄만 있어 첫 음성과 일본어 꼴에서 뺀 말", silentIds); say("  그 가운데 지금 방법에는 대사가 있는 말", onlyNew); say("두 줄 이상의 코드가 음성에 남은 답", coded);
    const int fast = (asked * 9 + 9) / 10, good = (asked * 19 + 19) / 20;  // 90%와 95%를 올림한 수
    std::snprintf(line, sizeof line, "한국어 끝→첫 음성: 가운데값 %s(합격선 500), 가장 긴 값 %s, 1초 이하 %d/%d(합격선 %d)\n", ms(median(wait)).c_str(), ms(longest).c_str(), within, asked, fast); report += line;
    if (!apart.empty() || untimed) {
        std::snprintf(line, sizeof line, "한국어 끝(같은 %zu개): 쌍마다 뺀 차이의 가운데값 %s(합격선 300), 끝없이 늦은 것으로 넣은 쌍 %d, 지금 방법의 시각이 없어 뺀 쌍 %d\n", apart.size(), ms(median(apart)).c_str(), static_cast<int>(std::count(apart.begin(), apart.end(), INFINITY)), untimed); report += line;
        std::snprintf(line, sizeof line, "  앞의 셈법: 새 %s, 지금 %s, 두 가운데값의 차이 %s\n", ms(median(late)).c_str(), ms(median(had)).c_str(), ms(median(late) - median(had)).c_str()); report += line;
    }
    std::snprintf(line, sizeof line, "바로 읽을 수 있는 일본어 %d/%d(합격선 %d)\n", readable, asked, good); report += line;
    std::snprintf(line, sizeof line, "생각 토큰 가운데값: 새 %.0f(%zu개), 지금 %.0f(%zu개). Kokoro 첫 합성 가운데값 %.0fms(%zu개)\n모델 호출 %d회\n", median(thought[0]), thought[0].size(), median(thought[1]), thought[1].size(), median(light), light.size(), s.stream.calls); report += line;
    if (stopped) report += failed >= 3 ? "이어서 실패해 멈췄어.\n" : "호출 수가 모자라 멈췄어.\n";
    report += shas;
    std::ofstream(s.out / "summary.txt", std::ios::binary | std::ios::trunc) << report;
    return !wrote ? 4 : stopped ? 3 : 0;
}

}  // namespace measure
