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

// mode: "live"(Ollama Cloud) | "mock" | "mock-fail". persona 는 live 에서만 의미가 있다.
inline std::string statusJson(const std::string& mode, const PersonaState& persona, const AvatarInfo& avatar = AvatarInfo(), bool avatarOn = true) {
    const bool live = mode == "live";
    std::string s = "{\"ok\":true,\"mode\":\"" + jsonEscape(mode) + "\",\"model\":\"" + (live ? kOllamaModel : "mock") + "\"";
    s += ",\"maxInputBytes\":" + std::to_string(kMaxInputBytes);
    s += ",\"persona\":\"" + jsonEscape(live && persona.ok() ? persona.name : std::string()) + "\"";
    s += ",\"personaError\":\"" + jsonEscape(live && !persona.ok() ? personaErrorText(persona.err) : std::string()) + "\"";
    s += std::string(",\"avatarOn\":") + (avatarOn ? "true" : "false");
    s += std::string(",\"avatar\":{\"state\":\"") + avatarStateKey(avatar.state) + "\",\"servable\":" + (avatar.servable() ? "true" : "false") +
         ",\"path\":\"" + jsonEscape(avatar.relPath) + "\",\"message\":\"" + jsonEscape(avatarMessage(avatar)) + "\",\"label\":\"" + jsonEscape(avatar.label) +
         "\",\"credit\":\"" + jsonEscape(avatar.credit) + "\",\"bottom\":" + std::to_string(avatar.bottom) + "}";
    s += ",\"commands\":" + commandsJson() + "}";
    return s;
}
