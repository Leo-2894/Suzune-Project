// 창 놓기 시제품(Issue #142 순서 0, 4-2). 머지하지 않는 측정 도구다.
// 쓰기: place_proto --check [--out=<git 제외 폴더>]   앱을 실행하지 않고 설치된 앱을 일반·스토어·브라우저·Electron 으로 나눠 적는다
//       place_proto --list=<tsv> --out=<git 제외 폴더> --go   2단계(사용자가 마더 세션에서 시각과 앱 목록을 허락한 뒤에만). 먼저 음소거한다
// 목록 tsv: 앱 이름 \t 자리(왼쪽|오른쪽|최대|저장) \t 실행(보통|임시) [\t 저장한 자리 l,t,r,b]. 이미 열린 앱은 새로 켜지 않고 그 창을 옮긴다. 시험이 연 창만 닫는다.
// "임시"는 브라우저·Electron 앱을 로그인 없는 새 프로필(--user-data-dir=<out>\\profile-N)로 새로 켠다. 사용자의 평소 창은 건드리지 않는다.
#include <winsock2.h>
#include <windows.h>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iterator>
#include "../../src/pcwin.hpp"
#include "../../src/syswin.hpp"
#include "place.hpp"

namespace fs = std::filesystem;
static std::string slurp(const fs::path& p) { std::ifstream f(p, std::ios::binary); return std::string(std::istreambuf_iterator<char>(f), {}); }

// 로그인 없는 임시 프로필로 새로 켜고 그 프로세스의 창을 기다린다
static HWND launchTemp(const std::string& name, const fs::path& profile) {
    std::wstring exe;
    for (const auto& a : pcwin::startApps()) if (!a.packaged && a.name == name) exe = a.exe;
    if (exe.empty()) return nullptr;
    std::wstring cmd = L"\"" + exe + L"\" --user-data-dir=\"" + profile.wstring() + L"\" --no-first-run --no-default-browser-check --new-window";
    STARTUPINFOW si{}; si.cb = sizeof(si); PROCESS_INFORMATION pi{};
    if (!CreateProcessW(exe.c_str(), cmd.data(), nullptr, nullptr, FALSE, 0, nullptr, nullptr, &si, &pi)) return nullptr;
    CloseHandle(pi.hThread); CloseHandle(pi.hProcess);
    for (int i = 0; i < 80; ++i) {
        Sleep(250);
        for (const auto& w : pcwin::openWindows()) if (w.w.pid == pi.dwProcessId) return reinterpret_cast<HWND>(w.w.handle);
    }
    return nullptr;
}

static const char* kind(const pcwin::App& a) {
    if (a.packaged) return "스토어";
    const fs::path exe(a.exe);
    const std::string base = pcwin::utf8(pcwin::lowerW(exe.stem().wstring()));
    for (const char* b : {"chrome", "msedge", "firefox", "brave", "whale", "opera"}) if (base == b) return "브라우저";
    std::error_code ec; const fs::path res = exe.parent_path() / L"resources";
    if (fs::exists(res / L"app.asar", ec) || fs::exists(res / L"app" / L"package.json", ec) || fs::exists(res / L"electron.asar", ec)) return "Electron";
    return "일반";
}

int main(int argc, char** argv) {
    SetConsoleOutputCP(CP_UTF8);
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);  // 창 사각형을 실제 픽셀로 잰다
    bool check = false, go = false; std::string list, outDir;
    for (int i = 1; i < argc; ++i) {
        const std::string a = argv[i]; auto val = [&](const char* k, std::string& v) { const std::string p = std::string(k) + "="; if (a.rfind(p, 0)) return false; v = a.substr(p.size()); return true; };
        if (a == "--check") check = true; else if (a == "--go") go = true; else if (val("--list", list) || val("--out", outDir)) {}
        else { std::printf("모르는 인자: %s\n", a.c_str()); return 2; }
    }
    if (FAILED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED))) return 2;
    const fs::path out = fs::u8path(outDir); std::error_code ec;
    if (!outDir.empty()) fs::create_directories(out, ec);
    if (check) {  // 앱을 실행하지 않는다
        std::string s = "종류\t이름\n";
        for (const auto& a : pcwin::startApps()) s += std::string(kind(a)) + "\t" + a.name + "\n";
        if (!outDir.empty()) std::ofstream(out / "apps.tsv", std::ios::binary) << s; else std::fputs(s.c_str(), stdout);
        std::printf("작업 영역 %zu개\n", place::workAreas().size());
        return 0;
    }
    if (!go || list.empty() || outDir.empty()) { std::puts("--list, --out, --go 를 확인해. 2단계는 허락받은 시각에만 돌린다."); return 2; }

    syswin::WinDevices dev;
    const int muted = dev.muted();
    if (muted < 0) { std::puts("음소거 상태를 읽지 못해. 시작하지 않았어."); return 3; }
    if (!muted && (!dev.setMuted(true) || dev.muted() != 1)) { std::puts("음소거하지 못해. 시작하지 않았어."); dev.setMuted(false); return 3; }
    struct Unmute { syswin::WinDevices& d; bool was; ~Unmute() { if (!was) d.setMuted(false); } } unmute{dev, muted == 1};

    std::ofstream res(out / "place-result.tsv", std::ios::binary | std::ios::app);
    res << "앱\t자리\t새로 켬\t성공\t앱의 말\t놓으려던 사각형\t놓은 뒤 사각형\t1초 뒤 사각형\t원인\n";
    std::vector<HWND> mine;
    pcwin::WinExecutor ex;
    const std::string tsv = slurp(fs::u8path(list));
    for (size_t p = 0; p < tsv.size();) {
        size_t e = tsv.find('\n', p); if (e == std::string::npos) e = tsv.size();
        std::string line = tsv.substr(p, e - p); p = e + 1;
        if (!line.empty() && line.back() == '\r') line.pop_back();
        std::vector<std::string> f; for (size_t q = 0;;) { const size_t z = line.find('\t', q); f.push_back(line.substr(q, z == std::string::npos ? std::string::npos : z - q)); if (z == std::string::npos) break; q = z + 1; }
        if (f.size() < 2 || f[0].empty() || f[0][0] == '#') continue;
        const place::Spot spot = place::spotOf(f[1]);
        RECT saved{120, 120, 1020, 720};
        const bool temp = f.size() > 2 && f[2] == "임시";
        if (f.size() > 3) sscanf_s(f[3].c_str(), "%ld,%ld,%ld,%ld", &saved.left, &saved.top, &saved.right, &saved.bottom);
        HWND h = nullptr; bool opened = false; std::string why;
        const pc::Found open = temp ? pc::Found{pc::Failure::NoTarget, "", {}} : ex.find(pc::Action::Focus, f[0]);
        if (temp) {
            h = launchTemp(f[0], out / ("profile-" + std::to_string(mine.size() + 1)));
            if (h) { opened = true; mine.push_back(h); Sleep(1500); } else why = "임시 프로필로 켠 창을 찾지 못했어.";
        } else if (!open.items.empty()) h = reinterpret_cast<HWND>(open.items[0].window);
        else if (open.fail == pc::Failure::NoPermission) why = open.why;  // 관리자 권한 창은 옮길 수 없다고 말한다
        else {
            const pc::Found l = ex.find(pc::Action::Launch, f[0]);
            if (l.items.empty()) why = l.why.empty() ? "앱을 찾지 못했어." : l.why;
            else {
                const pc::Done d = ex.run(pc::Action::Launch, l.items[0]);
                if (d.fail != pc::Failure::None) why = d.detail;
                else { h = reinterpret_cast<HWND>(d.opened.window); opened = true; mine.push_back(h); Sleep(1500); }  // 첫 화면이 자리 잡기를 기다린다
            }
        }
        place::Result r;
        if (h) { r = place::put(h, spot, saved); Sleep(1000); }
        const RECT later = h ? place::frame(h) : RECT{};
        res << f[0] << '\t' << place::spotName(spot) << '\t' << (opened ? "예" : "아니오") << '\t' << (r.ok ? "성공" : "실패") << '\t' << (h ? r.said : why) << '\t'
            << place::rectText(r.want) << '\t' << place::rectText(r.got) << '\t' << place::rectText(later) << '\t' << why << '\n' << std::flush;
        std::printf("%s %s: %s\n", f[0].c_str(), place::spotName(spot), h ? r.said.c_str() : why.c_str());
    }
    for (HWND h : mine) if (IsWindow(h)) PostMessageW(h, WM_CLOSE, 0, 0);  // 시험이 연 창만, 보통의 닫기 요청으로
    return 0;
}
