#pragma once
// 미디어 재생 세션(SMTC) 읽기·보내기(Issue #131 ②). 몸체는 src/smtc.cpp(C++20 으로 빌드). MTA 스레드에서 부른다.
#include <string>
#include <vector>

namespace smtc {
bool read(bool& session, bool& playing, std::string& track);  // 세션이 없으면 session=false. 읽기 실패면 false
struct Session { std::string app, title; bool playing = false; int endSec = 0; };
bool sessions(std::vector<Session>& out);                      // 모든 앱의 세션(앱 이름표, 제목, 재생 중, 길이). 읽기 실패면 false
bool pause(const std::string& app, const std::string& title);  // 그 앱의 그 제목 세션만 멈춘다
// 앱 하나의 재생을 다루기(#144 v18 §6-2). 자리는 초이고 앱이 age 초 전에 적은 값이다
struct Player { std::string app, title, artist; bool playing = false, seekable = false, current = false; double pos = 0, age = 0, start = 0, end = 0, rate = 1; };
bool players(std::vector<Player>& out);
enum class Do { Play, Pause, Next, Prev, Seek };
bool act(const Player& who, int nth, Do what, double to);       // 앱·제목·가수가 같은 것 가운데 nth 번째. 앱이 받았으면 true
bool send(int which);                                          // 0 재생/멈춤, 1 다음, 2 이전. 세션이 받았으면 true
}
