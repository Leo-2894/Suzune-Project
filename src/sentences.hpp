#pragma once
// 한 호출에서 문장마다 번갈아 오는 한국어와 일본어를 가른다(Issue #168). 더빙하지 않는 답은 일본어 없이 한국어만 문장마다 내보낸다.
// 한국어는 문장이 끝날 때마다 앞 문장까지 합쳐 지금의 답 점검을 하고 화면으로 보낸다. 일본어는 오는 대로 제품의 규칙(dubtext)으로 조각내 음성으로 보낸다.
// 보이지 않은 한국어의 일본어는 말하지 않는다. 작업·기억·알림 줄은 답이 끝까지 온 뒤에만 읽는다.
#include <algorithm>
#include <functional>
#include <vector>
#include "answer.hpp"
#include "hangulread.hpp"
#include "leak.hpp"

namespace sentences {

constexpr size_t npos = std::string::npos;

// 일본어 지시(onecall::instruction) 자리에 바꿔 넣는 글. 말투 규칙, 감정 표시, 캐릭터의 dub 글, 이름 규칙은 같고 쓰는 차례만 다르다.
// 이 글은 순서 0에서 실제 호출로 잰 것이다. 고치면 다시 재야 한다.
inline std::string instruction(const PersonaState& persona, const std::string& nameNote) {
    return "[일본어 더빙 — 한국어와 일본어를 번갈아 쓰기]\n"
           "한국어 답(지문, 대사, `[task:...]`·`[remind:...]`·`[mem:...]` 줄)의 내용, 말투, 길이는 이 지시가 없을 때와 똑같이 한다. 다만 대사를 몇 문장씩 끊고, 끊은 곳마다 방금 쓴 대사의 일본어를 바로 끼운다. 준비하는 메모는 쓰지 않는다. 차례는 이렇다.\n"
           "1. 지문 줄이 필요하면 맨 앞에 쓴다.\n"
           "2. 대사의 첫 문장 하나만 한국어로 쓴다. 새 줄에 `[ja]`를 쓰고 이어서 그 문장의 일본어를 쓴다.\n"
           "3. 대사가 남았으면 새 줄에 `[ko]`를 쓰고 이어서 다음 두세 문장을 한국어로 쓴다. 새 줄에 `[ja]`를 쓰고 이어서 그 문장들의 일본어를 쓴다. 대사가 끝날 때까지 3을 되풀이한다.\n"
           "4. 작업·알림·기억 줄이 필요하면 마지막 일본어 다음에 새 줄로, 제 형식 그대로 쓴다.\n"
           "꼴:\n"
           "(지문 줄)\n"
           "한국어 첫 문장\n"
           "[ja] [감정]그 문장의 일본어\n"
           "[ko] 다음 한국어 두세 문장\n"
           "[ja] [감정]그 문장들의 일본어\n"
           "(작업·알림·기억 줄)\n"
           "- 답의 언어, 길이, 형식, '맨 마지막 줄' 같은 규칙은 한국어와 줄에만 해당한다. 일본어는 앱이 소리로만 읽으니 답에서 그것을 언급하지 않는다. `[ja]`와 `[ko]`는 이 차례에만 쓴다.\n"
           "- 새 문단으로 넘어갈 때는 `[ko]` 다음에 빈 줄을 하나 둔다. 목록은 두세 항목씩 묶는다. 코드 블록이나 표는 나누지 않고, 소개하는 문장과 함께 한 번에 쓴 뒤 `[ja]`에 그 문장의 일본어만 쓴다. 다만 답이 코드 블록이나 표로 시작하면, 그 앞에 소개하는 한 문장을 먼저 쓰고 바로 `[ja]`에 그 문장의 일본어를 쓴 뒤 `[ko]` 다음 새 줄에 코드 블록이나 표를 쓴다. 코드 블록이나 표만 쓴 곳에는 `[ja]`를 쓰지 않는다.\n"
           "- 대사만 옮긴다. 다른 줄은 옮기지 않는다. 알림 줄은 ` | 같은 뜻의 일본어`까지 그 줄에 쓴다. 대사 없이 작업 줄만 쓴 답에는 `[ja]`를 쓰지 않는다.\n"
           "- 일본어에서만 문장마다 맨 앞에 감정 하나를 붙인다: [normal] [angry] [happy] [sad] [shy] [soft](다정함). 애매하면 normal이다. 다른 괄호, 설명, 로마자, 한글, 이모지는 쓰지 않는다.\n"
           "- 뜻은 더하거나 빼지 않는다. 말투는 한국어 글의 부드러움이 아니라 아래 말투 설명을 세기 그대로 따라, 1인칭, 상대를 부르는 말, 어미, 문장 길이만 들어도 누구인지 알게 한다. 거친 사람은 질문과 다정한 말도 거칠게(んだよ, じゃねぇ, ！), 차분한 사람은 절제해서 말한다. 1인칭과 상대를 부르는 말은 한국어에 없어도 자연스러우면 넣는다. "
           "설명에 없으면 だよ·だね·かな 같은 흔한 어미를 피하고, 정해진 상황의 입버릇은 그 상황에만 쓴다." +
           (persona.dub.empty() ? std::string() : "\n\n" + persona.dub) + (nameNote.empty() ? std::string() : "\n\n" + nameNote) +
           "\n\n답이 아무리 길어도 한국어 대사를 쓸 때마다 바로 뒤에 `[ja]`와 그 일본어를 빠뜨리지 않는다.";
}

struct Rules {
    answercheck::Context check; std::string said;  // said: 이번 말과 바로 앞의 사용자 말
    bool scened = false, voiced = true;            // voiced: 일본어를 번갈아 받는 답. 아니면 표시를 찾지 않고 한국어만 나눈다
    std::string source{};                          // 앞의 답들. 거기 있던 영어 글을 옮긴 것은 속말이 아니다
};
struct Block { std::string korean, japanese; size_t heard = 0; };  // 화면에 보인 한국어 한 덩어리와 그 일본어(받은 그대로). heard: 음성으로 보낸 조각 수

class Reader : public onecall::Sentences {
public:
    explicit Reader(Rules r) : rules_(std::move(r)), plain_(rules_.check.expectKorean && !leak::foreign(rules_.said)) {
        const std::string& s = rules_.said;
        foreign_ = answercheck::asksOtherLanguage(s) || dubtext::hasKana(s) || has(s, "일본") || has(s, "외국");
    }

    void feed(const std::string& d) override { letters_.feed(d, [&](const std::string& ch) { put(ch); }); }
    // whole: 답이 끝까지 왔다. 아니면(끊김, 길이 한도) 온전한 문장까지만 쓰고 작업·기억·알림은 버린다
    void finish(bool whole) override {
        if (!tripped) {
            if (ja_) { settle(); if (ja_ && whole) endJapanese(); else if (ja_ && !mute_) { std::string held = clean_.feed(mixed_.finish()); held += clean_.finish(); held = address_.feed(held); push(pieces_.stop(held + address_.cut())); } }  // settle 이 한국어로 돌아오면 남은 글은 unit_ 에 있다
            if (!tripped && !ja_ && (whole || (!fence_ && !table_ && ended(unit_.substr(line_)) && !unsure(unit_.substr(line_))))) take();
        }
        endBlock();
        if (!whole || tripped) return;
        lines = {true, clean(raw_)}; splitMemory(lines);
    }

    std::string shown, scene, emotion;    // shown: 화면에 이어진 대사
    const char* tripped = nullptr;        // 걸린 점검의 이름. 걸린 문장부터는 보이지도 말하지도 않는다
    bool flagged = false;                 // 걸린 것이 답 점검(answercheck)인가. 아니면 망가진 답이다
    ChatResult lines{false, ""};          // 답이 끝까지 왔을 때만: 앱의 줄을 뗀 것. 화면과 맥락에는 lines.text 가 아니라 shown 을 쓴다
    std::string omitted;                  // 화면에서 뺀 일본어: 그 줄에 감정 표시가 없어 더빙인지 답의 글인지 알 수 없는 것
    std::vector<Block> blocks{Block{}};
    size_t from = npos;                   // 이 덩어리부터는 온 일본어로 말하지 못한다(빠짐, 차례가 틀림, 읽을 수 없음)
    // 따로 번역할 남은 한국어. 점검에 걸려 멈춘 답은 번역하지 않는다
    std::string rest() const override {
        std::string s; if (tripped) return s;
        for (size_t i = from; i < blocks.size(); ++i) if (!blocks[i].korean.empty()) s += (s.empty() ? "" : "\n") + blocks[i].korean;
        return s;
    }
    bool stopped() const override { return tripped != nullptr; }
    std::string head() const { return scene_.empty() ? std::string() : scene_ + "\n"; }  // 맥락과 /debug 에 대사 앞에 남길 지문 줄

private:
    std::string clean(const std::string& s) const { return rules_.voiced ? dubtext::withoutTags(s, rules_.said) : s; }  // 한국어에 남은 감정 표시
    static bool has(const std::string& s, const char* w) { return s.find(w) != npos; }
    static bool gap(const std::string& ch) { return ch == " " || ch == "\t" || ch == "\r" || ch == "\n" || ch == "　"; }
    static std::string trimmed(const std::string& s) { const size_t a = s.find_first_not_of(" \t\r\n"); return a == npos ? std::string() : s.substr(a, s.find_last_not_of(" \t\r\n") - a + 1); }
    static bool opens(const std::string& s, const char* w) { return s.compare(0, std::strlen(w), w) == 0; }
    static std::string undecorated(const std::string& s) { const size_t a = s.find_first_not_of(" \t*_`>-#"); return a == npos ? std::string() : dubtext::lower(s.substr(a)); }
    static bool closing(const std::string& ch) { return ch == "]" || ch == "］" || ch == "】"; }
    static bool opening(const std::string& ch) { return ch == "[" || ch == "［" || ch == "【"; }
    enum class Mark { None, Ja, Ko };
    static Mark markOf(const std::string& word) {
        const std::string w = dubtext::lower(trimmed(word));
        for (const char* x : {"ja", "jp", "jpn", "japanese", "일본어", "日本語"}) if (w == x) return Mark::Ja;
        for (const char* x : {"ko", "kr", "kor", "korean", "한국어", "韓国語"}) if (w == x) return Mark::Ko;
        return Mark::None;
    }
    // 줄 맨 앞의 깨진 표시: `(ja)`, `<ko>`, `ja:`, 닫히지 않은 `[ja`. line 은 이제까지 온 그 줄이다
    static Mark loose(const std::string& line) {
        size_t a = line.find_first_not_of(" \t*_`"); if (a == npos || line.size() - a > 16) return Mark::None;
        const bool open = std::strchr("[(<{", line[a]) != nullptr; if (open) ++a;
        size_t b = a; while (b < line.size() && std::isalpha(static_cast<unsigned char>(line[b]))) ++b;
        const std::string end = line.substr(b); if (!(end == ":" || end == "：" || (open && (end == "]" || end == ")" || end == ">" || end == "}" || end == "\n")))) return Mark::None;
        return markOf(line.substr(a, b - a));
    }
    // 앱의 줄이 든 줄인가. 문장 부호가 있어도 줄이 끝날 때까지 나누지 않는다
    static bool tagged(const std::string& line) {
        const std::string low = dubtext::lower(line), head = undecorated(line);
        for (const char* w : {"[task", "[mem", "[remind"}) if (has(low, w)) return true;
        for (const char* w : {"[scene:", "[기억", "mem:new", "(mem:", "【mem"}) if (opens(head, w)) return true;
        return false;
    }
    static bool oneLineFence(const std::string& line) { size_t n = 0; for (size_t p = line.find("```"); p != npos; p = line.find("```", p + 3)) ++n; return n % 2 == 0; }
    // 문장이 끝났는가: 끝맺는 부호, 그 뒤에 닫는 따옴표나 별표. "1." 같은 목록 번호는 아니다
    static bool ended(const std::string& line) {
        std::string s = trimmed(line);
        for (bool more = true; more;) { more = false; for (const char* w : {"\"", "'", "”", "’", ")", "」", "』", "*", "_", "`"}) { const size_t n = std::strlen(w); if (s.size() > n && s.compare(s.size() - n, n, w) == 0) { s.resize(s.size() - n); more = true; } } }
        if (s.find_first_not_of("0123456789.") == npos && !s.empty() && s[0] != '.') return false;
        for (const char* w : {".", "!", "?", "…", "。", "！", "？", "♪"}) { const size_t n = std::strlen(w); if (s.size() >= n && s.compare(s.size() - n, n, w) == 0) return true; }
        return false;
    }
    static bool structured(const std::string& s) {  // 줄 앞에 있어야 뜻이 있는 글: 목록, 제목, 인용, 코드, 표
        if (opens(s, "```") || s[0] == '|' || s[0] == '#' || s[0] == '>' || opens(s, "- ") || opens(s, "* ") || opens(s, "• ") || opens(s, "+ ")) return true;
        size_t d = 0; while (d < s.size() && s[d] >= '0' && s[d] <= '9') ++d;
        return d && d + 1 < s.size() && (s[d] == '.' || s[d] == ')') && s[d + 1] == ' ';
    }

    void put(const std::string& ch) {
        if (tripped) return;
        if (colon_ && !gap(ch)) { colon_ = false; if (ch == ":" || ch == "：") return; }  // `[ja]:`
        if (ja_) japanese(ch); else korean(ch);
    }

    // ---- 한국어 ----
    void korean(const std::string& ch) {
        if (table_ && ch != "|" && !gap(ch) && trimmed(unit_.substr(line_)).empty()) take();
        unit_ += ch;
        if (rules_.voiced && closing(ch) && marked(ch.size())) return;
        if (rules_.voiced && !fence_ && !table_ && !mid_) if (const Mark m = loose(unit_.substr(line_)); m != Mark::None) { turn(m, line_); return; }
        const std::string line = unit_.substr(line_), t = untagged(trimmed(line));
        if (ch == "\n") {
            if (opens(t, "```") && !oneLineFence(t)) { fence_ = !fence_; if (!fence_) { take(); return; } }
            else if (!fence_ && opens(t, "|")) table_ = true;
            else if (!fence_ && (table_ || !t.empty())) { take(); return; }
            line_ = unit_.size();
        } else if (gap(ch) && !fence_ && !opens(t, "|") && !opens(t, "```") && ended(line) && !tagged(line) && !unsure(line)) { take(); mid_ = true; }
    }
    static std::string untagged(const std::string& s) { return opens(s, "[") || opens(s, "［") ? trimmed(dubtext::withoutTags(s, {})) : s; }  // 앞의 감정 표시를 뗀 것
    // 감정 표시로 시작했거나 그런 줄에 이어진 줄은, 한글이나 가나가 나와 어느 말인지 알 때까지 나누지 않는다: `[normal] **1. 材料のじゅんび**`(PR #172 R2-2)
    bool unsure(const std::string& line) const { const std::string t = trimmed(line); return rules_.voiced && !foreign_ && (stray_ || untagged(t) != t) && !dubtext::hasHangul(line) && !dubtext::hasKana(line); }
    // 방금 닫힌 괄호가 `[ja]`나 `[ko]`이면 거기서 나눈다. 백틱 안과 코드 안(줄 맨 앞이 아닐 때)은 답의 글이다
    // shortcut: 답이 백틱 없이 보여 주는 `[ja]`도 표시로 본다. 앱의 더빙 표시를 설명하는 답이 잦아지면 넓힌다
    bool marked(size_t close) {
        const std::string line = unit_.substr(line_); size_t at = npos, open = 0;
        for (const char* w : {"[", "［", "【"}) if (const size_t p = line.rfind(w); p != npos && (at == npos || p > at)) { at = p; open = std::strlen(w); }
        if (at == npos || line.size() - at > 24) return false;
        const std::string word = line.substr(at + open, line.size() - close - at - open); const Mark m = markOf(word);
        if (m == Mark::None) return false;
        const std::string before = line.substr(0, at); const bool head = undecorated(before).empty(), first = head && !mid_;  // first: 정말 줄의 맨 앞
        if ((fence_ && !head) || (std::count(before.begin(), before.end(), '`') % 2 && !first)) return false;
        if (!first && static_cast<unsigned char>(word[0]) >= 0x80) return false;  // 문장 가운데의 [일본어]는 답의 글일 수 있다
        turn(m, line_ + (head ? 0 : at)); return true;
    }
    void turn(Mark m, size_t keep) {  // keep: 표시 앞에 남길 글의 길이
        unit_.resize(keep); take(); stray_ = false; gap_.clear(); fresh_ = colon_ = true; loose_ = npos;
        if (!tripped) { if (m == Mark::Ja) beginJapanese(); else nextBlock(); }
    }
    void take() { std::string s; s.swap(unit_); const bool mid = mid_; line_ = 0; fence_ = table_ = mid_ = false; emit(s, mid); }
    void emit(const std::string& unit, bool mid) {  // mid: 앞 조각과 같은 줄이다
        const size_t a = unit.find_first_not_of(" \t\r\n"); if (a == npos) { gap_ += unit; return; }
        const size_t b = unit.find_last_not_of(" \t\r\n"); const std::string body = unit.substr(a, b - a + 1);
        std::string sep = gap_ + unit.substr(0, a); gap_ = unit.substr(b + 1);
        if (fresh_) {  // 표시 앞뒤의 줄바꿈은 답의 것이 아니다
            sep = std::count(sep.begin(), sep.end(), '\n') > 1 ? "\n\n" : " ";
            const size_t last = shown.rfind('\n'); const std::string prev = shown.substr(last == npos ? 0 : last + 1);
            if (sep == " " && (structured(body) || opens(prev, "```") || opens(prev, "|"))) sep = "\n";
        }
        fresh_ = false;
        if (shown.empty()) sep.clear();
        if (raw_.empty() && rules_.scened && opens(body, "[scene:")) { raw_ = scene_ = body; return; }
        ChatResult u{true, clean(body)}; splitMemory(u);
        const bool tag = u.text != body && !tagged(body), same = stray_ && mid;
        if (dubtext::hasHangul(u.text)) stray_ = false;
        else if (rules_.voiced && !foreign_ && !opens(body, "```") && (same || (tag && trimmed(u.text).empty()) || (dubtext::hasKana(u.text) && (stray_ || dubbed(body, u.text))) || (stray_ && dubtext::hasHan(u.text)))) {  // 표시 없이 온 일본어. 바로 앞의 앱 줄도 일본어 안의 것이었다
            if (tag) stray_ = true;  // 감정 표시로 시작한 줄은 끝까지, 표는 마지막 줄까지 더빙이다. 그 뒤의 줄은 한글이나 `[ko]`가 올 때까지 더빙이 이어진 것일 수 있다(PR #172 R2-2)
            else if (!same && u.text == body) omitted += (omitted.empty() ? "" : "\n") + u.text;  // 감정 표시가 없으면 더빙인지 답의 글인지 알 수 없다. 말없이 버리지 않는다(PR #172 R1-3)
            if (loose_ != npos) { raw_.resize(loose_); loose_ = npos; }
            return;
        }
        if (plain_ && !tagged(body) && !opens(body, "```") && leak::sentence(u.text, rules_.said, rules_.source)) { tripped = "모델의 속말"; return; }  // 이 문장부터는 보이지도 말하지도 않는다(#175)
        if (!tagged(body)) loose_ = npos;
        raw_ += (raw_.empty() ? "" : tagged(body) || shown.empty() || tagged(raw_.substr(raw_.rfind('\n') + 1)) ? "\n" : sep) + body;  // 앱의 줄은 앞뒤로 줄을 바꾼다
        if (rules_.scened && opens(u.text, "[scene:")) if (const size_t end = u.text.find(']'); end != npos) u.text = trimmed(u.text.substr(end + 1));  // 맨 앞이 아닌 지문 줄: 표시는 보이지 않는다
        if (trimmed(u.text).empty()) return;
        if (full_) return;
        std::string text = u.text;
        if (shown.empty() && !scene_.empty()) {
            ChatResult s{true, scene_ + "\n" + text}; cleanScene(s);
            scene = s.scene; emotion = s.emotion; text = s.text;
            scene_ = scene.empty() ? std::string() : "[scene:" + (emotion.empty() ? std::string("none") : emotion) + "] " + scene;  // 나눌 수 없는 지문 줄은 표시만 떼어 대사로 둔다
        }
        const std::string next = shown + sep + text, all = head() + next;
        if (all.size() > kMaxReplyBytes) { full_ = true; from = (std::min)(from, blocks.size() - 1); return; }  // 화면의 길이 상한. 보이지 않은 글은 말하지도 않는다
        answercheck::Context check = rules_.check; if (!shown.empty()) check.expectKorean = false;  // 첫 문장이 나간 뒤에는 언어 점검으로 자르지 않는다(Issue #168 결정 8086557674). 다른 점검은 그대로 본다
        if (const char* why = answercheck::violation(all, check)) { tripped = why; flagged = true; return; }
        if (rules_.voiced) if (const char* why = dubtext::broken(plain_ ? leak::own(next, rules_.said, rules_.source) : next, rules_.said, true, true)) { tripped = why; return; }
        shown = next; Block& block = blocks.back(); block.korean += (block.korean.empty() ? "" : sep) + text;
        if (onShow) onShow(sep + text);
    }

    // 한국어 자리에 온 일본어가 `[ja]`를 빠뜨린 더빙인가: 감정 표시가 붙었거나, 일본어 부호로 끝난 문장이다. 목록, 표, 부호 없는 낱말은 답의 글이다
    // shortcut: 일본어 부호로 끝난 예문은 답의 글이어도 화면에서 빠지고 omitted 에만 남는다. 예문을 청하는 일이 잦아지면 뒤에 오는 일본어와 견준다
    static bool dubbed(const std::string& body, const std::string& text) {
        if (text != body) return true;
        if (structured(body)) return false;
        for (const char* w : {"。", "！", "？", "…"}) { const size_t n = std::strlen(w); if (body.size() >= n && body.compare(body.size() - n, n, w) == 0) return true; }
        return false;
    }

    static bool rowed(const std::string& s) {  // 마지막 줄이 표의 줄인가. 줄 앞의 감정 표시는 뺀다
        const std::string t = trimmed(s); const size_t nl = t.rfind('\n'); std::string line = t.substr(nl == npos ? 0 : nl + 1);
        if (line[0] == '[') if (const size_t e = line.find(']'); e != npos) line = trimmed(line.substr(e + 1));
        return line[0] == '|';
    }

    // ---- 덩어리 ----
    void nextBlock() { endBlock(); if (!blocks.back().korean.empty() || !blocks.back().japanese.empty()) blocks.emplace_back(); ja_ = false; }
    void endBlock() {
        const Block& b = blocks.back();
        if (!b.heard && prosaic(b.korean)) from = (std::min)(from, blocks.size() - 1);
    }
    static bool prosaic(const std::string& korean) {  // 코드와 표 말고 읽을 대사가 있는가
        std::string prose, plain; dubtext::codeLines(korean, &prose);
        for (size_t at = 0; at < prose.size();) { const size_t nl = prose.find('\n', at), next = nl == npos ? prose.size() : nl + 1; const std::string line = trimmed(prose.substr(at, next - at)); at = next; if (!opens(line, "|")) plain += line; }
        return dubtext::hasHangul(plain) || !dubtext::latinWords(plain).empty();
    }

    // ---- 일본어 ----
    void beginJapanese() {
        ja_ = true; undecided_ = near_ = true; hangul_ = bracket_ = skip_ = false; hold_.clear(); mixed_ = {}; clean_ = {}; address_ = {};
        const Block& b = blocks.back(); mute_ = b.korean.empty() || !b.japanese.empty();
        if (b.korean.empty()) from = (std::min)(from, blocks.size());  // 어느 말의 일본어인지 믿을 수 없다. 뒤의 것도 쓰지 않는다
    }
    void japanese(const std::string& ch) {
        hold_ += ch;
        if (undecided_ && !hangul_) if (const Mark m = loose(hold_); m != Mark::None) { bracket_ = false; hold_.clear(); leave(m); return; }
        if (opening(ch) && !bracket_) { bracket_ = true; open_ = hold_.size() - ch.size(); word_ = hold_.size(); return; }
        if (bracket_) {
            const std::string word = dubtext::lower(hold_.substr(word_));
            for (const char* w : {"task:", "mem:", "remind:", "scene:"}) if (word == w) {  // 앱의 줄은 제 줄에 있을 때만 앱의 줄이다. 일본어에 붙어 온 것은 그 줄 끝까지 버린다
                const std::string line = hold_.substr(open_); const bool own = undecided_ && !hangul_ && trimmed(hold_.substr(0, open_)).empty(); hold_.resize(open_);
                if (own) { const size_t was = raw_.size(); toKorean(line); loose_ = was; } else { settle(); if (ja_) { bracket_ = false; skip_ = true; } else replay(line); }
                return;
            }
            if (closing(ch)) {
                bracket_ = false;
                const Mark m = markOf(word.substr(0, word.size() - ch.size()));
                if (m != Mark::None) { hold_.resize(skip_ ? 0 : open_); skip_ = false; leave(m); return; }
            } else if (ch != "\n" && word.size() < 24) return;
            else bracket_ = false;
        } else if (undecided_ && !hangul_) {
            const std::string head = trimmed(hold_);
            if (head == "```") { const std::string line = hold_; hold_.clear(); toKorean(line); return; }
            if (head[0] == '|' && ch != "\n") return;  // 표의 줄: 어느 말의 표인지는 줄이 끝난 뒤 settle 이 정한다
            size_t i = 0; const unsigned cp = answercheck::impl::nextCode(ch, i);
            if (answercheck::impl::isHangul(cp)) hangul_ = true;
            else if (dubtext::hasKana(ch) || (cp >= 0x3400 && cp <= 0x9FFF)) undecided_ = false;
        }
        if (skip_) { if (ch == "\n") { skip_ = false; hold_.clear(); undecided_ = true; hangul_ = near_ = false; } return; }
        if (ch == "\n") { settle(); if (ja_) { undecided_ = true; hangul_ = near_ = false; } return; }
        if (!undecided_) sink();
    }
    void leave(Mark m) {  // 일본어를 받다가 표시를 만났다
        settle(); if (!ja_) { turn(m, unit_.size()); return; }  // 그 줄은 표시를 빠뜨린 한국어였다
        colon_ = true;
        if (m == Mark::Ko) { endJapanese(); nextBlock(); fresh_ = true; gap_.clear(); }
        else { undecided_ = true; hangul_ = false; }
    }
    // 정하지 못한 줄이 끝났다(답이 끝나거나 끊긴 때도). 가나 없이 한글로 시작한 줄은 `[ko]`를 빠뜨린 한국어다. `[ja]` 바로 뒤이거나 방금 쓴 한국어를 되풀이한 것이면 잘못 쓴 일본어다
    void settle() {
        bracket_ = false; if (skip_) { skip_ = false; hold_.clear(); return; }
        if (const std::string row = trimmed(hold_); undecided_ && row[0] == '|' && (dubtext::hasHangul(row) || (!dubtext::hasKana(row) && !dubtext::hasHan(row) && !rowed(blocks.back().japanese)) || (shown[0] != '|' && !has(shown, "\n|")))) { std::string line; line.swap(hold_); toKorean(line); return; }  // 보인 표를 일본어로 또 쓴 것은 음성에서 뺀다(Unmark). 보인 표가 없으면 답의 표다
        if (hangul_ && !dubtext::hasKana(hold_) && !(near_ && trimmed(blocks.back().japanese).empty()) && trimmed(hold_) != blocks.back().korean) { std::string line; line.swap(hold_); toKorean(line); return; }
        sink();
    }
    void toKorean(const std::string& line) { endJapanese(); nextBlock(); fresh_ = true; gap_.clear(); replay(line); }
    void replay(const std::string& line) { dubtext::Letters all; all.feed(line, [&](const std::string& ch) { put(ch); }); }
    void sink() { std::string s; s.swap(hold_); blocks.back().japanese += s; if (!mute_) push(pieces_.feed(address_.feed(clean_.feed(mixed_.feed(s))))); }
    void endJapanese() {
        sink(); if (!mute_) { std::string left = clean_.feed(mixed_.finish()); left += clean_.finish(); push(pieces_.feed(address_.feed(left) + address_.finish(), true)); }
        else pieces_.stop();
        Block& b = blocks.back(); b.japanese = trimmed(b.japanese); ja_ = false; undecided_ = false;
    }
    void push(const std::vector<dubtext::Part>& v) {
        for (const auto& p : v) {
            if (mute_ || blocks.size() - 1 >= from) return;
            if (dubtext::wrong(p.text, first_) || (plain_ && leak::sentence(p.text, rules_.said, rules_.source))) { mute_ = true; return; }  // 이 덩어리의 나머지는 읽지 않는다
            first_ = false; ++blocks.back().heard; if (onSpeak) onSpeak(p);
        }
    }

    Rules rules_; bool foreign_ = false, full_ = false, plain_;  // plain_: 모델의 속말을 가릴 답인가
    dubtext::Letters letters_;
    std::string unit_, gap_, raw_, scene_; size_t line_ = 0; bool fence_ = false, table_ = false, fresh_ = false, mid_ = false, colon_ = false, stray_ = false;  // stray_: `[ja]` 없이 온 더빙 뒤다, mid_: unit_ 이 줄의 가운데에서 시작한다, unit_: 아직 내보내지 않은 글, line_: 그 마지막 줄의 시작, raw_: 온 한국어 전부, fresh_: `[ko]` 바로 뒤
    std::string hold_; size_t open_ = 0, word_ = 0, loose_ = npos; bool ja_ = false, undecided_ = false, near_ = false, hangul_ = false, bracket_ = false, mute_ = false, first_ = true, skip_ = false;  // hold_: 일본어인지 아직 모르는 글, near_: `[ja]`와 같은 줄, skip_: 버리는 앱 줄, loose_: 표시 없이 일본어 뒤에 온 앱 줄이 raw_ 에서 시작하는 곳
    hangulread::Mixed mixed_; dubtext::Unmark clean_; dubtext::Addresses address_; dubtext::Pieces pieces_;
};

}  // namespace sentences
