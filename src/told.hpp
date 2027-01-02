#pragma once
// 지금 해 달라는 부탁이 아니라 말하고 묻는 글인가(Issue #175 바퀴 2): "나는 늘 …", "누구는 …", "어떻게 …", "… 영어로 바꿔 줘".
// "열어, 잠가"는 시키는 꼴과 말하는 꼴이 같다. 대화 모델이 부탁인지 보지 않는 길(chain.hpp, later.hpp)이 여기서 임자말, 때와 버릇, 묻는 말을 함께 본다.
// 애매하면 말하는 글로 본다: 그러면 전에 가던 길로 갈 뿐이다. 정규식은 UTF-8 바이트로 돈다: 한글은 대괄호에 넣지 않고 늘 (?:) 로 묶는다.
// shortcut: 조사 없이 붙은 모르는 이름은 계획의 대상을 본 뒤에만 안다(stranger). 자주 틀리면 아는 말을 더한다
#include <algorithm>
#include <functional>
#include <regex>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

namespace telling {

using Words = std::vector<std::string>;
inline Words split(const std::string& s) { Words v; std::istringstream in(s); for (std::string w; in >> w;) { while (!w.empty() && std::string(",.!~").find(w.back()) != std::string::npos) w.pop_back(); if (!w.empty()) v.push_back(w); } return v; }
inline bool ends(const std::string& s, const std::string& e) { return s.size() >= e.size() && s.compare(s.size() - e.size(), e.size(), e) == 0; }
inline bool found(const std::string& s, const std::regex& r) { return std::regex_search(s, r); }

// 시키는 뜻으로만 읽히는 말끝인가. "열어", "잠가요"는 하는 일을 말한 것일 수도 있다
inline bool firm(const std::string& s) {
    static const std::regex r("(?:줘|줘요|줘라|주라|다오|주세요|주십시오|주시겠[^ ]*|주실[^ ]*|주실 수 있[^ ]*|줄래(?:요)?|줄 수 있[^ ]*|주겠[^ ]*|(?:주면|주시면|줬으면|주셨으면) [^ ]+|부탁[^ ]*|(?:어|아|여|해|꺼|켜|워|겨|춰|려|가|둬|놔|버려)라)$");
    return found(s, r);
}
inline const std::string kPerson = "(?:[^ ]*(?:형|누나|언니|오빠|엄마|아빠|어머니|아버지|할머니|할아버지|이모|고모|삼촌|조카|친구|동생|선생님|팀장|사장|부장|과장|대리|선배|후배|아들|딸|남편|아내|와이프|아저씨|아줌마|손님|직원|동료|님|씨|걔|쟤|얘|사람|남들|애들|사람들|들)|나|저|너|우리|저희|남|애|누구|본인|자기)";
// 버릇이나 늘 있는 때를 말했는가. "늘 듣던 노래", "원래 크기로"는 무엇을 말한 것이다
inline bool habit(const std::string& s) {
    static const std::regex always("(?:^| )(?:늘|항상|언제나|맨날|매번|매일|매주|매달|날마다|번번이|으레|종종|때때로|이따금|대개|대체로|주로|자주|가끔(?:은|씩)?|습관[^ ]*|버릇[^ ]*|규칙[^ ]*|원칙[^ ]*|보통(?:은|때는)|평소(?:에|에는|엔|에도)|요즘(?:은|엔|에는|들어)|요새(?:는|엔|에는))(?= |$)(?! 위| [^ ]*(?:는|던) )"),
        loose("(?:^| )(?:보통|평소|요즘|요새|원래)(?= |$)(?! [^ ]*(?:는|던) | (?:크기|속도|대로|볼륨|이름|자리로|폴더|위치|창|노래|음악))"),
        when("(?:^| )[^ ]*(?:아침|점심|저녁|밤|새벽|낮|오전|오후|주말|평일|요일|때|날|출근길|퇴근길|회사|집|학교)(?:에는|엔|이면|에서는|에선)(?= |$)");
    return found(s, always) || found(s, when) || (!firm(s) && found(s, loose));
}
// "~은, ~는"으로 끝난 말 가운데 꾸미는 말("나오는", "남은")과 때("오늘은")가 아닌 것
inline bool topic(const std::string& w) {
    static const std::regex mark("^(?:.+(?:은|는|께서|에선)|난|넌|우린|저흰|누군|걘|쟨|얜)$"),
        not_("^(?:(?:들어|나|지나|올라|내려|돌아|따라)?(?:가|오)는|(?:지나|돌아)다니는|자는|(?:엿|쳐다|들여다|훔쳐|지켜)?보는|하는|쓰는|듣는|먹는|아는|모르는|찾는|(?:일|공부|사용|작업|재생|말|통화|회의|시작|좋아|필요로 )하는|틀어놓는|(?:켜|꺼|떨어|멈춰)지는|뜨는|열리는|들리는|걸리는|.*(?:있|없|되|싶)는"
             "|.*(?:놓|받|같|많|싶|않|찍|괜찮)은|(?:적|작|남|밝|높|낮|넣|좋|얇|깊|넓|좁|짧|젊|검|붉|굵|읽|찾|모|묶|담|닫|싫|얻|잃)은|(?:오늘|지금|이제|이번|이번에|당분간|여기|일|회의|작업|수업)(?:은|는))$");
    return std::regex_match(w, mark) && !std::regex_match(w, not_);
}
// "~이, ~가"로 끝난 말. 사람과 모르는 이름도 든다
inline bool actor(const std::string& w) {
    static const std::regex not_("^(?:많이|같이|높이|깊이|굳이|가까이|깨끗이|틈틈이|일일이|이|가|아이|고양이|휴가|종이|놀이|작가|와이파이|길이|차이)$");
    return w.size() > 3 && (ends(w, "이") || ends(w, "가")) && !std::regex_match(w, not_);
}

// 지금 할 일 앞에 붙은 까닭(later.hpp)이 사실은 하는 일을 말하거나 묻는 말인가. order: 말 전체의 시키는 말끝이 분명한가(firm)
inline bool front(const Words& w, const std::string& s, bool order) {
    static const std::regex ask("(?:^| )(?:왜|어떻게|어째서|어찌|어쩌다)(?= |$)|(?:이렇게|저렇게|그렇게|요렇게)$"), maybe("(?:^| )(?:뭐[^ ]*|뭘|뭣[^ ]*|무엇[^ ]*|무슨|어떤|어느|어디[^ ]*|언제|누구[^ ]*|누굴|몇|얼마[^ ]*)(?= |$)"),
        unsure("지(?:도)? ?모르"), own("(?:려고|졸려|피곤해)$"), cause("(?:게|게요|니까|니깐|거든|거든요|테니|텐데|라서)$"), purpose("게(?:요)?$"), who("^" + kPerson + "(?:도)?$|^아무(?:도|나)$"),
        nearby("^(?:지금|이제|제발|빨리|혹시|혹시나|좀|딴|다른|옆|앞|뒤|옆자리|우리|내|제|회사|같은|주변|그|저|또|절대|아예|자꾸|잠깐|잠시|방금|곧|금방)$");
    if (found(s, ask) || habit(s + (order ? " 줘" : ""))) return true;
    if (!order && !found(s, unsure) && (found(s, maybe) || (std::find(w.begin(), w.end(), "누가") != w.end() && !found(s, cause)))) return true;
    size_t people = 0; bool name = false;
    for (size_t i = 0; i < w.size(); ++i) {
        const bool me = w[i] == "나는" || w[i] == "저는" || w[i] == "난";
        if (topic(w[i]) && !(me && order && !found(s, purpose))) return true;  // "나는 이제 나갈 거니까 화면 잠가 줘"는 부탁이다
        if (actor(w[i])) { if (found(s, own) || (name && !order && found(s, purpose))) return true; ++people; }
        else if (people && std::regex_match(w[i], who)) ++people;
        else if (!people) name = name || !std::regex_match(w[i], nearby);
    }
    return people > 1 && (!order || found(s, purpose));  // "형이 남이 못 보게"
}

// 여러 가지를 이어 말한 글(chain.hpp)이 부탁이 아닌가. 그 글을 옮기거나 고쳐 달라는 말도 든다
inline bool several(const std::string& s) {
    static const std::regex text("(?:^| )(?:번역|통역|영작|문장|맞춤법|띄어쓰기|오타|존댓말|반말|높임말|경어|사투리|말투|문체|문어체|구어체)(?!기| ?앱| ?창| ?폴더|[^ ]*\\.)|(?:영어|영문|일본어|일어|중국어|한국어|한글|한자|독일어|프랑스어|불어|스페인어|러시아어)로(?= |$)|(?:^| )(?:공손|정중|자연스럽|친절|예의 ?바르|매끄럽|격식 ?있)게(?= |$)"), named("이름|제목|파일명"),
        // "… 눈금 열어 바꿔 줘": 이음말 없이 끝난 시키는 말 뒤에 또 시키는 말이 오면 앞의 글을 다루라는 말이다
        ended("(?:^| )[^ ]*(?:열어|켜|띄워|실행해|닫아|꺼|내려|올려|줄여|키워|높여|낮춰|옮겨|복사해|만들어|압축해|멈춰|틀어|재생해|저장해|지워|최소화해|최대화해|음소거해) (?!좀 |주|줘|줄|놓|놔|두|둬|둔|보고|봐|버|그리고|그다음|그 다음|다음)"),
        ask("(?:^| )(?:왜|어떻게|어째서|누가|누군가|누구나|아무나|다들|모두들)(?= |$)"), me("(?:^| )(?:내가|제가|네가|니가)(?= )(?! [^ ]*(?:낸|한|은|던|준|든|린|운|른|는|친|킨|본|둔|온|간) )"), person("^" + kPerson + "(?:은|는|이|가|도|께서|께서는|들은|들이|들도)$"), self("^(?:나|저|너|우리|저희|남|애|누구|본인|자기)(?:은|는|도)$"),
        verb("(?:고|서|다음|다음에|뒤|뒤에|후|후에)$|(?:어|아|여|해|꺼|켜|워|겨|춰|려|써|줘|주세요)$"), aside("^(?:좀|이제|지금|바로|빨리|얼른|그냥|다시|전부|모두|다|다시|잠깐|잠시|완전히|아예|조금|살짝|[^ ]*(?:로|에|에다|에다가|까지|만큼)|[0-9]+(?:%|퍼센트|프로)?)$"),
        thing("^(?:법|방법|것|거|곳|동안|중|데|대로|사람|길)(?:을|를|은|에|이)?$"), part("^(?:창|소리|볼륨|음량|화면|이름|재생|음소거)(?:을|를|은|만|도)?$");
    if (habit(s) || found(s, ask) || found(s, me) || (found(s, text) && !found(s, named)) || found(s, ended)) return true;
    const Words w = split(s); const bool order = firm(s);
    for (size_t i = 0; i + 1 < w.size(); ++i) {
        const bool man = std::regex_match(w[i], person), sound = i && ends(w[i], "나는") && w[i].size() == 6 && (w[i - 1] == "소리" || w[i - 1] == "냄새");
        if (sound || w[i].find('.') != std::string::npos || (!topic(w[i]) && !(man && !actor("x" + w[i]) && ends(w[i], "도")))) continue;
        if (std::regex_match(w[i], self)) return true;
        if (order && !man && ends(w[i], "는") && std::regex_match(w[i + 1], thing)) continue;  // "담그는 법"
        for (size_t k = i + 1; k < w.size() && !found(w[k], verb); ++k)  // 임자말과 풀이말 사이에 다룰 것이 따로 있다: "정우는 계산기 켜고"
            if (!std::regex_match(w[k], aside) && !(order && !man && std::regex_match(w[k], part))) return true;
    }
    return false;
}
// 계획의 대상에도 아는 말에도 없는 낱말이 첫 대상 앞에 있는가: "정우 약도.txt 별관으로 옮기고 눈금 열어". 말끝이 분명하면 "~이, ~가"로 끝난 것만 본다. targets: 계획의 대상 글 모두
inline bool stranger(const std::string& s, std::string targets, const std::string& persona) {
    static const std::regex tail("(?:을|를|은|는|이|가|도|만|이랑|랑|하고|와|과|의|에|에서|에다|에다가|으로|로|부터)$"), link("(?:고|서|다음|뒤|후)$"), work("(?:열|켜|띄우|실행하|닫|끄|내리|올리|줄이|키우|높이|낮추|맞추|바꾸|옮기|복사하|만들|압축하|풀|멈추|틀|재생하|저장하|적|쓰|버리|지우|최소화하|최대화하|음소거하|검색하|조사하|정리하|찾아보|알아보)고$|^하고$|(?:해|봐)서$|(?:다음|뒤|후)$"),
        known("^(?:야|저기|저기요|있잖아|혹시|그럼|그러면|이제|자|음|아|어|응|좀|일단|먼저|우선|지금|바로|당장|빨리|얼른|그냥|다시|제발|오케이|좋아|그래|안녕|미안한데|미안하지만|부탁인데|이|그|저|이거|그거|저거|내|제|우리|새|전체|전부|모두|모든|다|있는|들어있는|든|맨|방금|(?:볼륨|소리|음량|화면|밝기|노래|음악|영상|동영상|재생|창|앱|프로그램|파일|폴더|문서|사진|바탕화면|다운로드|내려받기|인터넷|컴퓨터|피씨|pc|알림|클립보드|나오는|켜진|열린|켜져|열려)(?:을|를|은|는|에|에서|의|도|랑|이랑|로|으로)?)$");
    const auto flat = [](std::string t) { std::string o; for (const char c : t) if (c != ' ') o += c >= 'A' && c <= 'Z' ? static_cast<char>(c + 32) : c; return o; };
    targets = flat(targets); const Words w = split(s); const bool order = firm(s); size_t odd = 0, subject = 0;
    for (const std::string& raw : w) {
        const std::string x = flat(raw), core = std::regex_replace(x, tail, "");
        if ((core.size() >= 3 && targets.find(core) != std::string::npos) || targets.find(x) != std::string::npos) return (!order && odd) || subject;
        if (std::regex_match(x, known) || (!persona.empty() && x.rfind(flat(persona), 0) == 0)) continue;
        if (found(x, link) && found(x, work)) return false;  // 첫 대상이 말에 없다(주소, 사이트)
        ++odd; subject += actor(raw);
    }
    return false;
}

// 말에 있는 부탁이 계획의 걸음보다 많은가: "아래 말을 한 줄로 줄여 줘 약도.txt 별관으로 옮기고 눈금 열어 줘". 남는 부탁이 있으면 나머지는 그 부탁이 다룰 글일 수 있다.
// 말을 부탁마다 끊고, 부탁마다 제 걸음을 하나씩 찾아 준다. 걸음의 대상이 든 부탁, 같은 종류의 일을 말한 부탁, 말에 없는 대상(주소)의 걸음이 맞는 짝이다
// shortcut: 시키는 말끝 없이 적은 부탁("한 줄 요약 …")은 글을 가리키는 말이 있을 때만 안다. 자주 놓치면 말끝을 더한다
template <class Steps>
bool surplus(const std::string& s, const Steps& steps) {
    static const std::regex give("^(?:줘|줘요|줘라|주라|주세요|주십시오|주고|주시[^ ]*|주면|줄래|줄래요|줄|봐|봐요|봐라|보고|놔|놔줘|놓고|둬|둬줘|두고|버려|버리고|나서|그리고)$"),
        asked("[^ ]+(?:줘|줘요|줘라|주세요|주십시오|줄래|줄래요)$|^부탁[^ ]*$"),
        bare("(?:^|[^ ])(?:열어|켜|띄워|닫아|꺼|내려|올려|줄여|키워|높여|낮춰|맞춰|바꿔|옮겨|만들어|풀어|멈춰|틀어|적어|써|버려|지워|넣어|붙여|읽어|외워|고쳐|다듬어|뽑아|골라|추려|합쳐)$|^(?:해|봐)$|^(?:[^ ]{3}){2,}해$"),
        link("(?:^하|[^ ]하|열|켜|띄우|닫|끄|내리|올리|줄이|키우|높이|낮추|맞추|바꾸|옮기|만들|풀|멈추|틀|적|버리|지우|넣|붙이|넘기|읽|외우|고치|다듬|뽑|고르|추리|합치|쓰|찾|알아보|찾아보)고$|(?:조사해|검색해|알아봐|찾아봐)서$"),
        after("^(?:다음|뒤|후)(?:에)?$"), pointed("(?:^| )(?:아래|밑|위|앞|다음|이|그|저|여기|방금)(?:에|의)? ?(?:쓴|적은|있는|한)? ?(?:글|말|문장|문구|문단|단락|내용|본문|설명|안내문|지시문|텍스트)(?:을|를|은|는|만|에|의|에서|이)?(?= |$)"),
        makes("^(?:file\\.(?:new|write|append)|clip\\.)");
    const auto flat = [](const std::string& t) { std::string o; for (const char c : t) if (c != ' ') o += c >= 'A' && c <= 'Z' ? static_cast<char>(c + 32) : c; return o; };
    const auto past = [](const std::string& w) {  // "옮긴", "켠": ㄴ 받침으로 끝났다
        if (w.size() < 3) return false; const auto c = [&](size_t k) { return static_cast<unsigned>(static_cast<unsigned char>(w[w.size() - k])); };
        const unsigned v = (c(3) & 0x0F) << 12 | (c(2) & 0x3F) << 6 | (c(1) & 0x3F); return v >= 0xAC00 && v <= 0xD7A3 && (v - 0xAC00) % 28 == 4;
    };
    bool written = false; for (const auto& x : steps) written = written || found(x.action, makes);
    if (!written && found(s, pointed)) return true;
    Words all; { std::istringstream in(s); for (std::string w; in >> w;) all.push_back(w); }
    std::vector<std::string> asks(1);
    for (size_t i = 0; i < all.size(); ++i) {
        const auto bareWord = [&](size_t k) { const Words one = split(all[k]); std::string w = one.empty() ? std::string() : one[0]; while (!w.empty() && std::string(",.!~:;)").find(w.back()) != std::string::npos) w.pop_back(); return w; };
        const std::string w = bareWord(i), next = i + 1 < all.size() ? bareWord(i + 1) : std::string();
        asks.back() += w + " ";
        if (w.find('.') != std::string::npos) continue;
        const bool given = std::regex_match(next, give), then = past(w) && std::regex_match(next, after);
        if (!given && !then && !found(w, asked) && !found(w, bare) && !found(w, link)) continue;
        while (i + 1 < all.size() && (std::regex_match(bareWord(i + 1), give) || (then && std::regex_match(bareWord(i + 1), after)))) asks.back() += bareWord(++i) + " ";
        asks.emplace_back();
    }
    if (asks.back().empty()) asks.pop_back();
    else if (asks.size() > 1) { asks[asks.size() - 2] += asks.back(); asks.pop_back(); }  // "… 줄 수 있어"의 끝
    if (asks.size() > steps.size()) return true;
    static const std::vector<std::pair<std::regex, std::regex>> kinds = [] {
        std::vector<std::pair<std::regex, std::regex>> v; const auto add = [&v](const char* a, const char* b) { v.emplace_back(std::regex(a), std::regex(b)); };
        add("^(?:launch|open|find)", "열|켜|켠|띄|실행|틀|들어가"); add("^(?:window\\.close|app\\.quit)", "닫|꺼|끄|끈|종료"); add("^window\\.(?!close)", "최소|최대|내려|내리|올려|크기|크게|작게|나란|전체|창"); add("^volume", "볼륨|소리|음량|음소거"); add("^brightness", "밝|어둡");
        add("^(?:media|youtube)", "곡|노래|음악|영상|재생|멈|틀"); add("^file\\.(?:move|copy)", "옮|이동|복사|넣"); add("^file\\.rename", "이름|제목"); add("^file\\.(?:mkdir|new|write|append)|^clip", "만들|적|써|쓰|저장|정리|남겨|넣|추가"); add("^file\\.(?:zip|unzip)", "압축|풀"); add("^file\\.trash", "버|휴지통|지우|지워"); return v;
    }();
    const std::string whole = flat(s);
    const auto fits = [&](const std::string& ask, const auto& x) {
        const std::string in = flat(ask); bool known = false, seen = false, listed = false;
        std::string part; for (std::istringstream words(x.words); std::getline(words, part, '>');) if (const std::string t = flat(part); t.size() >= 3) { if (in.find(t) != std::string::npos) return true; seen = seen || whole.find(t) != std::string::npos; }
        for (const auto& [does, says] : kinds) if (found(x.action, does)) { listed = true; known = known || found(ask, says); }
        return known || (!seen && !flat(x.words).empty() && x.action.rfind("volume", 0) != 0) || !listed;
    };
    std::vector<bool> used(steps.size());
    const std::function<bool(size_t)> pair = [&](size_t k) { if (k == asks.size()) return true; for (size_t i = 0; i < steps.size(); ++i) if (!used[i] && fits(asks[k], steps[i])) { used[i] = true; if (pair(k + 1)) return true; used[i] = false; } return false; };
    return !pair(0);
}

}  // namespace telling
