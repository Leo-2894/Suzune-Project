# 메신저가 깜빡임 신호를 보내는지 보기 (Issue #159 순서 0)

작업 표시줄에서 앱이 깜빡이면 그 앱의 실행 파일 이름과 시각을 파일 하나에 한 줄씩 적는다. 제품에 들어가지 않는 작은 프로그램이고 창도 소리도 없다.

- **적는 것:** `2026-01-02 03:04:05<탭>Example.exe`. 계속 깜빡이는 앱은 1분에 한 줄이다.
- **하지 않는 것:** 창 제목, 알림의 내용, 보낸 사람을 읽지 않는다. 화면을 보지 않는다. 인터넷에 연결하지 않는다. 자동으로 켜지게 등록하지 않는다.

**사용자의 PC에서는 사용자에게 물은 뒤에만 켠다.**

```powershell
cmake --build build --target flash_probe
Start-Process -WindowStyle Hidden .\build\flash_probe.exe -ArgumentList '"--out=<적을 파일>"'
.\build\flash_probe.exe --stop
```

`--stop`이 `stopped`를 찍으면 꺼진 것이다. 끄지 않아도 24시간 뒤, 또는 로그아웃하면 끝난다. 켜져 있는지는 `Get-Process flash_probe`로 본다.

결과를 GitHub에 올릴 때는 메신저마다 "신호가 옴/안 옴"만 적는다. 파일은 올리지 않는다. 적힌 것이 없는 메신저는 "안 옴"이 아닐 수 있다: 그동안 새 알림이 왔는지 사용자에게 묻는다.
