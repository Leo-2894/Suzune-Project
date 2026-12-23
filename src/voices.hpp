#pragma once
// VOICEVOX 목소리 목록과 고르는 규칙(Issue #113). 약관 원문을 읽고 이 용도가 허용되는 목소리만 넣는다(근거: docs/operations/voicevox.md).
// 캐릭터 이름을 보지 않는다: 웹 조사에서 나온 성별·높낮이·태도로만 고른다. 같은 입력이면 같은 결과다.
#include <cstdio>
#include <cstring>
#include <string>

namespace voices {

// name 은 VOICEVOX 의 목소리 이름, id 는 엔진의 스타일 번호. pitch 는 같은 문장을 합성해 잰 중심 음높이로 나눈 값이고, attitudes 는 이 스타일이 맞는 태도다.
struct Voice { const char* key; const char* name; const char* style; int id; const char* gender; const char* pitch; const char* attitudes; };
// 점수가 같으면 앞의 것을 고른다. 성별마다 첫 줄이 기본 목소리다.
inline constexpr Voice kVoices[] = {
    {"metan", "四国めたん", "ノーマル", 2, "female", "mid", "calm"},
    {"metan-sweet", "四国めたん", "あまあま", 0, "female", "mid", "gentle"},
    {"metan-tsun", "四国めたん", "ツンツン", 6, "female", "mid", "rough"},
    {"hau", "雨晴はう", "ノーマル", 10, "female", "high", "lively gentle"},
    {"zunda", "ずんだもん", "ノーマル", 3, "female", "high", "childish lively"},
    {"zunda-tsun", "ずんだもん", "ツンツン", 7, "female", "high", "rough"},
    {"sora", "九州そら", "ノーマル", 16, "female", "low", "calm"},
    {"sora-tsun", "九州そら", "ツンツン", 18, "female", "mid", "rough cold"},
    {"himari", "冥鳴ひまり", "ノーマル", 14, "female", "low", "cold calm"},
    {"kenzaki", "剣崎雌雄", "ノーマル", 21, "male", "high", "calm gentle"},
    {"rito", "離途", "ノーマル", 99, "male", "mid", "calm gentle"},
    {"rito-serious", "離途", "シリアス", 101, "male", "low", "cold rough"},
    {"chibi", "ちび式じい", "ノーマル", 42, "male", "mid", ""},
};
// 화면에 보이는 크레딧(약관이 정한 표기)과 약관 주소
struct Speaker { const char* name; const char* credit; const char* terms; };
inline constexpr Speaker kSpeakers[] = {
    {"四国めたん", "VOICEVOX:四国めたん", "https://zunko.jp/con_ongen_kiyaku.html"},
    {"ずんだもん", "VOICEVOX:ずんだもん", "https://zunko.jp/con_ongen_kiyaku.html"},
    {"九州そら", "VOICEVOX:九州そら", "https://zunko.jp/con_ongen_kiyaku.html"},
    {"雨晴はう", "VOICEVOX:雨晴はう", "https://amehau.com/?page_id=225"},
    {"冥鳴ひまり", "VOICEVOX:冥鳴ひまり", "https://www.meimeihimari.com/terms-of-use"},
    {"剣崎雌雄", "VOICEVOX:剣崎雌雄", "https://frontier.creatia.cc/fanclubs/413/posts/4507"},
    {"離途", "VOICEVOX 離途", "https://litmus9.com/voicebank"},
    {"ちび式じい", "VOICEVOX:ちび式じい", "https://docs.google.com/presentation/d/1AcD8zXkfzKFf2ertHwWRwJuQXjNnijMxhz7AJzEkaI4"},
};

inline const Voice* find(const std::string& key) {
    for (const Voice& v : kVoices) if (key == v.key) return &v;
    return nullptr;
}
inline const Speaker* speakerOf(const Voice& v) {
    for (const Speaker& s : kSpeakers) if (std::strcmp(s.name, v.name) == 0) return &s;
    return nullptr;
}

inline int level(const std::string& pitch) { return pitch == "high" ? 2 : pitch == "low" ? 0 : 1; }
// 성별(female·male)이 같은 것 가운데 태도가 맞는 것을 먼저, 그다음 높낮이가 가까운 것. 성별을 모르면 빈 값(기본 목소리). 높낮이를 모르면 중간.
inline std::string pick(const std::string& gender, const std::string& pitch, const std::string& attitude) {
    const Voice* best = nullptr; int top = -1;
    for (const Voice& v : kVoices) {
        if (gender != v.gender) continue;
        const bool fits = !attitude.empty() && (" " + std::string(v.attitudes) + " ").find(" " + attitude + " ") != std::string::npos;
        const int gap = level(pitch) - level(v.pitch);
        const int score = (fits ? 10 : 0) + 2 - (gap < 0 ? -gap : gap);
        if (score > top) { top = score; best = &v; }
    }
    return best ? best->key : std::string();
}

struct Params { int style = 2; double speed = 1.0, intonation = 1.0, pitch = 0.0; };  // pitch 는 VOICEVOX 의 pitchScale(0 이 원래 높이)
constexpr double kBaseSpeed = 1.3, kMaxSpeed = 1.6;  // 모든 캐릭터의 기본 빠르기와 다 곱한 뒤의 상한(Issue #162, 사용자가 정함)
inline double speedOf(const std::string& tempo) { return tempo == "fast" ? 1.15 : tempo == "slow" ? 0.9 : 1.0; }  // 기본에 곱하는 비율
inline double intonationOf(const std::string& accent) { return accent == "big" ? 1.35 : accent == "small" ? 0.7 : 1.0; }
inline bool validAccent(const std::string& a) { return a == "big" || a == "normal" || a == "small"; }

// 캐릭터 설정에서 합성 값을 만든다. voice 가 없으면(전에 만든 캐릭터) Kokoro 설정 preset("female-high" 꼴)에 가장 가까운 목소리, 그것도 없으면 기본 목소리다.
inline const Voice& resolve(const std::string& voice, const std::string& preset) {
    if (const Voice* v = find(voice)) return *v;
    const size_t dash = preset.find('-');
    if (dash != std::string::npos) if (const Voice* v = find(pick(preset.substr(0, dash), preset.substr(dash + 1), ""))) return *v;
    return kVoices[0];
}
// 문장의 감정(Issue #117). 캐릭터의 빠르기·억양에 곱하고 높낮이를 더한다. 스타일은 같은 목소리 인물 안에서만 바꾼다(-1 은 그대로).
struct Mood { const char* key; double speed, intonation, pitch; };
inline constexpr Mood kMoods[] = {
    {"normal", 1.0, 1.0, 0.0},
    {"angry", 1.12, 1.4, -0.02},
    {"happy", 1.07, 1.3, 0.05},
    {"sad", 0.87, 0.7, -0.05},
    {"shy", 0.93, 0.85, 0.04},
    {"soft", 0.91, 0.9, -0.01},
};
inline const Mood& moodOf(const std::string& emotion) {
    for (const Mood& m : kMoods) if (emotion == m.key) return m;
    return kMoods[0];
}
// 그 인물에게 감정에 맞는 스타일이 있으면 그 번호. 번호는 VOICEVOX 0.26.2 의 /speakers 값이다.
struct MoodStyle { const char* name; int normal, angry, sad, tender; };  // tender: 부끄러움·부드러움
inline constexpr MoodStyle kMoodStyles[] = {
    {"四国めたん", 2, 6, -1, 0},
    {"ずんだもん", 3, 7, 76, 1},
    {"九州そら", 16, 18, -1, 15},
    {"離途", 99, 101, -1, 99},
};
inline int styleFor(const Voice& v, const std::string& emotion) {
    if (std::strcmp(moodOf(emotion).key, "normal") == 0) return v.id;
    for (const MoodStyle& s : kMoodStyles) {
        if (std::strcmp(s.name, v.name) != 0) continue;
        const int id = emotion == "angry" ? s.angry : emotion == "sad" ? s.sad : emotion == "happy" ? s.normal : s.tender;
        return id < 0 ? v.id : id;
    }
    return v.id;
}
inline double speedFor(const std::string& tempo, const std::string& emotion) {
    const double s = kBaseSpeed * speedOf(tempo) * moodOf(emotion).speed;
    return s > kMaxSpeed ? kMaxSpeed : s;
}
inline Params params(const std::string& voice, const std::string& preset, const std::string& tempo, const std::string& accent, const std::string& emotion = {}) {
    const Voice& v = resolve(voice, preset);
    const Mood& m = moodOf(emotion);
    const double intonation = intonationOf(accent) * m.intonation;
    return {styleFor(v, emotion), speedFor(tempo, emotion), intonation > 2.0 ? 2.0 : intonation, m.pitch};
}
// Kokoro 는 빠르기만 바꾼다. 같은 값을 보내고, 작업자가 목소리마다 VOICEVOX 와 문장 길이가 비슷해지는 값으로 바꾼다(voice.json 의 pace)
inline std::string kokoroTempo(const std::string& tempo, const std::string& emotion) {
    char b[16]; std::snprintf(b, sizeof b, "%.3f", speedFor(tempo, emotion)); return b;
}

}  // namespace voices
