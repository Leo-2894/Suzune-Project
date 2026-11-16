# Ollama Cloud 연결 (SZ-10)

기본 실행(`build\suzune.exe`)은 Ollama Cloud의 GPT-OSS 120B를 `POST https://ollama.com/api/chat`(`stream:false`, 입력 한 건)로 부른다. `--mock`, `--mock-fail`은 모의 공급자를 쓰며 키와 네트워크가 필요 없다. 키는 환경 변수 `OLLAMA_API_KEY`에서만 읽고 호출마다 요청 헤더에만 쓴다. 대체 모델·재시도는 없다. HTTPS는 WinHTTP를 쓴다(요청 전체 시간 제한 60초(각 호출 전에 남은 시간으로 다시 건다, 리디렉션은 따라가지 않는다), 응답 본문 1MB, 화면 응답 8000바이트).

## 기술 검증 4항목 (Issue #17, 명세 v1)

| 항목 | 결과 | 근거 |
|---|---|---|
| 1. 인증 헤더 | `Authorization: Bearer <키>`. 키 없이 또는 잘못된 키로 부르면 401 | 문서: [인증](https://docs.ollama.com/api/authentication)(`Authorization: Bearer $OLLAMA_API_KEY`). 실측: 가짜 키로 호출해 `401`, 본문 `{"error":"Unauthorized"}`, `content-type: application/json` |
| 2. 모델 식별자 | `gpt-oss:120b` | 문서: [Models](https://docs.ollama.com/cloud/models.md)는 직접 API에서 `https://ollama.com/api/tags` 목록의 이름을 `:cloud` 없이 쓰라고 한다. 실측: `GET /api/tags`에 `gpt-oss:120b`가 있다. `gpt-oss:120b-cloud`는 로컬 서버 경유 이름이라 쓰지 않는다 |
| 3. 오류 상태·본문 | 401은 실측으로 확인. 429·404·5xx·본문 형태는 문서에 있으나 이번에 실측하지 못함(아래) | 문서: [오류](https://docs.ollama.com/api/errors) — 400 잘못된 요청, 404 없는 모델, 429 한도 초과, 500, 502(상류 실패), 본문은 `{"error":"메시지"}`. 문서에 401은 없고 실측으로 보강. 한도 초과 때 상태·본문은 [Usage](https://docs.ollama.com/cloud/usage.md)에도 없다 |
| 4. thinking 혼입 | 화면에는 `message.content`만 보낸다. `thinking`은 읽지 않고 건너뛴다 | 문서: [chat](https://docs.ollama.com/api/chat) — `thinking`은 `think`가 켜진 때만 있는 별도 필드. 자동 검사: `thinking`에 `"content":"가짜"` 문자열이 들어 있어도 최종 `content`만 나온다. 실제 응답에서의 혼입은 키가 없어 미검증 |

구현이 상태 코드에서 한 일: 401·403 → 인증 실패(403 매핑은 문서·실측 근거가 없어 미검증), 429 → 한도 초과, 그 밖의 비정상 → 서버 오류(코드 표시), 본문이 JSON이 아니거나 `message.content`가 없으면 응답 형식 오류. 연결 실패와 시간 초과는 상태 코드 없이 WinHTTP 오류로 구분한다. 서버 본문은 화면에 내보내지 않는다.

## 미검증

- NET-01 실제 응답: 이 환경에 `OLLAMA_API_KEY`가 없어 실행하지 못했다. 사용자 PC에서 `build\suzune.exe`로 한국어를 보내 확인한다(1~3회).
- 429·모델 없음(404)의 실제 상태와 본문, 실제 응답에 `thinking`이 섞이는지: 키가 있어야 확인된다.
- 연결 끊김·시간 초과의 실제 재현은 하지 않았다(가짜 계층으로만 검사).
