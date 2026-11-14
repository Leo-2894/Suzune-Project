# Suzune

Windows에서 한국어로 대화하고 일본어로 답변을 들려주는 2D 캐릭터형 AI 비서다. 초기 개발은 대화·페르소나·더빙을 먼저 검증하고, 현재 화면 이해와 PC 작업을 지원 범위별로 확장한다.

## 현재 상태 (2026-11-13)

- 개발 환경(역할, 하네스, 브랜치 규칙, 도구)을 구축했다. 제품 코드는 아직 없다.
- 기술 스택은 미정이다. 첫 제품 PR 전에 정한다([첫 작업 제안](docs/operations/first-task.md)).
- CI와 GitHub 브랜치 보호는 없다. 대신하는 로컬 장치와 한계는 [하네스](docs/operations/harness.md)에 있다.

## 시작 방법

1. 기획은 세션 C에서 한다. C가 작업 명세 Issue와 마더 실행 지시를 만들고 사용자가 승인한다.
2. 사용자가 실행 지시를 마더 세션에 전달한다. 마더가 A 관리자에 배정하고, A 작업 하위 세션이 작업 브랜치에서 구현·검증하고 PR을 연다.
3. 마더가 PR 번호와 제출 SHA를 B 관리자에 전달한다. B 평가 하위 세션이 독립 평가하고 B 관리자가 판정을 PR 댓글로 남긴다.
4. PASS면 사용자가 B 관리자 세션에 `PR <번호> 승인`을 입력하고 B 관리자가 머지한다.

세션을 여는 방법과 시작 프롬프트는 [세션과 도구](docs/operations/session-tools.md)에 있다.

## 문서

| 문서 | 읽을 때 |
|---|---|
| [공통 규칙](CLAUDE.md) | 모든 세션에 자동 로드된다 |
| [마더](.claude/agents/mother.md) | 작업 접수·배정·상태 관리를 맡을 때 |
| [A 관리자](.claude/agents/a-manager.md), [A 작업 하위 세션](.claude/agents/a-worker.md) | 개발 배정과 인수, 구현·검증·PR 제출 |
| [B 관리자](.claude/agents/b-manager.md), [B 평가 하위 세션](.claude/agents/b-evaluator.md) | 판정 확정과 머지, 제출 커밋 독립 평가 |
| [C 기획 역할](.claude/agents/planner.md) | 그릴링과 작업 명세 작성을 맡을 때 |
| [제품 명세](docs/product/spec.md) | 기능 범위, 합격 기준, 미결정 사항을 확인할 때 |
| [하네스](docs/operations/harness.md) | 작업 루프, 실제로 강제되는 장치, 컨텍스트 기준을 확인할 때 |
| [브랜치 운영](docs/operations/branches.md) | 작업 브랜치를 만들고 PR 대상을 정하거나 머지 후 정리할 때 |
| [세션과 도구](docs/operations/session-tools.md) | 세션 시작·재개 방법과 도구 호출 시점을 확인할 때 |
| [검증 계획](docs/operations/verification.md) | 검사 명령과 증거를 정할 때 |
| [첫 작업 제안](docs/operations/first-task.md) | 기술 스택과 첫 제품 PR을 논의할 때 |

양식은 [작업 명세](.github/ISSUE_TEMPLATE/task-spec.md)(Issue), [PR](.github/pull_request_template.md)(제출과 평가 요청), [B 판정](docs/templates/review-decision.md)(PR 댓글)이다.
