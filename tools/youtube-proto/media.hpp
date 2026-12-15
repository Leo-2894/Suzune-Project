#pragma once
// 시제품(Issue #139 순서 0): 이 PC 의 모든 미디어 세션 읽기. 몸체는 media.cpp(C++20). MTA 스레드에서 부른다.
#include <string>
#include <vector>
namespace media {
struct Session { std::string app, title; bool playing = false; int endSec = 0; };
bool sessions(std::vector<Session>& out);  // 읽기 실패면 false
}
