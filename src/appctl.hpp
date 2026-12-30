#pragma once
// 설치된 앱 하나의 소리와 재생, Windows 설정 화면 열기, 스팀 게임 켜기(Issue #144 v18 §6). 무엇을 찾고 어떻게 확인할지만 정하고, 이 PC를 읽고 바꾸는 일은 Pc 가 한다(실제: appwin.hpp, 시험: 가짜).
// - 말한 앱만 바꾼다. 찾지 못하면 전체 볼륨이나 다른 앱을 대신 바꾸지 않고 없다고 말한다. 여럿이거나 이름이 일부만 같으면 묻는다.
// - 성공은 바꾼 뒤 다시 읽은 값이 맞을 때만이다.
// - 설정 주소는 표(pc::kSettings)에서, 스팀 번호는 이 PC의 설치 목록에서만 나온다. 밖에서 적은 ms-settings:·steam:// 주소를 여는 길은 없다.
#include <cmath>
#include <functional>
#include "sysctl.hpp"

namespace appctl {

// 볼륨 믹서의 소리 하나. 한 앱이 여럿을, 여러 출력 장치에서 낼 수 있다
struct Voice {
    std::string id, device;          // 다시 찾는 이름표, 출력 장치
    std::string exe, parent;         // 소리를 내는 실행 파일("discord.exe"), 그것을 켠 다른 실행 파일(앱 안의 웹 화면이면 그 앱)
    std::string path;                // 소리의 주인인 앱의 경로(없으면 실행 파일 이름으로 가른다)
    std::vector<std::string> names;  // 화면에 보이는 이름들
    int volume = 0; bool muted = false, active = true;  // active: 지금 소리가 난다
};
// Windows 미디어 조작에 나온 재생 하나. 자리는 앱이 at(clock 의 초)에 적은 값이라, 재생 중이면 그 뒤로 흐른 만큼 더한다
struct Player {
    std::string id, app; std::vector<std::string> names;
    std::string track;  // 비교용. 결과 줄과 기록에 넣지 않는다
    bool playing = false, seekable = false, current = false;
    double pos = 0, at = 0, start = 0, end = 0, rate = 1;
};
struct Game { std::string id, name; };

struct Pc {
    virtual ~Pc() = default;
    virtual std::vector<Voice> voices() { return {}; }
    virtual bool setVolume(const Voice&, int) { return false; }
    virtual bool setMuted(const Voice&, bool) { return false; }
    virtual std::vector<Player> players() { return {}; }
    virtual bool send(const Player&, pc::Action, double) { return false; }  // 재생, 멈춤, 다음, 이전, 옮기기(자리)
    virtual double clock() { return 0; }
    virtual bool openSettings(const std::string&) { return false; }  // 표의 주소
    virtual bool settingsFront() { return false; }                   // 설정 창이 앞에 있다
    virtual bool games(std::vector<Game>&) { return false; }         // 스팀이 없으면 false
    virtual bool startGame(const std::string&) { return false; }     // 설치 목록의 번호
    virtual bool gameRunning(const std::string&) { return false; }
    virtual void wait(int) {}
};

inline std::string lower(const std::string& s) { return pc::lowerAscii(s); }
inline std::string stem(std::string exe) { exe = lower(exe.substr(exe.find_last_of("\\/") + 1)); if (pc::endsWith(exe, ".exe")) exe.resize(exe.size() - 4); return exe; }
// 이 소리의 주인: 앱 안의 웹 화면(WebView2)이 내는 소리는 그 앱의 것이다
inline std::string ownerOf(const Voice& v) { return stem(v.exe) == "msedgewebview2" ? stem(v.parent) : stem(v.exe); }
// 스즈네 자신의 목소리. 웹 화면이나 스즈네가 켠 엣지 창에서 나므로 엣지의 소리로 다루지 않는다
inline bool ownVoice(const Voice& v) { return ownerOf(v) == "suzune" || ((stem(v.exe) == "msedge" || stem(v.exe) == "chrome") && stem(v.parent) == "suzune") || (stem(v.exe) == "msedgewebview2" && v.parent.empty()); }

inline std::vector<std::string> keysOf(const std::string& name) {  // 말한 이름과 이름 표의 같은 줄
    std::string w = pc::squash(name); std::vector<std::string> k;
    for (const std::string t : {"앱", "창", "프로그램"}) if (w.size() > t.size() && pc::endsWith(w, t)) { w.resize(w.size() - t.size()); break; }
    if (w.empty()) return k;
    k.push_back(w);
    const auto add = [&](const auto& row) { if (std::any_of(row.begin(), row.end(), [&](const auto& x) { return w == x; })) for (const auto& x : row) if (std::string(x) != w) k.push_back(x); };
    for (const auto* t : {&pc::kNames(), &pc::kSoundNames()}) for (const pc::Name& r : *t) add(r.words);
    for (const pc::Site& r : pc::kSites()) add(r.words);
    for (const auto& r : pc::kBrowsers()) add(r);
    return k;
}
inline bool isBrowser(const std::vector<std::string>& names) { for (const std::string& n : names) for (const auto& r : pc::kBrowsers()) for (const std::string& k : keysOf(r[0])) if (pc::squash(n) == k) return true; return false; }

// 같은 앱끼리 묶은 것
struct Group { std::string key, label; std::vector<std::string> names; };
enum class Fit { No, Part, Same };
inline Fit fit(const Group& g, const std::vector<std::string>& keys) {
    Fit f = Fit::No;
    for (const std::string& raw : g.names) for (const std::string& k : keys) {
        const std::string n = pc::squash(raw); if (n.empty()) continue;
        if (n == k) return Fit::Same;
        if ((k.size() >= 4 && n.find(k) != std::string::npos) || (n.size() >= 6 && k.find(n) != std::string::npos) || pc::bareSame(raw, k)) f = Fit::Part;  // 문장 부호만 다르면 묻는다
    }
    return f;
}
// 말한 이름으로 먼저 찾고, 없으면 원래 이름으로 찾는다(#155 §5). same: 이름이 꼭 같다. 일부만 같으면 묻는다
struct Picked { std::vector<Group> groups; bool same = false; };
inline Picked pick(const std::vector<Group>& all, const pc::AppWords& w) {
    const auto by = [&](const std::string& name, Fit want) { std::vector<Group> v; const auto k = keysOf(name); for (const Group& g : all) if (fit(g, k) == want) v.push_back(g); return v; };
    if (auto v = by(w.said, Fit::Same); !v.empty()) return {v, true};
    const std::string other = pc::listedApp(pc::squash(w.said)) && pc::listedApp(pc::squash(w.real)) && !pc::sameName(w.said, w.real) ? std::string() : w.real;  // 아는 이름에 다른 앱의 이름을 붙였다("유튜브 > Google Chrome"): 모델의 잘못이라 쓰지 않는다
    auto real = other.empty() ? std::vector<Group>{} : by(other, Fit::Same); auto part = by(w.said, Fit::Part);
    if (!real.empty()) { for (const Group& g : part) if (std::none_of(real.begin(), real.end(), [&](const Group& x) { return x.key == g.key; })) real.push_back(g); return {real, true}; }
    if (part.empty() && !other.empty()) part = by(other, Fit::Part);
    return {part, false};
}
// 화면과 말에 쓰는 이름: 사용자가 부른 이름이 그 앱의 이름과 꼭 같으면 그대로, 아니면 앱의 이름
inline std::string nameFor(const Group& g, const pc::AppWords& w) { return !w.said.empty() && fit(g, keysOf(w.said)) == Fit::Same && !pc::siteOfName(w.said) ? w.said : g.label; }
inline std::string shownName(const std::vector<std::string>& names, const std::string& exe) {  // 이름 표의 한국어 이름, 없으면 첫 이름
    for (const std::string& n : names) { for (const auto& r : pc::kBrowsers()) for (const std::string& x : r) if (pc::squash(n) == x) return r.back(); for (const pc::Name& r : pc::kNames()) for (const char* x : r.words) if (pc::squash(n) == x) return r.words[0]; }
    return names.empty() || names[0].empty() ? exe : names[0];
}
inline std::string gameKey(const std::string& s) {  // 게임 이름을 견줄 꼴: 빈칸, 문장 부호, 상표 표시를 뺀다
    std::string t = pc::lowerAscii(s), o;
    for (const std::string m : {"\xE2\x84\xA2", "\xC2\xAE", "\xC2\xA9", "\xE2\x80\x99", "\xE2\x80\x93", "\xE2\x80\x94", "\xEF\xBC\x9A"}) for (size_t p; (p = t.find(m)) != std::string::npos;) t.erase(p, m.size());
    for (const unsigned char c : t) if (c >= 0x80 || std::isalnum(c)) o += static_cast<char>(c);
    return o;
}
inline std::string bareGame(const std::string& name) {  // "별빛 항해 게임" → "별빛 항해". 이름 자체가 그렇게 끝나는 게임은 부른 쪽이 먼저 찾는다
    std::string s = pc::trimmed(name);
    for (const std::string t : {"이라는 게임", "라는 게임", "게임", "game"}) if (s.size() > t.size() && pc::endsWith(pc::lowerAscii(s), t)) { s = pc::trimmed(s.substr(0, s.size() - t.size())); break; }
    for (const std::string h : {"스팀 게임 ", "스팀게임 ", "게임 "}) if (s.size() > h.size() && s.rfind(h, 0) == 0) { s = pc::trimmed(s.substr(h.size())); break; }
    return s;
}
inline std::string clockText(double s) { char b[32]; const int n = static_cast<int>(s); if (n >= 3600) std::snprintf(b, sizeof b, "%d:%02d:%02d", n / 3600, n / 60 % 60, n % 60); else std::snprintf(b, sizeof b, "%d:%02d", n / 60, n % 60); return b; }

struct Executor : pc::Executor {
    Executor(std::shared_ptr<pc::Executor> b, std::shared_ptr<Pc> p) : base(b ? std::move(b) : std::make_shared<pc::Executor>()), pc_(std::move(p)) {}
    std::shared_ptr<pc::Executor> base;
    std::shared_ptr<Pc> pc_;
    std::function<bool(const std::string&)> site = [](const std::string& n) { return pc::siteOfName(n); };  // 목록 사이트의 이름인가
    int settleMs = 1500, mediaMs = 3000, windowMs = 8000, gameMs = 30000;

    static bool mine(pc::Action a, const std::string& words) { return pc::newAction(a) || a == pc::Action::MediaNext || a == pc::Action::MediaPrev || ((pc::soundAction(a) || a == pc::Action::MediaToggle) && !pc::appWords(a, words).said.empty()); }
    bool supports(pc::Action a) const override { return pc::newAction(a) || base->supports(a); }

    pc::Found find(pc::Action a, const std::string& words) override {
        using pc::Action; using pc::Failure;
        if (!mine(a, words)) return base->find(a, words);
        if (a == Action::SettingsOpen) {
            if (const pc::Setting* r = pc::settingOf(words)) return {Failure::None, "", {pc::Target{std::string(r->name) + " 설정", std::string("setting:") + r->name, "", 0, 0}}};
            return {Failure::Unsupported, "그 설정 화면은 열 수 없어.\n열 수 있는 화면: " + pc::settingList(), {}};
        }
        if (a == Action::SteamPlay) return findGame(words);
        const pc::AppWords w = pc::appWords(a, words);
        return pc::soundAction(a) ? findVoice(a, w) : findPlayer(a, w);
    }
    pc::Done run(pc::Action a, const pc::Target& t) override {
        using pc::Action;
        if (a == Action::SettingsOpen) return openSetting(t);
        if (a == Action::SteamPlay) return startGame(t);
        if (t.path.rfind("sound:", 0) == 0) return changeVoice(a, t);
        if (t.path.rfind("player:", 0) == 0) return changePlayer(a, t);
        return base->run(a, t);
    }

private:
    struct Left { bool mute = false; std::map<std::string, int> was, now; };  // 앱마다, 마지막으로 바꾸기 전과 바꾼 뒤의 소리. 메모리에만 둔다
    std::map<std::string, Left> left_; std::mutex leftMu_;
    // ---- 소리(§6-1) ----
    static std::string voiceKey(const Voice& v) { return v.path.empty() ? ownerOf(v) : lower(v.path); }
    static std::vector<Group> voiceGroups(const std::vector<Voice>& vs) {
        std::vector<Group> out;
        for (const Voice& v : vs) {
            if (ownVoice(v)) continue;
            const std::string key = voiceKey(v), who = ownerOf(v); if (who.empty()) continue;
            auto it = std::find_if(out.begin(), out.end(), [&](const Group& g) { return g.key == key; });
            if (it == out.end()) { out.push_back({key, "", {}}); it = out.end() - 1; }
            it->names.insert(it->names.end(), v.names.begin(), v.names.end());
            it->names.push_back(who);
        }
        for (Group& g : out) g.label = shownName(g.names, g.names.back());
        return out;
    }
    pc::Found findVoice(pc::Action a, const pc::AppWords& w) {
        using pc::Failure;
        const int v = sysctl::percentOf(w.value);
        const std::string turn = a == pc::Action::VolumeSet ? soundsay::shown(w.value) : std::string();
        if (turn.empty() && ((a == pc::Action::VolumeSet && v < 0) || (!w.value.empty() && v < 0))) return {Failure::NoTarget, "값(0~100)을 알아듣지 못했어.", {}};
        const std::vector<Group> all = voiceGroups(pc_->voices());
        const std::string value = !turn.empty() ? w.value : v < 0 ? "" : std::to_string(v);
        const auto items = [&](const std::vector<Group>& gs, bool unsure) {
            pc::Found f;
            for (const Group& g : gs) {
                const std::string name = nameFor(g, w), same = std::count_if(gs.begin(), gs.end(), [&](const Group& x) { return nameFor(x, w) == name; }) > 1 ? " (" + stem(g.key) + ")" : "";
                pc::Target t{name + same + " 소리" + turn, "sound:" + g.key, name, 0, 0, value}; t.unsure = unsure; f.items.push_back(t);
            }
            return f;
        };
        const std::string sq = pc::squash(w.said);
        if (pc::anyBrowser(sq)) {
            std::vector<Group> b; for (const Group& g : all) if (isBrowser(g.names)) b.push_back(g);
            return b.empty() ? pc::Found{Failure::NoTarget, "지금 소리를 내는 앱 중에 브라우저가 없어.", {}} : items(b, false);
        }
        const bool onSite = site && site(w.said);
        const Picked p = pick(all, w);
        if (!p.groups.empty() && (p.same || !onSite)) return items(p.groups, !p.same);
        if (onSite) {  // 브라우저는 탭끼리 소리가 나뉘지 않는다: 전체가 바뀐다고 알리고 묻는다
            std::vector<Group> b; for (const Group& g : all) if (isBrowser(g.names)) b.push_back(g);
            if (b.empty()) return {Failure::NoTarget, "지금 소리를 내는 앱 중에 " + say::i(w.said) + " 없어.", {}};
            pc::Found f = items(b, true); std::string who; for (const Group& g : b) who += (who.empty() ? "" : ", ") + g.label;
            f.say = w.said + " 소리만 따로 바꿀 수는 없어. " + (b.size() == 1 ? who + " 전체 소리가 바뀌어." : "고른 브라우저의 전체 소리가 바뀌어."); f.why = f.say;
            return f;
        }
        return {Failure::NoTarget, "지금 소리를 내는 앱 중에 " + say::i(w.said) + " 없어.", {}};
    }
    std::vector<Voice> voicesOf(const std::string& key) {  // 그 앱의 소리 전부. 소리가 나는 장치가 있으면 그 장치의 것만
        std::vector<Voice> v; for (const Voice& x : pc_->voices()) if (!ownVoice(x) && voiceKey(x) == key) v.push_back(x);
        std::set<std::string> on; for (const Voice& x : v) if (x.active) on.insert(x.device);
        if (!on.empty()) v.erase(std::remove_if(v.begin(), v.end(), [&](const Voice& x) { return !on.count(x.device); }), v.end());
        return v;
    }
    pc::Done changeVoice(pc::Action a, const pc::Target& t) {
        using pc::Action; using pc::Failure;
        const std::string key = t.path.substr(6), what = t.title + " 소리"; const std::vector<Voice> before = voicesOf(key);
        if (before.empty()) return {Failure::NoTarget, "지금 소리를 내는 앱 중에 " + say::i(t.title) + " 없어."};
        const auto idOf = [](const Voice& x) { return x.device + "\n" + x.id; }; std::map<std::string, int> past, old;
        if (t.to == soundsay::kBack) {
            Left l; { std::lock_guard<std::mutex> lk(leftMu_); if (const auto it = left_.find(key); it != left_.end()) l = it->second; }
            if (l.now.empty()) return {Failure::NoTarget, soundsay::kNoBack};
            for (const Voice& x : before) if (const auto it = l.now.find(idOf(x)); it == l.now.end() || (l.mute ? static_cast<int>(x.muted) != it->second : std::abs(x.volume - it->second) > 1)) return {Failure::NoTarget, soundsay::kMoved};
            if (l.mute) a = std::any_of(l.was.begin(), l.was.end(), [](const auto& x) { return x.second == 0; }) ? Action::Unmute : Action::Mute; else past = l.was;
        }
        const bool mute = a == Action::Mute, muting = mute || a == Action::Unmute, quiet = std::none_of(before.begin(), before.end(), [](const Voice& v) { return v.active; });
        const int v = sysctl::percentOf(t.to); std::map<std::string, int> want, was; bool all = true;
        for (const Voice& x : before) {
            const std::string id = x.device + "\n" + x.id;
            want[id] = muting ? mute : t.to == soundsay::kHalf ? x.volume / 2 : !past.empty() ? past[id] : a == Action::VolumeSet ? v : sysctl::clamp100(x.volume + (a == Action::VolumeUp ? 1 : -1) * (v < 0 ? 10 : v));
            was[id] = x.volume; old[id] = muting ? static_cast<int>(x.muted) : x.volume;
            all = (muting ? x.muted == mute || pc_->setMuted(x, mute) : x.volume == want[id] || pc_->setVolume(x, want[id])) && all;
        }
        std::vector<Voice> now; const auto right = [&](const Voice& x) { const auto it = want.find(x.device + "\n" + x.id); return it == want.end() || (muting ? x.muted == mute : (std::abs(x.volume - it->second) <= 1 && (x.volume != was[it->first] || it->second == was[it->first]))); };  // 1을 바꾸라고 했는데 그대로인 것은 맞은 것이 아니다
        const auto read = [&] { now.clear(); size_t seen = 0; for (const Voice& x : pc_->voices()) if (want.count(x.device + "\n" + x.id)) { now.push_back(x); ++seen; } return seen == want.size() && std::all_of(now.begin(), now.end(), right); };
        if (!settle(read, settleMs)) {
            const bool some = std::any_of(now.begin(), now.end(), right) && now.size() > 1;
            return {all ? Failure::VerifyFailed : Failure::ExecFailed, now.empty() ? what + "를 바꾸는 사이에 그 앱의 소리가 없어져서 확인하지 못했어." : some ? what + "가 여럿인데 일부만 바뀌었어." : what + "를 바꾸라고 했지만 다시 읽어 보니 " + (muting || now[0].volume == was[now[0].device + "\n" + now[0].id] ? "그대로야." : "시킨 값이 아니야.")};
        }
        { std::lock_guard<std::mutex> lk(leftMu_); left_[key] = {muting, old, want}; }
        const std::string rest = quiet ? " 지금은 소리를 내고 있지 않아." : "";
        const auto same = [&](const Voice& x) { return muting ? x.muted == mute : x.volume == want[x.device + "\n" + x.id]; };
        const bool still = std::all_of(before.begin(), before.end(), same);
        if (muting) { const std::string s = still ? say::eun(what) + (mute ? " 이미 꺼져 있어." : " 이미 켜져 있어.") : what + (mute ? "를 껐어." : "를 다시 켰어."); return pc::told(s, s + rest); }
        const auto range = std::minmax_element(now.begin(), now.end(), [](const Voice& x, const Voice& y) { return x.volume < y.volume; });
        const int lo = range.first->volume, hi = range.second->volume, from = std::max_element(before.begin(), before.end(), [](const Voice& x, const Voice& y) { return x.volume < y.volume; })->volume;
        const std::string n = std::to_string(hi); std::string s;
        if (still && a != Action::VolumeSet) s = say::eun(what) + " 이미 " + n + (say::finalSound(n) ? "이야." : "야.");
        else if (hi - lo > 1) s = what + "를 " + (a == Action::VolumeUp ? "올렸어." : "줄였어.") + " 소리가 여럿이라 " + std::to_string(lo) + "~" + n + (say::finalSound(n) ? "이야." : "야.");
        else s = what + "를 " + say::ro(n) + (a == Action::VolumeSet ? " 맞췄어." : a == Action::VolumeUp ? " 올렸어." : " 줄였어.");
        const bool off = std::any_of(now.begin(), now.end(), [](const Voice& x) { return x.muted; });
        return pc::told("볼륨 " + std::to_string(from) + " → " + n + (off ? " (음소거 중)" : ""), s + (off ? " 아직 음소거라 소리는 안 나." : rest));
    }

    // ---- 재생(§6-2) ----
    double where(const Player& p) { double x = p.pos + (p.playing ? (pc_->clock() - p.at) * p.rate : 0); if (p.end > p.start) x = (std::min)((std::max)(x, p.start), p.end); return x; }
    static Group playerGroup(const Player& p) { Group g{lower(p.app), "", p.names}; g.names.push_back(stem(p.app)); g.label = shownName(g.names, stem(p.app)); return g; }
    pc::Found findPlayer(pc::Action a, const pc::AppWords& w) {
        using pc::Action; using pc::Failure;
        if (a == Action::MediaSeek && !seconds(w.value)) return {Failure::NoTarget, "몇 초를 옮길지 알아듣지 못했어.", {}};
        const std::vector<Player> all = pc_->players();
        if (w.said.empty()) {
            for (const Player& p : all) if (p.current) return {Failure::None, "", {target(p, "", w.value)}};
            return {Failure::NoTarget, "재생 중인 앱이 없어.", {}};
        }
        std::vector<Group> gs; for (const Player& p : all) { const Group g = playerGroup(p); if (std::none_of(gs.begin(), gs.end(), [&](const Group& x) { return x.key == g.key; })) gs.push_back(g); }
        Picked got = pick(gs, w); const bool onSite = !pc::anyBrowser(pc::squash(w.said)) && site && site(w.said) && !got.same;
        if (onSite || pc::anyBrowser(pc::squash(w.said))) { got = {{}, true}; for (const Group& g : gs) if (isBrowser(g.names)) got.groups.push_back(g); }  // 사이트의 재생은 브라우저가 낸 것에서만 찾는다
        std::vector<std::pair<Player, std::string>> hits;
        for (const Player& p : all) for (const Group& g : got.groups) if (g.key == lower(p.app)) hits.push_back({p, nameFor(g, w)});
        if (hits.empty()) return {Failure::NoTarget, "지금 재생을 다룰 수 있는 앱 중에 " + say::i(w.said) + " 없어.", {}};
        const auto keep = [&](bool playing) { if (std::any_of(hits.begin(), hits.end(), [&](const auto& h) { return h.first.playing == playing; })) hits.erase(std::remove_if(hits.begin(), hits.end(), [&](const auto& h) { return h.first.playing != playing; }), hits.end()); };
        keep(true);  // 재생 중인 것이 먼저다. "틀어"인데 이미 재생 중이면 그대로 두고 그렇다고 말한다
        pc::Found f; if (hits.size() > pc::kMaxChoices) hits.resize(pc::kMaxChoices);
        for (const auto& h : hits) {
            pc::Target t = target(h.first, h.second, w.value); t.unsure = !got.same;
            if (hits.size() > 1) t.label += std::string(h.first.playing ? " · 재생 중 " : " · 멈춤 ") + clockText(where(h.first)) + (h.first.end > h.first.start ? " / " + clockText(h.first.end - h.first.start) : "");
            f.items.push_back(t);
        }
        return f;
    }
    static pc::Target target(const Player& p, const std::string& name, const std::string& value) { return {name.empty() ? "지금 재생 중인 앱" : name, "player:" + p.id, name, 0, 0, value}; }
    static int seconds(const std::string& s) { int n = 0; for (const char c : s) if (c >= '0' && c <= '9') n = (std::min)(n * 10 + (c - '0'), 100000); return s.empty() || (s[0] != '-' && s[0] != '+') ? 0 : s[0] == '-' ? -n : n; }
    bool again(const Player& was, Player& now) {  // 같은 재생을 다시 읽는다. 곡이 바뀌면 이름표가 바뀔 수 있어서 그 앱의 재생이 하나면 그것으로 본다
        std::vector<Player> same; for (const Player& p : pc_->players()) { if (p.id == was.id) { now = p; return true; } if (lower(p.app) == lower(was.app)) same.push_back(p); }
        if (same.size() != 1) return false;
        now = same[0]; return true;
    }
    pc::Done changePlayer(pc::Action a, const pc::Target& t) {
        using pc::Action; using pc::Failure;
        Player p; bool found = false; for (const Player& x : pc_->players()) if ("player:" + x.id == t.path) { p = x; found = true; break; }
        const std::string& app = t.title; const std::string it = app.empty() ? "" : say::eul(app) + " ";
        if (!found) return {Failure::NoTarget, app.empty() ? "그사이 재생 중이던 것이 바뀌어서 그대로 뒀어." : "그사이 " + app + "에서 재생하던 것이 바뀌어서 그대로 뒀어."};
        const std::string no = (app.empty() ? std::string("재생 중인 앱이") : say::i(app)) + " 명령을 받지 않았어."; Player now;
        if (a == Action::MediaToggle) a = p.playing ? Action::MediaPause : Action::MediaPlay;  // "재생/일시정지"
        if (a == Action::MediaPlay || a == Action::MediaPause) {
            const bool play = a == Action::MediaPlay; const std::string state = app.empty() ? "" : say::eun(app) + " ";
            if (p.playing == play) { const std::string s = state + (play ? "이미 재생 중이야." : "이미 멈춰 있어."); return pc::told(s, s); }
            if (!pc_->send(p, a, 0)) return {Failure::ExecFailed, no};
            if (!settle([&] { return again(p, now) && now.playing == play; }, mediaMs)) return {Failure::VerifyFailed, play ? "재생하라고 했는데 재생되는 건 확인하지 못했어." : "멈추라고 했는데 멈춘 건 확인하지 못했어."};
            const std::string s = it + (play ? "재생했어." : "멈췄어."); return pc::told(s, s);
        }
        if (a == Action::MediaNext || a == Action::MediaPrev) {
            if (!pc_->send(p, a, 0)) return {Failure::ExecFailed, no};
            if (!settle([&] { return again(p, now) && now.track != p.track; }, mediaMs)) return {Failure::VerifyFailed, a == Action::MediaNext ? "곡이 바뀌지 않았어." : "곡이 바뀌지 않았어. 앱에 따라 같은 곡을 처음부터 다시 틀었을 수도 있어."};
            const std::string s = it + (a == Action::MediaNext ? "다음 곡으로 넘겼어." : "이전 곡으로 돌렸어."); return pc::told(s, s);
        }
        const int by = seconds(t.to); const std::string who = app.empty() ? "지금 재생 중인 앱" : app;
        if (!p.seekable || p.end <= p.start) return {Failure::Unsupported, say::eun(who) + " 앞뒤로 옮기는 걸 안 받아 줘."};
        const double from = where(p), want = (std::min)((std::max)(from + by, p.start), p.end), moved = std::abs(want - from);
        if (moved < 1) { const std::string s = by < 0 ? "이미 처음이야." : "이미 끝이야."; return pc::told(s, s); }
        const double sent = pc_->clock();
        if (!pc_->send(p, a, want)) return {Failure::ExecFailed, say::eun(who) + " 앞뒤로 옮기는 걸 안 받아 줘."};
        const auto there = [&] {  // 옮기지 않았을 때의 자리와 헷갈리지 않게, 옮긴 거리의 반 안에서만 맞다고 본다
            if (!again(p, now) || now.track != p.track) return false;
            const double right = (std::min)(want + (now.playing ? (pc_->clock() - sent) * now.rate : 0), p.end); const double at = where(now), alone = (std::min)(from + (p.playing ? (pc_->clock() - sent) * p.rate : 0), p.end), off = std::abs(at - right);
            return off <= (std::min)(2.0, moved / 2) && std::abs(at - alone) > off;  // 끝에 가까우면 저절로 흘러서도 그 자리에 닿는다
        };
        if (!settle(there, mediaMs)) return {Failure::VerifyFailed, "옮기라고 했는데 자리가 바뀐 건 확인하지 못했어."};
        const int whole = static_cast<int>(moved + 0.5), asked = std::abs(by); const bool edge = asked - whole > 1;
        const std::string span = (asked >= 60 ? std::to_string(asked / 60) + "분" + (asked % 60 ? " " : "") : "") + (asked % 60 || asked < 60 ? std::to_string(asked % 60) + "초" : "");
        const std::string s = it + (edge ? (by < 0 ? "처음까지 되감았어." : "끝까지 옮겼어.") : span + (by < 0 ? " 되감았어." : " 앞으로 옮겼어."));
        return pc::told(s, s);
    }

    static pc::Done unsure(const std::string& s) { pc::Done d = pc::told(s, s); d.fail = pc::Failure::VerifyFailed; return d; }  // 시키기는 했고 됐는지는 모른다: "했어"라고도 "못 했어"라고도 하지 않는다

    // ---- 설정 화면(§6-3) ----
    pc::Done openSetting(const pc::Target& t) {
        using pc::Failure;
        const pc::Setting* r = t.path.rfind("setting:", 0) == 0 ? pc::settingOf(t.path.substr(8)) : nullptr;
        if (!r || t.path != std::string("setting:") + r->name) return {Failure::Unsupported, "그 설정 화면은 열 수 없어."};
        if (!pc_->openSettings(r->uri)) return {Failure::ExecFailed, "설정 화면을 열지 못했어."};
        pc_->wait(300);  // 이미 앞에 있던 설정 창이 화면을 바꿀 틈
        if (!settle([&] { return pc_->settingsFront(); }, windowMs)) return unsure(std::string(r->name) + " 설정을 열라고 했어. 설정 창이 앞에 왔는지는 확인하지 못했어.");  // 화면이 잠긴 때도 이 길이다
        return pc::told("설정 창이 앞에 온 것을 확인했어.", std::string(r->name) + " 설정을 열었어.");
    }

    // ---- 스팀 게임(§6-4) ----
    pc::Found findGame(const std::string& words) {
        using pc::Failure;
        std::vector<Game> all; std::string said = pc::saidName(words), real = words.find('>') == std::string::npos ? std::string() : pc::trimmed(words.substr(words.find('>') + 1));
        if (!pc_->games(all)) return {Failure::NoTarget, "이 PC에서 스팀을 찾지 못했어.", {}};
        const auto by = [&](const std::string& name, bool whole) { std::vector<Game> v; const std::string k = gameKey(name); if (k.empty() || (!whole && k.size() < 4)) return v; for (const Game& g : all) { const std::string n = gameKey(g.name); if (whole ? n == k : n != k && n.find(k) != std::string::npos) v.push_back(g); } return v; };
        std::vector<Game> hits = by(said, true); bool same = true;
        if (hits.empty()) { said = bareGame(said); hits = by(said, true); }  // 이름 뒤에 붙인 "게임"은 뗀다
        if (hits.empty()) { hits = by(real, true); if (hits.empty()) { real = bareGame(real); hits = by(real, true); } for (const Game& g : by(said, false)) if (!hits.empty() && std::none_of(hits.begin(), hits.end(), [&](const Game& x) { return x.id == g.id; })) hits.push_back(g); }
        if (hits.empty()) { same = false; hits = by(said, false); if (hits.empty()) hits = by(real, false); }
        if (hits.empty()) return {Failure::NoTarget, "설치된 스팀 게임 중에 " + say::i(said) + " 없어.", {}};
        pc::Found f; for (const Game& g : hits) { pc::Target t{g.name, "steam:" + g.id, "", 0, 0}; t.unsure = !same; f.items.push_back(t); }
        for (size_t i = 0; i < f.items.size(); ++i) if (std::count_if(hits.begin(), hits.end(), [&](const Game& g) { return g.name == hits[i].name; }) > 1) f.items[i].label += " (번호 " + hits[i].id + ")";
        return f;
    }
    pc::Done startGame(const pc::Target& t) {
        using pc::Failure;
        std::vector<Game> all; if (!pc_->games(all)) return {Failure::NoTarget, "이 PC에서 스팀을 찾지 못했어."};
        const auto g = std::find_if(all.begin(), all.end(), [&](const Game& x) { return "steam:" + x.id == t.path; });
        if (g == all.end()) return {Failure::NoTarget, "설치 목록에 없는 게임이라 켜지 않았어."};
        const std::string name = t.label;
        if (pc_->gameRunning(g->id)) { const std::string s = say::eun(name) + " 이미 켜져 있어."; return pc::told(s, s); }
        if (!pc_->startGame(g->id)) return {Failure::ExecFailed, "스팀에 켜 달라고 하지 못했어."};
        if (!settle([&] { return pc_->gameRunning(g->id); }, gameMs)) return unsure("스팀에 켜 달라고 했어. 켜졌는지는 확인하지 못했어.");
        return pc::told("게임이 켜진 것을 확인했어.", name + " 켰어.");
    }

    template <class F> bool settle(F ok, int ms) {  // 바로 맞으면 기다리지 않는다
        const int step = ms > 5000 ? 500 : 100;
        for (int waited = 0;; waited += step) { if (ok()) return true; if (waited >= ms) return false; pc_->wait(step); }
    }
};

}  // namespace appctl
