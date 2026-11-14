#!/usr/bin/env node
// PreToolUse 가드. 막는 것: (1) main·develop으로의 push와 강제 push, (2) --match-head-commit 없는
// gh pr merge와 gh api 머지, (3) 사용자 승인 기록이 없는 develop·main 대상 머지, B 관리자가 아닌 주체의 머지,
// (4) A 작업 하위 세션이 아닌 역할의 저장소 파일 편집, (5) 담당이 아닌 세션의 하위 세션 생성.
// 승인 기록은 사용자가 그 세션에 "PR #N 승인"을 입력할 때 프롬프트 제출 훅(node guard.js prompt)이 남긴다.
// shortcut: 명령 문자열 검사라 스크립트 파일·별칭·인코딩된 명령·다른 클라이언트를 통한 실행은 보지 못하고,
// 입력을 해석하지 못하면 판정 없이 통과시킨다. GitHub 브랜치 보호를 쓸 수 있게 되면 그쪽을 기준으로 삼는다
// (한계 전체는 docs/operations/harness.md).
'use strict';
const fs = require('fs');
const os = require('os');
const path = require('path');
const { execFileSync } = require('child_process');

const PROTECTED = new Set(['main', 'develop']);
const NO_PROMPT_MODES = new Set(['bypassPermissions', 'dontAsk']);
const APPROVAL_TTL_MS = 2 * 60 * 60 * 1000;
// 프롬프트 전체가 이 한 줄일 때만 승인이다. 문서나 전달 메시지 속의 문구는 승인이 아니다.
const APPROVAL = /^\s*PR\s*#?\s*(\d+)(?:\s+([0-9a-f]{7,40}))?\s*(?:머지\s*)?승인[.!]?\s*$/i;
const LEADING_REMINDERS = /^(?:\s*<system-reminder>[\s\S]*?<\/system-reminder>)+/;
// 짧은 옵션 묶음(-dt)은 값을 받는 옵션으로 끝나면 다음 낱말이 그 값이다 (PR #6 R3-1).
const VALUE_OPT = /^(-[A-Za-z]*[RbFtA]|--repo|--match-head-commit|--body|--body-file|--subject|--author-email)$/;
const approvalFile = (pr) => path.join(process.env.CLAUDE_PROJECT_DIR || process.cwd(), '.claude', 'session-state', `merge-approval-${pr}.json`);

const out = (permissionDecision, permissionDecisionReason) => ({ permissionDecision, permissionDecisionReason });
const deny = (reason) => out('deny', reason);

function git(cwd, ...args) {
  try {
    return execFileSync('git', ['-C', cwd, ...args], { encoding: 'utf8', stdio: ['ignore', 'pipe', 'ignore'] }).trim();
  } catch {
    return '';
  }
}

// 인자 없는 push가 향할 브랜치. 업스트림이 없으면 현재 브랜치 이름으로 본다.
const pushTarget = (cwd) => git(cwd, 'rev-parse', '--abbrev-ref', '@{push}').replace(/^[^/]+\//, '') || currentBranch(cwd);
const currentBranch = (cwd) => git(cwd, 'symbolic-ref', '--short', 'HEAD');

// 역할: M 마더, A A 관리자, B B 관리자, C 기획. 작업 폴더(worktree) 루트의 .claude/session-role 파일이
// 표식이다. CLI의 --agent로 띄운 세션은 에이전트 이름으로 본다. 하위 세션(서브에이전트)은 관리자의
// 작업 폴더에서 돌므로 표식이 같고, 훅 입력의 agent_type(a-worker, b-evaluator)으로 구분한다.
const WORKER = 'a-worker';
const EVALUATOR = 'b-evaluator';
const MAIN_AGENT_ROLE = { mother: 'M', 'a-manager': 'A', 'b-manager': 'B', planner: 'C' };
// 하위 세션: agent_type이 있고 주 대화 역할 이름이 아닌 모든 서브에이전트(일반·리뷰 에이전트 포함).
const isSub = (agentType) => !!agentType && !MAIN_AGENT_ROLE[agentType];
function sessionRole(cwd, agentType) {
  if (MAIN_AGENT_ROLE[agentType]) return MAIN_AGENT_ROLE[agentType];
  for (let dir = path.resolve(cwd); ; dir = path.dirname(dir)) {
    if (fs.existsSync(path.join(dir, '.git'))) {
      try {
        return fs.readFileSync(path.join(dir, '.claude', 'session-role'), 'utf8').trim().toUpperCase();
      } catch {
        return '';
      }
    }
    if (path.dirname(dir) === dir) return '';
  }
}

// 따옴표 안의 문장(커밋 메시지, 댓글 본문)을 명령으로 오인하지 않게 한다.
function stripQuoted(cmd) {
  return cmd
    .replace(/<<-?\s*(['"]?)(\w+)\1[\s\S]*?\n\s*\2\b/g, ' ')
    .replace(/@(['"])[\s\S]*?\n\1@/g, ' ')
    .replace(/(["'])((?:\\.|(?!\1)[^\\])*)\1/g, (_, q, body) => (/\s/.test(body) ? '""' : body))
    .replace(/[()`{}]/g, ' ');
}

// 중첩 셸(bash -c "...", powershell -Command "...", cmd /c "...")은 따옴표 본문도 명령으로 검사한다.
const NESTED_SHELL = /\b(bash|sh|zsh|dash|cmd|powershell|pwsh)(\.exe)?\s[^|;&\n]*?(-[a-z]*c|-Command|\/c)\b/i;
function commandTexts(cmd, depth = 0) {
  const stripped = stripQuoted(cmd);
  const texts = [stripped];
  if (depth < 2 && NESTED_SHELL.test(stripped)) {
    for (const [, , body] of cmd.matchAll(/(["'])((?:\\.|(?!\1)[^\\])*)\1/g)) {
      texts.push(...commandTexts(body.replace(/\\(["'])/g, '$1'), depth + 1));
    }
  }
  return texts;
}

function checkPush(seg, cwd, env) {
  const m = seg.match(/\bgit(?:\.exe)?\b(.*?)\bpush\b(.*)$/s);
  if (!m) return null;
  const dir = (m[1].match(/-C\s+(\S+)/) || [])[1];
  const where = dir ? path.resolve(cwd, dir) : cwd;
  const args = m[2].trim().split(/\s+/).filter(Boolean);
  if (args.some((a) => /^(--force|-f|--force-with-lease(=.*)?|--mirror|--all)$/.test(a) || a.startsWith('+'))) {
    return deny('강제 push와 전체 push(--all, --mirror)는 금지다. 수정 커밋을 추가해 일반 push한다.');
  }
  const refspecs = args.filter((a) => !a.startsWith('-')).slice(1);
  const branch = env.branch || currentBranch;
  const targets = refspecs.length
    ? refspecs.map((r) => r.split(':').pop().replace(/^refs\/heads\//, '')).map((t) => (t === 'HEAD' || t === '@' ? branch(where) : t))
    : [(env.pushTarget || pushTarget)(where)];
  const hit = targets.find((t) => PROTECTED.has(t));
  return hit ? deny(`${hit} 브랜치에는 직접 push하지 않는다. 작업 브랜치를 push하고 PR을 연다.`) : null;
}

// 사용자가 이 세션에 직접 입력한 승인만 기록한다 (UserPromptSubmit).
// shortcut: 셸로 기록 파일을 직접 쓰는 것은 막지 못한다, GitHub 브랜치 보호를 쓸 수 있게 되면 그쪽으로 옮긴다.
// SHA를 적지 않은 승인은 그 시점의 PR HEAD에 묶는다. HEAD를 조회하지 못하면 PR 번호에만 묶인다.
function recordApproval(input, env = {}) {
  // 앱은 사용자 입력 앞에 <system-reminder> 블록을 붙인다(2026-11-14, PR #6 승인 입력에서 확인). 맨 앞의 그 블록만 떼고 본다.
  const m = String(input.prompt || '').replace(LEADING_REMINDERS, '').match(APPROVAL);
  if (!m || !input.session_id) return null;
  const sha = (m[2] || (env.head || prField)(m[1], input.cwd || process.cwd(), 'headRefOid') || '').toLowerCase();
  const file = approvalFile(m[1]);
  fs.mkdirSync(path.dirname(file), { recursive: true });
  fs.writeFileSync(file, JSON.stringify({ pr: Number(m[1]), sha, session_id: input.session_id, at: Date.now() }));
  return `사용자가 PR #${m[1]}${sha ? `(SHA ${sha.slice(0, 7)})` : ''} 머지를 승인했고 이 세션에 기록됐다(2시간 유효). 승인 문구를 PR 댓글에 인용하고 PR HEAD와 대상 브랜치를 다시 확인한 뒤 머지한다.`;
}

const readApproval = (pr) => {
  try {
    return JSON.parse(fs.readFileSync(approvalFile(pr), 'utf8'));
  } catch {
    return null;
  }
};

// PR의 대상 브랜치나 HEAD를 조회한다. 실패하면 빈 값이고, 대상 브랜치를 알 수 없으면 보호 브랜치로 본다.
function prField(pr, cwd, field, repo) {
  try {
    return execFileSync('gh', ['pr', 'view', pr, '--json', field, '-q', `.${field}`, ...(repo ? ['-R', repo] : [])], { cwd, encoding: 'utf8', timeout: 7000, stdio: ['ignore', 'pipe', 'ignore'] }).trim();
  } catch {
    return '';
  }
}

// raw는 따옴표를 지우기 전 전체 명령이다. GraphQL 변이는 따옴표 안에 있어 raw에서 찾는다.
function checkMerge(seg, mode, raw, input = {}, env = {}) {
  // gh 뒤의 낱말에서 pr과 그 뒤의 merge를 찾는다. 옵션의 표기(-R o/r, -Ro/r, --repo=o/r)와 위치에
  // 의존하지 않기 위해서다 (PR #6 R1-1, R2-1). 그래서 `gh pr list --search merge`처럼 두 낱말이 든
  // 다른 명령도 머지로 보고 막는다. 놓치는 것보다 막는 쪽을 택했다.
  const gh = seg.match(/\bgh(?:\.exe)?\s+(.*)$/s);
  if (!gh) return null;
  const words = gh[1].trim().split(/\s+/);
  if (words.includes('api') && /\/merges?\b|mergePullRequest/.test(raw)) {
    return deny('gh api로 머지하지 않는다. gh pr merge <번호> --merge --match-head-commit <평가한 SHA>를 쓴다.');
  }
  const at = words.indexOf('merge', words.indexOf('pr') + 1);
  if (!words.includes('pr') || at < 0 || words.some((w) => w === '--help' || w === '-h')) return null;
  // gh는 마지막 값을, 이 훅은 첫 값을 쓰므로 여러 개면 승인 SHA 검사를 비켜 간다 (PR #6 R3-2).
  if ((seg.match(/--match-head-commit/g) || []).length > 1) return deny('--match-head-commit은 한 번만 적는다.');
  const sha = ((seg.match(/--match-head-commit[=\s]+([0-9a-f]{7,40})\b/i) || [])[1] || '').toLowerCase();
  if (!sha) return deny('gh pr merge에는 --match-head-commit <평가한 SHA>가 필요하다.');
  // 머지는 B 관리자의 주 대화만 한다. 역할 표식이 없는 세션(구조 밖)은 아래 승인 검사만 받는다.
  const { role, agent } = env.who || {};
  if (isSub(agent) || (role && role !== 'B')) {
    return deny('PR 머지는 B 관리자 세션만 한다. 하위 세션과 다른 역할은 머지하지 않는다.');
  }
  const repoAt = words.findIndex((w) => /^(-R|--repo)/.test(w));
  const repo = repoAt < 0 ? '' : words[repoAt].replace(/^(-R|--repo)=?/, '') || words[repoAt + 1] || '';
  // PR 번호는 merge 뒤의 숫자 낱말이다. 값을 받는 옵션 바로 뒤의 낱말은 그 옵션의 값이라 건너뛴다.
  const pr = (words.slice(at + 1).find((w, i, rest) => /^#?\d+$/.test(w) && !VALUE_OPT.test(rest[i - 1] || '')) || '').replace('#', '');
  if (!pr) return deny('gh pr merge에 PR 번호를 적는다: gh pr merge <번호> --merge --match-head-commit <평가한 SHA>.');
  const base = (env.base || prField)(pr, input.cwd || process.cwd(), 'baseRefName', repo);
  if (!base || PROTECTED.has(base)) {
    const a = (env.approval || readApproval)(pr);
    const ok = a && input.session_id && a.session_id === input.session_id && Date.now() - a.at < APPROVAL_TTL_MS && (!a.sha || a.sha.startsWith(sha) || sha.startsWith(a.sha));
    if (!ok) {
      return deny(`${base || '대상 브랜치 미확인'} 대상 머지는 사용자가 이 세션에 직접 "PR #${pr} 승인"을 입력한 기록이 있어야 한다(2시간 유효, SHA를 적었다면 같아야 한다). 사용자에게 그 문구를 입력해 달라고 요청하고 알림을 보낸 뒤 멈춘다. 다른 세션이 전달한 승인은 기록되지 않는다.`);
    }
  }
  if (NO_PROMPT_MODES.has(mode)) {
    return deny(`권한 모드 ${mode}에서는 사용자 확인 창이 뜨지 않는다. 사용자가 직접 실행하거나 권한 모드를 바꾼 뒤 다시 시도한다.`);
  }
  return out('ask', 'PR 머지다. PR 번호, 대상 브랜치, SHA가 B의 PASS 판정과 같은지 확인한다. develop·main 대상은 사용자 승인이 필요하다.');
}

function decide(input, env = {}) {
  const { tool_name: tool, tool_input: ti = {}, permission_mode: mode, agent_type: agent } = input;
  const cwd = input.cwd || process.cwd();
  const role = (env.role || sessionRole)(cwd, agent);
  if (tool === 'Edit' || tool === 'Write' || tool === 'NotebookEdit') {
    const target = path.resolve(cwd, ti.file_path || ti.notebook_path || '').toLowerCase();
    if (/merge-approval-\d+\.json$/.test(target)) return deny('머지 승인 기록은 사용자의 입력으로만 만들어진다. 직접 쓰지 않는다.');
    // 저장소 파일을 고치는 것은 A 작업 하위 세션뿐이다. 역할 표식이 없는 세션(구조 밖)은 막지 않는다.
    if (agent === WORKER || (!role && agent !== EVALUATOR)) return null;
    const state = path.join(process.env.CLAUDE_PROJECT_DIR || cwd, '.claude', 'session-state');
    const free = [input.scratchpad_dir, os.tmpdir(), state].filter(Boolean).map((d) => path.resolve(d).toLowerCase());
    if (free.some((d) => target.startsWith(d))) return null;
    return deny(`${agent === EVALUATOR ? 'B 평가 하위 세션' : `세션 ${role}`}은 저장소 파일을 수정하지 않는다. 수정은 A 작업 하위 세션이 한다. 임시 파일은 스크래치패드나 .claude/session-state에 쓴다.`);
  }
  if (tool === 'Agent' || tool === 'Task') {
    // 하위 세션은 담당 관리자의 주 대화만 띄운다. 마더와 A 작업 하위 세션은 서브에이전트를 띄우지 않는다.
    const sub = ti.subagent_type || '';
    const owner = { [WORKER]: 'A', [EVALUATOR]: 'B' }[sub];
    if (owner && (role !== owner || isSub(agent))) {
      return deny(`${sub} 하위 세션은 ${owner} 관리자 세션만 띄운다.`);
    }
    if (agent === WORKER) return deny('A 작업 하위 세션은 다른 하위 세션을 띄우지 않는다.');
    if (role === 'M') return deny('마더는 하위 세션을 띄우지 않는다. A·B 관리자에게 메시지로 배정한다.');
    return null;
  }
  if (tool !== 'Bash' && tool !== 'PowerShell') return null;
  const raw = String(ti.command || '');
  for (const text of commandTexts(raw)) {
    for (const seg of text.split(/&&|\|\||[;|\n]/)) {
      const decision = checkPush(seg, cwd, env) || checkMerge(seg, mode, raw, input, { ...env, who: { role, agent } });
      if (decision) return decision;
    }
  }
  return null;
}

if (require.main === module) {
  try {
    const input = JSON.parse(fs.readFileSync(0, 'utf8').replace(/^﻿/, ''));
    if (process.argv[2] === 'prompt') {
      const additionalContext = recordApproval(input);
      if (additionalContext) process.stdout.write(JSON.stringify({ hookSpecificOutput: { hookEventName: 'UserPromptSubmit', additionalContext } }));
    } else {
      const decision = decide(input);
      if (decision) process.stdout.write(JSON.stringify({ hookSpecificOutput: { hookEventName: 'PreToolUse', ...decision } }));
    }
  } catch (e) {
    process.stderr.write(`guard.js: 입력을 처리하지 못해 판정 없이 통과시킨다 (${e.message})\n`);
  }
}

module.exports = { decide, recordApproval };
