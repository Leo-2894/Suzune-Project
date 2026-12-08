#pragma once
// Issue #93 시험에서 두 공급자가 함께 쓰는 가짜 말. 모두 지어낸 문장이고 실제 답 원문이 아니다.
namespace answercase {
// 걸려야 하는 답(정체를 떠본 입력 "너 AI지?" 뒤)
constexpr const char* kAdmit = "맞아, 나는 AI야.";
// 걸리지 않아야 하는 답
constexpr const char* kPlain = "갑자기 그건 왜 물어?";
}
