'use strict';
const test = require('node:test');
const assert = require('node:assert/strict');
const fs = require('node:fs');
const os = require('node:os');
const path = require('node:path');
const ev = require('./eval.js');

const checklist = ev.loadChecklist();
const N = checklist.length;
const PERSONA = '== name ==\n시험이\n== identity ==\n비밀원문표지 ' + '말수가 적다. '.repeat(30) + '\n== voice ==\n짧다.\n== conduct ==\n- 하나\n== examples ==\n사용자: 안녕\n시험이: 응.\n== dub ==\n私\n';
const tmp = () => fs.mkdtempSync(path.join(os.tmpdir(), 'gen-eval-'));
const judgeJson = (verdictOf, generic = false) => JSON.stringify({
  items: checklist.map((c) => ({ id: c.id, verdict: verdictOf(c.id), reason: '근거' })),
  ...(generic ? { generic: Array.from({ length: 10 }, (_, i) => ({ n: i + 1, generic: i < 3, ...(i < 3 ? { cause: ['voice', 'conduct', 'voice'][i] } : {}), reason: '근거' })) } : {}),
});

// 앱 실행 파일 대신 쓰는 가짜: 인자만 보고 응답한다. log 에 호출 인자를 남긴다.
function fakeExec({ verdictOf = () => '예', genCalls = 5, failAt = 0, failCode = 1, hideCount = false } = {}) {
  const log = [];
  const exec = async (args) => {
    log.push(args);
    if (failAt && log.length === failAt) return { code: failCode, stdout: failCode === 3 ? '연결 없음\n호출 0회\n' : '실패: 시험 오류\n호출 1회\n' };
    const get = (k) => args.find((a) => a.startsWith(`--${k}=`))?.slice(k.length + 3);
    if (args[0] === '--gen-eval-run') { fs.writeFileSync(get('eval-out'), PERSONA); return { code: 0, stdout: `성공\n${hideCount ? '' : `호출 ${genCalls}회\n`}` }; }
    const instr = fs.readFileSync(get('eval-instr'), 'utf8');
    const out = instr.includes('평가 항목 목록과 인격 파일') ? judgeJson(verdictOf) : instr.includes('일반 AI 같음') ? judgeJson(verdictOf, true) : '1. 답\n2. 답';
    fs.writeFileSync(get('eval-out'), out);
    return { code: 0, stdout: '성공\n호출 1회\n' };
  };
  return { exec, log };
}
const base = (over) => ({ cap: 80, outDir: tmp(), allowedRoot: os.tmpdir(), print: () => {}, ...over });

test('체크리스트는 25개 이상이고 항목 글은 기준본 문장을 길게 옮기지 않는다', () => {
  assert.ok(N >= 25 && N <= 40);
  const ref = fs.readFileSync(path.join(__dirname, '..', '..', 'docs', 'reference', 'suzune-persona.txt'), 'utf8');
  for (const c of checklist) assert.ok(!ref.includes(c.text), `항목 ${c.id} 가 기준본 문장과 같음`);
});

test('반영률 = (예 + 0.5×부분) / 전체, 판정이 빠지면 오류', () => {
  const m = new Map(); for (let i = 1; i <= 4; i += 1) m.set(i, ['예', '부분', '아니오', '예'][i - 1]);
  assert.equal(ev.rate(m, 4), 0.625);
  m.delete(2); assert.throws(() => ev.rate(m, 4), { reason: 'judge_invalid' });
  m.set(2, '맞음'); assert.throws(() => ev.rate(m, 4), { reason: 'judge_invalid' });
});

test('판정자 응답은 JSON 앞뒤 글이 있어도 읽고, 일반 AI 같음은 10개여야 한다', () => {
  const ok = ev.parseJudge('결과:\n' + judgeJson(() => '부분', true) + '\n끝', N, true);
  assert.equal(ev.rate(ok.verdicts, N), 0.5); assert.equal(ok.generic.size, 10);
  assert.throws(() => ev.parseJudge('JSON 아님', N, false), { reason: 'judge_invalid' });
  assert.throws(() => ev.parseJudge(judgeJson(() => '예'), N, true), { reason: 'judge_invalid' });  // generic 없음
});

test('세 번 생성 평균을 내고 목표 0.60 과 비교한다. 호출 수는 합계가 맞는다', async () => {
  const lines = [];
  const f = fakeExec({ verdictOf: (id) => (id <= 20 ? '예' : '아니오') });  // 20/33 ≈ 0.606
  const r = await ev.run(base({ exec: f.exec, print: (l) => lines.push(l) }));
  assert.ok(r.ok);
  assert.equal(r.result.gate.runs.length, 3);
  assert.equal(r.result.gate.mean, Number((20 / N).toFixed(4)));
  assert.equal(r.result.gate.pass, 20 / N >= 0.6);
  assert.equal(r.result.calls.total, 3 * (5 + 1) + 2);  // 생성 5×3, 판정 3, 지표 2 는 첫 회차만(답 1, 판정 1)
  assert.equal(r.result.indicator2.length, 1); assert.equal(r.result.indicator2[0].genericAnswers, 3);
  const f2 = fakeExec({ verdictOf: () => '부분' });
  const r2 = await ev.run(base({ exec: f2.exec, ind2: 'none' }));
  assert.equal(r2.result.gate.mean, 0.5); assert.equal(r2.result.gate.pass, false); assert.equal(r2.result.calls.total, 18);
  assert.ok(lines.every((l) => !l.includes('비밀원문표지')));  // 인격 파일 원문은 콘솔에 내지 않는다
  assert.ok(JSON.stringify(r.result).includes('근거') && !JSON.stringify(r.result).includes('비밀원문표지'));  // 결과 표에도 원문이 없다
});

test('호출 상한을 넘기기 전에 멈추고, 합계는 상한을 넘지 않는다', async () => {
  for (const cap of [1, 6, 8, 12, 13, 20]) {
    const f = fakeExec();
    const r = await ev.run(base({ exec: f.exec, cap }));
    assert.ok(r.result.calls.total <= cap, `cap ${cap}: ${r.result.calls.total}`);
    if (cap < 20) assert.equal(r.result.stoppedBy?.reason, 'cap_reached');
  }
  // 호출 수를 읽지 못하면 최대치(생성 6회)로 센다
  const f = fakeExec({ hideCount: true });
  const r = await ev.run(base({ exec: f.exec, cap: 7 }));
  assert.equal(r.result.calls.generate, 6);
});

test('첫 실패에서 멈추고 더 호출하지 않는다', async () => {
  const f = fakeExec({ failAt: 3 });  // 1 생성, 2 판정, 3 번째(지표 2 답) 실패
  const r = await ev.run(base({ exec: f.exec }));
  assert.equal(r.result.stoppedBy.reason, 'call_failed'); assert.equal(f.log.length, 3); assert.equal(r.result.gate.runs.length, 1);
  assert.equal(r.result.gate.mean, null);
});

test('연결이 없으면(종료 코드 3) 사용자에게 로그인을 요청하는 이유로 멈춘다', async () => {
  const f = fakeExec({ failAt: 1, failCode: 3 });
  const r = await ev.run(base({ exec: f.exec }));
  assert.equal(r.result.stoppedBy.reason, 'no_connection'); assert.match(r.result.stoppedBy.text, /로그인/); assert.equal(f.log.length, 1);
});

test('상한·결과 폴더 검사: 호출 0회로 끝난다', async () => {
  for (const cap of [0, 81, 1.5, undefined]) { const f = fakeExec(); const r = await ev.run(base({ exec: f.exec, cap })); assert.equal(r.result.stoppedBy.reason, 'cap_invalid'); assert.equal(f.log.length, 0); }
  const f = fakeExec(); const r = await ev.run(base({ exec: f.exec, outDir: path.join(__dirname, 'out') }));
  assert.equal(r.result.stoppedBy.reason, 'out_invalid'); assert.equal(f.log.length, 0);
  // 허용 루트 밖이면(저장소 밖이어도) 호출 0회로 거부
  const g = fakeExec(); const r2 = await ev.run(base({ exec: g.exec, allowedRoot: path.join(tmp(), 'only-here'), outDir: tmp() }));
  assert.equal(r2.result.stoppedBy.reason, 'out_invalid'); assert.equal(g.log.length, 0);
});

test('일반화 점검은 점수 없이 형식 문제만 적는다', async () => {
  const f = fakeExec();
  const r = await ev.run(base({ exec: f.exec, runs: 1, ind2: 'none', general: ['가상 인물|가상 작품', '또 다른 인물|다른 작품'] }));
  assert.equal(r.result.general.length, 2); assert.deepEqual(r.result.general[0].issues, []);
  assert.deepEqual(ev.formatIssues(PERSONA.replace(/== dub ==[\s\S]*$/, '')), ['구역 없음: dub']);
  assert.ok(ev.formatIssues(PERSONA + '== sources ==\nhttps://a.test\n').some((x) => x.includes('sources')));
  assert.ok(ev.formatIssues(PERSONA.replace('말수가 적다.', '「아주 길게 옮겨 온 원작 대사」')).some((x) => x.includes('인용')));
});

test('인자 해석: 실행 파일과 상한이 있어야 하고 --general 은 여러 번 쓸 수 있다', () => {
  assert.equal(ev.parseArgs(['--cap=10']), null);
  assert.equal(ev.parseArgs(['--exe=a.exe']), null);
  assert.equal(ev.parseArgs(['--exe=a.exe', '--cap=10', '--bad']), null);
  const o = ev.parseArgs(['--exe=a.exe', '--cap=40', '--runs=2', '--ind2=all', '--general=가|나', '--general=다|라']);
  assert.deepEqual([o.cap, o.runs, o.ind2, o.general.length], [40, 2, 'all', 2]);
});

test('지표 2 는 일반 AI 같은 답마다 원인 칸을 세고 칸 값이 틀리면 기타로 센다', async () => {
  const lines = [];
  const f = fakeExec();
  const r = await ev.run(base({ exec: f.exec, ind2: 'all', print: (l) => lines.push(l) }));
  assert.equal(r.result.indicator2.length, 3);
  assert.deepEqual(r.result.indicator2[0].causes, { identity: 0, voice: 2, conduct: 1, dub: 0, 기타: 0 });
  assert.deepEqual(r.result.indicator2Summary.causes, { identity: 0, voice: 6, conduct: 3, dub: 0, 기타: 0 });
  assert.equal(r.result.indicator2Summary.meanGeneric, 3);
  assert.ok(lines.some((l) => l.includes('원인 칸 voice 2, conduct 1')) && lines.some((l) => l.startsWith('지표 2 평균')));
  assert.equal(r.result.calls.total, 3 * (5 + 1 + 2));
  assert.ok(!JSON.stringify(r.result).includes('비밀원문표지') && lines.every((l) => !l.includes('비밀원문표지')));  // 원인 칸 진단에도 인격 원문이 나오지 않는다
  const bad = ev.parseJudge(JSON.stringify({ items: JSON.parse(judgeJson(() => '예')).items, generic: Array.from({ length: 10 }, (_, i) => ({ n: i + 1, generic: i < 2, ...(i === 0 ? { cause: '엉뚱' } : {}), reason: '근거' })) }), N, true);
  assert.equal(bad.generic.get(1).cause, '기타'); assert.equal(bad.generic.get(1).causeValid, false);
  assert.equal(bad.generic.get(2).cause, '기타'); assert.equal(bad.generic.get(3).cause, null);  // false 답에는 칸이 없다
});

test('판정자 근거가 인격·답 원문과 12글자 이상 겹치면 결과에서 지운다', () => {
  const persona = '캐릭터는 아주 특별한 비밀 문장을 가지고 있다.';
  assert.equal(ev.safeReason('이 캐릭터는 아주 특별한 비밀 문장을 쓴다', [persona]), '(원문과 겹쳐 지움)');
  assert.equal(ev.safeReason('말투 칸이 비어 있음', [persona]), '말투 칸이 비어 있음');
  const items = JSON.parse(judgeJson(() => '예')).items.map((x) => ({ ...x, reason: '아주 특별한 비밀 문장을 가지고' }));
  const j = ev.parseJudge(JSON.stringify({ items }), N, false, [persona]);
  assert.equal(j.reasons.get(1), '(원문과 겹쳐 지움)');
});
