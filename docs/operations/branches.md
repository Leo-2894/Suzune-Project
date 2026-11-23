# GitHub 브랜치 운영

저장소는 `https://github.com/Leo-2894/Suzune-Project` (비공개)다.

## 분기와 PR 대상

| 분기 기준 | 작업 브랜치 | PR 대상 |
|---|---|---|
| 최신 `origin/develop` | `feat/<영역>/<작업ID>-<이름>` | `develop` |
| 최신 `origin/develop` | `fix/<영역>/<작업ID>-<이름>` | `develop` |
| 승인된 통합 브랜치 | 같은 feat/fix 이름 형식 | `integration/<기능>` |
| `develop` | `integration/<기능>` | 기능 단위 통합 검증 후 `develop` |
| 릴리스 후보인 `develop` | 상시 `develop` | `main` |

상시 브랜치는 `main`과 `develop`이다. 작업 ID는 작업 명세 Issue 번호다. C는 명세에 분기 기준과 PR 대상을 적고, A 개발 세션은 분기한 실제 SHA를 PR에 적는다.

이름의 슬래시는 분류다. 부모·자식 브랜치나 권한 구조가 아니다. `feat/pc-control/31-window-reading`을 만들 때 `feat`나 `feat/pc-control`이라는 브랜치는 만들지 않는다. Git은 같은 이름을 브랜치와 폴더로 함께 둘 수 없다.

통합 브랜치는 여러 작업을 함께 올려야만 검증되는 경우에만 쓴다. C가 통합 대상, 하위 작업, 통합 완료 기준을 명세에 적고 사용자가 승인한 뒤에 A 개발 세션이 만든다. 독립적으로 빌드·검증되는 작업은 각각 `develop` PR로 낸다.

## 작업 브랜치 수명

1. A 개발 세션이 `git fetch origin` 후 분기 기준에서 작업 브랜치를 만든다. 작업 하나에 브랜치 하나, PR 하나다.
2. A 개발 세션이 제출 HEAD를 push하고 PR 본문에 검증 증거를 적는다. 평가하는 동안 그 브랜치에 push하지 않는다.
3. 반려되면 같은 브랜치와 PR에 수정 커밋을 추가한다. 강제 push와 이력 재작성은 하지 않는다. 대상 브랜치와 충돌하면 대상 브랜치를 작업 브랜치에 병합한다.
4. 머지는 마더가 `gh pr merge <번호> --merge --match-head-commit <평가한 SHA>`로 한다. 병합 커밋 방식이라 평가한 커밋이 대상 브랜치 이력에 그대로 남는다. `develop`·`main` 대상은 마더가 변경 내용을 설명한 뒤 사용자가 마더 세션에 `승인`을 입력해야 훅이 통과시킨다([하네스](harness.md#승인)).
5. 머지 순서는 작업 브랜치 → (`integration/<기능>` →) `develop` → `main`이다. `main` 승격은 여러 작업을 묶어 별도 PR로 평가하고 승인받는다. 릴리스 전까지 승격하지 않는다(승격 기준은 제품 단계 결정으로 남긴다).
6. 머지와 통합 확인이 끝나면 마더가 작업 브랜치를 지운다(`git push origin --delete <브랜치>`). 지우기 전에 열린 PR의 기준이나 제출로 쓰이는지, 다른 작업이 의존하는지 확인한다. 통합 브랜치는 하위 작업과 `develop` 반영, 통합 검증을 마친 뒤 지운다. 포기한 작업은 PR에 종료 이유와 남길 변경의 위치를 적고 닫은 뒤 지운다. 머지·종료된 작업의 원격 브랜치는 마더가 위처럼 지운다. 이 PC의 로컬 브랜치와 `.claude/worktrees/` 폴더는 다른 세션의 작업 폴더가 섞여 있고 지우면 되돌리기 어려워 사용자가 목록을 보고 직접 정리한다(정리 주체는 사용자, 시점은 작업 종료 뒤. 세션이 일괄 삭제하지 않는다).

## GitHub 설정 상태 (2026-11-13 확인)

- 브랜치 보호와 룰셋: 사용할 수 없다. Free 플랜의 비공개 저장소에서 두 API가 `403 Upgrade to GitHub Pro or make this repository public`을 돌려준다. 필수 검사도 지정할 수 없다. 대신하는 로컬 장치와 한계는 [하네스](harness.md)에 있다.
- 모든 세션은 같은 GitHub 계정을 쓴다. PR 작성자는 자기 PR을 GitHub에서 승인할 수 없으므로 B 판정은 PR 댓글로 남기고, GitHub의 리뷰 승인 기능과 구분한다.
- 머지 후 브랜치 자동 삭제: 꺼 둔다. 수동 루프를 확인한 뒤 켤지 정한다.
- CI: 없다. 실행되지 않는 검사를 필수로 지정하지 않는다.

[GitHub CLI 머지 옵션](https://cli.github.com/manual/gh_pr_merge), [GitHub 브랜치 삭제·복원](https://docs.github.com/en/repositories/configuring-branches-and-merges-in-your-repository/managing-branches-in-your-repository/deleting-and-restoring-branches-in-a-pull-request)
