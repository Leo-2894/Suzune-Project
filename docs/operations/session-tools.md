# 세션별 도구 및 시작 절차

## 채택 상태

| 세션 | 채택 또는 시범 구성 | 호출 기준 |
|---|---|---|
| A | 시범 권장. Matt Pocock `tdd`, `diagnosing-bugs`, Superpowers `verification-before-completion` | 중요한 로직의 행동 테스트, 재현이 필요한 버그, 제출 근거 확인에 각각 적용한다. |
| B | 사용자 채택. Matt Pocock `code-review`, Superpowers `verification-before-completion`, Anthropic PR Review Toolkit | 작은 수정은 직접 검토한다. 실질 기능 변경은 명세·코딩 기준을 대조한다. 테스트 공백에는 `pr-test-analyzer`, 실패 경로에는 `silent-failure-hunter`를 사용한다. |
| C | 시범 권장. Claude 채팅에서 사용자와 기획. Claude Code를 사용할 때 Matt Pocock `grill-with-docs`, `to-spec`, `to-tickets` | 설계 질문이 필요한 주제, 합의 후 명세 정리, 여러 PR로 분할하는 작업에 각각 적용한다. |

채택한 도구의 검토 결과는 증거와 대조한다. B는 전문 리뷰를 중복 실행하지 않고, 제품 수정은 A에게 전달한다. 스킬이 활성화되지 않은 경우 사용할 수 있었던 검증 방법과 미검증 범위를 기록한다.

A의 advisor 기본값은 꺼짐이다. B가 반려에서 필요 여부·이유·질문·재검증 기준을 지정하면 A가 해당 수정 범위에 적용한다. A는 실제 자문 호출과 반영 근거를 적고 수정이 끝나면 원래 상태로 돌아간다.

개발 에이전트의 모델과 effort는 미확정이다. 첫 비교 기준으로 A·B에 Sonnet medium을 제안한다. 어려운 검토만 effort 또는 모델을 조정해 총 사용량, 반려 횟수, 완료 시간을 비교한다. 제품의 Ollama Cloud 모델 정책은 제품 명세를 따른다.

## 첫 실행

1. A는 작업 공간에서 `claude --agent developer`로 시작한다. C가 작성하고 사용자가 승인한 실행 지시를 전달한다.
2. B는 승인된 운영 파일을 갖춘 별도 작업 공간에서 `claude --agent reviewer`로 새 세션을 시작한다. 기준 checkout에서 역할을 로드하고 제출 커밋은 별도 worktree나 Git 조회로 읽는다. worktree에서 테스트 명령을 실행하는 경우 승인된 절차와 검사 범위를 사용한다.
3. 시작 헤더에서 역할을 확인한다. B에게는 [평가 요청 양식](../templates/review-request.md)의 짧은 입력을 준다. 새 라운드를 시작할 때 장기 대화나 이전 판정 전체를 복원하지 않는다.
4. 프로젝트의 `.claude/settings.json`에서 개발 에이전트 자동 메모리를 끈다. 인수인계는 PR과 작업 기록에 남긴다. 사용자·관리 설정이나 훅에서 이전 기록을 다시 주입하는지도 시범 작업에서 확인한다.

## 설치 상태 (2026-11-13 실측, Claude Code 2.1.302)

새 세션을 이 폴더에서 시작해 시스템 컨텍스트에 표시된 이름을 확인했다. 도구를 실제로 호출한 시험은 하지 않았다. 출처·커밋·백업·복구는 [설치 기록](tooling-install-record.md)에 있다.

| 도구 | 출처·범위 | 새 세션 표시 | 비고 |
|---|---|---|---|
| `tdd`, `diagnosing-bugs`, `code-review` | Matt Pocock 플러그인 1.3.1, 사용자 범위 | 표시됨 (`mattpocock-skills:` 접두사) | 접두사 없는 내장 `code-review`도 함께 보인다. B는 접두사가 있는 쪽을 지정한다. |
| `grill-with-docs`, `to-spec`, `to-tickets` | 같은 플러그인 | 스킬 목록에는 없음 | 사용자 전용(`disable-model-invocation`)이라 모델에는 보이지 않는다. 플러그인 파일 존재만 확인했다. `/` 메뉴 표시와 실행은 미확인. |
| `verification-before-completion` | Superpowers v7.0.2 (`22f0b46`), 프로젝트 `.claude/skills/` | 표시됨 | SKILL.md만 있는 단일 스킬. 원본과 바이트 동일. |
| `pr-test-analyzer`, `silent-failure-hunter` | PR Review Toolkit 1.0.1, 로컬 범위 | 표시됨 (`pr-review-toolkit:` 접두사) | 호출할 때 접두사 포함 이름을 쓴다. |
| 나머지 Toolkit 에이전트 4종 | 같은 플러그인 | 표시되지 않음 | 로컬 설정에서 호출을 막았다. `review-pr` 스킬은 남아 있으나 한 PR에 전체를 돌리지 않는다. |
| `session-report` | 공식 플러그인, 로컬 범위 | 표시됨 | 수동 사용량 분석용. 보고서 생성은 실행하지 않았다. |
| Context7 | 공식 플러그인(원격 MCP), 로컬 범위 | 인증 필요로 표시 | `/mcp`에서 인증하기 전에는 쓸 수 없다. |
| `clangd-lsp` | 이 프로젝트에는 설치하지 않음 | 해당 없음 | 기술 스택이 미정이다. C/C++로 정해지고 clangd 실행 환경을 확인한 뒤 설치한다. |

로컬 범위 설정은 `.claude/settings.local.json`(git 제외)에 있다. B를 다른 작업 공간에서 시작하면 그 폴더에서 같은 플러그인을 설치하고(`claude plugin install pr-review-toolkit@claude-plugins-official --scope local`) `verification-before-completion` 폴더를 `.claude/skills/`에 복사해야 한다.

[세션 역할 지정](https://code.claude.com/docs/en/sub-agents#invoke-subagents-explicitly), [프로젝트 자동 메모리 설정](https://code.claude.com/docs/en/memory#enable-or-disable-auto-memory)
