// 답과 일본어를 한 번에 받는 시제품을 실제 모델로 재는 개발용 도구(Issue #158 순서 0, 머지하지 않음). 쓰는 법: tools/dub-proto/README.md
// 창을 띄우지 않고 소리를 내지 않는다. 음성은 파일로만 만들고, 엔진은 자기가 켠 것만 쓰고 끈다. 콘솔에는 id 와 수, sha256 만 낸다.
#include <winsock2.h>
#include <windows.h>
#include <cstdio>
#include "measure.hpp"

namespace fs = std::filesystem;
static bool slurp(const std::string& p, std::string& out) { std::ifstream f(fs::u8path(p), std::ios::binary); out.assign(std::istreambuf_iterator<char>(f), {}); return static_cast<bool>(f) || f.eof(); }

int main(int argc, char** argv) {
    SetConsoleOutputCP(CP_UTF8);
    std::string list, sha, persona, reading, outDir, budgetText; bool check = false;
    for (int i = 1; i < argc; ++i) {
        const std::string a = argv[i];
        auto val = [&](const char* k, std::string& v) { const std::string p = std::string(k) + "="; if (a.rfind(p, 0)) return false; v = a.substr(p.size()); return true; };
        if (a == "--check") check = true;
        else if (!(val("--list", list) || val("--sha256", sha) || val("--persona", persona) || val("--reading-file", reading) || val("--out", outDir) || val("--budget", budgetText))) { std::puts("모르는 인자가 있어."); return 2; }
    }
    std::string text, character, name; std::vector<measure::Item> items;
    if (!slurp(list, text) || text.empty()) { std::puts("말 목록을 읽지 못했어."); return 2; }
    if (measure::shaOf(text) != sha) { std::puts("말 목록의 sha256 이 달라."); return 2; }
    if (const std::string why = measure::parseItems(text, items); !why.empty()) { std::puts(why.c_str()); return 2; }
    const PersonaState p = loadPersonaFile(fs::u8path(persona));
    if (!p.ok() || !slurp(persona, character) || p.dub.empty() || p.narration.empty()) { std::puts("캐릭터 파일을 읽지 못했거나 dub, narration 구역이 없어."); return 2; }
    if (!slurp(reading, name) || nameread::parseAnswer(name).empty()) { std::puts("이름 읽는 법 파일(표기 / 가나 / 보통 낱말)이 올바르지 않아."); return 2; }
    int need = 0, old = 0, pairs = 0; for (const auto& it : items) { need += measure::callsFor(it, true) + (it.old ? measure::callsFor(it, false) : 0); old += it.old; pairs += it.pair; }
    const int budget = std::atoi(budgetText.c_str());
    std::printf("말 %zu개, 지금 방법도 부를 말 %d개(번역까지 %d개), 필요한 호출 %d회, 캐릭터 파일 sha256 %s\n", items.size(), old, pairs, need, measure::shaOf(character).c_str());
    if (need > budget || budget > 90) { std::puts("필요한 호출이 --budget(90까지)보다 많아. 시작하지 않았어."); return 2; }
    const fs::path out = fs::u8path(outDir); std::error_code ec;
    if (outDir.empty() || fs::exists(out / "summary.txt", ec) || fs::exists(out / "requests.txt", ec)) { std::puts("--out 이 없거나 이미 잰 결과가 있어. 한 번만 돌아."); return 2; }

    // 두 엔진을 켜고 짧은 글을 한 번 만들어 첫 합성이 느린 것을 없앤다. VOICEVOX 는 빈 포트로 새로 켠다
    wchar_t self[MAX_PATH]{}; GetModuleFileNameW(nullptr, self, MAX_PATH);
    kokoro::Kokoro::Config light; light.runtime = kokoro::locateRuntime(kokoro::envWide(L"SUZUNE_KOKORO_RUNTIME"), {}, kokoro::envWide(L"LOCALAPPDATA")).runtime;
    light.worker = fs::path(self).parent_path() / L"kokoro" / L"kokoro_worker.py"; light.outBase = fs::temp_directory_path() / "Suzune-dub-proto";
    voicevox::Engine::Config engine; engine.dir = voicevox::locate(kokoro::envWide(L"SUZUNE_VOICEVOX_DIR"), kokoro::envWide(L"LOCALAPPDATA")).dir;
    const Speaker::Setting setting{"", "", "", "", nameread::parseAnswer(name)};  // 기본 목소리
    Speaker first(std::make_shared<kokoro::Kokoro>(light), std::make_shared<voicevox::Engine>(engine)), second(std::make_shared<kokoro::Kokoro>(light), std::make_shared<voicevox::Engine>(voicevox::Engine::Config{}));
    first.set(setting); second.set(setting);
    struct Off { Speaker &a, &b; ~Off() { a.shutdown(); b.shutdown(); } } off{first, second};
    const auto never = [] { return false; };
    if (!first.usesEngine()) { std::puts("VOICEVOX 가 없어. 시작하지 않았어."); return 3; }
    for (const auto& [who, label] : {std::pair<Speaker*, const char*>{&first, "VOICEVOX"}, {&second, "Kokoro"}}) {
        who->warm();
        const SynthResult w = who->speakAs("準備ができたわ。", "normal", never);
        if (w.err != SynthResult::Err::None) { std::printf("%s 를 준비하지 못했어: %s\n", label, w.detail.c_str()); return 3; }
        const auto a = onecall::Clock::now(); who->speakAs("準備ができたわ。", "normal", never);
        std::printf("%s 준비됨, 짧은 글 두 번째 합성 %.0fms\n", label, std::chrono::duration<double, std::milli>(onecall::Clock::now() - a).count());
    }
    if (check) { std::puts("모델을 부르지 않았어."); return 0; }

    const chatgpt::Endpoints ep = chatgpt::official(); onecall::Stream stream(ep.responses);
    const std::wstring appdata = kokoro::envWide(L"APPDATA");
    chatgpt::Auth auth(stream, fs::path(appdata) / L"Suzune" / L"chatgpt.dat", ep);
    std::string token; chatgpt::Fail fail;  // 접근 토큰을 미리 받아 둔다(모델 호출이 아니다). 첫 말만 느려지지 않게
    if (appdata.empty() || !auth.accessToken(token, fail)) { std::printf("ChatGPT 연결을 쓸 수 없어(%s). 시작하지 않았어.\n", fail.reason.c_str()); return 3; }
    SecureZeroMemory(token.data(), token.size());
    const auto by = [&](Speaker& s) { return [&s, never](const std::string& ja, const std::string& emotion) { return s.speakAs(ja, emotion, never); }; };
    std::string report;
    const int code = measure::run(items, {auth, stream, [] { return std::string("gpt-6-luna"); }, p, setting.name, measure::shaOf(character), by(first), by(second), out, budget}, report);
    std::fputs(report.c_str(), stdout);
    return code;
}
