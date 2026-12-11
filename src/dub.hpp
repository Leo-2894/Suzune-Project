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

namespace dubtext {

inline bool hasHangul(const std::string& s) {  // 음절(AC00~D7A3), 자모(1100~11FF), 호환 자모(3130~318F)
    for (size_t i = 0; i + 2 < s.size(); ++i) {
        const unsigned char a = static_cast<unsigned char>(s[i]);
        if ((a & 0xF0) != 0xE0) continue;
        const unsigned cp = ((a & 0x0Fu) << 12) | ((static_cast<unsigned char>(s[i + 1]) & 0x3Fu) << 6) | (static_cast<unsigned char>(s[i + 2]) & 0x3Fu);
        if ((cp >= 0xAC00 && cp <= 0xD7A3) || (cp >= 0x1100 && cp <= 0x11FF) || (cp >= 0x3130 && cp <= 0x318F)) return true;
    }
    return false;
}

inline size_t letters(const std::string& s) {  // 공백이 아닌 글자 수
    size_t n = 0; for (unsigned char c : s) if ((c & 0xC0) != 0x80 && c != ' ') ++n; return n;
}

constexpr size_t kMaxPartChars = 120;  // 한 번에 합성하는 글자 수. 합성 시간이 길이에 비례하고 작업자 상한은 400자다

inline size_t chars(const std::string& s) { size_t n = 0; for (unsigned char c : s) if ((c & 0xC0) != 0x80) ++n; return n; }

// 첫 문장을 먼저 들려주려고 나눈다(CPP_A kokoro.hpp 의 dubSentences 를 가져와 고쳤다: 줄바꿈에서도 자르고, 8조각 상한 대신 조각 길이 상한을 둔다).
inline std::vector<std::string> sentences(const std::string& text) {
    const std::string comma = "\xE3\x80\x81";  // 、
    auto ender = [&](size_t at) -> size_t {  // at 에서 끝맺음 부호면 그 바이트 길이
        if (text[at] == '!' || text[at] == '?' || text[at] == '\n') return 1;
        if (at + 3 > text.size()) return 0;
        const std::string s = text.substr(at, 3);
        return s == "\xE3\x80\x82" || s == "\xEF\xBC\x81" || s == "\xEF\xBC\x9F" || s == "\xE2\x80\xA6" ? 3 : 0;  // 。！？…
    };
    std::vector<std::string> raw; std::string cur;
    for (size_t i = 0; i < text.size();) {
        if (size_t n = ender(i)) {
            do { if (text[i] != '\n') cur += text.substr(i, n); i += n; } while (i < text.size() && (n = ender(i)) != 0);
            raw.push_back(cur); cur.clear();
        } else { if (text[i] != '\r') cur += text[i]; ++i; }
    }
    if (!cur.empty()) raw.push_back(cur);
    std::vector<std::string> merged; std::string carry;  // 6글자보다 짧은 조각은 다음 조각에(끝에 남으면 앞 조각에) 붙인다
    for (const auto& p : raw) { carry += p; if (letters(carry) >= 6) { merged.push_back(carry); carry.clear(); } }
    if (letters(carry)) { if (merged.empty()) merged.push_back(carry); else merged.back() += carry; }
    // 첫 조각이 길면 첫 쉼표에서 한 번 더 자른다(첫 소리를 빨리).
    if (!merged.empty() && letters(merged[0]) > 24) {
        for (size_t at = merged[0].find(comma); at != std::string::npos; at = merged[0].find(comma, at + 3)) {
            const std::string head = merged[0].substr(0, at + 3), tail = merged[0].substr(at + 3);
            if (letters(head) >= 8 && letters(tail) >= 6) { merged[0] = tail; merged.insert(merged.begin(), head); break; }
        }
    }
    std::vector<std::string> out;
    for (auto p : merged) {
        while (chars(p) > kMaxPartChars) {  // 상한 안의 마지막 쉼표에서, 없으면 글자 경계에서 자른다
            size_t i = 0, n = 0, cut = 0;
            for (; i < p.size(); ++i) {
                if ((static_cast<unsigned char>(p[i]) & 0xC0) == 0x80) continue;
                if (n == kMaxPartChars) break;
                ++n; if (p.compare(i, 3, comma) == 0) cut = i + 3;
            }
            if (!cut) cut = i;
            out.push_back(p.substr(0, cut)); p.erase(0, cut);
        }
        if (letters(p)) out.push_back(p);
    }
    return out;
}

// 합성 단위: 읽을 글과 그 감정
struct Part { std::string text, emotion; };

// 번역의 감정 표시 "[angry]" 를 떼어 내고 문장으로 나눈다(Issue #117). 표시 뒤의 글은 다음 표시까지 그 감정이다.
// 표시가 없거나 모르는 낱말이면 보통이다. 영문자가 아닌 대괄호([0] 같은 것)는 글로 남긴다.
inline std::vector<Part> tagged(const std::string& text) {
    auto bracket = [&](size_t at, const char* ascii, const char* wide) -> size_t {
        if (text[at] == ascii[0]) return 1;
        return text.compare(at, 3, wide) == 0 ? 3 : 0;
    };
    std::vector<Part> segments{{"", "normal"}};
    for (size_t i = 0; i < text.size();) {
        if (const size_t open = bracket(i, "[", "\xEF\xBC\xBB")) {  // ［
            size_t j = i + open; std::string word;
            while (j < text.size() && word.size() <= 12 && ((text[j] >= 'a' && text[j] <= 'z') || (text[j] >= 'A' && text[j] <= 'Z')))
                word += static_cast<char>(text[j++] | 0x20);
            const size_t close = j < text.size() ? bracket(j, "]", "\xEF\xBC\xBD") : 0;  // ］
            if (close && !word.empty() && word.size() <= 12) {
                const bool known = word == "normal" || word == "angry" || word == "happy" || word == "sad" || word == "shy" || word == "soft";
                segments.push_back({"", known ? word : "normal"});
                i = j + close; continue;
            }
        }
        segments.back().text += text[i++];
    }
    std::vector<Part> merged;  // 같은 감정이 이어지면 합쳐 전처럼 나눈다
    for (const Part& s : segments) {
        if (!letters(s.text) || s.text.find_first_not_of(" \r\n\t") == std::string::npos) continue;
        if (!merged.empty() && merged.back().emotion == s.emotion) merged.back().text += s.text;
        else merged.push_back(s);
    }
    std::vector<Part> out;
    for (const Part& s : merged) for (std::string& piece : sentences(s.text)) out.push_back({std::move(piece), s.emotion});
    return out;
}

}  // namespace dubtext

// ms 는 번역 호출·조각 합성에 걸린 시간(/debug 용). 하지 않았으면 -1
struct DubParts { bool ok = false, cancelled = false; size_t parts = 0; std::string error; long long ms = -1; };
struct DubAudio { bool ok = false, cancelled = false; std::string wav, error; long long ms = -1; };

inline long long msSince(std::chrono::steady_clock::time_point start) { return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - start).count(); }

// 답변 하나의 더빙 상태. 새 입력·중단·/reset·/dubOff 는 cancel() 로 번호를 올려 이전 요청과 늦은 결과를 버린다.
// 연결마다 스레드라 잠금을 쓰고, 번역·합성을 하는 동안에는 잠그지 않는다.
class Dub {
public:
    std::atomic<bool> on{true};     // /dubOn·/dubOff (기본 켜짐)
    std::shared_ptr<Synth> synth;   // 비어 있으면 더빙이 없는 실행. 서버 시작 전에 한 번 넣는다

    void warm() { if (on && synth && synth->unavailable().empty()) synth->warm(); }  // 꺼짐·런타임 없음에서는 켜지 않는다

    unsigned cancel() { std::lock_guard<std::mutex> lk(m_); korean_.clear(); parts_.clear(); return ++current_; }

    // 성공한 모델 답변의 더빙을 예약한다. ticket 은 그 입력에서 부른 cancel() 값이라, 그 사이에 취소됐으면 예약하지 않는다.
    void offer(unsigned ticket, const std::string& korean, unsigned& id, std::string& note) {
        if (!on || !synth) return;
        const std::string why = synth->unavailable();
        if (!why.empty()) { note = "음성 없음: " + why; return; }  // 번역 호출도 하지 않는다
        std::lock_guard<std::mutex> lk(m_);
        if (ticket != current_) return;
        korean_ = korean; id = ticket;
    }

    // 번역은 답변당 한 번이다(자동 재시도 없음). count 는 성공한 모델 호출의 토큰을 센다(검사에서 버려져도 사용량은 생겼다).
    DubParts translate(unsigned id, ChatProvider& provider, const std::function<void(const ResponseMeta&)>& count) {
        DubParts out;
        std::string korean;
        { std::lock_guard<std::mutex> lk(m_); if (id == current_) korean.swap(korean_); }
        if (korean.empty() || !on || !synth) { out.cancelled = true; return out; }
        const std::string why = synth->unavailable();
        if (!why.empty()) { out.error = "음성 없음: " + why; return out; }
        ChatResult r{false, "처리 중 오류가 났어."};
        const auto start = std::chrono::steady_clock::now();
        try { r = provider.translate(korean); } catch (const std::exception&) {}
        out.ms = msSince(start);
        if (r.ok && count) count(r.meta);
        std::lock_guard<std::mutex> lk(m_);
        if (id != current_) { out.cancelled = true; return out; }
        if (!r.ok) out.error = "번역 실패: " + r.text;
        else if (r.meta.doneReason == "length") out.error = "번역 실패: 번역이 중간에 잘렸어.";
        else if (dubtext::hasHangul(r.text)) out.error = "번역 실패: 번역에 한글이 남았어.";
        else if ((parts_ = dubtext::tagged(r.text)).empty()) out.error = "번역 실패: 번역 결과가 비어 있어.";
        else { out.ok = true; out.parts = parts_.size(); }
        return out;
    }

    // 합성을 기다리는 일본어 조각. 개발용 확인(Issue #107)만 읽는다
    std::vector<std::string> pending() { std::lock_guard<std::mutex> lk(m_); std::vector<std::string> out; for (const auto& p : parts_) out.push_back(p.text); return out; }

    // 조각 하나를 합성한다. 조각마다 한 번만 요청할 수 있다.
    DubAudio audio(unsigned id, size_t index) {
        DubAudio out;
        std::string text, emotion;
        { std::lock_guard<std::mutex> lk(m_); if (id == current_ && index < parts_.size()) { text.swap(parts_[index].text); emotion = parts_[index].emotion; } }
        if (text.empty() || !on || !synth) { out.cancelled = true; return out; }
        auto stale = [this, id] { std::lock_guard<std::mutex> lk(m_); return id != current_; };
        SynthResult s;
        const auto start = std::chrono::steady_clock::now();
        try { s = synth->speakAs(text, emotion, stale); } catch (const std::exception&) { s.err = SynthResult::Err::Failed; }
        using E = SynthResult::Err;
        if (s.err != E::Cancelled) out.ms = msSince(start);  // 작업자를 기다린 시간도 들어간다
        if (s.err == E::Cancelled || stale()) { out.cancelled = true; return out; }  // 늦은 결과는 내보내지 않는다
        if (s.err == E::None) { out.ok = true; out.wav = std::move(s.wav); return out; }
        out.error = s.err == E::Missing ? "음성 없음: " : s.err == E::Timeout ? "합성 시간 초과: " : "합성 실패: ";
        out.error += s.detail.empty() ? std::string("음성을 만들지 못했어.") : s.detail;
        return out;
    }

private:
    std::mutex m_;
    unsigned current_ = 0;
    std::string korean_;              // 번역을 기다리는 답변
    std::vector<dubtext::Part> parts_;  // 합성을 기다리는 일본어 조각
};
