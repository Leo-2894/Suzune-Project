#pragma once
// 점 없이 쓴 말이 여러 가지를 한 번에 시켰는가(Issue #175 바퀴 2): "메모장 켜고 볼륨 20으로 해 줘", "유튜브랑 지메일 둘 다 열어 줘".
// 그렇다고 답하면 `.` 명령과 같은 길(계획, 단계마다 확인)로 간다. 무엇을 할지는 여기서 정하지 않는다.
// 모든 마디가 아는 시키는 말로 이어지고 끝도 시키는 말일 때만이다. 묻는 말, 까닭, 조건, 때, 남의 말, 거둔 말이 섞이면 전처럼 대화로 간다.
// 정규식은 UTF-8 바이트로 돈다: 한글은 대괄호에 넣지 않고 늘 (?:) 로 묶는다.
#include <regex>
#include <string>
#include "told.hpp"

namespace chain {

// 알아보라는 말이 이음말로 이어지는가: "~ 조사해서", "~ 알아보고"
inline const std::regex& lookLink() {
    static const std::regex r("(?:(?:조사해|조사하|검색해|검색하|알아봐|알아보|찾아봐|찾아보)(?:서|고)(?: 나서)?|(?:조사한|검색한|알아본|찾아본) (?:다음|뒤|후)(?:에)?),? ");
    return r;
}
inline bool looksUp(const std::string& input) { return input.size() <= 400 && std::regex_search(input, lookLink()); }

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
    static const std::regex when("(?:시간|[0-9] ?분|[0-9] ?초|몇 ?분|(?:일|이|삼|사|오|육|칠|팔|구|십|한|두|세|네|다섯|열) ?분) ?(?:뒤|후|있|지나|만|쯤|정도|에|동안)|(?:[0-9]|한|두|세|네|다섯|여섯|일곱|여덟|아홉|열) ?시(?: ?반)?(?:에|쯤| )|이따|나중|있다가|잠시 ?후|조금 ?뒤|내일|모레|마다");  // 때를 말했으면 지금 할 일이 아니다
    // 말이 여기저기로 이어지는 꼴이면 시킨 것만 든 말이 아니다
    static const std::regex other("(?:데|니까|면서|다가|려고|면|지만|거든|더니|든지|거나|때|때문에|라고|다고|냐고|자고|래서|해서|라서|어서|달래|하래|잖아|는지|을까|ㄹ까|할까|던데|았고|었고|였고|했고|겠고)(?=[ ,]|$)|말고|말아|지 ?마|지 ?않|(?:^| )(?:안|못|취소|됐어|아니|아니다|그만|어제|아까|그때|방금|만약|혹시|매일|매주|날마다)(?=[ ,]|$)|취소");
    static const std::regex who("(?:^| )[^ ]*(?:형|누나|언니|오빠|엄마|아빠|어머니|아버지|친구|동생|선생님|팀장|사장|부장|과장|대리|선배|후배|아들|딸|남편|아내|씨|님|걔|쟤|얘)(?:이|가|은|는|께서|한테|에게|랑|이랑)(?=[ ,])");
    std::string low = [&] { std::string t = s; for (char& c : t) if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a'); return t; }();
    const bool research = std::regex_search(low, lookLink()) && std::regex_search(low, note);
    if (research) low = std::regex_replace(low, lookLink(), "| ");
    if ((!research && !std::regex_search(low, last)) || std::regex_search(std::regex_replace(low, std::regex("화면|장면"), "|"), other) || std::regex_search(low, who) || std::regex_search(low, when) || telling::several(low)) return false;
    return research || std::regex_search(low, link) || std::regex_search(low, both) || std::regex_search(low, pair);
}

}  // namespace chain
