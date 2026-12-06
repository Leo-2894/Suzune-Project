# ChatGPT 연결 가능 확인 도구 (Issue #66)

개인이 로컬에서 쓰는 이 프로젝트가 **ChatGPT 구독 사용 권한으로 응답을 받을 수 있는지** 한 번 확인한다. 성공이든 거절이든 사유가 나오면 확인이 끝난 것이다. 제품(`suzune.exe`)과 분리돼 있고 제품 빌드와 실행에 들어가지 않는다. 제품의 ChatGPT 연결은 [ChatGPT 공급자 연결](chatgpt-connect.md)에 있고, 등록 정보를 이 도구와 따로 저장한다.

## 실행 전

- **실제 계정 확인은 사용자만 한다.** Issue #66의 규칙 8 예외 승인이 그 Issue에 기록돼 있어야 한다. 기록이 없으면 실행하지 않는다.
- 저장소의 제출 커밋 폴더와 Node.js(24로 확인)가 필요하다. 패키지 설치는 없다.
- 공식 문서는 요금제 사용 대상을 자격이 있는 ChatGPT Plus·Pro 사용자로 적는다. 다른 요금제면 거절될 수 있다.
- 구독 한도가 얼마나 줄어드는지, 이 호출의 대화가 학습에 쓰이는지는 확인되지 않았다. 계정의 데이터 설정을 먼저 확인하기를 권한다.

## 실행

저장소 폴더의 PowerShell에서 실행한다.

```powershell
node tools/chatgpt-probe/probe.js
```

모델 목록의 첫 모델을 쓴다. 다른 모델은 이전 실행에서 본 이름으로 고른다.

```powershell
node tools/chatgpt-probe/probe.js --model=<모델 이름>
```

1. 브라우저가 열린다. 안 열리면 콘솔에 나온 `http://127.0.0.1:…/start/…` 주소를 직접 연다.
2. 로그인하고 권한 화면을 읽은 뒤 허용한다. 원하지 않으면 취소해도 된다(결과는 "거절"). 앱 이름은 `Suzune`으로 제안되며 허용 화면에서 바꿀 수 있다.
3. 브라우저에 "확인 도구가 응답을 받았어"가 보이면 창을 닫고 콘솔을 본다. 브라우저 응답은 5분까지 기다린다.
4. 응답이 오면 두 번째 답(스즈네 인격)의 말투를 한 줄로 평가한다.
5. 아래 [연결 해제](#연결-해제)를 한다.

## 하는 일

| 순서 | 단계 | 요청 |
|---|---|---|
| 1 | 로그인·허용 | 브라우저에서 동적 등록(`dynamic_agent_client`), PKCE(S256), `state`·`nonce`, `127.0.0.1` 콜백 |
| 2 | 토큰 교환 | 토큰 주소에 1회 |
| 3 | ID 토큰 확인 | 공개 키를 받아 서명·발급자·대상·만료·`nonce` 확인 |
| 4 | 권한 범위 | 응답의 범위에 `chatgpt.tokens.use.direct`가 없으면 멈춤 |
| 5 | 모델 목록 | API 요청 1회 |
| 6 | 응답 ① | API 요청 1회. 고정 시험 문장, `store:false`, streaming |
| 7 | 응답 ② | API 요청 1회. 같은 문장에 `docs/reference/suzune-persona.txt`(수작업 기준본, Issue #79에서 `personas/suzune.txt`에서 옮김) 파일 내용 전체를 `instructions`로 |

한 번 실행의 API 요청은 많아야 3회(응답 2회)다. 로그인·토큰·공개 키 요청은 세지 않는다. 재시도하지 않고 첫 실패에서 멈춘다. `response.completed`를 받아야 응답 성공이다. 도구는 실행 사이의 합계를 세지 않으므로, 다시 실행할 때는 콘솔에 나온 횟수의 합이 승인 범위를 넘지 않게 한다.

## 결과 읽기

마지막 줄들에 `결과: 성공` 또는 `결과: 실패 · 단계 · HTTP 상태 · 오류 코드`, `사유`, 실제 요청 횟수가 나온다. 종료 코드는 성공 0, 실패 1, 실행 인자 오류 2다.

| 사유 표시 | 뜻 |
|---|---|
| `access_denied` | 브라우저에서 허용하지 않음 |
| `scope_missing` | 로그인은 됐지만 ChatGPT 요금제 사용 권한을 받지 못함 |
| `http_error` + `subscription_sharing_user_not_eligible` 또는 HTTP 403 | 대상 아님·정책 거절 |
| `http_error`·`response_failed` + `subscription_sharing_usage_limit_exceeded` 또는 HTTP 429 | 한도 |
| `state_mismatch` | 이번 실행이 보낸 요청의 응답이 아님 |
| `login_timeout`, `timeout` | 브라우저 응답(5분) 또는 서버 응답(요청당 2분) 시간 초과 |
| 그 밖 | 같은 줄의 설명과 HTTP 상태·오류 코드를 본다 |

서버가 보낸 설명 글은 개인 정보가 섞일 수 있어 출력하지 않는다. 화면에 나오는 서버 값은 상태 번호, 오류 코드·항목 이름, 권한 범위 이름, 모델 이름, 응답 글뿐이다.

**Issue·PR에 남기는 것:** 성공/실패, 상태·오류 코드, 권한 범위 이름, 모델 이름, 시간, 말투 평가 한 줄. 대화 원문, 시작 주소, 인증 정보, 저장 파일 내용은 올리지 않는다.

## 저장하는 것

접근·갱신 토큰, 인증 코드, ID 토큰은 메모리에만 두고 프로그램이 끝나면 사라진다. 파일은 하나다.

| 파일 | 내용 |
|---|---|
| `%LOCALAPPDATA%\Suzune\chatgpt-probe\registration.json` | 설치 식별자(`urn:uuid:…`)와 발급된 client ID. 다시 실행하면 같은 값을 쓴다 |

저장한 client ID로 다시 실행했을 때 브라우저에 오류가 보이거나 시간 초과가 나면(예: 연결을 해제한 뒤), 이 파일을 지우고 처음부터 다시 등록한다.

```powershell
Remove-Item "$env:LOCALAPPDATA\Suzune\chatgpt-probe" -Recurse
```

## 연결 해제

이 도구는 연결을 스스로 해제하지 않는다. 받은 갱신 토큰은 저장하지 않지만 OpenAI 쪽 연결은 남는다. **ChatGPT 설정에서 이 앱(`Suzune` 또는 허용 화면에서 정한 이름)의 연결을 해제한다.** 공식 문서는 앱별 사용량과 접근을 ChatGPT 설정의 Usage에서 관리한다고 안내한다(실제 메뉴 이름은 계정에서 확인하지 못했다). 그 뒤 위 명령으로 저장 파일을 지운다.

## 접속하는 주소

실행 인자나 환경 변수로 바꿀 수 없고, 리디렉션은 따라가지 않는다.

- `https://auth.openai.com/api/accounts/authorize` (브라우저)
- `https://auth.openai.com/api/accounts/oauth/token`
- `https://auth.openai.com/.well-known/jwks.json`
- `https://api.openai.com/v1/models`
- `https://api.openai.com/v1/responses`

## 근거 문서 (2026-12-02 확인)

- [개요](https://developers.openai.com/siwc/token-sharing-open-source), [등록과 로그인](https://developers.openai.com/siwc/token-sharing-open-source/sign-in), [모델과 응답](https://developers.openai.com/siwc/token-sharing-open-source/models-and-inference), [오류](https://developers.openai.com/siwc/token-sharing-open-source/errors-and-recovery), [제한](https://developers.openai.com/siwc/token-sharing-open-source/preview-limitations)
- 공개 키 주소는 [웹사이트 연동](https://developers.openai.com/siwc/website) 문서에 있다.
- 문서의 대상 설명은 엇갈린다. 위 오픈소스·로컬 앱 문서는 개인이 쓰는 로컬 앱의 흐름을 설명하고 [빠른 시작](https://developers.openai.com/siwc/quickstart)은 모든 오픈소스 파트너와 선별한 비공개 클라이언트에 요금제 사용이 열려 있다고 하는 반면, [클라이언트 ID 요청](https://developers.openai.com/siwc/request-client-id)은 일부 상업 파트너에게 제공한다고 적는다. 개인 개발자의 사용을 금지한다는 문장은 읽은 페이지에서 보지 못했다. 실제 가능 여부는 실행 결과로만 알 수 있다.

## 가짜 서버 시험

`127.0.0.1`의 가짜 인증·API 서버만 쓰고 실제 계정과 외부 주소는 쓰지 않는다.

```powershell
node --test tools/chatgpt-probe/probe.test.js
```
