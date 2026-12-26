#pragma once
// 대화 호출 하나에서 한국어 답을 먼저, 그 일본어를 맨 뒤에 받는다(Issue #158). 한국어 쪽이 끝나면 답을 바로 돌려주고, 일본어는 오는 대로 조각내 둔다.
// 일본어는 음성으로만 간다. 화면·대화 맥락·기억·/debug 에 넣지 않고, 그 안의 작업·기억·알림 줄은 하지도 저장하지도 않는다.
#include <chrono>
#include <condition_variable>
#include <deque>
#include <memory>
#include <mutex>
#include <thread>
#include "dubtext.hpp"
#include "persona.hpp"
#include "transport.hpp"

namespace onecall {

// 대화 요청에서 새 입력 앞에 더하는 글. 다른 지시(지문·기억·작업·알림·답변 언어·공통 경계)는 그대로 둔다. 말투 규칙은 번역 지시(kTranslateInstruction)를 줄인 것이고, 캐릭터의 dub 글과 이름 규칙은 그대로다.
// 이 글은 순서 0에서 실제 호출로 잰 것이다. 고치면 다시 재야 한다.
inline std::string instruction(const PersonaState& persona, const std::string& nameNote) {
    return "[일본어 더빙 — 답의 맨 끝에 붙이는 부분]\n"
           "먼저 한국어 답(지문, 대사, `[task:...]`·`[remind:...]`·`[mem:...]` 줄)을 이 지시가 없을 때와 똑같이 끝까지 쓴다. 준비하는 메모는 쓰지 않는다. 그다음 새 줄에 `[ja]`만 쓰고, 그 아래에 방금 쓴 대사를 일본어로 옮긴다.\n"
           "- 답의 언어, 길이, 형식, '맨 마지막 줄' 같은 규칙은 `[ja]` 앞에만 해당한다. `[ja]` 뒤는 앱이 소리로만 읽으니 그 부분을 언급하지 않는다.\n"
           "- 대사만 옮긴다. 다른 줄은 `[ja]` 앞에 제 형식 그대로 둔다. 알림 줄은 ` | 같은 뜻의 일본어`까지 그 줄에 쓴다. 대사 없이 작업 줄만 쓴 답에는 `[ja]`를 붙이지 않는다.\n"
           "- `[ja]` 뒤에서만 문장마다 맨 앞에 감정 하나를 붙인다: [normal] [angry] [happy] [sad] [shy] [soft](다정함). 애매하면 normal이다. 다른 괄호, 설명, 로마자, 한글, 이모지는 쓰지 않는다.\n"
           "- 뜻은 더하거나 빼지 않는다. 말투는 한국어 글의 부드러움이 아니라 아래 말투 설명을 세기 그대로 따라, 1인칭, 상대를 부르는 말, 어미, 문장 길이만 들어도 누구인지 알게 한다. 거친 사람은 질문과 다정한 말도 거칠게(んだよ, じゃねぇ, ！), 차분한 사람은 절제해서 말한다. 1인칭과 상대를 부르는 말은 한국어에 없어도 자연스러우면 넣는다. "
           "설명에 없으면 だよ·だね·かな 같은 흔한 어미를 피하고, 정해진 상황의 입버릇은 그 상황에만 쓴다." +
           (persona.dub.empty() ? std::string() : "\n\n" + persona.dub) + (nameNote.empty() ? std::string() : "\n\n" + nameNote) +
           "\n\n대사가 있으면 답이 아무리 길어도 끝에 `[ja]`와 대사 전체의 일본어를 빠뜨리지 않는다.";
}

// 공급자의 응답을 읽는 법. end 는 한 덩이의 끝("\n\n" 또는 "\n"), read 는 덩이 하나에서 새로 온 글과 메타를 꺼낸다. Failed 면 error 는 사용자에게 보일 이유다
enum class Got { More, Done, Failed };
struct Wire { std::string end; std::function<Got(const std::string& block, std::string& delta, ResponseMeta& meta, std::string& error)> read; };

// 문장마다 보이고 말하는 답을 가르는 쪽(sentences.hpp, Issue #168). Voice 가 자기 잠금 안에서 부른다.
struct Sentences {
    std::function<void(const std::string& text)> onShow;      // 점검을 지나 화면에 이을 글(앞 문장과의 사이까지)
    std::function<void(const dubtext::Part& part)> onSpeak;   // 음성으로 만들 조각. 화면에 이미 보인 문장의 것이다
    virtual ~Sentences() = default;
    virtual void feed(const std::string& delta) = 0;
    virtual void finish(bool whole) = 0;
    virtual bool stopped() const = 0;     // 점검에 걸렸다. 더 받지 않는다
    virtual std::string rest() const = 0; // 보였지만 온 일본어로 읽지 못한 글
};

// 응답 하나. 만들면 뒤 스레드가 받기 시작하고, 버리면 연결을 끊고 그 스레드가 끝나기를 기다린다. send 가 쓰는 전송 계층은 이 객체보다 오래 있어야 한다.
class Voice {
public:
    struct Answer { bool ok = false; HttpResponse res; std::string text, error; ResponseMeta meta; };  // ok 가 아니면 res 나 error 가 이유다

    // sentences 를 주면 문장마다 받는다: shown() 과 whole() 로 읽고, 일본어 조각은 그대로 next() 로 읽는다. 끝나면 seal() 을 불러야 한다
    Voice(std::function<HttpResponse(Flow&)> send, Wire wire, std::shared_ptr<Sentences> sentences = {}) : s_(std::make_shared<State>()) {
        s_->wire = std::move(wire); s_->live = std::move(sentences);
        if (s_->live) { s_->live->onShow = [s = s_.get()](const std::string& t) { s->shows.push_back(t); }; s_->live->onSpeak = [s = s_.get()](const dubtext::Part& p) { s->ready.push_back(p); }; }
        s_->flow.onData = [s = s_.get()](int status, const std::string& bytes) { s->data(status, bytes); };
        worker_ = std::thread([s = s_, send = std::move(send)] {
            HttpResponse r; r.err = HttpResponse::Err::Connect;
            try { r = send(s->flow); } catch (const std::exception&) {}
            s->close(std::move(r));
        });
    }
    ~Voice() { halt(); worker_.join(); }
    Voice(const Voice&) = delete; Voice& operator=(const Voice&) = delete;

    // 한국어 쪽이 정해질 때까지 기다린다: `[ja]` 줄이 왔거나 응답이 끝났다. 그 전에 끊기면 실패다(받던 답은 보이지 않는다)
    Answer answer() {
        std::unique_lock<std::mutex> lk(s_->m);
        s_->cv.wait(lk, [&] { return s_->split.marked || s_->over(); });
        Answer a; a.meta = s_->meta; a.res = s_->res; a.error = s_->error;
        a.ok = s_->split.marked || s_->completed;
        if (a.ok) { a.text = s_->split.korean; a.meta.contentLen = a.text.size(); }
        return a;
    }
    // 문장마다 받기: 다음에 보일 글을 기다린다. 더 없으면 false(끝, 끊김, 점검에 걸림, 중단)
    bool shown(std::string& text) {
        std::unique_lock<std::mutex> lk(s_->m); s_->cv.wait(lk, [&] { return !s_->shows.empty() || s_->over(); });
        if (s_->shows.empty()) return false;
        text = std::move(s_->shows.front()); s_->shows.pop_front(); return true;
    }
    // shown() 이 false 를 준 뒤: 답이 끝까지 왔으면 ok 다. 길이 한도에서 끝난 답도 아니다. text 는 비어 있다
    Answer whole() const { std::lock_guard<std::mutex> lk(s_->m); Answer a; a.res = s_->res; a.error = s_->error; a.meta = s_->meta; a.ok = s_->completed && !s_->dropped && s_->meta.doneReason != "length"; return a; }
    bool live() const { return s_->live != nullptr; }
    bool halted() const { std::lock_guard<std::mutex> lk(s_->m); return s_->dropped; }
    // 답 뒤에 앱이 이은 문장까지 정해졌다. 그때부터 rest() 가 따로 번역할 글을 안다
    void seal(const std::string& tail) { std::lock_guard<std::mutex> lk(s_->m); s_->tail = tail; s_->sealed = true; s_->cv.notify_all(); }
    std::string rest() {
        std::unique_lock<std::mutex> lk(s_->m); s_->cv.wait(lk, [&] { return s_->dropped || (s_->sealed && s_->over()); });
        if (s_->dropped) return {};
        const std::string left = s_->live->rest(); return left + (left.empty() || s_->tail.empty() ? "" : "\n") + s_->tail;
    }
    bool marked() const { std::lock_guard<std::mutex> lk(s_->m); return s_->split.marked; }

    std::string said;  // 이 일본어가 옮긴 대사. 화면에 보인 대사와 다르면 읽지 않는다(Dub::offer)

    // 소리를 내기 전: 첫 조각이 올 때까지 기다린다. 일본어가 없거나, 잘못됐거나, 이미 끊긴 것을 알면 false 다(번역을 부른다)
    bool ready() { std::unique_lock<std::mutex> lk(s_->m); s_->wait(lk); return !s_->ready.empty() && !s_->spoiled(); }
    bool spoiled() const { std::lock_guard<std::mutex> lk(s_->m); return s_->spoiled(); }
    // 다음 조각을 기다린다. 더 읽을 것이 없으면 false(소리를 낸 뒤에는 잘못된 조각이나 끊긴 자리에서 조용히 끝난다)
    bool next(dubtext::Part& p) {
        std::unique_lock<std::mutex> lk(s_->m); s_->wait(lk);
        if (s_->ready.empty()) return false;
        p = std::move(s_->ready.front()); s_->ready.pop_front(); return true;
    }
    // 그만 받고 남은 일본어를 버린다. 기다리지 않는다
    void halt() { std::lock_guard<std::mutex> lk(s_->m); s_->flow.stop = true; s_->dropped = true; s_->ready.clear(); s_->shows.clear(); s_->cv.notify_all(); }
    // 응답이 끝나면 토큰 수가 든 메타로 한 번 부른다. 이미 끝났으면 바로 부른다(중간에 버렸으면 수는 모름이다)
    void whenDone(std::function<void(const ResponseMeta&)> fn) {
        ResponseMeta meta;
        { std::lock_guard<std::mutex> lk(s_->m); if (!s_->ended) { s_->done = std::move(fn); return; } meta = s_->meta; }
        fn(meta);
    }

private:
    struct State {
        mutable std::mutex m; std::condition_variable cv; Flow flow; Wire wire; HttpResponse res; std::string error; ResponseMeta meta;
        dubtext::Splitter split; std::deque<dubtext::Part> ready; std::shared_ptr<Sentences> live; std::deque<std::string> shows; std::string tail; bool sealed = false;
        bool completed = false, failed = false, ended = false, dropped = false, bad = false, first = true;
        std::function<void(const ResponseMeta&)> done;

        bool over() const { return completed || failed || ended || dropped; }
        bool spoiled() const { return bad || dropped || (over() && (!completed || meta.doneReason == "length")); }  // 끝까지 오지 못한 일본어도 소리를 내기 전에는 쓰지 않는다
        void wait(std::unique_lock<std::mutex>& lk) { cv.wait(lk, [&] { return !ready.empty() || bad || over(); }); }

        void data(int status, const std::string& bytes) {
            std::lock_guard<std::mutex> lk(m);
            if (status != 200 || dropped || completed || failed) return;
            for (const char c : bytes) if (c != '\r') buffer_ += c;  // JSON 문자열 안의 줄바꿈은 이스케이프돼 온다
            for (size_t at; !completed && !failed && (at = buffer_.find(wire.end)) != std::string::npos;) { const std::string block = buffer_.substr(0, at + wire.end.size()); buffer_.erase(0, block.size()); take(block); }
            cv.notify_all();
        }
        void close(HttpResponse r) {
            std::function<void(const ResponseMeta&)> fn; ResponseMeta last;
            {
                std::lock_guard<std::mutex> lk(m);
                if (r.err == HttpResponse::Err::None && r.status == 200 && !over() && !buffer_.empty()) take(buffer_);  // 끝 표시 없이 온 마지막 덩이
                if (!completed && !failed) cut();
                res = std::move(r); ended = true; fn = std::move(done); last = meta;
                cv.notify_all();
            }
            if (fn) fn(last);
        }
        void take(const std::string& block) {
            std::string delta; const Got got = wire.read(block, delta, meta, error);
            if (!delta.empty()) { flow.begun = true; add(delta); }
            if (live && live->stopped()) { failed = flow.stop = true; return; }  // 점검에 걸렸다: 연결을 끊는다. 앞 문장의 일본어는 끝까지 읽는다
            if (got == Got::Failed) { cut(); failed = true; }  // 이미 온 온전한 일본어 문장을 넘긴 뒤에 끝을 알린다(Issue #168)
            if (got != Got::Done) return;
            completed = true;
            if (live) { live->finish(meta.doneReason != "length"); return; }
            split.finish();
            if (!split.marked) return;
            push(pieces_.feed(address_.feed(clean_.finish()) + address_.finish(), meta.doneReason != "length"));
            if (meta.doneReason == "length") push(pieces_.stop());
        }
        void cut() {  // 끊겼다: 온전한 문장까지만
            if (dropped) return;
            if (live) { if (!live->stopped()) live->finish(false); } else if (split.marked) push(pieces_.stop(address_.feed(clean_.finish()) + address_.cut()));
        }
        void add(const std::string& delta) {
            if (live) { live->feed(delta); return; }
            const bool before = split.marked; const size_t had = split.japanese.size();
            split.feed(delta);
            if (split.marked) push(pieces_.feed(address_.feed(clean_.feed(split.japanese.substr(before ? had : 0)))));
        }
        void push(std::vector<dubtext::Part> v) {
            for (auto& p : v) {
                if (bad || dropped) return;
                if (dubtext::wrong(p.text, first)) { bad = true; return; }  // 이 조각부터는 읽지 않는다
                first = false; ready.push_back(std::move(p));
            }
        }
        std::string buffer_; dubtext::Unmark clean_; dubtext::Addresses address_; dubtext::Pieces pieces_;
    };
    const std::shared_ptr<State> s_;
    std::thread worker_;
};

}  // namespace onecall
