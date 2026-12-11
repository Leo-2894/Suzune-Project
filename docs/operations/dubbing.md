# 일본어 더빙 (SZ-04 첫 범위, Issue #56·#58)

한국어 답변이 먼저 보이고, 이어서 같은 뜻의 일본어 음성이 재생된다. 번역은 Ollama Cloud(같은 모델), 합성은 이 PC에서 한다. [VOICEVOX](voicevox.md)(Issue #113)가 설치돼 있으면 VOICEVOX, 없으면 Kokoro 다. 아래 **목소리**와 **음성 설치**·**런타임 위치**는 Kokoro 의 것이고, VOICEVOX 의 것은 [VOICEVOX 더빙](voicevox.md)에 있다.

## 동작

더빙은 캐릭터별 설정이다([캐릭터의 더빙 설정](characters.md#더빙-설정-issue-79), Issue #79. 이전에는 내장 스즈네만 했다). 캐릭터 단추의 **이 캐릭터 더빙 켜기**로 켜면 앱이 다시 시작하며 적용되고, 설정은 `characters\<식별자>\settings.txt`의 `dub=on`이다(기본 꺼짐). 꺼진 캐릭터는 번역 호출을 하지 않고 음성 작업자도 켜지 않으며, `/dubOn`은 켜는 방법을 안내한다. 켜진 캐릭터는 인격 파일의 `== dub ==` 구역을 말투로 쓴다. 아래는 더빙을 켠 캐릭터의 동작이다.

| 상황 | 동작 |
|---|---|
| 성공한 모델 답변 | 화면에 답이 보인 뒤 번역 호출 **1회**(`gpt-oss:120b`, 추론 강도 `"think":"low"`, 자동 재시도 없음) → 문장 조각별로 합성해 차례로 재생한다. 다음 조각은 앞 조각을 재생하는 동안 만든다. 회색 지문은 번역하거나 읽지 않는다 |
| 앱 시작 | 더빙이 켜져 있고 런타임이 있으면 합성 작업자를 뒤에서 미리 켠다(화면과 입력은 기다리지 않는다). 미리 켜기가 실패하면 첫 합성이 그 실패를 아래 문구로 알린다. 그 사이에 `/dubOn`을 하면 그 실패는 버리고 작업자를 새로 켠다 |
| 시스템 안내, 실패 문구 | 번역·합성하지 않는다 |
| 새 메시지, `■ 중단` 단추, `/reset`·`/초기화`, `/dubOff` | 이전 음성이 멈추고 늦게 온 결과는 재생하지 않는다. 그 밖의 명령(`/help`, `/fm` 등)은 재생을 끊지 않는다 |
| `/dubOff` | 번역 호출도 하지 않는다. `/dubOn`으로 다시 켠다(기본 켜짐. 앱을 다시 켜면 켜짐). `/dubOn`은 연속 실패로 꺼진 합성도 다시 켠다 |

번역 지시는 코드의 공통 지시(일본어만 출력, `dub` 구역의 말투를 문장마다 적용, 원문 언어는 정하지 않음)와 인격 파일의 선택 구역 `== dub ==`(말투)을 합친다. 답변 언어 설정과 무관하게 항상 일본어다([답변 언어와 더빙 말투](answer-language.md)). 구역이 없는 인격 파일도 공통 지시로 동작한다. `think` 값은 번역 호출에만 넣는다(대화 요청은 그대로). 번역 호출에는 대화 맥락을 넣지 않고, 번역문은 맥락·`/debug` 기록에 남지 않는다. 토큰 합계(상태 오버레이)에는 들어간다. 더빙을 켜면 답변마다 호출이 한 번 늘어난다(사용량 증가분은 실측 전).

같은 번역 호출이 문장마다 감정 표시를 붙이고, 앱은 표시를 떼어 낸 뒤 그에 맞춰 읽는다([문장의 감정에 맞춘 톤](voicevox.md#문장의-감정에-맞춘-톤-issue-117), Issue #117). 호출 수는 그대로다. Kokoro 는 빠르기만 바뀐다.

## 목소리 (Issue #101)

| 이름(`voice=`) | 화면 | 혼합(일본어 음색) | 측정한 중심 음높이 |
|---|---|---|---|
| `female-high` | 여성 · 높음 | `jf_tebukuro` 0.7 + `jf_alpha` 0.3 | 316 Hz |
| `female-mid` | 여성 · 중간 | 기본 목소리와 같은 혼합 | 255 Hz |
| `female-low` | 여성 · 낮음 | `jf_gongitsune` 0.375 + `jf_nezumi` 0.375 + `jm_kumo` 0.25 | 207 Hz |
| `male-high` | 남성 · 높음 | `jm_kumo` 0.6 + `jf_alpha` 0.4 | 154 Hz |
| `male-mid` | 남성 · 중간 | `jm_kumo` 0.8 + `jf_alpha` 0.2 | 118 Hz |
| `male-low` | 남성 · 낮음 | `jm_kumo` | 90 Hz |

음높이는 같은 세 문장을 합성해 자기상관으로 구한 중앙값이다(사람이 듣고 평가한 값이 아니다). 남성 음색이 하나라 `male-mid`·`male-high`는 여성 음색을 섞어 높였고, 남성처럼 들리는지는 확인하지 않았다. 혼합 비율과 속도는 `tools/kokoro/voice.json`의 `presets`·`tempos`(빠름 1.25, 보통 1.1, 느림 0.95)다.

- **정하기.** 캐릭터를 만들 때 [조사한 성별과 높낮이](persona-generation.md)로 하나를 고른다. 높낮이를 모르면 중간, 성별을 모르면 저장하지 않고 "목소리 특징을 찾지 못해 기본 목소리야"라고 알린다.
- **저장.** `characters<식별자>settings.txt`의 `voice=`, `tempo=` 줄. 없거나 모르는 값이면 기본 목소리(`voice.json`의 `voices`, 속도 1.1)라서 기존 캐릭터는 그대로다.
- **바꾸기.** 캐릭터 단추 → **목소리**에서 지금 캐릭터의 것을 고른다. 바로 저장되고 다시 시작 없이 다음 더빙부터 적용된다. **들어 보기**는 고정 일본어 문장을 이 PC에서 합성한다(모델 호출 없음, 더빙이 꺼져 있어도 된다). 런타임이 없으면 이유를 보인다.

## 음성 설치 (Issue #103)

Issue #113부터 화면의 **음성 설치**는 [VOICEVOX](voicevox.md#설치)를 받는다. 아래 Kokoro 설치는 개발·CI 용 `suzune.exe --voice-install-run=kokoro`로만 실행하며, 이미 설치한 Kokoro 는 VOICEVOX 를 설치하기 전까지 그대로 쓴다. 두 설치의 방식은 같다.

**음성 설치**를 누르면 내려받을 크기·설치 위치·받는 곳을 보여 주고, **확인, 설치 시작**을 눌러야 받기 시작한다. 그 전에는 아무것도 내려받지 않는다.

| 항목 | 값 |
|---|---|
| 내려받기 | 약 213MB |
| 설치 후 | 약 508MB (설치 중에는 여유 공간 900MB 필요) |
| 위치 | `%LOCALAPPDATA%\Suzune\kokoro` |
| 받는 곳 | python.org(앱 전용 파이썬), PyPI(패키지 7개), kokoro-onnx GitHub 릴리스(모델·음색), Hugging Face(발음 어휘) |

- 버전을 고정해 받고 파일마다 SHA-256이 맞아야 쓴다. PC에 설치된 파이썬, 컴파일러, 관리자 권한을 쓰지 않는다.
- `kokoro.partial` 폴더에 받아 풀고 짧게 합성해 본 다음에야 `kokoro`로 이름을 바꾼다. 실패하거나 취소하면 그 폴더를 지우고 이유를 보이며, **다시 시도**는 처음부터 받는다. 설치 중에도 대화할 수 있다. 앱을 끄거나 캐릭터를 바꾸면 설치가 끊기고, 남은 폴더는 다음 설치가 지운다.
- 설치가 끝나면 다시 켜지 않아도 목소리를 들어 볼 수 있고 더빙을 켤 수 있다.
- Microsoft Visual C++ 런타임 DLL 이 필요하다. [설치 프로그램](installer.md)으로 설치한 앱은 그 DLL 을 함께 가지고 있어 따로 설치할 것이 없다. 저장소에서 빌드한 앱은 PC 에 재배포 패키지(x64)가 있어야 하며, 없으면 받기 전에 알린다.
- **지우기:** 앱을 끈 뒤 `%LOCALAPPDATA%\Suzune\kokoro` 폴더를 지운다. PowerShell: `Remove-Item -Recurse -Force "$env:LOCALAPPDATA\Suzune\kokoro"`

## 런타임 위치

앱은 다음 순서로 찾는다.

1. 환경 변수 `SUZUNE_KOKORO_RUNTIME`. 정해 두면 그 폴더만 보고, 설치를 권하지 않는다.
2. 저장소의 `runtime\kokoro`(실행 파일 폴더의 상위 폴더 아래. git 에서 제외).
3. `%LOCALAPPDATA%\Suzune\kokoro`. 위 둘이 없고 여기에도 없으면 설치를 권한다.

필요한 파일은 파이썬(`python\python.exe` 또는 전부터 쓰던 `venv\Scripts\python.exe`)과 `models\`의 `kokoro-v1.0.int8.onnx`, `voices-v1.0.bin`, `config.json`이다. 이전 구현의 런타임을 그대로 쓰려면 PowerShell 에서 다음과 같이 켠다. 파이썬 환경(venv)은 폴더를 옮기면 깨지므로 원래 위치를 가리킨다. 앱은 그 폴더에 쓰지 않는다.

```powershell
$env:SUZUNE_KOKORO_RUNTIME = "$env:USERPROFILE\Desktop\CPP_A\runtime\kokoro"; .\build\suzune.exe
```

설치한 런타임에는 `pyopenjtalk`(와 그 사전 `sudachi`)와 컴파일이 필요한 `mojimoji`가 없다. 이 앱의 발음 처리(misaki 의 cutlet 방식)는 `pyopenjtalk`를 불러오기만 하고 쓰지 않으며, `mojimoji`에서 쓰는 두 변환은 작업자에 옮겼다. 두 패키지가 있는 런타임에서는 전처럼 그것을 쓴다.

더빙을 켠 캐릭터를 골라 둔다. 아직 고르지 않았으면 목록이 먼저 뜬다.

작업자(`kokoro\kokoro_worker.py`, `voice.json`)는 빌드가 실행 파일 옆에 복사한다. 기본 말 속도는 `voice.json`의 `speed`(1.1, Issue #58에서 0.85에서 바꿈)다. 버전 목록은 `tools/kokoro/requirements.lock`, 라이선스는 [THIRD_PARTY](../../THIRD_PARTY.md)에 있다.

## 화면에 보이는 상태

| 문구 | 뜻 |
|---|---|
| `일본어 음성 준비 중…` / `일본어 음성 재생 중` | `■ 중단` 단추가 함께 보인다(투명 모드에서도) |
| `번역 실패: …` | 번역 호출 실패(시간 초과, 한도, 잔액 등), 빈 결과, 한글이 남은 결과, 중간에 잘린 결과 |
| `음성 없음: 런타임 없음. …` | 런타임 파일이 없다. 번역 호출도 하지 않는다. 캐릭터 화면에서 설치한다 |
| `음성 없음: 합성이 연속으로 실패해서 껐어. …` | 합성이 연속 3회 실패했거나 작업자 시작이 멈췄다. `/dubOn`으로 다시 시도 |
| `합성 시간 초과: …` | 작업자 시작 또는 조각 합성이 20초를 넘었다 |
| `합성 실패: …` | 작업자가 끝났거나 문장을 읽지 못했다. 남은 조각은 재생하지 않는다 |
| `음성 실패: …` | 화면에서 재생하지 못했거나 서버에 연결하지 못했다 |

어느 경우에도 한국어 답은 그대로 남는다.

## 개인정보와 프로세스

- 한국어 답과 일본어 문장은 메모리에만 있고 합성을 요청했거나 취소되면 버린다. 화면에는 일본어 문장을 보내지 않는다.
- 음성 파일은 `%TEMP%\Suzune-dub\<프로세스 번호>\`에 작업자가 쓰고 앱이 읽는 즉시 지운다. 폴더는 창을 닫을 때 지우고, 강제 종료·콘솔 닫기로 남은 것은 다음 시작 때 지운다. 실행 중인 다른 앱의 폴더는 건드리지 않는다.
- 작업자는 표준 입출력만 쓰고(포트 없음) 파이썬 안에서 네트워크 연결을 막는다. 환경 변수는 필요한 것만 넘기며 API 키를 넘기지 않는다. 물려받는 핸들은 입출력 세 개뿐이고, 앱이 끝나면 함께 끝난다(Job 객체).
- `/api/dub`, `/api/dub/audio`, `/api/dub/stop`은 채팅과 같은 출처·토큰 검사를 거친다.

## 알려진 제한

- 앱을 켜자마자 보낸 첫 답은 작업자가 모델을 다 읽을 때까지 기다릴 수 있다.
- 번역과 첫 조각 합성에 걸린 시간은 `/debug` 파일의 답마다 `번역 시간(ms)`, `첫 조각 합성 시간(ms)`에 숫자로만 남는다(합성 시간에는 작업자를 기다린 시간이 들어간다). Ollama Cloud에서 `think: low`가 지연과 번역 품질에 주는 영향은 사용자 확인 전에는 측정되지 않았다.
- 번역 호출이 이미 나간 뒤에 중단하면 그 호출의 사용량은 생긴다. 합성 중이던 조각은 끝까지 만든 뒤 버리고, 다음 요청은 그동안 기다린다.
- 브라우저 대체(Edge/Chrome 앱 창)에서는 브라우저의 자동 재생 제한에 따라 첫 재생이 막힐 수 있다(미확인). 자체 앱 창은 제한을 끈다.

## 검증

- 자동: `build.cmd`의 `dub_tests`(가짜 HTTP 계층·가짜 작업자), `voiceinstall_tests`(가짜 내려받기).
- 설치 전체: GitHub Actions `voice-install`이 파이썬·컴파일러 없는 PATH 에서 `suzune.exe --voice-install-run`(VOICEVOX)과 `--voice-install-run=kokoro`를 돌린다. 이 PC 에서 시험할 때는 `LOCALAPPDATA`를 임시 폴더로 바꾼 자식 프로세스에서 돌린다.
- 설치 화면: `--mock`의 설치는 아무것도 받지 않는 흉내이고, `--mock-fail`은 중간에 실패한다(런타임이 없는 것으로 보이게 `LOCALAPPDATA`를 빈 폴더로 바꾼다).
- 시간 기록: 아래 모의 실행에서 답을 몇 개 받은 뒤 `/debug`를 입력해 저장 파일의 `(ms)` 두 줄을 본다.
- 모의 번역 + 실제 Kokoro(실제 호출 없음): 시험 폴더에서 예시 캐릭터의 더빙을 켜 둔 뒤(`New-Item -ItemType Directory -Force build\try-dub\characters\garam; Set-Content build\try-dub\characters\garam\settings.txt "dub=on" -Encoding ascii`), 위 PowerShell 명령에 `--mock --data-dir=build\try-dub --persona=garam`을 붙여 켜고 메시지를 보낸다. 모의 번역은 고정된 일본어 네 문장이다. 재생 중에 `■ 중단`, 새 메시지, `/dubOff`를 해 본다.
- 런타임 없음: `$env:SUZUNE_KOKORO_RUNTIME = "C:\없는폴더"`로 켠다.
- 작업자 설치 확인(합성 한 번): `$env:SUZUNE_KOKORO_OUT = "$env:TEMP"` 를 정한 뒤 `& "<런타임>\venv\Scripts\python.exe" -I -B tools\kokoro\kokoro_worker.py --check` (`SUZUNE_KOKORO_RUNTIME`도 필요).

### 사용자 확인 (DUB-07, 실제 호출 10회 이하)

키 설정은 [Ollama Cloud 연결](ollama-cloud.md#키-설정-issue-24)을 따른다. 저장소 폴더의 PowerShell 에서:

```powershell
.\build.cmd
```

```powershell
$env:SUZUNE_KOKORO_RUNTIME = "$env:USERPROFILE\Desktop\CPP_A\runtime\kokoro"; .\build\suzune.exe
```

1. 위 두 명령으로 앱을 켠다.
2. 짧은 질문을 보내 한국어가 먼저 보이고 일본어 음성이 나오는지, 뜻이 맞는지 듣는다.
3. 긴 답이 나올 질문을 보내고 재생 중에 `■ 중단`을 누른다.
4. 메시지를 하나 보내고, 그 음성이 재생되는 동안 새 메시지를 보내 이전 음성이 멈추는지 본다.
5. `/dubOff` 뒤 메시지를 보내 음성이 없는지 확인하고 결과를 알린다.

답변 하나에 호출이 두 번(대화, 번역) 든다. 위 순서를 한 번씩 하면 대화 5회와 번역 4회, 합계 9회다. 다시 시도하면 10회를 넘으니 늘리지 않는다. 첫 소리까지의 시간은 기록만 하며 합격 수치는 없다.
