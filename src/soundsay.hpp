#pragma once
// 소리와 재생을 돌려 말한 꼴을 앱이 이미 아는 말로 바꾼다(#175 바퀴 1). 순수 함수만 둔다
// 아는 꼴일 때만 바꾼다. 모르는 꼴은 그대로 두어 전의 판정이 묻게 한다. 막을 말의 목록은 두지 않는다
#include <regex>
#include <string>

namespace soundsay {
inline constexpr size_t kMax = 2000;  // 긴 글에서 정규식이 멈추지 않게 한다. 넘으면 바꾸지 않는다
inline constexpr const char* kBack = "back";  // 볼륨 정하기의 값: 앱이 마지막으로 바꾸기 전으로
inline constexpr const char* kHalf = "half";  // 볼륨 정하기의 값: 지금의 절반
// 시키는 말의 끝. "해 놨어, 해 달래, 해 줘서"는 여기에 없다
inline const std::string kEnd = "(?: ?(?:$|[.!?~,])| ?(?:줘|줘요|주세요|주라|주실래요|주시겠어요|줄래|줄래요|줄 수 있어|놔|놔 ?줘|둬|둬 ?줘|봐|다오|부탁해|부탁해요|부탁드려요)(?= ?(?:$|[.!?~,]| )))";

// "소리 안 나게 해 줘" → "음소거 해 줘", "일시 정지" → "일시정지", "틀어 둔 거 잠깐 세워 줘" → "틀어 둔 거 잠깐 멈춰 줘"
inline std::string plain(const std::string& raw) {
    if (raw.size() > kMax) return raw;
    static const std::regex quiet("(?:소리|볼륨|음량)(?:가|이|는|은|도|만)? ?(?:(?:하나도|아예|전혀) )?(?:안 ?(?:나|나오|들리)|(?:나|나오|들리)지 ?(?:않|못하))(?:게|도록)(?= ?(?:좀 ?)?(?:(?:해|만들어)" + kEnd + "|부탁|$|[.!?~]))"),
        mute("뮤트(?= ?(?:좀 ?)?(?:해|시켜|풀|켜|$|[.!?~]))"), hush("(아무것도|만) ?(?:(?:하나도|아예|전혀) )?(?:안 ?들리|들리지 ?않)(?:게|도록)(?= ?(?:좀 ?)?(?:(?:해|만들어)" + kEnd + "|부탁|$|[.!?~]))"),  // "크롬만 안 들리게 해 줘". "옆방에 안 들리게"는 줄이라는 말일 수도 있어 그대로 둔다
        rest("일시 (?:정지|중지|멈춤)"),
        stand("((?:노래|음악|영상|동영상|곡|방송|(?:(?:틀어|켜) ?(?:둔|논|놓은|놨던|뒀던)|듣던|보던|나오는|재생 ?중인) ?(?:거|것|건|노래|음악|영상|동영상|곡|방송))(?:을|를|은|는|도|만)?(?: (?:좀|잠깐|잠깐만|잠시|잠시만|일단|지금|빨리|얼른|당장|다))*) ?세워(?=" + kEnd + ")");
    static const std::string soon = "(?:(?:좀|조금|조금만|살짝|약간|더|빨리|얼른|바로|지금|다시) )*";
    // "시끄러워 좀 줄여 줘" → "시끄러워 소리 좀 줄여 줘". 무엇을 줄일지 다른 말이 끼면 그대로 둔다
    static const std::regex loud("시끄(?:럽다|러워|러워요|러|럽네|러우니까|러운데|러워서|럽잖아|럽거든)[ ,.!~]+(?=" + soon + "(?:줄여|낮춰|내려)" + kEnd + ")"),
        // "다음 거 틀어 줘", "다음으로 넘어가 줘" → "다음 곡 …", "이 노래 말고 다음 걸로" → "… 다음 곡 틀어 줘"
        next("(다음|이전|앞에|앞) ?(?:(?:거|것|걸|꺼)(?:으로|로|을|를)?|으로) ?(?=" + soon + "(?:틀어|재생해|넘겨|넘어가|들려)" + kEnd + ")"),
        skip("((?:이|저|지금|나오는) ?(?:거|곡|노래|음악)(?:은|을|를)? ?(?:그만 ?듣고|넘기고|건너뛰고|말고)) (다음|이전) ?(?:거|것|걸|꺼|곡|노래)(?:으로|로)?(?= ?(?:$|[.!~]))");
    std::string t = std::regex_replace(std::regex_replace(std::regex_replace(std::regex_replace(std::regex_replace(raw, mute, "음소거"), quiet, "음소거"), hush, "$1 음소거"), rest, "일시정지"), stand, "$1 멈춰");
    t = std::regex_replace(std::regex_replace(std::regex_replace(t, loud, "시끄러워 소리 "), next, "$1 곡 "), skip, "$1 $2 곡 틀어 줘");
    for (const std::string front : {"앞에 곡", "앞 곡"}) if (const size_t at = t.find(front); at != std::string::npos && raw.find(front) == std::string::npos) t.replace(at, front.size(), "이전 곡");
    return t;
}
inline const std::string kPart = "(?:절반|반(?=으로|만|쯤| ?정도))(?: ?(?:으로|로|만|쯤|정도))*", kNow = "(?:지금|현재)(?:의|보다|에서|크기의|볼륨의| 볼륨의| 소리의| 크기의)? ?" + kPart, kWas = "(?:원래대로|원래 ?크기로|아까처럼|아까대로|아까 ?크기로|전처럼|바꾸기 ?전으로)";
// 값을 고쳐 말한 꼴: "60으로 하지 말고 20으로 해 줘" → "60 말고 20으로 해 줘". 뒤에 다른 값이 있을 때만이다
inline std::string corrected(const std::string& raw) {
    if (raw.size() > kMax) return raw;
    static const std::regex no("([0-9](?:%| ?퍼센트| ?프로)?)(?:으로|로)? ?(?:하|맞추|줄이|낮추|내리|올리|키우|높이)지 ?(?:말고|말구)(?= [^,.!?]{0,30}[0-9])");
    return std::regex_replace(raw, no, "$1 말고");
}
// 지금의 절반으로 줄이라는 말인가: "현재의 반 정도로", "반만 줄여 줘". "반으로 맞춰 줘"는 전처럼 50이다. 숫자가 함께 있으면 어느 쪽인지 몰라 아니라고 본다
inline bool half(const std::string& s) {
    if (s.size() > kMax || s.find_first_of("0123456789") != std::string::npos) return false;
    static const std::regex now(kNow), down(kPart + " ?(?:좀 ?|더 ?)?(?:줄여|줄이|낮춰|낮추|내려|내리)");
    return std::regex_search(s, now) || std::regex_search(s, down);
}
// 바꾸기 전으로 돌리라는 말인가. 말 전체가 "(앱) 소리 (다시) 원래대로 (해 줘)"일 때만 그렇다
inline bool back(const std::string& s) {
    if (s.size() > 300) return false;
    static const std::regex all("^[. ]*(?:[^,.!?]{1,60}? ?)?(?:소리|볼륨|음량)(?:를|을|는|은|도|만)? ?(?:좀 ?|다시 ?)*" + kWas + "(?: ?(?:다시 ?|좀 ?)?(?:해|돌려|되돌려|맞춰|바꿔|돌려놔|되돌려놔)" + kEnd + "| ?부탁(?:해|해요|드려요)?)? ?[.!~]*$");
    return std::regex_match(s, all);
}
// 절반과 원래대로의 말을 "음소거해"로 바꾼 글. 시킨 말인지를 음소거와 같은 곳에서 보게 한다: "반으로 줄이래" → "음소거하래"
inline std::string probe(const std::string& s) {
    if (s.size() > kMax) return {};
    static const std::string head = "(?:" + kNow + "|" + kPart + "|" + kWas + ")(?: ?(?:좀|더|다시))* ?";
    static const std::regex stem(head + "(?:줄이|낮추|내리|돌리|되돌리|맞추|바꾸|하)(?=[^ ])"), done(head + "(?:줄여|낮춰|내려|되돌려 ?놔|돌려 ?놔|되돌려|돌려|맞춰|바꿔|해)?");
    return std::regex_replace(std::regex_replace(s, stem, "음소거하"), done, "음소거해");
}
// 조금만 바꾸라는 말인가. 숫자가 있으면 그 수가 먼저다
inline bool little(const std::string& s) {
    static const std::regex some("(?:조금|살짝|약간|쪼금|쪼끔|한 ?칸|한 ?단계)");
    return s.size() <= kMax && s.find_first_of("0123456789") == std::string::npos && std::regex_search(s, some);
}
inline std::string shown(const std::string& value) { return value == kHalf ? " · 지금의 절반" : value == kBack ? " · 바꾸기 전으로" : ""; }  // 승인 칸에 붙일 말
inline constexpr const char* kNoBack = "내가 바꾼 적이 없어서 바꾸기 전 크기를 몰라. 몇으로 할지 숫자로 말해 줘.";
inline constexpr const char* kMoved = "그사이 소리가 바뀌어서 그대로 뒀어. 몇으로 할지 숫자로 말해 줘.";
inline bool meant(const std::string& value, const std::string& input) { return (value == kHalf && half(input)) || (value == kBack && back(input)); }  // 이번 말에서 정해진 값인가
}  // namespace soundsay
