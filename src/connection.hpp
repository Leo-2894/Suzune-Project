#pragma once
// 공급자 연결(Issue #77): 공급자 선택(Ollama Cloud / ChatGPT), ChatGPT 로그인·해제, 모델 선택, 상태. 화면의 /api/connection* 과 대화·번역 경로가 쓴다.
// 선택은 settings.txt 의 provider=, model= 줄에 남는다(캐릭터 선택과 독립). 앱은 권장만 표시하고 고르지 않는다.
// 실패하면 그 공급자의 실패를 그대로 보인다. 다른 공급자·모델로 자동 전환하지 않는다. 설명: docs/operations/chatgpt-connect.md
#include <algorithm>
#include <filesystem>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>
#include "chatgpt.hpp"  // winsock2.h 를 windows.h 보다 먼저 넣는다
#include "characters.hpp"

namespace connection {

namespace fs = std::filesystem;
constexpr const char* kRecommended = "chatgpt";  // 권장(공통 규칙 8, 2026-12-04 사용자 결정 · Issue #79): ChatGPT(사용자 구독 연결). Ollama Cloud 는 고를 수 있다
constexpr const char* kTestedModel = "gpt-6-luna";  // 이 앱의 부탁으로 실제로 시험한 ChatGPT 모델(#155 §6). 목록에 있을 때만 권장으로 보인다. 앱이 고르거나 바꾸지 않는다
constexpr const char* kChooseProvider = "공급자 미선택: 연결 화면(⚙)에서 Ollama Cloud 또는 ChatGPT 를 골라.";
constexpr const char* kDisconnected = "연결 안 됨: 앱에 저장한 ChatGPT 토큰과 등록 정보를 지웠어. ChatGPT 설정의 연결된 앱(Connected apps)에서 Suzune 연결도 해제해. 다시 쓰려면 ChatGPT 로그인을 눌러.";

// 보정 반영·되돌리기 뒤: 지금 대화 중인 캐릭터의 파일이면 두 공급자의 인격을 다시 읽어, 앱을 다시 시작하지 않아도 다음 답부터 새 인격을 쓴다(Issue #91).
// 돌려주는 값이 false 면 지금 캐릭터인데 읽지 못해 옛 인격을 계속 쓰는 것이다(앱을 다시 시작해야 반영). 다른 캐릭터면 할 일이 없으니 true 다.
inline std::function<bool(const std::string&)> reloadPersona(characters::Pick current, fs::path userDir, std::shared_ptr<OllamaProvider> cloud, std::shared_ptr<chatgpt::Provider> gpt) {
    return [current = std::move(current), userDir = std::move(userDir), cloud = std::move(cloud), gpt = std::move(gpt)](const std::string& id) {
        PersonaState next;
        if (!characters::isCurrent(current, id)) return true;
        if (!characters::reloadCurrent(current, userDir, id, next)) return false;
        if (cloud) cloud->setPersona(next);
        if (gpt) gpt->setPersona(next);
        return true;
    };
}

// 대화·번역은 고른 공급자로만 간다. 고르지 않았으면 보내지 않는다.
class Connection : public ChatProvider {
public:
    Connection(fs::path settings, ChatProvider* ollama, chatgpt::Auth* auth, std::function<std::string()> ollamaKey)
        : settings_(std::move(settings)), ollama_(ollama), auth_(auth), ollamaKey_(std::move(ollamaKey)) {
        provider_ = characters::readSetting(settings_, "provider");
        if (provider_ != "ollama" && provider_ != "chatgpt") provider_.clear();
        model_ = characters::readSetting(settings_, "model");
        if (!chatgpt::safeCode(model_)) model_.clear();
    }
    chatgpt::Provider* gpt = nullptr;  // main 이 만든 뒤 넣는다

    std::string provider() const { std::lock_guard<std::mutex> lk(mu_); return provider_; }
    std::string model() const { std::lock_guard<std::mutex> lk(mu_); return model_; }
    // 상태줄에 보일 모델 이름
    std::string modelLabel() const {
        std::lock_guard<std::mutex> lk(mu_);
        return provider_ == "chatgpt" ? (model_.empty() ? std::string("모델 미선택") : model_) : provider_ == "ollama" ? std::string(kOllamaModel) : std::string("공급자 미선택");
    }

    // 고른 공급자로 보낼 수 있는 상태인가(상단 상태줄·시작 때 연결 화면). ChatGPT 는 저장한 연결이 있어야, Ollama 는 키가 있어야 한다.
    bool ready() const {
        const std::string p = provider();
        if (p == "ollama") { const std::string key = ollamaKey_ ? ollamaKey_() : std::string(); return validApiKey(key); }
        if (p != "chatgpt" || !auth_ || !gpt) return false;
        const chatgpt::Auth::State st = auth_->state();
        return st == chatgpt::Auth::State::Connected || st == chatgpt::Auth::State::Stored;
    }

    ChatResult reply(const std::string& input) override {
        ChatProvider* p = current();
        if (!p) return {false, failure()};
        return p->reply(input);
    }
    ChatResult replyLive(const std::string& input, const LiveSink& sink) override {
        ChatProvider* p = current();
        if (!p) return {false, failure()};
        return p->replyLive(input, sink);
    }
    ChatResult replyScreen(const std::string& input, const std::string& screen) override {
        ChatProvider* p = current();
        if (!p) return {false, failure()};
        return p->replyScreen(input, screen);
    }
    // 웹 검색은 고른 공급자에게만 맡긴다. Ollama 는 지원하지 않는다고 답하고 다른 공급자로 바꾸지 않는다(규칙 8).
    ChatResult search(const std::string& request) override {
        ChatProvider* p = current();
        if (!p) return {false, failure()};
        return p->search(request);
    }
    ChatResult find(const std::string& note, const std::string& input) override {
        ChatProvider* p = current();
        if (!p) return {false, failure()};
        return p->find(note, input);
    }
    ChatResult deep(DeepStep step, const std::string& note, const std::string& input) override {  // 다른 공급자로 넘기지 않는다
        ChatProvider* p = current();
        return p ? p->deep(step, note, input) : ChatResult{false, failure()};
    }
    ChatResult shop(const std::string& note, const std::string& input, const std::vector<std::string>& sites) override {
        ChatProvider* p = current();
        return p ? p->shop(note, input, sites) : ChatResult{false, failure()};
    }
    std::string noDeep() override { ChatProvider* p = current(); return !p ? failure() : !p->noDeep().empty() ? p->noDeep() : ready() ? std::string() : std::string("ChatGPT가 아직 연결되지 않아서 딥 서치를 켤 수 없어."); }
    ChatResult replyWeb(const std::string& input, const std::string& web) override {
        ChatProvider* p = current();
        if (!p) return {false, failure()};
        return p->replyWeb(input, web);
    }
    ChatResult talk(const std::string& note) override {
        ChatProvider* p = current();
        if (!p) return {false, failure()};
        return p->talk(note);
    }
    ChatResult translate(const std::string& korean) override {
        ChatProvider* p = current();
        if (!p) return {false, failure()};
        return p->translate(korean);
    }
    ChatResult decide(const std::string& note, const std::string& input) override {
        ChatProvider* p = current();
        if (!p) return {false, failure()};
        return p->decide(note, input);
    }
    void addContext(const std::string& user, const std::string& reply) override { if (ChatProvider* p = current()) p->addContext(user, reply); }
    void noteContext(const std::string& note) override { if (ChatProvider* p = current()) p->noteContext(note); }
    void dropContext(const std::string& user) override { if (ChatProvider* p = current()) p->dropContext(user); }
    void clearContext() override { if (ollama_) ollama_->clearContext(); if (gpt) gpt->clearContext(); }

    // 화면 요청 하나를 처리한다. 응답은 JSON 이다.
    std::string handle(const std::string& path, const std::string& body, int& status) {
        status = 200;
        if (path == "/api/connection") return json();
        if (path == "/api/connection/provider") {
            if (body != "ollama" && body != "chatgpt") { status = 400; return error("ollama 또는 chatgpt 만 받아."); }
            if (!characters::writeSetting(settings_, "provider", body)) { status = 500; return error("선택을 저장하지 못했어."); }
            { std::lock_guard<std::mutex> lk(mu_); provider_ = body; note_.clear(); }
            clearContext();  // 공급자를 바꾸면 이전 대화 흐름을 넘기지 않는다
            return json();
        }
        if (path == "/api/connection/model") {
            std::lock_guard<std::mutex> lk(mu_);
            if (std::find(models_.begin(), models_.end(), body) == models_.end()) { status = 400; return errorLocked("목록에 있는 모델만 고를 수 있어."); }
            if (!characters::writeSetting(settings_, "model", body)) { status = 500; return errorLocked("선택을 저장하지 못했어."); }
            model_ = body; note_.clear();
            return jsonLocked();
        }
        if (path == "/api/connection/models") {
            if (!auth_ || !gpt) { status = 400; return error("ChatGPT 연결을 쓸 수 없는 실행이야."); }
            loadModels();
            return json();
        }
        if (path == "/api/connection/login") {
            if (!auth_ || !gpt) { status = 400; return error("ChatGPT 연결을 쓸 수 없는 실행이야."); }
            if (auth_->busy()) { status = 409; return error(chatgpt::reasonText("login_busy")); }
            { std::lock_guard<std::mutex> lk(mu_); note_ = "브라우저에서 로그인하고 권한 화면을 읽은 뒤 허용하거나 취소해."; }
            std::thread([this] {
                chatgpt::Fail f;
                if (auth_->login(f)) { { std::lock_guard<std::mutex> lk(mu_); note_ = "ChatGPT 에 연결했어."; } loadModels(); }
                else { std::lock_guard<std::mutex> lk(mu_); note_ = chatgpt::failText(f); }
            }).detach();
            Sleep(50);  // 로그인 상태가 바로 보이게 한다
            return json();
        }
        if (path == "/api/connection/disconnect") {
            if (!auth_) { status = 400; return error("ChatGPT 연결을 쓸 수 없는 실행이야."); }
            const bool removed = auth_->disconnect();
            if (gpt) gpt->clearContext();
            std::lock_guard<std::mutex> lk(mu_);
            models_.clear();
            note_ = removed ? kDisconnected : "저장 파일을 지우지 못했어: " + auth_->file().filename().u8string() + " 를 직접 지워.";
            return jsonLocked();
        }
        status = 404; return error("없는 경로야.");
    }

    std::string json() const { std::lock_guard<std::mutex> lk(mu_); return jsonLocked(); }

private:
    ChatProvider* current() const {
        std::lock_guard<std::mutex> lk(mu_);
        if (provider_ == "ollama") return ollama_;
        if (provider_ == "chatgpt") return gpt;
        return nullptr;
    }
    std::string failure() const {
        std::lock_guard<std::mutex> lk(mu_);
        return provider_ == "chatgpt" ? "ChatGPT 연결을 쓸 수 없는 실행이야." : kChooseProvider;
    }
    void loadModels() {
        std::vector<std::string> list; chatgpt::Fail f;
        const bool ok = gpt->listModels(list, f);
        std::lock_guard<std::mutex> lk(mu_);
        if (ok) { models_ = list; note_ = model_.empty() ? "모델을 골라." + (tested().empty() ? std::string() : " 시험해 본 " + tested() + " 모델이 권장이야.") : note_; }
        else note_ = chatgpt::failText(f);
    }
    std::string tested() const { return std::find(models_.begin(), models_.end(), kTestedModel) == models_.end() ? std::string() : kTestedModel; }  // 권장할 모델, 목록에 없으면 빈 글(mu_ 를 쥔 채 부른다)
    std::string error(const std::string& text) const { std::lock_guard<std::mutex> lk(mu_); return errorLocked(text); }
    static std::string errorLocked(const std::string& text) { return "{\"ok\":false,\"error\":\"" + jsonEscape(text) + "\"}"; }
    std::string jsonLocked() const {
        const std::string key = ollamaKey_ ? ollamaKey_() : std::string();
        const char* keyState = key.empty() ? "missing" : validApiKey(key) ? "ok" : "bad";
        const char* gptState = "unavailable";
        if (auth_) {
            if (auth_->busy()) gptState = "login";
            else switch (auth_->state()) {
                case chatgpt::Auth::State::Connected: gptState = "connected"; break;
                case chatgpt::Auth::State::Stored: gptState = "stored"; break;
                case chatgpt::Auth::State::Broken: gptState = "broken"; break;
                default: gptState = "none";
            }
        }
        std::string list = "[";
        for (const auto& m : models_) list += (list.size() > 1 ? ",\"" : "\"") + jsonEscape(m) + "\"";
        list += "]";
        return std::string("{\"ok\":true,\"provider\":\"") + provider_ + "\",\"recommended\":\"" + kRecommended + "\",\"ollama\":{\"key\":\"" + keyState + "\",\"model\":\"" + kOllamaModel +
               "\"},\"chatgpt\":{\"state\":\"" + gptState + "\",\"model\":\"" + jsonEscape(model_) + "\",\"models\":" + list +
               ",\"recommendedModel\":\"" + tested() + "\"},\"note\":\"" + jsonEscape(note_) + "\"}";
    }

    fs::path settings_;
    ChatProvider* ollama_;
    chatgpt::Auth* auth_;
    std::function<std::string()> ollamaKey_;
    mutable std::mutex mu_;
    std::string provider_, model_, note_;
    std::vector<std::string> models_;
};

}  // namespace connection
