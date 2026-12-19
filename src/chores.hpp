#pragma once
// 매일 할 일 챙기기(Issue #139 §4-3)의 말: 물을 글 만들기, "약 먹었어"가 어느 할 일을 했다는 말인지, "오늘 할 일"을 묻는 말인지. 글만 다루고 모델을 부르지 않는다.
// 저장과 다시 묻기는 alarmstore.hpp 다. 하지 않은 일을 했다고 적지 않으려고, 문장 전체가 아는 말로만 되어 있을 때만 알아듣는다. 나머지는 대화로 간다.
// shortcut: 아는 말끝과 군말만 안다. 자주 쓰는 말이 빠지면 여기에 더한다(늘 단추로도 답할 수 있다)
#include "tasks.hpp"

namespace chores {

using alarms::hangul; using alarms::syllable; using Words = std::vector<std::string>;

// "먹" → "먹었", "마시" → "마셨", "걷" → "걷었·걸었". 맞는 것 하나를 고르지 않고 될 수 있는 꼴을 모두 준다
inline Words past(const std::string& stem) {
    Words out; if (stem.size() < 3) return out;
    const std::string head = stem.substr(0, stem.size() - 3); const int c = hangul(stem, stem.size() - 3); if (c < 0) return out;
    const int l = c / 588, v = c % 588 / 28, f = c % 28;  // 첫소리, 가운뎃소리, 받침. ㅆ 받침 20
    enum { A = 0, AE = 1, YAE = 3, EO = 4, E = 5, YEO = 6, O = 8, WA = 9, WAE = 10, OE = 11, U = 13, WEO = 14, EU = 18, I = 20 };
    auto put = [&](const std::string& h, int l2, int v2, int f2) { out.push_back(h + syllable(l2 * 588 + v2 * 28 + f2)); };
    auto tail = [&](const std::string& h) { put(h, 11, A, 20); put(h, 11, EO, 20); };  // 았·었
    if (f) {
        tail(stem);
        if (f == 7) tail(head + syllable(c - f + 8));                                      // 걷 → 걸었
        if (f == 17) { put(head + syllable(c - f), 11, WEO, 20); put(head + syllable(c - f), 11, WA, 20); }  // 눕 → 누웠
        if (f == 19) tail(head + syllable(c - f));                                         // 짓 → 지었
        return out;
    }
    if (l == 18 && v == A) { put(head, 18, AE, 20); return out; }                           // 하 → 했
    if (v == A || v == AE || v == EO || v == E || v == YEO || v == YAE) put(head, l, v, 20);
    if (v == I) put(head, l, YEO, 20);
    if (v == O) put(head, l, WA, 20);
    if (v == U) put(head, l, WEO, 20);
    if (v == OE) put(head, l, WAE, 20);
    if (v == EU) {
        put(head, l, EO, 20); put(head, l, A, 20);
        if (l == 5 && head.size() >= 3) if (const int p = hangul(head, head.size() - 3); p >= 0 && p % 28 == 0) { const std::string h = head.substr(0, head.size() - 3) + syllable(p + 8); put(h, 5, A, 20); put(h, 5, EO, 20); }  // 바르 → 발랐
    }
    if (v != A && v != AE && v != EO && v != E) tail(stem);
    return out;
}
inline std::string noun(const std::string& stem) {  // "먹" → "먹음", "하" → "함"
    const int c = stem.size() < 3 ? -1 : hangul(stem, stem.size() - 3);
    return c < 0 ? std::string() : c % 28 ? stem + "음" : stem.substr(0, stem.size() - 3) + syllable(c + 16);
}

// 물을 말에서 "확인", "챙기기"처럼 시키는 말을 뗀다: "약 먹었는지 확인" → "약 먹었는지"
inline std::string plain(std::string text) {
    for (bool cut = true; cut;) {
        cut = false;
        for (const char* k : {" 확인", " 확인하기", " 체크", " 체크하기", " 물어보기", " 묻기", " 챙기기"}) if (pc::endsWith(text, k)) { text = alarms::trim(text.substr(0, text.size() - std::strlen(k))); cut = true; }
    }
    return text;
}
inline bool pastTail(const std::string& s, const std::string& tail) { return pc::endsWith(s, tail) && s.size() >= tail.size() + 3 && alarms::pastAt(s, s.size() - tail.size() - 3); }
inline std::string question(const std::string& text) { return pastTail(text, "는지") ? text.substr(0, text.size() - 6) + "어?" : text + ", 했어?"; }

inline const Words& filler() {  // 뜻을 바꾸지 않는 군말. "안·못·아직·어제"와 다른 사람은 없다
    static const Words w = {"응", "어", "네", "넵", "예", "그래", "ㅇㅇ", "나", "난", "나는", "내가", "나도", "오늘", "오늘은", "방금", "지금", "아까", "벌써", "이미", "이제", "좀", "다", "잘", "꼭", "챙겨", "드디어", "고마워", "땡큐"};
    return w;
}
// 할 일의 글에서 "무엇을"에 해당하는 이름을 고른다(PR #148 R1-1). "저녁 약 먹기"의 "저녁"이나 "밥 먹고 약 먹기"의 "밥"은 언제 하는지를 말할 뿐이라, 그 말만으로는 이 일을 했다고 보지 않는다
struct What { std::string name; Words also; bool none = false; };  // name: 움직이는 말 바로 앞의 이름. also: 함께 말해야 하는 이름("약이랑 영양제"의 "약이랑"). none: 때를 말하는 이름뿐이다
inline bool timeWord(const std::string& w) {
    static const Words t = {"아침", "점심", "저녁", "밤", "낮", "새벽", "오전", "오후", "밥", "식사", "식후", "식전", "공복", "오늘", "매일"};
    return std::find(t.begin(), t.end(), w) != t.end();
}
inline std::string without(const std::string& w, std::initializer_list<const char*> tails) { for (const char* t : tails) if (w.size() > std::strlen(t) && pc::endsWith(w, t)) return w.substr(0, w.size() - std::strlen(t)); return w; }
inline What whatOf(const Words& names) {
    auto joined = [](const std::string& w) { const std::string n = without(w, {",", "이랑", "랑", "하고", "와", "과"}); return n == w || timeWord(n) ? std::string() : n; };  // "식사하고"는 때다
    size_t from = 0;
    for (size_t i = 0; i < names.size(); ++i) for (const char* k : {"고", "후", "뒤", "전", "후에", "뒤에", "전에", "나서"}) if (pc::endsWith(names[i], k) && joined(names[i]).empty()) from = i + 1;  // "밥 먹고", "자기 전에"까지는 때다
    What out;
    for (size_t i = from; i < names.size(); ++i) {
        if (timeWord(names[i]) || without(names[i], {"에", "에서", "마다"}) != names[i]) continue;
        if (!out.name.empty() && !joined(out.name).empty()) out.also.push_back(joined(out.name));
        out.name = names[i];
    }
    out.none = out.name.empty();
    if (out.none && !names.empty()) { out.name = names.back(); out.also.assign(names.begin(), names.end() - 1); }  // 때뿐이면("저녁 먹기") 모두 말해야 한다
    return out;
}

// in 이 text 를 했다는 말인가. 0 아니다, 1 했다는 말인데 무엇인지 말하지 않았다("했어", "응 먹었어"), 2 그 일을 말했다("약 먹었어")
inline int saidDone(const std::string& input, const std::string& text) {
    if (input.find('?') != std::string::npos) return 0;
    std::string s = pc::squash(input);
    for (const char* k : {".", "!", "~", ",", "ㅎ", "ㅋ", "ㅠ", "^"}) for (size_t p; (p = s.find(k)) != std::string::npos;) s.erase(p, std::strlen(k));
    // 할 일의 글을 이름과 움직이는 말로 나눈다: "재활용 쓰레기 버리기" → {재활용, 쓰레기}, "버렸"
    Words names, own; std::string last;
    { std::string cur; for (const char c : plain(text) + " ") { if (c != ' ') { cur += c; continue; } if (!cur.empty()) names.push_back(pc::lowerAscii(cur)); cur.clear(); } }
    if (names.empty()) return 0;
    last = names.back();
    const std::string stem = last != "일기" && last.size() > 3 && pc::endsWith(last, "기") ? last.substr(0, last.size() - 3) : std::string();
    const std::string act = stem.size() > 3 && pc::endsWith(stem, "하") ? stem.substr(0, stem.size() - 3) : std::string();  // "운동하기"의 "운동"
    const Words verb = past(stem);
    bool bareName = false;  // 글이 이름뿐이다("약", "스트레칭")
    if (pastTail(last, "는지")) { own.push_back(last.substr(0, last.size() - 6)); names.pop_back(); }
    else if (!verb.empty()) { own = verb; own.push_back("\1" + noun(stem)); names.pop_back(); }
    else { own = {"먹었", "마셨", "다녀왔"}; bareName = true; }
    What what = whatOf(names);
    if (!act.empty() && what.none) what = {};  // "저녁 운동하기", "약 먹고 운동하기"는 "운동했어"로 안다
    static const Words josa = {"", "은", "는", "을", "를", "도"};
    Words said = filler(), after = filler();  // after: 이름과 움직이는 말 사이에 올 수 있는 말
    auto allow = [](Words& to, const std::string& n) { for (const std::string& j : josa) to.push_back(n + j); };
    bool past_ = false;
    for (const std::string& n : names) { const std::string w = without(n, {","}); allow(said, w); if (past_) allow(after, w); past_ = past_ || n == what.name; }
    for (const std::string& n : what.also) allow(said, n);
    const std::string key = without(what.name, {","});
    // 움직이는 말 앞의 글이 이 할 일을 가리키는가. 0 모르는 말이 있다, 1 아무 이름도 없다, 2 가리킨다
    auto points = [&](std::string head, bool needAct) {
        if (!act.empty() && needAct) {  // "영어 공부를 다" 에서 "공부를 다"를 뗀다
            size_t cut = std::string::npos;
            for (size_t p = head.find(act); p != std::string::npos; p = head.find(act, p + 1)) for (const std::string& j : josa) if (head.compare(p + act.size(), j.size(), j) == 0 && pc::madeOf(head.substr(p + act.size() + j.size()), filler())) cut = p;
            if (cut == std::string::npos) return pc::madeOf(head, filler()) ? 1 : 0;
            head.resize(cut);
        }
        if (!pc::madeOf(head, said)) return 0;
        if (key.empty()) return 2;
        if (pc::madeOf(head, filler())) return 1;
        for (const std::string& n : what.also) if (head.find(n) == std::string::npos) return 0;
        for (size_t p = head.find(key); p != std::string::npos; p = head.find(key, p + 1)) for (const std::string& j : josa) if (head.compare(p + key.size(), j.size(), j) == 0 && pc::madeOf(head.substr(p + key.size() + j.size()), after)) return 2;
        return 0;
    };
    static const Words ends = {"어", "어요", "어용", "다", "음", "습니다", "지", "지요", "죠", "네", "네요", "당"};
    Words forms = own; for (const char* k : {"했", "끝냈", "마쳤", "\1함", "\1완료", "\1끝"}) forms.push_back(k);
    int best = 0;
    for (size_t i = 0; i < forms.size(); ++i) {
        const bool done = forms[i][0] == '\1', mine = i < own.size(); std::string f = done ? forms[i].substr(1) : forms[i];
        if (!act.empty() && mine && f.size() > act.size()) f = f.substr(act.size());  // "운동했" → "했": "운동을 다 했어"
        if (f.empty()) continue;
        for (size_t p = s.find(f); p != std::string::npos; p = s.find(f, p + 1)) {
            const std::string head = s.substr(0, p), rest = s.substr(p + f.size());
            bool ok = done && pc::madeOf(rest, filler());
            for (const std::string& e : ends) ok = ok || (!done && rest.compare(0, e.size(), e) == 0 && pc::madeOf(rest.substr(e.size()), filler()));
            if (!ok) continue;
            int n = 0;
            if (mine || bareName || !act.empty()) n = points(head, true);
            if (!bareName && pc::endsWith(head, last)) n = (std::max)(n, points(head.substr(0, head.size() - last.size()), false) == 0 ? 0 : 2);  // "약 먹기 했어", "씻기 완료"
            if (!mine && !n && pc::madeOf(head, filler())) n = 1;  // "빨래 했어"는 "빨래 널기"가 아니다. 이름 없는 "다 했어"만 1
            best = (std::max)(best, n);
        }
    }
    return best;
}

// "오늘 할 일 뭐 남았어?": 문장 전체가 오늘 할 일을 묻는 말인가
inline bool asksToday(const std::string& input) {
    std::string s = pc::squash(input);
    while (!s.empty() && std::strchr("?!.~", s.back())) s.pop_back();
    auto any = [&](std::initializer_list<const char*> ks) { for (const char* k : ks) if (s.find(k) != std::string::npos) return true; return false; };
    static const Words w = {"오늘", "의", "남은", "해야할", "할일", "챙길거", "챙길것", "챙길일", "은", "는", "이", "가", "을", "를", "뭐", "뭐가", "뭐야", "뭐지", "남았어", "남았지", "남았나", "남아있어", "있어", "있지", "있나",
                            "보여줘", "보여줄래", "알려줘", "알려줄래", "말해줘", "확인해줘", "목록", "리스트", "다했어", "다했나", "다끝냈어", "몇개", "몇개야", "좀", "요"};
    return any({"할일", "챙길거", "챙길것", "챙길일"}) && any({"오늘", "뭐", "목록", "남"}) && pc::madeOf(s, w);
}

}  // namespace chores
