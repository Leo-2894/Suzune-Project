# Suzune

Windows에서 한국어로 대화하고 일본어로 답변을 들려주는 2D 캐릭터형 AI 비서다. 초기 개발은 대화·페르소나·더빙을 먼저 검증하고, 현재 화면 이해와 PC 작업을 지원 범위별로 확장한다.

| 문서 | 읽을 때 |
|---|---|
| [제품 명세](docs/product/spec.md) | 기능 범위, 합격 기준, 미결정 사항을 확인할 때 |
| [공통 규칙](CLAUDE.md) | 프로젝트 작업을 시작할 때 |
| [A 개발 역할](.claude/agents/developer.md) | 구현·검증·PR 제출을 맡을 때 |
| [B 평가 역할](.claude/agents/reviewer.md) | 제출 커밋을 독립 평가할 때 |
| [C 기획 역할](docs/operations/planning.md) | 그릴링·명세·구현 지시를 작성할 때 |
| [하네스](docs/operations/harness.md) | 라운드 인수인계·머지·복구를 진행할 때 |
| [브랜치 운영](docs/operations/branches.md) | 작업 브랜치를 만들고 PR 대상을 정하거나 머지 후 정리할 때 |
| [세션과 도구](docs/operations/session-tools.md) | 역할별 시작 방법과 스킬 채택 상태를 확인할 때 |
| [검증 계획](docs/operations/verification.md) | 테스트 범위와 증거를 정할 때 |
| [첫 작업 제안](docs/operations/first-task.md) | 저장소 구성과 첫 작업을 논의할 때 |

작업에 필요한 양식은 [작업 명세](docs/templates/task-spec.md), [PR](.github/pull_request_template.md), [B 평가 요청](docs/templates/review-request.md), [B 판정](docs/templates/review-decision.md)이다.

첫 시범은 사용자가 C의 실행 지시를 A에 전달한 뒤 A가 PR을 제출하고 B가 새 세션에서 평가하는 흐름으로 진행한다. 제품 명세는 합의된 요구와 권장안을 구분한다. 첫 제품 PR 전에는 GitHub 저장소와 기술 스택을 정하고, A/B 역할 로딩과 필요한 리뷰 도구를 확인한다.
