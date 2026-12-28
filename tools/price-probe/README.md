# 최저가 찾기를 작게 재기 (Issue #177 순서 0)

제품과 CI 밖의 도구다. 머지하지 않는다. 연결은 제품의 코드(`src/chatgpt.hpp`)로만 다루고, 모델은 `gpt-6-luna`로 정해져 있다.

- `items.tsv`: 재는 품목 10개
- `price_ask`(`main.cpp`): 폴더의 요청 본문을 둘씩 함께 보내고 답을 적는다. 상한과 시각을 넘으면 새로 보내지 않고, 보낸 것은 실패해도 다시 보내지 않는다
- `price.py`: 요청 본문 만들기, 답을 표로 바꾸기, 볼 수 있는 페이지 받아 보기. 모델을 부르지 않는다

판매처의 이름과 주소(`sites.tsv`)와 결과는 저장소에 넣지 않는다. `sites.tsv`의 한 줄은 `종류<탭>품목 번호나 *<탭>주소들`이고 종류는 비교, 쇼핑몰, 공식이다.

```powershell
cmake --build build --target price_ask
python -I tools/price-probe/price.py selftest
python -I tools/price-probe/price.py find <결과 폴더> <sites.tsv>
.\build\price_ask.exe <결과 폴더> 34 22:00
python -I tools/price-probe/price.py again <결과 폴더> 3
.\build\price_ask.exe <결과 폴더> 60 22:00
python -I tools/price-probe/price.py look <결과 폴더>
python -I tools/price-probe/price.py sum <결과 폴더>
```

`look`은 `robots.txt`를 읽을 수 있고 외부 AI에 열어 둔 페이지만 받는다. 로그인, 장바구니, 로봇 확인은 하지 않는다.
