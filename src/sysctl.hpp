#pragma once
// 소리·밝기·미디어·시스템 정보 실행기(Issue #131 ②). 무엇을 바꾸고 어떻게 확인할지만 정하고, 장치 읽기·쓰기는 Devices 가 한다.
// 성공은 바꾼 뒤 장치를 다시 읽어 값이 맞을 때만이다. 기본 Devices 는 "장치 없음"이라 장치 없는 PC(CI)의 경로를 그대로 시험한다.
// 실제 장치(Core Audio·WMI·SMTC·전원·드라이브)는 syswin.hpp 의 WinDevices 다.
#include <algorithm>
#include <cstdio>
#include <ctime>
#include <memory>
#include <string>
#include <vector>
#include "say.hpp"

namespace sysctl {

struct Media { bool session = false, playing = false; std::string track; };  // track 은 비교용이고 결과 줄·기록에 넣지 않는다
struct Battery { bool present = false, charging = false, plugged = false; int percent = -1; };
struct Drive { std::string name; unsigned long long freeBytes = 0, totalBytes = 0; };
struct Program { std::string name; unsigned long long bytes = 0; };  // 실행 파일마다 하나. 같은 프로그램의 프로세스는 더한다

// 장치 읽기·쓰기. 기본은 모두 "없음"이다(-1 = 장치 없음·지원 안 함).
struct Devices {
    virtual ~Devices() = default;
    virtual int volume() { return -1; }
    virtual bool setVolume(int) { return false; }
    virtual int muted() { return -1; }
    virtual bool setMuted(bool) { return false; }
    virtual int brightness() { return -1; }
    virtual bool setBrightness(int) { return false; }
    virtual Media media() { return {}; }
    virtual bool mediaSend(pc::Action) { return false; }
    virtual Battery battery() { return {}; }
    virtual std::vector<Drive> drives() { return {}; }
    virtual std::vector<Program> programs() { return {}; }
    virtual unsigned long long ram() { return 0; }    // 단 램의 크기
    virtual std::string windows() { return {}; }      // "Windows 11 Home 24H2"
    virtual long long upSeconds() { return -1; }
    virtual std::tm now() { std::time_t t = std::time(nullptr); std::tm m{}; localtime_s(&m, &t); return m; }
    virtual void wait(int) {}
};

inline bool sound(pc::Action a) { using pc::Action; return a == Action::VolumeSet || a == Action::VolumeUp || a == Action::VolumeDown || a == Action::Mute || a == Action::Unmute; }
inline bool light(pc::Action a) { using pc::Action; return a == Action::BrightnessSet || a == Action::BrightnessUp || a == Action::BrightnessDown; }
inline bool mediaAct(pc::Action a) { using pc::Action; return a == Action::MediaToggle || a == Action::MediaNext || a == Action::MediaPrev || a == Action::MediaNow; }
inline bool info(pc::Action a) { using pc::Action; return a == Action::SysTime || a == Action::SysBattery || a == Action::SysDisk || a == Action::SysMemory || a == Action::SysRead; }
inline bool mine(pc::Action a) { return sound(a) || light(a) || mediaAct(a) || info(a); }

// "30", "30%" 처럼 0~100 숫자 하나. 아니면 -1
inline int percentOf(const std::string& w) {
    std::string s; for (char c : w) if (c != ' ' && c != '%') s += c;
    if (s.empty() || s.size() > 3) return -1;
    for (char c : s) if (c < '0' || c > '9') return -1;
    const int v = std::stoi(s);
    return v <= 100 ? v : -1;
}
inline int clamp100(int v) { return v < 0 ? 0 : v > 100 ? 100 : v; }

inline std::string gb(unsigned long long b) { char s[32]; std::snprintf(s, sizeof s, "%.1fGB", static_cast<double>(b) / (1ull << 30)); return s; }

// 안내 줄에만 보일 곡 정보. track 은 "제목\n가수"이고 밖에서 온 글이라 한 줄로 만들고 길이를 자른다
inline std::string songLines(const std::string& track) {
    auto one = [](const std::string& s) {
        std::string o; for (char c : s) o += static_cast<unsigned char>(c) < 0x20 || c == 0x7F ? ' ' : c;
        const size_t a = o.find_first_not_of(' ');
        if (a == std::string::npos) return std::string();
        o = o.substr(a, o.find_last_not_of(' ') - a + 1);
        size_t n = (std::min<size_t>)(o.size(), 200);
        while (n < o.size() && n > 0 && (static_cast<unsigned char>(o[n]) & 0xC0) == 0x80) --n;
        return o.substr(0, n) + (n < o.size() ? "…" : "");
    };
    const size_t nl = track.find('\n');
    const std::string title = one(track.substr(0, nl)), artist = nl == std::string::npos ? std::string() : one(track.substr(nl + 1));
    return title.empty() ? std::string() : "제목: " + title + (artist.empty() ? "" : "\n가수: " + artist);
}

// 읽을 것의 이름. 정해진 넷뿐이고 모르면 빈 글이다
inline std::string readOf(const std::string& w) {
    const std::string s = pc::squash(w);
    for (const auto& [to, names] : std::vector<std::pair<const char*, std::vector<const char*>>>{{"volume", {"volume", "볼륨", "소리", "음량"}}, {"brightness", {"brightness", "밝기", "화면밝기"}}, {"pc", {"pc", "사양", "램", "ram", "windows", "윈도우"}}, {"uptime", {"uptime", "켜진시간", "켜진지"}}})
        for (const char* n : names) if (s == n) return to;
    return {};
}
inline std::string span(long long sec) {  // "2일 3시간", "1시간 5분", "4분"
    const long long m = sec / 60, h = m / 60, d = h / 24;
    if (d) return std::to_string(d) + "일" + (h % 24 ? " " + std::to_string(h % 24) + "시간" : "");
    if (h) return std::to_string(h) + "시간" + (m % 60 ? " " + std::to_string(m % 60) + "분" : "");
    return m ? std::to_string(m) + "분" : "1분이 안 된 시간";
}
// 메모리를 많이 쓰는 프로그램 셋(#175 바퀴 3). 이름은 material 에만 넣는다: 화면의 안내 줄에만 보이고 모델과 /debug 로는 가지 않는다(pc::shownOnly)
inline pc::Done topPrograms(std::vector<Program> all) {
    std::sort(all.begin(), all.end(), [](const Program& a, const Program& b) { return a.bytes > b.bytes; });
    if (all.size() > 3) all.resize(3);
    if (all.empty()) return {pc::Failure::VerifyFailed, "프로그램의 메모리를 읽지 못했어."};
    pc::Done d = pc::told("메모리 많이 쓰는 프로그램 " + std::to_string(all.size()) + "개", "메모리를 많이 쓰는 프로그램을 아래에 적어 뒀어.");
    for (const Program& p : all) d.material += (d.material.empty() ? "" : "\n") + p.name + " " + gb(p.bytes);
    return d;
}

struct SysExecutor : pc::Executor {
    struct Left { int volume = -1, muted = -1, wasVolume = -1, wasMuted = -1; };  // 앱이 마지막으로 바꾼 뒤의 소리와 그 전의 소리. 메모리에만 둔다
    Left left_; std::mutex leftMu_;
    SysExecutor(std::shared_ptr<pc::Executor> b, std::shared_ptr<Devices> d) : base(b ? std::move(b) : std::make_shared<pc::Executor>()), dev(d ? std::move(d) : std::make_shared<Devices>()) {}
    std::shared_ptr<pc::Executor> base;
    std::shared_ptr<Devices> dev;
    int settleMs = 1500, mediaMs = 3000;  // 바꾼 뒤 다시 읽어 확인하는 시간

    bool supports(pc::Action a) const override { return mine(a) || base->supports(a); }

    pc::Found find(pc::Action a, const std::string& w) override {
        using pc::Failure;
        if (!mine(a)) return base->find(a, w);
        const bool setter = a == pc::Action::VolumeSet || a == pc::Action::BrightnessSet;
        const bool step = a == pc::Action::VolumeUp || a == pc::Action::VolumeDown || a == pc::Action::BrightnessUp || a == pc::Action::BrightnessDown;
        const int v = percentOf(w);
        if (sound(a) && dev->volume() < 0) return {Failure::NoTarget, "소리 출력 장치가 없어.", {}};
        if (light(a) && dev->brightness() < 0) return {Failure::Unsupported, "이 화면은 밝기를 바꿀 수 없어.", {}};
        const std::string turn = a == pc::Action::VolumeSet ? soundsay::shown(w) : std::string();  // "지금의 절반", "바꾸기 전으로"
        if (turn.empty() && (setter || (step && !pc::squash(w).empty())) && v < 0) return {Failure::NoTarget, "값(0~100)을 알아듣지 못했어.", {}};
        if (mediaAct(a) && !dev->media().session) return {Failure::NoTarget, "재생 중인 앱이 없어.", {}};
        if (a == pc::Action::SysBattery && !dev->battery().present) return {Failure::NoTarget, "배터리가 없는 PC야.", {}};
        if (a == pc::Action::SysDisk && dev->drives().empty()) return {Failure::NoTarget, "남은 공간을 읽을 드라이브가 없어.", {}};
        if (a == pc::Action::SysRead) { const std::string what = readOf(w); if (what.empty()) return {Failure::Unsupported, "볼륨, 밝기, 램 크기와 Windows 판, 켜진 시간만 읽을 수 있어.", {}}; return {Failure::None, "", {pc::Target{"이 PC", what, "", 0, 0}}}; }
        const char* label = sound(a) ? "기본 출력 장치" : light(a) ? "내장 화면" : mediaAct(a) ? "지금 재생 중인 앱" : "이 PC";
        return {Failure::None, "", {pc::Target{label + turn, !turn.empty() ? w : (setter || step) && v >= 0 ? std::to_string(v) : "", "", 0, 0}}};
    }

    pc::Done run(pc::Action a, const pc::Target& t) override {
        using pc::Action; using pc::Failure;
        if (!mine(a)) return base->run(a, t);
        int v = t.path.empty() ? -1 : percentOf(t.path);
        if (sound(a)) {
            const int before = dev->volume(), quiet = dev->muted();
            if (t.path == soundsay::kHalf) v = before / 2;
            if (t.path == soundsay::kBack) {
                Left l; { std::lock_guard<std::mutex> lk(leftMu_); l = left_; }
                if (l.volume < 0) return {Failure::NoTarget, soundsay::kNoBack};
                if (std::abs(before - l.volume) > 1 || quiet != l.muted) return {Failure::NoTarget, soundsay::kMoved};  // 사용자가 그사이 바꿨으면 그대로 둔다
                if (l.wasMuted != l.muted) return run(l.wasMuted == 1 ? Action::Mute : Action::Unmute, {});
                v = l.wasVolume;
            }
            const auto remember = [&] { std::lock_guard<std::mutex> lk(leftMu_); left_ = {dev->volume(), dev->muted(), before, quiet}; };
            if (a == Action::Mute || a == Action::Unmute) {
                const bool on = a == Action::Mute;
                if (!dev->setMuted(on)) return {Failure::ExecFailed, "음소거를 바꾸지 못했어."};
                if (!settle([&] { return dev->muted() == (on ? 1 : 0); }, settleMs)) return {Failure::VerifyFailed, "음소거를 바꾸라고 했지만 다시 읽어 보니 그대로야."};
                remember(); return {Failure::None, on ? "소리를 껐어." : "소리를 다시 켰어."};
            }
            const int now = before;
            const int want = a == Action::VolumeSet ? v : clamp100(now + (a == Action::VolumeUp ? 1 : -1) * (v < 0 ? 10 : v));
            if (!dev->setVolume(want)) return {Failure::ExecFailed, "볼륨을 바꾸지 못했어."};
            int got = -1;
            if (!settle([&] { got = dev->volume(); return got >= want - 1 && got <= want + 1; }, settleMs))
                return {Failure::VerifyFailed, "볼륨을 " + std::to_string(want) + "(으)로 바꾸라고 했지만 다시 읽어 보니 " + std::to_string(got) + "이야."};
            remember(); const bool off = dev->muted() == 1;  // 음소거는 저절로 풀지 않고 알리기만 한다(#131 결정 7734443826 §7)
            return pc::told("볼륨 " + std::to_string(now) + " → " + std::to_string(got) + (off ? " (음소거 중)" : ""), changed("볼륨", a == Action::VolumeSet, now, got) + (off ? " 아직 음소거라 소리는 안 나." : ""));
        }
        if (light(a)) {
            const int now = dev->brightness();
            const int want = a == Action::BrightnessSet ? v : clamp100(now + (a == Action::BrightnessUp ? 1 : -1) * (v < 0 ? 10 : v));
            if (!dev->setBrightness(want)) return {Failure::ExecFailed, "밝기를 바꾸지 못했어."};
            int got = -1;  // 화면마다 밝기 단계가 있어 ±5 안이면 바뀐 것으로 보고 실제 값을 알린다
            if (!settle([&] { got = dev->brightness(); return got >= want - 5 && got <= want + 5 && (got != now || want == now); }, settleMs))
                return {Failure::VerifyFailed, "밝기를 " + std::to_string(want) + "(으)로 바꾸라고 했지만 다시 읽어 보니 " + std::to_string(got) + "이야."};
            return pc::told("밝기 " + std::to_string(now) + " → " + std::to_string(got), changed("화면 밝기", a == Action::BrightnessSet, now, got));
        }
        if (mediaAct(a)) {
            const Media before = dev->media();
            if (a == Action::MediaNow) {  // 읽기만 한다. 제목·가수는 material(작업 기록에 남지 않는 사본)로만 돌려준다
                if (!before.session) return {Failure::NoTarget, "재생 중인 앱이 없어."};
                const std::string song = songLines(before.track);
                pc::Done d = pc::told(before.playing ? "재생 중" : "멈춤", std::string(before.playing ? "지금 재생 중이야." : "지금은 멈춰 있어.") + (song.empty() ? " 곡 이름은 앱이 알려 주지 않았어." : " 곡 이름은 아래에 적어 뒀어."));
                d.material = song;
                return d;
            }
            if (!dev->mediaSend(a)) return {Failure::ExecFailed, "재생 중인 앱이 명령을 받지 않았어."};
            Media after;
            const bool ok = settle([&] { after = dev->media(); return a == Action::MediaToggle ? after.playing != before.playing : after.track != before.track; }, mediaMs);
            if (!ok) return {Failure::VerifyFailed, a == Action::MediaToggle ? "재생 상태가 바뀌지 않았어." : a == Action::MediaNext ? "곡이 바뀌지 않았어."
                                                                                                         : "곡이 바뀌지 않았어. 앱에 따라 같은 곡을 처음부터 다시 틀었을 수도 있어."};
            const char* s = a == Action::MediaToggle ? (after.playing ? "재생했어." : "멈췄어.") : a == Action::MediaNext ? "다음 곡으로 넘겼어." : "이전 곡으로 돌렸어.";
            return pc::told(s, s);
        }
        if (a == Action::SysTime) {
            const std::tm m = dev->now();
            if (m.tm_year < 100 || m.tm_mday < 1) return {Failure::VerifyFailed, "시계를 읽지 못했어."};
            static const char* days[] = {"일", "월", "화", "수", "목", "금", "토"};
            const int h = m.tm_hour % 12 == 0 ? 12 : m.tm_hour % 12;
            char s[96]; std::snprintf(s, sizeof s, "%d년 %d월 %d일(%s) %s %d:%02d", m.tm_year + 1900, m.tm_mon + 1, m.tm_mday, days[m.tm_wday % 7], m.tm_hour < 12 ? "오전" : "오후", h, m.tm_min);
            return pc::told(s, std::string("지금은 ") + s + (say::finalSound(s) ? "이야." : "야."));
        }
        if (a == Action::SysBattery) {
            const Battery b = dev->battery();
            if (!b.present) return {Failure::NoTarget, "배터리가 없는 PC야."};
            if (b.percent < 0 || b.percent > 100) return {Failure::VerifyFailed, "배터리 잔량을 읽지 못했어."};
            return pc::told("배터리 " + std::to_string(b.percent) + "%" + (b.charging ? ", 충전 중" : b.plugged ? ", 전원 연결됨(충전 안 함)" : ", 전원 연결 안 됨"),
                            "지금 배터리는 " + std::to_string(b.percent) + "%야. " + (b.charging ? "충전하고 있어." : b.plugged ? "전원에 연결돼 있어." : "전원에는 연결돼 있지 않아."));
        }
        if (a == Action::SysMemory) return topPrograms(dev->programs());
        if (a == Action::SysRead) {
            if (t.path == "volume") {
                const int now = dev->volume(); if (now < 0) return {Failure::NoTarget, "소리 출력 장치가 없어."};
                const std::string s = std::to_string(now); return pc::told("볼륨 " + s, "지금 볼륨은 " + s + (say::finalSound(s) ? "이야." : "야.") + (dev->muted() == 1 ? " 음소거라 소리는 안 나." : ""));
            }
            if (t.path == "brightness") {
                const int now = dev->brightness(); if (now < 0) return {Failure::Unsupported, "이 화면은 밝기를 읽을 수 없어."};
                const std::string s = std::to_string(now); return pc::told("밝기 " + s, "지금 화면 밝기는 " + s + (say::finalSound(s) ? "이야." : "야."));
            }
            if (t.path == "uptime") {
                const long long sec = dev->upSeconds(); if (sec < 0) return {Failure::VerifyFailed, "켜진 시간을 읽지 못했어."};
                return pc::told("켜진 지 " + span(sec), "이 PC는 켜진 지 " + span(sec) + " 됐어. 빠른 시작을 쓰면 마지막으로 다시 시작한 때부터 셀 수도 있어.");
            }
            const unsigned long long ram = dev->ram(); const std::string win = dev->windows(); if (!ram && win.empty()) return {Failure::VerifyFailed, "PC 사양을 읽지 못했어."};
            const std::string size = std::to_string((ram + (1ull << 29)) >> 30) + "GB";
            return pc::told("램 " + (ram ? size : "읽지 못함") + " · " + (win.empty() ? "Windows 판 읽지 못함" : win), (ram ? "램은 " + size + "야." : std::string("램 크기는 읽지 못했어.")) + (win.empty() ? " Windows 판은 읽지 못했어." : " Windows는 " + win + " 판이야."));
        }
        const std::vector<Drive> ds = dev->drives();  // SysDisk
        if (ds.empty()) return {Failure::NoTarget, "남은 공간을 읽을 드라이브가 없어."};
        std::string s, talk;
        for (const Drive& d : ds) talk += (talk.empty() ? "" : " ") + d.name.substr(0, d.name.find(':')) + " 드라이브는 " + gb(d.freeBytes) + " 남았어. 전체는 " + gb(d.totalBytes) + "야.";
        for (const Drive& d : ds) s += (s.empty() ? "" : " · ") + d.name + " " + gb(d.freeBytes) + " 남음(전체 " + gb(d.totalBytes) + ")";
        return pc::told(s, talk);
    }

private:
    // 다시 읽은 값으로 말한다: "볼륨을 30으로 맞췄어.", "볼륨은 이미 100이야."
    static std::string changed(const std::string& what, bool set, int from, int got) {
        const std::string n = std::to_string(got);
        if (!set && from == got) return say::eun(what) + " 이미 " + n + (say::finalSound(n) ? "이야." : "야.");
        return say::eul(what) + " " + say::ro(n) + (set ? " 맞췄어." : got > from ? " 올렸어." : " 내렸어.");
    }
    template <class F> bool settle(F ok, int ms) {  // 바로 맞으면 기다리지 않는다
        for (int waited = 0;; waited += 100) {
            if (ok()) return true;
            if (waited >= ms) return false;
            dev->wait(100);
        }
    }
};

}  // namespace sysctl
