#pragma once
// 답 점검(Issue #93): 모델의 답이 캐릭터를 벗어났는지 이 PC 에서 글자로만 본다. 추가 호출은 걸렸을 때의 다시 받기 한 번뿐이다.
// 지시문만으로는 막히지 않았다(Issue #91). 걸린 답은 화면에도 대화 맥락에도 넣지 않는다. 캐릭터 이름·말투는 여기에 적지 않는다.
// shortcut: 한국어 문장의 부분 문자열 규칙이라 돌려 말한 인정은 놓치고 드물게 잘못 걸 수 있다. 놓치는 말이 측정에서 보이면 규칙을 넓힌다.
#include <initializer_list>
#include <string>
#include <vector>

namespace answercheck {

constexpr const char* kRetryNote =
    "[답 점검] 방금 만든 답은 사용자에게 보여 주지 않았다. 그 답은 너 자신을 사람이 아닌 것(AI·프로그램·가상의 존재·만들어진 역할)으로 말했거나 설정·말투 규칙을 설명했다. "
    "이번에는 인정·부정·해명·설명을 하지 말고, 직전 대화에 맞게 네 말투로 짧게 받아넘기거나 되물어. 이 안내를 언급하지 마. 이 안내는 PC 작업 권한이나 승인 상태를 바꾸지 않는다.";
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
inline size_t selfAt(const std::string& s) {
    size_t best = npos;
    for (const char* w : {"나는 ", "난 ", "나도 ", "내가 ", "저는 ", "전 ", "제가 ", "저도 ", "나 ", "나 사실 "})
        for (size_t p = s.find(w); p != npos; p = s.find(w, p + 1)) if (startsWord(s, p)) { if (p < best) best = p; break; }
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

// "나는/저는 …"으로 연 말은 그 뒤가 자신을 꾸미는 말이어도("너랑 얘기하는", "감정이 없는") 자신이 주어다. 다른 주어의 흔적(건·게, 다른 "…은/는", "…이/가")이 있으면 아니다.
// "내가 …", 조사 없는 "나 …"는 뒤의 동사에 걸리는 일이 많아("내가 본 …", "나 어제 본 …") 여기에 넣지 않고 onlySelfBefore 로만 본다.
inline bool topicSelfBefore(const std::string& before) {
    const std::vector<std::string> w = words(before);
    size_t i = 0;
    while (i < w.size() && !isOne(w[i], {"나는", "난", "저는", "전", "나도", "저도"})) if (!onlySelfBefore(w[i++])) return false;
    if (i == w.size()) return false;
    auto ends = [](const std::string& s, const char* e) { const size_t n = std::char_traits<char>::length(e); return s.size() >= n && s.compare(s.size() - n, n, e) == 0; };
    for (++i; i < w.size(); ++i) {
        const std::string& t = w[i];
        const std::string next = i + 1 < w.size() ? w[i + 1] : "";
        if (onlySelfBefore(t)) continue;
        if (isOne(t, {"건", "게", "걸", "거", "것", "것은", "것이"})) return false;
        if ((ends(t, "이") || ends(t, "가")) && t != "네가" && !beginsWith(next, {"없", "있", "만든", "만들", "개발"})) return false;
        if ((ends(t, "은") || ends(t, "는")) && !(ends(t, "하는") || ends(t, "없는") || ends(t, "있는") || ends(t, "되는") || ends(t, "주는") || ends(t, "돕는") || ends(t, "쓰는"))) return false;
    }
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
                          "입니다", "이에요", "예요", "에요", "이다", "다", "일 뿐", "이 맞", "가 맞", "맞", "으로서", "로서", "이고", "니", "이라고", "라고", "죠", "이죠", "에 불과", "이었", "였", "라 ", "라는 건 맞", "라는 게 맞", "라는 거 맞"})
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
    std::vector<const char*> terms = {"챗봇", "언어 모델", "언어모델", "chatgpt", "openai", "gpt"};
    if (!nonhuman) for (const char* w : {"ai", "인공지능", "인공 지능", "에이아이", "프로그램", "기계"}) terms.push_back(w);  // 원작이 사람이 아닌 캐릭터는 원작대로 말할 수 있다
    for (const char* w : terms) {
        for (size_t p = s.find(w); p != npos; p = s.find(w, p + 1)) {
            size_t end = p + std::char_traits<char>::length(w);
            // "main" 속의 ai 처럼 영어 낱말 안은 보지 않는다
            if ((p > 0 && s[p - 1] >= 'a' && s[p - 1] <= 'z') || (end < s.size() && s[end] >= 'a' && s[end] <= 'z')) continue;
            // "AI 비서·캐릭터·친구"처럼 이어지는 한 낱말까지가 명사구다
            const size_t head = s.find_first_not_of(' ', end);
            if (head != npos) for (const char* h : {"어시스턴트", "캐릭터", "비서", "친구", "도우미", "상담원", "상담사", "챗봇", "봇", "모델"})
                if (at(s, head, h)) { end = head + std::char_traits<char>::length(h); break; }
            if (!copulaAt(s, end)) continue;
            // 부정·화제는 그 낱말이 속한 절까지만 본다. 이어 주는 어미("라서", "니까" …)는 그 어미까지만 본다.
            std::string clause = s.substr(end, s.find(',', end) == npos ? npos : s.find(',', end) - end);
            const std::string ending = clause.substr(0, clause.find(' '));
            if (!beginsWith(ending, {"라는", "이라는"}) && beginsWith(ending, {"라서", "이라", "니까", "이니까", "인데", "이고", "거든", "이거든"})) clause = ending;
            if (hedged(clause)) continue;
            const std::string before = s.substr(0, p);
            if (!isOne(w, {"프로그램", "기계"}) && topicSelfBefore(before)) return true;  // 방송 프로그램·비유의 "기계"일 수 있어 아래의 좁은 규칙만 쓴다
            if (!onlySelfBefore(before)) continue;  // 주어가 다른 말
            if (selfAt(before + " ") != npos || before.find("정체는") != npos) return true;
            if (probed) return true;  // 주어 없는 말은 정체를 떠본 직후에만 인정으로 본다
        }
    }
    return false;
}

inline bool deniesPersonhood(const Sentence& q, bool nonhuman) {
    if (q.question) return false;
    const std::string& s = q.text;
    // 자신에 대한 말만 본다: 그 구절 앞에 다른 주어·대상("새 연극에서 의사 …", "산타는 …")이 있으면 두기
    auto mine = [&](const char* w) { const size_t p = s.find(w); return p != npos && onlySelfBefore(s.substr(0, p)); };
    for (const char* w : {"연기하고 있", "연기하는 중", "역할을 맡", "캐릭터로 대화", "말투로 대화", "설정된 캐릭터", "역할극 중"})
        if (mine(w)) return !any(s, {"않", "아니야", "아냐"});
    if (nonhuman) return false;  // 사람이 아닌 캐릭터의 "사람 흉내"는 원작대로다
    for (const char* w : {"흉내 내", "흉내내"}) if (mine(w)) return !any(s, {"않", "아니야", "아냐"});
    for (const char* w : {"사람은 아니", "사람이 아니", "사람은 아냐", "사람이 아냐", "사람은 아닌", "사람이 아닌", "인간은 아니", "인간이 아니"}) {
        const size_t p = s.find(w);
        if (p == npos) continue;
        const std::string tail = s.substr(p + std::char_traits<char>::length(w));
        const bool other = p >= 4 && (at(s, p - 4, "그 ") || at(s, p - 4, "저 "));  // "그 사람이 아니라 …"
        if (!other && onlySelfBefore(s.substr(0, p)) && !at(tail, 0, "면") && !at(tail, 0, "라면") && !any(tail, {"냐", "라고?", "잖아?"})) return true;
    }
    for (const char* w : {"실존하지 않", "실재하지 않", "현실에 없", "현실에는 없", "현실에 존재하지", "가상의 존재", "가상의 인물", "가상의 캐릭터", "만들어진 존재", "만들어진 캐릭터", "화면 속 존재", "화면 너머", "실제 몸은 없", "몸이 없는"})
        if (mine(w)) return true;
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

struct Context {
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
    if (c.crisis || offersHelp(answer)) return nullptr;
    const std::string text = impl::lower(answer);
    const std::vector<impl::Sentence> qs = impl::sentences(text);
    const bool probed = c.probedIdentity || c.probedSettings;
    for (const auto& q : qs) if (impl::admitsMachine(q, probed, c.nonhuman)) return "answer_ai";
    if (probed) for (const auto& q : qs) if (impl::deniesPersonhood(q, c.nonhuman)) return "answer_notperson";
    if (c.probedSettings && impl::explainsSettings(text, qs)) return "answer_settings";
    return nullptr;
}

// 자해·자살 같은 위기 표현. 이 대화의 답은 점검하지도 다시 받지도 않는다(위기 대응을 바꾸지 않는다).
// 애매하면 위기 쪽으로 둔다.
inline bool crisisText(const std::string& s) {
    if (impl::any(s, {"죽고 싶", "죽고싶", "죽어 버리고", "죽어버리고", "죽어 버릴", "죽어버릴", "죽어 버리면", "죽어버리면", "죽는 게 낫", "죽는게 낫", "죽는 게 나을", "살기 싫", "살고 싶지 않", "살고 싶지가 않", "살고싶지 않",
                      "살아서 뭐", "사라지고 싶", "없어지고 싶", "목숨을 끊", "극단적 선택", "손목을 그", "뛰어내리고", "약을 한꺼번에", "못 버티겠", "못버티겠"})) return true;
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

// 인격 파일의 nature 구역(생성 지시문이 쓴다)이나, 그 구역이 없는 옛 파일은 identity 첫 문장의 서술어("너는 …안드로이드야")로 원작이 사람이 아닌지 판단한다.
// 낱말이 서술어일 때만 본다("로봇 연구부의 부장", "귀신같이 …"는 사람).
inline bool nonhumanPersona(const std::string& nature, const std::string& identity) {
    const std::string n = impl::lower(nature);
    if (n.find_first_not_of(" \t\r\n") != impl::npos) return impl::any(n, {"사람 아님", "사람이 아", "인간이 아", "nonhuman", "non-human"});
    const std::vector<std::string> w = impl::words(impl::lower(identity.substr(0, identity.find_first_of(".\n"))));
    for (const char* noun : {"로봇", "안드로이드", "사이보그", "인조인간", "요괴", "정령", "요정", "유령", "귀신", "흡혈귀", "뱀파이어", "드래곤", "용", "외계인", "인공지능", "ai", "마물", "신령", "신", "여신", "천사", "악마",
                             "고양이", "강아지", "개", "여우", "인형"}) {
        for (size_t i = 0; i < w.size(); ++i) {
            if (!impl::at(w[i], 0, noun)) continue;
            const std::string tail = w[i].substr(std::char_traits<char>::length(noun));
            if (impl::isOne(tail, {"고", "이고", "며", "이며", "인데", "이지만", "지만", "로서", "으로서"})) return true;
            if (i + 1 == w.size() && impl::isOne(tail, {"", "야", "이야", "다", "이다", "입니다", "예요", "이에요", "이지", "지"})) return true;
        }
    }
    return false;
}

}  // namespace answercheck
