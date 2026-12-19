#pragma once
// 한 주소의 robots 판정 둘을 같은 robots.txt 로 함께 낸다(Issue #144 v8 §5-2, §3-3).
//   받기: 1겹의 쿠키 없는 받기(fetch.hpp). suzune·"*" 무리와 사용자가 시킨 AI 이름 무리를 본다
//   가는 곳: 열기만 / 처음 한 번 묻기 / 그냥 됨(safe.hpp 의 Gate, PR #145 와 같은 판정). 검색·학습 로봇만 막은 곳도 묻기다
// 앞의 "허용"만 보고 가는 곳까지 됨으로 적은 일이 있어(PR #146 댓글 7867640935) 둘을 한 줄에 낸다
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
