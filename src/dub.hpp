#pragma once
// 일본어 더빙의 순수 로직: 답변 번호와 취소, 번역 한 번, 번역 검사, 문장 나누기. 합성기는 주입한다(제품은 kokoro.hpp, 검사는 가짜).
// 한국어 답변과 일본어 문장은 메모리에만 두고, 합성을 요청했거나 취소되면 바로 버린다.
#include <atomic>
#include <chrono>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <vector>
#include "chat.hpp"

struct SynthResult {
    enum class Err { None, Cancelled, Missing, Timeout, Failed } err = Err::None;
    std::string wav;     // 성공이면 WAV 파일 내용
    std::string detail;  // 실패 이유(화면 문구 뒤에 붙는다. 문장 원문은 담지 않는다)
};

struct Synth {
    virtual ~Synth() = default;
    virtual std::string unavailable() = 0;  // 합성할 수 있으면 빈 문자열, 아니면 이유
    // stale 이 true 를 돌려주면 이미 취소된 요청이라 합성하지 않는다.
    virtual SynthResult synthesize(const std::string& japanese, const std::function<bool()>& stale) = 0;
    // 감정(Issue #117: normal·angry·happy·sad·shy·soft)에 맞춰 읽는다. 감정을 다루지 않는 합성기는 그냥 읽는다
    virtual SynthResult speakAs(const std::string& japanese, const std::string&, const std::function<bool()>& stale) { return synthesize(japanese, stale); }
    virtual void retry() {}  // 연속 실패로 껐던 것을 다시 켠다(/dubOn)
    virtual void warm() {}   // 첫 합성 전에 미리 준비한다(오래 걸릴 수 있어 뒤에서 부른다)
};

// ms 는 번역 호출·조각 합성에 걸린 시간(/debug 용). 하지 않았으면 -1. live 는 일본어가 아직 오는 중이라 조각 수를 모른다는 뜻이다
struct DubParts { bool ok = false, cancelled = false; size_t parts = 0; std::string error; long long ms = -1; bool live = false; };
struct DubAudio { bool ok = false, cancelled = false; std::string wav, error; long long ms = -1, translateMs = -1; };  // translateMs: 첫 소리를 내려다 번역을 부른 시간

inline long long msSince(std::chrono::steady_clock::time_point start) { return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - start).count(); }

// 답변 하나의 더빙 상태. 새 입력·중단·/reset·/dubOff 는 cancel() 로 번호를 올려 이전 요청과 늦은 결과를 버린다.
// 일본어는 셋 가운데 하나로 온다: 답과 한 호출로(voice_, Issue #158), 앱의 고정 문장에 붙은 것(parts_), 따로 번역한 것(parts_).
// 연결마다 스레드라 잠금을 쓰고, 번역·합성을 하거나 일본어를 기다리는 동안에는 잠그지 않는다.
class Dub {
public:
    std::atomic<bool> on{true};     // /dubOn·/dubOff (기본 켜짐)
    std::shared_ptr<Synth> synth;   // 비어 있으면 더빙이 없는 실행. 서버 시작 전에 한 번 넣는다

    bool ready() const { return on && synth && synth->unavailable().empty(); }  // 지금 답을 읽을 수 있는가
    void warm() { if (ready()) synth->warm(); }  // 꺼짐·런타임 없음에서는 켜지 않는다

    // only 를 주면 그 번호가 아직 살아 있을 때만 새 번호를 준다. 그 사이에 취소됐으면 아무것도 건드리지 않고 0 이다
    unsigned cancel(unsigned only = 0) {
        std::shared_ptr<onecall::Voice> old, live;  // 끊기를 기다리는 일은 잠금 밖에서 한다
        std::lock_guard<std::mutex> lk(m_);
        if (only && only != current_) return 0;
        old.swap(voice_); if (old) old->halt();
        if ((live = live_.lock())) live->halt();  // 문장마다 받던 답은 화면의 글도 거기서 멈춘다
        live_.reset();
        korean_.clear(); parts_.clear(); again_ = nullptr; next_ = base_ = 0;
        return ++current_;
    }

    bool holds(unsigned ticket) { std::lock_guard<std::mutex> lk(m_); return ticket == current_; }  // 그 사이에 새 입력이나 중단이 없었는가

    // 성공한 모델 답변의 더빙을 예약한다. ticket 은 그 입력에서 부른 cancel() 값이라, 그 사이에 취소됐으면 예약하지 않는다.
    // voice 는 답과 한 호출로 온 일본어다. 그것이 옮긴 대사가 korean(화면에 보일 대사)과 다르면 쓰지 않는다. fixed 는 앱의 고정 문장에 붙은 일본어다.
    void offer(unsigned ticket, const std::string& korean, unsigned& id, std::string& note, const std::shared_ptr<onecall::Voice>& voice = {}, const std::string& fixed = {}) {
        if (!on || !synth) return;
        const std::string why = synth->unavailable();
        if (!why.empty()) { note = "음성 없음: " + why; return; }  // 번역 호출도 하지 않는다
        std::lock_guard<std::mutex> lk(m_);
        if (ticket != current_) return;
        korean_ = korean; id = ticket;
        if (voice && voice->said == korean) voice_ = voice;
        parts_ = dubtext::tagged(fixed);
    }

    // 문장마다 받는 답(Issue #168). follow: 받기 시작했다. 취소되면 이것도 멈춘다. offerLive: 첫 문장이 보였다. 그 일본어를 오는 대로 읽는다
    void follow(unsigned ticket, const std::shared_ptr<onecall::Voice>& voice) {
        std::lock_guard<std::mutex> lk(m_);
        if (ticket != current_) voice->halt(); else live_ = voice;
    }
    void offerLive(unsigned ticket, unsigned& id) {
        std::lock_guard<std::mutex> lk(m_);
        if (!on || !synth || ticket != current_) return;
        if ((voice_ = live_.lock())) id = ticket;
    }

    // 읽을 일본어를 준비한다. 답과 함께 온 일본어가 있으면 첫 조각을 기다리고, 없거나 잘못됐으면 번역을 부른다. 번역은 답변당 많아야 한 번이다(자동 재시도 없음).
    // count 는 성공한 모델 호출의 토큰을 센다(검사에서 버려져도 사용량은 생겼다).
    DubParts translate(unsigned id, ChatProvider& provider, const std::function<void(const ResponseMeta&)>& count) {
        DubParts out;
        std::string korean; std::shared_ptr<onecall::Voice> voice;
        {
            std::lock_guard<std::mutex> lk(m_);
            if (id == current_ && voice_ && voice_->live()) {  // 답이 아직 오는 중일 수 있다. 읽지 못한 문장은 audio 가 번역을 부른다
                again_ = [&provider](const std::string& rest) { return provider.translate(rest); }; count_ = count;
                out.ok = out.live = true; return out;
            }
            if (id == current_) korean.swap(korean_);
            if (!korean.empty() && on && synth) {
                voice = voice_;
                if (!parts_.empty()) { out.ok = true; out.parts = parts_.size(); return out; }
                again_ = [&provider](const std::string& rest) { return provider.translate(rest); }; count_ = count;
            }
        }
        if (korean.empty() || !on || !synth) { out.cancelled = true; return out; }
        const std::string why = synth->unavailable();
        if (!why.empty()) { out.error = "음성 없음: " + why; return out; }
        if (voice && voice->ready()) { out.ok = out.live = true; return out; }
        return byCall(id, korean);
    }

    // 합성을 기다리는 일본어 조각. 개발용 확인(Issue #107)만 읽는다
    std::vector<std::string> pending() { std::lock_guard<std::mutex> lk(m_); std::vector<std::string> out; for (const auto& p : parts_) out.push_back(p.text); return out; }

    // 조각 하나를 합성한다. 조각마다 한 번만, 답과 함께 오는 일본어는 차례대로 요청할 수 있다. 읽을 조각이 더 없으면 cancelled 다.
    DubAudio audio(unsigned id, size_t index) {
        DubAudio out;
        dubtext::Part part; std::shared_ptr<onecall::Voice> voice;
        {
            std::lock_guard<std::mutex> lk(m_);
            if (id != current_ || !on || !synth) { out.cancelled = true; return out; }
            if (voice_ && index == next_) { voice = voice_; ++next_; }
            else if (!voice_ && index >= base_ && index - base_ < parts_.size()) part.text.swap(parts_[index - base_].text), part.emotion = parts_[index - base_].emotion;
        }
        if (voice && voice->live()) {  // 온 일본어를 다 읽었으면 읽지 못한 문장과 앱이 이은 문장을 한 번에 번역해 이어 읽는다. 이미 읽은 문장은 다시 읽지 않는다
            if (!voice->next(part)) {
                const std::string rest = voice->rest(); voice.reset();
                if (rest.empty()) { out.cancelled = true; return out; }
                const DubParts t = byCall(id, rest, index); out.translateMs = t.ms;
                if (!t.ok) { out.cancelled = t.cancelled; out.error = t.error; return out; }
                std::lock_guard<std::mutex> lk(m_);
                if (id != current_) { out.cancelled = true; return out; }
                part.text.swap(parts_[0].text); part.emotion = parts_[0].emotion;
            }
            speak(id, part, out); return out;
        }
        // 소리를 내기 전에 일본어가 잘못됐거나 끊긴 것을 알면 버리고 번역을 한 번 부른다. 소리를 낸 뒤에는 다시 읽지 않고, 읽을 수 있는 데서 끝낸다(결정 7992793337 ②)
        const auto instead = [&] {
            const std::string korean = voice->said; voice.reset(); part = {};
            const DubParts t = byCall(id, korean); out.translateMs = t.ms;
            if (!t.ok) { out.cancelled = t.cancelled; out.error = t.error; return false; }
            std::lock_guard<std::mutex> lk(m_);
            if (id != current_) { out.cancelled = true; return false; }
            part.text.swap(parts_[0].text); part.emotion = parts_[0].emotion; return true;
        };
        if (voice && !(index ? voice->next(part) : voice->ready() && voice->next(part))) { if (index) { out.cancelled = true; return out; } if (!instead()) return out; }
        if (part.text.empty()) { out.cancelled = true; return out; }
        speak(id, part, out);
        if (voice && !index && !out.cancelled && voice->spoiled() && instead()) speak(id, part, out);  // 만드는 사이에 알았다. 아직 내보내지 않았다
        return out;
    }

private:
    void speak(unsigned id, const dubtext::Part& part, DubAudio& out) {
        out.ok = false; out.wav.clear(); out.error.clear();
        auto stale = [this, id] { std::lock_guard<std::mutex> lk(m_); return id != current_; };
        SynthResult s;
        const auto start = std::chrono::steady_clock::now();
        try { s = synth->speakAs(part.text, part.emotion, stale); } catch (const std::exception&) { s.err = SynthResult::Err::Failed; }
        using E = SynthResult::Err;
        if (s.err != E::Cancelled) out.ms = msSince(start);  // 작업자를 기다린 시간도 들어간다
        if (s.err == E::Cancelled || stale()) { out.cancelled = true; return; }  // 늦은 결과는 내보내지 않는다
        if (s.err == E::None) { out.ok = true; out.wav = std::move(s.wav); return; }
        out.error = s.err == E::Missing ? "음성 없음: " : s.err == E::Timeout ? "합성 시간 초과: " : "합성 실패: ";
        out.error += s.detail.empty() ? std::string("음성을 만들지 못했어.") : s.detail;
    }
    // 읽을 글을 따로 번역한다. 답과 함께 온 일본어는 버린다. 번역의 첫 조각은 base 번째로 읽는다
    DubParts byCall(unsigned id, const std::string& korean, size_t base = 0) {
        DubParts out; std::function<ChatResult(const std::string&)> again; std::function<void(const ResponseMeta&)> count; std::shared_ptr<onecall::Voice> old;
        { std::lock_guard<std::mutex> lk(m_); if (id == current_) { again.swap(again_); count = count_; old.swap(voice_); base_ = base; } }
        if (!again) { out.cancelled = true; return out; }
        old.reset();
        ChatResult r{false, "처리 중 오류가 났어."};
        const auto start = std::chrono::steady_clock::now();
        try { r = again(korean); } catch (const std::exception&) {}
        out.ms = msSince(start);
        if (r.ok && count) count(r.meta);
        std::lock_guard<std::mutex> lk(m_);
        if (id != current_) { out.cancelled = true; return out; }
        if (!r.ok) out.error = "번역 실패: " + r.text;
        else if (r.meta.doneReason == "length") out.error = "번역 실패: 번역이 중간에 잘렸어.";
        else if (dubtext::hasHangul(r.text)) out.error = "번역 실패: 번역에 한글이 남았어.";
        else if ((parts_ = dubtext::tagged(dubtext::withoutAddresses(r.text))).empty()) out.error = "번역 실패: 번역 결과가 비어 있어.";
        else { out.ok = true; out.parts = parts_.size(); }
        return out;
    }

    std::mutex m_;
    unsigned current_ = 0;
    std::string korean_;                // 일본어를 기다리는 답변
    std::vector<dubtext::Part> parts_;  // 합성을 기다리는 일본어 조각
    std::shared_ptr<onecall::Voice> voice_; size_t next_ = 0, base_ = 0;  // 답과 함께 오는 일본어와 다음에 줄 조각, parts_ 의 첫 조각이 몇 번째인가
    std::weak_ptr<onecall::Voice> live_;  // 문장마다 받고 있는 답
    std::function<ChatResult(const std::string&)> again_; std::function<void(const ResponseMeta&)> count_;  // 그 답의 번역 호출. 한 번 쓰면 비운다
};
