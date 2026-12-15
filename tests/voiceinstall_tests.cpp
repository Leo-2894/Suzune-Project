// 음성 설치(Issue #103) 검사. 임시 폴더와 가짜 내려받기·압축 풀기·합성 확인만 쓴다. 네트워크도 실제 런타임도 없다.
#include <cstdio>
#include <map>
#include "../src/kokoro.hpp"
#include "../src/layout.hpp"
#include "../src/voiceinstall.hpp"

namespace fs = std::filesystem;
using voiceinstall::File;
using voiceinstall::Installer;
using voiceinstall::Kind;
static int failures = 0;
#define CHECK(x) do { if (!(x)) { ++failures; std::printf("FAIL %d: %s\n", __LINE__, #x); } } while (0)

static void write(const fs::path& p, const std::string& s) { fs::create_directories(p.parent_path()); std::ofstream(p, std::ios::binary) << s; }
static std::string read(const fs::path& p) { std::ifstream f(p, std::ios::binary); return {std::istreambuf_iterator<char>(f), {}}; }
static bool has(const std::string& s, const char* part) { return s.find(part) != std::string::npos; }

// 가짜 바깥: 받는 파일의 내용은 "body:<이름>"이다. 아래 값들로 실패를 만든다.
struct Fake {
    std::vector<std::string> fetched;
    std::string cut, wrong, unpackFails, checkFails, preflight;
    uint64_t free = ~0ull;
    std::atomic<bool> hold{false}, holding{false};
    std::atomic<int> installed{0};
    std::string pth;

    voiceinstall::Hooks hooks() {
        voiceinstall::Hooks h;
        h.preflight = [this] { return preflight; };
        h.freeBytes = [this](const fs::path&) { return free; };
        h.fetch = [this](const File& f, const fs::path& to, const std::function<bool(uint64_t)>& got) -> std::string {
            fetched.push_back(f.name);
            if (!fs::is_directory(to.parent_path())) return "파일을 쓰지 못했어. 디스크 공간을 확인해.";  // 실제 내려받기처럼 폴더를 만들지 않는다
            if (f.name == cut) { write(to, "bo"); got(2); return "연결이 중간에 끊겼어."; }
            write(to, f.name == wrong ? "tampered" : "body:" + f.name);
            while (hold) { holding = true; if (!got(0)) return "취소했어."; Sleep(5); }
            return got(f.bytes) ? std::string() : "취소했어.";
        };
        h.unpack = [this](const File& f, const fs::path& staging, const std::function<bool()>&) -> std::string {
            if (f.name == unpackFails) return "압축을 풀지 못했어.";
            if (f.kind == Kind::Python) write(staging / L"python" / L"python.exe", "exe");
            if (f.kind == Kind::Engine) write(staging / L"run.exe", "exe");
            return {};
        };
        h.check = [this](const fs::path& runtime) {
            pth = read(runtime / L"python" / L"python314._pth");
            return checkFails;
        };
        return h;
    }
};

static std::vector<File> fakeFiles(const fs::path& dir) {
    std::vector<File> list = {{"py.zip", "https://x/py.zip", "", 0, Kind::Python, ""},
                              {"pkg.whl", "https://x/pkg.whl", "", 0, Kind::Wheel, ""},
                              {"kokoro-v1.0.int8.onnx", "https://x/m", "", 0, Kind::Model, ""},
                              {"voices-v1.0.bin", "https://x/v", "", 0, Kind::Model, ""},
                              {"config.json", "https://x/c", "", 0, Kind::Model, ""}};
    for (auto& f : list) {
        const std::string body = "body:" + f.name;
        write(dir / L"hash", body);
        f.sha256 = voiceinstall::sha256File(dir / L"hash"); f.bytes = body.size();
    }
    return list;
}

static voiceinstall::Status finish(Installer& v) { v.wait(); return v.status(); }

int main() {
    const fs::path root = fs::temp_directory_path() / (L"suzune-voiceinstall-" + std::to_wstring(GetCurrentProcessId()));
    fs::remove_all(root);
    fs::create_directories(root);
    const std::vector<File> list = fakeFiles(root);
    const fs::path target = root / L"Suzune" / L"kokoro", staging = fs::path(target) += L".partial";

    // SHA-256 이 알려진 값과 같다
    write(root / L"abc", "abc");
    CHECK(voiceinstall::sha256File(root / L"abc") == "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");
    CHECK(voiceinstall::sha256File(root / L"none").empty());

    // IN-03: 시작하기 전에는 아무것도 받지 않는다
    {
        Fake fake;
        Installer v(target, list, fake.hooks());
        CHECK(v.status().state == "idle" && v.totalBytes() > 0 && fake.fetched.empty());
        v.cancel();
        CHECK(fake.fetched.empty() && !fs::exists(staging));
    }

    // IN-02: 어느 실패에서도 설치본이 없고 임시 폴더가 남지 않으며, 이유를 알리고, 같은 설치기로 다시 하면 성공한다
    const auto failsThenSucceeds = [&](const char* what, const std::function<void(Fake&)>& breakIt, const std::function<void(Fake&)>& mend, const char* reason) {
        fs::remove_all(target);
        Fake fake;
        breakIt(fake);
        Installer v(target, list, fake.hooks(), [&] { ++fake.installed; });
        CHECK(v.start());
        const auto s = finish(v);
        if (!(s.state == "failed" && has(s.error, reason))) { ++failures; std::printf("FAIL %s: %s / %s\n", what, s.state.c_str(), s.error.c_str()); }
        CHECK(!fs::exists(target) && !fs::exists(staging) && fake.installed == 0);
        CHECK(!kokoro::runtimePresent(target));
        mend(fake);
        CHECK(v.start());
        const auto again = finish(v);
        CHECK(again.state == "done" && again.error.empty() && again.done == again.total && fake.installed == 1);
        CHECK(kokoro::runtimePresent(target) && !fs::exists(staging) && !fs::exists(target / L"download"));
    };
    failsThenSucceeds("hash", [](Fake& f) { f.wrong = "pkg.whl"; }, [](Fake& f) { f.wrong.clear(); }, "원본과 달라");
    failsThenSucceeds("model hash", [](Fake& f) { f.wrong = "voices-v1.0.bin"; }, [](Fake& f) { f.wrong.clear(); }, "원본과 달라");
    failsThenSucceeds("cut", [](Fake& f) { f.cut = "kokoro-v1.0.int8.onnx"; }, [](Fake& f) { f.cut.clear(); }, "끊겼어");
    failsThenSucceeds("disk", [](Fake& f) { f.free = voiceinstall::kNeededBytes - 1; }, [](Fake& f) { f.free = voiceinstall::kNeededBytes; }, "디스크 공간");
    failsThenSucceeds("unpack", [](Fake& f) { f.unpackFails = "pkg.whl"; }, [](Fake& f) { f.unpackFails.clear(); }, "압축");
    failsThenSucceeds("check", [](Fake& f) { f.checkFails = "모델을 못 읽었어."; }, [](Fake& f) { f.checkFails.clear(); }, "합성 확인에 실패");
    failsThenSucceeds("preflight", [](Fake& f) { f.preflight = "재배포 패키지가 필요해."; }, [](Fake& f) { f.preflight.clear(); }, "재배포");

    // 사전 확인이나 공간 부족이면 한 파일도 받지 않는다
    {
        fs::remove_all(target);
        Fake fake;
        fake.free = 0;
        Installer v(target, list, fake.hooks());
        v.start();
        CHECK(finish(v).state == "failed" && fake.fetched.empty());
    }

    // IN-02: 취소. 받는 중에 취소하면 설치본이 없고, 다시 하면 성공한다. 진행 중에 또 시작하지 않는다
    {
        fs::remove_all(target);
        Fake fake;
        fake.hold = true;
        Installer v(target, list, fake.hooks(), [&] { ++fake.installed; });
        CHECK(v.start());
        while (!fake.holding) Sleep(5);
        CHECK(!v.start() && v.status().state == "running");
        // 앱이 둘이면 두 번째는 시작하지 않는다
        Fake other;
        Installer second(target, list, other.hooks());
        second.start();
        const auto blocked = finish(second);
        CHECK(blocked.state == "failed" && has(blocked.error, "다른 창") && other.fetched.empty() && fs::exists(staging));
        v.cancel();
        const auto s = finish(v);
        CHECK(s.state == "failed" && s.error == "취소했어." && !fs::exists(target) && !fs::exists(staging) && fake.installed == 0);
        CHECK(fake.fetched.size() == 1);
        fake.hold = false;
        CHECK(v.start());
        CHECK(finish(v).state == "done" && kokoro::runtimePresent(target));
    }

    // 합성 확인 중에 취소해도 설치본을 두지 않는다
    {
        fs::remove_all(target);
        Fake fake;
        auto hooks = fake.hooks();
        Installer* self = nullptr;
        hooks.check = [&](const fs::path&) { self->cancel(); return std::string(); };
        Installer v(target, list, hooks);
        self = &v;
        v.start();
        const auto s = finish(v);
        CHECK(s.state == "failed" && s.error == "취소했어." && !fs::exists(target) && !fs::exists(staging));
    }

    // 성공한 설치: 확인은 옮기기 전의 폴더에서 하고, 앱 전용 파이썬이 site-packages 를 본다. 앞선 실행이 남긴 임시 폴더와 못 쓰는 옛 폴더는 지운다
    {
        fs::remove_all(target);
        write(staging / L"leftover", "x");
        write(target / L"broken", "x");
        Fake fake;
        Installer v(target, list, fake.hooks());
        v.start();
        CHECK(finish(v).state == "done");
        CHECK(fake.pth == "python314.zip\n.\nLib\\site-packages\n");
        CHECK(fake.fetched.size() == list.size() && !fs::exists(target / L"leftover") && !fs::exists(target / L"broken"));
        CHECK(read(target / L"models" / L"config.json") == "body:config.json");
    }

    // IN-04: 런타임 위치. 환경 변수가 있거나 저장소 런타임이 있으면 그대로 쓰고 설치를 권하지 않는다
    {
        const fs::path repo = root / L"repo", local = root / L"local", installed = local / L"Suzune" / L"kokoro";
        const auto fill = [](const fs::path& rt, bool venv) {
            write(venv ? rt / L"venv" / L"Scripts" / L"python.exe" : rt / L"python" / L"python.exe", "x");
            for (const wchar_t* m : {L"kokoro-v1.0.int8.onnx", L"voices-v1.0.bin", L"config.json"}) write(rt / L"models" / m, "x");
        };
        auto at = kokoro::locateRuntime(L"C:\\nowhere", repo, local.wstring());
        CHECK(at.runtime == L"C:\\nowhere" && !at.installable);
        at = kokoro::locateRuntime(L"", repo, local.wstring());
        CHECK(at.runtime == installed && at.installable);
        fill(installed, false);
        at = kokoro::locateRuntime(L"", repo, local.wstring());
        CHECK(at.runtime == installed && !at.installable);
        fill(repo, true);
        at = kokoro::locateRuntime(L"", repo, local.wstring());
        CHECK(at.runtime == repo && !at.installable);
        CHECK(kokoro::runtimePython(repo) == repo / L"venv" / L"Scripts" / L"python.exe");
        CHECK(kokoro::runtimePython(installed) == installed / L"python" / L"python.exe");
        at = kokoro::locateRuntime(L"", root / L"norepo", L"");
        CHECK(!at.installable);
    }

    // Issue #105: 설치본의 vcrt DLL 을 앱 전용 파이썬 옆에 둔다. 파이썬이 이미 가진 파일은 덮지 않고, vcrt 가 없으면 전처럼 PC 를 확인한다
    {
        fs::remove_all(target);
        const fs::path vcrt = root / L"vcrt";
        Fake fake;
        fake.preflight = "재배포 패키지가 필요해.";
        CHECK(voiceinstall::withBundledRuntime(fake.hooks(), vcrt).preflight() == "재배포 패키지가 필요해.");
        for (const wchar_t* dll : {L"msvcp140.dll", L"msvcp140_1.dll", L"vcruntime140.dll"}) write(vcrt / dll, "bundled");
        auto hooks = fake.hooks();
        hooks.unpack = [inner = hooks.unpack](const File& f, const fs::path& staging, const std::function<bool()>& c) {
            if (f.kind == Kind::Python) write(staging / L"python" / L"vcruntime140.dll", "python's own");
            return inner(f, staging, c);
        };
        Installer v(target, list, voiceinstall::withBundledRuntime(hooks, vcrt));
        v.start();
        CHECK(finish(v).state == "done");
        CHECK(read(target / L"python" / L"msvcp140.dll") == "bundled" && read(target / L"python" / L"msvcp140_1.dll") == "bundled");
        CHECK(read(target / L"python" / L"vcruntime140.dll") == "python's own");
    }

    // Issue #105: 설치본은 설치 폴더 밖의 상위 폴더를 쓰지 않는다. 저장소에서 빌드한 앱은 전과 같다
    {
        const fs::path exeDir = root / L"설치 폴더" / L"app", user = root / L"user", appData = root / L"roaming";
        fs::create_directories(exeDir);
        {   // 처음 여는 창(#131 결정 7726925383 §3-2): 배율을 곱하고 작업 영역을 넘지 않는다
            auto is = [](const layout::Box& b, int x, int y, int w, int h) { return b.x == x && b.y == y && b.w == w && b.h == h; };
            CHECK(is(layout::firstWindow(100, 50, 96, {0, 0, 1920, 1040}), 100, 50, 1180, 800));     // 100%: 전과 같다
            CHECK(is(layout::firstWindow(100, 50, 144, {0, 0, 2560, 1540}), 100, 50, 1770, 1200));   // 150%
            CHECK(is(layout::firstWindow(300, 200, 144, {0, 0, 1920, 1020}), 150, 0, 1770, 1020));   // 작업 영역에 맞춰 줄이고 안으로 옮긴다
            CHECK(is(layout::firstWindow(-1500, 30, 192, {-1920, 40, 1920, 1000}), -1920, 40, 1920, 1000));  // 왼쪽 모니터
        }
        auto l = layout::around(exeDir, user, appData);
        CHECK(!l.installed && l.debugDir == exeDir.parent_path() / L"debug" && l.repoRuntime == exeDir.parent_path() / L"runtime" / L"kokoro");
        CHECK(l.avatarDirs.size() == 2 && l.avatarDirs[0] == exeDir.parent_path() / L"avatars" && l.avatarDirs[1] == user / L"avatars");
        write(exeDir / L"installed.txt", "x");
        l = layout::around(exeDir, user, appData);
        CHECK(l.installed && l.debugDir == user / L"debug" && l.repoRuntime.empty());
        CHECK(l.avatarDirs.size() == 1 && l.avatarDirs[0] == user / L"avatars");
        l = layout::around(exeDir, {}, appData);  // 모의 모드
        CHECK(l.debugDir == appData / L"Suzune" / L"debug" && l.avatarDirs.empty());
        const auto at = kokoro::locateRuntime(L"", l.repoRuntime, (root / L"empty-local").wstring());
        CHECK(at.runtime == root / L"empty-local" / L"Suzune" / L"kokoro" && at.installable);
    }

    // 받는 목록: 정한 배포처의 HTTPS 뿐이고, 해시가 requirements.lock 과 작업자의 값과 같다. GPL 부품은 없다
    {
        const std::string lock = read(fs::u8path(KOKORO_DIR) / "requirements.lock"), worker = read(fs::u8path(KOKORO_DIR) / "kokoro_worker.py");
        CHECK(!lock.empty() && !worker.empty());
        uint64_t total = 0;
        for (const File& f : voiceinstall::files()) {
            bool allowed = false;
            for (const char* origin : {"https://www.python.org/ftp/python/", "https://files.pythonhosted.org/packages/", "https://github.com/thewh1teagle/kokoro-onnx/releases/download/", "https://huggingface.co/hexgrad/Kokoro-82M/resolve/"})
                allowed = allowed || f.url.rfind(origin, 0) == 0;
            CHECK(allowed && f.sha256.size() == 64 && f.bytes > 0);
            CHECK(f.url.size() > f.name.size() && f.url.compare(f.url.size() - f.name.size(), f.name.size(), f.name) == 0);
            if (f.kind == Kind::Wheel || f.kind == Kind::Sdist) CHECK(has(lock, ("--hash=sha256:" + f.sha256).c_str()));
            if (f.kind == Kind::Model) CHECK(has(worker, ("\"" + f.name + "\": \"" + f.sha256 + "\"").c_str()));
            CHECK(!has(f.name, "phonemizer") && !has(f.name, "espeak"));
            total += f.bytes;
        }
        CHECK(total < 230000000 && voiceinstall::kNeededBytes > total + voiceinstall::kInstalledBytes);
    }

    // Issue #113 VV-01: VOICEVOX 는 공식 릴리스 하나를 받아 설치 폴더에 통째로 푼다. 파이썬 폴더는 만들지 않는다
    {
        const std::vector<File> engine = voiceinstall::voicevoxFiles();
        CHECK(engine.size() == 1 && engine[0].kind == Kind::Engine && engine[0].sha256.size() == 64);
        CHECK(engine[0].url.rfind("https://github.com/VOICEVOX/voicevox_engine/releases/download/", 0) == 0);
        CHECK(voiceinstall::kVoicevoxNeededBytes > engine[0].bytes + voiceinstall::kVoicevoxInstalledBytes);
        std::vector<File> fakeEngine = {{"engine.vvpp", "https://x/engine.vvpp", "", 0, Kind::Engine, ""}};
        write(root / L"hash", "body:engine.vvpp");
        fakeEngine[0].sha256 = voiceinstall::sha256File(root / L"hash"); fakeEngine[0].bytes = 16;
        const fs::path vv = root / L"Suzune" / L"voicevox";
        Fake fake;
        { Fake low; low.free = 100; voiceinstall::Hooks h = low.hooks(); h.check = [](const fs::path&) { return std::string(); };
          Installer v(vv, fakeEngine, h, {}, 200, 150); v.start();
          CHECK(finish(v).state == "failed" && low.fetched.empty() && v.neededBytes() == 200 && v.installedBytes() == 150); }
        voiceinstall::Hooks h = fake.hooks();
        h.check = [](const fs::path& dir) { return fs::exists(dir / L"run.exe") && !fs::exists(dir / L"download") ? std::string() : std::string("엔진이 없어"); };
        Installer v(vv, fakeEngine, h, {}, 200, 150);
        v.start();
        CHECK(finish(v).state == "done" && fs::exists(vv / L"run.exe") && !fs::exists(vv / L"python") && !fs::exists(vv / L"models") && !fs::exists(fs::path(vv) += L".partial"));
    }

    // Issue #126: 받아쓰기는 엔진 압축 하나와 models\ 의 모델 하나다. 파이썬이 없어도 models 폴더를 만들어 받는다
    {
        for (const char* m : {"small", "base"}) {
            const std::vector<File> real = voiceinstall::whisperFiles(m);
            CHECK(real.size() == 2 && real[0].kind == Kind::Engine && real[1].kind == Kind::Model && real[1].name == std::string("ggml-") + m + ".bin");
            CHECK(real[0].sha256.size() == 64 && real[1].sha256.size() == 64);
            CHECK(voiceinstall::whisperNeededBytes(m) > real[0].bytes + real[1].bytes);
        }
        std::vector<File> fakeWhisper = {{"whisper-bin-x64.zip", "https://x/w.zip", "", 0, Kind::Engine, ""}, {"ggml-small.bin", "https://x/s", "", 0, Kind::Model, ""}};
        for (auto& f : fakeWhisper) { const std::string body = "body:" + f.name; write(root / L"hash", body); f.sha256 = voiceinstall::sha256File(root / L"hash"); f.bytes = body.size(); }
        const fs::path wd = root / L"Suzune" / L"whisper";
        Fake fake;
        voiceinstall::Hooks h = fake.hooks();
        h.check = [](const fs::path& dir) { return fs::exists(dir / L"models" / L"ggml-small.bin") ? std::string() : std::string("모델이 없어"); };
        Installer v(wd, fakeWhisper, h, {}, 200, 150);
        v.start();
        const auto s = finish(v);
        if (s.state != "done") std::printf("whisper: %s\n", s.error.c_str());
        CHECK(s.state == "done" && fs::exists(wd / L"models" / L"ggml-small.bin") && !fs::exists(wd / L"python") && !fs::exists(fs::path(wd) += L".partial"));
    }

    fs::remove_all(root);
    std::printf(failures ? "%d failed\n" : "ok\n", failures);
    return failures ? 1 : 0;
}
