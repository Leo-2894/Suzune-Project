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
const start = (sid, role) => handle('prompt', { session_id: sid, cwd: tmp, prompt: `너는 이 프로젝트의 세션 ${role}(${{ A: '개발', B: '평가', C: '기획' }[role]})다. 역할 파일을 읽어라.` });

// 측정: 공식 식(입력+캐시), 서브에이전트 줄 무시, 모르는 모델과 빈 기록은 측정 불가
assert.strictEqual(measure(transcript('m49', 499000)).pct, 49.9);
assert.strictEqual(measure(transcript('m50', 500000)).pct, 50);
assert.strictEqual(measure(transcript('old', 150000, 'claude-sonnet-4-5')).pct, 75);
assert.strictEqual(measure(transcript('unknown', 500000, 'my-gateway-model')), null);
assert.strictEqual(measure(path.join(tmp, 'missing.jsonl')), null);
assert.strictEqual(measure(transcript('compacted', 700000, 'claude-sonnet-5-5', [JSON.stringify({ type: 'system', subtype: 'compact_boundary' })])), null);

// 역할 등록 전(미등록 세션)과 C에는 아무 동작도 없다
assert.strictEqual(stop('none', transcript('n', 800000)), null);
assert.strictEqual(start('c1', 'C'), null);
assert.strictEqual(stop('c1', transcript('c', 800000)), null);
assert.strictEqual(handle('sessionstart', { session_id: 'c1', cwd: tmp, source: 'compact' }), null);

// A: 임계값 전후
start('a1', 'A');
assert.strictEqual(stop('a1', transcript('a49', 499000)), null);
const fired = stop('a1', transcript('a50', 500000));
assert.strictEqual(fired.decision, 'block');
assert.match(fired.reason, /컨텍스트 50%/);
assert.match(fired.reason, /하위 세션 식별자/);
assert.match(fired.reason, /하위 세션이 아직 실행 중이다/);
assert.match(fired.reason, /A-main\.md/);
assert.match(fired.reason, /알림을 보낸 뒤 멈춘다[\s\S]*PushNotification/);
// 같은 구간의 반복 이벤트는 다시 실행하지 않는다
assert.strictEqual(stop('a1', transcript('a52', 520000)), null);
// 10%p 더 늘면 다시 알린다
assert.strictEqual(stop('a1', transcript('a61', 610000)).decision, 'block');
// 기준 아래로 내려갔다가 다시 넘으면 새로 알린다
assert.strictEqual(stop('a1', transcript('a30', 300000)), null);
assert.strictEqual(stop('a1', transcript('a55', 550000)).decision, 'block');
// 훅이 이어 붙인 턴, 실행 중인 작업, 측정 불가는 건너뛴다
start('a2', 'A');
assert.strictEqual(stop('a2', transcript('a70', 700000), { stop_hook_active: true }), null);
assert.strictEqual(stop('a2', transcript('a70', 700000), { background_tasks: [{ id: 't' }] }), null);
assert.strictEqual(stop('a2', transcript('unknown2', 700000, 'my-gateway-model')), null);
assert.strictEqual(JSON.parse(fs.readFileSync(path.join(stateDir, 'a2.json'), 'utf8')).note, '측정 불가');

// B: 기록 항목이 다르고, 세션별 파일이 분리된다
start('b1', 'B');
const b = stop('b1', transcript('b70', 700000));
assert.match(b.reason, /B가 직접 확인한 사실/);
assert.match(b.reason, /B-main\.md/);
assert.ok(fs.existsSync(path.join(stateDir, 'a1.json')) && fs.existsSync(path.join(stateDir, 'b1.json')));

// 압축: 직전 자동 기록, 직후 복원, 압축 후에도 기준 이상이면 한 번만 다른 안내
handle('precompact', { session_id: 'b1', cwd: tmp, trigger: 'manual' });
assert.ok(fs.existsSync(path.join(stateDir, 'B-main.snapshot.json')));
fs.writeFileSync(path.join(stateDir, 'B-main.md'), '작업: PR #9 라운드 2, SHA abc1234\n다음 행동: guard 검사 재실행');
const restored = handle('sessionstart', { session_id: 'b1', cwd: tmp, source: 'compact' });
assert.match(restored.hookSpecificOutput.additionalContext, /세션 B다/);
assert.match(restored.hookSpecificOutput.additionalContext, /PR #9 라운드 2/);
const again = stop('b1', transcript('b66', 660000));
assert.match(again.reason, /다시 압축하지 않는다/);
assert.strictEqual(stop('b1', transcript('b80', 800000)), null);

// 초기화 뒤 시작 프롬프트를 다시 넣으면 복구 기록이 따라온다 (세션 식별자가 바뀌어도)
const afterClear = start('b2', 'B');
assert.match(afterClear.hookSpecificOutput.additionalContext, /PR #9 라운드 2/);

// 역할 선언만 등록한다 (B 판정 R1-1): 배경에 세 역할을 나열해도, 뒤에 다른 역할을 언급해도 바뀌지 않는다
const role = (sid) => JSON.parse(fs.readFileSync(path.join(stateDir, `${sid}.json`), 'utf8')).role;
handle('prompt', { session_id: 'b3', cwd: tmp, prompt: '배경: 세션 A(개발)·B(평가)·C(기획)를 따로 둔다. 너는 이 프로젝트의 세션 B(평가)다. 평가 대상: PR #4.' });
assert.strictEqual(role('b3'), 'B');
handle('prompt', { session_id: 'b3', cwd: tmp, prompt: '판정을 세션 A(개발)에 전달할 수 있게 정리해라.' });
assert.strictEqual(role('b3'), 'B');
// 새 구조: 마더는 등록돼도 대상이 아니고, 하위 세션의 이벤트에는 관여하지 않는다
handle('prompt', { session_id: 'm1', cwd: tmp, prompt: '너는 이 프로젝트의 세션 M(마더)다.' });
assert.strictEqual(role('m1'), 'M');
assert.strictEqual(stop('m1', transcript('m80', 800000)), null);
handle('prompt', { session_id: 'a5', cwd: tmp, prompt: '너는 이 프로젝트의 세션 A(개발 관리)다.' });
assert.strictEqual(role('a5'), 'A');
assert.strictEqual(stop('a5', transcript('a5w', 800000), { agent_type: 'a-worker' }), null);
assert.strictEqual(handle('precompact', { session_id: 'a5', cwd: tmp, agent_type: 'a-worker' }), null);
assert.strictEqual(stop('a5', transcript('a5m', 800000)).decision, 'block');
// 표식이 없는 A도 한 번 등록되면 인용된 다른 역할 선언으로 바뀌지 않는다 (PR #4 R2-1)
start('a3', 'A');
handle('prompt', { session_id: 'a3', cwd: tmp, prompt: 'B의 시작 프롬프트는 "너는 이 프로젝트의 세션 B(평가)다."로 시작한다. 이 문구를 문서에 반영해라.' });
assert.strictEqual(role('a3'), 'A');
// B worktree의 표식은 잘못된 선언보다 우선한다
fs.mkdirSync(path.join(tmp, '.git'), { recursive: true });
fs.writeFileSync(path.join(tmp, '.claude', 'session-role'), 'B');
handle('prompt', { session_id: 'b4', cwd: tmp, prompt: '너는 이 프로젝트의 세션 A(개발)다.' });
assert.strictEqual(role('b4'), 'B');
assert.match(stop('b4', transcript('b4', 700000)).reason, /B가 직접 확인한 사실/);

fs.rmSync(tmp, { recursive: true, force: true });
console.log('context.test.js: 통과');
