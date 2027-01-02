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
// 말 속에 이미 값이 있는가. s 는 빈칸을 뺀 글이다: "70달러라 치고", "9원이라 생각하고", "14만 원으로 잡으면"
inline bool assumes(const std::string& s) {
    static const std::regex r("(?:[0-9]|백|천|만|억|\x01)(?:원|\x01)?(?:짜리)?(?!로치면얼|로치면어)(?:이라고|라고|이라|라|으로|로)?(?:치고|치면|칠때|칠게|친다|쳐|쳤을|가정|생각하|생각해|보고|보면|볼때|잡고|잡으|잡아|두고|두면|놓고|하고계산|하고셈|하면서)");
    return std::regex_search(s, r);
}
inline bool wonAmount(const std::string& s) {  // "1400원", "14만 원". "몇 원", "원으로"는 아니다
    static const std::regex r("(?:[0-9]|[0-9](?:백|천|만|억)|(?:일|이|삼|사|오|육|칠|팔|구|십|백|천)(?:백|천|만|억|십)|천|만|억)원(?!화|유|래|으로(?:얼마|환산|바꿔|바꾸|[?.!~]*$))");
    static const std::regex how("몇(?:십|백|천|만|억)+"); return std::regex_search(std::regex_replace(s, how, "몇"), r);
}
inline std::string goods(const std::string& text, const std::string& flat) {  // 금, 코인, 기름의 값을 묻는가
    static const std::string many("(?:[0-9.]+|몇|한|두|세|석|네|넉|다섯|여섯|열|반) ?");
    static const std::regex price("얼마|얼만|값|가치|시세|가격|비용|주유비|몇 ?(?:만)? ?원|= ?원|[0-9만천백] ?원"), told("(?:리터|돈|그램|개)(?:당|에) ?[0-9][0-9,.]* ?(?:만)? ?원"), coin(kCoins),
        gold("(?:^| )(?:순)?금 ?(?:값|시세|" + many + "(?:돈|그램|g|냥))|(?:^| |돌)(?:금)?(?:반지|목걸이|팔찌)[^.!?]{0,12} " + many + "돈|(?:^| )(?:순)?금 ?(?:반지|목걸이|팔찌)[^!?]{0,40}[0-9] ?(?:g|그램|돈)"), oil("(휘발유|경유|등유|기름)"), litre("(?:[0-9]|일|이|삼|사|오|육|칠|팔|구|십|백) ?(?:리터|l)");
    std::smatch m; if (!std::regex_search(text, price) || std::regex_search(text, told) || assumes(flat) || std::regex_search(flat, std::regex("(?:하나|한개|1개|한돈|1돈|한그램|1그램|1g|한리터|1리터)(?:당|에|가|이|은|는|을|를)?[0-9][0-9.,]*(?:만|억|천|달러)")) || (wonAmount(flat) && !std::regex_search(flat, std::regex("샀|사뒀|주고산|지금팔|시세")))) return {};
    if (std::regex_search(text, gold)) return "오늘 금 한 돈 시세";
    if (std::regex_search(flat, m, coin)) return m.str() + (flat.find("달러") == std::string::npos ? " 원 시세" : " 미국 달러 시세");
    if (std::regex_search(text, litre) && std::regex_search(text, m, oil)) return "오늘 전국 " + (m[1].str() == "기름" ? std::string("휘발유") : m[1].str()) + " 평균 가격";
    return {};
}
// 때를 정해 나중에 알려 달라는 말("내일 아홉 시에 환율 보라고 알려 줘")과, 창이나 복사한 글을 읽으라는 말인가(#175 바퀴 3, R1-1). 이런 말은 모델이 정한다
// 시키는 말은 "알려 줘"만이 아니다("보라고 해 줘", "체크 부탁해", "까먹지 않게 해 줘"). 끝말이 무엇이든 때를 정했으면 나중 일이다
inline bool elsewhere(const std::vector<std::string>& w) {
    static const std::regex read("^(?:창|탭|글|페이지|클립보드|본문)(?:에|의|을|은|이|만|에서|에는|에서는)?$|^복사"), little("^(?:좀|꼭|다시|한번|또|나한테|저한테|나에게|제게|해|말|한마디|얘기|이야기)$"),
        order("^(?:알려|말해|깨워|불러|일러|얘기해|확인해|찾아|보내|보여|계산해|체크해|챙겨)|^봐(?:요|줘|주|줄|봐)?[?.!,~]*$|(?:줘|줘요|줘라|주라|주세요|줄래|줄래요|주십시오|주렴|다오|부탁|부탁해|부탁해요|부탁할게|부탁드려요|부탁드립니다|부탁합니다)[?.!,~]*$|^(?:줄|주실)[?.!,~]*$"), bid("^(?:해|해라|해요)[?.!,~]*$"),
        now("^(?:알려|말해|불러|일러|얘기해|확인|찾아|보내|봐|보여|계산|환산|체크|조회)(?:해|줘|주|줄|봐|[?.!,~]|$)"), quoted("(?:라고|다고|자고|냐고)$"), until("(?:하|않|보|말|두|나|되|있)(?:게|도록)$"), glued("(?:라고|다고|자고|않게|하게|보게|도록)(?:좀)?(?:해줘|해주|해달|부탁)"), much("(?:얼마|몇)[^ ]*$"), asked("(?:인지|만지|떤지|는지|은지|싼지|될지)[?.!,~]*$"), wonder("^(?:궁금|모르|몰라)|^(?:알고|알아|알아요)[?.!,~]*$"), key("(?:환율|시세)$"),
        ends("[?.!,~]$|[^ ](?:데|니까|거든|지만|려고|아서|어서|해서|라서|느라)$|(?:결제한|구매한|주문한|받은)$|^(?:산|쓴)$"), since("[^ ]이라$"), present("(?:^| )(?:지금|현재)"),
        when("(?:^| )(?:[0-9]{1,2}|한|두|세|네|다섯|여섯|일곱|여덟|아홉|열|열한|열두|열 한|열 두) ?시(?: |반|정각|쯤|에|엔|경|까지|마다|부터|되|이면|면|전|$)|[0-9]{1,2}:[0-9]{2}|(?:분|시간|일|주일|사흘|나흘|열흘|보름|이틀|하루|한달|조금|잠시|잠깐) ?(?:뒤|후|있다|이따)|(?:^| )(?:내일|모레|글피|이따|나중에|매일|매주|매달|매월|날마다|주말|평일|다음 ?주|다음 ?달|다음에|다다음|월말|월초|연말|(?:월|화|수|목|금|토|일)요일|[0-9]{1,2}월 ?[0-9]{1,2}일|[0-9]{1,2}일(?:에|날| (?:아침|점심|저녁|밤|새벽|오전|오후|낮)))|(?:아침|점심|저녁|밤|새벽|오전|오후|낮|정오|자정)(?:에|엔|쯤|때|마다)|점심시간|(?:기|하고|끝나고|출근|퇴근|때) ?(?:전에|나서|길에)|(?:출근|퇴근|도착|외출)(?:하면|할 때|했을 때)|일어나면|일어날 때|때 (?:알려|말해)|때마다");
    const auto is = [&](size_t i, const std::regex& r) { return std::regex_search(w[i].substr(0, 60), r); };
    for (size_t i = 0; i < w.size(); ++i) if (is(i, read)) return true;
    const auto later = [&](size_t k, size_t i, bool soon, bool told) {  // i 앞의 말에 때가 있는가. soon: 값을 말해 달라는 말이라 까닭("내일 출국인데")에서 멈춘다
        std::string clause; if (k && std::regex_search(w[k - 1].substr(0, 60), std::regex("니까$"))) clause = " " + w[--k];  // "볼 거니까 알려 줘"
        const auto stops = [&](const std::string& x) { const std::string t = x.substr(x.size() > 60 ? x.size() - 60 : 0); return std::regex_search(t, ends) || (told && std::regex_search(t, since)); };
        while (k && !(soon && stops(w[k - 1]))) clause = " " + w[--k] + clause;
        return std::regex_search(clause + " " + (i < w.size() ? w[i] : std::string()), when) && !(soon && std::regex_search(clause, present));
    };
    if (const size_t n = w.size(); n > 1 && is(n - 1, bid) && (is(n - 2, until) || (is(n - 2, quoted) && !is(n - 2, much) && !pc::endsWith(w[n - 2], "이라고")))) return true;  // "보라고 해"
    for (size_t i = w.size(); i-- > 0;) if (is(i, order)) {
        size_t k = i; bool soon = is(i, now), told = false, care = false; while (k && (is(k - 1, little) || is(k - 1, order)) && !is(k - 1, quoted) && !is(k - 1, until)) { --k; soon = soon || is(k, now); }
        for (size_t n = k; n <= i; ++n) { told = told || w[n].rfind("알려", 0) == 0 || w[n].rfind("말해", 0) == 0; care = care || w[n].rfind("챙겨", 0) == 0 || w[n].rfind("깨워", 0) == 0; }
        if (is(i, glued) && !std::regex_search(w[i].substr(0, 60), std::regex("^(?:얼마|몇)"))) return true;  // "보라고해줘"
        if (k && is(k - 1, quoted) && !is(k - 1, much)) return true;  // "보라고 알려 줘"
        if (k && !soon && is(k - 1, until)) return true;  // "잊지 않게 해 줘"
        return later(k, k, soon || (k && (is(k - 1, now) || (!care && (is(k - 1, asked) || is(k - 1, key))))), told);
    }
    bool embedded = false; for (size_t i = 0; i < w.size(); ++i) { if (is(i, wonder)) return false; embedded = embedded || is(i, asked); }
    return embedded && later(w.size(), w.size(), true, false);  // "내일 아홉 시에 환율 얼마인지 봐야 돼"
}
// 물은 것이 그 값인가: 환율, 시세, 값 뒤에 아는 물음 말만 온다. "환율 우대해 주는 은행", "시세 보는 법"처럼 모르는 낱말이 이어지면 다른 것을 물은 말이다
inline bool valueAsked(const std::vector<std::string>& w) {
    static const std::regex key("환율|시세|기준율|레이트|가격|금값|가치"), tail("^(?:은|는|이|가|을|를|도|랑|이랑|하고|좀|요|이요)?(?:얼마[^ ]*|얼만[^ ]*|몇이[^ ]*|몇 ?원[^ ]*|어때[^ ]*|알려줘[^ ]*|알려주세요)?$"), mark("[?.!,~]+$"), by("^(?:로|으로|로는|으로는|면|이면|라면|에|에서)$"),
        skip("^(?:지금|오늘|현재|요즘|요새|이번주|실시간|최신|좀|한번|대략|대충|그냥|다시|또|빨리|혹시|정도|기준|확인|체크|해|해줘|줘|같이|다|정확히|정확하게|많이|더|나|내게|나한테|우리|한국|미국|일본|중국|유럽)(?:은|는|의|으로|이|자)?$|^(?:올랐|내렸|떨어졌|변했)[^ ]*$|^(?:[^ ]{0,18})(?:달러|엔|엔화|유로|위안|위안화|원|원화|바트|파운드|프랑|페소)(?:로|으로|랑|이랑|하고|은|는|이|가|을|를|도|만)?$"),
        asks("^(?:얼마[^ ]*|얼만[^ ]*|몇|몇이[^ ]*|몇원[^ ]*|어때[^ ]*|어떤지|어떤가[^ ]*|어떠[^ ]*|어떻게|어떻게(?:되|돼|된)[^ ]*|어케|궁금[^ ]*|높아[^ ]*|낮아[^ ]*|높은지|낮은지|비싼지|싼지|높은|낮은|비싼|싼|알고|알아|알아요|비싸[^ ]*|(?:알려|말해|봐|찾아|찾아봐|보여|확인해|체크해|계산해|가르쳐)(?:줘|줘요|줘라|주라|주세요|줄래|줄래요|줄수|주실래요|주십시오|볼래|봐|봐줘|다오)?)$"),
        bad("^(?:시|시간|시에|분|개|명|번|퍼센트|프로|주는|준|줬|주던|정해|계산|보는)[^ ]*$"), fine("^(?:되|돼|된|줘|주라|주세요|줄|주실|주십|봐|볼|원|이|달라|편|싶|달러|엔|유로|위안|바트|파운드|프랑)[^ ]*$");
    bool any = false;
    for (size_t i = 0; i < w.size(); ++i) {
        std::smatch m; const std::string word = w[i].substr(0, 90); if (!std::regex_search(word, m, key)) continue;
        any = true; const std::string rest = std::regex_replace(m.suffix().str(), mark, ""); if (std::regex_match(rest, by)) {  // "오늘 환율로 몇 달러야", "얼마 나와 요즘 가격으로"
            for (size_t k = 0; k < w.size(); ++k) if (std::regex_search(w[k].substr(0, 60), std::regex("^(?:얼마|얼만|몇|계산해)")) && !(k + 1 < w.size() && std::regex_match(w[k + 1].substr(0, 60), bad))) return true;
            continue;
        }
        if (!std::regex_match(rest, tail)) continue;
        if (std::regex_search(word, mark) || rest.find("얼") != std::string::npos || rest.find("어때") != std::string::npos || rest.find("알려") != std::string::npos) return true;
        for (size_t k = i + 1;; ++k) {
            if (k >= w.size()) return true;  // "환율 좀"
            const std::string x = std::regex_replace(w[k].substr(0, 90), mark, ""), next = k + 1 < w.size() ? w[k + 1].substr(0, 60) : std::string();
            if (std::regex_match(x, asks)) { if (next.empty() || x != std::regex_replace(w[k], mark, "") || std::regex_search(w[k], mark) || (x == "어떻게" || x == "몇" || x == "높은" || x == "낮은" || x == "비싼" || x == "싼" || x == "알고" || x == "알아" || x == "알려" || x == "말해" || x == "봐" || x == "찾아" || x == "보여" || x == "확인해" || x == "가르쳐" ? std::regex_match(next, fine) : !std::regex_match(next, bad))) return true; break; }
            if (!std::regex_match(x, skip) && !std::regex_search(x, key)) break;
            if (std::regex_search(w[k], mark)) return true;
        }
    }
    return !any;
}
// 지금 값을 묻는 말이면 웹에서 찾을 말("미국 달러 원 환율")을, 아니면 빈 글을 돌려준다. 찾을 말은 아래 표의 이름만으로 짓는다. 사용자가 적은 금액과 사정은 나가지 않는다
// 값을 말해 준 셈("1달러에 1400원이면"), 바뀌지 않는 셈, 지난 이야기, 앱이나 화면을 시킨 말은 아니다. 모르는 꼴은 전처럼 모델이 정한다
// shortcut: 아는 돈만 본다. 주식처럼 이름이 끝없는 것은 모델이 찾을지 정한다. 자주 틀리면 표에 더한다
inline std::string asks(const std::string& input) {
    if (input.empty() || input.size() > 400) return {};
    const std::string text = pc::lowerAscii(pc::spaced(input)), s = pc::lowerAscii(pc::squash(input));
    const auto has = [&](const std::regex& r) { return std::regex_search(s, r); };
    static const std::string digits("(?:[0-9][0-9,.]*|일|이|삼|사|오|육|칠|팔|구|십|백|천|만|억)+");
    static const std::regex other("계산기|열어|띄워|띄우|화면|사이트|브라우저|켜|파일|문서|메모|저장|적어|써줘|알림|알람|모닝콜|리마인드|까먹지|잊지않|잊어버리지|검색|번역|영어로|일본어로|중국어로|뭐라고|뭐라|분뒤|시간뒤|분있다가"),
        then("작년|재작년|어제|그저께|지난|예전|옛날|그때|당시|내년|(?:다음달|다음주)[^.?!]*까$|전망|오를|내릴|떨어질|[0-9]년|왜|무슨뜻|뜻이|뭐야|뭔데|뭐지|관계|영향|의미|이유|원리"),
        given("\x01(?:[^.!?]{0,24})" + digits + "(?:원|krw)(?:이라|이래|이면|이었|였|적용|일때|인데|에|잡|치|쳐|기준|부르|부른|받|씩|으로치|으로잡|으로계산|으로하|으로해|되|친|래)|\x01당(?:[^.!?]{0,8})[0-9]|\x01(?:을|를|이|가|은|는)?" + digits + "에(?:준|판|파|사|산|바꿔)"), cross("\x01(?:=|은|는|에|이|가)+" + digits + "\x01(?:라|이라|이면|면|로치|로잡|일때|인데)"),
        ask("얼마|얼만|몇|환산|바꾸면|바꿔|환전하면|어때|어떻게|어케|어느정도|알려|궁금|가르쳐|계산"), number("(?:[0-9]|(?:십|백|천|만|억)(?:일|이|삼|사|오|육|칠|팔|구)?)$"), one("(?:한|두|일)$"), road("(?:경|자|이|사|여|공|소|주)$"), ends("^(?:$|[?.,!~=]|은|는|이|을|를|으로|로|면|에|얼마|얼만|몇원|몇달러|원|환율|시세|짜리|정도|어치|하고|우리|한국|한화|대략|대충|지금|오늘|현재|환전|바꾸|좀)"), after("^(?:[0-9]|백|천|(?:일|이|삼|사|오|육|칠|팔|구)(?:십|백|천|만))"), rate("환율|시세|기준율|레이트"), buy("살수|받을수|사려면|바꾸면|환전"), bare("(?:환율|시세|가치|값)(?:좀|요|은|는)?$|(?:원|원화|한화|한국돈|우리돈|우리나라돈|krw)(?:으로|로)(?:는|좀|요|해줘|해주세요|해줄래|부탁해|부탁해요)*[.~!]*$|krw$|(?:to|→|=)(?:원|krw|한화|원화)"), within("[0-9](?:배럴|개(?!월)|장|병|잔|권|박|켤레|벌)|(?:두|세|네|다섯|여섯|열)(?:배럴|개(?!월)|장|병|잔|권|박|켤레|벌)|나누|나눠|팁|할인|세일|퍼센트|프로|%|더하|빼|합치|합하|합해|곱하|배로|거스름|남아|남지|남은|남을|명이|명이서|씩"), now("오늘|지금|현재|요즘|요새|시세|환율"),
        moved("올랐|내렸|떨어졌|변동|추이|그래프"), won("원화|한국돈|우리돈|우리나라돈|한화|krw|몇원|원으로|(?:[0-9]|백|천|만|억)원"), buck("([0-9]|백|천|만|십)불");
    const std::vector<std::string> said = pc::wordsOf(text);
    if (has(other) || has(then) || pc::pastTalk(input) || elsewhere(said)) return {};
    const bool value = valueAsked(said);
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
    std::vector<std::string> names; int sums = 0; bool amount = false, wanted = false, known = false; std::string left = s;  // amount: 수가 붙은 돈, wanted: "몇 달러", "유로로", known: 자주 쓰는 돈의 이름
    for (const auto& m : money) for (size_t from = 0;;) {
        const std::string rest = left.substr(from); std::smatch k; if (!std::regex_search(rest, k, m.first)) break;
        const size_t at = from + static_cast<size_t>(k.position()), n = static_cast<size_t>(k.length()); const std::string word = k.str(), before = left.substr(0, at), tail = left.substr(at + n);
        // 다른 낱말 속의 글자("이동", "주말엔", "자유로", "프랑크푸르트", "audio")를 돈으로 읽지 않는다
        const bool bare1 = word == "엔" || word == "동", code = static_cast<unsigned char>(word[0]) < 0x80, common = word.find("달러") != std::string::npos || word == "유로" || word == "엔화" || word == "위안" || word == "파운드" || word == "바트";
        const bool many = pc::endsWith(before, "몇"), sum = std::regex_search(before, number) || (common && std::regex_search(before, one));
        const bool counted = !many && ((sum && (!bare1 || std::regex_search(tail, ends))) || (!bare1 && word != "cad" && word != "php" && std::regex_search(tail, after)));
        if ((bare1 && !counted && !many && !std::regex_search(tail, std::regex("^(?:은|이)?(?:환율|시세)"))) || (code && !counted && !has(rate)) || (word == "유로" && std::regex_search(before, road)) || (word == "파운드" && tail.rfind("리", 0) == 0)) { from = at + n; continue; }
        left.replace(at, n, "\x01"); from = at + 1;
        if (counted && std::find(names.begin(), names.end(), m.second) == names.end()) ++sums;  // 수가 붙은 돈이 몇 가지인가
        amount = amount || counted; known = known || common; wanted = wanted || many || tail.rfind("로", 0) == 0 || tail.rfind("으로", 0) == 0;
        if (std::find(names.begin(), names.end(), m.second) == names.end()) names.push_back(m.second);
    }
    if (std::regex_search(left, buck)) { amount = true; if (std::none_of(names.begin(), names.end(), [](const std::string& n) { return pc::endsWith(n, "달러"); })) names.push_back("미국 달러"); left = std::regex_replace(left, buck, "$1\x01"); }  // "30불"
    if (!amount && has(moved)) return {};  // 얼마나 바뀌었는지는 지금 값만으로 답할 수 없다
    if (names.empty() && s.find("환율") != std::string::npos) return value && std::regex_search(s, std::regex("얼마|얼만|오늘|지금|현재|알려|어때|궁금")) ? "미국 달러 일본 엔 유로 원 환율" : "";
    if (names.empty() || std::regex_search(s, std::regex(kCoins))) return asked && value ? goods(text, s) : std::string();
    static const std::regex weight("킬로|kg|그램|온스|톤|무게|체중|근|볼링|덤벨|아령");
    if ((names.size() == 1 && names[0] == "영국 파운드" && has(weight)) || names.size() > 3 || std::regex_search(left, given) || (names.size() > 1 && std::regex_search(left, cross)) || std::regex_search(s, std::regex("환율[^0-9]{0,18}[0-9][0-9,.]*원|레이트[^0-9]{0,6}[0-9]"))) return {};
    // 물은 것이 그 돈의 값인가(#175 바퀴 3): 환율이나 시세, 다른 돈으로 바꾼 금액, 돈 바로 뒤의 "얼마". 한도, 방법, 추천처럼 다른 것을 물었으면 모델이 정한다
    static const std::regex turned("환산|(?:원|원화|한화|한국돈|우리돈|우리나라돈|krw)(?:으로|로|으론|론)(?!결제|받|내|낼|송금|보내|계좌|환불)|(?:=|→|to)[ ?]*(?:몇)?(?:원|krw|\x01)|=\\?|krw$|몇\x01|몇원|몇(?:밧|불)|\x01(?:[0-9][0-9,.]*)?(?:을|를)?(?:엔|동)(?:으로|로)|\x01(?:[0-9][0-9,.]*)?(?:을|를)?\x01(?:으로|로)|\x01(?:으로|로)(?:는|환전|바꾸|바꿔|얼마|몇|하면|치면|[?.!~]*$)"), much("얼마|얼만|몇원|값|가격|가치|어느정도|몇만원|몇천원"),
        beside("\x01(?:짜리|어치|정도|쯤|이면|면|은|는|이|가|을|를|하고|에|이라는데|라는데|인데|이라던데|라던데|이나|라면|이라면|지금|오늘|현재|요즘|요새|대략|대충|대강|우리|한국|한화|환전하면|환전|바꾸면|사려면|받으면|그게|그거|이게|이거|그럼|,|[?.!])*(?:얼마|얼만|몇|어느정도)"),
        method("방법|어떻게|어디|언제|누구|누가|추천|한도|신고|가능|괜찮|해도|충분|넉넉|모자|부족|디자인|그려|인물|생겼|위조"), unit("몇(?:센트|펜스|페니|전|그램|g|킬로|리터|온스|냥|상팀|푼)");
    if (std::regex_search(s, std::regex("(?:엔|달러|유로|위안|바트|파운드|리터|그램|돈|개)당[^.!?0-9]{0,8}[0-9]"))) return {};  // "엔당 9원으로"
    bool aside = false;  // "수수료가 얼마", "팁은 얼마": 돈이 아니라 다른 것의 금액을 물었다
    { const std::vector<std::string> w = pc::wordsOf(text); static const std::regex fee("수수료|관세|세금|부가세|팁|배송비|운송비|한도|이자|벌금|보험료|보증금|할인|거스름|무게|용량|나이|시간|기간"), mine("^(?:가격|값|금액|돈|총액|합계|원화|한화|그게|이게|그거|이거|그건|이건|그럼|환율|시세|[^ ]*(?:달러|유로|엔|위안|파운드|바트|프랑|동|페소|[0-9]불))");
      for (size_t i = 1; i < w.size(); ++i) if (std::regex_search(w[i].substr(0, 60), std::regex("^(?:얼마|얼만|몇)"))) for (size_t k = i; k-- > 0 && i - k <= 4;) { if (std::regex_search(w[k].substr(0, 60), mine) || std::regex_search(w[k].substr(0, 60), std::regex("[0-9]|불(?:은|이)$|원(?:은|이)$")) || std::any_of(money.begin(), money.end(), [&](const auto& m) { return std::regex_search(w[k], m.first); })) break; if (std::regex_search(w[k].substr(0, 60), fee)) { aside = true; break; } if (k + 1 == i && w[k].size() >= 6 && pc::endsOne(w[k], {"은", "는", "이", "가"}) && !std::regex_search(w[k].substr(0, 60), std::regex("^(?:지금|오늘|현재|요즘)"))) { aside = true; break; } } }
    if (!value && !(amount && (std::regex_search(left, turned) || std::regex_search(left, beside)))) return {};
    const bool krw = has(won), worth = has(rate) || std::regex_search(left, turned) || std::regex_search(left, beside) || ((krw || amount || (known && has(now))) && has(much));
    if (!worth || aside || has(unit) || (has(method) && !has(much) && !has(rate)) || assumes(left) || (sums > 1 && std::regex_search(left, std::regex("\x01(?:은|는|이|가|에|=|당)+" + digits + "\x01"))) || (wonAmount(s) && amount && !std::regex_search(s, std::regex("아니")) && !std::regex_search(s, std::regex("비싸|비싼|싸|싼|저렴|중에|이득")))) return {};
    if (!krw && names.size() == 1 && !has(rate) && (has(within) || left.find("몇\x01") != std::string::npos)) return {};  // "80달러를 넷이 나누면 얼마"는 바뀌지 않는 셈이다
    if (!asked || !(amount || has(rate) || ((wanted || has(buy)) && krw) || (known && has(now) && std::regex_search(s, std::regex("얼마|얼만"))))) return {};
    std::string q; for (const std::string& n : names) q += n + " ";
    return q + (names.size() > 1 && !krw ? "환율" : "원 환율");
}

}  // namespace rates
