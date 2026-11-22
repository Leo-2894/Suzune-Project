# 제3자 구성요소

이 저장소가 빌드 때 외부에서 받아 쓰는 구성요소의 출처와 라이선스다. 바이너리·헤더는 저장소에 올리지 않는다(`build/_deps`에만 생긴다).

## Microsoft Edge WebView2 SDK

| 항목 | 값 |
|---|---|
| 패키지 | `Microsoft.Web.WebView2` (NuGet) |
| 버전 | `1.0.4314.35` (안정 버전, 2026-10-23 게시) |
| 입수 경로 | https://api.nuget.org/v3-flatcontainer/microsoft.web.webview2/1.0.4314.35/microsoft.web.webview2.1.0.4314.35.nupkg |
| SHA-256 | `90778deb1b77e36292828b4b5833c9255c27533f40e0ddd55891ae718944edc4` (9,818,548 바이트) |
| 쓰는 파일 | `build/native/include/WebView2.h`, `WebView2EnvironmentOptions.h`, `build/native/x64/WebView2LoaderStatic.lib`(정적 로더), 라이선스 `LICENSE.txt`, `NOTICE.txt` |
| 라이선스 | Microsoft의 BSD 3-clause 형식 라이선스(패키지의 `LICENSE.txt`: 소스·바이너리 재배포 시 저작권 고지·조건·면책 문구를 유지하고, Microsoft의 이름을 보증·홍보에 쓰지 않는다). `NOTICE.txt`에 포함된 제3자 고지도 함께 따른다 |
| 입수 시점 | CMake 구성(configure) 단계(`CMakeLists.txt`). 앱은 실행 중에 아무것도 내려받지 않는다 |

해시는 NuGet이 공개한 패키지 SHA-512와도 대조했다. 버전을 올릴 때는 새 버전의 입수 경로·SHA-256·라이선스를 이 표와 `CMakeLists.txt`에 함께 고친다. 자세한 설명은 [WebView2 셸](docs/operations/webview2-shell.md)에 있다.

런타임(Evergreen WebView2 Runtime)은 SDK와 별개로 사용자 PC에 설치되어 있어야 하며 이 앱이 설치하거나 내려받지 않는다.
