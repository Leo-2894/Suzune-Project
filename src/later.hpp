#pragma once
// PC 끄기·절전·화면 잠그기와 "10분 뒤에 볼륨 줄여 줘"를 모델 없이 알아듣는다(Issue #175 바퀴 2).
// 말 전체가 아는 꼴일 때만 답한다. 모르는 말이 하나라도 남으면(하지 말라는 말, 거둔 말, 옮긴 말, 다른 물건) ok 가 거짓이라 전에 가던 길로 간다.
// 정규식은 UTF-8 바이트로 돈다: 한글은 대괄호에 넣지 않고 늘 (?:) 로 묶는다.
#include <regex>
#include <sstream>
#include <string>
#include <vector>
#include "told.hpp"

namespace later {

constexpr long long kMaxMs = 12LL * 3600 * 1000;  // 기다리기 하나의 상한(waits::kMaxMs 와 같다)
struct Step { std::string action, words; };
struct Order { bool ok = false, tooLong = false; long long afterMs = 0; std::string when; std::vector<Step> steps; };  // afterMs 0: 지금. when: "10분 뒤에", "오후 11시 30분에"
inline bool power(const std::string& a) { return a == "pc.off" || a == "pc.sleep"; }

namespace detail {
inline const std::string kTail = "(?: ?(?:버려|놔|놓아|둬|봐))?(?: ?(?:줘|줘요|줘라|주라|다오|주세요|주십시오|주시겠어(?:요)?|주시겠습니까|주실래(?:요)?|주실 수 있(?:나요|어요|을까요|으세요)|줄래(?:요)?|줄 수 있(?:어|니|나|냐|을까)(?:요)?|주겠(?:니|어)|주면 (?:좋겠어|돼|고맙겠어)(?:요)?|주시면 (?:돼요|좋겠어요|좋겠습니다|감사하겠습니다)|줬으면 (?:좋겠어|해)(?:요)?|라|요))?";
inline const std::string kAdv = "(?:(?:좀|이제|지금|바로|당장|빨리|얼른|그냥|자동으로|알아서|아예|완전히|꼭|한번|한 번|다시|살짝|조금|약간|잠깐|잠시) )*";
inline const std::string kPc = "(?:(?:내|이) )?(?:컴퓨터|컴|피씨|피시|pc|노트북|데스크톱|데스크탑|윈도우|윈도)", kOf = "(?:을|를|은|는|도)? ?";
inline const std::string kPlease = "(?: ?(?:해" + kTail + "|부탁해(?:요)?|부탁합니다|부탁드려요|부탁드립니다))?";
inline const std::string kNum = "(\\d{1,3}) ?(?:퍼센트|프로|%)?", kSino = "(?:일|이|삼|사|오|육|칠|팔|구|십)+", kNative = "(?:열한|열두|열|한|두|세|네|다섯|여섯|일곱|여덟|아홉)";

struct Row { const char* action; std::regex last, mid; };  // last: 말끝까지("꺼 줘"), mid: 뒤에 다른 일이 이어지는 꼴("끄고")
inline const std::vector<Row>& rows() {
    static const std::vector<Row> all = [] {
        const std::string snd = "(?:(?:컴퓨터|피씨|pc|전체) )?(?:소리|볼륨|음량|사운드)" + kOf, song = "(?:지금 )?(?:(?:나오는|듣는|듣던|틀어 ?놓은) )?(?:노래|음악|영상|동영상|재생)" + kOf, sleep = "절전(?: ?모드)?";
        const std::string turn = "(?:줄여|낮춰|내려|올려|키워|높여|맞춰|바꿔|해|설정해|조절해|조정해)", turning = "(?:줄이|낮추|내리|올리|키우|높이|맞추|바꾸|하|설정하|조절하|조정하)고";
        const auto re = [](const std::string& s) { return std::regex("^(?:" + s + ")$"); };
        std::vector<Row> v;
        v.push_back({"pc.off", re(kPc + "(?: ?전원)?" + kOf + kAdv + "(?:꺼" + kTail + "|(?:꺼|종료되)(?:지)?(?:게|도록) (?:좀 )?(?:해|만들어|설정해|예약해|맞춰)" + kTail + "|종료(?:시켜|해)" + kTail + "|(?:전원 )?내려" + kTail + "|(?:끄기|종료)(?: ?예약)?" + kPlease + ")"), re("(?!)")});
        v.push_back({"pc.sleep", re("(?:" + kPc + kOf + ")?" + kAdv + sleep + "(?:으)?로 ?" + kAdv + "(?:(?:해|바꿔|전환해|들어가|넘겨|넘어가|돌려|만들어|보내|가)" + kTail + "|(?:들어가|넘어가|가|바뀌|되)(?:게|도록) (?:좀 )?(?:해|만들어|설정해|예약해)" + kTail + ")|" +
                                 kPc + kOf + kAdv + "(?:" + sleep + "(?: 좀)?(?: ?예약)?" + kPlease + "|(?:재워|잠재워)" + kTail + ")|" + sleep + "(?: 좀)?(?: ?예약)? ?해" + kTail), re("(?!)")});
        const std::string screen = "(?:(?:" + kPc + "(?:의)? ?)?화면|" + kPc + ")" + kOf + kAdv;
        v.push_back({"pc.lock", re(screen + "(?:(?:잠가|잠궈|잠거|잠궈)" + kTail + "|잠기게 (?:해|만들어)" + kTail + "|(?:잠금|락)(?:을| 좀)?(?: ?(?:걸어|해|처리해)" + kTail + "| 부탁해(?:요)?)?)|(?:" + screen + ")?잠금 ?화면으로 " + kAdv + "(?:가|바꿔|넘어가|전환해|돌려|해)" + kTail),
                                re(screen + "(?:잠그고|잠구고|잠금 ?(?:걸고|하고))")});
        v.push_back({"volume.set", re(snd + kAdv + kNum + "(?:(?:으로|로|까지|에)? ?" + kAdv + turn + kTail + "|(?:으로|로))|" + kNum + "(?:으로|로) " + snd + kAdv + turn + kTail), re(snd + kAdv + kNum + "(?:으로|로|까지|에)? ?" + kAdv + turning)});
        v.push_back({"volume.up", re(snd + kAdv + "(?:(?:올려|키워|높여)" + kTail + "|크게 (?:좀 )?해" + kTail + ")"), re(snd + kAdv + "(?:(?:올리|키우|높이)고|크게 하고)")});
        v.push_back({"volume.down", re(snd + kAdv + "(?:(?:내려|줄여|낮춰)" + kTail + "|작게 (?:좀 )?해" + kTail + ")"), re(snd + kAdv + "(?:(?:내리|줄이|낮추)고|작게 하고)")});
        v.push_back({"mute", re(snd + kAdv + "(?:꺼" + kTail + "|(?:꺼지|안 ?나오|안 ?나)게 해" + kTail + ")|(?:" + snd + ")?" + kAdv + "(?:음소거|무음)(?:로)?" + kPlease), re(snd + kAdv + "끄고|(?:" + snd + ")?" + kAdv + "음소거하고")});
        v.push_back({"unmute", re(snd + kAdv + "켜" + kTail + "|음소거(?:를)? ?" + kAdv + "(?:풀어|해제해|꺼)" + kTail), re(snd + kAdv + "켜고|음소거(?:를)? ?" + kAdv + "(?:풀고|해제하고|끄고)")});
        v.push_back({"media.pause", re(song + kAdv + "(?:(?:멈춰|꺼|정지해|일시 ?정지해|중지해|멈추게 해|꺼지게 해)" + kTail + ")"), re(song + kAdv + "(?:멈추고|끄고|정지하고|일시 ?정지하고|중지하고)")});
        v.push_back({"notify", re(kAdv + "(?:알려|말해)" + kTail), re("(?!)")});
        return v;
    }();
    return all;
}
inline std::vector<std::string> split(const std::string& s) { std::vector<std::string> v; std::istringstream in(s); for (std::string w; in >> w;) v.push_back(w); return v; }
inline std::string join(const std::vector<std::string>& w, size_t a, size_t b) { std::string s; for (size_t i = a; i < b; ++i) s += (i > a ? " " : "") + w[i]; return s; }
inline int number(const std::string& s) {  // "25", "이십오", "열두". 읽지 못하면 -1
    if (s.empty()) return -1;
    if (s[0] >= '0' && s[0] <= '9') return std::stoi(s);
    static const std::vector<std::string> native = {"한", "두", "세", "네", "다섯", "여섯", "일곱", "여덟", "아홉", "열", "열한", "열두"}, sino = {"일", "이", "삼", "사", "오", "육", "칠", "팔", "구"};
    for (size_t i = 0; i < native.size(); ++i) if (s == native[i]) return static_cast<int>(i) + 1;
    int sum = 0, one = 0;
    for (size_t p = 0; p + 3 <= s.size(); p += 3) {
        const std::string c = s.substr(p, 3);
        if (c == "십") { if (sum) return -1; sum = (one ? one : 1) * 10; one = 0; continue; }
        int v = 0; for (size_t i = 0; i < sino.size(); ++i) if (c == sino[i]) v = static_cast<int>(i) + 1;
        if (!v || one) return -1;
        one = v;
    }
    return sum + one;
}
// 때를 뗀 나머지의 앞말이 버려도 되는 말인가: 부르는 말, 군말, 까닭("나갔다 올 테니까"). 남의 말을 옮기거나 지난 일이거나 다른 날이면 아니다
// 묻는 말, 임자말, 버릇을 말한 것이면 시킨 말이 아니다(told.hpp). order: 시키는 말끝이 분명하다
inline bool lead(std::vector<std::string> w, const std::string& who, bool order) {
    const auto call = [&who](const std::string& x) { for (const std::string& n : split(who)) if (x.rfind(n, 0) == 0) { const std::string r = x.substr(n.size()); for (const char* k : {"", "야", "아", "이야", "씨", "님"}) if (r == k) return true; } return false; };
    static const std::regex filler("^(?:야|저기|저기요|있잖아|혹시|그럼|그러면|이제|자|음|아|어|오케이|좋아|그래|그리고|미안한데|미안하지만|부탁인데|안녕|응|좀)$");
    size_t i = 0; while (i < w.size() && (call(w[i]) || std::regex_match(w[i], filler))) ++i;
    if (i == w.size()) return true;
    const std::string s = join(w, i, w.size());
    static const std::regex why("(?:니까|니깐|거든|거든요|는데|은데|건데|인데|텐데|려고|테니|게|게요|거야|거예요|라서|졸려|피곤해)$"), not_("라고|다고|냐고|자고 했|래서|그러는데|라는데|다는데|냐는데|달라|달래|라던|했는데|하던데|었는데|았는데|말하|말했|시켰|시키|아까|어제|그때|옛날|예전|지난|내일|모레|나중|취소|말고|지 ?마|번역|이라는|영어로|만약|혹시라도");
    return s.size() <= 120 && std::regex_search(s, why) && !std::regex_search(s, not_) && !telling::front({w.begin() + static_cast<std::ptrdiff_t>(i), w.end()}, s, order);
}
inline bool clauses(const std::vector<std::string>& w, size_t from, std::vector<Step>& out) {
    if (out.size() >= 3) return false;
    for (size_t end = from + 1; end <= w.size(); ++end) {
        const std::string c = join(w, from, end);
        for (const Row& r : rows()) {
            std::smatch m;
            if (!std::regex_match(c, m, end == w.size() ? r.last : r.mid)) continue;
            std::string value;
            if (std::string(r.action) == "volume.set") { for (size_t k = 1; k < m.size(); ++k) if (m[k].matched) value = m[k].str(); if (std::stoi(value) > 100) return false; value = std::to_string(std::stoi(value)); }
            out.push_back({r.action, value});
            if (end == w.size() || clauses(w, end, out)) return true;
            out.pop_back();
        }
    }
    return false;
}
// 때를 찾아 떼어 낸다. nowSec: 오늘 0시부터의 초(시각을 말한 부탁에만 쓴다. 모르면 -1). 때가 둘이거나 0이면 false
inline bool takeTime(std::string& s, int nowSec, Order& o) {
    static const std::regex span("(^| )(?:앞으로 |지금부터 |딱 |지금으로부터 )?(?:한 (?=\\d))?(?:(\\d{1,3}|" + kNative + ") ?시간(?:(?: ?(반))|(?: ?(\\d{1,2}|" + kSino + ") ?분))?|(반) ?시간|(\\d{1,4}|" + kSino + ") ?분(?: ?(\\d{1,2}|" + kSino + ") ?초)?|(\\d{1,5}|" + kSino + ") ?초)"
                                 "(?: ?(?:정도|쯤|만))? ?(?:뒤에|뒤|후에|후|있다가|있다|이따가|이따|지나면|지나고|지나서|지나거든|흐르면)(?:는|쯤)?(?= |$)"),
        clock("(^| )(?:오늘 )?(?:(오전|오후|아침|저녁|밤|새벽|낮) ?)?(\\d{1,2}|" + kNative + ") ?시(?:(?: ?(반))|(?: ?(\\d{1,2}|" + kSino + ") ?분))?(?:쯤)?(?:에|에는|이 되면|가 되면|되면)(?= |$)");
    std::smatch m; const std::string text = s;
    if (std::regex_search(text, m, span)) {
        const auto n = [&m](size_t i) { return m[i].matched ? number(m[i].str()) : 0; };
        for (const size_t i : {2, 4, 6, 7, 8}) if (n(i) < 0) return false;
        const int minutes = n(4) + n(6) + (m[3].matched || m[5].matched ? 30 : 0), hours = n(2), seconds = n(7) + n(8);
        o.afterMs = 1000LL * (3600LL * hours + 60LL * minutes + seconds);
        if (o.afterMs <= 0) return false;
        o.when = (hours ? std::to_string(hours) + "시간 " : "") + (minutes ? std::to_string(minutes) + "분 " : "") + (seconds ? std::to_string(seconds) + "초 " : "") + "뒤에";
    } else if (nowSec >= 0 && std::regex_search(text, m, clock)) {
        int h = number(m[3].str()); const int min = m[4].matched ? 30 : m[5].matched ? number(m[5].str()) : 0; const std::string half = m[2].str();
        if (h < 0 || h > 24 || min < 0 || min > 59 || (h > 12 && !half.empty() && half != "오후" && half != "밤" && half != "저녁")) return false;
        const bool am = half == "오전" || half == "아침" || half == "새벽" || (half == "밤" && (h == 12 || h < 6)), pm = half == "오후" || half == "저녁" || (half == "밤" && h >= 6 && h < 12) || (half == "낮" && h < 6);
        if (am) h %= 12; else if (pm && h < 12) h += 12; else if (h == 24) h = 0;
        int left = h * 3600 + min * 60 - nowSec; while (left <= 0) left += 24 * 3600;
        if (half.empty() && h <= 12 && left > 12 * 3600) { left -= 12 * 3600; h = (h + 12) % 24; }  // 오전·오후를 말하지 않았으면 먼저 오는 쪽
        o.afterMs = 1000LL * left; h %= 24;
        o.when = (h < 12 ? "오전 " : "오후 ") + std::to_string(h % 12 ? h % 12 : 12) + "시 " + (min ? std::to_string(min) + "분" : "") + "에";
        if (!min) o.when.erase(o.when.size() - 4, 1);  // "11시에"
    } else return true;
    s = std::string(m.prefix()) + " " + std::string(m.suffix());
    return !std::regex_search(s, span) && !std::regex_search(s, clock);
}
}  // namespace detail

inline Order read(const std::string& raw, const std::string& who = {}, int nowSec = -1) {
    Order no;
    if (raw.empty() || raw.size() > 300 || raw.find_first_of("\n\"'`>|:") != std::string::npos) return no;
    std::string s = raw; for (const char* q : {"“", "”", "‘", "’", "「", "」"}) if (s.find(q) != std::string::npos) return no;
    for (char& c : s) if (c >= 'A' && c <= 'Z') c = static_cast<char>(c + 32);
    for (size_t i = 0; i < s.size(); ++i) { const char c = s[i]; if (c == '.' && i && i + 1 < s.size() && std::isdigit(static_cast<unsigned char>(s[i + 1]))) return no; if (c == ',' || c == '.' || c == '!' || c == '~') s[i] = ' '; }
    while (!s.empty() && s.back() == ' ') s.pop_back();
    const bool asks = !s.empty() && s.back() == '?'; if (asks) s.pop_back();
    if (s.find('?') != std::string::npos) return no;
    s = detail::join(detail::split(s), 0, detail::split(s).size());
    static const std::regex end(" (?:빨리|얼른|당장|지금|바로|고마워|고마워요|부탁해|부탁해요|땡큐)$"), polite("(?:줄래|줄래요|줄 수 있[^ ]*|주실 수 있[^ ]*|주실래|주실래요|주시겠[^ ]*|주겠[^ ]*)$");
    if (asks && !std::regex_search(s, polite)) return no;  // "컴퓨터 꺼?"는 묻는 말이다
    s = std::regex_replace(s, end, "");
    Order o; if (!detail::takeTime(s, nowSec, o)) return no;
    const std::vector<std::string> w = detail::split(s);
    if (w.empty() || w.size() > 30) return no;
    const bool order = telling::firm(s);
    for (size_t i = 0; i < w.size(); ++i) {
        std::vector<Step> steps;
        if (!detail::lead({w.begin(), w.begin() + static_cast<std::ptrdiff_t>(i)}, who, order) || !detail::clauses(w, i, steps)) continue;
        if (steps[0].action == "notify") return no;  // 알려 주기만 하는 말은 알림이다
        for (size_t k = 0; k + 1 < steps.size(); ++k) if (power(steps[k].action)) return no;
        if (!o.afterMs && (steps.size() > 1 || !(power(steps[0].action) || steps[0].action == "pc.lock"))) return no;  // 지금 할 소리와 재생은 전에 가던 길로 간다
        o.steps = steps; o.ok = true; o.tooLong = o.afterMs > kMaxMs;
        return o;
    }
    return no;
}
// 때를 말했는가. 때를 알아듣지 못한 채 지금 끄거나 잠그지 않으려고 본다
inline bool timed(const std::string& raw) {
    static const std::regex t("(?:\\d|" + detail::kNative + "|" + detail::kSino + "|몇|반) ?(?:시간|시에|시쯤|(?:분|초) ?(?:뒤|후|있|지나|만|쯤|정도|에|동안))|이따|나중|있다가|잠시 ?후|조금 ?뒤|내일|모레|매일|마다|끝나면|되면|지나면");
    return std::regex_search(raw, t);
}

}  // namespace later
