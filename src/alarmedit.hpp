// 맞춘 알림 고치기(Issue #175 바퀴 2). 모델은 "그거 11시로 바꿔 줘"를 새 알림으로 적는다. 그대로 만들면 옛 알림과 새 알림이 둘 다 남는다.
// 사용자의 말이 고치라는 말이면 어느 알림을 무엇으로 바꿀지 앱이 정한다. 바꾸는 것은 늘 승인 칸에서 옛것과 새것을 보이고 한다(commands.hpp alarmChange).
#pragma once
#include <optional>
#include <regex>
#include <string>
#include <utility>
#include <vector>
#include "alarmstore.hpp"

namespace alarms {

struct Edit { std::string no; std::vector<std::pair<Alarm, Alarm>> to; };  // to: 옛 알림과 새 알림. 둘 이상이면 고른다. 비었으면 no 가 까닭이다

// 끝의 시키는 말이 고치라는 말인가. "비밀번호 바꾸라고 알려 줘"는 알림의 내용이다
inline bool changeEnd(const std::string& in) {
    static const std::regex verb("바꿔|바꾸|바꿀|바꿨|변경|고쳐|고치|고칠|수정|조정|미뤄|미루|미룰|당겨|당기|당길|늦춰|늦추|늦출|옮겨|옮기|옮길"),
        tail("^(?:하|해|서|가지고|도록|놔|놓고|기)*(?:다시|좀|바로)*(?:알려|말해|맞춰|깨워|해)?(?:줘|줄래|줄수|주세요|주라|주십|주면|줬으면|주겠|으면좋|면좋|면돼|봐|라|자|야|고싶|래|까|수있|[.!?~]|$)");
    std::string rest; bool any = false;
    for (std::sregex_iterator m(in.begin(), in.end(), verb), end; m != end; ++m) { rest = m->suffix().str(); any = true; }
    std::smatch t; if (!any || !std::regex_search(rest, t, tail) || hasAny(t.str(), {"라고", "다고"})) return false;
    return !hasAny(t.suffix().str(), {"라고", "다고", "알려", "깨워", "맞춰", "말해", "추가"});
}
inline std::vector<std::string> stems(const std::string& text) {  // 낱말마다 앞 두 글자
    std::vector<std::string> out;
    for (const std::string& w : alarmWords(text)) {
        size_t n = 0, chars = 0; for (; n < w.size(); ++n) if ((static_cast<unsigned char>(w[n]) & 0xC0) != 0x80 && ++chars > 2) break;
        out.push_back(w.substr(0, n));
    }
    return out;
}
// 사용자가 쓴 글 part 가 이 알림의 말을 몇 낱말 가리키는가. 한 글자 낱말("약")은 조사만 붙은 것까지다("약속"은 아니다)
inline int named(const std::string& text, const std::string& part) {
    const std::vector<std::string> said = alarmWords(part); int n = 0;
    for (const std::string& s : stems(text)) n += std::any_of(said.begin(), said.end(), [&](const std::string& w) {
        if (s.empty() || w.compare(0, s.size(), s) != 0) return false;
        const std::string rest = w.substr(s.size());
        return s.size() > 3 || rest.empty() || rest == "을" || rest == "를" || rest == "은" || rest == "는" || rest == "이" || rest == "가" || rest == "도";
    });
    return n;
}
struct Clock { int at = 0, half = 0; bool to = false; };  // 12시간으로 센 분, 1 오전 2 오후, "…로"가 붙은 새 시각("9시로 맞춘 알림"은 아니다)
inline std::vector<Clock> clocks(const std::string& text) {
    static const std::regex at("(?:(오전|오후) )?([0-9]{1,2}):([0-9]{2})( *(?:반|쯤|정각)* *(?:으로|로)(?! *(?:맞춘|설정|예약|잡|(?:맞춰|해) *(?:둔|놓|놨|뒀))))?"); const std::string s = clockWords(text); std::vector<Clock> v;
    for (std::sregex_iterator m(s.begin(), s.end(), at), end; m != end; ++m) v.push_back({smallNumber((*m)[2]) % 12 * 60 + smallNumber((*m)[3]), (*m)[1].matched ? (*m)[1].str() == "오전" ? 1 : 2 : 0, (*m)[4].matched});
    return v;
}
inline bool sameClock(const Clock& c, long long sec) { const int m = static_cast<int>(sec / 60); return m % 720 == c.at && (!c.half || (m >= 720) == (c.half == 2)); }

// ---- 날이나 되풀이만 바꾸기("내일로 미뤄 줘"). 모델이 적은 시각은 쓰지 않고 옛 시각을 지킨다 ----
// 날을 말했고 새 시각은 말하지 않았는가. "6시 알림 내일로"의 6시는 옛 알림을 부른 말이다
// shortcut: 아는 날 말만 본다("크리스마스로"는 전처럼 모델이 적은 때를 쓴다). 재기에서 보이면 더한다
inline bool dayOnly(const std::string& input, const std::vector<Alarm>& items) {
    static const std::regex day("오늘|내일|모레|글피|하루|이틀|사흘|나흘|일주일|주일|[0-9]일|요일|매일|날마다|맨날|매주|평일|주중|주말|말일|월말|보름|다음주|다음달|(?:십|이|삼|사|오|육|칠|팔|구)일(?:로|에|날)"),
        time("(?:[0-9]|반|한|두|세|네|다섯|여섯|일곱|여덟|아홉|열|십|이|삼|사|오|육|칠|팔|구)(?:시간|분|초)|(?:오전|오후|아침|새벽|점심|저녁|낮|밤|정오|자정|퇴근|출근)(?:때|쯤|시간|나절)*(?:으로|로|에(?!맞|있|해|하는|먹|울리는|잡))|일찍|늦게");
    const std::string in = flat(input); if (input.size() > 600 || !std::regex_search(in, day) || std::regex_search(in, time)) return false;
    const std::vector<Clock> v = clocks(input);
    return std::none_of(v.begin(), v.end(), [&](const Clock& c) { return c.to || std::none_of(items.begin(), items.end(), [&](const Alarm& a) { return sameClock(c, (a.due ? a.due : a.at) % kDay); }); });
}
inline bool redo(const std::string& in) {  // "아니 11시로 해 줘"
    static const std::regex again("^(?:아니|아냐|아참|참)|로(?:다시|좀)*(?:해|맞춰|부탁)(?:해)?(?:줘|주세요|줄래|[.!?~]|$)"); return std::regex_search(in, again);
}
inline bool dayMove(const std::string& input, const std::vector<Alarm>& items) { const std::string in = flat(input); return !items.empty() && dayOnly(input, items) && (changeEnd(in) || redo(in) || hasAny(in, {"말고"})); }
// 사용자가 마지막으로 말한 날이나 되풀이. 모델이 날을 적지 않았을 때 쓴다. 셈해야 하는 날("다음 주 화요일")은 모른다
inline When lastDay(const std::string& in) {
    std::string best; size_t at = 0; const auto see = [&](size_t p, const std::string& w) { if (p != std::string::npos && (best.empty() || p >= at)) { best = w; at = p; } };
    for (const auto& [k, w] : {std::pair<const char*, const char*>{"오늘", "d+0"}, {"내일", "d+1"}, {"모레", "d+2"}, {"글피", "d+3"}, {"매일", "daily"}, {"날마다", "daily"}, {"평일", "weekday"}}) see(in.rfind(k), w);
    if (!hasAny(in, {"다음", "지난", "이번"})) for (int i = 0; i < 7; ++i) see(in.rfind(std::string(weekdayName(i)) + "요일"), (hasAny(in, {"매주", "마다"}) ? "weekly " : "") + std::string(weekdayName(i)));
    return best.empty() ? When{} : parseWhen(best + " 1:00");
}
inline int shiftDays(const std::string& in) {  // "이틀 미뤄 줘" 2, "하루 당겨 줘" -1, 없으면 0. "이틀 뒤로"는 오늘부터 세는 말이다
    static const std::regex by("(하루|이틀|사흘|나흘|일주일|([0-9]{1,2})일)(?:만|정도|쯤|더|좀)*(미뤄|미루|미룰|늦춰|늦추|늦출|(당겨|당기|당길))"); std::smatch m; if (!std::regex_search(in, m, by)) return 0;
    const std::string d = m[1].str(); const int n = m[2].matched ? smallNumber(m[2].str()) : d == "하루" ? 1 : d == "이틀" ? 2 : d == "사흘" ? 3 : d == "나흘" ? 4 : 7; return m[4].matched ? -n : n;
}
constexpr const char* kOnce = "되풀이하는 알림을 한 번만 다르게 바꾸는 건 못 해서 그대로 뒀어.";
inline std::string movedDay(const Alarm& a, When w, const std::string& in, long long now, Alarm& to) {
    const long long base = a.due ? a.due : a.at, sec = base % kDay; const bool cycle = a.repeat && a.repeat != kDaily;
    if (const int n = shiftDays(in)) { if (cycle) return kOnce; to.due = base + n * kDay; if (a.repeat && to.due <= now) to.due = nextAfter(to.due, a.repeat, now); }
    else {
        if (!w.ok) return "무엇으로 바꿀지 몰라서 알림을 바꾸지 않았어. 새 시각이나 알릴 말을 같이 말해 줘.";
        if (a.repeat && !w.repeat) return kOnce;
        const int h = static_cast<int>(sec / 3600); w.hour = h % 12 ? h % 12 : 12; w.half = h < 12 ? 1 : 2; w.minute = static_cast<int>(sec / 60 % 60);
        to.due = resolve(w, now) + sec % 60; to.repeat = w.repeat; if (w.ahead == 0 && to.due / kDay != now / kDay) to.due = 0;  // 오늘 그 시각은 지났다. 말없이 내일로 넘기지 않는다
    }
    return to.due <= now ? "이미 지난 때라서 알림을 바꾸지 않았어." : "";
}

// 바꾼 뒤에 하는 말: "12월 15일(화) 오후 9:40에 알려줄게."
inline std::string willTell(const Alarm& a, long long now) { return (a.repeat ? repeatText(a.repeat) + " " + timeText(a.due) : dueText(a.due, now)) + (a.check ? "에 물어볼게." : "에 알려줄게."); }

// 옛 알림 a 를 w 로 옮긴 시각과 반복. 못 하면 까닭
inline std::string moved(const Alarm& a, const When& w, const std::string& in, long long now, Alarm& to) {
    const long long base = a.due ? a.due : a.at; const bool dated = w.ahead >= 0 || w.weekday >= 0 || w.month;
    if (w.plus && hasAny(in, {"미뤄", "미루", "미룰", "늦춰", "늦추", "늦출", "당겨", "당기", "당길"}) && !hasAny(in, {"뒤", "후로", "후에", "있다"})) {  // "10분 미뤄 줘"는 옛 시각에서 센다
        to.due = base + (hasAny(in, {"당겨", "당기", "당길"}) ? -w.plus : w.plus);
        if (a.repeat && a.repeat != kDaily && to.due / kDay != base / kDay) return kOnce;
        if (a.repeat && to.due <= now) to.due = nextAfter(to.due, a.repeat, now);
    } else if (a.repeat && !w.repeat && (w.plus || dated)) return kOnce;
    else if (w.plus || w.repeat || dated) { to.due = resolve(w, now); to.repeat = w.repeat; }
    else {  // 시각만 말했다: 날과 반복은 그대로, 오전·오후를 말하지 않았으면 옛 시각에 가까운 쪽
        const long long day = base / kDay; to.due = 0;
        for (long long d = day; !to.due && d <= day + (a.repeat ? 7 : 0); ++d) for (const int half : {0, 12}) {
            const bool open = !w.half && w.hour >= 1 && w.hour <= 12; if (!open && half) continue;
            const long long sec = (open ? w.hour % 12 + half : w.half ? w.hour % 12 + (w.half == 2 ? 12 : 0) : w.hour) * 3600LL + w.minute * 60, t = d * kDay + sec, old = d * kDay + base % kDay;
            if (t > now && (!a.repeat || a.repeat & 1u << weekdayOf(d)) && (!to.due || std::llabs(t - old) < std::llabs(to.due - old))) to.due = t;
        }
        if (!to.due && !a.repeat) to.due = resolve(w, now);
    }
    return to.due <= now ? "이미 지난 때라서 알림을 바꾸지 않았어." : "";
}

// given 은 모델이 새로 만들자고 한 알림(때 > 알릴 말 > 일본어), last 는 조금 전에 만든 알림의 번호다. 고치라는 말이 아니면 아무것도 돌려주지 않는다
inline std::optional<Edit> edit(const std::string& given, const std::string& input, const std::vector<Alarm>& items, unsigned last, long long now) {
    if (items.empty() || input.size() > 600) return std::nullopt;
    const Spec s = splitSpec(fixWords(given, input)); When w = parseWhen(s.when); const std::string in = flat(input);
    const auto made = std::find_if(items.begin(), items.end(), [&](const Alarm& a) { return a.id == last; });
    const size_t cut = input.find("말고"); const std::string left = cut == std::string::npos ? std::string() : flat(input.substr(0, cut)), right = left.empty() ? std::string() : flat(input.substr(cut + 6));
    const bool instead = !hasAny(left.size() > 9 ? left.substr(left.size() - 9) : left, {"시간", "시각"}) && !left.empty() && !right.empty() && !pc::endsWith(left, "지"), verb = changeEnd(in);  // "잊지 말고 알려 줘"는 아니다
    const bool days = dayOnly(input, items) && (!instead || dayOnly(input.substr(cut), items));  // "오늘 말고 내일로"도 날만 바꾼다
    if (days) { if (!w.ok) w = parseWhen(s.when + " 1:00"); if (!w.ok || w.plus || (w.ahead < 0 && w.weekday < 0 && !w.month && !w.repeat)) { const int n = w.plus / static_cast<int>(kDay), odd = w.plus % static_cast<int>(kDay); w = lastDay(in); if (!w.ok && n && !odd) w = parseWhen("d+" + std::to_string(n) + " 1:00"); } }
    if (!instead && !verb) {  // "아니 11시로 해 줘": 조금 전 알림의 말을 모델이 그대로 다시 적었고 사용자는 때만 말했다
        if (made == items.end() || made->text == "알림" || (!(days && s.text == "알림") && (made->text != memoryLine(s.text) || textSaid(s.text, in) || onlyTimer(s.text, in))) || !(days || whenSaid(w, in)) || !redo(in) || hasAny(in, {"도", "또", "더", "추가", "하나"})) return std::nullopt;
    } else if (!instead && hasAny(flat(s.text), {"바꾸", "바꿔", "교체", "고치", "옮기", "미루"}) && !hasAny(s.text, {"알림", "알람", "시간"})) return std::nullopt;  // 알릴 내용이 바꾸는 일이다

    // 새로 알릴 말을 말했는가: "A 말고 B", "B 로 바꿔 줘", "B 하라고 바꿔 줘"
    static const std::regex time("(?:[0-9]|시|분|초|반|뒤|후|정오|자정|시간|내일|모레|요일)(?:으)?$");
    bool content = instead; if (!instead && verb) { const size_t to = in.rfind("로"); content = hasAny(in, {"라고"}) || (to != std::string::npos && !std::regex_search(in.substr(to > 60 ? to - 60 : 0, to > 60 ? 60 : to), time)); }
    const std::string part = instead ? input.substr(0, cut) : input, where = instead ? right : in;
    const auto fresh = [&](const std::string& old) { const std::string o = flat(old); const std::vector<std::string> v = stems(s.text); return content && std::any_of(v.begin(), v.end(), [&](const std::string& x) { return where.find(x) != std::string::npos && o.find(x) == std::string::npos; }); };

    // 어느 알림인가: 말로 부른 것, 옛 시각으로 부른 것, 조금 전에 만든 것, 하나뿐인 것. 그래도 모르면 모두 보이고 고른다
    std::vector<Alarm> pick; int best = 0;
    for (const Alarm& a : items) if (const int n = named(a.text, part); n && n >= best) { if (n > best) pick.clear(); best = n; pick.push_back(a); }
    std::vector<Clock> old = clocks(part);
    if (!instead && !days && w.ok && !w.plus) old.erase(std::remove_if(old.begin(), old.end(), [&](const Clock& c) { return c.to || (w.hour % 12) * 60 + w.minute == c.at && (!c.half || (w.hour > 12 ? 2 : w.half) == c.half); }), old.end());  // 새 시각은 뺀다
    if (!old.empty()) {
        std::vector<Alarm> at; for (const Alarm& a : pick.empty() ? items : pick) if (std::any_of(old.begin(), old.end(), [&](const Clock& c) { return sameClock(c, (a.due ? a.due : a.at) % kDay); })) at.push_back(a);
        if (!at.empty()) pick = at; else if (pick.empty()) { if (instead) return std::nullopt; return Edit{"그런 알림을 찾지 못해서 바꾸지 않았어. `/alarm`으로 목록을 봐 줘.", {}}; }  // "7시 말고 8시에 알려 줘"는 고쳐 말한 새 부탁일 수 있다
    }
    if (pick.empty()) {
        static const std::regex pointer("^(?:아|아니|음|야|그럼|미안|그|이|저|그거|그건|그걸|그게|이거|이건|이걸|거|것|걸|아까|방금|조금|전|좀|전에|맞춘|맞춰|만든|둔|준|해|한|그알림|시간|시각|시간을|시각을|내|마지막)$");
        std::string named_; size_t head = instead ? part.size() : 0; if (!instead) for (const char* k : {"알림", "알람"}) if (const size_t p = part.rfind(k); p != std::string::npos) head = (std::max)(head, p);  // "세탁기 알림"의 앞말
        for (const std::string& x : alarmWords(clockWords(part.substr(0, head)))) if (x.find(':') == std::string::npos && !std::regex_match(x, pointer) && !dayWord(x, now, 0, now) && !hasAny(x, {"오늘", "내일", "오전", "오후", "요일", "매일"})) named_ = x;
        if (named_.empty() && !instead && !content && s.text != "알림" && textSaid(s.text, in) && std::none_of(items.begin(), items.end(), [&](const Alarm& a) { return a.text == memoryLine(s.text); })) named_ = s.text;  // "세탁기 확인 11시로 바꿔 줘"
        if (!named_.empty() && !(instead && days && (verb || redo(in)))) { if (instead) return std::nullopt; return Edit{"그런 알림을 찾지 못해서 바꾸지 않았어. `/alarm`으로 목록을 봐 줘.", {}}; }
        if (made != items.end()) pick = {*made}; else pick = items;
    }

    Edit e;
    for (const Alarm& a : pick) {
        Alarm to = a; std::string no; const bool text = fresh(a.text);
        if (text) { to.text = memoryLine(s.text); to.ja = usableJa(s.ja); if (to.text.size() > kMaxTextBytes) no = "알릴 말이 너무 길어서 알림을 바꾸지 않았어."; }
        if (no.empty() && days && !text) no = movedDay(a, w, in, now, to);
        else if (no.empty() && w.ok && (!text || whenSaid(w, in))) no = moved(a, w, in, now, to);
        else if (no.empty() && !w.ok && !text) no = "무엇으로 바꿀지 몰라서 알림을 바꾸지 않았어. 새 시각이나 알릴 말을 같이 말해 줘.";
        if (no.empty() && to.due == a.due && to.repeat == a.repeat && to.text == a.text) no = "그 알림은 이미 그렇게 맞춰져 있어.";
        if (no.empty()) e.to.emplace_back(a, to); else if (e.no.empty()) e.no = no;
    }
    return e;
}

}  // namespace alarms
