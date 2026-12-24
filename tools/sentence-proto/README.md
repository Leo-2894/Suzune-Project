# 긴 답도 빨리 말하기: 재는 시제품 (Issue #168 순서 0, 머지하지 않음)

제품의 동작은 바꾸지 않는다. `src/`는 그대로 쓰고, 이 폴더와 `tests/sentence_tests.cpp`만 더했다.

| 파일 | 하는 일 |
|---|---|
| `interleave.hpp` | "문장마다"의 지시와, 번갈아 온 한국어·일본어를 가르는 `Reader` |
| `measure.hpp` | 호출을 세고 막는 층(`Tap`), 두 방법 부르기(`Runner`), 시간 기록과 B 자료(`run`) |
| `main.cpp` | 실행 파일 `sentence_proto`. 실제 모델과 VOICEVOX를 쓴다 |
| `fake.hpp` | 시험용 가짜 서버(127.0.0.1) |

## 돌리는 법

`--out`은 git에서 제외되는 폴더(`debug/` 아래)로 준다. 한 폴더에는 한 번만 돈다.

```
sentence_proto --set=effort   --effort=none,low --persona=<캐릭터 파일> --reading-file=<표기 / 가나 / 보통 낱말> --out=<폴더>
sentence_proto --set=pairs    --effort=<받아 준 값> --list=<말 목록> --sha256=<목록의 sha256> --persona=… --reading-file=… --out=<폴더>
sentence_proto --set=pairs    --short-only --list=… --sha256=… --persona=… --reading-file=… --out=<폴더>
sentence_proto --set=sentence [--effort=<마더가 알려 준 값>] --list=… --sha256=… --persona=… --reading-file=… --out=<폴더>
```

- `--check`를 붙이면 목록과 음성 엔진만 확인하고 모델을 부르지 않는다. ChatGPT 연결 파일도 열지 않는다.
- 호출 상한은 묶음마다 코드에 있다: `effort` 3, `pairs` 50, `sentence` 50과 번역 예비 7. 합치면 110이다.
- 모델은 `gpt-6-luna` 하나로 고정했다. 실패는 한 번으로 세고 다시 부르지 않는다. 이어서 세 번 실패하면 멈추고, 그때까지의 결과는 파일로 남긴다.
- 음성은 이 도구가 빈 포트로 새로 켠 VOICEVOX로 만들고 파일로만 남긴다. 끝나면 그것만 끈다.

## 나오는 것

| 자리 | 파일 | 누가, 언제 |
|---|---|---|
| `first/` | `pairs-effort.json`, `pairs-sentence.json` | B, 처음 |
| `second/` | `answers-sentence.json` | B, 10쌍의 표를 고정한 뒤. 쌍과 함께 주면 같은 글이 겹쳐 방법이 드러난다 |
| `later/` | `times-*.json`, `key-*.json` | B, 표를 모두 고정한 뒤 |
| 폴더 바로 아래 | `summary.txt`(id, 시간, 수, sha256), `records.json`, `arrivals.json`, `requests.txt`, `wav/` | A의 기록. 뒤의 넷에는 주고받은 글이 있어 올리지 않는다 |

모든 때는 요청을 만들기 시작한 때부터의 ms다. "첫 소리"는 첫 조각의 음성이 다 만들어진 때, "빈 시간"은 앞 소리가 끝난 뒤 다음 소리가 시작될 때까지다. 다음 소리는 앞 소리가 끝난 때와 그 조각이 만들어진 때 가운데 늦은 때에 시작한다.

## 정해 둔 것과 한계

- 답 점검에 걸리면 걸린 문장부터 보이지도 말하지도 않고, 다시 부르거나 번역하지 않는다. 그 답의 줄(작업·기억·알림)도 버린다.
- 위기 대화와 정체·설정을 떠보는 말은 다 받아 점검한 뒤 한꺼번에 내보낸다.
- 일본어가 빠지면 빠진 묶음부터는 온 일본어도 쓰지 않고, 답이 끝난 뒤 남은 한국어를 한 번 번역한다. 가운데서 빠지면 그만큼 조용하다.
- 번역에는 생각하는 정도를 보내지 않는다(제품과 같음).
- 답이 백틱 없이 `[ja]`나 `[ko]`를 글로 보여 주면 표시로 읽는다.
- 멈춘 뒤 이어서 도는 기능은 없다.
