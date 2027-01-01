// 소리·밝기·미디어·시스템 정보 실행기(Issue #131 ②, AS-02). 가짜 장치와 "장치 없음"(기본 Devices)만 쓴다. 이 PC 의 소리·밝기·재생은 바꾸지 않는다.
// --probe: 이 PC 의 실제 장치를 읽기만 한다(값을 바꾸지 않는다). 장치 없는 PC(CI)에서는 장치 없음 경로가 실제로 대상 없음·지원 안 함으로 끝나는지 본다.
// --live <동작> [값]: 이 PC 에서 그 동작 하나를 실제로 실행하고 다시 읽은 값을 찍는다. 사용자 승인을 받은 실행 기록용이고 ctest 는 부르지 않는다.
#include <cstdio>
#include <memory>
#include <string>
#include <thread>
#include "../src/sysctl.hpp"
#include "../src/syswin.hpp"

static int failures = 0;
#define CHECK(c) do { if (!(c)) { std::printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); ++failures; } } while (0)
static bool has(const std::string& s, const char* w) { return s.find(w) != std::string::npos; }

// 값을 기억하는 가짜 장치. stuck 이면 바꾸라는 요청을 받고도 값이 그대로다(확인 실패 경로).
struct FakeDev : sysctl::Devices {
    int vol = 50, mute = 0, light = 40; sysctl::Media m{true, false, "곡A"}; sysctl::Battery bat{true, true, true, 83};
    std::vector<sysctl::Drive> disks{{"C:", 120ull << 30, 476ull << 30}};
    bool stuck = false, refuse = false; int waits = 0;
    int volume() override { return vol; }
    bool setVolume(int v) override { if (refuse) return false; if (!stuck) vol = v; return true; }
    int muted() override { return mute; }
    bool setMuted(bool on) override { if (refuse) return false; if (!stuck) mute = on; return true; }
    int brightness() override { return light; }
    bool setBrightness(int v) override { if (refuse) return false; if (!stuck) light = v; return true; }
    sysctl::Media media() override { return m; }
    bool mediaSend(pc::Action a) override {
        if (refuse) return false;
        if (stuck) return true;
        if (a == pc::Action::MediaToggle) m.playing = !m.playing; else m.track += a == pc::Action::MediaNext ? "+" : "-";
        return true;
    }
    sysctl::Battery battery() override { return bat; }
    std::vector<sysctl::Drive> drives() override { return disks; }
    std::tm now() override { std::tm t{}; t.tm_year = 126; t.tm_mon = 11; t.tm_mday = 14; t.tm_wday = 1; t.tm_hour = 22; t.tm_min = 5; return t; }
    void wait(int) override { ++waits; }
};
struct NoClock : FakeDev { std::tm now() override { return std::tm{}; } };

static int probe() {  // 읽기만 한다. 값은 찍지 않고 있음·없음만 찍는다
    sysctl::SysExecutor x(nullptr, std::make_shared<syswin::WinDevices>());
    int bad = 0;
    for (pc::Action a : {pc::Action::VolumeSet, pc::Action::Mute, pc::Action::BrightnessSet, pc::Action::MediaToggle, pc::Action::SysTime, pc::Action::SysBattery, pc::Action::SysDisk}) {
        const pc::Found f = x.find(a, "30");
        const bool ok = f.fail == pc::Failure::None ? f.items.size() == 1 : f.items.empty() && !f.why.empty();
        std::printf("  [probe] %s: %s%s\n", pc::actionCode(a), f.fail == pc::Failure::None ? "있음" : pc::failureName(f.fail), ok ? "" : " (모양이 틀림)");
        bad += !ok;
    }
    const pc::Done t = x.run(pc::Action::SysTime, {});
    bad += t.fail != pc::Failure::None;
    std::printf(bad ? "sysctl_tests --probe: %d failures\n" : "sysctl_tests --probe ok\n", bad);
    return bad ? 1 : 0;
}

static int live(const std::string& code, const std::string& value) {  // 승인받은 이 PC 실행 기록용. 바꾸기 전과 다시 읽은 값을 찍는다
    auto dev = std::make_shared<syswin::WinDevices>();
    sysctl::SysExecutor x(nullptr, dev);
    const pc::Action a = pc::actionOf(code);
    if (!sysctl::mine(a)) { std::printf("모르는 동작: %s\n", code.c_str()); return 2; }
    auto state = [&] { const sysctl::Media m = dev->media(); return "볼륨 " + std::to_string(dev->volume()) + ", 음소거 " + std::to_string(dev->muted()) + ", 밝기 " + std::to_string(dev->brightness()) +
                                                            ", 재생 세션 " + (m.session ? (m.playing ? "재생 중" : "멈춤") : "없음"); };
    std::printf("전: %s\n", state().c_str());
    const pc::Found f = x.find(a, value);
    if (f.fail != pc::Failure::None) { std::printf("결과: %s — %s\n", pc::failureName(f.fail), f.why.c_str()); return 1; }
    const pc::Done d = x.run(a, f.items[0]);
    std::printf("결과: %s — %s\n뒤: %s\n", d.fail == pc::Failure::None ? "성공" : pc::failureName(d.fail), d.detail.c_str(), state().c_str());
    return d.fail == pc::Failure::None ? 0 : 1;
}

int main(int argc, char** argv) {
    if (argc > 1 && std::string(argv[1]) == "--probe") return probe();
    if (argc > 2 && std::string(argv[1]) == "--live") return live(argv[2], argc > 3 ? argv[3] : "");
    using namespace pc;
    auto book = [](std::shared_ptr<sysctl::Devices> d) { auto b = std::make_unique<TaskBook>(); auto x = std::make_shared<sysctl::SysExecutor>(std::make_shared<FakeExecutor>(), d); b->use(x); return b; };
    auto dotRun = [](TaskBook& b, const char* a, const char* w, const char* in) { return b.propose(a, w, in, false, false, true); };

    // ---- 소리: 정하기·올리기·내리기·음소거·해제. 성공은 다시 읽은 값으로만 ----
    {
        auto dev = std::make_shared<FakeDev>(); auto b = book(dev);
        Task t = dotRun(*b, "volume.set", "30", ".볼륨 30");
        CHECK(t.status == Status::Succeeded && dev->vol == 30 && has(t.why, "30"));
        t = dotRun(*b, "volume.up", "", ".볼륨 올려");
        CHECK(t.status == Status::Succeeded && dev->vol == 40);  // 기본 폭 10
        t = dotRun(*b, "volume.up", "20", ".볼륨 20 올려");
        CHECK(t.status == Status::Succeeded && dev->vol == 60);
        dev->vol = 95; t = dotRun(*b, "volume.up", "", ".볼륨 올려");
        CHECK(t.status == Status::Succeeded && dev->vol == 100);  // 100 을 넘지 않는다
        dev->vol = 5; t = dotRun(*b, "volume.down", "", ".볼륨 내려");
        CHECK(t.status == Status::Succeeded && dev->vol == 0);
        t = dotRun(*b, "mute", "", ".음소거");
        CHECK(t.status == Status::Succeeded && dev->mute == 1);
        t = dotRun(*b, "unmute", "", ".음소거 해제");
        CHECK(t.status == Status::Succeeded && dev->mute == 0);
        CHECK(dotRun(*b, "volume.set", "크게", ".볼륨 크게").fail == Failure::NoTarget);  // 값이 아닌 대상
        dev->vol = 50; dev->stuck = true;  // 0 에서 내리기는 바뀔 것이 없어 성공이라 가운데 값에서 본다
        for (const char* a : {"volume.set", "volume.up", "volume.down", "mute"}) {
            const Task s = dotRun(*b, a, std::string(a) == "volume.set" ? "70" : "", std::string(a) == "volume.set" ? ".볼륨 70" : ".볼륨 음소거");
            CHECK(s.status == Status::Failed && s.fail == Failure::VerifyFailed && !has(resultText(s), "완료"));
        }
        dev->stuck = false; dev->mute = 1; dev->stuck = true;
        CHECK(dotRun(*b, "unmute", "", ".음소거 해제").fail == Failure::VerifyFailed);
        dev->stuck = false; dev->refuse = true;
        CHECK(dotRun(*b, "volume.set", "10", ".볼륨 10").fail == Failure::ExecFailed);
    }
    {   // 장치 없음: 기본 Devices 는 소리 장치·밝기·재생 세션·배터리·드라이브가 없다
        auto b = book(std::make_shared<sysctl::Devices>());
        for (const char* a : {"volume.set", "volume.up", "volume.down", "mute", "unmute"}) {
            const Task t = dotRun(*b, a, std::string(a) == "volume.set" ? "30" : "", ".볼륨 30 음소거");
            CHECK(t.status == Status::Failed && t.fail == Failure::NoTarget && has(t.why, "소리 출력 장치가 없어"));
        }
        for (const char* a : {"brightness.set", "brightness.up", "brightness.down"}) {
            const Task t = dotRun(*b, a, std::string(a) == "brightness.set" ? "50" : "", ".밝기 50");
            CHECK(t.status == Status::Failed && t.fail == Failure::Unsupported && has(t.why, "이 화면은 밝기를 바꿀 수 없어"));
        }
        for (const char* a : {"media.toggle", "media.next", "media.prev"}) {
            const Task t = dotRun(*b, a, "", ".재생 다음곡 이전곡");
            CHECK(t.status == Status::Failed && t.fail == Failure::NoTarget && has(t.why, "재생 중인 앱이 없어"));
        }
        const Task bat = dotRun(*b, "sys.battery", "", ".배터리");
        CHECK(bat.fail == Failure::NoTarget && has(bat.why, "배터리가 없는 PC야"));
        CHECK(dotRun(*b, "sys.disk", "", ".남은 공간").fail == Failure::NoTarget);
        CHECK(dotRun(*b, "sys.time", "", ".몇 시").status == Status::Succeeded);  // 시계는 장치가 아니다
    }
    // ---- 밝기 ----
    {
        auto dev = std::make_shared<FakeDev>(); auto b = book(dev);
        CHECK(dotRun(*b, "brightness.set", "70", ".밝기 70").status == Status::Succeeded && dev->light == 70);
        CHECK(dotRun(*b, "brightness.up", "", ".밝기 올려").status == Status::Succeeded && dev->light == 80);
        CHECK(dotRun(*b, "brightness.down", "", ".밝기 내려").status == Status::Succeeded && dev->light == 70);
        dev->stuck = true;
        for (const char* a : {"brightness.set", "brightness.up", "brightness.down"}) CHECK(dotRun(*b, a, std::string(a) == "brightness.set" ? "20" : "", ".밝기 20").fail == Failure::VerifyFailed);
    }
    // ---- 미디어: 세션 상태가 바뀐 것을 확인했을 때만 성공 ----
    {
        auto dev = std::make_shared<FakeDev>(); auto b = book(dev);
        Task t = dotRun(*b, "media.toggle", "", ".재생");
        CHECK(t.status == Status::Succeeded && dev->m.playing);
        CHECK(dotRun(*b, "media.next", "", ".다음 곡").status == Status::Succeeded && dev->m.track == "곡A+");
        CHECK(dotRun(*b, "media.prev", "", ".이전 곡").status == Status::Succeeded && dev->m.track == "곡A+-");
        CHECK(!has(t.why, "곡A"));  // 곡 이름은 결과 줄·작업 기록에 넣지 않는다
        dev->stuck = true;
        for (const char* a : {"media.toggle", "media.next", "media.prev"}) {
            const Task s = dotRun(*b, a, "", ".재생 다음곡 이전곡");
            CHECK(s.status == Status::Failed && s.fail == Failure::VerifyFailed);
        }
        dev->stuck = false; dev->refuse = true;
        CHECK(dotRun(*b, "media.next", "", ".다음 곡").fail == Failure::ExecFailed);
    }
    // ---- 시스템 정보(읽기만) ----
    {
        auto dev = std::make_shared<FakeDev>(); auto b = book(dev);
        const Task t = dotRun(*b, "sys.time", "", ".지금 몇 시");
        CHECK(t.status == Status::Succeeded && has(t.why, "12월 14일(월)") && has(t.why, "오후 10:05"));
        const Task bat = dotRun(*b, "sys.battery", "", ".배터리");
        CHECK(bat.status == Status::Succeeded && has(bat.why, "83%") && has(bat.why, "충전 중"));
        dev->bat.charging = false; dev->bat.plugged = false;
        CHECK(has(dotRun(*b, "sys.battery", "", ".배터리").why, "전원 연결 안 됨"));
        dev->bat.percent = -1;
        CHECK(dotRun(*b, "sys.battery", "", ".배터리").fail == Failure::VerifyFailed);
        const Task disk = dotRun(*b, "sys.disk", "", ".남은 공간");
        CHECK(disk.status == Status::Succeeded && has(disk.why, "C:") && has(disk.why, "120.0GB") && has(disk.why, "476.0GB"));
        auto nc = book(std::make_shared<NoClock>());
        CHECK(dotRun(*nc, "sys.time", "", ".몇 시").fail == Failure::VerifyFailed);
    }
    // ---- 이 실행기가 맡지 않는 동작은 아래 실행기로 넘긴다 ----
    {
        auto base = std::make_shared<FakeExecutor>(); sysctl::SysExecutor x(base, std::make_shared<FakeDev>());
        CHECK(x.supports(Action::Launch) && x.supports(Action::VolumeSet) && x.supports(Action::SysDisk));
        CHECK(x.find(Action::Launch, "메모장").items.size() == 1 && base->finds == 1);
        sysctl::SysExecutor none(nullptr, nullptr);
        CHECK(!none.supports(Action::Launch) && none.supports(Action::Mute));
    }

    {   // 캐릭터가 말할 문장(#131 결정 7726925383 §1): 다시 읽은 값과 같다
        auto dev = std::make_shared<FakeDev>(); sysctl::SysExecutor x(nullptr, dev);
        auto talk = [&](pc::Action a, const char* v) { return x.run(a, pc::Target{"", v, "", 0, 0}).say; };
        CHECK(talk(pc::Action::VolumeSet, "30") == "볼륨을 30으로 맞췄어." && talk(pc::Action::VolumeUp, "") == "볼륨을 40으로 올렸어." && talk(pc::Action::VolumeDown, "5") == "볼륨을 35로 내렸어.");
        dev->vol = 100; CHECK(talk(pc::Action::VolumeUp, "") == "볼륨은 이미 100이야.");
        CHECK(talk(pc::Action::BrightnessSet, "70") == "화면 밝기를 70으로 맞췄어." && talk(pc::Action::SysTime, "") == "지금은 2026년 12월 14일(월) 오후 10:05야.");
        dev->bat = {true, false, true, 100}; CHECK(talk(pc::Action::SysBattery, "") == "지금 배터리는 100%야. 전원에 연결돼 있어.");
        dev->bat = {true, false, false, 52}; CHECK(talk(pc::Action::SysBattery, "") == "지금 배터리는 52%야. 전원에는 연결돼 있지 않아.");
        CHECK(talk(pc::Action::SysDisk, "") == "C 드라이브는 120.0GB 남았어. 전체는 476.0GB야.");
        dev->stuck = true; CHECK(talk(pc::Action::VolumeSet, "10").empty() && talk(pc::Action::MediaNext, "").empty());  // 확인하지 못했으면 말할 성공이 없다
    }
    {   // 재생 목록을 한 번 읽으면 COM 이 켜진 채로 남는다(Issue #164 결정 8087371397). 꺼지면 창 없이 켠 앱이 쉬었다 다시 읽을 때 죽는다. 읽기만 하고 재생은 바꾸지 않는다
        syswin::WinDevices().media();
        HRESULT hr = E_FAIL; APTTYPE type{}; APTTYPEQUALIFIER how{};
        std::thread([&] { hr = CoGetApartmentType(&type, &how); }).join();
        CHECK(SUCCEEDED(hr) && type == APTTYPE_MTA);
    }
    {   // 읽어서 알려 주기(#175 바퀴 3): 정한 것만 읽고, 바꾸지 않고, 프로그램 이름은 화면에만 둔다
        struct Pc : FakeDev {
            std::vector<sysctl::Program> list{{"가나", 2ull << 30}, {"다라", 5ull << 30}, {"마바", 1ull << 30}, {"사아", 3ull << 30}}; unsigned long long size = (16ull << 30) - (200ull << 20); std::string win = "Windows 11 Home 24H2"; long long up = 93900;
            std::vector<sysctl::Program> programs() override { return list; } unsigned long long ram() override { return size; } std::string windows() override { return win; } long long upSeconds() override { return up; }
        };
        auto dev = std::make_shared<Pc>(); sysctl::SysExecutor x(nullptr, dev);
        auto read = [&](const char* what) { const pc::Found f = x.find(Action::SysRead, what); return f.items.empty() ? pc::Done{f.fail, f.why} : x.run(Action::SysRead, f.items[0]); };
        CHECK(has(read("volume").say, "지금 볼륨은 50이야.") && !has(read("volume").say, "음소거")); dev->mute = 1; CHECK(has(read("볼륨").say, "음소거라 소리는 안 나.") && dev->vol == 50);
        CHECK(has(read("brightness").say, "40") && has(read("pc").say, "램은 16GB야.") && has(read("pc").say, "Windows 11 Home 24H2") && has(read("uptime").say, "1일 2시간 됐어."));
        CHECK(read("temperature").fail == Failure::Unsupported && read("").fail == Failure::Unsupported);
        const pc::Done top = x.run(Action::SysMemory, {});
        CHECK(top.fail == Failure::None && !has(top.say, "가나") && !has(top.detail, "가나") && top.material.find("다라") < top.material.find("사아") && top.material.find("사아") < top.material.find("가나") && !has(top.material, "마바"));
        CHECK(pc::shownOnly(Action::SysMemory));
        dev->list.clear(); dev->size = 0; dev->win.clear(); dev->up = -1; dev->light = -1; dev->vol = -1;
        CHECK(x.run(Action::SysMemory, {}).fail == Failure::VerifyFailed && read("pc").fail == Failure::VerifyFailed && read("uptime").fail == Failure::VerifyFailed && read("brightness").fail == Failure::Unsupported && read("volume").fail == Failure::NoTarget);
        CHECK(sysctl::span(59) == "1분이 안 된 시간" && sysctl::span(3600) == "1시간" && sysctl::span(5 * 86400) == "5일");
    }
    {   // 말로 물으면 승인 없이 읽는다. 묻거나 시킨 말이 아니면 전처럼 승인 칸이다(바꾸는 일의 기준은 그대로)
        for (const char* s : {"볼륨이 지금 어느 정도야", "이 노트북 윈도우가 홈이야 프로야", "메모리 뭐가 이렇게 많이 써", "켜 둔 지 얼마나 됐더라", "밝기 숫자 좀"}) CHECK(pc::requestForm(Action::SysRead, s));
        for (const char* s : {"램을 새로 샀어", "윈도우 배경이 예쁘다"}) CHECK(!pc::requestForm(Action::SysRead, s));
        CHECK(!pc::requestForm(Action::VolumeSet, "볼륨이 지금 어느 정도야") && !pc::requestForm(Action::VolumeSet, "볼륨 숫자 좀"));
    }
    if (failures) { std::printf("%d failure(s)\n", failures); return 1; }
    std::printf("sysctl_tests ok\n");
    return 0;
}
