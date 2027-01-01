#pragma once
// 작업 틀(Issue #139 §3): 일 하나의 한도(멈춤, 60초, 모델 호출 6회, 같은 행동 2번)와, 동작 하나 안의 정해진 단계를 차례로 하는 실행.
// 여러 동작의 순서와 승인은 runPlan(commands.hpp)이 맡는다. 둘은 같은 Job 하나를 쓴다. 순서와 판단은 코드가 정하고, 모델은 글과 번호만 준다.
#include <chrono>
#include <condition_variable>
#include <functional>
#include <limits>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <vector>
#include "tasks.hpp"

namespace frame {

constexpr long long kLimitMs = 60 * 1000;  // 일 하나의 상한. 사용자를 기다린 시간(승인·고르기)은 뺀다
constexpr long long kHoldMs = 60 * 1000;   // 가려진 창이 보이기를 기다리는 상한(일 하나에서 모두 더해서). 위의 60초에 넣지 않는다
constexpr int kMaxCalls = 6;               // 일 하나의 모델 호출 상한
constexpr int kMaxSame = 2;                // 같은 상태에서 같은 행동의 상한

class Job {
public:
    explicit Job(std::string input = {}) : ask(std::move(input)) {}
    const std::string ask;  // 이 일을 시킨 사용자 입력
    std::function<long long()> nowMs = [] { return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count(); };
    std::function<void(int)> sleep = [](int ms) { std::this_thread::sleep_for(std::chrono::milliseconds(ms)); };

    // 앱이 이 일을 하는 동안만 시간이 간다. 입력이나 승인 단추를 처리하는 동안 run, 끝나면 rest
    void run() { std::lock_guard<std::mutex> lk(mu_); if (!on_) { on_ = true; from_ = nowMs(); } }
    void rest() { std::lock_guard<std::mutex> lk(mu_); if (on_) { used_ += nowMs() - from_; on_ = false; } line_.clear(); }

    void show(const std::string& line) { std::lock_guard<std::mutex> lk(mu_); line_ = line; }  // 화면의 진행 한 줄. 앱이 쓴 글만 넣는다
    std::string line() { std::lock_guard<std::mutex> lk(mu_); return stop_ && on_ ? "멈추는 중이야" : line_; }
    bool stop() { std::lock_guard<std::mutex> lk(mu_); if (!on_) return false; stop_ = true; return true; }  // 쉬는 중(끝났거나 승인을 기다림)이면 멈출 것이 없다

    std::string over() { std::lock_guard<std::mutex> lk(mu_); return overLocked(); }  // 더 하면 안 되는 이유(캐릭터가 말할 글). 없으면 빈 글
    bool stopped() { std::lock_guard<std::mutex> lk(mu_); return stop_; }
    bool count() { std::lock_guard<std::mutex> lk(mu_); if (calls_ >= max_) return false; ++calls_; return true; }  // 모델 호출 하나를 적는다. 상한이면 false
    void allow(int calls) { std::lock_guard<std::mutex> lk(mu_); max_ = (std::max)(max_, calls); }  // 이 일의 모델 호출 상한을 올린다(딥 서치는 9회, #177). 줄이지는 않는다
    void renew() { std::lock_guard<std::mutex> lk(mu_); used_ = 0; from_ = nowMs(); limit_ = kLimitMs; limitText_ = "1분"; calls_ = 0; max_ = kMaxCalls; line_.clear(); }  // 시간과 호출 수를 처음부터 센다(딥 서치가 평소 대화로 넘긴 말, #177). 멈춤은 그대로다
    int calls() { std::lock_guard<std::mutex> lk(mu_); return calls_; }
    bool may(const std::string& action, const std::string& state) { std::lock_guard<std::mutex> lk(mu_); return ++did_[action + "\n" + state] <= kMaxSame; }  // 상태를 바꾸는 행동을 하기 전에 적는다
    // 지금부터 ms 를 더 쓸 수 있게 한다(§3-6: 폴더 정리의 파일 이동은 5분). 한도를 줄이지는 않는다
    void more(long long ms) {
        std::lock_guard<std::mutex> lk(mu_);
        const long long want = used_ + (on_ ? nowMs() - from_ : 0) + ms;
        if (want > limit_) { limit_ = want; limitText_ = std::to_string(ms / 60000) + "분"; }
    }

    // 다음 확인까지 쉰다. 멈추거나 시간이 다 되면 false
    bool nap(int ms) { for (; ms > 0 && over().empty(); ms -= 100) sleep((std::min)(ms, 100)); return over().empty(); }

    // 사용자가 화면을 보이게 해 줄 때까지 기다린다. 이 시간은 60초에서 뺀다. 보이면 true, 멈추거나 kHoldMs 를 다 쓰면 false
    bool hold(const std::function<bool()>& ready) {
        const long long t0 = nowMs(); bool ok = false;
        while (!stopped() && held_ + nowMs() - t0 < kHoldMs && !(ok = ready())) sleep(100);
        std::lock_guard<std::mutex> lk(mu_); const long long w = nowMs() - t0; held_ += w; from_ += w;
        return ok && !stop_;
    }

    // 모델 요청을 다른 스레드에서 하고 기다린다. 멈추거나 시간이 다 되면 기다리지 않고, 늦게 온 답은 버린다. 빈 값이면 over() 나 호출 상한이 이유다.
    // fn 은 값으로 잡은 것과 앱이 끝날 때까지 남는 공급자만 써야 한다. until(nowMs 기준)을 주면 일의 한도가 남아도 그때까지만 기다린다
    template <class F> auto call(F fn, long long until = (std::numeric_limits<long long>::max)()) -> std::optional<decltype(fn())> {
        using R = decltype(fn());
        if (!over().empty() || nowMs() >= until || !count()) return std::nullopt;
        struct Box { std::mutex m; std::condition_variable cv; std::optional<R> got; std::exception_ptr bad; bool done = false; };
        auto box = std::make_shared<Box>();
        std::thread([box, fn]() mutable {
            std::optional<R> r; std::exception_ptr bad;
            try { r = fn(); } catch (...) { bad = std::current_exception(); }
            std::lock_guard<std::mutex> lk(box->m);
            box->got = std::move(r); box->bad = bad; box->done = true; box->cv.notify_all();
        }).detach();
        std::unique_lock<std::mutex> lk(box->m);
        while (!box->cv.wait_for(lk, std::chrono::milliseconds(50), [&] { return box->done; })) if (!over().empty() || nowMs() >= until) return std::nullopt;
        if (box->bad) std::rethrow_exception(box->bad);
        if (!over().empty()) return std::nullopt;
        return std::move(box->got);
    }

private:
    std::string overLocked() const {
        if (stop_) return "네가 멈추라고 해서 여기서 멈췄어.";
        if (used_ + (on_ ? nowMs() - from_ : 0) > limit_) return limitText_ + "이 지나서 여기서 멈췄어.";
        return {};
    }
    std::mutex mu_;
    bool on_ = false, stop_ = false; long long from_ = 0, used_ = 0, held_ = 0, limit_ = kLimitMs; int calls_ = 0, max_ = kMaxCalls;
    std::string limitText_ = "1분";
    std::string line_; std::map<std::string, int> did_;
};
constexpr const char* kCallLimit = "모델을 부를 수 있는 횟수를 다 써서 여기서 멈췄어.";

// 틀의 단계: 진행 한 줄과 할 일. 할 일은 결과를 스스로 확인하고(필요하면 다른 방법 한 번), 확인했을 때만 fail 이 None 이다
struct Step { const char* line; std::function<pc::Done()> go; };
// 적은 차례대로 한다. 단계 앞마다 한도를 보고, 안 된 단계에서 끝낸다. 돌려주는 것은 마지막으로 한 단계의 결과다
inline pc::Done run(Job& job, const std::vector<Step>& steps) {
    pc::Done d;
    for (const Step& s : steps) {
        if (const std::string why = job.over(); !why.empty()) { d = {}; d.fail = pc::Failure::ExecFailed; d.detail = d.say = why; return d; }
        job.show(s.line);
        d = s.go();
        if (d.fail != pc::Failure::None) return d;
    }
    return d;
}

}  // namespace frame
