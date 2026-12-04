# ChatGPT 공급자와 연결 화면 (Issue #77)

대화·번역 공급자를 연결 화면에서 고른다. Ollama Cloud(권장 기본값, GPT-OSS 120B)와 ChatGPT(본인 ChatGPT 요금제 사용 권한) 중 하나다. 앱은 권장만 표시하고 대신 고르지 않는다(공통 규칙 8). 공급자 가능성 확인은 [ChatGPT 연결 가능 확인 도구](chatgpt-probe.md)에 있고, 이 문서는 제품(`suzune.exe`)에 들어간 연결을 다룬다.

## 연결 화면

캐릭터를 고른 뒤 공급자가 저장돼 있지 않으면 연결 화면이 열린다. 나중에는 상단의 ⚙(연결) 버튼으로 연다. 모의 모드(`--mock`)에서는 연결 화면 요청을 받지 않는다.

| 항목 | 동작 |
|---|---|
| 공급자 | Ollama Cloud 또는 ChatGPT. 고르기 전에는 대화·번역을 보내지 않고 "공급자 미선택"을 보인다 |
| ChatGPT 로그인 | 기본 브라우저가 열린다. 로그인하고 권한 화면을 읽은 뒤 허용하거나 취소한다. 5분 안에 응답이 없으면 시간 초과로 멈춘다 |
| 모델 | 로그인 뒤 ChatGPT 가 목록에 보이라고 한 모델만 보인다. 목록의 첫 모델을 권장으로 표시하지만 고르는 것은 사용자다. 고르기 전에는 "모델 미선택"으로 보내지 않는다 |
| 연결 해제 | 확인 뒤 앱의 저장 파일을 지운다. ChatGPT 설정의 연결된 앱(Connected apps)에서 Suzune 연결도 해제해야 한다고 알린다 |
| 상태 | 저장 없음·저장됨·연결됨·저장 파일 손상·로그인 중. 상태줄에는 공급자와 모델 이름이 보인다 |

공급자를 바꾸면 이전 대화 흐름(맥락)은 넘기지 않는다. 캐릭터를 바꿔도 연결과 모델 선택은 그대로다. 인격 잠금과 공통 경계(`kBoundaryInstruction`, `kPersonaGuardNote`, `src/guard.hpp`)는 공급자와 무관하게 똑같이 붙는다.

## 실패 처리

실패하면 그 요청을 멈추고 이유를 보인다. 다시 보내지 않고, 다른 공급자나 다른 모델로 바꾸지 않는다. 서버의 오류 설명 글은 보이지 않고 공식 오류 코드와 HTTP 상태만 보인다.

| 상황 | 화면 문구(앞부분) |
|---|---|
| 403, 대상 아님·정책 거절 | `ChatGPT 거절(…)` |
| 429, 사용 한도 | `ChatGPT 한도 초과…` 또는 코드 설명 |
| 401, 접근 토큰 만료 | `ChatGPT 인증 만료: 다시 보내 봐…`. 다음 요청에서 저장한 갱신 토큰으로 새 접근 토큰을 받는다 |
| 갱신 토큰 거절 | `ChatGPT 인증 만료: … 다시 로그인해` |
| 60초 초과 | `ChatGPT 시간 초과…` |
| `response.completed` 없이 끝남 | `ChatGPT 완료 신호(response.completed) 없이…` |

앱은 결제나 한도 변경을 하지 않는다. 사용 한도는 ChatGPT 쪽 설정(연결된 앱의 사용 한도)에서 정한다. 오버레이의 남은 금액 표시는 ChatGPT 를 쓰는 동안 "정보 없음(Ollama 를 쓰지 않음)"이다.

## 저장 파일

| 파일 | 내용 |
|---|---|
| `%APPDATA%\Suzune\chatgpt.dat` | 갱신 토큰, 발급 client ID, 설치 식별자. Windows DPAPI(현재 사용자)로 암호화한다. 접근 토큰과 ID 토큰은 메모리에만 둔다 |
| `%APPDATA%\Suzune\settings.txt` | `provider=ollama` 또는 `provider=chatgpt`, `model=<ChatGPT 모델>` 줄. `character=` 줄과 함께 있다 |

`--data-dir=<폴더>`를 주면 `%APPDATA%\Suzune` 대신 그 폴더를 쓴다.

### 되돌리기와 정리

- Ollama 로 돌아가기: 연결 화면에서 Ollama Cloud 를 고른다. 화면을 열 수 없으면 앱을 끄고 `settings.txt`의 `provider=` 줄을 `provider=ollama` 한 줄로 바꾼다.
- ChatGPT 저장 정보 지우기: 연결 화면의 연결 해제를 쓴다. 앱을 열 수 없으면 앱을 끄고 아래를 실행한다. 그다음 ChatGPT 설정의 연결된 앱에서 Suzune 연결을 해제한다.

```powershell
Remove-Item "$env:APPDATA\Suzune\chatgpt.dat", "$env:APPDATA\Suzune\chatgpt.dat.tmp" -ErrorAction SilentlyContinue
```

## 웹 검색 도구 확인 (개발용)

저장한 연결과 `settings.txt`의 모델로 `web_search` 도구를 붙인 요청을 한 번 보내 허용 여부만 본다. 답 글은 버린다. 요청은 API 1회이고, 접근 토큰을 받느라 인증 서버에 1회 더 간다. 실제 호출이므로 사용자만 실행한다.

```powershell
build\suzune.exe --console --check-web-search
```

결과는 `웹 검색 도구: 허용 (…)` 또는 `웹 검색 도구: 거절 또는 실패 · <사유>` 한 줄이다.

## 사용자 확인(USR-01·02)

실제 로그인과 호출은 사용자만 한다. 규칙 11의 호출 예외(10회)가 Issue #77에 기록된 뒤에 한다. 로그인, 모델 고르기, 대화 몇 번, 재시작 뒤 대화, 웹 검색 도구 확인 1회, 연결 해제 순서면 10회 안에 끝난다. 결과를 남길 때 토큰·인증 코드·계정 식별자·대화 원문은 적지 않는다.

## 검증 범위와 미확인 사항

`tests/chatgpt_tests.cpp`가 가짜 인증·API 계층과 127.0.0.1 콜백으로 로그인(동적 등록, PKCE, state, nonce, RS256·ES256 ID 토큰 서명), 실패 시 중단, DPAPI 저장, 재시작 뒤 갱신, 모델 선택 저장, 요청 본문, 실패 유형, 비밀값 비노출, 연결 해제를 확인한다. 실제 서버로는 확인하지 않았다.

- 갱신 토큰의 수명은 모른다. 회전해서 오면 새 값으로 바꿔 저장한다.
- 갱신 요청에 `resource` 매개변수를 받는지 실제로 확인하지 않았다.
- 갱신 중에는 연결 상태 조회가 최대 60초 기다릴 수 있다.
- Ollama 키는 지금처럼 환경 변수가 `key.env`보다 우선이다. 앱은 Ollama 키를 새로 저장하지 않는다.
