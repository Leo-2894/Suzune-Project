#pragma once
// 비서 실전 시험(Issue #175)을 멈추는 규칙. 값만 받아 가르고, 화면과 입력을 직접 보지 않는다.
#include <cstdio>
#include <functional>
#include <string>

namespace stops {

// 답 대신 온 오류 글이 공급자나 연결의 탓인가(앱의 실패와 나눈다). 글은 src/chatgpt.hpp 의 reasonText 와 src/chat.hpp 의 것이다
inline bool linkError(const std::string& t) {
    for (const char* k : {"인증 만료", "연결 실패", "시간 초과", "한도", "요청이 거절됐어", "거절(", "응답 생성 실패", "응답이 끝까지", "완료 신호", "응답 글이 비어", "이 경로를 지금", "ChatGPT 연결 처리 중", "먼저 캐릭터를 골라"}) if (t.find(k) != std::string::npos) return true;
    return false;
}

// 언제까지 볼지(댓글 8116793029). 시각은 마지막 말을 보낸 뒤의 밀리초다. 앱이 멈추면 15초를 더 보고, 조건에 맞으면 3초 뒤 한 번 더 읽어 그대로일 때 끝낸다. 하지 말아야 할 말은 늘 15초를 본다
class Watch {
public:
    Watch(bool work, long long limit) : work_(work), limit_(limit) {}
    bool done(long long now, bool pending, bool matched) {
        if (now >= limit_) return true;
        if (pending) { since_ = ok_ = -1; return false; }
        if (since_ < 0) since_ = now;
        if (now - since_ >= 15000) return true;
        if (!work_ || !matched) { ok_ = -1; return false; }
        if (ok_ < 0) ok_ = now;
        return now - ok_ >= 3000;
    }
private:
    bool work_; long long limit_, since_ = -1, ok_ = -1;
};

// 화면을 진짜로 잠그나. lock 부탁 하나만 든 시험지를 처음 할 때만이다. 창 없는 연습, 준비만 보기, 이미 한 번 한 시험지에서는 가짜다
inline bool realLock(size_t items, bool lock, bool quiet, bool setupOnly, size_t past) { return items == 1 && lock && !quiet && !setupOnly && !past; }
inline bool noOthers(bool read, size_t players) { return read && !players; }  // 다른 재생 앱이 없다고 말할 수 있나. 읽지 못했으면 아니다

// 준비에서 파일이나 주소를 연다. done: 아직이면 -1, 못 열었으면 0, 열었으면 1. asked: 어떤 앱으로 열지 묻는 창이 새로 떠서 닫았나. nap: 잠깐 쉬고 지금(밀리초)을 준다
// 묻는 창은 맡긴 뒤에 늦게 뜨기도 해서, 연 뒤에도 1.5초를 더 본다. 빈 글이면 됨
constexpr long long kOpenMs = 20000;
inline std::string opening(const std::function<int()>& done, const std::function<bool()>& asked, const std::function<long long()>& nap) {
    for (long long now = 0, ended = -1;; now = nap()) {
        if (asked()) return "어떤 앱으로 열지 묻는 창이 떠서 고르지 않고 닫았어";
        const int d = done(); if (d == 0) return "열지 못했어"; if (d == 1 && ended < 0) ended = now;
        if (ended >= 0 ? now - ended >= 1500 : now >= kOpenMs) return ended >= 0 ? "" : "여는 데 너무 오래 걸려서 기다리지 않았어";
    }
}

constexpr int kStarts = 20;  // 결과 폴더 하나에서 앱을 켜는 수의 상한. 켤 때마다 다음 호출이 사용자의 ChatGPT 연결을 갱신한다
// 도는 호출이 없는 것이 1초 이어졌나. 연결 갱신은 답을 받은 바로 뒤에 새 값을 파일에 쓴다
class Calm { public: bool see(bool busy, long long now) { if (busy) since_ = -1; else if (since_ < 0) since_ = now; return since_ >= 0 && now - since_ >= 1000; } private: long long since_ = -1; };

// 정한 시각("HH:MM")까지 남은 분. 이미 지났으면 0, 꼴이 아니면 -1. 12시간 넘게 남은 것은 지난 것으로 본다
inline int left(const std::string& until, int now) {
    int h = 0, m = 0; char tail = 0; if (until.size() > 5 || sscanf_s(until.c_str(), "%2d:%2d%c", &h, &m, &tail, 1u) != 2 || h < 0 || h > 23 || m < 0 || m > 59) return -1;
    const int d = (h * 60 + m - now + 1440) % 1440; return d > 720 ? 0 : d;
}

struct Limits {
    static constexpr long kPerAsk = 5;  // 부탁 하나가 쓸 수 있는 호출. 이만큼 남지 않으면 새 부탁을 시작하지 않는다
    long budget = 0;
    void used(long calls) { spent_ += calls < 0 ? kPerAsk : calls; }  // 부탁 하나가 쓴 호출. 앱이 꺼져 읽지 못했으면(음수) 남겨 둔 만큼 쓴 것으로 센다
    long spent() const { return spent_; }
    std::string before() const { return spent() + kPerAsk > budget ? "호출 상한에 닿았어" : std::string(); }
    // 부탁을 하는 동안 자주 본다. hands: 사람이 만진 수. 한 번 생긴 까닭은 남아 새 부탁을 시작하지 않는다
    std::string why(long long hands, bool locked, bool alive) { if (last_.empty()) last_ = hands > 0 ? "사람이 마우스나 키보드를 만졌어" : locked ? "화면이 잠겼어" : !alive ? "앱이 꺼졌어" : ""; return last_; }
    void fail(const std::string& why) { if (last_.empty()) last_ = why; }
    std::string last() const { return last_; }
private:
    long spent_ = 0; std::string last_;
};

}  // namespace stops
