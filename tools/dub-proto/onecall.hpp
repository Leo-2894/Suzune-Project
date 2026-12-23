#pragma once
// 시제품(Issue #158 순서 0, 머지하지 않음): 대화 호출 하나에서 한국어 답을 먼저, 일본어를 맨 뒤에 받아 첫 문장이 오면 바로 음성을 만든다.
// 제품의 공급자(chatgpt::Provider)는 그대로 쓴다. 전송 계층(Stream)만 바꿔, 한국어 쪽이 끝나는 순간 그 부분만 완성된 응답처럼 돌려준다. 줄 떼기와 답 점검은 제품의 함수가 한국어 쪽에만 한다.
#include <chrono>
#include <condition_variable>
#include <deque>
#include <thread>
#include "../../src/chatgpt.hpp"
#include "../../src/dub.hpp"

namespace onecall {

using Clock = std::chrono::steady_clock;

// ---- 지시 ----
// 제품이 이미 붙이는 지시(지문·기억·작업·알림·답변 언어·공통 경계)는 그대로 두고, 이 글만 새 입력 앞에 더한다. 말투 규칙은 지금의 번역 지시에서 그대로 잘라 쓴다.
inline std::string instruction(const PersonaState& persona, const std::string& nameNote) {
    const std::string all = kTranslateInstruction, style = all.substr(all.find("If a description of the speaker's voice follows"));
    return "[일본어 더빙 — 답의 맨 끝에 붙이는 부분]\n"
           "먼저 다른 모든 지시대로 한국어 답을 끝까지 쓴다. 지문 줄, 대사, `[task:...]`·`[remind:...]`·`[mem:...]` 줄이 모두 이 부분에 들어간다. 그다음 새 줄에 `[ja]`만 쓰고, 그다음 줄부터 방금 쓴 대사를 일본어로 옮겨 쓴다.\n"
           "- 답의 언어, 줄 수, 문장 수, 출력 형식, '맨 마지막 줄' 같은 규칙과 사용자가 정한 형식은 모두 `[ja]` 앞의 한국어 부분에만 해당한다. 한국어 부분은 이 지시가 없을 때와 똑같이 쓴다.\n"
           "- `[ja]` 뒤는 앱이 음성으로만 읽고 사용자에게 보이지 않는다. 그 앞에서 일본어 부분을 쓴다고 말하지 않는다.\n"
           "- 대사만 빠짐없이 옮긴다. 지문 줄과 `[task:...]`·`[remind:...]`·`[mem:...]` 줄은 옮기지 않고, `[ja]` 뒤에 쓰지도 않는다. 대사가 없으면 `[ja]`도 쓰지 않는다.\n"
           "아래 영어 규칙은 `[ja]` 뒤에만 해당한다. the source 와 the text 는 방금 쓴 한국어 대사다.\n" +
           style + (persona.dub.empty() ? std::string() : "\n\n" + persona.dub) + (nameNote.empty() ? std::string() : "\n\n" + nameNote);
}

// ---- 답 가르기 ----
inline bool hasKana(const std::string& s) {  // 히라가나·가타카나(3040~30FF)
    for (size_t i = 0; i + 1 < s.size(); ++i) if (static_cast<unsigned char>(s[i]) == 0xE3 && static_cast<unsigned char>(s[i + 1]) >= 0x81 && static_cast<unsigned char>(s[i + 1]) <= 0x83) return true;
    return false;
}
inline std::string lower(std::string s) { for (char& c : s) if (c >= 'A' && c <= 'Z') c = static_cast<char>(c + 32); return s; }

// 오는 대로 넣으면 `[ja]` 줄 앞은 한국어 답, 뒤는 일본어로 가른다. 글이 어디서 나뉘어 와도 같다.
// shortcut: 줄 맨 앞의 `[ja]`는 코드 안에 있어도 표시로 본다. 답에 설정 파일 글이 그렇게 나오는 일이 생기면 코드 울타리를 본다
class Splitter {
public:
    bool marked = false, stray = false; std::string korean, japanese;  // korean 은 표시를 만났거나 finish 한 뒤에 정해진다. stray: 틀린 표시 뒤의 일본어를 답에서 뺐다
    void feed(const std::string& d) {
        if (marked) { japanese += d; return; }
        text_ += d;
        for (;;) {
            const size_t p = text_.find_first_not_of(" \t\r", line_);
            if (p != npos && lower(text_.substr(p, 4)) == "[ja]") { marked = true; korean = trimEnd(text_.substr(0, line_)); japanese = text_.substr(p + 4); return; }
            const size_t nl = text_.find('\n', line_);
            if (nl == npos) return;
            line_ = nl + 1;
        }
    }
    // 끝까지 표시가 없었다. 틀린 표시(`[일본어]`, 표시 없이 온 감정 표시 등)로 시작해 끝까지 일본어뿐인 뒷부분은 답이 아니다. 그 일본어는 쓰지 않는다
    // shortcut: 아무 표시 없이 일본어 줄만 붙으면 답에 든 일본어("이렇게 말해.\nありがとう")와 가를 수 없어 답에 남는다
    void finish() {
        if (marked) return;
        korean = text_;
        for (size_t at = text_.find('\n'); at != npos; at = text_.find('\n', at + 1)) {
            const std::string rest = lower(text_.substr(at + 1)); size_t p = 0; bool open = false;
            for (bool more = true; more;) {  // 앞의 꾸밈: 빈칸, 별표, 여는 괄호
                more = false;
                for (const char* m : {" ", "*", "#", "`", "[", "(", "<", "【", "［", "＜", "（"}) if (rest.compare(p, std::strlen(m), m) == 0) { p += std::strlen(m); more = true; open = open || !std::strchr(" *#`", m[0]); }
            }
            size_t word = 0;
            for (const char* w : {"japanese", "jpn", "ja", "jp", "일본어", "日本語"}) if (!word && rest.compare(p, std::strlen(w), w) == 0) word = std::strlen(w);
            if (open) for (const char* w : {"normal", "angry", "happy", "sad", "shy", "soft"}) if (!word && rest.compare(p, std::strlen(w), w) == 0) word = std::strlen(w);
            if (!word || (p + word < rest.size() && rest[p + word] >= 'a' && rest[p + word] <= 'z')) continue;
            const std::string after = rest.substr(p + word), before = trimEnd(text_.substr(0, at));
            if (hasKana(after) && !dubtext::hasHangul(after) && !before.empty()) { korean = before; stray = true; return; }
        }
    }
private:
    static constexpr size_t npos = std::string::npos;
    static std::string trimEnd(const std::string& s) { const size_t b = s.find_last_not_of(" \t\r\n"); return b == npos ? std::string() : s.substr(0, b + 1); }
    std::string text_; size_t line_ = 0;  // 아직 보지 않은 줄의 시작
};

// ---- 일본어를 오는 대로 조각내기 ----
// 문장이 끝났고 그 뒤 글자가 왔을 때 내보낸다. 나누는 규칙과 감정 표시는 제품의 dubtext::tagged 다. 맨 처음 조각만 긴 문장의 첫 쉼표에서 미리 자른다(제품과 같은 규칙).
// 글자가 문장 중간에서 나뉘어 와도 문장이 다 모인 뒤에만 나가므로, 이름은 언제나 온전한 채로 가나 바꾸기(Speaker)를 거친다.
class Pieces {
public:
    std::vector<dubtext::Part> feed(const std::string& d, bool last = false) {
        rest_ += d;
        std::vector<dubtext::Part> out;
        if (last) { out = tagged(rest_); rest_.clear(); return out; }
        for (size_t i = 0; i < rest_.size();) {
            size_t n = ender(i);
            if (!n) { ++i; continue; }
            while (i < rest_.size() && (n = ender(i)) != 0) i += n;
            if (i >= rest_.size()) break;  // 부호가 더 올 수 있다
            const std::vector<dubtext::Part> done = tagged(rest_.substr(0, i));
            size_t letters = 0; for (const auto& p : done) letters += dubtext::letters(p.text);
            if (letters < 6) continue;  // 짧은 말은 다음 문장에 붙인다
            for (const auto& p : done) out.push_back(p);
            emotion_ = done.back().emotion; rest_.erase(0, i); i = 0;
        }
        if (first_ && out.empty()) {
            const size_t open = (std::max)(rest_.rfind('[') + 1, rest_.rfind("［") + 1), close = (std::max)(rest_.rfind(']') + 1, rest_.rfind("］") + 1);
            const std::string seen = open > close ? rest_.substr(0, open - 1) : rest_;  // 덜 온 감정 표시는 글로 세지 않는다
            const std::vector<dubtext::Part> now = tagged(seen);
            if (now.size() > 1 && now[0].text.size() > 3 && now[0].text.compare(now[0].text.size() - 3, 3, "、") == 0)
                for (size_t c = seen.find("、"); c != std::string::npos; c = seen.find("、", c + 3)) {
                    const std::vector<dubtext::Part> head = tagged(seen.substr(0, c + 3));
                    if (head.size() != 1 || head[0].text != now[0].text) continue;
                    out = head; emotion_ = head[0].emotion; rest_.erase(0, c + 3); break;
                }
        }
        first_ = first_ && out.empty();
        return out;
    }
private:
    std::vector<dubtext::Part> tagged(const std::string& s) const { return dubtext::tagged("[" + emotion_ + "]" + s); }
    size_t ender(size_t i) const { for (const char* e : {"!", "?", "\n", "。", "！", "？", "…"}) if (rest_.compare(i, std::strlen(e), e) == 0) return std::strlen(e); return 0; }
    std::string rest_, emotion_ = "normal"; bool first_ = true;
};

// 읽으면 안 되는 일본어인가: 한글이 남았거나 앱이 쓰는 줄이 섞였다. 이 줄들은 떼어 버릴 뿐 하지도 저장하지도 않는다
inline const char* unreadable(const std::string& ja) {
    if (dubtext::hasHangul(ja)) return "한글이 섞임";
    ChatResult r{true, ja}; splitMemory(r);
    if (r.text != ja || ja.find("[scene:") != std::string::npos) return "앱의 줄이 섞임";
    return nullptr;
}

// ---- 전송 ----
// 응답 요청 하나의 기록. 시각은 mark 부터의 ms 이고 없으면 음수다
struct Call {
    bool one = false; Clock::time_point mark;
    std::string request, raw; std::vector<std::pair<double, size_t>> chunks;  // 보낸 본문, 받은 그대로, (때, 바이트)
    double sent = -1, first = -1, korean = -1, japanese = -1, end = -1;
    Splitter split; ResponseMeta meta; chatgpt::Fail fail; std::string text;  // text 는 모델이 낸 글 전부
    bool completed = false, ended = false, discarded = false; HttpResponse res;
    std::deque<dubtext::Part> ready;
    std::mutex m; std::condition_variable cv;

    double now() const { return std::chrono::duration<double, std::milli>(Clock::now() - mark).count(); }
    void data(int status, const std::string& bytes) {
        std::lock_guard<std::mutex> lk(m);
        raw += bytes; chunks.emplace_back(now(), bytes.size());
        if (status != 200) return;
        buffer_ += bytes;
        for (;;) {  // 다 온 이벤트만 제품의 readStream 으로 읽는다. UTF-8 글자나 이벤트가 어디서 나뉘어도 여기서 이어진다
            const size_t a = buffer_.find("\n\n"), b = buffer_.find("\r\n\r\n");
            const size_t stop = (std::min)(a == npos ? npos : a + 2, b == npos ? npos : b + 4);
            if (stop == npos) break;
            const std::string block = buffer_.substr(0, stop); buffer_.erase(0, stop);
            std::string delta; chatgpt::Fail f;
            if (chatgpt::readStream(block, status, delta, meta, f)) completed = true;
            else if (f.reason != "stream_incomplete") fail = f;
            delta = chatgpt::printable(delta);
            if (!delta.empty()) { if (first < 0) first = now(); add(delta); }
            if (completed && one) { split.finish(); if (korean < 0) korean = now(); if (split.marked) push(pieces_.feed("", true)); }
        }
        cv.notify_all();
    }
    void close(HttpResponse r) {
        std::lock_guard<std::mutex> lk(m);
        res = std::move(r); ended = true; end = now(); if (!one) korean = end;
        cv.notify_all();
    }
    bool failed() const { return res.err != HttpResponse::Err::None || res.status != 200 || !completed; }
    std::string why() const {  // 끝난 까닭
        using E = HttpResponse::Err;
        if (completed) return "완료 신호";
        if (!fail.reason.empty()) return fail.reason + (fail.code.empty() ? "" : " " + fail.code);
        if (res.err == E::Timeout) return "시간 초과";
        if (res.err == E::Connect) return raw.empty() ? "연결 실패" : "중간에 끊김";
        return res.status != 200 ? "HTTP " + std::to_string(res.status) : "중간에 끊김";
    }
private:
    static constexpr size_t npos = std::string::npos;
    void add(const std::string& delta) {
        text += delta;
        if (!one) return;
        const bool before = split.marked; const size_t had = split.japanese.size();
        split.feed(delta);
        if (!split.marked) return;
        if (!before) korean = now();
        push(pieces_.feed(split.japanese.substr(before ? had : 0)));
    }
    void push(std::vector<dubtext::Part> v) { if (!v.empty() && japanese < 0) japanese = now(); for (auto& p : v) ready.push_back(std::move(p)); }
    std::string buffer_; Pieces pieces_;
};

// 응답 주소로 가는 요청만 오는 대로 읽는다. 나머지(토큰 갱신)는 제품의 전송 계층으로 그대로 보낸다.
class Stream : public chatgpt::Web {
public:
    explicit Stream(std::string responses) : responses_(std::move(responses)) {}
    ~Stream() override { settle(); }
    std::shared_ptr<Call> call; int calls = 0, streak = 0; bool blocked = false;  // streak: 이어서 실패한 수. blocked: 허락한 수를 넘는 요청을 막았다

    // 다음 요청 한 번만 허락한다. 답 점검의 다시 받기(두 번째 요청)는 보내지 않고 막는다: 잰 수가 정한 호출 수를 넘지 않게
    void allow(bool one, Clock::time_point mark) { settle(); call.reset(); one_ = one; mark_ = mark; left_ = 1; blocked = false; }

    HttpResponse send(const std::string& method, const std::string& url, const std::string& headers, const std::string& body) override {
        if (url != responses_) return chatgpt::WinHttpWeb().send(method, url, headers, body);
        HttpResponse no; no.err = HttpResponse::Err::Connect;
        if (left_ <= 0) { blocked = true; if (call) { std::lock_guard<std::mutex> lk(call->m); call->discarded = true; call->ready.clear(); } return no; }
        --left_; ++calls;
        const auto c = call = std::make_shared<Call>(); c->one = one_; c->mark = mark_; c->request = body; c->sent = c->now();
        worker_ = std::thread([c, method, url, headers, body] {
            chatgpt::WinHttpWeb w; w.onData = [c](int status, const std::string& bytes) { c->data(status, bytes); };
            c->close(w.send(method, url, headers, body));
        });
        std::unique_lock<std::mutex> lk(c->m);
        c->cv.wait(lk, [&] { return c->ended || (c->one && c->split.marked); });
        if (!c->one || (!c->split.marked && (!c->completed || !c->split.stray))) return c->res;
        HttpResponse ok; ok.status = 200;  // 한국어 쪽만 담은 완성된 응답. 토큰 수는 끝난 뒤 call->meta 에 있다
        ok.body = "data: {\"type\":\"response.output_text.delta\",\"delta\":\"" + jsonEscape(c->split.korean) + "\"}\n\ndata: {\"type\":\"response.completed\"}\n\n";
        return ok;
    }
    // 다음 일본어 조각을 기다린다. 더 올 것이 없으면 false
    bool next(dubtext::Part& p) {
        const auto c = call; if (!c) return false;
        std::unique_lock<std::mutex> lk(c->m);
        c->cv.wait(lk, [&] { return !c->ready.empty() || c->ended || c->completed || c->discarded; });
        if (c->discarded || c->ready.empty()) return false;
        p = std::move(c->ready.front()); c->ready.pop_front(); return true;
    }
    void settle() {  // 응답이 끝까지 올 때까지 기다린다
        if (!worker_.joinable()) return;
        worker_.join(); streak = call->failed() ? streak + 1 : 0;
    }
private:
    std::string responses_; std::thread worker_; bool one_ = false; int left_ = 0; Clock::time_point mark_;
};

}  // namespace onecall
