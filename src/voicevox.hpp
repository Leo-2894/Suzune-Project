#pragma once
// VOICEVOX 합성(Issue #113). 앱이 설치한 VOICEVOX 엔진(run.exe)을 127.0.0.1 의 빈 포트에 띄우고 HTTP 로 부른다.
// 사용자가 따로 켜 둔 VOICEVOX(기본 포트 50021)는 쓰지도 건드리지도 않는다. 엔진은 Job 객체로 앱과 함께 끝난다.
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <atomic>
#include <filesystem>
#include <functional>
#include <mutex>
#include <string>
#include "dub.hpp"
#include "kokoro.hpp"
#include "voices.hpp"
#include "winhttp.hpp"

namespace voicevox {

namespace fs = std::filesystem;

using voices::Params;

inline bool present(const fs::path& dir) { std::error_code ec; return !dir.empty() && fs::is_regular_file(dir / L"run.exe", ec); }

// 설치 위치: 환경 변수 SUZUNE_VOICEVOX_DIR(정해 두면 그 폴더만 보고 설치를 권하지 않는다), 아니면 %LOCALAPPDATA%\Suzune\voicevox
struct Location { fs::path dir; bool installable; };
inline Location locate(const std::wstring& env, const std::wstring& localAppData) {
    if (!env.empty()) return {env, false};
    if (localAppData.empty()) return {{}, false};
    const fs::path local = fs::path(localAppData) / L"Suzune" / L"voicevox";
    return {local, !present(local)};
}

inline std::string urlEncode(const std::string& s) {
    std::string out;
    for (unsigned char c : s) {
        if ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-' || c == '_' || c == '.' || c == '~') out += static_cast<char>(c);
        else { out += '%'; out += "0123456789ABCDEF"[c >> 4]; out += "0123456789ABCDEF"[c & 15]; }
    }
    return out;
}

// audio_query 응답의 숫자 하나를 바꾼다. 그 이름이 없으면 false
inline bool setNumber(std::string& json, const char* name, double value) {
    const std::string key = std::string("\"") + name + "\":";
    const size_t at = json.find(key);
    if (at == std::string::npos) return false;
    const size_t from = at + key.size(), to = json.find_first_of(",}", from);
    if (to == std::string::npos) return false;
    const int hundredths = static_cast<int>((value < 0 ? -value : value) * 100 + 0.5);  // 로캘과 무관하게 소수점은 '.'
    json.replace(from, to - from, (value < 0 && hundredths ? "-" : "") + std::to_string(hundredths / 100) + "." + std::to_string(hundredths / 10 % 10) + std::to_string(hundredths % 10));
    return true;
}

inline unsigned short freePort() {  // 지금 비어 있는 127.0.0.1 포트. 못 구하면 0
    WSADATA data;
    if (WSAStartup(MAKEWORD(2, 2), &data)) return 0;
    unsigned short port = 0;
    const SOCKET s = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    sockaddr_in a{}; a.sin_family = AF_INET; a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    int len = sizeof a;
    if (s != INVALID_SOCKET && bind(s, reinterpret_cast<sockaddr*>(&a), len) == 0 && getsockname(s, reinterpret_cast<sockaddr*>(&a), &len) == 0) port = ntohs(a.sin_port);
    if (s != INVALID_SOCKET) closesocket(s);
    WSACleanup();
    return port;
}

class Engine {
public:
    struct Config {
        fs::path dir;
        DWORD startupMs = 90000, synthMs = 60000;
        // 검사용: 비어 있지 않으면 run.exe 와 실제 HTTP 대신 쓴다
        std::wstring command;
        std::function<HttpResponse(const wchar_t* method, const std::string& path, const std::string& body)> http;
    };
    explicit Engine(Config c) : cfg_(std::move(c)) {}
    ~Engine() { shutdown(); }
    Engine(const Engine&) = delete; Engine& operator=(const Engine&) = delete;

    bool installed() const { return !cfg_.command.empty() || present(cfg_.dir); }
    std::string unavailable() const {
        if (closing_) return "앱을 끝내는 중이야.";
        if (disabled_) return "합성이 연속으로 실패해서 껐어. /dubOn 으로 다시 시도해.";
        return installed() ? std::string() : std::string("VOICEVOX 가 없어. 캐릭터 화면의 '음성 설치'를 눌러.");
    }
    void retry() { disabled_ = false; failures_ = 0; }
    bool warm() {  // 켜졌으면 true
        std::lock_guard<std::mutex> lk(m_);
        if (unavailable().empty() && !running()) { std::string why; if (!start(why)) kill(); }  // 실패는 첫 합성이 다시 시도해서 알린다
        return running() && unavailable().empty();
    }
    unsigned short port() const { return port_; }

    SynthResult speak(const std::string& japanese, const Params& p, const std::function<bool()>& stale) {
        using E = SynthResult::Err;
        std::lock_guard<std::mutex> lk(m_);
        SynthResult r;
        if (closing_ || (stale && stale())) { r.err = E::Cancelled; return r; }
        r.detail = unavailable();
        if (!r.detail.empty()) { r.err = E::Missing; return r; }
        if (!running() && !start(r.detail)) {
            kill();
            r.err = closing_ ? E::Cancelled : E::Failed;
            if (!closing_) disabled_ = true;  // 시작 실패는 일시적이지 않다. 답변마다 다시 기다리지 않는다
            return r;
        }
        const std::string speaker = "speaker=" + std::to_string(p.style);
        const HttpResponse q = call(L"POST", "/audio_query?" + speaker + "&text=" + urlEncode(japanese), "", cfg_.synthMs);
        std::string query = q.body;
        if (q.err == HttpResponse::Err::None && q.status == 200 && setNumber(query, "speedScale", p.speed) && setNumber(query, "intonationScale", p.intonation) && (p.pitch == 0.0 || setNumber(query, "pitchScale", p.pitch))) {
            const HttpResponse w = call(L"POST", "/synthesis?" + speaker, query, cfg_.synthMs);
            if (w.err == HttpResponse::Err::None && w.status == 200 && w.body.size() > 44 && w.body.compare(0, 4, "RIFF") == 0 && w.body.size() <= kokoro::kMaxWavBytes) {
                failures_ = 0; r.wav = w.body; return r;
            }
            r.err = w.err == HttpResponse::Err::Timeout ? E::Timeout : E::Failed;
        } else r.err = q.err == HttpResponse::Err::Timeout ? E::Timeout : E::Failed;
        r.detail = r.err == E::Timeout ? "VOICEVOX 가 제때 응답하지 않아." : "VOICEVOX 가 이 문장을 만들지 못했어.";
        if (closing_) r.err = E::Cancelled;
        else if (++failures_ >= kokoro::kMaxFailures) disabled_ = true;
        if (r.err == E::Timeout || !running()) kill();  // 멈추거나 죽은 엔진은 다음 요청에서 새로 켠다
        return r;
    }

    void shutdown() {
        closing_ = true;
        std::lock_guard<std::mutex> lk(m_);
        kill();
    }

private:
    bool running() const { return process_ && WaitForSingleObject(process_, 0) == WAIT_TIMEOUT; }
    void kill() {
        if (job_) TerminateJobObject(job_, 1);
        if (process_) { WaitForSingleObject(process_, 5000); CloseHandle(process_); }
        if (job_) CloseHandle(job_);
        process_ = job_ = nullptr;
    }
    HttpResponse call(const wchar_t* method, const std::string& path, const std::string& body, DWORD timeoutMs) {
        if (cfg_.http) return cfg_.http(method, path, body);
        WinHttpTransport::Target t;
        t.host = L"127.0.0.1"; t.port = port_; t.path = std::wstring(path.begin(), path.end());  // 경로는 위에서 퍼센트 인코딩한 ASCII 다
        t.secure = false; t.timeoutMs = timeoutMs; t.maxBody = kokoro::kMaxWavBytes;
        return WinHttpTransport(t).request(method, "Content-Type: application/json", body);
    }

    bool start(std::string& why) {
        kill();
        port_ = freePort();
        if (!port_) { why = "VOICEVOX 가 쓸 포트를 구하지 못했어."; return false; }
        job_ = CreateJobObjectW(nullptr, nullptr);
        JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits{}; limits.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
        if (!job_ || !SetInformationJobObject(job_, JobObjectExtendedLimitInformation, &limits, sizeof limits)) { why = "VOICEVOX 관리를 준비하지 못했어."; return false; }
        std::wstring command = !cfg_.command.empty() ? cfg_.command
            : L"\"" + (cfg_.dir / L"run.exe").wstring() + L"\" --host 127.0.0.1 --port " + std::to_wstring(port_);
        // 필요한 환경 변수만 넘긴다(API 키 없음). 핸들은 물려주지 않는다(서버 소켓이 엔진에 가지 않는다)
        std::wstring env;
        for (const wchar_t* name : {L"SystemRoot", L"SystemDrive", L"windir", L"PATH", L"TEMP", L"TMP", L"USERPROFILE", L"HOMEDRIVE", L"HOMEPATH",
                                    L"APPDATA", L"LOCALAPPDATA", L"NUMBER_OF_PROCESSORS", L"PROCESSOR_ARCHITECTURE"}) {
            const std::wstring v = kokoro::envWide(name);
            if (!v.empty()) { env += name; env += L'='; env += v; env += L'\0'; }
        }
        env += L'\0';
        STARTUPINFOW si{}; si.cb = sizeof si;
        PROCESS_INFORMATION pi{};
        if (!CreateProcessW(nullptr, command.data(), nullptr, nullptr, FALSE, CREATE_UNICODE_ENVIRONMENT | CREATE_NO_WINDOW | CREATE_SUSPENDED, env.data(),
                            cfg_.command.empty() ? cfg_.dir.c_str() : nullptr, &si, &pi)) { why = "VOICEVOX 를 시작하지 못했어."; return false; }
        process_ = pi.hProcess;
        if (!AssignProcessToJobObject(job_, pi.hProcess)) { TerminateProcess(pi.hProcess, 1); CloseHandle(pi.hThread); why = "VOICEVOX 를 관리할 수 없어."; return false; }
        ResumeThread(pi.hThread); CloseHandle(pi.hThread);
        const ULONGLONG deadline = GetTickCount64() + cfg_.startupMs;
        while (!closing_ && running() && GetTickCount64() < deadline) {
            const HttpResponse r = call(L"GET", "/version", "", 2000);
            if (r.err == HttpResponse::Err::None && r.status == 200 && running()) return true;
            Sleep(200);
        }
        why = running() ? "VOICEVOX 가 제때 준비되지 않았어." : "VOICEVOX 가 시작하다 끝났어. 음성을 다시 설치해.";
        return false;
    }

    Config cfg_;
    std::mutex m_;
    HANDLE process_ = nullptr, job_ = nullptr;
    std::atomic<unsigned short> port_{0};
    std::atomic<int> failures_{0};
    std::atomic<bool> disabled_{false}, closing_{false};
};

}  // namespace voicevox
