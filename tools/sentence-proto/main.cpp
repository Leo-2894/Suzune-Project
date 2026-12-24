// 긴 답도 빨리 말하는 세 방법을 실제 모델로 재는 개발용 도구(Issue #168 순서 0, 머지하지 않음). 쓰는 법: tools/sentence-proto/README.md
// 창을 띄우지 않고 소리를 내지 않는다. 음성은 파일로만 만들고, 엔진은 자기가 켠 것만 쓰고 끈다. 콘솔에는 id 와 수, sha256 만 낸다.
#include <winsock2.h>
#include <windows.h>
#include <cstdio>
#include "measure.hpp"
#include "../../src/kokoro.hpp"
#include "../../src/voicevox.hpp"
#include "../../src/speaker.hpp"

namespace fs = std::filesystem;
static bool slurp(const std::string& p, std::string& out) { std::ifstream f(fs::u8path(p), std::ios::binary); out.assign(std::istreambuf_iterator<char>(f), {}); return static_cast<bool>(f) || f.eof(); }

int main(int argc, char** argv) {
    SetConsoleOutputCP(CP_UTF8);
    std::string which, list, sha, persona, reading, outDir, effort; bool check = false, onlyShort = false;
    for (int i = 1; i < argc; ++i) {
        const std::string a = argv[i];
        const auto val = [&](const char* k, std::string& v) { const std::string p = std::string(k) + "="; if (a.rfind(p, 0)) return false; v = a.substr(p.size()); return true; };
        if (a == "--check") check = true; else if (a == "--short-only") onlyShort = true;
        else if (!(val("--set", which) || val("--list", list) || val("--sha256", sha) || val("--persona", persona) || val("--reading-file", reading) || val("--effort", effort) || val("--out", outDir))) { std::puts("모르는 인자가 있어."); return 2; }
    }
    if (which != "effort" && which != "pairs" && which != "sentence") { std::puts("--set 은 effort, pairs, sentence 가운데 하나야."); return 2; }
    const measure::Set set = which == "effort" ? measure::Set::Effort : which == "pairs" ? measure::Set::Pairs : measure::Set::Sentence;
    std::vector<std::string> efforts;  // 쉼표로 나눈 값. 여러 개는 묶음 가에서만
    for (size_t at = 0; at < effort.size();) { const size_t c = (std::min)(effort.find(',', at), effort.size()); efforts.push_back(effort.substr(at, c - at)); at = c + 1; }
    for (const std::string& e : efforts) if (e.empty() || e.find_first_not_of("abcdefghijklmnopqrstuvwxyz") != std::string::npos) { std::puts("--effort 의 값이 올바르지 않아."); return 2; }
    if ((efforts.empty() && set != measure::Set::Sentence && !onlyShort) || (efforts.size() > 1 && set != measure::Set::Effort) || (onlyShort && set != measure::Set::Pairs)) { std::puts("--effort 나 --short-only 가 이 묶음에 맞지 않아."); return 2; }
    std::string text, character, name; std::vector<measure::Item> items;
    if (set != measure::Set::Effort) {
        if (!slurp(list, text) || text.empty()) { std::puts("말 목록을 읽지 못했어."); return 2; }
        if (measure::shaOf(text) != sha) { std::puts("말 목록의 sha256 이 달라."); return 2; }
        std::string why = measure::parseItems(text, items); if (why.empty()) why = measure::fits(set, items);
        if (!why.empty()) { std::puts(why.c_str()); return 2; }
    }
    const PersonaState p = loadPersonaFile(fs::u8path(persona));
    if (!p.ok() || !slurp(persona, character) || p.dub.empty() || p.narration.empty()) { std::puts("캐릭터 파일을 읽지 못했거나 dub, narration 구역이 없어."); return 2; }
    if (!slurp(reading, name) || nameread::parseAnswer(name).empty()) { std::puts("이름 읽는 법 파일(표기 / 가나 / 보통 낱말)이 올바르지 않아."); return 2; }
    const fs::path out = fs::u8path(outDir); std::error_code ec;
    if (outDir.empty() || fs::exists(out / "summary.txt", ec) || fs::exists(out / "requests.txt", ec)) { std::puts("--out 이 없거나 이미 잰 결과가 있어. 한 번만 돌아."); return 2; }
    const measure::Caps cap = measure::caps(set);
    std::printf("말 %zu개, 호출 상한 %d회와 번역 예비 %d회, 생각하는 정도 %s, 캐릭터 파일 sha256 %s\n", items.size(), onlyShort ? 10 : cap.main, cap.spare, effort.empty() ? "보내지 않음" : effort.c_str(), measure::shaOf(character).c_str());

    // VOICEVOX 를 빈 포트로 새로 켜고 짧은 글을 한 번 만들어 첫 합성이 느린 것을 없앤다. 이 도구가 켠 것만 끈다
    voicevox::Engine::Config engine; engine.dir = voicevox::locate(kokoro::envWide(L"SUZUNE_VOICEVOX_DIR"), kokoro::envWide(L"LOCALAPPDATA")).dir;
    const Speaker::Setting setting{"", "", "", "", nameread::parseAnswer(name)};  // 기본 목소리
    Speaker speaker(std::make_shared<kokoro::Kokoro>(kokoro::Kokoro::Config{}), std::make_shared<voicevox::Engine>(engine)); speaker.set(setting);  // Kokoro 는 비워 둔다. VOICEVOX 가 실패하면 다른 목소리로 바꾸지 않고 실패로 적는다
    struct Off { Speaker& s; ~Off() { s.shutdown(); } } off{speaker};
    const auto never = [] { return false; };
    if (set != measure::Set::Effort) {
        if (!speaker.usesEngine()) { std::puts("VOICEVOX 가 없어. 시작하지 않았어."); return 3; }
        speaker.warm();
        for (const char* turn : {"첫 번째", "두 번째"}) {
            const auto a = measure::Clock::now(); const SynthResult w = speaker.speakAs("準備ができたわ。", "normal", never);
            if (w.err != SynthResult::Err::None) { std::printf("VOICEVOX 를 준비하지 못했어: %s\n", w.detail.c_str()); return 3; }
            std::printf("VOICEVOX 짧은 글 %s 합성 %.0fms, 소리 %.2f초\n", turn, std::chrono::duration<double, std::milli>(measure::Clock::now() - a).count(), measure::wavSeconds(w.wav));
        }
    }
    if (check) { std::puts("모델을 부르지 않았어."); return 0; }

    const chatgpt::Endpoints ep = chatgpt::official(); chatgpt::WinHttpWeb web; measure::Tap tap(web, ep.responses, cap);
    const std::wstring appdata = kokoro::envWide(L"APPDATA");
    chatgpt::Auth auth(tap, fs::path(appdata) / L"Suzune" / L"chatgpt.dat", ep);
    std::string token; chatgpt::Fail fail;  // 접근 토큰을 미리 받아 둔다(모델 호출이 아니다). 첫 말만 느려지지 않게
    if (appdata.empty() || !auth.accessToken(token, fail)) { std::printf("ChatGPT 연결을 쓸 수 없어(%s). 시작하지 않았어.\n", fail.reason.c_str()); return 3; }
    SecureZeroMemory(token.data(), token.size());
    std::string report;
    const int code = measure::run(set, items, {auth, tap, "gpt-6-luna", p, setting.name, measure::shaOf(character), [&](const std::string& ja, const std::string& emotion) { return speaker.speakAs(ja, emotion, never); }, out, efforts}, onlyShort, report);
    std::fputs(report.c_str(), stdout);
    return code;
}
