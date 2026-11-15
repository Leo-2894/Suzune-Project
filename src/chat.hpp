#pragma once
// 대화 처리 경계: 입력 텍스트 -> 성공 응답 또는 실패. 공급자는 주입한다(이후 Ollama 공급자가 같은 자리에 붙는다).
#include <exception>
#include <memory>
#include <string>

struct ChatResult { bool ok; std::string text; };  // ok=false 이면 text 는 사용자에게 보일 실패 사유

struct ChatProvider {
    virtual ~ChatProvider() = default;
    virtual ChatResult reply(const std::string& input) = 0;
};

// 모의 공급자. fail=true 이면 항상 실패한다(--mock-fail).
struct MockProvider : ChatProvider {
    explicit MockProvider(bool fail) : fail_(fail) {}
    ChatResult reply(const std::string& input) override {
        if (fail_) return {false, "모의 실패: 응답을 만들지 못했어."};
        return {true, "(모의 응답) \"" + input + "\"을 받았어."};
    }
private:
    bool fail_;
};

constexpr size_t kMaxInputBytes = 4000;

inline ChatResult handleChat(ChatProvider& provider, const std::string& input) {
    if (input.empty()) return {false, "빈 메시지는 보낼 수 없어."};
    if (input.size() > kMaxInputBytes) return {false, "메시지가 너무 길어."};
    try { return provider.reply(input); }
    catch (const std::exception&) { return {false, "응답 처리 중 오류가 났어."}; }
}
