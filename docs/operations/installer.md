# 설치 프로그램

개발 도구가 없는 Windows 10·11(x64) PC 에 Suzune 를 설치해 쓰기 위한 설치 파일이다(Issue #105). 본인 확인용이며 **외부에 공개 배포하지 않는다.** 코드 서명과 자동 업데이트는 없다.

## 설치 파일 만들고 받기

GitHub Actions 의 `installer` 작업이 만든다. 설치에 관한 파일(`installer/`, `CMakeLists.txt`, `src/layout.hpp`, `src/voiceinstall.hpp`, `src/kokoro.hpp`, 작업 파일)이 바뀐 PR 에서 돌고, 필요하면 직접 실행한다.

1. GitHub 저장소 → **Actions** → **installer**. 새로 만들려면 **Run workflow**.
2. 성공한 실행을 열고 아래 **Artifacts** 의 `SuzuneSetup` 을 받는다(14일 보관).
3. 압축을 풀면 `SuzuneSetup-<버전>.exe` 가 있다.

PowerShell:

```powershell
gh run download --name SuzuneSetup --dir "$env:USERPROFILE\Downloads\SuzuneSetup"
```

버전은 `CMakeLists.txt` 의 `project(Suzune VERSION …)` 이다. 새 버전을 낼 때 이 값을 올린다.

## 설치

1. `SuzuneSetup-<버전>.exe` 를 실행한다. 서명이 없어서 Windows SmartScreen 이 "Windows의 PC 보호" 창을 띄울 수 있다. **추가 정보 → 실행**을 누른다.
2. 관리자 권한은 필요 없다. `%LOCALAPPDATA%\Programs\Suzune` 에 현재 사용자용으로 설치한다. 바탕화면 바로 가기는 고를 때만 만든다.
3. 시작 메뉴의 **Suzune** 로 켠다. 처음에는 연결 화면(⚙)에서 공급자를 연결한다.

- **Visual C++ 재배포 패키지는 설치하지 않아도 된다.** 앱은 런타임을 실행 파일에 넣어 빌드하고, 일본어 음성이 쓰는 DLL 은 설치 폴더의 `vcrt` 에 담아 음성 설치 때 앱 전용 파이썬 옆에 둔다. 음성 설치는 [일본어 더빙](dubbing.md#음성-설치-issue-103)의 방법 그대로다.
- **WebView2 런타임**이 없으면(Windows 11 에는 기본으로 있다) 설치 주소를 창으로 알리고 Edge/Chrome 앱 창으로 대신 연다.
- 켜지지 못하면(포트를 다른 프로그램이 쓰는 경우 등) 이유를 창으로 알린다. 이미 켜져 있으면 그렇다고 알린다.

## 업그레이드와 제거

- 새 설치 파일을 그대로 실행하면 같은 자리에 덮어 설치한다. 설치 전에 Suzune 를 끈다.
- 제거: Windows **설정 → 앱 → 설치된 앱 → Suzune → 제거**.
- **업그레이드와 제거는 사용자 데이터를 건드리지 않는다.** 남는 곳은 두 곳이다.

| 위치 | 내용 |
|---|---|
| `%APPDATA%\Suzune` | 연결 정보(ChatGPT 토큰), 설정, 추가한 캐릭터, 기억, 아바타(`avatars`), `/debug` 기록(`debug`) |
| `%LOCALAPPDATA%\Suzune` | 설치한 일본어 음성(`kokoro`, 약 500MB), 앱 창의 화면 데이터(`WebView2`) |

완전히 지우려면 앱을 제거한 뒤 두 폴더를 직접 지운다.

## 저장소에서 빌드해 쓰는 것과 다른 점

설치 폴더의 `installed.txt` 가 있으면 앱은 설치 폴더의 상위 폴더를 읽거나 쓰지 않는다.

| | 저장소에서 빌드(`build.cmd`) | 설치본 |
|---|---|---|
| `/debug` 저장 | `<저장소>\debug` | `%APPDATA%\Suzune\debug` |
| 내장 캐릭터의 아바타 | `<저장소>\avatars`, `%APPDATA%\Suzune\avatars` | `%APPDATA%\Suzune\avatars` |
| 음성 런타임 | `<저장소>\runtime\kokoro`, `%LOCALAPPDATA%\Suzune\kokoro` | `%LOCALAPPDATA%\Suzune\kokoro` |

아바타 그림, 사용자가 만든 캐릭터, 음성 런타임은 설치 파일에 들어가지 않는다.

## 만드는 방법

| 파일 | 하는 일 |
|---|---|
| `installer/package.ps1` | 배포용 빌드(`-DSUZUNE_DIST=ON`, Release, C/C++ 런타임 정적 링크, `build-dist\`)를 하고 담을 파일만 모은다. 화면·인격·지시문은 git 이 추적하는 파일만 담는다 |
| `installer/suzune.iss` | [Inno Setup](https://jrsoftware.org/isinfo.php) 스크립트. 버전과 SHA-256 은 `.github/workflows/installer.yml` 에 고정 |
| `installer/check-deps.ps1` | 모든 `.exe`·`.dll`·`.pyd` 의 필요한 DLL 이 Windows 기본이거나 폴더 안에 있는지 확인. Debug 런타임은 실패 |
| `installer/test-install.ps1` | 저장소를 받지 않은 새 Windows 에서 설치·실행·음성 설치·업그레이드·제거를 확인. GitHub Actions 에서만 돈다 |

`build.cmd` 의 개발 빌드(Debug)는 바뀌지 않았다.

## 확인하지 못한 것

- Visual C++ 재배포 패키지가 아예 없는 실제 PC. GitHub 의 Windows 에는 이미 설치되어 있어서, 필요한 DLL 목록을 정적으로 확인하고 음성 엔진이 함께 온 DLL 을 불러오는 것을 확인하는 것으로 대신한다.
- Windows 10 실제 PC, SmartScreen 창, 설치 마법사 화면의 눈 확인.
- 함께 담은 Visual C++ DLL 은 Windows Update 가 갱신하지 않는다. 갱신하려면 새 설치 파일을 만든다.
