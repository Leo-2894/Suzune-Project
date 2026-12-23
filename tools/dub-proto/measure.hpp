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
struct Item { std::string id, text; bool old = false; std::vector<std::pair<std::string, std::string>> history; std::vector<std::string> memory; };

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

// ---- 한 방법의 결과 ----
struct Side {
    bool ran = false, ok = false; int calls = 0;
    double sent = -1, first = -1, korean = -1, checked = -1, japanese = -1, audio = -1, received = -1, done = -1;  // 보낸 때부터의 ms(sent 만 준비에 든 시간)
    std::string guard, ended, text, scene, emotion, mem, task, taskWords, ja, bad, raw; long long memNo = 0; std::vector<std::string> remind;
    size_t pieces = 0, made = 0; std::string synth; long long in = -1, out = -1; dubtext::Part head;  // synth: 합성 실패의 까닭
    double synthMs = -1, lightMs = -1;
};

inline std::string plain(const std::string& tagged) { std::string s; for (const auto& p : dubtext::tagged(tagged)) s += p.text; return s; }  // 감정 표시를 뗀 일본어

struct Setup {
    chatgpt::Auth& auth; onecall::Stream& stream; std::function<std::string()> model;
    PersonaState persona; nameread::Name reading; std::string personaSha;
    Speak voice, light; fs::path out; int budget = 0;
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
    explicit Runner(Setup s) : s_(std::move(s)) {}

    // 새 방법: 호출 하나. 한국어 쪽이 끝나면 reply 가 돌아오고(제품의 점검까지 끝난 때), 일본어는 뒤에서 계속 온다
    Side fresh(const Item& it, const std::string& sys) {
        PersonaState p = s_.persona; p.tailNote = onecall::instruction(p, nameread::translateNote(s_.reading));
        return ask(it, sys, p, true);
    }
    // 지금 방법: 대화 호출이 다 온 뒤 대사만 번역 호출로 보낸다. 지시와 처리는 제품 그대로다
    Side today(const Item& it, const std::string& sys) { return ask(it, sys, s_.persona, false); }

private:
    Side ask(const Item& it, const std::string& sys, const PersonaState& persona, bool one) {
        Side d; d.ran = true;
        chatgpt::Provider model(s_.auth, s_.stream, persona, s_.model);
        model.memoryPrompt = [&] { return sys; }; model.cannotNote = kCannotInstruction;
        model.pcState = samplePc; model.nameNote = [this] { return nameread::translateNote(s_.reading); };
        model.setHistory(it.history);
        const auto mark = onecall::Clock::now();
        auto now = [mark] { return std::chrono::duration<double, std::milli>(onecall::Clock::now() - mark).count(); };
        s_.stream.allow(one, mark);
        ChatResult r{false, ""};
        try { r = model.reply(it.text); } catch (const std::exception&) {}
        d.checked = now();
        const auto chat = s_.stream.call;
        if (!chat) { d.ended = "요청을 보내지 못함"; d.bad = "답이 없음"; return d; }
        if (s_.stream.blocked) {  // 점검에 걸린 답. 다시 받는 호출은 막았으므로 첫 답을 남기고 걸린 것을 적는다
            d.guard = r.meta.guard.empty() ? "answer_check" : r.meta.guard;
            std::lock_guard<std::mutex> lk(chat->m);
            r = ChatResult{true, one ? chat->split.korean : chat->text}; splitMemory(r); r.scened = !persona.narration.empty();
        }
        d.ok = r.ok; ++d.calls;
        if (r.ok && r.scened) splitScene(r);
        if (r.ok) { d.text = r.text; d.scene = r.scene; d.emotion = r.emotion; d.mem = r.mem; d.memNo = r.memNo; d.task = r.taskName; d.taskWords = r.taskWords; d.remind = r.remind; }
        std::vector<dubtext::Part> parts;
        auto say = [&](const dubtext::Part& p) {  // 제품처럼 조각을 하나씩 차례로 만든다
            ++d.pieces; if (d.japanese < 0) d.japanese = now();
            if (d.head.text.empty()) d.head = p;
            if (dubtext::hasHangul(p.text)) return;
            const auto a = onecall::Clock::now();
            SynthResult w; try { w = s_.voice(p.text, p.emotion); } catch (const std::exception&) { w.err = SynthResult::Err::Failed; w.detail = "합성 중 오류"; }
            if (w.err != SynthResult::Err::None) { if (d.synth.empty()) d.synth = w.detail.empty() ? "합성 실패" : w.detail; return; }
            if (!d.made++) { d.audio = now(); d.synthMs = std::chrono::duration<double, std::milli>(onecall::Clock::now() - a).count(); }
            save(it.id + (one ? "-new-" : "-old-") + std::to_string(d.pieces) + ".wav", w.wav);
        };
        std::shared_ptr<onecall::Call> tr;
        if (one) {
            for (dubtext::Part p; r.ok && s_.stream.next(p);) say(p);
            s_.stream.settle();
            d.ja = chat->split.japanese;
            if (chat->japanese >= 0) d.japanese = chat->japanese;
        } else if (s_.stream.settle(); r.ok && !r.text.empty()) {
            s_.stream.allow(false, mark);
            ChatResult t{false, ""};
            try { t = model.translate(r.text); } catch (const std::exception&) {}
            s_.stream.settle(); tr = s_.stream.call; if (tr) { ++d.calls; if (t.ok) d.ja = t.text; }
        }
        d.sent = chat->sent; d.first = chat->first; d.korean = chat->korean; d.ended = chat->why(); d.raw = chat->text;
        d.received = tr ? tr->end : chat->end; d.in = chat->meta.promptEvalCount; d.out = chat->meta.evalCount;
        const bool whole = one ? chat->completed : tr && !tr->failed();
        d.bad = !r.ok ? "답이 없음" : one && chat->split.stray ? "표시가 틀림" : !whole && !d.ja.empty() ? "중간에 끊김" : d.text.empty() ? "대사가 없음" : plain(d.ja).empty() ? (one || whole ? "일본어 없음" : "번역 실패")
              : onecall::unreadable(d.ja) ? onecall::unreadable(d.ja) : "";
        if (!one && d.bad.empty()) for (const auto& p : dubtext::tagged(d.ja)) say(p);
        d.done = now();
        for (double* t : {&d.first, &d.korean, &d.checked, &d.japanese, &d.audio, &d.received, &d.done}) if (*t >= 0) *t -= d.sent;
        request(it.id + (one ? " 새" : " 지금"), chat->request); if (tr) request(it.id + " 지금 번역", tr->request);
        return d;
    }
    void save(const std::string& name, const std::string& bytes) const { std::ofstream(s_.out / "wav" / fs::u8path(name), std::ios::binary | std::ios::trunc) << bytes; }
    void request(const std::string& name, const std::string& body) const { std::ofstream(s_.out / "requests.txt", std::ios::binary | std::ios::app) << "== " << name << " ==\n" << body << "\n"; }  // 주소와 인증 머리글은 담지 않는다
    Setup s_;
};

// ---- 파일 ----
inline std::string q(const std::string& s) { return "\"" + jsonEscape(s) + "\""; }
// B 가 보는 한 쪽: 두 방법이 같은 꼴이다. 시간, 호출 수, 방법, 받은 원문은 없다
inline std::string shown(const Side& d) {
    std::string remind; for (const auto& r : d.remind) remind += (remind.empty() ? "" : ",") + q(r);
    return "{\"대사\":" + q(d.text) + ",\"일본어\":" + q(plain(d.ja)) + ",\"지문\":{\"감정\":" + q(d.emotion) + ",\"글\":" + q(d.scene) + "},\"작업\":{\"동작\":" + q(d.task) + ",\"대상\":" + q(d.taskWords) +
           "},\"기억\":{\"번호\":" + std::to_string(d.memNo) + ",\"글\":" + q(d.mem) + "},\"알림\":[" + remind + "]}";
}
inline std::string num(double v) { if (v < 0) return "null"; char b[32]; std::snprintf(b, sizeof b, "%.1f", v); return b; }
inline std::string record(const Item& it, const Side& d, bool one, int order) {
    return "{\"id\":" + q(it.id) + ",\"방법\":" + (one ? "\"새\"" : "\"지금\"") + ",\"차례\":" + std::to_string(order) + ",\"호출\":" + std::to_string(d.calls) + ",\"성공\":" + (d.ok ? "true" : "false") + ",\"끝난 까닭\":" + q(d.ended) +
           ",\"준비 ms\":" + num(d.sent) + ",\"첫 글자\":" + num(d.first) + ",\"한국어 끝\":" + num(d.korean) + ",\"점검 끝\":" + num(d.checked) + ",\"일본어 첫 문장\":" + num(d.japanese) + ",\"첫 음성\":" + num(d.audio) +
           ",\"다 받음\":" + num(d.received) + ",\"전부 끝\":" + num(d.done) + ",\"검사\":" + q(d.guard) + ",\"일본어 꼴\":" + q(d.bad.empty() ? "읽을 수 있음" : d.bad) + ",\"조각\":" + std::to_string(d.pieces) + ",\"만든 조각\":" + std::to_string(d.made) +
           ",\"합성 실패\":" + q(d.synth) + ",\"첫 합성 ms\":" + num(d.synthMs) + ",\"Kokoro 첫 합성 ms\":" + num(d.lightMs) + ",\"받은 토큰\":" + std::to_string(d.out) + ",\"보낸 토큰\":" + std::to_string(d.in) + ",\"해석\":" + shown(d) + "}";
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
        Row& r = rows[i]; Side& d = one ? r.fresh : r.today; const int need = one ? 1 : 2;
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

    std::random_device dice; std::string pair, key, rest, raw, records; std::vector<double> wait, late, had, light;
    int within = 0, readable = 0, asked = 0, both = 0; double longest = -1;
    auto add = [](std::string& to, const std::string& one) { to += (to.empty() ? "" : ",\n") + one; };
    char line[256]; std::string table = "id\t한국어 끝→첫 음성(새)\t한국어 끝(새)\t한국어 끝(지금)\t보낸 때→첫 음성(새)\t보낸 때→첫 음성(지금)\t일본어 꼴(새)\n";
    for (size_t i = 0; i < items.size(); ++i) {
        const Row& r = rows[i]; const Side &n = r.fresh, &o = r.today;
        if (n.ran) { ++asked; add(raw, "{\"id\":" + q(items[i].id) + ",\"끝난 까닭\":" + q(n.ended) + ",\"답\":" + q(n.raw) + "}"); add(records, record(items[i], n, true, r.freshAt)); }
        if (o.ran) add(records, record(items[i], o, false, r.todayAt));
        if (n.ran && o.ran) {
            const bool freshFirst = dice() & 1;
            add(pair, "{\"id\":" + q(items[i].id) + ",\"가\":" + shown(freshFirst ? n : o) + ",\"나\":" + shown(freshFirst ? o : n) + "}");
            add(key, "{\"id\":" + q(items[i].id) + ",\"새 방법\":" + (freshFirst ? "\"가\"" : "\"나\"") + "}");
            if (n.korean >= 0 && o.korean >= 0 && n.ok && o.ok) { ++both; late.push_back(n.korean); had.push_back(o.korean); }
        } else if (n.ran) add(rest, "{\"id\":" + q(items[i].id) + ",\"답\":" + shown(n) + "}");
        if (!n.ran) continue;
        const double gap = n.audio >= 0 && n.korean >= 0 ? n.audio - n.korean : INFINITY;  // 음성을 만들지 못한 말은 끝없이 늦은 것으로 센다
        wait.push_back(gap); within += gap <= 1000; readable += n.bad.empty(); longest = (std::max)(longest, gap); if (n.lightMs >= 0) light.push_back(n.lightMs);
        std::snprintf(line, sizeof line, "%s\t%.0f\t%.0f\t%.0f\t%.0f\t%.0f\t", items[i].id.c_str(), gap, n.korean, o.korean, n.audio, o.audio);
        table += line + (n.bad.empty() ? std::string("읽을 수 있음") : n.bad) + "\n";
    }
    const std::string head = "{\"캐릭터 파일 sha256\":" + q(s.personaSha) + ",\"말\":[\n", tail = "\n]}\n";
    std::string shas; bool wrote = true;
    auto put = [&](const fs::path& at, const std::string& text) {
        std::ofstream f(s.out / at, std::ios::binary | std::ios::trunc); f << text; f.close(); wrote = wrote && f.good();
        shas += at.filename().u8string() + " sha256 " + shaOf(text) + "\n";
    };
    put(fs::path("for-b") / "pairs.json", head + pair + tail); put(fs::path("for-b") / "rest.json", head + rest + tail);
    put("key.json", "[\n" + key + "\n]\n"); put("raw.json", "[\n" + raw + "\n]\n"); put("records.json", "[\n" + records + "\n]\n");
    report = table;
    std::snprintf(line, sizeof line, "한국어 끝→첫 음성: 가운데값 %.0fms, 가장 긴 값 %.0fms, 1초 이하 %d/%d\n", median(wait), longest, within, asked); report += line;
    std::snprintf(line, sizeof line, "한국어 끝(같은 %d개): 새 %.0fms, 지금 %.0fms, 차이 %.0fms\n", both, median(late), median(had), median(late) - median(had)); report += line;
    std::snprintf(line, sizeof line, "바로 읽을 수 있는 일본어 %d/%d, Kokoro 첫 합성 가운데값 %.0fms(%zu개)\n모델 호출 %d회\n", readable, asked, median(light), light.size(), s.stream.calls); report += line;
    if (stopped) report += failed >= 3 ? "이어서 실패해 멈췄어.\n" : "호출 수가 모자라 멈췄어.\n";
    report += shas;
    std::ofstream(s.out / "summary.txt", std::ios::binary | std::ios::trunc) << report;
    return !wrote ? 4 : stopped ? 3 : 0;
}

}  // namespace measure
