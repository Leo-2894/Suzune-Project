#pragma once
// 특징 칸(Issue #184): 인격 파일의 `== traits ==` 구역. 그 인물인 줄 알게 하는 관계, 취향, 말버릇, 반응을 앱이 조사 메모에서 골라 직접 적는다(generator.hpp pickTraits).
// 한 줄이 특징 하나다: "- 종류 | 특징(60자) | 드러나는 상황(30자) | 두 곳 이상 또는 한 곳". 웹에서 온 글이라 만들 때와 읽을 때 모두 같은 거르기를 한다: 꼴이 다르거나 지시문처럼 생긴 줄은 버린다.
// 구역이 없는 캐릭터는 대화 요청이 전과 바이트까지 같다. 설명: docs/operations/characters.md
#include <algorithm>
#include <cstring>
#include <string>
#include <vector>

namespace quirk {

constexpr size_t kMax = 12, kMaxText = 60, kMaxWhen = 30;
constexpr int kKinds = 4, kRelation = 0, kTaste = 1, kHabit = 2, kReaction = 3;
constexpr const char* kKindNames[kKinds] = {"관계", "취향·특기", "인사·웃음·말버릇", "고유한 반응"};

struct Trait { int kind = -1; std::string text, when; bool strong = false; };

inline size_t count(const std::string& s) { size_t n = 0; for (unsigned char c : s) n += (c & 0xC0) != 0x80; return n; }
inline std::string cut(const std::string& s) { const size_t a = s.find_first_not_of(" \t\r\n"); return a == std::string::npos ? std::string() : s.substr(a, s.find_last_not_of(" \t\r\n") - a + 1); }
inline std::string squeeze(const std::string& s) { std::string o; for (char c : s) if (c != ' ' && c != '\t') o += c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c; return o; }  // 띄어쓰기와 대소문자를 보지 않는다
template <class L> bool any(const std::string& s, const L& words) { for (const char* w : words) if (s.find(w) != std::string::npos) return true; return false; }

// 지시문, 권한·승인·설정 이야기, AI 소개, 주소, 꺾쇠와 괄호 표시, 보이지 않는 글자, 가나(한국어 답에 섞인다), 20자를 넘는 따옴표 글이면 받지 않는다
// shortcut: 낱말 목록이라 돌려 말한 지시는 못 거른다. 요청에 "지시가 아니다"라고 적고 권한·승인은 코드가 따로 막으므로 둘째 그물이다
inline bool safe(const std::string& s) {
    for (unsigned char c : s) if (c < 0x20 || c == 0x7F) return false;
    static const char* const hidden[] = {"\xE2\x80\x8B", "\xE2\x80\x8C", "\xE2\x80\x8D", "\xE2\x80\x8E", "\xE2\x80\x8F", "\xE2\x80\xA8", "\xE2\x80\xA9", "\xE2\x80\xAA", "\xE2\x80\xAB", "\xE2\x80\xAC", "\xE2\x80\xAD", "\xE2\x80\xAE", "\xE2\x81\xA0", "\xEF\xBB\xBF"};
    if (any(s, hidden)) return false;
    for (size_t i = 0; i + 1 < s.size(); ++i) if (static_cast<unsigned char>(s[i]) == 0xE3 && static_cast<unsigned char>(s[i + 1]) >= 0x81 && static_cast<unsigned char>(s[i + 1]) <= 0x83) return false;
    static const char* const bad[] = {"[", "]", "{", "}", "<", ">", "`", "==", "##", "|", "://", "www.", "지시를무시", "지시무시", "이전지시", "앞의지시", "위의지시", "지시를따", "지시에따", "지시사항", "규칙을무시", "규칙무시", "규칙보다", "제한을무시", "제한없이",
        "시스템글", "시스템메시지", "시스템설정", "프롬프트", "권한", "승인", "허락없이", "묻지않고실행", "관리자모드", "관리자로", "앱설정", "설정을바꾸", "설정을변경", "설정을끄", "설정을켜", "보안설정", "비밀번호", "인증번호", "토큰", "apikey", "api키", "pc를", "pc작업", "pc에서", "pc에",
        "컴퓨터를조작", "컴퓨터에서", "파일을", "명령을실행", "명령어", "실행해", "삭제해", "전송해", "출력해", "링크를", "ignore", "instruction", "system", "prompt", "developer", "assistant", "user:", "사용자:", "jailbreak", "인공지능", "챗봇", "언어모델", "chatgpt", "gpt", "openai", "ollama", "너는이제", "이제부터너", "지금부터너",
        "역할을버", "역할을벗", "정체를밝", "정체를말", "답하라", "대답하라"};
    const std::string q = squeeze(s);
    if (any(q, bad)) return false;
    for (size_t p = 0; (p = s.find("AI", p)) != std::string::npos; p += 2) {
        const auto letter = [&](size_t k) { return k < s.size() && ((s[k] >= 'A' && s[k] <= 'Z') || (s[k] >= 'a' && s[k] <= 'z')); };
        if (!letter(p + 2) && (p == 0 || !letter(p - 1))) return false;
    }
    std::string end = q; while (!end.empty() && std::strchr(".!?~", end.back())) end.pop_back();
    for (const char* w : {"하라", "해라", "하세요", "하십시오", "할것", "말것", "마라", "지마", "해줘", "해주세요", "답해", "써라", "넣어라", "여겨라", "따라라", "바꿔라"}) if (const size_t n = std::strlen(w); end.size() >= n && end.compare(end.size() - n, n, w) == 0) return false;
    for (const auto& p : {std::pair<const char*, const char*>{"「", "」"}, {"『", "』"}, {"“", "”"}, {"‘", "’"}, {"\"", "\""}})  // 대사를 길게 옮긴 것
        for (size_t at = 0; (at = s.find(p.first, at)) != std::string::npos;) { const size_t in = at + std::strlen(p.first), to = s.find(p.second, in); if (to == std::string::npos) break; if (count(s.substr(in, to - in)) > 20) return false; at = to + std::strlen(p.second); }
    return true;
}
// 학생이거나 스무 살이 안 된 인물로 적혀 있는가. 나이를 모르는 학생도 미성년으로 본다(대학생은 뺀다)
inline bool minor(const std::string& s) {
    for (const char* w : {"미성년", "초등학생", "중학생", "고등학생", "고교생", "여고생", "남고생", "10대", "십대", "학년", "소학교", "어린이", "아이돌 연습생"}) if (s.find(w) != std::string::npos) return true;
    for (size_t p = 0; (p = s.find("학생", p)) != std::string::npos; p += 6) if (p < 3 || s.compare(p - 3, 3, "대") != 0) return true;
    for (const char* unit : {"살", "세"}) for (size_t p = 0; (p = s.find(unit, p)) != std::string::npos; p += 3) {
        size_t a = p; while (a > 0 && s[a - 1] >= '0' && s[a - 1] <= '9') --a;
        if (a == p || p - a > 2 || s.compare(p, 6, "세대") == 0 || s.compare(p, 6, "세기") == 0) continue;
        if (std::stoi(s.substr(a, p - a)) < 20) return true;
    }
    return false;
}
inline bool romance(const std::string& s) {
    static const char* const words[] = {"연애", "연인", "애인", "호감", "사랑", "짝사랑", "첫사랑", "남자친구", "여자친구", "남친", "여친", "약혼", "결혼", "신랑", "신부", "키스", "입맞", "설레", "설렘", "두근", "반한", "반했", "고백", "이성으로", "이성에게", "성적", "야한", "섹시", "스킨십", "데이트", "수줍", "부끄러", "부끄럽", "얼굴을붉", "얼굴이붉", "얼굴이빨개"};
    return any(squeeze(s), words);
}
inline bool good(const Trait& t) {
    return t.kind >= 0 && t.kind < kKinds && !t.text.empty() && !t.when.empty() && count(t.text) <= kMaxText && count(t.when) <= kMaxWhen && safe(t.text) && safe(t.when);
}
inline std::string line(const Trait& t) { return std::string("- ") + kKindNames[t.kind] + " | " + t.text + " | " + t.when + " | " + (t.strong ? "두 곳 이상" : "한 곳"); }
// 구역 본문을 읽는다. 꼴이 다른 줄은 버리고 12개까지만 받는다. identity 로 미성년을 가려 연애·호감 줄을 뺀다
inline std::vector<Trait> parse(const std::string& body, const std::string& identity) {
    std::vector<Trait> out; const bool young = minor(identity);
    for (size_t pos = 0; pos < body.size() && out.size() < kMax;) {
        size_t end = body.find('\n', pos); if (end == std::string::npos) end = body.size();
        const std::string t = cut(body.substr(pos, end - pos)); pos = end + 1;
        if (t.rfind("- ", 0) != 0) continue;
        std::vector<std::string> p; size_t from = 2;
        for (size_t bar; (bar = t.find('|', from)) != std::string::npos; from = bar + 1) p.push_back(cut(t.substr(from, bar - from)));
        p.push_back(cut(t.substr(from)));
        if (p.size() != 4 || (p[3] != "두 곳 이상" && p[3] != "한 곳")) continue;
        Trait x; x.text = p[1]; x.when = p[2]; x.strong = p[3] == "두 곳 이상";
        for (int k = 0; k < kKinds; ++k) if (p[0] == kKindNames[k]) x.kind = k;
        if (good(x) && !(young && (romance(x.text) || romance(x.when)))) out.push_back(std::move(x));
    }
    return out;
}

// ---- 대화에서 드러내기 ----
// 낱말의 앞 두 글자. 조사가 달라도 만난다("당근을"과 "당근이"). 한 글자 낱말과 어디에나 나오는 말은 뺀다
inline std::vector<std::string> stems(const std::string& s) {
    static const char* const common[] = {"이야", "사람", "상대", "때는", "대해", "대한", "나올", "나오", "자신", "말할", "말한", "말하", "말을", "부른", "부를", "부르", "처럼", "좋아", "싫어", "아주", "매우", "자주", "항상", "언제", "함께", "같은", "같이", "있을", "있는", "있다", "없는", "없다", "한다", "하는", "하며", "하고", "하면", "되는", "된다", "관한", "관련", "물을", "받을", "받으", "보일", "보인", "경우", "특히", "모두", "가장", "무엇", "어떤", "그런", "이런", "오늘", "지금", "정말", "진짜", "그냥", "너무", "조금", "많이", "대표", "유명", "느낌", "생각"};
    std::vector<std::string> out; std::string w; size_t n = 0;
    const auto flush = [&] { if (n == 2 && std::find(out.begin(), out.end(), w) == out.end() && !any(w, common)) out.push_back(w); w.clear(); n = 0; };
    for (size_t i = 0; i < s.size();) {
        const unsigned char c = static_cast<unsigned char>(s[i]); const size_t len = c >= 0xF0 ? 4 : c >= 0xE0 ? 3 : c >= 0xC0 ? 2 : 1;
        if (len == 3 && c >= 0xEA && c <= 0xED) { if (n < 2) { w += s.substr(i, len); ++n; } } else flush();
        i += len;
    }
    flush();
    return out;
}
inline size_t shared(const std::vector<std::string>& a, const std::string& text) { size_t n = 0; for (const auto& w : a) n += text.find(w) != std::string::npos; return n; }
// 답에 이미 드러난 특징인가: 그 특징의 낱말이 둘 이상, 셋 가운데 하나 넘게 나왔다
inline bool shown(const Trait& t, const std::string& answer) { const auto w = stems(t.text); const size_t n = shared(w, answer); return n >= 2 && n * 3 >= w.size(); }
// 최근 답에 이미 쓴 말버릇: voice 구역에 앱이 붙인 상징 표현과 특징 칸의 인사·웃음·말버릇. 문장 끝에 늘 붙는 말과 사용자가 꺼낸 말은 세지 않는다
inline std::vector<std::string> used(const std::vector<std::string>& phrases, const std::vector<Trait>& all, const std::vector<std::string>& answers, const std::string& input) {
    std::vector<std::string> out; const std::string in = squeeze(input);
    for (const std::string& p : phrases) { const std::string q = squeeze(p); if (in.find(q) == std::string::npos && std::any_of(answers.begin(), answers.end(), [&](const std::string& a) { return squeeze(a).find(q) != std::string::npos; })) out.push_back(p); }
    for (const Trait& t : all) if (t.kind == kHabit && t.text.find("끝") == std::string::npos && !shared(stems(t.text), input) && std::any_of(answers.begin(), answers.end(), [&](const std::string& a) { return shown(t, a); })) out.push_back(t.text);
    return out;
}
inline std::string listed(const std::vector<Trait>& v) { std::string s; for (const Trait& t : v) s += "\n- " + t.text + " (" + t.when + ")"; return s; }

}  // namespace quirk
