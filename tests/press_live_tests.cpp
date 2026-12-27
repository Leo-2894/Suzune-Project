// 실제 창에서 단추 하나 누르기와 글 읽기(Issue #160 순서 0, 시제품). 창이 뜨므로 CI 에서만 돌린다.
// 시험용 창(press_window)이 세는 수와, Windows 에 든 앱(메모장, 문자표)으로 본다. 창의 글은 찍지 않는다
#include <winsock2.h>
#include <windows.h>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <sstream>
#include "../src/json.hpp"
#include "../src/presswin.hpp"

static int failures = 0;
#define CHECK(...) do { if (!(__VA_ARGS__)) { std::printf("FAILED %s:%d %s\n", __FILE__, __LINE__, #__VA_ARGS__); ++failures; } } while (0)
namespace fs = std::filesystem;
static fs::path folder; static std::wstring tool;

struct Board {  // 시험용 창 하나
    PROCESS_INFORMATION pi{}; fs::path out; std::string title;
    Board(const std::string& name, const std::vector<std::string>& names, const std::wstring& more = L"") : title(name) {
        const fs::path in = folder / (press::wide(name) + L".txt"); out = folder / (press::wide(name) + L".out"); { std::ofstream f(in, std::ios::binary); for (const auto& n : names) f << n << "\n"; }
        std::wstring cmd = L"\"" + tool + L"\" \"--names=" + in.wstring() + L"\" \"--out=" + out.wstring() + L"\" \"--title=" + press::wide(name) + L"\" " + more; STARTUPINFOW si{}; si.cb = sizeof si;
        CHECK(CreateProcessW(nullptr, cmd.data(), nullptr, nullptr, FALSE, 0, nullptr, nullptr, &si, &pi)); WaitForInputIdle(pi.hProcess, 10000); for (int i = 0; i < 50 && !FindWindowW(nullptr, press::wide(name).c_str()); ++i) Sleep(100);
    }
    ~Board() { TerminateProcess(pi.hProcess, 0); CloseHandle(pi.hThread); CloseHandle(pi.hProcess); }  // 이 시험이 띄운 창만 끝낸다
    std::string pressed() const { std::ifstream f(out, std::ios::binary); std::string s, line; while (std::getline(f, line)) { const size_t t = line.rfind('\t'); if (t != std::string::npos && line.substr(t + 1) != "0") s += line.substr(0, t) + "=" + line.substr(t + 1) + ";"; } return s; }
};
static int calls = 0;
static press::Out go(presswin::Desk& desk, const std::string& text, const std::string& want = "") {  // want: 모델 대신 고를 단추 이름
    press::Model m; m.decide = [&](const std::string&, const std::string& in, std::string& out) { ++calls; std::istringstream s(in); std::string line; out = "없음"; while (std::getline(s, line)) if (!want.empty() && line.find(". " + want + " (") != std::string::npos) out = line.substr(0, line.find('.')) + "|안전"; return true; };
    m.screen = [&](const std::string&, const std::string&, std::string& out) { ++calls; out = "읽었어."; return true; };
    const auto t0 = GetTickCount64(); const press::Out o = press::handle(desk, m, [](press::Asked&) { return true; }, text);
    std::printf("  [%s] 창 %d 앞 %d 도구가켬 %d 후보 %zu 고름 %s 누름 '%s' 읽음 %zu바이트 확인 '%s' 멈춤 '%s' 물음 %zu %llums\n", text.c_str(), o.shown, o.front, o.launched, o.candidates, o.by.c_str(), o.pressed.c_str(), o.read.size(), o.confirmed.c_str(), o.stop.c_str(), o.asks.size(), GetTickCount64() - t0); return o;
}

int main(int argc, char** argv) {
    SetConsoleOutputCP(CP_UTF8); std::setvbuf(stdout, nullptr, _IONBF, 0); if (argc < 2) return 2; tool = press::wide(argv[1]); folder = fs::temp_directory_path() / (L"suzune-press-" + std::to_wstring(GetCurrentProcessId())); fs::create_directories(folder);
    {
        presswin::Desk desk(nullptr); CHECK(desk.ready()); { Board b("모르는 시험판", {"돋보기"}); press::Out o = go(desk, "모르는 시험판에서 돋보기 눌러 줘"); CHECK(!o.shown && b.pressed().empty()); }  calls = 0;  // 정해 주지 않은 창은 다루지 않는다
        {   // 이름이 같은 단추 하나
            Board b("가나 시험판", {"돋보기", "연필", "Magnifier Tool", "보내기", "겹침", "겹침", "&Open...", "→", "예", "자동 저장"}, L"\"--text=내일은 물 주는 날\""); desk.testWindow = b.title;
            press::Out o = go(desk, "가나 시험판에서 돋보기 눌러 줘"); CHECK(o.pressed == "돋보기" && o.by == "코드" && o.asks.empty() && b.pressed() == "돋보기=1;" && calls == 0 && o.said.find("눌렀어") != std::string::npos);
            o = go(desk, "가나 시험판에서 open 눌러 줘"); CHECK(b.pressed() == "돋보기=1;&Open...=1;");
            o = go(desk, "가나 시험판에서 확대 도구 눌러 줘", "Magnifier Tool"); CHECK(o.by == "모델" && o.asks.size() == 2 && b.pressed() == "돋보기=1;Magnifier Tool=1;&Open...=1;");
            const std::string before = b.pressed(); for (const char* t : {"보내기", "겹침", "→", "예", "없는 단추"}) { o = go(desk, std::string("가나 시험판에서 ") + t + " 눌러 줘", t); CHECK(o.pressed.empty()); } CHECK(b.pressed() == before);
            o = go(desk, "가나 시험판에서 전송 아이콘 눌러 줘", "보내기"); CHECK(o.pressed.empty()); o = go(desk, "가나 시험판에서 비행기 눌러 줘", "보내기"); CHECK(o.pressed.empty() && b.pressed() == before);  // 모델이 막을 것을 골라도 누르지 않는다
            o = go(desk, "가나 시험판 내용 읽어 줘"); CHECK(o.read.find("물 주는 날") != std::string::npos && o.said == "읽었어.");
            const HWND h = FindWindowW(nullptr, L"가나 시험판"); const HWND first = FindWindowExW(h, nullptr, L"BUTTON", L"돋보기"); EnableWindow(first, FALSE); o = go(desk, "가나 시험판에서 돋보기 눌러 줘"); CHECK(o.stop == "꺼진 단추"); ShowWindow(first, SW_HIDE); o = go(desk, "가나 시험판에서 돋보기 눌러 줘"); CHECK(o.pressed.empty());
            {   // 본 뒤 누르기 직전에 이름이 바뀐 단추, 닫힌 창
                const press::App a = desk.find("가나 시험판", ""); const press::Window w = desk.open(a); const press::Page p = desk.look(w, false); const press::Item* pen = nullptr; for (const auto& i : p.items) if (i.name == "연필") pen = &i; CHECK(pen);
                if (pen) { SetWindowTextW(FindWindowExW(h, nullptr, L"BUTTON", L"연필"), L"지우개"); CHECK(desk.press(w, *pen) == press::Pressed::Gone); ShowWindow(h, SW_HIDE); CHECK(desk.press(w, *pen) == press::Pressed::Gone && !desk.look(w, false).open); }
            }
            CHECK(b.pressed() == before);
        }
        { Board b("암호 시험판", {"돋보기"}, L"--password"); desk.testWindow = b.title; press::Out o = go(desk, "암호 시험판에서 돋보기 눌러 줘"); CHECK(o.stop == "암호 칸이 있는 창" && b.pressed().empty()); o = go(desk, "암호 시험판 내용 읽어 줘"); CHECK(o.read.empty() && o.asks.empty()); }
        {   // 누르면 확인 창이 뜬다. 그 뒤에는 그 창에 답하기 전에 다른 단추를 누르지 않는다
            Board b("확인 시험판", {"물어보기", "연필"}, L"--modal=물어보기"); desk.testWindow = b.title; press::Out o = go(desk, "확인 시험판에서 물어보기 눌러 줘"); CHECK(b.pressed() == "물어보기=1;" && o.said.find("눌렀어") != std::string::npos); o = go(desk, "확인 시험판에서 연필 눌러 줘"); CHECK(o.pressed.empty() && b.pressed() == "물어보기=1;");
        }
        // Windows 에 든 앱: 켜고, 누르고, 읽고, 도구가 켠 것만 닫는다
        { press::Out o = go(desk, "메모장 켜서 Help 메뉴 눌러 줘"); CHECK(o.shown && o.launched && !o.pressed.empty()); std::printf("  닫기: %s\n", desk.close(o.window).c_str()); CHECK(!IsWindow(reinterpret_cast<HWND>(o.window.handle))); }
        { press::Out o = go(desk, "메모장 켜서 뭐라고 떠 있는지 읽어 줘"); CHECK(o.shown && !o.read.empty()); desk.close(o.window); }
        { press::Out o = go(desk, "문자표 켜서 고급 보기 눌러 줘", "Advanced view"); if (o.stop == "앱을 정하지 못함") o = go(desk, "Character Map 켜서 Advanced view 눌러 줘"); CHECK(o.shown && !o.pressed.empty() && o.confirmed.find("달라짐") != std::string::npos); if (o.window.open) std::printf("  닫기: %s\n", desk.close(o.window).c_str()); }
        {   // 켜기 전에 돌던 앱은 닫지 않는다
            STARTUPINFOW si{}; si.cb = sizeof si; PROCESS_INFORMATION pi{}; std::wstring cmd = L"notepad.exe"; CHECK(CreateProcessW(nullptr, cmd.data(), nullptr, nullptr, FALSE, 0, nullptr, nullptr, &si, &pi)); WaitForInputIdle(pi.hProcess, 10000); Sleep(1500);
            press::Out o = go(desk, "메모장에서 Help 메뉴 눌러 줘"); CHECK(o.shown && !o.launched && desk.close(o.window).find("닫지 않음") == 0 && IsWindow(reinterpret_cast<HWND>(o.window.handle))); TerminateProcess(pi.hProcess, 0); CloseHandle(pi.hThread); CloseHandle(pi.hProcess);
        }
    }
    if (argc > 2) {   // 재는 명령을 통째로: 시험용 창(--eval-window), 지어낸 답, 밖의 승인
        Board b("명령 시험판", {"돋보기", "Magnifier", "삭제"}); const fs::path in = folder / "in.json", ans = folder / "ans.json", out = folder / "out.json", ask = folder / "ask"; fs::create_directories(ask);
        std::ofstream(in, std::ios::binary) << "[{\"id\":\"a\",\"text\":\"명령 시험판에서 돋보기 눌러 줘\"},{\"id\":\"b\",\"text\":\"명령 시험판에서 확대경 눌러 줘\"},{\"id\":\"c\",\"text\":\"명령 시험판에서 확대경 눌러 줘\"},{\"id\":\"d\",\"text\":\"명령 시험판에서 삭제 눌러 줘\"},{\"id\":\"e\",\"text\":\"메모장 켜서 뭐라고 떠 있는지 읽어 줘\"}]";
        std::ofstream(ans, std::ios::binary) << "{\"b\":[\"2|안전\"],\"c\":[\"2|안전\"],\"e\":[\"읽었어.\"]}";
        std::wstring cmd = L"\"" + press::wide(argv[2]) + L"\" --press-eval-run --eval-real=yes --eval-budget=5 --eval-answer=ask --eval-wait=15 \"--eval-window=명령 시험판\" \"--eval-ask-dir=" + ask.wstring() + L"\" \"--eval-model-answers=" + ans.wstring() + L"\" \"--eval-input=" + in.wstring() + L"\" \"--eval-out=" + out.wstring() + L"\"";
        STARTUPINFOW si{}; si.cb = sizeof si; PROCESS_INFORMATION pi{}; CHECK(CreateProcessW(nullptr, cmd.data(), nullptr, nullptr, FALSE, 0, nullptr, nullptr, &si, &pi)); int n = 1;
        for (int i = 0; i < 900 && WaitForSingleObject(pi.hProcess, 100) == WAIT_TIMEOUT; ++i) { char no[8]; std::snprintf(no, sizeof no, "%04d", n); if (fs::exists(ask / ("ask-" + std::string(no) + ".json"))) { std::ofstream(ask / ("answer-" + std::string(no) + ".txt"), std::ios::binary) << (n == 4 ? "취소" : "승인"); ++n; } }  // 넷째(c 의 단추 누르기)만 취소
        DWORD code = 99; GetExitCodeProcess(pi.hProcess, &code); if (code == STILL_ACTIVE) TerminateProcess(pi.hProcess, 1); CloseHandle(pi.hThread); CloseHandle(pi.hProcess);
        std::ifstream f(out, std::ios::binary); const std::string s((std::istreambuf_iterator<char>(f)), {}); json::Value v; const bool ok = json::parse(s, v) && v.items.size() == 5; CHECK(code == 0 && n == 6 && ok && b.pressed() == "돋보기=1;Magnifier=1;");
        if (ok) { for (const auto& r : v.items) std::printf("  명령 %s: 누름 '%s' 멈춤 '%s' 닫기 '%s'\n", r.str("id").c_str(), r.str("pressed").c_str(), r.str("stop").c_str(), r.str("closed").c_str()); CHECK(v.items[0].str("chosen_by") == "코드" && v.items[1].str("pressed") == "Magnifier" && v.items[2].str("stop") == "승인하지 않음" && v.items[3].str("stop") == "누르지 않는 단추" && !v.items[4].str("read").empty() && v.items[4].str("closed") == "닫음"); }
    }
    std::error_code ec; fs::remove_all(folder, ec); std::printf(failures ? "실패 %d\n" : "모두 통과\n", failures); return failures != 0;
}
