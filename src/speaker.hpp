#pragma once
// 앱의 목소리(Issue #113): VOICEVOX 가 설치돼 있으면 VOICEVOX, 없으면 전처럼 Kokoro. 설치가 끝나면 다시 켜지 않아도 다음 합성부터 바뀐다.
#include <memory>
#include <mutex>
#include <string>
#include "nameread.hpp"
#include "voicevox.hpp"

class Speaker : public Synth {
public:
    // preset·tempo 는 Kokoro 의 설정, voice·accent 는 VOICEVOX 의 설정이다(캐릭터의 settings.txt). VOICEVOX 도 tempo 를 쓴다.
    // name 은 캐릭터 자기 이름의 읽는 법이다(Issue #162). 한자로 온 이름을 합성 직전에 가나로 바꾼다. 두 엔진, 들어 보기, 알림이 모두 speak 를 지난다.
    struct Setting { std::string preset, tempo, voice, accent; nameread::Name name; };
    Speaker(std::shared_ptr<kokoro::Kokoro> light, std::shared_ptr<voicevox::Engine> engine) : light_(std::move(light)), engine_(std::move(engine)) {}

    bool usesEngine() const { return engine_->installed(); }
    void set(const Setting& s) { std::lock_guard<std::mutex> lk(m_); setting_ = s; }
    void setName(const nameread::Name& n) { std::lock_guard<std::mutex> lk(m_); setting_.name = n; }
    Setting setting() const { std::lock_guard<std::mutex> lk(m_); return setting_; }

    SynthResult speak(const std::string& japanese, const Setting& s, const std::function<bool()>& stale, const std::string& emotion = {}) {
        const std::string text = nameread::replace(dubtext::withoutAddresses(japanese), s.name);  // 알림의 일본어에 든 주소도 여기서 정한 말이 된다
        return usesEngine() ? engine_->speak(text, voices::params(s.voice, s.preset, s.tempo, s.accent, emotion), stale) : light_->speak(text, s.preset, voices::kokoroTempo(s.tempo, emotion), stale);
    }
    std::string unavailable() override { return usesEngine() ? engine_->unavailable() : light_->unavailable(); }
    SynthResult synthesize(const std::string& japanese, const std::function<bool()>& stale) override { return speak(japanese, setting(), stale); }
    SynthResult speakAs(const std::string& japanese, const std::string& emotion, const std::function<bool()>& stale) override { return speak(japanese, setting(), stale, emotion); }
    void retry() override { light_->retry(); engine_->retry(); }
    // 켜는 것만으로는 첫 합성이 늦다(모델과 목소리를 그때 읽는다). 짧은 글을 한 번 만들어 버린다. 소리는 내지 않는다(Issue #158 DB-02). 켜지 못했으면 만들지 않고, 첫 합성이 그 실패를 알린다
    void warm() override { if (usesEngine() ? engine_->warm() : light_->warmed()) speak("はい。", setting(), [] { return false; }, "normal"); }
    void shutdown() { engine_->shutdown(); light_->shutdown(); }

private:
    const std::shared_ptr<kokoro::Kokoro> light_;
    const std::shared_ptr<voicevox::Engine> engine_;
    mutable std::mutex m_;
    Setting setting_;
};
