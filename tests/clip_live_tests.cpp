// 이 PC의 실제 클립보드 읽기(Issue #131 ④ §5). 클립보드를 덮어쓰므로 window 라벨로 CI 에서만 돈다(사용자 PC 의 클립보드를 지우지 않는다).
// 글·빈 클립보드·글이 아닌 내용·"기록 제외" 두 가지 표시·6000바이트 자르기를 clipboard::readNow 와 실행기로 확인한다. 읽은 글은 찍지 않는다.
#include <cstdio>
#include <string>
#include "../src/clipboard.hpp"

static int failures = 0;
#define CHECK(c) do { if (!(c)) { std::printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); ++failures; } } while (0)

// 클립보드를 비우고 글과 추가 형식을 넣는다. extra 가 0 이 아니면 value(DWORD) 를 그 형식으로 넣는다
static bool put(const wchar_t* text, UINT extra = 0, DWORD value = 0) {
    if (!OpenClipboard(nullptr)) return false;
    EmptyClipboard();
    bool ok = true;
    if (text) {
        const size_t bytes = (wcslen(text) + 1) * sizeof(wchar_t);
        HGLOBAL g = GlobalAlloc(GMEM_MOVEABLE, bytes);
        if (g) { memcpy(GlobalLock(g), text, bytes); GlobalUnlock(g); ok = SetClipboardData(CF_UNICODETEXT, g) != nullptr; } else ok = false;
    }
    if (extra) {
        HGLOBAL g = GlobalAlloc(GMEM_MOVEABLE, sizeof(DWORD));
        if (g) { *static_cast<DWORD*>(GlobalLock(g)) = value; GlobalUnlock(g); ok = ok && SetClipboardData(extra, g) != nullptr; } else ok = false;
    }
    CloseClipboard();
    return ok;
}

int main() {
    using clipboard::State;
    const UINT exclude = RegisterClipboardFormatW(L"ExcludeClipboardContentFromMonitorProcessing");
    const UINT history = RegisterClipboardFormatW(L"CanIncludeInClipboardHistory");
    const UINT other = RegisterClipboardFormatW(L"SuzuneTestNotText");

    CHECK(put(L"클립보드 시험 글 hello"));
    clipboard::Read r = clipboard::readNow();
    CHECK(r.state == State::Text && r.text == "클립보드 시험 글 hello");

    CHECK(put(nullptr));
    CHECK(clipboard::readNow().state == State::Empty);
    CHECK(put(L"   \r\n "));
    CHECK(clipboard::readNow().state == State::Empty);  // 빈칸뿐인 글
    CHECK(put(nullptr, other, 7));
    CHECK(clipboard::readNow().state == State::Empty);  // 글이 아닌 내용

    CHECK(put(L"암호 hunter2", exclude, 0));
    r = clipboard::readNow();
    CHECK(r.state == State::Excluded && r.text.empty());
    CHECK(put(L"암호 hunter2", history, 0));
    r = clipboard::readNow();
    CHECK(r.state == State::Excluded && r.text.empty());
    CHECK(put(L"기록해도 되는 글", history, 1));
    CHECK(clipboard::readNow().state == State::Text);

    std::wstring big(3000, L'가');  // 9000바이트
    CHECK(put(big.c_str()));
    clipboard::Executor e(nullptr);
    const pc::Found f = e.find(pc::Action::ClipSummary, "");
    CHECK(f.fail == pc::Failure::None && f.items.size() == 1);
    const pc::Done d = e.run(pc::Action::ClipSummary, f.items.at(0));
    CHECK(d.fail == pc::Failure::None && d.material.size() - (d.material.find("\n---\n") + 5) == 6000 && d.detail.find("앞부분만") != std::string::npos);
    std::printf("[clip] 글 %zu바이트, 판정 %s\n", d.material.size(), d.fail == pc::Failure::None ? "읽음" : "실패");

    CHECK(clipboard::writeNow("넣은 글\r\n둘째 줄") && clipboard::readNow().text == "넣은 글\r\n둘째 줄");  // 글 넣기(#175)

    put(nullptr);  // 시험 글을 남기지 않는다
    if (failures) { std::printf("%d failure(s)\n", failures); return 1; }
    std::printf("clip_live_tests ok\n");
    return 0;
}
