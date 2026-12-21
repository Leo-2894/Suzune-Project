#pragma once
// 사이트 이름이 이 PC나 내부망을 가리키는지(Issue #144 v17 §5). 이름 풀이만 하고 그 사이트에는 연결하지 않는다. 브라우저도 열기 전에 같은 이름 풀이를 한다.
#include <winsock2.h>
#include <ws2tcpip.h>
#include <string>
#pragma comment(lib, "ws2_32.lib")

namespace placewin {

inline bool innerV4(unsigned long ip) {  // 공개 인터넷에서 쓰지 않는 IPv4 범위
    const unsigned a = ip >> 24 & 255, b = ip >> 16 & 255, c = ip >> 8 & 255;
    return a == 0 || a == 10 || a == 127 || a >= 224 || (a == 100 && b >= 64 && b < 128) || (a == 169 && b == 254) || (a == 172 && b >= 16 && b < 32) || (a == 192 && b == 168) || (a == 192 && b == 0 && c == 0) || (a == 198 && (b == 18 || b == 19));
}
inline bool innerAddress(const sockaddr* s) {
    if (s->sa_family == AF_INET) return innerV4(ntohl(reinterpret_cast<const sockaddr_in*>(s)->sin_addr.s_addr));
    if (s->sa_family != AF_INET6) return true;
    const unsigned char* p = reinterpret_cast<const sockaddr_in6*>(s)->sin6_addr.s6_addr;
    bool zero = true; for (int i = 0; i < 10; ++i) zero = zero && p[i] == 0;
    if (zero && ((p[10] == 0xFF && p[11] == 0xFF) || (p[10] == 0 && p[11] == 0))) return innerV4(static_cast<unsigned long>(p[12]) << 24 | p[13] << 16 | p[14] << 8 | p[15]);  // ::ffff:a.b.c.d, ::1, ::
    if (p[0] == 0x20 && p[1] == 0x02) return innerV4(static_cast<unsigned long>(p[2]) << 24 | p[3] << 16 | p[4] << 8 | p[5]);  // 6to4
    if (p[0] == 0x00 && p[1] == 0x64 && p[2] == 0xFF && p[3] == 0x9B) return innerV4(static_cast<unsigned long>(p[12]) << 24 | p[13] << 16 | p[14] << 8 | p[15]);  // NAT64
    return (p[0] & 0xFE) == 0xFC || (p[0] == 0xFE && (p[1] & 0xC0) == 0x80) || (p[0] == 0xFE && (p[1] & 0xC0) == 0xC0) || p[0] == 0xFF;
}
// 풀린 주소 가운데 하나라도 내부면 참. 풀리지 않으면 거짓이다(브라우저가 열지 못한다고 보인다)
// shortcut: 풀어 본 때와 브라우저가 풀 때 사이에 이름이 바뀌는 것은 막지 못한다. 앱이 연결하는 것이 아니라 앱 쪽에서 더 할 수 있는 일이 없다
inline bool inner(const std::string& host) {
    WSADATA w; if (WSAStartup(MAKEWORD(2, 2), &w)) return false;
    addrinfo hint{}, *list = nullptr; hint.ai_family = AF_UNSPEC; hint.ai_socktype = SOCK_STREAM;
    bool in = false;
    if (getaddrinfo(host.c_str(), nullptr, &hint, &list) == 0) for (const addrinfo* i = list; i; i = i->ai_next) in = in || innerAddress(i->ai_addr);
    if (list) freeaddrinfo(list);
    WSACleanup();
    return in;
}
}  // namespace placewin
