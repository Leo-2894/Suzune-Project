#pragma once
// 목록 읽기 2겹·3겹의 흐름(Issue #144 v8 §3-3). 창을 그리지 않는다: 확인 칸과 모델의 고르기는 넘겨받은 함수로 한다.
// 3겹의 후보는 c147c39 의 candidates() 를 부르기만 한다(0-1c 를 잴 때까지 고치지 않음).
#include <chrono>
#include <functional>
#include "recipe.hpp"

namespace site {

// no: 몇째 후보(1부터, 묻는 차례). lines: 앞 3칸의 "이름 / 값". cells: 그 3칸(이름, 값마다 종류·글·이름표). total: 후보의 광고·공지를 뺀 전체 칸 수
struct Shown { int no = 0; std::vector<std::string> lines; std::string question; std::vector<Cell> cells; int total = 0; };
struct Ask3 {
    std::function<bool(const Shown&)> confirm;      // "맞아"면 true. 시험에서는 B가 정한 정답으로 답한다
    std::function<int(const std::string&)> pick;    // 차례를 못 정할 때 모델 1회: 먼저 볼 목록 번호(1부터). 다른 수는 못 고른 것
    std::function<long long()> now;                  // ms. 확인을 기다린 시간을 따로 세는 데 쓴다
    std::function<void(const std::vector<Shown>&)> before;  // 묻기 전에 물을 후보 모두(묻는 차례). 시험 도구가 규칙에 맞는 후보를 다 세는 데 쓴다
};
// layer: 2(저장된 읽는 법) · 3(확인받음) · 0(못 읽음). waitMs: 확인을 기다린 시간(2분 상한에 넣지 않는다). opened: 화면을 열어 주기만 함
// miss2: 2겹을 쓰지 못한 까닭(맞는 꼴 없음, 값 자리 없음, 묶음 수 다름, 칸 0 또는 값 빔). 2겹으로 읽었으면 빈 글
struct Outcome { int layer = 0; List list; std::vector<std::string> said; int asked = 0, calls = 0; long long waitMs = 0; bool opened = false, saved = false; std::string miss2; };

inline const char* whatWord(What w) {
    static const char* const n[] = {"가격", "기존 가격", "다른 돈", "댓글 수", "조회 수", "추천 수", "시청자 수", "리뷰 수", "평점", "날짜", "기간", "길이", "순위", "수"};
    return n[static_cast<size_t>(w)];
}
inline Shown showOf(const List& l, const Want& w, int no) {  // 광고·공지를 뺀 앞 3칸
    Shown s; s.no = no; std::optional<What> said = w.sort;
    for (const Cell& c : l.cells) {
        if (c.ad || c.notice) continue; ++s.total; if (s.lines.size() == 3) continue;
        std::string v; for (const Value& x : c.values) v += (v.empty() ? "" : ", ") + x.text;
        s.lines.push_back(c.name + (v.empty() ? "" : " / " + v)); s.cells.push_back(c); if (!said && !c.values.empty()) said = c.values[0].what;
    }
    s.question = said ? std::string("이게 이름이랑 ") + whatWord(*said) + " 맞아?" : std::string("이게 목록 이름 맞아?");
    return s;
}
inline std::string menuOf(const std::vector<List>& ls, const std::vector<int>& at) {  // 모델에는 목록 이름과 첫 칸 이름만 보낸다
    std::string m; int no = 0;
    for (int i : at) {
        const List& l = ls[static_cast<size_t>(i)]; std::string first;
        for (const Cell& c : l.cells) if (!c.ad && !c.notice) { first = c.name; break; }
        m += std::to_string(++no) + ". " + (l.title.empty() ? std::string("이름 없는 목록") : l.title) + ": " + first + "\n";
    }
    return m;
}

// 부탁이 바라는 값(순서·조건)마다 읽는 법에 그 종류의 자리가 있나. 날짜는 기간 자리로도 된다(valueOf 와 같게)
inline bool slotsFor(const Recipe& r, const Want& w) {
    auto has = [&](What x) { return std::any_of(r.values.begin(), r.values.end(), [&](const Slot& v) { return v.what == x || (x == What::Date && v.what == What::Period); }); };
    if (w.sort && !has(*w.sort)) return false;
    return std::all_of(w.limits.begin(), w.limits.end(), [&](const Limit& l) { return has(l.what); });
}
// 1겹은 페이지를 따로 받아야 해서 여기서 다루지 않는다. userAsked: 사용자가 이번에 시킨 일인가(화면이나 웹의 글로는 확인 칸을 띄우지 않는다)
inline Outcome readScreen(const Page& p, const Today& t, const std::string& site, const std::string& screen, const Want& w, const std::vector<std::string>& find, Book& book, bool userAsked, const Ask3& ask) {
    Outcome o; const auto clock = [&] { return ask.now ? ask.now() : std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count(); };
    if (const Recipe* r = book.find(p.url, find); !r) o.miss2 = "맞는 꼴 없음";
    else if (!slotsFor(*r, w)) { o.miss2 = "값 자리 없음"; o.said.push_back("이 사이트 읽는 법에는 찾는 값의 자리가 없어"); }
    else {
        Read2 got = readWith(p, *r, t);
        if (!got.changed) { o.layer = 2; o.list = std::move(got.list); return o; }
        o.miss2 = got.why; o.said.push_back("이 사이트 모양이 바뀐 것 같아");
    }
    auto cannot = [&] { o.opened = true; o.said.push_back("이 사이트 목록은 아직 못 읽어"); return o; };
    if (!userAsked || !ask.confirm) return cannot();
    const std::vector<List> ls = readLists(p, t); const Candidates c = candidates(ls, w, find); std::vector<int> order = c.lists;
    if (c.unsure && ask.pick) {
        order = candidates(ls, w, find, 4).lists; const int k = ask.pick(menuOf(ls, order)); ++o.calls;
        if (k >= 1 && static_cast<size_t>(k) <= order.size()) std::rotate(order.begin(), order.begin() + (k - 1), order.begin() + k);
        if (order.size() > 3) order.resize(3);
    }
    std::vector<Shown> all; for (size_t i = 0; i < order.size(); ++i) all.push_back(showOf(ls[static_cast<size_t>(order[i])], w, static_cast<int>(i) + 1));
    if (ask.before) ask.before(all);
    for (size_t i = 0; i < order.size(); ++i) {
        const List& l = ls[static_cast<size_t>(order[i])]; const long long t0 = clock();
        const bool yes = ask.confirm(all[i]); o.waitMs += clock() - t0; ++o.asked;
        if (!yes) continue;
        const Recipe r = learn(p, l, site, screen, find); const Read2 self = readWith(p, r, t);
        if (!self.changed) {  // 같은 화면을 그 읽는 법으로 다시 읽어 맞을 때만 남긴다
            if (book.put(r)) o.saved = book.save(); else o.said.push_back("이 사이트는 화면 종류를 더 배우지 못했어");
        }
        o.layer = 3; o.list = l; return o;
    }
    return cannot();
}

}  // namespace site
