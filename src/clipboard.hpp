#pragma once
// 클립보드 요약·번역의 읽기(Issue #131 §5). 글만 읽고, 비었거나 글이 아니면 "클립보드에 글이 없어",
// 암호 관리자 등이 "기록 제외"로 표시한 내용(ExcludeClipboardContentFromMonitorProcessing·CanIncludeInClipboardHistory=0)은 읽지 않는다.
// 6000바이트를 넘으면 앞부분만 쓴다. 숫자 가리기와 요청에 넣는 일은 commands.hpp(materialReply)가 한다. 읽은 글은 작업 기록에 남지 않는다(pc::Done::material).
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <chrono>
#include <functional>
#include <memory>
#include <string>
#include <thread>
#include "tasks.hpp"

namespace clipboard {

enum class State { Text, Empty, Excluded, Busy };
struct Read { State state = State::Empty; std::string text; };
constexpr size_t kMaxBytes = 6000;

// 이 PC의 클립보드를 한 번 읽는다. 다른 앱이 잡고 있으면 잠깐 다시 해 보고 Busy.
inline Read readNow() {
    const UINT exclude = RegisterClipboardFormatW(L"ExcludeClipboardContentFromMonitorProcessing");
    const UINT history = RegisterClipboardFormatW(L"CanIncludeInClipboardHistory");
    bool open = false;
    for (int i = 0; i < 10 && !(open = OpenClipboard(nullptr) != 0); ++i) std::this_thread::sleep_for(std::chrono::milliseconds(30));
    if (!open) return {State::Busy, {}};
    Read r;
    if (exclude && IsClipboardFormatAvailable(exclude)) r.state = State::Excluded;
    else if (history && IsClipboardFormatAvailable(history)) {
        if (HANDLE h = GetClipboardData(history)) {
            if (const void* p = GlobalLock(h)) { if (GlobalSize(h) >= sizeof(DWORD) && *static_cast<const DWORD*>(p) == 0) r.state = State::Excluded; GlobalUnlock(h); }
        }
    }
    if (r.state != State::Excluded && IsClipboardFormatAvailable(CF_UNICODETEXT)) {
        if (HANDLE h = GetClipboardData(CF_UNICODETEXT)) {
            if (const wchar_t* w = static_cast<const wchar_t*>(GlobalLock(h))) {
                const size_t n = wcsnlen(w, GlobalSize(h) / sizeof(wchar_t));
                const int len = WideCharToMultiByte(CP_UTF8, 0, w, static_cast<int>(n), nullptr, 0, nullptr, nullptr);
                if (len > 0) { r.text.resize(static_cast<size_t>(len)); WideCharToMultiByte(CP_UTF8, 0, w, static_cast<int>(n), r.text.data(), len, nullptr, nullptr); }
                GlobalUnlock(h);
            }
        }
        if (r.text.find_first_not_of(" \t\r\n") != std::string::npos) r.state = State::Text;
        else r.text.clear();
    }
    CloseClipboard();
    return r;
}

// 클립보드 동작은 이 실행기가, 나머지는 base 가 한다. read 는 시험에서 가짜로 바꾼다.
struct Executor : pc::Executor {
    explicit Executor(std::shared_ptr<pc::Executor> b, std::function<Read()> r = readNow) : base(b ? std::move(b) : std::make_shared<pc::Executor>()), read(std::move(r)) {}
    std::shared_ptr<pc::Executor> base;
    std::function<Read()> read;

    bool supports(pc::Action a) const override { return pc::clipAction(a) || base->supports(a); }
    static pc::Failure refused(State s, std::string& why) {
        why = s == State::Excluded ? "기록 제외로 표시된 클립보드 내용(암호 관리자 등)이라 읽지 않았어."
            : s == State::Busy ? "다른 앱이 클립보드를 쓰고 있어서 읽지 못했어. 잠시 뒤 다시 해 줘." : "클립보드에 글이 없어.";
        return s == State::Excluded ? pc::Failure::NoPermission : s == State::Busy ? pc::Failure::ExecFailed : pc::Failure::NoTarget;
    }
    pc::Found find(pc::Action a, const std::string& w) override {
        if (!pc::clipAction(a)) return base->find(a, w);
        const State s = read().state;  // 글은 여기서 버린다. 실행할 때 다시 읽는다
        if (s != State::Text) { pc::Found f; f.fail = refused(s, f.why); return f; }
        return {pc::Failure::None, "", {pc::Target{"복사해 둔 글", "clipboard", "", 0, 0}}};
    }
    pc::Done run(pc::Action a, const pc::Target& t) override {
        if (!pc::clipAction(a)) return base->run(a, t);
        Read r = read();
        if (r.state != State::Text) { pc::Done d; d.fail = refused(r.state, d.detail); return d; }
        const bool cut = r.text.size() > kMaxBytes;
        if (cut) {  // UTF-8 글자 중간에서 자르지 않는다
            size_t n = kMaxBytes;
            while (n > 0 && (static_cast<unsigned char>(r.text[n]) & 0xC0) == 0x80) --n;
            r.text.resize(n);
        }
        size_t chars = 0; for (unsigned char c : r.text) chars += (c & 0xC0) != 0x80;
        const std::string n = std::to_string(chars) + "자";
        return {pc::Failure::None, "클립보드 글 " + n + "를 읽었어." + (cut ? " 6000바이트를 넘어 앞부분만 썼어." : ""),
                std::string(pc::kClipHead) + " (" + n + (cut ? ", 앞부분만" : "") + ")\n---\n" + r.text};
    }
};

}  // namespace clipboard
