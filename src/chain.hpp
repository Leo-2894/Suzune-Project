#pragma once
// 점 없이 쓴 말이 여러 가지를 한 번에 시켰는가(Issue #175 바퀴 2): "메모장 켜고 볼륨 20으로 해 줘", "유튜브랑 지메일 둘 다 열어 줘".
// 그렇다고 답하면 `.` 명령과 같은 길(계획, 단계마다 확인)로 간다. 무엇을 할지는 여기서 정하지 않는다.
// 모든 마디가 아는 시키는 말로 이어지고 끝도 시키는 말일 때만이다. 묻는 말, 까닭, 조건, 때, 남의 말, 거둔 말이 섞이면 전처럼 대화로 간다.
// 정규식은 UTF-8 바이트로 돈다: 한글은 대괄호에 넣지 않고 늘 (?:) 로 묶는다.
#include <regex>
#include <set>
#include <string>
#include <vector>
#include "told.hpp"

namespace chain {

// 알아보라는 말이 이음말로 이어지는가: "~ 조사해서", "~ 알아보고"
inline const std::regex& lookLink() {
    static const std::regex r("(?:(?:조사해|조사하|검색해|검색하|알아봐|알아보|찾아봐|찾아보)(?:서|고)(?: 나서)?|(?:조사한|검색한|알아본|찾아본) (?:다음|뒤|후)(?:에)?),? ");
    return r;
}
inline bool looksUp(const std::string& input) { return input.size() <= 400 && std::regex_search(input, lookLink()); }

// 시킨 것만 든 말이 아닌가: 때, 까닭, 조건, 남의 말, 거둔 말, 누가 하는 일인지가 섞였다
inline bool mixed(const std::string& low) {
    static const std::regex when("(?:시간|[0-9] ?분|[0-9] ?초|몇 ?분|(?:일|이|삼|사|오|육|칠|팔|구|십|한|두|세|네|다섯|열) ?분) ?(?:뒤|후|있|지나|만|쯤|정도|에|동안)|(?:[0-9]|한|두|세|네|다섯|여섯|일곱|여덟|아홉|열) ?시(?: ?반)?(?:에|쯤| )|이따|나중|있다가|잠시 ?후|조금 ?뒤|내일|모레|마다");  // 때를 말했으면 지금 할 일이 아니다
    // 말이 여기저기로 이어지는 꼴이면 시킨 것만 든 말이 아니다
    static const std::regex other("(?:데|니까|면서|다가|려고|면|지만|거든|더니|든지|거나|때|때문에|라고|다고|냐고|자고|래서|해서|라서|어서|달래|하래|잖아|는지|을까|ㄹ까|할까|던데|았고|었고|였고|했고|겠고)(?=[ ,]|$)|말고|말아|지 ?마|지 ?않|(?:^| )(?:안|못|취소|됐어|아니|아니다|그만|어제|아까|그때|방금|만약|혹시|매일|매주|날마다)(?=[ ,]|$)|취소");
    static const std::regex who("(?:^| )[^ ]*(?:형|누나|언니|오빠|엄마|아빠|어머니|아버지|친구|동생|선생님|팀장|사장|부장|과장|대리|선배|후배|아들|딸|남편|아내|씨|님|걔|쟤|얘)(?:이|가|은|는|께서|한테|에게|랑|이랑)(?=[ ,])");
    return std::regex_search(std::regex_replace(low, std::regex("화면|장면"), "|"), other) || std::regex_search(low, who) || std::regex_search(low, when);
}
inline std::string tidied(const std::string& raw) {  // 끝의 부호를 떼고 영어를 소문자로
    std::string s = raw; while (!s.empty() && std::string(" \t\r\n.!~?").find(s.back()) != std::string::npos) s.pop_back();
    for (char& c : s) if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
    return s;
}
// 점 없이 쓴 말이 폴더 정리, 작업 환경 묶음, 화면 이름 붙이기를 시킨 말인가(#175 바퀴 3). 말 전체가 그 꼴일 때만이고, 무엇을 할지와 승인은 `.` 명령과 같은 길이 정한다
enum class Feature { Tidy, TidyBack, Capture, Make, Save };
inline const std::string& pleases() {  // 시키는 말의 끝. 묻는 꼴이어도 부탁이다
    static const std::string s = "(?: ?(?:라|줘|줘요|줘라|줘봐|주라|주세요|주십시오|줄래(?:요)?|주실래요|줄 ?수 ?있(?:어|니|나|을까|어요|나요|을까요)|주실 ?수 ?있(?:어요|나요|을까요)|주시겠어요|주시겠습니까|주면 ?좋겠(?:어|어요|다|네|네요)|주시면 ?(?:좋겠어요|돼요|됩니다|고맙겠어요|감사하겠습니다)|놔|놔 ?(?:줘|줘요|주라|주세요)|놔라|놓으세요|둬|둬줘|둬라|두세요|봐|봐요))?$";
    return s;
}
// 폴더 하나와 그 안의 파일을 가리키는 말만 있는가. 모르는 낱말이 하나라도 있으면("다운로드 속도가 느린 까닭", "사진 잘 찍는 법") 파일을 정리하라는 말이 아니다
inline bool folderOnly(const std::string& s) {
    static const std::set<std::string> known = {"다운로드", "바탕화면", "바탕", "원드라이브", "onedrive", "desktop", "download", "downloads"}, kinds = {"문서", "사진", "그림", "음악", "동영상", "비디오", "영상"},
        plain = {"어", "음", "야", "저기", "자", "그", "내", "제", "우리", "거기", "여기", "안", "안에", "속", "속에", "있는", "있던", "쌓인", "널린", "널려", "든", "들어", "들어있는", "담긴", "모인", "쌓여", "것", "거", "것들", "거들", "걸", "걸로", "파일", "파일들", "아이콘", "아이콘들", "자료", "자료들", "전부", "다", "모두", "모든", "싹", "좀", "한번", "한", "번", "착착", "깔끔하게", "깨끗하게", "가지런히", "알아서", "폴더", "폴더로", "하위", "따로", "각각", "새", "만들어서", "만들어", "묶어서", "나눠서", "나누어", "나눠", "모아서", "같은", "찍은", "받은", "내려받은", "너무", "많은", "지저분해", "지저분한", "지저분하니까", "복잡해", "뒤죽박죽이야", "엉망이네", "엉망이야", "정리", "청소"};
    std::vector<std::string> w(1); for (const char c : s) if (c == ' ' || c == ',') { if (!w.back().empty()) w.emplace_back(); } else w.back() += c;
    if (w.back().empty()) w.pop_back();
    const auto bare = [](std::string x) { for (const std::string t : {"에서", "에", "을", "를", "은", "는", "도", "의", "이", "가"}) if (x.size() > t.size() && x.compare(x.size() - t.size(), t.size(), t) == 0) { x.resize(x.size() - t.size()); break; } return x; };
    bool where = false;
    for (size_t i = 0; i < w.size(); ++i) {
        const std::string x = bare(w[i]), after = i + 1 < w.size() ? w[i + 1] : "", next = bare(after); const bool file = next == "폴더" || next == "파일" || next == "파일들" || (w[i] == x + "에" && (after == "있는" || after == "있던" || after == "쌓인" || after == "널린" || after == "든" || after == "담긴" || after == "모인"));
        if (known.count(x)) where = true;
        else if (x == "화면" && i && w[i - 1] == "바탕") where = true;
        else if (kinds.count(x)) { if (!file) return false; where = true; }  // "문서 정리해 줘"는 글을 다듬으라는 말일 수 있다
        else if (x.size() > 3 && x.compare(x.size() - 3, 3, "들") == 0 && kinds.count(x.substr(0, x.size() - 3))) where = true;
        else if (x.size() > 6 && x.compare(x.size() - 6, 6, "폴더") == 0) where = true;
        else if (next == "폴더" && !plain.count(x)) where = true;  // "과제 폴더"
        else if (!plain.count(w[i]) && !plain.count(x)) return false;
    }
    return where;
}
inline bool orders(Feature f, const std::string& raw, const std::string& name = {}) {
    std::string s = tidied(raw); if (s.empty() || s.size() > 400 || s.find_first_of("\n\"'`") != std::string::npos) return false;
    static const std::string ask = "(?: ?좀| ?부탁(?:해|해요|할게|할게요|드려요|드립니다|드릴게요|합니다)?| ?ㄱㄱ)?$", bit = "(?: ?좀| ?한 ?번| ?싹| ?다)? ?";
    static const std::regex by("(?:종류|유형|형식|타입|확장자|달|월|연월)(?: ?별로| ?별| ?대로| ?마다| ?단위(?:로)?| ?끼리)"),
        sorted("(?:(?:정리|정돈|분류|가지런히|가지런하게)" + bit + "해|나눠|갈라|묶어|모아|치워|담아|넣어)" + pleases()), tidy("정리" + bit + "해" + pleases() + "|정리 ?(?:좀 ?)?부탁[^ ]*$"), noun("(?:정리|정돈|분류)" + ask),
        back("^(?:아까 |방금 )?(?:파일 |폴더 )?정리(?:한|했던)? ?(?:거|것|걸|폴더|파일)?(?:를|을)? ?(?:다시 |도로 |전부 |다 |좀 )*(?:되돌려|원래대로 ?(?:해|돌려))" + pleases()),
        keep("(?:(?:저장|기억|등록)" + bit + "해|만들어|남겨|담아|(?:로|라고|모드|묶음) ?해 ?(?:놔|둬)(?:줘)?)" + pleases() + "|저장" + ask), make("(?:모드|묶음)(?:를|을)?(?: ?하나| ?좀)? ?만들어" + pleases()),
        here("(?:지금|현재|여기|이대로|이 ?(?:상태|조합|구성|배치)|이것들|(?:켜|열|띄|떠|펼)[^ ]{0,9}(?:| )(?:둔|놓은|진|린|운|있는)|(?:켠|연|띄운|열린|켜진))"), what("(?:지금|현재) ?(?:거|것)|창|프로그램|앱|화면|배치|구성|조합|상태|세팅|이대로|이것들|(?:켜|열|띄)[^ ]{0,9} ?[^ ]{0,9} (?:거|것)");
    if (f == Feature::TidyBack) return std::regex_search(s, back);
    if (f == Feature::Make) {  // "공부 모드 만들어 줘. 메모장 켜고 볼륨 20": 무엇을 넣을지가 뒤에 있다
        const size_t at = s.find_first_of(".!,"); if (at == std::string::npos) return false;
        const std::string head = tidied(s.substr(0, at)), rest = s.substr(at + 1);
        return std::regex_search(head, make) && std::regex_search(rest, std::regex("켜|열|띄|볼륨|소리|밝기")) && !mixed(head) && !mixed(rest);
    }
    if (f == Feature::Tidy) {  // 어느 폴더인지와, 정리하라는 말이거나 무엇별로 나누라는 말이 함께 있어야 한다
        const bool how = std::regex_search(s, by); std::smatch m;
        if (!(how ? std::regex_search(s, m, sorted) || std::regex_search(s, m, noun) : std::regex_search(s, m, tidy))) return false;
        return folderOnly(std::regex_replace(s.substr(0, static_cast<size_t>(m.position(0))), by, " "));
    }
    if (!std::regex_search(s, keep) || (f == Feature::Capture && !(std::regex_search(s, here) && std::regex_search(s, what)))) return false;
    if (const std::string n = tidied(name); !n.empty()) if (const size_t at = s.rfind(n); at != std::string::npos) s = s.substr(0, at) + "|" + std::regex_replace(s.substr(at + n.size()), std::regex("^ ?(?:모드|묶음)?(?:이)?라고(?: ?해서)?"), "|");  // 붙일 이름 안의 말은 보지 않는다
    static const std::regex points("(?:^| )(?:이|그|요|저|여기|방금|아까|지금|연|띄운|보는|보던|열린|본|뜬|준) (?:[^ ]+ )?(?:화면|사이트|페이지|주소)|(?:화면|사이트|페이지|주소)(?:을|를|은|는|도|,)|(?:연|띄운) (?:거|것)|https?://|[a-z0-9]\\.[a-z]{2,}");  // 화면을 가리켜야 한다. "화면 밝기"는 그 화면이 아니다
    if (f == Feature::Save && !std::regex_search(s, points)) return false;
    return !mixed(std::regex_replace(s, std::regex("(?:^| )(?:방금|아까|지금)(?: 막| 그| 네가)?(?= )"), " | "));
}
// 저장한 묶음(names)을 켜거나 끝내라는 말이면 `.` 명령이 아는 꼴("공부 모드 시작", "공부 모드 끝")로 고쳐 적는다. 아니면 빈 글
inline std::string turns(const std::string& raw, const std::vector<std::string>& names) {
    const std::string s = tidied(raw); if (s.empty() || s.size() > 300) return {};
    static const std::string bit = "(?:를|을|로|으로)? ?(?:좀 |다시 |이제 |지금 |바로 )*";
    static const std::regex on("^ ?(?:모드|묶음)" + bit + "(?:켜|켜자|열어|시작|시작해|시작하자|실행|실행해|실행하자|띄워|불러와|불러|바꿔|들어가|들어가자|전환해|가자|가동|가동해|켜기|on|부탁(?:해|해요|할게|할게요|드려요|드립니다)?)(?: ?부탁[^ ]*$|" + pleases() + ")"),
        off("^ ?(?:모드|묶음)" + bit + "(?:끝|끝내|끝내자|꺼|끄자|닫아|종료|종료해|종료하자|그만|그만해|그만하자|마쳐|마치자|해제|해제해|내려|마무리|마무리해|끄기|닫기|끝내기|off)(?: ?부탁[^ ]*$|" + pleases() + ")"),
        lead("^(?:(?:자|이제|그럼|그러면|좋아|슬슬|오케이|음|어|저기|그|내|아까|저장한|저장해 ?둔|만든|만들어 ?둔),? )*$"), clause("(?:,|니까) $");
    for (const std::string& name : names) {
        const std::string n = tidied(name); if (n.empty()) continue;
        for (size_t at = s.find(n); at != std::string::npos; at = s.find(n, at + 1)) {
            if (at && s[at - 1] != ' ') continue;
            const std::string head = s.substr(0, at), tail = s.substr(at + n.size());
            if (!std::regex_search(head, lead) && (!std::regex_search(head, clause) || mixed(std::regex_replace(head, std::regex("니까"), "|")))) continue;  // 앞에 까닭만 붙은 것은 된다: "곧 회의니까 회의 모드 켜 줘"
            if (std::regex_search(tail, on)) return name + " 모드 시작";
            if (std::regex_search(tail, off)) return name + " 모드 끝";
        }
    }
    return {};
}

inline bool several(const std::string& raw) {
    std::string s = raw; while (!s.empty() && std::string(" \t\r\n.!~").find(s.back()) != std::string::npos) s.pop_back();
    if (s.empty() || s.size() > 400 || s.find_first_of("?\n\"'`") != std::string::npos) return false;
    static const std::string please = "(?: ?(?:줘|줘요|줘라|주라|주세요|주십시오|줄래(?:요)?|놔|놔라|놔줘|둬|둬줘|봐|봐요|버려))?";
    static const std::string act = "(?:열어|켜|띄워|실행해|닫아|꺼|내려|올려|줄여|키워|높여|낮춰|맞춰|바꿔|옮겨|복사해|만들어|압축해|풀어|멈춰|틀어|재생해|저장해|적어|써|버려|지워|최소화해|최대화해|음소거해|넣어|붙여|놓아|(?:로|게) ?해)";  // 맨 "해"는 "기억해", "사랑해"도 된다
    static const std::regex last("(?:^| )[^ ]*" + act + please + "$");
    static const std::regex link("(?:열|켜|띄우|실행하|닫|끄|내리|올리|줄이|키우|높이|낮추|맞추|바꾸|옮기|복사하|만들|압축하|풀|멈추|틀|재생하|저장하|적|버리|지우|최소화하|최대화하|음소거하|넣|로 하)고(?: 나서)?,? "
                                 "|(?:연|켠|띄운|실행한|닫은|끈|내린|올린|줄인|키운|높인|낮춘|맞춘|바꾼|옮긴|복사한|만든|압축한|푼|멈춘|튼|저장한|적은|버린|지운|넣은|최소화한|최대화한) (?:다음|뒤|후)(?:에)?,? "
                                 "|" + act + " ?(?:주고|놓고|두고|줘,|주세요,|줘 그리고|주세요 그리고|줘\\.|주세요\\.),? ");
    // "~ 조사해서 문서로 정리해 줘": 찾기와 적기 둘을 시킨 말이다
    static const std::regex note("(?:^| )(?:문서|파일|메모|텍스트)(?: ?파일)?(?:로|으로|에|에다|에다가) (?:[^ ]+ )?(?:정리해|저장해|적어|써|남겨|만들어)" + please + "$");
    static const std::regex both("(?:랑|이랑|하고|와|과|,) ?[^,]* (?:둘 ?다|두 ?개|셋 ?다|세 ?개|한꺼번에)(?: |$)");
    static const std::regex pair("^[^ ,]+(?: [^ ,]+)?(?:이랑|랑|하고) ?[^ ,]+(?: [^ ,]+)? (?:좀 )?(?:열어|켜|띄워|실행해|닫아|꺼)" + please + "$");  // "메모장이랑 계산기 켜 줘"
    std::string low = [&] { std::string t = s; for (char& c : t) if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a'); return t; }();
    const bool research = std::regex_search(low, lookLink()) && std::regex_search(low, note);
    if (research) low = std::regex_replace(low, lookLink(), "| ");
    if ((!research && !std::regex_search(low, last)) || mixed(low) || telling::several(low)) return false;
    return research || std::regex_search(low, link) || std::regex_search(low, both) || std::regex_search(low, pair);
}

}  // namespace chain
