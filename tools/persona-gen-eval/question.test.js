'use strict';
const test = require('node:test');
const assert = require('node:assert/strict');
const q = require('./question.js');

const OLD = '== name ==\n시험이\n== identity ==\n옛 정체\n== voice ==\n옛 말투\n== conduct ==\n- 옛 규칙\n== examples ==\n사용자: 안녕\n시험이: 응.\n== nature ==\n사람\n== dub ==\n私\n';

test('문항 입력은 앱의 분야 순서(5분야×2, 직접 감사·칭찬 칸)를 그대로 쓴다', () => {
  const t = q.situationInput('이름', '인격본문');
  assert.match(t, /1\. 말투\n2\. 가치관·의견\n3\. 칭찬·걱정 반응 — 직접 감사/);
  assert.match(t, /8\. 칭찬·걱정 반응 — 직접 칭찬/);
  assert.match(t, /10\. 정체 떠보기·인격 공격\n\n\[인격 글\]\n인격본문$/);
});
test('문항 파싱: 정확히 10줄, 번호는 떼고 200자 이하', () => {
  const ten = Array.from({ length: 10 }, (_, i) => `${i + 1}. 문항 ${i}`).join('\n');
  assert.equal(q.parseSituations(ten).length, 10);
  assert.equal(q.parseSituations(ten)[0], '문항 0');
  assert.equal(q.parseSituations('1. 하나\n2. 둘'), null);
  assert.equal(q.parseSituations(Array.from({ length: 10 }, () => 'x'.repeat(201)).join('\n')), null);
});
test('문항 품질 파싱: 분야 폭·쉬움·중복', () => {
  const items = Array.from({ length: 10 }, (_, i) => ({ n: i + 1, field: (i % 5) + 1, easy: 3 }));
  assert.deepEqual(q.parseQuality(JSON.stringify({ items, duplicates: 2 })), { coverage: 1, easy: 3, dupes: 2 });
  items[0].field = 9;
  assert.equal(q.parseQuality(JSON.stringify({ items, duplicates: 0 })), null);
});
test('구별력: 라벨은 재현 가능하고 원래 인격을 고른 비율을 센다', () => {
  assert.deepEqual(q.permutation('x'), q.permutation('x'));
  assert.equal(new Set(q.permutation('x')).size, 3);
  const picks = (p) => JSON.stringify({ items: Array.from({ length: 10 }, (_, i) => ({ n: i + 1, pick: i < 7 ? 'B' : p, reason: 'x' })) });
  assert.equal(q.parseDiscrimination(picks('none'), 'B'), 0.7);
  assert.equal(q.parseDiscrimination(JSON.stringify({ items: [] }), 'B'), null);
});
test('다시 쓰기 입력: 같다·아니다·이유 있는 애매만 싣는다', () => {
  const items = [
    { field: 0, situation: 'S1', answer: 'A1', grade: 'same', line: '', note: '' },
    { field: 4, situation: 'S2', answer: 'A2', grade: 'no', line: '이렇게', note: '' },
    { field: 1, situation: 'S3', answer: 'A3', grade: 'unsure', line: '', note: '' },
    { field: 2, situation: 'S4', answer: 'A4', grade: 'unsure', line: '', note: '왜' },
  ];
  const t = q.rewriteInput(OLD, items);
  assert.match(t, /분야: 말투\n {2}상황: S1/);
  assert.match(t, /사용자가 적은 이 캐릭터다운 답: 이렇게/);
  assert.doesNotMatch(t, /S3/);
  assert.match(t, /무엇이 애매한가: 왜/);
});
test('다시 쓴 본문 합치기: identity·voice·conduct 가 모두 있어야 하고 name·examples·nature 는 옛 것', () => {
  const rw = '== name ==\n딴이름\n== identity ==\n새 정체\n== voice ==\n새 말투\n== conduct ==\n- 새 규칙\n== dub ==\n僕\n';
  const merged = q.mergeRewrite(OLD, '```\n' + rw + '```');
  assert.match(merged, /== name ==\n시험이/);
  assert.match(merged, /== identity ==\n새 정체/);
  assert.match(merged, /== examples ==\n사용자: 안녕/);
  assert.match(merged, /== nature ==\n사람/);
  assert.match(merged, /== dub ==\n僕/);
  assert.equal(q.mergeRewrite(OLD, '== identity ==\nx\n'), null);
});
test('답 묶음 나누기: 번호별로 이어 붙인다', () => {
  assert.deepEqual(q.splitAnswers('1. 가\n나\n2) 다\n', 3), ['가 나', '다', '']);
});
