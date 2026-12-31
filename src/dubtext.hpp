#pragma once
// 더빙의 글 규칙(순수 함수, 소리와 통신 없음). 번역이나 일본어를 읽을 조각으로 나누기, 한 호출로 온 답에서 한국어와 일본어 가르기(Issue #158), 읽지 말 것 거르기.
#include <algorithm>
#include <cstring>
#include <string>
#include <utility>
#include <vector>
#include "answercheck.hpp"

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

// 번역의 감정 표시 "[angry]" 를 떼어 내고 표시마다 나눈다(Issue #117). 표시 뒤의 글은 다음 표시까지 그 감정이다. 맨 뒤의 표시는 글이 없어도 남는다.
// 표시가 없거나 모르는 낱말이면 보통이다. 영문자가 아닌 대괄호([0] 같은 것)는 글로 남긴다.
inline std::vector<Part> segments(const std::string& text) {
    auto bracket = [&](size_t at, const char* ascii, const char* wide) -> size_t {
        if (text[at] == ascii[0]) return 1;
        return text.compare(at, 3, wide) == 0 ? 3 : 0;
    };
    std::vector<Part> out{{"", "normal"}};
    for (size_t i = 0; i < text.size();) {
        if (const size_t open = bracket(i, "[", "\xEF\xBC\xBB")) {  // ［
            size_t j = i + open; std::string word;
            while (j < text.size() && word.size() <= 12 && ((text[j] >= 'a' && text[j] <= 'z') || (text[j] >= 'A' && text[j] <= 'Z')))
                word += static_cast<char>(text[j++] | 0x20);
            const size_t close = j < text.size() ? bracket(j, "]", "\xEF\xBC\xBD") : 0;  // ］
            if (close && !word.empty() && word.size() <= 12) {
                const bool known = word == "normal" || word == "angry" || word == "happy" || word == "sad" || word == "shy" || word == "soft";
                out.push_back({"", known ? word : "normal"});
                i = j + close; continue;
            }
        }
        out.back().text += text[i++];
    }
    return out;
}

// 감정마다 나눈 글을 문장으로 나눈다
inline std::vector<Part> tagged(const std::string& text) {
    std::vector<Part> merged;  // 같은 감정이 이어지면 합쳐 전처럼 나눈다
    for (const Part& s : segments(text)) {
        if (!letters(s.text) || s.text.find_first_not_of(" \r\n\t") == std::string::npos) continue;
        if (!merged.empty() && merged.back().emotion == s.emotion) merged.back().text += s.text;
        else merged.push_back(s);
    }
    std::vector<Part> out;
    for (const Part& s : merged) for (std::string& piece : sentences(s.text)) out.push_back({std::move(piece), s.emotion});
    return out;
}

inline bool hasKana(const std::string& s) {  // 히라가나·가타카나(3040~30FF)
    for (size_t i = 0; i + 1 < s.size(); ++i) if (static_cast<unsigned char>(s[i]) == 0xE3 && static_cast<unsigned char>(s[i + 1]) >= 0x81 && static_cast<unsigned char>(s[i + 1]) <= 0x83) return true;
    return false;
}
inline std::string lower(std::string s) { for (char& c : s) if (c >= 'A' && c <= 'Z') c = static_cast<char>(c + 32); return s; }

inline bool hasHan(const std::string& s) {  // 한자(4E00~9FFF)
    for (size_t i = 0; i < s.size(); ++i) { const unsigned char c = static_cast<unsigned char>(s[i]); if ((c >= 0xE5 && c <= 0xE9) || (c == 0xE4 && i + 1 < s.size() && static_cast<unsigned char>(s[i + 1]) >= 0xB8)) return true; }
    return false;
}

// 줄 앞이 아닌 곳에 붙어 온 표시(한국어 줄 끝, 인용·목록 부호 뒤)를 찾아 답의 끝을 돌려준다. 없으면 npos (R1-2)
// 답이 일부러 보여 주는 표시는 두어야 해서 뒤의 글로 가른다: 뒤가 끝까지 일본어뿐이거나, `[ja]` 바로 뒤에 감정 표시가 이어질 때만 더빙 부분이다. 따옴표 안과 `:` 뒤의 예문은 둔다.
// more: 이 글 뒤에 바른 `[ja]` 줄이 따로 왔다. 그러면 앞의 `[ja]`와 일본어 예문은 일부러 쓴 것일 수 있어 두고, 확실한 것만 뺀다
// shortcut: 소개하는 말 없이 "이렇게 써. [ja]"처럼 문장 뒤에 표시만 보여 주고 끝낸 답에서는 그 표시가 빠진다. 앱의 더빙 표시를 설명하는 답이 잦아지면 지시에 적는다
inline size_t gluedMark(const std::string& text, bool more) {
    constexpr size_t npos = std::string::npos; const std::string low = lower(text);
    const auto at = [&](size_t p, std::initializer_list<const char*> set) -> size_t { for (const char* w : set) if (low.compare(p, std::strlen(w), w) == 0) return std::strlen(w); return 0; };
    const auto ends = [&](size_t p, std::initializer_list<const char*> set) { for (const char* w : set) { const size_t n = std::strlen(w); if (p >= n && low.compare(p - n, n, w) == 0) return true; } return false; };
    const auto skip = [&](size_t p) { while (p < low.size()) { const size_t n = at(p, {" ", "\t", "\r", "\n", "*", ">", "-", "　"}); if (!n) break; p += n; } return p; };
    const auto tag = [&](size_t p, bool ja) -> size_t {  // p 의 표시 하나가 끝나는 곳. 아니면 0
        const size_t open = at(p, {"[", "［", "【"}); if (!open) return 0;
        const size_t word = ja ? at(p + open, {"japanese", "jpn", "ja", "jp", "일본어", "日本語"}) : at(p + open, {"normal", "angry", "happy", "sad", "shy", "soft"}); if (!word) return 0;
        const size_t close = at(p + open + word, {"]", "］", "】"}); return close ? p + open + word + close : 0;
    };
    const auto japanese = [](const std::string& s) { return (hasKana(s) || hasHan(s)) && !hasHangul(s); };
    for (size_t i = 0; i < text.size(); ++i) {
        const size_t ja = tag(i, true), end = ja ? ja : tag(i, false);
        if (!end) continue;
        const size_t line = text.rfind('\n', i) == npos ? 0 : text.rfind('\n', i) + 1;
        const bool same = ends(i, {"`", "\"", "'"}) && std::count(text.begin() + line, text.begin() + i, text[i - 1]) % 2;  // 그 줄에서 열려 있는 따옴표
        if (same || ends(i, {"“", "‘", "「", "『", "("})) continue;
        size_t lead = line;  // 줄 앞의 꾸밈: 빈칸, 별표, 인용·목록 부호, 번호
        while (lead < i) { size_t n = at(lead, {" ", "\t", "*", ">", "-", "+", "•", "·", "＞", "　"}); for (size_t d = lead; !n && d < i && (low[d] == '.' || low[d] == ')' || (low[d] >= '0' && low[d] <= '9')); ++d) if (low[d] == '.' || low[d] == ')') n = d > lead ? d + 1 - lead : 0; if (!n) break; lead += n; }
        const bool alone = lead >= i;
        size_t cut = alone ? line : i; while (cut && std::strchr(" \t\r\n*", text[cut - 1])) --cut;
        const bool closed = ends(cut, {".", "!", "?", "~", "…", "。", "！", "？", "♪"}), shown = ends(cut, {":", "：", "=", ",", "、"});
        const size_t next = skip(end); const std::string rest = low.substr(next); const bool broken = low.find('\n', end) < next;  // broken: 표시가 그 줄의 끝이다
        const size_t mood = ja ? tag(next, false) : 0;
        bool ours = rest.empty() && closed;
        if (mood) { const size_t s = skip(mood); ours = broken || closed || japanese(low.substr(s, low.find('\n', s) - s)); }
        else if (!rest.empty() && !shown && japanese(rest)) ours = !ja || (!more && (broken || (closed && !alone)));
        if (ours) return cut;
    }
    return npos;
}

// ---- 답 가르기(Issue #158) ----
// 오는 대로 넣으면 `[ja]` 줄 앞은 한국어 답, 뒤는 일본어로 가른다. 글이 어디서 나뉘어 와도 같다.
// shortcut: 줄 맨 앞의 `[ja]`는 코드 안에 있어도 표시로 본다. 답에 설정 파일 글이 그렇게 나오는 일이 생기면 코드 울타리를 본다
class Splitter {
public:
    bool marked = false; std::string korean, japanese;  // korean 은 표시를 만났거나 finish 한 뒤에 정해진다.
    void feed(const std::string& d) {
        if (marked) { japanese += d; return; }
        text_ += d;
        for (;;) {
            const size_t p = text_.find_first_not_of(" \t\r", line_);
            if (p != npos && lower(text_.substr(p, 4)) == "[ja]") { marked = true; korean = trimEnd(text_.substr(0, line_)); korean.resize((std::min)(korean.size(), gluedMark(korean, true))); japanese = text_.substr(p + 4); return; }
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
            if (hasKana(after) && !hasHangul(after) && !before.empty()) { korean = before; break; }
        }
        korean.resize((std::min)(korean.size(), gluedMark(text_, false)));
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
// 줄 맨 앞이 세로줄이면 표라서 그 줄을 통째로 뺀다(Issue #168). 하나뿐인 `*`, 낱말 안의 `#`, 영문자·숫자가 바로 붙은 `-`(명령어의 -m, 영하의 -5)는 둔다. 글자가 어디서 나뉘어 와도 결과가 같다.
class Unmark {
public:
    std::string feed(const std::string& d) { std::string out; letters_.feed(d, [&](const std::string& ch) { put(ch, out); }); return out; }
    std::string finish() { std::string out; if (!run_.empty()) end("", out); out += info_; info_.clear(); fence_ = false; return out; }
private:
    static bool word(const std::string& ch) { return ch.size() == 1 && ((ch[0] >= 'a' && ch[0] <= 'z') || (ch[0] >= 'A' && ch[0] <= 'Z') || (ch[0] >= '0' && ch[0] <= '9')); }
    void put(const std::string& ch, std::string& out) {
        if (row_) { if (ch != "\n") return; row_ = false; }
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
        if (head_ && ch == "|") { row_ = true; return; }
        out += ch; head_ = false;
    }
    void end(const std::string& next, std::string& out) {  // 같은 기호가 이어지다 끝났다
        const char c = run_[0]; const size_t n = run_.size(); const std::string run = run_; run_.clear();
        if (c == '*') { if (n == 1) { out += run; head_ = false; } }
        else if (c == '`') { if (head_ && n >= 3) fence_ = true; else head_ = false; }
        else if (c == '-' && word(next)) { out += run; head_ = false; }
        else bare_ = true;
    }
    Letters letters_; std::string run_, info_; bool head_ = true, tag_ = false, bare_ = false, fence_ = false, row_ = false;  // row_: 표의 줄 안, head_: 줄 맨 앞, tag_: 줄 앞의 감정 표시 안, bare_: 줄 앞의 기호를 뗀 뒤
};

// ---- 음성으로 보낼 일본어의 웹 주소 ----
// 웹 주소와 도메인 이름, 메일 주소를 정한 말로 바꾼다(결정 7992793337 ①). 그냥 빼면 앞뒤 말이 어색해진다. 화면의 한국어는 건드리지 않는다.
constexpr const char* kAddressWord = "画面のアドレス";
// 영문자·숫자·주소 부호가 이어지는 동안 모았다가 한 번에 본다. 글이 어디서 나뉘어 와도 결과가 같고, 주소가 없으면 바이트까지 그대로다. 주소 안의 `?`에서 문장이 갈리지 않게 조각내기보다 먼저 지난다.
// 파일 이름(.md .py 등), 버전, 소수, `C#`은 주소가 아니다. 흔한 끝(.com .org .jp .kr)은 대소문자를 가리지 않고, 낱말과 헷갈리는 끝(.net .io .app 등)은 모두 소문자일 때만 본다.
// shortcut: 한자·가나로 된 도메인, 주소 바로 뒤에 이어 쓴 일본어 경로, 숫자 IP, localhost 는 알아보지 못한다. 읽어 준 것이 나오면 넓힌다
class Addresses {
public:
    std::string feed(const std::string& d) {
        std::string out;
        for (const char c : d) { if (held(c)) { run_ += c; continue; } flush(out); out += c; }
        return out;
    }
    std::string finish() { std::string out; flush(out); return out; }
    std::string cut() { const std::string out = finish(); return out.find(kAddressWord) == npos ? out : std::string(); }  // 끊긴 글에서 쥐고 있던 것. 주소 끝의 `?`는 문장의 끝인지 주소의 가운데인지 알 수 없어 버린다
private:
    static constexpr size_t npos = std::string::npos;
    static bool alnum(char c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9'); }
    static bool among(char c, const char* set) { return c && std::strchr(set, c) != nullptr; }
    static bool label(char c) { return alnum(c) || c == '-' || c == '_'; }
    bool held(char c) const { return alnum(c) || among(c, "-._~:/?#@%&=+$") || (among(c, ",;!'()") && (run_.find("://") != npos || lower(run_).find("www.") != npos)); }
    // at 부터가 주소이면 그 끝을 돌려준다. 아니면 at
    size_t address(size_t at) const {
        const char before = at ? run_[at - 1] : '\0';
        if (alnum(before) || among(before, "._-/~@%+")) return at;  // 낱말이나 경로의 가운데
        const std::string low = lower(run_); size_t host = at, end = at;
        size_t scheme = at; while (scheme < run_.size() && alnum(run_[scheme])) ++scheme;
        const bool sure = (scheme > at && run_.compare(scheme, 3, "://") == 0) || (low.compare(at, 4, "www.") == 0 && at + 4 < run_.size() && alnum(run_[at + 4]));
        if (!sure) {
            size_t mail = at; while (mail < run_.size() && (label(run_[mail]) || among(run_[mail], ".%+"))) ++mail;
            if (mail > at && mail < run_.size() && run_[mail] == '@') host = mail + 1;
            std::string last; size_t labels = 0; end = host;
            for (size_t p = host;;) {
                size_t q = p; while (q < run_.size() && label(run_[q])) ++q;
                if (q == p) break;
                last = low.substr(p, q - p); end = q; ++labels;
                if (q >= run_.size() || run_[q] != '.') break;
                p = q + 1;
            }
            const std::string name = run_.substr(host, end - host), plain = low.substr(host, end - host);
            bool known = false;
            for (const char* t : {"com", "org", "jp", "kr"}) known = known || last == t;
            if (name == plain) for (const char* t : {"net", "edu", "gov", "info", "biz", "io", "dev", "app", "ai", "co", "me", "tv", "uk", "us", "eu", "de", "fr", "cn", "tw", "hk", "gg", "xyz", "site", "online", "shop", "store", "blog", "wiki", "cloud", "page", "link", "news", "be", "ly", "to"}) known = known || last == t;
            for (const char* t : {"asp.net", "ado.net", "vb.net", "ml.net", "java.net", "java.io", "socket.io"}) if (plain == t && host == at) known = false;  // 기술 이름
            if (labels < 2 || !known) return at;
            if (end < run_.size() && !among(run_[end], ":/?#.")) return at;
        }
        end = (end < run_.size() && run_[end] == '.') ? end : run_.size();  // 뒤의 경로와 물음까지 한 주소다
        while (end > at && among(run_[end - 1], ".,;:!?')")) --end;  // 문장의 부호는 남긴다
        return end;
    }
    void flush(std::string& out) {
        if (run_.find('.') == npos && run_.find("://") == npos) { out += run_; run_.clear(); return; }
        for (size_t i = 0; i < run_.size();) { const size_t end = address(i); if (end > i) { out += kAddressWord; i = end; } else out += run_[i++]; }
        run_.clear();
    }
    std::string run_;
};
// 다 온 글을 한 번에: 기호를 떼고 주소를 정한 말로 바꾼다
inline std::string spoken(const std::string& s) { Unmark u; Addresses a; std::string out = a.feed(u.feed(s)); out += a.feed(u.finish()); return out + a.finish(); }
inline std::string withoutAddresses(const std::string& s) { Addresses a; const std::string out = a.feed(s); return out + a.finish(); }

// ---- 일본어를 오는 대로 조각내기 ----
// `。`와 줄바꿈이 오면 바로, 겹쳐 쓰는 부호(！？…)는 그 뒤 글자가 온 때 내보낸다. 나누는 규칙과 감정 표시는 tagged 다. 줄 끝에 감정 표시만 오고 글이 다음 줄로 이어져도 그 감정으로 읽는다.
// 맨 처음 조각은 짧게 자른다. 첫 소리까지의 시간은 이 조각을 받는 시간과 합성하는 시간이고, 둘 다 길이를 따라 는다. 앞이 4글자(부호 포함) 이상인 첫 쉼표나 문장 끝, 또는 조사 뒤(afterParticle, release)다. 열린 「 『 안은 작품 제목일 수 있어 조사 뒤에서 자르지 않는다. 조각을 이으면 자르기 전의 글과 같다.
// 글자가 문장 중간에서 나뉘어 와도 문장(첫 조각은 쉼표나 조사까지)이 다 모인 뒤에만 나가므로, 이름은 온전한 채로 가나 바꾸기(Speaker)를 거친다.
class Pieces {
public:
    std::vector<Part> feed(const std::string& d, bool last = false) {
        std::vector<Part> out;
        letters_.feed(d, [&](const std::string& ch) {
            const bool ends = ender(ch), now = ch == "。" || ch == "\n";
            if (ch != "っ") release(out);
            held_ = false;
            if (open_ && !ends) cut(out, first_ ? 4 : 6);
            else if (first_ && !quoted_ && afterParticle(ch)) { if (kind(ch) == 1) held_ = true; else cut(out, last_[0] == "は" ? 5 : 6); }  // 부호를 기다리지 않는다(#158 R2-1)
            last_[2] = last_[1]; last_[1] = last_[0]; last_[0] = ch;
            if (ch == "「" || ch == "『") ++quoted_; else if (quoted_ && (ch == "」" || ch == "』")) --quoted_;
            rest_ += ch; open_ = ends && !now;
            if (now || (first_ && ch == "、")) cut(out, first_ ? 4 : 6);
        });
        if (last) { release(out); for (auto& p : tagged(rest_)) out.push_back(std::move(p)); rest_.clear(); }
        return out;
    }
    // 글이 중간에 끊겼다: 남은 것 가운데 온전한 문장까지만 내보내고 토막은 버린다. held: 앞의 거름(주소, 한글, 꾸밈)이 쥐고 있던 글. 그 안에 문장의 끝이 있을 수 있다
    std::vector<Part> stop(const std::string& held = {}) {
        std::vector<Part> out; if (const size_t n = whole(held)) out = feed(held.substr(0, n));
        release(out);  // 먼저: 짧은 앞 문장이 rest_ 에 함께 남아 있을 수 있다
        for (auto& p : tagged(rest_.substr(0, whole(rest_)))) out.push_back(std::move(p)); rest_.clear(); return out;
    }
private:
    static size_t whole(const std::string& s) { size_t end = 0; Letters all; std::string seen; all.feed(s, [&](const std::string& ch) { seen += ch; if (ender(ch)) end = seen.size(); }); return end; }  // 온전한 문장까지의 길이
    std::vector<Part> tagged(const std::string& s) const { return dubtext::tagged(led(s)); }
    std::string led(const std::string& s) const { return "[" + emotion_ + "]" + s; }
    static bool ender(const std::string& ch) { for (const char* e : {"!", "?", "\n", "。", "！", "？", "…"}) if (ch == e) return true; return false; }
    // 앞에서 끝난 말이 조사 を, は, に, へ 이고 ch 가 새 낱말의 첫 글자인가. 한자, 가타카나, 숫자, 영문으로 시작하는 낱말 앞만 본다(히라가나는 낱말이 이어지는지 알 수 없다).
    // 떨어져 따로 합성되면 다르게 읽히는 한자(は 앞의 光·左·枝·鯨, は 뒤의 今, を 뒤의 行·注, に 뒤의 保)와 늘인 소리 ー 앞도 뺀다(#158 R3-2).
    // shortcut: 낱말 사전 없이 글자로만 가른다. 조사로 보이는 글자가 든 낱말은 아는 것만 뺐다("は虫類", "気に入る", "やむを得ない", "間に合う"). 낱말 가운데가 잘리는 것이 보이면 여기에 더한다
    static int kind(const std::string& s) {  // 1 한자, 2 가타카나, 3 히라가나, 4 숫자와 영문
        size_t i = 0; const unsigned c = s.empty() ? 0 : answercheck::impl::nextCode(s, i);
        return (c >= 0x3400 && c <= 0x9FFF) || c == 0x3005 ? 1 : c >= 0x30A1 && c <= 0x30FE ? 2 : c >= 0x3041 && c <= 0x3096 ? 3 : (c < 0x80 && std::isalnum(static_cast<int>(c))) || (c >= 0xFF10 && c <= 0xFF19) ? 4 : 0;
    }
    bool afterParticle(const std::string& ch) const {
        auto in = [](const std::string& s, const char* set) { return !s.empty() && std::string(set).find(s) != std::string::npos; };
        const std::string &particle = last_[0], &before = last_[1];
        const int next = kind(ch), had = kind(before); const bool word = (next && next != 3) || ch == "「" || ch == "『", noun = (had && had != 3) || before == "」" || before == "』";
        if (ch == "ー") return false;
        if (particle == "を") return (word || (next == 3 && noun)) && !in(ch, "もばやはりる得以行注");  // "かをり" 같은 이름은 자르지 않는다
        if (!word) return false;
        if (particle == "は") return (noun || in(before, "にでとのられ")) && !in(before, "光左枝鯨") && !in(ch, "虫種行組今");
        if (particle == "に" && ((before == "間" && ch == "合") || (before == "役" && ch == "立") || (before == "身" && in(ch, "付着")))) return false;
        if (particle == "に") return ((noun && !in(before, "死気") && before != ch) || (before == "ん" && in(last_[2], "さくゃ"))) && !in(ch, "入関対応比反基際保");
        return particle == "へ" && noun && !in(ch, "理音");
    }
    // 조사 뒤의 첫 글자가 한자이면 바로 자르지 않고 다음 글자까지 본다. っ 이면 자르지 않는다: 뒤가 "言ってね。"뿐이면 그 한자가 다르게 읽힌다(#158 R4-1). 그 한자는 다음 조각의 첫 글자다
    void release(std::vector<Part>& out) {
        if (!held_) return;
        held_ = false; rest_.resize(rest_.size() - last_[0].size()); cut(out, last_[1] == "は" ? 5 : 6); rest_ += last_[0];
    }
    void cut(std::vector<Part>& out, size_t least) {  // 여기까지를 내보낸다. least 글자보다 짧으면 다음 것에 붙인다
        std::vector<Part> done = tagged(rest_);
        size_t n = 0; for (const auto& p : done) n += letters(p.text);
        if (n < least) return;
        emotion_ = segments(led(rest_)).back().emotion; rest_.clear(); first_ = false;
        for (auto& p : done) out.push_back(std::move(p));
    }
    Letters letters_; std::string last_[3], rest_, emotion_ = "normal"; bool first_ = true, open_ = false, held_ = false; int quoted_ = 0;  // held_: 한자 앞에서 자를지 다음 글자를 기다린다, open_: 겹쳐 쓰는 부호가 더 올 수 있다, quoted_: 열린 「 『 의 수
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

inline bool otherScript(const std::string& text) {  // 라틴, 한글, 한자, 가나, 그리스 문자가 아닌 글자가 셋 이상 이어진다
    int run = 0;
    for (size_t i = 0; i < text.size();) { const unsigned c = answercheck::impl::nextCode(text, i); run = (c >= 0x400 && c <= 0x10FF) || (c >= 0x1200 && c <= 0x1DFF) ? run + 1 : 0; if (run >= 3) return true; }
    return false;
}
// 읽으면 안 되는 조각인가: 한글이나 다른 문자가 남았거나, 앱이 쓰는 줄이나 `[ja]`가 섞였거나, 영어 메모다. 이 줄들은 버릴 뿐 하지도 저장하지도 않는다. first 는 답의 첫 조각인가
// shortcut: 일본어로 쓴 설명은 알아보지 못한다
inline bool wrong(const std::string& piece, bool first) {
    if (hasHangul(piece) || otherScript(piece)) return true;
    const std::string low = lower(piece);
    for (const char* w : {"[ja]", "[task", "[mem", "[remind", "[scene:"}) if (low.find(w) != std::string::npos) return true;
    if (memoWords(latinWords(piece)) >= 3) return true;
    if (first) { bool japanese = hasKana(piece); for (size_t i = 0; i < piece.size();) { const unsigned cp = answercheck::impl::nextCode(piece, i); japanese = japanese || (cp >= 0x3400 && cp <= 0x9FFF); } return !japanese; }
    return false;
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
// 다른 언어, 코드, 영어 글에 대해 물은 말의 답은 보지 않는다. sorted: 한국어 자리의 일본어를 이미 가렸다(sentences.hpp). 남은 일본어 줄은 답의 글이다
// shortcut: 낱말로만 본다. 앱의 말이 들지 않은 한글 메모는 놓친다. 놓치는 답이 재기에서 보이면 규칙을 넓힌다
inline const char* broken(const std::string& dialogue, const std::string& said, bool marked, bool sorted = false) {
    const std::string asked = lower(said);
    if (answercheck::asksOtherLanguage(said) || hasKana(said) || latinWords(said).size() >= 3) return nullptr;
    for (const char* w : {"코드", "스크립트", "명령어", "함수", "파이썬", "자바", "일본", "외국", "python", "html", "css", "sql", "json", "c++"}) if (asked.find(w) != std::string::npos) return nullptr;
    std::string prose; bool fenced = false;  // 코드 울타리를 뺀 글
    for (size_t at = 0; at < dialogue.size();) {
        const size_t nl = dialogue.find('\n', at), next = nl == std::string::npos ? dialogue.size() : nl + 1;
        const std::string line = dialogue.substr(at, next - at); at = next;
        if (line.find("```") != std::string::npos) { fenced = !fenced; continue; }
        if (fenced) continue;
        if (!sorted && hasKana(line) && !hasHangul(line)) return "일본어 줄이 답에 섞임";
        prose += line;
    }
    for (const char* w : {"작업 줄", "지문 줄", "알림 줄", "기억 줄", "한국어 부분", "일본어 부분"}) if (prose.find(w) != std::string::npos && said.find(w) == std::string::npos) return "지시에 대한 메모";
    size_t latin = 0, hangul = 0; const std::vector<std::string> have = latinWords(prose);
    if (memoWords(have) >= 3) return "영어 메모";
    for (const std::string& w : have) latin += w.size();
    for (size_t i = 0; i < prose.size();) { const unsigned cp = answercheck::impl::nextCode(prose, i); hangul += answercheck::impl::isHangul(cp); }
    return !marked && latin > hangul ? "영문자가 한글보다 많음" : nullptr;
}

}  // namespace dubtext
