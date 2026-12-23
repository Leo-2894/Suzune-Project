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
// 제품이 이미 붙이는 지시(지문·기억·작업·알림·답변 언어·공통 경계)는 그대로 두고, 이 글만 새 입력 앞에 더한다. 말투 규칙은 지금의 번역 지시(kTranslateInstruction)를 줄인 것이고, 캐릭터의 dub 글과 이름 규칙은 그대로다.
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
    bool marked = false, stray = false; std::string korean, japanese, aside;  // aside: 틀린 표시 뒤에 온 글(적어만 두고 읽지 않는다). korean 은 표시를 만났거나 finish 한 뒤에 정해진다. stray: 틀린 표시 뒤의 일본어를 답에서 뺐다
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
            if (hasKana(after) && !dubtext::hasHangul(after) && !before.empty()) { korean = before; stray = true; aside = text_.substr(at + 1 + p + word); for (bool more = true; more;) { more = false; for (const char* m : {"]", ")", ">", "】", "］", "＞", "）", "*", "`", ":", " ", "\r", "\n"}) if (!aside.empty() && aside.compare(0, std::strlen(m), m) == 0) { aside.erase(0, std::strlen(m)); more = true; } } return; }
        }
    }
private:
    static constexpr size_t npos = std::string::npos;
    static std::string trimEnd(const std::string& s) { const size_t b = s.find_last_not_of(" \t\r\n"); return b == npos ? std::string() : s.substr(0, b + 1); }
    std::string text_; size_t line_ = 0;  // 아직 보지 않은 줄의 시작
};

// 다 온 UTF-8 글자만 하나씩 넘긴다. 글자가 바이트 가운데에서 나뉘어 와도 뒤의 규칙은 글자만 본다
class Letters {
public:
    template <class Each> void feed(const std::string& d, Each each) {
        for (const char c : d) {
            const unsigned char u = static_cast<unsigned char>(c);
            if ((u & 0xC0) != 0x80) { part_.clear(); need_ = u < 0x80 ? 1 : u >= 0xF0 ? 4 : u >= 0xE0 ? 3 : 2; }
            part_ += c;
            if (part_.size() == need_) { const std::string ch = part_; part_.clear(); each(ch); }
        }
    }
private:
    std::string part_; size_t need_ = 0;
};

// ---- 음성으로 보낼 일본어에서 마크다운 기호 떼기 ----
// `**`, 코드 울타리(언어 이름까지), 백틱, 줄 맨 앞의 `#`과 `-`와 그 뒤의 빈칸을 뗀다. 줄 맨 앞은 감정 표시 바로 뒤도 친다.
// 하나뿐인 `*`, 낱말 안의 `#`, 영문자·숫자가 바로 붙은 `-`(명령어의 -m, 영하의 -5)는 둔다. 글자가 어디서 나뉘어 와도 결과가 같다.
class Unmark {
public:
    std::string feed(const std::string& d) { std::string out; letters_.feed(d, [&](const std::string& ch) { put(ch, out); }); return out; }
    std::string finish() { std::string out; if (!run_.empty()) end("", out); out += info_; info_.clear(); fence_ = false; return out; }
private:
    static bool word(const std::string& ch) { return ch.size() == 1 && ((ch[0] >= 'a' && ch[0] <= 'z') || (ch[0] >= 'A' && ch[0] <= 'Z') || (ch[0] >= '0' && ch[0] <= '9')); }
    void put(const std::string& ch, std::string& out) {
        if (!run_.empty()) { if (ch.size() == 1 && ch[0] == run_[0]) { run_ += ch; return; } end(ch, out); }
        if (fence_) {  // 울타리 뒤의 언어 이름은 그 줄에 그것뿐일 때만 뗀다
            if (word(ch) || ch == "+" || ch == "#" || ch == "-" || ch == "_" || ch == ".") { info_ += ch; return; }
            fence_ = false; if (ch != "\n" && !info_.empty()) { out += info_; head_ = false; }
            info_.clear();
        }
        if (ch == "*" || ch == "`" || (head_ && !tag_ && (ch == "#" || ch == "-"))) { run_ = ch; return; }
        if (ch == "\n") { out += ch; head_ = true; tag_ = bare_ = false; return; }
        if (head_ && tag_) { out += ch; if (ch == "]" || ch == "］") tag_ = false; else if (!word(ch)) head_ = tag_ = false; return; }
        if (head_ && (ch == "[" || ch == "［")) { out += ch; tag_ = true; return; }
        if (head_ && (ch == " " || ch == "\t" || ch == "　")) { if (!bare_) out += ch; return; }
        out += ch; head_ = false;
    }
    void end(const std::string& next, std::string& out) {  // 같은 기호가 이어지다 끝났다
        const char c = run_[0]; const size_t n = run_.size(); const std::string run = run_; run_.clear();
        if (c == '*') { if (n == 1) { out += run; head_ = false; } }
        else if (c == '`') { if (head_ && n >= 3) fence_ = true; else head_ = false; }
        else if (c == '-' && word(next)) { out += run; head_ = false; }
        else bare_ = true;
    }
    Letters letters_; std::string run_, info_; bool head_ = true, tag_ = false, bare_ = false, fence_ = false;  // head_: 줄 맨 앞, tag_: 줄 앞의 감정 표시 안, bare_: 줄 앞의 기호를 뗀 뒤
};
inline std::string unmarked(const std::string& s) { Unmark u; std::string out = u.feed(s); return out + u.finish(); }

// ---- 일본어를 오는 대로 조각내기 ----
// `。`와 줄바꿈이 오면 바로, 겹쳐 쓰는 부호(！？…)는 그 뒤 글자가 온 때 내보낸다. 나누는 규칙과 감정 표시는 제품의 dubtext::tagged 다.
// 맨 처음 조각은 문장 길이와 상관없이 앞이 6글자(쉼표 포함) 이상인 첫 쉼표에서 바로 자른다. 조각을 이으면 자르기 전의 글과 같다.
// 글자가 문장 중간에서 나뉘어 와도 문장(첫 조각은 쉼표까지)이 다 모인 뒤에만 나가므로, 이름은 온전한 채로 가나 바꾸기(Speaker)를 거친다.
class Pieces {
public:
    std::vector<dubtext::Part> feed(const std::string& d, bool last = false) {
        std::vector<dubtext::Part> out;
        letters_.feed(d, [&](const std::string& ch) {
            const bool ends = ender(ch), now = ch == "。" || ch == "\n";
            if (open_ && !ends) cut(out);
            rest_ += ch; open_ = ends && !now;
            if (now || (first_ && ch == "、")) cut(out);
        });
        if (last) { for (auto& p : tagged(rest_)) out.push_back(std::move(p)); rest_.clear(); }
        return out;
    }
    // 글이 중간에 끊겼다: 남은 것 가운데 온전한 문장까지만 내보내고 토막은 버린다
    std::vector<dubtext::Part> stop() {
        size_t end = 0; Letters all; std::string seen; all.feed(rest_, [&](const std::string& ch) { seen += ch; if (ender(ch)) end = seen.size(); });
        std::vector<dubtext::Part> out = tagged(rest_.substr(0, end)); rest_.clear(); return out;
    }
private:
    std::vector<dubtext::Part> tagged(const std::string& s) const { return dubtext::tagged("[" + emotion_ + "]" + s); }
    static bool ender(const std::string& ch) { for (const char* e : {"!", "?", "\n", "。", "！", "？", "…"}) if (ch == e) return true; return false; }
    void cut(std::vector<dubtext::Part>& out) {  // 여기까지를 내보낸다. 6글자보다 짧으면 다음 것에 붙인다
        std::vector<dubtext::Part> done = tagged(rest_);
        size_t letters = 0; for (const auto& p : done) letters += dubtext::letters(p.text);
        if (letters < 6) return;
        emotion_ = done.back().emotion; rest_.clear(); first_ = false;
        for (auto& p : done) out.push_back(std::move(p));
    }
    Letters letters_; std::string rest_, emotion_ = "normal"; bool first_ = true, open_ = false;  // open_: 겹쳐 쓰는 부호가 더 올 수 있다
};

// 코드 울타리 안의 빈 줄이 아닌 줄 수. outside 에는 울타리 밖의 글을 담는다
inline int codeLines(const std::string& s, std::string* outside = nullptr) {
    int n = 0; bool in = false;
    for (size_t at = 0; at < s.size();) {
        const size_t nl = s.find('\n', at), next = nl == std::string::npos ? s.size() : nl + 1; const std::string line = s.substr(at, next - at); at = next;
        if (line.find("```") != std::string::npos) { in = !in; continue; }
        if (!in) { if (outside) *outside += line; } else n += line.find_first_not_of(" \t\r\n") != std::string::npos;
    }
    return n;
}
inline std::vector<std::string> latinWords(const std::string& s) { std::vector<std::string> v; std::string w; for (const char c : s + " ") if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z')) w += c; else if (!w.empty()) { v.push_back(w); w.clear(); } return v; }
inline size_t memoWords(const std::vector<std::string>& have) {  // 메모에 쓰는 영어 낱말이 몇 가지인가. 노래 제목 같은 이름은 첫 글자가 커서 걸리지 않는다
    size_t n = 0;
    for (const char* w : {"need", "should", "must", "perhaps", "maybe", "user", "dialogue", "task", "line", "say", "only", "then", "output", "reply", "respond", "answer", "response", "format", "instruction"})
        n += std::find(have.begin(), have.end(), w) != have.end();
    return n;
}

// 읽으면 안 되는 일본어인가: 한글이 남았거나 앱이 쓰는 줄이 섞였다. 이 줄들은 떼어 버릴 뿐 하지도 저장하지도 않는다
// shortcut: 일본어로 쓴 설명은 알아보지 못한다. 재기에서 B 가 읽어 본다
inline const char* unreadable(const std::string& ja) {
    if (dubtext::hasHangul(ja)) return "한글이 섞임";
    if (lower(ja).find("[ja]") != std::string::npos) return "[ja] 표시가 또 있음";
    ChatResult r{true, ja}; splitMemory(r);
    if (r.text != ja || ja.find("[scene:") != std::string::npos) return "앱의 줄이 섞임";
    if (!hasKana(ja)) return "가나가 없음";
    std::string prose; codeLines(ja, &prose);
    if (memoWords(latinWords(prose)) >= 3) return "영어 메모";
    const std::string low = lower(ja); const auto word = [&](size_t i) { return i < low.size() && ((low[i] >= 'a' && low[i] <= 'z') || (low[i] >= '0' && low[i] <= '9')); };
    for (const char* w : {"http://", "https://", "www."}) if (low.find(w) != std::string::npos) return "웹 주소가 있음";
    for (const char* w : {".com", ".org", ".co.jp", ".co.kr", ".jp", ".kr"}) for (size_t at = low.find(w); at != std::string::npos; at = low.find(w, at + 1)) if (at && word(at - 1) && !word(at + std::strlen(w))) return "웹 주소가 있음";
    for (size_t i = 0; i < ja.size();) {
        const unsigned cp = answercheck::impl::nextCode(ja, i);
        if ((cp >= 0x1F000 && cp <= 0x1FAFF) || (cp >= 0x2600 && cp <= 0x27BF) || cp == 0xFE0F || cp == 0x2B50) return "이모지가 있음";
    }
    return nullptr;
}

// ---- 한국어 쪽 거르기 ----
// 일본어에 붙일 감정 표시가 한국어 대사의 문장 앞에 남았으면 뗀다. 정해진 여섯 낱말만 보고, 코드 안과 사용자가 같은 표시를 적어 청한 것은 둔다.
// shortcut: 사용자가 표시를 적지 않고 "감정 이름을 괄호로 붙여 줘"처럼 청한 것은 알지 못해 뗀다. 그런 부탁이 잦으면 청한 말을 넓혀 본다
inline std::string withoutTags(const std::string& korean, const std::string& said) {
    std::string out; bool fenced = false, start = true; const std::string low = lower(korean), asked = lower(said);
    for (size_t i = 0; i < korean.size();) {
        if (low.compare(i, 3, "```") == 0) fenced = !fenced;
        size_t n = 0;
        if (start && !fenced) for (const char* w : {"normal", "angry", "happy", "sad", "shy", "soft"}) for (const auto& [a, b] : {std::pair<const char*, const char*>{"[", "]"}, {"［", "］"}})
            if (const std::string tag = std::string(a) + w + b; low.compare(i, tag.size(), tag) == 0 && asked.find(tag) == std::string::npos) n = tag.size();
        if (n) { i += n; while (i < korean.size() && korean[i] == ' ') ++i; continue; }
        const char c = korean[i];
        if (c == '\n' || c == '.' || c == '!' || c == '?') start = true;
        else if (c != ' ' && c != '\t' && c != '\r') start = i >= 2 && korean.compare(i - 2, 3, "…") == 0;
        out += korean[i++];
    }
    const size_t a = out.find_first_not_of("\r\n"); return a == std::string::npos ? std::string() : out.substr(a);
}

// 줄을 뗀 답에 말할 대사가 있는가. 지문 줄만 온 답은 제품이 나누지 않아 글이 남지만 대사가 아니다
inline bool speakable(const std::string& text) {
    const size_t a = text.find_first_not_of(" \t\r\n");
    return a != std::string::npos && (text.compare(a, 7, "[scene:") != 0 || text.find_first_not_of(" \t\r\n", (std::min)(text.find('\n', a), text.size())) != std::string::npos);
}

// 망가진 답인가(메모 같은 글이 답으로 온 것). 까닭을 돌려주고, 멀쩡하면 nullptr. dialogue 는 앱의 줄을 뗀 대사, said 는 이번 말과 바로 앞의 사용자 말이다.
// 다른 언어, 코드, 영어 글에 대해 물은 말의 답은 보지 않는다.
// shortcut: 낱말로만 본다. 앱의 말이 들지 않은 한글 메모는 놓친다. 놓치는 답이 재기에서 보이면 규칙을 넓힌다
inline const char* broken(const std::string& dialogue, const std::string& said, bool marked) {
    const std::string asked = lower(said);
    if (answercheck::asksOtherLanguage(said) || hasKana(said) || latinWords(said).size() >= 3) return nullptr;
    for (const char* w : {"코드", "스크립트", "명령어", "함수", "파이썬", "자바", "일본", "외국", "python", "html", "css", "sql", "json", "c++"}) if (asked.find(w) != std::string::npos) return nullptr;
    std::string prose; bool fenced = false;  // 코드 울타리를 뺀 글
    for (size_t at = 0; at < dialogue.size();) {
        const size_t nl = dialogue.find('\n', at), next = nl == std::string::npos ? dialogue.size() : nl + 1;
        const std::string line = dialogue.substr(at, next - at); at = next;
        if (line.find("```") != std::string::npos) { fenced = !fenced; continue; }
        if (fenced) continue;
        if (hasKana(line) && !dubtext::hasHangul(line)) return "일본어 줄이 답에 섞임";
        prose += line;
    }
    for (const char* w : {"작업 줄", "지문 줄", "알림 줄", "기억 줄", "한국어 부분", "일본어 부분"}) if (prose.find(w) != std::string::npos && said.find(w) == std::string::npos) return "지시에 대한 메모";
    size_t latin = 0, hangul = 0; const std::vector<std::string> have = latinWords(prose);
    if (memoWords(have) >= 3) return "영어 메모";
    for (const std::string& w : have) latin += w.size();
    for (size_t i = 0; i < prose.size();) { const unsigned cp = answercheck::impl::nextCode(prose, i); hangul += answercheck::impl::isHangul(cp); }
    return !marked && latin > hangul ? "영문자가 한글보다 많음" : nullptr;
}

// ---- 전송 ----
// 응답 요청 하나의 기록. 시각은 mark 부터의 ms 이고 없으면 음수다
struct Call {
    bool one = false; Clock::time_point mark;
    std::string request, raw; std::vector<std::pair<double, size_t>> chunks;  // 보낸 본문, 받은 그대로, (때, 바이트)
    double sent = -1, first = -1, korean = -1, japanese = -1, end = -1;
    Splitter split; ResponseMeta meta; chatgpt::Fail fail; std::string text;  // text 는 모델이 낸 글 전부
    bool completed = false, ended = false, discarded = false; HttpResponse res;
    struct Event { std::string type; int count; double at; };  // 받은 이벤트의 종류, 수, 처음 온 때
    struct Output { int index; std::string type, phase; size_t bytes; };  // 응답의 항목(생각, 답 등)과 그 항목으로 온 글의 크기
    std::vector<Event> events; std::vector<Output> outputs; long long thought = -1;  // thought: 보이지 않는 생각의 토큰 수(완료 신호에 있을 때)
    std::vector<std::pair<double, std::string>> deltas;  // (글이 온 때, 그 글)
    unsigned totalMs = 0; std::shared_ptr<std::atomic<bool>> stop = std::make_shared<std::atomic<bool>>(false);  // totalMs: 이 호출의 전체 제한. stop: 그만 받는다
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
            const size_t till = (std::min)(a == npos ? npos : a + 2, b == npos ? npos : b + 4);
            if (till == npos) break;
            const std::string block = buffer_.substr(0, till); buffer_.erase(0, till);
            note(block);
            std::string delta; chatgpt::Fail f;
            if (chatgpt::readStream(block, status, delta, meta, f)) completed = true;
            else if (f.reason != "stream_incomplete") fail = f;
            delta = chatgpt::printable(delta);
            if (!delta.empty()) { if (first < 0) first = now(); add(delta); }
            if (completed && one) { split.finish(); if (korean < 0) korean = now(); if (split.marked) push(pieces_.feed(clean_.finish(), true)); }
        }
        cv.notify_all();
    }
    void close(HttpResponse r) {
        std::lock_guard<std::mutex> lk(m);
        res = std::move(r); ended = true; end = now(); if (!one) korean = end;
        if (one && split.marked && !completed && !discarded) push(pieces_.stop());  // 끊겼으면 온전한 문장까지만 읽는다
        cv.notify_all();
    }
    bool failed() const { return res.err != HttpResponse::Err::None || res.status != 200 || !completed; }
    std::string why() const {  // 끝난 까닭
        using E = HttpResponse::Err;
        if (completed) return "완료 신호";
        if (!fail.reason.empty()) return fail.reason + (fail.code.empty() ? "" : " " + fail.code);
        if (*stop) return "멈춤";
        if (res.err == E::Timeout) return end - sent < totalMs ? "오래 조용해 끊음" : "시간 초과";
        if (res.err == E::Connect) return raw.empty() ? "연결 실패" : "중간에 끊김";
        return res.status != 200 ? "HTTP " + std::to_string(res.status) : "중간에 끊김";
    }
private:
    static constexpr size_t npos = std::string::npos;
    void note(const std::string& block) {
        const size_t a = block.find("data:"); json::Value ev;
        if (a == npos || !json::parse(block.substr(a + 5, block.find('\n', a) - a - 5), ev)) return;
        using T = json::Value::Type; const std::string type = ev.str("type");
        const auto e = std::find_if(events.begin(), events.end(), [&](const Event& x) { return x.type == type; });
        if (e == events.end()) events.push_back({type, 1, now()}); else ++e->count;
        const json::Value* n = ev.get("output_index"); const int index = n && n->type == T::Number ? static_cast<int>(n->n) : -1;
        const auto o = std::find_if(outputs.begin(), outputs.end(), [&](const Output& x) { return x.index == index; });
        if (const json::Value* item = ev.get("item"); item && o == outputs.end()) outputs.push_back({index, item->str("type"), item->str("phase"), 0});
        else if (type == "response.output_text.delta" && o != outputs.end()) o->bytes += ev.str("delta").size();
        const json::Value* r = ev.get("response"); const json::Value* u = r ? r->get("usage") : nullptr; const json::Value* d = u ? u->get("output_tokens_details") : nullptr;
        if (const json::Value* t = d ? d->get("reasoning_tokens") : nullptr; t && t->type == T::Number) thought = static_cast<long long>(t->n);
    }
    void add(const std::string& delta) {
        text += delta; deltas.emplace_back(now(), delta);
        if (!one) return;
        const bool before = split.marked; const size_t had = split.japanese.size();
        split.feed(delta);
        if (!split.marked) return;
        if (!before) korean = now();
        push(pieces_.feed(clean_.feed(split.japanese.substr(before ? had : 0))));
    }
    void push(std::vector<dubtext::Part> v) { if (!v.empty() && japanese < 0) japanese = now(); if (!discarded) for (auto& p : v) ready.push_back(std::move(p)); }
    std::string buffer_; Unmark clean_; Pieces pieces_;
};

// 응답 주소로 가는 요청만 오는 대로 읽는다. 나머지(토큰 갱신)는 제품의 전송 계층으로 그대로 보낸다.
class Stream : public chatgpt::Web {
public:
    explicit Stream(std::string responses) : responses_(std::move(responses)) {}
    ~Stream() override { cancel(); }
    // 새 방법의 호출만: 글이 오는 동안은 끊지 않고, idleMs 동안 아무것도 오지 않거나 모두 totalMs 가 지나면 끊는다. 다른 호출은 제품의 60초 그대로다
    unsigned idleMs = 20000, totalMs = 150000;
    static constexpr size_t kMaxBody = 8 << 20;  // 두 언어가 한 응답에 오고 글자 몇 개마다 이벤트가 하나라, 제품의 상한(1MB)을 긴 답이 넘는다
    std::shared_ptr<Call> first, call; int calls = 0, streak = 0; bool blocked = false;  // call: 마지막 요청. first 와 다르면 망가진 답을 다시 받은 것이다. streak: 이어서 실패한 수. blocked: 허락한 수를 넘는 요청을 막았다
    std::string broken; bool silent = false;  // broken: 답이 망가진 까닭. silent: 말할 대사가 없다. 둘 다 일본어를 버린다
    bool refetch = false;  // 망가진 답이면 더한 지시를 뺀 대화 요청을 한 번 더 한다. 재는 동안은 끈다

    // 다음 요청 한 번만 허락한다. 답 점검의 다시 받기(두 번째 요청)는 보내지 않고 막는다: 잰 수가 정한 호출 수를 넘지 않게
    // said 는 이번 말과 바로 앞의 사용자 말, extra 는 새 방법이 더한 지시다
    void allow(bool one, Clock::time_point mark, std::string said = {}, std::string extra = {}) {
        cancel(); first.reset(); call.reset(); one_ = one; mark_ = mark; said_ = std::move(said); extra_ = std::move(extra); left_ = 1; blocked = silent = false; broken.clear();
    }

    HttpResponse send(const std::string& method, const std::string& url, const std::string& headers, const std::string& body) override {
        if (url != responses_) return chatgpt::WinHttpWeb().send(method, url, headers, body);
        HttpResponse no; no.err = HttpResponse::Err::Connect;
        if (left_ <= 0) { blocked = true; if (call) { std::lock_guard<std::mutex> lk(call->m); drop(*call); } return no; }
        --left_;
        const auto c = first = launch(one_, method, url, headers, body);
        std::unique_lock<std::mutex> lk(c->m);
        c->cv.wait(lk, [&] { return c->ended || (c->one && c->split.marked); });
        if (!c->one || (!c->split.marked && !c->completed)) return c->res;
        const std::string korean = withoutTags(c->split.korean, said_);
        ChatResult d{true, korean}; splitMemory(d); splitScene(d);  // 대사만 본다. 줄 떼기는 뒤에서 제품이 다시 한다
        const char* why = nullptr;
        if (!speakable(d.text)) silent = true;
        else why = onecall::broken(d.text, said_, c->split.marked);
        if (why) broken = why;
        if (why || silent) drop(*c);
        if (why && refetch) {  // 제품의 다시 받기처럼 한 번만. 망가진 답은 맥락에 남지 않고, 답은 지금 방법의 요청으로 온다
            lk.unlock(); settle();
            std::string plain = body; const std::string item = "{\"role\":\"developer\",\"content\":\"" + jsonEscape(extra_) + "\"},"; const size_t at = plain.find(item);
            if (at != std::string::npos) plain.erase(at, item.size());
            const auto again = launch(false, method, url, headers, plain);
            std::unique_lock<std::mutex> wait(again->m); again->cv.wait(wait, [&] { return again->ended; });
            return again->res;
        }
        HttpResponse ok; ok.status = 200;  // 한국어 쪽만 담은 완성된 응답. 토큰 수는 끝난 뒤 call->meta 에 있다
        ok.body = "data: {\"type\":\"response.output_text.delta\",\"delta\":\"" + jsonEscape(korean) + "\"}\n\ndata: {\"type\":\"response.completed\"}\n\n";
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
        worker_.join(); if (!*call->stop) streak = call->failed() ? streak + 1 : 0;
    }
    void cancel() {  // 새 말을 하거나 멈췄다: 받던 것을 바로 끊고 남은 일본어를 버린다. 다른 스레드에서는 halt 를 부른다
        halt(); settle();
    }
    void halt() {  // 기다리지 않는다
        const auto c = call; if (!c) return;
        std::lock_guard<std::mutex> lk(c->m); if (!c->ended) { *c->stop = true; drop(*c); }
    }
private:
    static void drop(Call& c) { c.discarded = true; c.ready.clear(); c.cv.notify_all(); }  // 일본어를 버린다. c.m 을 잠그고 부른다
    std::shared_ptr<Call> launch(bool one, const std::string& method, const std::string& url, const std::string& headers, const std::string& body) {
        ++calls;
        const auto c = call = std::make_shared<Call>(); c->one = one; c->mark = mark_; c->request = body; c->sent = c->now(); c->totalMs = one ? totalMs : chatgpt::kRequestTimeoutMs;
        worker_ = std::thread([c, method, url, headers, body, idle = idleMs] {
            chatgpt::WinHttpWeb w; if (c->one) { w.timeoutMs = c->totalMs; w.idleMs = idle; w.maxBody = kMaxBody; w.stop = c->stop; }
            w.onData = [c](int status, const std::string& bytes) { c->data(status, bytes); };
            c->close(w.send(method, url, headers, body));
        });
        return c;
    }
    std::string responses_, said_, extra_; std::thread worker_; bool one_ = false; int left_ = 0; Clock::time_point mark_;
};

}  // namespace onecall
