// 부탁 나누기를 재는 개발용 도구(Issue #144 순서 0-1b ③). 문장마다 gpt-6-luna 를 한 번 부르고 다시 부르지 않는다. 채점은 하지 않는다.
// 쓰기: anysite_ask --check | anysite_ask <문장 파일> <git 제외 폴더> <상한(1~40)>
//   문장 파일은 한 줄에 한 문장이고 줄 번호가 문장 번호다. 앞의 "."(부르는 말)는 떼고 보낸다.
//   폴더에 note.txt(안내문), NN-reply.txt(원래 답), result.jsonl(번호, 부른 시각 KST, 읽어 낸 칸), calls.txt(호출 수)를 쓴다. 이미 적힌 번호는 다시 부르지 않는다.
#include "ask.hpp"    // windows.h 의 near 매크로보다 먼저
#include "fetch.hpp"
#include <cstdio>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <iterator>

namespace fs = std::filesystem;
static std::string slurp(const fs::path& p) { std::ifstream f(p, std::ios::binary); return std::string(std::istreambuf_iterator<char>(f), {}); }
static void save(const fs::path& p, const std::string& s) { std::ofstream(p, std::ios::binary) << s; }

int main(int n, char** a) {
    chatgpt::WinHttpWeb webIo; webIo.timeoutMs = 120000;
    wchar_t* appdata = nullptr; size_t len = 0; _wdupenv_s(&appdata, &len, L"APPDATA");
    const fs::path root = fs::path(appdata ? appdata : L"") / L"Suzune"; free(appdata);
    chatgpt::Auth auth(webIo, root / L"chatgpt.dat");
    chatgpt::Provider gpt(auth, webIo, PersonaState(), [] { return std::string("gpt-6-luna"); });
    const bool linked = auth.state() == chatgpt::Auth::State::Stored;
    if (n == 2 && std::string(a[1]) == "--check") { std::printf("ChatGPT 연결 %s\n", linked ? "저장됨" : "없음"); return 0; }
    const int budget = n == 4 ? std::atoi(a[3]) : 0;
    if (budget < 1 || budget > 40) { std::fputs("anysite_ask --check | <문장 파일> <폴더> <상한 1~40>\n", stderr); return 2; }
    if (!linked) { std::puts("ChatGPT 연결이 없어. 시작하지 않았어."); return 3; }
    const fs::path out = fs::u8path(a[2]); std::error_code ec; fs::create_directories(out, ec);
    save(out / "note.txt", ask::kNote);
    int used = std::atoi(slurp(out / "calls.txt").c_str());
    const std::string done = slurp(out / "result.jsonl");
    std::ofstream res(out / "result.jsonl", std::ios::binary | std::ios::app);
    const std::string text = slurp(fs::u8path(a[1]));
    int no = 0;
    for (size_t at = 0; at < text.size();) {
        size_t e = text.find('\n', at); if (e == std::string::npos) e = text.size();
        std::string s = text.substr(at, e - at); at = e + 1; ++no;
        while (!s.empty() && s.back() == '\r') s.pop_back();
        if (done.find("{\"no\":" + std::to_string(no) + ",") != std::string::npos) continue;  // 첫 답만 쓴다
        if (used >= budget) { std::printf("상한 %d에 닿아 %d번부터 멈춤\n", budget, no); break; }
        if (!s.empty() && s[0] == '.') s.erase(0, 1);
        const std::time_t now = std::time(nullptr) + 9 * 3600; std::tm k{}; gmtime_s(&k, &now); char kst[40]; std::strftime(kst, sizeof kst, "%Y-%m-%dT%H:%M:%S+09:00", &k);
        const auto t0 = std::chrono::steady_clock::now();
        const ChatResult r = gpt.decide(ask::kNote, "부탁: " + s);
        ++used; save(out / "calls.txt", std::to_string(used));
        const long long ms = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - t0).count();
        char name[24]; std::snprintf(name, sizeof name, "%02d-reply.txt", no); save(out / name, r.ok ? r.text : "실패: " + r.text);
        const site::Today today{k.tm_year + 1900, k.tm_mon + 1, k.tm_mday, k.tm_hour * 60 + k.tm_min};
        const ask::Ask x = r.ok ? ask::parse(r.text, today) : ask::Ask{};
        res << "{\"no\":" << no << ",\"kst\":\"" << kst << "\",\"ok\":" << (r.ok ? "true" : "false") << ",\"ms\":" << ms << ",\"fields\":" << ask::json(x) << "}\n" << std::flush;
        std::printf("%d\t%s\t%s\t%lldms\n", no, r.ok ? "답함" : "실패", x.error.empty() ? x.kind.c_str() : ("꼴 틀림: " + x.error).c_str(), ms);
    }
    std::printf("호출 %d/%d\n", used, budget);
    return 0;
}
