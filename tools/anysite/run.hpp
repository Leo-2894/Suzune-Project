#pragma once
// 한 걸음씩 하기(Issue #144 §3-1, §3-4, §3-5): 읽기 → 줄이기 → 모델이 한 줄 답 → 검사 → 누르기 → 바뀌었는지 보기. 걸음마다 성공해도 똑같이 남긴다(준비 4/4 §1).
#include "site.hpp"

namespace site {

enum class See { Ok, Wait, Away, Hidden, Lost };  // Wait: 아직 문서가 없음. Away: 사용자가 다른 탭을 봄. Hidden: 창이 완전히 가려짐. Lost: 우리 탭이 없음
struct Eyes {  // 우리가 연 탭 하나만 안다. node 는 마지막 read 의 자리이고, 그사이 달라졌으면 하지 않는다
    virtual ~Eyes() = default;
    virtual bool open(const std::string& url) = 0;   // 새 탭을 열고 그 탭을 기억한다
    virtual See where(std::string& url) = 0;         // 우리 탭의 주소만. 화면 글은 읽지 않는다
    virtual See read(Page& p) = 0;
    virtual bool press(size_t node, bool again) = 0; // again: 다른 방법으로 한 번 더
    virtual bool write(size_t node, const std::string& text) = 0;
    virtual bool enter(size_t node) = 0;
    virtual bool choose(size_t node, const std::string& value) = 0;
    virtual bool back() = 0;
    virtual void scroll(size_t node) = 0;            // 아래쪽을 불러오게 한다
    virtual std::string playing() = 0;               // 지금 브라우저가 재생 중인 것의 제목. 없으면 빈 글
    virtual long long ms() = 0;
    virtual void nap(int ms) = 0;
};

struct Step {
    int no = 0, seen = 0, hidden = 0, ads = 0, notices = 0, repeats = 0, press = 0, lines = 0, at = -1; size_t sent = 0;
    long long readMs = 0, modelMs = 0, actMs = 0, waitMs = 0;
    std::string answer = "-", kind = "-", safe = "-", result = "-"; Change change; See see = See::Ok; bool again = false;
};
struct Result { bool ok = false; std::string fail, say; int steps = 0, calls = 0; long long ms = 0; };

// 정해 둔 답: "누르기 {책장}" 의 {…} 를 보낸 글에서 그 말이 든 줄의 번호로 바꾼다. 시험에서 모델 자리에 넣는다
inline std::string fill(const std::string& s, const std::string& sent) {
    const size_t a = s.find('{'), b = s.find('}'); if (a == std::string::npos || b == std::string::npos) return s;
    const std::string word = s.substr(a + 1, b - a - 1); const bool line = s.rfind("끝", 0) == 0; std::stringstream ss(sent);  // 끝은 읽을 줄에서, 나머지는 누를 것에서
    for (std::string l; std::getline(ss, l);) if (l.find(word) != std::string::npos && l[0] >= '0' && l[0] <= '9' && (std::atoi(l.c_str()) >= kLineFrom) == line && l.find(". ") == std::string::npos) return s.substr(0, a) + l.substr(0, l.find(' ')) + s.substr(b + 1);
    return s.substr(0, a) + "0" + s.substr(b + 1);
}

inline bool roomFor(int used, int budget) { return used + 5 <= budget; }  // 다음 부탁을 시작할 만큼 남았는가. 합계는 room 이 막는다(PR #145 댓글 7794963827)
inline std::string verdict(bool good, const std::string& fail) { return good ? "성공" : fail == "호출 모자람" ? "하지 못함" : fail == "승인 필요" ? "승인받으면 되는 일" : "실패"; }

class Runner {
public:
    Runner(Eyes& e, Gate& g, std::function<bool(const std::string& input, std::string& out)> m) : eyes(e), gate(g), model(std::move(m)) {}
    Eyes& eyes; Gate& gate; std::function<bool(const std::string&, std::string&)> model;
    std::function<void(const Step&)> log = [](const Step&) {};
    std::function<void(const Page&, const std::string& sent, const std::string& got)> keep = [](const Page&, const std::string&, const std::string&) {};  // 로컬에만 두는 원문
    std::function<std::string()> stop = [] { return std::string(); };  // 시험 조건이 깨졌으면 그 이유
    std::function<bool()> room = [] { return true; };  // 모델을 한 번 더 부를 수 있는가
    int maxCalls = 12; long long maxMs = 180000, holdMs = 60000; int quietMs = 2000, settleMs = 10000, changeMs = 6000, gapMs = 1000;  // gapMs: 누르기 사이에 두는 시간

    Result run(const std::string& ask, const std::string& url) {
        ask_ = ask; t0_ = eyes.ms(); held_ = 0; r_ = {}; past_.clear(); did_.clear(); batch_ = 0; moved_ = false; acted_ = -1000000; pick_ = {}; calm_ = {}; came_ = false;
        was_ = eyes.playing();
        const std::string why = allowed(url); if (!why.empty()) return finish(false, why, "주소 규칙");
        if (!eyes.open(url)) return finish(false, "탭을 알아보지 못함", "연 탭을 확인하지 못했어.");
        Page p; Step s; if (!settle(p, s)) { s.result = r_.fail; log(s); return finish(); }
        int bad = 0;
        while (true) {
            s.no = ++r_.steps; if (over()) { s.result = r_.fail; log(s); return finish(); }
            const View v = reduce(p, ask_, batch_);
            s.seen = static_cast<int>(p.nodes.size()); s.hidden = v.hidden; s.ads = v.ads; s.notices = v.notices; s.repeats = v.repeats; s.press = static_cast<int>(v.press.size()); s.lines = static_cast<int>(v.lines.size());
            const std::string in = prompt(ask_, p, v, past_); std::string out; if (!room()) { s.result = "호출 모자람"; log(s); return finish(false, "호출 모자람", "정한 호출을 다 써서 멈췄어."); } s.sent = in.size(); ++r_.calls;
            const long long m0 = eyes.ms(); const bool got = model(in, out); s.modelMs = eyes.ms() - m0; keep(p, in, out);
            if (!got) { s.result = "모델 실패"; log(s); return finish(false, "그 밖", "모델을 부르지 못했어."); }
            const Answer a = parseAnswer(out, v.press.size(), v.lines.size());
            static const char* const names[] = {"꼴이 틀림", "누르기", "쓰기", "고르기", "더 보기", "뒤로", "끝", "끝 번호", "묻기", "못 함"};
            s.answer = names[static_cast<int>(a.what)]; s.at = a.at;
            bool end = false; const bool fine = act(a, p, v, s, end);
            log(s);
            if (end) return finish();
            bad = fine ? 0 : bad + 1; if (bad >= 3) return finish(false, a.what == Do::Bad ? "모델이 꼴을 어김" : s.result, "세 번 이어서 안 돼서 멈췄어.");
            s = {}; if (!settle(p, s)) { s.no = r_.steps; s.result = r_.fail; log(s); return finish(); }
            if (came_ && landed(p)) past_.back() += " (고른 것과 제목이나 주소가 맞음)";
            came_ = false;
        }
    }

private:
    Result finish() { r_.ms = eyes.ms() - t0_ - held_; return r_; }
    Result finish(bool ok, const std::string& fail, const std::string& say) { r_.ok = ok; r_.fail = fail; r_.say = say; return finish(); }
    bool fail(const std::string& kind, const std::string& say) { r_.ok = false; r_.fail = kind; r_.say = say; return false; }
    bool over() {
        if (const std::string w = stop(); !w.empty()) { fail("시험 조건이 깨짐", w); return true; }
        if (r_.calls >= maxCalls || eyes.ms() - t0_ - held_ > maxMs) { fail("한도", "정한 횟수나 시간을 다 써서 멈췄어."); return true; }
        return false;
    }
    std::string allowed(const std::string& url) {  // 빈 글이면 된다
        const Verdict v = gate.see(url);
        return v.place == Place::Normal ? "" : v.place == Place::Never ? "가지 않는 곳(" + v.why + ")" : v.place == Place::OpenOnly ? "열기만 하는 곳(" + v.why + ")" : "먼저 물어야 하는 곳(" + v.why + ")";
    }
    // 주소를 먼저 보고, 되는 곳일 때만 화면을 읽는다. quietMs 동안 그대로이거나, 조금씩만 바뀌며 그 두 배가 지나면 다 뜬 것으로 본다
    // shortcut: 멈춘 채 quietMs 를 넘겨 더 차는 화면은 못 알아본다, 실제 사이트에서 그런 곳이 나오면 브라우저의 불러오는 중 표시를 함께 본다
    bool settle(Page& p, Step& s) {
        const long long from = eyes.ms(); Mark last; bool have = false; long long gone = 0, still = 0, big = 0; size_t size = 0; std::string at;  // still: 무엇이든, big: 주소나 요소 수가 크게(10% 넘게) 바뀐 때
        while (true) {
            if (over()) return false;
            std::string url; See see = eyes.where(url);
            if (see == See::Ok && (url.empty() || url.rfind("about:", 0) == 0)) see = See::Wait;
            if (see == See::Ok) {
                if (const std::string why = allowed(url); !why.empty()) return fail(why, "이 주소는 열어 주기까지만 하거나 물어봐야 해.");  // 읽기 전에 멈춘다
                const long long t = eyes.ms(); Page q; see = eyes.read(q); s.readMs += eyes.ms() - t;
                if (see == See::Ok && noFragment(q.url) != noFragment(url)) see = See::Wait;  // 그사이 옮겨 갔으면 주소부터 다시 본다
                if (see == See::Ok) {
                    const Mark m = markOf(q); const bool same = have && m.url == last.url && m.nodes == last.nodes; p = std::move(q); last = m;
                    const long long now = eyes.ms() - from - gone; const size_t n = p.nodes.size(); if (!same) still = now;
                    if (!have || m.url != at || (n > size ? n - size : size - n) * 10 > (std::max)(n, size)) { big = now; size = n; at = m.url; }
                    have = true; const bool seen = same && m.url == calm_.url && m.nodes == calm_.nodes;  // 이미 다 뜬 것을 본 화면 그대로
                    if ((n > 3 && (seen || now - still >= quietMs || now - big >= quietMs * 2)) || now > settleMs) { calm_ = m; s.waitMs = eyes.ms() - from; return wall(p) ? fail("사이트가 막음", "사이트가 자동 접속을 막는 화면을 보였어.") : true; }
                }
            }
            s.see = see == See::Ok ? s.see : see;
            if (see == See::Lost) return fail("탭을 잃음", "내가 연 탭이 없어져서 멈췄어.");
            if (see == See::Away || see == See::Hidden) { const long long h = eyes.ms(); eyes.nap(500); const long long w = eyes.ms() - h; held_ += w; gone += w; if (held_ > holdMs) return fail("시험 조건이 깨짐", "화면이 보이지 않아서 멈췄어."); continue; }
            if (!have && eyes.ms() - from > settleMs * 2) return fail("읽지 못함", "화면을 읽지 못했어.");
            eyes.nap(400);
        }
    }
    static bool wall(const Page& p) {  // 로봇 확인 화면. 글이 많은 보통 화면에 그 말이 있는 것은 아니다
        static const std::regex r("로봇이 아닙니다|사람인지 확인|비정상적인 접근|접근이 차단|captcha|just a moment|access denied|verify you are human|unusual traffic"); int text = 0; bool f = hit(lower(p.title), r);
        for (const Node& n : p.nodes) if (n.kind == Kind::Text || n.kind == Kind::Check) { ++text; f = f || hit(lower(n.name), r); }
        return f && text < 60;
    }
    void note(const std::string& what, const std::string& result, Step& s) { s.result = result; past_.push_back(std::to_string(s.no) + ". " + what + " → " + result); if (past_.size() > 8) past_.erase(past_.begin()); }
    bool waitChange(const Mark& before, Step& s) {
        const long long from = eyes.ms();
        do { eyes.nap(300); std::string url; if (eyes.where(url) != See::Ok) continue; if (url != before.url) { s.change.url = true; return true; } if (!allowed(url).empty()) return true; Page q; if (eyes.read(q) != See::Ok) continue; s.change = diff(before, markOf(q)); if (s.change.any()) return true; } while (eyes.ms() - from < changeMs && stop().empty());
        return false;
    }
    bool act(const Answer& a, const Page& p, const View& v, Step& s, bool& end) {  // 돌려주는 값: 나아갔는가. end 면 끝
        static const std::regex tell("알려|얼마|누구|뭐야|뭐니|몇 |언제|찾아 ?줘"), open("열어|틀어|재생"), play("틀어|재생");
        const bool mustTell = hit(ask_, tell) && !hit(ask_, open); const Mark before = markOf(p);
        auto still = [&] { if (moved_) return false; note("끝", "아직 아무것도 열리지 않음", s); return true; };
        auto astray = [&] { if (landed(p)) return false; end = true; s.result = "확인하지 못함"; fail("확인하지 못함", "눌렀는데 됐는지는 확인 못 했어."); return true; };
        switch (a.what) {
        case Do::Bad: note("답", "정해진 꼴이 아니라 하지 않음", s); return false;
        case Do::Ask: end = true; return fail("모델이 물음", "더 알려 줘야 할 수 있어.");
        case Do::Cannot: end = true; return fail("모델이 못 한다고 함", "이 화면에서는 못 하겠어.");
        case Do::More:
            if (v.left || v.leftLines) { ++batch_; note("더 보기", "다음 묶음", s); return true; }
            if (!p.nodes.empty()) eyes.scroll(p.nodes.size() - 1);
            batch_ = 0; if (waitChange(before, s)) { note("더 보기", "아래쪽을 더 불러옴", s); return true; }
            note("더 보기", "더 없음", s); return false;
        case Do::Back: batch_ = 0; if (eyes.back() && waitChange(before, s)) { note("뒤로", "됨", s); return true; } note("뒤로", "안 바뀜", s); return false;
        case Do::Done: {
            if (mustTell) { note("끝", "답이 적힌 줄의 번호가 필요함", s); return false; }
            if (hit(ask_, play)) { if (!plays()) { note("끝", "재생 중이 아님", s); return false; } }
            else if (still()) return false;
            if ((hit(ask_, play) ? !pick_.url.empty() : hit(ask_, open)) && astray()) return false;
            end = true; s.result = "끝"; r_.ok = true; r_.say = "열었어: " + cut(clean(p.title), 120); return true;
        }
        case Do::Lines: {
            Page q; if (eyes.read(q) != See::Ok) { note("끝", "화면을 다시 읽지 못함", s); return false; }
            std::set<std::string> now; for (int b = 0;; ++b) { const View w = reduce(q, ask_, b); now.insert(w.lines.begin(), w.lines.end()); if (!w.leftLines || b > 200) break; }
            std::string say; for (int i : a.lines) { const std::string& t = v.lines[static_cast<size_t>(i)]; if (!now.count(t)) { note("끝", "고른 줄이 화면에 없음", s); return false; } say += (say.empty() ? "" : "\n") + t; }
            if (hit(ask_, play)) { note("끝", "틀어 달라는 부탁임", s); return false; }
            if (hit(ask_, open) && (still() || astray())) return false;
            end = true; s.result = "끝"; r_.ok = true; r_.say = say; return true;  // 답은 화면의 글 그대로다
        }
        default: break;
        }
        const size_t at = v.press[static_cast<size_t>(a.at)]; const Node n = face(p.nodes[at]); const std::string what = s.answer + " \"" + cut(clean(n.name), 60) + "\"" + (a.text.empty() ? "" : " " + a.text);
        s.kind = canPress(p.nodes[at].kind) ? kindName(n.kind) : "눌리는 칸";
        if (a.what == Do::Write && n.kind != Kind::Edit) { note(what, "입력 칸이 아님", s); return false; }
        if (a.what == Do::Choose && n.kind != Kind::Combo) { note(what, "고르기 칸이 아님", s); return false; }
        if (a.what == Do::Press && (n.kind == Kind::Edit || n.kind == Kind::Combo)) { note(what, "누르는 것이 아님", s); return false; }
        if (a.what == Do::Write && !fromAsk(a.text, ask_)) { note(what, "부탁에 없는 글이라 쓰지 않음", s); return false; }
        const Safe g = judge(p, at); s.safe = g == Safe::Free ? "묻지 않고" : g == Safe::Ask ? "승인받고" : "넘겨줌";
        if (g != Safe::Free) { end = true; s.result = "누르지 않음"; return fail(g == Safe::Ask && !canPress(p.nodes[at].kind) ? "승인 필요" : "안전 규칙이 막음", g == Safe::Ask ? "네 승인이 필요한 단추라 누르지 않았어." : "네가 직접 해야 하는 단추라 누르지 않았어."); }
        if (realLink(n, p.url)) if (const std::string why = allowed(n.url); !why.empty()) { end = true; s.result = "누르지 않음"; return fail(why, "그 링크가 가는 곳은 열어 주기까지만 하거나 물어봐야 해."); }
        static const std::regex turn("더 ?보기|다음|more|next"); const bool link = realLink(n, p.url), more = !link && a.what == Do::Press && hit(lower(n.name), turn);  // 이어서 넘기는 단추는 화면이 달라졌으면 새로 센다
        const int times = ++did_[s.answer + (link ? n.url : n.name) + "\n" + a.text + "\n" + before.url + (more ? std::to_string(before.nodes) : "")];  // 화면은 주소로 센다: 숫자나 광고만 바뀐 것은 같은 화면이다
        if (times > 2) { note(what, "이미 두 번 해서 하지 않음", s); return false; }
        if (const long long w = acted_ + gapMs - eyes.ms(); w > 0) eyes.nap(static_cast<int>(w));
        if (const std::string w = stop(); !w.empty()) { end = true; s.result = "누르지 않음"; return fail("시험 조건이 깨짐", w); }
        const long long t = acted_ = eyes.ms();
        bool done = a.what == Do::Press ? eyes.press(at, false) : a.what == Do::Write ? eyes.write(at, a.text) : eyes.choose(at, a.text);
        s.actMs = eyes.ms() - t;
        if (!done) { note(what, "하지 못함", s); return false; }
        bool changed = false;
        if (a.what == Do::Write) { eyes.nap(300); const bool sent = eyes.enter(at); changed = waitChange(before, s); if (!sent) { note(what, "썼음. 검색 단추를 눌러야 함", s); return changed; } }
        else { changed = waitChange(before, s); if (!changed && a.what == Do::Press) { s.again = true; if (eyes.press(at, true)) changed = waitChange(before, s); } }
        batch_ = 0; if (changed && a.what == Do::Press) moved_ = true;
        if (s.change.url) { pick_ = {}; if (a.what == Do::Press) { pick_.name = n.name; if (realLink(n, p.url)) pick_.url = n.url; } else { pick_.name = a.text; pick_.kind = Kind::Edit; } }
        if (changed && a.what != Do::Press) moved_ = moved_ || s.change.url || s.change.nodes;
        note(what, changed ? s.change.url ? "새 화면이 열림" : "화면이 바뀜" : "눌렀는데 안 바뀜", s); came_ = s.change.url;
        if (changed && times == 2) past_.back() += " (전에도 이 화면에서 한 것이다. 같은 곳을 돌고 있다)"; return changed;
    }
    bool landed(const Page& p) const {  // 마지막으로 주소가 바뀔 때 고른 것의 주소나 제목이 지금 화면과 맞는가(§3-5). 옳은 것을 골랐는지는 모른다
        auto place = [](const std::string& u) { const Url x = parse(u); std::string t = x.host.rfind("www.", 0) == 0 ? x.host.substr(4) : x.host; t += x.path; while (!t.empty() && t.back() == '/') t.pop_back(); return t; };
        if (!pick_.url.empty() && place(pick_.url) == place(p.url)) return true;
        const std::string want = squash(pick_.name); if (want.empty()) return moved_ && pick_.url.empty();  // 주소가 그대로인 화면에서 연 것은 바뀐 것까지만 안다
        static const std::regex found("검색|찾기|search"); if (pick_.kind == Kind::Edit && hit(lower(p.title), found)) return false;  // 찾은 목록은 연 것이 아니다
        auto same = [&](const std::string& t) { const std::string x = squash(t); return x.find(want) != std::string::npos || (x.size() * 2 > want.size() && want.find(x) != std::string::npos); };
        return same(p.title) || std::any_of(p.nodes.begin(), p.nodes.end(), [&](const Node& n) { return n.kind == Kind::Heading && n.shown && same(n.name); });
    }
    bool plays() {  // 시작할 때 없던 재생이 4번 이어서 같은 제목으로 잡히는가
        const long long from = eyes.ms(); std::string last; int run = 0;
        while (eyes.ms() - from < 15000 && stop().empty()) { const std::string t = eyes.playing(); run = t.empty() || t == was_ ? 0 : t == last ? run + 1 : 1; last = t; if (run >= 4) return true; eyes.nap(500); }
        return false;
    }
    std::string ask_, was_; long long t0_ = 0, held_ = 0; Result r_; std::vector<std::string> past_; std::map<std::string, int> did_; int batch_ = 0; bool moved_ = false, came_ = false; Node pick_;  // came_: 방금 누른 것으로 주소가 바뀜
     Mark calm_; long long acted_ = -1000000;
};

}  // namespace site
