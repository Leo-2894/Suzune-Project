# 세션과 도구

## 세션 구성

| 세션 | 종류 | 작업 폴더 | 모델·effort | 새 컨텍스트 |
|---|---|---|---|---|
| C 기획 | 사용자가 계속 쓰는 앱 세션 | 자기 worktree (표식 `C`) | Sonnet 5.5 · medium | 주제마다 (사용자가 `/clear`) |
| 마더 | 사용자가 계속 쓰는 앱 세션 | 자기 worktree (표식 `M`) | Sonnet 5.5 · medium | 작업 사이 (훅이 알리면 사용자가 `/clear`) |
| A 작업 하위 세션 | 서브에이전트 `a-worker` | 마더의 worktree (작업 브랜치로 전환) | Sonnet 5.5 · medium | 작업·라운드마다 새로 |
| B 평가 하위 세션 | 서브에이전트 `b-evaluator` | 마더의 worktree (`origin/develop`, 평가는 SHA 고정) | Opus 5.5 · high | 라운드마다 새로 |

- 사이드바에 두는 세션은 C와 마더 둘이다. 작업마다 세션을 새로 만들지 않는다.
- 기준 폴더 `SUZUNE_P`는 `develop`에 두고 아무도 그 안에서 편집하지 않는다. 설정, 훅, 서브에이전트 정의가 여기서 읽히기 때문이다. 머지 뒤에는 마더가 `git pull --ff-only`로 맞춘다.
- 저장소 파일을 고치는 것은 A 작업 하위 세션뿐이다. 마더의 worktree에서 작업 브랜치로 전환해 일하고, 마더가 인수한 뒤 `origin/develop`으로 되돌린다. 한 번에 한 작업만 하므로 작업용 worktree를 따로 만들지 않는다.
- B 평가 하위 세션은 평가 대상을 SHA로 고정해 `git diff`·`git show`로 읽고, 실행이 필요할 때만 평가용 worktree(`../eval-<SHA>`)를 만들고 지운다. 마더의 worktree에서 브랜치를 바꾸지 않는다.

모델과 effort는 초기값이다. 마더는 위임, 인수, 설명만 하므로 가볍게 두고, 평가 하위 세션은 놓친 결함이 머지 후 재작업으로 이어지므로 Opus high로 둔다. 실측이 아니므로 반려 횟수와 사용량을 보고 조정한다([하네스의 측정](harness.md#측정)). 앱 세션의 모델은 세션을 만들 때 고른 값이고, 하위 세션의 모델은 역할 파일의 프런트매터가 정한다.

## 계층 구현 수단

Claude Code 2.1.302와 데스크톱 앱에서 확인한 내용이다(2026-11-14, 11-15).

| 필요한 것 | 쓰는 수단 | 확인한 내용 |
|---|---|---|
| 사용자가 쓰는 세션 (C, 마더) | 데스크톱 앱 세션 | 사이드바에서 다시 열어 이어 쓴다 |
| 승인된 작업 전달 | `ListAgents`로 기존 마더 확인, `SendMessage`로 송신·접수 응답 | [공식 세션 메시지 문서](https://code.claude.com/docs/en/cross-session-messaging). 프로젝트의 전송·접수 절차는 [하네스](harness.md#승인된-작업-전달). 실제 C→마더→A 실행은 별도 확인 필요 |
| 작업별 하위 세션 | 서브에이전트 (`Agent` 도구, `.claude/agents/a-worker.md`, `b-evaluator.md`) | [공식 문서](https://code.claude.com/docs/en/sub-agents): 별도 컨텍스트에서 돌고 결과만 부모에 돌려준다. 역할 파일의 프런트매터가 모델, effort, 도구 제한을 정한다 |
| 중첩 | 서브에이전트가 다시 서브에이전트를 띄움 | 공식 문서상 주 대화 아래 3단계까지 된다. 이 구조는 마더(주 대화) → 하위 세션 1단계를 쓰고, B 평가 하위 세션이 리뷰 에이전트를 띄우는 것이 2단계다 |
| 결과 전달 | 서브에이전트의 마지막 응답이 마더에 돌아온다 | 백그라운드로 돌면 완료 알림으로 온다 |
| 재개 | 마더가 `SendMessage`에 하위 세션 식별자를 지정 | 인수 전 보완 요청에만 쓴다. 인수한 뒤에는 쓰지 않는다 |
| 종료 | 결과를 돌려주면 끝난다 | 따로 종료 명령이 없다 |
| 삭제 | 없음 | 대화 기록 파일은 보존 기간(`cleanupPeriodDays`, 기본 30일) 뒤에 Claude Code가 지운다. 즉시 지우는 공식 기능은 없다 |
| 하위 세션의 스킬 | Skill 도구 | 아래 [역할별 도구](#역할별-도구)의 확인 결과 |
| 누가 무엇을 하는지 제한 | PreToolUse 훅 (`agent_type`, 역할 표식) | [하네스](harness.md#실제로-강제되는-것과-한계) |

앱 세션을 하위 세션으로 쓰지 않은 이유는 두 가지다. 다른 세션의 메시지로 시작된 턴에서는 앱이 새 세션 시작을 거부하고(사용자가 카드를 눌러야 한다), 앱 세션은 삭제에 항상 사용자 확인이 필요해 자동 정리가 되지 않는다. 관리자 세션을 따로 두지 않은 이유는 [하네스](harness.md#세션-구조)에 있다.

## 시작과 재개

역할은 시작 프롬프트로 넣는다. 세션을 만드는 것만으로는 역할이 적용되지 않는다. 이 프로젝트 폴더에서 worktree 세션을 열고 위 표의 모델과 effort를 고른 뒤 아래 프롬프트를 입력한다. 만든 세션은 사이드바에서 다시 열어 이어 쓴다.

```text
너는 이 프로젝트의 세션 M(마더)다. 먼저 `git fetch origin`을 실행하고, CLAUDE.md와 .claude/agents/mother.md를 읽어 '시작과 재시작'부터 수행하라.
```

```text
너는 이 프로젝트의 세션 C(기획)다. 먼저 `git fetch origin` 후 `git switch --detach origin/develop`을 실행하고, CLAUDE.md와 .claude/agents/planner.md를 읽어 '절차' 1번부터 수행하라. 주제: <주제>.
```

사용 순서는 다음과 같다.

1. C에서 주제를 논의해 작업 명세와 실행 문안, 대상 마더를 확인한다. "게시 후 마더에 전달해 개발·평가 시작"까지 한 번에 승인할 수 있다. 게시만 승인하면 실행하지 않는다.
2. C가 승인된 지시를 기존 마더에 직접 송신하고 접수 응답을 보고한다. 마더가 무엇을 할지 알려 주고 개발과 평가를 진행한다. 정상 경로에서는 사용자가 실행 문안을 복사하지 않는다. 전송 도구나 앱이 막으면 실제 원인과 필요한 조작만 안내한다.
3. 마더가 변경 내용을 설명하고 승인을 요청하면 같은 마더 세션에 `승인`을 입력한다.
4. 마더가 머지하고 결과를 보고한다.

그 밖에 사용자가 입력하는 순간은 [하네스의 알림 표](harness.md#사용자-입력-알림)에 있다.

프롬프트가 `origin/develop`을 기준으로 삼는 이유는 두 가지다. 앱은 worktree를 `.claude/worktrees/<이름>`에 저장소 기본 브랜치 `main` 기준으로 만들기 때문이고(2026-11-13 확인), 승인된 규칙을 기준으로 삼기 위해서다. 세션 시작 때 자동 로드된 `CLAUDE.md`는 최신이 아닐 수 있으므로 프롬프트가 다시 읽게 한다. 마더의 프롬프트는 브랜치를 바로 바꾸지 않는다. 작업 폴더에 끝나지 않은 하위 작업이 남아 있을 수 있어 역할 파일의 절차가 먼저 확인한다.

시작 프롬프트의 "세션 M(마더)다" 같은 문구는 그대로 둔다. 컨텍스트 훅이 이 문구와 역할 표식으로 세션의 역할을 안다. 마더를 `/clear`하거나 `/compact`한 뒤에는 훅이 작업 기록을 다시 넣어 주고, 마더는 '시작과 재시작'부터 한다. `/clear` 뒤에는 같은 시작 프롬프트를 다시 넣는다.

C는 같은 주제를 이어 가는 동안 역할 파일과 공통 규칙을 다시 읽지 않는다. 새 세션, `/clear` 뒤 또는 사용자가 운영 규칙 갱신을 직접 지시했을 때 시작 절차대로 읽는다.

### 이 전달 규칙을 처음 반영할 때

변경 PR을 평가·승인·머지한 뒤 기준 폴더를 `develop`으로 맞춘다. 기존 C와 마더의 대화에는 이전 금지 규칙이 남을 수 있으므로, 사용자가 각 세션에 한 번 운영 규칙 갱신을 지시한다. C는 깨끗한 worktree에서 최신 `origin/develop`으로 맞추고 공통 규칙과 자기 역할·전달 절차를 읽는다. 마더는 '시작과 재시작'으로 미완료 작업을 먼저 확인하며, 진행 중인 작업을 덮어쓰거나 브랜치를 강제로 바꾸지 않는다. 다른 세션 메시지로 설정을 바꾸거나 수신 제한을 완화하는 방식으로 갱신하지 않는다.

이후에는 C에서 제시된 작업의 전송·실행을 승인하면 된다. 기존 Issue #11의 `승인, 게시`는 전송·실행 승인으로 소급 해석하지 않는다. 사용자가 별도로 실행을 승인했는지 확인한다.

**CLI (미확인).** `claude --worktree <이름> --agent mother|planner`로도 시작할 수 있다. 역할 파일의 프런트매터가 모델, effort, 도구 제한을 적용한다. 이 PC의 CLI는 로그인이 만료돼 실행을 확인하지 못했다. 사용자가 터미널에서 `claude`를 실행해 `/login` 해야 한다.

## 역할별 도구

설치 상태는 2026-11-15에 설치 등록 파일(`~/.claude/plugins/installed_plugins.json`), 플러그인 캐시 폴더, 사용자·프로젝트 설정과 대조했다. 누락이나 손상은 없었다.

| 도구 | 호출 이름 | 출처와 버전 | 설치 범위 | 쓰는 역할과 시점 |
|---|---|---|---|---|
| Ponytail | 자동 주입, `ponytail:ponytail-review` | [DietrichGebert/ponytail](https://github.com/DietrichGebert/ponytail) 5.3.2 / `09c434ab73ca` | 사용자 | 모든 세션과 하위 세션에 자동(세션 시작·서브에이전트 시작·프롬프트 제출 훅). 리뷰 스킬은 A 작업 하위 세션의 제출 전 자체 점검(선택) |
| `tdd` | `mattpocock-skills:tdd` | [mattpocock/skills](https://github.com/mattpocock/skills), 공식 마켓플레이스 1.3.1 / `49dd158d1076` | 사용자 | A 작업 하위 세션. 중요한 로직을 새로 만들거나 바꿀 때 |
| `diagnosing-bugs` | `mattpocock-skills:diagnosing-bugs` | 같음 | 사용자 | A 작업 하위 세션. 재현이 필요한 버그, 원인이 불분명한 실패 |
| `code-review` | `mattpocock-skills:code-review` | 같음 | 사용자 | B 평가 하위 세션. 실질 기능 변경의 명세·기준 대조. 서브에이전트 2개를 쓴다(2단계 중첩) |
| `grilling` | `mattpocock-skills:grilling` | 같음 | 사용자 | C. 결정할 것이 여러 갈래인 주제 |
| `verification-before-completion` | `verification-before-completion` | [obra/superpowers](https://github.com/obra/superpowers) `skills/` v7.0.2 / `22f0b463e7a5`. 원본과 바이트 동일([ORIGIN.md](../../.claude/skills/verification-before-completion/ORIGIN.md)) | 프로젝트 `.claude/skills/` | A 작업 하위 세션의 제출 전, B 평가 하위 세션의 판정 전 |
| `pr-test-analyzer` | 에이전트 `pr-review-toolkit:pr-test-analyzer` | [claude-plugins-official](https://github.com/anthropics/claude-plugins-official) `pr-review-toolkit` 1.0.1 | 프로젝트 (`.claude/settings.json`) | B 평가 하위 세션. 테스트 공백이 의심될 때 |
| `silent-failure-hunter` | 에이전트 `pr-review-toolkit:silent-failure-hunter` | 같음 | 프로젝트 | B 평가 하위 세션. 오류 처리·폴백 변경 |
| `security-review` | 내장 스킬 `security-review` | Claude Code 2.1.302 | 내장 | B 평가 하위 세션. PC 제어·권한·외부 입력 변경 |

리뷰 툴킷의 나머지 4종(`code-reviewer`, `code-simplifier`, `comment-analyzer`, `type-design-analyzer`)은 권한 규칙으로 막아 목록에서 빠진다.

같은 일을 하는 도구는 하나만 쓴다. 평가의 리뷰는 `mattpocock-skills:code-review`이고, `ponytail-review`는 A 작업 하위 세션이 제출 전에 스스로 점검할 때 쓴다. Ponytail의 최소 구현 지침은 구현 방식에 적용하고, 명세의 완료 기준을 줄이는 근거로 쓰지 않는다. 마더는 스킬을 쓰지 않고 위임, 인수, 필요한 부분의 추가 확인만 한다. 수동으로 복사한 스킬과 플러그인이 같은 스킬을 이중으로 제공하는 경우는 없다(Superpowers 플러그인은 설치하지 않았다).

선택 도구가 로드되지 않으면 같은 기준으로 직접 수행하고 PR이나 판정에 대체 방법을 적는다. 필수 검증을 할 수 없으면 통과로 적지 않고 미검증으로 남긴다.

### 호출 확인

| 시점 | 어디서 | 결과 |
|---|---|---|
| 2026-11-13 | 이전 구조의 A·B·C 앱 세션 | 각 역할의 스킬과 리뷰 에이전트가 목록에 보임 |
| 2026-11-14 | 일반 테스트 세션(주 대화) | `tdd`, `diagnosing-bugs`, `code-review`, `grilling`, `verification-before-completion`을 Skill 도구로 로드하고 `pr-test-analyzer`, `silent-failure-hunter`를 호출. 모두 성공 |
| 2026-11-15 | 새 구조의 A 작업 하위 세션 | `mattpocock-skills:tdd`, `mattpocock-skills:diagnosing-bugs`, `verification-before-completion`, `ponytail:ponytail-review`를 Skill 도구로 로드. 모두 성공(로드만 확인, 절차 수행은 안 함) |
| 2026-11-15 | 새 구조의 B 평가 하위 세션 | PR #10의 판정 댓글에 기록 |

스킬의 절차 전체를 끝까지 수행하는 것은 첫 제품 PR에서 확인한다.

## 쓰지 않거나 미룬 도구

| 도구 | 상태 | 이유와 복구 |
|---|---|---|
| `session-report` | 이 프로젝트에서 제거 | `/usage`와 Ponytail 작업 장부로 충분하다. `claude plugin install session-report@claude-plugins-official --scope project` |
| Context7 | 이 프로젝트에서 제거 | 인증이 필요하고 기술 스택이 미정이다. 스택을 정한 뒤 `claude plugin install context7@claude-plugins-official --scope project` 후 `/mcp`에서 인증 |
| `clangd-lsp` | 설치하지 않음 | 스택이 C/C++로 정해지면 설치 |
| `to-spec`, `to-tickets` | 채택하지 않음 | [작업 명세 양식](../../.github/ISSUE_TEMPLATE/task-spec.md)과 겹친다. 사용자가 직접 호출해도 붙는 라벨은 실행 승인이 아니다 |
| Trail of Bits `fp-check`, `differential-review` | 제외 (2026-11-10 사용자 결정) | 내장 `security-review`를 쓴다 |
| Superpowers 전체, `systematic-debugging` | 설치하지 않음 | 기존 작업 흐름, `diagnosing-bugs`와 겹친다 |

다른 프로젝트(`CPP_A`)의 로컬 플러그인 설치(`clangd-lsp`, `session-report`, `context7`)는 건드리지 않았다. 변경 전 설정과 플러그인 등록 파일은 기획 폴더의 `tooling-backup` 아래 `20261113-163830-SUZUNE_P-pre-git` 폴더에 있다.

## Advisor

advisor는 기본으로 끈다. 필요한지는 B 평가 하위 세션이 판단한다. 판정에서 지정하거나, A 작업 하위 세션이 같은 검사를 두 번 연속 실패해 PR에 실패 근거와 자문 질문을 남기고 마더가 그 자료로 B의 판단을 받은 경우다. B가 필요하다고 판정하면 마더가 알림을 보내고, 사용자가 마더 세션에서 `/advisor opus`를 입력한다. 이 설정이 그 세션의 하위 세션에도 적용되는지는 확인하지 않았다. 이 설정은 사용자 설정에 저장되어 다른 세션에도 적용되므로 수정 제출 뒤 `/advisor off`를 입력한다. 자문 시점은 모델이 정하므로 A 작업 하위 세션은 실제 자문 여부와 반영 근거를 PR에 적는다. 구독 사용량에 포함되며 별도 API 과금으로 바꾸지 않는다. 이 계정에서 advisor가 실제로 켜지는지는 확인하지 않았다(실험 기능).

[세션을 에이전트로 실행](https://code.claude.com/docs/en/sub-agents#invoke-subagents-explicitly), [worktree 세션](https://code.claude.com/docs/en/worktrees), [advisor](https://code.claude.com/docs/en/advisor), [플러그인 범위](https://code.claude.com/docs/en/settings)
