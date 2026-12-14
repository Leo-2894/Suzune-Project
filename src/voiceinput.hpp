#pragma once
// 누르고 말하기(Issue #126 범위 1): 마이크 녹음(winmm 16kHz 모노)과 설치한 whisper.cpp 찾기·속도 재기.
// 마이크는 듣기 한 번 동안만 열고 끝나면 닫는다. 소리는 이 PC 밖으로 보내지 않는다(받아쓰기는 로컬 whisper-cli).
// 시험(CI·자동 시험)은 SUZUNE_VOICE_FILE 에 16kHz 모노 WAV 를 주면 마이크를 열지 않고 그 소리를 마이크처럼 넣는다.
#include <windows.h>
#include <mmsystem.h>
#include <array>
#include <atomic>
#include <cmath>
#include <filesystem>
#include <memory>
#include <mutex>
#include <string>
#include <vector>
#include "stt.hpp"

namespace voiceinput {

namespace fs = std::filesystem;

inline std::wstring envWide(const wchar_t* name) {
    const DWORD n = GetEnvironmentVariableW(name, nullptr, 0);
    if (!n) return {};
    std::wstring v(n, L'\0'); v.resize(GetEnvironmentVariableW(name, v.data(), n)); return v;
}

// 설치 위치: %LOCALAPPDATA%\Suzune\whisper\Release\whisper-cli.exe, models\ggml-<small|base>.bin.
// SUZUNE_WHISPER_DIR 를 주면 그 폴더를 쓰고 설치는 하지 않는다(개발·CI).
struct Engine {
    fs::path dir, cli, model;
    std::string modelName;  // small, base 또는 빈 값
    bool fixed = false;     // 환경 변수로 정했다
    bool present() const { return !modelName.empty() && fs::exists(cli); }
};
inline Engine at(const fs::path& dir, bool fixed) {
    Engine e;
    e.fixed = fixed; e.dir = dir;
    if (e.dir.empty()) return e;
    e.cli = e.dir / L"Release" / L"whisper-cli.exe";
    std::error_code ec;
    for (const char* m : {"small", "base"}) {
        const fs::path p = e.dir / L"models" / (L"ggml-" + std::wstring(m, m + std::char_traits<char>::length(m)) + L".bin");
        if (fs::exists(p, ec)) { e.model = p; e.modelName = m; break; }
    }
    return e;
}
inline Engine locate(const std::wstring& env, const std::wstring& localAppData) {
    if (!env.empty()) return at(fs::path(env), true);
    return at(localAppData.empty() ? fs::path() : fs::path(localAppData) / L"Suzune" / L"whisper", false);
}

// Windows 마이크 개인정보 설정이 막고 있으면 이유를 돌려준다(빈 문자열이면 막지 않음).
inline std::string privacyBlock() {
    auto denied = [](HKEY root, const wchar_t* sub) {
        wchar_t v[32]{}; DWORD n = sizeof v;
        return RegGetValueW(root, sub, L"Value", RRF_RT_REG_SZ, nullptr, v, &n) == ERROR_SUCCESS && std::wstring(v) == L"Deny";
    };
    const wchar_t* base = L"Software\\Microsoft\\Windows\\CurrentVersion\\CapabilityAccessManager\\ConsentStore\\microphone";
    const std::wstring desktop = std::wstring(base) + L"\\NonPackaged";
    if (denied(HKEY_LOCAL_MACHINE, base)) return "Windows 설정에서 이 PC 의 마이크 사용이 꺼져 있어. 설정 > 개인 정보 및 보안 > 마이크에서 켜 줘.";
    if (denied(HKEY_CURRENT_USER, base)) return "Windows 설정에서 마이크 사용이 꺼져 있어. 설정 > 개인 정보 및 보안 > 마이크에서 켜 줘.";
    if (denied(HKEY_CURRENT_USER, desktop.c_str())) return "Windows 설정에서 데스크톱 앱의 마이크 사용이 꺼져 있어. 설정 > 개인 정보 및 보안 > 마이크 > '데스크톱 앱이 마이크에 액세스하도록 허용'을 켜 줘.";
    return {};
}

// 마이크(기본 장치). 듣기 한 번 동안만 연다.
class WaveIn : public stt::Source {
public:
    ~WaveIn() override {
        if (!h_) return;
        waveInReset(h_);
        for (auto& b : hdr_) waveInUnprepareHeader(h_, &b, sizeof b);
        waveInClose(h_);
        if (event_) CloseHandle(event_);
    }
    std::string open() override {
        if (std::string p = privacyBlock(); !p.empty()) return p;
        if (waveInGetNumDevs() == 0) return "마이크가 없어. 마이크를 연결하고 다시 해 줘.";
        WAVEFORMATEX f{}; f.wFormatTag = WAVE_FORMAT_PCM; f.nChannels = 1; f.nSamplesPerSec = stt::kRate; f.wBitsPerSample = 16;
        f.nBlockAlign = 2; f.nAvgBytesPerSec = stt::kRate * 2;
        event_ = CreateEventW(nullptr, FALSE, FALSE, nullptr);
        const MMRESULT r = waveInOpen(&h_, WAVE_MAPPER, &f, reinterpret_cast<DWORD_PTR>(event_), 0, CALLBACK_EVENT);
        if (r != MMSYSERR_NOERROR) { h_ = nullptr; return "마이크를 열지 못했어(" + std::to_string(r) + "). 다른 앱이 쓰고 있거나 Windows 설정에서 막혀 있을 수 있어."; }
        for (size_t i = 0; i < hdr_.size(); ++i) {
            buf_[i].assign(stt::kRate / 10, 0);  // 100ms 조각
            hdr_[i] = WAVEHDR{}; hdr_[i].lpData = reinterpret_cast<LPSTR>(buf_[i].data()); hdr_[i].dwBufferLength = static_cast<DWORD>(buf_[i].size() * 2);
            waveInPrepareHeader(h_, &hdr_[i], sizeof hdr_[i]); waveInAddBuffer(h_, &hdr_[i], sizeof hdr_[i]);
        }
        if (waveInStart(h_) != MMSYSERR_NOERROR) return "마이크 녹음을 시작하지 못했어.";
        return {};
    }
    size_t read(int16_t* out, size_t max) override {
        for (int wait = 0; wait < 20; ++wait) {  // 2초 안에 조각이 안 오면 장치가 멈춘 것으로 본다
            WAVEHDR& b = hdr_[next_];
            if (b.dwFlags & WHDR_DONE) {
                const size_t n = (std::min)(max, static_cast<size_t>(b.dwBytesRecorded / 2));
                std::copy(buf_[next_].begin(), buf_[next_].begin() + static_cast<std::ptrdiff_t>(n), out);
                b.dwFlags &= ~static_cast<DWORD>(WHDR_DONE);
                waveInAddBuffer(h_, &b, sizeof b);
                next_ = (next_ + 1) % hdr_.size();
                return n;
            }
            WaitForSingleObject(event_, 100);
        }
        return 0;
    }
private:
    HWAVEIN h_ = nullptr; HANDLE event_ = nullptr;
    std::array<WAVEHDR, 4> hdr_{}; std::array<std::vector<int16_t>, 4> buf_; size_t next_ = 0;
};

// 듣기 한 번. 동시에 두 번 듣지 않는다(마이크 단추를 두 번 눌러도 하나만).
class Listener {
public:
    explicit Listener(fs::path temp) : temp_(std::move(temp)) {}
    void use(Engine e) { std::lock_guard<std::mutex> lk(mu_); engine_ = std::move(e); }
    Engine engine() { std::lock_guard<std::mutex> lk(mu_); return engine_; }
    bool busy() const { return busy_; }
    void stop() { stop_ = true; }

    // hint: 받아쓰기 힌트(캐릭터 이름 같은 낱말).
    stt::Heard listen(const std::string& hint) {
        stt::Heard h;
        bool expected = false;
        if (!busy_.compare_exchange_strong(expected, true)) { h.why = "이미 듣고 있어."; return h; }
        struct Free { std::atomic<bool>& b; ~Free() { b = false; } } free{busy_};
        stop_ = false;
        const Engine e = engine();
        if (!e.present()) { h.why = "받아쓰기 모델이 설치되지 않았어. 음성 입력을 켜려면 먼저 설치해 줘."; return h; }
        const std::wstring file = envWide(L"SUZUNE_VOICE_FILE");
        std::unique_ptr<stt::Source> src;
        if (!file.empty()) src = std::make_unique<stt::FileSource>(fs::path(file), true); else src = std::make_unique<WaveIn>();
        return stt::listen(*src, [&](const fs::path& wav, std::string& err) { return stt::runWhisper(e.cli, e.model, wav, hint, err); }, temp_, [this] { return stop_.load(); });
    }

private:
    fs::path temp_;
    std::mutex mu_;
    Engine engine_;
    std::atomic<bool> busy_{false}, stop_{false};
};

// 설치 직후 이 PC 의 받아쓰기 속도를 잰다: 3초짜리 말 비슷한 소리를 한 번 받아쓴 시간(ms). 실패하면 -1.
// 기준(docs/operations/voice-input.md): small 이 kSlowMs 를 넘으면 base 를 권한다.
// 전역 단축키(자체 앱 창에서만 등록). 다른 프로그램이 이미 쓰면 등록하지 못하고, 그 이유와 대신 쓸 방법을 화면 안내로 보인다(R1-2).
// Ctrl+Alt+M 은 사용자 PC 에서 다른 프로그램이 쓰고 있어(1409, Issue #48 에서도 같은 이유로 /fm 기본값을 바꿨다) J 로 정했다
constexpr const char* kDefaultMicHotkey = "Ctrl+Alt+J";
struct MicHotkey { std::mutex m; std::string name, note; };  // 등록한 조합(못 했으면 빈 값)과 화면 안내
// why 가 있으면 조합을 알 수 없는 경우, 없으면 RegisterHotKey 실패(error 는 GetLastError)
inline std::string micHotkeyNote(const std::string& combo, const std::string& why, unsigned long error) {
    const std::string head = !why.empty() ? "음성 입력 단축키 조합(" + combo + ")을 알 수 없어 등록하지 않았어: " + why
                           : error == 1409 ? "음성 입력 단축키 " + combo + " 는 다른 프로그램이 이미 쓰고 있어 등록하지 못했어."
                           : "음성 입력 단축키 " + combo + " 를 등록하지 못했어(오류 " + std::to_string(error) + ").";
    return head + " MIC 단추나 /mic 로 말할 수 있고, --mic-hotkey=<조합> 으로 단축키를 바꿀 수 있어.";
}
// 호출 대기(Issue #126 범위 2) 켜기·끄기 단축키. 누르고 말하기(J)·투명 모드(K)·오버레이(O)와 겹치지 않는다
constexpr const char* kDefaultListenHotkey = "Ctrl+Alt+L";
inline std::string listenHotkeyNote(const std::string& combo, const std::string& why, unsigned long error) {
    const std::string head = !why.empty() ? "호출 대기 단축키 조합(" + combo + ")을 알 수 없어 등록하지 않았어: " + why
                           : error == 1409 ? "호출 대기 단축키 " + combo + " 는 다른 프로그램이 이미 쓰고 있어 등록하지 못했어."
                           : "호출 대기 단축키 " + combo + " 를 등록하지 못했어(오류 " + std::to_string(error) + ").";
    return head + " 화면 위 '호출' 단추나 /listen off 로 끌 수 있고, --listen-hotkey=<조합> 으로 단축키를 바꿀 수 있어.";
}

constexpr long long kSlowMs = 4000;
inline long long measureMs(const fs::path& cli, const fs::path& model, const fs::path& temp) {
    std::vector<int16_t> s;
    for (int i = 0; i < stt::kRate * 3; ++i) { const double t = static_cast<double>(i) / stt::kRate; s.push_back(static_cast<int16_t>(3000 * std::sin(2 * 3.14159 * (180 + 40 * std::sin(2 * 3.14159 * 4 * t)) * t))); }
    std::error_code ec; fs::create_directories(temp, ec);
    const fs::path wav = temp / ("suzune-voice-speed-" + std::to_string(GetCurrentProcessId()) + ".wav");
    if (!stt::writeWav(wav, s)) return -1;
    const auto t0 = std::chrono::steady_clock::now();
    std::string err; stt::runWhisper(cli, model, wav, "", err);
    const long long ms = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - t0).count();
    fs::remove(wav, ec);
    return err.empty() ? ms : -1;
}

}  // namespace voiceinput
