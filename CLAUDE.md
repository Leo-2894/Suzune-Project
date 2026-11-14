# 스즈네 프로젝트 공통 규칙

1. 작업 전에 사용자 승인 명세의 버전, 작업 범위와 완료 기준을 확인한다. 명세가 충돌하면 C와 사용자에게 확인한다.
2. 제품 변경은 GitHub 작업 브랜치와 PR을 거친다. A 작업 하위 세션이 작업 브랜치에 커밋·push하고, B 평가 하위 세션이 제출 커밋을 독립 평가하며, B 관리자가 판정을 확정한다.
3. B의 통과 판정은 평가한 PR, 제출 커밋, 대상 브랜치에 묶는다. 제출 커밋이 바뀌면 재평가한다.
4. `develop`과 `main`으로 머지할 때는 해당 PR과 제출 커밋에 대한 사용자 명시 승인을 받는다. 머지는 `gh pr merge <번호> --merge --match-head-commit <평가한 SHA>`로 한다. `main`과 `develop`에 직접 push하지 않는다.
5. 저장소 파일은 A 작업 하위 세션만 고친다. 마더, A·B 관리자, B 평가 하위 세션, C는 고치지 않는다. git에서 제외되는 역할 표식 `.claude/session-role`과 로컬 상태 `.claude/session-state/`만 예외다. B는 수정 근거와 재검증 기준을 판정 댓글로 남긴다.
6. 판정, 수정 대응, 승인은 PR 댓글에 남긴다. 평가 중인 작업 브랜치에 기록용 커밋을 추가하지 않는다.
7. 완료 보고에는 실제로 실행한 검증, 결과, 확인하지 못한 사항을 적는다.
8. 제품의 대화·추론은 Ollama Cloud의 GPT-OSS 120B를 사용한다. 로컬 LLM, 대체 모델, 추가 유료 사용은 제품 범위에 포함하지 않는다. 개발 에이전트의 모델 정책은 별도다.
9. 키·인증 정보와 개인 화면·대화 원문은 GitHub 기록이나 증거에 올리지 않는다. 확인에 필요한 범위만 가려서 남긴다.
10. 작업별로 필요한 문서만 읽는다. 세부 절차와 로그는 참조 위치를 전달한다.

## 세션 역할

이 파일은 모든 세션에 자동으로 로드된다. 마더, A·B 관리자, C의 역할 파일은 자동으로 로드되지 않는다. 세션을 시작하면 자기 역할 파일 하나를 읽는다.

| 세션 | 역할 파일 | 하는 일 |
|---|---|---|
| 마더 | [mother.md](.claude/agents/mother.md) | 작업 접수, A·B 배정, 상태 기록, 전달, 사용자 보고 |
| A 관리자 | [a-manager.md](.claude/agents/a-manager.md) | 작업마다 A 작업 하위 세션 생성, 결과 인수, 마더에 제출 |
| B 관리자 | [b-manager.md](.claude/agents/b-manager.md) | 라운드마다 B 평가 하위 세션 생성, 판정 확정, 승인 확인 후 머지 |
| C 기획 | [planner.md](.claude/agents/planner.md) | 그릴링, 작업 명세와 실행 프롬프트 작성 (사용자가 직접 운영) |
| A 작업 하위 세션 | [a-worker.md](.claude/agents/a-worker.md) | 구현, 수정, 검증, 작업 브랜치 커밋·push, PR 작성 |
| B 평가 하위 세션 | [b-evaluator.md](.claude/agents/b-evaluator.md) | 고정 SHA 독립 평가, 판정안과 피드백 |

하위 세션은 관리자가 `Agent` 도구로 띄우는 서브에이전트이고 역할 파일이 자동으로 지시문이 된다. 하위 세션은 다른 역할 파일을 읽지 않는다.

## 참조

| 필요할 때 | 참조 |
|---|---|
| 기능 범위·완료 기준 | [제품 명세](docs/product/spec.md) |
| 세션 구조, 작업 루프, 인수와 정리, 강제되는 장치, 컨텍스트 기준 | [하네스](docs/operations/harness.md) |
| 분기 기준·PR 대상·머지·브랜치 정리 | [브랜치 운영](docs/operations/branches.md) |
| 검사 방법·증거 | [검증 계획](docs/operations/verification.md) |
| 세션 시작·재개, 도구 호출 시점 | [세션과 도구](docs/operations/session-tools.md) |

## Agent skills

### Issue tracker

작업 명세와 이슈는 이 저장소의 GitHub Issues에 둔다 (`gh` CLI). See `docs/agents/issue-tracker.md`.
