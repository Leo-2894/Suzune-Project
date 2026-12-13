#pragma once
// 일본어 음성 런타임 설치(Issue #103: Kokoro, Issue #113: VOICEVOX 엔진). 사용자가 확인한 뒤에만 시작한다.
// 순서: 옆의 임시 폴더(<설치 위치>.partial)에 고정 버전을 받아 SHA-256 을 확인하고, 풀고, 짧게 합성해 본 다음에야 <설치 위치>로 이름을 바꾼다.
// 어디서 실패하거나 취소해도 임시 폴더를 지우므로 반쯤 설치된 것은 쓰이지 않는다. 컴파일, 관리자 권한, PC 의 파이썬은 쓰지 않는다.
#include <windows.h>
#include <winhttp.h>
#include <bcrypt.h>
#include <atomic>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <functional>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace voiceinstall {

namespace fs = std::filesystem;

// Python: 앱 전용 파이썬(embeddable zip). Wheel: site-packages 에 푸는 zip. Sdist: tar.gz 에서 member 폴더만 꺼낸다(컴파일 없음). Model: 그대로 models\ 에 둔다. Engine: 설치 폴더에 통째로 푸는 zip(VOICEVOX 의 vvpp).
enum class Kind { Python, Wheel, Sdist, Model, Engine };
struct File { std::string name, url, sha256; uint64_t bytes; Kind kind; std::string member; };

// 받는 파일. 바꾸면 tools/kokoro/requirements.lock, THIRD_PARTY.md, kokoro_worker.py 의 MODEL_SHA 도 맞춘다(시험이 lock 과 대조한다).
inline std::vector<File> files() {
    const std::string pypi = "https://files.pythonhosted.org/packages/";
    const std::string release = "https://github.com/thewh1teagle/kokoro-onnx/releases/download/model-files-v1.0/";
    return {
        {"python-3.14.7-embed-amd64.zip", "https://www.python.org/ftp/python/3.14.7/python-3.14.7-embed-amd64.zip", "d297e5ff019966817ad8502465176139f2d3d840fa4ed84b13bed399a6ab1f15", 12673227, Kind::Python, ""},
        {"numpy-2.5.4-cp314-cp314-win_amd64.whl", pypi + "52/9a/e1e512ebc948d5b9dd33b08736760f0ebbed2848fd4eda1f553088a6dcee/numpy-2.5.4-cp314-cp314-win_amd64.whl", "2ca144f15135b6212a5c47b1e2aeca6e412f102f95a2d5d88d8aec77eb255de3", 12703552, Kind::Wheel, ""},
        {"onnxruntime-1.31.1-cp314-cp314-win_amd64.whl", pypi + "e5/e9/9112e9322aef42bff80e805915b61cdcbb82577589bdd42dedf73a5ff9b6/onnxruntime-1.31.1-cp314-cp314-win_amd64.whl", "0a3998e18cb667ef54287556bd62291a788ed235723dd90c83b2294b24e71d81", 15268752, Kind::Wheel, ""},
        {"misaki-0.9.4-py3-none-any.whl", pypi + "82/ec/0ee4110ddb54278b8f21c40a140370ae8f687036c4edf578316602697c56/misaki-0.9.4-py3-none-any.whl", "90e2eeb169786c014c429e5058d2ea6bcd02d651f2a24450ba6c9ffc0f8da15a", 3617774, Kind::Wheel, ""},
        {"fugashi-1.5.2-cp314-cp314-win_amd64.whl", pypi + "71/0e/a5776ae1e355d2db9a3874cbdbf9c7325cbd11b300f1a25d3e86ecb26420/fugashi-1.5.2-cp314-cp314-win_amd64.whl", "a3c69086650a66bfffb5dd4952d42a9274cea9b110df7b4837c74da1fe4f98f3", 519467, Kind::Wheel, ""},
        {"jaconv-0.5.0-py3-none-any.whl", pypi + "3b/da/9657d637bcacdbaf6a914ce504000da5639f9d945f8d3552a940f021d6c0/jaconv-0.5.0-py3-none-any.whl", "2914114fe761ca49fc7089e25e6ad4a400c26f262ffce84e13b176916b71610a", 16831, Kind::Wheel, ""},
        {"addict-2.4.0-py3-none-any.whl", pypi + "6a/00/b08f23b7d7e1e14ce01419a467b583edbb93c6cdb8654e54a9cc579cd61f/addict-2.4.0-py3-none-any.whl", "249bb56bbfd3cdc2a004ea0ff4c2b6ddc84d53bc2194761636eb314d5cfa5dfc", 3832, Kind::Wheel, ""},
        {"unidic-lite-1.0.8.tar.gz", pypi + "55/2b/8cf7514cb57d028abcef625afa847d60ff1ffbf0049c36b78faa7c35046f/unidic-lite-1.0.8.tar.gz", "db9d4572d9fdd4d00a97949d4b0741ec480ee05a7e7e2e32f547500dae27b245", 47356746, Kind::Sdist, "unidic-lite-1.0.8/unidic_lite"},
        {"kokoro-v1.0.int8.onnx", release + "kokoro-v1.0.int8.onnx", "6e742170d309016e5891a994e1ce1559c702a2ccd0075e67ef7157974f6406cb", 92361271, Kind::Model, ""},
        {"voices-v1.0.bin", release + "voices-v1.0.bin", "bca610b8308e8d99f32e6fe4197e7ec01679264efed0cac9140fe9c29f1fbf7d", 28214398, Kind::Model, ""},
        {"config.json", "https://huggingface.co/hexgrad/Kokoro-82M/resolve/f3ff3571791e39611d31c381e3a41a3af07b4987/config.json", "5abb01e2403b072bf03d04fde160443e209d7a0dad49a423be15196b9b43c17f", 2351, Kind::Model, ""},
    };
}

constexpr uint64_t kInstalledBytes = 510ull * 1000 * 1000;  // 설치 후 크기(실측 508MB 를 올림)
constexpr uint64_t kNeededBytes = 900ull * 1000 * 1000;     // 받은 파일과 푼 파일이 함께 있는 동안의 여유

// VOICEVOX 엔진(CPU 판, Issue #113). 공식 릴리스의 vvpp 는 zip 이라 어느 Windows 의 tar.exe 로도 풀린다(7z 판은 Windows 10 의 tar 로 풀리지 않을 수 있다).
// 설치 파일에는 넣지 않고 사용자 PC 가 받는다. 버전·SHA-256 을 바꾸면 THIRD_PARTY.md 와 docs/operations/voicevox.md 도 맞춘다.
inline std::vector<File> voicevoxFiles() {
    return {{"voicevox_engine-windows-cpu-0.26.2.vvpp", "https://github.com/VOICEVOX/voicevox_engine/releases/download/0.26.2/voicevox_engine-windows-cpu-0.26.2.vvpp",
             "82b65585a733afc8bc8fe48af998f0145af88936835ff6ce73dc7254ca74a5d2", 1986613433, Kind::Engine, ""}};
}
constexpr uint64_t kVoicevoxInstalledBytes = 2300ull * 1000 * 1000;
constexpr uint64_t kVoicevoxNeededBytes = 4600ull * 1000 * 1000;

// 받아쓰기(Issue #126): whisper.cpp 공식 릴리스 실행 파일(zip 은 Release\ 아래로 풀린다)과 Whisper 다국어 모델 하나. 모델은 small(기본) 또는 base(가벼움).
// 바꾸면 THIRD_PARTY.md 와 docs/operations/voice-input.md 도 맞춘다.
inline std::vector<File> whisperFiles(const std::string& model) {
    const std::string hf = "https://huggingface.co/ggerganov/whisper.cpp/resolve/5359861c739e955e79d9a303bcbc70fb988958b1/";
    std::vector<File> v{{"whisper-bin-x64.zip", "https://github.com/ggml-org/whisper.cpp/releases/download/v1.9.2/whisper-bin-x64.zip",
                         "49dcc16de826f20bd53d44f947a1ae49dfa81f86cad67a64d80820cb192d674a", 8194445, Kind::Engine, ""}};
    if (model == "base") v.push_back({"ggml-base.bin", hf + "ggml-base.bin", "60ed5bc3dd14eea856493d334349b405782ddcaf0028d4b5df4088345fba2efe", 147951465, Kind::Model, ""});
    else v.push_back({"ggml-small.bin", hf + "ggml-small.bin", "1be3a9b2063867b937e64e2ec7483364a79917e157fa98c5d94b5c1fffea987b", 487601967, Kind::Model, ""});
    return v;
}
inline uint64_t whisperInstalledBytes(const std::string& model) { return (model == "base" ? 170ull : 510ull) * 1000 * 1000; }  // 풀린 실행 파일 21MB + 모델
inline uint64_t whisperNeededBytes(const std::string& model) { return (model == "base" ? 200ull : 540ull) * 1000 * 1000; }

inline uint64_t downloadBytes(const std::vector<File>& list) { uint64_t n = 0; for (const auto& f : list) n += f.bytes; return n; }

inline std::string sha256File(const fs::path& path) {  // 읽지 못하면 빈 문자열
    std::ifstream in(path, std::ios::binary);
    BCRYPT_ALG_HANDLE alg = nullptr; BCRYPT_HASH_HANDLE hash = nullptr;
    if (!in || !BCRYPT_SUCCESS(BCryptOpenAlgorithmProvider(&alg, BCRYPT_SHA256_ALGORITHM, nullptr, 0))) return {};
    unsigned char digest[32]{};
    bool ok = BCRYPT_SUCCESS(BCryptCreateHash(alg, &hash, nullptr, 0, nullptr, 0, 0));
    std::vector<char> chunk(1 << 20);
    while (ok && in) {
        in.read(chunk.data(), chunk.size());
        if (in.gcount()) ok = BCRYPT_SUCCESS(BCryptHashData(hash, reinterpret_cast<PUCHAR>(chunk.data()), static_cast<ULONG>(in.gcount()), 0));
    }
    ok = ok && in.eof() && BCRYPT_SUCCESS(BCryptFinishHash(hash, digest, 32, 0));
    if (hash) BCryptDestroyHash(hash);
    BCryptCloseAlgorithmProvider(alg, 0);
    if (!ok) return {};
    std::string hex;
    for (unsigned char c : digest) { hex += "0123456789abcdef"[c >> 4]; hex += "0123456789abcdef"[c & 15]; }
    return hex;
}

// 바깥과 닿는 일. 시험은 가짜를 넣는다. 문자열을 돌려주는 것은 실패 이유이고 빈 값이 성공이다.
struct Hooks {
    std::function<std::string()> preflight;  // 받기 전에 확인할 것
    std::function<uint64_t(const fs::path&)> freeBytes;
    std::function<std::string(const File&, const fs::path& to, const std::function<bool(uint64_t)>& got)> fetch;  // got 이 false 면 그만둔다
    std::function<std::string(const File&, const fs::path& staging, const std::function<bool()>& cancelled)> unpack;
    std::function<std::string(const fs::path& runtime)> check;  // 짧은 합성 확인
};

struct Status { std::string state = "idle", step, error; uint64_t done = 0, total = 0; };  // state: idle running done failed

class Installer {
public:
    Installer(fs::path target, std::vector<File> list, Hooks hooks, std::function<void()> installed = {}, uint64_t needed = kNeededBytes, uint64_t installedBytes = kInstalledBytes)
        : target_(std::move(target)), files_(std::move(list)), hooks_(std::move(hooks)), installed_(std::move(installed)), needed_(needed), installedBytes_(installedBytes) {}
    ~Installer() { cancel(); wait(); }
    Installer(const Installer&) = delete; Installer& operator=(const Installer&) = delete;

    const fs::path& target() const { return target_; }
    uint64_t totalBytes() const { return downloadBytes(files_); }
    uint64_t neededBytes() const { return needed_; }
    uint64_t installedBytes() const { return installedBytes_; }
    Status status() const { std::lock_guard<std::mutex> lk(m_); return s_; }
    void cancel() { cancel_ = true; }
    void wait() { std::lock_guard<std::mutex> lk(thread_m_); if (worker_.joinable()) worker_.join(); }

    bool start() {  // 이미 진행 중이면 false
        std::lock_guard<std::mutex> lk(thread_m_);
        { std::lock_guard<std::mutex> s(m_); if (s_.state == "running") return false; s_ = Status{"running", "준비 중", "", 0, totalBytes()}; }
        if (worker_.joinable()) worker_.join();
        cancel_ = false;
        worker_ = std::thread([this] { run(); });
        return true;
    }

private:
    void step(const std::string& text) { std::lock_guard<std::mutex> lk(m_); s_.step = text; }
    void finish(const std::string& error) {
        std::lock_guard<std::mutex> lk(m_);
        s_.state = error.empty() ? "done" : "failed"; s_.error = error; s_.step.clear();
    }

    void run() {
        const fs::path staging = fs::path(target_) += L".partial";
        std::string error;
        HANDLE lock = INVALID_HANDLE_VALUE;
        try {
            std::error_code ec;
            fs::create_directories(target_.parent_path(), ec);
            // 앱이 둘 떠 있을 때 같은 임시 폴더를 함께 쓰지 않는다
            lock = CreateFileW((fs::path(target_) += L".lock").c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_FLAG_DELETE_ON_CLOSE, nullptr);
            if (lock == INVALID_HANDLE_VALUE) error = GetLastError() == ERROR_SHARING_VIOLATION ? "다른 창에서 설치하는 중이야." : "설치 위치에 쓸 수 없어.";
            else {
                error = install(staging);
                std::error_code rm; fs::remove_all(staging, rm);
            }
        } catch (const std::exception&) { error = "설치 폴더를 다루지 못했어. 다시 시도해."; std::error_code rm; fs::remove_all(staging, rm); }
        if (lock != INVALID_HANDLE_VALUE) CloseHandle(lock);
        if (cancel_ && !error.empty()) error = "취소했어.";
        if (error.empty() && installed_) installed_();
        finish(error);
    }

    std::string install(const fs::path& staging) {
        const auto cancelled = [this] { return cancel_.load(); };
        std::error_code ec;
        fs::remove_all(staging, ec);  // 앞선 실행이 남긴 것
        if (hooks_.preflight) { const std::string why = hooks_.preflight(); if (!why.empty()) return why; }
        if (hooks_.freeBytes(target_.parent_path()) < needed_) return "디스크 공간이 부족해. 약 " + std::to_string(needed_ / 1000000) + "MB 가 필요해.";
        const fs::path downloads = staging / L"download", models = staging / L"models", python = staging / L"python";
        bool hasPython = false, hasModel = false;  // Kokoro 설치만 앱 전용 파이썬을, 모델 파일이 있는 설치(Kokoro·받아쓰기)는 models 폴더를 만든다
        for (const File& f : files_) { hasPython = hasPython || f.kind == Kind::Python; hasModel = hasModel || f.kind == Kind::Model; }
        fs::create_directories(downloads);
        if (hasModel) fs::create_directories(models);
        if (hasPython) fs::create_directories(python / L"Lib" / L"site-packages");
        uint64_t before = 0;
        for (const File& f : files_) {
            if (cancelled()) return "취소했어.";
            step("내려받는 중: " + f.name);
            const fs::path to = (f.kind == Kind::Model ? models : downloads) / fs::u8path(f.name);
            uint64_t got = 0;
            const std::string why = hooks_.fetch(f, to, [&](uint64_t n) {
                got += n;
                std::lock_guard<std::mutex> lk(m_); s_.done = before + got;
                return !cancel_.load();
            });
            if (cancelled()) return "취소했어.";
            if (!why.empty()) return why;
            if (sha256File(to) != f.sha256) return "내려받은 파일이 원본과 달라(" + f.name + "). 쓰지 않고 지웠어.";
            before += f.bytes;
            { std::lock_guard<std::mutex> lk(m_); s_.done = before; }
        }
        for (const File& f : files_) {
            if (f.kind == Kind::Model) continue;
            if (cancelled()) return "취소했어.";
            step("설치하는 중: " + f.name);
            const std::string why = hooks_.unpack(f, staging, cancelled);
            if (!why.empty()) return why;
        }
        if (hasPython) {   // 앱 전용 파이썬이 site-packages 를 보게 한다. PC 의 파이썬 설정은 읽지 않는다
            std::ofstream pth(python / L"python314._pth", std::ios::binary | std::ios::trunc);
            pth << "python314.zip\n.\nLib\\site-packages\n";
            pth.close();
            if (!pth) return "설치 파일을 쓰지 못했어.";
        }
        fs::remove_all(downloads, ec);
        if (cancelled()) return "취소했어.";
        step("합성해서 확인하는 중");
        const std::string why = hooks_.check(staging);
        if (cancelled()) return "취소했어.";
        if (!why.empty()) return "합성 확인에 실패했어: " + why;
        fs::remove_all(target_, ec);  // 쓸 수 없어서 다시 설치하는 경우의 옛 폴더
        for (int i = 0;; ++i) {  // 방금 끝난 프로세스나 백신이 파일을 잠깐 잡고 있을 수 있다
            fs::rename(staging, target_, ec);
            if (!ec) return {};
            if (i >= 20) return "설치 폴더를 옮기지 못했어. 다시 시도해.";
            Sleep(500);
        }
    }

    const fs::path target_;
    const std::vector<File> files_;
    const Hooks hooks_;
    const std::function<void()> installed_;
    const uint64_t needed_, installedBytes_;
    mutable std::mutex m_;
    std::mutex thread_m_;
    Status s_;
    std::atomic<bool> cancel_{false};
    std::thread worker_;
};

// ---- 실제 PC 에서 쓰는 것 ----

inline std::string fetchHttps(const File& f, const fs::path& to, const std::function<bool(uint64_t)>& got) {
    const std::wstring url(f.url.begin(), f.url.end());  // 주소는 위 목록의 ASCII 뿐이다
    wchar_t host[256]{}, path[2048]{};
    URL_COMPONENTS u{}; u.dwStructSize = sizeof u;
    u.lpszHostName = host; u.dwHostNameLength = 255; u.lpszUrlPath = path; u.dwUrlPathLength = 2047;
    const std::string failed = "내려받지 못했어(" + f.name + "). 인터넷 연결을 확인하고 다시 시도해.";
    if (!WinHttpCrackUrl(url.c_str(), 0, 0, &u) || u.nScheme != INTERNET_SCHEME_HTTPS) return failed;
    struct Handle { HINTERNET h; ~Handle() { if (h) WinHttpCloseHandle(h); } };
    Handle session{WinHttpOpen(L"Suzune", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0)};
    if (!session.h) return failed;
    WinHttpSetTimeouts(session.h, 20000, 20000, 30000, 30000);
    Handle connect{WinHttpConnect(session.h, host, u.nPort, 0)};
    Handle request{connect.h ? WinHttpOpenRequest(connect.h, L"GET", path, nullptr, WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, WINHTTP_FLAG_SECURE) : nullptr};
    if (!request.h || !WinHttpSendRequest(request.h, WINHTTP_NO_ADDITIONAL_HEADERS, 0, nullptr, 0, 0, 0) || !WinHttpReceiveResponse(request.h, nullptr)) return failed;
    DWORD status = 0, size = sizeof status;
    if (!WinHttpQueryHeaders(request.h, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, nullptr, &status, &size, nullptr) || status != 200) return failed + " (HTTP " + std::to_string(status) + ")";
    std::ofstream out(to, std::ios::binary | std::ios::trunc);
    std::vector<char> chunk(1 << 16);
    uint64_t total = 0;
    for (;;) {
        DWORD n = 0;
        if (!WinHttpReadData(request.h, chunk.data(), static_cast<DWORD>(chunk.size()), &n)) return failed;
        if (!n) break;
        total += n;
        if (total > f.bytes) return failed;  // 정한 크기보다 많이 보내면 받지 않는다
        if (!out.write(chunk.data(), n)) return "파일을 쓰지 못했어. 디스크 공간을 확인해.";
        if (!got(n)) return "취소했어.";
    }
    out.close();
    if (!out) return "파일을 쓰지 못했어. 디스크 공간을 확인해.";
    return total == f.bytes ? std::string() : "연결이 중간에 끊겼어(" + f.name + "). 다시 시도해.";
}

// Windows 에 들어 있는 tar.exe 로 푼다. 작업 폴더를 임시 폴더로 두고 상대 경로만 넘겨서 한글 사용자 이름이 명령 줄에 들어가지 않는다.
inline std::string unpackTar(const File& f, const fs::path& staging, const std::function<bool()>& cancelled) {
    wchar_t system[MAX_PATH]{};
    if (!GetSystemDirectoryW(system, MAX_PATH)) return "tar.exe 를 찾지 못했어.";
    const fs::path tar = fs::path(system) / L"tar.exe";
    const std::wstring name(f.name.begin(), f.name.end()), member(f.member.begin(), f.member.end());
    std::wstring command = L"tar.exe -xf download\\" + name + L" -C " + (f.kind == Kind::Engine ? L"." : f.kind == Kind::Python ? L"python" : L"python\\Lib\\site-packages");
    if (f.kind == Kind::Sdist) command += L" --strip-components=1 " + member;
    STARTUPINFOW si{}; si.cb = sizeof si;
    PROCESS_INFORMATION pi{};
    if (!CreateProcessW(tar.c_str(), command.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, staging.c_str(), &si, &pi)) return "압축 도구(tar.exe)를 실행하지 못했어.";
    CloseHandle(pi.hThread);
    while (WaitForSingleObject(pi.hProcess, 100) == WAIT_TIMEOUT)
        if (cancelled()) { TerminateProcess(pi.hProcess, 1); WaitForSingleObject(pi.hProcess, 5000); break; }
    DWORD code = 1; GetExitCodeProcess(pi.hProcess, &code);
    CloseHandle(pi.hProcess);
    return code == 0 ? std::string() : "압축을 풀지 못했어(" + f.name + "). 디스크 공간을 확인하고 다시 시도해.";
}

// onnxruntime 은 Microsoft Visual C++ 재배포 패키지가 있어야 뜬다. 없으면 200MB 를 받기 전에 알린다.
inline std::string missingSystemLibrary() {
    for (const wchar_t* dll : {L"msvcp140.dll", L"msvcp140_1.dll"}) {
        const HMODULE h = LoadLibraryExW(dll, nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
        if (!h) return "Microsoft Visual C++ 재배포 패키지(x64)가 필요해. https://aka.ms/vs/17/release/vc_redist.x64.exe 를 설치한 뒤 다시 시도해.";
        FreeLibrary(h);
    }
    return {};
}

// 설치본은 Visual C++ 런타임 DLL 을 함께 가지고 있다(<설치 폴더>\vcrt, Issue #105). 앱 전용 파이썬 옆에 복사하면 PC 에 재배포 패키지가 없어도 되고 관리자 권한도 필요 없다.
// vcrt 가 없으면(저장소에서 빌드한 앱) 받은 hooks 를 그대로 돌려준다.
inline Hooks withBundledRuntime(Hooks h, const fs::path& vcrt) {
    std::error_code ec;
    if (!fs::is_regular_file(vcrt / L"msvcp140.dll", ec) || !fs::is_regular_file(vcrt / L"msvcp140_1.dll", ec)) return h;
    h.preflight = {};
    h.unpack = [inner = h.unpack, vcrt](const File& f, const fs::path& staging, const std::function<bool()>& cancelled) -> std::string {
        const std::string why = inner(f, staging, cancelled);
        if (!why.empty() || f.kind != Kind::Python) return why;
        std::error_code copy;
        for (fs::directory_iterator it(vcrt, copy), end; !copy && it != end; it.increment(copy))
            fs::copy_file(it->path(), staging / L"python" / it->path().filename(), fs::copy_options::skip_existing, copy);  // 파이썬이 가진 것은 그대로 둔다
        return copy ? std::string("Visual C++ 런타임 파일을 복사하지 못했어. 앱을 다시 설치해.") : std::string();
    };
    return h;
}

inline uint64_t freeBytesAt(const fs::path& dir) {
    ULARGE_INTEGER free{};
    return GetDiskFreeSpaceExW(dir.c_str(), &free, nullptr, nullptr) ? free.QuadPart : 0;
}

}  // namespace voiceinstall
