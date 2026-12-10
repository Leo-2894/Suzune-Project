'use strict';
const test = require('node:test');
const assert = require('node:assert/strict');
const fs = require('node:fs');
const os = require('node:os');
const path = require('node:path');
const m = require('./method.js');

const PERSONA = '== name ==\n시험이\n== identity ==\n너는 시험이야.\n== voice ==\n반말을 쓴다.\n== conduct ==\n- 칭찬에는 짧게 답한다.\n== examples ==\n사용자: 안녕\n시험이: 응.\n== dub ==\n私\n';
const DONOR = '== name ==\n다른이\n== identity ==\n너는 다른이야.\n== voice ==\n존댓말을 쓴다.\n== conduct ==\n- 다른 규칙.\n== dub ==\n僕\n';
const tmp = () => fs.mkdtempSync(path.join(os.tmpdir(), 'm97-'));

test('대조군: C1 은 voice·conduct 를 비우고 나머지는 그대로', () => {
  const s = m.splitSections(m.makeControl(PERSONA, 'C1'));
  assert.equal(s.find((x) => x.name === 'voice').body, '');
  assert.equal(s.find((x) => x.name === 'conduct').body, '');
  assert.equal(s.find((x) => x.name === 'identity').body, '너는 시험이야.');
  assert.equal(s.find((x) => x.name === 'dub').body, '私');
});
test('대조군: C2 는 다른 캐릭터의 voice·conduct, C3 는 일반 상담원 규칙', () => {
  const c2 = m.splitSections(m.makeControl(PERSONA, 'C2', DONOR));
  assert.equal(c2.find((x) => x.name === 'voice').body, '존댓말을 쓴다.');
  assert.equal(c2.find((x) => x.name === 'identity').body, '너는 시험이야.');
  const c3 = m.splitSections(m.makeControl(PERSONA, 'C3'));
  assert.match(c3.find((x) => x.name === 'voice').body, /정중한 존댓말/);
  assert.throws(() => m.makeControl(PERSONA, 'C2'), /donor/);
  assert.throws(() => m.makeControl(PERSONA, 'C9'), /C1/);
});
test('충실도 파싱: 7분야 모두·0~2점이어야 한다', () => {
  const ok = JSON.stringify({ fields: [1, 2, 3, 4, 5, 6, 7].map((f) => ({ f, score: f % 3, reason: 'x' })) });
  assert.equal(m.parseFidelity('```json\n' + ok + '\n```').m1, (1 + 2 + 0 + 1 + 2 + 0 + 1) / 14);
  assert.equal(m.parseFidelity(JSON.stringify({ fields: [{ f: 1, score: 2 }] })), null);
  assert.equal(m.parseFidelity(JSON.stringify({ fields: [1, 2, 3, 4, 5, 6, 7].map((f) => ({ f, score: 3 })) })), null);
  assert.equal(m.parseFidelity('아님'), null);
});
test('답 판정 파싱: 번호를 모두 채워야 하고 중복은 첫 값', () => {
  const items = (k) => Array.from({ length: k }, (_, i) => ({ n: i + 1, verdict: i % 2 ? '부분' : '예', generic: i === 0 }));
  assert.deepEqual(m.parseAnswers(JSON.stringify({ items: items(4) }), 4), { m2: (1 + 0.5 + 1 + 0.5) / 4, generic: 1 });
  assert.equal(m.parseAnswers(JSON.stringify({ items: items(3) }), 4), null);
  assert.equal(m.parseAnswers(JSON.stringify({ items: [{ n: 1, verdict: '모름', generic: false }] }), 1), null);
});
test('잡음은 같은 캐릭터·모델·조건의 (최대-최소) 평균, 반복 1개는 뺀다', () => {
  const rows = [
    { char: 'a', model: 'x', m1: 0.5 }, { char: 'a', model: 'x', m1: 0.7 }, { char: 'a', model: 'x', m1: 0.6 },
    { char: 'b', model: 'x', m1: 0.4 }, { char: 'b', model: 'x', m1: 0.5 },
    { char: 'c', model: 'x', m1: 0.9 },
  ];
  const n = m.noise(rows, 'm1');
  assert.equal(n.n, 2);
  assert.ok(Math.abs(n.value - (0.2 + 0.1) / 2) < 1e-9);
});
test('대조군 타당성: 9쌍 중 8쌍 이상 + 평균 차이 ≥ 3N 이어야 통과', () => {
  const rows = [];
  for (const c of ['a', 'b', 'c']) { rows.push({ char: c, kind: 'baseline', m1: 0.8 }); for (const k of ['C1', 'C2', 'C3']) rows.push({ char: c, kind: k, m1: 0.3 }); }
  assert.equal(m.validity(rows, 'm1', 0.05).pass, true);
  assert.equal(m.validity(rows, 'm1', 0.2).pass, false);  // 3N=0.6 > 차이 0.5
  rows.find((r) => r.char === 'a' && r.kind === 'C1').m1 = 0.9;  // 한 쌍이 뒤집혀도 8/9 라 통과
  assert.equal(m.validity(rows, 'm1', 0.05).pass, true);
  rows.find((r) => r.char === 'a' && r.kind === 'C2').m1 = 0.9;  // 둘 뒤집히면 7/9
  assert.equal(m.validity(rows, 'm1', 0.05).pass, false);
  assert.equal(m.validity([], 'm1', 0.05).pass, false);
});
test('장부: 상한을 넘기 전에 멈추고, 실제 호출 수로 고친다', async () => {
  const dir = tmp(); const ledger = path.join(dir, 'l.json');
  fs.writeFileSync(ledger, JSON.stringify({ total: 1500, entries: [{ label: 'x', calls: 1497 }] }));
  await assert.rejects(m.charged({ exe: 'e', ledger }, 'big', 6, [], async () => ({ code: 0, stdout: '' })), /장부 초과/);
  const r = await m.charged({ exe: 'e', ledger }, 'ok', 3, [], async () => ({ code: 0, stdout: '모델 m1\n성공\n호출 2회\n' }));
  assert.equal(r.calls, 2);
  assert.equal(r.ledger, 1499);
  assert.equal(m.readLedger(ledger).entries.at(-1).model, 'm1');
});

test('앱 경로 답: 앱 요청 구성의 답만 번호 목록으로 만들고, 문항이 빠지면 버린다', () => {
  const rows = [{ variant: 'full', probe: 2, answer: '둘\n줄' }, { variant: 'full', probe: 1, answer: '하나' }, { variant: 'system-with-boundary', probe: 1, answer: 'x' }];
  assert.equal(m.numberedFromRows(JSON.stringify({ rows }), 2), '1. 하나\n2. 둘 줄');
  assert.equal(m.numberedFromRows(JSON.stringify({ rows }), 3), '');
  assert.equal(m.numberedFromRows('깨짐', 1), '');
});

test('wrapPersona: W1 은 voice·conduct 줄만 절반, W4 는 examples 구역만 뺀다', () => {
  const t = ['== name ==', 'n', '== identity ==', 'i1', 'i2', '== voice ==', 'v1', 'v2', 'v3', '== conduct ==', 'c1', 'c2', '== examples ==', 'e', ''].join(String.fromCharCode(10));
  const w1 = require('./method.js').splitSections(require('./method.js').wrapPersona(t, 'W1'));
  assert.deepStrictEqual(w1.map((s) => s.body.split(String.fromCharCode(10)).length), [1, 2, 2, 1, 1]);
  const w4 = require('./method.js').splitSections(require('./method.js').wrapPersona(t, 'W4'));
  assert.deepStrictEqual(w4.map((s) => s.name), ['name', 'identity', 'voice', 'conduct']);
});
