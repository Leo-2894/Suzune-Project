// context.js 자체 검사. 실행: node .claude/hooks/context.test.js
'use strict';
const assert = require('assert');
const fs = require('fs');
const os = require('os');
const path = require('path');
const { handle, measure } = require('./context.js');

const tmp = fs.mkdtempSync(path.join(os.tmpdir(), 'ctx-test-'));
process.env.CLAUDE_PROJECT_DIR = tmp;
const stateDir = path.join(tmp, '.claude', 'session-state');

// 모의 대화 기록: 마지막 주 대화 응답의 사용량이 점유율이 된다
const transcript = (name, tokens, model = 'claude-sonnet-5-5', extra = []) => {
  const file = path.join(tmp, `${name}.jsonl`);
  const line = (t, side) => JSON.stringify({ type: 'assistant', isSidechain: side, message: { model, usage: { input_tokens: 1000, cache_read_input_tokens: t - 1000, cache_creation_input_tokens: 0, output_tokens: 500 } } });
  fs.writeFileSync(file, [line(100000, false), line(tokens, false), line(900000, true), ...extra].join('\n') + '\n');
  return file;
};
const stop = (sid, file, extra = {}) => handle('stop', { session_id: sid, cwd: tmp, transcript_path: file, ...extra });
const start = (sid, role) => handle('prompt', { session_id: sid, cwd: tmp, prompt: `너는 이 프로젝트의 세션 ${role}(${{ M: '마더', C: '기획' }[role]})다. 역할 파일을 읽어라.` });
const role = (sid) => JSON.parse(fs.readFileSync(path.join(stateDir, `${sid}.json`), 'utf8')).role;

// 측정: 공식 식(입력+캐시), 서브에이전트 줄 무시, 모르는 모델과 빈 기록은 측정 불가
assert.strictEqual(measure(transcript('m49', 499000)).pct, 49.9);
assert.strictEqual(measure(transcript('m50', 500000)).pct, 50);
assert.strictEqual(measure(transcript('old', 150000, 'claude-sonnet-4-5')).pct, 75);
assert.strictEqual(measure(transcript('unknown', 500000, 'my-gateway-model')), null);
assert.strictEqual(measure(path.join(tmp, 'missing.jsonl')), null);
assert.strictEqual(measure(transcript('compacted', 700000, 'claude-sonnet-5-5', [JSON.stringify({ type: 'system', subtype: 'compact_boundary' })])), null);

// 역할 등록 전(미등록 세션)과 C에는 아무 동작도 없다. 없어진 역할(A, B) 선언은 등록되지 않는다
assert.strictEqual(stop('none', transcript('n', 800000)), null);
assert.strictEqual(start('c1', 'C'), null);
assert.strictEqual(role('c1'), 'C');
assert.strictEqual(stop('c1', transcript('c', 800000)), null);
assert.strictEqual(handle('sessionstart', { session_id: 'c1', cwd: tmp, source: 'compact' }), null);
assert.strictEqual(handle('precompact', { session_id: 'c1', cwd: tmp, trigger: 'manual' }), null);
handle('prompt', { session_id: 'old1', cwd: tmp, prompt: '너는 이 프로젝트의 세션 A(개발 관리)다.' });
assert.strictEqual(fs.existsSync(path.join(stateDir, 'old1.json')), false);
assert.strictEqual(stop('old1', transcript('o', 800000)), null);

// 마더: 임계값 전후. 작업 기록이 아직 없으면 시작 때 복구 문구를 넣지 않는다
assert.strictEqual(start('m1', 'M'), null);
assert.strictEqual(role('m1'), 'M');
assert.strictEqual(stop('m1', transcript('a49', 499000)), null);
const fired = stop('m1', transcript('a50', 500000));
assert.strictEqual(fired.decision, 'block');
assert.match(fired.reason, /컨텍스트 50%/);
assert.match(fired.reason, /ledger\.md/);
assert.match(fired.reason, /인수하지 않은 하위 세션/);
assert.match(fired.reason, /하위 세션이 아직 실행 중이거나 결과를 인수하지 않았다/);
assert.match(fired.reason, /입력 요청: 이 세션에 \/compact/);
assert.match(fired.reason, /사용자가 입력한다[\s\S]*PushNotification/);
// 같은 구간의 반복 이벤트는 다시 실행하지 않는다
assert.strictEqual(stop('m1', transcript('a52', 520000)), null);
// 10%p 더 늘면 다시 알린다
assert.strictEqual(stop('m1', transcript('a61', 610000)).decision, 'block');
// 기준 아래로 내려갔다가 다시 넘으면 새로 알린다
assert.strictEqual(stop('m1', transcript('a30', 300000)), null);
assert.strictEqual(stop('m1', transcript('a55', 550000)).decision, 'block');
// 훅이 이어 붙인 턴, 실행 중인 하위 세션, 측정 불가는 건너뛴다
start('m2', 'M');
assert.strictEqual(stop('m2', transcript('a70', 700000), { stop_hook_active: true }), null);
assert.strictEqual(stop('m2', transcript('a70', 700000), { background_tasks: [{ id: 't' }] }), null);
assert.strictEqual(stop('m2', transcript('unknown2', 700000, 'my-gateway-model')), null);
assert.strictEqual(JSON.parse(fs.readFileSync(path.join(stateDir, 'm2.json'), 'utf8')).note, '측정 불가');
// 하위 세션의 이벤트에는 관여하지 않는다 (a-worker, b-evaluator, 일반 서브에이전트)
for (const agent of ['a-worker', 'b-evaluator', 'general-purpose']) {
  assert.strictEqual(stop('m2', transcript('sub', 800000), { agent_type: agent }), null, agent);
  assert.strictEqual(handle('precompact', { session_id: 'm2', cwd: tmp, agent_type: agent }), null, agent);
}
assert.strictEqual(stop('m2', transcript('m2main', 800000)).decision, 'block');

// 압축: 직전 자동 기록, 직후 작업 기록 복원, 압축 후에도 기준 이상이면 한 번만 다른 안내
start('m3', 'M');
stop('m3', transcript('b70', 700000));
handle('precompact', { session_id: 'm3', cwd: tmp, trigger: 'manual' });
assert.ok(fs.existsSync(path.join(stateDir, 'M-main.snapshot.json')));
fs.writeFileSync(path.join(stateDir, 'ledger.md'), '| #9 | 1 | feat/x → develop | #10 | abc1234 | 2 | 승인 대기 | 인수 예 | 판정 PASS | 사용자 승인 |');
const restored = handle('sessionstart', { session_id: 'm3', cwd: tmp, source: 'compact' });
assert.match(restored.hookSpecificOutput.additionalContext, /세션 M\(마더\)다/);
assert.match(restored.hookSpecificOutput.additionalContext, /#10 \| abc1234 \| 2 \| 승인 대기/);
assert.match(restored.hookSpecificOutput.additionalContext, /대조 전에는 하위 세션을 띄우거나 게시·머지를 하지 않는다/);
const again = stop('m3', transcript('b66', 660000));
assert.match(again.reason, /다시 압축하지 않는다/);
assert.strictEqual(stop('m3', transcript('b80', 800000)), null);

// 초기화: 세션 시작 훅과, 새 세션 식별자로 넣은 시작 프롬프트 모두 작업 기록을 넣어 준다
fs.mkdirSync(path.join(tmp, '.git'), { recursive: true });
fs.writeFileSync(path.join(tmp, '.claude', 'session-role'), 'M');
const cleared = handle('sessionstart', { session_id: 'm4', cwd: tmp, source: 'clear' });
assert.match(cleared.hookSpecificOutput.additionalContext, /초기화 직후[\s\S]*승인 대기/);
assert.match(start('m5', 'M').hookSpecificOutput.additionalContext, /역할 시작[\s\S]*승인 대기/);
// 표식은 선언보다 우선한다: 마더 worktree에서 C라고 선언해도 마더다
handle('prompt', { session_id: 'm6', cwd: tmp, prompt: '너는 이 프로젝트의 세션 C(기획)다.' });
assert.strictEqual(role('m6'), 'M');
// 한 번 등록된 역할은 인용된 다른 선언으로 바뀌지 않는다
fs.writeFileSync(path.join(tmp, '.claude', 'session-role'), '');
start('c2', 'C');
handle('prompt', { session_id: 'c2', cwd: tmp, prompt: '마더의 시작 프롬프트는 "너는 이 프로젝트의 세션 M(마더)다."로 시작한다.' });
assert.strictEqual(role('c2'), 'C');
assert.strictEqual(stop('c2', transcript('c2', 800000)), null);

fs.rmSync(tmp, { recursive: true, force: true });
console.log('context.test.js: 통과');
