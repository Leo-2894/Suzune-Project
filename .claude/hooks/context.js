#!/usr/bin/env node
// A·B 관리자 세션의 컨텍스트 관리 훅. 실제 점유율이 기준(50%) 이상이면 턴 경계에서 복구 기록 저장과
// 압축·초기화 판단을 지시하고, 압축·초기화 뒤에는 역할과 복구 기록을 다시 넣어 준다.
// 이 훅은 /compact나 /clear를 실행하지 못한다. 실행 수단과 한계는 docs/operations/harness.md에 있다.
// 사용: node context.js <prompt|stop|precompact|sessionstart>  (훅 입력 JSON은 stdin)
'use strict';
const fs = require('fs');
const path = require('path');
const { execFileSync } = require('child_process');

const THRESHOLD = 50;
const REARM_GROWTH = 10; // 같은 구간에서 다시 알리려면 이만큼 더 늘어야 한다
const WINDOW_1M = /claude-(sonnet-5|opus-5|opus-4-[78]|haiku-5-5|fable)/;
const ROLE_FILE = { M: 'mother.md', A: 'a-manager.md', B: 'b-manager.md', C: 'planner.md' };
const MAIN_AGENT_ROLE = { mother: 'M', 'a-manager': 'A', 'b-manager': 'B', planner: 'C' };
// 하위 세션(서브에이전트)은 관리자의 작업 폴더에서 돌아 표식이 같다. 그 이벤트에는 관여하지 않는다.
const SUBAGENTS = new Set(['a-worker', 'b-evaluator']);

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

// 역할은 B·C worktree의 표식 파일, CLI의 --agent, 시작 프롬프트의 역할 선언 순으로 정한다.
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

const recordPath = (p, role) => path.join(p.dir, `${role}-${p.key}.md`);

function recovery(p, role, why) {
  const file = recordPath(p, role);
  let record = '';
  try {
    record = fs.readFileSync(file, 'utf8').slice(0, 3000);
  } catch {}
  const snap = readJson(path.join(p.dir, `${role}-${p.key}.snapshot.json`));
  return [
    `[컨텍스트 복구: ${why}] 너는 세션 ${role}다. 역할 파일 .claude/agents/${ROLE_FILE[role]}의 권한과 금지를 그대로 따른다. 기억이 불확실하면 역할 파일을 다시 읽는다.`,
    snap ? `압축 직전 자동 기록(${snap.at}): 브랜치 ${snap.branch || '(detached)'}, HEAD ${snap.head}, 미커밋 변경 ${snap.dirty.length}개${snap.dirty.length ? ` (${snap.dirty.slice(0, 8).join(', ')})` : ''}.` : '',
    record ? `복구 기록(${file}):\n${record}\n기록의 SHA와 PR을 실제 상태(git, gh)와 대조한 뒤 '다음 행동'부터 이어 간다.` : `복구 기록 파일(${file})이 없다. PR 댓글과 git 상태에서 현재 작업을 확인한다.`,
  ]
    .filter(Boolean)
    .join('\n');
}

function instruction(role, m, file, afterCompact) {
  const head = `컨텍스트 ${m.pct}% (${m.tokens}/${m.window} 토큰, 기준 ${THRESHOLD}%). 지금은 턴 경계다.`;
  if (afterCompact) {
    return `${head} 압축한 뒤에도 기준 이상이다. 다시 압축하지 않는다. 복구 기록(${file})을 갱신하고 '압축 후에도 ${m.pct}%'라고 적은 뒤, 현재 단계를 마치면 새 컨텍스트로 넘어간다(아래 초기화 절차).`;
  }
  return [
    head,
    `1. 복구 기록을 ${file}에 쓴다(덮어쓰기, 40줄 이내). 항목: 작업·PR·브랜치·SHA / 완료한 검증 / 미해결 지적 / 다음 행동 / 근거 위치.${role === 'A' ? ' 미완료 작업, 실행 중인 하위 세션 식별자, 인수 기록, 마더에 보낼 신호도 적는다.' : " 미완료 평가, 실행 중인 하위 세션 식별자, 승인 대기 중인 PR과 SHA도 적는다. '하위 세션의 보고'와 'B가 직접 확인한 사실'을 나눠 적는다."} 이 파일은 저장소 밖 로컬 상태라 Bash로 쓴다.`,
    '2. 상황을 골라 그대로 한다.',
    '   - 하위 세션이 아직 실행 중이다: 결과를 인수한 뒤에 아래 중 하나를 한다. 그 전에는 압축이나 초기화를 요청하지 않는다.',
    `   - 같은 ${role === 'A' ? '작업의 수정 라운드' : 'PR의 평가나 승인 대기'}를 계속해야 한다: 사용자에게 "/compact를 입력해 주세요"라고 한 줄로 요청하고, 같은 문구로 알림을 보낸 뒤 멈춘다. 이 환경에는 압축을 프로그램으로 실행하는 수단이 없다.`,
    '   - 작업·평가가 끝났고 다음으로 넘어간다: 결과와 인수인계 기록(PR 댓글)을 확인한 뒤 mcp__ccd_session_mgmt__clear_session을 session_id "self"로 호출한다. 도구가 없거나 거부되면 사용자에게 "/clear를 입력한 뒤 시작 프롬프트를 다시 넣어 주세요"라고 요청하고 같은 문구로 알림을 보낸다. /clear 앞에 /compact를 하지 않는다.',
    '   - 완료 보고나 짧은 검사 하나만 남았다: 그 단계를 먼저 마친다. 기록에 연기 이유와 다음 실행 지점을 적는다.',
    '알림은 PushNotification 도구로 보낸다(없으면 ToolSearch "select:PushNotification"으로 불러온다). 불러올 수 없으면 요청 문구만 적는다.',
  ].join('\n');
}

function handle(event, input) {
  const p = paths(input);
  const state = readJson(p.session) || {};

  if (event === 'prompt') {
    // 역할 선언("세션 B(평가 관리)다")만 등록한다. 다른 역할을 언급만 한 문장으로는 바뀌지 않는다.
    const m = String(input.prompt || '').match(/세션\s*([ABCM])\s*\(([^)\n]{1,12})\)\s*다/);
    if (!m) return null;
    const role = marker(p) || state.role || m[1]; // 표식이 우선하고, 한 번 등록된 역할은 다른 선언으로 바뀌지 않는다
    writeJson(p.session, { role, key: p.key, armed: true });
    if ((role !== 'A' && role !== 'B') || !fs.existsSync(recordPath(p, role))) return null;
    return { hookSpecificOutput: { hookEventName: 'UserPromptSubmit', additionalContext: recovery(p, role, '역할 시작') } };
  }

  if (SUBAGENTS.has(input.agent_type)) return null;
  const role = roleOf(input, p, state);
  if (role !== 'A' && role !== 'B') return null; // A·B 관리자만 대상이다. 마더, C, 미등록 세션에는 적용하지 않는다

  if (event === 'precompact') {
    writeJson(path.join(p.dir, `${role}-${p.key}.snapshot.json`), {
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
    return { hookSpecificOutput: { hookEventName: 'SessionStart', additionalContext: recovery(p, role, input.source === 'compact' ? '압축 직후' : '초기화 직후') } };
  }

  if (event === 'stop') {
    if (input.stop_hook_active) return null;
    if (Array.isArray(input.background_tasks) && input.background_tasks.length) return null; // 실행 중인 작업이 끝난 경계에서 처리한다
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
    return { decision: 'block', reason: instruction(role, { ...m, pct: m.pct }, recordPath(p, role), afterCompact) };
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
