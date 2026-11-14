# Issue tracker: GitHub

작업 명세와 이슈는 이 저장소의 GitHub Issues에 둔다. 모든 작업에 `gh` CLI를 쓴다.

- 만들기: `gh issue create --title "..." --body-file <파일>`. 작업 명세는 [양식](../../.github/ISSUE_TEMPLATE/task-spec.md)을 따른다.
- 읽기: `gh issue view <번호> --json number,title,body,labels,comments`
- 목록: `gh issue list --state open --json number,title,labels`
- 댓글: `gh issue comment <번호> --body-file <파일>`
- 닫기: `gh issue close <번호> --comment "..."`

스킬이 "이슈 트래커에 게시"라고 하면 GitHub Issue를 만든다. "관련 티켓을 가져오라"고 하면 위의 읽기 명령을 쓴다.

## 이 프로젝트의 규칙

- Issue 번호가 작업 ID다. 명세 버전은 본문 첫 줄에 적고, 범위나 완료 기준을 바꾸면 버전을 올리고 댓글에 변경 요지와 사용자 승인을 남긴다.
- `ready-for-agent` 같은 라벨은 실행 승인이 아니다. 실행 승인은 사용자가 C의 실행 프롬프트를 마더 세션에 전달하는 것이다.
- Issue 게시와 수정은 사용자가 초안을 승인한 뒤에 한다.

**PRs as a request surface: no.**
