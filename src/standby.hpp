#pragma once
// 호출 대기(Issue #126 범위 2): 앱이 켜져 있는 동안 마이크를 듣다가, 말 구간이 끝날 때마다 짧게 받아써 맨 앞이 부르는 이름이면 호출로 넘긴다.
// 받아쓰기는 이름 쪽으로 묶는다(whisper.cpp --grammar, 맨 앞이 이름 중 하나). 이름이 아닌 말은 받아쓴 글을 비교에만 쓰고 바로 버린다(저장·전송·기억·/debug 없음, VO-09).
// 쉬는 동안(꺼짐·부르는 이름 없음·캐릭터가 말하는 중·누르고 말하기 중·전체 화면)은 마이크를 닫는다. 말하는 도중 시작된 구간은 버린다.
// 방식과 수치의 근거는 PR #130 측정(docs/operations/voice-input.md).
#include <atomic>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>
#include "stt.hpp"
#include "namecall.hpp"

namespace standby {

namespace fs = std::filesystem;

// 호출 대기의 말 구간 감지: 누르고 말하기보다 짧은 소리("레이")를 받고 말 끝을 빨리 판정한다(반응 시간). 끝 판정 500ms 에서 이름만 부른 녹음 72/72 감지
inline stt::GateConfig gateConfig() {
    stt::GateConfig c;
    c.endSilenceMs = 500; c.minSpeechMs = 60; c.voicedFrames = 2; c.weakFrames = 2;
    return c;
}

// 받아쓴 글의 맨 앞을 이름 중 하나로 묶는다. 이름은 namecall::validName 을 지난 한글이다
inline std::string grammar(const std::vector<std::string>& names) {
    std::string g = "root ::= \" \"? (";
    for (size_t i = 0; i < names.size(); ++i) g += (i ? " | \"" : "\"") + names[i] + "\"";
    return g + ") [^\\x00]*\n";
}
inline std::string hint(const std::vector<std::string>& names) {
    std::string h; for (const auto& n : names) h += (h.empty() ? "" : ", ") + n;
    return h.empty() ? h : h + ".";
}

// whisper-cli 로 받아쓴다. 문법 penalty 5(20·100 은 방송 말소리를 이름으로 끌어당겼고 2 는 레이를 41% 만 받았다),
// 스레드는 16까지(8 보다 0.46초 빠름), 글이 흔들릴 때 온도를 올려 다시 푸는 것(fallback)은 하지 않는다(이름만 부른 짧은 녹음이 6초 걸린 원인).
// 문법 파일은 녹음 옆에 두고 함께 지운다. whisper-cli 는 한글 경로를 열지 못해 실행 폴더 기준 상대 경로로 넘긴다.
constexpr unsigned kThreads = 16;
constexpr DWORD kTimeoutMs = 30000;  // 멈춘 받아쓰기를 끊는 안전망. 코어가 적은 PC(CI 실행기)는 긴 문장에 10초를 넘겼다
inline std::string whisper(const fs::path& cli, const fs::path& model, const fs::path& wav, const std::vector<std::string>& names, std::string& err, const std::function<bool()>& stop = {}) {
    const fs::path g = fs::path(wav).replace_extension(".gbnf");
    { std::ofstream f(g, std::ios::binary | std::ios::trunc); f << grammar(names); if (!f) { err = "임시 폴더에 문법 파일을 쓰지 못했어."; return {}; } }
    // 빔 5개(기본)는 1초짜리 이름에서 6초까지 걸리고(VO-10 긴 꼬리) 빔 1개는 이름 뒤를 엉뚱한 글로 받아써 놓친다. 빔 2개가 둘 다 피했다(v2 측정, 최대 2.8초). 온도를 올려 다시 받아쓰지도 않는다
    const std::wstring extra = L" --grammar " + stt::quoteArg(stt::modelArg(cli, g)) + L" --grammar-rule root --grammar-penalty 5 -nf -bs 2 -bo 1";
    const std::string text = stt::runWhisper(cli, model, wav, hint(names), err, kTimeoutMs, kThreads, extra, stop);
    std::error_code ec; fs::remove(g, ec);
    return text;
}

// 다시 시작할 때 동의했는가(VO-06). listen 은 마지막 켜기·끄기, consent 는 켤 때 남기는 listenConsent. 동의 전에 끄기만 한 listen=off 는 동의가 아니다
inline bool consentedAtStart(const std::string& listen, const std::string& consent) { return consent == "yes" || listen == "on"; }

// 말 구간 하나의 결과. 받아쓴 글은 없다: 호출이면 이름과 이름 뒤의 부탁만 있다
struct Segment { namecall::Match match; long long atMs = 0, lenMs = 0, endWaitMs = 0, transcribeMs = -1; std::string error; };
// stop: 참이 되면 받아쓰기를 곧바로 그만둔다(호출 대기를 없앨 때)
using Transcribe = std::function<std::string(const fs::path& wav, const std::vector<std::string>& names, std::string& err, const std::function<bool()>& stop)>;

struct Hooks {
    std::function<std::unique_ptr<stt::Source>()> open;  // 마이크(또는 시험용 녹음 파일)
    Transcribe transcribe;
    std::function<std::vector<std::string>()> names;
    std::function<bool()> paused = [] { return false; }, stopped = [] { return false; };
    std::function<void(const Segment&)> heard = [](const Segment&) {};
    std::function<void(const std::string&)> problem = [](const std::string&) {};  // 마이크를 열지 못한 이유(열면 빈 값)
    std::function<void(bool)> mic = [](bool) {};  // 마이크가 열렸는지
};

namespace detail {
inline void wait(const Hooks& h, int ms) {  // 그만두거나 쉬게 되면 바로 돌아온다
    for (int i = 0; i < ms / 50 && !h.stopped(); ++i) std::this_thread::sleep_for(std::chrono::milliseconds(50));
}
inline void transcribe(const Hooks& h, const stt::SpeechGate& gate, long long offset, const fs::path& temp) {
    const std::vector<std::string> names = h.names();
    if (names.empty() || h.paused()) return;
    Segment s;
    const std::vector<int16_t> speech = gate.speech();
    s.lenMs = static_cast<long long>(speech.size()) * 1000 / stt::kRate;
    s.atMs = offset + gate.endMs() - s.lenMs;
    s.endWaitMs = gate.recordedMs() - gate.endMs();
    std::error_code ec; fs::create_directories(temp, ec);
    const fs::path wav = temp / ("suzune-voice-standby-" + std::to_string(GetCurrentProcessId()) + "-" + std::to_string(GetTickCount64()) + ".wav");
    if (!stt::writeWav(wav, speech)) { fs::remove(wav, ec); s.error = "임시 폴더에 녹음을 쓰지 못했어."; h.heard(s); return; }
    const auto t0 = std::chrono::steady_clock::now();
    std::string err;
    // 끄기·말하기 시작·앱 종료 어느 것이든 받아쓰기를 끊는다: 끝까지 기다리면 그동안 마이크가 열려 있다
    const std::string text = h.transcribe(wav, names, err, [&h] { return h.stopped() || h.paused(); });
    s.transcribeMs = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - t0).count();
    fs::remove(wav, ec);  // 받아쓴 직후 지운다(성공·실패 모두)
    s.error = err;
    if (err.empty() && !h.paused()) s.match = namecall::match(stt::clean(text), names);  // 받아쓰는 사이 말하기 시작했으면 버린다
    if (!s.match.called) s.match = {};
    h.heard(s);
}
}  // namespace detail

// 그만둘 때까지 듣는다. once 이면 소리가 끝날 때(시험용 녹음 파일) 돌아온다. 마이크면 장치가 멈춘 것이라 다시 연다.
inline void run(const Hooks& h, const fs::path& temp, bool once = false) {
    const stt::GateConfig cfg = gateConfig();
    std::vector<int16_t> buf(stt::kRate / 10);
    long long offset = 0;
    while (!h.stopped()) {
        if (h.paused()) { std::this_thread::sleep_for(std::chrono::milliseconds(50)); continue; }
        std::unique_ptr<stt::Source> src = h.open();
        const std::string why = src ? src->open() : std::string("마이크를 열지 못했어.");
        if (!why.empty()) { src.reset(); h.problem(why); if (once) return; detail::wait(h, 3000); continue; }
        h.problem({}); h.mic(true);
        auto gate = std::make_unique<stt::SpeechGate>(cfg);
        bool ended = false;
        while (!h.stopped() && !h.paused()) {
            const size_t n = src->read(buf.data(), buf.size());
            if (n == 0) { gate->finish(); ended = true; } else gate->feed(buf.data(), n);
            // shortcut: 받아쓰는 동안(약 2초) 들어온 소리는 마이크 버퍼(0.4초)를 넘으면 버려진다. 호출 직후 이어 말한 이름을 놓치면 받아쓰기를 따로 돌린다
            if (gate->state() == stt::Gate::Done) detail::transcribe(h, *gate, offset, temp);
            if (gate->state() != stt::Gate::Listening) { offset += gate->recordedMs(); gate = std::make_unique<stt::SpeechGate>(cfg); }
            if (ended) break;
        }
        src.reset(); h.mic(false);  // 쉬는 동안·그만둘 때 마이크를 닫는다
        if (ended && once) return;
        if (ended) detail::wait(h, 500);
    }
}

// 앱이 켜져 있는 동안 도는 호출 대기. 켜기(set(true)) 전에는 마이크를 열지 않는다. 없애면 마이크를 닫고 끝난다.
class Service {
public:
    struct Deps {
        std::function<std::unique_ptr<stt::Source>()> open;
        Transcribe transcribe;
        std::function<bool()> busy;  // 누르고 말하기 중, 전체 화면 앱 사용 중
        std::function<void(const Segment&)> heard;
        fs::path temp;
    };
    explicit Service(Deps d) : d_(std::move(d)), thread_([this] { loop(); }) {}
    ~Service() { quit_ = true; if (thread_.joinable()) thread_.join(); }
    Service(const Service&) = delete; Service& operator=(const Service&) = delete;

    void set(bool on) { on_ = on; }
    bool on() const { return on_; }
    void names(std::vector<std::string> n) { std::lock_guard<std::mutex> lk(mu_); names_ = std::move(n); }
    std::vector<std::string> names() const { std::lock_guard<std::mutex> lk(mu_); return names_; }
    // 캐릭터가 말하는 중(화면이 재생 조각마다 알린다). 끝 알림이 오지 않아도 60초 뒤에는 다시 듣는다
    void speaking(bool s) { speakUntil_ = s ? now() + 60000 : 0; }
    bool speakingNow() const { return now() < speakUntil_; }
    bool micOpen() const { return mic_; }
    std::string problem() const { std::lock_guard<std::mutex> lk(mu_); return problem_; }

private:
    static long long now() { return static_cast<long long>(GetTickCount64()); }
    void loop() {
        Hooks h;
        h.open = d_.open; h.transcribe = d_.transcribe;
        h.names = [this] { return names(); };
        h.paused = [this] { return !on_ || names().empty() || speakingNow() || (d_.busy && d_.busy()); };
        h.stopped = [this] { return quit_.load(); };
        if (d_.heard) h.heard = d_.heard;
        h.problem = [this](const std::string& p) { std::lock_guard<std::mutex> lk(mu_); problem_ = p; };
        h.mic = [this](bool m) { mic_ = m; };
        run(h, d_.temp);
    }
    Deps d_;
    mutable std::mutex mu_;
    std::vector<std::string> names_;
    std::string problem_;
    std::atomic<bool> on_{false}, quit_{false}, mic_{false};
    std::atomic<long long> speakUntil_{0};
    std::thread thread_;  // 마지막에 둔다: 위 값들이 준비된 뒤 시작한다
};

}  // namespace standby
