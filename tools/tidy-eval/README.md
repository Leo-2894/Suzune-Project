# 폴더 정리 만들기 측정 (Issue #142 A3-05)

`requests.tsv`의 부탁 10개를 앱 그대로의 정리 만들기 결정(`decideTidy`: 결정 1회, 형식 오류면 한 번 더)으로 바꿔 기대와 견준다. 폴더를 읽거나 파일을 옮기지 않는다. 모델에는 부탁 문장만 가고 파일 이름은 가지 않는다.

```powershell
.\build\suzune.exe --tidy-eval-run --eval-model=gpt-6-luna --eval-budget=20 --eval-input=tools\tidy-eval\requests.tsv --eval-out=debug\tidy-eval\result.tsv
```

판정 규칙(실호출 전에 정함):

- 부탁이 `.` 명령이고 폴더 정리로 가야 한다(`tidy::route`가 Make). 안 가면 실패.
- 폴더는 빈칸·대소문자를 뺀 포함 관계로 보고, 기준(`type` 종류별, `month` 달별)은 정확히 같아야 성공. 기준을 말하지 않은 부탁은 `type`이다.
- `none`은 못 한다고 답해야 성공(파일 지우기, 내용·이름의 뜻으로 나누기).
- 형식 오류가 두 번이거나 연결이 실패하면 실패. 실패도 모두 센다.
- 합격선 9/10. 실패한 문장에만 맞춘 코드는 넣지 않는다.

결과 TSV에는 문장과 모델이 정한 값이 들어 있어 저장소 밖 `debug/`에만 둔다.
