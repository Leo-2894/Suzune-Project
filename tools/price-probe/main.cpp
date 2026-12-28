// 최저가 찾기를 작게 재는 개발용 도구(Issue #177 순서 0). 제품과 CI 밖이고 머지하지 않는다. 쓰는 법: tools/price-probe/README.md
// 폴더의 *.req.json(모델과 저장·흐름 칸이 없는 요청 본문)을 저장된 ChatGPT 연결로 이름 차례대로 보내고 답을 *.res.txt 에 적는다. 연결은 제품의 코드로만 다루고, 창은 띄우지 않는다
#include <winsock2.h>
#include <windows.h>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <mutex>
#include <thread>
#include "../../src/chatgpt.hpp"

namespace fs = std::filesystem;
static std::string slurp(const fs::path& p) { std::ifstream f(p, std::ios::binary); return {std::istreambuf_iterator<char>(f), {}}; }

int main(int argc, char** argv) {
    SetConsoleOutputCP(CP_UTF8);
    const int budget = argc > 2 ? std::atoi(argv[2]) : 0;
    if (budget < 1 || budget > 60) { std::puts("쓰는 법: price_ask 폴더 상한(1~60) [HH:MM까지]"); return 2; }
    const std::string until = argc > 3 ? argv[3] : "22:00"; const fs::path dir = fs::u8path(argv[1]), count = dir / "calls.txt";
    std::vector<std::pair<fs::path, std::string>> todo;
    for (const auto& e : fs::directory_iterator(dir)) {
        const std::string name = e.path().filename().u8string(); if (name.size() < 9 || name.substr(name.size() - 9) != ".req.json") continue;
        const fs::path out = dir / fs::u8path(name.substr(0, name.size() - 9) + ".res.txt"); if (fs::exists(out)) continue;  // 보낸 것은 실패했어도 다시 보내지 않는다
        const std::string body = slurp(e.path()); json::Value v;
        if (!json::parse(body, v) || v.type != json::Value::Type::Object || v.get("model") || v.get("store") || v.get("stream")) { std::printf("본문이 틀렸어: %s\n", name.c_str()); return 2; }
        todo.push_back({out, body});
    }
    std::sort(todo.begin(), todo.end());
    chatgpt::WinHttpWeb web; web.timeoutMs = 120000;
    wchar_t* appdata = nullptr; size_t len = 0; _wdupenv_s(&appdata, &len, L"APPDATA"); chatgpt::Auth auth(web, fs::path(appdata ? appdata : L"") / L"Suzune" / L"chatgpt.dat"); free(appdata);
    if (auth.state() != chatgpt::Auth::State::Stored) { std::puts("ChatGPT 연결이 없어. 시작하지 않았어."); return 3; }
    std::mutex m; size_t next = 0; int used = std::atoi(slurp(count).c_str()); bool halt = false;
    const auto work = [&] {
        for (;;) {
            size_t at;
            {   // 보내기 전에 센다. 실패한 것도 센 채로 둔다
                std::lock_guard<std::mutex> lk(m); const std::time_t t = std::time(nullptr); std::tm now{}; localtime_s(&now, &t); char hm[6]; std::strftime(hm, sizeof hm, "%H:%M", &now);
                if (halt || next == todo.size() || used >= budget || hm >= until) return;
                at = next++; std::ofstream(count, std::ios::trunc) << ++used; std::ofstream(todo[at].first, std::ios::binary) << "보냄\n";
            }
            std::string token; chatgpt::Fail f; int status = 0; long long ms = 0; std::string raw;
            if (auth.accessToken(token, f)) {
                const auto t0 = std::chrono::steady_clock::now();
                HttpResponse r = web.send("POST", auth.endpoints().responses, "Accept: text/event-stream\r\nContent-Type: application/json\r\nAuthorization: Bearer " + token, "{\"model\":\"gpt-6-luna\",\"store\":false,\"stream\":true," + todo[at].second.substr(todo[at].second.find('{') + 1));
                ms = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - t0).count(); status = r.err == HttpResponse::Err::None ? r.status : -1; raw = std::move(r.body);
            }
            SecureZeroMemory(token.data(), token.size());
            const std::time_t t = std::time(nullptr); std::tm now{}; localtime_s(&now, &t); char at_[32]; std::strftime(at_, sizeof at_, "%Y-%m-%dT%H:%M:%S", &now);
            std::lock_guard<std::mutex> lk(m); std::ofstream(todo[at].first, std::ios::binary) << status << ' ' << ms << ' ' << at_ << '\n' << raw;
            std::printf("%s: 상태 %d, %.1f초 (모두 %d회)\n", todo[at].first.filename().u8string().c_str(), status, ms / 1000.0, used); std::fflush(stdout);
            halt = halt || status == 0 || status == 401 || status == 403 || status == 429;  // 연결이나 한도 문제면 더 보내지 않는다
        }
    };
    std::thread two(work); work(); two.join();  // 둘씩 함께
    std::printf("남은 요청 %zu, 모두 %d회%s\n", todo.size() - next, used, halt ? ", 연결이나 한도 문제로 멈춤" : ""); return halt ? 4 : 0;
}
