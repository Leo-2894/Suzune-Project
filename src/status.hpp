#pragma once
// 화면 상태줄이 쓰는 상태 응답(POST /api/status). 실제 실행 모드·모델·인격 상태를 그대로 알려 준다. 키 값은 다루지 않는다.
#include <string>
#include "chat.hpp"

// mode: "live"(Ollama Cloud) | "mock" | "mock-fail". persona 는 live 에서만 의미가 있다.
inline std::string statusJson(const std::string& mode, const PersonaState& persona) {
    const bool live = mode == "live";
    std::string s = "{\"ok\":true,\"mode\":\"" + jsonEscape(mode) + "\",\"model\":\"" + (live ? kOllamaModel : "mock") + "\"";
    s += ",\"maxInputBytes\":" + std::to_string(kMaxInputBytes);
    s += ",\"persona\":\"" + jsonEscape(live && persona.ok() ? persona.name : std::string()) + "\"";
    s += ",\"personaError\":\"" + jsonEscape(live && !persona.ok() ? personaErrorText(persona.err) : std::string()) + "\"}";
    return s;
}
