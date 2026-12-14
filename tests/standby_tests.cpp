// 호출 대기(Issue #126 범위 2, VO-06·VO-07·VO-09). 합성한 소리와 가짜 받아쓰기만 쓴다. 마이크·모델·창 없음.
#include <chrono>
#include <cmath>
#include <cstdio>
#include <random>
#include <string>
#include <thread>
#include <vector>
#include "../src/standby.hpp"

static int failures = 0;
#define CHECK(c) do { if (!(c)) { std::printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); ++failures; } } while (0)

using Pcm = std::vector<int16_t>;
static std::mt19937 rng(11);
static void quiet(Pcm& p, int ms) { std::normal_distribution<double> d(0, 40); for (int i = 0; i < stt::kRate * ms / 1000; ++i) p.push_back(static_cast<int16_t>(d(rng))); }
static void voice(Pcm& p, int ms) {  // 말 비슷한 소리(높이가 천천히 오르내리는 음)
    std::normal_distribution<double> d(0, 40); double ph = 0;
    for (int i = 0; i < stt::kRate * ms / 1000; ++i) { const double t = static_cast<double>(i) / stt::kRate; ph += 2 * 3.14159 * (180 + 12 * std::sin(2 * 3.14159 * 3 * t)) / stt::kRate; p.push_back(static_cast<int16_t>(3000 * std::sin(ph) + d(rng))); }
}
struct PcmSource : stt::Source {
    Pcm pcm; size_t at = 0; std::atomic<int>* alive = nullptr; bool endless = false;
    explicit PcmSource(Pcm p, std::atomic<int>* a = nullptr, bool e = false) : pcm(std::move(p)), alive(a), endless(e) { if (alive) ++*alive; }
    ~PcmSource() override { if (alive) --*alive; }
    std::string open() override { return {}; }
    size_t read(int16_t* b, size_t max) override {
        if (endless) { std::this_thread::sleep_for(std::chrono::milliseconds(5)); std::fill(b, b + max, int16_t(0)); return max; }
        const size_t n = (std::min)(max, pcm.size() - at); std::copy(pcm.begin() + static_cast<std::ptrdiff_t>(at), pcm.begin() + static_cast<std::ptrdiff_t>(at + n), b); at += n; return n;
    }
};
template <class F> static bool within(int ms, F ok) {
    for (int i = 0; i < ms / 10; ++i) { if (ok()) return true; std::this_thread::sleep_for(std::chrono::milliseconds(10)); }
    return ok();
}

int main() {
    namespace fs = std::filesystem;
    const fs::path tmp = fs::temp_directory_path() / ("suzune-standby-" + std::to_string(GetCurrentProcessId()));
    { std::error_code ec; fs::remove_all(tmp, ec); }
    auto empty = [&] { std::error_code ec; return !fs::exists(tmp) || fs::is_empty(tmp, ec); };

    // 받아쓰기를 이름 쪽으로 묶는 문법과 힌트: 이름 셋 중 하나로 시작한다
    CHECK(standby::grammar({"스즈네", "레이"}) == "root ::= \" \"? (\"스즈네\" | \"레이\") [^\\x00]*\n");
    CHECK(standby::hint({"스즈네", "레이"}) == "스즈네, 레이.");

    // 다시 시작할 때의 동의(VO-06): 켠 적(listenConsent=yes, 또는 켜 둔 listen=on)이 있어야 한다. 동의 전에 끄기만 하면(listen=off) 동의가 아니다
    CHECK(!standby::consentedAtStart("", ""));
    CHECK(!standby::consentedAtStart("off", ""));  // 동의 전 off → 다시 시작해도 /listen on·단축키는 설명을 먼저 보라고 거절
    CHECK(standby::consentedAtStart("off", "yes"));  // 켠 뒤에 끈 것
    CHECK(standby::consentedAtStart("on", ""));

    // ---- 말 구간마다 한 번 받아쓰고, 맨 앞이 이름일 때만 호출로 넘긴다. 받아쓴 글은 넘기지 않는다(VO-09) ----
    {
        Pcm p; quiet(p, 600); voice(p, 700); quiet(p, 900); voice(p, 700); quiet(p, 900);
        std::vector<std::string> replies{"스즈네, 불 꺼 줘.", "어제 스즈네 봤어"}; size_t next = 0;
        std::vector<standby::Segment> got; bool sawWav = false, sawNames = false;
        standby::Hooks h;
        h.open = [&] { return std::make_unique<PcmSource>(p); };
        h.transcribe = [&](const fs::path& wav, const std::vector<std::string>& names, std::string&, const std::function<bool()>&) { sawWav = fs::exists(wav) && fs::file_size(wav) > 44; sawNames = names.size() == 1; return next < replies.size() ? replies[next++] : std::string(); };
        h.names = [] { return std::vector<std::string>{"스즈네"}; };
        h.heard = [&](const standby::Segment& s) { got.push_back(s); };
        standby::run(h, tmp, true);
        CHECK(got.size() == 2 && sawWav && sawNames);
        if (got.size() == 2) {
            CHECK(got[0].match.called && got[0].match.name == "스즈네" && got[0].match.request == "불 꺼 줘.");
            CHECK(!got[1].match.called && got[1].match.request.empty());  // 호출이 아닌 말은 아무것도 남기지 않는다
            CHECK(got[0].lenMs > 600 && got[0].endWaitMs >= 500 && got[0].endWaitMs < 700 && got[1].atMs > got[0].atMs);
        }
        CHECK(empty());  // 임시 녹음은 받아쓴 직후 지운다
    }

    // ---- 쉬는 동안(꺼짐·캐릭터가 말하는 중·누르고 말하기 중)은 마이크를 열지 않고 받아쓰지 않는다(VO-06·VO-09) ----
    {
        int opened = 0, transcribed = 0, checks = 0;
        Pcm p; quiet(p, 600); voice(p, 700); quiet(p, 900);
        standby::Hooks h;
        h.open = [&] { ++opened; return std::make_unique<PcmSource>(p); };
        h.transcribe = [&](const fs::path&, const std::vector<std::string>&, std::string&, const std::function<bool()>&) { ++transcribed; return std::string("스즈네"); };
        h.names = [] { return std::vector<std::string>{"스즈네"}; };
        h.paused = [] { return true; };
        h.stopped = [&] { return ++checks > 20; };
        standby::run(h, tmp, true);
        CHECK(opened == 0 && transcribed == 0);
    }
    // 말 구간 도중에 캐릭터가 말하기 시작하면 그 구간은 버리고 마이크를 닫는다
    {
        Pcm p; quiet(p, 600); voice(p, 700); quiet(p, 900);
        int transcribed = 0, reads = 0; std::atomic<int> alive{0};
        standby::Hooks h;
        h.open = [&] { return std::make_unique<PcmSource>(p, &alive); };
        h.transcribe = [&](const fs::path&, const std::vector<std::string>&, std::string&, const std::function<bool()>&) { ++transcribed; return std::string("스즈네"); };
        h.names = [] { return std::vector<std::string>{"스즈네"}; };
        h.paused = [&] { return ++reads > 9; };  // 0.9초쯤(말 한가운데)부터 말하는 중
        int quitAfter = 0; h.stopped = [&] { return reads > 9 && ++quitAfter > 3; };
        standby::run(h, tmp, true);
        CHECK(transcribed == 0 && alive == 0);
    }

    // ---- 서비스: 켜기 전에는 마이크를 열지 않고, 끄거나 말하는 동안·없앨 때 닫는다(VO-06·VO-09) ----
    {
        std::atomic<int> alive{0}, opened{0};
        standby::Service::Deps d;
        d.open = [&] { ++opened; return std::make_unique<PcmSource>(Pcm{}, &alive, true); };
        d.transcribe = [](const fs::path&, const std::vector<std::string>&, std::string&, const std::function<bool()>&) { return std::string(); };
        d.temp = tmp;
        {
            standby::Service s(d);
            std::this_thread::sleep_for(std::chrono::milliseconds(300));
            CHECK(opened == 0 && !s.micOpen());  // 동의(켜기) 전
            s.names({"스즈네"}); s.set(true);
            CHECK(within(1000, [&] { return alive == 1 && s.micOpen(); }));
            s.set(false);
            CHECK(within(1000, [&] { return alive == 0 && !s.micOpen(); }));
            s.set(true);
            CHECK(within(1000, [&] { return alive == 1; }));
            s.speaking(true);
            CHECK(within(1000, [&] { return alive == 0; }));
            s.speaking(false);
            CHECK(within(1000, [&] { return alive == 1; }));
            s.names({});  // 부르는 이름이 없으면 들을 까닭이 없다
            CHECK(within(1000, [&] { return alive == 0; }));
            s.names({"스즈네"});
            CHECK(within(1000, [&] { return alive == 1; }));
        }
        CHECK(alive == 0);  // 앱을 끄면 닫힌다
    }
    // 마이크를 열지 못하면 이유를 남기고 다시 시도한다
    {
        standby::Service::Deps d;
        struct Broken : stt::Source { std::string open() override { return "마이크가 없어."; } size_t read(int16_t*, size_t) override { return 0; } };
        d.open = [] { return std::make_unique<Broken>(); };
        d.transcribe = [](const fs::path&, const std::vector<std::string>&, std::string&, const std::function<bool()>&) { return std::string(); };
        d.temp = tmp;
        standby::Service s(d); s.names({"스즈네"}); s.set(true);
        CHECK(within(1000, [&] { return s.problem() == "마이크가 없어."; }) && !s.micOpen());
    }
    // 받아쓰는 중에 앱을 꺼도 곧바로 끝나고 마이크를 닫는다: 받아쓰기에 그만두라고 알린다(느린 PC는 받아쓰기가 10초를 넘는다)
    {
        Pcm p; quiet(p, 600); voice(p, 700); quiet(p, 900);
        std::atomic<bool> inside{false}; std::atomic<int> alive{0};
        standby::Service::Deps d;
        d.open = [&] { return std::make_unique<PcmSource>(p, &alive); };
        d.transcribe = [&](const fs::path&, const std::vector<std::string>&, std::string&, const std::function<bool()>& stop) {
            inside = true;
            for (int i = 0; i < 2000 && !stop(); ++i) std::this_thread::sleep_for(std::chrono::milliseconds(10));
            return std::string();
        };
        d.temp = tmp;
        auto s = std::make_unique<standby::Service>(d); s->names({"스즈네"}); s->set(true);
        CHECK(within(5000, [&] { return inside.load(); }));
        const auto t0 = std::chrono::steady_clock::now();
        s.reset();
        CHECK(std::chrono::steady_clock::now() - t0 < std::chrono::seconds(2) && alive == 0);
        CHECK(empty());
    }
    // 받아쓰는 중에 끄거나 캐릭터가 말하기 시작해도 받아쓰기를 끊고 곧바로 마이크를 닫는다(VO-06·VO-09)
    for (int how = 0; how < 2; ++how) {
        Pcm p; quiet(p, 600); voice(p, 700); quiet(p, 900);
        std::atomic<bool> inside{false}; std::atomic<int> alive{0};
        standby::Service::Deps d;
        d.open = [&] { return std::make_unique<PcmSource>(p, &alive); };
        d.transcribe = [&](const fs::path&, const std::vector<std::string>&, std::string&, const std::function<bool()>& stop) {
            inside = true;
            for (int i = 0; i < 2000 && !stop(); ++i) std::this_thread::sleep_for(std::chrono::milliseconds(10));
            return std::string("스즈네, 불 꺼 줘.");
        };
        std::atomic<int> calls{0};
        d.heard = [&](const standby::Segment& s) { if (s.match.called) ++calls; };
        d.temp = tmp;
        standby::Service s(d); s.names({"스즈네"}); s.set(true);
        CHECK(within(5000, [&] { return inside.load(); }));
        if (how == 0) s.set(false); else s.speaking(true);
        CHECK(within(300, [&] { return alive == 0 && !s.micOpen(); }));
        CHECK(calls == 0);
    }

    { std::error_code ec; fs::remove_all(tmp, ec); }
    if (failures) { std::printf("%d failure(s)\n", failures); return 1; }
    std::printf("standby_tests ok\n");
    return 0;
}
