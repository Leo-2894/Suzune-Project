#pragma once
// API 키 읽기: 환경 변수 값이 있으면 그것, 없으면 키 파일(한 줄 OLLAMA_API_KEY=값). 파일은 읽기만 한다.
// 환경 값과 파일 경로는 호출한 쪽이 넣는다(자동 검사는 가짜 값과 임시 폴더의 가짜 파일을 쓴다).
#include <filesystem>
#include <fstream>
#include <string>

constexpr size_t kMaxKeyFileBytes = 1024;
// 파일은 있으나 형식·크기가 잘못됐을 때 돌려주는 값. 공백이 있어 OllamaProvider 의 키 형식 검사에서 "인증 실패(형식)"가 된다.
constexpr const char* kBadKeyFile = " ";

inline std::string trimWs(const std::string& s) {
    auto a = s.find_first_not_of(" \t\r\n"); if (a == std::string::npos) return {};
    return s.substr(a, s.find_last_not_of(" \t\r\n") - a + 1);
}

// 키가 없으면 빈 문자열(키 없음). 파일 안의 값은 어떤 경우에도 오류 문구로 내보내지 않는다.
inline std::string loadApiKey(const std::string& envValue, const std::filesystem::path& filePath) {
    if (!envValue.empty()) return envValue;  // 환경 변수가 우선이다. 이때 파일은 열지 않는다.
    if (filePath.empty()) return {};
    std::ifstream f(filePath, std::ios::binary);
    if (!f) return {};  // 파일 없음
    std::string data(kMaxKeyFileBytes + 1, '\0');  // 상한+1바이트까지만 읽는다. 넘으면 형식 오류
    f.read(data.data(), static_cast<std::streamsize>(data.size()));
    data.resize(static_cast<size_t>(f.gcount()));
    if (data.size() > kMaxKeyFileBytes) return kBadKeyFile;
    if (data.compare(0, 3, "\xEF\xBB\xBF") == 0) data.erase(0, 3);  // UTF-8 BOM
    size_t pos = 0;
    while (pos <= data.size()) {
        size_t end = data.find('\n', pos); if (end == std::string::npos) end = data.size();
        std::string line = trimWs(data.substr(pos, end - pos));
        pos = end + 1;
        if (line.empty() || line[0] == '#') continue;
        auto eq = line.find('=');
        if (eq == std::string::npos || trimWs(line.substr(0, eq)) != "OLLAMA_API_KEY") return kBadKeyFile;
        std::string v = trimWs(line.substr(eq + 1));
        auto q = [](char c) { return c == '"' || c == '\''; };
        if (!v.empty() && (q(v.front()) || q(v.back()))) {  // 따옴표는 앞뒤가 같은 것으로 짝이 맞아야 한다
            if (v.size() < 2 || v.back() != v.front()) return kBadKeyFile;
            v = trimWs(v.substr(1, v.size() - 2));
        }
        return v.empty() ? std::string(kBadKeyFile) : v;
    }
    return kBadKeyFile;  // 키 줄이 없는 파일
}
