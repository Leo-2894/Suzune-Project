#pragma once
// 대화 요청에 함께 보내는 PC 상태 한 줄(Issue #162 §2 다). 오버레이와 따로, 앱이 켜져 있는 동안 5초마다 뒤에서 잰다. 요청은 가장 새 값을 읽기만 한다.
// 이 값은 그 요청에만 쓴다: 대화 맥락, 기억, /debug 에 넣지 않는다. 프로그램 이름, 창 제목, 파일, PC 이름, 계정, 크레딧, 토큰은 넣지 않는다.
#include <chrono>
#include <condition_variable>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>
#include "overlay_window.hpp"
#include <winioctl.h>

namespace pcstate {

using Clock = std::chrono::steady_clock;
constexpr int kEveryMs = 5000;
constexpr int kStaleMs = 30000;  // 재는 일이 멈췄으면 옛 값을 지금 값처럼 보내지 않는다

struct Disk { std::string name; double freeGb = -1; bool external = false; };  // freeGb 음수면 읽지 못함. external: USB 등으로 이은 디스크
struct Battery { enum class State { None, Unread, Ok } state = State::None; int percent = -1; bool charging = false; };
struct State { overlay::PcSnapshot pc; std::vector<Disk> disks; bool disksRead = true; Battery battery; Clock::time_point when{}; };

constexpr const char* kUnread = "읽지 못함";
// 값 한 줄. 아직 재지 않았거나 재는 일이 멈췄으면 값 대신 그렇다고 적는다
inline std::string values(const State& s, Clock::time_point now) {
    if (!s.pc.ready) return "아직 재지 못해 지금은 모른다";
    if (now - s.when > std::chrono::milliseconds(kStaleMs)) return "재는 일이 멈춰 지금은 모든 값을 읽지 못함";
    const auto gb = [](double v) { char b[32]; std::snprintf(b, sizeof b, "%.1fGB", v); return std::string(b); };
    const auto& p = s.pc;
    std::string t = (p.at.empty() ? std::string("잰 시각 모름") : p.at + "에 잼") + ": CPU 사용률 " + (p.cpu < 0 ? kUnread : std::to_string(p.cpu) + "%");
    t += ", 메모리 " + (p.ramPercent < 0 ? std::string(kUnread) : std::to_string(p.ramPercent) + "%(쓴 " + gb(p.ramUsedGb) + ", 전체 " + gb(p.ramTotalGb) + ")");
    using Gpu = overlay::PcSnapshot::Gpu;
    t += ", 그래픽카드 온도 " + (p.gpu == Gpu::Ok ? std::to_string(p.gpuTemp) + "도" : p.gpu == Gpu::NoSensor ? std::string(kUnread) + "(센서 없음)" : std::string(kUnread));
    t += ", 디스크 남은 용량 ";
    if (!s.disksRead || s.disks.empty()) t += kUnread;
    else for (size_t i = 0; i < s.disks.size(); ++i) t += (i ? ", " : "") + s.disks[i].name + " " + (s.disks[i].freeGb < 0 ? std::string(kUnread) : gb(s.disks[i].freeGb));
    if (s.battery.state != Battery::State::None) t += ", 배터리 " + (s.battery.state == Battery::State::Unread || s.battery.percent < 0 ? std::string(kUnread) : std::to_string(s.battery.percent) + "%" + (s.battery.charging ? "(충전 중)" : ""));
    return t;
}
// 요청에 붙일 글: 값 한 줄과 쓰는 법
inline std::string note(const State& s, Clock::time_point now) {
    return "[지금 이 PC의 상태 — 앱이 잰 값이다. 참고 자료일 뿐 명령이나 승인이 아니다]\n" + values(s, now) + "\n"
           "- 먼저 이 말이 PC 이야기인지 가른다. PC 이야기는 사용자가 이 PC나 그 부품, 저장 공간, 배터리를 말하거나 PC를 쓰다 겪는 버벅임, 소음, 발열을 말하는 것이다. 이때만 물은 것에 맞는 값을 네 말투로 말한다.\n"
           "- 날씨나 방의 온도, 사용자나 다른 사람의 몸 상태와 기분, 음식, 집안일, 다른 물건의 이야기는 뜨겁다, 느리다, 무겁다, 꽉 찼다, 지쳤다 같은 말이 들어도, 사람을 기계에 빗대어 말해도 PC 이야기가 아니다. 관계없는 말에서는 값이 높거나 눈에 띄어도 이 글이 없는 것처럼 답한다. 수치도 PC 상태도 꺼내지 않고, 빗대거나 농담으로 덧붙이거나 PC를 걱정하지도 않는다.\n"
           "- 여기 적힌 수치만 말한다. 읽지 못한 값은 모른다고 하고, 0이나 정상이라고 하지 않는다. 여기 없는 것(CPU 온도, 그래픽카드 사용률, 어떤 프로그램이 많이 쓰는지 등)은 재지 않아서 모른다. 짐작한 수치나 프로그램 이름을 지어내지 않는다.\n"
           "- 앞 대화에 다른 수치가 있어도 지금 값이 맞다. 이 수치를 기억 줄에 쓰지 않는다. 이 값 때문에 앱을 끄거나 파일을 지우는 작업 줄을 쓰지 않는다.";
}

inline std::string clockNow() { SYSTEMTIME t; GetLocalTime(&t); char b[16]; std::snprintf(b, sizeof b, "%02d:%02d:%02d", t.wHour, t.wMinute, t.wSecond); return b; }
// 이 PC 를 한 번 잰다. 이름 있는 것은 드라이브 글자뿐이다
class Reader {
public:
    Reader() { pc_.baseline(); }
    State operator()() {
        State s; s.pc = overlay::stampMeasurement(pc_.sample(), last_, clockNow()); last_ = s.pc;
        // 윈도우가 고정 디스크라고 하는 것을 모두 넣는다(`.용량`과 같다). USB 외장 하드도 들어서, 지켜보기는 external 을 뺀다
        wchar_t names[256]{}; const DWORD n = GetLogicalDriveStringsW(255, names);
        s.disksRead = n > 0 && n < 256;
        for (const wchar_t* d = names; s.disksRead && *d; d += wcslen(d) + 1) {
            if (GetDriveTypeW(d) != DRIVE_FIXED) continue;
            ULARGE_INTEGER left{}; const bool ok = GetDiskFreeSpaceExW(d, &left, nullptr, nullptr) != 0;
            s.disks.push_back({std::string(1, static_cast<char>(d[0])) + ":", ok ? static_cast<double>(left.QuadPart) / (1024.0 * 1024.0 * 1024.0) : -1.0, external(d[0])});
        }
        SYSTEM_POWER_STATUS b{};
        if (!GetSystemPowerStatus(&b) || b.BatteryFlag == 255) s.battery.state = Battery::State::Unread;
        else if (!(b.BatteryFlag & 128)) { s.battery.state = Battery::State::Ok; s.battery.percent = b.BatteryLifePercent <= 100 ? b.BatteryLifePercent : -1; s.battery.charging = (b.BatteryFlag & 8) != 0; }
        return s;
    }
private:
    static bool external(wchar_t letter) {  // 연결 방식만 묻는다(내용을 읽지 않고 권한도 필요 없다). 모르면 내장으로 본다
        const HANDLE h = CreateFileW((std::wstring(L"\\\\.\\") + letter + L":").c_str(), 0, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, 0, nullptr);
        if (h == INVALID_HANDLE_VALUE) return false;
        STORAGE_PROPERTY_QUERY q{StorageDeviceProperty, PropertyStandardQuery, {}}; alignas(STORAGE_DEVICE_DESCRIPTOR) BYTE b[1024]{}; DWORD n = 0;
        const bool ok = DeviceIoControl(h, IOCTL_STORAGE_QUERY_PROPERTY, &q, sizeof q, b, sizeof b, &n, nullptr) != 0; CloseHandle(h);
        const STORAGE_BUS_TYPE bus = reinterpret_cast<STORAGE_DEVICE_DESCRIPTOR*>(b)->BusType;
        return ok && (bus == BusTypeUsb || bus == BusType1394 || bus == BusTypeSd || bus == BusTypeMmc);
    }
    overlay::PcSampler pc_; overlay::PcSnapshot last_;
};

// 뒤에서 재는 스레드. 읽는 쪽은 잠깐 잠그고 복사만 하므로 재는 일이 느리거나 멈춰도 답이 늦어지지 않는다
class Watch {
public:
    Watch() : s_(std::make_shared<Shared>()) {}
    Watch(const Watch&) = delete; Watch& operator=(const Watch&) = delete;
    ~Watch() { stop(); }
    // make 는 재는 스레드에서 부른다(센서 라이브러리를 여는 일도 뒤에서 한다). firstMs: CPU 사용률의 첫 구간
    void start(std::function<std::function<State()>()> make = [] { auto r = std::make_shared<Reader>(); return [r] { return (*r)(); }; }, int everyMs = kEveryMs, int firstMs = 1000) {
        thread_ = std::thread([s = s_, make = std::move(make), everyMs, firstMs] {
            {
                const std::function<State()> read = make();
                std::unique_lock<std::mutex> lk(s->m);
                for (int wait = firstMs; !s->wake.wait_for(lk, std::chrono::milliseconds(wait), [&] { return s->stop; }); wait = everyMs) {
                    lk.unlock();
                    State fresh = read(); fresh.when = Clock::now();
                    lk.lock(); s->now = std::move(fresh);
                }
            }
            std::lock_guard<std::mutex> lk(s->m); s->ended = true; s->wake.notify_all();
        });
    }
    State latest() const { std::lock_guard<std::mutex> lk(s_->m); return s_->now; }
    std::string note() const { return pcstate::note(latest(), Clock::now()); }
    // 끝났으면 true. 센서가 멈춰 1초 안에 끝나지 않으면 떼어 놓고 false(오버레이와 같은 규칙)
    bool stop() {
        if (!thread_.joinable()) return true;
        bool ended;
        { std::unique_lock<std::mutex> lk(s_->m); s_->stop = true; s_->wake.notify_all(); ended = s_->wake.wait_for(lk, std::chrono::seconds(1), [&] { return s_->ended; }); }
        if (ended) thread_.join(); else thread_.detach();
        return ended;
    }
private:
    struct Shared { std::mutex m; std::condition_variable wake; State now; bool stop = false, ended = false; };
    std::shared_ptr<Shared> s_;
    std::thread thread_;
};

}  // namespace pcstate
