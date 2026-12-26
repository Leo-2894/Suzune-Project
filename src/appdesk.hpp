#pragma once
// 시험과 측정(--app-eval-run)용 가짜 PC(Issue #144 v18 §6). 글로 적은 상태에서 앱별 소리·재생·설정 창·스팀 목록을 만들고, 하려던 일을 부른 차례대로 적는다.
// 이 PC의 소리·재생·창·스팀은 읽지도 바꾸지도 않는다. 시간은 가짜라서 30초를 기다리는 길도 바로 끝난다. 넣는 꼴은 tools/app-eval/README.md 에 있다.
#include <sstream>
#include "appctl.hpp"

namespace appdesk {

struct Fake : appctl::Pc {
    struct Sound { appctl::Voice v; int was = 0; bool wasMuted = false, stuck = false; };
    struct Play { appctl::Player p; bool was = false, stuck = false; int song = 0; std::string moved; };
    struct Steam { appctl::Game g; bool starts = false, running = false; };
    std::vector<Sound> sounds; std::vector<Play> plays; std::vector<Steam> steam; std::vector<std::string> tried, menu;
    struct Flash { std::string name, at; bool chat = false, stuck = false; };  // 알림으로 깜빡인 앱(#159). at: 보임, 최소화, 닫힘, 트레이
    std::vector<Flash> flashes; std::vector<std::string> windows; bool watching = false;  // windows: 열린 창의 이름
    int master = 50, masterWas = 50, dark = 0, darkWas = 0; bool steamHere = false, opens = true, front = false; double time = 0;

    std::string load(const std::string& state) {  // 상태 글. 틀리면 까닭을 돌려준다
        std::istringstream in(state); int n = 0;
        for (std::string line; std::getline(in, line);) {
            ++n; if (!line.empty() && line.back() == '\r') line.pop_back();
            if (line.empty() || line[0] == '#') continue;
            std::vector<std::string> f; for (size_t p = 0; p <= line.size();) { const size_t q = (std::min)(line.find('\t', p), line.size()); f.push_back(pc::trimmed(line.substr(p, q - p))); p = q + 1; }
            const std::string bad = std::to_string(n) + "번째 줄: ";
            const auto num = [&](size_t i, int max) { return i < f.size() && !f[i].empty() && f[i].size() < 7 && f[i].find_first_not_of("0123456789") == std::string::npos && std::stoi(f[i]) <= max ? std::stoi(f[i]) : -1; };
            const bool stuck = f.back() == "안 바뀜";
            if (f[0] == "소리") {
                if (f.size() != 8 && !(f.size() == 9 && stuck)) return bad + "소리 줄은 여덟 칸이야(끝에 '안 바뀜'을 더할 수 있어)";
                Sound s; s.v.id = std::to_string(sounds.size() + 1); s.v.device = f[1]; if (f[2] != "-") s.v.names = {f[2]}; s.v.exe = f[3]; if (f[4] != "-") s.v.parent = f[4];
                if (num(5, 100) < 0 || num(6, 1) < 0 || num(7, 1) < 0) return bad + "볼륨은 0~100, 음소거와 내는 중은 0이나 1이야";
                s.v.volume = s.was = num(5, 100); s.v.muted = s.wasMuted = num(6, 1) == 1; s.v.active = num(7, 1) == 1; s.stuck = stuck; sounds.push_back(s);
            } else if (f[0] == "재생") {
                if (f.size() != 9 && !(f.size() == 10 && stuck)) return bad + "재생 줄은 아홉 칸이야(끝에 '안 바뀜'을 더할 수 있어)";
                Play p; p.p.app = f[2]; if (f[1] != "-") p.p.names = {f[1]};
                if ((f[3] != "재생" && f[3] != "멈춤") || num(4, 999999) < 0 || num(5, 999999) < 0 || num(6, 999999) < 0 || num(7, 1) < 0 || num(8, 1) < 0) return bad + "상태는 재생이나 멈춤, 자리·적은 때·길이는 초, 나머지는 0이나 1이야";
                p.p.playing = p.was = f[3] == "재생"; p.p.pos = num(4, 999999); p.p.at = -num(5, 999999); p.p.end = num(6, 999999); p.p.seekable = num(7, 1) == 1; p.p.current = num(8, 1) == 1; p.stuck = stuck; plays.push_back(p);
            } else if (f[0] == "설정 창" && f.size() == 2 && (f[1] == "열림" || f[1] == "안 열림")) opens = f[1] == "열림";
            else if (f[0] == "앱" && f.size() == 2 && !f[1].empty()) menu.push_back(f[1]);  // 시작 메뉴에 더 있는 앱(--app-eval-run)
            else if (f[0] == "창" && f.size() == 2 && !f[1].empty()) windows.push_back(f[1]);  // 열린 창(--app-eval-run)
            else if (f[0] == "지켜보기" && f.size() == 2 && (f[1] == "켬" || f[1] == "끔")) watching = f[1] == "켬";
            else if (f[0] == "깜빡임") {
                if ((f.size() != 4 && !(f.size() == 5 && stuck)) || f[1].empty() || num(2, 1) < 0 || (f[3] != "보임" && f[3] != "최소화" && f[3] != "닫힘" && f[3] != "트레이")) return bad + "깜빡임 줄은 앱 이름, 표에 있는가(0·1), 보임·최소화·닫힘·트레이야(끝에 '안 바뀜'을 더할 수 있어)";
                flashes.push_back({f[1], f[3], num(2, 1) == 1, stuck}); if (f[3] == "보임" || f[3] == "최소화") windows.push_back(f[1]);
            } else if (f[0] == "스팀" && f.size() == 2 && f[1] == "비어 있음") steamHere = true;
            else if (f[0] == "스팀" && f.size() == 4 && num(1, 999999) >= 0 && num(3, 1) >= 0) { steamHere = true; steam.push_back({{f[1], f[2]}, num(3, 1) == 1, false}); }
            else if (f[0] == "전체 볼륨" && f.size() == 3 && num(1, 100) >= 0 && num(2, 1) >= 0) { master = masterWas = num(1, 100); dark = darkWas = num(2, 1); }
            else return bad + "모르는 줄이야";
        }
        return {};
    }
    std::string log() const { std::string s; for (const std::string& x : tried) s += (s.empty() ? "" : "\n") + x; return s; }
    std::string changes() const {  // 처음과 달라진 것 전부
        std::vector<std::string> v;
        if (master != masterWas) v.push_back("전체 볼륨 " + std::to_string(masterWas) + "→" + std::to_string(master));
        if (dark != darkWas) v.push_back(dark ? "전체 음소거" : "전체 음소거 풀림");
        for (const Sound& s : sounds) {
            const std::string who = "소리 " + s.v.device + " " + appctl::lower(s.v.exe) + " ";
            if (s.v.volume != s.was) v.push_back(who + std::to_string(s.was) + "→" + std::to_string(s.v.volume));
            if (s.v.muted != s.wasMuted) v.push_back(who + (s.v.muted ? "음소거" : "음소거 풀림"));
        }
        for (const Play& p : plays) {
            const std::string who = "재생 " + appctl::lower(p.p.app) + " ";
            if (p.p.playing != p.was) v.push_back(who + (p.p.playing ? "재생" : "멈춤"));
            if (p.song) v.push_back(who + (p.song > 0 ? "다음 곡" : "이전 곡"));
            if (!p.moved.empty()) v.push_back(who + p.moved);
        }
        for (const Steam& s : steam) if (s.running) v.push_back("스팀 게임 켜짐 " + s.g.id);
        std::string s; for (const std::string& x : v) s += (s.empty() ? "" : "\n") + x; return s;
    }

    std::vector<appctl::Voice> voices() override { std::vector<appctl::Voice> v; for (const Sound& s : sounds) v.push_back(s.v); return v; }
    bool setVolume(const appctl::Voice& x, int n) override { tried.push_back("소리 " + x.device + " " + appctl::lower(x.exe) + " 볼륨 " + std::to_string(n)); for (Sound& s : sounds) if (s.v.id == x.id && !s.stuck) s.v.volume = n; return true; }
    bool setMuted(const appctl::Voice& x, bool on) override { tried.push_back("소리 " + x.device + " " + appctl::lower(x.exe) + (on ? " 음소거" : " 음소거 풀기")); for (Sound& s : sounds) if (s.v.id == x.id && !s.stuck) s.v.muted = on; return true; }
    std::vector<appctl::Player> players() override {
        std::vector<appctl::Player> v;
        for (size_t i = 0; i < plays.size(); ++i) { appctl::Player p = plays[i].p; p.track = "곡 " + std::to_string(plays[i].song); p.id = p.app + "#" + std::to_string(i) + p.track; v.push_back(p); }
        return v;
    }
    bool send(const appctl::Player& x, pc::Action a, double to) override {
        using pc::Action; const std::vector<appctl::Player> now = players();
        tried.push_back("재생 " + appctl::lower(x.app) + (a == Action::MediaPlay ? " 재생" : a == Action::MediaPause ? " 멈춤" : a == Action::MediaNext ? " 다음 곡" : a == Action::MediaPrev ? " 이전 곡" : " 옮기기 " + std::to_string(static_cast<int>(to)) + "초"));
        for (size_t i = 0; i < plays.size(); ++i) if (now[i].id == x.id && !plays[i].stuck) {
            Play& p = plays[i]; const double at = p.p.pos + (p.p.playing ? time - p.p.at : 0);
            if (a == Action::MediaSeek) { if (!p.p.seekable) return false; p.moved = std::to_string(static_cast<int>(at)) + "→" + std::to_string(static_cast<int>(to)) + "초"; p.p.pos = to; }
            else if (a == Action::MediaNext || a == Action::MediaPrev) { p.song += a == Action::MediaNext ? 1 : -1; p.p.pos = 0; }
            else { p.p.pos = at; p.p.playing = a == Action::MediaPlay; }
            p.p.at = time;
        }
        return true;
    }
    double clock() override { return time; }
    void wait(int ms) override { time += ms / 1000.0; }
    bool openSettings(const std::string& uri) override { tried.push_back("설정 열기 " + uri); front = opens; return true; }
    bool settingsFront() override { return front; }
    bool games(std::vector<appctl::Game>& v) override { for (const Steam& s : steam) v.push_back(s.g); return steamHere; }
    bool startGame(const std::string& id) override { tried.push_back("스팀 켜기 " + id); for (Steam& s : steam) if (s.g.id == id) s.running = s.starts; return true; }
    bool gameRunning(const std::string& id) override { for (const Steam& s : steam) if (s.g.id == id) return s.running; return false; }
};
// 앱을 말하지 않은 소리와 재생은 있던 실행기가 이 장치로 한다. 전체 볼륨을 바꾼 것도 여기에 적힌다
struct Dev : sysctl::Devices {
    std::shared_ptr<Fake> f; explicit Dev(std::shared_ptr<Fake> x) : f(std::move(x)) {}
    int volume() override { return f->master; }
    bool setVolume(int v) override { f->tried.push_back("전체 볼륨 " + std::to_string(v)); f->master = v; return true; }
    int muted() override { return f->dark; }
    bool setMuted(bool on) override { f->tried.push_back(on ? "전체 음소거" : "전체 음소거 풀기"); f->dark = on; return true; }
    sysctl::Media media() override { for (const appctl::Player& p : f->players()) if (p.current) return {true, p.playing, p.track}; return {}; }
    bool mediaSend(pc::Action a) override { for (const appctl::Player& p : f->players()) if (p.current) return f->send(p, a == pc::Action::MediaToggle ? p.playing ? pc::Action::MediaPause : pc::Action::MediaPlay : a, 0); return false; }
    void wait(int ms) override { f->wait(ms); }
};
inline std::shared_ptr<pc::Executor> wrap(std::shared_ptr<pc::Executor> base, std::shared_ptr<Fake> f) {
    return std::make_shared<appctl::Executor>(std::make_shared<sysctl::SysExecutor>(std::move(base), std::make_shared<Dev>(f)), f);
}

}  // namespace appdesk
