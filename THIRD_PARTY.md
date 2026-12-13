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
| 입수 시점 | CMake 구성(configure) 단계(`CMakeLists.txt`). 앱이 실행 중에 받는 것은 사용자가 확인한 음성 설치뿐이다(아래) |

해시는 NuGet이 공개한 패키지 SHA-512와도 대조했다. 버전을 올릴 때는 새 버전의 입수 경로·SHA-256·라이선스를 이 표와 `CMakeLists.txt`에 함께 고친다. 자세한 설명은 [WebView2 셸](docs/operations/webview2-shell.md)에 있다.

런타임(Evergreen WebView2 Runtime)은 SDK와 별개로 사용자 PC에 설치되어 있어야 하며 이 앱이 설치하거나 내려받지 않는다.

## Inno Setup (설치 프로그램 제작 도구)

| 항목 | 값 |
|---|---|
| 버전 | `7.1.1` (x64, 2026-10-28 게시) |
| 입수 경로 | https://github.com/jrsoftware/issrc/releases/download/is-7_1_1/innosetup-7.1.1-x64.exe |
| SHA-256 | `8a5a6711c3766a6e5fb74f280ba0e3551e719ce94538d901fdbd1f8f9920b3f0` |
| 쓰는 곳 | GitHub Actions 에서 설치 파일을 만들 때만(`.github/workflows/installer.yml`). 만든 설치 파일에는 Inno Setup 의 설치·제거 프로그램 코드가 들어간다 |
| 라이선스 | [Inno Setup License](https://github.com/jrsoftware/issrc/blob/is-7_1_1/license.txt)(Copyright (C) 1997-2026 Jordan Russell, Portions Copyright (C) 2000-2026 Martijn Laan). 상업적 사용을 포함해 사용·재배포할 수 있고, 저작권 고지와 웹 주소를 지우지 않으며 원저작자를 속이지 않는다 |

## Microsoft Visual C++ 런타임 (설치 파일에 담는 DLL)

설치 파일의 `vcrt` 폴더에 `msvcp140.dll`, `msvcp140_1.dll`, `vcruntime140.dll`, `vcruntime140_1.dll` 을 담는다. 설치 파일을 만드는 PC 의 Visual Studio 재배포 폴더(`VCRedistMSVC<버전>dMicrosoft.VC*.CRT`)에서 고치지 않고 복사하며, Visual Studio 라이선스의 배포 가능 코드(REDIST 목록)에 속한다. 고지는 `installer/Microsoft-VC-runtime.txt`이고 설치 폴더의 `licenses`에 함께 설치한다. 근거: [Visual C++ 파일 재배포](https://learn.microsoft.com/en-us/cpp/windows/redistributing-visual-cpp-files). Microsoft 는 재배포 패키지 설치를 권장하며, 이렇게 담은 DLL 은 Windows Update 가 갱신하지 않는다. 버전은 설치 파일을 만드는 GitHub 의 `windows-2022` 이미지가 가진 것을 따른다(해시를 고정하지 않는다). 디버그 DLL 은 담지 않는다.

## 아바타 감정 기호와 회색 지문

`web/app.js`의 기호 그리기(`cueSpot`, `drawBubble`, `drawVoiceBars`, `drawCheekLines`, `drawVein`, `drawExclaim`, `drawDrop`, `drawWorry`, `drawSparkle`, `drawGloom`)와 머리 위치 기본값은 이전 구현(CPP_A `web/avatar2d.js`, 머리 값)에서, 인격 파일 `== narration ==`의 지문 쓰임새는 CPP_A `behavior.hpp`의 장면 지시에서 가져와 고쳤다(Issue #58). `personas/suzune.txt`의 대화 태도와 대화 예시는 CPP_A 인격 파일의 `voiceDepth`·`socialExamples`를 다듬은 것이다(Issue #60). 그림 파일은 가져오지 않았다.

## VOICEVOX ENGINE (Issue #113, 사용자가 확인하면 앱이 받는다)

저장소와 설치 파일에는 넣지 않는다. 사용자가 화면에서 확인한 경우에만 [공식 릴리스](https://github.com/VOICEVOX/voicevox_engine/releases/tag/0.26.2)의 `voicevox_engine-windows-cpu-0.26.2.vvpp`를 받아(SHA-256 고정) 별도 프로세스로 실행하고 HTTP 로만 말한다. 엔진은 LGPL v3(별도 라이선스와 이중)이며 VOICEVOX CORE(MIT), ONNX Runtime(MIT), Open JTalk·MeCab·사전(수정 BSD), soxr·libsndfile·mpg123·lame(LGPL) 등을 담는다. 고지 원문은 설치 폴더의 `licenses.json`, `resources/engine_manifest_assets`에 그대로 남는다. 소프트웨어 약관은 https://voicevox.hiroshiba.jp/term/ , 목소리마다의 약관과 크레딧 표기는 [VOICEVOX 더빙](docs/operations/voicevox.md#목소리-목록과-약관)에 있다.

## 음성 입력 받아쓰기(whisper.cpp, Whisper, Issue #126, 사용자가 확인하면 앱이 받는다)

저장소와 설치 파일에는 넣지 않는다. 사용자가 화면에서 모델을 고르고 확인한 경우에만 받아 `%LOCALAPPDATA%\Suzune\whisper`에 두고, 받은 파일의 SHA-256을 대조한다. 별도 프로세스(`whisper-cli.exe`)로 실행하며 네트워크를 쓰지 않는다.

| 파일 | 받는 곳 | 라이선스 | SHA-256 |
|---|---|---|---|
| `whisper-bin-x64.zip` (v1.9.2) | https://github.com/ggml-org/whisper.cpp/releases/tag/v1.9.2 | MIT | `49dcc16de826f20bd53d44f947a1ae49dfa81f86cad67a64d80820cb192d674a` |
| `ggml-small.bin` | https://huggingface.co/ggerganov/whisper.cpp (커밋 `5359861c739e955e79d9a303bcbc70fb988958b1`, 원 모델 OpenAI Whisper) | MIT | `1be3a9b2063867b937e64e2ec7483364a79917e157fa98c5d94b5c1fffea987b` |
| `ggml-base.bin` | 같은 곳 | MIT | `60ed5bc3dd14eea856493d334349b405782ddcaf0028d4b5df4088345fba2efe` |

시험용 녹음(FLEURS 한국어 test, CC BY 4.0, Google / DEMAND 생활 소음, CC BY 4.0, Thiemann·Ito·Vincent)은 CI와 개발 PC의 시험에서만 받고 저장소와 앱에 넣지 않는다.

## 일본어 더빙 합성(로컬 Kokoro)

저장소에 있는 것은 작업자 스크립트(`tools/kokoro/kokoro_worker.py`), 목소리 설정(`voice.json`), 버전 고정 목록(`requirements.lock`)이며 모두 이전 구현(CPP_A, persona-horikita-04)에서 가져왔다. 합성 로직 중 `src/kokoro.hpp`(작업자 실행·시간 제한·연속 실패 시 끄기)와 `src/dub.hpp`의 문장 나누기도 CPP_A `kokoro.hpp`를 고친 것이다. 모델·파이썬 환경은 저장소에 올리지 않는다. 앱은 사용자가 화면에서 확인한 경우에만 아래 구성 요소를 공식 배포처에서 받아 설치하며(버전·SHA-256 고정, `src/voiceinstall.hpp`), 이미 있는 런타임은 읽기만 한다([일본어 더빙](docs/operations/dubbing.md)).

작업자의 입력 형식(토큰 앞뒤 0, 토큰 길이로 고르는 음색 벡터, float 속도)은 [kokoro-onnx](https://github.com/thewh1teagle/kokoro-onnx)(MIT)를 참고했다. GPL 부품을 불러오는 `kokoro-onnx` 패키지, `phonemizer`, espeak-ng 는 설치하지 않는다.

| 구성 요소 | 출처 | 라이선스 | 확인 |
|---|---|---|---|
| Python 3.14.7 embeddable (앱이 설치) | https://www.python.org/ftp/python/3.14.7/ | PSF-2.0 | 설치 때 SHA-256 대조(python.org 공개값과 같다) |
| `kokoro-v1.0.int8.onnx`, `voices-v1.0.bin` | kokoro-onnx 릴리스 `model-files-v1.0` (원 모델 Kokoro-82M, hexgrad) | Apache-2.0 | 작업자가 시작할 때 SHA-256 대조 |
| `config.json`(음소 어휘) | https://huggingface.co/hexgrad/Kokoro-82M | Apache-2.0 | 작업자가 시작할 때 SHA-256 대조 |
| onnxruntime 1.31.1 | PyPI | MIT | 버전 고정 |
| misaki 0.9.4 | PyPI | Apache-2.0 | 버전 고정 |
| pyopenjtalk-plus 0.4.1.post10 | PyPI | MIT(포함된 Open JTalk·사전은 BSD 계열) | 버전 고정 |
| sudachipy 0.7.0, sudachidict-core 20261015 | PyPI | Apache-2.0 | 버전 고정 |
| fugashi 1.5.2 | PyPI | MIT AND BSD-3-Clause | 버전 고정 |
| unidic-lite 1.0.8, jaconv 0.5.0, addict 2.4.0, annotated-types 0.8.0, pydantic 2.14.1, pydantic-core 2.50.1, typing-inspection 0.4.4 | PyPI | MIT | 버전 고정 |
| mojimoji 0.0.13, flatbuffers 25.12.19 | PyPI | Apache-2.0 | 버전 고정 |
| numpy 2.5.4 | PyPI | BSD-3-Clause AND 0BSD AND MIT AND Zlib AND CC0-1.0 | 버전 고정 |
| protobuf 7.36.2 | PyPI | BSD-3-Clause | 버전 고정 |
| packaging 26.3 | PyPI | Apache-2.0 OR BSD-2-Clause | 버전 고정 |
| regex 2026.9.29 | PyPI | Apache-2.0 AND CNRI-Python | 버전 고정 |
| typing-extensions 4.16.0 | PyPI | PSF-2.0 | 버전 고정 |
| setuptools, wheel, Cython (설치 때의 빌드 도구) | PyPI | MIT, MIT, Apache-2.0 | `requirements.lock`에만 있다 |

앱이 설치하는 패키지는 numpy, onnxruntime, misaki, fugashi, jaconv, addict, unidic-lite 일곱 개다. 위 표의 나머지는 이전 구현의 런타임에만 있다. fugashi 에 든 MeCab 과 unidic-lite 에 든 UniDic 사전은 GPL·LGPL·BSD 중에서 고를 수 있는 배포이며 BSD 조건으로 쓴다(원문은 설치 폴더의 `*.dist-info\licenses`, `unidic_lite\dicdir\BSD`). GPL 로만 배포되는 부품은 받지 않는다. 고지 원문은 패키지에 든 대로 설치 폴더에 남는다.

라이선스 열은 설치된 패키지의 메타데이터(`*.dist-info/METADATA`, 2026-11-29 확인)와 CPP_A의 출처 기록을 옮긴 것이다. 패키지 안에 함께 담긴 하위 구성요소·사전의 라이선스 전수 확인은 하지 않았다. 목소리는 Kokoro 의 공개 일본어 음색 벡터를 섞은 것이며 특정 작품·성우의 공식 목소리가 아니고 성우 녹음을 수집·학습·복제하지 않았다. 배포 전에 고지 원문 동봉과 권리를 검토한다.
