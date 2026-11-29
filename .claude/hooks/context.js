#!/usr/bin/env node
// 마더 세션의 컨텍스트 관리 훅. 실제 점유율이 기준(50%) 이상이면 턴 경계에서 작업 기록 갱신과
// 압축·초기화 요청을 지시하고, 압축·초기화 뒤에는 역할과 작업 기록을 다시 넣어 준다.
// A·B 세션은 턴이 끝날 때 점유율만 기준 폴더의 session-state/context-<A|B>.json 에 남긴다(Issue #52). 지시도 차단도 하지 않는다.
// C, 서브에이전트, 역할이 없는 세션에는 아무 동작도 하지 않는다.
// 이 훅은 /compact나 /clear를 실행하지 못한다. 실행 수단과 한계는 docs/operations/harness.md에 있다.
// 사용: node context.js <prompt|stop|precompact|sessionstart>  (훅 입력 JSON은 stdin)
'use strict';
const fs = require('fs');
const path = require('path');
const { execFileSync } = require('child_process');
const { sessionRole } = require('./handoff.js');

const WORKERS = ['A', 'B'];
const UNMEASURED = '측정 불가';
// A·B 기록을 지우는 세션 시작. 데스크톱 앱은 /clear 뒤의 새 세션을 startup 으로 알린다(관찰, PR #53 R1-1). 마더의 복원은 compact·clear 만이다.
const RESET_SOURCES = ['startup', 'compact', 'clear'];
const THRESHOLD = 50;
const REARM_GROWTH = 10; // 같은 구간에서 다시 알리려면 이만큼 더 늘어야 한다
const WINDOW_1M = /claude-(sonnet-5|opus-5|opus-4-[78]|haiku-5-5|fable)/;
const MAIN_AGENT_ROLE = { mother: 'M', planner: 'C' };
// 서브에이전트는 마더의 작업 폴더에서 돌아 표식이 같다. 그 이벤트에는 관여하지 않는다.
const isSub = (agentType) => !!agentType && !MAIN_AGENT_ROLE[agentType];

const git = (cwd, ...args) => {
  try {
    return execFileSync('git', ['-C', cwd, ...args], { encoding: 'utf8', stdio: ['ignore', 'pipe', 'ignore'] }).trim();
  } catch {
    return '';
  }
};

// 점유율은 상태 표시줄의 used_percentage와 같은 식으로 계산한다: 마지막 응답의
// input + cache_creation + cache_read 토큰 / 컨텍스트 창. 값을 얻지 못하면 null(측정 불가)이다.
function measure(transcriptPath) {
  let lines;
  try {
    const size = fs.statSync(transcriptPath).size;
    const fd = fs.openSync(transcriptPath, 'r');
    const len = Math.min(size, 512 * 1024);
    const buf = Buffer.alloc(len);
    try {
      fs.readSync(fd, buf, 0, len, size - len);
    } finally {
      fs.closeSync(fd);
    }
    lines = buf.toString('utf8').split('\n');
  } catch {
    return null;
  }
  for (let i = lines.length - 1; i >= 0; i--) {
    let entry;
    try {
      entry = JSON.parse(lines[i]);
    } catch {
      continue;
    }
    if (entry.isSidechain) continue;
    // 압축 직후에는 다음 응답이 올 때까지 사용량이 없다
    if (entry.isCompactSummary || entry.subtype === 'compact_boundary') return null;
    const usage = entry.message && entry.message.usage;
    const model = entry.message && entry.message.model;
    if (!usage || typeof usage.input_tokens !== 'number') continue;
    const window = WINDOW_1M.test(model || '') ? 1000000 : /^claude-/.test(model || '') ? 200000 : 0;
    if (!window) return null;
    const tokens = usage.input_tokens + (usage.cache_creation_input_tokens || 0) + (usage.cache_read_input_tokens || 0);
    return { pct: Math.round((tokens / window) * 1000) / 10, tokens, window, model };
  }
  return null;
}

function paths(input) {
  const root = process.env.CLAUDE_PROJECT_DIR || input.cwd || process.cwd();
  const dir = path.join(root, '.claude', 'session-state');
  const cwd = input.cwd || process.cwd();
  const top = git(cwd, 'rev-parse', '--show-toplevel') || cwd;
  const isWorktree = git(cwd, 'rev-parse', '--git-dir') !== git(cwd, 'rev-parse', '--git-common-dir');
  return { dir, cwd, top, key: isWorktree ? path.basename(top) : 'main', session: path.join(dir, `${input.session_id || 'unknown'}.json`) };
}

const readJson = (file) => {
  try {
    return JSON.parse(fs.readFileSync(file, 'utf8'));
  } catch {
    return null;
  }
};
const writeJson = (file, data) => {
  fs.mkdirSync(path.dirname(file), { recursive: true });
  fs.writeFileSync(file, JSON.stringify({ ...data, updated: new Date().toISOString() }, null, 1));
};

// 역할은 worktree의 표식 파일, CLI의 --agent, 시작 프롬프트의 역할 선언 순으로 정한다.
const marker = (p) => {
  try {
    return fs.readFileSync(path.join(p.top, '.claude', 'session-role'), 'utf8').trim().toUpperCase();
  } catch {
    return '';
  }
};
function roleOf(input, p, state) {
  return marker(p) || MAIN_AGENT_ROLE[input.agent_type] || (state && state.role) || '';
}

// A·B 점유율 기록. 마더가 읽는 곳(기준 폴더의 session-state)에 역할마다 최신 값 하나를 덮어쓴다. 대화 내용은 담지 않는다.
function recordWorker({ role, dir }, pct) {
  const common = git(dir, 'rev-parse', '--git-common-dir'); // worktree 에서는 기준 폴더의 .git 이다
  if (!common) return;
  const file = path.join(path.dirname(path.resolve(dir, common)), '.claude', 'session-state', `context-${role}.json`);
  fs.mkdirSync(path.dirname(file), { recursive: true });
  fs.writeFileSync(file, JSON.stringify({ role, pct, at: new Date().toISOString() }));
}

// 마더의 복구 기록은 작업 기록(ledger.md) 하나다. 따로 복구 파일을 두지 않는다.
const recordPath = (p) => path.join(p.dir, 'ledger.md');
const snapshotPath = (p) => path.join(p.dir, `M-${p.key}.snapshot.json`);

function recovery(p, why) {
  const file = recordPath(p);
  let record = '';
  try {
    record = fs.readFileSync(file, 'utf8').slice(-3000);
  } catch {}
  const snap = readJson(snapshotPath(p));
  return [
    `[컨텍스트 복구: ${why}] 너는 세션 M(마더)다. 역할 파일 .claude/agents/mother.md의 '시작과 재시작'을 다시 수행한다.`,
    snap ? `압축 직전 자동 기록(${snap.at}): 브랜치 ${snap.branch || '(detached)'}, HEAD ${snap.head}, 미커밋 변경 ${snap.dirty.length}개${snap.dirty.length ? ` (${snap.dirty.slice(0, 8).join(', ')})` : ''}.` : '',
    record
      ? `작업 기록(${file})의 끝부분:\n${record}\n기록의 PR·SHA·A·B 배정 상태를 실제 상태(git, gh)와 대조한 뒤에 이어 간다. 대조 전에는 배정, 게시, 머지를 하지 않는다.`
      : `작업 기록 파일(${file})이 없다. 열린 PR과 git 상태에서 현재 작업을 확인한다.`,
  ]
    .filter(Boolean)
    .join('\n');
}

function instruction(m, file, afterCompact) {
  const head = `컨텍스트 ${m.pct}% (${m.tokens}/${m.window} 토큰, 기준 ${THRESHOLD}%). 지금은 턴 경계다.`;
  if (afterCompact) {
    return `${head} 압축한 뒤에도 기준 이상이다. 다시 압축하지 않는다. 작업 기록(${file})을 갱신하고, 현재 작업이 끝나면 사용자에게 /clear를 요청한다.`;
  }
  return [
    head,
    `1. 작업 기록(${file})을 지금 상태로 고친다: 작업·PR·브랜치·제출 SHA·라운드·상태, A·B에 보낸 배정과 아직 인수하지 않은 결과, 승인 대기 중인 PR과 SHA, 미완료 검사, 다음 행동. 이 파일은 저장소 밖 로컬 상태라 Bash로 쓴다.`,
    '2. 상황을 골라 그대로 한다.',
    '   - A·B에 보낸 배정이 진행 중이거나 결과를 인수하지 않았다: 인수한 뒤에 아래 중 하나를 한다. 그 전에는 압축이나 초기화를 요청하지 않는다.',
    '   - 같은 작업이 이어진다(수정 라운드, 승인 대기): 응답 끝에 "입력 요청: 이 세션에 /compact"를 한 줄 적고 같은 문구로 알림을 보낸 뒤 멈춘다.',
    '   - 작업이 완료됐고 다음 작업 전이다: 응답 끝에 "입력 요청: 이 세션에 /clear, 이어서 시작 프롬프트"를 적고 같은 문구로 알림을 보낸다. /clear 앞에 /compact를 하지 않는다.',
    '   - 완료 보고나 짧은 확인 하나만 남았다: 그 단계를 먼저 마친다.',
    '이 환경에서 /compact와 /clear는 사용자가 입력한다. 알림은 PushNotification 도구로 보낸다(없으면 ToolSearch "select:PushNotification"). 불러올 수 없으면 요청 문구만 적는다.',
  ].join('\n');
}

function handle(event, input) {
  const p = paths(input);
  const state = readJson(p.session) || {};

  if (event === 'prompt') {
    // 역할 선언("세션 M(마더)다")만 등록한다. 다른 역할을 언급만 한 문장으로는 바뀌지 않는다.
    const m = String(input.prompt || '').match(/세션\s*([CM])\s*\(([^)\n]{1,12})\)\s*다/);
    if (!m) return null;
    const role = marker(p) || state.role || m[1]; // 표식이 우선하고, 한 번 등록된 역할은 다른 선언으로 바뀌지 않는다
    writeJson(p.session, { role, key: p.key, armed: true });
    if (role !== 'M' || !fs.existsSync(recordPath(p))) return null;
    return { hookSpecificOutput: { hookEventName: 'UserPromptSubmit', additionalContext: recovery(p, '역할 시작') } };
  }

  if (isSub(input.agent_type)) return null;
  if (!input.agent_type && !input.agent_id) {
    // 시작 폴더의 표식이 A·B 면 지금 폴더가 어디든 기록만 한다
    const worker = sessionRole(input.transcript_path, p.cwd);
    if (WORKERS.includes(worker.role)) {
      if (event === 'stop') {
        const m = measure(input.transcript_path);
        recordWorker(worker, m ? m.pct : UNMEASURED);
      } else if (event === 'sessionstart' && RESET_SOURCES.includes(input.source)) {
        recordWorker(worker, UNMEASURED); // 새 세션·압축·초기화 전의 값은 현재 값이 아니다
      }
      return null;
    }
  }
  const role = roleOf(input, p, state);
  if (role !== 'M') return null; // 마더만 대상이다. C와 미등록 세션에는 적용하지 않는다

  if (event === 'precompact') {
    writeJson(snapshotPath(p), {
      at: new Date().toISOString(),
      trigger: input.trigger,
      branch: git(p.cwd, 'symbolic-ref', '--short', 'HEAD'),
      head: git(p.cwd, 'rev-parse', '--short', 'HEAD'),
      dirty: git(p.cwd, 'status', '--porcelain').split('\n').filter(Boolean),
    });
    return null;
  }

  if (event === 'sessionstart') {
    if (input.source !== 'compact' && input.source !== 'clear') return null;
    writeJson(p.session, { ...state, role, key: p.key, armed: true, compactions: input.source === 'compact' ? (state.compactions || 0) + 1 : 0 });
    return { hookSpecificOutput: { hookEventName: 'SessionStart', additionalContext: recovery(p, input.source === 'compact' ? '압축 직후' : '초기화 직후') } };
  }

  if (event === 'stop') {
    if (input.stop_hook_active) return null;
    if (Array.isArray(input.background_tasks) && input.background_tasks.length) return null; // 실행 중인 백그라운드 작업이 끝난 경계에서 처리한다
    const m = measure(input.transcript_path);
    if (!m) {
      writeJson(p.session, { ...state, role, key: p.key, lastPct: null, note: '측정 불가' });
      return null;
    }
    const threshold = typeof state.threshold === 'number' ? state.threshold : THRESHOLD; // 세션별 값은 통합 검증용이다
    if (m.pct < threshold) {
      writeJson(p.session, { ...state, role, key: p.key, lastPct: m.pct, armed: true, compactions: 0, note: '' });
      return null;
    }
    const repeat = state.armed === false && m.pct < (state.actedPct || 0) + REARM_GROWTH;
    const gaveUp = (state.compactions || 0) >= 1 && state.reportedAfterCompact;
    if (repeat || gaveUp) {
      writeJson(p.session, { ...state, role, key: p.key, lastPct: m.pct });
      return null;
    }
    const afterCompact = (state.compactions || 0) >= 1;
    writeJson(p.session, { ...state, role, key: p.key, lastPct: m.pct, actedPct: m.pct, armed: false, reportedAfterCompact: afterCompact, note: '' });
    return { decision: 'block', reason: instruction(m, recordPath(p), afterCompact) };
  }
  return null;
}

if (require.main === module) {
  try {
    const out = handle(process.argv[2], JSON.parse(fs.readFileSync(0, 'utf8').replace(/^﻿/, '')));
    if (out) process.stdout.write(JSON.stringify(out));
  } catch (e) {
    process.stderr.write(`context.js: 처리하지 못해 아무 동작 없이 통과한다 (${e.message})\n`);
  }
}

module.exports = { handle, measure };
