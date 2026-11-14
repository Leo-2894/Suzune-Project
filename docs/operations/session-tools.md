# 세션과 도구

## 세션 구성

| 세션 | 작업 폴더 | 모델·effort | 새 컨텍스트 |
|---|---|---|---|
| A 개발 | 기준 폴더 `SUZUNE_P` (작업 브랜치를 여기서 전환) | Sonnet 5.5 · medium | 새 작업마다 |
| B 평가 | 자기 worktree (`origin/develop`에 맞춰 둠) | Opus 5.5 · high | 라운드마다 |
| C 기획 | 자기 worktree (`origin/develop`에 맞춰 둠) | Sonnet 5.5 · medium | 주제마다 |

파일을 고치는 세션은 A뿐이고 A만 기준 폴더에서 브랜치를 바꾼다. B와 C는 자기 worktree에 있어 A의 브랜치 전환과 충돌하지 않는다. B는 평가 대상을 SHA로 고정해 `git diff`·`git show`로 읽고, 실행이 필요할 때만 평가용 worktree를 따로 만든다([reviewer.md](../../.claude/agents/reviewer.md)).

모델과 effort는 2026-11-13에 정한 초기값이다. A·C는 반복 작업이 많아 Sonnet medium으로 시작한다. B는 읽는 양이 적고 놓친 결함이 머지 후 재작업으로 이어지므로 Opus high로 둔다. 실측이 아니므로 반려 횟수와 사용량을 보고 조정한다([하네스의 측정](harness.md#측정)).

## 시작과 재개

역할은 시작 프롬프트로 넣는다. 세션을 만드는 것만으로는 역할이 적용되지 않는다.

**Claude 데스크톱 앱 (이 프로젝트의 기본 경로).** 이 프로젝트 폴더에서 새 세션을 열고 위 표의 모델과 effort를 고른다. B와 C는 worktree 세션으로 연다. 그다음 아래 프롬프트를 입력한다. 만든 세션은 사이드바에서 다시 열어 이어 쓴다. 세션 식별자와 초기화 결과는 저장소가 아니라 로컬 운영 기록(기획 폴더)에 둔다.

앱의 worktree 세션은 설정, 훅, 스킬을 기준 폴더에서 읽고 `CLAUDE.md`는 자기 worktree에서 읽는다([공식 문서](https://code.claude.com/docs/en/worktrees#what-worktrees-share-with-the-main-checkout)). 그래서 프로젝트 범위 플러그인과 훅은 worktree마다 다시 설치하지 않는다.

```text
너는 이 프로젝트의 세션 A(개발)다. .claude/agents/developer.md를 읽고 그 역할로 일한다. 책임, 권한, 완료 조건, 인수인계를 5줄 이내로 재진술하고 현재 브랜치 상태를 한 줄로 보고한 뒤 실행 지시를 기다려라.
```

```text
너는 이 프로젝트의 세션 B(평가)다. 먼저 `git fetch origin` 후 `git switch --detach origin/develop`을 실행하고, CLAUDE.md와 .claude/agents/reviewer.md를 읽어 '시작' 절차부터 수행하라. 평가 대상: PR #<번호>, 라운드 <N>.
```

```text
너는 이 프로젝트의 세션 C(기획)다. 먼저 `git fetch origin` 후 `git switch --detach origin/develop`을 실행하고, CLAUDE.md와 .claude/agents/planner.md를 읽어 '절차' 1번부터 수행하라. 주제: <주제>.
```

B와 C의 프롬프트가 `origin/develop`으로 먼저 맞추는 이유는 두 가지다. 앱은 worktree를 `.claude/worktrees/<이름>`에 저장소 기본 브랜치 `main` 기준으로 만들기 때문이고(2026-11-13 확인, `main`에는 역할 파일이 없거나 오래됐을 수 있다), 승인된 규칙을 기준으로 삼기 위해서다. 이 경우 세션 시작 때 자동 로드된 `CLAUDE.md`는 최신이 아닐 수 있으므로 프롬프트가 다시 읽게 한다.

B의 새 라운드는 기존 B 세션에서 `/clear`를 입력한 뒤 위 프롬프트를 다시 넣는다. worktree와 모델 설정은 유지된다.

시작 프롬프트의 "세션 A(개발)다", "세션 B(평가)다" 문구는 그대로 둔다. 컨텍스트 훅이 이 문구로 세션의 역할을 등록하고, 복구 기록이 있으면 함께 넣어 준다. 그래서 `/clear` 뒤의 복구도 같은 프롬프트를 다시 넣는 것으로 끝난다. C는 등록되더라도 자동 관리 대상이 아니다([하네스](harness.md#컨텍스트-기준)).

**CLI (미확인).** `claude --agent developer`, `claude --worktree b-review --agent reviewer`, `claude --worktree c-plan --agent planner`로 시작할 수 있다. 역할 파일의 프런트매터가 모델, effort, 도구 제한을 적용한다. 공식 문서상 이 방식은 역할 파일 본문이 기본 시스템 프롬프트를 대체한다. 2026-11-13에는 CLI 로그인이 만료되어 실행을 확인하지 못했다. 쓰려면 먼저 터미널에서 `claude`를 실행해 `/login`한다.

## 역할별 도구

| 도구 | 출처 | 버전·커밋 | 범위 | 세션과 호출 조건 | 확인 상태 (2026-11-13, Claude Code 2.1.302) |
|---|---|---|---|---|---|
| Ponytail | [DietrichGebert/ponytail](https://github.com/DietrichGebert/ponytail) | 5.3.2 / `09c434ab73ca` | 사용자 | 모든 세션에 자동 (세션 시작·서브에이전트 시작·프롬프트 제출 훅) | 세션 시작 시 규칙이 주입되는 것을 확인 |
| `tdd`, `diagnosing-bugs` | [mattpocock/skills](https://github.com/mattpocock/skills), 공식 마켓플레이스 | 1.3.1 / `49dd158d1076` | 사용자 | A. 중요한 로직의 테스트, 재현이 필요한 버그 | 스킬 목록에 표시. 호출은 미확인 |
| `code-review` | 같은 플러그인 | 같음 | 사용자 | B. 실질 기능 변경의 명세·기준 대조. 서브에이전트 2개를 쓴다 | 목록에 표시(`mattpocock-skills:` 접두사). 호출은 미확인 |
| `grilling` | 같은 플러그인 | 같음 | 사용자 | C. 설계 질문이 많은 주제 | 목록에 표시. 호출은 미확인 |
| `verification-before-completion` | [obra/superpowers](https://github.com/obra/superpowers) `skills/` | v7.0.2 / `22f0b463e7a5` | 프로젝트 `.claude/skills/` | A 제출 전, B 판정 전 | 목록에 표시. 원본과 바이트 동일([ORIGIN.md](../../.claude/skills/verification-before-completion/ORIGIN.md)) |
| `pr-test-analyzer`, `silent-failure-hunter` | [claude-plugins-official](https://github.com/anthropics/claude-plugins-official) `pr-review-toolkit` | 1.0.1 | 프로젝트 (`.claude/settings.json`) | B. 테스트 공백, 오류 처리 변경 | 설치·활성 확인. 나머지 4종은 권한 규칙으로 차단되어 목록에서 빠지는 것을 확인. 호출은 미확인 |
| `security-review`, `code-review` (내장) | Claude Code | 2.1.302 | 내장 | B. PC 제어·권한·외부 입력 변경 | 목록에 표시 |

2026-11-13에 A·B·C 세션을 열어 각 역할의 스킬과 리뷰 에이전트가 목록에 보이는 것을 확인했다. 2026-11-14에 테스트 세션에서 `tdd`, `diagnosing-bugs`, `code-review`, `grilling`, `verification-before-completion`을 Skill 도구로 로드하고 `pr-test-analyzer`, `silent-failure-hunter`를 실제로 호출했다. 모두 성공했고 플러그인 캐시 폴더 권한 오류는 나오지 않았다. 스킬의 절차 전체를 끝까지 수행하는 것은 첫 제품 PR에서 확인한다. 아래 표의 '호출은 미확인'은 이 문단으로 대체한다.

같은 일을 하는 도구는 하나만 쓴다. B의 리뷰는 `mattpocock-skills:code-review`이고, `ponytail-review`는 A가 제출 전에 스스로 점검할 때 쓴다. Ponytail의 최소 구현 지침은 A의 구현 방식에 적용한다. 명세의 완료 기준을 줄이는 근거로 쓰지 않는다. 수동으로 복사한 스킬과 플러그인이 같은 스킬을 이중으로 제공하는 경우는 없다(Superpowers 플러그인은 설치하지 않았다).

## 쓰지 않거나 미룬 도구

| 도구 | 상태 | 이유와 복구 |
|---|---|---|
| `session-report` | 이 프로젝트에서 제거 | `/usage`와 Ponytail 작업 장부로 충분하다. `claude plugin install session-report@claude-plugins-official --scope project` |
| Context7 | 이 프로젝트에서 제거 | 인증이 필요하고 기술 스택이 미정이다. 스택을 정한 뒤 `claude plugin install context7@claude-plugins-official --scope project` 후 `/mcp`에서 인증 |
| `clangd-lsp` | 설치하지 않음 | 스택이 C/C++로 정해지면 설치 |
| `to-spec`, `to-tickets` | 채택하지 않음 | [작업 명세 양식](../../.github/ISSUE_TEMPLATE/task-spec.md)과 겹친다. 사용자가 직접 호출해도 붙는 라벨은 실행 승인이 아니다 |
| Trail of Bits `fp-check`, `differential-review` | 제외 (2026-11-10 사용자 결정) | 내장 `security-review`를 쓴다 |
| Superpowers 전체, `systematic-debugging` | 설치하지 않음 | 기존 A/B/C 흐름, `diagnosing-bugs`와 겹친다 |

다른 프로젝트(`CPP_A`)의 로컬 플러그인 설치는 건드리지 않았다. 변경 전 설정과 플러그인 등록 파일은 기획 폴더의 `tooling-backup\20261113-163830-SUZUNE_P-pre-git\`에 있다.

## Advisor

A의 advisor는 기본으로 끈다. 쓸지는 B가 판단한다. B가 반려에서 지정하거나, A가 같은 검사를 두 번 연속 실패해 PR에 실패 보고를 남기고 사용자가 B에 판단을 요청한 경우다. B가 필요하다고 적으면 알림을 보내고, 사용자가 A 세션에서 `/advisor opus`를 입력한다. 이 설정은 사용자 설정에 저장되어 다른 세션에도 적용되므로 수정 제출 뒤 `/advisor off`를 입력한다. 자문 시점은 모델이 정하므로 A는 실제 자문 여부와 반영 근거를 PR에 적는다. 구독 사용량에 포함되며 별도 API 과금으로 바꾸지 않는다. 이 계정에서 advisor가 실제로 켜지는지는 확인하지 않았다(실험 기능).

[세션을 에이전트로 실행](https://code.claude.com/docs/en/sub-agents#invoke-subagents-explicitly), [worktree 세션](https://code.claude.com/docs/en/worktrees), [advisor](https://code.claude.com/docs/en/advisor), [플러그인 범위](https://code.claude.com/docs/en/settings)
