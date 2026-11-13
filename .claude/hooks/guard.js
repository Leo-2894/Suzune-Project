#!/usr/bin/env node
// PreToolUse 가드. 막는 것: (1) main·develop으로의 push와 강제 push, (2) --match-head-commit 없는
// gh pr merge와 gh api 머지, (3) B·C 세션의 저장소 파일 편집. gh pr merge는 사용자 확인을 요구한다.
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

// 역할 표식은 작업 폴더(worktree) 루트의 .claude/session-role 파일이다. CLI의 --agent 역할도 본다.
function sessionRole(cwd, agentType) {
  if (agentType === 'reviewer') return 'B';
  if (agentType === 'planner') return 'C';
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

// raw는 따옴표를 지우기 전 전체 명령이다. GraphQL 변이는 따옴표 안에 있어 raw에서 찾는다.
function checkMerge(seg, mode, raw) {
  if (/\bgh(\.exe)?\s+api\b/.test(seg) && /\/merges?\b|mergePullRequest/.test(raw)) {
    return deny('gh api로 머지하지 않는다. gh pr merge <번호> --merge --match-head-commit <평가한 SHA>를 쓴다.');
  }
  if (!/\bgh(\.exe)?\s+pr\s+merge\b/.test(seg) || /\s(--help|-h)(\s|$)/.test(seg)) return null;
  if (!/--match-head-commit[=\s]+[0-9a-f]{7,40}\b/i.test(seg)) {
    return deny('gh pr merge에는 --match-head-commit <평가한 SHA>가 필요하다.');
  }
  if (NO_PROMPT_MODES.has(mode)) {
    return deny(`권한 모드 ${mode}에서는 사용자 확인 창이 뜨지 않는다. 사용자가 직접 실행하거나 권한 모드를 바꾼 뒤 다시 시도한다.`);
  }
  return out('ask', 'PR 머지다. PR 번호, 대상 브랜치, SHA가 B의 PASS 판정과 같은지 확인한다. develop·main 대상은 사용자 승인이 필요하다.');
}

function decide(input, env = {}) {
  const { tool_name: tool, tool_input: ti = {}, permission_mode: mode, agent_type: agent } = input;
  const cwd = input.cwd || process.cwd();
  if (tool === 'Edit' || tool === 'Write' || tool === 'NotebookEdit') {
    const role = (env.role || sessionRole)(cwd, agent);
    if (role !== 'B' && role !== 'C') return null;
    const target = path.resolve(cwd, ti.file_path || ti.notebook_path || '').toLowerCase();
    const temp = [input.scratchpad_dir, os.tmpdir()].filter(Boolean).map((d) => path.resolve(d).toLowerCase());
    if (temp.some((d) => target.startsWith(d))) return null;
    return deny(`세션 ${role}는 저장소 파일을 수정하지 않는다. 수정이 필요하면 근거와 재검증 기준을 A에 전달한다. 임시 파일은 스크래치패드에 쓴다.`);
  }
  if (tool !== 'Bash' && tool !== 'PowerShell') return null;
  const raw = String(ti.command || '');
  for (const text of commandTexts(raw)) {
    for (const seg of text.split(/&&|\|\||[;|\n]/)) {
      const decision = checkPush(seg, cwd, env) || checkMerge(seg, mode, raw);
      if (decision) return decision;
    }
  }
  return null;
}

if (require.main === module) {
  try {
    const decision = decide(JSON.parse(fs.readFileSync(0, 'utf8').replace(/^﻿/, '')));
    if (decision) process.stdout.write(JSON.stringify({ hookSpecificOutput: { hookEventName: 'PreToolUse', ...decision } }));
  } catch (e) {
    process.stderr.write(`guard.js: 입력을 처리하지 못해 판정 없이 통과시킨다 (${e.message})\n`);
  }
}

module.exports = { decide };
