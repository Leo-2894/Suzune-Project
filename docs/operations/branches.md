# GitHub 브랜치 운영

## 분기와 PR 대상

| 분기 기준 | 임시 작업 브랜치 | PR 대상 |
|---|---|---|
| 최신 `origin/develop` | `feat/<영역>/<작업ID>-<이름>` | `develop` |
| 최신 `origin/develop` | `fix/<영역>/<작업ID>-<이름>` | `develop` |
| 승인된 통합 브랜치 | 동일한 feat/fix 이름 형식 | `integration/<기능>` |
| `develop` | `integration/<기능>` | 기능 단위 통합 검증 후 `develop` |
| 릴리스 후보인 `develop` | 상시 `develop` | `main` |

장기 브랜치는 `main`과 `develop`이다. C는 작업 명세에 분기 기준과 PR 대상을 적고, A는 분기 시 실제 기준 SHA를 기록한다. 이름의 슬래시는 분류에 사용한다. 예를 들어 `feat/pc-control/31-window-reading`을 만들 때 `feat`나 `feat/pc-control`이라는 브랜치는 만들지 않는다.

개별 작업이 독립적으로 빌드되고 검증되면 각각 `develop` PR로 제출한다. 여러 변경을 함께 검증할 필요가 있을 때 C는 통합 대상과 하위 작업, 통합 완료 기준을 명세에 적는다. 승인된 범위에서 A가 임시 통합 브랜치를 준비한다.

## 작업 브랜치 수명

1. A는 원격 기준을 확인한 뒤 작업 브랜치를 만든다. 한 작업에 브랜치 하나와 PR 하나를 사용한다.
2. A는 제출 HEAD를 push하고 검증 증거를 PR에 연결한다. B 평가가 진행 중일 때는 해당 제출을 고정한다.
3. 반려되면 같은 브랜치와 PR에 수정 커밋을 추가한다. 초기 운영에서는 공유 이력 재작성을 피하고, 기준을 갱신한 경우 새 HEAD와 재검증 범위를 기록한다.
4. B는 평가와 머지를 [하네스](harness.md)에 따라 진행한다. 머지 직전에 PR 대상, 제출 SHA와 필수 검사를 확인한다. GitHub CLI를 사용하는 경우 `--match-head-commit`으로 평가한 SHA를 지정할 수 있다.
5. 머지와 통합 검증이 끝나면 B가 작업 브랜치의 정리를 맡는다. 열린 PR의 기준·제출로 사용되는지, 다른 작업이 의존하는지, 관련 로컬 worktree에 보존할 변경이 있는지 확인한다. 조건을 충족한 브랜치부터 수동으로 정리한다.
6. 통합 브랜치는 그 브랜치를 대상으로 한 하위 작업과 `develop` 반영, 통합 검증을 마친 뒤 정리한다. `main`과 `develop`은 계속 유지한다. 포기한 작업은 PR에 종료 이유와 남길 변경의 위치를 먼저 기록한다.

## GitHub 설정 준비

저장소를 연결한 뒤 현재 플랜에서 가능한 보호 설정을 확인한다. `main`과 `develop`에 PR 경유와 필요한 검사를 적용하는 것을 목표로 한다. 사용자 명시 승인은 PR·제출 SHA·대상 브랜치에 묶어 기록한다. A/B가 같은 GitHub 계정을 쓴다면 B의 기록은 별도 계정의 GitHub 승인과 구분한다. 초기에는 통합 검증 이후에 브랜치를 정리할 수 있도록 자동 삭제를 적용하기 전에 수동 루프를 확인한다.

[GitHub 브랜치 삭제·복원](https://docs.github.com/en/repositories/configuring-branches-and-merges-in-your-repository/managing-branches-in-your-repository/deleting-and-restoring-branches-in-a-pull-request), [GitHub CLI 머지 옵션](https://cli.github.com/manual/gh_pr_merge)
