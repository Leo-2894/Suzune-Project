// 답에 섞인 모델의 속말(Issue #175 바퀴 2): 지시를 되뇌는 영어 메모, 뜬금없는 다른 문자, 앱 안의 동작 이름. 화면, 더빙, 파일에 적을 글에서 함께 막는다.
// 말한 언어가 한국어이고 다른 언어나 코드를 청하지 않은 말에만 본다. 그런 말인지(answercheck::Context::expectKorean)는 부른 쪽이 먼저 본다.
#pragma once
#include <algorithm>
#include <cstring>
#include <initializer_list>
#include <set>
#include <string>
#include <utility>
#include <vector>
#include "dubtext.hpp"

namespace leak {

inline const std::vector<std::string>& codes() {  // 동작 표의 이름 가운데 점이 든 것. 표와 같은지는 onecall_tests 가 본다
    static const std::vector<std::string> v = {"open.file", "open.folder", "open.url", "find.file", "find.recent", "calendar.add", "volume.set", "volume.up", "volume.down", "brightness.set", "brightness.up", "brightness.down", "media.toggle", "media.next", "media.prev", "media.now", "window.min", "window.max", "window.restore", "window.pair", "window.list", "window.close", "file.copy", "file.move", "file.rename", "file.mkdir", "file.new", "file.write", "file.append", "file.zip", "file.unzip", "sys.time", "sys.battery", "sys.disk", "sys.memory", "sys.read", "file.count", "clip.summary", "clip.translate", "clip.set", "clip.edit", "remind.add", "remind.list", "remind.delete", "youtube.play", "youtube.next", "doc.read", "doc.ask", "doc.compare", "app.do", "pc.lock", "pc.off", "pc.sleep", "file.trash", "app.quit", "media.play", "media.pause", "media.seek", "settings.open", "steam.play"};
    return v;
}
// 영어 글, 코드, 다른 문자를 청했을 수 있는 말
inline bool foreign(const std::string& said) {
    if (answercheck::asksOtherLanguage(said) || dubtext::hasKana(said) || dubtext::latinWords(said).size() >= 3) return true;
    const std::string s = dubtext::lower(said);
    for (const char* w : {"코드", "스크립트", "명령어", "함수", "파이썬", "자바", "일본", "외국", "영작", "예문", "토익", "토플", "회화", "팝송", "가사", "명언", "원문", "발음", "인사말", "글자", "문자", "러시아", "아랍", "태국", "몽골", "인도", "히브리", "우크라이나", "python", "html", "css", "sql", "json", "c++", "api"}) if (s.find(w) != std::string::npos) return true;
    return false;
}
inline bool named(const std::string& text) {  // 동작 이름이 그대로 나왔는가. "file.new.txt" 같은 파일 이름은 아니고, `[task:…]` 줄은 다른 곳이 이미 가른다
    const auto word = [](char c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_' || c == '-'; };
    for (const std::string& k : codes()) for (size_t p = text.find(k); p != std::string::npos; p = text.find(k, p + 1)) {
        const size_t e = p + k.size(); const char a = p ? text[p - 1] : ' ', b = e < text.size() ? text[e] : ' ';
        if (!word(a) && !(a == ':' && p >= 6 && text.compare(p - 6, 6, "[task:") == 0) && a != '.' && a != '/' && a != '\\' && !word(b) && b != '(' && b != '/' && !(b == '.' && e + 1 < text.size() && word(text[e + 1]))) return true;
    }
    return false;
}
// 읽은 자료나 앞의 말에 있던 글을 옮긴 것인가. 조금 줄이거나 문장 부호를 바꿔도 이어진 두 낱말이 대개 같다
inline bool taken(const std::string& s, const std::string& source) {
    if (source.empty()) return false;
    const auto words = [](const std::string& t) { std::string o = " "; for (const std::string& w : dubtext::latinWords(t)) o += dubtext::lower(w) + " "; return o; };
    const auto letters = [](const std::string& t) { std::string o; for (const char c : dubtext::lower(t)) if (static_cast<unsigned char>(c) >= 0x80 || (c >= 'a' && c <= 'z')) o += c; return o; };
    const std::string flat = letters(s); if (!flat.empty() && letters(source).find(flat) != std::string::npos) return true;
    if (dubtext::otherScript(s)) return false;
    const std::vector<std::string> v = dubtext::latinWords(s); const std::string in = words(source); size_t same = 0;
    for (size_t i = 0; i + 1 < v.size(); ++i) same += in.find(" " + dubtext::lower(v[i]) + " " + dubtext::lower(v[i + 1]) + " ") != std::string::npos;
    return v.size() > 2 && same * 3 >= (v.size() - 1) * 2;
}
// 따옴표로 열거나 닫은 글귀인가. 속말은 따옴표로 시작하지 않는다
inline bool quoted(const std::string& s) {
    const size_t a = s.find_first_not_of(" \t\r\n-*0123456789.)"), b = s.find_last_not_of(" \t\r\n.,!?*"); if (a == std::string::npos || b == std::string::npos) return false;
    for (const char* q : {"\"", "“", "‘", "'", "「"}) if (s.compare(a, std::strlen(q), q) == 0) return true;
    for (const char* q : {"\"", "”", "’", "'", "」"}) { const size_t n = std::strlen(q); if (b + 1 >= n && s.compare(b + 1 - n, n, q) == 0 && s.find('"') == s.rfind('"') && s.find("“") == std::string::npos && s.find("‘") == std::string::npos) return true; }
    return false;
}
// 문장 하나가 속말인가. source: 이 답이 보고 있는 자료와 앞의 답. 흔한 낱말(need, only, then)만으로는 보지 않는다: 답의 꼴을 말하거나, 주어 없이 "Need …"로 적었거나, "We need to say …"일 때다
// shortcut: 메모에 쓰는 영어 낱말이 하나뿐인 짧은 토막("Okay.")과 한국어로 쓴 속말은 놓친다. 재기에서 보이면 넓힌다
inline bool sentence(const std::string& s, const std::string& said, const std::string& source = {}) {
    if (named(s) && !named(said) && !named(source)) return true;
    const size_t a = s.find_first_not_of(" \t\r\n"); if (a == std::string::npos || dubtext::hasHangul(s) || dubtext::hasKana(s) || s[a] == '|' || s.compare(a, 3, "```") == 0) return false;
    if (dubtext::otherScript(s)) return !taken(s, source);
    std::set<std::string> memo; bool lowered = false, about = false, tells = false, spoken = false, bare = false, plan = false; std::string before; size_t at = 0;  // about: 부탁이나 답의 꼴, tells: 말하고 답하는 낱말, spoken: 상대가 있는 말, bare: "Need say …", plan: "We need …"
    const auto one = [](const std::string& l, std::initializer_list<const char*> of) { return std::any_of(of.begin(), of.end(), [&](const char* k) { return l == k; }); };
    for (const std::string& w : dubtext::latinWords(s)) {
        const std::string l = dubtext::lower(w);
        about = about || one(l, {"user", "task", "prompt", "instruction", "instructions", "dialogue", "output", "format", "korean", "japanese"}); tells = tells || one(l, {"say", "answer", "reply", "respond", "response", "line", "final", "mention", "avoid", "remind", "reminder", "asks", "asked", "english"});
        spoken = spoken || one(l, {"you", "your", "he", "she", "they", "them", "him", "her", "me", "my", "us", "please", "thank", "thanks", "sorry", "don", "let"});
        bare = bare || (at == 1 && one(before, {"need", "needs", "must", "should"}) && !one(l, {"to", "you", "we", "i", "a", "an", "the", "he", "she", "they", "it", "help"}));
        plan = plan || (one(before, {"i", "we"}) && one(l, {"need", "should", "must"}));
        before = l; ++at;
        for (const char* k : {"need", "needs", "should", "must", "perhaps", "maybe", "probably", "user", "asks", "asked", "dialogue", "task", "line", "say", "only", "then", "output", "reply", "respond", "answer", "response", "format", "instruction", "instructions", "korean", "japanese", "english", "wait", "reminder", "remind", "final", "prompt", "avoid", "mention", "guess"}) if (l == k) { memo.insert(l); lowered = lowered || w == l; }
    }
    if (memo.size() < 2 || !lowered || quoted(s)) return false;
    return ((about && (!spoken || bare || plan || memo.count("user"))) || (tells && !spoken) || bare) && !taken(s, source);
}
struct Piece { std::string s; bool code; };
inline std::vector<Piece> pieces(const std::string& text) {  // 문장마다. 코드 울타리 안은 줄마다
    std::vector<Piece> v; bool fenced = false;
    for (size_t at = 0; at < text.size();) {
        const size_t nl = text.find('\n', at), next = nl == std::string::npos ? text.size() : nl + 1; const std::string line = text.substr(at, next - at); at = next;
        const bool fence = line.find("```") != std::string::npos; if (fence || fenced) { if (fence) fenced = !fenced; v.push_back({line, true}); continue; }
        for (size_t p = 0; p < line.size();) {
            size_t e = p; while (e < line.size() && !((line[e] == '.' || line[e] == '!' || line[e] == '?') && (e + 1 == line.size() || line[e + 1] == ' ' || line[e + 1] == '\n'))) ++e;
            e = (std::min)(e + 1, line.size()); while (e < line.size() && line[e] == ' ') ++e;
            v.push_back({line.substr(p, e - p), false}); p = e;
        }
    }
    return v;
}
// 답이 제 말로 쓴 부분. 자료에서 옮긴 외국어, 따옴표 안의 글귀, 속말이 아닌 외국어 문장은 뺀다. all 이면 자료에 없는 외국어 문장은 남긴다(다른 언어로 넘어간 답을 찾는 점검). 영어가 많다고 망가진 답으로 보거나 다시 받지 않게 한다
inline std::string own(const std::string& text, const std::string& said, const std::string& source, bool all = false) {
    std::string bare, out;
    for (size_t at = 0; at < text.size();) {
        const size_t nl = text.find('\n', at), next = nl == std::string::npos ? text.size() : nl + 1; std::string s = text.substr(at, next - at); at = next;
        if (s.find("```") == std::string::npos) for (const auto& [open, close] : {std::pair<const char*, const char*>{"\"", "\""}, {"“", "”"}, {"‘", "’"}, {"'", "'"}}) for (size_t a = s.find(open); a != std::string::npos;) {
            const size_t in = a + std::strlen(open), b = s.find(close, in); if (b == std::string::npos) break;
            const std::string w = s.substr(in, b - in); const bool phrase = !dubtext::hasHangul(w) && !dubtext::hasKana(w) && dubtext::latinWords(w).size() > 1;
            if (phrase) s.erase(in, b - in);
            a = s.find(open, (phrase ? in : b) + std::strlen(close));
        }
        bare += s;
    }
    for (const Piece& p : pieces(bare)) {
        if (p.code) { out += p.s; continue; }
        if (!dubtext::hasHangul(p.s)) { if (dubtext::hasKana(p.s) || (all && !taken(p.s, source)) || sentence(p.s, said, source)) out += p.s; else if (p.s.back() == '\n') out += '\n'; continue; }
        for (size_t i = 0; i < p.s.size();) {  // 한국어 사이에 옮겨 적은 영어: "첫 줄은 Only then … 이래"
            size_t e = i; while (e < p.s.size() && static_cast<unsigned char>(p.s[e]) < 0x80) ++e;
            const std::string run = p.s.substr(i, e - i); if (dubtext::latinWords(run).size() < 3 || !taken(run, source)) out += run; else if (run.back() == '\n') out += '\n';
            if (e == i) out += p.s[e++];
            i = e;
        }
    }
    return out;
}
// 글에서 속말을 뺀다. 속말이 하나라도 있으면 그 둘레의 영어 토막도 속말이다. 코드 울타리 안은 두고, 없으면 그대로 돌려준다
inline std::string cut(const std::string& text, const std::string& said, const std::string& source = {}) {
    if (foreign(said)) return text;
    const std::vector<Piece> v = pieces(text);
    if (std::none_of(v.begin(), v.end(), [&](const Piece& p) { return !p.code && sentence(p.s, said, source); })) return text;
    std::string out;
    for (const Piece& p : v) {
        const bool keep = p.code || p.s.find_first_not_of(" \t\r\n") == std::string::npos || (!sentence(p.s, said, source) && (dubtext::hasHangul(p.s) || quoted(p.s) || taken(p.s, source) || (dubtext::latinWords(p.s).empty() && !dubtext::otherScript(p.s))));
        if (keep) out += p.s; else if (p.s.back() == '\n') out += '\n';
    }
    const size_t a = out.find_first_not_of(" \t\r\n"); return a == std::string::npos ? std::string() : out.substr(a, out.find_last_not_of(" \t\r\n") - a + 1);
}
inline bool in(const std::string& text, const std::string& said, const std::string& source = {}) { return cut(text, said, source) != text; }

}  // namespace leak
