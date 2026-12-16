#pragma once
// 미디어 재생 세션(SMTC) 읽기·보내기(Issue #131 ②). 몸체는 src/smtc.cpp(C++20 으로 빌드). MTA 스레드에서 부른다.
#include <string>
#include <vector>

namespace smtc {
bool read(bool& session, bool& playing, std::string& track);  // 세션이 없으면 session=false. 읽기 실패면 false
struct Session { std::string app, title; bool playing = false; int endSec = 0; };
bool sessions(std::vector<Session>& out);                      // 모든 앱의 세션(앱 이름표, 제목, 재생 중, 길이). 읽기 실패면 false
bool pause(const std::string& app, const std::string& title);  // 그 앱의 그 제목 세션만 멈춘다
bool send(int which);                                          // 0 재생/멈춤, 1 다음, 2 이전. 세션이 받았으면 true
}
