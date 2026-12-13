// 받아쓰기 기반(Issue #126 범위 1, VO-02·VO-04). 합성한 소리와 가짜 받아쓰기만 쓴다. 마이크·모델·네트워크 없음.
#include <cmath>
#include <cstdio>
#include <random>
#include <string>
#include <vector>
#include <fstream>
#include "../src/stt.hpp"
#include "../src/voiceinput.hpp"
#include "../src/overlay_model.hpp"
#include "../src/fm.hpp"

static int failures = 0;
#define CHECK(c) do { if (!(c)) { std::printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); ++failures; } } while (0)

using Pcm = std::vector<int16_t>;
static std::mt19937 rng(7);
static void noise(Pcm& p, int ms, double rms) { std::normal_distribution<double> d(0, rms); for (int i = 0; i < stt::kRate * ms / 1000; ++i) p.push_back(static_cast<int16_t>(std::clamp(d(rng), -32000.0, 32000.0))); }
static void voice(Pcm& p, int ms, double rms, double room = 60) {  // 말 비슷한 소리: 떨리는 음 + 방 소음
    std::normal_distribution<double> d(0, room);
    for (int i = 0; i < stt::kRate * ms / 1000; ++i) { const double t = static_cast<double>(i) / stt::kRate; p.push_back(static_cast<int16_t>(rms * 1.414 * std::sin(2 * 3.14159 * (180 + 40 * std::sin(2 * 3.14159 * 4 * t)) * t) + d(rng))); }
}
static void bang(Pcm& p, int ms, double peak) {  // 문 닫는 소리: 갑자기 커졌다 50ms 만에 잦아드는 넓은 띠 잡음, 그 뒤 조용
    std::normal_distribution<double> d(0, 1), room(0, 50);
    for (int i = 0; i < stt::kRate * ms / 1000; ++i) p.push_back(static_cast<int16_t>(std::clamp(peak * std::exp(-i / (0.05 * stt::kRate)) * d(rng) + room(rng), -32000.0, 32000.0)));
}
static void typing(Pcm& p, int ms) {  // 빠른 타자 소리: 15ms 딸깍이 40~90ms 간격(30ms 조각마다 커서 말처럼 이어진다)
    std::normal_distribution<double> d(0, 1), room(0, 50); std::uniform_int_distribution<int> gap(640, 1440);
    const size_t end = p.size() + static_cast<size_t>(stt::kRate) * ms / 1000; size_t next = p.size() + 1600;
    while (p.size() < end) { const size_t at = p.size(); const double k = at >= next && at < next + 240 ? 9000 * std::exp(-static_cast<double>(at - next) / 60) : 0; p.push_back(static_cast<int16_t>(std::clamp(k * d(rng) + room(rng), -32000.0, 32000.0))); if (at >= next + 240) next = at + static_cast<size_t>(gap(rng)); }
}
struct PcmSource : stt::Source {
    Pcm pcm; size_t at = 0; std::string fail;
    std::string open() override { return fail; }
    size_t read(int16_t* b, size_t max) override { const size_t n = (std::min)(max, pcm.size() - at); std::copy(pcm.begin() + static_cast<std::ptrdiff_t>(at), pcm.begin() + static_cast<std::ptrdiff_t>(at + n), b); at += n; return n; }
};

int main() {
    namespace fs = std::filesystem;
    const fs::path tmp = fs::temp_directory_path() / ("suzune-stt-" + std::to_string(GetCurrentProcessId()));
    { std::error_code ec; fs::remove_all(tmp, ec); }  // 앞서 멈춘 실행이 같은 번호로 남긴 폴더
    int calls = 0; bool sawWav = false; std::string reply = "메모장 열어 줘";
    const stt::Transcribe fake = [&](const fs::path& wav, std::string&) { ++calls; sawWav = fs::exists(wav) && fs::file_size(wav) > 44; return reply; };
    auto run = [&](const Pcm& p) { PcmSource s; s.pcm = p; return stt::listen(s, fake, tmp); };
    auto empty = [&] { std::error_code ec; return !fs::exists(tmp) || fs::is_empty(tmp, ec); };

    // ---- VO-04: 조용한 녹음·잡음만 있는 녹음은 받아쓰기 모델을 부르지 않는다 ----
    {
        Pcm quiet(stt::kRate * 7, 0);
        stt::Heard h = run(quiet);
        CHECK(!h.ok && !h.modelCalled && calls == 0 && h.why.find("못 들었어") != std::string::npos);
        Pcm hiss; noise(hiss, 7000, 40); CHECK(!run(hiss).modelCalled);
        Pcm room; noise(room, 7000, 450); CHECK(!run(room).modelCalled && calls == 0);  // 시끄러운 방(고른 잡음)도 말이 아니다
        CHECK(run(quiet).recordMs <= 6100);  // 말이 없으면 정한 시간에 포기한다
    }
    // ---- VO-04(R1-1): 조용하다가 갑자기 나는 소리(문·타자)와 중간에 켜진 고른 소음은 말이 아니다 ----
    {
        const int before = calls;
        Pcm door; noise(door, 600, 50); bang(door, 2000, 8000); bang(door, 4000, 8000);
        CHECK(!run(door).modelCalled);
        Pcm keys; noise(keys, 600, 50); typing(keys, 8000);
        CHECK(!run(keys).modelCalled);
        Pcm fan; noise(fan, 600, 50); noise(fan, 8000, 450);  // 누른 뒤 켜진 선풍기·청소기
        CHECK(!run(fan).modelCalled && calls == before);
        // 소음 뒤에 이어 한 말은 버리지 않는다: 녹음은 말 끝까지 이어지고 말 구간이 받아쓰기로 간다
        size_t got = 0;
        const stt::Transcribe size = [&](const fs::path& wav, std::string&) { got = (fs::file_size(wav) - 44) / 2; return std::string("메모장 열어 줘"); };
        for (int k = 0; k < 2; ++k) {
            Pcm after; noise(after, 600, 50); if (k == 0) bang(after, 1500, 8000); else typing(after, 1500);
            const size_t speechAt = after.size(); voice(after, 1500, 3000, 50); noise(after, 2000, 50);
            PcmSource s; s.pcm = after; const stt::Heard h = stt::listen(s, size, tmp);
            CHECK(h.ok && h.recordMs * stt::kRate / 1000 > static_cast<long long>(speechAt) + stt::kRate * 3 / 2);
            CHECK(got >= static_cast<size_t>(stt::kRate) * 3 / 2);  // 말 1.5초가 다 들어간다
        }
        Pcm yes; noise(yes, 600, 50); bang(yes, 1500, 8000); voice(yes, 200, 3000, 50); noise(yes, 2000, 50);  // 소음 뒤 "응"
        PcmSource s; s.pcm = yes; CHECK(stt::listen(s, size, tmp).ok);
    }
    // ---- 말 구간: 짧은 대답 한 음절도 들어오고, 말이 끝나면 멈추고, 녹음은 받아쓴 직후 지운다(VO-02) ----
    {
        {   // 아주 조용한 방에서 작게 말해도 듣는다(FLEURS 한 녹음이 최대 RMS 249 라 버려졌다)
            Pcm soft; noise(soft, 500, 3); voice(soft, 1500, 150, 3); noise(soft, 1500, 3);
            const int before = calls; const stt::Heard h = run(soft);
            CHECK(h.ok && calls == before + 1);
            calls = before;  // 아래 시험은 호출 수를 처음부터 센다
        }
        Pcm p; noise(p, 500, 60); voice(p, 200, 3000); noise(p, 3000, 60);  // "응" 길이
        stt::Heard h = run(p);
        CHECK(h.ok && h.modelCalled && calls == 1 && sawWav && h.text == "메모장 열어 줘");
        CHECK(h.recordMs < 2000 && h.transcribeMs >= 0);  // 말 뒤 조용해지면 끝(3초를 다 듣지 않는다)
        CHECK(empty());  // 임시 WAV 가 남지 않는다
        Pcm now; voice(now, 1500, 4000); noise(now, 1500, 60);  // 누르자마자 말해도 들어온다
        CHECK(run(now).modelCalled && calls == 2);
        Pcm lng; noise(lng, 400, 60); voice(lng, 20000, 3000);
        stt::Heard l = run(lng);
        CHECK(l.ok && l.recordMs >= 14900 && l.recordMs <= 15200);  // 최대 길이 상한
        Pcm cut; noise(cut, 400, 60); voice(cut, 800, 3000);  // 말하는 중에 소리가 끝나도 받아쓴다
        CHECK(run(cut).modelCalled && calls == 4 && empty());
    }
    // ---- 실패해도 녹음은 지우고 이유를 보인다(VO-13) ----
    {
        PcmSource none; none.fail = "마이크가 없어.";
        stt::Heard h = stt::listen(none, fake, tmp);
        CHECK(!h.ok && h.why == "마이크가 없어." && !h.modelCalled);
        const stt::Transcribe broken = [&](const fs::path&, std::string& err) { err = "받아쓰기에 실패했어(코드 3)."; return std::string(); };
        PcmSource s; noise(s.pcm, 400, 60); voice(s.pcm, 600, 3000); noise(s.pcm, 1200, 60);
        stt::Heard b = stt::listen(s, broken, tmp);
        CHECK(!b.ok && b.why.find("실패") != std::string::npos && empty());
    }
    // ---- 지어낸 문장 거르기: 소리 설명·자막 상투구·되풀이는 버리고, 짧은 대답은 둔다(VO-04, 확인 질문) ----
    {
        for (const char* bad : {"-감사합니다. -감사합니다.", "(끝)", "[뭐지?] [뭐지?] [뭐지?]", "(떡볶이)", "(뚜껑을 띄는 소리) (뚜껑을 띄는 소리)", "시청해 주셔서 감사합니다.",
                                "구독과 좋아요 부탁드립니다!", "MBC 뉴스 김철수입니다.", "다음 영상에서 만나요", "♪ ♪", "  ", "자막 제공 및 자막 편집"})
            CHECK(stt::invented(stt::clean(bad)));
        for (const char* ok : {"응", "네.", "아니", "아니요", "네, 네.", "응응", "감사합니다", "메모장 열어 줘", "스즈네, 오늘 날씨 어때?", "크롬 앞으로 가져와"})
            CHECK(!stt::invented(stt::clean(ok)));
        CHECK(stt::clean("-감사합니다. -감사합니다.") == "감사합니다. 감사합니다.");
        CHECK(stt::clean("메모장 (웃음) 열어 줘") == "메모장 열어 줘");
        reply = "(끝)";
        Pcm p; noise(p, 400, 60); voice(p, 700, 3000); noise(p, 1200, 60);
        stt::Heard h = run(p);
        CHECK(!h.ok && h.text.empty() && h.modelCalled && h.why.find("못 들었어") != std::string::npos && empty());  // 보내지 않는다
        reply = "응";
        CHECK(run(p).ok);
    }
    // ---- 시험용 녹음 파일 원천: 16kHz 모노만 받는다 ----
    {
        std::error_code ec; fs::create_directories(tmp, ec);
        Pcm p; noise(p, 400, 60); voice(p, 600, 3000); noise(p, 1200, 60);
        const fs::path w = tmp / "in.wav"; CHECK(stt::writeWav(w, p));
        stt::FileSource f(w); CHECK(f.open().empty());
        Pcm back(p.size() + 10); CHECK(f.read(back.data(), back.size()) == p.size());
        stt::FileSource bad(tmp / fs::u8path("없음.wav")); CHECK(!bad.open().empty());
        fs::remove(w, ec);
    }
    {   // whisper-cli 는 한글이 든 모델 경로를 열지 못하고 죽는다(이 PC 에서 확인). 실행 폴더 기준 상대 경로로 준다
        const fs::path dir = fs::path(L"C:\\Users\\홍길동\\AppData\\Local\\Suzune\\whisper");
        CHECK(stt::modelArg(dir / L"Release" / L"whisper-cli.exe", dir / L"models" / L"ggml-small.bin") == L"..\\models\\ggml-small.bin");
        CHECK(stt::modelArg(fs::path(L"C:\\a\\Release\\whisper-cli.exe"), fs::path(L"D:\\m\\ggml-base.bin")) == L"D:\\m\\ggml-base.bin");  // 다른 드라이브면 그대로
    }
    {   // VO-13: 받아쓰기 모델이 없으면 마이크를 열지 않고 설치를 안내한다. 설치 위치는 사용자 폴더 아래, 환경 변수가 있으면 그 폴더(설치 안 함)
        voiceinput::Listener l(tmp);
        l.use(voiceinput::locate(L"", (tmp / L"빈 로컬").wstring()));
        CHECK(!l.engine().present() && !l.engine().fixed && l.engine().dir == tmp / L"빈 로컬" / L"Suzune" / L"whisper");
        const stt::Heard h = l.listen("");
        CHECK(!h.ok && !h.modelCalled && h.why.find("설치") != std::string::npos && !l.busy());
        const fs::path dev = tmp / L"엔진";
        fs::create_directories(dev / L"Release"); fs::create_directories(dev / L"models");
        { std::ofstream(dev / L"Release" / L"whisper-cli.exe") << "x"; std::ofstream(dev / L"models" / L"ggml-base.bin") << "x"; }
        const voiceinput::Engine e = voiceinput::locate(dev.wstring(), L"C:\\무시");
        CHECK(e.fixed && e.present() && e.modelName == "base");
        { std::ofstream(dev / L"models" / L"ggml-small.bin") << "x"; }
        CHECK(voiceinput::at(dev, false).modelName == "small");  // 둘 다 있으면 small
    }
    {   // VO-02(R1-2): 단축키를 등록하지 못하면 이유와 대신 쓸 방법(MIC 단추, /mic, 바꾸는 법)을 화면 안내로 남긴다
        const std::string taken = voiceinput::micHotkeyNote("Ctrl+Alt+M", "", 1409);
        CHECK(taken.find("Ctrl+Alt+M") != std::string::npos && taken.find("다른 프로그램") != std::string::npos);
        for (const std::string& n : {taken, voiceinput::micHotkeyNote("Ctrl+Alt+M", "", 5), voiceinput::micHotkeyNote("Ctrl+Q+", "키가 없어.", 0)})
            CHECK(n.find("MIC 단추") != std::string::npos && n.find("/mic") != std::string::npos && n.find("--mic-hotkey=") != std::string::npos);
        CHECK(voiceinput::micHotkeyNote("Ctrl+Alt+M", "", 5).find("오류 5") != std::string::npos);
        CHECK(voiceinput::micHotkeyNote("Ctrl+Q+", "키가 없어.", 0).find("키가 없어.") != std::string::npos);
        CHECK(std::string(voiceinput::kDefaultMicHotkey) == "Ctrl+Alt+J");  // 사용자 PC 에서 Ctrl+Alt+M 은 이미 쓰인다(1409)
        overlay::Hotkey k; std::string why; CHECK(overlay::parseHotkey(voiceinput::kDefaultMicHotkey, k, why) && k.vk == 'J');  // 앱 창이 등록할 수 있는 조합
        CHECK(std::string(voiceinput::kDefaultMicHotkey) != fm::kDefaultHotkey && std::string(voiceinput::kDefaultMicHotkey) != overlay::kDefaultHotkey);  // 앱의 다른 단축키와 겹치지 않는다
    }
    std::error_code ec; fs::remove_all(tmp, ec);
    if (failures) { std::printf("stt_tests: %d failures\n", failures); return 1; }
    std::printf("stt_tests ok\n");
    return 0;
}
