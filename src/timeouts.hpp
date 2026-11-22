#pragma once
// 요청 전체 시간 제한을 WinHTTP 단계별 제한으로 바꾼다(Windows 헤더 없이 검사할 수 있는 순수 함수).
//
// 실측(2026-11-23, Windows 11 26200, 응답 없는 로컬 서버): WinHTTP 는 시간 제한을 4초 간격으로만 확인한다. 설정값 T 로 기다리면 실제로는
//   T 보다 크면서 가장 가까운 4000ms 의 배수까지 기다린다(500~3999ms → 4초, 4000~7999ms → 8초, 9000ms → 12초, 20000ms → 24초).
// 그래서 "남은 시간 그대로"를 설정하면 최대 4초(작은 값은 몇 배) 초과하고, 보내기 한 번 안의 이름 확인·연결·전송 세 단계가 각각 기다리면 합이 더 커진다.
// 해결: 각 단계가 기다릴 수 있는 시간 x 를 정하고, 그 안에 끝나도록 4초 칸의 안쪽 값(칸 경계 1초 전)을 설정한다.
// 보내는 단계는 남은 시간을 셋으로 나눈 x 를, 받는 단계는 남은 시간 x 를 쓴다.
// shortcut: 남은 시간이 12초(세 단계 × 한 칸)보다 짧으면 각 단계가 최소 한 칸(4초)이라 보내기 한 번의 최악 합이 12초가 되어 그 구간에서만 전체 제한을 최대 약 4초 넘을 수 있다.
//           서버 이름이 여러 주소로 풀리면 주소마다 연결 제한이 따로 적용될 수 있어 연결 단계의 정확한 상한은 아니다. 필요하면 비동기 모드로 올린다. 칸 크기(4초)는 이 환경의 실측값이다.
#include <climits>

struct StageTimeouts { int resolve, connect, send, receive; };

constexpr long long kWinHttpGridMs = 4000;

// WinHTTP 가 설정값 t(ms)에 대해 실제로 기다리는 시간의 모델: t 보다 큰 4000ms 의 배수(실측). 자동 검사가 이 모델로 상한을 확인한다.
constexpr long long winHttpEffectiveWaitMs(long long t) { return (t / kWinHttpGridMs + 1) * kWinHttpGridMs; }

// x(ms) 안에 끝나도록 WinHTTP 에 설정할 값. 0 은 "무제한"이라 1 이상이어야 한다.
inline int limitWithin(long long x) {
    if (x < kWinHttpGridMs) return 1;  // 한 칸보다 짧은 구간: 가장 작은 값(최대 한 칸=4초 초과 가능)
    const long long v = (x / kWinHttpGridMs) * kWinHttpGridMs - 1000;
    return static_cast<int>(v > INT_MAX ? INT_MAX : v);
}

inline StageTimeouts stageTimeouts(long long remainingMs, bool sending) {
    if (!sending) { const int r = limitWithin(remainingMs); return {r, r, r, r}; }  // 받는 단계: 연결은 끝났으니 수신 제한만 쓰인다
    const int third = limitWithin(remainingMs / 3);                                  // 보내는 단계: 이름 확인·연결·전송이 각각 기다릴 수 있다
    return {third, third, third, limitWithin(remainingMs)};                         // 보내기 안에서 응답을 기다릴 수도 있어 수신 제한은 남은 시간 전체
}
