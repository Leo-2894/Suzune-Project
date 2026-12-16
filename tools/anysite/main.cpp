// 어느 사이트든 다루기 시제품을 실제 브라우저로 재는 개발용 도구(Issue #144 순서 0). 제품에 들어가지 않고 머지하지 않는다. 쓰는 법과 안전: tools/anysite/README.md
// shortcut: 임시 프로필 브라우저, 음소거, 화면·전원 확인은 유튜브 시험 도구의 파일을 통째로 가져와 쓴다. 머지할 코드가 되면 공통 파일로 뗀다.
#define main youtubeCheckMain
#pragma warning(push)
#pragma warning(disable : 4505)  // 여기서 쓰지 않는 유튜브 도구의 함수
#include "../youtube-check/main.cpp"
#undef main
#include "selftest.hpp"

static int selfTest() {
    int bad = 0, ran = 0;
    for (const std::string name : {"chrome", "edge"}) {
        const std::wstring exe = browserExe(name); if (exe.empty()) { std::printf("[%s] 실패: 브라우저가 없어\n", name.c_str()); ++bad; continue; }
        Browser b(exe, 10 * ++ran), w(exe, 10 * ran + 1); Desk desk;
        bad += selftest::run(name, [&](const std::string& u) { return b.open(u); }, [&](const std::string& u) { return w.open(u); }, [&] { desk.front(); return GetForegroundWindow(); });
        if (!b.close() || !w.close()) { std::printf("[%s] 실패: 임시 프로필이나 프로세스가 남았어\n", name.c_str()); ++bad; }
    }
    std::printf("실패 %d\n", bad); return bad ? 1 : 0;
}

int main(int argc, char** argv) {
    SetConsoleOutputCP(CP_UTF8);
    if (argc == 2 && std::string(argv[1]) == "--selftest") { if (FAILED(CoInitializeEx(nullptr, COINIT_MULTITHREADED))) return 2; return selfTest(); }
    std::puts("--selftest: 시험용 사이트로 창 시험(창이 뜬다. CI 에서만)"); return 2;
}
#pragma warning(pop)
