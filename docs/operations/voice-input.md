# 음성 입력 (누르고 말하기)

Issue #126 범위 1, 제품 명세 SZ-16. 말로 한 번 부탁하면 이 PC에서 받아써서 타이핑한 말과 똑같이 보낸다. 호출 대기(`/listen`)·이름 부르기·먼저 말 걸기는 아직 없다.

## 쓰는 법

- 입력 칸 옆 **MIC** 단추, 전역 단축키 **Ctrl+Alt+M**(다른 앱을 쓰는 중이나 투명 모드에서도), 또는 `/mic`(`/말하기`).
- 누르면 "듣는 중"이 보인다. 말하고 잠깐(약 0.9초) 조용히 있으면 멈추고 받아쓴다. 다시 누르면 듣기를 멈춘다.
- 받아쓴 글은 입력 칸에 보인 뒤 그대로 대화로 보낸다. 말소리가 없었거나(약 6초) 받아쓴 글이 지어낸 문장으로 보이면 보내지 않고 "못 들었어"를 보인다. 한 번에 최대 15초를 듣는다.
- `/`로 시작하는 말로 받아써져도 명령으로 실행하지 않는다(앞에 `/`를 하나 더 붙여 대화로 보낸다).
- 음성으로 들어온 부탁의 PC 작업(앱 실행·창 전면화·창 읽기)은 **항상 승인 칸**을 거친다. "승인", "응"이라고 말해도 승인이 아니다. 웹 검색은 타이핑과 같은 규칙(#121)이다.
- `/debug` 기록에는 음성 턴에만 "음성 입력: 예", 녹음 길이, 받아쓰기 시간(ms)이 더해진다.

## 설치

처음 쓰면 설치 동의 창이 뜬다. 단추를 누르기 전에는 아무것도 받지 않는다.

| 모델 | 받는 양 | 설치 후 | 설치 중 여유 공간 | 비고 |
|---|---|---|---|---|
| small(권장) | 약 496MB | 약 510MB | 540MB | 이 PC 기준 FLEURS 한국어 16문장 CER 13.3% |
| base(가벼움) | 약 156MB | 약 170MB | 200MB | 빠르지만 정확도가 낮다 |

- 위치: `%LOCALAPPDATA%\Suzune\whisper` (`Release\whisper-cli.exe`, `models\ggml-<모델>.bin`, `speed-ms.txt`). 받는 곳은 whisper.cpp 공식 릴리스(GitHub)와 Hugging Face, 해시는 [THIRD_PARTY](../../THIRD_PARTY.md)에 있다. 앱 설치 파일은 커지지 않는다.
- 설치가 끝나면 3초 합성음을 두 번 받아써 짧은 쪽을 `speed-ms.txt`에 남긴다. **4,000ms(`voiceinput::kSlowMs`)를 넘으면 느린 PC**로 보고 base로 바꾸기와 이름 부르기 끄기를 권한다(바꿀지는 사용자가 고른다). 기준: 이 PC(small 약 4.5초/FLEURS 한 문장, base 약 1.4초)에서 3초 소리가 4초 안에 끝나야 말이 끝난 뒤 기다림이 말한 시간보다 길지 않다.
- 다른 모델을 고르면 있던 설치를 지우고 새로 받는다. 받다 끊기면 `whisper.partial` 폴더만 남고 다음 설치가 처음부터 다시 받는다.

## 마이크와 개인정보

- 소리는 이 PC 안에서만 받아쓴다. 임시 폴더에 `suzune-voice-<번호>.wav`로 잠깐 쓰고 받아쓴 직후 지운다(실패해도 지운다). 소리를 PC 밖으로 보내거나 저장하지 않는다. 받아쓴 **글**만 타이핑한 말처럼 고른 AI 연결로 간다.
- Windows 설정 > 개인정보 > 마이크에서 데스크톱 앱의 마이크 사용이 꺼져 있으면 듣지 않고 그 이유를 보인다. 마이크가 없거나 열 수 없으면 "마이크를 열지 못했어"를 보인다.
- 받아쓰기 힌트로 지금 캐릭터 이름을 Whisper에 준다(인격 글은 주지 않는다).

## 개발용

- `SUZUNE_WHISPER_DIR=<폴더>`: 설치 대신 이 폴더의 엔진을 쓴다(설치 화면은 고정 폴더라 설치를 권하지 않는다).
- `SUZUNE_VOICE_FILE=<16kHz 단일 채널 16비트 WAV>`: 마이크 대신 이 파일을 실제 시간으로 넣는다(CI·시험용).
- `suzune.exe --stt-file-run=<wav> [--stt-hint=<이름>]`: 앱과 같은 듣기·거르기·받아쓰기를 한 번 하고 JSON 한 줄(`ok`, `text`, `why`, `recordMs`, `transcribeMs`, `modelCalled`)을 낸다. 모델이 없으면 종료 코드 2.
- `suzune.exe --voice-install-run=whisper|whisper-base`: 동의 화면 없이 설치만 한다(CI 전용).
- `node tools/voice/stt-eval.js --exe <suzune.exe> --fleurs <FLEURS ko_kr test 폴더> --tsv <test.tsv> --demand <DEMAND 폴더> [--speech <make-speech.ps1 출력>] --out <폴더> [--count 16]`: 글자 오류율 표, 말 없는 녹음(조용함·생활 소음)이 보내지지 않는지, 짧은 대답이 남는지를 `results.md`·`results.json`에 쓴다. `--speech`가 있으면 `--task-eval-run`용 `task-input.tsv`(분류 `음성`/`음성-소음`)도 만든다.
- `powershell -NoProfile -File tools\voice\make-speech.ps1 -List tools\voice\speech.tsv -Out <폴더>`: Windows 한국어 음성(SAPI)으로 시험 문장 녹음을 만든다(스피커로 소리 내지 않음).
