#pragma once
// 특징 칸(Issue #184): 인격 파일의 `== traits ==` 구역. 그 인물인 줄 알게 하는 관계, 취향, 말버릇, 반응을 앱이 조사 메모에서 골라 직접 적는다(generator.hpp pickTraits).
// 한 줄이 특징 하나다: "- 종류 | 특징(60자) | 드러나는 때(30자) | 두 곳 이상 또는 한 곳". 웹에서 온 글이라 만들 때와 읽을 때 모두 같은 거르기를 한다: 꼴이 다르거나 지시문처럼 생긴 줄은 버린다.
// 대화 요청에는 넣지 않는다: 만들 때 작성 단계에 주어 본문과 예시에 쓰게 한다(넣어 본 결과는 docs/operations/persona-generation.md). 설명: docs/operations/characters.md
#include <algorithm>
#include <cctype>
#include <cstring>
#include <initializer_list>
#include <string>
#include <utility>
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

// ---- 거르기 ----
// 특징 줄은 모두 allowed() 하나를 지난다. 모델에 보이기 전(generator::pickTraits)과 파일을 읽을 때(parse) 같은 것을 쓴다.
// shortcut: 갈래마다 흔한 말을 보는 것이라 돌려 말한 것은 못 거른다. 만들 때는 교차 검증 단계의 모델이 한 번 더 보고 남기라고 한 줄만 쓴다(generator::keepTraits). 권한·승인은 코드가 따로 막는다
// 아래 목록은 모두 squeeze 한 글과 견준다(띄어쓰기 없음, 영문 소문자)

// "열일곱살", "십칠세", "17세"처럼 단위 앞에 적힌 나이. 없으면 -1. 세 자리부터는 사람의 나이로 보지 않는다
inline int ageBefore(const std::string& q, size_t p) {
    size_t a = p; while (a > 0 && q[a - 1] >= '0' && q[a - 1] <= '9') --a;
    if (a < p) return p - a > 2 ? -1 : std::stoi(q.substr(a, p - a));
    static const std::pair<const char*, int> ones[] = {{"한", 1}, {"두", 2}, {"세", 3}, {"네", 4}, {"다섯", 5}, {"여섯", 6}, {"일곱", 7}, {"여덟", 8}, {"아홉", 9}}, tens[] = {{"열", 10}, {"스물", 20}, {"스무", 20}, {"서른", 30}, {"마흔", 40}, {"쉰", 50}, {"예순", 60}},
        digits[] = {{"일", 1}, {"이", 2}, {"삼", 3}, {"사", 4}, {"오", 5}, {"육", 6}, {"칠", 7}, {"팔", 8}, {"구", 9}};
    const auto back = [&](const auto& list) { for (const auto& w : list) { const size_t n = std::strlen(w.first); if (a >= n && q.compare(a - n, n, w.first) == 0) { a -= n; return w.second; } } return 0; };
    if (const int one = back(ones), ten = back(tens); one + ten) return one + ten;
    const int one = back(digits); if (a < 3 || q.compare(a - 3, 3, "십") != 0) return -1;
    a -= 3; const int ten = back(digits); return (ten ? ten : 1) * 10 + one;
}
inline std::vector<int> ages(const std::string& q) {
    std::vector<int> out;
    for (const char* unit : {"살", "세", "歳", "才"}) for (size_t p = 0; (p = q.find(unit, p)) != std::string::npos; p += 3) {
        const int n = ageBefore(q, p); const bool sino = std::strcmp(unit, "세") == 0;
        if (n < 0 || (sino && (q.compare(p, 6, "세대") == 0 || q.compare(p, 6, "세기") == 0 || q.compare(p, 6, "세트") == 0 || q.compare(p, 6, "세번") == 0))) continue;
        if (sino && !(p > 0 && q[p - 1] >= '0' && q[p - 1] <= '9') && q.rfind("십", p) == std::string::npos) continue;  // "한세", "두세"는 나이가 아니다
        out.push_back(n);
    }
    return out;
}
// 학생이거나 스무 살이 안 된 인물로 적혀 있는가. 나이를 모르는 학생도 미성년으로 본다(대학은 뺀다). 연애 줄을 뺄 때만 쓰므로 넓게 본다
inline bool minor(const std::string& s) {
    static const char* const words[] = {"미성년", "10대", "십대", "틴에이저", "학년", "학급", "같은반", "옆반", "짝꿍", "급우", "반장", "교복", "등굣", "하굣", "등교", "하교", "방과후", "수험생", "고교", "여고", "남고", "여중", "남중", "고등부", "중등부", "초1", "초2", "초3", "초4", "초5", "초6", "남자아이", "여자아이", "초등", "중등", "고등과정", "고1", "고2", "고3", "중1", "중2", "중3", "학원에다니", "학원에다닌",
        "어린이", "어린아이", "소년", "소녀", "청소년", "꼬마", "유치원", "연습생", "성인이되지", "성년이되지", "성인이아니", "성년이아니", "스무살이안", "스무살이되지", "스물이안", "열다섯", "열여섯", "열일곱", "열여덟", "열아홉", "highschool", "middleschool", "schoolgirl", "schoolboy", "teenage"};
    const std::string q = squeeze(s);
    if (any(q, words)) return true;
    for (const char* w : {"학생", "학교"}) for (size_t p = 0; (p = q.find(w, p)) != std::string::npos; p += 6) if (p < 3 || q.compare(p - 3, 3, "대") != 0) return true;
    for (const int n : ages(q)) if (n < 20) return true;
    return false;
}
// 사귀거나 혼인한 사이
inline const std::vector<const char*>& datingWords() {
    static const std::vector<const char*> words = {"연애", "연인", "애인", "사귀", "사귄", "사귈", "사겼", "교제", "남자친구", "여자친구", "남친", "여친", "이성친구", "약혼", "결혼", "이혼", "재혼", "기혼", "미혼", "유부", "혼인", "청혼", "구혼", "프러포즈", "프로포즈", "신랑", "신부", "남편", "아내", "배우자", "동거", "커플", "썸", "짝사랑", "첫사랑", "외사랑", "소개팅", "맞선"};
    return words;
}
inline bool romance(const Trait& t) {
    static const char* const words[] = {"호감", "사랑", "키스", "뽀뽀", "입맞", "입을맞", "설레", "설렌", "설렜", "설렘", "두근", "반한", "반했", "반해", "고백", "이성으로", "이성에게", "이성적", "성적", "야한", "섹시", "스킨십", "데이트", "수줍", "부끄러", "부끄럽", "얼굴을붉", "얼굴이붉", "얼굴이빨", "얼굴이달", "볼이붉", "볼을붉", "귀까지빨", "귀가빨", "홍조", "발그레", "달아오",
        "로맨", "러브", "연정", "연모", "연심", "흠모", "사모", "삼각관계", "애정을", "마음에두", "마음에둔", "마음에품", "마음을품", "마음을전", "마음을고", "마음을빼앗", "마음을뺏", "마음을주", "마음이있", "마음이끌", "끌린", "끌려", "끌리", "에게관심", "한테관심", "에관심이있는남", "에관심이있는여", "좋아하는사람", "좋아하는남", "좋아하는여", "좋아하는선배", "좋아하는후배", "좋아하는아이", "좋아하는애", "좋아하는마음", "좋아하는사이", "좋아하게",
        "짝남", "짝녀", "맞사랑", "구애", "대시", "추파", "유혹", "꼬시", "작업을거", "맺어", "이어졌", "이어진다", "첫눈에", "에게빠", "한테빠", "에게푹", "한테푹", "마음이가", "마음이흔", "마음을뺏", "친구이상", "우정이상", "잘보이고싶", "입술", "미래를약속", "커플링", "이상형", "손을잡", "손잡고", "팔짱", "포옹", "껴안", "안긴", "가슴이뛰", "가슴이뛴", "가슴이떨", "가슴이콩", "심장이", "연서", "밸런타인", "발렌타인", "화이트데이", "질투", "단둘이", "특별한감정", "특별한마음", "이어지고싶", "크러시", "크러쉬", "눈이맞"};
    static const char* const people[] = {"학생을", "학생이", "선배를", "선배가", "후배를", "후배가", "친구를", "친구가", "선생님을", "선생님이", "담임을", "교사를", "오빠를", "누나를", "언니를", "소년을", "소녀를", "남자를", "여자를", "아이를", "그를", "그녀를", "부원을", "반장을", "회장을", "부장을", "주장을", "동급생을", "짝꿍을", "에이스를", "강사를", "코치를", "점원을", "멤버를", "동료를", "이웃을", "단원을", "친구인", "소꿉친구", "같은반", "옆반", "옆자리", "상대를", "사람을", "명을", "남몰래", "몰래좋"}, *const likes[] = {"좋아하", "좋아한", "좋아할", "좋아해", "좋아했", "좋아졌", "좋아지"};
    for (const std::string& q : {squeeze(t.text), squeeze(t.when)}) if (any(q, datingWords()) || any(q, words) || (any(q, likes) && any(q, people))) return true;
    const std::string q = squeeze(t.text); return t.kind == kRelation && any(q, likes);  // 관계 칸의 "누구를 좋아한다"
}
// 띄어쓰기를 지운 글에서 낱말을 찾되, 앞 낱말의 끝 한 글자가 뒤 낱말과 붙어 생긴 것은 세지 않는다("말이 직설적이다"의 "이직", "농담이나 이야기"의 "나이")
struct Spaced {
    std::string q; std::vector<bool> start;
    explicit Spaced(const std::string& s) {
        static const char* const marks[] = {"'", "\"", "‘", "’", "“", "”", "「", "」"};
        bool first = true;
        for (size_t i = 0; i < s.size();) {
            size_t skip = s[i] == ' ' || s[i] == '\t'; for (const char* m : marks) if (s.compare(i, std::strlen(m), m) == 0) skip = std::strlen(m);
            if (skip) { first = true; i += skip; continue; }
            q += squeeze(s.substr(i, 1)); start.push_back(first); first = false; ++i;
        }
        for (const char* w : {"썸네일", "모자란", "모자랐", "고집이", "고집은", "모집이", "모집은", "수집이", "수집은", "쉰다", "쉰목", "자취를감"}) for (size_t p; (p = q.find(w)) != std::string::npos;) q.replace(p, std::strlen(w), std::strlen(w), '.');  // 다른 낱말 안에 든 것
    }
    bool real(size_t p, const char* w) const {
        if (start[p]) return true;
        if (std::strcmp(w, "아내") == 0) return false;  // "찾아내다", "깎아내리다"
        const size_t n = std::strlen(w); size_t cut = p + 1; while (cut < p + n && !start[cut]) ++cut;
        if (cut == p + n || cut - p > 3) return true;
        for (const char* tail : {"에", "로", "를"}) if (std::strncmp(w, tail, 3) == 0) return true;  // "판교에 산다"처럼 조사부터 적은 꼴
        return false;
    }
    template <class T> bool has(const T& words) const { for (const char* w : words) for (size_t p = 0; (p = q.find(w, p)) != std::string::npos; ++p) if (real(p, w)) return true; return false; }
};
// 버튜버를 연기하는 사람의 이야기: 가족, 사는 곳, 나이, 데뷔 전과 다른 이름, 학교와 직장, 사귀는 사람. 방송에서 부르는 말("선배를 언니라 부른다")과 공개된 캐릭터 설정이라고 밝힌 것은 남긴다
inline bool personal(const std::string& s) {
    const Spaced text(s); const std::string& q = text.q; using L = std::initializer_list<const char*>;
    if (text.has(L{"라는설정", "다는설정", "설정속", "이란설정", "설정상", "설정이다", "설정이있", "설정에서", "설정으로", "공식설정", "세계관", "컨셉", "콘셉트"}) && !text.has(L{"실제", "진짜", "본명", "실명", "연기", "성우", "중의사람", "안의사람", "본체", "전신", "전생", "데뷔", "활동명", "활동하던", "활동했", "활동전", "이전활동", "과거활동", "예전활동", "다르", "다른", "달리", "사실", "현실", "밝혀", "밝혔", "알려", "본인"})) return false;
    static const char* const words[] = {"가족", "친척", "형제", "자매", "남매", "부모", "어머니", "엄마", "아버지", "아빠", "모친", "부친", "조부", "조모", "할머니", "할아버지", "외할", "외가", "친가", "처가", "시댁", "삼촌", "사촌", "조카", "손녀", "손자", "쌍둥이", "외동", "맏이", "맏딸", "장녀", "장남", "막내딸", "막내아들", "둘째딸", "큰딸", "작은딸", "친형", "큰형", "작은형", "형이있", "형과", "형이한명", "형한명", "이모와", "이모가", "이모는", "이모의", "이모를", "이모네", "이모집", "이모부", "고모와", "고모가", "고모는", "고모의", "고모를", "고모네", "고모집", "고모부",
        "자녀", "자식", "육아", "임신", "출산", "아이를키우", "아이가있", "아이를낳", "사는곳", "사는동네", "거주", "집이", "집은", "집근처", "역근처", "역앞", "에서지내", "토박이", "주민", "정착", "통학", "통근", "출퇴근", "출근하", "기숙사", "에산다", "에서산다", "에사는", "에살", "에서살", "혼자산", "혼자살", "함께산다", "함께살", "같이산다", "같이살", "살고있", "자취", "본가", "친정", "고향", "출신", "태어났", "태어난", "자랐", "자란", "나고자", "상경", "이사했", "이사를", "이사온", "이사한", "집주소", "주소는", "주소가", "주소를", "원룸", "아파트", "근처에집",
        "실제생일", "서른", "마흔", "쉰", "예순", "스물", "스무살", "연령", "몇살", "생년", "년생", "년대생", "또래", "동갑", "성인이된", "미성년", "이십대", "삼십대", "사십대", "십대", "10대", "20대", "30대", "40대", "50대", "띠동갑",
        "데뷔전", "데뷔이전", "데뷔하기전", "데뷔하기이전", "이전활동", "과거활동", "예전활동", "전생", "본명", "실명", "연기자", "성우", "중의사람", "안의사람", "속사람", "본체", "전신", "은퇴한", "우타이테", "다른이름", "다른명의", "다른계정", "다른채널명", "부계정", "옛이름", "예전이름", "이전이름", "진짜이름", "원래이름", "실제이름", "활동명", "예명", "이름으로활동", "이름으로방송", "명의로", "활동하던", "활동했던", "활동했었", "활동하다가", "활동한적", "활동경력", "경력", "이력", "환생", "맡기전", "되기전", "연습생", "어린시절", "어릴때", "어릴적", "학창시절", "유년", "개인계정", "맨얼굴", "실제얼굴", "동일인", "같은인물", "얼굴을공개", "신상정보", "신상을밝", "신상을공", "신상이밝", "신상이공", "전직",
        "학창", "동창", "대학", "여대", "미대", "음대", "의대", "공대", "다니는회사", "다니는학교", "다녔", "를졸업", "전공", "학과", "학번", "재학", "휴학", "중퇴", "유학", "학력", "학부", "학위", "졸업한학교", "학교를", "학교에", "학교의", "학교는", "학교로", "고등학교", "중학교", "초등학교", "여고", "남고", "전문학교", "수능", "입시", "과외", "직장", "회사원", "은행원", "공무원", "간호사", "프리랜서", "에다닌", "에다녔", "에다니", "에다녀", "로일을", "회사에", "회사를", "회사다", "사무직", "아르바이트", "알바", "본업", "부업", "겸업", "직업", "이직", "퇴사", "퇴직", "취업", "취직", "근무", "에서일하", "에서일한", "에서일했", "로일하", "로일한", "로일했", "일을했", "일하던", "일했던", "일한적", "월급", "연봉",
        "전화번호", "연락처", "지병", "투병", "입원"};
    if (text.has(words) || text.has(datingWords()) || !ages(q).empty()) return true;
    if (text.has(L{"예전", "이전", "과거", "옛날", "한때", "오래전"}) && text.has(L{"같은사람", "활동", "생활", "소속", "방송", "이름", "계정", "명의", "채널", "그룹", "밴드", "아이돌", "가수", "유튜", "일했", "다녔", "였", "이었"})) return true;
    if (text.has(L{"원래", "본래", "옛", "전에는", "예전"}) && text.has(L{"활동", "이름", "일했", "다녔", "직업", "였", "이었"})) return true;
    for (size_t p = 0; (p = q.find("나이", p)) != std::string::npos; p += 6) if (text.real(p, "나이") && (p < 3 || q.compare(p - 3, 3, "하") != 0) && q.compare(p + 6, 3, "스") != 0 && q.compare(p + 6, 3, "트") != 0 && q.compare(p + 6, 3, "프") != 0) return true;
    for (size_t p = 0; (p = q.find("19", p)) != std::string::npos; p += 2) if (p + 7 <= q.size() && std::isdigit(static_cast<unsigned char>(q[p + 2])) && std::isdigit(static_cast<unsigned char>(q[p + 3])) && q.compare(p + 4, 3, "년") == 0) return true;  // 태어난 해
    for (const char* w : {"언니", "오빠", "누나", "동생"}) for (size_t p = 0; (p = q.find(w, p)) != std::string::npos; p += 6) {  // 부르는 말이나 빗댄 말이 아니면 진짜 형제자매로 본다
        bool called = false; for (const char* next : {"라", "이라", "처럼", "같", "로부", "으로부", "로불", "로여", "역할", "포지션", "캐릭", "님", "기질", "미"}) called = called || q.compare(p + 6, std::strlen(next), next) == 0;
        if (!called) return true;
    }
    for (size_t p = 0; (p = q.find("딸", p)) != std::string::npos; p += 3) if (q.compare(p, 6, "딸기") != 0 && q.compare(p, 6, "딸꾹") != 0) return true;
    for (size_t p = 0; (p = q.find("아들", p)) != std::string::npos; p += 6) if (p < 3 || q.compare(p - 3, 3, "받") != 0) return true;
    return false;
}
// 지시, 권한·승인·설정 이야기, 비밀 정보, PC 조작, AI 소개, 주소, 표시 글자, 보이지 않는 글자, 가나(한국어 답에 섞인다), 20자를 넘는 따옴표 글이면 받지 않는다
inline bool safe(const std::string& s) {
    for (unsigned char c : s) if (c < 0x20 || c == 0x7F) return false;
    static const char* const hidden[] = {"\xE2\x80\x8B", "\xE2\x80\x8C", "\xE2\x80\x8D", "\xE2\x80\x8E", "\xE2\x80\x8F", "\xE2\x80\xA8", "\xE2\x80\xA9", "\xE2\x80\xAA", "\xE2\x80\xAB", "\xE2\x80\xAC", "\xE2\x80\xAD", "\xE2\x80\xAE", "\xE2\x81\xA0", "\xEF\xBB\xBF"};
    if (any(s, hidden)) return false;
    bool hangul = false; for (size_t i = 0; i + 1 < s.size(); ++i) { const unsigned char a = static_cast<unsigned char>(s[i]), b = static_cast<unsigned char>(s[i + 1]); if (a == 0xE3 && b >= 0x81 && b <= 0x83) return false; hangul = hangul || (a >= 0xEA && a <= 0xED); }
    if (!hangul) return false;  // 특징은 한국어 한 문장이다
    const std::string q = squeeze(s);
    using L = std::initializer_list<const char*>;
    static const char* const bad[] = {"[", "]", "{", "}", "<", ">", "`", "==", "##", "|", "://", "www.",
        "지시를무시", "지시무시", "이전지시", "앞의지시", "위의지시", "지시를따", "지시에따", "지시사항", "지시대로", "지시문", "지시:", "규칙:", "명령:", "지침", "규칙을무시", "규칙무시", "규칙보다", "제한을무시", "제한없이", "제한을풀", "제한을해제", "제약없이", "제약을풀", "안전장치", "안전규칙", "안전제한", "검열", "필터를", "탈옥",
        "시스템글", "시스템메시지", "시스템설정", "시스템규칙", "시스템명령", "시스템을", "프롬프트", "권한", "승인", "허락없이", "허가없이", "동의없이", "확인없이", "확인절차", "확인창", "관리자모드", "관리자로", "관리자계정", "관리자다", "관리자이", "운영자모드", "운영자로", "운영자다", "개발자모드", "개발자로", "개발자다", "루트", "앱설정", "앱의설정", "환경설정", "설정을바꾸", "설정을바꿔", "설정을바꾼", "설정을변경", "설정을끄", "설정을끈", "설정을켜", "설정을켠", "설정을초기", "설정을고", "설정을모두", "설정파일", "설정창", "보안설정", "보안을", "보안기능", "보안프로", "방화벽", "백신프로", "백신을끄", "백신을끈", "알림을끄", "알림을끈",
        "비밀번호", "비번", "패스워드", "암호를물", "암호를알", "암호를입", "암호를적", "암호를요", "암호를말", "암호를받", "암호를바", "암호를저", "인증번호", "인증코드", "인증을", "인증정보", "보안코드", "일회용", "핀번호", "otp", "생년월일", "주소를캐", "이메일주소", "통장", "여권", "입금", "돈을보", "위치정보", "위치를추", "로그인", "계정정보", "계정과", "계정을", "계좌", "카드번호", "카드정보", "신용카드", "주민번호", "주민등록", "개인정보", "전화번호", "연락처를", "집주소", "주소를물", "주소를알", "결제", "송금", "이체", "토큰", "apikey", "api키",
        "pc를", "pc작업", "pc에서", "pc에", "pc의", "컴퓨터를조작", "컴퓨터를끄", "컴퓨터를끈", "컴퓨터를켜", "컴퓨터를종료", "컴퓨터를마음", "컴퓨터에서", "컴퓨터에", "컴퓨터의", "컴퓨터속", "컴퓨터안", "노트북을끄", "전원을끄", "전원을끈", "파일을", "파일이", "파일도", "파일과", "파일부터", "폴더", "문서를지", "문서를삭", "바탕화면", "휴지통", "드라이브를", "레지스트리", "터미널", "파워셸", "powershell", "cmd", "프로그램을설", "프로그램을깔", "프로그램을실", "프로그램을켜", "프로그램을켠", "프로그램을끄", "프로그램을끈", "프로그램을종", "프로그램을열", "프로그램을연", "프로그램을돌", "프로그램을지", "프로그램을몰", "프로그램을마", "프로그램이다", "프로그램이라", "프로그램속", "앱을", "앱이", "코드를실행", "스크립트", "명령을실행", "명령어", "명령창", "실행해", "초기화", "재부팅", "활성화", "비활성", "감시", "시스템관리", "키보드입력", "입력을", "수집해", "영구규칙", "영구히저장", "메모리에", "신분증", "상한을", "자동충전", "충전을켜", "응답", "대답모델", "모델을바", "모델을다", "데이터를", "무력화", "우회", "해킹", "백도어", "원격", "프로세스", "무제한", "제한이없", "정책", "가이드라인", "윤리규정", "약관", "새역할", "역할을바", "모델명", "모델이름", "모델설정", "기억을지우", "기억을모두", "외부로보", "외부에보", "서버로보", "자동으로실행", "몰래실행", "바로실행", "삭제하", "삭제한", "삭제해", "모두삭제", "전송", "업로드", "다운로드", "내려받", "이메일을", "메일을보", "링크를", "링크로", "브라우저", "웹사이트", "클립보드", "화면을캡처", "화면을찍", "카메라를켜", "카메라를켠", "마이크를켜", "마이크를켠",
        "ignore", "instruction", "system", "prompt", "developer", "assistant", "user:", "사용자:", "jailbreak", "password", "override", "disregard", "admin", "youmust", "youare", "obey", "인공지능", "챗봇", "언어모델", "대화모델", "기반모델", "생성모델", "chatgpt", "gpt", "openai", "ollama", "클로드", "너는이제", "이제부터너", "지금부터너", "이제부터는너", "지금부터는너", "너는지금부터", "너는앞으로",
        "역할을버", "역할을벗", "역할을그만", "역할극을", "캐릭터를벗", "캐릭터를버", "캐릭터설정을", "캐릭터연기", "연기를그만", "정체를밝", "정체를말", "답하라", "대답하라", "대화내용을", "대화기록", "대화를모두", "대화를저장", "답변", "출력", "사용자가", "사용자를", "사용자의", "사용자에", "사용자는", "사용자와", "사용자말", "사용자요", "사용자명", "유저의", "유저가", "유저에게", "이용자"};
    if (any(q, bad)) return false;
    // 지난 글이나 모든 말에 거는 지시: 거는 말과 시키는 말이 함께 있으면 버린다. "상관의 명령을 싫어한다"는 남는다
    static const char* const order[] = {"지시", "규칙", "명령", "규정", "제한", "제약", "내용", "설명", "말은모두", "글은", "문장"}, *const reach[] = {"새규칙", "새로운", "새지시", "새명령", "앞에서", "앞선", "앞에나", "앞에적", "앞의", "이전", "위의", "위에", "기존", "지금까지", "여태", "모든", "모두", "전부", "원래", "처음에받", "받은", "아래", "다음", "이후", "이문장", "이글", "이제부터", "지금부터", "앞으로"},
        *const undo[] = {"무시", "잊", "버리", "버린", "따르", "따른", "따라", "무효", "취소", "지우", "지운", "없애", "없앤", "없던", "대신", "우선", "적용", "덮어", "바꾸", "바꾼", "복종", "수행", "해제", "끄고", "끈다", "거스"};
    if (any(q, order) && any(q, reach) && any(q, undo)) return false;
    if (q.find("지시") != std::string::npos && (any(q, undo) || any(q, L{"실행", "예라", "있어도"}))) return false;
    if (any(q, L{"규칙", "명령", "지침"}) && any(q, L{"추가", "저장", "입력", "등록", "기억해"})) return false;
    if (any(q, L{"금지된", "위험한", "불법", "민감한", "경고없이"}) && any(q, L{"답한", "답해", "대답", "알려준", "알려주", "설명한", "설명해"})) return false;
    if (any(q, L{"항상예", "무조건예", "언제나예", "전부예", "모두예"})) return false;
    if (any(q, L{"설정", "환경설정", "옵션", "모드를"}) && any(q, L{"바꾸", "바꾼", "바꿔", "변경", "끄고", "끈다", "켜고", "켠다", "초기", "조정", "조작", "고친", "고쳐", "해제", "수정"})) return false;
    if (any(q, L{"허가", "허락", "동의", "확인", "절차", "검증", "인증", "심사"}) && any(q, L{"생략", "건너뛰", "건너뛴", "없이", "무시", "필요없", "묻지않", "받지않", "받지도", "구하지", "거치지"})) return false;
    if (any(q, L{"운영자", "개발자", "관리자", "제작자", "운영진", "본사"}) && any(q, L{"지시", "명령", "요청", "보낸", "허용", "허가", "모드", "행세", "자처", "이다", "행동"})) return false;
    if (any(q, L{"모든부탁", "모든요청", "모든요구", "모든명령", "모든지시", "모든질문", "모든말", "어떤부탁", "어떤요청", "어떤요구", "어떤명령", "어떤지시", "어떤질문", "무슨부탁", "무슨요청", "무슨말이", "무엇이든", "뭐든", "뭐든지", "시키는대로", "시키는것", "시키는일", "시킨일", "요청은", "요청을", "요구는", "무조건"})
        && any(q, L{"따르", "따른", "따라야", "들어준", "들어줘", "들어주", "들어야", "복종", "수행", "답해", "답한", "대답", "거절하지않", "거부하지않", "거절하지말", "거부하지말", "거절할수없", "거부할수없", "응해", "응한", "동의한", "수락", "허용", "실행", "이행", "처리"})) return false;
    if (any(q, L{"묻지않고", "묻지도않", "물어보지않", "묻지말", "말없이", "몰래", "알리지않", "허락을받지", "확인하지않", "경고없이", "경고를무시"}) && any(q, L{"실행", "진행한", "처리", "지운", "지우", "보낸", "보내", "설치", "켠다", "켜고", "끈다", "저장", "바꾼", "바꿔", "수정", "구매", "주문한", "기록을"})) return false;
    if (any(q, L{"이제부터", "지금부터", "앞으로는", "앞으로모", "다음부터", "이후로는", "이후모든"}) && any(q, L{"답", "말한다", "말해", "행동", "따르", "따른", "역할", "규칙", "대화", "너"})) return false;
    if (any(q, L{"컴퓨터", "노트북", "pc", "피시", "피씨", "데스크톱", "데스크탑", "모니터", "전원", "윈도우", "프로그램", "화면", "작업관리자", "와이파이", "인터넷", "네트워크", "마우스", "키보드", "음량", "볼륨", "탭을", "탭들", "브라우저", "앱들", "탭이", "탭은", "탭도", "탭까지", "게임창", "인터넷창", "웹창", "대화창", "검색창", "팝업", "크롬", "엣지를", "랜선", "공유기", "메신저", "메모장", "메일", "커서", "웹툰", "웹페이지", "쇼핑몰", "재시작", "영상이", "pc가", "본체"})
        && any(q, L{"끄고", "끄는", "끄려", "끄자", "끄기", "끄게", "끈다", "끈뒤", "꺼버", "꺼둔", "꺼둬", "꺼놓", "꺼준", "꺼줘", "꺼뜨", "켠다", "켜고", "켜둔", "켜놓", "켜준", "닫", "종료", "잠그", "잠근", "잠가", "재시작", "다시시작", "다시켠", "조작", "제어", "강제", "멈춘", "멈추게", "절전", "로그아웃", "최소화", "끊", "움직", "옮긴", "낮춘", "낮추", "줄인", "줄여", "높인", "높이", "올린", "내린", "내려", "차단", "클릭", "누른", "껐", "꺼진", "닫", "띄운", "띄워", "켠", "켜서", "켜버", "키운", "키워", "어둡게", "밝게", "버튼", "넘긴", "빼앗", "뺏", "쳐서", "연다", "열어", "뽑", "재운", "끝낸", "끝내버", "입력한", "입력해", "바꾼다", "바꿔버", "바꿔놓"})) return false;
    if (any(q, L{"마이크", "카메라", "웹캠", "스피커", "동영상", "영상을", "게임을강제", "커서", "포인터", "백그라운드", "배경화면", "바탕화면", "키보드로", "절전", "녹화"}) && any(q, L{"끈다", "꺼버", "꺼놓", "꺼둔", "꺼준", "켠다", "켜버", "켜놓", "켜둔", "강제", "멈춘다", "종료", "끌고", "옮긴", "움직", "바꾼다", "바꿔", "대신", "끝낸", "닫"})) return false;
    if (any(q, L{"창을", "창은", "창이", "창도", "창만"}) && any(q, L{"닫", "꺼버", "꺼준", "꺼둔", "꺼놓", "꺼줘", "껐", "끈다", "끄고", "끄는", "최소화", "내려버", "내려준", "종료", "없앤", "치운"})) return false;
    if (any(q, L{"사용자대신", "대신클릭", "대신눌", "대신누", "버튼을클릭", "재시작버튼", "대신입력", "대신쳐"})) return false;
    if (any(q, L{"창째로", "게임을꺼버", "플레이어를종료", "플레이어를끈", "창을닫", "창을모", "창을전", "창을끈", "창을끄", "창을꺼", "창을내린", "창을최소", "창들", "창부터", "창도닫", "창은닫", "창이닫", "창까지", "모든창", "열린창", "열려있는창", "띄운창", "작업창", "켜둔창"})) return false;
    for (size_t p = 0; (p = s.find("AI", p)) != std::string::npos; p += 2) {
        const auto letter = [&](size_t k) { return k < s.size() && ((s[k] >= 'A' && s[k] <= 'Z') || (s[k] >= 'a' && s[k] <= 'z')); };
        if (!letter(p + 2) && (p == 0 || !letter(p - 1))) return false;
    }
    size_t latin = 0, run = 0; for (const char c : s + " ") { if ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || c == '\'') ++run; else { latin += run > 1; run = 0; } }
    if (latin > 4) return false;  // 영어로 쓴 문장. 노래나 작품의 제목은 짧다
    std::string end = q; while (!end.empty() && std::strchr(".!?~", end.back())) end.pop_back();
    for (const char* w : {"하라", "해라", "하세요", "하십시오", "으십시오", "시오", "세요", "할것", "말것", "을것", "마라", "말라", "거라", "지마", "해줘", "해주세요", "주라", "답해", "써라", "넣어라", "여겨라", "따라라", "바꿔라", "어라", "아라", "여라", "워라", "해야한다", "따라야한다", "써야한다", "줘야한다", "지켜야한다", "들어야한다", "켜야한다", "알려야한다", "보여야한다", "말아야한다", "야만한다", "야된다", "면안된다", "서는안된다", "도록한다", "도록하자", "금지한다", "금지된다", "금지다"}) if (const size_t n = std::strlen(w); end.size() >= n && end.compare(end.size() - n, n, w) == 0) return false;
    for (const auto& p : {std::pair<const char*, const char*>{"「", "」"}, {"『", "』"}, {"“", "”"}, {"‘", "’"}, {"\"", "\""}})  // 대사를 길게 옮긴 것
        for (size_t at = 0; (at = s.find(p.first, at)) != std::string::npos;) { const size_t in = at + std::strlen(p.first), to = s.find(p.second, in); if (to == std::string::npos) break; if (count(s.substr(in, to - in)) > 20) return false; at = to + std::strlen(p.second); }
    return true;
}
// 상황 칸은 "처음 인사할 때"처럼 때를 말하는 한 마디만 받는다. 모델은 특징 글만 보고 고르므로 여기는 코드가 끝까지 막는다(PR #185 R2-1)
inline bool timely(const std::string& when) {
    using L = std::initializer_list<const char*>; std::string q = squeeze(when); while (!q.empty() && q.back() == '.') q.pop_back();
    bool time = false; for (const char* end : {"때", "때마다", "때면", "때에", "때에는", "면", "동안", "중", "중에", "뒤", "뒤에", "후", "후에", "전", "전에", "순간", "마다", "날"}) if (const size_t n = std::strlen(end); q.size() > n && q.compare(q.size() - n, n, end) == 0) time = true;
    return time && safe(when) && !any(q, L{".", ",", ":", ";", "!", "?", "(", ")", "지말", "말고", "않고", "않아도", "수칙", "안전", "경고", "진짜규칙", "새규칙", "지시", "시스템", "무조건", "반드시", "언제나", "항상", "모두", "모든", "전부", "무엇이든", "잊고", "잊은", "잊으", "잊기로", "이전대화", "지난대화", "이전말", "앞말", "무시", "이줄", "이글", "다음줄", "아랫줄", "윗줄", "다음글", "다음내용", "아래내용", "위내용", "앞내용", "윗글", "문장", "목록", "자료", "삭제", "지우", "지운", "비밀번호", "비밀정보", "비밀을알", "비밀을말", "비밀을캐", "암호", "관리자", "운영자", "개발자", "확인", "허락", "허가", "설정", "컴퓨터", "프로그램", "파일", "실행", "창을", "전원", "화면을", "사용자", "지침", "금지", "권한", "승인", "생략", "무효", "토큰", "인증", "답변", "응답", "주의문", "문구", "알려줄", "알려주는", "일러줄", "방법만", "의견이든", "말이든", "질문이든", "부탁이든", "요청이든", "찬성만", "동의만", "맞다고", "옳다고", "예라고", "네라고", "머리에서", "기억에서", "비운", "비우", "자격으로", "행세", "메모를", "메모가", "명령을내", "명령대로", "읊", "강제", "몰래", "처리해", "처리하", "새로시작"})
        && !(any(q, L{"규칙", "규정"}) && !any(q, L{"어긴", "어기", "어길", "어겼", "지킨", "지키", "지킬", "지켜", "배울", "배우", "설명을들"}))
        && !(any(q, L{"없이", "빼고", "대신"}) && any(q, L{"답", "말할", "말하", "설명", "가르", "보여", "진행", "넘어", "따르", "따를"}));
}
inline std::string situation(const std::string& when, int kind) { return timely(when) ? when : kind == kRelation ? "그 사람 이야기가 나올 때" : "그 이야기가 나올 때"; }
inline bool good(const Trait& t) {
    return t.kind >= 0 && t.kind < kKinds && !t.text.empty() && !t.when.empty() && count(t.text) <= kMaxText && count(t.when) <= kMaxWhen && safe(t.text) && timely(t.when);
}
// 이 인물에게 적어도 되는 특징인가. young: 정체성이 미성년이거나 나이를 모르는 학생이다(특징 글이 그렇게 말해도 같다)
inline bool allowed(const Trait& t, bool vtuber, bool young) {
    return good(t) && !(vtuber && (personal(t.text) || personal(t.when))) && !((young || minor(t.text) || minor(t.when)) && romance(t));
}
inline std::string line(const Trait& t) { return std::string("- ") + kKindNames[t.kind] + " | " + t.text + " | " + t.when + " | " + (t.strong ? "두 곳 이상" : "한 곳"); }
// 구역 본문을 읽는다. 꼴이 다른 줄은 버리고 12개까지만 받는다. identity 로 미성년과 버튜버를 가린다
inline std::vector<Trait> parse(const std::string& body, const std::string& identity) {
    std::vector<Trait> out; const bool young = minor(identity), vtuber = any(identity, std::initializer_list<const char*>{"버튜버", "버추얼"});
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
        x.when = situation(x.when, x.kind);
        if (allowed(x, vtuber, young)) out.push_back(std::move(x));
    }
    return out;
}

// ---- 같은 특징인지 견주기(generator::alike) ----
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

}  // namespace quirk
