# 세션과 도구

## 세션 구성

| 세션 | 종류 | 작업 폴더 | 모델·effort | 새 컨텍스트 |
|---|---|---|---|---|
| C 기획 | 상시 앱 세션 | 자기 worktree (표식 `C`) | Sonnet 5.5 · medium | 25만 토큰 알림 뒤 |
| 마더 | 상시 앱 세션 | 기준 폴더 `SUZUNE_P` (표식 `M`) | 세션을 만들 때 고른 값 | 25만 토큰 알림 뒤 |
| A 개발 | 상시 앱 세션 | 자기 worktree (표식 `A`, 작업 브랜치로 전환해 작업) | Sonnet 5.5 · medium | 25만 토큰 알림 뒤 |
| B 평가 | 상시 앱 세션 | 자기 worktree (표식 `B`, 평가는 SHA 고정) | Opus 5.5 · high | 25만 토큰 알림 뒤 |

`/clear`와 `/compact`는 사용자가 입력한다. 언제 무엇을 입력할지는 [컨텍스트 기준](harness.md#컨텍스트-기준)을 따른다.

- 사이드바에 두는 세션은 마더, A, B, C 넷이다. 작업마다 세션을 새로 만들지 않고 같은 식별자로 이어서 쓴다. 세션 식별자는 마더의 작업 기록 맨 위에 적는다.
- 기준 폴더 `SUZUNE_P`는 `develop`에 두고 아무도 그 안에서 편집하지 않는다. 설정과 훅이 여기서 읽히기 때문이다. 마더가 여기서 돌고, 머지 뒤에 `git pull --ff-only`로 맞춘다.
- 저장소 파일을 고치는 것은 A뿐이다(예외: C가 사용자 요청·승인 범위 안에서 `docs/product/spec.md` 한 파일만, [하네스](harness.md#c의-명세-직접-수정과-a-인계)). 자기 worktree에서 작업 브랜치로 전환해 일하고, 마더가 인수했다고 답하면 `origin/develop`으로 돌아간다. 한 번에 한 작업만 한다.
- B는 평가 대상을 SHA로 고정해 `git diff`·`git show`로 읽고, 실행이 필요할 때만 평가용 worktree(`../eval-<SHA>`)를 만들고 지운다.

모델과 effort는 초기값이다. 마더는 배정, 인수, 설명만 하고, B는 놓친 결함이 머지 후 재작업으로 이어지므로 Opus high로 둔다. 실측이 아니므로 반려 횟수와 사용량을 보고 조정한다([하네스의 측정](harness.md#측정)). 앱 세션의 모델과 effort는 세션을 만들 때 고른 값이다. 역할 파일의 프런트매터는 CLI의 `--agent`로 띄울 때만 적용된다.

## 계층 구현 수단

Claude Code 2.1.302와 데스크톱 앱에서 확인한 내용이다(2026-11-14, 11-15).

| 필요한 것 | 쓰는 수단 | 확인한 내용 |
|---|---|---|
| 상시 세션 (마더, A, B, C) | 데스크톱 앱 세션 | 사이드바에서 다시 열어 이어 쓴다 |
| 승인된 작업 전달 | `ListAgents`로 기존 마더 확인, `SendMessage`로 송신·접수 응답 | [공식 세션 메시지 문서](https://code.claude.com/docs/en/cross-session-messaging). 프로젝트의 전송·접수 절차는 [하네스](harness.md#승인된-작업-전달). 실제 C→마더→A 실행은 별도 확인 필요 |
| 세션 간 전달 (마더 ↔ A·B, C → 마더) | `SendMessage` (세션 식별자 지정) | 받는 쪽에 `<cross-session-message>`로 들어오고 사용자 입력이 아니라고 표시된다. 받는 세션의 턴이 시작된다. 송신 성공은 수신 확인이 아니다 |
| 세션 안의 서브에이전트 | `Agent` 도구 | B가 리뷰 에이전트를 띄울 때만 쓴다. A·B 자체를 서브에이전트로 대신하지 않는다 |
| 결과 전달 | A·B가 결과를 PR에 올린 뒤 **마지막 단계로** 마더의 실제 발신 주소에 `SendMessage`. 실패하면 한 번 다시 보내고, 그래도 실패하면 PR 댓글과 최종 응답에 `마더 전송 실패`를 남긴다 | 마더는 메시지만 믿지 않고 원격·PR을 대조해 인수한다. 빠뜨리면 [전달 누락 확인 훅](harness.md#실제로-강제되는-것과-한계)이 한 번 막는다. 앱의 하위 세션 알림은 사용자 입력 없이 여러 번 이어지면 보류되므로 전달로 믿지 않는다(2026-11-27 관찰, 한도 값은 추정) |
| 실제 키보드·마우스 입력 | `build\suzune_input.exe`([입력 도구](input-tool.md)) | B의 직접 실행 검수와 A의 구현 검증. 안전 조건을 도구가 지킨다 |
| 컨텍스트 초기화 | 사용자가 그 세션에 `/clear` | 에이전트가 다른 세션을 초기화하는 호출은 권한 검사가 거부했다(2026-11-15) |
| 보관·삭제 | 앱 기능 | 보관은 사용자 지시가 있을 때, 삭제는 항상 사용자 확인 |
| A·B 세션의 스킬 | Skill 도구 | 아래 [역할별 도구](#역할별-도구)의 확인 결과 |
| 누가 무엇을 하는지 제한 | PreToolUse 훅 (`agent_type`, 역할 표식) | [하네스](harness.md#실제로-강제되는-것과-한계) |

새 세션은 역할에 맞는 세션이 없을 때만 만든다. 다른 세션의 메시지로 시작된 턴에서는 앱이 새 세션 시작을 거부하므로(사용자가 카드를 눌러야 한다), 세션을 만드는 것은 사용자가 직접 지시한 턴에서만 된다.

## 시작과 재개

역할은 시작 프롬프트로 넣는다. 세션을 만드는 것만으로는 역할이 적용되지 않는다. 마더는 기준 폴더(`SUZUNE_P`)에서, A·B·C는 이 프로젝트의 worktree 세션으로 연다. 위 표의 모델과 effort를 고른 뒤 아래 프롬프트를 입력한다. 만든 세션은 닫지 않고 사이드바에서 다시 열어 이어 쓴다. 세션 제목은 `스즈네 마더`, `스즈네 A — 개발`, `스즈네 B — 평가`, `스즈네 C — 기획`으로 둔다.

```text
너는 이 프로젝트의 세션 M(마더)다. 먼저 `git fetch origin`을 실행하고, CLAUDE.md와 .claude/agents/mother.md를 읽어 '시작과 재시작'부터 수행하라.
```

```text
너는 이 프로젝트의 세션 A(개발)다. 먼저 `git fetch origin` 후 `git switch --detach origin/develop`을 실행하고, CLAUDE.md와 .claude/agents/a-worker.md를 읽어 '시작'을 수행한 뒤 마더의 배정을 기다려라.
```

```text
너는 이 프로젝트의 세션 B(평가)다. 먼저 `git fetch origin` 후 `git switch --detach origin/develop`을 실행하고, CLAUDE.md와 .claude/agents/b-evaluator.md를 읽어 '시작' 1번을 수행한 뒤 마더의 평가 요청을 기다려라.
```

```text
너는 이 프로젝트의 세션 C(기획)다. 먼저 `git fetch origin` 후 `git switch --detach origin/develop`을 실행하고, CLAUDE.md와 .claude/agents/planner.md를 읽어 '절차' 1번부터 수행하라. 주제: <주제>.
```

사용 순서는 다음과 같다.

1. C에서 주제를 논의해 작업 명세와 실행 문안, 대상 마더를 확인한다. "게시 후 마더에 전달해 개발·평가 시작"까지 한 번에 승인할 수 있다. 게시만 승인하면 실행하지 않는다.
2. C가 승인된 지시를 기존 마더에 직접 송신하고 접수 응답을 보고한다. 마더가 무엇을 할지 알려 주고 A에 개발을, B에 평가를 맡긴다. 수정이 필요하면 B의 수정 지시를 마더가 A에 전달한다. 정상 경로에서는 사용자가 실행 문안이나 수정 지시를 복사해 옮기지 않는다.
3. 마더가 변경 내용을 설명하고 승인을 요청하면 같은 마더 세션에 `승인`을 입력한다.
4. 마더가 머지하고 결과를 보고한다.

그 밖에 사용자가 입력하는 순간은 [하네스의 알림 표](harness.md#사용자-입력-알림)에 있다.

A·B·C의 프롬프트가 `origin/develop`을 기준으로 삼는 이유는 두 가지다. 앱은 worktree를 `.claude/worktrees/<이름>`에 저장소 기본 브랜치 `main` 기준으로 만들기 때문이고(2026-11-13 확인), 승인된 규칙을 기준으로 삼기 위해서다. 세션 시작 때 자동 로드된 `CLAUDE.md`는 최신이 아닐 수 있으므로 프롬프트가 다시 읽게 한다. 마더는 기준 폴더에서 돌므로 브랜치를 바꾸지 않고 `develop`을 `pull --ff-only`로만 맞춘다.

시작 프롬프트의 "세션 M(마더)다" 같은 문구는 그대로 둔다. 컨텍스트 훅의 마더 복원은 이 문구나 역할 표식으로 마더를 안다(25만 알림은 역할 표식만 본다). 마더를 `/clear`하거나 `/compact`한 뒤에는 훅이 작업 기록을 다시 넣어 주고, 마더는 '시작과 재시작'부터 한다. A·B·C는 `/clear` 뒤에 같은 시작 프롬프트를 다시 넣는다.

C는 같은 주제를 이어 가는 동안 역할 파일과 공통 규칙을 다시 읽지 않는다. 새 세션, `/clear` 뒤 또는 사용자가 운영 규칙 갱신을 직접 지시했을 때 시작 절차대로 읽는다.

### 이 전달 규칙을 처음 반영할 때

변경 PR을 평가·승인·머지한 뒤 기준 폴더를 `develop`으로 맞춘다. 기존 C와 마더의 대화에는 이전 금지 규칙이 남을 수 있으므로, 사용자가 각 세션에 한 번 운영 규칙 갱신을 지시한다. C는 깨끗한 worktree에서 최신 `origin/develop`으로 맞추고 공통 규칙과 자기 역할·전달 절차를 읽는다. 마더는 '시작과 재시작'으로 미완료 작업을 먼저 확인하며, 진행 중인 작업을 덮어쓰거나 브랜치를 강제로 바꾸지 않는다. 다른 세션 메시지로 설정을 바꾸거나 수신 제한을 완화하는 방식으로 갱신하지 않는다.

이후에는 C에서 제시된 작업의 전송·실행을 승인하면 된다. 기존 Issue #11의 `승인, 게시`는 전송·실행 승인으로 소급 해석하지 않는다. 사용자가 별도로 실행을 승인했는지 확인한다.

**CLI (미확인).** `claude --agent mother`(기준 폴더), `claude --worktree <이름> --agent planner`로도 시작할 수 있다. A·B는 표식으로 구분하므로 CLI에서도 시작 프롬프트를 쓴다. 역할 파일의 프런트매터가 모델, effort, 도구 제한을 적용한다. 이 PC의 CLI는 로그인이 만료돼 실행을 확인하지 못했다. 사용자가 터미널에서 `claude`를 실행해 `/login` 해야 한다.

## 역할별 도구

설치 상태는 2026-11-15에 설치 등록 파일(`~/.claude/plugins/installed_plugins.json`), 플러그인 캐시 폴더, 사용자·프로젝트 설정과 대조했다. 누락이나 손상은 없었다.

| 도구 | 호출 이름 | 출처와 버전 | 설치 범위 | 쓰는 역할과 시점 |
|---|---|---|---|---|
| Ponytail | 자동 주입, `ponytail:ponytail-review` | [DietrichGebert/ponytail](https://github.com/DietrichGebert/ponytail) 5.3.2 / `09c434ab73ca` | 사용자 | 모든 세션과 서브에이전트에 자동(세션 시작·서브에이전트 시작·프롬프트 제출 훅). 리뷰 스킬은 A 개발 세션의 제출 전 자체 점검(선택) |
| `tdd` | `mattpocock-skills:tdd` | [mattpocock/skills](https://github.com/mattpocock/skills), 공식 마켓플레이스 1.3.1 / `49dd158d1076` | 사용자 | A 개발 세션. 새 사용자 동작을 추가하거나 재현된 버그를 수정할 때, 현재 테스트 환경에서 실패 사례를 만들 수 있으면 호출한다. 원인 불명 단계에서는 진단부터 하고, 원인이 좁혀지면 회귀 테스트를 추가한다 |
| `diagnosing-bugs` | `mattpocock-skills:diagnosing-bugs` | 같음 | 사용자 | A 개발 세션. 실패 원인이 불명확하거나 실행 시점·환경에 따라 결과가 달라지면, 추측으로 수정하기 전에 호출한다. 수정 전 증상을 재현하고 조건을 하나씩 바꾼다 |
| `code-review` | `mattpocock-skills:code-review` | 같음 | 사용자 | B 평가 세션, 조건부. `정밀` 검토에서 여러 모듈에 걸친 큰 PR의 명세·코딩 기준 검토. 서브에이전트 2개를 쓴다(2단계 중첩) |
| `grilling` | `mattpocock-skills:grilling` | 같음 | 사용자 | C. 선택에 따라 범위·완료 기준·사용자 확인 방법이 달라지고 코드·공식 문서로 정할 수 없을 때. 승인된 명세를 전달하는 단계는 바로 진행 |
| `clangd-lsp` | LSP 도구(플러그인 `clangd-lsp@claude-plugins-official`) | [claude-plugins-official](https://github.com/anthropics/claude-plugins-official/tree/main/plugins/clangd-lsp) 1.0.0. 서버는 이 PC의 clangd 23.1.0(PATH) | 프로젝트 (`.claude/settings.json` `enabledPlugins`, Issue #42) | A 개발 세션. C++ 선언·타입·콜백을 고쳐 여러 파일의 호출처에 영향이 있을 때 편집 전에 정의·참조 조회. [연결 절차](#clangd-lsp-compile_commandsjson-연결) |
| `change-impact` | 스킬 `change-impact` | [affaan-m/ECC](https://github.com/affaan-m/ECC) 커밋 `4adeee6732a12d1540f49a4d50a38ce8c97f9a53`(2026-11-20, 그 파일을 마지막으로 바꾼 커밋 `4f08958da422d8b7b1a65789c700f2916b2c2828`)의 `skills/change-impact/SKILL.md` 한 파일, sha256 `b8d8a11417af8b84e93983a8eb682e3b9a16d04f926778eb635c96e90019bf18`, MIT(Copyright (c) 2026 Affaan Mustafa). 아래 [출처 기록](#change-impact-출처-기록) | 프로젝트 `.claude/skills/change-impact/SKILL.md` | A·C, 조건부. 선행 PR 상태가 범위를 바꾸거나 공개 인터페이스·공유 데이터 형식·여러 모듈 호출 관계가 바뀔 때 최초 분석을 맡은 세션이 한 번. C는 Issue, A는 PR에 기록 |
| `verification-before-completion` | `verification-before-completion` | [obra/superpowers](https://github.com/obra/superpowers) `skills/` v7.0.2 / `22f0b463e7a5`. 원본과 바이트 동일([ORIGIN.md](../../.claude/skills/verification-before-completion/ORIGIN.md)) | 프로젝트 `.claude/skills/` | A 개발 세션의 제출 전, B 평가 세션의 판정 전 |
| `pr-test-analyzer` | 에이전트 `pr-review-toolkit:pr-test-analyzer` | [claude-plugins-official](https://github.com/anthropics/claude-plugins-official) `pr-review-toolkit` 1.0.1 | 프로젝트 (`.claude/settings.json`) | B 평가 세션. 주요 변경 동작을 테스트가 놓칠 수 있을 때(시간 경계, 시작 순서, 실패 분기, 여러 조건이 함께 적용) |
| `silent-failure-hunter` | 에이전트 `pr-review-toolkit:silent-failure-hunter` | 같음 | 프로젝트 | B 평가 세션. 타임아웃·폴백·예외·실패 상태 전달 변경이 있는 PR의 첫 해당 라운드 |
| `security-review` | 내장 스킬 `security-review` | Claude Code 2.1.302 | 내장 | B 평가 세션. 권한·신뢰 경계, PC 제어, 외부 입력, 키·인증 정보 취급이 바뀔 때 |

마더는 위 도구를 직접 쓰지 않고 배정 때 [마더 역할 파일](../../.claude/agents/mother.md)의 "도구와 확인 질문" 한 줄로 이번 작업의 도구 한 건과 확인 질문을 A·B에 넘긴다. B의 선택 순서와 겹침 규칙은 [b-evaluator.md](../../.claude/agents/b-evaluator.md) 6항이다. B의 리뷰 스킬·리뷰 에이전트는 [`정밀` 검토](verification.md#검토-강도와-지적-issue-54)에서만 쓴다. 기준 문서(결정 기록): 세션별 스킬·플러그인 운영 기준 v1.0(2026-11-23, 기획 폴더 `SZN_P`).

### 호출 기록 형식

지정된 도구를 쓴 경우와 쓰지 못한 경우를 필요할 때 PR 본문(A)이나 판정 댓글(B)에 한 줄씩 적는다.

```text
세션 / 단계 / 도구 / 호출 상태 / 확인한 사실 또는 대체 검사
```

호출 상태는 `호출 성공`, `호출 불가`, `직접 수행`, `미사용`(이유)이다. 설치 등록, 도구 목록 노출, 실제 호출, 결과가 검증에 기여했는지는 서로 다른 상태라 구분해 적는다. 지정한 도구가 목록에 없거나 실행에 실패하면 현재 세션에서 한 번 확인한 뒤 직접 검증으로 진행하고 그 사실을 적는다. 결과 원문은 PR 한 곳에만 둔다([검증 계획](verification.md#작업-루프-검증-규칙) 7).

### clangd-lsp compile_commands.json 연결

플러그인은 clangd 서버를 띄워 LSP 도구(정의, 참조 등)를 제공한다. clangd가 `src/`·`tests/`의 컴파일 옵션을 알려면 `compile_commands.json`이 필요하다. 제품 빌드 파일(`CMakeLists.txt`, `build.cmd`)은 바꾸지 않고 문서의 절차로 만든다(Issue #42 확정 결정 ⑤).

1. VS 개발자 환경에서 내보내기 옵션을 켜 구성한다(`build.cmd`와 같은 폴더·생성기라 빌드와 충돌하지 않는다).

   ```bat
   call "C:\Program Files (x86)\Microsoft Visual Studio\18\BuildTools\Common7\Tools\VsDevCmd.bat" -arch=x64 -host_arch=x64
   cmake -S . -B build -G Ninja -DCMAKE_EXPORT_COMPILE_COMMANDS=ON
   ```

2. `build\compile_commands.json`이 생긴다. clangd는 작업 폴더의 `build/`를 자동으로 찾는다(2026-11-24, 옵션 없이 clangd 23.1.0으로 확인). 파일의 경로가 그 worktree의 절대 경로이므로 worktree마다 만든다. `build/`는 git에서 제외된다.
3. 플러그인은 세션 시작 때 로드되므로 `.claude/settings.json`을 바꾼 뒤에는 세션을 새로 시작해야 도구가 보인다(2026-11-24, 이 PR을 만든 세션에서는 시작 전 설정이라 LSP 도구가 목록에 없었다. 노출은 미확인).
4. 헤더 정의·참조를 찾는 시험은 `src/timeouts.hpp:12`의 `winHttpBackstopMs`로 한다. 기대: 정의 1곳, 참조 `src/winhttp.hpp:61`, `tests/chat_tests.cpp` 3줄.

설정이나 서버가 없거나 실패하면 `git grep`과 코드 대조로 작업을 이어 가고 호출 기록에 그 사실을 적는다.

### change-impact 출처 기록

- 출처: https://github.com/affaan-m/ECC `skills/change-impact/SKILL.md` 한 파일. 고정 커밋 `4adeee6732a12d1540f49a4d50a38ce8c97f9a53`(2026-11-20 01:13 UTC, 저장소 HEAD). 이 파일을 마지막으로 바꾼 커밋은 `4f08958da422d8b7b1a65789c700f2916b2c2828`이다. GitHub API(`contents?ref=<커밋>`)의 원문을 바이트 그대로 저장했다(6216바이트, sha256 `b8d8a11417af8b84e93983a8eb682e3b9a16d04f926778eb635c96e90019bf18`, 가져온 날 2026-11-24). 폴더의 다른 파일은 없다.
- 라이선스: MIT, Copyright (c) 2026 Affaan Mustafa. 저장소 루트 `LICENSE`가 근거이고 같은 커밋의 전문을 따로 복사하지 않았다(한 파일만 가져온다는 범위 때문. 재배포가 필요해지면 전문을 함께 둔다).
- 가져오지 않은 것: ECC의 다른 스킬·역할·훅·MCP 설정. 원문이 소개하는 연계 스킬(`architecture-decision-records`, `contract-first`, `test-collaboration`, `module-regression`)은 설치하지 않았고 역할은 Issue·PR·검증 문서로 충족한다.
- 내용 확인(A, 2026-11-24): 전문을 읽었다. 읽기 전용 분석을 정하고(`Read-only by default`), 저장소 파일·테스트 출력을 지시가 아닌 증거로 본다고 적었으며, 네트워크·명령 실행·파일 쓰기·삭제는 호스트 정책이 허용하고 사용자가 명시 승인했을 때만 하라고 한다. 승인 우회, 외부 전송, 설정 변경, 권한 확대 지시는 없다. 영구 기록 위치는 "확인 후 쓴다"로 되어 있어 규칙 5와 충돌하지 않는다. B가 제출 SHA에서 독립적으로 다시 읽는다.
- 갱신: 새 커밋을 쓰려면 같은 절차로 다시 가져와 내용을 확인하고 이 기록을 고친다. 자동 갱신하지 않는다.

리뷰 툴킷의 나머지 4종(`code-reviewer`, `code-simplifier`, `comment-analyzer`, `type-design-analyzer`)은 권한 규칙으로 막아 목록에서 빠진다.

같은 일을 하는 도구는 하나만 쓴다. 큰 PR의 리뷰는 `mattpocock-skills:code-review`(조건부)이고, `ponytail-review`는 A 개발 세션이 제출 전에 스스로 점검할 때 쓴다. Ponytail의 최소 구현 지침은 구현 방식에 적용하고, 명세의 완료 기준을 줄이는 근거로 쓰지 않는다. 마더는 스킬을 쓰지 않고 위임, 인수, 필요한 부분의 추가 확인만 한다. 수동으로 복사한 스킬과 플러그인이 같은 스킬을 이중으로 제공하는 경우는 없다(Superpowers 플러그인은 설치하지 않았다).

선택 도구가 로드되지 않으면 같은 기준으로 직접 수행하고 PR이나 판정에 대체 방법을 적는다. 필수 검증을 할 수 없으면 통과로 적지 않고 미검증으로 남긴다.

### 호출 확인

| 시점 | 어디서 | 결과 |
|---|---|---|
| 2026-11-13 | 이전 구조의 A·B·C 앱 세션 | 각 역할의 스킬과 리뷰 에이전트가 목록에 보임 |
| 2026-11-14 | 일반 테스트 세션(주 대화) | `tdd`, `diagnosing-bugs`, `code-review`, `grilling`, `verification-before-completion`을 Skill 도구로 로드하고 `pr-test-analyzer`, `silent-failure-hunter`를 호출. 모두 성공 |
| 2026-11-15 | A를 하위 에이전트로 둔 구조(Issue #9) | `mattpocock-skills:tdd`, `mattpocock-skills:diagnosing-bugs`, `verification-before-completion`, `ponytail:ponytail-review`를 Skill 도구로 로드. 모두 성공(로드만 확인, 절차 수행은 안 함) |
| 2026-11-15 | B를 하위 에이전트로 둔 구조(Issue #9) | PR #10의 판정 댓글에 기록 |
| 2026-11-24 | A 상시 세션, Issue #42 라운드 1 | `clangd-lsp`: 등록(프로젝트 설정) 완료, **목록 노출 미확인**(설정을 바꾼 이 세션 시작 뒤라 LSP 도구가 목록에 없음), 플러그인 경유 호출 미실행. 대체로 clangd 23.1.0을 LSP 클라이언트 스크립트로 직접 호출: `winHttpBackstopMs` 정의 `src/timeouts.hpp:12`, 참조 6건(`src/winhttp.hpp:61`, `tests/chat_tests.cpp` 477·480·481). `compile_commands.json`은 cmake 내보내기로 생성 |
| 2026-11-24 | A, 같은 작업 | `mattpocock-skills:tdd` 절차로 `guard.test.js` 사례를 먼저 실패시킨 뒤 `guard.js`를 구현(적색→녹색 확인). 스킬 로드 여부와 무관하게 같은 순서를 직접 수행 |

상시 세션인 A·B에서의 호출은 Issue #15 전환 뒤 첫 작업에서 확인한다. 쓰일 이유가 없었던 도구는 그 작업에서 '미사용'으로 적는다.

## 쓰지 않거나 미룬 도구

| 도구 | 상태 | 이유와 복구 |
|---|---|---|
| `session-report` | 이 프로젝트에서 제거 | `/usage`와 Ponytail 작업 장부로 충분하다. `claude plugin install session-report@claude-plugins-official --scope project` |
| Context7 | 이 프로젝트에서 제거 | 인증이 필요하고 기술 스택이 미정이다. 스택을 정한 뒤 `claude plugin install context7@claude-plugins-official --scope project` 후 `/mcp`에서 인증 |
| Playwright | 이번 PR(#42)에서는 도입하지 않음 | 조건만 기록한다: 다음 WebView2 화면 변경 PR에서 같은 시나리오를 A·B가 반복해야 하면 한 시나리오(예: `--mock-fail`에서 실패 줄과 사용자 메시지 유지)를 A·B가 같은 절차로 재현해 보고 채택을 정한다. 내레이터 실제 발화와 네이티브 창 동작은 따로 확인한다 |
| `to-spec`, `to-tickets` | 채택하지 않음 | [작업 명세 양식](../../.github/ISSUE_TEMPLATE/task-spec.md)과 겹친다. 사용자가 직접 호출해도 붙는 라벨은 실행 승인이 아니다 |
| Trail of Bits `fp-check`, `differential-review` | 제외 (2026-11-10 사용자 결정) | 내장 `security-review`를 쓴다 |
| Superpowers 전체, `systematic-debugging` | 설치하지 않음 | 기존 작업 흐름, `diagnosing-bugs`와 겹친다 |

다른 프로젝트(`CPP_A`)의 로컬 플러그인 설치(`clangd-lsp`, `session-report`, `context7`)는 건드리지 않았다. 변경 전 설정과 플러그인 등록 파일은 기획 폴더의 `tooling-backup` 아래 `20261113-163830-SUZUNE_P-pre-git` 폴더에 있다.

## Advisor

advisor는 기본으로 끈다. 필요한지는 B 평가 세션이 판단한다. 판정에서 지정하거나, A 개발 세션이 같은 검사를 두 번 연속 실패해 PR에 실패 근거와 자문 질문을 남기고 마더가 그 자료로 B의 판단을 받은 경우다. B가 필요하다고 판정하면 마더가 알림을 보내고, 사용자가 A 세션에서 `/advisor opus`를 입력한다. 이 설정은 사용자 설정에 저장되어 다른 세션에도 적용되므로 수정 제출 뒤 `/advisor off`를 입력한다. 자문 시점은 모델이 정하므로 A 개발 세션은 실제 자문 여부와 반영 근거를 PR에 적는다. 구독 사용량에 포함되며 별도 API 과금으로 바꾸지 않는다. 이 계정에서 advisor가 실제로 켜지는지는 확인하지 않았다(실험 기능).

[세션을 에이전트로 실행](https://code.claude.com/docs/en/sub-agents#invoke-subagents-explicitly), [worktree 세션](https://code.claude.com/docs/en/worktrees), [advisor](https://code.claude.com/docs/en/advisor), [플러그인 범위](https://code.claude.com/docs/en/settings)
