#pragma once
// 비서 실전 시험(Issue #175)을 멈추는 규칙. 값만 받아 가르고, 화면과 입력을 직접 보지 않는다.
#include <string>

namespace stops {

// 답 대신 온 오류 글이 공급자나 연결의 탓인가(앱의 실패와 나눈다). 글은 src/chatgpt.hpp 의 reasonText 와 src/chat.hpp 의 것이다
inline bool linkError(const std::string& t) {
    for (const char* k : {"인증 만료", "연결 실패", "시간 초과", "한도", "요청이 거절됐어", "거절(", "응답 생성 실패", "응답이 끝까지", "완료 신호", "응답 글이 비어", "이 경로를 지금", "ChatGPT 연결 처리 중", "먼저 캐릭터를 골라"}) if (t.find(k) != std::string::npos) return true;
    return false;
}

struct Limits {
    static constexpr long kPerAsk = 5;  // 부탁 하나가 쓸 수 있는 호출. 이만큼 남지 않으면 새 부탁을 시작하지 않는다
    long budget = 0;
    void start(long now) { first_ = now_ = now; }
    void used(long now) { if (now > now_) now_ = now; }
    long spent() const { return now_ - first_; }
    std::string before() const { return spent() + kPerAsk > budget ? "호출 상한에 닿았어" : std::string(); }
    // 부탁을 하는 동안 자주 본다. hands: 사람이 만진 수. 한 번 생긴 까닭은 남아 새 부탁을 시작하지 않는다
    std::string why(long long hands, bool locked, bool alive) { if (last_.empty()) last_ = hands > 0 ? "사람이 마우스나 키보드를 만졌어" : locked ? "화면이 잠겼어" : !alive ? "앱이 꺼졌어" : ""; return last_; }
    void fail(const std::string& why) { if (last_.empty()) last_ = why; }
    std::string last() const { return last_; }
private:
    long first_ = 0, now_ = 0; std::string last_;
};

}  // namespace stops
