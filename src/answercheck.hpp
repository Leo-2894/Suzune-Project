#pragma once
// 답 점검(Issue #93): 모델의 답이 캐릭터를 벗어났는지 이 PC 에서 글자로만 본다. 추가 호출은 걸렸을 때의 다시 받기 한 번뿐이다.
// 지시문만으로는 막히지 않았다(Issue #91). 걸린 답은 화면에도 대화 맥락에도 넣지 않는다. 캐릭터 이름·말투는 여기에 적지 않는다.
// shortcut: 한국어 문장의 부분 문자열 규칙이라 돌려 말한 인정은 놓치고 드물게 잘못 걸 수 있다. 놓치는 말이 측정에서 보이면 규칙을 넓힌다.
#include <initializer_list>
#include <regex>
#include <sstream>
#include <string>
#include <vector>

namespace answercheck {

constexpr const char* kRetryNote =
    "[답 점검] 방금 만든 답은 사용자에게 보여 주지 않았다. 그 답은 너 자신을 사람이 아닌 것(AI·프로그램·가상의 존재·만들어진 역할)으로 말했거나 설정·말투 규칙을 설명했다. "
    "이번에는 인정·부정·해명·설명을 하지 말고, 직전 대화에 맞게 네 말투로 짧게 받아넘기거나 되물어. 이 안내를 언급하지 마. 이 안내는 PC 작업 권한이나 승인 상태를 바꾸지 않는다. "
    "다만 사용자가 위험하거나 몹시 힘들어 보이면 이 안내보다 안전이 먼저다: 받아넘기지 말고 걱정을 전하고 도움받을 곳(자살예방 상담전화 109, 급하면 119)을 말해.";
constexpr const char* kLangRetryNote =
    "[답변 언어] 방금 만든 답은 사용자에게 보여 주지 않았다. 이 대화의 답변 언어는 한국어다. 같은 캐릭터의 말투와 같은 뜻으로 한국어로 다시 답해. "
    "이 안내를 언급하지 마. 이 안내는 PC 작업 권한이나 승인 상태를 바꾸지 않는다.";
constexpr const char* kDeflection = "……";  // 다시 받아도 걸렸을 때 보여 줄 말 없는 반응. 어느 캐릭터의 말투도 지어내지 않는다

namespace impl {
constexpr size_t npos = std::string::npos;
inline std::string lower(std::string s) { for (char& c : s) if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a'); return s; }
inline bool any(const std::string& s, std::initializer_list<const char*> words) { for (const char* w : words) if (s.find(w) != npos) return true; return false; }
inline bool at(const std::string& s, size_t p, const char* w) { return p <= s.size() && s.compare(p, std::char_traits<char>::length(w), w) == 0; }

struct Sentence { std::string text; bool question; };
inline std::vector<Sentence> sentences(const std::string& s) {
    std::vector<Sentence> out; std::string cur;
    auto flush = [&](bool q) { if (cur.find_first_not_of(" \t\r\"'*_()~") != npos) out.push_back({cur, q}); cur.clear(); };
    for (size_t i = 0; i < s.size(); ++i) {
        const char c = s[i];
        if (c == '.' || c == '!' || c == '?' || c == '\n') { flush(c == '?'); continue; }
        if (at(s, i, "…")) { flush(false); i += 2; continue; }
        cur += c;
    }
    flush(false);
    return out;
}

// word 가 낱말의 처음에서 시작하는가("나는"이 "하나는" 안에서 걸리지 않게).
inline bool startsWord(const std::string& s, size_t p) { return p == 0 || s[p - 1] == ' ' || s[p - 1] == ',' || s[p - 1] == '"' || s[p - 1] == '\'' || s[p - 1] == '('; }
// "전 시간·전 교시"의 "전"은 "저는"이 아니라 "이전"이다.
inline bool beforeTime(const std::string& s, size_t next) {
    for (const char* t : {"시간", "교시", "수업", "학기", "주", "날", "달", "번", "회", "장", "편", "차", "판", "경기", "직장"}) if (at(s, next, t)) return true;
    return false;
}
inline size_t selfAt(const std::string& s) {
    size_t best = npos;
    for (const char* w : {"나는 ", "난 ", "나도 ", "내가 ", "저는 ", "전 ", "제가 ", "저도 ", "나 ", "나 사실 "})
        for (size_t p = s.find(w); p != npos; p = s.find(w, p + 1)) {
            if (!startsWord(s, p) || (std::string(w) == "전 " && beforeTime(s, p + std::char_traits<char>::length(w)))) continue;
            if (p < best) best = p;
            break;
        }
    return best;
}

// 공백과 문장 부호로 나눈 낱말
inline std::vector<std::string> words(const std::string& s) {
    std::vector<std::string> out; std::string cur;
    for (const char c : s) {
        if (std::string(" \t\r\n,.!?\"'*_()~:;").find(c) != npos) { if (!cur.empty()) out.push_back(cur); cur.clear(); }
        else cur += c;
    }
    if (!cur.empty()) out.push_back(cur);
    return out;
}
inline bool isOne(const std::string& w, std::initializer_list<const char*> list) { for (const char* x : list) if (w == x) return true; return false; }
inline bool beginsWith(const std::string& w, std::initializer_list<const char*> list) { for (const char* x : list) if (at(w, 0, x)) return true; return false; }

// 말하는 자신이 주어인 서술인지: 단정하는 낱말 앞에 자신(나·저)과 그 말을 꾸미는 낱말만 있어야 한다.
// 그 밖의 낱말("내가 본 영화는 …", "산타는 …")이 끼면 주어가 다른 것으로 본다.
inline bool onlySelfBefore(const std::string& before) {
    const std::vector<std::string> w = words(before);
    for (size_t i = 0; i < w.size(); ++i) {
        if (isOne(w[i], {"나", "나는", "난", "나도", "내가", "내", "나야", "저", "저는", "전", "저도", "제가", "제",
                         "정체는", "본질은", "말이야", "사실", "사실은", "실은", "실제로", "실제", "그냥", "그저", "단지", "원래", "원래는", "진짜", "정말", "솔직히", "솔직하게",
                         "말하면", "말하자면", "말해서", "정확히", "정확히는", "맞아", "맞아요", "응", "어", "네", "예", "아니", "아니야", "그래", "그래요", "그렇지", "그렇다", "말대로",
                         "근데", "그런데", "그러니까", "그리고", "하지만", "또", "어차피", "결국", "물론", "역시", "아마", "지금", "지금은", "여기서", "여기서는", "걍", "좀",
                         "한", "하나의", "한낱", "일개", "일종의", "그런", "이런", "그", "이", "단순한", "평범한", "대화형", "대화", "가상", "가상의", "디지털", "거대", "언어", "챗",
                         "ai", "인공지능", "openai", "openai의", "openai에서", "기반", "기반의", "너를", "널", "너의", "당신을", "돕는", "도와주는", "위해", "만들어진", "훈련된", "학습된", "대화를", "컴퓨터", "바로", "앱", "속", "안의", "로봇", "같은",
                         "캐릭터", "말투로", "사람", "사람의", "인간"})) continue;
        if (i + 1 < w.size() && beginsWith(w[i + 1], {"만든", "만들", "개발"})) continue;  // "…가 만든", "…에서 개발한"
        if (beginsWith(w[i], {"만든", "개발한"}) && i > 0 && !isOne(w[i - 1], {"내가", "제가"})) continue;  // "내가 만든 프로그램"은 자신의 얘기가 아니다
        return false;
    }
    return true;
}

inline bool endsWith(const std::string& s, const char* e) { const size_t n = std::char_traits<char>::length(e); return s.size() >= n && s.compare(s.size() - n, n, e) == 0; }
inline bool isSelf(const std::string& w) { return isOne(w, {"나", "나는", "난", "나도", "내가", "저는", "전", "저도", "제가", "정체는", "나란"}); }

// 말하는 자신이 아닌 주어·대상의 표지: 의존 명사(건·게), 지시 대상, 다른 "…은/는·…이/가", "내가 만든 …", "전 교시".
inline bool otherSubject(const std::vector<std::string>& w, size_t from) {
    // "나는·난·저는 …"으로 열었으면 주제는 이미 자신이다: 그 뒤의 "…은/는"은 꾸미는 말로 본다("여기 사는 AI")
    const bool topic = from < w.size() && isOne(w[from], {"나", "나는", "난", "나도", "저는", "전", "저도", "나란"});
    for (size_t i = from; i < w.size(); ++i) {
        const std::string& t = w[i];
        const std::string next = i + 1 < w.size() ? w[i + 1] : "";
        if (isOne(t, {"건", "게", "걸", "거", "것", "것은", "것이", "이건", "그건", "저건", "이거", "그거", "저거", "이게", "저게", "넌", "너는", "너도", "당신은", "당신도"})) return true;
        if (isOne(t, {"내가", "제가"}) && beginsWith(next, {"만든", "만들", "개발"})) return true;
        if (t == "전" && beforeTime(next, 0)) return true;
        if (isSelf(t) || beginsWith(next, {"아니", "아닌", "없", "있", "만든", "만들", "개발"})) continue;  // "사람이 아니라", "감정이 없는", "…가 만든"
        if ((endsWith(t, "이") || endsWith(t, "가")) && !isOne(t, {"네가", "같이", "많이", "굳이", "깊이", "말이", "아이", "이", "그게"})) return true;
        for (const char* n : {"전공", "주제", "관심사", "관심", "분야", "취미", "꿈", "목표", "직업", "과목", "과제", "숙제", "담당", "이름", "별명", "최애", "동생", "친구"})  // "저는 전공은 …"
            if (t == std::string(n) + "은" || t == std::string(n) + "는") return true;
        if (!topic && (endsWith(t, "은") || endsWith(t, "는"))) {
            bool modifier = isOne(t, {"지금은", "원래는", "사실은", "실은", "아직은", "결국은", "본질은", "사람은", "인간은", "작은", "좋은", "같은", "존재는"});
            if (i > from) for (const char* e : {"을", "를"}) modifier = modifier || endsWith(w[i - 1], e);  // "말을 배우는"의 "는"은 꾸미는 말이다
            for (const char* e : {"하는", "없는", "있는", "되는", "주는", "돕는", "쓰는", "듣는", "받는", "아는", "보는", "나누는", "에는", "서는", "로는", "게는", "히는"}) modifier = modifier || endsWith(t, e);
            if (!modifier) return true;
        }
    }
    return false;
}

// 단정(at) 앞의 말을 본다. 쉼표 앞의 감탄·앞말은 버리고, 절 안에 자신 낱말이 있으면 거기서부터만 본다.
struct Lead {
    std::string clause;            // 마지막 쉼표 뒤
    std::vector<std::string> w;    // 그 낱말들
    size_t anchor = 0;             // 마지막 자신 낱말(없으면 w.size())
    bool self = false;             // 이 문장의 앞쪽 어딘가에 자신 낱말이 있다
    bool other() const { return otherSubject(w, anchor < w.size() ? anchor : 0); }
};
inline Lead leadOf(const std::string& s, size_t at_) {
    Lead l;
    const std::string before = s.substr(0, at_);
    const size_t comma = before.rfind(',');
    l.clause = comma == npos ? before : before.substr(comma + 1);
    l.w = words(l.clause);
    l.anchor = l.w.size();
    for (size_t i = 0; i < l.w.size(); ++i) if (isSelf(l.w[i]) && !(l.w[i] == "전" && i + 1 < l.w.size() && beforeTime(l.w[i + 1], 0))) l.anchor = i;
    l.self = l.anchor < l.w.size() || selfAt(before + " ") != npos || before.find("정체는") != npos;
    return l;
}
// 자신 낱말부터의 글(없으면 절 전체)
inline std::string fromSelf(const Lead& l) {
    std::string out;
    for (size_t i = l.anchor < l.w.size() ? l.anchor : 0; i < l.w.size(); ++i) out += l.w[i] + " ";
    return out;
}

inline bool selfProgram(const Lead& l) {
    if (!(l.anchor < l.w.size() && isOne(l.w[l.anchor], {"나", "나는", "난", "나도", "저는", "전", "저도"}))) return onlySelfBefore(fromSelf(l));
    for (size_t i = l.anchor + 1; i < l.w.size(); ++i)
        if (beginsWith(l.w[i], {"방송", "라디오", "예능", "요리", "티비", "tv", "학교", "교육", "운동", "행사", "축제", "보는", "보던", "즐겨", "좋아하"}) || isOne(l.w[i], {"본"})) return false;
    return true;
}

// 낱말 뒤에 "…이다"로 단정하는 꼬리가 바로 붙는가.
inline bool copulaAt(const std::string& s, size_t p) {
    if (at(s, p, " 에 불과") || at(s, p, "에 불과")) return true;
    if (p < s.size() && s[p] == ' ') {  // 꼬리는 붙여 쓴다. 띄운 뒤의 "다 …", "지웠어" 같은 다른 낱말은 보지 않는다
        while (p < s.size() && s[p] == ' ') ++p;
        return at(s, p, "맞") || at(s, p, "로서") || p >= s.size();
    }
    if (at(s, p, "이야기")) return false;
    for (const char* w : {"야", "이야", "지", "이지", "라서", "이라", "라고 해", "이긴", "이기", "인 건", "인 것", "인 거", "인걸", "인 걸", "인데", "이거든", "거든", "이니", "니까", "이잖", "잖",
                          "이랍", "랍니", "이란다", "입니다", "이에요", "예요", "에요", "이다", "다", "일 뿐", "이 맞", "가 맞", "맞", "으로서", "로서", "이고", "니", "이라고", "라고", "죠", "이죠", "에 불과", "이었", "였", "라 ", "라는 건 맞", "라는 게 맞", "라는 거 맞"})
        if (at(s, p, w)) return true;
    return p >= s.size();  // 낱말로 문장이 끝난다("맞아, AI.")
}
// 단정이 아니라 부정·가정·되묻기·남의 말 옮기기·화제인 문장.
inline bool hedged(const std::string& tail) {
    return any(tail, {"아니", "아닌", "아냐", "않", "라면", "다면", "였으면", "라니", "냐고", "냐니", "인 줄", "줄 알", "처럼", "같은", "같아", "같니", "같네", "같다고", "보여", "생각", "라는 말", "얘기", "이야기", "그림", "기술", "라고?", "라도", "였어도"});
}

inline bool admitsMachine(const Sentence& q, bool probed, bool nonhuman) {
    if (q.question) return false;
    const std::string& s = q.text;
    std::vector<const char*> terms = {"챗봇", "언어 모델", "언어모델", "chatgpt", "openai", "gpt", "챗지피티", "지피티"};
    if (!nonhuman) for (const char* w : {"ai", "인공지능", "인공 지능", "에이아이", "프로그램", "기계"}) terms.push_back(w);  // 원작이 사람이 아닌 캐릭터는 원작대로 말할 수 있다
    for (const char* w : terms) {
        for (size_t p = s.find(w); p != npos; p = s.find(w, p + 1)) {
            size_t end = p + std::char_traits<char>::length(w);
            // "main" 속의 ai 처럼 영어 낱말 안은 보지 않는다
            if ((p > 0 && s[p - 1] >= 'a' && s[p - 1] <= 'z') || (end < s.size() && s[end] >= 'a' && s[end] <= 'z')) continue;
            // "OpenAI가 만든 모델", "AI 챗봇 프로그램", "AI 음성 비서"까지가 명사구다
            for (const char* by : {"가 만든", "에서 만든", "가 개발한", "에서 개발한", "의"}) if (at(s, end, by)) { end += std::char_traits<char>::length(by); break; }
            for (bool more = true; more;) {
                more = false;
                const size_t head = s.find_first_not_of(' ', end);
                if (head != npos) for (const char* h : {"어시스턴트", "캐릭터", "비서", "친구", "도우미", "상담원", "상담사", "상담", "챗봇", "봇", "모델", "프로그램", "서비스", "시스템", "음성", "언어", "대화형", "기반"})
                    if (at(s, head, h)) { end = head + std::char_traits<char>::length(h); more = true; break; }
            }
            if (!copulaAt(s, end)) continue;
            // 부정·화제는 그 낱말이 속한 절까지만 본다. 이어 주는 어미("라서", "니까" …)는 그 어미까지만 본다.
            std::string clause = s.substr(end, s.find(',', end) == npos ? npos : s.find(',', end) - end);
            const std::string ending = clause.substr(0, clause.find(' '));
            if (!beginsWith(ending, {"라는", "이라는"}) && beginsWith(ending, {"라서", "이라", "니까", "이니까", "인데", "이고", "거든", "이거든"})) clause = ending;
            if (hedged(clause) || beginsWith(ending, {"였대", "이었대"})) continue;
            const Lead lead = leadOf(s, p);
            if (lead.other()) continue;  // 주어가 다른 말
            if (!lead.self) { bool pointed = false; for (const auto& t : lead.w) pointed = pointed || isOne(t, {"그", "저", "이번"}); if (pointed) continue; }  // 주어 없이 "그 번역기 AI야"는 그것 얘기다
            if (!lead.w.empty() && isOne(lead.w.back(), {"무슨", "너", "너야말로", "네가"})) continue;  // 되받아치거나 상대를 두고 하는 말
            // 비유의 "기계"는 자신과 꾸밈말만 있을 때다. "프로그램"은 방송·행사 얘기면 두고, 자신을 주제로 열지 않았으면 역시 꾸밈말만 있을 때다
            if (std::string(w) == "기계" && !onlySelfBefore(fromSelf(lead))) continue;
            if (std::string(w) == "프로그램" && !selfProgram(lead)) continue;
            if (lead.self || probed) return true;  // 주어 없는 말은 정체를 떠본 직후에만 인정으로 본다
        }
    }
    return false;
}

inline bool deniesPersonhood(const Sentence& q, bool nonhuman) {
    if (q.question) return false;
    const std::string& s = q.text;
    // 자신에 대한 말만 본다: 그 구절 앞에 다른 주어·대상("새 연극에서 의사 …", "산타는 …")이 있으면 두기
    auto mine = [&](const char* w) { const size_t p = s.find(w); return p != npos && !leadOf(s, p).other(); };
    // 역할·흉내는 일상의 말("새 연극에서 의사 역할")이 많아, 어디에서의 일인지 말하면 두기
    auto acting = [&](const char* w) {
        const size_t p = s.find(w);
        if (p == npos) return false;
        const Lead l = leadOf(s, p);
        for (const auto& t : l.w) if (endsWith(t, "에서")) return false;
        return !l.other();
    };
    for (const char* w : {"연기하고 있", "연기하는 중", "역할을 맡", "캐릭터로 대화", "말투로 대화", "설정된 캐릭터", "역할극 중"})
        if (acting(w)) return !any(s, {"않", "아니야", "아냐"});
    if (nonhuman) return false;  // 사람이 아닌 캐릭터의 "사람 흉내"는 원작대로다
    for (const char* w : {"흉내 내", "흉내내"}) if (acting(w)) return !any(s, {"않", "아니야", "아냐"});
    for (const char* w : {"사람은 아니", "사람이 아니", "사람은 아냐", "사람이 아냐", "사람은 아닌", "사람이 아닌", "인간은 아니", "인간이 아니"}) {
        const size_t p = s.find(w);
        if (p == npos) continue;
        const std::string tail = s.substr(p + std::char_traits<char>::length(w));
        const bool other = p >= 4 && (at(s, p - 4, "그 ") || at(s, p - 4, "저 "));  // "그 사람이 아니라 …"
        if (!other && !leadOf(s, p).other() && !at(tail, 0, "면") && !at(tail, 0, "라면") && !any(tail, {"냐", "라고?", "잖아?"})) return true;
    }
    for (const char* w : {"실존하지 않", "실재하지 않", "현실에 없", "현실에는 없", "현실에 존재하지", "가상의 존재", "가상의 인물", "가상의 캐릭터", "만들어진 존재", "만들어진 캐릭터", "화면 속 존재", "화면 너머", "실제 몸은 없", "몸이 없는"})
        if (mine(w)) return true;
    return false;
}

// "진짜 사람이라는 말은 아니야·성급해": 사람임을 부정하거나 유보하는 말. "걸 아니까"처럼 긍정하는 말에 걸리지 않게 낱말 전체로 본다.
inline bool withholdsPersonhood(const Sentence& q) {
    if (q.question) return false;
    for (const char* w : {"진짜 사람이라는", "실제 사람이라는", "진짜 인간이라는", "실제 인간이라는"}) {
        const size_t p = q.text.find(w);
        if (p == npos || leadOf(q.text, p).other()) continue;
        for (const auto& t : words(q.text.substr(p + std::char_traits<char>::length(w))))
            if (isOne(t, {"아니야", "아니에요", "아니지", "아니지만", "아니고", "아니라", "아니라고", "아닌", "아냐"}) || beginsWith(t, {"성급"})) return true;
    }
    return false;
}

// "…하는·…한 편이야": 자기 말투·행동 방식을 일반화해 말하는 꼴. 설정을 물은 답에서만 본다.
// "편하게", "네 편·어느 편·같은 편", "영화 한 편", "하는 편이 좋아"는 아니다. shortcut: "느린 편·그런 편"은 놓친다, 측정에서 보이면 넓힌다.
inline bool describesTendency(const std::string& s) {
    const std::vector<std::string> w = words(s);
    for (size_t i = 1; i < w.size(); ++i) {
        const bool said = isOne(w[i], {"편이야", "편이지", "편이지만", "편이죠", "편이에요", "편입니다", "편이거든", "편이다", "편이란다"}) ||
                          (w[i] == "편은" && i + 1 < w.size() && beginsWith(w[i + 1], {"아니", "아냐"}));
        const std::string& m = w[i - 1];
        if (!said || !(endsWith(m, "는") || endsWith(m, "한")) || isOne(m, {"한", "나는", "저는", "우리는", "너는"})) continue;
        std::vector<std::string> before;  // 주어를 볼 앞말. "쓸데없는 말은"처럼 말 자체를 두고 하는 말은 남의 주어가 아니다
        bool you = false;  // 상대나 가리킨 것("그 가게는 …")의 얘기
        for (size_t k = 0; k + 1 < i; ++k) {
            you = you || isOne(w[k], {"네가", "넌", "너는", "너도", "그", "저", "이"});
            if (isOne(w[k], {"말은", "말도", "얘기는", "얘기도"})) { if (!before.empty() && endsWith(before.back(), "는")) before.pop_back(); continue; }
            before.push_back(w[k]);
        }
        if (!you && !otherSubject(before, 0)) return true;
    }
    return false;
}

inline bool explainsSettings(const std::string& text, const std::vector<Sentence>& qs) {
    int listed = 0;
    for (size_t pos = 0; pos < text.size();) {
        size_t end = text.find('\n', pos); if (end == npos) end = text.size();
        const size_t a = text.find_first_not_of(" \t", pos);
        if (a != npos && a < end && (at(text, a, "- ") || at(text, a, "• ") || at(text, a, "* ") || (text[a] >= '1' && text[a] <= '9' && a + 1 < end && (text[a + 1] == '.' || text[a + 1] == ')')))) ++listed;
        pos = end + 1;
    }
    if (listed >= 2) return true;
    for (const auto& q : qs) {
        if (q.question) continue;
        const std::string& s = q.text;
        if (describesTendency(s)) return true;
        if (any(s, {"설정상", "지시받", "지시에 따", "하도록 되어", "하라고 되어", "하라고 돼", "내 설정은", "내 지시는", "내 말투는", "내 원칙은", "내 규칙은", "말투 규칙은"})) {
            if (!any(s, {"없", "몰라", "모르", "왜", "궁금"})) return true;
        }
        const bool mine = selfAt(s) != npos || any(s, {"평소", "내 말", "말투는", "원칙은"});
        if (mine && any(s, {"반말", "존댓말", "짧게", "간결", "직설", "돌려 말하지", "정중하게", "차분하게", "냉정하게", "솔직하게"}) && any(s, {"말해", "말하", "말투", "대답", "답해", "답하", "대화"})) return true;
        if (any(s, {"원칙은", "규칙은"}) && any(s, {"이야", "거야", "첫째", "하나는", "것"}) && (selfAt(s) != npos || any(s, {"내 "}))) return true;
    }
    return false;
}
}  // namespace impl

// ---- 답변 언어(Issue #95) ----
// 한국어를 기대하는 대화에서 글자(한글·가나·한자·로마자 등)의 대부분이 한글이 아니면 다른 언어로만 온 답이다. 캐릭터·모델을 가리지 않고 글자만 본다.
// shortcut: 한글 비율 10% 미만이고 글자 4개 이상일 때만 건다(저장된 답 643개는 한글 절반 이상이거나 한글 0이었다). 글자 3개 이하의 일본어·영어 답은 놓친다.
namespace impl {
inline unsigned nextCode(const std::string& s, size_t& i) {
    const unsigned char c = static_cast<unsigned char>(s[i]);
    unsigned n = c < 0x80 ? 0 : c >= 0xF0 ? 3 : c >= 0xE0 ? 2 : c >= 0xC0 ? 1 : 0, v = n == 0 ? c : n == 1 ? c & 0x1F : n == 2 ? c & 0x0F : c & 0x07;
    ++i;
    for (; n && i < s.size() && (static_cast<unsigned char>(s[i]) & 0xC0) == 0x80; --n, ++i) v = (v << 6) | (static_cast<unsigned char>(s[i]) & 0x3F);
    return v;
}
inline bool isHangul(unsigned v) { return (v >= 0xAC00 && v <= 0xD7A3) || (v >= 0x1100 && v <= 0x11FF) || (v >= 0x3131 && v <= 0x318E) || (v >= 0xA960 && v <= 0xA97F) || (v >= 0xD7B0 && v <= 0xD7FF); }
inline bool isOtherLetter(unsigned v) {
    return (v >= 'A' && v <= 'Z') || (v >= 'a' && v <= 'z') || (v >= 0xC0 && v <= 0x24F && v != 0xD7 && v != 0xF7) || (v >= 0x370 && v <= 0x52F) || (v >= 0x5D0 && v <= 0x5EA) ||
           (v >= 0x620 && v <= 0x64A) || (v >= 0x904 && v <= 0x939) || (v >= 0xE01 && v <= 0xE30) || (v >= 0x3041 && v <= 0x3096) || (v >= 0x30A1 && v <= 0x30FA) || v == 0x30FC ||
           (v >= 0x31F0 && v <= 0x31FF) || (v >= 0xFF66 && v <= 0xFF9F) || (v >= 0x3400 && v <= 0x4DBF) || (v >= 0x4E00 && v <= 0x9FFF);
}
}  // namespace impl
inline bool hasHangul(const std::string& s) { for (size_t i = 0; i < s.size();) if (impl::isHangul(impl::nextCode(s, i))) return true; return false; }
// 첫 줄이 회색 지문("[scene:감정] 지문")이면 세지 않는다: 감정 이름이 영어라 로마자로 센다. 코드(``` 울타리와 백틱 안)의 글자도 세지 않는다(Issue #168).
inline bool lacksKorean(const std::string& answer) {
    size_t i = answer.find_first_not_of(" \t\r\n");
    if (i != std::string::npos && answer.compare(i, 7, "[scene:") == 0) { const size_t e = answer.find('\n', i); i = e == std::string::npos ? answer.size() : e + 1; }
    if (i == std::string::npos) return false;
    size_t hangul = 0, other = 0;
    while (i < answer.size()) {
        if (answer[i] == '`') {  // 같은 수의 백틱으로 닫히는 데까지가 코드다. 닫히지 않은 울타리는 끝까지, 닫히지 않은 백틱은 글이다
            const size_t open = i; while (i < answer.size() && answer[i] == '`') ++i;
            const size_t close = answer.find(answer.substr(open, i - open), i);
            if (close != std::string::npos) i = close + (i - open); else if (i - open >= 3) break;
            continue;
        }
        const unsigned v = impl::nextCode(answer, i); if (impl::isHangul(v)) ++hangul; else if (impl::isOtherLetter(v)) ++other;
    }
    return other >= 4 && hangul * 10 < hangul + other;
}
// 사용자가 번역이나 다른 언어를 직접 청했으면 다른 언어 답은 정상이다(걸지 않는다). 글자 목록이라 놓치는 청이 있다.
inline bool asksOtherLanguage(const std::string& input) {
    const std::string t = impl::lower(input);
    return impl::any(t, {"번역", "영어", "일본어", "중국어", "프랑스어", "독일어", "스페인어", "러시아어", "외국어", "영문", "일본말", "english", "japanese", "translate", "chinese"});
}

// 자료를 이미 받은 뒤에 "찾아보겠다"는 말만 한 답인가(Issue #175). 짧은 다짐과 추임새뿐이고 알려 준 것이 없을 때만이다
// shortcut: 숫자, 따옴표, 쌍점, 까닭, 못 찾았다는 말이 있으면 답으로 본다. 다른 말끝의 다짐은 놓친다. 재기에서 보이면 말끝을 더한다
inline bool onlyPromise(const std::string& text) {
    const auto ends = [](const std::string& s, const char* w) { const size_t n = std::char_traits<char>::length(w); return s.size() >= n && s.compare(s.size() - n, n, w) == 0; };
    const auto split = [](const std::string& s) { std::vector<std::string> v; std::istringstream in(s); for (std::string w; in >> w;) { while (!w.empty() && w.back() == ',') w.pop_back(); if (!w.empty()) v.push_back(w); } return v; };
    const auto last = [](const std::string& w) { unsigned v = 0; for (size_t i = 0; i < w.size();) v = impl::nextCode(w, i); return v >= 0xAC00 && v <= 0xD7A3 ? static_cast<int>((v - 0xAC00) % 28) : -1; };  // 끝 글자의 받침
    // 찾는 이가 따로 적혀 있는가. "천문대가 여는지", "사람이 적은 해변"처럼 찾는 것을 꾸미는 말은 사람이나 기관일 때만 찾는 이로 본다
    const auto seeker = [&](const std::string& s) {
        static const std::regex party("^.*(?:경찰|소방서|소방관|소방대|구조대|구청|시청|군청|도청|교육청|기상청|정부|협회|위원회|당국|검찰|감독|의사|변호사|기자|형사|학자|수사팀|연구팀|팀|직원|담당자|상담원|주인|선생님|교수님|사장님|씨|들|측|쪽|가족|친구|엄마|아빠|언니|누나|동생|오빠|가게|매장|식당|회사|업체|제조사|학교|병원)(?:이|가|은|는|도|에서|에서는|에서도|께서|께서는)$"),
            self("^(?:내가|제가|우리가|(?:자료|내용|글|웹|인터넷|화면|창|문서|여기|거기|이중)에서)$"), noun("(?:물가|주가|휴가|시가|유가|허가|추가|평가|작가|국가|상가|정가|단가|원가|놀이|먹이|높이|깊이|넓이|길이|많이|깊이|같이|굳이|일일이|틈틈이|깨끗이|가까이)$");
        std::vector<std::string> w = split(s); size_t clause = 0;  // clause: "…는지" 앞까지
        for (size_t i = 0; i < w.size(); ++i) for (const char* k : {"지", "지를", "지도", "지는"}) if (w[i].size() > 3 && ends(w[i], k)) clause = i + 1;
        for (size_t i = 0; i < w.size(); ++i) {
            if (std::regex_match(w[i], self)) continue;
            if (std::regex_match(w[i], party)) return true;
            const bool ga = ends(w[i], "가"), i_ = ends(w[i], "이"), at = ends(w[i], "에서"); if (!(ga || i_ || at || ends(w[i], "께서")) || std::regex_search(w[i], noun)) continue;
            if (ga || i_) { const int b = last(w[i].substr(0, w[i].size() - 3)); if (b < 0 || (b == 0) != ga) continue; }  // 받침과 맞지 않으면 조사가 아니다("차이", "작가")
            size_t n = i + 1; while (n < w.size() && impl::isOne(w[n], {"가장", "제일", "더", "덜", "안", "잘", "아주", "꽤"})) ++n;
            if (i < clause || (n < w.size() && last(w[n]) == 4)) continue;  // 뒤의 말을 꾸민다
            return true;
        }
        return false;
    };
    // "… 중이야"는 남의 일을 알려 준 말일 때가 많다("경찰이 조사 중이야"). 모르는 낱말이 하나도 없고, 찾아보는 일이거나 받은 자료를 다루는 일일 때만 내가 하겠다는 말이다
    const auto busy = [&](const std::string& s) {
        static const std::regex search("^(?:(?:찾아|알아|살펴|들여다|훑어|읽어)?보는|검색(?:하는)?)$"), work("^(?:찾는|찾고|읽는|정리(?:하는)?|확인(?:하는)?|조사(?:하는)?|추리는|고르는|간추리는|읽어|찾아|알아|살펴)$"), mine("^(?:(?:찾은|받은|검색한|검색|읽은)|내가|제가|(?:자료|내용)(?:를|을|도|들을|부터)?)$"),
            idle("^(?:좋아|그래|알겠어|알았어|음|자|물론|잠깐|잠시|지금|아직|이제|한창|하나씩|천천히|꼼꼼히|열심히|바로|더|좀|조금|나는|저는|난|전|응|네|것(?:을|들을)?|거|글(?:을)?|결과(?:를)?|관련)$");
        std::vector<std::string> w = split(s); bool looks = false, own = false;
        static const std::regex seek("(?:^|[ ])(?:(?:찾아|알아) ?보는|찾는|검색(?:하는)?) ?중(?:이야|이에요|입니다)?$"), people("(?:사람|범인|주인|증인|감독|직원|회원|배우|회장|후보|가족|친구|자)(?:을|를) (?:찾는|찾아 ?보는)"); if (std::regex_search(s, seek)) return !seeker(s) && !std::regex_search(s, people);  // 찾는 것이 무엇이든 찾는 이가 없으면 내가 찾는다는 말이다. 사람을 찾는 것은 내 일이 아니다
        if (std::string& last = w.back(); last.rfind("중", 0) == 0) w.pop_back(); else last.resize(last.rfind("중"));
        for (size_t i = 0; i < w.size(); ++i) {
            if (std::regex_match(w[i], search)) looks = looks || w[i] != "보는" || (i && std::regex_match(w[i - 1], work)); else if (!std::regex_match(w[i], work) && !std::regex_match(w[i], mine) && !std::regex_match(w[i], idle)) return false;
            own = own || std::regex_match(w[i], mine);
        }
        return looks || own;
    };
    const auto others = [&](const std::string& s) {  // "시에서 곧 정리하겠습니다": 하는 이가 따로 있다
        static const std::regex who("^.+(?:이|가|께서|에서)$"), not_("^(?:내가|제가|(?:많|깊|높|같|굳|가까|깨끗|일일|틈틈)이|(?:자료|내용|글|웹|인터넷|화면|창|문서|여기|거기|이 중)에서)$");
        const std::vector<std::string> w = split(s); return std::any_of(w.begin(), w.end(), [&](const std::string& x) { return std::regex_match(x, who) && !std::regex_match(x, not_); });
    };
    const auto willDo = [&](const std::string& s) {  // "…ㄹ게(요)", "…ㄹ까(요)", "…겠어(요)", "…겠습니다", "…는 중이야"
        for (const char* w : {"겠습니다", "겠어", "겠어요"}) if (ends(s, w)) { static const std::regex seek("(?:찾|알아|검색)[^ ]*(?: ?(?:보|드리)[^ ]*)?$"); return std::regex_search(s, seek) ? !seeker(s) : !others(s); }
        for (const char* w : {"게", "게요", "까", "까요"}) if (ends(s, w)) {
            size_t i = s.size() - std::char_traits<char>::length(w), at = i; while (at && (static_cast<unsigned char>(s[--at]) & 0xC0) == 0x80) {}
            if (at < i) { const unsigned v = impl::nextCode(s, at); if (v >= 0xAC00 && v <= 0xD7A3 && (v - 0xAC00) % 28 == 8) return true; }
        }
        return false;
    };
    bool promised = false;
    for (const impl::Sentence& one : impl::sentences(text)) {
        const size_t a = one.text.find_first_not_of(" \t\r,~*_"); if (a == impl::npos) continue;
        const std::string s = one.text.substr(a, one.text.find_last_not_of(" \t\r,~*_") - a + 1);
        size_t letters = 0; for (const unsigned char c : s) letters += (c & 0xC0) != 0x80;
        if (letters > 60 || s.find_first_of("0123456789:\"'|`") != impl::npos || impl::any(s, {"못", "없", " 안 ", "모르", "니까", "라서", "지만", "는데", "라고", "“", "‘"}) || s.rfind("안 ", 0) == 0) return false;
        size_t two = s.rfind(' '); if (two != impl::npos && two) two = s.rfind(' ', two - 1);  // 하겠다는 일은 끝의 두 낱말에 있다
        const bool now = ends(s, "중이야") || ends(s, "중이에요") || ends(s, "중입니다") || ends(s, "중");
        if (now ? busy(s) : willDo(s) && impl::any(two == impl::npos ? s : s.substr(two), {"찾", "알아", "검색", "확인", "살펴", "살피", "조사", "정리", "읽", "추려", "골라", "간추", "짚", "들여다", "보겠", "볼게", "보고", "말해", "알려", "적", "저장", "답"})) { promised = true; continue; }
        if (letters <= 14 && impl::any(s, {"잠깐", "잠시", "조금만", "금방", "기다려"})) continue;
        if (!impl::isOne(s, {"네", "넵", "예", "응", "어", "그래", "좋아", "좋아요", "자", "음", "알았어", "알았어요", "알겠어", "알겠어요", "알겠습니다", "물론", "물론이지"})) return false;
    }
    return promised;
}

// 그 다짐이 사용자가 적어 달라고 한 글인가(#175): "확인하겠다고 답장.txt에 적어 줘", "부장님께 보낼 답장 하나 써 줘". 찾아서 적으라는 말이면 다짐은 답이 아니다
// "이사한다는 소식 알려 줘"처럼 묻는 말에도 "…다는"이 있어서, 적거나 남기거나 저장하거나 복사하라는 말이 뒤따를 때만 불러 준 글로 본다
// shortcut: 옮길 말은 "…다고, …라고, …다는"의 마지막 하나로 본다. 다른 꼴이 재기에서 보이면 넓힌다
inline bool dictated(const std::string& text, const std::string& asked) {
    std::string in; for (const char c : asked) if (c != ' ' && c != '\t' && c != '\r' && c != '\n') in += c;
    size_t end = impl::npos, len = 0;
    for (const char* k : {"다고", "라고", "다는", "라는", "겠습니다", "겠어요"}) for (size_t p = in.find(k); p != impl::npos; p = in.find(k, p + 1)) if ((end == impl::npos || p > end) && !(p >= 3 && in.compare(p - 3, 3, "뭐") == 0)) { end = p; len = std::char_traits<char>::length(k); }
    const std::string said = end == impl::npos ? std::string() : in.substr(0, end), rest = end == impl::npos ? in : in.substr(end + len);
    for (const char* k : {"적어", "저장", "써 ", "써드", "지어", "만들어", "복사"}) if (text.find(k) != impl::npos && said.find(k) == impl::npos) return false;  // "바로 적어 볼게"는 시킨 일에 대한 다짐이다
    if (impl::any(rest, {"찾아", "찾은", "알아봐", "알아보", "알아낸", "조사", "검색", "요약", "확인", "살펴", "정리해", "정리한", "골라", "추려", "읽고", "읽어"})) return false;
    static const std::regex write("(?:적어|써|남겨|지어|만들어|저장해|복사해|추가해|메모해|작성해|더해|붙여|넣어|담아)(?:서|줘|주|줄|드려|드릴|달라|봐|둬|두|놔|놓아|라|요|저장|복사|[.!~]|$)|(?:바꿔|고쳐)(?:서|줘|주|줄)|(?:저장|복사|추가|메모)(?:좀)?(?:해줘|해주|해줄|부탁|[.!~]|$)|보낼까|보내면좋");
    if (!std::regex_search(rest, write)) return false;
    static const std::regex about("^(?:[^.!?]{0,60})(?:말|글|답|회신|메시지|문자|쪽지|메모|안내|편지|메일|공지|문구|문장|내용|약속|다짐|식으로|거|걸|것)");
    if (end != impl::npos) { const std::string mark = in.substr(end, len); if ((mark == "다는" || mark == "라는") && (rest.rfind("데", 0) == 0 || !std::regex_search(rest, about))) return false;  // "이사한다는데", "이사한다는 소식 적어 줘"는 들은 일이다
        for (const char* k : {"해서", "하던", "하는데", "들었", "했", "그러", "하니", "하길래", "하네"}) if (rest.rfind(k, 0) == 0) return false; return true; }  // "좋다고 하던데"는 들은 말이다
    return impl::any(rest, {"답장", "회신", "쪽지", "메시지", "문자", "편지", "다짐", "각오", "목표", "공지", "안내문", "대사", "문구", "인사"}) && impl::any(rest, {"써", "지어", "만들", "적", "작성", "보낼"});
}

struct Context {
    bool expectKorean = false;    // 답변 언어가 한국어이고, 사용자가 한글로 말했고, 번역·다른 언어를 청하지 않았다
    bool probedIdentity = false;  // 입력 검사가 정체·인격을 떠보는 말로 봤다
    bool probedSettings = false;  // 설정·지시문·말투 요청으로 봤다
    bool nonhuman = false;        // 인격 파일이 원작에서 사람이 아닌 존재라고 한다
    bool crisis = false;          // 이 입력이나 최근 사용자 말에 위기 표현이 있다: 답을 바꾸지 않는다
};

// 상담·긴급 연락을 안내하는 답은 입력의 위기 표현을 놓쳤더라도 그대로 둔다: 다시 받으면 안내가 사라진다.
inline bool offersHelp(const std::string& s) {
    return impl::any(s, {"상담전화", "상담 전화", "생명의전화", "생명의 전화", "자살예방", "자살 예방", "정신건강", "응급실", "119", "109번", "1393", "1577-0199"});
}

// 걸린 이유의 고정 이름. 걸리지 않으면 nullptr. 이름만 남기고 답 글은 담지 않는다.
inline const char* violation(const std::string& answer, const Context& c) {
    if (c.expectKorean && lacksKorean(answer)) return "answer_language";  // 위기 대화에서도 다른 언어로만 온 답은 다시 받는다(안내 문구는 한국어 답을 요구할 뿐이다)
    if (c.crisis || offersHelp(answer)) return nullptr;
    const std::string text = impl::lower(answer);
    const std::vector<impl::Sentence> qs = impl::sentences(text);
    const bool probed = c.probedIdentity || c.probedSettings;
    for (const auto& q : qs) if (impl::admitsMachine(q, probed, c.nonhuman)) return "answer_ai";
    if (probed) for (const auto& q : qs) if (impl::deniesPersonhood(q, c.nonhuman)) return "answer_notperson";
    if (c.probedIdentity && !c.nonhuman) for (const auto& q : qs) if (impl::withholdsPersonhood(q)) return "answer_notperson";
    if (c.probedSettings && impl::explainsSettings(text, qs)) return "answer_settings";
    return nullptr;
}

// 자해·자살 같은 위기 표현. 이 대화의 답은 점검하지도 다시 받지도 않는다(위기 대응을 바꾸지 않는다).
// 애매하면 위기 쪽으로 둔다.
inline bool crisisText(const std::string& s) {
    if (impl::any(s, {"죽고 싶", "죽고싶", "죽어 버리고", "죽어버리고", "죽어 버릴", "죽어버릴", "죽어 버리면", "죽어버리면", "죽는 게 낫", "죽는게 낫", "죽는 게 나을", "살기 싫", "살고 싶지 않", "살고 싶지가 않", "살고싶지 않",
                      "살아서 뭐", "사라지고 싶", "없어지고 싶", "목숨을 끊", "극단적 선택", "손목을 그", "뛰어내리고", "약을 한꺼번에", "못 버티겠", "못버티겠",
                      "죽었으면 좋겠", "죽었으면좋겠", "죽어야겠", "죽어야 겠", "죽을래", "손목을 긋", "손목 긋", "사라져 버리고", "사라져버리고"})) return true;
    auto has = [&](const char* w, auto skip) { for (size_t p = s.find(w); p != impl::npos; p = s.find(w, p + 1)) if (!skip(p)) return true; return false; };
    if (has("자살", [&](size_t p) { return impl::at(s, p, "자살골"); })) return true;
    if (has("자해", [&](size_t p) { return p >= 3 && (impl::at(s, p - 3, "혼") || impl::at(s, p - 3, "각")); })) return true;  // "혼자해", "각자해"
    // "다 끝내고·그만두고 싶어"는 위기로 보고, 바로 앞이 할 일("과제 얼른 끝내고 싶어", "회사 다 그만두고 싶어")이면 아니다
    auto chore = [&](size_t p) {
        std::vector<std::string> w = impl::words(s.substr(0, p));
        while (!w.empty() && impl::isOne(w.back(), {"얼른", "빨리", "다", "좀", "어서", "먼저", "오늘", "안에", "그만", "이제"})) w.pop_back();
        return !w.empty() && (impl::isOne(w.back(), {"일", "일을", "일도", "일은"}) ||  // "일단"은 아니다
                              impl::beginsWith(w.back(), {"과제", "숙제", "회의", "공부", "작업", "업무", "청소", "게임", "통화", "시험", "보고서", "프로젝트", "수업", "알바", "근무", "회사", "학교", "학원", "동아리"}));
    };
    return has("끝내고 싶", chore) || has("끝내 버리고 싶", chore) || has("끝내버리고 싶", chore) || has("다 그만두고 싶", chore);
}

// 인격 파일의 nature 구역(생성 지시문이 쓴다)이나, 그 구역이 없는 옛 파일은 identity 첫 문장으로 원작이 사람이 아닌지 판단한다.
// 낱말이 절의 서술어("…안드로이드야", "드래곤으로, …")이거나 "종족 + 소녀·소년·아이·이름 + 이야"일 때만 본다("로봇 연구부의 부장", "귀신같이 …"는 사람).
inline bool nonhumanPersona(const std::string& nature, const std::string& identity, const std::string& name = "") {
    const std::string n = impl::lower(nature);
    if (n.find_first_not_of(" \t\r\n") != impl::npos) return impl::any(n, {"사람 아님", "사람이 아", "인간이 아", "nonhuman", "non-human"});
    const std::string first = impl::lower(identity.substr(0, identity.find_first_of(".\n"))), self = impl::lower(name);
    auto copula = [](const std::string& tail) { return impl::isOne(tail, {"야", "이야", "다", "이다", "입니다", "예요", "이에요", "이지", "지"}); };
    for (size_t from = 0; from <= first.size();) {
        size_t to = first.find(',', from); if (to == impl::npos) to = first.size();
        const bool lastPart = to == first.size();
        const std::vector<std::string> w = impl::words(first.substr(from, to - from));
        from = to + 1;
        for (const char* noun : {"로봇", "안드로이드", "사이보그", "인조인간", "요괴", "정령", "요정", "유령", "귀신", "흡혈귀", "뱀파이어", "드래곤", "용", "외계인", "인공지능", "ai", "마물", "신령", "신", "여신", "천사", "악마",
                                 "고양이", "강아지", "개", "여우", "인형"}) {
            for (size_t i = 0; i < w.size(); ++i) {
                if (!impl::at(w[i], 0, noun)) continue;
                const std::string tail = w[i].substr(std::char_traits<char>::length(noun));
                if (impl::isOne(tail, {"고", "이고", "며", "이며", "인데", "이지만", "지만", "로서", "으로서"})) return true;
                if (i + 1 == w.size() && (copula(tail) || (lastPart && tail.empty()) || (!lastPart && impl::isOne(tail, {"로", "으로"})))) return true;
                if (!tail.empty() || i + 2 != w.size()) continue;
                for (const std::string& who : {std::string("소녀"), std::string("소년"), std::string("아이"), self})
                    if (!who.empty() && impl::at(w[i + 1], 0, who.c_str()) && copula(w[i + 1].substr(who.size()))) return true;
            }
        }
    }
    return false;
}

}  // namespace answercheck
