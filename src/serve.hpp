// 연결 하나를 맡는 자리(#175). 요청 하나에서 난 예외가 앱을 끄지 않게 여기서 잡는다
#pragma once
#include <winsock2.h>
#include <cstdio>
#include <string>

inline thread_local bool replied = false;  // 이 연결에 답을 보내기 시작했다. 연결마다 스레드가 하나이고 답은 그 스레드만 보낸다
inline bool sendAll(SOCKET s, const std::string& all) {
    replied = true;
    for (size_t sent = 0; sent < all.size();) {
        int n = send(s, all.data() + sent, static_cast<int>(all.size() - sent), 0); if (n <= 0) return false;
        sent += static_cast<size_t>(n);
    }
    return true;
}
// work 가 답하고, 예외가 나면 failed 가 오류로 답한다. 이미 보내던 답 뒤에는 덧붙이지 않고 끊는다(화면은 끊긴 답으로 본다).
// 소켓은 여기서 한 번만 닫는다. work 가 참을 주면 닫은 뒤 after 를 부른다(캐릭터를 바꾼 뒤 다시 시작)
template <class Work, class Failed, class After> void serveOne(SOCKET s, Work&& work, Failed&& failed, After&& after) {
    const auto note = [] { std::fprintf(stderr, "요청 하나를 처리하다가 예외가 났어. 앱은 계속 돌아.\n"); };
    replied = false; bool then = false;
    try { then = work(); } catch (...) { note(); try { if (!replied) failed(); } catch (...) {} }
    closesocket(s);
    try { if (then) after(); } catch (...) { note(); }
}
