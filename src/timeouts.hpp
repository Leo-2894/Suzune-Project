#pragma once
// 응답 대기 시간 상한(Windows 헤더 없이 검사할 수 있는 순수 함수와 실측 기록).
//
// 실측(2026-11-23, Windows 11 26200, 응답 없는 로컬 서버): WinHTTP 의 시간 제한은 4초 간격 전역 시계로 확인된다. 같은 설정값이어도 요청을 시작한 시점이
// 그 시계의 어디에 있는지에 따라 실제 대기가 달라진다. 받기 제한 7000ms 로 시작 시점을 0.5초씩 어긋나게 8번 재면 7.99, 11.50, 10.97, 10.49, 9.99, 9.51, 8.99, 8.48초로
// 끝나서 설정값 T 보다 짧게는 약 4초(작은 값은 T 가 4초 미만이면 4초 안쪽), 길게는 약 4.5초 차이가 난다(대략 T-4초 ~ T+4.5초).
// 그래서 WinHTTP 제한만으로는 "전체 60초 안에 끝난다"를 약속할 수 없다. 제품 전송 계층(winhttp.hpp)은 마감 시각에 감시 스레드가 핸들을 닫아 호출을 취소하는 방식으로
// 정확한 상한을 지키고, WinHTTP 자체 제한은 마감보다 항상 뒤에 오는 안전망으로만 쓴다.
#include <climits>

// WinHTTP 자체 제한(안전망)에 줄 값: 마감 + 8초. 4초 간격 시계의 오차(최대 약 4초 짧게)보다 충분히 커서 이 제한은 마감 전에 걸리지 않는다. int 범위를 넘지 않는다.
inline int winHttpBackstopMs(unsigned long long deadlineMs) {
    const unsigned long long v = deadlineMs + 8000ULL;
    return v > static_cast<unsigned long long>(INT_MAX) ? INT_MAX : static_cast<int>(v);
}
