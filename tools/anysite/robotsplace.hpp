#pragma once
// 한 주소의 robots 판정 둘을 같은 robots.txt 로 함께 낸다(Issue #144 v8 §5-2, §3-3).
//   받기: 1겹의 쿠키 없는 받기(fetch.hpp). suzune·"*" 무리와 사용자가 시킨 AI 이름 무리를 본다
//   가는 곳: 열기만 / 처음 한 번 묻기 / 그냥 됨(safe.hpp 의 Gate, PR #145 와 같은 판정). 검색·학습 로봇만 막은 곳도 묻기다
// 앞의 "허용"만 보고 가는 곳까지 됨으로 적은 일이 있어(PR #146 댓글 7867640935) 둘을 한 줄에 낸다
// 1겹 받기는 fetch(주소, 허락)로만 한다(v9): §5-2 판정을 거치지 않는 받기를 두지 않는다
#include "fetch.hpp"
#include "safe.hpp"

namespace web {

struct Both { std::string fetch; site::Verdict place; };
class RobotsBoth {
public:
    site::Gate gate;  // 시험은 inner 를 바꿔 가짜 서버를 쓴다
    explicit RobotsBoth(Policy p) : p_(std::move(p)) {
        gate.robotsOf = [this](const site::Url& s) {
            Url u; if (!parseUrl(s.scheme + "://" + s.host + ":" + std::to_string(s.port) + "/", u)) return std::string();
            robots_.allows(u, p_, Clock::now() + std::chrono::milliseconds(p_.pageMs));
            return robots_.text(u);
        };
    }
    RobotsBoth(const RobotsBoth&) = delete;
    RobotsBoth& operator=(const RobotsBoth&) = delete;
    Both judge(const std::string& url) {
        Both b; b.place = gate.see(url);
        // 가지 않거나 목록으로 열기만 하는 곳은 받지 않으므로 robots.txt 도 받으러 가지 않는다
        if (b.place.place == site::Place::Never || (b.place.place == site::Place::OpenOnly && b.place.why != "로봇 안내")) { b.fetch = "가는 곳 규칙: " + b.place.why; return b; }
        Url u; b.fetch = parseUrl(url, u) ? robots_.allows(u, p_, Clock::now() + std::chrono::milliseconds(p_.pageMs)) : "주소 형식이 이상함";
        return b;
    }
    // 1겹 받기(v9 §3-3). 받기 전에, 넘겨받는 곳마다 §5-2 를 본다. 처음 한 번 묻는 곳은 allowed(사용자가 이번 일에 허락함)일 때 그 사이트만 받는다
    Fetched fetch(const std::string& url, bool allowed) {
        const std::string mine = site::siteOf(site::parse(url).host); const bool had = gate.agreed.count(mine) != 0;
        if (allowed) gate.agreed.insert(mine);
        auto stop = [&](const std::string& at) -> std::string {
            const site::Verdict v = gate.see(at); if (v.place == site::Place::Normal) return "";
            return v.place == site::Place::Ask ? "처음 한 번 묻는 곳: 허락 없음" : "가는 곳 규칙: " + v.why;
        };
        const Fetched f = web::fetch(url, p_, robots_, [&](const Url& u) { return stop(origin(u) + u.path); });  // 첫 주소도 follow 가 받기 전에 본다
        if (allowed && !had) gate.agreed.erase(mine);  // 허락은 이 받기 한 번에만
        return f;
    }
private:
    Policy p_; Robots robots_;
};
inline const char* placeWord(site::Place p) {
    switch (p) {
        case site::Place::Normal: return "그냥 됨";
        case site::Place::Ask: return "처음 한 번 묻기";
        case site::Place::OpenOnly: return "열기만";
        case site::Place::Never: return "가지 않음";
    }
    return "?";
}

}  // namespace web
