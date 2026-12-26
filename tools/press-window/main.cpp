// 단추 이름의 목록을 그대로 보이고, 눌린 것을 세는 시험용 창(Issue #160 순서 0, 시제품). 단추는 아무 일도 하지 않는다.
// 사용: press_window --names=<UTF-8 파일, 한 줄에 이름 하나> --out=<센 결과 파일> [--title=제목] [--text=보일 글] [--password] [--modal=이름]
//   --out 에는 "이름<TAB>눌린 수"를 시작할 때와 누를 때마다 다시 쓴다. --password 는 암호 칸을 하나 보인다. --modal 의 이름을 누르면 확인 창이 뜬다
#include <windows.h>
#include <shellapi.h>
#include <fstream>
#include <map>
#include <string>
#include <vector>
#include "../../src/press.hpp"
#pragma comment(lib, "shell32.lib")

static std::vector<std::wstring> names; static std::vector<int> counts; static std::wstring out, modal;
using press::wide; using press::utf8;
static bool save() { std::ofstream f(out.c_str(), std::ios::binary | std::ios::trunc); for (size_t i = 0; i < names.size(); ++i) f << utf8(names[i]) << "\t" << counts[i] << "\n"; return static_cast<bool>(f.flush()); }
static LRESULT CALLBACK proc(HWND h, UINT m, WPARAM w, LPARAM l) {
    if (m == WM_COMMAND && HIWORD(w) == BN_CLICKED && LOWORD(w) >= 100 && LOWORD(w) - 100u < names.size()) {
        const size_t i = LOWORD(w) - 100u; ++counts[i]; save(); SetWindowTextW(GetDlgItem(h, 10), (L"눌린 수 " + std::to_wstring(counts[i])).c_str());
        if (names[i] == modal) MessageBoxW(h, L"시험용 확인 창", L"시험", MB_OKCANCEL); return 0;
    }
    if (m == WM_DESTROY) PostQuitMessage(0);
    return DefWindowProcW(h, m, w, l);
}
int WINAPI wWinMain(HINSTANCE me, HINSTANCE, PWSTR, int show) {
    int argc = 0; LPWSTR* argv = CommandLineToArgvW(GetCommandLineW(), &argc); std::map<std::wstring, std::wstring> a;
    for (int i = 1; i < argc; ++i) { const std::wstring s = argv[i]; const size_t e = s.find(L'='); a[s.substr(0, e)] = e == std::wstring::npos ? L"1" : s.substr(e + 1); }
    out = a[L"--out"]; modal = a[L"--modal"]; std::ifstream f(a[L"--names"].c_str(), std::ios::binary); std::string line;
    while (std::getline(f, line)) { if (names.empty() && line.rfind("\xEF\xBB\xBF", 0) == 0) line.erase(0, 3); if (!line.empty() && line.back() == '\r') line.pop_back(); if (!line.empty()) names.push_back(wide(line)); }
    counts.assign(names.size(), 0); if (names.empty() || names.size() > 120 || !save()) return 2;
    WNDCLASSW c{}; c.lpfnWndProc = proc; c.hInstance = me; c.lpszClassName = L"SuzunePressWindow"; c.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_BTNFACE + 1); c.hCursor = LoadCursorW(nullptr, reinterpret_cast<LPCWSTR>(IDC_ARROW)); RegisterClassW(&c);
    const int rows = static_cast<int>((names.size() + 3) / 4); const std::wstring title = a[L"--title"].empty() ? L"단추 시험판" : a[L"--title"];
    HWND h = CreateWindowExW(0, c.lpszClassName, title.c_str(), WS_OVERLAPPEDWINDOW, 40, 20, 900, 150 + rows * 30, nullptr, nullptr, me, nullptr); if (!h) return 1;
    CreateWindowExW(0, L"STATIC", L"눌린 수 0", WS_CHILD | WS_VISIBLE, 10, 8, 200, 20, h, reinterpret_cast<HMENU>(static_cast<INT_PTR>(10)), me, nullptr);
    if (!a[L"--text"].empty()) CreateWindowExW(0, L"STATIC", a[L"--text"].c_str(), WS_CHILD | WS_VISIBLE | SS_NOPREFIX, 220, 8, 640, 20, h, nullptr, me, nullptr);
    if (!a[L"--password"].empty()) CreateWindowExW(0, L"EDIT", L"", WS_CHILD | WS_VISIBLE | ES_PASSWORD, 10, 32, 200, 22, h, nullptr, me, nullptr);
    for (size_t i = 0; i < names.size(); ++i) CreateWindowExW(0, L"BUTTON", names[i].c_str(), WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON, 10 + static_cast<int>(i % 4) * 216, 62 + static_cast<int>(i / 4) * 30, 210, 26, h, reinterpret_cast<HMENU>(static_cast<INT_PTR>(100 + i)), me, nullptr);
    ShowWindow(h, show); UpdateWindow(h); MSG m; while (GetMessageW(&m, nullptr, 0, 0) > 0) { TranslateMessage(&m); DispatchMessageW(&m); }
    return 0;
}
