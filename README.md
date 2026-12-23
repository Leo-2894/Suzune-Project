# Suzune

Windows에서 한국어로 대화하고 일본어로 답변을 들려주는 2D 캐릭터형 AI 비서다. 초기 개발은 대화·페르소나·더빙을 먼저 검증하고, 현재 화면 이해와 PC 작업을 지원 범위별로 확장한다.

## 현재 상태 (2026-11-15)

- 개발 환경(역할, 하네스, 브랜치 규칙, 도구)을 구축했다. 제품 코드는 아직 없다.
- 기술 스택은 미정이다. 첫 제품 PR 전에 정한다([첫 작업 제안](docs/operations/first-task.md)).
- CI와 GitHub 브랜치 보호는 없다. 대신하는 로컬 장치와 한계는 [하네스](docs/operations/harness.md)에 있다.

## 시작 방법

1. 기획은 세션 C에서 한다. C가 작업 명세 Issue와 마더 실행 지시, 대상 마더를 보여 주고 사용자가 게시·전송·실행을 승인한다. 게시만 승인했다면 실행하지 않는다.
2. C가 실행 지시를 기존 마더에 직접 전송하고 접수 결과를 알려 준다. 마더가 A 개발 세션에 배정하고, A가 작업 브랜치에서 구현·검증하고 PR을 연다.
3. 마더가 B 평가 세션에 평가를 요청한다. B가 제출 커밋을 독립 평가하고 판정을 PR 댓글로 남긴다. 수정이 필요하면 B의 수정 지시를 마더가 A에 전달한다.
4. PASS면 마더가 변경 내용을 설명하고 승인을 요청한다. 사용자가 마더 세션에 `승인`을 입력하면 마더가 머지한다.

세션을 여는 방법과 기존 세션의 규칙 갱신은 [세션과 도구](docs/operations/session-tools.md)에 있다. 전송·접수와 미응답 처리는 [하네스](docs/operations/harness.md#승인된-작업-전달)를 따른다. 실제 세션 간 실행 확인은 [검증 항목](docs/operations/verification.md#세션-전달-실행-확인)에 따라 별도로 수행한다.

## 설치해서 쓰기

개발 도구가 없는 PC 에는 [설치 프로그램](docs/operations/installer.md)으로 설치한다.

## 문서

| 문서 | 읽을 때 |
|---|---|
| [기초 인격 생성 단계·평가 도구](docs/operations/persona-generation.md) | 캐릭터 자동 생성의 5단계, 교차 검증, 평가 도구 실행과 결과 읽는 법을 확인할 때 |
| [보정 대화](docs/operations/calibration.md) | 추가한 캐릭터의 답을 채점해 인격 파일을 다시 쓸 때, 백업·되돌리기, 회차당 호출 수를 확인할 때 |
| [캐릭터](docs/operations/characters.md) | 캐릭터를 추가(자동 생성·손으로)하거나 바꿀 때, 더빙 설정, 캐릭터별 기억 위치, 스즈네 수작업 기준본 위치, 공통 경계를 확인할 때 |
| [대화 기억](docs/operations/memory.md) | 무엇을 기억하는지, `/mem`, 기억 파일 위치와 삭제, 한계를 확인할 때 |
| [일본어 더빙](docs/operations/dubbing.md) | 음성 런타임 설정, `/dubOn`·`/dubOff`, 실패 문구를 확인할 때 |
| [대화에 함께 보내는 PC 상태](docs/operations/pc-state.md) | 어떤 PC 수치가 모델 회사로 나가는지, 못 하는 일을 어떻게 말하는지 확인할 때 |
| [ChatGPT 연결 확인](docs/operations/chatgpt-probe.md) | ChatGPT 구독 사용 권한으로 응답을 받을 수 있는지 확인 도구를 실행·해제할 때 |
| [ChatGPT 공급자 연결](docs/operations/chatgpt-connect.md) | 연결 화면에서 공급자·모델을 고르고, ChatGPT 로그인·해제, 저장 파일 정리, Ollama 로 되돌리기를 할 때 |
| [인격 비교 확인](docs/operations/persona-compare.md) | Ollama와 ChatGPT에 같은 인격·입력을 보내 답을 비교하고 점수를 기록할 때 |
| [공통 규칙](CLAUDE.md) | 모든 세션에 자동 로드된다 |
| [마더](.claude/agents/mother.md) | 작업 접수, 위임, 설명, 승인 접수, 머지를 맡을 때 |
| [A 개발 세션](.claude/agents/a-worker.md) | 구현·검증·PR 제출 |
| [B 평가 세션](.claude/agents/b-evaluator.md) | 제출 커밋 독립 평가와 판정 |
| [C 기획 역할](.claude/agents/planner.md) | 그릴링과 작업 명세 작성을 맡을 때 |
| [제품 명세](docs/product/spec.md) | 기능 범위, 합격 기준, 미결정 사항을 확인할 때 |
| [하네스](docs/operations/harness.md) | 작업 루프, 실제로 강제되는 장치, 컨텍스트 기준을 확인할 때 |
| [브랜치 운영](docs/operations/branches.md) | 작업 브랜치를 만들고 PR 대상을 정하거나 머지 후 정리할 때 |
| [세션과 도구](docs/operations/session-tools.md) | 세션 시작·재개 방법과 도구 호출 시점을 확인할 때 |
| [검증 계획](docs/operations/verification.md) | 검사 명령과 증거를 정할 때 |
| [첫 작업 제안](docs/operations/first-task.md) | 기술 스택과 첫 제품 PR을 논의할 때 |

양식은 [작업 명세](.github/ISSUE_TEMPLATE/task-spec.md)(Issue), [PR](.github/pull_request_template.md)(제출과 평가 요청), [B 판정](docs/templates/review-decision.md)(PR 댓글), [인수 양식](docs/templates/handoff.md)다.
