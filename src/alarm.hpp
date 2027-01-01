#pragma once
// 알림의 시각(Issue #131 §6): 모델이 낸 고정 형식 읽기, 시각 해석 규칙, 반복의 다음 회차, 보이는 글, 사용자 입력과의 대조. 글과 숫자만 다룬다.
// 시각은 PC 지역 시간의 벽시계 값이다: 1970-01-01 00:00 부터의 벽시계 초(시간대·서머타임 없음). 그래서 저장한 "오후 3시"는 시간대를 바꿔도 오후 3시다.
// shortcut: 서머타임으로 건너뛴 시각의 알림은 건너뛴 만큼 늦게 본다(10분을 넘으면 놓친 알림). 서머타임이 있는 지역을 지원할 때 고친다.
// 고정 형식(대상 글): "<때> > <알릴 말> > <일본어>". 때는 "+분" 또는 "[날짜·반복] [am|pm] 시:분"이다.
//   날짜·반복: MM/DD, YYYY-MM-DD, d+N(N일 뒤), 월~일(다가오는 요일), daily, weekday, weekly 월수금.  am·pm 이 없는 1~12시는 "오전·오후를 말하지 않음"이다.
//   wake 는 깨우는 부탁, check 는 했는지 물어 달라는 부탁(매일 할 일, Issue #139 §4-3)이라는 표시다. 모델이 아니라 앱이 사용자 글을 보고 붙인다(fixWords).
#include <algorithm>
#include <cstdio>
#include <regex>
#include <sstream>
#include <string>
#include <vector>

namespace alarms {

constexpr long long kDay = 86400;
constexpr int kMaxPlusMinutes = 366 * 1440, kMinPlusSeconds = 10;
constexpr size_t kMaxPointBytes = 2000;  // 지울 알림을 가리킨 말에서 시각을 찾아보는 길이
constexpr unsigned kDaily = 127, kWeekdays = 31;  // 반복 요일 비트: 월=1, 화=2, … 일=64

inline std::string trim(const std::string& s) {
    const size_t a = s.find_first_not_of(" \t\r\n"), b = s.find_last_not_of(" \t\r\n");
    return a == std::string::npos ? std::string() : s.substr(a, b - a + 1);
}

// ---- 달력 ----
struct Date { int y = 1970, m = 1, d = 1; };
inline long long dayOf(int y, int m, int d) {  // 1970-01-01 부터의 날 수(그레고리력)
    y -= m <= 2;
    const long long era = (y >= 0 ? y : y - 399) / 400;
    const unsigned yoe = static_cast<unsigned>(y - era * 400), doy = (153u * static_cast<unsigned>(m + (m > 2 ? -3 : 9)) + 2) / 5 + static_cast<unsigned>(d) - 1;
    return era * 146097 + static_cast<long long>(yoe * 365 + yoe / 4 - yoe / 100 + doy) - 719468;
}
inline Date dateOf(long long day) {
    day += 719468;
    const long long era = (day >= 0 ? day : day - 146096) / 146097;
    const unsigned doe = static_cast<unsigned>(day - era * 146097), yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
    const unsigned doy = doe - (365 * yoe + yoe / 4 - yoe / 100), mp = (5 * doy + 2) / 153, m = mp < 10 ? mp + 3 : mp - 9;
    return {static_cast<int>(static_cast<long long>(yoe) + era * 400) + (m <= 2), static_cast<int>(m), static_cast<int>(doy - (153 * mp + 2) / 5 + 1)};
}
inline bool validDate(int y, int m, int d) {
    if (m < 1 || m > 12 || d < 1 || d > 31) return false;
    const Date x = dateOf(dayOf(y, m, d));
    return x.m == m && x.d == d;
}
inline int weekdayOf(long long day) { return static_cast<int>(((day + 3) % 7 + 7) % 7); }  // 월=0 … 일=6
inline const char* weekdayName(int w) { static const char* const n[] = {"월", "화", "수", "목", "금", "토", "일"}; return n[w]; }

// ---- 고정 형식의 때 ----
struct When {
    bool ok = false;
    int plus = 0;                     // 지금부터 몇 초 뒤(+분·+초s)
    int year = 0, month = 0, day = 0; // 날짜(연도 0 이면 말하지 않음)
    int ahead = -1;                   // N일 뒤
    int weekday = -1;                 // 다가오는 요일(한 번)
    unsigned repeat = 0;              // 반복 요일 비트
    int hour = -1, minute = 0;
    int half = 0;                     // 0 말하지 않음, 1 오전, 2 오후
    bool wake = false;                // 깨우는 부탁
    bool check = false;               // 했는지 물어 달라는 부탁
};

inline int smallNumber(const std::string& s) { return s.empty() || s.size() > 6 || s.find_first_not_of("0123456789") != std::string::npos ? -1 : std::stoi(s); }
inline int weekdayAt(const std::string& s, size_t at) { for (int w = 0; w < 7; ++w) if (s.compare(at, 3, weekdayName(w)) == 0) return w; return -1; }
// "월", "월요일", "월수금" 같은 요일 묶음. 아니면 0
inline unsigned weekdayBits(const std::string& s) {
    unsigned bits = 0;
    for (size_t i = 0; i < s.size();) {
        if (s[i] == ',' ) { ++i; continue; }
        const int w = weekdayAt(s, i);
        if (w < 0) return 0;
        bits |= 1u << w; i += 3;
        if (s.compare(i, 6, "요일") == 0) i += 6;
    }
    return bits;
}

inline When parseWhen(const std::string& text) {
    When w; std::vector<std::string> t; std::string cur;
    for (char c : text + " ") {
        if (c == ' ' || c == '\t') { if (!cur.empty()) t.push_back(cur); cur.clear(); }
        else cur += c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c;
    }
    if (const auto c = std::remove(t.begin(), t.end(), "check"); c != t.end()) { w.check = true; t.erase(c, t.end()); }
    bool weekly = false, dated = false; unsigned days = 0;
    for (const std::string& s : t) {
        const size_t colon = s.find(':'), slash = s.find('/');
        if (s[0] == '+') {  // "+10"은 10분, "+30s"·"+30초"는 30초. plus 는 초로 둔다
            const size_t unit = s.find_first_not_of("0123456789", 1);
            const std::string tail = unit == std::string::npos ? std::string() : s.substr(unit);
            const bool sec = tail == "s" || tail == "초";
            const int n = smallNumber(s.substr(1, unit == std::string::npos ? unit : unit - 1));
            if (n < 1 || (!sec && (!tail.empty() || n > kMaxPlusMinutes)) || t.size() != 1) return {};
            w.plus = sec ? n : n * 60; w.ok = true; return w;
        }
        if (s == "am" || s == "오전") { w.half = 1; continue; }
        if (s == "pm" || s == "오후") { w.half = 2; continue; }
        if (s == "wake") { w.wake = true; continue; }
        if (s == "daily" || s == "매일") { w.repeat = kDaily; continue; }
        if (s == "weekday" || s == "weekdays" || s == "평일") { w.repeat = kWeekdays; continue; }
        if (s == "weekly" || s == "매주") { weekly = true; continue; }
        if (colon != std::string::npos) {
            if (w.hour >= 0) return {};
            w.hour = smallNumber(s.substr(0, colon)); w.minute = smallNumber(s.substr(colon + 1));
            if (w.hour < 0 || w.hour > 23 || w.minute < 0 || w.minute > 59) return {};
            continue;
        }
        if (const unsigned b = weekdayBits(s)) { days |= b; continue; }
        if (dated) return {};
        dated = true;
        if (s == "today" || s == "오늘") w.ahead = 0;
        else if (s == "tomorrow" || s == "내일") w.ahead = 1;
        else if (s == "모레") w.ahead = 2;
        else if (s.compare(0, 2, "d+") == 0) { w.ahead = smallNumber(s.substr(2)); if (w.ahead < 0 || w.ahead > 366) return {}; }
        else if (slash != std::string::npos) { w.month = smallNumber(s.substr(0, slash)); w.day = smallNumber(s.substr(slash + 1)); if (!validDate(2000, w.month, w.day)) return {}; }
        else if (s.size() == 10 && s[4] == '-' && s[7] == '-') {
            w.year = smallNumber(s.substr(0, 4)); w.month = smallNumber(s.substr(5, 2)); w.day = smallNumber(s.substr(8));
            if (w.year < 1970 || !validDate(w.year, w.month, w.day)) return {};
        } else return {};
    }
    if (weekly) { if (!days || w.repeat) return {}; w.repeat = days; }
    else if (days) {
        if (w.repeat || dated || (days & (days - 1))) return {};
        while (!(days & 1u << ++w.weekday)) {}
    }
    if (w.hour < 0 || (w.repeat && dated)) return {};
    if (w.hour == 0 || w.hour > 12) w.half = 0;  // 24시간제로 분명한 시각
    w.ok = true;
    return w;
}
inline std::string whenText(const When& w) {  // parseWhen 이 다시 읽는 꼴
    const std::string check = w.check ? " check" : "";
    if (w.plus) return "+" + (w.plus % 60 ? std::to_string(w.plus) + "s" : std::to_string(w.plus / 60)) + check;
    std::string s; char b[16];
    if (w.repeat == kDaily) s = "daily ";
    else if (w.repeat == kWeekdays) s = "weekday ";
    else if (w.repeat) { s = "weekly "; for (int i = 0; i < 7; ++i) if (w.repeat & 1u << i) s += weekdayName(i); s += " "; }
    else if (w.weekday >= 0) s = std::string(weekdayName(w.weekday)) + " ";
    else if (w.ahead >= 0) s = "d+" + std::to_string(w.ahead) + " ";
    else if (w.year) { std::snprintf(b, sizeof b, "%04d-%02d-%02d ", w.year, w.month, w.day); s = b; }
    else if (w.month) s = std::to_string(w.month) + "/" + std::to_string(w.day) + " ";
    std::snprintf(b, sizeof b, "%d:%02d", w.hour, w.minute);
    return s + (w.wake ? "wake " : "") + (w.half == 1 ? "am " : w.half == 2 ? "pm " : "") + b + check;
}

// ---- 시각 해석 규칙(§6). 앞으로 올 벽시계 시각, 없으면(이미 지난 날짜, 없는 날짜) 0 ----
inline long long resolve(const When& w, long long now) {
    if (!w.ok) return 0;
    if (w.plus) return now + w.plus;
    std::vector<long long> times;  // 그날 0시부터의 초. 앞의 것부터 보고, 이미 지났으면 다음 것
    const long long m = w.minute * 60LL;
    if (w.hour == 0 || w.hour > 12) times = {w.hour * 3600LL + m};
    else if (w.half) times = {(w.hour % 12 + (w.half == 2 ? 12 : 0)) * 3600LL + m};
    else {  // 오전·오후를 말하지 않았다(결정 7723523950)
        const long long am = w.hour % 12 * 3600LL + m, pm = am + 12 * 3600LL;
        const bool dated = w.repeat || w.weekday >= 0 || w.month || w.ahead > 0;  // 날짜·요일·반복을 말했다("오늘"은 아니다)
        if (!dated) times = {am, pm};  // 가까운 것
        else if (w.hour == 12 || (!w.wake && w.hour <= 6)) times = {pm, am};  // 12시는 낮, 1~6시는 오후
        else times = {am, pm};         // 7~11시와 깨우는 부탁은 오전
        if (w.repeat) times.resize(1);
    }
    const long long today = now / kDay;
    auto on = [&](long long day) { for (long long t : times) if (day * kDay + t > now) return day * kDay + t; return 0LL; };
    auto soon = [&](long long day) { const long long t = on(day); return t || day != today ? t : on(day + 1); };  // 오늘 이미 지난 시각은 내일
    if (w.repeat || w.weekday >= 0) {
        const unsigned bits = w.repeat ? w.repeat : 1u << w.weekday;
        for (int d = 0; d <= 7; ++d) if (bits & 1u << weekdayOf(today + d)) if (const long long t = on(today + d)) return t;
        return 0;
    }
    if (!w.month) return soon(today + (std::max)(0, w.ahead));
    if (w.year) return on(dayOf(w.year, w.month, w.day));
    const int y = dateOf(today).y;  // 연도 없는 날짜가 지났으면 내년(2월 29일은 다음 윤년)
    for (int i = 0; i <= 8; ++i)
        if (validDate(y + i, w.month, w.day)) { const long long day = dayOf(y + i, w.month, w.day); if (day >= today) return soon(day); }
    return 0;
}

// 반복 알림: now 뒤의 첫 회차 / now 까지의 마지막 회차(due 보다 앞이면 0). due 의 시·분을 쓴다
inline long long nextAfter(long long due, unsigned repeat, long long now) {
    const long long today = now / kDay, sec = due % kDay;
    for (int d = 0; d <= 7; ++d) if (repeat & 1u << weekdayOf(today + d) && (today + d) * kDay + sec > now) return (today + d) * kDay + sec;
    return 0;
}
inline long long lastBefore(long long due, unsigned repeat, long long now) {
    const long long today = now / kDay, sec = due % kDay;
    for (int d = 0; d <= 7; ++d) if (repeat & 1u << weekdayOf(today - d) && (today - d) * kDay + sec <= now) return (today - d) * kDay + sec >= due ? (today - d) * kDay + sec : 0;
    return 0;
}

// 날을 말하지 않았거나 "오늘"이라고 했는데, 오늘 그 시각이 지나 다음 날로 넘어갔는가
inline bool rolled(const When& w, long long due, long long now) { return !w.plus && !w.repeat && w.weekday < 0 && !w.month && w.ahead <= 0 && due / kDay > now / kDay; }

// ---- 보이는 글 ----
inline std::string timeText(long long due) {  // "오후 3:00"
    const int h = static_cast<int>(due % kDay / 3600), m = static_cast<int>(due % 3600 / 60); char b[8];
    std::snprintf(b, sizeof b, "%d:%02d", h % 12 ? h % 12 : 12, m);
    return std::string(h < 12 ? "오전 " : "오후 ") + b;
}
inline std::string secondsText(int plus, long long due) {  // 초 단위 알림: "1분 30초 뒤, 오후 2:31:30"
    char b[8]; std::snprintf(b, sizeof b, ":%02d", static_cast<int>(due % 60));
    const int h = plus / 3600, m = plus % 3600 / 60;
    return (h ? std::to_string(h) + "시간 " : std::string()) + (m ? std::to_string(m) + "분 " : std::string()) + std::to_string(plus % 60) + "초 뒤, " + timeText(due) + b;
}
inline std::string dueText(long long due, long long now) {  // "12월 21일(월) 오후 3:00". 올해가 아니면 연도를 붙인다
    const Date d = dateOf(due / kDay);
    return (d.y != dateOf(now / kDay).y ? std::to_string(d.y) + "년 " : std::string()) + std::to_string(d.m) + "월 " + std::to_string(d.d) + "일(" + weekdayName(weekdayOf(due / kDay)) + ") " + timeText(due);
}
// 알림 목록에서 무엇을 물었는가(#175 바퀴 3): "다음 알림까지 얼마나 남았어" → 다음, "오늘 남은 알림 있어" → 오늘. 아니면 빈 글(전부)
inline std::string listKind(const std::string& input) {
    static const std::regex next("(?:다음|이번|이 ?다음) ?(?:번 ?)?(?:에 ?)?(?:울릴 ?|울리는 ?|뜰 ?|올 ?)?(?:알림|알람|거|것|건|꺼)|다음(?:엔|에는|에) ?(?:뭐|뭘|무슨|언제)|이번에 ?(?:울|뜰|뜨|오)|(?:가장|제일) ?(?:먼저|빨리|빠른|가까운|이른)|곧 ?(?:알림|알람|울|뜨|뜰|오는|올)"
                                 "|(?:알림|알람).*(?:얼마나|몇 ?(?:분|시간)) ?(?:이나 ?|더 ?|뒤|후|있어야|남|기다)|(?:알림|알람)(?:은|이|는)? ?(?:언제|몇 ?시(?:에)?) ?(?:울|나|와|오)"),
        today("오늘|금일|지금부터 (?:밤|저녁|자정)|(?:밤|저녁|자정)까지");
    // 다음 것만 물은 것이 분명할 때만 하나로 줄인다. 아래의 말 밖의 낱말(알림의 이름, 다른 날, "빼고")이 하나라도 있으면 전부 보인다. 모르는 말에 전부 보이면 답이 그 안에 있다
    static const std::regex plain("^(?:오늘|오늘치|금일|당일|지금|현재|하라고|리마인드|이제|앞으로|아직|혹시|저기|스즈네|스즈네야|있잖아|그럼|그러면|근데|오늘밤|오늘밤에|밤|저녁|자정|오전|오후|아침|점심|새벽|낮|하루|종일|안|전|중|내|나|나한테|저한테|나의|제|내가|제가|너|네가|다|전부|모두|다시|좀|더|또|쭉|쫙|싹|몇|개|몇개|몇시|몇분|몇시간|시|분|시간|얼마|얼마나|언제|언제쯤|언제야|뭐|뭐더라|뭐였더라|뭐였지|뭐게|뭐니|뭐냐|뭐죠|뭘|뭔|뭔지|무슨|무엇|어떤|무엇무엇|알림|알람|리마인더|일정|예약|스케줄|할일|할|일|목록|리스트|내역|거|것|건|게|걸|꺼|들|그|이|다음|다음번|다음엔|다음에|다음에는|이다음|자|하루치|그다음|그다음엔|그다음에|내용|이다음에|이번|이번에|번|번째|첫|첫째|첫번째|맨|맨먼저|제일|가장|먼저|먼저인|빨리|빠른|가까운|이른|앞|앞선|곧|금방|바로|뒤|뒤에|후|후에|있다가|이따|이따가|순서|차례|하나|한|총|최우선|처음|조금|부탁|부탁해|부탁해요|부탁드려요|부탁드립니다|확인|체크|조회|궁금|정리|요약|next|today)(?:은|는|이|가|을|를|의|에|들|들이|들은|들을|들만|만|도|요|야|이야|예요|이에요|에요|인지|이지|지|죠|인가|인가요|일까|까지|까지만|에는|쯤|으로|로|한테|이랑은)?$"),
        verb("^(?:울(?:려|리|릴|린|렸)|알려|알리|보여|보이|말해|말하|읽어|읽|있(?!잖)|없|남(?:은|아|았|는|을|지)|맞(?:춘|춰|췄)|뜨(?:는|나|려)|뜰|뜬|오는|올$|올까|와|나오|나올|나와|설정|등록|예약|걸어|걸린|잡힌|잡혀|예정|해$|해줘|해줄|해주|해야|하는|하기로|했|할게|할까|줘|주$|주세요|줄래|줄|주라|주실|봐|볼|보고|궁금|확인|체크|정리|조회|부탁|대기|돌아오|띄워|띄우|둔|놓은|놨|기다|챙겨|챙길|깨워|깨울|부를|다가오|돌아오|되$|돼|됐|될|싶|알고|알아|알 |몰라|까먹|잊)");
    // 오늘 것은 오늘만 물었을 때만: 오늘을 뺀 말과 다른 날을 함께 말한 말은 전부 보인다
    static const std::regex others("빼|뺀|말고|제외|아닌|아니고|건너|이외|외에|(?:오늘|금일) ?이후|포함|나머지|됐고|내일|모레|글피|어제|그제|주말|평일|매일|(?:이번|다음|담|한|두|세|일) ?주|(?:이번|다음) ?달|(?:월|화|수|목|금|토|일)요일|일주일|며칠|이틀|사흘|나흘|열흘|[0-9] ?일(?!정)|(?:다른|딴|다음|남은|나머지) ?날|그 ?(?:뒤|다음|후)에|지나|알겠|됐으|(?:오늘|금일)(?:이랑|랑|하고|과|부터|도)(?= |$)");
    const std::string s = input.substr(0, 1000); std::string t = s; 
    const auto common = [](const std::string& w) { return std::regex_match(w.substr(0, 90), plain) || std::regex_search(w.substr(0, 90), verb); };
    if (!std::regex_search(s, next)) {
        bool named = false; std::istringstream is(s); for (std::string w, last = "오늘"; is >> w; last = w) named = named || ((w.rfind("알림", 0) == 0 || w.rfind("알람", 0) == 0) && !common(last));  // "오늘 약 알림"
        return std::regex_search(s, today) && !named && !std::regex_search(s, others) ? "오늘" : "";
    } for (size_t i = 0; i < t.size(); ++i) { char& c = t[i]; if (c && std::strchr(".,!?~\"'\n\t", c)) c = ' '; else if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a'); }
    std::istringstream is(t); for (std::string w; is >> w;) if (!common(w) && !std::regex_match(w, std::regex("[0-9]+(?:시|분|개)?(?:까지|에)?"))) return {};
    return "다음";
}
inline std::string repeatText(unsigned r) {
    if (!r) return {};
    if (r == kDaily) return "매일";
    if (r == kWeekdays) return "평일";
    std::string s; for (int i = 0; i < 7; ++i) if (r & 1u << i) s += std::string(s.empty() ? "" : "·") + weekdayName(i);
    return "매주 " + s + "요일";
}
inline std::string atText(long long due, unsigned repeat, long long now) {  // 목록·안내: 반복이면 "매일 오전 9:00, 다음 12월 16일(수)"
    if (!repeat) return dueText(due, now);
    const std::string full = dueText(due, now), time = timeText(due);
    return repeatText(repeat) + " " + time + ", 다음 " + full.substr(0, full.size() - time.size() - 1);
}

// ---- 대상 글 ----
struct Spec { std::string when, text, ja; };
inline Spec splitSpec(const std::string& words) {
    const size_t a = words.find('>'), b = a == std::string::npos ? a : words.find('>', a + 1);
    Spec s{trim(words.substr(0, a)), a == std::string::npos ? std::string() : trim(words.substr(a + 1, b == std::string::npos ? b : b - a - 1)), b == std::string::npos ? std::string() : trim(words.substr(b + 1))};
    if (s.text.empty()) s.text = "알림";
    return s;
}
inline std::string joinSpec(const Spec& s) { return s.when + " > " + s.text + (s.ja.empty() ? "" : " > " + s.ja); }

// ---- 사용자 입력과의 대조. in 은 flat 을 거친 글이다 ----
// 빈칸을 없애고 ASCII 소문자로 바꾼다(pc::squash 와 같다). 숫자와 숫자 사이의 빈칸은 하나 남긴다("12/21 15:00" 이 "12/2115:00" 이 되지 않게)
inline std::string flat(const std::string& s) {
    std::string o; bool gap = false;
    auto digit = [](char c) { return c >= '0' && c <= '9'; };
    for (char c : s) {
        if (c == ' ' || c == '\t' || c == '\r' || c == '\n') { gap = true; continue; }
        if (gap && !o.empty() && digit(o.back()) && digit(c)) o += ' ';
        gap = false; o += c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c;
    }
    return o;
}
inline const char* nativeHour(int n) { static const char* const k[] = {"", "한", "두", "세", "네", "다섯", "여섯", "일곱", "여덟", "아홉", "열", "열한", "열두"}; return n >= 1 && n <= 12 ? k[n] : ""; }
inline std::string sinoNumber(int n) {  // 1~99
    static const char* const k[] = {"", "일", "이", "삼", "사", "오", "육", "칠", "팔", "구"};
    if (n < 1 || n > 99) return {};
    return (n >= 10 ? std::string(n >= 20 ? k[n / 10] : "") + "십" : std::string()) + k[n % 10];
}
inline bool saidDigits(const std::string& in, int n) {  // 다른 숫자의 일부가 아닌 n("09"도)
    const std::string k = std::to_string(n);
    auto digit = [&](size_t i) { return i < in.size() && in[i] >= '0' && in[i] <= '9'; };
    for (size_t p = in.find(k); p != std::string::npos; p = in.find(k, p + 1)) {
        size_t a = p; if (a > 0 && in[a - 1] == '0') --a;
        if (!digit(p + k.size()) && (a == 0 || !digit(a - 1))) return true;
    }
    return false;
}
inline bool hasAny(const std::string& in, std::initializer_list<const char*> ks) { for (const char* k : ks) if (in.find(k) != std::string::npos) return true; return false; }

// 입력에서 "h시"·"h:"가 from 부터 처음 나오는 자리("3시간"은 아니다). 없으면 npos
inline size_t hourAt(const std::string& in, int h, size_t from = 0) {
    const std::string digits = std::to_string(h), native = nativeHour(h);
    for (size_t p = from; p < in.size(); ++p) {
        size_t n = 0;
        if (in.compare(p, digits.size(), digits) == 0 && (p == 0 || in[p - 1] < '0' || in[p - 1] > '9')) n = digits.size();
        else if (!native.empty() && in.compare(p, native.size(), native) == 0 && (p < 3 || in.compare(p - 3, 3, "열") != 0)) n = native.size();
        if (!n) continue;
        if (in.compare(p + n, 3, "시") == 0 && in.compare(p + n, 6, "시간") != 0) return p;
        if (n == digits.size() && in.compare(p, n, digits) == 0 && p + n + 1 < in.size() && in[p + n] == ':') return p;
    }
    return std::string::npos;
}

// 입력의 p 에 있는 h시 바로 앞에 붙은 오전·오후 말들. 시각에 가까운 것부터이고 1 오전, 2 오후다. "아침저녁 8시"는 {2, 1}, 없으면 빈 목록
inline std::vector<int> halvesAt(const std::string& in, size_t p, int h) {
    std::string before = in.substr(0, p);
    auto cut = [&](std::initializer_list<const char*> ks) { for (const char* k : ks) { const std::string t(k); if (before.size() >= t.size() && before.compare(before.size() - t.size(), t.size(), t) == 0) { before.resize(before.size() - t.size()); return true; } } return false; };
    std::vector<int> v;
    cut({"에", "으로"});
    for (;;) {
        if (cut({"오전", "아침", "새벽"})) v.push_back(1);
        else if (cut({"오후", "저녁"})) v.push_back(2);
        else if (cut({"낮"})) v.push_back(h >= 7 && h <= 11 ? 1 : 2);  // "낮 11시"는 오전, "낮 12시"·"낮 1시"는 오후
        else if (cut({"밤"})) v.push_back(h >= 6 && h <= 11 ? 2 : 1);
        else return v;
        cut({"이랑", "랑", "하고", "와", "과", ","});  // 앞에 이어 말한 것이 또 있는가
    }
}
inline int halfOf(const When& w) { return w.half ? w.half : w.hour == 0 ? 1 : w.hour > 12 ? 2 : 0; }  // 1 오전, 2 오후, 0 말하지 않음

// 모델이 적은 오전·오후를 입력과 맞춘다: 입력의 그 시각 바로 앞에 오전·오후 말이 있으면 그것, 입력 어디에도 없으면 "말하지 않음"(모델이 짐작한 것을 지운다).
// 같은 숫자가 오전과 오후로 함께 나오면("아침 8시랑 저녁 8시") 모델이 고른 쪽을 그대로 둔다(PR #148 R2-1)
inline When fixHalf(When w, const std::string& in) {
    if (!w.ok || w.plus || w.hour == 0) return w;
    if (w.hour > 12 && hourAt(in, w.hour) != std::string::npos) return w;  // "15시", "15:00"
    const int h = w.hour % 12 ? w.hour % 12 : 12;
    const size_t first = hourAt(in, h);
    if (first == std::string::npos) return w;
    const std::vector<int> near_ = halvesAt(in, first, h);
    bool said[3] = {};
    for (size_t p = first; p != std::string::npos; p = hourAt(in, h, p + 1)) for (const int x : halvesAt(in, p, h)) said[x] = true;
    if (h == 12) { said[1] = said[1] || hasAny(in, {"자정"}); said[2] = said[2] || hasAny(in, {"정오"}); }
    int half = halfOf(w);
    if (!half && said[1] && said[2]) half = h == 12 ? 2 : 1;  // 둘 다 말했는데 모델이 "8:00"으로만 적었으면 24시간 표기로 읽는다
    if (half && said[half]) { w.hour = h; w.half = half; return w; }
    if (!near_.empty()) { w.hour = h; w.half = near_[0]; return w; }
    if (!hasAny(in, {"오전", "오후", "아침", "새벽", "저녁", "낮", "밤", "점심", "정오", "자정", "am", "pm"})) { w.hour = h; w.half = 0; }
    return w;
}

// 깨우는 부탁의 말이 이 시각의 것인가. 시각이 여럿이면 깨우는 말 바로 앞의 시각(앞에 없으면 첫 시각)의 것이다
inline size_t wakeAt(const std::string& in, size_t from) {
    size_t at = std::string::npos;
    for (const char* k : {"깨워", "일어나", "기상"})
        for (size_t p = in.find(k, from); p != std::string::npos; p = in.find(k, p + 1))
            if (in.compare(p, 9, "기상청") != 0) { at = (std::min)(at, p); break; }
    return at;
}
inline bool wakes(const std::string& in, int hour) {
    for (size_t q = wakeAt(in, 0); q != std::string::npos; q = wakeAt(in, q + 1)) {
        int before = 0, first = 0; size_t b = 0, f = std::string::npos;
        for (int h = 1; h <= 12; ++h) {
            const size_t p = hourAt(in, h);
            if (p == std::string::npos) continue;
            if (p < q && (!before || p > b)) { before = h; b = p; }
            if (p < f) { first = h; f = p; }
        }
        const int owner = before ? before : first;
        if (!owner || owner == hour) return true;
    }
    return false;
}

// ---- 했는지 물어 달라는 말(Issue #139 §4-3). "알려 줘"는 지금의 알림이다 ----
inline int hangul(const std::string& s, size_t i) {  // i 에서 시작하는 한글 한 글자의 번호(가=0). 아니면 -1
    if (i + 3 > s.size() || (static_cast<unsigned char>(s[i]) & 0xF0) != 0xE0) return -1;
    const int c = ((s[i] & 0x0F) << 12 | (s[i + 1] & 0x3F) << 6 | (s[i + 2] & 0x3F)) - 0xAC00;
    return c >= 0 && c < 11172 ? c : -1;
}
inline std::string syllable(int n) { n += 0xAC00; return {static_cast<char>(0xE0 | n >> 12), static_cast<char>(0x80 | (n >> 6 & 0x3F)), static_cast<char>(0x80 | (n & 0x3F))}; }
inline bool pastAt(const std::string& s, size_t i) { const int c = hangul(s, i); return c >= 0 && c % 28 == 20 && s.compare(i, 3, "있") != 0 && s.compare(i, 3, "겠") != 0; }  // "먹었·했·갔"의 끝 글자
// 두 시각 사이의 글이 시각을 이어 말한 것뿐인가: "8시랑 밤 10시", "8시 30분, 10시". "8시에 약 먹었는지, 10시에 일기 썼는지 물어봐 줘"처럼 저마다 했는지를 말해도 그렇다
inline bool sameAsk(const std::string& between) {
    for (size_t p = between.find("는지"); p != std::string::npos; p = between.find("는지", p + 1)) if (p >= 3 && pastAt(between, p - 3)) return !hasAny(between, {"알려", "말해", "깨워"});
    for (size_t i = 0; i < between.size();) {
        if (std::strchr("0123456789:,~/", between[i])) { ++i; continue; }
        size_t n = 0;
        for (const char* k : {"시", "분", "반", "에도", "에", "이랑", "랑", "하고", "와", "과", "그리고", "또", "및", "도", "매일", "평일", "주말", "오늘", "내일", "오전", "오후", "아침", "점심", "저녁", "새벽", "낮", "밤", "정오", "자정",
                              "열두", "열한", "열", "한", "두", "세", "네", "다섯", "여섯", "일곱", "여덟", "아홉", "이십", "삼십", "사십", "오십", "십", "오"}) if (between.compare(i, std::strlen(k), k) == 0) n = (std::max)(n, std::strlen(k));
        if (!n) return false;
        i += n;
    }
    return true;
}
inline size_t checkAt(const std::string& in, size_t from);
// 이 시각을 했는지 물어 달라고 했는가: 챙겨 달라는 말 바로 앞의 시각(앞에 없으면 첫 시각)이거나, 그 시각과 이어 말한 시각이다(PR #148 R1-2). 같은 숫자는 오전·오후까지 본다(R2-1)
inline bool checks(const std::string& in, const When& w) {
    struct At { size_t p; int hour; std::vector<int> half; };
    std::vector<At> at;  // 입력에 나온 시각을 자리 순서로
    for (int h = 1; h <= 23; ++h) for (size_t p = hourAt(in, h); p != std::string::npos; p = hourAt(in, h, p + 1)) at.push_back({p, h, h > 12 ? std::vector<int>{2} : halvesAt(in, p, h)});
    for (const auto& [k, half] : {std::pair<const char*, int>{"정오", 2}, {"자정", 1}}) for (size_t p = in.find(k); p != std::string::npos; p = in.find(k, p + 1)) at.push_back({p, 12, {half}});
    std::sort(at.begin(), at.end(), [](const At& a, const At& b) { return a.p < b.p; });
    const int half = halfOf(w);
    for (size_t q = checkAt(in, 0); q != std::string::npos; q = checkAt(in, q + 1)) {
        if (at.empty()) return true;
        size_t a = 0;
        while (a + 1 < at.size() && at[a + 1].p < q) ++a;
        size_t b = a;
        while (a > 0 && sameAsk(in.substr(at[a - 1].p, at[a].p - at[a - 1].p))) --a;
        while (b + 1 < at.size() && sameAsk(in.substr(at[b].p, at[b + 1].p - at[b].p))) ++b;
        for (; a <= b; ++a) if (at[a].hour % 12 == w.hour % 12 && (!half || at[a].half.empty() || std::find(at[a].half.begin(), at[a].half.end(), half) != at[a].half.end())) return true;
    }
    return false;
}
inline size_t checkAt(const std::string& in, size_t from) {  // "챙겨 줘", "먹었는지 물어봐 줘"의 자리. 없으면 npos
    auto cut = [](std::string& s, std::initializer_list<const char*> ks) { for (const char* k : ks) { const std::string t(k); if (s.size() >= t.size() && s.compare(s.size() - t.size(), t.size(), t) == 0) { s.resize(s.size() - t.size()); return true; } } return false; };
    size_t at = std::string::npos;
    for (size_t p = in.find("챙겨", from); p != std::string::npos && at == std::string::npos; p = in.find("챙겨", p + 1)) {
        const std::string rest = in.substr(p + 6); auto starts = [&](const char* k) { return rest.compare(0, std::string(k).size(), k) == 0; };
        if (rest.find_first_not_of(".!~") == std::string::npos || (starts("줘") && !starts("줘야")) || starts("주세") || starts("줄래") || starts("줄수") || starts("봐줘") || (starts("주고") && rest.find("시") != std::string::npos)) at = p;  // "밥 챙겨 주라고 알려 줘"는 알림이다
    }
    for (const char* k : {"물어", "확인", "체크", "점검"})
        for (size_t p = in.find(k, from); p != std::string::npos; p = in.find(k, p + 1)) {
            std::string before = in.substr(0, p);
            while (cut(before, {"좀", "한번", "꼭", "다시", "를", "하고", "라고", "?", "\"", "'"})) {}
            if (cut(before, {"는지", "냐고", "냐", "나", "는가", "던가", "어"}) && before.size() >= 3 && pastAt(before, before.size() - 3)) { at = (std::min)(at, p); break; }
        }
    return at;
}

inline bool sinoDigit(const std::string& in, size_t at) { for (const char* d : {"일", "이", "삼", "사", "오", "육", "칠", "팔", "구", "십"}) if (in.compare(at, 3, d) == 0) return true; return false; }
// "30초"·"삼십 초"처럼 수와 단위가 붙은 말이 있는가(in 은 flat 한 글이라 수와 단위 사이에 빈칸이 없다)
inline bool unitSaid(const std::string& in, int n, const std::string& unit) {
    const std::string k = std::to_string(n) + unit;
    for (size_t p = in.find(k); p != std::string::npos; p = in.find(k, p + 1)) if (p == 0 || in[p - 1] < '0' || in[p - 1] > '9') return true;
    const std::string native = nativeHour(n);
    if (unit == "시간" && !native.empty() && in.find(native + unit) != std::string::npos) return true;
    const std::string sino = sinoNumber(n);
    for (size_t p = sino.empty() ? std::string::npos : in.find(sino + unit); p != std::string::npos; p = in.find(sino + unit, p + 1))
        if (p < 3 || !sinoDigit(in, p - 3)) return true;  // "이십 초"의 "십 초"는 아니다
    return false;
}
inline bool secondsSaid(const std::string& in) {  // 수 바로 뒤의 "초"가 있는가
    for (size_t p = in.find("초"); p != std::string::npos; p = in.find("초", p + 1)) {
        if (p && in[p - 1] >= '0' && in[p - 1] <= '9') return true;
        if (p >= 3 && sinoDigit(in, p - 3)) return true;
    }
    return false;
}

// 때가 입력에 있는 말인가. 앱이 검사한 수(시·분·날짜·N분 뒤)와 반복 말이 모두 입력에 있어야 한다. 모델이 셈한 날짜("다음 주 월요일" → 12/21)는 입력에 없어 승인을 묻는다
inline bool whenSaid(const When& w, const std::string& in) {
    if (!w.ok) return false;
    auto minutes = [&](int m) { return !m || saidDigits(in, m) || in.find(sinoNumber(m) + "분") != std::string::npos || (m == 30 && hasAny(in, {"반"})); };
    if (w.plus) {
        const int m = w.plus / 60, s = w.plus % 60;
        if (secondsSaid(in) || s) {  // 초를 말했으면 단위까지 맞아야 한다("30초"를 30분으로 읽으면 승인을 묻는다)
            auto unit = [&](int n, const char* u) { return !n || unitSaid(in, n, u); };
            if (unitSaid(in, w.plus, "초")) return true;
            return s && (unit(s, "초") || (s == 30 && hasAny(in, {"분반"}))) && unit(m % 60, "분") && unit(m / 60, "시간");
        }
        if (saidDigits(in, m)) return true;
        const int d = m / 1440, h = m % 1440 / 60;
        const bool days = !d || saidDigits(in, d) || (d == 1 && hasAny(in, {"하루"})) || (d == 2 && hasAny(in, {"이틀"})) || (d == 3 && hasAny(in, {"사흘"})) || (d == 7 && hasAny(in, {"일주일"}));
        const bool hours = !h || saidDigits(in, h) || (h <= 12 && in.find(std::string(nativeHour(h)) + "시간") != std::string::npos);
        return days && hours && minutes(m % 60);
    }
    const int h = w.hour % 12 ? w.hour % 12 : 12;
    if (hourAt(in, w.hour) == std::string::npos && hourAt(in, h) == std::string::npos && !(h == 12 && hasAny(in, {"정오", "자정"}))) return false;
    if (!minutes(w.minute)) return false;
    if (w.year && !saidDigits(in, w.year)) return false;
    if (w.month && !((saidDigits(in, w.month) || in.find(sinoNumber(w.month) + "월") != std::string::npos) && (saidDigits(in, w.day) || in.find(sinoNumber(w.day) + "일") != std::string::npos))) return false;
    if (w.ahead == 1 && !hasAny(in, {"내일", "하루"}) && !saidDigits(in, 1)) return false;
    if (w.ahead == 2 && !hasAny(in, {"모레", "이틀"}) && !saidDigits(in, 2)) return false;
    if (w.ahead > 2 && !saidDigits(in, w.ahead) && !(w.ahead == 3 && hasAny(in, {"글피", "사흘"})) && !(w.ahead == 7 && hasAny(in, {"일주일"}))) return false;
    if (w.weekday >= 0 && in.find(std::string(weekdayName(w.weekday)) + "요일") == std::string::npos) return false;
    if (w.weekday >= 0 && hasAny(in, {"다음주", "다다음주"})) return false;  // 다가오는 요일과 다를 수 있다
    if (w.repeat == kDaily) return hasAny(in, {"매일", "날마다", "맨날"});
    if (w.repeat == kWeekdays && hasAny(in, {"평일", "주중"})) return true;
    if (w.repeat == 96 && hasAny(in, {"주말"})) return true;
    if (w.repeat) {
        if (!hasAny(in, {"매주", "마다"})) return false;
        for (int i = 0; i < 7; ++i) if (w.repeat & 1u << i && in.find(weekdayName(i)) == std::string::npos) return false;
    }
    return true;
}
// 알릴 말이 입력에서 왔는가: 낱말 하나라도 앞 두 글자가 입력에 있다("물 마시기" ↔ "물 마시라고"). 할 말 없이 부탁한 "알림"은 언제나 된다
inline bool textSaid(const std::string& text, const std::string& in) {
    if (text == "알림" || (wakeAt(in, 0) != std::string::npos && wakeAt(text, 0) != std::string::npos)) return true;  // "깨워 줘" ↔ "일어나기"
    for (size_t p = 0; p < text.size();) {
        const size_t e = (std::min)(text.find(' ', p), text.size());
        size_t n = 0, chars = 0;
        for (; p + n < e; ++n) if ((static_cast<unsigned char>(text[p + n]) & 0xC0) != 0x80 && ++chars > 2) break;
        std::string stem = text.substr(p, n);
        for (char& c : stem) if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
        if (n && in.find(stem) != std::string::npos) return true;
        p = e + 1;
    }
    return false;
}

// 알릴 말에 이번 입력에는 없고 앞 대화(earlier)에는 있는 낱말이 있는가(#131 결정 7734443826 §1: 앞 대화에서 가져온 것은 승인을 묻는다)
inline bool borrowed(const std::string& text, const std::string& input, const std::string& earlier) {
    if (earlier.empty()) return false;
    const std::string in = flat(input), old = flat(earlier);
    for (size_t p = 0; p < text.size();) {
        const size_t e = (std::min)(text.find(' ', p), text.size());
        size_t n = 0, chars = 0;
        for (; p + n < e; ++n) if ((static_cast<unsigned char>(text[p + n]) & 0xC0) != 0x80 && ++chars > 2) break;
        const std::string stem = flat(text.substr(p, n));
        if (!stem.empty() && stem != "알림" && in.find(stem) == std::string::npos && old.find(stem) != std::string::npos) return true;
        p = e + 1;
    }
    return false;
}

// 알림 만들기의 대상 글을 입력과 맞춰 다시 쓴다(오전·오후, 깨우는 부탁). 읽지 못하는 때면 그대로 둔다
inline std::string fixWords(const std::string& words, const std::string& input) {
    Spec s = splitSpec(words);
    const std::string in = flat(input);
    When w = fixHalf(parseWhen(s.when), in);
    w.wake = w.ok && !w.half && w.hour >= 1 && w.hour <= 12 && wakes(in, w.hour);
    w.check = w.ok && (w.plus ? checkAt(in, 0) != std::string::npos : checks(in, w));
    if (w.ok) s.when = whenText(w);
    return joinSpec(s);
}
// 무엇을 하는지 말하지 않고 시간만 재 달라고 했으면("3분만 재 줘") 모델이 붙인 "타이머", "시간 끝" 같은 말은 새로 지어낸 것이 아니다
inline bool onlyTimer(const std::string& text, const std::string& in) {
    if (!hasAny(in, {"타이머", "재줘", "재줄", "재주", "재봐", "재놔", "재어", "세어"})) return false;
    static const std::regex plain("^(?:타이머|시간|알림|알람|[0-9]+(?:분|초|시간)|끝(?:났어|남)?|종료|완료|다됐어|됐어|됨|지났어|경과|이|가|\\.|!)+$"); return std::regex_search(flat(text).substr(0, 200), plain);
}
inline bool said(const std::string& words, const std::string& input) { const Spec s = splitSpec(words); const std::string in = flat(input); return whenSaid(parseWhen(s.when), in) && (textSaid(s.text, in) || onlyTimer(s.text, in)); }

// ---- 말로 지우기: 사용자가 말한 알림인가 ----
// 글 속의 시각을 목록에 보이는 꼴로 바꾼다: "15:06", "오후 3시 6분", "pm 3:06" → "오후 3:06". 오전·오후를 모르면 "3:06"만 적는다
inline std::string clockWords(const std::string& text) {
    static const std::regex at("(?:(오전|오후|아침|새벽|저녁|낮|밤|[aApP][mM]) *)?(?:([0-9]{1,2}):([0-9]{2})(?![0-9])|(?:([0-9]{1,2})|(열두|열한|다섯|여섯|일곱|여덟|아홉|한|두|세|네|열)) *시(?!간)(?: *([0-9]{1,2}) *분| *(반)(?=$|[ .,!?]|에)| *((?:일|이|삼|사|오|육|칠|팔|구|십)+) *분)?)(?:에|짜리)?");
    std::string out, rest = text.substr(0, kMaxPointBytes); std::smatch m;
    while (std::regex_search(rest, m, at)) {
        const std::string before = m.prefix().str(), half = m[1].str(); int h = -1, mi = 0;
        if (m[2].matched) { h = smallNumber(m[2].str()); mi = smallNumber(m[3].str()); }
        else if (m[4].matched) h = smallNumber(m[4].str());
        else for (int n = 1; n <= 12; ++n) if (m[5].str() == nativeHour(n)) h = n;
        if (m[6].matched) mi = smallNumber(m[6].str());
        else if (m[7].matched) mi = 30;
        else if (m[8].matched) { mi = 60; for (int n = 1; n < 60; ++n) if (m[8].str() == sinoNumber(n)) mi = n; }
        const bool loose = before.empty() || before.back() == ' ' || !half.empty() || (!m[5].matched && !(before.back() >= '0' && before.back() <= '9'));  // 다른 낱말이나 수의 끝이 아니다
        if (h < 0 || h > 23 || mi > 59 || !loose) { out += before + m.str(); rest = m.suffix(); continue; }
        const std::vector<int> v = h == 0 ? std::vector<int>{1} : h > 12 ? std::vector<int>{2} : half.size() == 2 ? std::vector<int>{half[0] == 'p' || half[0] == 'P' ? 2 : 1} : halvesAt(half, half.size(), h);
        const std::string clock = timeText((h % 12 + (!v.empty() && v[0] == 2 ? 12 : 0)) * 3600LL + mi * 60);
        out += before + " " + (v.empty() ? clock.substr(clock.find(' ') + 1) : clock) + " "; rest = m.suffix();
    }
    return out + rest + (text.size() > kMaxPointBytes ? text.substr(kMaxPointBytes) : std::string());
}
// 빈칸·쉼표로 나눈 낱말. "알림·알람"은 조사까지 떼어 버린다("회의알림을" → "회의")
inline std::vector<std::string> alarmWords(const std::string& s) {
    std::string t;
    for (char c : s) t += c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c == '\t' || c == '\r' || c == '\n' || c == ',' || c == '!' || c == '?' || c == '~' ? ' ' : c;
    for (const char* k : {"알림", "알람"})
        for (size_t p; (p = t.find(k)) != std::string::npos;) {
            size_t n = std::string(k).size();
            for (const char* j : {"들을 ", "들 ", "을 ", "은 ", "도 "}) if (t.compare(p + n, std::string(j).size(), j) == 0) { n += std::string(j).size() - 1; break; }
            t.replace(p, n, " ");
        }
    std::vector<std::string> out;
    for (size_t p = 0; p < t.size();) {
        const size_t e = (std::min)(t.find(' ', p), t.size());
        std::string w = t.substr(p, e - p); p = e + 1;
        while (!w.empty() && w.back() == '.') w.pop_back();
        w.erase(0, w.find_first_not_of('.'));
        if (!w.empty() && w != "·") out.push_back(w);
    }
    return out;
}
// 지워 달라는 글에서 어느 알림인지 가리키는 낱말만 남긴다. 지우는 말은 마지막 하나만 뺀다(이름이 "취소"인 알림).
// 마지막 "알림" 뒤에 있고 그 뒤에 맞추라는 말이 없을 때만 지우는 말이다("취소 알림 맞춰 줘"는 아니다). 있었는지를 asked 에 둔다
inline std::vector<std::string> namedWords(const std::string& input, bool& asked) {
    auto in = [](const std::string& w, std::initializer_list<const char*> ks) { return std::any_of(ks.begin(), ks.end(), [&](const char* k) { return w == k; }); };
    std::vector<std::string> out; asked = false; bool setting = false;
    const std::vector<std::string> all = alarmWords(input);
    size_t last = std::string::npos;
    for (const char* k : {"알림", "알람"}) if (const size_t p = input.rfind(k); p != std::string::npos && (last == std::string::npos || p > last)) last = p;
    const size_t head = last == std::string::npos ? all.size() : all.size() - alarmWords(input.substr(last)).size();  // 마지막 "알림"보다 앞의 낱말 수
    for (size_t i = all.size(); i-- > 0;) {
        std::string w = all[i];
        for (bool cut = true; cut;) {
            cut = false;
            for (const std::string t : {"주실래요", "주세요", "줄래요", "줄래", "줘요", "줘", "요"})
                if (w.size() >= t.size() && w.compare(w.size() - t.size(), t.size(), t) == 0) { w.resize(w.size() - t.size()); cut = !w.empty(); break; }
        }
        if (in(w, {"맞춘", "맞춰", "둔", "맞춰둔"})) { setting = true; continue; }
        if (w.empty() || in(w, {"좀", "해", "이제", "전부", "모두", "모든", "다"})) continue;
        if (!asked && !setting && i >= head && in(w, {"지워", "지우기", "지워라", "지워봐", "삭제", "삭제해", "취소", "취소해", "없애", "해제", "해제해", "꺼"})) { asked = true; continue; }
        out.push_back(all[i]);
    }
    return out;
}
// 찾은 알림 하나(label: 보이는 때와 알릴 말)를 묻지 않고 지워도 되는가. 지우라는 말이 있어야 하고, 가리키는 말이 없으면 된다.
// 가리켰으면 모델도 대상을 적었고(words), 사용자가 쓴 낱말이 모두 그 알림에 낱말 그대로 있어야 한다.
// shortcut: 날짜를 셈하거나("내일") 말끝을 맞춰 보지 않아("물 마시라는" ↔ "물 마시기") 그런 말은 묻는다. 자주 묻게 되면 때 비교를 더한다
inline bool pointsAtWords(const std::string& label, const std::string& words, const std::string& input) {
    bool asked = false;
    const std::vector<std::string> said = namedWords(input, asked), have = alarmWords(label);
    if (!asked) return false;
    if (said.empty()) return true;
    if (alarmWords(words).empty()) return false;
    return std::all_of(said.begin(), said.end(), [&](const std::string& w) { return w != "다음" && std::find(have.begin(), have.end(), w) != have.end(); });  // "다음"은 반복 알림의 때에 붙는 안내 말이다
}

inline bool pointsAt(const std::string& label, const std::string& words, const std::string& input) { return pointsAtWords(label, words, input) || pointsAtWords(label, words, clockWords(input)); }  // 적은 그대로, 아니면 시각의 꼴을 맞춰서
// 모델이 적은 지울 대상의 낱말이 모두 사용자의 말에 있는가. 시각은 꼴을 맞춰 본다("15:06" ↔ "오후 3시 6분"). 시각이 없는 대상은 보지 않는다
inline bool clockSaid(const std::string& words, const std::string& input) {
    const std::vector<std::string> v = alarmWords(clockWords(words)), in = alarmWords(clockWords(input));
    return std::any_of(v.begin(), v.end(), [](const std::string& w) { return w.find(':') != std::string::npos; }) && std::all_of(v.begin(), v.end(), [&](const std::string& w) { return std::find(in.begin(), in.end(), w) != in.end(); });
}

// 지울 알림을 찾는 말의 낱말 하나가 이 알림의 날을 가리키는가: 오늘·내일·d+N, 12/21, 2026-12-21, 월요일, 매일·평일
inline bool dayWord(const std::string& word, long long due, unsigned repeat, long long now) {
    const When w = parseWhen(word + " 1:00"); const Date d = dateOf(due / kDay);
    if (!w.ok || w.half || w.wake || w.check) return false;
    if (w.repeat) return w.repeat == repeat;
    if (w.weekday >= 0) return repeat ? (repeat & 1u << w.weekday) != 0 : weekdayOf(due / kDay) == w.weekday;
    if (w.month) return w.month == d.m && w.day == d.d && (!w.year || w.year == d.y);
    return w.ahead >= 0 && due / kDay == now / kDay + w.ahead;
}

// ---- 모델에게 주는 때 형식(대화 지시와 `.` 결정 지시가 함께 쓴다) ----
inline std::string todayText(long long now) {
    const Date d = dateOf(now / kDay); char b[16]; std::snprintf(b, sizeof b, "%04d-%02d-%02d", d.y, d.m, d.d);
    return std::string(b) + "(" + weekdayName(weekdayOf(now / kDay)) + ")";
}

}  // namespace alarms
