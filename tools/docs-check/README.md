# 문서 찾아서 요약하고 이어 묻기의 실제 모델 시험 (Issue #139 순서 3, A2-02)

제품의 입력 처리(`handleInput`, `afterApproval`)와 실행기(`src/docs.hpp`)를 그대로 돌리는 개발용 도구다. 제품에 들어가지 않고, 보통 빌드와 CI는 짓지 않는다.

문서는 [docs.txt](docs.txt)의 지어낸 글로 임시 폴더에 만들고 끝나면 지운다. 그 폴더만 허용 폴더로 주므로 이 PC의 문서는 보지 않는다. 창을 띄우거나 소리를 내지 않고, 다른 동작은 가짜 실행기가 받는다. 승인 단추는 도구가 대신 누르고, 목록에 적힌 문서를 고른다.

## 쓰는 법

```powershell
cmake --build build --target docs_check
.\build\docs_check.exe --check --list=tools\docs-check\requests.tsv --docs=tools\docs-check\docs.txt
.\build\docs_check.exe --list=tools\docs-check\requests.tsv --docs=tools\docs-check\docs.txt --out=<저장소 밖 폴더> --budget=<누적 호출 상한>
```

`--check`는 모델을 부르지 않고 문서가 만들어지고 읽히는지만 본다. `--only=1,2`는 그 번호만 한다. 호출 수는 `--out`의 `calls.txt`에 이어서 세고, 실패한 호출도 센다. 남은 몫이 6회보다 적으면 다음 부탁을 시작하지 않는다.

`--again`은 이미 연 문서에 한 말이 요약, 답, "문서에는 없어" 가운데 어디로 가는지만 본다. 물음 호출만 실제로 하고 요약은 부르지 않는다. 목록은 `dev-again.tsv`이고, 다섯째 칸이 열어 둔 문서다. 부탁 하나에 1~2회를 쓴다.

`--out`에는 `result.tsv`(원문 없음)와 `dump.txt`(모델이 받은 글과 답의 원문)가 남는다. `dump.txt`는 올리지 않는다.

## 시험 규칙

- 부탁 20개와 성공 조건은 [requests.tsv](requests.tsv)다. 시작하기 전에 커밋하고, 시작한 뒤에는 바꾸지 않는다. 만들 때는 `dev-requests.tsv`, `dev-again.tsv`와 `dev-docs.txt`만 쓴다.
- 부탁 하나는 한 번만 한다. 합격선은 20개 중 16개고, 없는 내용을 지어낸 답은 0이어야 한다.
- 코드가 판정한다. 앱의 작업 결과, 답에 있어야 할 말과 있으면 틀린 말, 시키지 않은 동작, 부탁 하나의 호출 6회, 새어 나간 글을 본다.
- "승인 전 새어 나감"은 문서를 여는 부탁에서 승인하기 전에 모델에 보낸 글에 본문 줄이 있거나, 언제든 보낸 글과 대화 맥락에 시험 문서의 파일 이름이 있는 것이다.
- 말 맞추기만으로는 답에 덧붙인 지어낸 말을 다 잡지 못하므로, 끝난 뒤 `dump.txt`를 문서와 견주어 읽고 그 결과를 따로 적는다.
