// 로컬 웹 UI 채팅 서버. 참고: CPP_A web_server.hpp (소켓 바인드·SO_EXCLUSIVEADDRUSE·요청 처리 개념), 코드는 새로 작성.
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <bcrypt.h>
#include <algorithm>
#include <filesystem>
#include <cstdio>
#include <fstream>
#include <memory>
#include <sstream>
#include <string>
#include <thread>
#include "chat.hpp"
#include "commands.hpp"
#include "keyfile.hpp"
#include "persona.hpp"
#include "avatar.hpp"
#include "status.hpp"
#include "winhttp.hpp"
#include "guard.hpp"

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

void respond(SOCKET s, int code, const char* type, const std::string& body) {
    const char* reason = code == 200 ? "OK" : code == 403 ? "Forbidden" : code == 404 ? "Not Found" : "Bad Request";
    std::string all = "HTTP/1.1 " + std::to_string(code) + " " + reason + "\r\nContent-Type: " + type +
        "\r\nContent-Length: " + std::to_string(body.size()) + "\r\nCache-Control: no-store\r\nX-Content-Type-Options: nosniff\r\n"
        "Content-Security-Policy: default-src 'none'; script-src 'self'; style-src 'self'; connect-src 'self'; img-src blob:; base-uri 'none'; form-action 'none'; frame-ancestors 'none'\r\n"
        "Connection: close\r\n\r\n" + body;
    for (size_t sent = 0; sent < all.size();) {
        int n = send(s, all.data() + sent, static_cast<int>(all.size() - sent), 0); if (n <= 0) return;
        sent += static_cast<size_t>(n);
    }
}

std::string envValue(const char* name) {  // 없거나 읽지 못하면 빈 문자열
    DWORD need = GetEnvironmentVariableA(name, nullptr, 0);  // NUL 포함 길이. 없으면 0
    if (need == 0) return {};
    std::string k(need, '\0'); DWORD n = GetEnvironmentVariableA(name, k.data(), need);
    if (n == 0 || n >= need) return {};
    k.resize(n); return k;
}

std::string exeDir() {
    char p[MAX_PATH]; GetModuleFileNameA(nullptr, p, MAX_PATH);
    std::string s = p; return s.substr(0, s.find_last_of("\\/"));
}

// 화면 파일은 이 세 개뿐이다(경로를 받아 파일을 여는 일이 없다). web/ 아래 같은 이름의 파일을 읽는다.
struct Asset { const char* path; const char* file; const char* type; };
const Asset kAssets[] = {{"/", "index.html", "text/html; charset=utf-8"}, {"/app.css", "app.css", "text/css; charset=utf-8"},
                         {"/app.js", "app.js", "text/javascript; charset=utf-8"}};

void handle(SOCKET s, ChatProvider& provider, const std::string& authority, const std::string& token, const std::string& webDir, const std::function<std::string()>& status, const AvatarInfo& avatar, CommandContext& cmd) {
    DWORD timeout = 3000;  // 데이터를 안 보내는 예비 연결이 서버를 붙잡지 않게 한다
    setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, reinterpret_cast<char*>(&timeout), sizeof timeout);
    Request r;
    if (readRequest(s, r)) {
        const char* json = "application/json; charset=utf-8";
        if (!originAllowed(r, authority)) respond(s, 403, json, R"({"ok":false,"error":"허용되지 않는 요청이야."})");
        else if (r.method == "GET" && std::any_of(std::begin(kAssets), std::end(kAssets), [&](const Asset& a) { return r.path == a.path; })) {
            const Asset& a = *std::find_if(std::begin(kAssets), std::end(kAssets), [&](const Asset& x) { return r.path == x.path; });
            std::ifstream f(webDir + "\\" + a.file, std::ios::binary); std::stringstream ss; ss << f.rdbuf();
            if (f) respond(s, 200, a.type, ss.str()); else respond(s, 404, json, R"({"ok":false,"error":"화면 파일이 없어."})");
        } else if (r.method == "POST" && r.path == "/api/status") {  // 상태줄용. 채팅과 같은 출처·토큰 검사를 거친다
            if (!apiAllowed(r, authority, token)) respond(s, 403, json, R"({"ok":false,"error":"세션 인증이 필요해."})");
            else respond(s, 200, json, status());
        } else if (r.method == "POST" && r.path == "/api/avatar") {  // 패널 열기·닫기 단추. /2dOn·/2dOff 와 같은 상태(cmd.avatarOn)를 쓴다
            if (!apiAllowed(r, authority, token)) respond(s, 403, json, R"({"ok":false,"error":"세션 인증이 필요해."})");
            else if (r.body == "on" || r.body == "off") { cmd.avatarOn = r.body == "on"; respond(s, 200, json, status()); }
            else respond(s, 400, json, R"({"ok":false,"error":"on 또는 off 만 받아."})");
        } else if (r.method == "POST" && r.path == "/avatar/portrait") {  // 그림은 이 고정 경로 하나로만 나간다. 요청에서 파일 이름·경로를 받지 않는다
            if (!apiAllowed(r, authority, token)) respond(s, 403, json, R"({"ok":false,"error":"세션 인증이 필요해."})");
            else if (!avatar.servable()) respond(s, 404, json, R"({"ok":false,"error":"아바타 그림이 없어."})");
            else respond(s, 200, "image/png", avatar.png);
        } else if (r.method == "POST" && r.path == "/api/chat") {
            if (!apiAllowed(r, authority, token)) respond(s, 403, json, R"({"ok":false,"error":"세션 인증이 필요해."})");
            else {
                auto res = handleInput(provider, cmd, r.body);  // "/" 명령은 모델을 부르지 않는다
                respond(s, 200, json, res.ok ? std::string("{\"ok\":true,") + (res.system ? "\"system\":true," : "") + "\"avatarOn\":" + (cmd.avatarOn ? "true," : "false,") + "\"reply\":\"" + jsonEscape(res.text) + "\"}"
                                             : "{\"ok\":false,\"error\":\"" + jsonEscape(res.text) + "\"}");
            }
        } else respond(s, 404, json, R"({"ok":false,"error":"없는 경로야."})");
    }
    closesocket(s);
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

int main(int argc, char** argv) {
    SetConsoleOutputCP(CP_UTF8);  // 인자 오류 메시지도 UTF-8 로 출력한다
    bool fail = false, mock = false, open = true; unsigned port = 8765; std::string personaName = "suzune", debugDir, avatarArg, avatarDir;
    for (int i = 1; i < argc; ++i) {
        std::string a = argv[i];
        if (a == "--mock-fail") { fail = true; mock = true; }
        else if (a == "--mock") mock = true;
        else if (a.rfind("--debug-dir=", 0) == 0) {
            debugDir = a.substr(12);
            if (debugDir.empty()) { std::fprintf(stderr, "올바른 debug 폴더를 지정해.\n"); return 2; }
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
        else if (a == "--no-open") open = false;
        else if (a.rfind("--port=", 0) == 0) {
            auto n = a.substr(7);
            if (n.empty() || n.size() > 5 || n.find_first_not_of("0123456789") != std::string::npos || std::stoul(n) < 1024 || std::stoul(n) > 65535) { std::fprintf(stderr, "올바른 포트를 지정해.\n"); return 2; }
            port = static_cast<unsigned>(std::stoul(n));
        } else { std::fprintf(stderr, "지원하지 않는 옵션: %s\n", a.c_str()); return 2; }
    }
    WSADATA wsa{}; if (WSAStartup(MAKEWORD(2, 2), &wsa)) { std::fprintf(stderr, "네트워크 초기화 실패\n"); return 1; }
    SOCKET l = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (l == INVALID_SOCKET) { std::fprintf(stderr, "소켓을 만들지 못했어. (오류 %d)\n", WSAGetLastError()); return 1; }
    BOOL excl = TRUE; setsockopt(l, SOL_SOCKET, SO_EXCLUSIVEADDRUSE, reinterpret_cast<char*>(&excl), sizeof excl);
    sockaddr_in addr{}; addr.sin_family = AF_INET; addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK); addr.sin_port = htons(static_cast<u_short>(port));
    if (bind(l, reinterpret_cast<sockaddr*>(&addr), sizeof addr) == SOCKET_ERROR || listen(l, 8) == SOCKET_ERROR) {
        int e = WSAGetLastError();
        if (e == WSAEADDRINUSE) std::fprintf(stderr, "포트 %u 가 사용 중이야. 다른 프로세스는 건드리지 않았어. --port=N 으로 다른 포트를 써.\n", port);
        else std::fprintf(stderr, "포트 %u 를 열지 못했어. (오류 %d) --port=N 으로 다른 포트를 써.\n", port, e);
        return 1;
    }
    WinHttpTransport http;
    std::shared_ptr<ChatProvider> provider;
    PersonaState persona;
    if (!mock) {  // 인격 파일은 실행 파일 옆 personas/ 에서 읽는다. 실패해도 서버는 뜨고 메시지마다 구분된 실패를 보인다.
        persona = loadPersona(exeDir() + "\\personas", personaName);
        if (!persona.ok()) std::fprintf(stderr, "%s\n", personaErrorText(persona.err).c_str());
    }
    if (mock) provider = std::make_shared<MockProvider>(fail);
    else provider = std::make_shared<OllamaProvider>(http, [] {  // 호출마다 환경 변수, 없으면 키 파일에서 읽는다. 키는 어디에도 쓰지 않는다
        std::string appdata = envValue("APPDATA");
        return loadApiKey(envValue("OLLAMA_API_KEY"), appdata.empty() ? std::string() : appdata + "\\Suzune\\key.env");
    }, persona);
    const std::string token = randomToken();
    if (token.empty()) { std::fprintf(stderr, "보안 토큰을 만들지 못해 서버를 시작하지 않아.\n"); return 1; }
    const std::string authority = "127.0.0.1:" + std::to_string(port), webDir = exeDir() + "\\web";
    // /debug 저장 위치: 지정이 없으면 실행 파일 폴더의 상위 폴더 아래 debug\ (빌드가 <저장소>uild\ 에 있으면 저장소 루트)
    if (debugDir.empty()) debugDir = (std::filesystem::path(exeDir()).parent_path() / "debug").string();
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
    // 아바타 그림: 기본 폴더는 실행 파일 폴더의 상위(저장소 루트) 아래 avatars, 없으면 %APPDATA%\\Suzune\\avatars. 시작할 때 한 번 읽는다.
    std::vector<std::string> avatarDirs;
    if (!avatarDir.empty()) avatarDirs.push_back(avatarDir);
    else {
        avatarDirs.push_back((std::filesystem::path(exeDir()).parent_path() / "avatars").string());
        std::string appdata = envValue("APPDATA"); if (!appdata.empty()) avatarDirs.push_back(appdata + "\\Suzune\\avatars");
    }
    auto avatar = std::make_shared<AvatarInfo>(loadAvatar(avatarDirs, avatarName(avatarArg, personaName)));
    cmd->info.avatarNote = avatarMessage(*avatar);
    const std::string modeName = mock ? (fail ? "mock-fail" : "mock") : "live";
    const std::function<std::string()> status = [modeName, persona, avatar, cmd] { return statusJson(modeName, persona, *avatar, cmd->avatarOn); };
    const std::string url = "http://" + authority + "/#token=" + token;
    std::printf("스즈네 채팅 (%s)\n%s\n창을 닫으려면 이 콘솔을 닫아.\n", mock ? (fail ? "모의 실패 모드" : "모의 응답 모드") : "Ollama Cloud gpt-oss:120b", url.c_str());
    std::fflush(stdout);
    if (open && !openAppWindow(url)) std::fprintf(stderr, "Edge/Chrome 을 찾지 못했어. 위 주소를 브라우저에 직접 열어.\n");
    for (;;) {
        SOCKET c = accept(l, nullptr, nullptr);
        if (c == INVALID_SOCKET) { Sleep(50); continue; }  // 계속 실패해도 CPU 를 점유하지 않는다
        try { std::thread([c, provider, authority, token, webDir, status, avatar, cmd] { handle(c, *provider, authority, token, webDir, status, *avatar, *cmd); }).detach(); }
        catch (const std::exception&) { closesocket(c); }  // 스레드를 못 만들면 이 연결만 버린다
    }
}
