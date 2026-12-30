// 답에 섞인 모델의 속말(Issue #175 바퀴 2): 지시를 되뇌는 영어 메모, 뜬금없는 다른 문자, 앱 안의 동작 이름. 화면, 더빙, 파일에 적을 글에서 함께 막는다.
// 말한 언어가 한국어이고 다른 언어나 코드를 청하지 않은 말에만 본다. 그런 말인지(answercheck::Context::expectKorean)는 부른 쪽이 먼저 본다.
#pragma once
#include <algorithm>
#include <set>
#include <string>
#include <vector>
#include "dubtext.hpp"

namespace leak {

inline const std::vector<std::string>& codes() {  // 동작 표의 이름 가운데 점이 든 것. 표와 같은지는 onecall_tests 가 본다
    static const std::vector<std::string> v = {"open.file", "open.folder", "open.url", "find.file", "find.recent", "volume.set", "volume.up", "volume.down", "brightness.set", "brightness.up", "brightness.down", "media.toggle", "media.next", "media.prev", "media.now", "window.min", "window.max", "window.restore", "window.pair", "window.list", "window.close", "file.copy", "file.move", "file.rename", "file.mkdir", "file.new", "file.write", "file.append", "file.zip", "file.unzip", "sys.time", "sys.battery", "sys.disk", "clip.summary", "clip.translate", "clip.set", "clip.edit", "remind.add", "remind.list", "remind.delete", "youtube.play", "youtube.next", "doc.read", "doc.ask", "doc.compare", "app.do", "pc.lock", "pc.off", "pc.sleep", "file.trash", "app.quit", "media.play", "media.pause", "media.seek", "settings.open", "steam.play"};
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
// 문장 하나가 속말인가. shortcut: 메모에 쓰는 영어 낱말이 하나뿐인 짧은 토막("Okay.")과 한국어로 쓴 속말은 놓친다. 재기에서 보이면 넓힌다
inline bool sentence(const std::string& s, const std::string& said) {
    if (named(s) && !named(said)) return true;
    const size_t a = s.find_first_not_of(" \t\r\n"); if (a == std::string::npos || dubtext::hasHangul(s) || dubtext::hasKana(s) || s[a] == '|' || s.compare(a, 3, "```") == 0) return false;
    if (dubtext::otherScript(s)) return true;
    std::set<std::string> memo; bool lowered = false;
    for (const std::string& w : dubtext::latinWords(s)) {
        const std::string l = dubtext::lower(w);
        for (const char* k : {"need", "needs", "should", "must", "perhaps", "maybe", "probably", "user", "asks", "asked", "dialogue", "task", "line", "say", "only", "then", "output", "reply", "respond", "answer", "response", "format", "instruction", "instructions", "korean", "japanese", "english", "wait", "reminder", "remind", "final", "prompt", "avoid", "mention", "guess"}) if (l == k) { memo.insert(l); lowered = lowered || w == l; }
    }
    return memo.size() >= 2 && lowered;
}
// 글에서 속말을 뺀다. 속말이 하나라도 있으면 그 둘레의 영어 토막도 속말이다. 코드 울타리 안은 두고, 없으면 그대로 돌려준다
inline std::string cut(const std::string& text, const std::string& said) {
    if (foreign(said)) return text;
    struct Piece { std::string s; bool code; }; std::vector<Piece> v; bool fenced = false, any = false;
    for (size_t at = 0; at < text.size();) {
        const size_t nl = text.find('\n', at), next = nl == std::string::npos ? text.size() : nl + 1; const std::string line = text.substr(at, next - at); at = next;
        const bool fence = line.find("```") != std::string::npos; if (fence || fenced) { if (fence) fenced = !fenced; v.push_back({line, true}); continue; }
        for (size_t p = 0; p < line.size();) {  // 문장마다
            size_t e = p; while (e < line.size() && !((line[e] == '.' || line[e] == '!' || line[e] == '?') && (e + 1 == line.size() || line[e + 1] == ' ' || line[e + 1] == '\n'))) ++e;
            e = (std::min)(e + 1, line.size()); while (e < line.size() && line[e] == ' ') ++e;
            v.push_back({line.substr(p, e - p), false}); any = any || sentence(v.back().s, said); p = e;
        }
    }
    if (!any) return text;
    std::string out;
    for (const Piece& p : v) {
        const bool keep = p.code || p.s.find_first_not_of(" \t\r\n") == std::string::npos || (!sentence(p.s, said) && (dubtext::hasHangul(p.s) || (dubtext::latinWords(p.s).empty() && !dubtext::otherScript(p.s))));
        if (keep) out += p.s; else if (p.s.back() == '\n') out += '\n';
    }
    const size_t a = out.find_first_not_of(" \t\r\n"); return a == std::string::npos ? std::string() : out.substr(a, out.find_last_not_of(" \t\r\n") - a + 1);
}
inline bool in(const std::string& text, const std::string& said) { return cut(text, said) != text; }

}  // namespace leak
