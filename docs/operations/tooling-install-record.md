# 도구 설치 기록 (2026-11-13)

[세션과 도구](session-tools.md)의 설치 상태를 뒷받침하는 기록이다. 제품 명세와 역할 파일은 바꾸지 않았다.

## 출처와 버전

| 도구 | 출처 | 버전·커밋 | 범위 |
|---|---|---|---|
| Matt Pocock 플러그인 | github.com/mattpocock/skills, 공식 마켓플레이스 경유 | 1.3.1 / `49dd158d1076134a641b33efb035946536778336` | 사용자 (기존, 재설치 안 함) |
| `verification-before-completion` | github.com/obra/superpowers `skills/` | v7.0.2 / `22f0b463e7a5e579904dd6211a520321035526f7`. `SKILL.md` sha256 `2befe7fc…20b3` | 프로젝트 `.claude/skills/` |
| `pr-review-toolkit` | anthropics/claude-plugins-official | 1.0.1 | 로컬 (`C:\Users\Leo\Desktop\SUZUNE_P`) |
| `session-report` | 위와 같음 | 마켓플레이스 `f75f5b25ae94` | 로컬 |
| `context7` | 위와 같음, Upstash 원격 MCP | 마켓플레이스 `f75f5b25ae94` | 로컬 |

Matt Pocock 저장소의 현재 `main`은 `5863806`(2026-11-12)로 설치본보다 앞서 있다. 정상 설치본이라 올리지 않았다.

## 변경한 파일

| 파일 | 변경 |
|---|---|
| `.claude/settings.local.json` (신규, git 제외) | `enabledPlugins` 3개, `permissions.deny`에 `Agent(pr-review-toolkit:code-reviewer)`, `code-simplifier`, `comment-analyzer`, `type-design-analyzer` |
| `.claude/skills/verification-before-completion/` (신규) | `SKILL.md`, `LICENSE`, `ORIGIN.md` |
| `docs/operations/session-tools.md` | 마지막 문단을 설치 상태 표로 교체 |
| `docs/operations/tooling-install-record.md` | 이 문서 |
| 사용자 영역 | Claude Code가 `installed_plugins.json`에 로컬 설치 3건을 기록 |

`.claude/settings.json`, `CLAUDE.md`, `.claude/agents/*`, 다른 운영 문서, 제품 명세, 사용자 `settings.json`, Ponytail, Matt Pocock 플러그인 캐시의 내용은 변경 전후 해시가 같다.

## 백업과 복구

백업: `C:\Users\Leo\Desktop\SZN_P\tooling-backup\20261113-151432-SUZUNE_P\` (변경 전 `.claude/settings.json`, `session-tools.md`, `.gitignore`, 플러그인 등록 파일, 해시, 플러그인 목록). `.claude/settings.local.json`은 원래 없었다.

```bash
claude plugin uninstall pr-review-toolkit@claude-plugins-official --scope local
claude plugin uninstall session-report@claude-plugins-official --scope local
claude plugin uninstall context7@claude-plugins-official --scope local
rm -r .claude/skills/verification-before-completion
```

`session-tools.md`는 백업본으로 덮어쓴다. 이 폴더는 아직 Git 저장소가 아니라 `git checkout`으로는 되돌릴 수 없다.

## 하지 않은 것

- 전체 Superpowers, ECC, `systematic-debugging` 설치
- `clangd-lsp` 활성화 (기술 스택 미정)
- 다른 프로젝트(`CPP_A`)의 로컬 설치 변경. 거기의 `clangd-lsp`, `context7`, `session-report`는 그대로다.
- 모델을 호출하는 시험, 외부 인증
