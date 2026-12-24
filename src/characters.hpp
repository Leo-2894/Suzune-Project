#pragma once
// 캐릭터 목록·선택·전환(Issue #64). 캐릭터 하나는 내장 인격 파일(personas/<식별자>.txt) 또는 사용자 폴더(characters/<식별자>/persona.txt)다.
// 실행 하나는 캐릭터 하나만 쓴다. 바꾸면 앱이 다시 시작하므로 인격 글·그림·기억·대화 맥락이 섞이지 않는다. 설명: docs/operations/characters.md
// Issue #79: 내장 스즈네가 빠졌다(수작업 기준본은 docs/reference/). 기억은 모든 캐릭터가 characters/<식별자>/memory.dat 이고, 더빙은 캐릭터별 설정(characters/<식별자>/settings.txt 의 dub=on)이다.
#include <algorithm>
#include <filesystem>
#include <fstream>
#include <functional>
#include <memory>
#include <string>
#include <vector>
#include "commands.hpp"  // memory.hpp 가 windows.h 를 NOMINMAX 로 먼저 넣는다
#include "avatar.hpp"
#include "nameread.hpp"
#include "persona.hpp"
#include "voices.hpp"

namespace characters {

namespace fs = std::filesystem;

constexpr size_t kMaxNameChars = 40;       // 화면에 보이는 이름의 글자 수
constexpr size_t kMaxSettingsBytes = 1024;  // 설정 파일은 "키=값" 줄들이다(character, provider, model)
constexpr const char* kChooseFirst = "먼저 캐릭터를 골라 줘. 이름 옆의 '캐릭터' 단추에서 고를 수 있어.";
constexpr const char* kNoVoice = "이 캐릭터는 더빙이 꺼져 있어. 캐릭터 화면에서 '더빙 켜기'를 누르면 앱이 다시 시작하며 켜져.";

// 목소리 목록(Issue #101). 혼합 비율은 tools/kokoro/voice.json 의 presets 다. 설정이 없으면 같은 파일의 기본 목소리를 쓴다.
constexpr const char* kVoices[] = {"female-high", "female-mid", "female-low", "male-high", "male-mid", "male-low"};
constexpr const char* kTempos[] = {"fast", "normal", "slow"};
inline bool validVoice(const std::string& v) { for (const char* k : kVoices) if (v == k) return true; return false; }
inline bool validTempo(const std::string& v) { for (const char* k : kTempos) if (v == k) return true; return false; }

struct Character {
    std::string id, name;  // id 는 파일·폴더 이름(UTF-8), name 은 화면에 보이는 이름
    bool builtin = false, user = false;  // 둘 다 아니면 --persona 로 받은, 목록에 없는 이름이다
    bool voice = false;  // 캐릭터별 더빙 설정(dub=on). 꺼져 있으면 음성 작업자를 만들지 않고 dub 구역을 보내지 않는다
    std::string preset, tempo;  // 목소리(settings.txt 의 voice=, tempo=). 비어 있으면 지금까지의 기본 목소리
    std::string voicevox, intonation;  // VOICEVOX 의 목소리와 억양(settings.txt 의 voicevox=, intonation=, Issue #113). 비어 있으면 preset 에 가까운 목소리
    nameread::Name reading; std::string readingBy;  // 이름 읽는 법과 누가 정했는지(settings.txt 의 namereading=, Issue #162). app, user, failed. 비어 있으면 아직 묻지 않았다
    PersonaState persona;
    std::string problem;  // 비어 있으면 고를 수 있다
    bool usable() const { return problem.empty(); }
};

struct Catalog {
    std::vector<Character> items;
    std::vector<std::string> notes;  // 목록과 함께 보일 안내
    const Character* find(const std::string& id) const;  // Windows 파일 이름처럼 대소문자를 구분하지 않는다
};

inline bool sameId(const std::string& a, const std::string& b) {
    return validUtf8(a) && validUtf8(b) && CompareStringOrdinal(fs::u8path(a).c_str(), -1, fs::u8path(b).c_str(), -1, TRUE) == CSTR_EQUAL;
}
inline const Character* Catalog::find(const std::string& id) const {
    for (const auto& c : items) if (sameId(c.id, id)) return &c;
    return nullptr;
}

inline std::string displayName(const std::string& name) {  // 첫 줄만, 글자 경계에서 자른다
    const std::string line = name.substr(0, name.find('\n'));
    size_t n = 0;
    for (size_t i = 0; i < line.size(); ++i) if ((static_cast<unsigned char>(line[i]) & 0xC0) != 0x80 && n++ == kMaxNameChars) return line.substr(0, i);
    return line;
}

inline bool utf8Name(const fs::path& p, std::string& out) {  // 짝이 맞지 않는 대리 문자가 든 이름은 버린다
    try { out = p.u8string(); return true; } catch (const std::exception&) { return false; }
}

inline Character load(const std::string& id, const fs::path& file, bool builtin) {
    Character c; c.id = id; c.builtin = builtin; c.user = !builtin;
    c.persona = loadPersonaFile(file);
    c.name = c.persona.ok() ? displayName(c.persona.name) : id;
    if (c.persona.err == PersonaState::Err::NotFound && !builtin) c.problem = "persona.txt 파일이 없어.";
    else if (!c.persona.ok()) c.problem = personaErrorText(c.persona.err);
    return c;
}

inline std::string readSetting(const fs::path& file, const std::string& key);
// 캐릭터별 설정 파일. 내장 캐릭터도 기억 폴더와 같은 자리다. userDir 이 비어 있으면 없다.
inline fs::path characterSettings(const fs::path& userDir, const std::string& id) { return userDir.empty() ? fs::path() : userDir / fs::u8path(id) / L"settings.txt"; }
inline void readVoice(Character& c, const fs::path& userDir) {
    const fs::path file = characterSettings(userDir, c.id);
    c.voice = readSetting(file, "dub") == "on";
    const std::string preset = readSetting(file, "voice"), tempo = readSetting(file, "tempo");
    if (validVoice(preset)) c.preset = preset;
    if (validTempo(tempo)) c.tempo = tempo;
    const std::string engine = readSetting(file, "voicevox"), accent = readSetting(file, "intonation");
    if (voices::find(engine)) c.voicevox = engine;
    if (voices::validAccent(accent)) c.intonation = accent;
    c.reading = nameread::parseLine(readSetting(file, "namereading"), &c.readingBy);
}

// userDir 이 비어 있으면 내장 캐릭터만 읽는다.
inline Catalog scan(const fs::path& builtinDir, const fs::path& userDir) {
    Catalog out;
    std::error_code ec;
    for (fs::directory_iterator it(builtinDir, ec), end; !ec && it != end; it.increment(ec)) {
        std::string id, ext;
        if (!utf8Name(it->path().extension(), ext) || ext != ".txt" || !utf8Name(it->path().stem(), id) || !validPersonaName(id)) continue;
        out.items.push_back(load(id, it->path(), true));
    }
    std::sort(out.items.begin(), out.items.end(), [](const Character& a, const Character& b) { return a.id < b.id; });
    if (userDir.empty() || !fs::exists(userDir, ec)) return out;
    for (auto& c : out.items) readVoice(c, userDir);
    const size_t builtins = out.items.size();
    for (fs::directory_iterator it(userDir, ec), end; !ec && it != end; it.increment(ec)) {
        std::error_code entry;
        std::string id;
        if (!it->is_directory(entry) || !utf8Name(it->path().filename(), id)) continue;
        const fs::path file = it->path() / L"persona.txt";
        const Character* same = out.find(id);
        if (same && same->builtin) {  // 내장 캐릭터의 기억이 쌓이는 폴더는 목록에 따로 올리지 않는다
            if (fs::exists(file, entry)) out.notes.push_back("추가한 폴더 '" + id + "'은(는) 내장 캐릭터와 이름이 같아서 쓰지 않았어. 폴더 이름을 바꿔.");
            continue;
        }
        if (validPersonaName(id)) { out.items.push_back(load(id, file, false)); readVoice(out.items.back(), userDir); }
        else { Character c; c.id = c.name = id; c.user = true; c.problem = "폴더 이름은 64바이트(한글 약 21자) 이하여야 하고 점은 쓸 수 없어."; out.items.push_back(c); }
    }
    if (ec) out.notes.push_back("추가한 캐릭터 폴더를 끝까지 읽지 못했어. 폴더 권한을 확인해.");
    std::sort(out.items.begin() + static_cast<std::ptrdiff_t>(builtins), out.items.end(), [](const Character& a, const Character& b) { return a.id < b.id; });
    return out;
}

// ---- 선택 저장 ----
enum class Saved { None, Ok, Broken };

// 설정 파일을 "키=값" 줄들로 읽는다(Issue #77 에서 provider·model 줄이 늘었다). 크기를 넘거나 '=' 없는 줄이 있으면 Broken.
inline Saved readSettings(const fs::path& file, std::vector<std::pair<std::string, std::string>>& kv) {
    kv.clear();
    std::error_code ec;
    if (file.empty() || (!fs::exists(file, ec) && !ec)) return Saved::None;
    std::ifstream f(file, std::ios::binary);
    if (!f) return Saved::Broken;
    std::string data(kMaxSettingsBytes + 1, '\0');
    f.read(data.data(), static_cast<std::streamsize>(data.size()));
    data.resize(static_cast<size_t>(f.gcount()));
    if (data.size() > kMaxSettingsBytes) return Saved::Broken;
    for (size_t pos = 0; pos < data.size();) {
        size_t end = data.find('\n', pos); if (end == std::string::npos) end = data.size();
        std::string line = data.substr(pos, end - pos); pos = end + 1;
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.empty()) continue;
        const size_t eq = line.find('=');
        if (eq == std::string::npos || eq == 0) return Saved::Broken;
        kv.emplace_back(line.substr(0, eq), line.substr(eq + 1));
    }
    return Saved::Ok;
}

// 키의 값. 없거나 파일을 읽지 못하면 빈 문자열
inline std::string readSetting(const fs::path& file, const std::string& key) {
    std::vector<std::pair<std::string, std::string>> kv;
    if (readSettings(file, kv) != Saved::Ok) return {};
    for (const auto& p : kv) if (p.first == key) return p.second;
    return {};
}

inline Saved readSelection(const fs::path& file, std::string& id) {
    std::vector<std::pair<std::string, std::string>> kv;
    const Saved s = readSettings(file, kv);
    if (s != Saved::Ok) return s;
    const auto it = std::find_if(kv.begin(), kv.end(), [](const auto& p) { return p.first == "character"; });
    if (it == kv.end()) return Saved::None;
    if (!validUtf8(it->second) || !validPersonaName(it->second)) return Saved::Broken;
    id = it->second; return Saved::Ok;
}

// 한 키만 바꾸고 다른 줄은 둔다(읽지 못하는 파일이면 그 키 줄만 새로 쓴다). 임시 파일에 다 쓴 뒤 바꿔 끼운다. 실패하면 원래 파일은 그대로다.
inline bool writeSetting(const fs::path& file, const std::string& key, const std::string& value) {
    static std::mutex one;  // 서버 스레드와 창 스레드(투명 모드의 크기)가 함께 쓰면 한쪽 줄을 잃는다
    std::lock_guard<std::mutex> lk(one);
    std::vector<std::pair<std::string, std::string>> kv;
    readSettings(file, kv);
    bool found = false;
    for (auto& p : kv) if (p.first == key) { p.second = value; found = true; }
    if (!found) kv.emplace_back(key, value);
    size_t bytes = 0; for (const auto& p : kv) bytes += p.first.size() + p.second.size() + 2;
    if (bytes > kMaxSettingsBytes) return false;  // 넘게 쓰면 다음에 설정 전체를 읽지 못한다
    std::error_code ec;
    if (file.has_parent_path()) fs::create_directories(file.parent_path(), ec);
    fs::path temp = file; temp += L".tmp";
    {
        std::ofstream f(temp, std::ios::binary | std::ios::trunc);
        for (const auto& p : kv) f << p.first << "=" << p.second << "\n";
        f.close();
        if (!f) { DeleteFileW(temp.c_str()); return false; }
    }
    if (!MoveFileExW(temp.c_str(), file.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) { DeleteFileW(temp.c_str()); return false; }
    return true;
}

inline bool writeSelection(const fs::path& file, const std::string& id) { return writeSetting(file, "character", id); }

// ---- 이번 실행의 캐릭터 ----
struct Pick {
    bool choose = false;  // 아직 고르지 않았다: 목록을 보이고 대화를 보내지 않는다
    Character character;
    std::string note;     // 저장한 선택을 쓰지 못한 이유
};

// requested(--persona)가 있으면 목록 없이 그것, 없으면 저장한 선택. 저장한 것을 쓸 수 없으면 다른 캐릭터로 바꾸지 않고 고르게 한다.
inline Pick pick(const Catalog& catalog, const std::string& requested, const fs::path& settings) {
    Pick p;
    if (!requested.empty()) {
        if (const Character* c = catalog.find(requested)) p.character = *c;
        else { p.character.id = p.character.name = requested; p.character.persona.err = PersonaState::Err::NotFound; p.character.problem = personaErrorText(PersonaState::Err::NotFound); }
        return p;
    }
    std::string id;
    const Saved saved = readSelection(settings, id);
    const Character* c = saved == Saved::Ok ? catalog.find(id) : nullptr;
    if (c && c->usable()) { p.character = *c; return p; }
    p.choose = true;
    if (saved == Saved::Broken) p.note = "저장한 캐릭터 선택을 읽지 못했어. 다시 골라 줘.";
    else if (c) p.note = "저장한 캐릭터 '" + c->name + "'을(를) 읽지 못했어: " + c->problem;
    else if (saved == Saved::Ok) p.note = "저장한 캐릭터 '" + id + "'을(를) 찾을 수 없어. 다시 골라 줘.";
    return p;
}

// base 는 %APPDATA%\Suzune 자리다. 이전 내장 스즈네의 <base>\memory.dat 는 읽지도 지우지도 않는다(옮기는 방법은 docs/operations/characters.md).
inline fs::path memoryFile(const fs::path& base, const Character& c) { return base / L"characters" / fs::u8path(c.id) / L"memory.dat"; }

// 모델 공급자에 넣을 인격. 고르기 전에는 보낼 수 없는 상태이고, 음성이 없는 캐릭터의 dub 구역은 버린다.
inline PersonaState callPersona(const Pick& p) {
    PersonaState s = p.character.persona;
    if (p.choose) s.err = PersonaState::Err::NotFound;
    if (!p.character.voice) s.dub.clear();
    return s;
}

// 이 id 의 파일이 지금 대화 중인 추가 캐릭터의 것인가.
inline bool isCurrent(const Pick& current, const std::string& id) { return !current.choose && current.character.user && sameId(current.character.id, id); }

// 실행 중에 지금 캐릭터의 인격 파일이 바뀌었을 때(보정 반영·되돌리기, Issue #91) 다시 읽는다. 지금 캐릭터가 아니거나 읽지 못하면 false 이고 쓰던 인격을 그대로 둔다.
inline bool reloadCurrent(const Pick& current, const fs::path& userDir, const std::string& id, PersonaState& out) {
    if (!isCurrent(current, id) || userDir.empty()) return false;
    Pick p = current;
    p.character = load(current.character.id, userDir / fs::u8path(current.character.id) / L"persona.txt", false);
    p.character.voice = current.character.voice;
    if (!p.character.usable()) return false;
    out = callPersona(p);
    return true;
}

// 고른 캐릭터를 이 실행에 건다(서버 시작 전): 보낼 수 없는 이유, 기억 파일, 음성. base 가 비어 있으면 저장 위치가 없는 실행이다.
inline void apply(CommandContext& ctx, const Pick& p, const fs::path& base, bool mock) {
    if (p.choose) ctx.blocked = kChooseFirst;
    else if (!mock && !p.character.usable()) ctx.blocked = p.character.problem;
    if (ctx.blocked.empty() && p.character.usable()) {
        if (!base.empty()) ctx.memory.useFile(memoryFile(base, p.character));
        else if (!mock) ctx.memory.disable();
    }
    ctx.noVoice = p.choose ? kChooseFirst : p.character.voice ? "" : kNoVoice;
}

// 음성이 있는 캐릭터에서만 합성기를 만든다(작업자도 시작하지 않는다).
inline void attachVoice(CommandContext& ctx, const std::function<std::shared_ptr<Synth>()>& make) { if (ctx.noVoice.empty()) ctx.dub.synth = make(); }

// 그림: --avatar 가 있으면 그 이름을 avatars 폴더에서. 추가한 캐릭터는 자기 폴더를 먼저 보고, 그림이 없으면 avatars 폴더의 같은 이름(Issue #79). 그 밖에는 avatars 폴더의 같은 이름.
inline AvatarInfo avatarFor(const Pick& p, const std::string& avatarArg, const std::vector<fs::path>& avatarDirs, const fs::path& userDir) {
    if (p.choose) return AvatarInfo();
    if (!avatarArg.empty()) return loadAvatar(avatarDirs, avatarArg);
    if (p.character.user) {
        AvatarInfo own = loadAvatar({userDir}, p.character.id, "characters");
        if (own.state != AvatarInfo::State::None) return own;
        AvatarInfo shared = loadAvatar(avatarDirs, p.character.id);
        return shared.state == AvatarInfo::State::None ? own : shared;  // 둘 다 없으면 자기 폴더를 안내한다
    }
    return loadAvatar(avatarDirs, p.character.id);
}

// ---- 목록과 전환(화면의 요청) ----
inline std::string listJson(const Catalog& catalog, const Pick& current) {
    std::string s = "{\"ok\":true,\"current\":\"" + jsonEscape(current.choose ? std::string() : current.character.id) + "\",\"items\":[";
    for (size_t i = 0; i < catalog.items.size(); ++i) {
        const Character& c = catalog.items[i];
        s += std::string(i ? "," : "") + "{\"id\":\"" + jsonEscape(c.id) + "\",\"name\":\"" + jsonEscape(c.name) + "\",\"builtin\":" + (c.builtin ? "true" : "false") + ",\"voice\":" + (c.voice ? "true" : "false") + (c.preset.empty() ? std::string() : ",\"preset\":\"" + c.preset + "\"") + (c.voicevox.empty() && c.preset.empty() ? std::string() : std::string(",\"voicevox\":\"") + voices::resolve(c.voicevox, c.preset).key + "\"") +
             (c.readingBy.empty() ? std::string() : ",\"readingBy\":\"" + jsonEscape(c.readingBy) + "\",\"nameWrite\":\"" + jsonEscape(c.reading.joined(false, " ")) + "\",\"nameRead\":\"" + jsonEscape(c.reading.joined(true, " ")) + "\"") +
             ",\"usable\":" + (c.usable() ? "true" : "false") + ",\"reason\":\"" + jsonEscape(c.problem) + "\"}";
    }
    s += "],\"notes\":[";
    for (size_t i = 0; i < catalog.notes.size(); ++i) s += std::string(i ? "," : "") + "\"" + jsonEscape(catalog.notes[i]) + "\"";
    return s + "]}";
}

// restart(id, commit): 새 프로세스를 멈춘 채 만들고 commit 이 true 일 때만 이어 가게 한다. 이어 갔으면 true.
using Restart = std::function<bool(const std::string& id, const std::function<bool()>& commit)>;
struct Switch { int status = 200; bool restart = false; std::string error; };
inline Switch restartWith(CommandContext& ctx, const std::string& id, const std::function<bool()>& save, const Restart& restart);

// id 는 목록의 식별자와 정확히 같아야 한다(경로를 받지 않는다). 성공하면 이 실행은 더 입력을 받지 않는다.
inline Switch change(CommandContext& ctx, const Catalog& catalog, const Pick& current, const fs::path& settings, const std::string& id, const Restart& restart) {
    const auto target = std::find_if(catalog.items.begin(), catalog.items.end(), [&](const Character& c) { return c.id == id; });
    if (target == catalog.items.end()) return {400, false, "목록에 없는 캐릭터야."};
    if (!target->usable()) return {400, false, "그 캐릭터는 고를 수 없어: " + target->problem};
    {
        std::lock_guard<std::mutex> lk(ctx.mu);
        if (ctx.restarting) return {200, false, "이미 다시 시작하는 중이야."};
        if (ctx.waiting) return {200, false, "답을 기다리는 동안에는 캐릭터를 바꿀 수 없어."};
        if (!current.choose && current.character.usable() && current.character.id == id) return {};  // 지금 캐릭터
        ctx.restarting = true;
    }
    return restartWith(ctx, id, [&] { return settings.empty() || writeSelection(settings, id); }, restart);
}

// 지금 캐릭터의 더빙 설정을 바꾸고 다시 시작한다(음성 작업자는 시작할 때만 만든다). 저장은 새 실행이 이어 가기 직전에 한다.
inline Switch setVoice(CommandContext& ctx, const Pick& current, const fs::path& userDir, bool on, const Restart& restart) {
    if (current.choose || !current.character.usable() || (!current.character.builtin && !current.character.user)) return {400, false, "목록에서 고른 캐릭터로 실행 중일 때만 바꿀 수 있어."};
    if (userDir.empty()) return {400, false, "설정을 저장할 폴더가 없는 실행이야."};
    {
        std::lock_guard<std::mutex> lk(ctx.mu);
        if (ctx.restarting) return {200, false, "이미 다시 시작하는 중이야."};
        if (ctx.waiting) return {200, false, "답을 기다리는 동안에는 바꿀 수 없어."};
        if (current.character.voice == on) return {};
        ctx.restarting = true;
    }
    const fs::path file = characterSettings(userDir, current.character.id);
    return restartWith(ctx, current.character.id, [&] { return writeSetting(file, "dub", on ? "on" : "off"); }, restart);
}

// 지금 캐릭터의 목소리를 저장한다(다시 시작하지 않는다). 성공하면 빈 문자열, 아니면 이유.
inline std::string setPreset(const Pick& current, const fs::path& userDir, const std::string& preset) {
    if (current.choose || !current.character.usable() || (!current.character.builtin && !current.character.user)) return "목록에서 고른 캐릭터로 실행 중일 때만 바꿀 수 있어.";
    if (userDir.empty()) return "설정을 저장할 폴더가 없는 실행이야.";
    const bool engine = voices::find(preset) != nullptr;  // VOICEVOX 목소리 이름과 Kokoro 이름은 겹치지 않는다
    if (!engine && !validVoice(preset)) return "목록에 없는 목소리야.";
    if (!writeSetting(characterSettings(userDir, current.character.id), engine ? "voicevox" : "voice", preset)) return "목소리를 저장하지 못했어. 설정 폴더의 쓰기 권한과 디스크 공간을 확인해.";
    return {};
}

// ---- 이름 읽는 법(Issue #162 §2 가) ----
inline std::mutex& readingMutex() { static std::mutex m; return m; }  // 뒤에서 채우는 일과 사용자가 고치는 일이 겹치지 않게
// 사용자가 고친 값. body 는 "표기\n가나" 이고 둘 다 비면 읽는 법을 쓰지 않는다(앱이 다시 채우지도 않는다). 성공하면 빈 문자열
inline std::string setReading(const Pick& current, const fs::path& userDir, const std::string& body, nameread::Name& out) {
    if (current.choose || !current.character.usable() || (!current.character.builtin && !current.character.user)) return "목록에서 고른 캐릭터로 실행 중일 때만 바꿀 수 있어.";
    if (userDir.empty()) return "설정을 저장할 폴더가 없는 실행이야.";
    const size_t nl = body.find('\n');
    if (nl == std::string::npos || body.size() > 512 || !validUtf8(body)) return "읽는 법을 알아보지 못했어.";
    nameread::Name n;
    std::lock_guard<std::mutex> lk(readingMutex());
    const fs::path file = characterSettings(userDir, current.character.id);
    const nameread::Name before = nameread::parseLine(readSetting(file, "namereading"));
    std::string words; for (const auto& w : before.words) words += nameread::encode(w) + " ";  // 표기가 그대로면 보통 낱말 표시도 그대로
    if (body.find_first_not_of(" \t\r\n") != std::string::npos) if (const std::string why = nameread::make(body.substr(0, nl), body.substr(nl + 1), words, n); !why.empty()) return why;
    if (!writeSetting(file, "namereading", nameread::line(n, "user"))) return "읽는 법을 저장하지 못했어. 설정 폴더의 쓰기 권한과 디스크 공간을 확인해.";
    out = n; return {};
}
// 더빙을 켠 캐릭터에 읽는 법이 없으면 모델에 한 번 묻는다. 묻기 전에 표시를 적어 두어 실패하거나 앱이 꺼져도 다시 묻지 않는다. 채웠으면 true
inline bool needsReading(const Pick& p, const fs::path& userDir) { return !p.choose && p.character.usable() && (p.character.builtin || p.character.user) && p.character.voice && p.character.readingBy.empty() && !userDir.empty(); }
inline bool fillReading(const Pick& p, const fs::path& userDir, const std::function<ChatResult(const std::string& note, const std::string& input)>& ask, nameread::Name& out) {
    if (!needsReading(p, userDir)) return false;
    const fs::path file = characterSettings(userDir, p.character.id);
    std::vector<std::pair<std::string, std::string>> kv;
    {
        std::lock_guard<std::mutex> lk(readingMutex());
        if (readSettings(file, kv) == Saved::Broken || !readSetting(file, "namereading").empty() || !writeSetting(file, "namereading", "failed")) return false;
    }
    std::string about = p.character.persona.system.substr(0, 1200);
    while (!about.empty() && !validUtf8(about)) about.pop_back();
    ChatResult r{false, ""};
    try { r = ask(nameread::kAsk, "캐릭터 이름: " + p.character.name + "\n\n[참고 글]\n" + about); } catch (const std::exception&) {}
    const nameread::Name n = r.ok ? nameread::parseAnswer(r.text) : nameread::Name();
    if (n.empty()) return false;
    std::lock_guard<std::mutex> lk(readingMutex());
    if (readSetting(file, "namereading") != "failed" || !writeSetting(file, "namereading", nameread::line(n, "app"))) return false;  // 그사이 사용자가 고쳤으면 그대로 둔다
    out = n; return true;
}

// ctx.restarting 을 세운 뒤 부른다. save 가 성공해야 새 실행이 이어 간다.
inline Switch restartWith(CommandContext& ctx, const std::string& id, const std::function<bool()>& save, const Restart& restart) {
    bool saved = true;
    if (restart(id, [&] { saved = save(); return saved; })) return {200, true, ""};
    std::lock_guard<std::mutex> lk(ctx.mu);
    ctx.restarting = false;
    return {200, false, saved ? "앱을 다시 시작하지 못했어. 지금 캐릭터는 그대로야."
                              : "선택을 저장하지 못해 바꾸지 않았어. 설정 폴더의 쓰기 권한과 디스크 공간을 확인해."};
}

}  // namespace characters
