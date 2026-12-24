#pragma once
// 로컬 Kokoro 합성기. tools/kokoro/kokoro_worker.py 를 자식 프로세스로 띄워 표준 입출력 JSON 줄로만 주고받는다(네트워크 포트 없음).
// 출처: CPP_A kokoro.hpp(작업자 시작·응답 대기·시간 제한·연속 실패 시 끄기)를 가져와 이 앱에 맞게 고쳤다. Windows 음성 대체는 가져오지 않았다.
// 작업자에게는 필요한 환경 변수만 넘기고(API 키 없음), 파이프 핸들만 물려주며(서버 소켓 없음), Job 객체로 앱과 함께 끝낸다.
#include <windows.h>
#include <atomic>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <mutex>
#include <string>
#include "dub.hpp"

namespace kokoro {

namespace fs = std::filesystem;

constexpr size_t kMaxWavBytes = 8 * 1024 * 1024;
constexpr int kMaxFailures = 3;

inline std::wstring envWide(const wchar_t* name) {  // 없으면 빈 문자열
    const DWORD need = GetEnvironmentVariableW(name, nullptr, 0);
    if (!need) return {};
    std::wstring v(need, L'\0');
    const DWORD n = GetEnvironmentVariableW(name, v.data(), need);
    if (!n || n >= need) return {};
    v.resize(n); return v;
}

// 작업자 응답 한 줄(JSON 객체)의 최상위 key 값. 문자열이면 따옴표 없이, 없으면 빈 문자열.
inline std::string topValue(const std::string& j, const std::string& key) {
    int depth = 0;
    for (size_t i = 0; i < j.size();) {
        const char c = j[i];
        if (c != '"') { if (c == '{' || c == '[') ++depth; else if (c == '}' || c == ']') --depth; ++i; continue; }
        std::string s; ++i;
        while (i < j.size() && j[i] != '"') { if (j[i] == '\\' && i + 1 < j.size()) ++i; s += j[i++]; }
        ++i;
        size_t k = j.find_first_not_of(" \t", i);
        if (depth != 1 || s != key || k == std::string::npos || j[k] != ':') continue;
        k = j.find_first_not_of(" \t", k + 1);
        if (k == std::string::npos) return {};
        if (j[k] == '"') ++k;
        return j.substr(k, j.find_first_of("\",}", k) - k);
    }
    return {};
}

// 작업자 환경: 파이썬과 onnxruntime 이 쓰는 값만 넘긴다. 나머지(API 키 포함)는 넘기지 않는다.
inline std::wstring childEnvironment(const fs::path& runtime, const fs::path& outDir) {
    std::wstring block;
    for (const wchar_t* name : {L"SystemRoot", L"SystemDrive", L"windir", L"PATH", L"TEMP", L"TMP", L"USERPROFILE", L"HOMEDRIVE", L"HOMEPATH",
                                L"APPDATA", L"LOCALAPPDATA", L"NUMBER_OF_PROCESSORS", L"PROCESSOR_ARCHITECTURE"}) {
        const std::wstring v = envWide(name);
        if (!v.empty()) { block += name; block += L'='; block += v; block += L'\0'; }
    }
    block += L"SUZUNE_KOKORO_RUNTIME=" + runtime.wstring(); block += L'\0';
    block += L"SUZUNE_KOKORO_OUT=" + outDir.wstring(); block += L'\0';
    block += L'\0';
    return block;
}

// 음성 파일 폴더: <base>\<프로세스 번호>. 실행 중인 앱은 lock 파일을 지울 수 없게 열어 둔다. 앞선 실행이 남긴 폴더는 시작할 때 지운다.
class OutDir {
public:
    explicit OutDir(const fs::path& base) : path_(base / std::to_wstring(GetCurrentProcessId())) {
        std::error_code ec;
        for (fs::directory_iterator it(base, ec), end; !ec && it != end; it.increment(ec)) {
            const fs::path lock = it->path() / L"lock";
            if (!DeleteFileW(lock.c_str()) && GetLastError() != ERROR_FILE_NOT_FOUND) continue;  // 다른 실행이 쓰는 중
            std::error_code rm; fs::remove_all(it->path(), rm);
        }
        fs::create_directories(path_, ec);
        lock_ = CreateFileW((path_ / L"lock").c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_FLAG_DELETE_ON_CLOSE, nullptr);
    }
    ~OutDir() { remove(); }
    OutDir(const OutDir&) = delete; OutDir& operator=(const OutDir&) = delete;
    void remove() {
        if (lock_ != INVALID_HANDLE_VALUE) { CloseHandle(lock_); lock_ = INVALID_HANDLE_VALUE; }
        std::error_code ec; fs::remove_all(path_, ec);
    }
    const fs::path& path() const { return path_; }
private:
    fs::path path_; HANDLE lock_ = INVALID_HANDLE_VALUE;
};

// 런타임의 파이썬: 앱이 설치한 것(python, Issue #103)이거나 전부터 쓰던 가상 환경(venv)이다.
inline fs::path runtimePython(const fs::path& runtime) {
    std::error_code ec;
    const fs::path venv = runtime / L"venv" / L"Scripts" / L"python.exe";
    return fs::is_regular_file(venv, ec) ? venv : runtime / L"python" / L"python.exe";
}
inline bool runtimePresent(const fs::path& runtime) {
    const fs::path models = runtime / L"models";
    std::error_code ec;
    for (const auto& f : {runtimePython(runtime), models / L"kokoro-v1.0.int8.onnx", models / L"voices-v1.0.bin", models / L"config.json"})
        if (!fs::is_regular_file(f, ec)) return false;
    return true;
}

// 런타임 위치: 환경 변수 > 저장소의 runtimekokoro > %LOCALAPPDATA%Suzunekokoro. 앞의 둘이 없을 때만 앱이 마지막 위치에 설치한다.
struct Location { fs::path runtime; bool installable; };
inline Location locateRuntime(const std::wstring& env, const fs::path& repo, const std::wstring& localAppData) {
    if (!env.empty()) return {env, false};
    if ((!repo.empty() && runtimePresent(repo)) || localAppData.empty()) return {repo, false};  // 설치본은 repo 가 비어 있다
    const fs::path local = fs::path(localAppData) / L"Suzune" / L"kokoro";
    return {local, !runtimePresent(local)};
}

class Kokoro : public Synth {
public:
    struct Config {
        fs::path runtime, worker, outBase;
        std::wstring command;  // 검사용: 비어 있지 않으면 파이썬 대신 이 명령 줄을 작업자로 띄운다
        DWORD startupMs = 20000, synthMs = 20000;
    };
    explicit Kokoro(Config c) : cfg_(std::move(c)), out_(cfg_.outBase) {}
    // 대화 더빙에 쓸 목소리(Issue #101). 요청마다 실어 보내므로 작업자를 다시 켜지 않는다. 빈 값은 voice.json 의 기본이다.
    void setVoice(const std::string& voice, const std::string& tempo) { std::lock_guard<std::mutex> lk(voiceMutex_); voice_ = voice; tempo_ = tempo; }
    ~Kokoro() override { shutdown(); }

    std::string unavailable() override {
        if (closing_) return "앱을 끝내는 중이야.";
        if (disabled_) return "합성이 연속으로 실패해서 껐어. /dubOn 으로 다시 시도해.";
        if (!installed()) return "런타임 없음. 캐릭터 화면의 '음성 설치'를 누르거나, 환경 변수 SUZUNE_KOKORO_RUNTIME 을 확인해.";
        return {};
    }
    void retry() override { disabled_ = false; failures_ = 0; retried_ = true; }  // 잠그지 않는다: 진행 중인 합성을 /dubOn 이 기다리지 않게
    // 첫 합성 전에 작업자를 켠다. 실패는 보관했다가 첫 합성이 자기 시작 실패처럼 알린다(표시와 끄는 규칙이 같고, 멈춘 시작을 두 번 기다리지 않는다). 그 사이 /dubOn 이 오면 버리고 새로 켠다.
    void warm() override {
        std::lock_guard<std::mutex> lk(m_);
        if (closing_ || running() || !unavailable().empty()) return;
        retried_ = false;
        try { start(); }
        catch (const Failure& f) { kill(); warmFailure_ = f; }
        catch (const std::exception&) { kill(); }  // 뒤 스레드에서 새면 앱이 끝난다. 첫 합성이 다시 시작한다
    }
    bool warmed() { warm(); std::lock_guard<std::mutex> lk(m_); return running() && unavailable().empty(); }  // 켜고, 켜졌는지 돌려준다
    unsigned starts() const { return starts_; }

    SynthResult synthesize(const std::string& japanese, const std::function<bool()>& stale) override {
        std::string voice, tempo;
        { std::lock_guard<std::mutex> lk(voiceMutex_); voice = voice_; tempo = tempo_; }
        return speak(japanese, voice, tempo, stale);
    }
    SynthResult speak(const std::string& japanese, const std::string& voice, const std::string& tempo, const std::function<bool()>& stale) {
        std::lock_guard<std::mutex> lk(m_);
        SynthResult r;
        using E = SynthResult::Err;
        if (closing_ || (stale && stale())) { r.err = E::Cancelled; return r; }  // 차례를 기다리는 동안 취소됐다
        r.detail = unavailable();
        if (!r.detail.empty()) { r.err = E::Missing; return r; }
        const unsigned id = ++nextId_;
        const fs::path out = out_.path() / (L"dub-" + std::to_wstring(id) + L".wav");
        bool starting = false;
        try {
            if (!running()) {
                starting = true;
                if (warmFailure_.why) { const Failure f = warmFailure_; warmFailure_ = {}; if (!retried_) throw f; }  // 미리 켜다 난 실패
                start(); starting = false;
            }
            const std::string line = "{\"id\":" + std::to_string(id) + ",\"text\":\"" + jsonEscape(japanese) + "\",\"out\":\"" + jsonEscape(out.u8string()) + "\"" + (voice.empty() ? std::string() : ",\"voice\":\"" + jsonEscape(voice) + "\"") + (tempo.empty() ? std::string() : ",\"tempo\":\"" + jsonEscape(tempo) + "\"") + "}\n";
            DWORD sent = 0;
            if (!WriteFile(in_, line.data(), static_cast<DWORD>(line.size()), &sent, nullptr) || sent != line.size()) throw Failure{E::Failed, "작업자가 끝났어."};
            const std::string reply = readLine(cfg_.synthMs);
            if (topValue(reply, "id") != std::to_string(id)) throw Failure{E::Failed, "작업자 응답이 맞지 않아."};
            if (topValue(reply, "ok") != "true") { r.err = E::Failed; r.detail = "이 문장을 읽지 못했어."; }  // 작업자는 멀쩡하니 연속 실패로 세지 않는다
            else {
                std::ifstream f(out, std::ios::binary);
                r.wav.assign(std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>());
                if (r.wav.empty() || r.wav.size() > kMaxWavBytes) throw Failure{E::Failed, "작업자가 음성을 만들지 않았어."};
                failures_ = 0;
            }
        } catch (const Failure& f) {
            r.wav.clear(); kill();
            r.err = closing_ ? E::Cancelled : f.err; r.detail = f.why;
            // 시작이 멈춘 것은 일시적이지 않아 바로 끈다(답변마다 다시 기다리지 않게).
            if (!closing_ && (++failures_ >= kMaxFailures || (starting && f.err == E::Timeout))) disabled_ = true;
        }
        std::error_code ec; fs::remove(out, ec); fs::remove(fs::path(out) += L".tmp", ec);  // 음성 파일은 읽는 즉시 지운다
        return r;
    }

    // 앱 종료: 기다리던 합성을 그만두고 작업자를 끝낸 뒤 음성 폴더를 지운다.
    void shutdown() {
        closing_ = true;
        std::lock_guard<std::mutex> lk(m_);
        kill(); out_.remove();
    }

private:
    struct Failure { SynthResult::Err err; const char* why; };

    fs::path python() const { return runtimePython(cfg_.runtime); }
    bool installed() const {
        if (!cfg_.command.empty()) return true;
        std::error_code ec;
        return fs::is_regular_file(cfg_.worker, ec) && runtimePresent(cfg_.runtime);
    }
    bool running() const { return process_ && WaitForSingleObject(process_, 0) == WAIT_TIMEOUT; }
    static void close(HANDLE& h) { if (h) CloseHandle(h); h = nullptr; }
    void kill() {
        if (job_) TerminateJobObject(job_, 1);
        if (process_) WaitForSingleObject(process_, 2000);
        close(in_); close(read_); close(process_); close(job_); buffer_.clear();
    }

    void start() {
        using E = SynthResult::Err;
        kill(); ++starts_;
        SECURITY_ATTRIBUTES sa{sizeof sa, nullptr, TRUE};
        struct Child { HANDLE in = nullptr, out = nullptr, nul = nullptr; ~Child() { close(in); close(out); close(nul); } } child;
        if (!CreatePipe(&read_, &child.out, &sa, 0) || !CreatePipe(&child.in, &in_, &sa, 0)) throw Failure{E::Failed, "작업자 파이프를 만들지 못했어."};
        SetHandleInformation(read_, HANDLE_FLAG_INHERIT, 0); SetHandleInformation(in_, HANDLE_FLAG_INHERIT, 0);
        child.nul = CreateFileW(L"NUL", GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, &sa, OPEN_EXISTING, 0, nullptr);  // 경고 출력이 응답에 섞이지 않게
        if (child.nul == INVALID_HANDLE_VALUE) { child.nul = nullptr; throw Failure{E::Failed, "작업자 출력을 준비하지 못했어."}; }
        job_ = CreateJobObjectW(nullptr, nullptr);
        JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits{}; limits.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;  // 앱이 죽어도 남지 않게
        if (!job_ || !SetInformationJobObject(job_, JobObjectExtendedLimitInformation, &limits, sizeof limits)) throw Failure{E::Failed, "작업자 관리를 준비하지 못했어."};
        // 물려주는 핸들을 이 셋으로 제한한다. 서버 소켓이 작업자에게 가지 않는다.
        HANDLE inherit[3] = {child.in, child.out, child.nul};
        SIZE_T size = 0; InitializeProcThreadAttributeList(nullptr, 1, 0, &size);
        std::string attrs(size, '\0');
        STARTUPINFOEXW si{}; si.StartupInfo.cb = sizeof si;
        si.StartupInfo.dwFlags = STARTF_USESTDHANDLES; si.StartupInfo.hStdInput = child.in; si.StartupInfo.hStdOutput = child.out; si.StartupInfo.hStdError = child.nul;
        si.lpAttributeList = reinterpret_cast<LPPROC_THREAD_ATTRIBUTE_LIST>(attrs.data());
        if (!InitializeProcThreadAttributeList(si.lpAttributeList, 1, 0, &size)) throw Failure{E::Failed, "작업자를 준비하지 못했어."};
        struct Attrs { LPPROC_THREAD_ATTRIBUTE_LIST list; ~Attrs() { DeleteProcThreadAttributeList(list); } } guard{si.lpAttributeList};
        if (!UpdateProcThreadAttribute(si.lpAttributeList, 0, PROC_THREAD_ATTRIBUTE_HANDLE_LIST, inherit, sizeof inherit, nullptr, nullptr)) throw Failure{E::Failed, "작업자를 준비하지 못했어."};
        // -I: 사용자 파이썬 설정을 읽지 않는다. -B: 런타임 폴더에 .pyc 를 쓰지 않는다(다른 프로젝트의 런타임을 읽기만 한다).
        std::wstring command = !cfg_.command.empty() ? cfg_.command : L"\"" + python().wstring() + L"\" -I -B \"" + cfg_.worker.wstring() + L"\"";
        std::wstring env = childEnvironment(cfg_.runtime, out_.path());
        PROCESS_INFORMATION pi{};
        if (!CreateProcessW(cfg_.command.empty() ? python().c_str() : nullptr, command.data(), nullptr, nullptr, TRUE,
                            CREATE_UNICODE_ENVIRONMENT | CREATE_NO_WINDOW | CREATE_SUSPENDED | EXTENDED_STARTUPINFO_PRESENT, env.data(), nullptr, &si.StartupInfo, &pi))
            throw Failure{E::Failed, "작업자를 시작하지 못했어."};
        process_ = pi.hProcess;
        if (!AssignProcessToJobObject(job_, pi.hProcess)) { TerminateProcess(pi.hProcess, 1); CloseHandle(pi.hThread); throw Failure{E::Failed, "작업자를 관리할 수 없어."}; }
        ResumeThread(pi.hThread); CloseHandle(pi.hThread);
        close(child.in); close(child.out); close(child.nul);
        if (topValue(readLine(cfg_.startupMs), "ready") != "true") throw Failure{E::Failed, "작업자가 준비되지 못했어. 런타임을 확인해."};
    }

    std::string readLine(DWORD timeoutMs) {  // 한 줄을 기다린다. 작업자가 죽거나 시간이 지나면 예외
        using E = SynthResult::Err;
        const ULONGLONG deadline = GetTickCount64() + timeoutMs;
        for (;;) {
            const size_t end = buffer_.find('\n');
            if (end != std::string::npos) {
                std::string line = buffer_.substr(0, end); buffer_.erase(0, end + 1);
                if (!line.empty() && line.back() == '\r') line.pop_back();
                if (line.empty()) continue;
                return line;
            }
            if (closing_) throw Failure{E::Cancelled, ""};
            DWORD avail = 0;
            if (!PeekNamedPipe(read_, nullptr, 0, nullptr, &avail, nullptr)) throw Failure{E::Failed, "작업자가 끝났어."};
            if (avail) {
                char chunk[4096]; DWORD n = 0;
                if (!ReadFile(read_, chunk, avail < sizeof chunk ? avail : static_cast<DWORD>(sizeof chunk), &n, nullptr)) throw Failure{E::Failed, "작업자가 끝났어."};
                buffer_.append(chunk, n);
                if (buffer_.size() > 65536) throw Failure{E::Failed, "작업자 응답이 너무 길어."};
                continue;
            }
            if (GetTickCount64() >= deadline) throw Failure{E::Timeout, "작업자가 제때 응답하지 않아."};
            Sleep(10);
        }
    }

    Config cfg_;
    OutDir out_;
    std::mutex m_;  // 작업자는 한 번에 한 요청만 받는다
    std::mutex voiceMutex_;  // m_ 과 따로 둔다: 목소리를 바꿀 때 진행 중인 합성을 기다리지 않게
    std::string voice_, tempo_;
    HANDLE process_ = nullptr, job_ = nullptr, in_ = nullptr, read_ = nullptr;
    std::string buffer_;
    Failure warmFailure_{};
    unsigned nextId_ = 0;
    std::atomic<int> failures_{0};
    std::atomic<unsigned> starts_{0};
    std::atomic<bool> disabled_{false}, closing_{false}, retried_{false};
};

}  // namespace kokoro
