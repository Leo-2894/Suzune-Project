# 묶음 만들기 측정 (Issue #142 A3-03)

`requests.tsv`의 부탁 20개를 앱 그대로의 묶음 만들기 결정(`decideBundle`: 결정 1회, 형식 오류면 한 번 더)으로 바꿔 기대와 견준다. 저장·실행·PC 읽기는 하지 않는다.

```powershell
.\build\suzune.exe --bundle-eval-run --eval-model=gpt-6-luna --eval-budget=40 --eval-input=tools\bundle-eval\requests.tsv --eval-out=debug\bundle-eval\result.tsv
```

판정 규칙(실호출 전에 정함):

- 부탁이 `.` 명령이고 묶음 만들기로 가야 한다(`bundles::route`가 Make). 안 가면 실패.
- 이름(끝의 "모드"·"묶음"과 빈칸·대소문자를 뺀 것)이 같고, 항목의 개수·순서·종류·자리가 모두 같아야 성공. 대상은 빈칸·대소문자를 뺀 포함 관계로 본다. 타이머는 분으로 센다(1시간 = 60).
- `none`은 못 한다고 답해야 성공(창 닫기·PC 끄기·메일 보내기, 매일 정한 시각).
- 형식 오류가 두 번이거나 연결이 실패하면 실패. 실패도 모두 센다.
- 합격선 18/20. 실패한 문장에만 맞춘 코드는 넣지 않는다.

결과 TSV에는 문장과 모델이 정한 값이 들어 있어 저장소 밖 `debug/`에만 둔다.

## 실제 앱 놓기 (A3-04)

`--bundle-place-run`은 실제 앱을 묶음 실행 그대로(실행 전 검사, 이미 열린 창 쓰기, 실행, 놓기, 다시 재기) 하나씩 열고 놓는다. 모델은 부르지 않는다. 창을 띄우고 옮기므로 사용자가 허락한 시간에만 돌린다. 앱 목록과 결과는 저장소 밖 `debug/`에만 둔다.

```powershell
.\build\suzune.exe --bundle-place-run --eval-input=debug\bundle-place\apps.tsv --eval-out=debug\bundle-place\result.tsv
```

입력 한 줄은 `앱 이름<TAB>자리(left|right|max|saved)<TAB>저장한 위치 l,t,r,b(saved 만)`다.
