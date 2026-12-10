#pragma once
// 실행 파일 둘레의 위치(Issue #105). 저장소에서 빌드해 쓰면 상위 폴더가 저장소라 거기의 debug\, avatars\, runtime\ 을 쓴다.
// 설치본(실행 파일 옆에 installed.txt 가 있다)은 설치 폴더 밖의 상위 폴더를 읽거나 쓰지 않고 사용자 폴더를 쓴다.
#include <filesystem>
#include <vector>

namespace layout {

namespace fs = std::filesystem;

struct Layout {
    bool installed = false;
    fs::path debugDir;                // /debug 가 저장하는 곳
    fs::path repoRuntime;             // 저장소의 음성 런타임. 설치본은 비어 있다
    std::vector<fs::path> avatarDirs;  // 내장 캐릭터의 그림을 찾는 곳(앞이 먼저)
};

// userRoot: 이번 실행이 쓰는 사용자 폴더(모의 모드는 지정하지 않으면 비어 있다). appData: %APPDATA%
inline Layout around(const fs::path& exeDir, const fs::path& userRoot, const fs::path& appData) {
    Layout l;
    std::error_code ec;
    l.installed = fs::is_regular_file(exeDir / L"installed.txt", ec);
    if (l.installed) {
        const fs::path user = !userRoot.empty() ? userRoot : appData.empty() ? fs::path() : appData / L"Suzune";
        l.debugDir = user.empty() ? fs::path() : user / L"debug";
    } else {
        l.debugDir = exeDir.parent_path() / L"debug";
        l.repoRuntime = exeDir.parent_path() / L"runtime" / L"kokoro";
        l.avatarDirs.push_back(exeDir.parent_path() / L"avatars");
    }
    if (!userRoot.empty()) l.avatarDirs.push_back(userRoot / L"avatars");
    return l;
}

}  // namespace layout
