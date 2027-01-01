// 지금 값을 알아야 셈할 수 있는 물음(Issue #175 바퀴 3): 다른 나라 돈, 금, 코인, 기름. 모델이 외운 값으로 답하지 않게 앱이 먼저 찾는다
#pragma once
#include <algorithm>
#include <regex>
#include <string>
#include <utility>
#include <vector>
#include "tasks.hpp"

namespace rates {

constexpr const char* kCoins = "비트코인|이더리움|리플|도지코인|솔라나";
inline std::string goods(const std::string& text, const std::string& flat) {  // 금, 코인, 기름의 값을 묻는가
    static const std::string many("(?:[0-9.]+|몇|한|두|세|석|네|넉|다섯|여섯|열|반) ?");
    static const std::regex price("얼마|얼만|값|가치|시세|가격|비용|주유비|몇 ?(?:만)? ?원|= ?원|[0-9만천백] ?원"), told("(?:리터|돈|그램|개)(?:당|에) ?[0-9][0-9,.]* ?(?:만)? ?원"), coin(kCoins),
        gold("(?:^| )(?:순)?금 ?(?:값|시세|" + many + "(?:돈|그램|g|냥))|(?:^| |돌)(?:금)?(?:반지|목걸이|팔찌)[^.!?]{0,12} " + many + "돈|(?:^| )(?:순)?금 ?(?:반지|목걸이|팔찌)[^!?]{0,40}[0-9] ?(?:g|그램|돈)"), oil("(휘발유|경유|등유|기름)"), litre("(?:[0-9]|일|이|삼|사|오|육|칠|팔|구|십|백) ?(?:리터|l)");
    std::smatch m; if (!std::regex_search(text, price) || std::regex_search(text, told)) return {};
    if (std::regex_search(text, gold)) return "오늘 금 한 돈 시세";
    if (std::regex_search(flat, m, coin)) return m.str() + (flat.find("달러") == std::string::npos ? " 원 시세" : " 미국 달러 시세");
    if (std::regex_search(text, litre) && std::regex_search(text, m, oil)) return "오늘 전국 " + (m[1].str() == "기름" ? std::string("휘발유") : m[1].str()) + " 평균 가격";
    return {};
}
// 지금 값을 묻는 말이면 웹에서 찾을 말("미국 달러 원 환율")을, 아니면 빈 글을 돌려준다. 찾을 말은 아래 표의 이름만으로 짓는다. 사용자가 적은 금액과 사정은 나가지 않는다
// 값을 말해 준 셈("1달러에 1400원이면"), 바뀌지 않는 셈, 지난 이야기, 앱이나 화면을 시킨 말은 아니다. 모르는 꼴은 전처럼 모델이 정한다
// shortcut: 아는 돈만 본다. 주식처럼 이름이 끝없는 것은 모델이 찾을지 정한다. 자주 틀리면 표에 더한다
inline std::string asks(const std::string& input) {
    if (input.empty() || input.size() > 400) return {};
    const std::string text = pc::lowerAscii(pc::spaced(input)), s = pc::lowerAscii(pc::squash(input));
    const auto has = [&](const std::regex& r) { return std::regex_search(s, r); };
    static const std::string digits("(?:[0-9][0-9,.]*|일|이|삼|사|오|육|칠|팔|구|십|백|천|만|억)+");
    static const std::regex other("계산기|열어|띄워|띄우|화면|사이트|브라우저|켜|파일|문서|메모|저장|적어|써줘|알림|검색|번역|영어로|일본어로|중국어로|뭐라고|뭐라|분뒤|시간뒤|분있다가"),
        then("작년|재작년|어제|그저께|지난|예전|옛날|그때|당시|내년|(?:다음달|다음주)[^.?!]*까$|전망|오를|내릴|떨어질|[0-9]년|왜|무슨뜻|뜻이|뭐야|뭔데|뭐지|관계|영향|의미|이유|원리"),
        given("\x01(?:[^.!?]{0,24})" + digits + "(?:원|krw)(?:이라|이래|이면|이었|였|적용|일때|인데|에|잡|치|쳐|기준|부르|부른|받|씩|으로치|으로잡|으로계산|으로하|으로해|되|친|래)|\x01당(?:[^.!?]{0,8})[0-9]|\x01(?:을|를|이|가|은|는)?" + digits + "에(?:준|판|파|사|산|바꿔)"), cross("\x01(?:=|은|는|에|이|가)+" + digits + "\x01(?:라|이라|이면|면|로치|로잡|일때|인데)"),
        ask("얼마|얼만|몇|환산|바꾸면|바꿔|환전하면|어때|어떻게|어케|어느정도|알려|궁금|가르쳐|계산"), number("(?:[0-9]|(?:십|백|천|만|억)(?:일|이|삼|사|오|육|칠|팔|구)?)$"), one("(?:한|두|일)$"), road("(?:경|자|이|사|여|공|소|주)$"), ends("^(?:$|[?.,!~=]|은|는|이|을|를|으로|로|면|에|얼마|얼만|몇원|몇달러|원|환율|시세|짜리|정도|어치|하고|우리|한국|한화|대략|대충|지금|오늘|현재|환전|바꾸|좀)"), after("^(?:[0-9]|백|천|(?:일|이|삼|사|오|육|칠|팔|구)(?:십|백|천|만))"), rate("환율|시세|기준율|레이트"), buy("살수|받을수|사려면|바꾸면|환전"), bare("(?:환율|시세|가치|값)(?:좀|요|은|는)?$|(?:원|원화|한화|한국돈|우리돈|우리나라돈|krw)(?:으로|로)(?:는|좀|요|해줘|해주세요|해줄래|부탁해|부탁해요)*[.~!]*$|krw$|(?:to|→|=)(?:원|krw|한화|원화)"), within("나누|나눠|팁|할인|세일|퍼센트|프로|%|더하|빼|합치|합하|합해|곱하|배로|거스름|남아|남지|남은|남을|명이|명이서|씩"), now("오늘|지금|현재|요즘|요새|시세|환율"),
        moved("올랐|내렸|떨어졌|변동|추이|그래프"), won("원화|한국돈|우리돈|우리나라돈|한화|krw|몇원|원으로|(?:[0-9]|백|천|만|억)원"), buck("([0-9]|백|천|만|십)불");
    if (has(other) || has(then) || pc::pastTalk(input)) return {};
    const bool asked = has(ask) || has(bare) || input.find('?') != std::string::npos;
    static const std::vector<std::pair<std::regex, const char*>> money = [] {
        std::vector<std::pair<std::regex, const char*>> v;
        for (const auto& [r, n] : std::initializer_list<std::pair<const char*, const char*>>{
                 {"캐나다(?:달러|돈)|cad", "캐나다 달러"}, {"호주(?:달러|돈)|aud", "호주 달러"}, {"홍콩(?:달러|돈)|hkd", "홍콩 달러"}, {"싱가포르(?:달러|돈)|싱가폴(?:달러|돈)|sgd", "싱가포르 달러"}, {"대만(?:달러|돈)|twd", "대만 달러"}, {"뉴질랜드(?:달러|돈)|nzd", "뉴질랜드 달러"},
                 {"(?:미국|미)?달러|미국돈|usd|\\$", "미국 달러"}, {"유로|eur|€", "유로"}, {"엔화|일본돈|jpy|¥|엔", "일본 엔"}, {"위안|중국돈|cny", "중국 위안"}, {"파운드|영국돈|gbp|£", "영국 파운드"}, {"프랑(?!스|크)|스위스돈|chf", "스위스 프랑"}, {"바트|태국돈|thb", "태국 바트"}, {"베트남동|베트남돈|vnd|동", "베트남 동"},
                 {"페소|필리핀돈|php", "필리핀 페소"}, {"루피아|인도네시아돈|idr", "인도네시아 루피아"}, {"루피|인도돈|inr", "인도 루피"}, {"링깃|말레이시아돈|myr", "말레이시아 링깃"}, {"리라", "튀르키예 리라"}, {"크로나|sek", "스웨덴 크로나"}, {"덴마크크로네|dkk", "덴마크 크로네"}, {"크로네|nok", "노르웨이 크로네"},
                 {"디르함|aed", "아랍에미리트 디르함"}, {"즈워티|pln", "폴란드 즈워티"}, {"루블|rub", "러시아 루블"}, {"헤알|brl", "브라질 헤알"}, {"코루나|czk", "체코 코루나"}, {"포린트|huf", "헝가리 포린트"}})
            v.emplace_back(std::regex(r), n);
        return v;
    }();
    std::vector<std::string> names; bool amount = false, wanted = false, known = false; std::string left = s;  // amount: 수가 붙은 돈, wanted: "몇 달러", "유로로", known: 자주 쓰는 돈의 이름
    for (const auto& m : money) for (size_t from = 0;;) {
        const std::string rest = left.substr(from); std::smatch k; if (!std::regex_search(rest, k, m.first)) break;
        const size_t at = from + static_cast<size_t>(k.position()), n = static_cast<size_t>(k.length()); const std::string word = k.str(), before = left.substr(0, at), tail = left.substr(at + n);
        // 다른 낱말 속의 글자("이동", "주말엔", "자유로", "프랑크푸르트", "audio")를 돈으로 읽지 않는다
        const bool bare1 = word == "엔" || word == "동", code = static_cast<unsigned char>(word[0]) < 0x80, common = word.find("달러") != std::string::npos || word == "유로" || word == "엔화" || word == "위안" || word == "파운드" || word == "바트";
        const bool many = pc::endsWith(before, "몇"), sum = std::regex_search(before, number) || (common && std::regex_search(before, one));
        const bool counted = !many && ((sum && (!bare1 || std::regex_search(tail, ends))) || (!bare1 && word != "cad" && word != "php" && std::regex_search(tail, after)));
        if ((bare1 && !counted && !many && !std::regex_search(tail, std::regex("^(?:은|이)?(?:환율|시세)"))) || (code && !counted && !has(rate)) || (word == "유로" && std::regex_search(before, road)) || (word == "파운드" && tail.rfind("리", 0) == 0)) { from = at + n; continue; }
        left.replace(at, n, "\x01"); from = at + 1;
        amount = amount || counted; known = known || common; wanted = wanted || many || tail.rfind("로", 0) == 0 || tail.rfind("으로", 0) == 0;
        if (std::find(names.begin(), names.end(), m.second) == names.end()) names.push_back(m.second);
    }
    if (std::regex_search(left, buck)) { amount = true; if (std::none_of(names.begin(), names.end(), [](const std::string& n) { return pc::endsWith(n, "달러"); })) names.push_back("미국 달러"); left = std::regex_replace(left, buck, "$1\x01"); }  // "30불"
    if (!amount && has(moved)) return {};  // 얼마나 바뀌었는지는 지금 값만으로 답할 수 없다
    if (names.empty() && s.find("환율") != std::string::npos) return std::regex_search(s, std::regex("얼마|얼만|오늘|지금|현재|알려|어때|궁금")) ? "미국 달러 일본 엔 유로 원 환율" : "";
    if (names.empty() || std::regex_search(s, std::regex(kCoins))) return asked ? goods(text, s) : std::string();
    static const std::regex weight("킬로|kg|그램|온스|톤|무게|체중|근|볼링|덤벨|아령");
    if ((names.size() == 1 && names[0] == "영국 파운드" && has(weight)) || names.size() > 3 || std::regex_search(left, given) || (names.size() > 1 && std::regex_search(left, cross)) || std::regex_search(s, std::regex("환율[^0-9]{0,18}[0-9][0-9,.]*원|레이트[^0-9]{0,6}[0-9]"))) return {};
    const bool krw = has(won); if (!krw && names.size() == 1 && !has(rate) && (has(within) || left.find("몇\x01") != std::string::npos)) return {};  // "80달러를 넷이 나누면 얼마"는 바뀌지 않는 셈이다
    if (!asked || !(amount || has(rate) || ((wanted || has(buy)) && krw) || (known && has(now) && std::regex_search(s, std::regex("얼마|얼만"))))) return {};
    std::string q; for (const std::string& n : names) q += n + " ";
    return q + (names.size() > 1 && !krw ? "환율" : "원 환율");
}

}  // namespace rates
