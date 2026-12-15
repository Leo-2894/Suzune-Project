# WebView2 셸 (자체 앱 창)

`suzune.exe`는 Win32 창에 WebView2를 붙여 로컬 서버(`127.0.0.1`)의 채팅 화면을 보여 준다. 서버와 화면은 그대로이고 앱 창만 바뀌었다. Issue #34.

## 동작

- 더블클릭하면 콘솔 창이나 브라우저 창 없이 창(제목 `Suzune`, 기본 1180×800에 화면 배율을 곱한 크기이고 작업 영역을 넘지 않음(`layout::firstWindow`), 최소 480×520, 크기 조절 가능)이 열린다. 창을 닫으면 앱과 서버가 함께 끝난다(프로세스가 남지 않는다).
- 콘솔 출력은 `cmd` 같은 부모 콘솔이 있을 때 거기에 나오고, `--console`을 주면 부모 콘솔이 없을 때 새 콘솔을 연다. 출력을 파일·파이프로 돌리면 그대로 거기에 나온다. 기존 인자(`--mock`, `--mock-fail`, `--persona`, `--avatar`, `--avatar-dir`, `--debug-dir`, `--port`, `--no-open`)는 그대로다. 캐릭터 옵션(`--data-dir` 등)은 [캐릭터](characters.md#시험-격리)에 있다.
- `--devtools`: 개발자 도구를 연다(기본은 막힘). `--force-no-webview2`: 시험용. WebView2 런타임이 없는 것처럼 동작해 대체 경로를 확인한다.

## 캐릭터 목록·전환 요청과 다시 시작

| 요청 | 본문 | 응답 |
|---|---|---|
| `POST /api/characters` | 없음 | 목록(식별자, 이름, 내장 여부, 고를 수 있는지, 이유), 지금 식별자, 안내. 요청마다 폴더를 다시 읽는다 |
| `POST /api/character` | 목록의 식별자 하나 | 바꾸면 `{"ok":true,"restart":true}`, 지금 캐릭터면 `"restart":false`. 목록에 없거나 고를 수 없으면 400 |

둘 다 채팅과 같은 출처·토큰 검사를 거친다. 바꾸면 앱은 새 프로세스를 멈춘 채 만든 뒤 선택을 저장하고 이어 가게 하며, 응답을 보낸 다음 창을 닫고 끝난다. 새 실행은 이전 프로세스가 끝나기를 기다려 같은 포트를 연다. 새 프로세스에는 콘솔·파일·파이프의 출력 핸들만 넘긴다(서버 소켓은 넘기지 않는다). 동작은 [캐릭터](characters.md#바꾸기)에 있다.

## 런타임이 없을 때

창을 만들기 전에 `GetAvailableCoreWebView2BrowserVersionString`으로 런타임을 확인한다. 없으면(또는 창·WebView2 설정이 실패하면) 이유와 [설치 안내 페이지](https://developer.microsoft.com/microsoft-edge/webview2/)를 콘솔에 알리고 **기존 Edge/Chrome 앱 창**으로 연다. 이때는 콘솔이 없으면 새로 만든다(콘솔을 닫으면 끝나는 기존 방식). 앱은 런타임을 자동으로 설치하거나 내려받지 않는다. 공식 문서([배포](https://learn.microsoft.com/microsoft-edge/webview2/concepts/distribution))에 따르면 Evergreen 런타임은 Windows 11에 포함되고, 그 이전 OS에는 WebView2를 쓰는 앱이나 Edge가 설치한 경우가 많지만 없는 PC도 있다. 최소 Windows 버전은 정하지 않았고 확인한 환경은 개발 PC(Windows 11, 런타임 157.0.4341.60)뿐이다.

## 보안

- 서버의 토큰·Origin·Host 검사와 `127.0.0.1` 바인드는 그대로다(셸은 서버를 다시 만들지 않는다).
- 앱 주소(`http://127.0.0.1:<포트>/`) 밖으로의 이동(`NavigationStarting`)과 새 창(`NewWindowRequested`)을 막는다. 주소 검사는 같은 포트의 `127.0.0.1`만 통과시킨다(사용자 정보 `@`·접두어 일치 속임수 거절, 자동 검사).
- **토큰은 명령줄에 남지 않는다.** 셸은 토큰을 프로세스 인자나 주소의 `#fragment`에 싣지 않고, 문서가 만들어질 때 실행되는 스크립트로 `window.__suzuneToken`에 넣는다(화면이 이 값을 읽는다). 토큰은 16진수일 때만 스크립트에 넣는다. 확인: 실행 중 전체 프로세스의 명령줄에 토큰이 없다(`Get-CimInstance Win32_Process`).
- 기존 브라우저 대체(Edge/Chrome `--app=<주소>`)는 이 제한이 그대로 남는다: 앱 창을 여는 명령줄에 이번 실행의 토큰이 들어가 같은 PC의 같은 사용자 프로세스가 볼 수 있다. 토큰은 실행마다 새로 만들어지고 앱이 끝나면 쓸모가 없다.
- 개발자 도구는 `--devtools`일 때만 열린다.
- 환경 변수 `WEBVIEW2_ADDITIONAL_BROWSER_ARGUMENTS`(예: `--remote-debugging-port=<포트>`)는 `--devtools`와 별개로 WebView2의 원격 디버깅을 켤 수 있다. 이 앱의 제어 밖이다. 환경 변수를 정하려면 같은 사용자 권한의 프로세스여야 하므로 이 앱의 보안 경계 밖(같은 사용자 프로세스는 어차피 메모리·파일을 볼 수 있다)이며, 개발 중 화면 점검에만 쓰고 사용자 환경에는 설정하지 않는다.

## 사용자 데이터 폴더

`%LOCALAPPDATA%\Suzune\WebView2`에 둔다. 이 폴더에는 WebView2(Edge 엔진)가 화면을 돌리며 쓰는 값(캐시, 세션 저장소, 설정)이 생긴다. **앱은 대화 전체를 저장하지 않는다.** 대화는 메모리에만 있고(`/debug`로 사용자가 파일로 저장할 때만 예외), 중요한 기억 항목만 이 폴더가 아닌 `%APPDATA%\Suzune\memory.dat`에 암호화해 저장한다([대화 기억](memory.md)). 이 폴더를 지워도 앱 설정, 대화 기록, 기억은 잃지 않는다. 화면의 `sessionStorage`에 토큰이 들어갈 수 있으나 창을 닫으면 사라진다. 이 폴더는 저장소 밖이며 올리지 않는다.

## SDK와 빌드

- 입수·버전·SHA-256·라이선스는 [THIRD_PARTY](../../THIRD_PARTY.md)에 있다. 현재 `Microsoft.Web.WebView2 1.0.4314.35`.
- CMake가 구성 단계에서 NuGet 패키지를 `build/_deps`에 받고 SHA-256을 확인한다(`file(DOWNLOAD)`와 `file(SHA256)`). 해시가 다르거나 받기에 실패하면 받은 파일을 지우고 `FATAL_ERROR`로 구성을 멈춘다(`file(DOWNLOAD … EXPECTED_HASH)`의 불일치는 구성이 끝까지 도는 일반 오류라 쓰지 않고, 받은 뒤 `file(SHA256)`으로 직접 비교한다. 잘못된 해시와 없는 URL로 실제 구성을 돌려 둘 다 압축 해제 없이 멈추고 파일이 남지 않는 것을 확인했다). 필요한 파일(헤더, x64 정적 로더, 라이선스)만 풀어 쓰고 정적 로더(`WebView2LoaderStatic.lib`)로 링크하므로 `suzune.exe` 하나로 실행된다(별도 `WebView2Loader.dll` 없음). 저장소에는 SDK 바이너리·헤더가 없다.
- `build.cmd` 한 번으로 빌드된다. 첫 빌드는 인터넷이 필요하다(약 9.8MB 다운로드). 이후에는 `build\_deps`를 쓴다. `build` 폴더를 지우면 다시 받는다.
- 앱이 실행 중에 받는 것은 사용자가 확인한 [음성 설치](dubbing.md#음성-설치-issue-103)뿐이다. WebView2 관련 파일은 받지 않는다.

## 다시 만들 때 확인할 것

버전을 올리면 `CMakeLists.txt`의 `WEBVIEW2_VERSION`·`WEBVIEW2_SHA256`과 `THIRD_PARTY.md`를 함께 고치고, 새 패키지의 해시를 NuGet 공개 값과 대조한다. 라이선스 조건이 바뀌지 않았는지 `LICENSE.txt`를 다시 읽는다.
