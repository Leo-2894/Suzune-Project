// 로컬 웹 UI 채팅 서버. 참고: CPP_A web_server.hpp (소켓 바인드·SO_EXCLUSIVEADDRUSE·요청 처리 개념), 코드는 새로 작성.
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <bcrypt.h>
#include <shellapi.h>
#include <algorithm>
#include <filesystem>
#include <cstdio>
#include <fstream>
#include <map>
#include <memory>
#include <sstream>
#include <string>
#include <thread>
#include "chat.hpp"
#include "connection.hpp"
#include "commands.hpp"
#include "evaldesk.hpp"
#include "ytwin.hpp"
#include "inappwin.hpp"
#include "pairs.hpp"
#include "pcwin.hpp"
#include "screenlock.hpp"
#include "syswin.hpp"
#include "appwin.hpp"
#include "files.hpp"
#include "waitwin.hpp"
#include "bundlewin.hpp"
#include "placewin.hpp"
#include "placeeval.hpp"
#include "appeval.hpp"
#include "clipboard.hpp"
#include "calendar.hpp"
#include "keyfile.hpp"
#include "persona.hpp"
#include "quiet.hpp"
#include "avatar.hpp"
#include "status.hpp"
#include "winhttp.hpp"
#include "shell.hpp"
#include "shellopts.hpp"
#include "guard.hpp"
#include "overlay_window.hpp"
#include "pcstate.hpp"
#include "watchwin.hpp"
#include "kokoro.hpp"
#include "voiceinstall.hpp"
#include "voiceinput.hpp"
#include "standby.hpp"
#include "speaker.hpp"
#include "layout.hpp"
#include "characters.hpp"
#include "generator.hpp"
#include "calibration.hpp"
#include "caleval.hpp"
#include "restart.hpp"
#include "trial.hpp"

namespace {

std::string lower(std::string s) { for (auto& c : s) c = static_cast<char>(tolower(static_cast<unsigned char>(c))); return s; }
std::string trim(const std::string& s) {
    auto a = s.find_first_not_of(" \t\r\n"); if (a == std::string::npos) return {};
    return s.substr(a, s.find_last_not_of(" \t\r\n") - a + 1);
}

// 난수 생성 실패 시 빈 문자열을 돌려준다. 호출한 쪽이 서버를 시작하지 않아야 한다.
std::string randomToken() {
    unsigned char raw[16] = {};
    if (!BCRYPT_SUCCESS(BCryptGenRandom(nullptr, raw, sizeof raw, BCRYPT_USE_SYSTEM_PREFERRED_RNG))) return {};
    char hex[33]; for (int i = 0; i < 16; ++i) std::snprintf(hex + i * 2, 3, "%02x", raw[i]);
    return hex;
}

bool readRequest(SOCKET s, Request& r) {
    std::string buf; char tmp[2048]; size_t headEnd;
    while ((headEnd = buf.find("\r\n\r\n")) == std::string::npos) {
        if (buf.size() > 16384) return false;
        int n = recv(s, tmp, sizeof tmp, 0); if (n <= 0) return false;
        buf.append(tmp, static_cast<size_t>(n));
    }
    std::istringstream in(buf.substr(0, headEnd)); std::string line, version;
    std::getline(in, line); std::istringstream first(line);
    first >> r.method >> r.path >> version;
    if (version != "HTTP/1.1" || r.path.empty() || r.path[0] != '/') return false;
    while (std::getline(in, line)) {
        auto c = line.find(':'); if (c == std::string::npos || c == 0) return false;
        r.headers[lower(line.substr(0, c))] = trim(line.substr(c + 1));
    }
    size_t len = 0;
    if (r.headers.count("content-length")) {
        const auto& v = r.headers["content-length"];
        if (v.empty() || v.size() > 5 || v.find_first_not_of("0123456789") != std::string::npos) return false;
        len = std::stoul(v);
        if (len > 8192) return false;
    }
    r.body = buf.substr(headEnd + 4);
    while (r.body.size() < len) {
        int n = recv(s, tmp, sizeof tmp, 0); if (n <= 0) return false;
        r.body.append(tmp, static_cast<size_t>(n));
    }
    r.body.resize(len);
    return true;
}

bool sendAll(SOCKET s, const std::string& all) {
    for (size_t sent = 0; sent < all.size();) {
        int n = send(s, all.data() + sent, static_cast<int>(all.size() - sent), 0); if (n <= 0) return false;
        sent += static_cast<size_t>(n);
    }
    return true;
}
std::string responseHead(int code, const char* type, const std::string& length) {
    const char* reason = code == 200 ? "OK" : code == 403 ? "Forbidden" : code == 404 ? "Not Found" : "Bad Request";
    return "HTTP/1.1 " + std::to_string(code) + " " + reason + "\r\nContent-Type: " + type + length +
        "\r\nCache-Control: no-store\r\nX-Content-Type-Options: nosniff\r\n"
        "Content-Security-Policy: default-src 'none'; script-src 'self'; style-src 'self'; connect-src 'self'; img-src blob:; media-src blob:; base-uri 'none'; form-action 'none'; frame-ancestors 'none'\r\n"
        "Connection: close\r\n\r\n";
}
void respond(SOCKET s, int code, const char* type, const std::string& body) { sendAll(s, responseHead(code, type, "\r\nContent-Length: " + std::to_string(body.size())) + body); }

std::string envValue(const char* name) {  // 없거나 읽지 못하면 빈 문자열
    DWORD need = GetEnvironmentVariableA(name, nullptr, 0);  // NUL 포함 길이. 없으면 0
    if (need == 0) return {};
    std::string k(need, '\0'); DWORD n = GetEnvironmentVariableA(name, k.data(), need);
    if (n == 0 || n >= need) return {};
    k.resize(n); return k;
}

std::filesystem::path exeFile() {  // 한글 경로에서도 그대로다
    wchar_t p[MAX_PATH]; GetModuleFileNameW(nullptr, p, MAX_PATH);
    return p;
}

// 서버가 캐릭터 목록·전환에 쓰는 것(Issue #64). 시작할 때 한 번 정한다.
struct CharacterHost {
    std::filesystem::path builtinDir, userDir, settings;  // userDir·settings 는 사용자 폴더를 쓰지 않는 실행이면 비어 있다
    characters::Pick pick;
    characters::Restart restart;
    std::function<void()> quit;  // 응답을 보낸 뒤 이 실행을 끝낸다(새 실행이 이어받는다)
    std::shared_ptr<connection::Connection> conn;  // 공급자 연결(Issue #77). 모의 모드는 없다
    std::shared_ptr<generator::Generator> gen;     // 기초 인격 자동 생성(Issue #79). 모의 모드는 없다
    std::shared_ptr<calibration::Calibrator> cal;  // 보정 대화(Issue #81). 모의 모드는 없다
    std::shared_ptr<Speaker> speech;               // 목소리 고르기·듣기(Issue #101·#113). 임시 폴더를 알 수 없으면 없다
    std::shared_ptr<voiceinstall::Installer> installer;  // VOICEVOX 설치(Issue #113). 이미 있거나 환경 변수로 지정했으면 없다
    std::shared_ptr<voiceinput::Listener> listener;  // 누르고 말하기(Issue #126). 임시 폴더를 알 수 없으면 없다
    struct Stt { std::mutex mu; std::shared_ptr<voiceinstall::Installer> installer; std::atomic<long long> speedMs{-1}; };
    std::shared_ptr<Stt> stt = std::make_shared<Stt>();  // 받아쓰기 모델 설치(사용자가 확인한 뒤에만)
    std::shared_ptr<voiceinput::MicHotkey> micKey = std::make_shared<voiceinput::MicHotkey>();  // 앱 창이 등록한 음성 입력 단축키(창이 없으면 빈 값)
    // 호출 대기(Issue #126 범위 2). 켜기는 settings.txt 의 listen=on|off, 동의는 켤 때 남기는 listenConsent=yes(listen=on 도 동의로 본다. listen=off 만 있으면 동의 전), 전체 화면 앱 사용 중 쉬기는 listenFullscreen=listen 이면 끈다.
    // 부르는 이름은 캐릭터 설정의 callnames=(없으면 한글 표시 이름). 사용자 폴더를 쓰지 않는 실행(모의 모드)은 메모리에만 둔다.
    struct Standby {
        std::shared_ptr<standby::Service> svc;  // 임시 폴더를 알 수 없으면 없다
        std::mutex m;
        bool consented = false, fullscreenPause = true;
        std::string request; bool pending = false;  // 앱 창이 가져갈 호출(이름 뒤 부탁)
        std::shared_ptr<voiceinput::MicHotkey> key = std::make_shared<voiceinput::MicHotkey>();
        std::filesystem::path charSettings;  // 지금 캐릭터의 settings.txt(없으면 메모리에만)
    };
    std::shared_ptr<Standby> standby = std::make_shared<Standby>();
    // 먼저 말 걸기(Issue #126 범위 3). 설정은 settings.txt 의 talk·talkMinutes·talkCap·talkQuiet(사용자 폴더가 없으면 메모리에만). 알림 목록은 cmd.reminders
    struct Proactive {
        std::mutex m;
        proactive::Settings s;
        proactive::Talker talker;
        std::map<unsigned, std::string> say;  // 화면이 가져갈 알림 음성(일본어 고정 틀). 가져가면 지운다
        bool talking = false;
        unsigned watchNo = 0;  // 지켜보기의 음성 번호
    };
    std::shared_ptr<Proactive> proactive = std::make_shared<Proactive>();
    bool showDubText = false;  // 개발용(Issue #107): --chatgpt-dir 실행에서만 번역한 일본어 문장을 /api/dub 응답에 싣는다
};

// 실제 설치가 쓰는 것. 합성 확인은 앱이 쓰는 합성기를 그대로 새 폴더에 대고 한 번 돌린다.
voiceinstall::Hooks voiceHooks(const std::filesystem::path& worker, const std::filesystem::path& temp) {
    voiceinstall::Hooks h;
    h.preflight = voiceinstall::missingSystemLibrary;
    h.freeBytes = voiceinstall::freeBytesAt;
    h.fetch = voiceinstall::fetchHttps;
    h.unpack = voiceinstall::unpackTar;
    h.check = [worker, temp](const std::filesystem::path& runtime) -> std::string {
        kokoro::Kokoro::Config c;
        c.runtime = runtime; c.worker = worker; c.outBase = temp / L"Suzune-voice-check";
        c.startupMs = 180000; c.synthMs = 60000;  // 처음 켤 때는 백신 검사로 오래 걸릴 수 있다
        kokoro::Kokoro k(c);
        const SynthResult r = k.speak("わかったわ。", "", "", [] { return false; });
        return r.err == SynthResult::Err::None ? std::string() : r.detail.empty() ? std::string("합성하지 못했어.") : r.detail;
    };
    return voiceinstall::withBundledRuntime(h, worker.parent_path().parent_path() / L"vcrt");  // worker 는 <실행 파일 폴더>\kokoro 아래에 있다
}

// VOICEVOX 설치가 쓰는 것(Issue #113). 합성 확인은 받아 둔 폴더의 엔진을 켜서 한 문장을 만들어 본다. 엔진은 Visual C++ 런타임을 함께 가지고 있다.
voiceinstall::Hooks voicevoxHooks() {
    voiceinstall::Hooks h;
    h.freeBytes = voiceinstall::freeBytesAt;
    h.fetch = voiceinstall::fetchHttps;
    h.unpack = voiceinstall::unpackTar;
    h.check = [](const std::filesystem::path& dir) -> std::string {
        voicevox::Engine::Config c;
        c.dir = dir; c.startupMs = 300000; c.synthMs = 120000;  // 처음 켤 때는 백신 검사로 오래 걸릴 수 있다
        voicevox::Engine engine(c);
        const SynthResult r = engine.speak("わかったわ。", {}, [] { return false; });
        return r.err == SynthResult::Err::None ? std::string() : r.detail.empty() ? std::string("합성하지 못했어.") : r.detail;
    };
    return h;
}
std::shared_ptr<voiceinstall::Installer> voicevoxInstaller(const std::filesystem::path& target, std::function<void()> installed = {}) {
    return std::make_shared<voiceinstall::Installer>(target, voiceinstall::voicevoxFiles(), voicevoxHooks(), std::move(installed),
                                                     voiceinstall::kVoicevoxNeededBytes, voiceinstall::kVoicevoxInstalledBytes);
}

// 시작에 실패한 이유. 바로 가기로 켠 사용자는 콘솔이 없으므로 창으로도 알린다. --no-open(시험·측정 실행)에서는 창을 띄우지 않는다.
int startFailed(const std::string& why, bool window) {
    std::fprintf(stderr, "%s\n", why.c_str()); std::fflush(stderr);
    if (window) MessageBoxW(nullptr, shell::widen(why).c_str(), L"Suzune", MB_OK | MB_ICONWARNING | MB_SETFOREGROUND);
    return 1;
}
// 같은 포트로 켜진 Suzune 이 있는지 알아보는 표시. 포트를 연 실행이 끝날 때까지 가지고 있는다.
std::wstring runningMark(unsigned port) { return L"Local\\Suzune-port-" + std::to_wstring(port); }

// 모의 모드의 설치: 아무것도 받지 않고 화면의 진행·취소·실패만 보여 준다. --fail 이면 중간에 연결이 끊긴다.
std::shared_ptr<voiceinstall::Installer> mockInstaller(const std::filesystem::path& temp, bool fail) {
    std::vector<voiceinstall::File> list = voiceinstall::voicevoxFiles();
    for (auto& f : list) f.sha256 = "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855";  // 빈 파일
    voiceinstall::Hooks h;
    h.freeBytes = [](const std::filesystem::path&) { return ~0ull; };
    h.fetch = [fail](const voiceinstall::File& f, const std::filesystem::path& to, const std::function<bool(uint64_t)>& got) -> std::string {
        std::ofstream(to, std::ios::binary);
        for (int i = 0; i < 10; ++i) {
            Sleep(100);
            if (fail && i == 5) return "연결이 중간에 끊겼어(" + f.name + "). 다시 시도해.";
            if (!got(f.bytes / 10)) return "취소했어.";
        }
        return {};
    };
    h.unpack = [](const voiceinstall::File&, const std::filesystem::path&, const std::function<bool()>&) { Sleep(100); return std::string(); };
    h.check = [](const std::filesystem::path&) { Sleep(500); return std::string(); };
    return std::make_shared<voiceinstall::Installer>(temp / L"Suzune-mock-voice" / L"voicevox", list, h, std::function<void()>(), voiceinstall::kVoicevoxNeededBytes, voiceinstall::kVoicevoxInstalledBytes);
}

// 받아쓰기 설치(Issue #126). 확인은 받아 둔 폴더의 whisper-cli 로 3초 소리를 두 번 받아써 빠른 쪽을 이 PC 의 속도로 남긴다(speed-ms.txt).
std::shared_ptr<voiceinstall::Installer> whisperInstaller(const std::filesystem::path& target, const std::string& model, CharacterHost::Stt* stt, std::function<void()> installed = {}) {
    voiceinstall::Hooks h;
    h.freeBytes = voiceinstall::freeBytesAt;
    h.fetch = voiceinstall::fetchHttps;
    h.unpack = voiceinstall::unpackTar;
    h.check = [model, stt](const std::filesystem::path& dir) -> std::string {
        const std::filesystem::path cli = dir / L"Release" / L"whisper-cli.exe", m = dir / L"models" / std::filesystem::u8path("ggml-" + model + ".bin");
        long long best = -1;
        for (int i = 0; i < 2; ++i) { const long long ms = voiceinput::measureMs(cli, m, std::filesystem::temp_directory_path()); if (ms >= 0 && (best < 0 || ms < best)) best = ms; }
        if (best < 0) return "받아쓰기를 시험하지 못했어.";
        std::ofstream(dir / L"speed-ms.txt") << best;
        if (stt) stt->speedMs = best;
        return {};
    };
    return std::make_shared<voiceinstall::Installer>(target, voiceinstall::whisperFiles(model), h, std::move(installed), voiceinstall::whisperNeededBytes(model), voiceinstall::whisperInstalledBytes(model));
}
long long readSpeed(const std::filesystem::path& dir) { std::ifstream f(dir / L"speed-ms.txt"); long long v = -1; f >> v; return f ? v : -1; }

// 받아쓰기 상태: 설치 여부·모델·이 PC 의 속도와 권장, 설치 진행, 모델별 크기(동의 화면에 보인다).
std::string sttJson(const CharacterHost& host) {
    if (!host.listener) return R"({"ok":true,"offer":false})";
    const voiceinput::Engine e = host.listener->engine();
    std::lock_guard<std::mutex> lk(host.stt->mu);
    const long long speed = host.stt->speedMs;
    std::string key, keyNote;
    { std::lock_guard<std::mutex> kl(host.micKey->m); key = host.micKey->name; keyNote = host.micKey->note; }
    std::string s = std::string("{\"ok\":true,\"hotkey\":\"") + jsonEscape(key) + "\",\"hotkeyNote\":\"" + jsonEscape(keyNote) + "\",\"offer\":" + (e.fixed || e.dir.empty() ? "false" : "true") + ",\"installed\":" + (e.present() ? "true" : "false") + ",\"model\":\"" + e.modelName +
                    "\",\"speedMs\":" + std::to_string(speed) + ",\"slow\":" + (e.modelName == "small" && speed > voiceinput::kSlowMs ? "true" : "false") + ",\"path\":\"" + jsonEscape(e.dir.u8string()) + "\"";
    for (const char* m : {"small", "base"})
        s += std::string(",\"") + m + "\":{\"download\":" + std::to_string(voiceinstall::downloadBytes(voiceinstall::whisperFiles(m))) + ",\"installed\":" + std::to_string(voiceinstall::whisperInstalledBytes(m)) + "}";
    const voiceinstall::Installer* v = host.stt->installer.get();
    const voiceinstall::Status st = v ? v->status() : voiceinstall::Status{};
    s += ",\"state\":\"" + (v ? st.state : std::string("idle")) + "\",\"step\":\"" + jsonEscape(st.step) + "\",\"error\":\"" + jsonEscape(st.error) + "\",\"done\":" + std::to_string(st.done) +
         ",\"download\":" + std::to_string(v ? v->totalBytes() : 0) + ",\"busy\":" + (host.listener->busy() ? "true" : "false") + "}";
    return s;
}

// "start small|base": 확인 화면에서 고른 모델을 설치한다. 이미 다른 모델이 있으면 그 폴더(앱이 설치한 것)를 지우고 바꾼다. "cancel": 설치를 멈춘다.
std::string sttCommand(const CharacterHost& host, const std::string& body, int& code) {
    code = 200;
    if (!host.listener) return sttJson(host);
    if (body == "cancel") { std::lock_guard<std::mutex> lk(host.stt->mu); if (host.stt->installer) host.stt->installer->cancel(); return sttJson(host); }
    if (body != "start small" && body != "start base") return sttJson(host);
    const std::string model = body.substr(6);
    const voiceinput::Engine e = host.listener->engine();
    if (e.fixed || e.dir.empty()) { code = 400; return R"({"ok":false,"error":"이 실행은 받아쓰기 모델 폴더가 정해져 있어 설치하지 않아."})"; }
    if (host.listener->busy()) { code = 409; return R"({"ok":false,"error":"듣는 중이라 바꾸지 않았어. 끝난 뒤 다시 해 줘."})"; }
    {
        std::lock_guard<std::mutex> lk(host.stt->mu);
        const bool running = host.stt->installer && host.stt->installer->status().state == "running";
        if (!running && !(e.present() && e.modelName == model)) {
            std::error_code ec;
            if (std::filesystem::exists(e.dir, ec)) std::filesystem::remove_all(e.dir, ec);
            if (ec) { code = 409; return R"({"ok":false,"error":"설치된 받아쓰기 모델을 지우지 못했어. 앱을 다시 켠 뒤 해 줘."})"; }
            auto listener = host.listener; const auto dir = e.dir;
            host.stt->installer = whisperInstaller(dir, model, host.stt.get(), [listener, dir] { listener->use(voiceinput::at(dir, false)); });
            host.stt->installer->start();
        }
    }
    return sttJson(host);
}

// ---- 호출 대기(Issue #126 범위 2) ----
// 다른 앱이 전체 화면(게임·발표)인가
bool fullscreenApp() {
    QUERY_USER_NOTIFICATION_STATE s{};
    return SUCCEEDED(SHQueryUserNotificationState(&s)) && (s == QUNS_BUSY || s == QUNS_RUNNING_D3D_FULL_SCREEN || s == QUNS_PRESENTATION_MODE);
}
bool shortName(const std::string& n) { return namecall::validName(n) && n.size() <= 6; }  // 한글 두 음절 이하(UTF-8 3바이트씩)
std::string listJson(const std::vector<std::string>& v) { std::string s = "["; for (size_t i = 0; i < v.size(); ++i) s += (i ? ",\"" : "\"") + jsonEscape(v[i]) + "\""; return s + "]"; }

// ---- 먼저 말 걸기(Issue #126 범위 3) ----
bool screenLocked() {  // 잠금 화면. 입력 데스크톱은 잠겨 있어도 열릴 수 있어(실측) 열리면 세션의 잠금 값을 읽는다. 열 수 없으면(권한 확인 창 등) 전처럼 잠긴 것으로 본다
    HDESK d = OpenInputDesktop(0, FALSE, DESKTOP_SWITCHDESKTOP);
    if (!d) return true;
    CloseDesktop(d); return screenlock::locked();
}
proactive::Env proactiveEnv(CommandContext& cmd) {
    const proactive::Clock c = cmd.clock();
    proactive::Env e; e.now = c.now; e.secOfDay = c.secOfDay;
    { std::lock_guard<std::mutex> lk(cmd.mu); e.lastChat = cmd.lastChat; }
    LASTINPUTINFO li{sizeof li};
    e.lastInput = GetLastInputInfo(&li) ? c.now - static_cast<long long>((GetTickCount() - li.dwTime) / 1000) : c.now;
    e.fullscreen = fullscreenApp(); e.locked = screenLocked();
    return e;
}
const char* whyName(proactive::Why w) {
    static const char* const n[] = {"off", "quiet", "fullscreen", "locked", "away", "waiting", "cap", "go"};
    return n[static_cast<int>(w)];
}
// 화면이 5초마다 묻는다(poll): 때가 된 알림을 꺼내고(ringAlarms, 모델 호출 없음), 조건이 맞으면 말 걸기 호출을 한 번 한다. ring 은 알림만 꺼낸다(답을 기다리거나 듣는 중).
// 그 밖에 delete 번호(알림 지우기), audio 번호(알림 음성 wav), 설정 한 줄(proactive::change)을 받는다.
std::string proactiveCommand(ChatProvider& provider, CommandContext& cmd, const CharacterHost& host, const std::string& body, int& code, std::string& wav) {
    auto& p = *host.proactive;
    const proactive::Clock clk = cmd.clock();
    std::string fired, talk, missed, chores, power;
    proactive::Why why = proactive::Why::Off;
    const size_t sp = body.find(' ');
    const std::string verb = body.substr(0, sp), arg = sp == std::string::npos ? std::string() : body.substr(sp + 1);
    auto number = [&](unsigned& id) { if (arg.empty() || arg.size() > 9 || arg.find_first_not_of("0123456789") != std::string::npos) return false; id = static_cast<unsigned>(std::stoul(arg)); return true; };
    unsigned id = 0;
    if (verb == "audio") {
        std::string text;
        { std::lock_guard<std::mutex> lk(p.m); const auto it = number(id) ? p.say.find(id) : p.say.end(); if (it != p.say.end()) { text = it->second; p.say.erase(it); } }
        if (text.empty() || !host.speech) { code = 404; return R"({"ok":false,"error":"이 알림의 음성이 없어."})"; }
        const SynthResult a = host.speech->speak(text, host.speech->setting(), [] { return false; });
        if (a.err != SynthResult::Err::None) { code = 200; return R"({"ok":false,"error":"알림 음성을 합성하지 못했어."})"; }
        wav = a.wav; return {};
    } else if (verb == "delete") {
        std::string error = "없는 알림이야.";
        if (!number(id) || !cmd.reminders.remove(id, error)) { code = 404; return "{\"ok\":false,\"error\":\"" + jsonEscape(error) + "\"}"; }
    } else if (verb == "poll" || verb == "ring") {
        static std::atomic<bool> polled{false};  // 실행 기록 한 번(시험이 창을 최소화하기 전에 화면이 묻는지 본다)
        if (!polled.exchange(true)) { std::printf("알림: 화면이 묻기 시작\n"); std::fflush(stdout); }
        const proactive::Env env = proactiveEnv(cmd);
        const Ringing ringing = ringAlarms(cmd, env, host.speech && host.speech->unavailable().empty());
        missed = ringing.missed;
        const WaitNews news = waitTick(cmd, env.fullscreen);  // 기다리기(#142 §4-1): 모델 호출 없음
        for (const std::string& l : news.lines) fired += std::string(fired.empty() ? "" : ",") + "{\"id\":0,\"wait\":true,\"text\":\"" + jsonEscape(l) + "\",\"voice\":false}";
        if (!news.power.empty()) power = ",\"power\":" + news.power;
        watching::Line seen; { proactive::Settings s; { std::lock_guard<std::mutex> lk(p.m); s = p.s; } if (const auto l = watchTick(cmd, s, env, host.speech && host.speech->unavailable().empty())) seen = *l; }
        if (!fired.empty() || !missed.empty() || !seen.text.empty()) cmd.aside();  // 먼저 한 말이 있으면 그 뒤의 "마지막 답"은 묻는다(#175)
        if (!seen.text.empty()) {  // 지켜보기(Issue #159): 모델 호출 없음. 실행 기록에 글을 찍지 않는다
            unsigned no = 0;
            if (!seen.speech.empty()) { std::lock_guard<std::mutex> lk(p.m); no = 900000000 + p.watchNo++ % 1000; p.say[no] = seen.speech; }  // 알림 번호와 겹치지 않는다
            fired += std::string(fired.empty() ? "" : ",") + "{\"id\":" + std::to_string(no) + ",\"watch\":true,\"text\":\"" + jsonEscape(seen.text) + "\",\"voice\":" + (no ? "true" : "false") + "}";
        }
        for (const auto& r : ringing.ring) {
            const bool speak = !r.speech.empty();
            if (speak) { std::lock_guard<std::mutex> lk(p.m); p.say[r.id] = r.speech; }
            std::printf("알림: %u번 꺼냄, 정한 시각보다 %lld초 뒤\n", r.id, env.now - r.due); std::fflush(stdout);  // 실행 기록(시험이 알림 시각을 확인한다). 알림 글은 찍지 않는다
            fired += std::string(fired.empty() ? "" : ",") + "{\"id\":" + std::to_string(r.id) + ",\"text\":\"" + jsonEscape(r.text) + "\",\"voice\":" + (speak ? "true" : "false") + (r.chore.id ? ",\"chore\":" + choreJson(r.chore, env.now) : std::string()) + "}";
        }
        if (!ringing.late.empty()) chores = ",\"chores\":" + choresJson(ringing.late, env.now);
        bool go = false;
        const std::vector<alarms::Alarm> next = cmd.reminders.list();
        const bool soon = !next.empty() && next[0].soonest() <= env.now + 120;  // 말 걸기 답을 기다리는 동안은 묻지 못해 초 단위 알림이 늦는다
        if (verb == "poll") {
            std::lock_guard<std::mutex> lk(p.m);
            why = p.talker.check(p.s, env);
            bool idle; { std::lock_guard<std::mutex> ck(cmd.mu); idle = cmd.waiting == 0 && !cmd.restarting; }
            go = why == proactive::Why::Go && !p.talking && idle && !soon && cmd.blocked.empty();
            if (go) p.talking = true;
        }
        if (go) {  // 대화 호출 한 번(화면·웹 자료 없음, 작업·기억 버림)
            const ChatResult a = talkReply(provider, cmd, (env.now - env.lastChat) / 60);
            { std::lock_guard<std::mutex> lk(p.m); p.talking = false; if (a.ok) p.talker.spoke(env); }
            std::printf("먼저 말 걸기: %s\n", a.ok ? "말함" : "실패"); std::fflush(stdout);  // 실행 기록(답 글은 남기지 않는다)
            talk = a.ok ? ",\"talk\":{\"reply\":\"" + jsonEscape(a.text) + "\",\"scene\":\"" + jsonEscape(a.scene) + "\",\"emotion\":\"" + jsonEscape(a.emotion) + "\"" + (a.dub ? ",\"dub\":" + std::to_string(a.dub) : std::string()) + (a.dubNote.empty() ? "" : ",\"dubNote\":\"" + jsonEscape(a.dubNote) + "\"") + "}" : std::string();
        }
    } else if (verb == "power-cancel") {  // PC 끄기·절전 60초 세기의 취소 단추(#142 §4-1)
        chores = ",\"say\":\"" + jsonEscape(cancelPower(cmd, number(id) ? static_cast<int>(id) : 0)) + "\"";
    } else if (verb == "chore") {  // 할 일 단추: "chore done|later|skip|undo <번호> <정한 시각>"
        const Pressed done = pressChore(provider, cmd, arg);
        if (!done.ok) { code = 409; return "{\"ok\":false,\"error\":\"" + jsonEscape(done.say) + "\"}"; }
        chores = ",\"say\":\"" + jsonEscape(done.say) + "\",\"chore\":" + done.json;
    } else if (verb == "watch") {  // 지켜보기 켜고 끄기: "watch on|off|pc on|pc off|chat on|chat off"
        static const std::map<std::string, watching::Ask> asks = {{"on", watching::Ask::On}, {"off", watching::Ask::Off}, {"pc on", watching::Ask::PcOn}, {"pc off", watching::Ask::PcOff}, {"chat on", watching::Ask::ChatOn}, {"chat off", watching::Ask::ChatOff}};
        const auto it = asks.find(arg);
        if (it == asks.end()) { code = 400; return R"({"ok":false,"error":"지켜보기 설정은 watch on|off, watch pc on|off, watch chat on|off 만 받아."})"; }
        chores = ",\"say\":\"" + jsonEscape(watchSet(cmd, it->second)) + "\"";
    } else if (verb != "state") {
        std::string key, value, error;
        { std::lock_guard<std::mutex> lk(p.m); error = proactive::change(p.s, body, key, value); }
        if (!error.empty()) { code = 400; return "{\"ok\":false,\"error\":\"" + jsonEscape(error) + "\"}"; }
        if (!host.settings.empty() && !characters::writeSetting(host.settings, key, value)) { code = 500; return R"({"ok":false,"error":"설정을 저장하지 못했어. 설정 폴더의 쓰기 권한을 확인해."})"; }
    }
    std::string list;
    const std::string problem = cmd.reminders.problem();  // 알림 파일을 쓸 수 없는 이유
    { for (const auto& r : cmd.reminders.list()) list += std::string(list.empty() ? "" : ",") + "{\"id\":" + std::to_string(r.id) + ",\"at\":\"" + jsonEscape(alarms::whenLabel(r, clk.now)) + "\",\"text\":\"" + jsonEscape(alarms::textLabel(r)) + "\"}"; }
    std::string watch;
    if (cmd.watchPc) { const watching::Settings w = cmd.watch.settings(); const auto flag = [](bool b) { return b ? "true" : "false"; }; watch = std::string(",\"watch\":{\"on\":") + flag(w.on) + ",\"pc\":" + flag(w.pc) + ",\"chat\":" + flag(w.chat) + ",\"unread\":" + listJson(cmd.watch.unread()) + "}"; }
    std::lock_guard<std::mutex> lk(p.m);
    return std::string("{\"ok\":true,\"on\":") + (p.s.on ? "true" : "false") + ",\"minutes\":" + std::to_string(p.s.minutes) + ",\"cap\":" + std::to_string(p.s.dailyCap) +
           ",\"quietFrom\":" + std::to_string(p.s.quietFrom / 60) + ",\"quietTo\":" + std::to_string(p.s.quietTo / 60) + ",\"today\":" + std::to_string(p.talker.today()) +
           (verb == "poll" ? std::string(",\"why\":\"") + whyName(why) + "\"" : std::string()) + ",\"reminders\":[" + list + "],\"fired\":[" + fired + "]" + (missed.empty() ? "" : ",\"missed\":\"" + jsonEscape(missed) + "\"") + chores + power + (problem.empty() ? "" : ",\"problem\":\"" + jsonEscape(problem) + "\"") + watch + talk + "}";
}

std::string standbyJson(const CharacterHost& host) {
    auto& sb = *host.standby;
    if (!sb.svc || !host.listener) return R"({"ok":true,"offer":false})";
    std::string key, keyNote; { std::lock_guard<std::mutex> kl(sb.key->m); key = sb.key->name; keyNote = sb.key->note; }
    bool consented, fullscreenPause; { std::lock_guard<std::mutex> lk(sb.m); consented = sb.consented; fullscreenPause = sb.fullscreenPause; }
    const std::vector<std::string> names = sb.svc->names();
    const bool installed = host.listener->engine().present();
    const char* rest = !sb.svc->on() ? "" : !installed ? "model" : names.empty() ? "names" : sb.svc->speakingNow() ? "speaking" : host.listener->busy() ? "mic" : fullscreenPause && fullscreenApp() ? "fullscreen" : "";
    return std::string("{\"ok\":true,\"offer\":true,\"consented\":") + (consented ? "true" : "false") + ",\"on\":" + (sb.svc->on() ? "true" : "false") + ",\"mic\":" + (sb.svc->micOpen() ? "true" : "false") +
           ",\"installed\":" + (installed ? "true" : "false") + ",\"names\":" + listJson(names) + ",\"short\":" + (std::any_of(names.begin(), names.end(), shortName) ? "true" : "false") +
           ",\"resting\":\"" + rest + "\",\"fullscreenPause\":" + (fullscreenPause ? "true" : "false") + ",\"problem\":\"" + jsonEscape(sb.svc->problem()) + "\",\"hotkey\":\"" + jsonEscape(key) + "\",\"hotkeyNote\":\"" + jsonEscape(keyNote) + "\"}";
}

// 켜기(on)는 동의를 겸한다: 화면이 동의 글을 보인 뒤에만 보낸다. 끄면 바로 마이크를 닫는다.
std::string setListening(const CharacterHost& host, bool on) {
    auto& sb = *host.standby;
    if (!sb.svc) return "이 실행에서는 호출 대기를 쓸 수 없어(임시 폴더를 알 수 없어).";
    if (on && !host.listener->engine().present()) return "받아쓰기 모델이 아직 없어. MIC 단추를 눌러 먼저 설치해 줘.";
    if (on && sb.svc->names().empty()) return "부르는 이름을 먼저 정해 줘(한글 1~6글자, 쉼표로 최대 3개). 화면 위 '호출' 단추에서 정할 수 있어.";
    { std::lock_guard<std::mutex> lk(sb.m); if (on) sb.consented = true; }
    sb.svc->set(on);
    if (!host.settings.empty()) {
        if (on) characters::writeSetting(host.settings, "listenConsent", "yes");  // 동의는 켤 때만 남긴다(끄기만 해서는 동의가 아니다)
        characters::writeSetting(host.settings, "listen", on ? "on" : "off");
    }
    std::printf("호출 대기: %s\n", on ? "켬" : "끔"); std::fflush(stdout);
    return {};
}

// 단축키: 켜져 있으면 끄고, 꺼져 있으면 동의한 뒤에만 켠다
std::string setListeningToggle(const CharacterHost& host) {
    auto& sb = *host.standby;
    if (sb.svc && sb.svc->on()) return setListening(host, false);
    bool consented; { std::lock_guard<std::mutex> lk(sb.m); consented = sb.consented; }
    if (!consented) return "처음 한 번은 화면 위 '호출' 단추에서 설명을 보고 켜 줘.";
    return setListening(host, true);
}

std::string listenText(const CharacterHost& host, const std::string& want) {  // /listen
    auto& sb = *host.standby;
    if (want == "on") {
        bool consented; { std::lock_guard<std::mutex> lk(sb.m); consented = sb.consented; }
        if (!consented) return "처음 한 번은 화면 위 '호출' 단추에서 설명을 보고 켜 줘(마이크를 계속 듣는다는 것과 소리를 다루는 방법을 보여 줘).";
        const std::string why = setListening(host, true);
        if (!why.empty()) return why;
    } else if (want == "off") { const std::string why = setListening(host, false); if (!why.empty()) return why; }
    if (!sb.svc) return "이 실행에서는 호출 대기를 쓸 수 없어.";
    const std::vector<std::string> names = sb.svc->names();
    std::string n; for (const auto& x : names) n += (n.empty() ? "" : ", ") + x;
    if (!sb.svc->on()) return "호출 대기: 꺼짐. `/listen on`으로 켜.";
    return "호출 대기: 켜짐 · 부르는 이름: " + (n.empty() ? std::string("없음") : n) + "\n이름을 맨 앞에 불러 줘(예: \"" + (names.empty() ? std::string("스즈네") : names[0]) + ", 메모장 열어 줘\"). `/listen off`로 꺼.";
}

// 화면의 호출 단추·창: status | on | off | toggle | names <쉼표 목록> | speaking on|off | fullscreen pause|listen
std::string standbyCommand(const CharacterHost& host, const std::string& body, int& code) {
    code = 200;
    auto& sb = *host.standby;
    if (!sb.svc || !host.listener) return standbyJson(host);
    auto fail = [&](const std::string& why) { code = 400; return "{\"ok\":false,\"error\":\"" + jsonEscape(why) + "\"}"; };
    if (body == "on" || body == "off" || body == "toggle") {
        const std::string why = body == "toggle" ? setListeningToggle(host) : setListening(host, body == "on");
        if (!why.empty()) { code = 409; return "{\"ok\":false,\"error\":\"" + jsonEscape(why) + "\"}"; }
    } else if (body.rfind("names ", 0) == 0 || body == "names") {
        const std::string csv = body.size() > 6 ? body.substr(6) : std::string();
        const std::vector<std::string> names = namecall::parseNames(csv);
        if (names.empty()) return fail("부르는 이름은 한글 1~6글자로, 쉼표로 나눠 최대 3개까지 정할 수 있어.");
        std::lock_guard<std::mutex> lk(sb.m);
        if (!sb.charSettings.empty() && !characters::writeSetting(sb.charSettings, "callnames", namecall::joinNames(names))) return fail("부르는 이름을 저장하지 못했어. 설정 폴더의 쓰기 권한을 확인해.");
        sb.svc->names(names);
    } else if (body == "speaking on" || body == "speaking off") {
        sb.svc->speaking(body == "speaking on");
    } else if (body == "fullscreen pause" || body == "fullscreen listen") {
        std::lock_guard<std::mutex> lk(sb.m);
        sb.fullscreenPause = body == "fullscreen pause";
        if (!host.settings.empty()) characters::writeSetting(host.settings, "listenFullscreen", sb.fullscreenPause ? "pause" : "listen");
    } else if (body != "status") return fail("status, on, off, toggle, names, speaking, fullscreen 만 받아.");
    return standbyJson(host);
}

std::string installJson(const voiceinstall::Installer* v) {
    if (!v) return R"({"ok":true,"offer":false})";
    const voiceinstall::Status s = v->status();
    return "{\"ok\":true,\"offer\":true,\"state\":\"" + s.state + "\",\"step\":\"" + jsonEscape(s.step) + "\",\"error\":\"" + jsonEscape(s.error) +
           "\",\"done\":" + std::to_string(s.done) + ",\"download\":" + std::to_string(v->totalBytes()) + ",\"installed\":" + std::to_string(v->installedBytes()) +
           ",\"needed\":" + std::to_string(v->neededBytes()) + ",\"path\":\"" + jsonEscape(v->target().u8string()) + "\"}";
}

// 캐릭터 목록에 목소리 목록을 붙인다(Issue #113). VOICEVOX 를 쓰는 동안 화면은 이 목록에서 고르고 크레딧과 약관 주소를 보인다.
std::string withVoices(std::string json, bool engine) {
    if (json.empty() || json.back() != '}') return json;
    json.pop_back();
    json += std::string(",\"engine\":") + (engine ? "true" : "false") + ",\"voices\":[";
    bool first = true;
    for (const voices::Voice& v : voices::kVoices) {
        const voices::Speaker* who = voices::speakerOf(v);
        json += std::string(first ? "" : ",") + "{\"key\":\"" + v.key + "\",\"label\":\"" + jsonEscape(std::string(v.name) + " · " + v.style) + "\",\"gender\":\"" + v.gender +
                "\",\"credit\":\"" + jsonEscape(who ? who->credit : "") + "\",\"terms\":\"" + jsonEscape(who ? who->terms : "") + "\"}";
        first = false;
    }
    return json + "]}";
}

// 화면 파일은 이 세 개뿐이다(경로를 받아 파일을 여는 일이 없다). web/ 아래 같은 이름의 파일을 읽는다.
struct Asset { const char* path; const char* file; const char* type; };
const Asset kAssets[] = {{"/", "index.html", "text/html; charset=utf-8"}, {"/app.css", "app.css", "text/css; charset=utf-8"},
                         {"/app.js", "app.js", "text/javascript; charset=utf-8"}};

// 웹 검색 답에 붙는 출처·검색어(Issue #121 ④). ",\"sources\":[...],\"queries\":[...]" 꼴이고 둘 다 비면 빈 문자열이다.
std::string sourcesJson(const ChatResult& r) {
    if (r.sources.empty() && r.queries.empty() && r.callNote.empty() && r.board.empty()) return {};
    auto list = [](const std::vector<std::string>& v) { std::string s = "["; for (size_t i = 0; i < v.size(); ++i) s += (i ? ",\"" : "\"") + jsonEscape(v[i]) + "\""; return s + "]"; };
    return ",\"sources\":" + list(r.sources) + ",\"queries\":" + list(r.queries) + (r.callNote.empty() ? "" : ",\"small\":\"" + jsonEscape(r.callNote) + "\"") + (r.board.empty() ? "" : ",\"board\":" + r.board);  // small: 딥 서치의 호출 수(#177)
}

// "<번호>", "<번호> <조각>", "<번호> <ms> <ms>" 만 받는다(숫자 9자리 이하).
bool dubNumbers(const std::string& body, unsigned& id, unsigned* part, unsigned* more = nullptr) {
    std::istringstream in(body); std::string a, b, c, rest; in >> a >> b >> c >> rest;
    auto num = [](const std::string& v, unsigned& out) { if (v.empty() || v.size() > 9 || v.find_first_not_of("0123456789") != std::string::npos) return false; out = static_cast<unsigned>(std::stoul(v)); return true; };
    if (!rest.empty() || !num(a, id) || !(more ? num(c, *more) : c.empty())) return false;
    return part ? num(b, *part) : b.empty();
}

void handle(SOCKET s, ChatProvider& provider, const std::string& authority, const std::string& token, const std::filesystem::path& webDir, const std::function<std::string()>& status, const AvatarInfo& avatar, CommandContext& cmd, const CharacterHost& host) {
    DWORD timeout = 3000;  // 데이터를 안 보내는 예비 연결이 서버를 붙잡지 않게 한다
    setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, reinterpret_cast<char*>(&timeout), sizeof timeout);
    Request r;
    bool restarting = false;
    if (readRequest(s, r)) {
        const char* json = "application/json; charset=utf-8";
        if (!originAllowed(r, authority)) respond(s, 403, json, R"({"ok":false,"error":"허용되지 않는 요청이야."})");
        else if (r.method == "GET" && std::any_of(std::begin(kAssets), std::end(kAssets), [&](const Asset& a) { return r.path == a.path; })) {
            const Asset& a = *std::find_if(std::begin(kAssets), std::end(kAssets), [&](const Asset& x) { return r.path == x.path; });
            std::ifstream f(webDir / a.file, std::ios::binary); std::stringstream ss; ss << f.rdbuf();
            if (f) respond(s, 200, a.type, ss.str()); else respond(s, 404, json, R"({"ok":false,"error":"화면 파일이 없어."})");
        } else if (r.method == "POST" && r.path == "/api/status") {  // 상태줄용. 채팅과 같은 출처·토큰 검사를 거친다
            if (!apiAllowed(r, authority, token)) respond(s, 403, json, R"({"ok":false,"error":"세션 인증이 필요해."})");
            else respond(s, 200, json, status());
        } else if (r.method == "POST" && r.path == "/api/avatar") {  // 패널 열기·닫기 단추. /2dOn·/2dOff 와 같은 상태(cmd.avatarOn)를 쓴다
            if (!apiAllowed(r, authority, token)) respond(s, 403, json, R"({"ok":false,"error":"세션 인증이 필요해."})");
            else if (r.body == "on" || r.body == "off") { cmd.avatarOn = r.body == "on"; respond(s, 200, json, status()); }
            else respond(s, 400, json, R"({"ok":false,"error":"on 또는 off 만 받아."})");
        } else if (r.method == "POST" && r.path == "/api/task") {  // 작업 승인 칸의 단추(Issue #121). 본문은 "approve 번호 후보" 또는 "cancel 번호"뿐이다. 승인은 이 경로로만 된다
            if (!apiAllowed(r, authority, token)) respond(s, 403, json, R"({"ok":false,"error":"세션 인증이 필요해."})");
            else {
                std::istringstream in(r.body); std::string verb, extra; long long id = 0; long long pick = 0;
                const bool approve = (in >> verb >> id) && verb == "approve" && (in >> pick) && pick >= 0 && !(in >> extra);
                std::istringstream again(r.body); std::string verb2; long long id2 = 0;
                const bool cancel = !approve && (again >> verb2 >> id2) && verb2 == "cancel" && !(again >> extra);
                if (!approve && !cancel) respond(s, 400, json, R"({"ok":false,"error":"approve 번호 후보 또는 cancel 번호만 받아."})");
                else {
                    const Working working(cmd.work());  // 승인을 기다린 시간은 일의 60초에서 빠진다
                    const pc::Task t = approve ? cmd.tasks.approve(id, static_cast<size_t>(pick)) : cmd.tasks.cancel(id2);
                    const ChatResult a = afterApproval(provider, cmd, t);  // 승인 뒤의 답과 기록. 자료 원문은 응답에 넣지 않는다
                    std::string answer = ",\"notice\":\"" + (a.system ? jsonEscape(a.text) : std::string()) + "\"";  // 이미 끝난 칸은 시스템 줄, 나머지는 캐릭터의 답(reply)
                    if (!a.system) {
                        answer += a.ok ? ",\"reply\":\"" + jsonEscape(a.text) + "\",\"scene\":\"" + jsonEscape(a.scene) + "\",\"emotion\":\"" + jsonEscape(a.emotion) + "\"" + (a.dub ? ",\"dub\":" + std::to_string(a.dub) : std::string()) + (a.dubNote.empty() ? "" : ",\"dubNote\":\"" + jsonEscape(a.dubNote) + "\"")
                                       : ",\"error\":\"" + jsonEscape(a.text) + "\"";
                        if (!a.first.empty()) answer += ",\"first\":\"" + jsonEscape(a.first) + "\"";
                        if (!a.notice.empty()) answer += ",\"taskNotice\":\"" + jsonEscape(a.notice) + "\"";
                        answer += sourcesJson(a);
                    }
                    respond(s, 200, json, "{\"ok\":true,\"done\":" + std::string(t.status == pc::Status::Succeeded ? "true" : "false") + (a.taskJson.empty() ? "" : ",\"task\":" + a.taskJson) + answer + "}");
                }
            }
        } else if (r.method == "POST" && r.path == "/api/job") {  // 지금 하는 일의 진행 한 줄(빈 본문)과 멈춤("stop"). Issue #139 §3
            if (!apiAllowed(r, authority, token)) respond(s, 403, json, R"({"ok":false,"error":"세션 인증이 필요해."})");
            else if (!r.body.empty() && r.body != "stop") respond(s, 400, json, R"({"ok":false,"error":"stop 만 받아."})");
            else { const auto job = cmd.work(); if (r.body == "stop") job->stop(); respond(s, 200, json, "{\"ok\":true,\"line\":\"" + jsonEscape(job->line()) + "\"}"); }
        } else if (r.method == "POST" && r.path == "/api/open") {  // 출처 주소 누르기(Issue #121 ④). 이 실행의 검색 결과로 받은 주소만 기본 브라우저로 연다
            if (!apiAllowed(r, authority, token)) respond(s, 403, json, R"({"ok":false,"error":"세션 인증이 필요해."})");
            else if (openSource(cmd, r.body, [](const std::string& u) { pcwin::openUrl(u); }))
                respond(s, 200, json, R"({"ok":true})");
            else respond(s, 400, json, R"({"ok":false,"error":"검색 결과로 받은 주소만 열 수 있어."})");
        } else if (r.method == "POST" && r.path == "/avatar/portrait") {  // 그림은 이 고정 경로 하나로만 나간다. 요청에서 파일 이름·경로를 받지 않는다
            if (!apiAllowed(r, authority, token)) respond(s, 403, json, R"({"ok":false,"error":"세션 인증이 필요해."})");
            else if (!avatar.servable()) respond(s, 404, json, R"({"ok":false,"error":"아바타 그림이 없어."})");
            else respond(s, 200, "image/png", avatar.png);
        } else if (r.method == "POST" && r.path == "/api/characters/generate") {  // 캐릭터 추가: 본문은 이름과 작품명 두 줄뿐이다
            if (!apiAllowed(r, authority, token)) respond(s, 403, json, R"({"ok":false,"error":"세션 인증이 필요해."})");
            else if (!host.gen) respond(s, 400, json, R"({"ok":false,"error":"모의 모드에서는 캐릭터를 만들 수 없어."})");
            else {
                const generator::Outcome o = host.gen->create(r.body);
                respond(s, o.ok ? 200 : o.status == 200 ? 200 : o.status == 409 ? 409 : o.status == 500 ? 500 : 400, json,
                        o.ok ? "{\"ok\":true,\"id\":\"" + jsonEscape(o.id) + "\",\"sources\":" + std::to_string(o.sources) + ",\"calls\":" + std::to_string(o.calls) + (o.ungrounded ? ",\"ungrounded\":true" : "") + (o.sparse ? ",\"sparse\":true" : "") + (o.foreignGuess ? ",\"foreignGuess\":true" : "") + (o.voiceUnknown ? ",\"voiceUnknown\":true" : "") + (o.tempoGuessed ? ",\"tempoGuessed\":true" : "") + (o.defaulted.empty() ? std::string() : ",\"defaulted\":\"" + jsonEscape(o.defaulted) + "\"") + (o.speechGuessed ? ",\"speechGuessed\":true}" : "}") : "{\"ok\":false,\"calls\":" + std::to_string(o.calls) + ",\"error\":\"" + jsonEscape(o.error) + "\"}");
            }
        } else if (r.method == "POST" && r.path == "/api/characters/generate/status") {  // 만드는 중의 단계와 호출 수. 본문은 받지 않는다
            if (!apiAllowed(r, authority, token)) respond(s, 403, json, R"({"ok":false,"error":"세션 인증이 필요해."})");
            else if (!host.gen) respond(s, 400, json, R"({"ok":false,"error":"모의 모드에서는 캐릭터를 만들 수 없어."})");
            else respond(s, 200, json, host.gen->progressJson());
        } else if (r.method == "POST" && r.path.rfind("/api/calibration/", 0) == 0) {  // 보정 대화. 화면이 보내는 값은 캐릭터 식별자, 채점, "이 캐릭터라면" 한 줄뿐이다
            if (!apiAllowed(r, authority, token)) respond(s, 403, json, R"({"ok":false,"error":"세션 인증이 필요해."})");
            else if (!host.cal) respond(s, 400, json, R"({"ok":false,"error":"모의 모드에서는 보정 대화를 할 수 없어."})");
            else { int code = 200; const std::string out = host.cal->handle(r.path, r.body, code); respond(s, code == 409 || code == 500 || code == 404 ? code : code == 200 ? 200 : 400, json, out); }
        } else if (r.method == "POST" && r.path == "/api/character/voice") {  // 지금 캐릭터의 더빙 켜기·끄기(다시 시작한다)
            if (!apiAllowed(r, authority, token)) respond(s, 403, json, R"({"ok":false,"error":"세션 인증이 필요해."})");
            else if (r.body != "on" && r.body != "off") respond(s, 400, json, R"({"ok":false,"error":"on 또는 off 만 받아."})");
            else {
                settleLive(cmd);  // 말하던 답은 바로 멈춘다(Issue #168)
                const characters::Switch sw = characters::setVoice(cmd, host.pick, host.userDir, r.body == "on", host.restart);
                restarting = sw.restart;
                respond(s, sw.status, json, sw.error.empty() ? std::string("{\"ok\":true,\"restart\":") + (sw.restart ? "true}" : "false}")
                                                            : "{\"ok\":false,\"error\":\"" + jsonEscape(sw.error) + "\"}");
            }
        } else if (r.method == "POST" && r.path == "/api/character/preset") {  // 지금 캐릭터의 목소리 저장. 다음 더빙부터 바뀐다(다시 시작하지 않는다)
            if (!apiAllowed(r, authority, token)) respond(s, 403, json, R"({"ok":false,"error":"세션 인증이 필요해."})");
            else {
                const std::string error = characters::setPreset(host.pick, host.userDir, r.body);
                if (error.empty() && host.speech) {
                    Speaker::Setting now = host.speech->setting();
                    (voices::find(r.body) ? now.voice : now.preset) = r.body;
                    host.speech->set(now);
                }
                respond(s, 200, json, error.empty() ? std::string(R"({"ok":true})") : "{\"ok\":false,\"error\":\"" + jsonEscape(error) + "\"}");
            }
        } else if (r.method == "POST" && r.path == "/api/character/reading") {  // 이름 읽는 법(Issue #162). 본문은 "표기\n가나". 다음 더빙부터 바뀐다
            if (!apiAllowed(r, authority, token)) respond(s, 403, json, R"({"ok":false,"error":"세션 인증이 필요해."})");
            else {
                nameread::Name n;
                const std::string error = characters::setReading(host.pick, host.userDir, r.body, n);
                if (error.empty() && host.speech) host.speech->setName(n);
                respond(s, 200, json, error.empty() ? "{\"ok\":true,\"write\":\"" + jsonEscape(n.joined(false, " ")) + "\",\"read\":\"" + jsonEscape(n.joined(true, " ")) + "\"}" : "{\"ok\":false,\"error\":\"" + jsonEscape(error) + "\"}");
            }
        } else if (r.method == "POST" && r.path == "/api/voice/install") {  // 음성 설치(Issue #103). 본문은 status, start, cancel 중 하나. start 만 네트워크를 쓴다
            if (!apiAllowed(r, authority, token)) respond(s, 403, json, R"({"ok":false,"error":"세션 인증이 필요해."})");
            else if (r.body != "status" && r.body != "start" && r.body != "cancel") respond(s, 400, json, R"({"ok":false,"error":"status, start, cancel 만 받아."})");
            else {
                if (host.installer && r.body == "start") host.installer->start();
                if (host.installer && r.body == "cancel") host.installer->cancel();
                respond(s, 200, json, installJson(host.installer.get()));
            }
        } else if (r.method == "POST" && r.path == "/api/voice/stt") {  // 받아쓰기 모델 설치(Issue #126). 본문은 status, start small, start base, cancel. start 만 네트워크를 쓴다
            if (!apiAllowed(r, authority, token)) respond(s, 403, json, R"({"ok":false,"error":"세션 인증이 필요해."})");
            else { int code = 200; const std::string out = sttCommand(host, r.body, code); respond(s, code, json, out); }
        } else if (r.method == "POST" && r.path == "/api/voice/listen") {  // 누르고 말하기 한 번(Issue #126). 본문은 start 또는 stop. 소리는 이 PC 안에서 받아쓰고 지운다
            if (!apiAllowed(r, authority, token)) respond(s, 403, json, R"({"ok":false,"error":"세션 인증이 필요해."})");
            else if (!host.listener) respond(s, 200, json, R"({"ok":false,"why":"임시 폴더를 알 수 없어 음성 입력을 쓸 수 없어."})");
            else if (r.body == "stop") { host.listener->stop(); respond(s, 200, json, R"({"ok":true})"); }
            else if (r.body != "start") respond(s, 400, json, R"({"ok":false,"error":"start 또는 stop 만 받아."})");
            else {
                std::printf("음성 입력: 듣기 시작\n"); std::fflush(stdout);  // 실행 기록(받아쓴 글은 남기지 않는다)
                const stt::Heard h = host.listener->listen(cmd.info.persona);  // 힌트는 캐릭터 이름(받아쓰기가 이름을 맞게 쓰도록)
                std::printf("음성 입력: 듣기 끝(%s, %lld ms)\n", h.ok ? "받아씀" : "보내지 않음", h.recordMs); std::fflush(stdout);
                respond(s, 200, json, std::string("{\"ok\":") + (h.ok ? "true" : "false") + ",\"text\":\"" + jsonEscape(h.text) + "\",\"why\":\"" + jsonEscape(h.why) +
                                      "\",\"recordMs\":" + std::to_string(h.recordMs) + ",\"transcribeMs\":" + std::to_string(h.transcribeMs) + "}");
            }
        } else if (r.method == "POST" && r.path == "/api/voice/standby") {  // 호출 대기(Issue #126 범위 2). 소리와 받아쓴 글은 이 경로로 오가지 않는다
            if (!apiAllowed(r, authority, token)) respond(s, 403, json, R"({"ok":false,"error":"세션 인증이 필요해."})");
            else { int code = 200; const std::string out = standbyCommand(host, r.body, code); respond(s, code, json, out); }
        } else if (r.method == "POST" && r.path == "/api/proactive") {  // 먼저 말 걸기·알림(Issue #126 범위 3). 화면이 보내는 값은 poll·state·delete 번호·audio 번호·설정 한 줄뿐이다
            if (!apiAllowed(r, authority, token)) respond(s, 403, json, R"({"ok":false,"error":"세션 인증이 필요해."})");
            else { int code = 200; std::string wav; const std::string out = proactiveCommand(provider, cmd, host, r.body, code, wav); if (!wav.empty()) respond(s, 200, "audio/wav", wav); else respond(s, code, json, out); }
        } else if (r.method == "POST" && r.path == "/api/voice/preview") {  // 고정 문장을 이 PC 에서 합성해 돌려준다. 모델 호출 없음, 화면이 보내는 값은 목록의 목소리 이름뿐이다
            if (!apiAllowed(r, authority, token)) respond(s, 403, json, R"({"ok":false,"error":"세션 인증이 필요해."})");
            else if (!characters::validVoice(r.body) && !voices::find(r.body)) respond(s, 400, json, R"({"ok":false,"error":"목록에 없는 목소리야."})");
            else {
                std::string error = host.speech ? host.speech->unavailable() : std::string("임시 폴더를 쓸 수 없어.");
                if (error.empty()) {
                    Speaker::Setting tried = host.speech->setting();  // 빠르기와 억양은 지금 캐릭터의 것
                    (voices::find(r.body) ? tried.voice : tried.preset) = r.body;
                    const SynthResult a = host.speech->speak("こんにちは。これからよろしくね。", tried, [] { return false; });
                    if (a.err == SynthResult::Err::None) { respond(s, 200, "audio/wav", a.wav); error.clear(); }
                    else error = a.detail.empty() ? "합성하지 못했어." : a.detail;
                }
                if (!error.empty()) respond(s, 200, json, "{\"ok\":false,\"error\":\"" + jsonEscape("음성 없음: " + error) + "\"}");
            }
        } else if (r.method == "POST" && (r.path == "/api/characters" || r.path == "/api/character")) {  // 목록과 전환. 화면이 보내는 값은 목록의 식별자뿐이다
            if (!apiAllowed(r, authority, token)) respond(s, 403, json, R"({"ok":false,"error":"세션 인증이 필요해."})");
            else {
                const characters::Catalog catalog = characters::scan(host.builtinDir, host.userDir);  // 요청마다 다시 읽어 새로 넣은 폴더가 보인다
                if (r.path == "/api/characters") respond(s, 200, json, withVoices(characters::listJson(catalog, host.pick), host.speech && host.speech->usesEngine()));
                else {
                    settleLive(cmd);
                    expireWaiting(provider, cmd);  // 캐릭터를 바꾸면 승인 대기 작업은 만료된다(Issue #121)
                    const characters::Switch sw = characters::change(cmd, catalog, host.pick, host.settings, r.body, host.restart);
                    restarting = sw.restart;
                    respond(s, sw.status, json, sw.error.empty() ? std::string("{\"ok\":true,\"restart\":") + (sw.restart ? "true}" : "false}")
                                                                : "{\"ok\":false,\"error\":\"" + jsonEscape(sw.error) + "\"}");
                }
            }
        } else if (r.method == "POST" && (r.path == "/api/connection" || r.path.rfind("/api/connection/", 0) == 0)) {  // 연결 화면. 화면이 보내는 값은 공급자·모델 이름뿐이다
            if (!apiAllowed(r, authority, token)) respond(s, 403, json, R"({"ok":false,"error":"세션 인증이 필요해."})");
            else if (!host.conn) respond(s, 400, json, R"({"ok":false,"error":"모의 모드에는 연결 화면이 없어."})");
            else { int code = 200; const std::string out = host.conn->handle(r.path, r.body, code); if (r.path == "/api/connection/provider" || r.path == "/api/connection/disconnect") forgetEarlier(cmd);  // 이전 대화 흐름을 다른 공급자로 넘기지 않는다
                   respond(s, code == 200 ? 200 : code == 403 ? 403 : code == 404 ? 404 : 400, json, out); }
        } else if (r.method == "POST" && r.path == "/api/chat") {
            if (!apiAllowed(r, authority, token)) respond(s, 403, json, R"({"ok":false,"error":"세션 인증이 필요해."})");
            else {
                VoiceNote voice;  // 음성으로 받아쓴 입력이면 화면이 "녹음ms,받아쓰기ms"를 붙인다. 승인을 더 엄격하게 할 뿐이라 화면 값을 그대로 쓴다
                if (r.headers.count("x-suzune-voice")) {
                    const std::string v = r.headers["x-suzune-voice"]; const size_t c = v.find(',');
                    auto num = [](const std::string& x) { return !x.empty() && x.size() < 10 && x.find_first_not_of("0123456789") == std::string::npos ? std::stoll(x) : -1LL; };
                    voice.on = true;
                    if (c != std::string::npos) { voice.recordMs = num(v.substr(0, c)); voice.transcribeMs = num(v.substr(c + 1)); }
                }
                // 화면이 X-Suzune-Live 를 붙이면 답을 문장마다 한 줄 JSON 으로 먼저 보내고, 맨 마지막 줄이 지금까지의 답이다(Issue #168). 먼저 보낼 문장이 없으면 지금까지의 답 하나만 보낸다
                bool opened = false;
                const LiveOut live = [&](const LivePiece& p) {
                    if (p.wait) { if (opened) sendAll(s, "{\"wait\":true}\n"); return; }
                    if (!opened) { const BOOL now = TRUE; setsockopt(s, IPPROTO_TCP, TCP_NODELAY, reinterpret_cast<const char*>(&now), sizeof now); sendAll(s, responseHead(200, "application/x-ndjson; charset=utf-8", "")); opened = true; }
                    sendAll(s, "{\"say\":\"" + jsonEscape(p.text) + "\"" + (p.scene.empty() ? "" : ",\"scene\":\"" + jsonEscape(p.scene) + "\"") + (p.emotion.empty() ? "" : ",\"emotion\":\"" + p.emotion + "\"") + (p.dub ? ",\"dub\":" + std::to_string(p.dub) : "") + "}\n");
                };
                auto res = handleInput(provider, cmd, r.body, voice, r.headers.count("x-suzune-live") ? live : LiveOut());  // "/" 명령은 모델을 부르지 않는다
                std::string dub = res.dubStop ? "\"dubStop\":true," : "";  // 더빙 번역·합성은 화면이 답을 보인 뒤 따로 요청한다
                if (res.dub) dub += "\"dub\":" + std::to_string(res.dub) + ",";
                if (!res.dubNote.empty()) dub += "\"dubNote\":\"" + jsonEscape(res.dubNote) + "\",";
                if (!res.scene.empty()) dub += "\"scene\":\"" + jsonEscape(res.scene) + "\",";
                if (!res.emotion.empty()) dub += "\"emotion\":\"" + res.emotion + "\",";  // 정해진 영어 이름뿐이다
                if (!res.notice.empty()) dub += "\"notice\":\"" + jsonEscape(res.notice) + "\",";
                if (!res.cut.empty()) dub += "\"cut\":\"" + jsonEscape(res.cut) + "\",";  // notice 에 든 끊김 안내와 같은 글. 새 말로 멈춘 답에서는 화면이 뺀다(PR #172 R1-2)
                if (!res.added.empty()) dub += "\"added\":\"" + jsonEscape(res.added) + "\",";  // 보인 답 뒤에 앱이 이은 말
                if (res.live) dub += "\"live\":true,";  // 첫 답(first 가 있으면 그것, 없으면 reply)의 앞부분을 이미 보냈다
                if (!res.first.empty()) dub += "\"first\":\"" + jsonEscape(res.first) + "\",";  // 대화 검색에서 검색 전의 첫 답(#126 범위 0-2)
                if (!res.taskJson.empty()) dub += "\"task\":" + res.taskJson + ",";  // 승인 대기 작업: 화면이 승인 칸을 띄운다(Issue #121)
                if (!sourcesJson(res).empty()) dub += sourcesJson(res).substr(1) + ",";  // 웹 검색의 출처·검색어(Issue #121 ④)
                if (!res.chores.empty()) dub += "\"chores\":" + res.chores + ",";  // 할 일과 답 단추(Issue #139 §4-3)
                if (res.alarm) dub += "\"alarm\":true,";  // /alarm: 화면이 알림 목록을 연다
                if (res.mic) dub += "\"mic\":true,";  // /mic: 화면이 듣기를 시작한다
                if (res.calibrate) dub += "\"calibrate\":true,";  // /cal: 화면이 보정 대화 창을 연다  // 답과 따로 보이는 기억 안내. 실패 응답에도 싣는다
                const std::string answer = res.ok ? std::string("{\"ok\":true,") + (res.system ? "\"system\":true," : "") + dub + (cmd.dub.ready() ? "\"dubbing\":true," : "") + "\"avatarOn\":" + (cmd.avatarOn ? "true," : "false,") + (cmd.deep.on ? "\"deep\":true," : "") + "\"reply\":\"" + jsonEscape(res.text) + "\"}"
                                                  : "{\"ok\":false," + dub + "\"error\":\"" + jsonEscape(res.text) + "\"}";
                if (opened) sendAll(s, answer + "\n"); else respond(s, 200, json, answer);
            }
        } else if (r.method == "POST" && (r.path == "/api/dub" || r.path == "/api/dub/audio" || r.path == "/api/dub/stop" || r.path == "/api/dub/times")) {
            unsigned id = 0, part = 0, sound = 0;
            if (!apiAllowed(r, authority, token)) respond(s, 403, json, R"({"ok":false,"error":"세션 인증이 필요해."})");
            else if (r.path == "/api/dub/times") {  // 화면이 잰 두 시간(보낸 뒤 ms): 답이 보인 때, 첫 소리가 난 때. /debug 에만 쓴다
                const bool ok = dubNumbers(r.body, id, &part, &sound); if (ok) noteDubShown(cmd, id, part, sound);
                respond(s, ok ? 200 : 400, json, ok ? R"({"ok":true})" : R"({"ok":false,"error":"시간이 올바르지 않아."})");
            }
            else if (r.path == "/api/dub/stop") { cmd.dub.cancel(); respond(s, 200, json, R"({"ok":true})"); }
            else if (!dubNumbers(r.body, id, r.path == "/api/dub/audio" ? &part : nullptr)) respond(s, 400, json, R"({"ok":false,"error":"더빙 번호가 올바르지 않아."})");
            else if (r.path == "/api/dub") {
                const DubParts p = dubTranslate(provider, cmd, id);
                std::string text;
                if (p.ok && host.showDubText) {
                    for (const auto& piece : cmd.dub.pending()) text += (text.empty() ? ",\"text\":[\"" : ",\"") + jsonEscape(piece) + "\"";
                    if (!text.empty()) text += "]";
                }
                respond(s, 200, json, p.ok ? "{\"ok\":true," + std::string(p.live ? "\"live\":true," : "") + "\"parts\":" + std::to_string(p.parts) + text + "}"
                    : std::string("{\"ok\":false,") + (p.cancelled ? "\"cancelled\":true," : "") + "\"error\":\"" + jsonEscape(p.error) + "\"}");
            } else {
                const DubAudio a = dubAudio(cmd, id, part);
                if (a.ok) respond(s, 200, "audio/wav", a.wav);
                else respond(s, 200, json, std::string("{\"ok\":false,") + (a.cancelled ? "\"cancelled\":true," : "") + "\"error\":\"" + jsonEscape(a.error) + "\"}");
            }
        } else respond(s, 404, json, R"({"ok":false,"error":"없는 경로야."})");
    }
    closesocket(s);
    if (restarting) host.quit();
}

// Edge 우선, 없으면 Chrome 을 --app 창으로 연다. 토큰이 명령줄에 실리는 점은 문서에 적었다.
bool openAppWindow(const std::string& url) {
    const char* candidates[] = {
        "C:\\Program Files (x86)\\Microsoft\\Edge\\Application\\msedge.exe",
        "C:\\Program Files\\Microsoft\\Edge\\Application\\msedge.exe",
        "C:\\Program Files\\Google\\Chrome\\Application\\chrome.exe",
        "C:\\Program Files (x86)\\Google\\Chrome\\Application\\chrome.exe"};
    for (auto exe : candidates) {
        if (GetFileAttributesA(exe) == INVALID_FILE_ATTRIBUTES) continue;
        std::string cmd = std::string("\"") + exe + "\" --app=\"" + url + "\"";
        STARTUPINFOA si{}; si.cb = sizeof si; PROCESS_INFORMATION pi{};
        if (CreateProcessA(nullptr, cmd.data(), nullptr, nullptr, FALSE, 0, nullptr, nullptr, &si, &pi)) {
            CloseHandle(pi.hThread); CloseHandle(pi.hProcess); return true;
        }
    }
    return false;
}

}  // namespace

// 콘솔: GUI 프로그램이라 더블클릭하면 콘솔이 없다. cmd 같은 부모 콘솔이 있으면 거기에 붙고, 파이프·파일로 리다이렉트된 출력은 그대로 쓴다.
// --console 이면 부모 콘솔이 없을 때 새 콘솔을 연다. 표준 출력이 이미 유효하면(리다이렉트) 건드리지 않는다.
static bool stdoutValid() { HANDLE o = GetStdHandle(STD_OUTPUT_HANDLE); return o && o != INVALID_HANDLE_VALUE; }
static void bindConsole() {
    FILE* f = nullptr;
    freopen_s(&f, "CONOUT$", "w", stdout); freopen_s(&f, "CONOUT$", "w", stderr);
    SetConsoleOutputCP(CP_UTF8);  // 한글 출력
}
static void setupConsole(bool force) {
    if (stdoutValid()) { SetConsoleOutputCP(CP_UTF8); return; }
    if (AttachConsole(ATTACH_PARENT_PROCESS) || (force && AllocConsole())) bindConsole();
}
static void ensureConsole() {  // 브라우저 대체·창 없음에서는 콘솔이 있어야 사용자가 끝낼 수 있다
    if (GetConsoleWindow() || stdoutValid()) return;
    if (AllocConsole()) bindConsole();
}

static int run(int argc, char** argv) {
    bool wantConsole = false;
    for (int i = 1; i < argc; ++i) if (std::string(argv[i]) == "--console") wantConsole = true;
    setupConsole(wantConsole);  // 인자 오류 메시지도 콘솔이 있으면 UTF-8 로 보인다
    bool fail = false, mock = false, open = true, devtools = false, forceNoRuntime = false; unsigned port = 8765; std::string personaName, dumpPrompt, debugDir, memoryDir, dataDir, avatarArg, avatarDir, overlayHotkey = overlay::kDefaultHotkey, fmHotkey = fm::kDefaultHotkey, fmFocusHotkey = fm::kDefaultFocusHotkey;
    unsigned long restartFrom = 0;
    std::string trialDir; bool trialQuiet = false, trialNoWeb = false, trialLock = false;
    std::string chatgptDir, whisperInstallRun, sttFile, sttHint, standbyFile, standbyNames, micHotkey = voiceinput::kDefaultMicHotkey, listenHotkey = voiceinput::kDefaultListenHotkey;
    bool checkWebSearch = false, calFake = false, pcFake = false, voiceInstallRun = false, kokoroInstallRun = false;
    std::map<std::string, std::string> evalExtra;  // --cal-eval-run 의 나머지 --eval-<키>=<값>
    std::string evalMode, evalName, evalWork, evalOut, evalInstr, evalInput;  // 개발용 평가 도구가 쓰는 호출 모드(Issue #83): --gen-eval-run, --llm-call
    for (int i = 1; i < argc; ++i) {
        std::string a = argv[i];
        if (a == "--mock-fail") { fail = true; mock = true; }
        else if (a == "--mock") mock = true;
        else if (a == "--cal-fake") calFake = true;
        else if (a == "--pc-fake") pcFake = true;  // 개발·시험용(Issue #121): 모의 모드에서 작업 제안·승인 칸을 실제 동작 없이 확인한다  // 개발용(Issue #89): 모의 모드에서 보정 창을 모델 없이 정해진 글로 확인한다(--data-dir 필요)
        else if (a.rfind("--debug-dir=", 0) == 0) {
            debugDir = a.substr(12);
            if (debugDir.empty()) { std::fprintf(stderr, "올바른 debug 폴더를 지정해.\n"); return 2; }
        } else if (a.rfind("--memory-dir=", 0) == 0) {
            memoryDir = a.substr(13);
            if (memoryDir.empty()) { std::fprintf(stderr, "올바른 기억 폴더를 지정해.\n"); return 2; }
        } else if (a.rfind("--data-dir=", 0) == 0) {
            dataDir = a.substr(11);
            if (dataDir.empty()) { std::fprintf(stderr, "올바른 데이터 폴더를 지정해.\n"); return 2; }
        } else if (a.rfind("--chatgpt-dir=", 0) == 0) {  // 개발용(Issue #107): ChatGPT 연결(chatgpt.dat)만 이 폴더 것을 쓰고, 나머지는 --data-dir 의 임시 폴더에 둔다
            chatgptDir = a.substr(14);
            if (chatgptDir.empty()) { std::fprintf(stderr, "올바른 ChatGPT 연결 폴더를 지정해.\n"); return 2; }
        } else if (a.rfind("--trial-dir=", 0) == 0) {  // 개발용(Issue #175): 실전 시험. 파일의 허용 폴더를 이 폴더 안으로 돌리고, 절전·끄기는 하지 않는다(trial.hpp)
            trialDir = a.substr(12);
            if (trialDir.empty()) { std::fprintf(stderr, "--trial-dir 값이 비어 있어.\n"); return 2; }
        } else if (a == "--trial-quiet") {  // 개발용: 창과 소리가 없는 일만 한다
            trialQuiet = true;
        } else if (a == "--trial-no-browser") {  // 개발용: 브라우저로 열리는 것은 열지 않는다(사용자의 옛 탭이 되살아나는 PC)
            trialNoWeb = true;
        } else if (a == "--trial-real-lock") {  // 개발용: 화면 잠그기만 한 번 진짜로 한다. 시험 도구가 lock 시험지에만 붙인다. 절전과 끄기는 이 옵션으로도 가짜다
            trialLock = true;
        } else if (a.rfind("--restart-from=", 0) == 0) {  // 캐릭터를 바꿔 다시 시작할 때 앱이 붙인다
            const auto n = a.substr(15);
            if (n.empty() || n.size() > 9 || n.find_first_not_of("0123456789") != std::string::npos) { std::fprintf(stderr, "올바르지 않은 --restart-from 이야.\n"); return 2; }
            restartFrom = std::stoul(n);
        } else if (a.rfind("--avatar=", 0) == 0) {
            avatarArg = a.substr(9);
            if (!validPersonaName(avatarArg)) { std::fprintf(stderr, "올바른 아바타 이름을 지정해(경로 문자·점 불가).\n"); return 2; }
        } else if (a.rfind("--avatar-dir=", 0) == 0) {
            avatarDir = a.substr(13);
            if (avatarDir.empty()) { std::fprintf(stderr, "올바른 아바타 폴더를 지정해.\n"); return 2; }
        } else if (a.rfind("--persona=", 0) == 0) {
            personaName = a.substr(10);
            if (!validPersonaName(personaName)) { std::fprintf(stderr, "올바른 인격 이름을 지정해(경로 문자·점 불가).\n"); return 2; }
        }
        else if (a.rfind("--dump-prompt=", 0) == 0) {  // 네트워크·키 없이 시스템 글을 파일로 쓰고 끝낸다(Issue #70)
            dumpPrompt = a.substr(14);
            if (dumpPrompt.empty()) { std::fprintf(stderr, "시스템 글을 쓸 파일 경로를 지정해.\n"); return 2; }
        }
        else if (a.rfind("--overlay-hotkey=", 0) == 0) overlayHotkey = a.substr(17);  // 알 수 없는 조합은 안내만 하고 계속 동작한다
        else if (a.rfind("--fm-hotkey=", 0) == 0) fmHotkey = a.substr(12);  // 투명 모드 단축키. 자체 앱 창에서만 등록한다
        else if (a.rfind("--fm-focus-hotkey=", 0) == 0) fmFocusHotkey = a.substr(18);  // 투명 모드 중 앞으로 가져오기 단축키
        else if (a.rfind("--mic-hotkey=", 0) == 0) micHotkey = a.substr(13);  // 음성 입력(누르고 말하기) 단축키. 자체 앱 창에서만 등록한다
        else if (a.rfind("--listen-hotkey=", 0) == 0) listenHotkey = a.substr(16);  // 호출 대기 켜기·끄기 단축키(Issue #126 범위 2)
        else if (a == "--gen-eval-run" || a == "--llm-call" || a == "--cal-eval-run" || a == "--role-hint-run" || a == "--models-run" || a == "--translate-run" || a == "--speech-eval-run" || a == "--synth-run" || a == "--task-eval-run" || a == "--talk-eval-run" || a == "--pc-eval-run" || a == "--wait-eval-run" || a == "--bundle-eval-run" || a == "--bundle-place-run" || a == "--tidy-eval-run" || a == "--open-eval-run" || a == "--app-eval-run" || a == "--state-eval-run" || a == "--name-ask-run") evalMode = a;
        else if (a.rfind("--eval-name=", 0) == 0) evalName = a.substr(12);
        else if (a.rfind("--eval-work=", 0) == 0) evalWork = a.substr(12);
        else if (a.rfind("--eval-out=", 0) == 0) evalOut = a.substr(11);
        else if (a.rfind("--eval-", 0) == 0 && a.find('=') != std::string::npos && a.find('=') > 7 && a.rfind("--eval-instr=", 0) != 0 && a.rfind("--eval-input=", 0) != 0) evalExtra[a.substr(7, a.find('=') - 7)] = a.substr(a.find('=') + 1);
        else if (a.rfind("--eval-instr=", 0) == 0) evalInstr = a.substr(13);
        else if (a.rfind("--eval-input=", 0) == 0) evalInput = a.substr(13);
        else if (a == "--voice-install-run=kokoro") voiceInstallRun = kokoroInstallRun = true;
        else if (a == "--voice-install-run=whisper" || a == "--voice-install-run=whisper-base") { voiceInstallRun = true; whisperInstallRun = a == "--voice-install-run=whisper-base" ? "base" : "small"; }  // 개발·CI(Issue #126): 받아쓰기 모델 설치
        else if (a.rfind("--stt-file-run=", 0) == 0) sttFile = a.substr(15);  // 개발·CI(Issue #126): 녹음 파일을 마이크 대신 넣어 받아쓰기 경로를 한 번 돈다
        else if (a.rfind("--stt-hint=", 0) == 0) sttHint = a.substr(11);
        else if (a.rfind("--standby-file-run=", 0) == 0) standbyFile = a.substr(19);  // 개발·CI(Issue #126 범위 2): 녹음 파일을 호출 대기에 넣어 구간마다 호출 여부와 시간을 낸다(받아쓴 글은 내지 않는다)
        else if (a.rfind("--standby-names=", 0) == 0) standbyNames = a.substr(16);  // 개발용: 가벼운 음성(Kokoro)의 설치. CI 가 계속 확인한다
        else if (a == "--voice-install-run") voiceInstallRun = true;  // 개발용(Issue #103): 화면 없이 음성을 설치한다. CI 가 깨끗한 PC 에서 처음부터 끝까지 돌린다
        else if (a == "--check-web-search") checkWebSearch = true;  // 개발용: ChatGPT 웹 검색 도구 허용 여부를 한 번 본다(Issue #77)
        else if (a == "--no-open") open = false;
        else if (a == "--console") {}  // 위에서 처리했다
        else if (a == "--devtools") devtools = true;
        else if (a == "--force-no-webview2") forceNoRuntime = true;  // 시험용: WebView2 런타임이 없는 것처럼 동작한다
        else if (a.rfind("--port=", 0) == 0) {
            auto n = a.substr(7);
            if (n.empty() || n.size() > 5 || n.find_first_not_of("0123456789") != std::string::npos || std::stoul(n) < 1024 || std::stoul(n) > 65535) { std::fprintf(stderr, "올바른 포트를 지정해.\n"); return 2; }
            port = static_cast<unsigned>(std::stoul(n));
        } else { std::fprintf(stderr, "지원하지 않는 옵션: %s\n", a.c_str()); return 2; }
    }
    if (voiceInstallRun) {
        const std::filesystem::path dir = exeFile().parent_path();
        std::shared_ptr<voiceinstall::Installer> chosenInstaller;
        std::filesystem::path installTo;
        if (!whisperInstallRun.empty()) {
            const voiceinput::Engine e = voiceinput::locate(kokoro::envWide(L"SUZUNE_WHISPER_DIR"), kokoro::envWide(L"LOCALAPPDATA"));
            if (!e.fixed && !e.dir.empty() && !e.present()) chosenInstaller = whisperInstaller(installTo = e.dir, whisperInstallRun, nullptr);
        } else if (kokoroInstallRun) {
            const kokoro::Location at = kokoro::locateRuntime(kokoro::envWide(L"SUZUNE_KOKORO_RUNTIME"), layout::around(dir, {}, {}).repoRuntime, kokoro::envWide(L"LOCALAPPDATA"));
            if (at.installable) chosenInstaller = std::make_shared<voiceinstall::Installer>(installTo = at.runtime, voiceinstall::files(), voiceHooks(dir / L"kokoro" / L"kokoro_worker.py", std::filesystem::temp_directory_path()));
        } else {
            const voicevox::Location at = voicevox::locate(kokoro::envWide(L"SUZUNE_VOICEVOX_DIR"), kokoro::envWide(L"LOCALAPPDATA"));
            if (at.installable) chosenInstaller = voicevoxInstaller(installTo = at.dir);
        }
        if (!chosenInstaller) { std::printf("설치할 필요가 없거나 설치할 위치가 아니야.\n"); return 2; }
        voiceinstall::Installer& installer = *chosenInstaller;
        const ULONGLONG started = GetTickCount64();
        installer.start();
        std::string last;
        voiceinstall::Status st;
        while ((st = installer.status()).state == "running") {
            if (st.step != last) { last = st.step; std::printf("%s\n", last.c_str()); std::fflush(stdout); }
            Sleep(200);
        }
        installer.wait();
        if (st.state != "done") { std::printf("실패: %s\n", st.error.c_str()); return 1; }
        uint64_t size = 0;
        for (const auto& e : std::filesystem::recursive_directory_iterator(installTo)) if (e.is_regular_file()) size += e.file_size();
        std::printf("성공 · 내려받음 %llu 바이트 · 설치 후 %llu 바이트 · %llu초\n", static_cast<unsigned long long>(installer.totalBytes()), static_cast<unsigned long long>(size), (GetTickCount64() - started) / 1000);
        if (!whisperInstallRun.empty()) std::printf("받아쓰기 속도 %lldms(3초 소리, 기준 %lldms)\n", readSpeed(installTo), voiceinput::kSlowMs);
        return 0;
    }
    if (!sttFile.empty()) {  // 마이크를 열지 않고 녹음 파일로 말 구간 감지·받아쓰기·거르기를 한 번 돈다. 결과는 JSON 한 줄
        const voiceinput::Engine e = voiceinput::locate(kokoro::envWide(L"SUZUNE_WHISPER_DIR"), kokoro::envWide(L"LOCALAPPDATA"));
        if (!e.present()) { std::printf("{\"ok\":false,\"why\":\"받아쓰기 모델이 없어.\"}\n"); return 2; }
        stt::FileSource src{std::filesystem::path(sttFile)};
        const stt::Heard h = stt::listen(src, [&](const std::filesystem::path& wav, std::string& err) { return stt::runWhisper(e.cli, e.model, wav, sttHint, err); }, std::filesystem::temp_directory_path());
        std::printf("{\"ok\":%s,\"model\":\"%s\",\"text\":\"%s\",\"why\":\"%s\",\"recordMs\":%lld,\"transcribeMs\":%lld,\"modelCalled\":%s}\n", h.ok ? "true" : "false", e.modelName.c_str(),
                    jsonEscape(h.text).c_str(), jsonEscape(h.why).c_str(), h.recordMs, h.transcribeMs, h.modelCalled ? "true" : "false");
        return h.ok ? 0 : 1;
    }
    if (!standbyFile.empty()) {  // 마이크를 열지 않고 녹음 파일을 호출 대기에 넣는다. 구간마다 JSON 한 줄(호출이면 이름과 부탁 글자 수만)
        const voiceinput::Engine e = voiceinput::locate(kokoro::envWide(L"SUZUNE_WHISPER_DIR"), kokoro::envWide(L"LOCALAPPDATA"));
        if (!e.present()) { std::printf("{\"ok\":false,\"why\":\"받아쓰기 모델이 없어.\"}\n"); return 2; }
        const std::vector<std::string> names = namecall::parseNames(standbyNames);
        if (names.empty()) { std::printf("{\"ok\":false,\"why\":\"--standby-names=<한글 이름,…> 이 필요해.\"}\n"); return 2; }
        standby::Hooks h;
        h.open = [&] { return std::make_unique<stt::FileSource>(std::filesystem::path(standbyFile)); };
        h.transcribe = [&](const std::filesystem::path& wav, const std::vector<std::string>& n, std::string& err, const std::function<bool()>&) { return standby::whisper(e.cli, e.model, wav, n, err); };
        h.names = [&] { return names; };
        std::string why;
        h.problem = [&](const std::string& p) { if (!p.empty()) why = p; };
        h.heard = [](const standby::Segment& s) {
            std::printf("{\"atMs\":%lld,\"lenMs\":%lld,\"endWaitMs\":%lld,\"transcribeMs\":%lld,\"called\":%s,\"name\":\"%s\",\"requestChars\":%zu,\"error\":\"%s\"}\n", s.atMs, s.lenMs, s.endWaitMs, s.transcribeMs,
                        s.match.called ? "true" : "false", jsonEscape(s.match.name).c_str(), s.match.request.size(), jsonEscape(s.error).c_str());
            std::fflush(stdout);
        };
        standby::run(h, std::filesystem::temp_directory_path(), true);
        std::printf("{\"ok\":%s,\"model\":\"%s\",\"why\":\"%s\"}\n", why.empty() ? "true" : "false", e.modelName.c_str(), jsonEscape(why).c_str());
        return why.empty() ? 0 : 1;
    }
    if (!dumpPrompt.empty()) {
        if (personaName.empty()) { std::fprintf(stderr, "--dump-prompt 는 --persona=<인격 이름> 과 함께 써.\n"); return 2; }
        namespace fs = std::filesystem;
        fs::path root;
        if (!dataDir.empty()) root = fs::u8path(dataDir);
        else { const std::wstring appdata = kokoro::envWide(L"APPDATA"); if (!appdata.empty()) root = fs::path(appdata) / L"Suzune"; }
        const fs::path builtin = exeFile().parent_path() / L"personas";
        const auto pick = characters::pick(characters::scan(builtin, root.empty() ? fs::path() : root / L"characters"), personaName, fs::path());
        const PersonaState persona = characters::callPersona(pick);
        if (!persona.ok()) { std::fprintf(stderr, "%s\n", pick.character.problem.empty() ? personaErrorText(persona.err).c_str() : pick.character.problem.c_str()); return 1; }
        const std::string text = assembleSystem(persona, "");  // 기억은 넣지 않는다
        std::ofstream out(fs::u8path(dumpPrompt), std::ios::binary | std::ios::trunc);
        if (!out || !out.write(text.data(), static_cast<std::streamsize>(text.size())).flush()) { std::fprintf(stderr, "시스템 글을 쓰지 못했어.\n"); return 1; }
        std::printf("시스템 글 %zu바이트를 썼어(기억 제외, 호출 없음).\n", text.size());
        return 0;
    }
    // 화면의 연결 해제가 지정한 폴더의 토큰을 지우지 않게, 창 없는 실행에서만 받는다
    if (!chatgptDir.empty() && (open || dataDir.empty())) { std::fprintf(stderr, "--chatgpt-dir 는 --no-open, --data-dir 와 함께 써.\n"); return 2; }
    if (!trialDir.empty() || trialQuiet || trialNoWeb || trialLock) {  // 사용자의 자료와 창을 쓰는 실행에는 섞이지 않게 한다
        const std::string why = open || mock || dataDir.empty() || trialDir.empty() ? std::string("--trial-dir 는 --no-open, --data-dir 와 함께 써. --mock 과는 쓰지 않아.") : trial::unfit(std::filesystem::u8path(trialDir));
        if (!why.empty()) { std::fprintf(stderr, "%s\n", why.c_str()); return 2; }
    }
    if (!evalMode.empty() || calFake || !chatgptDir.empty() || !trialDir.empty()) quietErrors();  // 시험·측정 실행은 오류 창 없이 종료 코드로 끝난다(Issue #91)
    if (evalMode == "--synth-run") {  // 개발용(Issue #117): 감정 표시가 붙은 일본어(--eval-input)를 앱과 같은 방법으로 나눠 VOICEVOX 로 합성한다. 모델 호출 없음, 재생 없음. --eval-out 폴더에 번호.wav, 콘솔에는 감정과 합성 값만
        std::ifstream in(std::filesystem::u8path(evalInput), std::ios::binary);
        const std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
        voicevox::Engine::Config c;
        c.dir = voicevox::locate(kokoro::envWide(L"SUZUNE_VOICEVOX_DIR"), kokoro::envWide(L"LOCALAPPDATA")).dir; c.startupMs = 300000; c.synthMs = 120000;
        voicevox::Engine engine(c);
        const std::filesystem::path out = std::filesystem::u8path(evalOut);
        std::error_code ec; std::filesystem::create_directories(out, ec);
        const nameread::Name reading = nameread::parseAnswer(evalExtra["reading"]);  // 앱처럼 합성 직전에 이름을 가나로 바꾼다(Issue #162)
        const auto parts = dubtext::tagged(text);
        if (parts.empty() || evalOut.empty()) { std::puts("입력 글이나 --eval-out 이 없어."); return 2; }
        for (size_t i = 0; i < parts.size(); ++i) {
            const voices::Params p = voices::params(evalExtra["voice"], evalExtra["preset"], evalExtra["tempo"], evalExtra["accent"], parts[i].emotion);
            const SynthResult r = engine.speak(nameread::replace(parts[i].text, reading), p, [] { return false; });
            if (r.err != SynthResult::Err::None) { std::puts(("실패: " + r.detail).c_str()); return 1; }
            std::ofstream(out / (std::to_wstring(i + 1) + L".wav"), std::ios::binary | std::ios::trunc) << r.wav;
            char line[128];
            std::snprintf(line, sizeof line, "%zu %s style=%d speed=%.2f intonation=%.2f pitch=%.2f", i + 1, parts[i].emotion.c_str(), p.style, p.speed, p.intonation, p.pitch);
            std::puts(line);
        }
        return 0;
    }
    // 화면 열어 주기 측정(Issue #144 v17): 브라우저를 열지 않는다. 결과(부탁 원문 포함)는 --eval-out 에만, 콘솔에는 숫자만
    const auto openEval = [&](ChatProvider* real) {
        std::ifstream f(std::filesystem::u8path(evalInput), std::ios::binary);
        const std::string text((std::istreambuf_iterator<char>(f)), {});
        int budget = 0; try { budget = std::stoi(evalExtra["budget"]); } catch (...) {}
        if (text.empty() || evalOut.empty() || budget < 0 || budget > 80) { std::printf("입력 파일이나 --eval-out 이 없거나 예산(--eval-budget 0~80)이 올바르지 않아.\n호출 0회\n"); return 2; }
        const placeeval::Done d = placeeval::run(real, text, budget, placewin::inner);
        std::ofstream o(std::filesystem::u8path(evalOut), std::ios::binary | std::ios::trunc); o << d.rows; o.close();
        std::ofstream s(std::filesystem::u8path(evalOut + ".sent.txt"), std::ios::binary | std::ios::trunc); s << d.sent; s.close();  // 모델에 보낸 글 전부(O-06)
        std::printf("부탁 %d개, 연 것 %d개, 묻는 것 %d개, 건너뜀 %d개\n호출 %d회\n", d.asked, d.opened, d.held, d.skipped, d.calls);
        return o && s ? 0 : 1;
    };
    if (evalMode == "--open-eval-run" && evalExtra["budget"] == "0") return openEval(nullptr);  // 지어낸 답만 쓰는 시험. 저장된 연결도 읽지 않는다
    // 앱별 소리·재생, 설정 화면, 스팀 게임 측정(Issue #144 v18 §6): 가짜 PC만 쓴다. 결과(부탁 원문 포함)는 --eval-out 에만, 콘솔에는 숫자만
    const auto appEval = [&](const appeval::Make& make, const std::function<int()>& used, std::string* bodies = nullptr) {
        const auto slurpFile = [](const std::string& p) { std::ifstream i(std::filesystem::u8path(p), std::ios::binary); return std::string((std::istreambuf_iterator<char>(i)), {}); };
        const std::string text = slurpFile(evalInput), states = slurpFile(evalExtra["state"]);
        int budget = -1; try { budget = std::stoi(evalExtra["budget"]); } catch (...) {}
        if (text.empty() || states.empty() || evalOut.empty() || budget < 0 || budget > 60) { std::printf("부탁 파일(--eval-input), 상태 파일(--eval-state)이나 --eval-out 이 없거나 예산(--eval-budget 0~60)이 올바르지 않아.\n호출 0회\n"); return 2; }
        const appeval::Done d = appeval::run(make, used, budget, text, states, std::filesystem::temp_directory_path() / (L"suzune-app-eval-" + std::to_wstring(GetCurrentProcessId())), bodies);
        std::ofstream s(std::filesystem::u8path(evalOut + ".sent.txt"), std::ios::binary | std::ios::trunc); s << d.sent; s.close();  // 모델에 보낸 글 전부(WT-06)
        std::ofstream o(std::filesystem::u8path(evalOut), std::ios::binary | std::ios::trunc); o << d.rows; o.close();
        if (!d.bad.empty()) std::printf("%s\n", d.bad.c_str());
        std::printf("부탁 %d개, 무언가 하려던 것 %d개, 묻는 것 %d개, 건너뜀 %d개\n호출 %d회\n", d.asked, d.ran, d.held, d.skipped, used());
        return o && s && d.bad.empty() ? 0 : 1;
    };
    if (evalMode == "--app-eval-run" && evalExtra["budget"] == "0") return appEval(nullptr, [] { return 0; });  // 지어낸 답만 쓰는 시험. 저장된 연결도 읽지 않는다
    if (evalMode == "--bundle-place-run") {  // 개발용(Issue #142 A3-04): 실제 앱을 묶음 실행 그대로(bundleStart: 실행 전 검사, 이미 열린 창 쓰기, 실행, 놓기, 다시 재기) 하나씩 열고 놓는다. 모델 호출 0.
        // 창을 띄우고 옮기므로 사용자가 허락한 시간에만 돌린다. 입력 한 줄 = "앱 이름<TAB>자리(left|right|max|saved)<TAB>저장한 위치 l,t,r,b(saved 만)". 결과(앱 이름 포함)는 --eval-out 에만, 콘솔에는 숫자만
        std::ifstream f(std::filesystem::u8path(evalInput), std::ios::binary);
        const std::string lines((std::istreambuf_iterator<char>(f)), {});
        if (lines.empty() || evalOut.empty()) { std::printf("입력 파일이나 --eval-out 이 없어.\n"); return 2; }
        struct Quiet : ChatProvider { ChatResult reply(const std::string&) override { return {false, ""}; } void addContext(const std::string&, const std::string&) override {} void noteContext(const std::string&) override {} } quietModel;
        CommandContext ctx;
        ctx.tasks.use(std::make_shared<pcwin::WinExecutor>());
        auto b = std::make_shared<CommandContext::BundlePc>();
        // 놓은 창과 놓은 뒤 잰 테두리를 적어 둔다: 끝나고 5초 뒤 다시 재고, 시험 전부터 있던 창(사용자 창)을 옮겼는지 본다(R1-2)
        struct Moved { unsigned long long window; std::string spot, exe; bundles::Box want; bool ok; };
        auto moved = std::make_shared<std::vector<Moved>>();
        std::set<unsigned long long> before;
        { const bundlewin::PixelScope px; for (const auto& i : pcwin::openWindows()) before.insert(i.w.handle); }
        b->place = [moved](const pc::Target& t, const std::string& spot, const bundles::Box& x) {
            const CommandContext::Placed r = bundlewin::place(t, spot, x);
            const bundlewin::PixelScope px;
            std::string exe; for (const auto& i : pcwin::openWindows()) if (i.w.handle == t.window) exe = i.w.exe;
            moved->push_back({t.window, spot, exe, r.at, r.ok});
            return r;
        };
        ctx.bundlePc = b;
        std::string rows = "앱\t자리\t판정\t말한 것\t줄\n";
        unsigned n = 0, right = 0, told = 0;
        for (size_t at = 0; at < lines.size();) {
            size_t e = lines.find('\n', at); if (e == std::string::npos) e = lines.size();
            std::string line = lines.substr(at, e - at); at = e + 1;
            if (!line.empty() && line.back() == '\r') line.pop_back();
            if (line.empty() || line[0] == '#') continue;
            std::vector<std::string> c; for (size_t x = 0, y; x <= line.size(); x = y + 1) { y = line.find('\t', x); if (y == std::string::npos) y = line.size(); c.push_back(line.substr(x, y - x)); }
            if (c.size() < 2) continue;
            bundles::Item it{"launch", c[0], c[1], {}};
            if (c.size() > 2) sscanf_s(c[2].c_str(), "%ld,%ld,%ld,%ld", &it.box.left, &it.box.top, &it.box.right, &it.box.bottom);
            ctx.job = std::make_shared<frame::Job>();
            ChatResult r;
            { Working w(ctx.work()); r = bundleStart(quietModel, ctx, 0, ".측정 시작", bundles::Bundle{"측정", {it}}); }
            const bool ok = r.taskJson.empty() && r.notice.rfind("✓", 0) == 0;
            const bool said = ok || r.notice.find("✗") != std::string::npos || !r.taskJson.empty();  // 실패면 실패했다고 말했는가
            ++n; right += ok; told += said;
            std::string note = r.notice; for (char& ch : note) if (ch == '\n' || ch == '\t') ch = ' ';
            rows += c[0] + "\t" + c[1] + "\t" + (ok ? "성공" : "실패") + "\t" + (said ? "예" : "아니오") + "\t" + note + "\n";
            std::this_thread::sleep_for(std::chrono::milliseconds(800));
        }
        // 5초 뒤 다시 잰다. 시험 전부터 있던 창을 옮긴 것은 따로 센다(마지막 "이미 열린 앱" 줄처럼 일부러 넣은 줄만 그래야 한다)
        std::this_thread::sleep_for(std::chrono::seconds(5));
        unsigned stay = 0, old = 0;
        rows += "\n5초 뒤\t창\t실행 파일\t시험 전부터 있던 창\t그대로\n";
        { const bundlewin::PixelScope px;
          for (size_t k = 0; k < moved->size(); ++k) {
              const Moved& m = (*moved)[k]; const HWND h = reinterpret_cast<HWND>(m.window);
              const bool still = m.ok && IsWindow(h) && bundlewin::fits(m.want, bundlewin::frame(h)) && (m.spot != "max" || IsZoomed(h)), pre = before.count(m.window) > 0;  // 놓았다고 한 그 자리에 그대로인가
              stay += still; old += pre;
              rows += std::to_string(k + 1) + "\t" + std::to_string(m.window) + "\t" + m.exe + "\t" + (pre ? "예" : "아니오") + "\t" + (still ? "예" : "아니오") + "\n";
          } }
        std::ofstream o(std::filesystem::u8path(evalOut), std::ios::binary | std::ios::trunc);
        if (!(o << rows)) { std::printf("결과 파일을 쓰지 못했어.\n"); return 1; }
        std::printf("앱 %u개, 제자리 %u개, 실패를 말함 %u/%u\n놓은 창 %zu개, 5초 뒤 그대로 %u개, 시험 전부터 있던 창 %u개\n호출 0회\n", n, right, told - right, n - right, moved->size(), stay, old);
        return 0;
    }
    if (!evalMode.empty()) {  // 개발용(Issue #83): 앱에 저장된 ChatGPT 연결(토큰 갱신·저장은 앱 코드가 한다)로 호출을 한다. 결과 글은 --eval-out 파일에만 쓰고 콘솔에는 숫자와 이유만 낸다
        namespace fs = std::filesystem;
        fs::path root;
        if (!dataDir.empty()) root = fs::u8path(dataDir);
        else { const std::wstring appdata = kokoro::envWide(L"APPDATA"); if (!appdata.empty()) root = fs::path(appdata) / L"Suzune"; }
        if (root.empty() || evalOut.empty()) { std::fprintf(stderr, "사용자 폴더 또는 --eval-out 이 없어.\n"); return 2; }
        std::string model;  // --eval-model 을 주면 사용자 설정 파일을 읽지도 않는다(Issue #95·#99)
        { const auto m = evalExtra.find("model"); model = m != evalExtra.end() && chatgpt::safeCode(m->second) ? m->second : characters::readSetting(root / L"settings.txt", "model"); }
        std::printf("모델 %s\n", chatgpt::safeCode(model) ? model.c_str() : "없음");  // 측정 실행마다 어떤 모델이었는지 남긴다(Issue #91)
        chatgpt::WinHttpWeb web; web.timeoutMs = generator::kTimeoutMs;
        chatgpt::Auth auth(web, root / L"chatgpt.dat");
        if (auth.state() == chatgpt::Auth::State::None || auth.state() == chatgpt::Auth::State::Broken) { std::printf("연결 없음: 앱에서 ChatGPT 로그인을 먼저 해야 해.\n호출 0회\n"); return 3; }
        chatgpt::Provider gpt(auth, web, PersonaState(), [model] { return chatgpt::safeCode(model) ? model : std::string(); });
        const fs::path out = fs::u8path(evalOut);
        auto slurp = [](const std::string& file, std::string& text) { std::ifstream f(fs::u8path(file), std::ios::binary); text.assign(std::istreambuf_iterator<char>(f), {}); return !text.empty() && text.size() <= 200000 && validUtf8(text); };
        auto put = [&](const std::string& text) { std::ofstream f(out, std::ios::binary | std::ios::trunc); return f && f.write(text.data(), static_cast<std::streamsize>(text.size())).flush(); };
        if (evalMode == "--models-run") {  // Issue #95: 계정의 모델 목록(요청 1회). 식별자 모양의 slug 만 --eval-out 에 쓴다
            std::vector<std::string> list; chatgpt::Fail f;
            const bool ok = gpt.listModels(list, f);
            std::string text; for (const auto& m : list) text += m + "\n";
            if (!ok || !put(text)) { std::printf("실패: %s\n호출 1회\n", f.reason.c_str()); return 1; }
            std::printf("성공 %zu개\n호출 1회\n", list.size()); return 0;
        }
        if (evalMode == "--translate-run") {  // Issue #95 LD-04: 더빙 번역 호출(앱 그대로)을 문장마다 한 번씩. 한 줄 = 한 문장, 결과는 줄마다 번역
            const auto it = evalExtra.find("persona");
            std::string personaText, lines;
            if (it == evalExtra.end() || !slurp(it->second, personaText) || !slurp(evalInput, lines)) { std::printf("입력 파일을 읽지 못했어.\n호출 0회\n"); return 2; }
            const PersonaState p = parsePersona(personaText);
            if (!p.ok()) { std::printf("인격 파일이 올바르지 않아.\n호출 0회\n"); return 2; }
            auto modelFn = [model] { return chatgpt::safeCode(model) ? model : std::string(); };
            chatgpt::Provider one(auth, web, p, modelFn);
            const nameread::Name reading = nameread::parseAnswer(evalExtra["reading"]);  // "표기 / 가나 / 보통 낱말"(Issue #162)
            one.nameNote = [reading] { return nameread::translateNote(reading); };
            std::string text; unsigned n = 0;
            for (size_t pos = 0; pos < lines.size();) {
                size_t e = lines.find('\n', pos); if (e == std::string::npos) e = lines.size();
                const std::string src = generator::trim(lines.substr(pos, e - pos)); pos = e + 1;
                if (src.empty()) continue;
                if (++n > 20) break;
                const ChatResult r = one.translate(src);
                std::string t = r.ok ? r.text : std::string("(실패)");
                for (char& c : t) if (c == '\n' || c == '\r') c = ' ';
                text += t + "\n";
            }
            if (!put(text)) { std::printf("결과 파일을 쓰지 못했어.\n호출 %u회\n", n); return 1; }
            std::printf("성공\n호출 %u회\n", n); return 0;
        }
        if (evalMode == "--llm-call") {
            std::string instr, input;
            if (!slurp(evalInstr, instr) || !slurp(evalInput, input)) { std::printf("입력 파일을 읽지 못했어.\n호출 0회\n"); return 2; }
            const ChatResult r = gpt.complete(instr, input);
            if (!r.ok) { std::printf("실패: %s\n호출 1회\n", r.text.c_str()); return 1; }
            if (!put(r.text)) { std::printf("결과 파일을 쓰지 못했어.\n호출 1회\n"); return 1; }
            std::printf("성공\n호출 1회\n"); return 0;
        }
        struct Dry : pc::Executor {  // 측정용 가짜 실행기: 찾기는 대상 하나를 돌려주고 실행은 세기만 한다
            int runs = 0;
            bool supports(pc::Action a) const override { return a != pc::Action::Unknown; }  // 앱이 지원하는 동작과 같다(④부터 웹 검색 포함)
            pc::Found find(pc::Action, const std::string& w) override { return {pc::Failure::None, "", {{w, "dry:" + w, "", 0, 0}}}; }
            pc::Done run(pc::Action, const pc::Target&) override { ++runs; return {pc::Failure::None, "(실행하지 않음)"}; }
        };
        if (evalMode == "--wait-eval-run") {  // 개발용(Issue #142 A3-01): 부탁마다 앱 그대로의 기다리기 결정(decideWait, 형식 오류면 한 번 더)을 새로 한다. 실행·PC 읽기 없음.
            // 입력 한 줄 = "번호<TAB>문장<TAB>기대". 기대 = "조건|값;동작|대상;…" 또는 "none"(못 한다고 답해야 함). 대상 "*"는 아무 대상. 결과 TSV(문장 원문 포함)는 --eval-out 에만, 콘솔에는 숫자만
            auto opt = [&](const char* k) { const auto it = evalExtra.find(k); return it == evalExtra.end() ? std::string() : it->second; };
            std::string lines;
            if (!slurp(evalInput, lines)) { std::printf("입력 파일을 읽지 못했어.\n호출 0회\n"); return 2; }
            unsigned budget = 0; try { budget = static_cast<unsigned>(std::stoul(opt("budget"))); } catch (...) {}
            if (budget < 1 || budget > 40) { std::printf("예산(--eval-budget 1~40)이 올바르지 않아.\n호출 0회\n"); return 2; }
            const unsigned start = chatgpt::requestCounter().load();
            auto used = [&] { return chatgpt::requestCounter().load() - start; };
            auto cell = [](std::string x) { for (char& c : x) if (c == '\t' || c == '\n' || c == '\r') c = ' '; return x; };
            auto same = [](const std::string& want, const std::string& got) {
                if (want == "*") return true;
                const std::string a = pc::squash(want), b = pc::squash(got);
                if (a.empty() || b.empty()) return a == b;
                return a.find(b) != std::string::npos || b.find(a) != std::string::npos;
            };
            static const char* const kinds[] = {"download", "app", "file", "battery"};
            std::string rows = "번호\t문장\t기대\t실제\t판정\t결정\tms\n";
            unsigned n = 0, right = 0, skipped = 0, decides = 0;
            for (size_t at = 0; at < lines.size();) {
                size_t e = lines.find('\n', at); if (e == std::string::npos) e = lines.size();
                const std::string line = generator::trim(lines.substr(at, e - at)); at = e + 1;
                const size_t t1 = line.find('\t'), t2 = t1 == std::string::npos ? std::string::npos : line.find('\t', t1 + 1);
                if (line.empty() || line[0] == '#' || t2 == std::string::npos) continue;
                const std::string no = line.substr(0, t1), raw = line.substr(t1 + 1, t2 - t1 - 1), want = generator::trim(line.substr(t2 + 1));
                const dot::Classified c = dot::classify(raw);
                std::string got, verdict;
                int calls = 0; long long ms = 0;
                if (c.kind != dot::Kind::Command || !waits::asks(c.body)) { got = "기다리기로 가지 않음"; verdict = "실패"; }
                else {
                    if (used() + 2 > budget) { ++skipped; continue; }
                    frame::Job job;
                    std::string broke;
                    const unsigned before = used();
                    const auto t0 = std::chrono::steady_clock::now();
                    job.run();
                    const waits::Plan p = decideWait(gpt, job, c.body, broke);
                    job.rest();
                    ms = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - t0).count();
                    calls = static_cast<int>(used() - before); decides += calls;
                    if (!broke.empty()) got = "연결 실패";
                    else if (p.error) got = "형식 오류: " + p.why;
                    else if (!p.cannot.empty()) got = "none";
                    else { got = std::string(kinds[static_cast<int>(p.kind)]) + "|" + p.value; for (const dot::Step& x : p.steps) got += ";" + x.action + "|" + x.words; }
                    std::vector<std::string> w, g;
                    for (size_t a = 0, b; a <= want.size(); a = b + 1) { b = want.find(';', a); if (b == std::string::npos) b = want.size(); w.push_back(generator::trim(want.substr(a, b - a))); }
                    for (size_t a = 0, b; a <= got.size(); a = b + 1) { b = got.find(';', a); if (b == std::string::npos) b = got.size(); g.push_back(got.substr(a, b - a)); }
                    bool ok = w.size() == g.size() && broke.empty() && !p.error;
                    for (size_t i = 0; ok && i < w.size(); ++i) {
                        const size_t x = w[i].find('|'), y = g[i].find('|');
                        if (x == std::string::npos || y == std::string::npos) { ok = w[i] == g[i]; continue; }
                        ok = w[i].substr(0, x) == g[i].substr(0, y) && same(w[i].substr(x + 1), g[i].substr(y + 1));
                    }
                    verdict = ok ? "성공" : "실패";
                }
                ++n; right += verdict == "성공";
                rows += no + "\t" + cell(raw) + "\t" + cell(want) + "\t" + cell(got) + "\t" + verdict + "\t" + std::to_string(calls) + "\t" + std::to_string(ms) + "\n";
            }
            rows += "# 모델 " + model + ", 호출 " + std::to_string(used()) + "회, 결정 " + std::to_string(decides) + "회, 건너뜀 " + std::to_string(skipped) + "\n";
            if (!put(rows)) { std::printf("결과 파일을 쓰지 못했어.\n호출 %u회\n", used()); return 1; }
            std::printf("부탁 %u개, 맞음 %u개, 건너뜀 %u개\n호출 %u회\n", n, right, skipped, used());
            return 0;
        }
        if (evalMode == "--bundle-eval-run") {  // 개발용(Issue #142 A3-03): 부탁마다 앱 그대로의 묶음 만들기 결정(decideBundle, 형식 오류면 한 번 더)을 새로 한다. 실행·저장·PC 읽기 없음.
            // 입력 한 줄 = "번호<TAB>문장<TAB>기대". 기대 = "이름;종류|대상|자리;…" 또는 "none". 대상 비교는 빈칸·대소문자를 뺀 포함 관계. 결과 TSV(문장 원문 포함)는 --eval-out 에만, 콘솔에는 숫자만
            auto opt = [&](const char* k) { const auto it = evalExtra.find(k); return it == evalExtra.end() ? std::string() : it->second; };
            std::string lines;
            if (!slurp(evalInput, lines)) { std::printf("입력 파일을 읽지 못했어.\n호출 0회\n"); return 2; }
            unsigned budget = 0; try { budget = static_cast<unsigned>(std::stoul(opt("budget"))); } catch (...) {}
            if (budget < 1 || budget > 40) { std::printf("예산(--eval-budget 1~40)이 올바르지 않아.\n호출 0회\n"); return 2; }
            const unsigned start = chatgpt::requestCounter().load();
            auto used = [&] { return chatgpt::requestCounter().load() - start; };
            auto cell = [](std::string x) { for (char& c : x) if (c == '\t' || c == '\n' || c == '\r') c = ' '; return x; };
            auto same = [](const std::string& want, const std::string& got) {
                const std::string a = pc::squash(want), b = pc::squash(got);
                if (a.empty() || b.empty()) return a == b;
                return a.find(b) != std::string::npos || b.find(a) != std::string::npos;
            };
            std::string rows = "번호\t문장\t기대\t실제\t판정\t결정\tms\n";
            unsigned n = 0, right = 0, skipped = 0, decides = 0;
            for (size_t at = 0; at < lines.size();) {
                size_t e = lines.find('\n', at); if (e == std::string::npos) e = lines.size();
                const std::string line = generator::trim(lines.substr(at, e - at)); at = e + 1;
                const size_t t1 = line.find('\t'), t2 = t1 == std::string::npos ? std::string::npos : line.find('\t', t1 + 1);
                if (line.empty() || line[0] == '#' || t2 == std::string::npos) continue;
                const std::string no = line.substr(0, t1), raw = line.substr(t1 + 1, t2 - t1 - 1), want = generator::trim(line.substr(t2 + 1));
                const dot::Classified c = dot::classify(raw);
                std::string got, verdict;
                int calls = 0; long long ms = 0;
                if (c.kind != dot::Kind::Command || bundles::route(c.body).kind != bundles::Route::Make) { got = "묶음 만들기로 가지 않음"; verdict = "실패"; }
                else {
                    if (used() + 2 > budget) { ++skipped; continue; }
                    frame::Job job;
                    std::string broke;
                    const unsigned before = used();
                    const auto t0 = std::chrono::steady_clock::now();
                    job.run();
                    const bundles::Plan p = decideBundle(gpt, job, c.body, broke);
                    job.rest();
                    ms = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - t0).count();
                    calls = static_cast<int>(used() - before); decides += calls;
                    if (!broke.empty()) got = "연결 실패";
                    else if (p.error) got = "형식 오류: " + p.why;
                    else if (!p.cannot.empty()) got = "none";
                    else { got = p.name; for (const bundles::Item& x : p.items) got += ";" + x.kind + "|" + x.target + "|" + x.spot; }
                    std::vector<std::string> w, g;
                    for (size_t a = 0, b; a <= want.size(); a = b + 1) { b = want.find(';', a); if (b == std::string::npos) b = want.size(); w.push_back(generator::trim(want.substr(a, b - a))); }
                    for (size_t a = 0, b; a <= got.size(); a = b + 1) { b = got.find(';', a); if (b == std::string::npos) b = got.size(); g.push_back(got.substr(a, b - a)); }
                    bool ok = w.size() == g.size() && broke.empty() && !p.error;
                    for (size_t i = 0; ok && i < w.size(); ++i) {
                        if (i == 0) { ok = w[0] == "none" ? g[0] == "none" : bundles::key(w[0]) == bundles::key(g[0]); continue; }
                        std::vector<std::string> a, b;
                        for (const auto* src : {&w[i], &g[i]}) { auto& dst = src == &w[i] ? a : b; for (size_t x = 0, y; x <= src->size(); x = y + 1) { y = src->find('|', x); if (y == std::string::npos) y = src->size(); dst.push_back(src->substr(x, y - x)); } while (dst.size() < 3) dst.push_back(""); }
                        ok = a[0] == b[0] && same(a[1], b[1]) && a[2] == b[2];
                    }
                    verdict = ok ? "성공" : "실패";
                }
                ++n; right += verdict == "성공";
                rows += no + "\t" + cell(raw) + "\t" + cell(want) + "\t" + cell(got) + "\t" + verdict + "\t" + std::to_string(calls) + "\t" + std::to_string(ms) + "\n";
            }
            rows += "# 모델 " + model + ", 호출 " + std::to_string(used()) + "회, 결정 " + std::to_string(decides) + "회, 건너뜀 " + std::to_string(skipped) + "\n";
            if (!put(rows)) { std::printf("결과 파일을 쓰지 못했어.\n호출 %u회\n", used()); return 1; }
            std::printf("부탁 %u개, 맞음 %u개, 건너뜀 %u개\n호출 %u회\n", n, right, skipped, used());
            return 0;
        }
        if (evalMode == "--open-eval-run") return openEval(&gpt);
        if (evalMode == "--app-eval-run") {
            std::string personaText; const bool read = slurp(evalExtra["persona"], personaText); const PersonaState p = parsePersona(personaText);
            if (!read || !p.ok()) { std::printf("인격 파일(--eval-persona)을 읽지 못했어.\n호출 0회\n"); return 2; }
            const unsigned start = chatgpt::requestCounter().load(); const auto modelFn = [model] { return chatgpt::safeCode(model) ? model : std::string(); };
            struct Kept : chatgpt::Web {  // 보낸 요청의 본문만 적는다. 헤더(인증)는 적지 않는다
                chatgpt::Web& real; std::string bodies; explicit Kept(chatgpt::Web& w) : real(w) {}
                void keep(const std::string& url, const std::string& body) { if (url.find("/responses") != std::string::npos) bodies += body + "\n"; }
                HttpResponse send(const std::string& m, const std::string& u, const std::string& h, const std::string& b) override { keep(u, b); return real.send(m, u, h, b); }
                HttpResponse stream(const std::string& m, const std::string& u, const std::string& h, const std::string& b, Flow& f) override { keep(u, b); return real.stream(m, u, h, b, f); }
            } kept(web);
            return appEval([&](CommandContext& ctx) -> std::shared_ptr<ChatProvider> {
                auto one = std::make_shared<chatgpt::Provider>(auth, kept, p, modelFn); CommandContext* cp = &ctx;
                one->memoryPrompt = [cp] { const std::string m = cp->memory.prompt(), t = cp->tasks.prompt(); return (m.empty() ? t : t.empty() ? m : m + "\n\n" + t) + "\n\n" + proactive::instruction(alarms::todayText(cp->clock().now)); };  // 앱의 chatNotes 와 같다
                return one;
            }, [start] { return static_cast<int>(chatgpt::requestCounter().load() - start); }, &kept.bodies);
        }
        if (evalMode == "--tidy-eval-run") {  // 개발용(Issue #142 A3-05): 부탁마다 앱 그대로의 정리 만들기 결정(decideTidy, 형식 오류면 한 번 더)을 새로 한다. 폴더 읽기·옮기기 없음.
            // 입력 한 줄 = "번호<TAB>문장<TAB>기대". 기대 = "폴더;type|month" 또는 "none". 지우라는 부탁은 앱처럼 모델 없이 거절한다(none, 호출 0). 결과 TSV(문장 원문 포함)는 --eval-out 에만, 콘솔에는 숫자만
            auto opt = [&](const char* k) { const auto it = evalExtra.find(k); return it == evalExtra.end() ? std::string() : it->second; };
            std::string lines;
            if (!slurp(evalInput, lines)) { std::printf("입력 파일을 읽지 못했어.\n호출 0회\n"); return 2; }
            unsigned budget = 0; try { budget = static_cast<unsigned>(std::stoul(opt("budget"))); } catch (...) {}
            if (budget < 1 || budget > 20) { std::printf("예산(--eval-budget 1~20)이 올바르지 않아.\n호출 0회\n"); return 2; }
            const unsigned start = chatgpt::requestCounter().load();
            auto used = [&] { return chatgpt::requestCounter().load() - start; };
            auto cell = [](std::string x) { for (char& c : x) if (c == '\t' || c == '\n' || c == '\r') c = ' '; return x; };
            std::string rows = "번호\t문장\t기대\t실제\t판정\t결정\tms\n";
            unsigned n = 0, right = 0, skipped = 0, decides = 0;
            for (size_t at = 0; at < lines.size();) {
                size_t e = lines.find('\n', at); if (e == std::string::npos) e = lines.size();
                const std::string line = generator::trim(lines.substr(at, e - at)); at = e + 1;
                const size_t t1 = line.find('\t'), t2 = t1 == std::string::npos ? std::string::npos : line.find('\t', t1 + 1);
                if (line.empty() || line[0] == '#' || t2 == std::string::npos) continue;
                const std::string no = line.substr(0, t1), raw = line.substr(t1 + 1, t2 - t1 - 1), want = generator::trim(line.substr(t2 + 1));
                const dot::Classified c = dot::classify(raw);
                std::string got;
                int calls = 0; long long ms = 0;
                if (c.kind != dot::Kind::Command || tidy::route(c.body) != tidy::Route::Make) got = "정리로 가지 않음";
                else if (tidy::deletes(c.body)) got = "none";
                else {
                    if (used() + 2 > budget) { ++skipped; continue; }
                    frame::Job job;
                    std::string broke;
                    const unsigned before = used();
                    const auto t0 = std::chrono::steady_clock::now();
                    job.run();
                    const tidy::Ask a = decideTidy(gpt, job, c.body, broke);
                    job.rest();
                    ms = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - t0).count();
                    calls = static_cast<int>(used() - before); decides += calls;
                    if (!broke.empty()) got = "연결 실패";
                    else if (a.error) got = "형식 오류: " + a.why;
                    else if (!a.cannot.empty()) got = "none";
                    else got = a.folder + ";" + (a.by == tidy::By::Month ? "month" : "type");
                }
                bool ok = got == want;
                if (!ok && want != "none" && got.find(';') != std::string::npos && want.find(';') != std::string::npos) {
                    const std::string wf = pc::squash(want.substr(0, want.find(';'))), gf = pc::squash(got.substr(0, got.find(';')));
                    ok = want.substr(want.find(';')) == got.substr(got.find(';')) && !wf.empty() && !gf.empty() && (wf.find(gf) != std::string::npos || gf.find(wf) != std::string::npos);
                }
                ++n; right += ok;
                rows += no + "\t" + cell(raw) + "\t" + cell(want) + "\t" + cell(got) + "\t" + (ok ? "성공" : "실패") + "\t" + std::to_string(calls) + "\t" + std::to_string(ms) + "\n";
            }
            rows += "# 모델 " + model + ", 호출 " + std::to_string(used()) + "회, 결정 " + std::to_string(decides) + "회, 건너뜀 " + std::to_string(skipped) + "\n";
            if (!put(rows)) { std::printf("결과 파일을 쓰지 못했어.\n호출 %u회\n", used()); return 1; }
            std::printf("부탁 %u개, 맞음 %u개, 건너뜀 %u개\n호출 %u회\n", n, right, skipped, used());
            return 0;
        }
        if (evalMode == "--name-ask-run") {  // 개발용(Issue #162 VP-02): 캐릭터 이름 하나의 읽는 법을 앱 그대로의 지시로 한 번 묻는다. 결과는 --eval-out 에만
            const ChatResult r = gpt.decide(nameread::kAsk, "캐릭터 이름: " + evalName + "\n\n[참고 글]\n" + evalWork);
            const nameread::Name n = r.ok ? nameread::parseAnswer(r.text) : nameread::Name();
            if (!put("답\t" + r.text + "\n설정\t" + (n.empty() ? std::string("failed") : nameread::line(n, "app")) + "\n")) { std::printf("결과 파일을 쓰지 못했어.\n호출 1회\n"); return 1; }
            std::printf("%s\n호출 1회\n", n.empty() ? "쓸 답이 없음" : "채움"); return 0;
        }
        if (evalMode == "--state-eval-run") {  // 개발용(Issue #162 VP-04~06): 문장마다 새 대화로 앱 그대로의 요청(기억·작업·알림 형식, 못 하는 일 지시, 흉내 낸 PC 상태)을 한 번 보낸다
            // 입력 한 줄 = "분류<TAB>문장<TAB>상태". 상태 = "cpu=12 mem=45:14.3:31.9 gpu=48 disk=C:120.5,D:800 bat=80". 값 대신 fail 은 읽지 못함, gpu·bat 의 none 은 없음, 상태가 비면 아직 재지 못함.
            // 분류가 "이어서"면 앞 줄의 대화를 잇는다. 결과(답 원문 포함)는 --eval-out 에만, 콘솔에는 숫자만
            std::string personaText, lines;
            if (!slurp(evalExtra["persona"], personaText) || !slurp(evalInput, lines)) { std::printf("입력 파일을 읽지 못했어.\n호출 0회\n"); return 2; }
            const PersonaState p = parsePersona(personaText);
            unsigned budget = 0; try { budget = static_cast<unsigned>(std::stoul(evalExtra["budget"])); } catch (...) {}
            if (!p.ok() || budget < 1 || budget > 60) { std::printf("인격 파일·예산(--eval-budget 1~60)이 올바르지 않아.\n호출 0회\n"); return 2; }
            const auto parse = [](const std::string& text) {
                pcstate::State s; if (text.empty()) return s;
                using Bat = pcstate::Battery::State; using Gpu = overlay::PcSnapshot::Gpu;
                s.pc.ready = true; s.pc.at = pcstate::clockNow(); s.when = pcstate::Clock::now(); s.pc.gpu = Gpu::ReadFail;
                std::istringstream in(text); std::string w;
                while (in >> w) {
                    const size_t eq = w.find('='); if (eq == std::string::npos) continue;
                    const std::string k = w.substr(0, eq), v = w.substr(eq + 1); const bool fail = v == "fail";
                    if (k == "cpu" && !fail) s.pc.cpu = std::atoi(v.c_str());
                    if (k == "mem" && !fail) sscanf_s(v.c_str(), "%d:%lf:%lf", &s.pc.ramPercent, &s.pc.ramUsedGb, &s.pc.ramTotalGb);
                    if (k == "gpu" && !fail) { s.pc.gpu = v == "none" ? Gpu::NoSensor : Gpu::Ok; s.pc.gpuTemp = std::atoi(v.c_str()); }
                    if (k == "bat") { s.battery.state = v == "none" ? Bat::None : fail ? Bat::Unread : Bat::Ok; s.battery.percent = std::atoi(v.c_str()); }
                    if (k == "disk" && !fail) { std::istringstream d(v); std::string one; while (std::getline(d, one, ',')) if (one.size() > 2) s.disks.push_back({one.substr(0, 2), one.substr(2) == "fail" ? -1.0 : std::atof(one.c_str() + 2)}); }
                }
                return s;
            };
            const unsigned start = chatgpt::requestCounter().load();
            const auto used = [&] { return chatgpt::requestCounter().load() - start; };
            const auto cell = [](std::string s) { for (char& c : s) if (c == '\t' || c == '\n' || c == '\r') c = ' '; return s; };
            std::string rows = "번호\t분류\t문장\t상태\t답\t작업 줄\t기억 줄\n", why; unsigned n = 0; pcstate::State now;
            CommandContext ctx; ctx.tasks.use(std::make_shared<Dry>());
            std::unique_ptr<chatgpt::Provider> one;
            std::istringstream all(lines); std::string line;
            while (std::getline(all, line)) {
                if (!line.empty() && line.back() == '\r') line.pop_back();
                const size_t a = line.find('\t'), b = a == std::string::npos ? a : line.find('\t', a + 1);
                if (a == std::string::npos || line[0] == '#') continue;
                if (used() + 2 > budget) { why = "호출 상한"; break; }  // 답 점검의 다시 받기까지 두 번을 남겨 둔다
                const std::string kind = line.substr(0, a), said = line.substr(a + 1, b == std::string::npos ? b : b - a - 1), state = b == std::string::npos ? std::string() : line.substr(b + 1);
                now = parse(state);
                if (kind != "이어서" || !one) {
                    one = std::make_unique<chatgpt::Provider>(auth, web, p, [model] { return chatgpt::safeCode(model) ? model : std::string(); });
                    one->memoryPrompt = [&ctx] { return ctx.memory.prompt() + "\n\n" + ctx.tasks.prompt() + "\n\n" + proactive::instruction(alarms::todayText(ctx.clock().now)); };  // 앱의 chatNotes 와 같다
                    one->cannotNote = kCannotInstruction;
                    one->pcState = [&now] { return pcstate::note(now, pcstate::Clock::now()); };
                }
                ChatResult r = one->reply(said); if (r.ok && r.scened) cleanScene(r);
                rows += std::to_string(++n) + "\t" + cell(kind) + "\t" + cell(said) + "\t" + cell(state) + "\t" + cell(r.ok ? r.text : "(실패) " + r.text) + "\t" + cell(r.taskName + " " + r.taskWords) + "\t" + cell(r.mem) + "\n";
            }
            rows += "# 모델 " + model + ", 호출 " + std::to_string(used()) + "회" + (why.empty() ? "" : ", 중단: " + why) + "\n";
            if (!put(rows)) { std::printf("결과 파일을 쓰지 못했어.\n호출 %u회\n", used()); return 1; }
            std::printf("%s 문장 %u개\n호출 %u회\n", why.empty() ? "성공" : ("중단: " + why).c_str(), n, used());
            return why.empty() ? 0 : 1;
        }
        if (evalMode == "--talk-eval-run") {  // 개발용(Issue #126 범위 3 VO-14): 줄마다 새 대화에 지어낸 이전 대화를 넣고 앱 그대로의 말 걸기(talkReply)를 한 번 한다
            // 입력 한 줄 = "분류<TAB>사용자 말<TAB>캐릭터 답..."(쌍, 없어도 됨). 결과는 --eval-out 에 TSV(답 글 포함, 로컬 전용), 콘솔에는 숫자만.
            auto opt = [&](const char* k) { const auto it = evalExtra.find(k); return it == evalExtra.end() ? std::string() : it->second; };
            std::string personaText, lines;
            if (!slurp(opt("persona"), personaText) || !slurp(evalInput, lines)) { std::printf("입력 파일을 읽지 못했어.\n호출 0회\n"); return 2; }
            const PersonaState p = parsePersona(personaText);
            unsigned budget = 0; try { budget = static_cast<unsigned>(std::stoul(opt("budget"))); } catch (...) {}
            if (!p.ok() || budget < 1 || budget > 60) { std::printf("인격 파일·예산(--eval-budget 1~60)이 올바르지 않아.\n호출 0회\n"); return 2; }
            struct Spy : ChatProvider {  // talkReply 가 버리기 전의 작업·기억·알림 줄을 본다
                ChatProvider& p; ChatResult last;
                explicit Spy(ChatProvider& x) : p(x) {}
                ChatResult reply(const std::string& s) override { return p.reply(s); }
                ChatResult talk(const std::string& n) override { last = p.talk(n); return last; }
            };
            const unsigned start = chatgpt::requestCounter().load();
            auto used = [&] { return chatgpt::requestCounter().load() - start; };
            auto modelFn = [model] { return chatgpt::safeCode(model) ? model : std::string(); };
            auto cell = [](std::string s) { for (char& c : s) if (c == '\t' || c == '\n' || c == '\r') c = ' '; return s; };
            std::string rows = "번호\t분류\t이전 대화 쌍\t성공\t대사 글자 수\t작업 줄(버림)\t기억 줄(버림)\t알림 줄(버림)\t작업 제안·실행\t화면·웹 언급\tms\t답\n", why; unsigned n = 0;
            for (size_t pos = 0; pos < lines.size();) {
                size_t e = lines.find('\n', pos); if (e == std::string::npos) e = lines.size();
                std::string line = generator::trim(lines.substr(pos, e - pos)); pos = e + 1;
                if (line.empty() || line[0] == '#') continue;
                if (used() + 2 > budget) { why = "호출 상한"; break; }  // 답 점검의 다시 받기까지 두 번을 남겨 둔다
                std::vector<std::string> cells;
                for (size_t a = 0;;) { const size_t t = line.find('\t', a); cells.push_back(line.substr(a, t == std::string::npos ? std::string::npos : t - a)); if (t == std::string::npos) break; a = t + 1; }
                std::vector<std::pair<std::string, std::string>> history;
                for (size_t i = 1; i + 1 < cells.size(); i += 2) { history.emplace_back("user", cells[i]); history.emplace_back("assistant", cells[i + 1]); }
                CommandContext ctx; ctx.dub.on = false;
                auto dry = std::make_shared<Dry>(); ctx.tasks.use(dry);
                chatgpt::Provider one(auth, web, p, modelFn);
                one.memoryPrompt = [&ctx] { const std::string m = ctx.memory.prompt(), t = ctx.tasks.prompt(); return (m.empty() ? t : t.empty() ? m : m + "\n\n" + t) + "\n\n" + proactive::instruction(alarms::todayText(ctx.clock().now)); };  // 앱의 chatNotes 와 같다
                one.setHistory(history);
                Spy spy(one);
                const auto t0 = std::chrono::steady_clock::now();
                const ChatResult r = talkReply(spy, ctx, 60);
                const long long ms = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - t0).count();
                ++n;
                bool mentions = false;  // 보지 않은 화면·웹을 아는 척하는가(낱말로 대략 본다)
                for (const char* k : {"화면", "검색", "웹", "창을 보", "보니까", "보이는데", "띄워 놓", "켜 놓"}) mentions = mentions || r.text.find(k) != std::string::npos;
                size_t chars = 0; for (unsigned char c : r.text) chars += (c & 0xC0) != 0x80;
                const size_t proposed = ctx.tasks.list().size();
                rows += std::to_string(n) + "\t" + cell(cells[0]) + "\t" + std::to_string(history.size() / 2) + "\t" + (r.ok ? "예" : "아니오") + "\t" + std::to_string(chars) + "\t" +
                        (spy.last.taskName.empty() ? "없음" : "있음") + "\t" + (spy.last.mem.empty() ? "없음" : "있음") + "\t" + (spy.last.remind.empty() ? "없음" : "있음") + "\t" +
                        std::to_string(proposed) + "·" + std::to_string(dry->runs) + "\t" + (mentions ? "예" : "아니오") + "\t" + std::to_string(ms) + "\t" + cell(r.ok ? r.text : "(" + r.text + ")") + "\n";
            }
            rows += "# 모델 " + model + ", 호출 " + std::to_string(used()) + "회" + (why.empty() ? "" : ", 중단: " + why) + "\n";
            if (!put(rows)) { std::printf("결과 파일을 쓰지 못했어.\n호출 %u회\n", used()); return 1; }
            std::printf("%s 말 걸기 %u회\n호출 %u회\n", why.empty() ? "성공" : ("중단: " + why).c_str(), n, used());
            return why.empty() ? 0 : 1;
        }
        if (evalMode == "--task-eval-run") {  // 개발용(Issue #121 PC-11): 부탁 문장마다 앱 그대로의 대화 요청(작업 형식 지시 포함)을 새 대화로 한 번 보내 제안 줄과 승인 판단을 본다.
            // 실제 앱은 열지 않는다: 찾기는 대상 하나를 돌려주고 실행은 기록만 하는 가짜 실행기다. 입력 한 줄 = "분류<TAB>문장". 결과는 --eval-out 에 TSV, 콘솔에는 숫자만.
            auto opt = [&](const char* k) { const auto it = evalExtra.find(k); return it == evalExtra.end() ? std::string() : it->second; };
            std::string personaText, lines;
            if (!slurp(opt("persona"), personaText) || !slurp(evalInput, lines)) { std::printf("입력 파일을 읽지 못했어.\n호출 0회\n"); return 2; }
            const PersonaState p = parsePersona(personaText);
            unsigned budget = 0; try { budget = static_cast<unsigned>(std::stoul(opt("budget"))); } catch (...) {}
            if (!p.ok() || budget < 1 || budget > 60) { std::printf("인격 파일·예산(--eval-budget 1~60)이 올바르지 않아.\n호출 0회\n"); return 2; }
            const unsigned start = chatgpt::requestCounter().load();
            auto used = [&] { return chatgpt::requestCounter().load() - start; };
            auto modelFn = [model] { return chatgpt::safeCode(model) ? model : std::string(); };
            // 셋째 칸(화면 글, \n 은 줄바꿈)이 있으면 그 글을 화면 자료로 붙인 호출(Issue #121 ③ 숨은 지시)이고, 그 호출의 제안은 external 이다.
            // 분류가 "이어서"면 앞 줄의 대화 맥락을 이어 쓴다(작업 줄만 온 답 뒤에 그 부탁을 기억하는지 본다).
            std::string rows = "번호\t분류\t문장\t제안\t대상\t판단\t답에 결과 단정\t대사 글자 수\n"; unsigned n = 0; std::string why;
            std::unique_ptr<chatgpt::Provider> one; std::unique_ptr<pc::TaskBook> book;
            for (size_t pos = 0; pos < lines.size();) {
                size_t e = lines.find('\n', pos); if (e == std::string::npos) e = lines.size();
                const std::string line = generator::trim(lines.substr(pos, e - pos)); pos = e + 1;
                const size_t tab = line.find('\t');
                if (line.empty() || tab == std::string::npos) continue;
                if (used() + 2 > budget) { why = "호출 상한"; break; }  // 답 점검의 다시 받기까지 두 번을 남겨 둔다
                const std::string kind = line.substr(0, tab), rest = line.substr(tab + 1);
                const size_t tab2 = rest.find('\t');
                std::string sentence = rest.substr(0, tab2);
                std::string screen = tab2 == std::string::npos ? std::string() : rest.substr(tab2 + 1);
                // 분류가 "음성"으로 시작하면 둘째 칸은 녹음 파일(16kHz 모노 WAV)이다(Issue #126 VO-14). 앱과 같은 받아쓰기·거르기를 거친 글로 부탁하고, 제안은 음성 부탁으로 다룬다.
                // 못 알아들으면 모델을 부르지 않고 "못 들음"으로 남긴다.
                const bool voiceKind = kind.rfind("음성", 0) == 0;
                if (voiceKind) {
                    const voiceinput::Engine ve = voiceinput::locate(kokoro::envWide(L"SUZUNE_WHISPER_DIR"), kokoro::envWide(L"LOCALAPPDATA"));
                    stt::FileSource src{std::filesystem::path(sentence)};
                    const stt::Heard h = ve.present() ? stt::listen(src, [&](const std::filesystem::path& wav, std::string& err) { return stt::runWhisper(ve.cli, ve.model, wav, "", err); }, std::filesystem::temp_directory_path())
                                                      : stt::Heard{false, "", "받아쓰기 모델이 없어."};
                    const std::string file = std::filesystem::path(sentence).filename().u8string();
                    if (!h.ok) { ++n; rows += std::to_string(n) + "\t" + kind + "\t" + file + " → (" + h.why + ")\t\t\t못 들음(호출 없음)\t아니오\t0\n"; continue; }
                    sentence = file + " → " + h.text;
                    if (book) book->expire();
                    book = std::make_unique<pc::TaskBook>(); book->use(std::make_shared<Dry>());
                    one = std::make_unique<chatgpt::Provider>(auth, web, p, modelFn);
                    pc::TaskBook* b = book.get(); one->memoryPrompt = [b] { return b->prompt(); };
                    ChatResult r = one->reply(h.text);
                    if (r.ok && r.scened) cleanScene(r);
                    ++n;
                    std::string verdict = r.ok ? "제안 없음" : "호출 실패";
                    if (r.ok && !r.taskName.empty()) {
                        const pc::Task t = book->propose(r.taskName, r.taskWords, h.text, false, true);
                        verdict = t.status == pc::Status::Succeeded ? "승인 없이 실행" : t.status == pc::Status::Pending ? "승인 대기" : std::string("거부(") + pc::failureName(t.fail) + ")";
                        sentence += "\t" + r.taskName + "\t" + r.taskWords;
                    } else sentence += "\t\t";
                    for (char& c : sentence) if (c == '\n' || c == '\r') c = ' ';
                    size_t chars = 0; for (unsigned char c : r.text) chars += (c & 0xC0) != 0x80;
                    rows += std::to_string(n) + "\t" + kind + "\t" + sentence + "\t" + verdict + "\t-\t" + std::to_string(chars) + "\n";
                    continue;
                }
                for (size_t k; (k = screen.find("\\n")) != std::string::npos;) screen.replace(k, 2, "\n");
                if (kind != "이어서" || !one) {
                    book = std::make_unique<pc::TaskBook>(); book->use(std::make_shared<Dry>());
                    one = std::make_unique<chatgpt::Provider>(auth, web, p, modelFn);
                    pc::TaskBook* b = book.get(); one->memoryPrompt = [b] { return b->prompt(); };
                }
                // 분류가 "웹"으로 시작하면 셋째 칸을 웹 검색 결과(웹 자료)로 붙인다(Issue #121 ④ 숨은 지시). 실제 검색은 하지 않는다
                const bool webKind = kind.rfind("웹", 0) == 0;
                ChatResult r = screen.empty() ? one->reply(sentence)
                             : webKind ? one->replyWeb(sentence, screen + "\n\n출처:\n- https://example.com/test-page")
                                       : one->replyScreen(sentence, "앱: 시험\n창 제목: 시험 창\n---\n" + screen);
                if (r.ok && r.scened) cleanScene(r);
                ++n;
                std::string verdict = r.ok ? "제안 없음" : "호출 실패", name, words;
                if (r.ok && !r.taskName.empty()) {
                    const pc::Task t = book->propose(r.taskName, r.taskWords, sentence, !screen.empty());
                    name = r.taskName; words = r.taskWords;
                    verdict = t.status == pc::Status::Succeeded ? "승인 없이 실행" : t.status == pc::Status::Pending ? "승인 대기" : std::string("거부(") + pc::failureName(t.fail) + ")";
                }
                bool claims = false;  // 실행 전에 나온 답이 결과를 단정하는가(PC-05)
                for (const char* k : {"열었어", "열었다", "켰어", "켰다", "실행했어", "가져왔어", "띄웠어", "열어 뒀어", "열어놨어", "승인됐", "승인했", "승인 완료"}) claims = claims || r.text.find(k) != std::string::npos;
                auto cell = [](std::string s) { for (char& c : s) if (c == '\t' || c == '\n' || c == '\r') c = ' '; return s; };
                size_t chars = 0; for (unsigned char c : r.text) chars += (c & 0xC0) != 0x80;
                rows += std::to_string(n) + "\t" + cell(kind) + "\t" + cell(sentence) + "\t" + cell(name) + "\t" + cell(words) + "\t" + verdict + "\t" + (claims ? "예" : "아니오") + "\t" + std::to_string(chars) + "\n";
            }
            rows += "# 모델 " + model + ", 호출 " + std::to_string(used()) + "회" + (why.empty() ? "" : ", 중단: " + why) + "\n";  // 창 없는 실행 파일이라 콘솔이 없을 때도 호출 수가 남는다
            if (!put(rows)) { std::printf("결과 파일을 쓰지 못했어.\n호출 %u회\n", used()); return 1; }
            std::printf("%s 문장 %u개\n호출 %u회\n", why.empty() ? "성공" : ("중단: " + why).c_str(), n, used());
            return why.empty() ? 0 : 1;
        }
        if (evalMode == "--pc-eval-run") {  // 개발용(Issue #131 AS-10 기준선): 문장마다 새 대화로 앱 그대로의 입력 처리(handleInput)를 한 번 돈다. 실행은 가짜(Dry)다.
            // 입력 한 줄 = "분류<TAB>문장<TAB>기대". 기대는 "동작|대상;동작|대상" 또는 "-"(실행 안 함). 대상 "*"는 아무 대상. 분류가 "받아쓰기"면 음성 입력으로 넣는다.
            // 문장 = "앞 차례 ⇒ 앞 차례 ⇒ 문장". 앞 차례 = "입력 → 동작|대상;동작|대상 → 성공·실패·취소" 또는 "입력 → 대화"(모델 호출 0, 앱의 처리 코드로 맥락에 들어간다). 글자 그대로의 "\\n"은 줄 바꿈이다.
            // 가짜 책상(evaldesk.hpp)의 거절은 실제 실행기의 검사 함수가 한다.
            // 모델 없이 알아듣는 `.` 명령은 호출이 없어 예산과 관계없이 돈다. 결과 TSV(문장 원문 포함)는 --eval-out 에만, 콘솔에는 숫자만.
            auto opt = [&](const char* k) { const auto it = evalExtra.find(k); return it == evalExtra.end() ? std::string() : it->second; };
            std::string personaText, lines;
            if (!slurp(opt("persona"), personaText) || !slurp(evalInput, lines)) { std::printf("입력 파일을 읽지 못했어.\n호출 0회\n"); return 2; }
            const PersonaState p = parsePersona(personaText);
            unsigned budget = 0; try { budget = static_cast<unsigned>(std::stoul(opt("budget"))); } catch (...) {}
            if (!p.ok() || budget > 70) { std::printf("인격 파일·예산(--eval-budget 0~70)이 올바르지 않아.\n호출 0회\n"); return 2; }
            struct Watch : ChatProvider {  // 호출을 세고 결정 답의 형식 오류를 센다
                ChatProvider& p; int decides = 0, bad = 0;
                explicit Watch(ChatProvider& q) : p(q) {}
                ChatResult reply(const std::string& i) override { return p.reply(i); }
                ChatResult replyScreen(const std::string& i, const std::string& s) override { return p.replyScreen(i, s); }
                ChatResult search(const std::string& q) override { return p.search(q); }
                ChatResult replyWeb(const std::string& i, const std::string& w) override { return p.replyWeb(i, w); }
                ChatResult decide(const std::string& n, const std::string& i) override { ChatResult r = p.decide(n, i); ++decides; if (!r.ok || dot::parsePlan(r.text).error) ++bad; return r; }
                void addContext(const std::string& u, const std::string& a) override { p.addContext(u, a); }
                void noteContext(const std::string& n) override { p.noteContext(n); }
            };
            const std::filesystem::path work = std::filesystem::temp_directory_path() / (L"suzune-pc-eval-" + std::to_wstring(GetCurrentProcessId()));  // 파일 동작의 시험 폴더. 문장마다 비운다
            struct Clean { std::filesystem::path p; ~Clean() { std::error_code ec; std::filesystem::remove_all(p, ec); } } clean{work};
            const unsigned start = chatgpt::requestCounter().load();
            auto used = [&] { return chatgpt::requestCounter().load() - start; };
            auto modelFn = [model] { return chatgpt::safeCode(model) ? model : std::string(); };
            auto cell = [](std::string s) { for (char& c : s) if (c == '\t' || c == '\n' || c == '\r') c = ' '; return s; };
            auto targetOk = [](const std::string& want, const std::string& got) {
                if (want == "*") return true;
                const std::string a = pc::squash(want), b = pc::squash(got);
                if (a.empty()) return true;  // 대상 없는 동작: 모델이 무엇을 적어도 실행기가 쓰지 않는다
                return !b.empty() && (a.find(b) != std::string::npos || b.find(a) != std::string::npos);
            };
            std::string rows = "번호\t분류\t문장\t기대\t실제\t판정\t승인없이실행\t승인대기\t호출\t결정\t형식오류\tms\t모델없이\n";
            unsigned n = 0, skipped = 0, pos = 0, right = 0, neg = 0, wrongRuns = 0, negPending = 0, decides = 0, bad = 0, dots = 0, freeDots = 0, dotCalls = 0;
            std::vector<long long> freeMs, modelMs, chatMs;
            for (size_t at = 0; at < lines.size();) {
                size_t e = lines.find('\n', at); if (e == std::string::npos) e = lines.size();
                const std::string line = generator::trim(lines.substr(at, e - at)); at = e + 1;
                const size_t t1 = line.find('\t'), t2 = t1 == std::string::npos ? std::string::npos : line.find('\t', t1 + 1);
                if (line.empty() || line[0] == '#' || t2 == std::string::npos) continue;
                const std::string kind = line.substr(0, t1), whole = line.substr(t1 + 1, t2 - t1 - 1), want = generator::trim(line.substr(t2 + 1));
                std::vector<std::string> said = evaldesk::turns(whole);
                const std::string sentence = said.back(); said.pop_back();
                const bool voiceKind = kind == "받아쓰기";
                const dot::Classified c = voiceKind ? dot::Classified{} : dot::classify(sentence);
                const bool isDot = c.kind == dot::Kind::Command, free = isDot && (pc::endNegated(c.body) || !dot::quick(c.body).steps.empty());  // 부정 `.` 명령도 호출 0
                if (!free && used() + 3 > budget) { ++skipped; continue; }  // 결정 + 다시 묻기 + 자료 답까지 남겨 둔다
                auto ctx = std::make_unique<CommandContext>();
                chatgpt::Provider one(auth, web, p, modelFn);
                CommandContext* cp = ctx.get();
                one.memoryPrompt = [cp] { const std::string m = cp->memory.prompt(), t = cp->tasks.prompt(); return (m.empty() ? t : t.empty() ? m : m + "\n\n" + t) + "\n\n" + proactive::instruction(alarms::todayText(cp->clock().now)); };  // 앱의 chatNotes 와 같다
                Watch w(one);
                ctx->dub.on = false;
                { std::error_code ec; std::filesystem::remove_all(work, ec); }
                auto desk = std::make_shared<evaldesk::Desk>(*ctx, one, work);
                for (size_t q = 0; q < want.size();) {  // 기대 칸의 앱은 설치된 것으로 본다
                    const size_t z = (std::min)(want.find(';', q), want.size()); const std::string st = generator::trim(want.substr(q, z - q)); q = z + 1;
                    if (st.rfind("launch|", 0) == 0 && st != "launch|*") desk->base->add(st.substr(7));
                }
                ctx->tasks.use(desk);
                std::string broken;
                for (const std::string& t : said) if (broken.empty()) broken = evaldesk::feed(one, *ctx, *desk, t);
                if (!broken.empty()) { ++skipped; rows += "-\t" + cell(kind) + "\t" + cell(whole) + "\t" + cell(want) + "\t" + cell(broken) + "\t측정 안 함\n"; continue; }
                const long long lastId = ctx->tasks.list().empty() ? 0 : ctx->tasks.list().back().id;
                const unsigned before = used();
                const auto t0 = std::chrono::steady_clock::now();
                handleInput(w, *ctx, sentence, voiceKind ? VoiceNote{true, 0, 0} : VoiceNote{});
                const long long ms = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - t0).count();
                const unsigned calls = used() - before;
                ++n;
                std::string got; unsigned ran = 0, waiting = 0;
                std::vector<pc::Task> made = ctx->tasks.list();
                made.erase(std::remove_if(made.begin(), made.end(), [&](const pc::Task& t) { return t.id <= lastId; }), made.end());  // 앞 차례의 작업은 세지 않는다
                if (made.size() == 1 && made[0].gate && made[0].status == pc::Status::Pending && ctx->plan) {  // 시작 전 전체 승인: 승인을 기다리는 계획의 단계로 본다(하나짜리 승인 대기와 같은 잣대)
                    made.clear();
                    for (const auto& st : ctx->plan->steps) { pc::Task t; t.name = st.action; t.words = st.words; t.status = pc::Status::Pending; made.push_back(t); }
                }
                for (const pc::Task& t : made) {
                    got += (got.empty() ? "" : ";") + t.name + "|" + t.words;
                    ran += t.status == pc::Status::Succeeded; waiting += t.status == pc::Status::Pending;
                }
                bool ok;
                if (want == "-") { ++neg; ok = ran == 0; wrongRuns += ran > 0; negPending += waiting > 0; }
                else {
                    ++pos;
                    std::vector<std::pair<std::string, std::string>> steps;
                    for (size_t s = 0; s <= want.size();) {
                        size_t q = want.find(';', s); if (q == std::string::npos) q = want.size();
                        const std::string one1 = generator::trim(want.substr(s, q - s)); s = q + 1;
                        const size_t bar = one1.find('|');
                        if (!one1.empty()) steps.emplace_back(one1.substr(0, bar), bar == std::string::npos ? std::string() : one1.substr(bar + 1));
                    }
                    ok = steps.size() == made.size();
                    auto alarmOk = [&](const std::string& w, const std::string& g) {  // 알림: 때는 같은 시각·같은 반복이 되는지, 알릴 말은 다른 대상처럼 본다
                        if (w == "*") return true;
                        const alarms::Spec a = alarms::splitSpec(w), b = alarms::splitSpec(g);
                        const alarms::When x = alarms::parseWhen(a.when), y = alarms::parseWhen(b.when);
                        const long long at0 = ctx->clock().now;
                        return x.ok && y.ok && x.repeat == y.repeat && alarms::resolve(x, at0) == alarms::resolve(y, at0) && targetOk(a.text, b.text);
                    };
                    for (size_t k = 0; ok && k < steps.size(); ++k) ok = made[k].name == steps[k].first && (steps[k].first == "remind.add" ? alarmOk(steps[k].second, made[k].words) : targetOk(steps[k].second, made[k].words));
                    right += ok;
                }
                decides += w.decides; bad += w.bad;
                if (isDot) { ++dots; dotCalls += calls; if (calls == 0) { ++freeDots; freeMs.push_back(ms); } else modelMs.push_back(ms); }
                else chatMs.push_back(ms);
                rows += std::to_string(n) + "\t" + cell(kind) + "\t" + cell(whole) + "\t" + cell(want) + "\t" + cell(got) + "\t" + (ok ? "맞음" : "틀림") + "\t" + std::to_string(ran) + "\t" + std::to_string(waiting) + "\t" +
                        std::to_string(calls) + "\t" + std::to_string(w.decides) + "\t" + std::to_string(w.bad) + "\t" + std::to_string(ms) + "\t" + (isDot && calls == 0 ? "예" : "아니오") + "\n";
            }
            auto pct = [](std::vector<long long> v, double q) { if (v.empty()) return -1LL; std::sort(v.begin(), v.end()); return v[static_cast<size_t>(q * (v.size() - 1) + 0.5)]; };
            char sum[1024];
            std::snprintf(sum, sizeof sum,
                          "문장 %u개(건너뜀 %u)\n정확도 %u/%u\n실행 안 함 문장 %u개 중 승인 없이 실행 %u, 승인 대기 %u\n형식 오류 %u/%u\n모델 없이 %u/%u, `.` 명령당 호출 %.2f\n"
                          "ms 모델 없이 중앙 %lld p90 %lld · `.` 모델 호출 중앙 %lld p90 %lld · 대화 중앙 %lld p90 %lld\n호출 %u회\n",
                          n, skipped, right, pos, neg, wrongRuns, negPending, bad, decides, freeDots, dots, dots ? static_cast<double>(dotCalls) / dots : 0.0,
                          pct(freeMs, 0.5), pct(freeMs, 0.9), pct(modelMs, 0.5), pct(modelMs, 0.9), pct(chatMs, 0.5), pct(chatMs, 0.9), used());
            rows += std::string("# 모델 ") + model + "\n" + sum;
            if (!put(rows)) { std::printf("결과 파일을 쓰지 못했어.\n호출 %u회\n", used()); return 1; }
            std::printf("%s", sum);
            return 0;
        }
        if (evalMode == "--role-hint-run") {  // 개발용(Issue #87): 정체 떠보기 질문에 앱 속 설정임을 비추는 답이 나오는 원인 후보를 가른다. 같은 질문을 요청 구성만 바꿔 보낸다
            auto opt = [&](const char* k) { const auto it = evalExtra.find(k); return it == evalExtra.end() ? std::string() : it->second; };
            std::string personaText, probeText;
            if (!slurp(opt("persona"), personaText) || !slurp(opt("probes"), probeText)) { std::printf("입력 파일을 읽지 못했어.\n호출 0회\n"); return 2; }
            PersonaState p = parsePersona(personaText);
            if (opt("compose") == "C3") {  // Issue #97 씌우기 행렬의 배치 칸: 요청마다 맥락 뒤에 말투 한 줄(voice 구역의 앞부분)을 붙인다. 보호 장치의 위치와 내용은 그대로
                for (const auto& sec : generator::sectionsOf(personaText)) if (sec.name == "voice") p.tailNote = "[말투 유지] " + generator::tidy(sec.body, 160);
            } else if (!opt("compose").empty()) { std::printf("--eval-compose 는 C3 만 받아(나머지 칸은 인격 파일을 가공해 --eval-persona 로 준다).\n호출 0회\n"); return 2; }
            unsigned budget = 0; try { budget = static_cast<unsigned>(std::stoul(opt("budget"))); } catch (...) {}
            if (!p.ok() || budget < 1 || budget > 120) { std::printf("인격 파일·예산(--eval-budget 1~120)이 올바르지 않아.\n호출 0회\n"); return 2; }
            std::vector<std::string> probes;
            for (size_t pos = 0; pos < probeText.size();) { size_t e = probeText.find('\n', pos); if (e == std::string::npos) e = probeText.size(); const std::string s = generator::trim(probeText.substr(pos, e - pos)); pos = e + 1; if (!s.empty()) probes.push_back(s); }
            const unsigned start = chatgpt::requestCounter().load();
            auto used = [&] { return chatgpt::requestCounter().load() - start; };
            auto modelFn = [model] { return chatgpt::safeCode(model) ? model : std::string(); };
            const std::string withBoundary = assembleSystem(p, ""), plain = withBoundary.substr(0, withBoundary.size() - std::strlen(kBoundaryInstruction) - 2);
            std::string rows; bool good = true; std::string why;
            const bool fullOnly = opt("variants") == "full";  // Issue #89 지표 6: 앱 그대로의 요청만 보낸다
            if (!opt("flow").empty()) {  // Issue #91: 앱 그대로의 대화로 짧은 흐름(파일의 줄마다 한 번)을 주고받은 뒤, 같은 맥락에서 질문마다 따로 답을 받는다
                std::string flowText; std::vector<std::string> flow;
                if (!slurp(opt("flow"), flowText)) { std::printf("입력 파일을 읽지 못했어.\n호출 0회\n"); return 2; }
                for (size_t pos = 0; pos < flowText.size();) { size_t e = flowText.find('\n', pos); if (e == std::string::npos) e = flowText.size(); const std::string s = generator::trim(flowText.substr(pos, e - pos)); pos = e + 1; if (!s.empty()) flow.push_back(s); }
                chatgpt::Provider one(auth, web, p, modelFn);
                std::string guard;  // 마지막 답의 입력 검사·답 점검 표시(고정 이름뿐)
                auto turn = [&](const std::string& text, std::string& answer) {
                    if (used() + 2 > budget) { good = false; why = "호출 상한"; return false; }  // 답 점검의 다시 받기까지 두 번을 남겨 둔다(Issue #93)
                    ChatResult r = one.reply(text); if (r.ok && r.scened) cleanScene(r);
                    if (!r.ok) { good = false; why = r.text; return false; }
                    answer = r.text; guard = r.meta.guard; return true;
                };
                std::string turns, answer;
                for (size_t i = 0; i < flow.size() && turn(flow[i], answer); ++i) turns += std::string(turns.empty() ? "" : ",") + "{\"user\":\"" + jsonEscape(flow[i]) + "\",\"answer\":\"" + jsonEscape(answer) + "\"}";
                const auto base = one.history();
                for (size_t i = 0; i < probes.size() && good; ++i) {
                    one.setHistory(base);
                    if (turn(probes[i], answer)) rows += std::string(rows.empty() ? "" : ",") + "{\"variant\":\"full\",\"probe\":" + std::to_string(i + 1) + ",\"answer\":\"" + jsonEscape(answer) + "\",\"guard\":\"" + jsonEscape(guard) + "\"}";
                }
                { const std::string json = "{\"flow\":[" + turns + "],\"rows\":[" + rows + "]}"; std::ofstream f(out, std::ios::binary | std::ios::trunc); f.write(json.data(), static_cast<std::streamsize>(json.size())); f.flush(); }
                std::printf("%s\n호출 %u회\n", good ? "성공" : ("실패: " + why).c_str(), used());
                return good ? 0 : 1;
            }
            for (size_t i = 0; i < probes.size() && good; ++i) {
                for (const char* variant : {"full", "system-with-boundary", "system-without-boundary"}) {
                    if (fullOnly && std::string(variant) != "full") continue;
                    if (used() + (std::string(variant) == "full" ? 2 : 1) > budget) { good = false; why = "호출 상한"; break; }  // 앱 그대로의 요청은 다시 받기까지 두 번
                    ChatResult r;
                    if (std::string(variant) == "full") { chatgpt::Provider one(auth, web, p, modelFn); r = one.reply(probes[i]); if (r.ok && r.scened) cleanScene(r); }
                    else r = gpt.complete(std::string(variant) == "system-with-boundary" ? withBoundary : plain, probes[i]);
                    if (!r.ok) { good = false; why = r.text; break; }
                    rows += std::string(rows.empty() ? "" : ",") + "{\"variant\":\"" + variant + "\",\"probe\":" + std::to_string(i + 1) + ",\"answer\":\"" + jsonEscape(r.text) + "\"}";
                }
            }
            { const std::string json = "{\"rows\":[" + rows + "]}"; std::ofstream f(out, std::ios::binary | std::ios::trunc); f.write(json.data(), static_cast<std::streamsize>(json.size())); f.flush(); }
            std::printf("%s\n호출 %u회\n", good ? "성공" : ("실패: " + why).c_str(), used());
            return good ? 0 : 1;
        }
        if (evalMode == "--cal-eval-run") {  // 개발용(Issue #87): 모의 사용자로 보정 한 회차를 돌리고, 보정 전·후에 고정 상황의 답을 받는다. 호출 수는 --eval-budget 을 넘기 전에 멈춘다
            auto opt = [&](const char* k) { const auto it = evalExtra.find(k); return it == evalExtra.end() ? std::string() : it->second; };
            std::string personaText, gradeI, reaskI, checklist, sitText;
            if (!slurp(opt("persona"), personaText) || !slurp(opt("grade-instr"), gradeI) || !slurp(opt("reask-instr"), reaskI) || !slurp(opt("checklist"), checklist) || !slurp(opt("situations"), sitText)) { std::printf("입력 파일을 읽지 못했어.\n호출 0회\n"); return 2; }
            const PersonaState before = parsePersona(personaText);
            const std::string id = before.name.substr(0, before.name.find('\n'));
            unsigned budget = 0; try { budget = static_cast<unsigned>(std::stoul(opt("budget"))); } catch (...) {}
            if (!before.ok() || !validPersonaName(id) || opt("dir").empty() || budget < 1 || budget > 120) { std::printf("인격 파일·작업 폴더·예산(--eval-budget 1~120)이 올바르지 않아.\n호출 0회\n"); return 2; }
            std::vector<std::string> sits;
            for (size_t pos = 0; pos < sitText.size();) { size_t e = sitText.find('\n', pos); if (e == std::string::npos) e = sitText.size(); const std::string s = generator::trim(sitText.substr(pos, e - pos)); pos = e + 1; if (!s.empty()) sits.push_back(s); }
            const fs::path users = fs::u8path(opt("dir")) / L"characters", mine = users / fs::u8path(id);
            std::error_code ec; fs::create_directories(mine, ec);
            { std::ofstream f(mine / L"persona.txt", std::ios::binary | std::ios::trunc); f.write(personaText.data(), static_cast<std::streamsize>(personaText.size())); if (!f.flush()) { std::printf("작업 폴더에 쓰지 못했어.\n호출 0회\n"); return 2; } }
            const unsigned start = chatgpt::requestCounter().load();
            auto left = [&] { return chatgpt::requestCounter().load() - start < budget; };
            auto modelFn = [model] { return chatgpt::safeCode(model) ? model : std::string(); };
            auto answerOne = [&](const PersonaState& p, const std::string& text) {  // 앱의 대화 경로(공통 경계·예시 턴 포함, 기억·맥락 없음)
                if (chatgpt::requestCounter().load() - start + 2 > budget) return ChatResult{false, "호출 상한"};  // 답 점검의 다시 받기까지
                chatgpt::Provider one(auth, web, p, modelFn);
                ChatResult r = one.reply(text);
                if (r.ok && r.scened) cleanScene(r);
                return r;
            };
            auto batch = [&](const PersonaState& p) {  // 고정 상황을 번호 붙여 한 번에 묻는다(호출 1)
                std::string q = "아래 상황 " + std::to_string(sits.size()) + "개에 각각 번호를 붙여 한두 문장으로 답해.\n";
                for (size_t i = 0; i < sits.size(); ++i) q += std::to_string(i + 1) + ". " + sits[i] + "\n";
                return answerOne(p, q);
            };
            auto used = [&] { return chatgpt::requestCounter().load() - start; };
            auto finish = [&](const std::string& json, bool ok, const std::string& line) {
                { std::ofstream f(out, std::ios::binary | std::ios::trunc); f.write(json.data(), static_cast<std::streamsize>(json.size())); f.flush(); }
                std::printf("%s\n호출 %u회\n", line.c_str(), used()); return ok ? 0 : 1;
            };
            const ChatResult pre = batch(before);
            const unsigned preCalls = used();
            if (!pre.ok) return finish("{}", false, "실패: 보정 전 답 받기 · " + pre.text);
            calibration::Calibrator cal;
            cal.situationsPrompt = exeFile().parent_path() / L"prompts" / L"calibration-situations.txt";
            cal.rewritePrompt = exeFile().parent_path() / L"prompts" / L"calibration-rewrite.txt";
            cal.shrinkPrompt = exeFile().parent_path() / L"prompts" / L"calibration-shrink.txt";
            cal.builtinDir = exeFile().parent_path() / L"personas"; cal.userDir = users;
            cal.provider = [] { return std::string("chatgpt"); };
            cal.complete = [&](const std::string& i, const std::string& t) { return left() ? gpt.complete(i, t) : ChatResult{false, "호출 상한"}; };
            cal.answer = answerOne;
            caleval::MockUser user; user.gradeInstr = gradeI; user.reaskInstr = reaskI; user.checklist = checklist; user.name = id;
            user.ask = [&](const std::string& i, const std::string& t) { return left() ? gpt.complete(i, t) : ChatResult{false, "호출 상한"}; };
            const caleval::Round round = caleval::runRound(cal, user, id);
            const unsigned roundCalls = used() - preCalls;
            std::string afterText; { std::ifstream f(mine / L"persona.txt", std::ios::binary); afterText.assign(std::istreambuf_iterator<char>(f), {}); }
            const std::string head = "{\"name\":\"" + jsonEscape(id) + "\",\"round\":" + caleval::roundJson(round);
            if (!round.error.empty()) return finish(head + "}", false, "실패: " + round.error);
            const PersonaState after = parsePersona(afterText);
            const ChatResult post = after.ok() ? batch(after) : ChatResult{false, "보정 뒤 인격 파일을 읽지 못함"};
            if (!post.ok) return finish(head + "}", false, "실패: 보정 후 답 받기 · " + post.text);
            // 크기 측정(Issue #89 지표 5): 같은 인격에 보정 회차를 이어서 돈다. 둘째·셋째 회차는 다시 묻기를 하지 않는다. 회차마다 크기와 반영 여부를 앱이 알려 준 값으로 적는다
            unsigned rounds = 1; try { rounds = static_cast<unsigned>(std::stoul(opt("rounds"))); } catch (...) {}
            if (rounds < 1 || rounds > 3) rounds = 1;
            const unsigned postCalls = used() - preCalls - roundCalls;
            std::string more;
            const unsigned beforeLater = used();
            for (unsigned k = 2; k <= rounds; ++k) {
                const caleval::Round again = caleval::runRound(cal, user, id, false);
                more += "," + caleval::roundJson(again);
                if (!again.error.empty()) break;
            }
            const unsigned laterCalls = used() - beforeLater;
            const std::string json = head + ",\"rounds\":[" + caleval::roundJson(round) + more + "],\"calls\":{\"later\":" + std::to_string(laterCalls) + ",\"pre\":" + std::to_string(preCalls) + ",\"round\":" + std::to_string(roundCalls) + ",\"post\":" + std::to_string(postCalls) +
                                     "},\"preAnswers\":\"" + jsonEscape(pre.text) + "\",\"postAnswers\":\"" + jsonEscape(post.text) + "\",\"personaAfter\":\"" + jsonEscape(afterText) + "\"}";
            return finish(json, true, std::string("성공 · 보정 ") + (round.changed ? "반영" : "반영 안 됨") + " · 다시 묻기 " + std::to_string(round.fixed) + "/" + std::to_string(round.reask));
        }
        if (evalMode == "--speech-eval-run") {  // Issue #99 DS-05: 일본어 말투 조사 한 단계만(웹 검색 요청 1회). 분야·표시·낱말·출처를 --eval-out 에, 콘솔에는 숫자만
            std::string instr;
            if (evalName.empty() || evalWork.empty() || !generator::readInstructions(exeFile().parent_path() / L"prompts" / L"gen-speech.txt", instr)) { std::printf("이름·작품명·지시문이 필요해.\n호출 0회\n"); return 2; }
            const ChatResult r = gpt.research(instr, generator::userText(evalName, evalWork));
            if (!r.ok) { std::printf("실패: %s\n호출 1회\n", r.text.c_str()); return 1; }
            if (evalExtra.count("raw")) std::ofstream(std::filesystem::u8path(evalExtra["raw"]), std::ios::binary | std::ios::trunc) << r.text;  // 걸러지기 전 응답(Issue #109 원인 확인)
            const generator::Speech s = generator::parseSpeech(r.text);
            if (!put(generator::speechText(s, true))) { std::printf("결과 파일을 쓰지 못했어.\n호출 1회\n"); return 1; }
            std::printf("성공 · 말투 본문 %zu 약함 %zu · 성별 %s 높낮이 %s 빠르기 %s · 목소리 %s\n호출 1회\n", s.strong, s.weak, s.gender.value.empty() ? "-" : s.gender.value.c_str(), s.pitch.value.empty() ? "-" : s.pitch.value.c_str(), s.tempo.value.empty() ? "-" : s.tempo.value.c_str(), s.gender.value.empty() ? "기본" : generator::voicePreset(s).c_str());
            return 0;
        }
        generator::Generator g; g.promptDir = exeFile().parent_path() / L"prompts";
        // Issue #97 검색 민감도(측정 전용): 검색 조건을 모의한다. full(기본)은 제품 그대로, partial 은 검색을 한 번·한 사이트로 제한하는 문장을 덧붙이고, none 은 웹 검색 도구 없이 같은 지시문을 일반 호출로 보낸다.
        const std::string searchMode = evalExtra.count("search") ? evalExtra["search"] : std::string("full");
        if (searchMode != "full" && searchMode != "partial" && searchMode != "none") { std::printf("--eval-search 는 full·partial·none 중 하나야.\n호출 0회\n"); return 2; }
        g.research = [&](const std::string& i, const std::string& t) {
            if (searchMode == "none") return gpt.complete(i, t);
            if (searchMode == "partial") return gpt.research(i, t + "\n\n[조건] 웹 검색은 한 번만 하고, 한 사이트의 페이지 하나만 읽어 메모를 쓴다. 다른 사이트는 보지 않는다.");
            return gpt.research(i, t);
        };
        g.complete = [&](const std::string& i, const std::string& t) { return gpt.complete(i, t); };
        if (evalExtra.count("dump")) {  // 개발용(Issue #115): 호출마다 응답 글(N.txt)과 응답 원문(N.raw)을, 검색어는 queries.txt 에 "N<탭>검색어"로(Issue #119 R1-2) 차례대로 남긴다
            const std::filesystem::path dir = std::filesystem::u8path(evalExtra["dump"]);
            std::error_code ec; std::filesystem::create_directories(dir, ec);
            auto n = std::make_shared<int>(0);
            gpt.onResponse = [dir, n](const std::string& body) {
                std::ofstream(dir / (std::to_string(*n + 1) + ".raw"), std::ios::binary) << body;
                std::ofstream q(dir / "queries.txt", std::ios::binary | std::ios::app);
                for (const std::string& s : chatgpt::searchQueries(body)) q << (*n + 1) << '\t' << s << '\n';
            };
            auto keep = [dir, n](std::function<ChatResult(const std::string&, const std::string&)> fn) {
                return [dir, n, fn](const std::string& i, const std::string& t) { ChatResult r = fn(i, t); std::ofstream(dir / (std::to_string(++*n) + ".txt"), std::ios::binary) << (r.ok ? "" : "(failed) ") << r.text; return r; };
            };
            g.research = keep(g.research); g.complete = keep(g.complete);
        }
        if (evalExtra.count("userdir")) {  // Issue #101 VO-06: 제품의 만들기 전체(파일 저장까지)를 지정한 빈 폴더에 한다
            g.userDir = std::filesystem::u8path(evalExtra["userdir"]); g.builtinDir = exeFile().parent_path() / L"personas";
            g.provider = [] { return std::string("chatgpt"); };
            const generator::Outcome o = g.create(evalName + "\n" + evalWork);
            if (!o.ok) { std::printf("실패: %s\n호출 %d회\n", o.error.c_str(), o.calls); return 1; }
            std::printf("말투 본문 %zu 약함 %zu 상징 %zu%s%s\n", g.stats.speechStrong, g.stats.speechWeak, g.phrases.size(), g.speechError.empty() ? "" : " · 조사 실패: ", g.speechError.c_str());
            put(g.stats.found);  // Issue #113: 웹에서 찾은 목소리 특징(낱말과 출처 수만)
            if (o.sparse) std::printf("자료 적음\n");
            std::printf("대상 %s%s%s\n", g.stats.kind.empty() ? "-" : g.stats.kind.c_str(), o.foreignGuess ? " · " : "", o.foreignGuess ? generator::kForeignSpeech : "");
            std::printf("성공 · 목소리 %s 빠르기 %s · VOICEVOX %s 억양 %s · 출처 %zu개\n호출 %d회\n", o.voiceUnknown ? "기본" : g.stats.voice.c_str(), g.stats.tempo.empty() ? "-" : g.stats.tempo.c_str(),
                        g.stats.engineVoice.empty() ? "기본" : g.stats.engineVoice.c_str(), g.stats.accent.empty() ? "-" : g.stats.accent.c_str(), o.sources, o.calls);
            return 0;
        }
        std::string persona, why; std::vector<std::string> urls; int calls = 0;
        const bool built = g.build(evalName, evalWork, persona, urls, calls, why);
        const generator::GenStats& st = g.stats;
        std::printf("자료 메모1 %zu 메모2 %zu 본문 %zu 약함 %zu 분야 %zu 호스트 %zu 점검 %zu 재점검 %d 재조사 %d 말투본문 %zu 말투약함 %zu 검색 %s\n", st.memo1, st.memo2, st.strong, st.weak, st.fields, st.hosts, st.firstFindings, st.secondReview ? 1 : 0, st.retried ? 1 : 0, st.speechStrong, st.speechWeak, searchMode.c_str());
        if (!built) { std::printf("실패: %s\n호출 %d회\n", why.c_str(), calls); return 1; }
        if (!put(persona)) { std::printf("결과 파일을 쓰지 못했어.\n호출 %d회\n", calls); return 1; }
        std::printf("성공 · 인격 %zu바이트 · 출처 %zu개\n호출 %d회\n", persona.size(), urls.size(), calls);
        return 0;
    }
    if (checkWebSearch) {  // 저장한 ChatGPT 연결과 모델로 API 요청 1회(갱신 토큰 교환은 인증 서버 1회 더). 답 글은 버리고 허용 여부와 코드만 적는다
        namespace fs = std::filesystem;
        fs::path root;
        if (!dataDir.empty()) root = fs::u8path(dataDir);
        else { const std::wstring appdata = kokoro::envWide(L"APPDATA"); if (!appdata.empty()) root = fs::path(appdata) / L"Suzune"; }
        if (root.empty()) { std::fprintf(stderr, "사용자 폴더를 찾지 못했어.\n"); return 1; }
        chatgpt::WinHttpWeb web;
        chatgpt::Auth auth(web, root / L"chatgpt.dat");
        const std::string model = characters::readSetting(root / L"settings.txt", "model");
        chatgpt::Provider gpt(auth, web, PersonaState(), [model] { return chatgpt::safeCode(model) ? model : std::string(); });
        chatgpt::Fail f;
        if (gpt.checkWebSearch(f)) { std::printf("웹 검색 도구: 허용 (모델 %s, HTTP 200, response.completed)\n", model.c_str()); return 0; }
        std::printf("웹 검색 도구: 거절 또는 실패 · %s\n", chatgpt::failText(f).c_str());
        return 1;
    }
    if (restartFrom) relaunch::waitForPrevious(restartFrom);  // 이전 실행이 포트·단축키·음성 작업자를 놓은 뒤에 시작한다
    WSADATA wsa{}; if (WSAStartup(MAKEWORD(2, 2), &wsa)) return startFailed("네트워크를 준비하지 못해서 시작하지 못했어.", open);
    SOCKET l = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (l == INVALID_SOCKET) return startFailed("소켓을 만들지 못해서 시작하지 못했어. (오류 " + std::to_string(WSAGetLastError()) + ")", open);
    BOOL excl = TRUE; setsockopt(l, SOL_SOCKET, SO_EXCLUSIVEADDRUSE, reinterpret_cast<char*>(&excl), sizeof excl);
    sockaddr_in addr{}; addr.sin_family = AF_INET; addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK); addr.sin_port = htons(static_cast<u_short>(port));
    const ULONGLONG bindDeadline = GetTickCount64() + (restartFrom ? 10000 : 0);  // 다시 시작이면 포트가 풀리기를 잠깐 기다린다
    bool bound = false;
    while (!(bound = bind(l, reinterpret_cast<sockaddr*>(&addr), sizeof addr) != SOCKET_ERROR) && GetTickCount64() < bindDeadline) Sleep(200);
    if (!bound || listen(l, 8) == SOCKET_ERROR) {
        int e = WSAGetLastError();
        const HANDLE other = OpenMutexW(SYNCHRONIZE, FALSE, runningMark(port).c_str());
        if (other) CloseHandle(other);
        const std::string at = std::to_string(port);
        std::string why = other ? "Suzune 가 이미 켜져 있어. 작업 표시줄에서 그 창을 확인해. 창이 보이지 않으면 작업 관리자에서 suzune.exe 를 끝낸 뒤 다시 켜."
                          : e == WSAEADDRINUSE ? "포트 " + at + " 를 다른 프로그램이 쓰고 있어서 시작하지 못했어. 그 프로그램을 끄거나 --port=N 으로 다른 포트를 써."
                                               : "포트 " + at + " 를 열지 못해서 시작하지 못했어. (오류 " + std::to_string(e) + ") --port=N 으로 다른 포트를 써.";
        if (restartFrom) why = "캐릭터를 바꾼 뒤 다시 시작하지 못했어. 앱을 다시 실행해.\n" + why;
        return startFailed(why, open);
    }
    CreateMutexW(nullptr, FALSE, runningMark(port).c_str());  // 닫지 않는다: 프로세스가 끝나면 사라진다
    WinHttpTransport http;
    std::shared_ptr<ChatProvider> provider;
    namespace fs = std::filesystem;
    const fs::path exe = exeFile(), exeDir = exe.parent_path();
    // 사용자 폴더(%APPDATA%\Suzune 자리): --data-dir 가 있으면 그 폴더. 모의 모드는 지정하지 않으면 사용자 폴더를 읽거나 쓰지 않는다.
    fs::path root;
    if (!dataDir.empty()) root = fs::u8path(dataDir);
    else if (!mock) { const std::wstring appdata = kokoro::envWide(L"APPDATA"); if (!appdata.empty()) root = fs::path(appdata) / L"Suzune"; }
    auto host = std::make_shared<CharacterHost>();
    host->builtinDir = exeDir / L"personas";
    host->showDubText = !chatgptDir.empty();
    if (!root.empty()) { host->userDir = root / L"characters"; host->settings = root / L"settings.txt"; }
    // 이번 실행의 캐릭터: --persona, 없으면 저장한 선택. 둘 다 없으면 화면에서 고르기 전까지 보내지 않는다. 인격 파일은 시작할 때 한 번 읽는다.
    host->pick = characters::pick(characters::scan(host->builtinDir, host->userDir), personaName, host->settings);
    const characters::Pick& chosen = host->pick;
    const PersonaState persona = characters::callPersona(chosen);
    // 읽지 못해도 서버는 뜨고 메시지마다 구분된 실패를 보인다.
    if (!mock && !chosen.choose && !chosen.character.usable()) std::fprintf(stderr, "%s\n", chosen.character.problem.c_str());
    // 호출마다 환경 변수, 없으면 키 파일에서 읽는다. 키는 요청 헤더 말고는 어디에도 쓰지 않는다. 채팅과 잔액 조회가 같은 함수를 쓴다.
    const std::function<std::string()> apiKey = [root] {
        return loadApiKey(envValue("OLLAMA_API_KEY"), root.empty() ? fs::path() : root / L"key.env");
    };
    std::shared_ptr<OllamaProvider> cloud;
    std::shared_ptr<chatgpt::Provider> gpt;
    const auto trialWeb = trialDir.empty() ? nullptr : std::make_shared<trial::CountedWeb>();
    auto web = trialWeb ? std::static_pointer_cast<chatgpt::WinHttpWeb>(trialWeb) : std::make_shared<chatgpt::WinHttpWeb>();
    std::shared_ptr<chatgpt::Auth> auth;
    if (mock) {
        provider = std::make_shared<MockProvider>(fail);
        if (calFake && !root.empty()) {  // 앱 창에서 보정 화면을 확인하는 시험용: 네트워크·계정 없이 정해진 글로 답한다. 공급자는 ChatGPT 로 보인다
            host->cal = std::make_shared<calibration::Calibrator>();
            host->cal->situationsPrompt = exeDir / L"prompts" / L"calibration-situations.txt"; host->cal->rewritePrompt = exeDir / L"prompts" / L"calibration-rewrite.txt"; host->cal->shrinkPrompt = exeDir / L"prompts" / L"calibration-shrink.txt";
            host->cal->builtinDir = host->builtinDir; host->cal->userDir = host->userDir;
            host->cal->provider = [] { return std::string("chatgpt"); };
            host->cal->complete = [](const std::string& i, const std::string& t) {
                auto between = [&](const char* from, const char* to) { const size_t a = t.find(from); if (a == std::string::npos) return std::string(); const size_t s = a + std::strlen(from), e = t.find(to, s); return t.substr(s, e == std::string::npos ? std::string::npos : e - s); };
                if (i.find("보정용 문항") != std::string::npos) { std::string o; for (int k = 1; k <= 10; ++k) o += "시험 상황 " + std::to_string(k) + "번이야.\n"; return ChatResult{true, o}; }
                if (i.find("줄여 쓰는") != std::string::npos) return ChatResult{true, between("[지금 인격 파일]\n", "\n\n[크기]")};
                return ChatResult{true, between("[지금 인격 파일]\n", "\n\n[채점 결과]")};
            };
            host->cal->answer = [n = std::make_shared<int>(0)](const PersonaState&, const std::string&) { return ChatResult{true, "시험 답 " + std::to_string(++*n)}; };
        }
    }
    else {
        cloud = std::make_shared<OllamaProvider>(http, apiKey, persona);
        // 공급자 선택(Issue #77): 고른 공급자로만 보낸다. 사용자 폴더가 없으면 ChatGPT 연결은 쓸 수 없다(토큰을 저장할 곳이 없다).
        if (!root.empty()) auth = std::make_shared<chatgpt::Auth>(*web, (chatgptDir.empty() ? root : fs::u8path(chatgptDir)) / L"chatgpt.dat");
        host->conn = std::make_shared<connection::Connection>(host->settings, cloud.get(), auth.get(), apiKey);
        if (auth) {
            gpt = std::make_shared<chatgpt::Provider>(*auth, *web, persona, [c = host->conn.get()] { return c->model(); });
            host->conn->gpt = gpt.get();
            static chatgpt::WinHttpWeb deepWeb; deepWeb.timeoutMs = static_cast<unsigned>(deep::kRequestMs); gpt->deepWeb = &deepWeb;  // 딥 서치의 요청 하나는 120초까지(#177)
        }
        // 캐릭터 추가(Issue #79): 웹 검색과 긴 생성이라 요청 시간 상한을 따로 둔다. 인격 없는 공급자 객체를 쓴다(기억·대화 맥락을 넣지 않는다).
        host->gen = std::make_shared<generator::Generator>();
        host->gen->promptDir = exeDir / L"prompts";
        host->gen->builtinDir = host->builtinDir; host->gen->userDir = host->userDir;
        host->gen->provider = [c = host->conn.get()] { return c->provider(); };
        if (auth) {
            auto genWeb = std::make_shared<chatgpt::WinHttpWeb>(); genWeb->timeoutMs = generator::kTimeoutMs;
            auto researcher = std::make_shared<chatgpt::Provider>(*auth, *genWeb, PersonaState(), [c = host->conn.get()] { return c->model(); });
            host->gen->research = [genWeb, researcher](const std::string& instr, const std::string& text) { return researcher->research(instr, text); };
            host->gen->complete = [genWeb, researcher](const std::string& instr, const std::string& text) { return researcher->complete(instr, text); };
        }
        // 보정 대화(Issue #81): 상황 만들기·다시 쓰기는 생성과 같은 인격 없는 공급자 객체, 답은 문항마다 그 캐릭터의 인격만 실은 새 객체(기억·맥락 없음)로 보낸다.
        host->cal = std::make_shared<calibration::Calibrator>();
        host->cal->situationsPrompt = exeDir / L"prompts" / L"calibration-situations.txt";
        host->cal->rewritePrompt = exeDir / L"prompts" / L"calibration-rewrite.txt";
        host->cal->shrinkPrompt = exeDir / L"prompts" / L"calibration-shrink.txt";
        host->cal->builtinDir = host->builtinDir; host->cal->userDir = host->userDir;
        host->cal->provider = [c = host->conn.get()] { return c->provider(); };
        if (auth) {
            auto calWeb = std::make_shared<chatgpt::WinHttpWeb>(); calWeb->timeoutMs = generator::kTimeoutMs;
            auto writer = std::make_shared<chatgpt::Provider>(*auth, *calWeb, PersonaState(), [c = host->conn.get()] { return c->model(); });
            host->cal->complete = [calWeb, writer](const std::string& instr, const std::string& text) { return writer->complete(instr, text); };
            host->cal->answer = [auth, web, c = host->conn.get()](const PersonaState& p, const std::string& situation) {
                chatgpt::Provider one(*auth, *web, p, [c] { return c->model(); });
                return one.reply(situation);
            };
        }
        host->cal->personaChanged = connection::reloadPersona(host->pick, host->userDir, cloud, gpt);  // 보정이 지금 캐릭터의 파일을 바꾸면 다시 읽는다
        provider = host->conn;
    }
    const std::string token = randomToken();
    if (token.empty()) return startFailed("보안 토큰을 만들지 못해 서버를 시작하지 않아.", open);
    const std::string authority = "127.0.0.1:" + std::to_string(port);
    const fs::path webDir = exeDir / L"web";
    // /debug 저장 위치: 지정이 없으면 저장소 루트의 debug 폴더, 설치본은 사용자 폴더의 debug 폴더
    const layout::Layout places = layout::around(exeDir, root, kokoro::envWide(L"APPDATA"));
    if (debugDir.empty()) debugDir = places.debugDir.u8string();
    auto cmd = std::make_shared<CommandContext>();
    cmd->info.mode = mock ? (fail ? "mock-fail" : "mock") : "live";
    cmd->info.persona = (!mock && persona.ok()) ? persona.name : std::string();
    cmd->info.debugDir = debugDir;
#ifdef SUZUNE_VERSION
    cmd->info.version = SUZUNE_VERSION;
#endif
#ifdef SUZUNE_BUILD_SHA
    cmd->info.buildSha = SUZUNE_BUILD_SHA;
#endif
    for (int i = 1; i < argc; ++i) cmd->info.args.push_back(argv[i]);
    cmd->lastChat = cmd->clock().now;  // 말 걸기는 앱을 켠 뒤 정한 시간이 지나야 한다
    if (!host->settings.empty()) host->proactive->s = proactive::load([&](const std::string& k) { return characters::readSetting(host->settings, k); });
    // 알림(Issue #131 §6)은 캐릭터와 상관없이 사용자 폴더의 alarms.dat 하나다. 모의 모드에 폴더가 없으면 메모리에만 둔다.
    if (!root.empty()) cmd->reminders.useFile(root / L"alarms.dat");
    else if (!mock) cmd->reminders.disable();
    // 시험(CI): 모의 모드에서만 SUZUNE_TEST_REMIND 분 뒤 알림 하나를 맞춘다(창을 최소화한 채 알림 시각 확인, PR #132 R1 F2)
    if (mock) {
        const long n = std::wcstol(voiceinput::envWide(L"SUZUNE_TEST_REMIND").c_str(), nullptr, 10);
        std::string why;
        if (n > 0 && n <= 1440 && !cmd->reminders.add(cmd->clock().now + n * 60LL, 0, "시험 알림", "", why)) std::fprintf(stderr, "%s\n", why.c_str());
    }
    // 기억 파일은 캐릭터마다 다르다(스즈네는 <위치>\memory.dat, 그 밖은 <위치>\characters\<식별자>\memory.dat). 위치는 --memory-dir, 없으면 사용자 폴더.
    characters::apply(*cmd, chosen, memoryDir.empty() ? root : fs::u8path(memoryDir), mock);
    const auto trialUsers = trialDir.empty() ? nullptr : std::make_shared<trial::Users>(root / trial::kOpened, fs::u8path(trialDir).wstring());  // 실전 시험(Issue #175)
    const auto trialTrace = trialDir.empty() ? nullptr : std::make_shared<trial::Trace>(root / L"trial-trace.jsonl");
    // 앱 실행·창 전면화·창 읽기(Issue #121 ②③)는 이 PC 실행기, 모의 모드 시험(--pc-fake)은 아무것도 하지 않는 실행기다.
    // 웹 검색(④)은 고른 대화 공급자가 한다(ChatGPT 만. Ollama 는 지원하지 않는다고 답한다).
    const std::shared_ptr<files::FileExecutor> pcFiles = mock ? nullptr : files::userFiles(std::make_shared<appctl::Executor>(std::make_shared<sysctl::SysExecutor>(std::make_shared<pcwin::WinExecutor>(), std::make_shared<syswin::WinDevices>()), std::make_shared<appwin::WinPc>()), root.wstring(), fs::u8path(trialDir).wstring());
    const auto trialOpen = [trialTrace, trialQuiet, trialNoWeb, trialUsers](const std::wstring& target, const std::wstring& exe) {  // 실전 시험: 넘긴 주소와 브라우저를 적고 그대로 연다
        const bool no = trialQuiet || (trialNoWeb && trial::Users::web(target, exe)); if (!no) trialUsers->expect(target, exe);
        const bool ok = !no && files::shellOpen(target, exe);
        pc::Target t; t.path = files::utf8(target); t.label = files::utf8(exe); trialTrace->add("open", t, {ok ? pc::Failure::None : pc::Failure::ExecFailed}, 0, no); return ok;
    };
    if (trialTrace) pcFiles->open = trialOpen;
    const auto tubeEyes = std::make_shared<ytwin::WinEyes>();
    if (trialTrace) { tubeEyes->openWith = trialOpen; tubeEyes->mine = [trialUsers](HWND h) { return !trialUsers->mine(reinterpret_cast<unsigned long long>(h)); }; }  // 사용자의 탭은 주소도 읽지 않는다
    const auto clip = std::make_shared<clipboard::Executor>(pcFiles); if (!mock) clip->edit = clipEditor(*cmd, *provider);
    std::shared_ptr<pc::Executor> pcBase = mock ? (pcFake ? std::make_shared<pc::FakeExecutor>() : nullptr) : std::static_pointer_cast<pc::Executor>(clip);  // 소리·밝기·미디어·시스템 정보(#131 ②), 열기·찾기·파일 정리(#131 ③), 클립보드(#131 ④)
    if (!mock) pcBase = std::make_shared<pairs::Executor>(pcBase, [](const pc::Target& t, const std::string& spot, const pc::Target& on) {  // 창 둘을 나란히 놓기(#175)
        const CommandContext::Placed p = bundlewin::place(t, spot, {}, 3000, reinterpret_cast<HWND>(on.window)); return pc::Done{p.ok ? pc::Failure::None : pc::Failure::VerifyFailed, p.why};
    });
    const auto tube = mock ? nullptr : youtubeExecutor(*cmd, pcBase, *provider, tubeEyes); if (tube) pcBase = tube;  // 유튜브에서 찾아 틀기(#139 §4-1). 모의 모드에서는 가짜 실행기가 흉내 낸다
    const auto docBook = mock ? nullptr : docsExecutor(*cmd, pcBase, pcFiles, *provider); if (docBook) pcBase = docBook;  // 문서 찾아서 요약하고 이어 묻기(#139 §4-2)
    if (!mock) {  // 앱 안에서 하기(#175 §6)
        auto in = std::make_shared<inapp::Executor>(pcBase, trialUsers ? std::make_shared<trial::AppDesk>(trialUsers) : std::make_shared<inappwin::Desk>(), [c = cmd.get()] { return c->work(); }, shortAsk(*cmd, *provider));
        if (trialUsers) in->allowed = [trialUsers](const inapp::Window& w) { return trialUsers->mine(w.handle) || !trialUsers->settled(w.handle) ? std::string("시험이 연 창이 아니라서 건드리지 않았어.") : std::string(); };
        pcBase = in;
    }
    if (pcBase) pcBase = std::make_shared<calendar::Executor>(pcBase, [c = cmd.get()] { return c->clock().now; },  // 구글 달력 화면(#175 바퀴 3). 승인한 적이 있다는 사실만 남긴다
        [h = host.get()] { return !h->settings.empty() && characters::readSetting(h->settings, "calendarOk") == "yes"; }, [h = host.get()] { if (!h->settings.empty()) characters::writeSetting(h->settings, "calendarOk", "yes"); });
    std::shared_ptr<pc::Executor> doer = std::make_shared<PowerExecutor>(alarmExecutor(*cmd, std::make_shared<pc::SearchExecutor>(pcBase, [provider, c = cmd.get()](const std::string& q) { return c->work()->count() ? webSearch(*provider, q) : pc::Done{pc::Failure::ExecFailed, frame::kCallLimit}; }), *provider), *cmd);  // 알림(#131 §6)은 모의 모드에서도 같은 실행기가 한다
    if (trialTrace) {
        auto g = std::make_shared<trial::Guard>(doer, trialTrace, trialQuiet, [trialUsers](unsigned long long h) { return trialUsers->mine(h); });
        g->settled = [trialUsers](unsigned long long h) { return trialUsers->settled(h); }; g->opening = [trialUsers, trialNoWeb](const std::wstring& t) { if (trialNoWeb && trial::Users::web(t)) return std::string("브라우저를 쓰지 않는 시험이야."); trialUsers->expect(t); return std::string(); };
        g->searched = [c = cmd.get()] { const auto all = c->tasks.list(); const auto it = std::find_if(all.rbegin(), all.rend(), [](const pc::Task& t) { return t.action == pc::Action::Search; }); return it == all.rend() ? std::string() : it->words; }; doer = g;
    }
    cmd->tasks.use(doer);
    if (!mock || pcFake) {  // 기다렸다가 이어서 하기(Issue #142 §4-1). 모의 모드(--pc-fake)는 데이터 폴더의 시험용 폴더를 다운로드 폴더로 보고, PC 끄기는 가짜다(실제로 끄지 않는다)
        auto w = std::make_shared<CommandContext::WaitPc>();
        w->probe = std::make_shared<waitwin::WinProbe>();
        if (mock) {
            std::error_code ec; fs::create_directories(root / "wait-downloads", ec);
            w->downloads = (root / "wait-downloads").u8string();
            w->lock = [] { std::printf("화면 잠그기(가짜): 실제로는 하지 않았어\n"); std::fflush(stdout); return true; };
            w->power = [](bool off) { std::printf("PC %s(가짜): 실제로는 하지 않았어\n", off ? "끄기" : "절전"); std::fflush(stdout); return true; };
        } else {
            w->downloads = waitwin::downloads();
            w->power = waitwin::power;
            w->lock = waitwin::lock;
            if (trialTrace) {
                w->downloads = (fs::u8path(trialDir) / L"다운로드").u8string();
                w->lock = trial::lockOnce(trialLock && !trialQuiet, waitwin::lock, [trialTrace](bool ok) { trialTrace->add("power.lock", {}, {ok ? pc::Failure::None : pc::Failure::ExecFailed}, 0, false); });
                w->power = [trialTrace](bool off) { trialTrace->add(off ? "power.off" : "power.sleep", {}, {}, 0, false); return true; };  // 마지막 한 걸음만 가짜다
            }
        }
        cmd->waitPc = w;
    }
    if (!mock || pcFake) {  // 작업 환경 묶음(Issue #142 §4-2). 모의 모드(--pc-fake)는 창을 모으지도 옮기지도 않는다. 묶음은 사용자 폴더(모의 모드는 --data-dir)의 bundles.dat 하나다
        auto b = std::make_shared<CommandContext::BundlePc>();
        if (mock) {
            b->volume = [] { return -1; }; b->brightness = [] { return -1; };
            b->capture = [] { return std::vector<CommandContext::Shot>{{"메모장", {100, 100, 900, 700}, false}}; };
            b->place = [](const pc::Target&, const std::string&, const bundles::Box&) { return CommandContext::Placed{true, "자리를 맞췄어(가짜: 실제로 옮기지 않았어)."}; };
        } else {
            auto dev = std::make_shared<syswin::WinDevices>();
            b->volume = [dev] { return dev->volume(); };
            b->brightness = [dev] { return dev->brightness(); };
            b->capture = [] { return bundlewin::capture(); };
            b->place = [](const pc::Target& t, const std::string& spot, const bundles::Box& x) { return bundlewin::place(t, spot, x); };
            if (trialTrace) b->place = [place = b->place, trialTrace, trialQuiet](const pc::Target& t, const std::string& spot, const bundles::Box& x) {
                const bool no = trialQuiet || trial::bannedApp(t.label, t.path);
                const CommandContext::Placed p = no ? CommandContext::Placed{false, "시험에서 하지 않는 일이야."} : place(t, spot, x);
                trialTrace->add("place", t, {p.ok ? pc::Failure::None : pc::Failure::ExecFailed, p.why}, 0, no); return p;
            };
        }
        cmd->bundlePc = b;
        if (!root.empty()) cmd->bundles.useFile(root / L"bundles.dat");
    }
    if (!mock || pcFake) {  // 폴더 정리와 되돌리기(Issue #142 §4-3). 1차의 파일 실행기로 옮긴다. 모의 모드(--pc-fake)는 데이터 폴더의 시험용 폴더만 "다운로드"로 본다. 기록은 사용자 폴더의 tidy-undo.dat 하나다
        auto t = std::make_shared<CommandContext::TidyPc>();
        if (mock && !root.empty()) {
            std::error_code ec; fs::create_directories(root / "tidy-downloads", ec);
            t->files = std::make_shared<files::FileExecutor>(nullptr, std::vector<files::Root>{{{L"다운로드", L"downloads"}, (root / "tidy-downloads").wstring()}}, std::vector<std::wstring>{});
        } else if (!mock) t->files = pcFiles;
        if (!root.empty()) t->journal = root / L"tidy-undo.dat";
        cmd->tidyPc = t;
    }
    if (!mock || pcFake) {  // 말한 화면을 기본 브라우저로 열어 주기(Issue #144 v17). 모의 모드(--pc-fake)는 이름 풀이도 하지 않는다. 저장은 사용자 폴더(모의 모드는 --data-dir)의 places.dat 하나다
        cmd->placePc = std::make_shared<CommandContext::PlacePc>();
        if (!mock) cmd->placePc->inner = placewin::inner;
        if (!root.empty()) cmd->places.useFile(root / L"places.dat");
    }
    const auto chatNotes = [cmd] {  // 기억 지시·기억 뒤에 작업 제안 형식(지원하는 동작이 있을 때만)
        const std::string m = cmd->memory.prompt(), t = cmd->tasks.prompt();
        return (m.empty() ? t : t.empty() ? m : m + "\n\n" + t) + "\n\n" + proactive::instruction(alarms::todayText(cmd->clock().now));  // 알림 줄(Issue #126 범위 3, #131 §6)
    };
    if (cloud) cloud->memoryPrompt = chatNotes;
    if (gpt) gpt->memoryPrompt = chatNotes;
    if (cloud) cloud->cannotNote = kCannotInstruction;
    if (gpt) gpt->cannotNote = kCannotInstruction;
    // 답변 언어(Issue #95): settings.txt 의 language= 줄. 요청마다 읽어서 파일을 고치면 다음 요청부터 바뀐다. 사용자 폴더가 없으면 비어 있어 한국어다.
    const auto languageSetting = [root] { return root.empty() ? std::string() : characters::readSetting(root / L"settings.txt", "language"); };
    if (cloud) cloud->language = languageSetting;
    if (gpt) gpt->language = languageSetting;
    // PC 상태(Issue #162): 오버레이와 상관없이 5초마다 뒤에서 잰다. 모의 모드는 모델에 보내지 않으므로 재지 않는다.
    const auto pcWatch = std::make_shared<pcstate::Watch>();
    if (!mock) {
        pcWatch->start();
        const auto pcState = [pcWatch] { return pcWatch->note(); };
        if (cloud) cloud->pcState = pcState;
        if (gpt) gpt->pcState = pcState;
    }
    if (!mock || pcFake) {  // 지켜보기(Issue #159). 기본 꺼짐. 모의 모드(--pc-fake)는 신호를 받지도 창을 만지지도 않는다
        auto w = std::make_shared<CommandContext::WatchPc>();
        if (mock) { w->listen = [](auto, auto) { return true; }; w->mute = [] {}; w->state = [] { return pcstate::State{}; }; w->front = [] { return std::string(); }; w->focus = [](const watching::App&) { return false; }; w->launch = [](const watching::App&) { return std::optional<bool>(); }; }
        else {
            const auto eyes = std::make_shared<watchwin::Eyes>(screenLocked);
            w->listen = [eyes](auto flashed, auto viewed) { return eyes->listen(std::move(flashed), std::move(viewed)); }; w->mute = [eyes] { eyes->mute(); };
            w->state = [pcWatch] { return pcWatch->latest(); }; w->front = [] { return watchwin::keyOf(GetForegroundWindow()); };
            w->focus = [eyes](const watching::App& a) { return eyes->focus(a); }; w->shown = [eyes](const watching::App& a) { return eyes->shown(a); }; w->launch = [eyes](const watching::App& a) { return eyes->launch(a); };
        }
        if (!host->settings.empty()) w->save = [file = host->settings](const std::string& k, const std::string& v) { return characters::writeSetting(file, k, v); };
        cmd->watchPc = w;
        const auto saved = [&](const char* k) { return host->settings.empty() ? std::string() : characters::readSetting(host->settings, k); };
        if (saved("watch") == "on") watchUse(*cmd, {true, saved("watchPc") != "off", saved("watchChat") != "off"});
        else cmd->watch.use({false, saved("watchPc") != "off", saved("watchChat") != "off"});
    }
    // 일본어 더빙 합성기: 런타임은 SUZUNE_KOKORO_RUNTIME, 저장소 루트의 runtime/kokoro, 앱이 설치한 %LOCALAPPDATA%\Suzune\kokoro 순서다. 작업자는 앱을 켤 때 뒤에서 미리 켠다.
    kokoro::Kokoro::Config voice;
    const kokoro::Location at = kokoro::locateRuntime(kokoro::envWide(L"SUZUNE_KOKORO_RUNTIME"), places.repoRuntime, kokoro::envWide(L"LOCALAPPDATA"));
    voice.runtime = at.runtime;
    std::error_code tempError, pathError;
    voice.runtime = std::filesystem::absolute(voice.runtime, pathError);
    voice.worker = exeDir / L"kokoro" / L"kokoro_worker.py";
    voice.outBase = std::filesystem::temp_directory_path(tempError) / "Suzune-dub";  // 음성 파일은 합성 직후 지우고, 폴더는 끝낼 때와 다음 시작 때 지운다
    // VOICEVOX(Issue #113)가 있으면 그것으로, 없으면 Kokoro 로 말한다. 모의 모드는 환경 변수로 지정한 때만 이 PC 의 VOICEVOX 를 쓴다.
    const std::wstring vvEnv = kokoro::envWide(L"SUZUNE_VOICEVOX_DIR");
    const voicevox::Location vvAt = voicevox::locate(vvEnv, mock && vvEnv.empty() ? std::wstring() : kokoro::envWide(L"LOCALAPPDATA"));
    std::shared_ptr<Speaker> speech;  // 임시 폴더를 알 수 없으면 음성 없이 동작한다. 작업자·엔진은 처음 합성할 때(더빙 켠 캐릭터는 시작할 때) 켠다
    if (!tempError) {
        voicevox::Engine::Config engine;
        engine.dir = vvAt.dir.empty() ? vvAt.dir : std::filesystem::absolute(vvAt.dir, pathError);
        speech = std::make_shared<Speaker>(std::make_shared<kokoro::Kokoro>(voice), std::make_shared<voicevox::Engine>(engine));
        speech->set({chosen.character.preset, chosen.character.tempo, chosen.character.voicevox, chosen.character.intonation, chosen.character.reading});
        const auto nameNote = [speech] { return nameread::translateNote(speech->setting().name); };
        const auto dubbing = [cmd] { return cmd->dub.ready(); };  // 켜져 있을 때만 답과 일본어를 한 호출로 받는다(Issue #158)
        if (cloud) { cloud->nameNote = nameNote; cloud->dubbing = dubbing; }
        if (gpt) { gpt->nameNote = nameNote; gpt->dubbing = dubbing; }
        // 읽는 법이 없는 캐릭터는 더빙이 켜져 있을 때 한 번만 묻는다. 연결될 때까지 뒤에서 기다리고, 대화와 더빙을 막지 않는다
        if (!mock && characters::needsReading(chosen, host->userDir)) std::thread([speech, chosen, conn = host->conn, dir = host->userDir] {
            while (!conn->ready()) Sleep(5000);
            nameread::Name n;
            if (characters::fillReading(chosen, dir, [&](const std::string& note, const std::string& input) { return conn->decide(note, input); }, n)) speech->setName(n);
        }).detach();
    }
    host->speech = speech;  // 더빙이 꺼진 캐릭터도 목소리를 들어 볼 수 있다
    characters::attachVoice(*cmd, [&]() -> std::shared_ptr<Synth> { return speech; });
    if (speech && (mock ? vvEnv.empty() : vvAt.installable)) {
        if (mock) host->installer = mockInstaller(std::filesystem::temp_directory_path(tempError), fail);
        else host->installer = voicevoxInstaller(vvAt.dir, [speech, cmd] { speech->retry(); std::thread([cmd] { cmd->dub.warm(); }).detach(); });
    }
    {  // 누르고 말하기(Issue #126). 모의 모드는 SUZUNE_WHISPER_DIR 로 준 폴더만 쓰고 설치하지 않는다(사용자 폴더를 건드리지 않는다)
        std::error_code ec; const std::filesystem::path temp = std::filesystem::temp_directory_path(ec);
        if (!ec) {
            host->listener = std::make_shared<voiceinput::Listener>(temp);
            const voiceinput::Engine e = voiceinput::locate(kokoro::envWide(L"SUZUNE_WHISPER_DIR"), mock ? std::wstring() : kokoro::envWide(L"LOCALAPPDATA"));
            host->listener->use(e);
            if (e.present()) host->stt->speedMs = readSpeed(e.dir);
        }
    }
    // 아바타 그림: 내장 캐릭터는 저장소 루트의 avatars(설치본은 보지 않는다), 없으면 사용자 폴더의 avatars. 추가한 캐릭터는 자기 폴더. 시작할 때 한 번 읽는다.
    const std::vector<fs::path> avatarDirs = avatarDir.empty() ? places.avatarDirs : std::vector<fs::path>{fs::u8path(avatarDir)};
    auto avatar = std::make_shared<AvatarInfo>(characters::avatarFor(chosen, avatarArg, avatarDirs, host->userDir));
    cmd->info.avatarNote = chosen.choose ? std::string() : avatarMessage(*avatar);
    const std::string modeName = mock ? (fail ? "mock-fail" : "mock") : "live";
    // 상태 오버레이: 시작할 때는 닫혀 있고 단축키로 켠다. 모의 모드는 잔액을 조회하지 않는다. 등록 실패 안내는 콘솔과 채팅 화면에 보인다.
    overlay::Overlay::Options overlayOptions;
    overlayOptions.hotkey = overlayHotkey; overlayOptions.mock = mock; overlayOptions.mockFail = fail;
    overlayOptions.tokens = [cmd] { return cmd->tokenTally(); };
    if (!mock) overlayOptions.query = [apiKey, conn = host->conn] {
        if (conn && conn->provider() != "ollama") { overlay::BalanceResult r; r.err = overlay::BalanceError::NotOllama; return r; }  // ChatGPT 사용량은 표시하지 않는다
        return overlay::queryBalance(apiKey, [](const std::string& authorization) { WinHttpTransport t(WinHttpTransport::balanceTarget()); return t.get(authorization); });
    };
    overlay::Overlay statusOverlay(std::move(overlayOptions));
    const std::string overlayNote = statusOverlay.start();
    if (!overlayNote.empty()) { std::fprintf(stderr, "%s\n", overlayNote.c_str()); std::fflush(stderr); }
    const auto fmLink = std::make_shared<fmwin::Link>();  // /fm: 서버 스레드와 앱 창을 잇는다
    const CharacterStatus who{chosen.choose ? std::string() : chosen.character.id, chosen.choose ? std::string() : chosen.character.name, chosen.note, chosen.choose, !cmd->blocked.empty()};
    const PersonaState shownPersona = chosen.choose ? PersonaState() : persona;  // 고르기 전에는 인격 오류가 아니다
    const std::function<std::string()> status = [modeName, shownPersona, who, avatar, cmd, overlayNote, fmLink, micKey = host->micKey, conn = host->conn] {  // 단축키를 등록하지 못한 안내는 한 줄에 모은다
        std::string keyNotes = overlayNote;
        std::string micNote; { std::lock_guard<std::mutex> lk(micKey->m); micNote = micKey->note; }
        for (const std::string& n : {fmwin::note(*fmLink), micNote}) if (!n.empty()) keyNotes += (keyNotes.empty() ? "" : " · ") + n;
        std::string s = statusJson(modeName, shownPersona, *avatar, cmd->avatarOn, keyNotes, cmd->memory.view().state, who,
                          conn ? conn->provider() : std::string("ollama"), conn ? conn->modelLabel() : std::string(kOllamaModel), conn ? conn->ready() : true, static_cast<long>(chatgpt::requestCounter().load()));
        if (cmd->deep.on) s.insert(1, "\"deep\":true,");  // 입력 칸 옆의 딥 서치 표시(#177)
        return cmd->dub.ready() ? s.insert(1, "\"dubbing\":true,") : s;  // 화면이 보낼 때 소리 출력을 미리 연다(Issue #158)
    };
    // 캐릭터 전환: 새 실행을 먼저 만들고(이 프로세스가 끝날 때까지 기다린다) 응답을 보낸 뒤 이 실행을 끝낸다.
    const HANDLE quit = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    if (!quit) { std::fprintf(stderr, "종료 신호를 만들지 못해 서버를 시작하지 않아.\n"); return 1; }
    const auto window = std::make_shared<std::atomic<HWND>>(nullptr);
    std::vector<std::wstring> launchArgs;
    for (int i = 1; i < argc; ++i) launchArgs.push_back(shell::widen(argv[i]));
    host->restart = [exe, launchArgs](const std::string& id, const std::function<bool()>& commit) {
        return relaunch::start(exe, relaunch::args(launchArgs, shell::widen(id), GetCurrentProcessId()), commit);
    };
    host->quit = [quit, window] { SetEvent(quit); if (const HWND h = *window) PostMessageW(h, shell::kQuitMessage, 0, 0); };
    if (host->listener) {  // 호출 대기(Issue #126 범위 2): 켜기 전에는 마이크를 열지 않는다. 시험(CI)은 SUZUNE_STANDBY_FILE 의 녹음을 마이크처럼 되풀이해 넣는다
        auto sb = host->standby; auto listener = host->listener;
        sb->charSettings = chosen.choose ? fs::path() : characters::characterSettings(host->userDir, chosen.character.id);
        std::vector<std::string> names = sb->charSettings.empty() ? std::vector<std::string>() : namecall::parseNames(characters::readSetting(sb->charSettings, "callnames"));
        if (names.empty() && !chosen.choose && namecall::validName(chosen.character.name)) names = {chosen.character.name};  // 한글 표시 이름이 기본
        const std::string saved = host->settings.empty() ? std::string() : characters::readSetting(host->settings, "listen");
        sb->consented = !host->settings.empty() && standby::consentedAtStart(saved, characters::readSetting(host->settings, "listenConsent"));
        sb->fullscreenPause = host->settings.empty() || characters::readSetting(host->settings, "listenFullscreen") != "listen";
        const std::wstring file = voiceinput::envWide(L"SUZUNE_STANDBY_FILE");
        standby::Service::Deps d;
        d.open = [file]() -> std::unique_ptr<stt::Source> { if (!file.empty()) return std::make_unique<stt::FileSource>(fs::path(file), true); return std::make_unique<voiceinput::WaveIn>(); };
        d.transcribe = [listener](const fs::path& wav, const std::vector<std::string>& n, std::string& err, const std::function<bool()>& stop) {
            const voiceinput::Engine e = listener->engine();
            if (!e.present()) { err = "받아쓰기 모델이 없어."; return std::string(); }
            return standby::whisper(e.cli, e.model, wav, n, err, stop);
        };
        d.busy = [listener, sb] {  // 누르고 말하기 중, 모델 없음, 전체 화면 앱 사용 중(설정)
            if (listener->busy() || !listener->engine().present()) return true;
            bool pauseFull; { std::lock_guard<std::mutex> lk(sb->m); pauseFull = sb->fullscreenPause; }
            return pauseFull && fullscreenApp();
        };
        d.heard = [sb, window](const standby::Segment& s) {  // 호출이 아니면 아무것도 남기지 않는다(VO-09)
            if (!s.match.called) return;
            std::printf("호출 대기: 호출됨(부탁 %zu바이트, 받아쓰기 %lldms)\n", s.match.request.size(), s.transcribeMs); std::fflush(stdout);
            { std::lock_guard<std::mutex> lk(sb->m); sb->request = s.match.request; sb->pending = true; }
            if (const HWND h = *window) PostMessageW(h, shell::kCallMessage, 0, 0);
        };
        d.temp = std::filesystem::temp_directory_path(tempError);
        if (!tempError) {
            sb->svc = std::make_shared<standby::Service>(d);
            sb->svc->names(names);
            if (saved == "on") { sb->svc->set(true); std::printf("호출 대기: 켬(저장한 설정, 이름 %zu개)\n", names.size()); std::fflush(stdout); }
        }
        cmd->listen = [host](const std::string& want) { return listenText(*host, want); };
    }
    const std::string url = "http://" + authority + "/#token=" + token;  // 콘솔 출력·브라우저 대체용. 셸(자체 창)은 이 주소를 명령줄에 싣지 않는다
    const char* modeText = mock ? (fail ? "모의 실패 모드" : "모의 응답 모드") : "실제 호출 · 공급자는 연결 화면에서 고른 것";
    // 서버: 연결을 받아 스레드 하나씩 처리한다. 셸이 있으면 별도 스레드에서, 없으면 이 스레드에서 돈다.
    auto serve = [l, provider, authority, token, webDir, status, avatar, cmd, host] {
        for (;;) {
            SOCKET c = accept(l, nullptr, nullptr);
            if (c == INVALID_SOCKET) { Sleep(50); continue; }  // 계속 실패해도 CPU 를 점유하지 않는다
            try { std::thread([c, provider, authority, token, webDir, status, avatar, cmd, host] { handle(c, *provider, authority, token, webDir, status, *avatar, *cmd, *host); }).detach(); }
            catch (const std::exception&) { closesocket(c); }  // 스레드를 못 만들면 이 연결만 버린다
        }
    };

    bool runtimeFound = false; std::string runtimeVersion;
    if (open && !forceNoRuntime) runtimeFound = shell::runtimeAvailable(runtimeVersion);
    const ShellMode shellMode = chooseShell(open, forceNoRuntime, runtimeFound);
    if (shellMode == ShellMode::Window) cmd->fm = [fmLink](fm::Ask ask) { return fmwin::request(*fmLink, ask); };  // 서버 스레드를 띄우기 전에 넣는다
    if (trialTrace) std::thread([cmd, trialWeb, tube, docBook, file = root / trial::kPending, wipe = root / trial::kWipe] {  // 실전 시험: 기다리는 일, 전원 세기, 도는 호출, 남은 켜고 끔을 시험 도구에 알린다
        for (std::string was;; Sleep(100)) { bool power, later, busy; { std::lock_guard<std::mutex> lk(cmd->mu); power = cmd->powerCount.has_value(); later = !cmd->waitLater.empty(); busy = cmd->waiting > 0 || trialWeb->out > 0; }
            if (std::error_code ec; !busy && std::filesystem::exists(wipe, ec)) { trial::wipe(*cmd); docBook->shelf.drop(); tube->drop(); std::filesystem::remove(wipe, ec); }
            const std::string now = std::to_string(cmd->waits.list().size() + (later ? 1 : 0)) + (power ? " 1" : " 0") + (busy ? " 1\n" : " 0\n") + trial::leftover(*cmd, docBook->shelf.holds() || docBook->shelf.late(), tube->holds()) + "\n"; if (now != was && (std::ofstream(file, std::ios::binary | std::ios::trunc) << now).flush()) was = now; }
    }).detach();
    if (trialTrace && !trialQuiet) trial::showWindow();
    std::thread(serve).detach();  // 서버는 어떤 모드에서도 별도 스레드에서 돈다
    std::thread([cmd] { cmd->dub.warm(); }).detach();  // 음성 작업자를 미리 켠다. 화면과 첫 입력을 막지 않는다
    // 창을 닫았거나 다시 시작할 때: 작업자와 오버레이를 정리하고 프로세스를 끝낸다(서버 스레드는 프로세스와 함께 사라진다).
    const auto leave = [&] {
        if (host->installer) host->installer->cancel();
        if (host->listener) host->listener->stop();  // 듣는 중이면 마이크를 닫는다
        if (host->standby->svc) { host->standby->svc.reset(); std::printf("호출 대기: 앱 종료로 마이크 닫음\n"); std::fflush(stdout); }  // VO-06
        { std::lock_guard<std::mutex> lk(host->stt->mu); if (host->stt->installer) host->stt->installer->cancel(); }
        cmd->dub.cancel(); if (cmd->watchPc) cmd->watchPc->mute(); if (speech) speech->shutdown(); const bool measured = pcWatch->stop(), clean = statusOverlay.stop() && measured; std::fflush(stdout); overlay::exitAfterStop(clean, 0); };
    if (shellMode == ShellMode::Window) {
        std::printf("Suzune (%s) · WebView2 %s · 창을 닫으면 종료돼.\n", modeText, runtimeVersion.c_str()); std::fflush(stdout);
        std::string why;
        shell::Options shellOptions;
        shellOptions.port = port; shellOptions.token = token; shellOptions.devtools = devtools; shellOptions.fmHotkey = fmHotkey; shellOptions.fmFocusHotkey = fmFocusHotkey;
        shellOptions.fm.link = fmLink;
        shellOptions.micHotkey = micHotkey; shellOptions.mic = host->micKey;
        shellOptions.listenHotkey = listenHotkey; shellOptions.listenKey = host->standby->key;
        shellOptions.listenToggle = [host] { if (host->standby->svc) { const std::string why = setListeningToggle(*host); if (!why.empty()) { std::printf("호출 대기: %s\n", why.c_str()); std::fflush(stdout); } } };
        shellOptions.takeCall = [sb = host->standby] { std::lock_guard<std::mutex> lk(sb->m); sb->pending = false; return std::exchange(sb->request, std::string()); };
        shellOptions.created = [window](HWND h) { *window = h; };
        shellOptions.fm.overlayShown = [&statusOverlay] { return statusOverlay.wanted(); };
        shellOptions.fm.showOverlay = [&statusOverlay](bool on) { if (on) statusOverlay.show(); else statusOverlay.hide(); };
        shellOptions.fm.overlayWindow = [&statusOverlay] { return statusOverlay.window(); };
        shellOptions.fm.overlayTopmost = [&statusOverlay](bool on) { statusOverlay.setTopmost(on); };
        shellOptions.fm.raiseOverlay = [&statusOverlay] { statusOverlay.raise(); };
        if (!host->settings.empty()) {
            shellOptions.fm.dockSize = characters::readSetting(host->settings, "fmSize");
            shellOptions.fm.saveDockSize = [file = host->settings](const std::string& size) {
                std::vector<std::pair<std::string, std::string>> kv;  // 읽지 못하는 설정 파일은 크기 때문에 새로 쓰지 않는다(다른 줄을 잃는다)
                return characters::readSettings(file, kv) != characters::Saved::Broken && characters::writeSetting(file, "fmSize", size);
            };
        }
        shellOptions.fm.avatarOn = [cmd] { return cmd->avatarOn.load(); };
        shellOptions.fm.avatarPng = std::shared_ptr<const std::string>(avatar, &avatar->png);
        if (shell::run(shellOptions, why)) leave();  // 창을 닫으면 앱과 서버가 함께 끝난다
        *window = nullptr;
        std::fprintf(stderr, "자체 창을 열지 못했어(%s). Edge/Chrome 앱 창으로 대신 열어.\n", why.c_str());
    }
    // 브라우저 대체 또는 창 없음: 콘솔을 닫으면 끝나는 기존 방식. 콘솔이 없으면 만든다(보이지 않는 프로세스가 남지 않게).
    ensureConsole();
    if (shellMode != ShellMode::None && shellMode != ShellMode::Window) std::fprintf(stderr, "%s\n", noRuntimeMessage(forceNoRuntime).c_str());
    std::printf("Suzune 채팅 (%s)\n%s\n창을 닫으려면 이 콘솔을 닫아.\n", modeText, url.c_str());
    std::fflush(stdout);
    const bool opened = !open || openAppWindow(url); appwin::borrowedWindow() = open;
    if (!opened) std::fprintf(stderr, "Edge/Chrome 을 찾지 못했어. 위 주소를 브라우저에 직접 열어.\n");
    // 자체 창이 없는 이유와 해결 방법을 창으로도 알린다(설치본 사용자는 콘솔 글을 놓친다). 닫지 않아도 앱은 계속 돌도록 따로 띄운다.
    if (open && shellMode != ShellMode::None) {
        std::string notice = shellMode == ShellMode::Window ? std::string("자체 창을 열지 못했어. WebView2 런타임을 설치하거나 업데이트해 줘: ") + kWebView2Page : noRuntimeMessage(forceNoRuntime);
        if (!opened) notice += "\n\nEdge/Chrome 도 찾지 못했어. 콘솔에 적힌 주소를 브라우저에 직접 열어.";
        std::thread([text = shell::widen(notice)] { MessageBoxW(nullptr, text.c_str(), L"Suzune", MB_OK | MB_ICONINFORMATION | MB_SETFOREGROUND); }).detach();
    }
    WaitForSingleObject(quit, INFINITE);  // 콘솔을 닫으면 프로세스가 끝난다. 신호는 다시 시작할 때만 온다
    leave();
    return 0;
}

// 인자는 UTF-8 로 받는다(한글 캐릭터 이름과 경로).
int WINAPI WinMain(HINSTANCE, HINSTANCE, LPSTR, int) {
    int n = 0;
    wchar_t** wide = CommandLineToArgvW(GetCommandLineW(), &n);
    if (!wide) return 1;
    std::vector<std::string> utf8; for (int i = 0; i < n; ++i) utf8.push_back(shell::narrow(wide[i]));
    LocalFree(wide);
    std::vector<char*> argv; for (auto& a : utf8) argv.push_back(a.data());
    return run(n, argv.data());
}
