# 일본어 음성 엔진 비교 (Issue #111)

2026-12-11 비교 기록이다. 앱에 엔진을 넣지 않았고 제품 코드와 설치 파일은 바꾸지 않았다. 앱의 현재 음성은 [일본어 더빙](dubbing.md)의 Kokoro 그대로다.

## 권장: VOICEVOX

- CPU에서 가장 빠르다(6문장 합계 4.2초, Kokoro 8.5초).
- 남성·여성 목소리와 감정 스타일(ツンツン, ツンギレ, わーい 등)이 따로 있어 캐릭터별로 고를 수 있다.
- 엔진 동봉 약관이 앱에 넣어 재배포하는 것을 허용한다.

**음질이 더 자연스러운지는 판정하지 않았다.** 사용자가 `듣기.html`을 듣고 정한다.

앱에 넣을 때의 위험:

| 위험 | 내용 |
|---|---|
| 크기 | 내려받기 약 1.8GB, 설치 약 2.2GB, 메모리 최대 약 1.4GB (Kokoro는 213MB / 508MB / 0.6GB) |
| 크레딧 의무 | 쓰는 목소리마다 `VOICEVOX:四国めたん` 같은 표기를 앱에 넣어야 한다 |
| 목소리별 금지 용도 | 사용자가 만드는 대화 내용도 각 목소리 약관을 따라야 한다 |
| 재배포 문구 불일치 | 엔진 동봉 약관은 앱에 넣어 재배포를 허용하지만, [소프트웨어 약관](https://voicevox.hiroshiba.jp/term/)은 무단 재배포를 금지한다. 설치 파일에 동봉하기 전에 확인이 필요하다. 사용자 PC에서 공식 배포처로부터 받게 하면 이 위험이 작다 |
| LGPL | 엔진은 LGPL v3(별도 라이선스와 이중)다. 별도 프로세스로 실행하고 고지를 함께 둬야 한다 |
| 알려진 목소리 | 널리 쓰이는 VOICEVOX 캐릭터 목소리라, 원작 캐릭터의 목소리와는 다르게 들린다 |

## 후보

| 후보 | 버전 | 목소리를 정하는 방법 |
|---|---|---|
| Kokoro (현재, 비교 기준) | 앱의 설치본 | 공개 음색을 섞은 프리셋 |
| VOICEVOX | engine 0.26.2 windows-cpu | 캐릭터와 스타일 선택 |
| AivisSpeech | Engine 1.3.1, 기본 모델 まお·コハク | 모델과 스타일 선택 |
| Irodori-TTS | v5 Small int8 (코드 `671c62b`) | 목소리와 말투를 일본어 설명문으로 지정 |

다섯 번째 후보는 넣지 않았다. 승인된 내려받기 목록이 이 네 가지였다. 실존 성우·작품 음성의 참조·복제는 어느 후보에도 쓰지 않았다.

## 측정

AMD Ryzen 9 8940HX, RAM 31GB, **CPU만** 사용. 같은 일본어 6문장을 한 번씩 합성했고, 시간은 문장 하나의 합성 요청부터 WAV를 받을 때까지다. 준비 시간은 엔진·모델을 올리는 시간이고, 메모리는 프로세스 트리의 최대 작업 집합 합이다.

| 문장 | Kokoro | VOICEVOX | AivisSpeech | Irodori |
|---|---|---|---|---|
| 1 메구밍 인사 | 2.8초 | 1.3초 | 2.1초 | 36.7초 |
| 2 메구밍 부탁 | 1.7초 | 0.8초 | 1.3초 | 25.3초 |
| 3 바쿠고 부탁 | 1.2초 | 0.5초 | 1.1초 | 17.8초 |
| 4 바쿠고 의견 충돌 | 1.5초 | 0.8초 | 1.5초 | 25.2초 |
| 5 나루토 자기소개 | 0.7초 | 0.4초 | 0.7초 | 15.8초 |
| 6 토모야 자기소개 | 0.7초 | 0.4초 | 0.7초 | 13.4초 |
| **합성 시간 합계** | **8.5초** | **4.2초** | **7.5초** | **134.2초** |
| 만든 음성 길이 합계 | 46.0초 | 41.4초 | 47.4초 | 51.8초 |
| 준비 시간 | 1.6초 | 2.6초 | 18.8초 | 8.5초 |
| 최대 메모리 | 628MB | 1,359MB | 2,866MB | 7,678MB |

Irodori는 음성 길이의 2~3배 시간이 걸려 CPU만으로는 대화에 쓰기 어렵다. GPU에서는 재지 않았다.

| 크기·설치 | Kokoro | VOICEVOX | AivisSpeech | Irodori |
|---|---|---|---|---|
| 내려받기 | 약 213MB | 약 1.8GB | 약 1.5GB (엔진 222MB + 첫 실행 때 모델) | 약 2.1GB (모델 1.8GB + 파이썬 패키지 0.3GB) |
| 설치 후 | 약 508MB | 약 2.2GB | 약 2.2GB | 약 3.2GB (파이썬 자체 제외) |
| 새 PC에 필요한 것 | 앱의 **음성 설치** | 7z를 풀고 `run.exe` 실행. 관리자 권한 불필요 | 같음. 첫 실행에 인터넷 필요(이번에는 준비까지 141초) | Python 3.12 이상, PyTorch 등 패키지, 모델 |

Kokoro 크기는 [일본어 더빙](dubbing.md)의 값이다. 이번에 내려받은 크기는 누적 약 5.4GB다(승인 상한 10GB).

## 이용 조건

| 항목 | Kokoro | VOICEVOX | AivisSpeech | Irodori |
|---|---|---|---|---|
| 앱이 사용자 PC에 설치 | 가능 (이미 하고 있다) | 가능 | 가능 | 가능 |
| 설치 파일에 동봉 | 가능 (Apache-2.0 고지) | 엔진 약관은 허용, 소프트웨어 약관 문구와 다름. 목소리 모델 동봉의 목소리별 조건은 **미확인** | LGPL·GPL·**AGPL** 부품 때문에 조건 검토 필요 | 코드·모델은 MIT. 의존 패키지 라이선스는 **미확인** |
| 크레딧 의무 | 라이선스 고지 | **있음** (목소리별 표기) | 없음 | MIT 고지 |
| 상업 이용 | 가능 | 가능 (크레딧 표기 조건) | 가능 | 가능 |
| GPL 계열 | GPL 전용 부품 없음 ([THIRD_PARTY.md](../../THIRD_PARTY.md)) | LGPL (엔진, soxr, libsndfile, mpg123, lame) | LGPL-3.0, **GPL 부품 포함** (`Distance`, `cmudict` GPLv3+), **AGPL-3.0 부품 포함** (`style-bert-vits2`) | 의존 패키지 전수 확인 **미확인** |

VOICEVOX·AivisSpeech의 GPL 계열 항목은 각 배포본에 든 의존성 라이선스 목록(`dependency_licenses.json`)에서 확인했다.

### Kokoro

- 모델 [Kokoro-82M](https://huggingface.co/hexgrad/Kokoro-82M): Apache-2.0. 앱이 설치하는 부품은 [THIRD_PARTY.md](../../THIRD_PARTY.md).

### VOICEVOX

- 엔진 [voicevox_engine](https://github.com/VOICEVOX/voicevox_engine): LGPL v3와, 소스 공개가 필요 없는 별도 라이선스의 이중 라이선스.
- 엔진 동봉 약관(`terms_of_service.md`): 상업·비상업 가능, 앱에 넣어 재배포 가능. 생성 음성은 각 목소리 약관을 따르고 그 의무를 제3자에게도 알려야 한다. 역공학 금지, `VOICEVOX` 크레딧 필요.
- [소프트웨어 약관](https://voicevox.hiroshiba.jp/term/): 상업 가능, 크레딧 필요, 무단 재배포 금지.
- 四国めたん [약관](https://zunko.jp/con_ongen_kiyaku.html): 앱 정보 화면에 크레딧. 크레딧 없는 상업 이용은 유료 계약. 공서양속 위반, 정치·종교, 특정 개인·단체의 비판·지지, 허위 정보, 성인 업종, 반사회 세력 이용 금지. 재배포는 언급 없음.
- 玄野武宏·白上虎太郎: 엔진에 든 안내는 크레딧 표기와 상업·비상업 이용 가능. [상세 약관](https://www.virvoxproject.com/voicevoxの利用規約)은 접속 오류(503)로 **미확인**.

### AivisSpeech

- 엔진 [AivisSpeech-Engine](https://github.com/Aivis-Project/AivisSpeech-Engine): LGPL-3.0. 소프트웨어 크레딧은 필요 없다.
- 배포본에 든 `style-bert-vits2` 2.7.0은 [AGPL-3.0](https://github.com/tsukumijima/Style-Bert-VITS2/blob/2ab7678425bb47aad188033a2774384282457812/LICENSE)이다(목록의 라이선스 이름 칸은 `UNKNOWN`, 본문이 AGPL). AGPL은 배포뿐 아니라 네트워크로 서비스를 제공할 때도 소스 제공 의무가 있어, 앱에 넣기 전에 검토해야 한다.
- 기본 모델 まお·コハク: [ACML 1.0](https://github.com/Aivis-Project/ACML/blob/master/ACML-1.0.md). 이용·복제·개변·재배포와 상업 이용 가능, 크레딧 선택. 화자 사칭·공식 오인, 화자 이미지 훼손, 실존 인물 비방, 허위 정보, 기만 광고, 정치·종교·음모론 선전, 범죄 이용 금지.
- 첫 실행에 받는 일본어 BERT [deberta-v2-large-japanese-char-wwm-onnx](https://huggingface.co/tsukumijima/deberta-v2-large-japanese-char-wwm-onnx): CC BY-SA 4.0.

### Irodori-TTS

- 코드 [Irodori-TTS](https://github.com/Aratako/Irodori-TTS): MIT.
- 모델 [Irodori-TTS-v5-Small-Quantized](https://huggingface.co/Aratako/Irodori-TTS-v5-Small-Quantized): MIT와 윤리 제한(동의 없는 사칭 금지, 허위 정보 금지, 우연히 실존 인물과 닮을 수 있음, 책임 면제).
- 코덱 [Semantic-DACVAE-Japanese-32dim](https://huggingface.co/Aratako/Semantic-DACVAE-Japanese-32dim): MIT.
- 토크나이저와 파이썬 의존 패키지의 라이선스는 **미확인**.

## 문장별 설정

| 문장 | Kokoro | VOICEVOX | AivisSpeech |
|---|---|---|---|
| 1 메구밍 인사 | female-mid, normal | 四国めたん ツンツン, 억양 1.3 | まお ノーマル, 억양 1.3 |
| 2 메구밍 부탁 | female-mid, normal | 四国めたん ノーマル | まお おちつき |
| 3 바쿠고 부탁 | male-mid | 玄野武宏 ツンギレ, 억양 1.2 | コハク ノーマル(여성), 억양 1.3 |
| 4 바쿠고 의견 충돌 | male-mid | 玄野武宏 ツンギレ, 억양 1.2 | コハク ノーマル(여성), 억양 1.3 |
| 5 나루토 자기소개 | male-mid, fast | 白上虎太郎 わーい, 속도 1.1 | コハク ノーマル(여성), 속도 1.1 |
| 6 토모야 자기소개 | male-mid, normal | 玄野武宏 ノーマル | コハク ノーマル(여성) |

AivisSpeech 기본 모델에는 남성 목소리가 없어 남성 문장도 여성 목소리다. 남성 모델은 따로 받아야 하며 이번 범위에 없었다.

Irodori (40 steps, seed 7, 참조 음성 없음):

| 문장 | 목소리 설명 | 말투 설명 |
|---|---|---|
| 1 | 高めの声の十代の少女。はきはきとした張りのある声。 | 自信満々に、芝居がかった調子で力強く名乗る。 |
| 2 | 위와 같음 | 丁寧に、やさしく落ち着いて話す。 |
| 3 | 少ししゃがれた若い男性の声。声が大きく荒っぽい。 | ぶっきらぼうに、怒鳴るように言う。 |
| 4 | 위와 같음 | 挑発的に、いら立った調子で言う。 |
| 5 | 元気な少年の声。やや高めで張りがある。 | 明るく、勢いよく話す。 |
| 6 | 落ち着いた若い男性の声。やや低め。 | 気だるげに、さらっと話す。 |

Irodori의 워터마크 패키지(SilentCipher)는 받지 않아, 이번에 만든 음성에는 워터마크가 없다.

## 확인하지 못한 것

- 자연스러움·감정 표현의 청취 평가(사람이 듣지 않았다).
- 음량을 맞추지 않았다. VOICEVOX 파일은 다른 후보보다 작게, AivisSpeech 파일은 최대 음량까지 차게 나온다.
- 각 문장은 한 번씩만 쟀다. 성능이 낮은 PC와 GPU에서는 재지 않았다.
