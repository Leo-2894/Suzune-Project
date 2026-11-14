# 세션과 도구

## 세션 구성

| 세션 | 종류 | 작업 폴더 | 모델·effort | 새 컨텍스트 |
|---|---|---|---|---|
| 마더 | 상시 앱 세션 | 자기 worktree (표식 `M`) | Sonnet 5.5 · medium | 작업이 `완료`된 뒤 사용자가 `/clear` |
| A 관리자 | 상시 앱 세션 | 자기 worktree (표식 `A`) | Sonnet 5.5 · medium | 작업 사이 |
| B 관리자 | 상시 앱 세션 | 자기 worktree (표식 `B`) | Opus 5.5 · medium | 평가 사이 |
| C 기획 | 사용자가 운영하는 앱 세션 | 자기 worktree (표식 `C`) | Sonnet 5.5 · medium | 주제마다 |
| A 작업 하위 세션 | 서브에이전트 `a-worker` | A 관리자의 worktree (작업 브랜치로 전환) | Sonnet 5.5 · medium | 작업·라운드마다 새로 |
| B 평가 하위 세션 | 서브에이전트 `b-evaluator` | B 관리자의 worktree (`origin/develop`, 평가는 SHA 고정) | Opus 5.5 · high | 라운드마다 새로 |

- 사이드바에 두는 세션은 마더, A 관리자, B 관리자, C 네 개다. 작업마다 관리자를 새로 만들지 않는다.
- 기준 폴더 `SUZUNE_P`는 `develop`에 두고 아무도 그 안에서 편집하지 않는다. 설정과 훅이 여기서 읽히기 때문이다. 머지 뒤에는 마더가 `git pull --ff-only`로 맞춘다.
- 저장소 파일을 고치는 것은 A 작업 하위 세션뿐이다. A 관리자의 worktree에서 작업 브랜치로 전환해 일하고, 끝나면 관리자가 `origin/develop`으로 되돌린다. 한 번에 한 작업만 하므로 작업용 worktree를 따로 만들지 않는다.
- B 평가 하위 세션은 평가 대상을 SHA로 고정해 `git diff`·`git show`로 읽고, 실행이 필요할 때만 평가용 worktree(`../eval-<SHA>`)를 만들고 지운다.

모델과 effort는 초기값이다. 관리자는 배정과 인수만 하므로 가볍게 두고, 평가 하위 세션은 놓친 결함이 머지 후 재작업으로 이어지므로 Opus high로 둔다. 실측이 아니므로 반려 횟수와 사용량을 보고 조정한다([하네스의 측정](harness.md#측정)).

## 계층 구현 수단

Claude Code 2.1.302와 데스크톱 앱에서 확인한 내용이다(2026-11-14).

| 필요한 것 | 쓰는 수단 | 확인한 내용 |
|---|---|---|
| 상시 세션 (마더, 관리자, C) | 데스크톱 앱 세션 | 사이드바에서 다시 열어 이어 쓴다 |
| 마더 ↔ 관리자 전달 | `SendMessage` (세션 식별자 지정) | 받는 쪽에 `<cross-session-message>`로 들어오고 사용자 입력이 아니라고 표시된다. 받는 세션의 턴이 시작된다 |
| 작업별 하위 세션 | 서브에이전트 (`Agent` 도구, `.claude/agents/a-worker.md`, `b-evaluator.md`) | [공식 문서](https://code.claude.com/docs/en/sub-agents): 별도 컨텍스트에서 돌고 결과만 부모에 돌려준다. 역할 파일의 프런트매터가 모델, effort, 도구 제한을 정한다 |
| 중첩 | 서브에이전트가 다시 서브에이전트를 띄움 | 공식 문서상 주 대화 아래 3단계까지 된다. 이 구조는 관리자(주 대화) → 하위 세션 1단계만 쓴다. B 평가 하위 세션이 리뷰 에이전트를 띄우는 것이 2단계다 |
| 결과 전달 | 서브에이전트의 마지막 응답이 관리자에 돌아온다 | 백그라운드로 돌면 완료 알림으로 온다 |
| 재개 | 관리자가 `SendMessage`에 하위 세션 식별자를 지정 | 인수 전 보완 요청에만 쓴다. 인수한 뒤에는 쓰지 않는다 |
| 종료 | 결과를 돌려주면 끝난다 | 따로 종료 명령이 없다 |
| 삭제 | 없음 | 대화 기록 파일은 보존 기간(`cleanupPeriodDays`, 기본 30일) 뒤에 Claude Code가 지운다. 즉시 지우는 공식 기능은 없다 |
| 하위 세션의 스킬 | Skill 도구 | 공식 문서상 서브에이전트도 프로젝트·사용자·플러그인 스킬을 호출할 수 있다 |
| 누가 무엇을 띄우는지 제한 | PreToolUse 훅 (`agent_type`, 역할 표식) | [하네스](harness.md#실제로-강제되는-것과-한계) |

앱 세션을 하위 세션으로 쓰지 않은 이유는 두 가지다. 다른 세션의 메시지로 시작된 턴에서는 앱이 새 세션 시작을 거부하고(사용자가 카드를 눌러야 한다), 앱 세션은 삭제에 항상 사용자 확인이 필요해 자동 정리가 되지 않는다.

## 시작과 재개

역할은 시작 프롬프트로 넣는다. 세션을 만드는 것만으로는 역할이 적용되지 않는다. 이 프로젝트 폴더에서 worktree 세션을 열고 위 표의 모델과 effort를 고른 뒤 아래 프롬프트를 입력한다. 만든 세션은 사이드바에서 다시 열어 이어 쓴다.

```text
너는 이 프로젝트의 세션 M(마더)다. 먼저 `git fetch origin` 후 `git switch --detach origin/develop`을 실행하고, CLAUDE.md와 .claude/agents/mother.md를 읽어 '시작과 재시작'부터 수행하라.
```

```text
너는 이 프로젝트의 세션 A(개발 관리)다. 먼저 `git fetch origin` 후 `git switch --detach origin/develop`을 실행하고, CLAUDE.md와 .claude/agents/a-manager.md를 읽어 '시작과 재시작'부터 수행하라.
```

```text
너는 이 프로젝트의 세션 B(평가 관리)다. 먼저 `git fetch origin` 후 `git switch --detach origin/develop`을 실행하고, CLAUDE.md와 .claude/agents/b-manager.md를 읽어 '시작과 재시작'부터 수행하라.
```

```text
너는 이 프로젝트의 세션 C(기획)다. 먼저 `git fetch origin` 후 `git switch --detach origin/develop`을 실행하고, CLAUDE.md와 .claude/agents/planner.md를 읽어 '절차' 1번부터 수행하라. 주제: <주제>.
```

작업은 사용자가 C의 실행 프롬프트(Issue 번호 포함)를 마더 세션에 입력하면 시작된다. 그 뒤의 배정, 하위 세션 생성, 인수, 평가 요청은 세션들이 한다. 사용자가 다시 입력하는 것은 [하네스의 알림 표](harness.md#사용자-입력-알림)에 있는 순간뿐이다.

프롬프트가 `origin/develop`으로 먼저 맞추는 이유는 두 가지다. 앱은 worktree를 `.claude/worktrees/<이름>`에 저장소 기본 브랜치 `main` 기준으로 만들기 때문이고(2026-11-13 확인), 승인된 규칙을 기준으로 삼기 위해서다. 세션 시작 때 자동 로드된 `CLAUDE.md`는 최신이 아닐 수 있으므로 프롬프트가 다시 읽게 한다. 앱의 worktree 세션은 설정, 훅, 스킬을 기준 폴더에서 읽는다([공식 문서](https://code.claude.com/docs/en/worktrees#what-worktrees-share-with-the-main-checkout)).

시작 프롬프트의 "세션 A(개발 관리)다" 같은 문구는 그대로 둔다. 컨텍스트 훅이 이 문구와 역할 표식으로 세션의 역할을 알고, A·B 관리자에는 복구 기록이 있으면 함께 넣어 준다. 관리자를 `/clear`한 뒤에는 같은 프롬프트를 다시 넣는다. 마더는 `/clear` 뒤에 작업 기록에서 복구한다.

세션 식별자는 마더의 작업 기록과 로컬 운영 기록(기획 폴더)에 둔다. 마더는 `ListAgents`에서 제목으로 관리자를 찾을 수 있으므로 관리자 세션의 제목을 바꾸지 않는다.

**CLI (미확인).** `claude --worktree <이름> --agent mother|a-manager|b-manager|planner`로도 시작할 수 있다. 역할 파일의 프런트매터가 모델, effort, 도구 제한을 적용한다. 이 PC의 CLI는 로그인이 만료돼 실행을 확인하지 못했다.

## 역할별 도구

| 도구 | 출처 | 버전·커밋 | 범위 | 세션과 호출 조건 | 확인 상태 (2026-11-13, Claude Code 2.1.302) |
|---|---|---|---|---|---|
| Ponytail | [DietrichGebert/ponytail](https://github.com/DietrichGebert/ponytail) | 5.3.2 / `09c434ab73ca` | 사용자 | 모든 세션에 자동 (세션 시작·서브에이전트 시작·프롬프트 제출 훅) | 세션 시작 시 규칙이 주입되는 것을 확인 |
| `tdd`, `diagnosing-bugs` | [mattpocock/skills](https://github.com/mattpocock/skills), 공식 마켓플레이스 | 1.3.1 / `49dd158d1076` | 사용자 | A 작업 하위 세션. 중요한 로직의 테스트, 재현이 필요한 버그 | 스킬 목록에 표시. 호출은 미확인 |
| `code-review` | 같은 플러그인 | 같음 | 사용자 | B 평가 하위 세션. 실질 기능 변경의 명세·기준 대조. 서브에이전트 2개를 쓴다(2단계 중첩) | 목록에 표시(`mattpocock-skills:` 접두사). 호출은 미확인 |
| `grilling` | 같은 플러그인 | 같음 | 사용자 | C. 설계 질문이 많은 주제 | 목록에 표시. 호출은 미확인 |
| `verification-before-completion` | [obra/superpowers](https://github.com/obra/superpowers) `skills/` | v7.0.2 / `22f0b463e7a5` | 프로젝트 `.claude/skills/` | A 작업 하위 세션의 제출 전, B 평가 하위 세션의 판정안 작성 전 | 목록에 표시. 원본과 바이트 동일([ORIGIN.md](../../.claude/skills/verification-before-completion/ORIGIN.md)) |
| `pr-test-analyzer`, `silent-failure-hunter` | [claude-plugins-official](https://github.com/anthropics/claude-plugins-official) `pr-review-toolkit` | 1.0.1 | 프로젝트 (`.claude/settings.json`) | B 평가 하위 세션. 테스트 공백, 오류 처리 변경 | 설치·활성 확인. 나머지 4종은 권한 규칙으로 차단되어 목록에서 빠지는 것을 확인. 호출은 미확인 |
| `security-review`, `code-review` (내장) | Claude Code | 2.1.302 | 내장 | B 평가 하위 세션. PC 제어·권한·외부 입력 변경 | 목록에 표시 |

2026-11-13에 A·B·C 세션을 열어 각 역할의 스킬과 리뷰 에이전트가 목록에 보이는 것을 확인했다. 2026-11-14에 테스트 세션에서 `tdd`, `diagnosing-bugs`, `code-review`, `grilling`, `verification-before-completion`을 Skill 도구로 로드하고 `pr-test-analyzer`, `silent-failure-hunter`를 실제로 호출했다. 모두 성공했고 플러그인 캐시 폴더 권한 오류는 나오지 않았다. 스킬의 절차 전체를 끝까지 수행하는 것은 첫 제품 PR에서 확인한다. 아래 표의 '호출은 미확인'은 이 문단으로 대체한다.

같은 일을 하는 도구는 하나만 쓴다. 평가의 리뷰는 `mattpocock-skills:code-review`이고, `ponytail-review`는 A 작업 하위 세션이 제출 전에 스스로 점검할 때 쓴다. Ponytail의 최소 구현 지침은 구현 방식에 적용한다. 마더와 관리자는 스킬을 쓰지 않고 배정, 인수, 필요한 부분의 추가 확인만 한다. 명세의 완료 기준을 줄이는 근거로 쓰지 않는다. 수동으로 복사한 스킬과 플러그인이 같은 스킬을 이중으로 제공하는 경우는 없다(Superpowers 플러그인은 설치하지 않았다).

## 쓰지 않거나 미룬 도구

| 도구 | 상태 | 이유와 복구 |
|---|---|---|
| `session-report` | 이 프로젝트에서 제거 | `/usage`와 Ponytail 작업 장부로 충분하다. `claude plugin install session-report@claude-plugins-official --scope project` |
| Context7 | 이 프로젝트에서 제거 | 인증이 필요하고 기술 스택이 미정이다. 스택을 정한 뒤 `claude plugin install context7@claude-plugins-official --scope project` 후 `/mcp`에서 인증 |
| `clangd-lsp` | 설치하지 않음 | 스택이 C/C++로 정해지면 설치 |
| `to-spec`, `to-tickets` | 채택하지 않음 | [작업 명세 양식](../../.github/ISSUE_TEMPLATE/task-spec.md)과 겹친다. 사용자가 직접 호출해도 붙는 라벨은 실행 승인이 아니다 |
| Trail of Bits `fp-check`, `differential-review` | 제외 (2026-11-10 사용자 결정) | 내장 `security-review`를 쓴다 |
| Superpowers 전체, `systematic-debugging` | 설치하지 않음 | 기존 작업 흐름, `diagnosing-bugs`와 겹친다 |

다른 프로젝트(`CPP_A`)의 로컬 플러그인 설치는 건드리지 않았다. 변경 전 설정과 플러그인 등록 파일은 기획 폴더의 `tooling-backup\20261113-163830-SUZUNE_P-pre-git\`에 있다.

## Advisor

advisor는 기본으로 끈다. 쓸지는 B 관리자가 판단한다. 판정에서 지정하거나, A 작업 하위 세션이 같은 검사를 두 번 연속 실패해 PR에 실패 보고를 남기고 마더가 B 관리자에 판단을 요청한 경우다. 하위 세션은 필요성과 자문할 질문을 제안할 수 있다. B 관리자가 필요하다고 적으면 알림을 보내고, 사용자가 A 관리자 세션에서 `/advisor opus`를 입력한다. 이 설정이 그 세션의 하위 세션에도 적용되는지는 확인하지 않았다. 이 설정은 사용자 설정에 저장되어 다른 세션에도 적용되므로 수정 제출 뒤 `/advisor off`를 입력한다. 자문 시점은 모델이 정하므로 A 작업 하위 세션은 실제 자문 여부와 반영 근거를 PR에 적는다. 구독 사용량에 포함되며 별도 API 과금으로 바꾸지 않는다. 이 계정에서 advisor가 실제로 켜지는지는 확인하지 않았다(실험 기능).

[세션을 에이전트로 실행](https://code.claude.com/docs/en/sub-agents#invoke-subagents-explicitly), [worktree 세션](https://code.claude.com/docs/en/worktrees), [advisor](https://code.claude.com/docs/en/advisor), [플러그인 범위](https://code.claude.com/docs/en/settings)
