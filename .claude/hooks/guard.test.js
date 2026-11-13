// guard.js 자체 검사. 실행: node .claude/hooks/guard.test.js
'use strict';
const assert = require('assert');
const os = require('os');
const path = require('path');
const { decide } = require('./guard.js');

const env = { pushTarget: () => 'feat/x', branch: () => 'feat/x', role: () => '' };
const run = (command, extra = {}, e = env, tool = 'Bash') =>
  (decide({ tool_name: tool, tool_input: { command }, cwd: process.cwd(), permission_mode: 'default', ...extra }, e) || {}).permissionDecision;

const cases = [
  // 보호 브랜치 push
  ['git push origin main', 'deny'],
  ['git push origin HEAD:refs/heads/develop', 'deny'],
  ['cd sub && git push origin develop', 'deny'],
  ['git push "origin" "main"', 'deny'],
  ['echo $(git push origin main)', 'deny'],
  ['git push --force origin feat/x', 'deny'],
  ['git push origin +feat/x', 'deny'],
  ['git push --all origin', 'deny'],
  ['git push origin --delete develop', 'deny'],
  ['git push origin --delete feat/env/1-dev-environment', undefined],
  ['git push', 'deny', {}, { ...env, pushTarget: () => 'develop' }],
  ['git push origin HEAD', 'deny', {}, { ...env, branch: () => 'main' }],
  ['git push origin main', 'deny', {}, env, 'PowerShell'],
  ['git.exe push origin main', 'deny'],
  // 중첩 셸 안의 명령 (B 판정 R1-1)
  ['bash -c "git push origin main"', 'deny'],
  ["sh -c 'gh pr merge 2 --merge'", 'deny'],
  ['powershell -Command "gh pr merge 2 --merge"', 'deny'],
  ['bash -ec "git push origin main"', 'deny'],
  ['bash -c "echo hello world"', undefined],
  // 허용되는 push와 무관한 명령
  ['git push -u origin feat/env/1-dev-environment', undefined],
  ['git push', undefined],
  ['git push origin HEAD', undefined],
  ['git commit -m "docs: never git push origin main"', undefined],
  ['git log --oneline main..develop', undefined],
  // PR 머지
  ['gh pr merge 3', 'deny'],
  ['gh pr merge 3 --squash --match-head-commit abc1234', 'ask'],
  ['gh pr merge 3 --match-head-commit=abc1234def', 'ask', {}, env, 'PowerShell'],
  ['gh pr merge 3 --match-head-commit abc1234', 'deny', { permission_mode: 'bypassPermissions' }],
  ['gh api -X PUT repos/o/r/pulls/3/merge', 'deny'],
  ['gh.exe pr merge 2 --merge', 'deny'],
  ['gh.exe pr merge 2 --merge --match-head-commit abc1234', 'ask'],
  ["gh api graphql -f query='mutation { mergePullRequest(input: {pullRequestId: \"x\"}) { clientMutationId } }'", 'deny'],
  ['gh pr comment 3 --body "지적: gh api graphql mergePullRequest 경로"', undefined],
  ['gh api repos/o/r/pulls/3', undefined],
  ['gh pr merge --help', undefined],
  ['gh pr comment 3 --body "PASS. 머지 명령: gh pr merge 3 --match-head-commit abc1234"', undefined],
  ["gh pr comment 3 --body-file - <<'EOF'\ngh pr merge 3\nEOF", undefined],
  ['gh pr view 3 --json mergeable', undefined],
];
for (const [command, want, extra, e, tool] of cases) {
  assert.strictEqual(run(command, extra, e, tool), want, `${tool || 'Bash'}: ${command}`);
}

// B·C 세션의 편집 차단
const edit = (role, file, tool = 'Edit') =>
  (decide({ tool_name: tool, tool_input: { file_path: file }, cwd: process.cwd() }, { role: () => role }) || {}).permissionDecision;
assert.strictEqual(edit('B', 'src/app.cpp'), 'deny');
assert.strictEqual(edit('C', 'docs/product/spec.md', 'Write'), 'deny');
assert.strictEqual(edit('B', path.join(os.tmpdir(), 'pr-comment.md'), 'Write'), undefined);
assert.strictEqual(edit('', 'src/app.cpp'), undefined);
assert.strictEqual(edit('A', 'src/app.cpp'), undefined);
// CLI의 --agent 역할
assert.strictEqual((decide({ tool_name: 'Edit', tool_input: { file_path: 'a.md' }, cwd: process.cwd(), agent_type: 'reviewer' }) || {}).permissionDecision, 'deny');

// 해석할 수 없는 입력은 판정 없이 통과시킨다 (알려진 한계, harness.md에 기록)
const { spawnSync } = require('child_process');
const bad = spawnSync(process.execPath, [path.join(__dirname, 'guard.js')], { input: 'not json', encoding: 'utf8' });
assert.strictEqual(bad.status, 0);
assert.strictEqual(bad.stdout, '');

console.log(`guard.test.js: ${cases.length + 8}개 통과`);
