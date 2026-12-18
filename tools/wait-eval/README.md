# 기다리기 부탁 측정 (Issue #142 A3-01)

`requests.tsv`의 부탁 20개를 앱 그대로의 기다리기 결정(`decideWait`: 결정 1회, 형식 오류면 한 번 더)으로 바꿔 기대와 견준다. 실행과 PC 읽기는 하지 않는다.

```powershell
.\build\suzune.exe --wait-eval-run --eval-model=gpt-6-luna --eval-budget=40 --eval-input=tools\wait-eval\requests.tsv --eval-out=debug\wait-eval\result.tsv
```

판정 규칙(실호출 전에 정함):

- 부탁이 `.` 명령이고 기다리기로 가야 한다(`waits::asks`). 안 가면 실패.
- 조건의 종류와 값, 할 일의 개수·순서·동작이 모두 같아야 성공. 대상은 빈칸·대소문자를 뺀 포함 관계로 보고, `*`는 아무 대상(알릴 말을 사용자가 정하지 않은 알리기).
- `none`은 못 한다고 답해야 성공(확인이 필요한 일, 네 조건 밖의 조건).
- 형식 오류가 두 번이거나 연결이 실패하면 실패. 실패도 모두 센다.
- 합격선 18/20. 실패한 문장에만 맞춘 코드는 넣지 않는다.

결과 TSV에는 문장과 모델이 정한 값이 들어 있어 저장소 밖 `debug/`에만 둔다.
