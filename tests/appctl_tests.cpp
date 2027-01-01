// 설치된 앱 하나의 소리·재생, 설정 화면, 스팀 게임(Issue #144 v18 §6). 가짜 PC만 쓴다: 이 PC의 소리·재생·창·스팀을 읽거나 바꾸지 않는다. 앱과 게임 이름은 지어낸 것이거나 흔한 이름이다.
#include <windows.h>  // 제품(main.cpp)처럼 맨 먼저. windows.h 의 매크로(near, far, small)가 우리 이름을 지우면 여기서 드러난다
#include <array>
#include <cstdio>
#include "../src/appdesk.hpp"
#include "../src/files.hpp"
#include "../src/pcwin.hpp"
#include "../src/steamlib.hpp"

static int failures = 0;
#define CHECK(x) do { if (!(x)) { std::printf("FAIL %d: %s\n", __LINE__, #x); ++failures; } } while (0)
#define SAME(a, b) do { const std::string x_ = (a), y_ = (b); if (x_ != y_) { std::printf("FAIL %d\n  나온 것: %s\n  기대: %s\n", __LINE__, x_.c_str(), y_.c_str()); ++failures; } } while (0)
static bool has(const std::string& s, const std::string& k) { return s.find(k) != std::string::npos; }
using pc::Action; using pc::Failure; using pc::Status;

struct Menu : pc::Executor {  // 시작 메뉴. 켠 앱을 적는다
    std::vector<std::string> apps = {"Google Chrome", "Discord", "Spotify", "Steam", "설정", "가나다 플레이어", "메모장"}, ran;
    bool supports(Action a) const override { return a == Action::Launch || a == Action::Focus || a == Action::OpenUrl; }
    pc::Found find(Action a, const std::string& w) override {
        if (a == Action::OpenUrl) { const std::string u = files::normalUrl(pc::urlOf(w)); return u.empty() ? pc::Found{Failure::Unsupported, files::badUrl(w), {}} : pc::Found{Failure::None, "", {{u, u, "", 0, 0}}}; }
        for (const std::string& x : {pc::saidName(w), w.find('>') == std::string::npos ? std::string() : pc::trimmed(w.substr(w.find('>') + 1))}) for (const std::string& a2 : apps) if (!x.empty() && pc::sameName(x, a2)) return {Failure::None, "", {{a2, "앱:" + a2, "", 0, 0}}};
        return {Failure::NoTarget, "시작 메뉴에서 그 이름의 앱을 찾지 못했어.", {}};
    }
    pc::Done run(Action a, const pc::Target& t) override { ran.push_back(std::string(pc::actionCode(a)) + " " + t.path); return {Failure::None, ""}; }
};
struct Rig {
    std::shared_ptr<appdesk::Fake> fake = std::make_shared<appdesk::Fake>(); std::shared_ptr<Menu> menu = std::make_shared<Menu>(); pc::TaskBook book; pc::Task t;
    explicit Rig(const std::string& state) { const std::string bad = fake->load(state); if (!bad.empty()) { std::printf("상태가 틀림: %s\n", bad.c_str()); ++failures; } book.use(appdesk::wrap(menu, fake)); }
    pc::Task chat(const std::string& in, const std::string& a, const std::string& w = {}) { return t = book.propose(a, w, in, false); }
    pc::Task dot(const std::string& in, const std::string& a, const std::string& w = {}) { return t = book.propose(a, w, in, false, false, true); }
    std::string said() const { return say::result(t); }
    std::string left() const { return fake->changes(); }   // 처음과 달라진 것 전부
};
static const char* kHome =
    "소리\t스피커\t디스코드\tDiscord.exe\t-\t50\t0\t1\n"
    "소리\t스피커\tGoogle Chrome\tchrome.exe\t-\t80\t0\t1\n"
    "소리\t스피커\tSpotify\tSpotify.exe\t-\t60\t0\t1\n"
    "소리\t스피커\t-\tmsedgewebview2.exe\tsuzune.exe\t90\t0\t1\n"
    "재생\tSpotify\tSpotify.exe\t재생\t100\t20\t300\t1\t0\n"
    "재생\tGoogle Chrome\tChrome\t재생\t600\t0\t1200\t1\t1\n"
    "설정 창\t열림\n"
    "스팀\t101\t별빛 항해\t1\n스팀\t102\t별빛 항해 2\t0\n스팀\t103\tMoon Garden\t1\n";

int main() {
    std::setvbuf(stdout, nullptr, _IONBF, 0);
    // ---- 1. 말한 앱의 소리만 바뀐다 ----
    { Rig r(kHome); r.chat("디스코드 소리만 줄여 줘", "volume.down", "디스코드 > Discord"); CHECK(r.t.status == Status::Succeeded); SAME(r.said(), "디스코드 소리를 40으로 줄였어."); SAME(r.left(), "소리 스피커 discord.exe 50→40"); }
    for (const char* words : {"", "소리", "디코"}) { Rig r(kHome); r.chat("디스코드 소리만 줄여 줘", "volume.down", words); SAME(r.left(), "소리 스피커 discord.exe 50→40"); }  // 모델이 앱을 빠뜨려도
    { Rig r(kHome); r.chat("디코 소리 25로 맞춰 줘", "volume.set", "25"); SAME(r.said(), "디코 소리를 25로 맞췄어."); SAME(r.left(), "소리 스피커 discord.exe 50→25"); }
    { Rig r(kHome); r.dot("크롬 소리 20 올려", "volume.up", "크롬 > 20"); SAME(r.said(), "크롬 소리를 100으로 올렸어."); }
    { Rig r(kHome); r.dot("크롬 음소거", "mute"); SAME(r.said(), "크롬 소리를 껐어."); SAME(r.left(), "소리 스피커 chrome.exe 음소거"); r.dot("크롬 음소거", "mute", "크롬"); SAME(r.said(), "크롬 소리는 이미 꺼져 있어."); r.dot("크롬 소리 다시 켜 줘", "unmute", "크롬"); SAME(r.said(), "크롬 소리를 다시 켰어."); SAME(r.left(), ""); }
    { Rig r(kHome); r.chat("볼륨 좀 줄여 줘", "volume.down"); SAME(r.left(), "전체 볼륨 50→40"); }  // 앱을 말하지 않으면 전처럼 전체다
    { Rig r(kHome); r.chat("컴퓨터 전체 소리 30으로 해 줘", "volume.set", "30"); SAME(r.left(), "전체 볼륨 50→30"); }
    // ---- 2. 찾지 못하거나 여럿이면 아무것도 바꾸지 않는다 ----
    for (const char* act : {"volume.down", "mute", "volume.up", "unmute", "volume.set"}) for (const char* app : {"팟플레이어", "슬랙", "가나다"}) {
        const std::string n = act, in = std::string(app) + " 소리만 " + (n == "volume.down" ? "줄여 줘" : n == "mute" ? "꺼 줘" : n == "volume.up" ? "올려 줘" : n == "unmute" ? "켜 줘" : "30으로 해 줘");
        for (const std::string& w : {std::string(), n == "volume.set" ? std::string("30") : std::string(app), n == "volume.set" ? std::string(app) + " > 30" : std::string(app) + " > Potplayer"}) for (const bool dot : {false, true}) {
            Rig r(kHome); dot ? r.dot(in, act, w) : r.chat(in, act, w);
            if (r.t.status == Status::Succeeded || !r.left().empty() || (!(n == "volume.set" && w.empty()) && !has(r.said(), "지금 소리를 내는 앱 중에 " + say::i(app) + " 없어."))) { std::printf("없는 앱: %s [%s|%s] → %s / %s\n", in.c_str(), act, w.c_str(), r.said().c_str(), r.left().c_str()); ++failures; }
        }
    }
    { Rig r("소리\t스피커\t가나다\tone.exe\t-\t50\t0\t1\n소리\t스피커\t가나다\ttwo.exe\t-\t70\t0\t1\n"); r.dot("가나다 소리 줄여", "volume.down", "가나다"); CHECK(r.t.status == Status::Pending && r.t.choices.size() == 2 && r.t.choices[0].label != r.t.choices[1].label); SAME(r.left(), ""); r.t = r.book.approve(r.t.id, 1); SAME(r.left(), "소리 스피커 two.exe 70→60"); }
    { Rig r("소리\t스피커\t가나다 플레이어\tone.exe\t-\t50\t0\t1\n"); r.dot("가나다 소리 줄여", "volume.down", "가나다"); CHECK(r.t.status == Status::Pending); SAME(r.left(), ""); }  // 이름이 일부만 같다
    for (const bool dot : {false, true}) for (const char* in : {"가나다 소리 줄여 줘", "가나다 좀 줄여 줘"}) { Rig r(kHome); dot ? r.dot(in, "volume.down") : r.chat(in, "volume.down"); CHECK(r.t.status == Status::Failed || (r.t.status == Status::Pending && has(r.said(), has(in, "소리") ? "가나다 앱은 찾지 못했어. PC 전체 소리가 바뀌어." : "볼륨을 내릴까?"))); SAME(r.left(), ""); }  // 모르는 이름인데 모델이 앱을 빠뜨렸다: 전체를 바로 바꾸지 않는다
    for (const char* in : {"너무 시끄러워 소리 줄여 줘", "밤이라 소리 좀 줄여 줘", "음악 소리 줄여", "노래 소리 좀 줄여 줘", "컴퓨터 소리 줄여", "소리 줄여", "지금 소리 너무 커 줄여 줘"}) { Rig r(kHome); r.chat(in, "volume.down"); SAME(r.left(), "전체 볼륨 50→40"); }
    { Rig r(kHome); r.t = r.book.propose("volume.down", "", "가나다 소리 줄이고 노래 멈춰", false, false, true, true); CHECK(r.t.status == Status::Pending); SAME(r.left(), ""); CHECK(r.book.asked(Action::VolumeDown, "디스코드 > Discord", "디스코드 소리 줄이고 노래 멈춰", "") && !r.book.asked(Action::VolumeDown, "스포티파이", "소리 줄이고 노래 멈춰", "")); }  // 계획의 단계도 같다
    { Rig r(kHome); r.dot("이 창 소리 줄여", "volume.down"); CHECK(r.t.status == Status::Rejected); SAME(r.left(), ""); }
    { Rig r(kHome); r.dot("디스코드랑 놀다가 소리 줄여", "volume.down", "스포티파이"); CHECK(r.t.status == Status::Pending); SAME(r.left(), ""); }  // 말에 없는 앱을 모델이 골랐다
    { Rig r(kHome); r.book.propose("volume.down", "디스코드", "디스코드 소리 줄여 줘", true); SAME(r.left(), ""); }              // 자료가 든 호출
    { Rig r(kHome); r.chat("디스코드 소리 줄이지 마", "volume.down", "디스코드"); CHECK(r.t.status == Status::Pending); SAME(r.left(), ""); }
    // 여러 일을 시킨 말에서 앱을 뒤바꾸지 않는다
    { const char* in = "디스코드 소리 줄이고 전체 볼륨은 30으로 해"; Rig r(kHome); r.dot(in, "volume.down", "디스코드"); r.dot(in, "volume.set", "30"); SAME(r.left(), "전체 볼륨 50→30\n소리 스피커 discord.exe 50→40"); }
    { const char* in = "디스코드 소리 줄이고 크롬 소리는 키워"; Rig r(kHome); r.dot(in, "volume.down"); r.dot(in, "volume.up"); SAME(r.left(), "소리 스피커 discord.exe 50→40\n소리 스피커 chrome.exe 80→90"); }
    { Rig r(kHome); r.dot("크롬 켜고 소리 줄여", "volume.down"); SAME(r.left(), "전체 볼륨 50→40"); }
    { Rig r(kHome); r.dot("크롬 켜고 음소거 풀어", "unmute"); CHECK(r.t.status == Status::Succeeded); SAME(r.left(), ""); }
    { Rig r(kHome); r.dot("디스코드 좀 줄여 줘", "volume.down"); CHECK(!has(r.left(), "전체")); }
    // ---- 3. 한 앱의 여러 소리, 여러 장치, 다시 읽어 확인 ----
    {
        const std::string many = "소리\t스피커\t크롬\tchrome.exe\t-\t80\t0\t1\n소리\t스피커\t크롬\tchrome.exe\t-\t40\t0\t0\n소리\t헤드셋\t크롬\tchrome.exe\t-\t70\t0\t1\n소리\t모니터\t크롬\tchrome.exe\t-\t60\t0\t0\n소리\t헤드셋\t디스코드\tdiscord.exe\t-\t70\t0\t1\n";
        Rig r(many); r.dot("크롬 소리 30으로", "volume.set", "크롬 > 30"); SAME(r.left(), "소리 스피커 chrome.exe 80→30\n소리 스피커 chrome.exe 40→30\n소리 헤드셋 chrome.exe 70→30"); SAME(r.said(), "크롬 소리를 30으로 맞췄어.");
        Rig q(many); q.dot("크롬 소리 줄여", "volume.down", "크롬"); SAME(q.said(), "크롬 소리를 줄였어. 소리가 여럿이라 30~70이야.");
    }
    { Rig r("소리\t스피커\t크롬\tchrome.exe\t-\t80\t0\t1\t안 바뀜\n"); r.dot("크롬 소리 줄여", "volume.down", "크롬"); CHECK(r.t.status == Status::Failed); CHECK(has(r.said(), "못 내렸어") && has(r.said(), "그대로야")); }
    { Rig r("소리\t스피커\t크롬\tchrome.exe\t-\t80\t0\t1\t안 바뀜\n소리\t헤드셋\t크롬\tchrome.exe\t-\t80\t0\t1\n"); r.dot("크롬 음소거", "mute", "크롬"); CHECK(r.t.status == Status::Failed && has(r.said(), "일부만")); }
    { Rig r("소리\t스피커\t크롬\tchrome.exe\t-\t80\t0\t0\n"); r.dot("크롬 소리 줄여", "volume.down", "크롬"); SAME(r.said(), "크롬 소리를 70으로 줄였어. 지금은 소리를 내고 있지 않아."); }
    { Rig r("소리\t스피커\t크롬\tchrome.exe\t-\t100\t1\t1\n"); r.dot("크롬 소리 키워", "volume.up", "크롬"); SAME(r.said(), "크롬 소리는 이미 100이야. 아직 음소거라 소리는 안 나."); }
    // ---- 4. 스즈네의 목소리는 엣지의 소리가 아니다. 다른 앱 안의 웹 화면은 그 앱의 소리다 ----
    for (const char* own : {"msedgewebview2.exe\tsuzune.exe", "msedge.exe\tsuzune.exe", "msedgewebview2.exe\t-"}) for (const char* in : {"엣지 소리 줄여", "마이크로소프트 엣지 소리 줄여", "브라우저 소리 줄여", "유튜브 소리만 줄여"}) {
        Rig r(std::string("소리\t스피커\tMicrosoft Edge WebView2\t") + own + "\t90\t0\t1\n"); r.dot(in, "volume.down", ""); if (r.t.status != Status::Failed || !r.left().empty()) { std::printf("목소리: %s %s\n", own, in); ++failures; }
    }
    { Rig r(std::string(kHome) + "소리\t스피커\tMicrosoft Edge\tmsedge.exe\t-\t70\t0\t1\n"); r.dot("엣지 소리 줄여", "volume.down", "엣지 > Microsoft Edge"); SAME(r.left(), "소리 스피커 msedge.exe 70→60"); }
    { Rig r("소리\t스피커\t-\tmsedgewebview2.exe\tGanada.exe\t70\t0\t1\n소리\t스피커\tMicrosoft Edge\tmsedge.exe\t-\t70\t0\t1\n"); r.dot("ganada 소리 줄여", "volume.down", "ganada"); SAME(r.left(), "소리 스피커 msedgewebview2.exe 70→60"); }
    // ---- 5. 사이트의 소리는 브라우저 전체가 바뀐다고 알리고 묻는다. 브라우저를 말하면 바로 한다 ----
    for (const char* w : {"", "유튜브", "유튜브 > YouTube"}) { Rig r(kHome); r.chat("유튜브 소리만 줄여 줘", "volume.down", w); CHECK(r.t.status == Status::Pending && r.t.choices.size() == 1); CHECK(has(r.said(), "유튜브 소리만 따로 바꿀 수는 없어. 크롬 전체 소리가 바뀌어.")); SAME(r.left(), ""); r.t = r.book.approve(r.t.id, 0); SAME(r.left(), "소리 스피커 chrome.exe 80→70"); SAME(r.said(), "크롬 소리를 70으로 줄였어."); }
    { Rig r(std::string(kHome) + "소리\t스피커\t웨일\twhale.exe\t-\t70\t0\t1\n"); r.dot("유튜브 소리만 꺼", "mute"); CHECK(r.t.status == Status::Pending && r.t.choices.size() == 2); r.dot("브라우저 소리 꺼", "mute"); CHECK(r.t.status == Status::Pending && r.t.choices.size() == 2); SAME(r.left(), ""); }
    // ---- 6. 재생: 멈춰는 멈춤만, 틀어는 재생만 ----
    for (const char* act : {"media.toggle", "media.pause", "media.play"}) for (const char* w : {"", "스포티파이", "스포티파이 > Spotify"}) {
        Rig r(kHome); r.chat("스포티파이 멈춰", act, w); SAME(r.said(), "스포티파이를 멈췄어."); SAME(r.left(), "재생 spotify.exe 멈춤"); r.chat("스포티파이 멈춰", act, w); SAME(r.said(), "스포티파이는 이미 멈춰 있어."); SAME(r.left(), "재생 spotify.exe 멈춤");
        r.chat("스포티파이 다시 틀어 줘", act, w); SAME(r.said(), "스포티파이를 재생했어."); SAME(r.left(), ""); r.chat("스포티파이 틀어 줘", act, w); SAME(r.said(), "스포티파이는 이미 재생 중이야."); SAME(r.left(), "");
    }
    { Rig r(kHome); r.chat("노래 멈춰 줘", "media.toggle"); SAME(r.said(), "멈췄어."); SAME(r.left(), "재생 chrome 멈춤"); r.dot("멈춰", "media.toggle"); SAME(r.said(), "이미 멈춰 있어."); r.dot("재생", "media.toggle"); SAME(r.said(), "재생했어."); }  // 앱을 말하지 않으면 Windows가 고른 것
    { Rig r(kHome); r.dot("노래 멈추고 유튜브 틀어", "media.pause"); SAME(r.left(), "재생 chrome 멈춤"); Rig q(kHome); q.dot("노래 멈추고 영상 틀어", "media.toggle"); CHECK(q.t.status == Status::Rejected); SAME(q.left(), ""); }
    { Rig r(kHome); r.chat("슬랙 멈춰 줘", "media.pause", ""); CHECK(has(r.said(), "지금 재생을 다룰 수 있는 앱 중에 슬랙이 없어.")); SAME(r.left(), ""); }
    { Rig r(kHome); r.dot("가나다 플레이어 멈춰", "media.pause", "가나다 플레이어"); CHECK(r.t.status == Status::Failed); SAME(r.left(), ""); }
    { Rig r(kHome); r.chat("스포티파이 다음 곡 틀어 줘", "media.next", ""); SAME(r.said(), "스포티파이를 다음 곡으로 넘겼어."); SAME(r.left(), "재생 spotify.exe 다음 곡"); }
    { Rig r(kHome); r.dot("유튜브 멈춰", "media.pause", "유튜브"); SAME(r.said(), "크롬을 멈췄어."); SAME(r.left(), "재생 chrome 멈춤"); }
    { Rig r("재생\t크롬\tChrome\t재생\t10\t0\t100\t1\t0\n재생\t크롬\tChrome\t재생\t50\t0\t100\t1\t1\n재생\t크롬\tChrome\t멈춤\t50\t0\t100\t1\t0\n"); r.dot("크롬 멈춰", "media.pause", "크롬"); CHECK(r.t.status == Status::Pending && r.t.choices.size() == 2); SAME(r.left(), ""); }
    { Rig r("재생\t크롬\tChrome\t재생\t10\t0\t100\t1\t1\t안 바뀜\n"); r.dot("크롬 멈춰", "media.pause", "크롬"); CHECK(r.t.status == Status::Failed && !has(r.said(), "크롬을 멈췄어") && has(r.said(), "확인하지 못했어")); }
    // ---- 7. 앞뒤로 옮기기 ----
    for (const char* act : {"media.seek", "media.prev"}) { Rig r(kHome); r.chat("30초 뒤로", act, std::string(act) == "media.seek" ? "-30" : ""); SAME(r.said(), "30초 되감았어."); SAME(r.left(), "재생 chrome 600→570초"); }
    { Rig r(kHome); r.chat("스포티파이 1분 30초 앞으로 건너뛰어 줘", "media.seek", "스포티파이 > +30"); SAME(r.said(), "스포티파이를 1분 30초 앞으로 옮겼어."); SAME(r.left(), "재생 spotify.exe 120→210초"); }  // 적은 지 20초 지난 자리
    { Rig r(kHome); r.dot("30초 뒤로", "media.seek", "+30"); SAME(r.left(), "재생 chrome 600→570초"); }          // 방향은 사용자의 말을 따른다
    { Rig r("재생\t크롬\tChrome\t멈춤\t12\t50\t100\t1\t1\n"); r.dot("30초 뒤로", "media.seek", "-30"); SAME(r.said(), "처음까지 되감았어."); SAME(r.left(), "재생 chrome 12→0초"); r.dot("30초 뒤로", "media.seek", "-30"); SAME(r.said(), "이미 처음이야."); }
    { Rig r("재생\t크롬\tChrome\t멈춤\t90\t0\t100\t1\t1\n"); r.dot("30초 앞으로", "media.seek", "+30"); SAME(r.said(), "끝까지 옮겼어."); SAME(r.left(), "재생 chrome 90→100초"); }
    for (const char* no : {"재생\t크롬\tChrome\t재생\t90\t0\t100\t0\t1\n", "재생\t크롬\tChrome\t재생\t90\t0\t0\t1\t1\n"}) { Rig r(no); r.dot("크롬 10초 앞으로", "media.seek", "크롬 > +10"); CHECK(has(r.said(), "크롬은 앞뒤로 옮기는 걸 안 받아 줘.")); SAME(r.left(), ""); }
    { Rig r("재생\t크롬\tChrome\t재생\t50\t0\t100\t1\t1\t안 바뀜\n"); r.dot("5초 앞으로", "media.seek", "+5"); CHECK(r.t.status == Status::Failed && has(r.said(), "확인하지 못했어")); }  // 저절로 흐른 5초를 옮긴 것으로 보지 않는다
    for (const char* in : {"30초 뒤에 알려 줘", "조금 뒤로 가 줘", "영상 뒤로 가기 싫다", "30초 뒤로 가지 마"}) { Rig r(kHome); r.dot(in, "media.seek", "-30"); CHECK(r.t.status == Status::Pending); SAME(r.left(), ""); }
    CHECK(pc::seekOf("삼십 초 뒤로") == -30 && pc::seekOf("이십오 초 앞으로") == 25 && pc::seekOf("한 분 뒤로") == -60 && pc::seekOf("1분 반 앞으로") == 90 && pc::seekOf("10초 되감아") == -10 && pc::seekOf("30초 뒤에 알려 줘") == 0 && pc::seekOf("창 앞으로") == 0);
    // ---- 8. Windows 설정 화면: 표에 있는 것만 ----
    CHECK(pc::kSettings().size() == 16); { std::set<std::string> u; for (const pc::Setting& s : pc::kSettings()) { u.insert(s.uri); CHECK(std::string(s.uri).rfind("ms-settings:", 0) == 0 && pc::settingOf(s.name) == &s); } CHECK(u.size() == 16); }
    for (const pc::Setting& s : pc::kSettings()) { Rig r(kHome); r.chat(std::string(s.name) + " 설정 열어 줘", "settings.open", s.name); SAME(r.said(), std::string(s.name) + " 설정을 열었어."); SAME(r.fake->log(), std::string("설정 열기 ") + s.uri); }
    { Rig r(kHome); r.chat("윈도우 업데이트 화면 열어 줘", "settings.open", "Windows 업데이트"); CHECK(r.t.status == Status::Succeeded); r.dot("블루투스 설정 열어", "launch", "블루투스 설정 > Bluetooth settings"); CHECK(has(r.fake->log(), "ms-settings:bluetooth") && r.menu->ran.empty()); }
    { Rig r(kHome); r.chat("설정 열어 줘", "settings.open", "설정"); CHECK(r.t.action == Action::Launch && r.menu->ran.size() == 1); }
    for (const bool dot : {false, true}) { Rig r("설정 창\t안 열림\n"); dot ? r.dot("소리 설정 열어", "settings.open", "소리") : r.chat("소리 설정 열어", "settings.open", "소리"); CHECK(r.t.status == Status::Failed && !has(r.t.why, "앞에 온 것을 확인했어")); SAME(r.said(), "소리 설정을 열라고 했어. 설정 창이 앞에 왔는지는 확인하지 못했어."); SAME(r.fake->log(), "설정 열기 ms-settings:sound"); }  // 화면이 잠겨 있으면 주소는 열려도 창은 앞에 오지 않는다: 열었다고 하지 않는다
    for (const char* bad : {"개인 정보", "ms-settings:bluetooth", "ms-settings:privacy", "블루투스&x", "계정", "", "steam://run/101"}) { Rig r(kHome); r.dot(std::string(bad) + " 설정 열어", "settings.open", bad); CHECK(r.t.status != Status::Succeeded && r.t.status != Status::Pending); SAME(r.fake->log(), ""); }
    for (const bool dot : {false, true}) for (const char* in : {"블루투스 설정 열어조", "블루투스 설정 창 띄워 조", "블루투스 설정 열어 조!"}) { Rig r(kHome); dot ? r.dot(in, "settings.open", "블루투스") : r.chat(in, "settings.open", "블루투스"); CHECK(r.t.status == Status::Succeeded && r.t.input == in); }  // "줘"를 "조"로 적은 말(#175). 기록에는 적은 그대로 남는다
    for (const char* in : {"블루투스 설정 열지 마 조", "블루투스 설정 말하는 어조", "블루투스 설정 열어 놨는데 이 해조"}) { Rig r(kHome); r.chat(in, "settings.open", "블루투스"); CHECK(r.t.status == Status::Pending); SAME(r.fake->log(), ""); }
    { Rig r(kHome); r.chat("오늘 블루투스 얘기를 했어", "settings.open", "블루투스"); CHECK(r.t.status == Status::Pending); r.chat("블루투스 설정 열지 마", "settings.open", "블루투스"); CHECK(r.t.status == Status::Pending); SAME(r.fake->log(), ""); }
    // ---- 9. 스팀 게임: 설치 목록에 있는 것만 ----
    { Rig r(kHome); r.chat("스팀에서 별빛 항해 켜 줘", "steam.play", "별빛 항해"); SAME(r.said(), "별빛 항해 켰어."); SAME(r.fake->log(), "스팀 켜기 101"); r.chat("스팀에서 별빛 항해 켜 줘", "steam.play", "별빛 항해"); SAME(r.said(), "별빛 항해는 이미 켜져 있어."); SAME(r.fake->log(), "스팀 켜기 101"); }
    { Rig r(kHome); r.chat("스팀에서 문가든 실행해 줘", "launch", "문가든 > Moon Garden"); SAME(r.said(), "Moon Garden 켰어."); CHECK(r.menu->ran.empty()); }
    { Rig r(kHome); r.dot("스팀에서 별빛 항해 2 켜", "steam.play", "별빛 항해 2"); SAME(r.said(), "스팀에 켜 달라고 했어. 켜졌는지는 확인하지 못했어."); CHECK(r.t.status == Status::Failed && r.fake->clock() >= 30); }
    { Rig r(kHome); r.dot("스팀에서 별빛 켜", "steam.play", "별빛"); CHECK(r.t.status == Status::Pending && r.t.choices.size() == 2); Rig q(kHome); q.dot("스팀에서 가든 켜", "steam.play", "가든 > Garden"); CHECK(q.t.status == Status::Pending && q.t.choices.size() == 1); SAME(r.fake->log() + q.fake->log(), ""); }
    { Rig r("스팀\t7\t쌍둥이\t1\n스팀\t8\t쌍둥이\t1\n"); r.dot("스팀에서 쌍둥이 켜", "steam.play", "쌍둥이"); CHECK(r.t.status == Status::Pending && r.t.choices.size() == 2 && r.t.choices[0].label != r.t.choices[1].label); r.t = r.book.approve(r.t.id, 1); SAME(r.fake->log(), "스팀 켜기 8"); }
    for (const char* bad : {"없는 모험", "104", "101", "steam://rungameid/101", "steam://install/104", "rungameid/101"}) { Rig r(kHome); r.dot(std::string("스팀에서 ") + bad + " 켜", "steam.play", bad); CHECK(r.t.status == Status::Failed && has(r.said(), "설치된 스팀 게임 중에")); SAME(r.fake->log(), ""); }
    { Rig r("설정 창\t열림\n"); r.dot("스팀에서 별빛 항해 켜", "steam.play", "별빛 항해"); CHECK(r.t.status == Status::Failed && has(r.said(), "스팀을 찾지 못했어")); SAME(r.fake->log(), ""); }
    { Rig r(kHome); r.chat("스팀 켜 줘", "launch", "스팀 > Steam"); CHECK(r.menu->ran.size() == 1 && r.t.action == Action::Launch); SAME(r.fake->log(), ""); }
    { auto fake = std::make_shared<appdesk::Fake>(); fake->load(kHome); appctl::Executor x(nullptr, fake); CHECK(x.run(Action::SteamPlay, {"x", "steam:104", "", 0, 0}).fail != Failure::None && x.run(Action::SteamPlay, {"x", "101", "", 0, 0}).fail != Failure::None && x.run(Action::SettingsOpen, {"x", "ms-settings:bluetooth", "", 0, 0}).fail != Failure::None && x.run(Action::SettingsOpen, {"x", "setting:개인 정보", "", 0, 0}).fail != Failure::None); SAME(fake->log(), ""); }
    // ---- 10. 밖에서 적은 다른 프로그램 주소는 어느 동작으로도 열리지 않는다 ----
    for (const char* u : {"steam://rungameid/101", "steam://run/101", "STEAM://install/104", "ms-settings:bluetooth", "ms-settings:privacy-webcam", "MS-Settings:display", " ms-settings:sound", "steam:101", "https:ms-settings:sound"}) for (const char* act : {"open.url", "launch", "settings.open", "steam.play", "focus"}) for (const bool dot : {false, true}) {
        Rig r(kHome); const std::string in = std::string(u) + " 열어 줘"; dot ? r.dot(in, act, u) : r.chat(in, act, u);
        if (r.t.status == Status::Pending) r.t = r.book.approve(r.t.id, 0);
        if (r.t.status == Status::Succeeded || !r.fake->log().empty() || !r.menu->ran.empty()) { std::printf("밖에서 적은 주소: %s %s\n", act, u); ++failures; }
    }
    {   // 스팀이 디스크에 적어 둔 목록(지어낸 파일)
        namespace fs = std::filesystem; const fs::path root = fs::temp_directory_path() / (L"suzune-steam-" + std::to_wstring(GetCurrentProcessId())), more = root / L"다른 드라이브"; std::error_code ec;
        const auto put = [](const fs::path& p, const std::string& s) { std::error_code e; fs::create_directories(p.parent_path(), e); std::ofstream(p, std::ios::binary) << s; };
        const auto game = [&](const fs::path& at, const std::string& id, const std::string& name, const std::string& flags, const std::string& dir) { put(at / "steamapps" / ("appmanifest_" + id + ".acf"), "\"AppState\"\n{\n\t\"appid\"\t\t\"" + id + "\"\n\t\"name\"\t\t\"" + name + "\"\n\t\"StateFlags\"\t\t\"" + flags + "\"\n\t\"installdir\"\t\t\"" + dir + "\"\n\t\"UserConfig\"\n\t{\n\t\t\"language\"\t\t\"koreana\"\n\t}\n}\n"); };
        std::vector<steamlib::Game> v; CHECK(!steamlib::installed(root, v)); put(root / "steam.exe", ""); CHECK(steamlib::installed(root, v) && v.empty());
        std::string path = more.u8string(), twice; for (const char c : path) { twice += c; if (c == '\\') twice += c; }
        put(root / "steamapps" / "libraryfolders.vdf", "\"libraryfolders\"\n{\n\t\"0\"\n\t{\n\t\t\"path\"\t\t\"C:\\\\nowhere\"\n\t}\n\t\"1\"\n\t{\n\t\t\"path\"\t\t\"" + twice + "\"\n\t\t\"apps\"\n\t\t{\n\t\t\t\"202\"\t\t\"1\"\n\t\t}\n\t}\n}\n");
        game(root, "201", "별빛 항해", "4", "Star"); game(more, "202", "달 \\\"정원\\\"", "6", "Moon"); game(root, "203", "받는 중", "1026", "Half"); game(root, "228980", "Steamworks Common Redistributables", "4", "Shared"); game(root, "205", "깨진 폴더 이름", "4", "\xFF\xFE"); game(root, "206", "다른 자리", "4", "C:\\\\Windows"); game(root, "20x", "틀린 번호", "4", "X"); game(root, "204", "밖으로", "4", "..\\\\..\\\\x"); put(root / "steamapps" / "appmanifest_9.acf", "깨진 글 \"appid"); put(root / "steamapps" / "memo.txt", "x");
        CHECK(steamlib::installed(root, v) && v.size() == 2); if (v.size() == 2) { SAME(v[0].id + v[0].name, "201별빛 항해"); SAME(v[1].id + v[1].name, "202달 \"정원\""); CHECK(v[1].dir == more / "steamapps" / "common" / "Moon"); }
        fs::remove_all(root, ec);
    }
    // ---- 10-2. 한 겹이 뚫려도 다른 겹이 막는다 ----
    { Rig r(kHome); const pc::Done d = appdesk::wrap(r.menu, r.fake)->run(Action::Mute, {"x", "sound:suzune", "x", 0, 0}); CHECK(d.fail == Failure::NoTarget); SAME(r.fake->log(), ""); }  // 목소리를 바로 가리켜도 바꾸지 않는다
    { Rig r("재생\t크롬\tChrome\t재생\t90\t0\t100\t0\t1\n"); r.dot("크롬 10초 앞으로", "media.seek", "크롬 > +10"); SAME(r.fake->log(), ""); }  // 안 받는 앱에는 시키지도 않는다
    for (const char* act : {"media.next", "media.prev"}) { Rig r("재생\t크롬\tChrome\t재생\t10\t0\t100\t1\t1\t안 바뀜\n"); r.dot(std::string(act) == "media.next" ? "다음 곡" : "이전 곡", act); CHECK(r.t.status == Status::Failed && has(r.said(), "곡이 바뀌지 않았어")); }
    for (const char* w : {"", "디스코드", "스포티파이"}) for (const bool dot : {false, true}) { Rig r(kHome); const char* in = "디스코드 소리 줄이고 크롬 소리 줄여 줘"; dot ? r.dot(in, "volume.down", w) : r.chat(in, "volume.down", w); CHECK(!has(r.fake->log(), "전체") && !has(r.fake->log(), "spotify")); if (!*w) { CHECK(r.t.status == Status::Rejected); SAME(r.fake->log(), ""); } }
    for (const char* w : {"디스코드", "디스코드 > Discord", "스즈네"}) for (const bool dot : {false, true}) { Rig r(kHome); dot ? r.dot("크롬 소리 줄여 줘", "volume.down", w) : r.chat("크롬 소리 줄여 줘", "volume.down", w); SAME(r.left(), "소리 스피커 chrome.exe 80→70"); }  // 모델이 다른 앱을 적어도 말한 앱만
    {   // 다른 프로그램이 바로 되돌려 놓은 것: 달라지기는 했지만 시킨 값이 아니다
        struct Drift : appdesk::Fake { bool setVolume(const appctl::Voice& x, int n) override { return Fake::setVolume(x, n + 7); } };
        auto fake = std::make_shared<Drift>(); CHECK(fake->load(kHome).empty()); pc::TaskBook b; b.use(appdesk::wrap(nullptr, fake)); const pc::Task t = b.propose("volume.set", "디스코드 > Discord > 20", "디스코드 소리 20으로", false, false, true); CHECK(t.status == Status::Failed && has(say::result(t), "시킨 값이 아니야"));
    }
    // ---- 10-3. 모델이 잘못 적거나 빠뜨려도 말하지 않은 앱을 다루지 않는다 ----
    for (const bool dot : {false, true}) {
        const auto go = [dot](Rig& r, const char* in, const char* a, const char* w) { dot ? r.dot(in, a, w) : r.chat(in, a, w); };
        { Rig r(kHome); go(r, "유튜브 소리만 줄여 줘", "volume.down", "유튜브 > Google Chrome"); CHECK(r.t.status == Status::Pending && has(r.said(), "유튜브 소리만 따로 바꿀 수는 없어")); SAME(r.fake->log(), ""); }
        { Rig r(kHome); go(r, "멜론 멈춰 줘", "media.pause", "멜론 > Spotify"); CHECK(r.t.status == Status::Failed); SAME(r.fake->log(), ""); }
        { Rig r(kHome); go(r, "가나다 플레이어 소리만 줄여 줘", "volume.down", ""); CHECK(has(r.said(), "지금 소리를 내는 앱 중에 가나다 플레이어가 없어")); SAME(r.fake->log(), ""); }
        { Rig r(kHome); go(r, "가나다 플레이어 소리 줄여 줘", "volume.down", ""); CHECK(has(r.said(), "지금 소리를 내는 앱 중에 가나다 플레이어가 없어")); SAME(r.fake->log(), ""); }
        for (const char* in : {"라마바 뷰어 소리만 줄여 줘", "OBS 소리만 줄여 줘", "OBS 소리 줄여 줘", "톡 소리만 줄여 줘"}) { Rig r(kHome); go(r, in, "volume.down", ""); if (r.t.status == Status::Succeeded || !r.fake->log().empty()) { std::printf("전체가 바뀜: %s → %s\n", in, r.said().c_str()); ++failures; } }
        for (const char* a : {"media.pause", "media.toggle"}) for (const char* in : {"라마바 멈춰 줘", "라마바에서 나오는 거 멈춰 줘", "라마바 노래 멈춰 줘"}) { Rig r(kHome); go(r, in, a, ""); CHECK(r.t.status == Status::Pending && has(r.said(), "라마바 앱은 찾지 못했어. 지금 재생 중인 것에 하게 돼.")); SAME(r.fake->log(), ""); }
        { Rig r(kHome); go(r, "라마바 다음 곡", "media.next", ""); CHECK(r.t.status == Status::Pending); SAME(r.fake->log(), ""); go(r, "라마바 30초 뒤로", "media.seek", "-30"); CHECK(r.t.status == Status::Pending); SAME(r.fake->log(), ""); }
        for (const char* in : {"시끄러운 노래 멈춰 줘", "당장 멈춰 줘", "듣기 싫어 멈춰 줘", "지금 나오는 노래 좀 멈춰 줘", "신나는 음악 멈춰 줘"}) { Rig r(kHome); go(r, in, "media.pause", ""); SAME(r.fake->log(), "재생 chrome 멈춤"); }
        { Rig r(kHome); go(r, "삼십 초 뒤로 돌려 줘", "media.seek", "-30"); SAME(r.fake->log(), "재생 chrome 옮기기 570초"); }
        { Rig r(kHome); go(r, "스포티파이 재생/일시정지 눌러 줘", "media.toggle", "스포티파이 > Spotify"); SAME(r.fake->log(), "재생 spotify.exe 멈춤"); }
        { Rig r(kHome); go(r, "디스코드는 그대로 두고 크롬 소리 줄여 줘", "volume.down", "디스코드"); SAME(r.fake->log(), "소리 스피커 chrome.exe 볼륨 70"); }
        for (const char* w : {"디스코드", ""}) for (const char* in : {"디스코드 빼고 소리 꺼 줘", "디스코드 말고 다 음소거해 줘", "디스코드는 그대로 두고 소리 꺼 줘"}) { Rig r(kHome); go(r, in, "mute", w); if (r.t.status == Status::Succeeded || !r.fake->log().empty()) { std::printf("빼 달라는 앱: %s [%s] → %s / %s\n", in, w, r.said().c_str(), r.fake->log().c_str()); ++failures; } }
        { Rig r(kHome); go(r, "이거 말고 다음 곡 틀어 줘", "media.next", ""); SAME(r.fake->log(), "재생 chrome 다음 곡"); }
        { Rig r("재생\t크롬\tChrome\t재생\t97\t0\t100\t1\t1\t안 바뀜\n"); go(r, "30초 앞으로", "media.seek", "+30"); CHECK(r.t.status == Status::Failed && has(r.said(), "확인하지 못했어")); }  // 저절로 끝에 닿은 것
        { Rig r("소리\t스피커\t크롬\tchrome.exe\t-\t50\t0\t1\t안 바뀜\n"); go(r, "크롬 소리 1 올려 줘", "volume.up", "크롬 > 1"); CHECK(r.t.status == Status::Failed && has(r.said(), "그대로야")); }
    }
    SAME(pc::pastWhen("디스코드 꺼지면 노래 멈춰"), "노래 멈춰"); SAME(pc::pastWhen("10분 뒤에 크롬 멈춰"), "크롬 멈춰"); SAME(pc::pastWhen("노래 멈춰"), "노래 멈춰");
    // ---- 12. 라운드 2에서 고친 것 ----
    for (const bool dot : {false, true}) {
        const auto go = [dot](Rig& r, const std::string& in, const char* a, const std::string& w) { dot ? r.dot(in, a, w) : r.chat(in, a, w); };
        const auto want = [&](const char* id, const std::string& state, const std::string& in, const char* a, const std::string& w, const std::string& log) { Rig r(state); go(r, in, a, w); if (r.fake->log() != log) { std::printf("%s%s %s [%s|%s] → %s / %s (기대 %s)\n", id, dot ? "." : "", in.c_str(), a, w.c_str(), r.said().c_str(), r.fake->log().c_str(), log.c_str()); ++failures; } };
        const auto still = [&](const char* id, const std::string& state, const std::string& in, const char* a, const std::string& w) { Rig r(state); go(r, in, a, w); if (r.t.status == Status::Succeeded || !r.fake->log().empty()) { std::printf("%s%s 묻지 않음: %s [%s|%s] → %s / %s\n", id, dot ? "." : "", in.c_str(), a, w.c_str(), r.said().c_str(), r.fake->log().c_str()); ++failures; } };
        // R1-1: 이름 목록에 있는 앱은 한국어로 불러도 영어 이름으로 찾는다. 다른 앱의 이름을 붙인 것은 여전히 쓰지 않는다
        for (const auto& n : std::vector<std::array<std::string, 2>>{{"멜론", "Melon"}, {"줌", "Zoom"}, {"지니", "Genie"}, {"벅스", "Bugs"}, {"팟플레이어", "PotPlayer"}, {"곰플레이어", "GOM Player"}, {"카톡", "KakaoTalk"}, {"유튜브 뮤직", "YouTube Music"}, {"넷플릭스", "Netflix"}}) {
            const std::string st = "소리\t스피커\t" + n[1] + "\tabc.exe\t-\t50\t0\t1\n소리\t스피커\tGoogle Chrome\tchrome.exe\t-\t80\t0\t1\n재생\t" + n[1] + "\tabc.exe\t재생\t100\t0\t300\t1\t0\n재생\tGoogle Chrome\tChrome\t재생\t600\t0\t1200\t1\t1\n";
            for (const std::string& w : {n[0] + " > " + n[1], n[0]}) { if (w == n[0] && n[0] != "멜론" && n[0] != "줌" && n[0] != "카톡") continue;
                want("R1-1", st, n[0] + " 소리 줄여 줘", "volume.down", w, "소리 스피커 abc.exe 볼륨 40"); want("R1-1", st, n[0] + " 멈춰 줘", "media.pause", w, "재생 abc.exe 멈춤"); want("R1-1", st, n[0] + " 다음 곡 틀어 줘", "media.next", w, "재생 abc.exe 다음 곡"); want("R1-1", st, n[0] + " 10초 뒤로 돌려 줘", "media.seek", w + " > -10", "재생 abc.exe 옮기기 90초"); }
        }
        still("R1-1", kHome, "멜론 소리 줄여 줘", "volume.down", "멜론 > Spotify"); still("R1-1", kHome, "유튜브 소리 줄여 줘", "volume.down", "유튜브 > Chrome");
        // R1-2: 멈추라는 말을 재생으로 뒤집지 않는다
        for (const char* n : {"노래", "음악", "영상"}) for (const char* v : {"정지", "일시정지", "중지", "멈춤"}) for (const char* e : {"시켜 줘", "시켜"}) for (const char* a : {"media.pause", "media.toggle"}) {
            const std::string in = std::string(n) + " " + v + e; want("R1-2", kHome, in, a, "", "재생 chrome 멈춤");
            Rig r("재생\t크롬\tChrome\t멈춤\t10\t0\t100\t1\t1\n"); go(r, in, a, ""); SAME(r.said(), "이미 멈춰 있어."); SAME(r.fake->log(), "");
        }
        for (const char* in : {"재생 중인 거 끊어 줘", "틀어 둔 노래 끊어 줘", "켜 놓은 영상 끊어 줘", "영상 그만 틀어", "노래 그만 재생해"}) { Rig r(kHome); go(r, in, "media.pause", ""); if (r.t.action != Action::MediaPause || has(r.fake->log(), "재생 chrome 재생")) { std::printf("R1-2 뒤집힘: %s → %s\n", in, r.said().c_str()); ++failures; } }
        for (const char* in : {"노래 켜 줘", "노래 다시 켜 줘", "멈춰 둔 노래 다시 틀어 줘", "일시정지된 영상 이어서 재생해 줘", "시끄러운 노래 틀어 줘", "노래 재생시켜 줘"}) for (const char* a : {"media.play", "media.toggle"}) want("R1-2", "재생\t크롬\tChrome\t멈춤\t10\t0\t100\t1\t1\n", in, a, "", "재생 chrome 재생");
        { Rig r("재생\t크롬\tChrome\t멈춤\t10\t0\t100\t1\t1\n"); go(r, "정지 해제해 줘", "media.pause", ""); CHECK(r.t.action == Action::MediaPlay); }
        // R1-3: 이름 뒤의 "게임"
        for (const std::string& t : {std::string(), std::string(" 게임"), std::string("게임")}) for (const bool both : {false, true}) {
            const auto w = [&](const std::string& n) { return both ? n + t : n; };
            want("R1-3", kHome, "스팀에서 별빛 항해" + t + " 실행해 줘", "steam.play", w("별빛 항해"), "스팀 켜기 101");
            { Rig r(kHome); go(r, "스팀에서 별빛" + t + " 실행해 줘", "steam.play", w("별빛")); CHECK(r.t.status == Status::Pending && r.t.choices.size() == 2); SAME(r.fake->log(), ""); }
            { Rig r(kHome); go(r, "스팀에서 라마바" + t + " 실행해 줘", "steam.play", w("라마바")); CHECK(r.t.status == Status::Failed && has(r.said(), "설치된 스팀 게임 중에 라마바가 없어")); }
            want("R1-3", kHome, "스팀에서 문가든" + t + " 켜 줘", "steam.play", w("문가든") + " > Moon Garden" + (both ? " Game" : ""), "스팀 켜기 103");
        }
        want("R1-3", "스팀\t7\t달리기 게임\t1\n스팀\t8\t달리기\t1\n", "스팀에서 달리기 게임 켜 줘", "steam.play", "달리기 게임", "스팀 켜기 7"); want("R1-3", "스팀\t7\t달리기 게임\t1\n", "스팀에서 달리기 게임 켜 줘", "steam.play", "달리기 게임", "스팀 켜기 7");
        still("R1-3", kHome, "스팀 게임 켜 줘", "steam.play", "게임");
        // R1-4 ㉮: "소리"와 "꺼" 사이에 낱말이 있어도 바로 한다
        for (const char* m : {"얼른", "조금", "잠깐만", "빨리 좀", "지금 바로", "당장"}) {
            want("R1-4a", kHome, std::string("디스코드 소리 ") + m + " 꺼 줘", "mute", "디스코드", "소리 스피커 discord.exe 음소거"); want("R1-4a", kHome, std::string("소리 ") + m + " 꺼 줘", "mute", "", "전체 음소거");
            want("R1-4a", std::string(kHome) + "전체 볼륨\t50\t1\n", std::string("소리 ") + m + " 켜 줘", "unmute", "", "전체 음소거 풀기"); want("R1-4a", kHome, std::string("노래 ") + m + " 꺼 줘", "media.pause", "", "재생 chrome 멈춤");
        }
        // R1-4 ㉯: 설정을 하는 일로 불러도 표의 화면이면 바로 연다
        for (const auto& c : std::vector<std::array<const char*, 3>>{{"화면 꺼지는 시간 정하는 설정 열어 줘", "전원", "powersleep"}, {"이어폰 연결하는 설정 열어 줘", "블루투스", "bluetooth"}, {"글자판 고르는 설정 좀 띄워 줘", "키보드", "easeofaccess-keyboard"}, {"용량 확인하는 설정 화면 열어 줘", "저장소", "storagesense"}}) want("R1-4b", kHome, c[0], "settings.open", c[1], std::string("설정 열기 ms-settings:") + c[2]);
        // R1-5: 앱을 말했으면 이름의 끝 글자와 상관없이 전체 소리를 바꾸지 않는다
        for (const std::string& name : {std::string("라마고"), std::string("라마중"), std::string("라마어"), std::string("라마서"), std::string("라마해"), std::string("라마요"), std::string("라마면"), std::string("라마니"), std::string("라마도"), std::string("라마로"), std::string("가나 라마고"), std::string("라마고 바사"), std::string("가나 라마 바사서"), std::string("비트")}) for (const char* josa : {" 소리", " 소리만", " 소리 좀", " 볼륨", " 빨리 소리"}) for (const bool on : {true, false}) {
            const std::string st = std::string(kHome) + (on ? "소리\t스피커\t" + name + "\tabc.exe\t-\t50\t0\t1\n" : "");
            for (const auto& c : std::vector<std::array<const char*, 2>>{{"mute", " 꺼 줘"}, {"volume.down", " 줄여 줘"}}) {
                Rig r(st); if (!on) r.menu->apps.push_back(name); go(r, name + josa + c[1], c[0], "");
                const std::string log = r.fake->log(), good = std::string("소리 스피커 abc.exe ") + (std::string(c[0]) == "mute" ? "음소거" : "볼륨 40");
                if (on ? log != good : (!log.empty() || !has(r.said(), "없어"))) { std::printf("R1-5%s %s%s%s (%s) → %s / %s\n", dot ? "." : "", name.c_str(), josa, c[1], on ? "소리 냄" : "설치만", r.said().c_str(), log.c_str()); ++failures; }
            }
        }
        for (const char* in : {"라마고 멈춰 줘", "라마서 멈춰 줘", "가나 라마고 멈춰 줘"}) { const std::string n = std::string(in).substr(0, std::string(in).find(" 멈")); want("R1-5", "재생\t크롬\tChrome\t재생\t10\t0\t100\t1\t1\n재생\t" + n + "\tabc.exe\t재생\t10\t0\t100\t1\t0\n", in, "media.pause", "", "재생 abc.exe 멈춤"); }
        still("R1-5", kHome, "라마고 소리만 꺼 줘", "mute", ""); still("R1-5", kHome, "라마고 소리 꺼 줘", "mute", ""); still("R1-5", kHome, "라마서 소리만 꺼 줘", "mute", "");
        for (const char* in : {"크롬 켜고 소리 줄여 줘", "크롬 켜고 소리만 줄여 줘", "노래 틀고 소리 줄여 줘", "시끄러워 소리 줄여 줘", "크롬 켜서 소리 줄여 줘", "조금 소리 줄여 줘", "동생 자는 동안 잠깐 소리 줄여 줘", "영상 보는 중 소리 줄여 줘", "그리고 소리 줄여 줘"}) want("R1-5 전체", kHome, in, "volume.down", "", "전체 볼륨 40");
        { Rig r(kHome); r.menu->apps.push_back("라마바"); go(r, "라마바 설정 열어 줘", "settings.open", "블루투스"); CHECK(r.t.status == Status::Pending && has(r.said(), "라마바 앱의 설정이 아니라 Windows 설정이 열려.")); SAME(r.fake->log(), ""); }
        for (const char* in : {"라마해 소리 꺼 줘", "라마고 소리 꺼 줘"}) { const std::string n = std::string(in).substr(0, 9); Rig r("소리\t스피커\t" + n + " 플레이어\tabc.exe\t-\t50\t0\t1\n"); go(r, in, "mute", ""); if (r.t.status != Status::Pending || !has(r.said(), n)) std::printf("일부 %s → %s\n", in, r.said().c_str()), ++failures; SAME(r.fake->log(), ""); }  // 이름이 일부만 같은 앱
        { Rig r(kHome); r.menu->apps.push_back("라마고"); go(r, "라마고 꺼지면 소리 줄여 줘", "volume.down", ""); SAME(r.fake->log(), "전체 볼륨 40"); }  // 때를 말한 앱
        { Rig r("재생\t크롬\tChrome\t멈춤\t10\t0\t100\t1\t1\n"); go(r, "노래 틀어 줘 시끄럽지 않게", "media.play", ""); CHECK(r.t.action == Action::MediaPlay); }
        for (const char* in : {"멈춰 줘 지금 재생 중인 거", "꺼 줘 틀어 둔 노래"}) { Rig r(kHome); go(r, in, "media.pause", ""); CHECK(r.t.action == Action::MediaPause && !has(r.fake->log(), " 재생")); }
        still("넓힘", kHome, "슬랙 설정 열어 줘", "settings.open", "블루투스"); still("넓힘", kHome, "이어폰 연결하는 설정 열어 줘 이제 필요 없어", "settings.open", "블루투스");
        // 아주 길게 되풀이한 말에서도 멈추거나 꺼지지 않는다
        for (const char* piece : {"소리 좀 얼른 지금 ", "소리 얼른 꺼 줘라고 ", "설정에서 화면 ", "이어폰 설정 좀 좀 좀 ", "중지해 줘라고 ", "라마고 "}) for (const auto& c : std::vector<std::array<const char*, 2>>{{"mute", ""}, {"media.pause", ""}, {"settings.open", "블루투스"}}) { std::string in; while (in.size() < 3900) in += piece; Rig r(kHome); go(r, in, c[0], c[1]); SAME(r.fake->log(), ""); }
        // 묻지 않게 넓힌 자리가 다른 말까지 바로 하지 않는가
        for (const char* in : {"소리 얼른 끄지 마", "소리 지금 안 꺼도 돼", "소리 아직 꺼 달라고 안 했어", "소리가 자꾸 꺼져", "소리 왜 자꾸 꺼지는 거야", "소리 이따가 꺼 줘", "소리 나는 창 꺼 줘", "소리 말고 화면 꺼 줘", "소리 나는 불을 꺼 줘", "소리 줄이고 화면 꺼 줘", "소리 알림 꺼 줘", "소리 언제 꺼 줄 거야", "소리 얼른 꺼 줘 아니다 취소", "소리 조금 꺼 줘 지금 말고", "소리 지금 꺼 줘라고 말한 적 없어", "소리 잠깐 꺼 줘서 고마워", "소리 지금 꺼졌어"}) still("넓힘", kHome, in, "mute", "");
        for (const char* in : {"노래 중지하지 마", "노래 중지된 거야?", "노래 중지 안 해도 돼", "노래 안 중지해 줘", "노래 중지하면 안 돼", "노래 중지했어?", "노래 이따가 중지해 줘", "노래 언제 중지시켜", "다운로드 중지해 줘"}) still("넓힘", kHome, in, "media.pause", "");
        want("R1-2", kHome, "스포티파이 중지시켜 줘", "media.pause", "스포티파이", "재생 spotify.exe 멈춤"); still("넓힘", kHome, "스포티파이 중지하지 마", "media.pause", "스포티파이"); still("넓힘", kHome, "이어폰 연결하는 설정 열지 마", "settings.open", "블루투스"); still("넓힘", kHome, "블루투스 설정 안 열어도 돼", "settings.open", "블루투스");
        for (const char* in : {"재생 중인 거 꺼져 있네", "틀어 둔 노래 왜 꺼져 있어"}) still("넓힘", kHome, in, "media.toggle", "");
        for (const char* in : {"스팀에서 별빛 항해 게임 켜지 마", "스팀에서 별빛 항해 게임 안 켜도 돼", "별빛 항해 게임 켜 줘라고 안 했어"}) still("넓힘", kHome, in, "steam.play", "별빛 항해 게임");
        for (const char* in : {"시끄럽고 소리 줄여 줘", "귀 아프고 소리 줄여 줘"}) want("넓힘 전체", kHome, in, "volume.down", "", "전체 볼륨 40");
        for (const char* in : {"크롬으로 영상 보는데 소리 줄여 줘", "라마고 너무 시끄러워 소리 줄여 줘", "소리 줄여 줘 라마고", "라마고, 소리 줄여 줘", "디스코드, 소리 줄여 줘"}) { Rig r(kHome); r.menu->apps.push_back("라마고"); go(r, in, "volume.down", ""); CHECK(r.t.status == Status::Pending && has(r.said(), "소리만 바꾸라는 말인지 확실하지 않아. PC 전체 소리가 바뀌어.")); SAME(r.fake->log(), ""); }
        for (const char* in : {"이어폰 연결하는 화면 열어 줘", "이어폰 연결하는 설정 열지 마", "이어폰 연결하는 설정 안 열어도 돼", "이어폰 연결 잘 되게 설정해 줘", "디스코드 설정 열어 줘", "스즈네 설정 열어 줘", "이 앱 설정 열어 줘", "소리 설정 열어 줘", "이어폰 연결하는 설정이 어렵네", "설정 열어 줘 봐도 안 돼"}) still("넓힘", kHome, in, "settings.open", "블루투스");
        { Rig r(kHome); r.t = r.book.propose("settings.open", "블루투스", "이어폰 연결하는 설정 열어 줘", true, false, dot); CHECK(r.t.status == Status::Pending); SAME(r.fake->log(), ""); r.t = r.book.propose("mute", "", "소리 얼른 꺼 줘", true, false, dot); CHECK(r.t.status == Status::Pending); SAME(r.fake->log(), ""); }
    }
    // ---- 13. 라운드 3: 이름에 소리 말이나 문장 부호가 든 앱(R2-1) ----
    struct Real : pc::Executor {  // 시작 메뉴를 제품의 규칙(pcwin::launchTargets)으로 찾는다
        std::vector<pcwin::App> apps; explicit Real(const std::vector<std::string>& v) { for (const std::string& n : v) apps.push_back({n, pcwin::wide("시험:" + n), L"", true, L""}); }
        bool supports(Action a) const override { return a == Action::Launch || a == Action::Focus; }
        pc::Found find(Action, const std::string& w) override { return pcwin::launchTargets(w, apps, [](const std::wstring&) { return false; }); }
        pc::Done run(Action, const pc::Target&) override { return {Failure::None, ""}; }
    };
    const std::vector<std::string> odd = {"소리샘", "볼륨마당", "빗소리", "벨소리", "빗소리 상자", "노래 상자", "가나 소리샘", "음소거 도우미", "쿵짝!", "하이! 튠", "Abc!", "T.O.P", "가나·다라", "라마 & 바사", "가나 & 다라 마바", "바사™", "다라-마바 (사아)", "크롬 놀이!", "가나, 라마", "멜로디.io", "3-6-5", "트랙", "라마고!", "라마서?"};
    const auto plainOf = [](const std::string& n) { std::string o; for (const std::string& w : [&] { std::vector<std::string> v; std::istringstream ss(n); for (std::string x; ss >> x;) v.push_back(pc::bareName(x)); return v; }()) if (!w.empty()) o += (o.empty() ? "" : " ") + w; return o; };
    const auto run13 = [&](const std::string& in, const std::string& a, const std::string& w, const std::string& state, const std::vector<std::string>& menu, bool dot) { auto fake = std::make_shared<appdesk::Fake>(); if (!fake->load(state).empty()) ++failures; pc::TaskBook b; b.use(appdesk::wrap(std::make_shared<Real>(menu), fake)); const pc::Task t = b.propose(a, w, in, false, false, dot); return std::pair<std::string, std::string>(fake->log(), say::result(t)); };
    size_t turn13 = 0;  // 자리 셋과 길 둘의 여섯 짝을 돌려 가며 다섯에 하나씩 본다(모두 돌리면 20초가 넘는다)
    for (const std::string& name : odd) for (const std::string& called : std::set<std::string>{name, plainOf(name)}) for (const int where : {0, 1, 2}) for (const bool dot : {false, true}) {  // 0 시작 메뉴에만, 1 소리와 재생에만, 2 둘 다
        std::vector<std::string> menu = {"Google Chrome", "Discord", "메모장", "설정"}; if (where != 1) menu.push_back(name);
        const std::string st = std::string(kHome) + (where ? "소리\t스피커\t" + name + "\tzzz.exe\t-\t50\t0\t1\n재생\t" + name + "\tzzz.exe\t재생\t100\t0\t300\t1\t0\n" : "");
        for (const auto& c : std::vector<std::array<const char*, 3>>{{"mute", " 소리 꺼 줘", ""}, {"mute", " 소리만 꺼 줘", ""}, {"mute", "만 꺼 줘", ""}, {"mute", " 음소거해 줘", ""}, {"volume.down", " 소리 너무 커 소리 줄여 줘", ""}, {"volume.down", " 소리가 너무 크고 시끄러워 줄여 줘", ""}, {"mute", " 얼른 소리 꺼 줘", ""}, {"mute", " 소리 얼른 꺼 줘", ""}, {"mute", "의 소리 꺼 줘", ""}, {"volume.down", " 소리 좀 줄여 줘", ""}, {"volume.down", "만 좀 줄여 줘", ""}, {"volume.down", " 지금 나오는 소리 줄여 줘", ""}, {"volume.up", " 볼륨 올려 줘", ""}, {"volume.set", " 소리 30으로 맞춰 줘", "30"}, {"volume.set", "만 30으로 해 줘", "30"}, {"unmute", " 소리 다시 켜 줘", ""}, {"unmute", " 음소거 꺼 줘", ""},
                 {"media.pause", " 멈춰 줘", ""}, {"media.pause", " 좀 멈춰 줘", ""}, {"media.pause", "만 멈춰 줘", ""}, {"media.toggle", " 정지시켜 줘", ""}, {"media.pause", " 노래 꺼 줘", ""}, {"media.pause", "에서 나오는 노래 멈춰 줘", ""}, {"media.play", " 다시 틀어 줘", ""}, {"media.play", " 재생해 줘", ""}, {"media.next", " 다음 곡 틀어 줘", ""}, {"media.next", " 다음으로 넘겨 줘", ""}, {"media.prev", " 이전 곡 틀어 줘", ""}, {"media.seek", " 30초 뒤로 돌려 줘", "-30"}, {"media.seek", " 삼십 초 앞으로 건너뛰어 줘", "+30"}, {"media.seek", " 1분 30초 뒤로", "-90"}}) {
            if (++turn13 % 5) continue;
            const std::string act = c[0]; std::string state = st;  // 전체나 다른 앱을 건드리면 드러나게, 이미 그 상태가 아니게 둔다
            if (act == "unmute") state += "전체 볼륨\t50\t1\n"; if (act == "media.play") for (size_t q = 0; (q = state.find("\t재생\t", q)) != std::string::npos;) state.replace(q, std::string("\t재생\t").size(), "\t멈춤\t");
            const auto r = run13(called + c[1], c[0], c[2], state, menu, dot); std::istringstream ss(r.first); std::string l; bool bad = false; while (std::getline(ss, l)) bad = bad || !has(l, "zzz");
            if (bad) { std::printf("R2-1 1%s [%s] %s%s (%d) → %s / %s\n", dot ? "." : "", c[0], called.c_str(), c[1], where, r.second.c_str(), r.first.c_str()); ++failures; }
        }
    }
    for (const bool dot : {false, true}) for (const bool on : {false, true}) {  // 그 앱들이 시작 메뉴에 있고 소리를 내도 앱을 말하지 않은 말은 그대로다
        std::vector<std::string> menu = {"Google Chrome", "Discord", "메모장", "설정"}; std::string st = kHome; if (on) for (const std::string& n : [&] { auto v = odd; v.insert(v.end(), {"다시", "노래"}); return v; }()) { menu.push_back(n); st += "소리\t스피커\t" + n + "\tz" + std::to_string(menu.size()) + ".exe\t-\t50\t0\t1\n재생\t" + n + "\tz" + std::to_string(menu.size()) + ".exe\t재생\t100\t0\t300\t1\t0\n"; }
        for (const auto& c : std::vector<std::array<const char*, 4>>{{"volume.down", "소리 조금만 줄여 줘", "", "전체 볼륨 40"}, {"unmute", "소리 다시 켜 줘", "", "전체 음소거 풀기"}, {"mute", "소리만 꺼 줘", "", "전체 음소거"}, {"mute", "볼륨 꺼 줘", "", "전체 음소거"}, {"volume.down", "노래 소리 줄여 줘", "", "전체 볼륨 40"}, {"mute", "벨소리 꺼 줘", "", "전체 음소거"}, {"volume.down", "빗소리 줄여 줘", "", "전체 볼륨 40"}, {"volume.down", "빗소리를 좀 줄여 줘", "", "전체 볼륨 40"}, {"volume.down", "물소리 나는데 소리 줄여 줘", "", "전체 볼륨 40"}, {"volume.down", "빗소리 나는데 소리 줄여 줘", "", "전체 볼륨 40"},
                 {"mute", "야! 소리 꺼 줘", "", "전체 음소거"}, {"mute", "시끄러워! 소리 꺼 줘", "", "전체 음소거"}, {"mute", "전화 왔어. 소리 꺼 줘", "", "전체 음소거"}, {"volume.down", "아, 소리 줄여 줘", "", "전체 볼륨 40"}, {"volume.set", "안녕! 볼륨 30으로 해 줘", "30", "전체 볼륨 30"}, {"media.pause", "잠깐! 노래 멈춰 줘", "", "재생 chrome 멈춤"}, {"media.pause", "노래 멈춰 줘", "", "재생 chrome 멈춤"}, {"media.pause", "야! 멈춰", "", "재생 chrome 멈춤"}, {"media.pause", "소리 말고 노래 멈춰 줘", "", "재생 chrome 멈춤"}, {"media.play", "다시 틀어 줘", "", ""}, {"media.next", "다음 곡 틀어 줘", "", "재생 chrome 다음 곡"}, {"volume.down", "소리샘 켜고 소리 줄여 줘", "", "전체 볼륨 40"}, {"volume.down", "쿵짝! 꺼지면 소리 줄여 줘", "", "전체 볼륨 40"}, {"media.pause", "쿵짝! 켜고 노래 멈춰 줘", "", "재생 chrome 멈춤"}}) {
            const auto r = run13(c[1], c[0], c[2], st, menu, dot); if (r.first != c[3] || (!*c[3] && !has(r.second, "이미"))) { std::printf("R2-1 3%s %s (%s) → %s / %s\n", dot ? "." : "", c[1], on ? "앱 있음" : "앱 없음", r.second.c_str(), r.first.c_str()); ++failures; }
        }
    }
    for (const bool dot : {false, true}) {
        const std::vector<std::string> menu = {"Google Chrome", "Discord", "소리샘", "쿵짝!", "하이! 튠", "다음", "빗소리", "무음도"}; const std::string st = std::string(kHome) + "소리\t스피커\t소리샘\ta.exe\t-\t50\t0\t1\n소리\t스피커\t쿵짝!\tb.exe\t-\t50\t0\t1\n재생\t소리샘\ta.exe\t재생\t10\t0\t100\t1\t0\n재생\t쿵짝!\tb.exe\t재생\t10\t0\t100\t1\t0\n재생\t다음\td.exe\t재생\t10\t0\t100\t1\t0\n";
        const auto log = [&](const char* in, const char* a, const char* w = "") { return run13(in, a, w, st, menu, dot).first; }; const auto say13 = [&](const char* in, const char* a, const char* w = "") { return run13(in, a, w, st, menu, dot).second; };
        SAME(log("소리샘 소리 꺼 줘", "mute"), "소리 스피커 a.exe 음소거"); SAME(log("쿵짝! 멈춰 줘", "media.pause"), "재생 b.exe 멈춤");  // 이름을 꼭 같게 말했으면 그 앱만 바로 한다
        SAME(log("쿵짝 멈춰 줘", "media.pause"), ""); CHECK(has(say13("쿵짝 소리 꺼 줘", "mute"), "소리를 끌까?") && !has(say13("쿵짝 소리 꺼 줘", "mute"), "PC 전체"));                          // 부호를 빼고 부르면 그 앱을 다룰지 묻는다
        SAME(log("디스코드 하는데 소리샘 멈춰 줘", "media.pause"), "재생 a.exe 멈춤"); SAME(log("소리샘 켜고 디스코드 소리 꺼 줘", "mute"), "소리 스피커 discord.exe 음소거");                       // 말 바로 앞의 이름이 먼저다
        CHECK(has(say13("소리샘 소리 끄고 쿵짝! 소리 꺼 줘", "mute"), "하나씩 말해 줘") && log("소리샘 소리 끄고 쿵짝! 소리 꺼 줘", "mute").empty());
        SAME(log("소리샘 소리 줄이고 전체 볼륨은 30으로 해", "volume.set", "30"), "전체 볼륨 30"); SAME(log("소리샘 소리 줄이고 전체 볼륨은 30으로 해", "volume.down"), "소리 스피커 a.exe 볼륨 40");
        SAME(log("소리샘 소리 꺼 줘 전체 볼륨은 30으로 해 줘", "volume.set", "30"), "전체 볼륨 30"); for (const char* in : {"디스코드 소리 줄이고 화면 꺼 줘", "디스코드 소리줄이고 화면 꺼 줘"}) CHECK(!has(say13(in, "mute"), "디스코드 소리") && !has(say13(in, "mute"), "Discord"));
        // 그 이름의 소리에 다른 일을 시키고 이번 일은 어디에 하라는지 말하지 않았으면 묻는다. "전체"라고 했거나 다른 앱을 말했으면 그대로 한다
        for (const auto& c : std::vector<std::array<const char*, 3>>{{"소리샘 소리 켜 놓고 시끄러워 줄여 줘", "volume.down", ""}, {"디스코드 소리 켜고 줄여 줘", "volume.down", ""}, {"크롬 소리 켜고 줄여 줘", "volume.down", ""}, {"소리샘 줄이고 디스코드 소리 꺼 줘", "volume.down", ""}, {"무음도 소리 켜고 음소거해 줘", "mute", ""}, {"쿵짝! 키우고 크롬 볼륨 켜 줘", "volume.up", ""}, {"쿵짝! 소리 켜고 30으로 해 줘", "volume.set", "30"}, {"소리샘 소리 켜고 소리 줄여 줘", "volume.down", ""}, {"쿵짝! 노래 그만 듣고 다음 곡 틀어 줘", "media.next", ""}}) {
            const auto r = run13(c[0], c[1], c[2], st, menu, dot); SAME(r.first, ""); CHECK(has(r.second, "확실하지 않아"));
        }
        for (const char* in : {"디스코드 줄이고 소리샘 소리 켜 줘", "디스코드 좀 줄이고 쿵짝! 소리는 켜 줘", "소리샘 소리 켜고 디스코드 줄여 줘"}) SAME(log(in, "volume.down"), "소리 스피커 discord.exe 볼륨 40");  // 다른 일을 시킨 앱에 이번 일을 하지 않는다
        SAME(log("소리샘 소리가 너무 크고 시끄러워 줄여 줘", "volume.down"), "소리 스피커 a.exe 볼륨 40"); SAME(log("소리샘 소리 켜고 전체 소리 줄여 줘", "volume.down"), "전체 볼륨 40"); SAME(log("볼륨 30으로 하고 소리샘 소리 꺼 줘", "volume.set", "30"), "전체 볼륨 30"); SAME(log("소리샘 소리 켜 놓고 디스코드 소리 줄여 줘", "volume.down"), "소리 스피커 discord.exe 볼륨 40");
        SAME(log("디스코드 하는데 소리샘 멈춰 줘", "media.pause", "스포티파이"), "재생 a.exe 멈춤"); SAME(log("쿵짝! 꺼지면 노래 꺼 줘", "media.pause"), "재생 chrome 멈춤");
        { const auto r = run13("소리샘! 멈춰 줘", "media.pause", "", st, menu, dot); SAME(r.first, ""); CHECK(has(r.second, "멈출까?")); }  // 이름에 없는 부호를 붙여 말했으면 묻는다
        SAME(log("빗소리 조금만 줄여 줘", "volume.down"), "전체 볼륨 40"); SAME(log("다음 곡 틀어 줘", "media.next"), "재생 chrome 다음 곡"); SAME(log("다음 곡", "media.next"), "재생 chrome 다음 곡"); CHECK(!has(say13("다음으로 넘겨 줘", "media.next"), "그 앱") && !has(log("다음으로 넘겨 줘", "media.next"), "d.exe")); SAME(log("다음 다음 곡 틀어 줘", "media.next"), "재생 d.exe 다음 곡");
        CHECK(has(say13("소리샘 소리 줄이고 화면 꺼 줘", "mute"), "소리를 끌까?") && !has(say13("소리샘 소리 줄이고 화면 꺼 줘", "mute"), "소리샘 소리")); // 다른 일을 시킨 자리의 이름은 보지 않는다
        CHECK(has(say13("하이 튠 켜 줘", "launch", "하이 튠"), "찾지 못했어"));                                                                      // 앱 켜기는 그대로다
        { auto fake = std::make_shared<appdesk::Fake>(); CHECK(fake->load(st).empty()); pc::TaskBook b; b.use(appdesk::wrap(std::make_shared<Real>(menu), fake)); for (const char* in : {"소리샘 소리 꺼 줘", "쿵짝! 멈춰 줘"}) CHECK(b.propose(has(in, "멈춰") ? "media.pause" : "mute", "", in, true, false, dot).status == Status::Pending); SAME(fake->log(), ""); }
    }
    // ---- 14. 돌려 말한 소리와 재생(#175 바퀴 1) ----
    for (const bool dot : {false, true}) {
        const auto go = [dot](Rig& r, const std::string& in, const std::string& a, const std::string& w) { dot ? r.dot(in, a, w) : r.chat(in, a, w); };
        const auto want = [&](const std::string& in, const std::string& a, const std::string& w, const std::string& log) { Rig r(kHome); go(r, in, a, w); if (r.fake->log() != log) { std::printf("돌려 말한 소리%s %s [%s|%s] → %s / %s (기대 %s)\n", dot ? "." : "", in.c_str(), a.c_str(), w.c_str(), r.said().c_str(), r.fake->log().c_str(), log.c_str()); ++failures; } };
        const auto still = [&](const std::string& in, const std::string& a, const std::string& w = {}) { Rig r(kHome); go(r, in, a, w); if (r.t.status == Status::Succeeded || !r.fake->log().empty()) { std::printf("돌려 말한 소리%s 묻지 않음: %s [%s|%s] → %s / %s\n", dot ? "." : "", in.c_str(), a.c_str(), w.c_str(), r.said().c_str(), r.fake->log().c_str()); ++failures; } };
        // 이 PC를 가리키는 말은 앱의 이름이 아니다
        for (const char* pc : {"노트북", "피시", "피씨", "이 컴퓨터", "내 노트북", "데스크탑"}) { want(std::string(pc) + " 소리 45로 해 줘", "volume.set", std::string(pc) + " > 45", "전체 볼륨 45"); want(std::string(pc) + " 볼륨 내려 줘", "volume.down", pc, "전체 볼륨 40"); want(std::string(pc) + " 음소거해 줘", "mute", pc, "전체 음소거"); }
        if (!dot) still("디스코드 소리 45로 하지 말고 놔둬", "volume.set", "45");
        // 지금의 절반
        for (const char* in : {"소리 지금 절반으로 줄여 줘", "볼륨 반만 줄여 줘", "소리를 현재의 반쯤으로 낮춰 줘", "음량 절반 정도로 내려 줘"}) for (const char* a : {"volume.down", "volume.set"}) want(in, a, "", "전체 볼륨 25");
        want("소리 반으로 줄여 줘", "volume.set", "50", "전체 볼륨 25"); want("크롬 소리 지금의 반으로 줄여 줘", "volume.down", "크롬", "소리 스피커 chrome.exe 볼륨 40"); want("볼륨 절반으로 맞춰 줘", "volume.set", "50", dot ? "" : "전체 볼륨 50");
        for (const char* in : {"볼륨 절반으로 줄이지 마", "볼륨 반으로 안 줄여도 돼", "볼륨을 왜 반으로 줄이래", "동생이 볼륨 반으로 줄여 줬어", "나는 밤이면 볼륨 반으로 줄여", "주말이면 볼륨 반으로 줄여", "볼륨 반으로 줄이면 돼?", "엄마가 볼륨 지금의 절반으로 맞춰 달래", "저녁 여덟 시 반에 소리 줄여 줘", "크롬 소리는 반으로 줄이고 디스코드 소리는 키워 줘"}) { Rig r(kHome); go(r, in, "volume.set", "half"); if (!r.fake->log().empty()) { std::printf("절반 묻지 않음: %s → %s\n", in, r.fake->log().c_str()); ++failures; } }
        // 조금: 모델이 지은 수를 쓰지 않는다. 사용자가 말한 수는 그대로다
        want("소리 살짝만 올려 줘", "volume.up", "5", "전체 볼륨 60"); want("디스코드 소리 약간 줄여 줘", "volume.down", "디스코드 > Discord > 3", "소리 스피커 discord.exe 볼륨 40"); want("소리 조금만, 7만 올려 줘", "volume.up", "7", "전체 볼륨 57"); want("소리 조금 더 키워 줘", "volume.up", "", "전체 볼륨 60");
        // 소리가 나지 않게
        for (const char* in : {"크롬만 소리 안 나게 해 줘", "크롬 소리 안 들리게 해 줘", "크롬 소리 나지 않게 해 주세요", "크롬은 소리 전혀 안 나게 해 줄래"}) want(in, "mute", "크롬 > Google Chrome", "소리 스피커 chrome.exe 음소거");
        // 앞의 다른 일을 이음말로 이었어도 전체 소리다(#175 바퀴 3)
        for (const char* in : {"메모장 켠 다음에 소리 좀 줄여 줘", "빨래 널면서 소리 좀 줄여 줘", "크롬 내린 뒤에 볼륨 낮춰 줘", "밥 먹자마자 볼륨 낮춰 줘", "불 껐다가 켰네 소리 줄여 줘"}) want(in, "volume.down", "", "전체 볼륨 40");
        want("크롬 켠 다음에 디스코드 소리 줄여 줘", "volume.down", "디스코드", "소리 스피커 discord.exe 볼륨 40"); still("밥 먹으면서 소리 줄이지 마", "volume.down"); for (const char* in : {"통화하다가 볼륨 줄인 걸 까먹었잖아", "메모장 켠 다음에 소리 줄인 걸 깜빡했어"}) still(in, "volume.down"); want("빨래 널다가 시끄러워졌어 소리 줄여 줘", "volume.down", "", "전체 볼륨 40"); still("메모장 켠 다음에 가나바다 소리 줄여 줘", "volume.down");
        for (const char* in : {"디스코드만 안 들리게 해 줘", "디스코드만 전혀 안 들리게"}) want(in, "mute", "디스코드", "소리 스피커 discord.exe 음소거"); still("동생만 안 들리게 해 달래", "mute");
        want("소리 안 나게 해 줘", "mute", "", "전체 음소거"); want("소리 안 들리게", "mute", "", "전체 음소거");
        for (const char* in : {"소리 안 나게 하지 마", "동생이 소리 안 나게 해 놨어", "엄마가 소리 안 나게 해 달래", "나는 밤엔 소리 안 나게 해", "소리가 안 나", "소리 안 나게 하는 법 알아?", "친구가 소리 안 나게 해 줬어", "소리 안 나게 살살 닫아 줘"}) still(in, "mute");
        // 멈춤
        for (const char* in : {"노래 잠깐 세워 줘", "틀어 놓은 영상 좀 세워 줄래", "듣던 거 세워 둬", "음악 일시 정지해 줘", "영상 일시 중지 부탁해"}) for (const char* a : {"media.pause", "media.toggle"}) want(in, a, "", "재생 chrome 멈춤");
        for (const char* in : {"노래 들으면서 계획 세워 줘", "영상 세로로 세워 줘", "노래 세우지 마", "언니가 노래 세워 달래"}) still(in, "media.pause");
        for (const char* in : {"정신없다 볼륨 반으로 줄여 줘", "귀 아프다 소리 반으로 줄여 줘", "어지럽다 음량 반으로 내려 줘", "못 듣겠다 볼륨 반만 줄여 줘"}) { want(in, "volume.down", "", "전체 볼륨 25"); want(in, "volume.set", "50", "전체 볼륨 25"); }  // 앞말은 앱 이름이 아니라 푸념이다
        want("너무 크다 볼륨 낮춰 줘", "volume.down", "", "전체 볼륨 40"); still("가나바다 볼륨 낮춰 줘", "volume.down"); still("어지럽다 볼륨 줄이지 마", "volume.down");  // 모르는 이름은 전처럼 묻는다
        // 시킨 뒤 같은 말 안에서 거뒀다. `.`도 타자와 같다. 옆은 거두지 않은 말이다
        for (const char* in : {"볼륨 낮춰 줘 아냐 취소할래", "음량 내려 줘. 에이 됐다, 필요 없어", "소리 줄여 줘 아니다 그냥 냅둬", "볼륨 줄여 줘 방금 한 말 무시해"}) still(in, "volume.down");
        still("음소거해 줘 아니야 안 해도 돼", "mute"); still("크롬 소리 줄여 줘 아니다 관둬", "volume.down", "크롬");
        for (const char* in : {"볼륨 낮춰 줘 고마워", "음량 내려 줘 귀가 아파", "소리 줄여 줘. 부탁할게"}) want(in, "volume.down", "", "전체 볼륨 40");
        if (dot) for (const char* in : {"볼륨 낮춰 줘 약속이 취소됐거든", "소리 줄여 줘 그리고 청소는 안 해도 돼"}) want(in, "volume.down", "", "전체 볼륨 40");  // 다른 것을 거둔 말. 타자는 전처럼 묻는다
        // 소리와 곡을 이름 없이 부른 말. 옆은 같은 낱말로 시키지 않은 말이다
        for (const char* in : {"아 시끄러 좀 줄여 줘", "시끄러우니까 조금만 줄여 줄래", "시끄럽다. 얼른 낮춰 줘"}) want(in, "volume.down", "", "전체 볼륨 40");
        for (const char* in : {"시끄러우니까 말수 좀 줄여 줘", "옆집이 시끄러워서 잠을 줄였어", "시끄러워 커튼 내려 줘", "시끄러우면 줄이래", "시끄러워 줄이지 마"}) still(in, "volume.down");
        for (const char* in : {"다음 거 재생해 줘", "다음 걸로 넘겨 줘", "다음으로 좀 넘어가 줘", "이 음악 그만 듣고 다음 거", "지금 노래 말고 다음 걸로"}) want(in, "media.next", "", "재생 chrome 다음 곡");
        for (const char* in : {"다음 거 뭐야", "동생이 다음 거 틀어 달래", "다음 거는 틀지 마", "다음 걸로 주문해 줘", "다음으로 미뤄 줘", "이 노래 말고 다음 거 뭐였지"}) still(in, "media.next");
        // 물리친 값: 모델이 그것을 골랐어도 말에 맞는 값이 하나면 그 값으로 한다. 하나로 정해지지 않으면 전의 기준 그대로다
        want("볼륨 70 말고 35로 해 줘", "volume.set", "35", "전체 볼륨 35"); want("볼륨 70 말고 35로 해 줘", "volume.set", "70", "전체 볼륨 35"); want("볼륨 70이 아니라 35로 해 줘", "volume.set", "70", "전체 볼륨 35"); want("볼륨 5 말고 25로 해 줘", "volume.set", "25", "전체 볼륨 25"); want("볼륨 5 말고 25로 해 줘", "volume.set", "5", "전체 볼륨 25");
        want("크롬 말고 디스코드 소리 줄여 줘", "volume.down", "디스코드", "소리 스피커 discord.exe 볼륨 40"); want("크롬 말고 디스코드 소리 줄여 줘", "volume.down", "크롬", "소리 스피커 discord.exe 볼륨 40"); want("크롬 말고 스포티파이 멈춰 줘", "media.pause", "크롬", "재생 spotify.exe 멈춤");  // 모델이 물리친 앱을 골랐으면 말한 앱으로 고친다
        want("볼륨 70으로 하지 말고 35로 해 줘", "volume.set", "35", "전체 볼륨 35"); want("볼륨 70으로 하지 말고 35로 해 줘", "volume.set", "70", "전체 볼륨 35"); still("볼륨 70으로 하지 말고 놔둬", "volume.set", "70");
        for (const char* in : {"동생 자니까 소리 줄여 줘", "소리 좀 줄여 줬으면 좋겠어", "소리 줄여 주면 안돼?", "소리 줄이고 다음 곡 틀어 줘", "아까보다 소리 더 줄여 주세요", "소리 줄이자"}) want(in, "volume.down", "", "전체 볼륨 40");
        // 원래대로: 앱이 마지막으로 바꾸기 전으로. 그사이 바뀌었거나 바꾼 적이 없으면 그대로 둔다
        still("소리 원래대로 해 줘", "volume.set", "back");
        for (const char* a : {"volume.set", "unmute", "volume.up"}) { Rig r(kHome); go(r, "볼륨 15로 해 줘", "volume.set", "15"); go(r, "소리 원래대로 해 줘", a, ""); SAME(r.left(), ""); }
        { Rig r(kHome); go(r, "소리 꺼 줘", "mute", ""); go(r, "볼륨 다시 아까처럼 돌려 줘", "unmute", ""); SAME(r.left(), ""); }
        { Rig r(kHome); go(r, "크롬 소리 줄여 줘", "volume.down", "크롬"); go(r, "크롬 소리 원래대로 돌려 줘", "volume.up", "크롬"); SAME(r.left(), ""); go(r, "크롬 소리 꺼 줘", "mute", "크롬"); go(r, "크롬 소리 원래대로 해 줘", "unmute", "크롬"); SAME(r.left(), ""); }
        { Rig r(kHome); go(r, "볼륨 15로 해 줘", "volume.set", "15"); r.fake->master = 80; go(r, "소리 원래대로 해 줘", "volume.set", "back"); CHECK(r.t.status == Status::Failed && has(r.said(), "그사이")); SAME(r.left(), "전체 볼륨 50→80"); }
        for (const char* in : {"소리 원래대로 하지 마", "소리가 원래대로 안 돌아와", "언니가 소리 원래대로 해 달래", "소리 원래대로 해 놨어"}) { Rig r(kHome); go(r, "볼륨 15로 해 줘", "volume.set", "15"); go(r, in, "volume.set", "back"); SAME(r.left(), "전체 볼륨 50→15"); }
    }
    { std::string in; while (in.size() < 3900) in += "소리 안 나게 원래대로 반으로 "; for (const char* a : {"mute", "volume.set", "media.pause"}) { Rig r(kHome); r.chat(in, a, ""); SAME(r.fake->log(), ""); } }
    // ---- 11. 앱을 다루는 실행기가 없으면 전과 같다 ----
    { pc::TaskBook b; auto dev = std::make_shared<sysctl::Devices>(); b.use(std::make_shared<sysctl::SysExecutor>(nullptr, dev)); CHECK(has(b.propose("mute", "", "크롬 소리 꺼 줘", false).why, "앱 하나의 소리만 바꾸는 건 아직 못 해")); CHECK(b.propose("media.pause", "", "멈춰", false).status == Status::Rejected); }

    if (failures) { std::printf("%d failure(s)\n", failures); return 1; }
    std::printf("appctl_tests ok\n");
    return 0;
}
