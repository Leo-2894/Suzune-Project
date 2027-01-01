#pragma once
// 화면 상태줄·아바타 패널·빠른 명령 단추가 쓰는 상태 응답(POST /api/status). 실제 실행 모드·모델·인격·아바타·명령 목록을 그대로 알려 준다. 키 값은 다루지 않는다.
#include <string>
#include "avatar.hpp"
#include "chat.hpp"
#include "commands.hpp"

// 명령 단추의 출처는 명령 등록표 하나다: 정식 이름과 사용 가능 여부만 내보내고 화면이 그대로 단추로 만든다.
inline std::string commandsJson() {
    std::string s = "[";
    for (const auto& c : commandTable()) { if (s.size() > 1) s += ","; s += std::string("{\"name\":\"") + jsonEscape(c.name) + "\",\"ready\":" + (c.ready ? "true" : "false") + "}"; }
    return s + "]";
}

// mode: "live"(실제 호출) | "mock" | "mock-fail". persona 는 live 에서만 의미가 있다. provider·model 은 live 에서 고른 공급자("ollama"|"chatgpt"|"")와 상태줄의 모델 이름이다.
// overlayNote: 상태 오버레이의 단축키를 등록하지 못했을 때의 안내(정상이면 빈 문자열). 화면이 오류 줄에 보인다.
// memory: 화면의 저장 설명이 실제 동작을 따르도록 "file" | "volatile" | "broken" | "unavailable" 과, 기억을 못 쓰는 이유를 알려 준다.
// who: 화면이 보일 캐릭터(Issue #64). choose 이면 아직 고르지 않았고, note 는 저장한 선택을 쓰지 못한 이유다. blocked 이면 기억은 "off" 다.
struct CharacterStatus { std::string id, name, note; bool choose = false, blocked = false; };

inline std::string statusJson(const std::string& mode, const PersonaState& persona, const AvatarInfo& avatar = AvatarInfo(), bool avatarOn = true, const std::string& overlayNote = std::string(), MemoryStore::State memory = MemoryStore::State::Volatile,
                              const CharacterStatus& who = CharacterStatus(), const std::string& provider = "ollama", const std::string& model = kOllamaModel, bool ready = true, long requests = -1) {
    const bool live = mode == "live";
    std::string s = "{\"ok\":true,\"mode\":\"" + jsonEscape(mode) + "\",\"model\":\"" + (live ? jsonEscape(model) : std::string("mock")) + "\"";
    s += ",\"maxInputBytes\":" + std::to_string(kMaxInputBytes);
    s += ",\"persona\":\"" + jsonEscape(live && persona.ok() ? persona.name : std::string()) + "\"";
    s += ",\"personaError\":\"" + jsonEscape(live && !persona.ok() ? personaErrorText(persona.err) : std::string()) + "\"";
    s += std::string(",\"avatarOn\":") + (avatarOn ? "true" : "false");
    s += std::string(",\"avatar\":{\"state\":\"") + avatarStateKey(avatar.state) + "\",\"servable\":" + (avatar.servable() ? "true" : "false") +
         ",\"path\":\"" + jsonEscape(avatar.relPath) + "\",\"message\":\"" + jsonEscape(avatarMessage(avatar)) + "\",\"label\":\"" + jsonEscape(avatar.label) +
         "\",\"credit\":\"" + jsonEscape(avatar.credit) + "\",\"head\":{\"x\":" + std::to_string(avatar.head.x) + ",\"y\":" + std::to_string(avatar.head.y) +
         ",\"rx\":" + std::to_string(avatar.head.rx) + ",\"ry\":" + std::to_string(avatar.head.ry) + ",\"cheek\":" + std::to_string(avatar.head.cheek) +
         "},\"bottom\":" + std::to_string(avatar.bottom);
    for (size_t i = 0; i < avatar.parts.size(); ++i) {  // 더 넣은 그림이 없으면 이 항목도 없다(Issue #161)
        const auto& p = avatar.parts[i];
        s += std::string(i ? "," : ",\"parts\":{") + "\"" + p.key + "\":{\"x\":" + std::to_string(p.box.x) + ",\"y\":" + std::to_string(p.box.y) + ",\"rx\":" + std::to_string(p.box.rx) + ",\"ry\":" + std::to_string(p.box.ry) + "}";
    }
    if (!avatar.parts.empty()) s += "}";
    if (!avatar.partsNote.empty()) s += ",\"partsNote\":\"" + jsonEscape(avatar.partsNote) + "\"";
    s += "}";
    s += ",\"overlayNote\":\"" + jsonEscape(overlayNote) + "\"";
    using M = MemoryStore::State;
    const bool unusable = !who.blocked && (memory == M::Broken || memory == M::Unavailable);
    s += std::string(",\"memory\":\"") + (who.blocked ? "off" : memory == M::Broken ? "broken" : memory == M::Unavailable ? "unavailable" : memory == M::Volatile ? "volatile" : "file") + "\"";
    s += ",\"memoryNote\":\"" + jsonEscape(unusable ? MemoryStore::problem(memory) : std::string()) + "\"";
    s += ",\"character\":{\"id\":\"" + jsonEscape(who.id) + "\",\"name\":\"" + jsonEscape(who.name) + "\",\"choose\":" + (who.choose ? "true" : "false") + ",\"note\":\"" + jsonEscape(who.note) + "\"}";
    s += ",\"provider\":\"" + jsonEscape(live ? provider : std::string()) + "\"";  // live 에서 "" 이면 공급자를 아직 고르지 않았다(Issue #77)
    s += std::string(",\"ready\":") + (!live || ready ? "true" : "false");  // live 에서 false 면 고른 공급자로 보낼 수 없다(ChatGPT 연결 없음·Ollama 키 없음, Issue #79)
    if (live && provider == "chatgpt" && requests >= 0) s += ",\"requests\":" + std::to_string(requests);  // 앱이 켜진 뒤 ChatGPT 요청 누적 수(Issue #87). 없으면 화면이 줄을 숨긴다
    s += ",\"commands\":" + commandsJson() + "}";
    return s;
}
