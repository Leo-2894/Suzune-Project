#pragma once
// 클립보드 요약·번역의 읽기(Issue #131 §5)와 글 넣기(#175). 글만 읽고, 비었거나 글이 아니면 "클립보드에 글이 없어",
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
#include "memory.hpp"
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

// 글을 넣는다. 넣을 자리를 먼저 마련하고 나서 비운다(마련하지 못하면 있던 것을 그대로 둔다)
inline bool writeNow(const std::string& text) {
    const int n = MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), nullptr, 0);
    HGLOBAL g = n > 0 ? GlobalAlloc(GMEM_MOVEABLE, (static_cast<size_t>(n) + 1) * sizeof(wchar_t)) : nullptr;
    wchar_t* w = g ? static_cast<wchar_t*>(GlobalLock(g)) : nullptr;
    if (w) { MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), w, n); w[n] = 0; GlobalUnlock(g); }
    bool open = false;
    for (int i = 0; w && i < 10 && !(open = OpenClipboard(nullptr) != 0); ++i) std::this_thread::sleep_for(std::chrono::milliseconds(30));
    const bool ok = open && EmptyClipboard() && SetClipboardData(CF_UNICODETEXT, g);
    if (open) CloseClipboard();
    if (!ok && g) GlobalFree(g);
    return ok;
}

// 클립보드 동작은 이 실행기가, 나머지는 base 가 한다. read 는 시험에서 가짜로 바꾼다.
struct Executor : pc::Executor {
    explicit Executor(std::shared_ptr<pc::Executor> b, std::function<Read()> r = readNow) : base(b ? std::move(b) : std::make_shared<pc::Executor>()), read(std::move(r)) {}
    std::shared_ptr<pc::Executor> base;
    std::function<Read()> read;
    std::function<bool(const std::string&)> write = writeNow;
    std::function<std::pair<bool, std::string>(const std::string& how, const std::string& text)> edit;  // 고친 글이나 못 한 까닭. 없으면 고치기는 하지 않는다

    bool supports(pc::Action a) const override { return pc::clipAction(a) || a == pc::Action::ClipSet || (a == pc::Action::ClipEdit && edit) || base->supports(a); }
    static pc::Failure refused(State s, std::string& why) {
        why = s == State::Excluded ? "기록 제외로 표시된 클립보드 내용(암호 관리자 등)이라 읽지 않았어."
            : s == State::Busy ? "다른 앱이 클립보드를 쓰고 있어서 읽지 못했어. 잠시 뒤 다시 해 줘." : "클립보드에 글이 없어.";
        return s == State::Excluded ? pc::Failure::NoPermission : s == State::Busy ? pc::Failure::ExecFailed : pc::Failure::NoTarget;
    }
    // 승인 칸을 띄울 때의 글인지 알아볼 표시. 글은 남기지 않는다(#175)
    static unsigned long long markOf(const std::string& text) { const unsigned long long h = std::hash<std::string>{}(text); return h ? h : 1; }
    pc::Found find(pc::Action a, const std::string& w) override {
        if (a == pc::Action::ClipSet) {
            const std::string text = pc::writtenOf(a, w).text; if (text.empty()) return {pc::Failure::NoTarget, "넣을 글이 없어.", {}};
            pc::Target t{"클립보드", "clipboard", "", 0, 0}; t.title = text; return {pc::Failure::None, pc::shownBody("넣을 글", text), {t}};
        }
        const bool change = a == pc::Action::ClipEdit && edit;
        if (!pc::clipAction(a) && !change) return base->find(a, w);
        const Read r = read();  // 글은 여기서 버리고 표시만 남긴다. 실행할 때 다시 읽는다
        if (r.state != State::Text) { pc::Found f; f.fail = refused(r.state, f.why); return f; }
        pc::Found f{pc::Failure::None, "", {pc::Target{"복사해 둔 글", "clipboard", "", 0, 0}}};
        f.items[0].mark = markOf(r.text);
        if (change) { f.items[0].title = w.substr(0, w.find('\n')); f.why = "고칠 방법: " + f.items[0].title + "\n누르면 이 글을 연결된 AI에 보내고, 복사해 둔 원래 글은 고친 글로 바뀌어."; }
        return f;
    }
    pc::Done run(pc::Action a, const pc::Target& t) override {
        if (a == pc::Action::ClipSet) {  // 넣은 뒤 다시 읽어 같은지만 본다
            std::string s; for (const char c : t.title) { if (c == '\r') continue; if (c == '\n') s += '\r'; s += c; }
            if (!write(s)) return {pc::Failure::ExecFailed, "다른 앱이 클립보드를 쓰고 있어서 넣지 못했어. 잠시 뒤 다시 해 줘."};
            if (read().text != s) return {pc::Failure::VerifyFailed, "넣은 글이 클립보드에 있는지 확인하지 못했어."};
            return {pc::Failure::None, "넣은 글: " + pc::briefBody(t.title)};
        }
        const bool change = a == pc::Action::ClipEdit && edit;
        if (!pc::clipAction(a) && !change) return base->run(a, t);
        Read r = read();
        if (r.state != State::Text) { pc::Done d; d.fail = refused(r.state, d.detail); return d; }
        if (t.mark && markOf(r.text) != t.mark) return {pc::Failure::ExecFailed, "그사이 다른 것을 복사해서 하지 않았어."};
        if (change) {  // 일부만 고쳐 바꾸면 나머지 글이 없어지므로, 다 보낼 수 없는 글은 고치지 않는다
            if (r.text.size() > kMaxBytes) return {pc::Failure::ExecFailed, "복사해 둔 글이 길어서(6000바이트까지) 고치지 않았어. 글은 그대로 있어."};
            if (maskNumbers(r.text) != r.text) return {pc::Failure::NoPermission, "카드나 계좌 번호 같은 긴 숫자가 있어서 보내지 않았어. 글은 그대로 있어."};
            const auto got = edit(t.title, r.text);
            if (!got.first) return {pc::Failure::ExecFailed, got.second + " 글은 그대로 있어."};
            const Read now = read(); if (now.state != State::Text || now.text != r.text) return {pc::Failure::ExecFailed, "고치는 동안 다른 것을 복사해서 바꾸지 않았어."};
            std::string s; for (const char c : got.second) { if (c == '\r') continue; if (c == '\n') s += '\r'; s += c; }
            if (!write(s)) return {pc::Failure::ExecFailed, "다른 앱이 클립보드를 쓰고 있어서 넣지 못했어. 잠시 뒤 다시 해 줘."};
            if (read().text != s) return {pc::Failure::VerifyFailed, "고친 글이 클립보드에 있는지 확인하지 못했어."};
            size_t n = 0; for (unsigned char c : got.second) n += (c & 0xC0) != 0x80;
            return {pc::Failure::None, "고친 글 " + std::to_string(n) + "자를 넣었어. 붙여 넣으면 돼."};
        }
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
