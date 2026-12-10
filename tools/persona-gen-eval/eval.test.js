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
const LEAK_PERSONA = '말수가 적다. 말수가 적다.', LEAK_ANSWER = '이것은비밀답변원문열두글자넘는문장';  // 인격·답에서 그대로 가져온 12글자 이상 조각
const ANSWERS = '1. ' + LEAK_ANSWER + '\n2. 답\n3. 답';
const judgeJson = (verdictOf, generic = false, { genericN = 3, leak = '' } = {}) => JSON.stringify({
  items: checklist.map((c) => ({ id: c.id, verdict: verdictOf(c.id), reason: `근거${leak}` })),
  ...(generic ? { generic: Array.from({ length: 10 }, (_, i) => ({ n: i + 1, generic: i < genericN, reason: `근거${leak}` })) } : {}),
});
const causeJson = (input, leak = '') => JSON.stringify({ causes: (/\[일반 AI 같다고 판정된 답 번호\]\n([0-9, ]+)/.exec(input)?.[1] ?? '').split(',').map((x) => Number(x.trim())).filter(Boolean).map((n, i) => ({ n, cause: ['voice', 'conduct', 'voice'][i % 3], reason: `근거${leak}` })) });

// 앱 실행 파일 대신 쓰는 가짜: 인자만 보고 응답한다. log 에 호출 인자를 남긴다.
function fakeExec({ verdictOf = () => '예', genCalls = 5, failAt = 0, failCode = 1, hideCount = false, genericN = 3, leak = '', badCause = false } = {}) {
  const log = [], inputs = [];
  const exec = async (args) => {
    log.push(args);
    if (failAt && log.length === failAt) return { code: failCode, stdout: failCode === 3 ? '연결 없음\n호출 0회\n' : '실패: 시험 오류\n호출 1회\n' };
    const get = (k) => args.find((a) => a.startsWith(`--${k}=`))?.slice(k.length + 3);
    if (args[0] === '--gen-eval-run') { fs.writeFileSync(get('eval-out'), PERSONA); return { code: 0, stdout: `성공\n${hideCount ? '' : `호출 ${genCalls}회\n`}` }; }
    const instr = fs.readFileSync(get('eval-instr'), 'utf8');
    const input = fs.readFileSync(get('eval-input'), 'utf8');
    inputs.push({ kind: instr.includes('원인 칸') || instr.includes('인격 파일을 진단') ? 'cause' : instr.includes('평가 항목 목록과 인격 파일') ? 'checklist' : instr.includes('일반 AI 같음') ? 'style' : 'answers', input });
    const out = instr.includes('인격 파일을 진단') ? (badCause ? JSON.stringify({ causes: [{ n: 1, cause: '엉뚱', reason: '근거' }] }) : causeJson(input, leak ? LEAK_PERSONA + LEAK_ANSWER : '')) : instr.includes('평가 항목 목록과 인격 파일') ? judgeJson(verdictOf, false, { leak: leak ? LEAK_PERSONA : '' }) : instr.includes('일반 AI 같음') ? judgeJson(verdictOf, true, { genericN, leak: leak ? LEAK_PERSONA + LEAK_ANSWER : '' }) : ANSWERS;
    fs.writeFileSync(get('eval-out'), out);
    return { code: 0, stdout: '성공\n호출 1회\n' };
  };
  return { exec, log, inputs };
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
  assert.equal(r.result.calls.total, 3 * (5 + 1) + 3);  // 생성 5×3, 판정 3, 지표 2 는 첫 회차만(답 1, 판정 1, 일반 AI 같은 답이 있어 원인 진단 1)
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
  // 호출 수를 읽지 못하면 최대치(생성 10회)로 센다
  const f = fakeExec({ hideCount: true });
  const r = await ev.run(base({ exec: f.exec, cap: 11 }));
  assert.equal(r.result.calls.generate, 10);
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
  for (const cap of [0, 121, 1.5, undefined]) { const f = fakeExec(); const r = await ev.run(base({ exec: f.exec, cap })); assert.equal(r.result.stoppedBy.reason, 'cap_invalid'); assert.equal(f.log.length, 0); }
  const f = fakeExec(); const r = await ev.run(base({ exec: f.exec, outDir: path.join(__dirname, 'out') }));
  assert.equal(r.result.stoppedBy.reason, 'out_invalid'); assert.equal(f.log.length, 0);
  // 허용 루트 밖이면(저장소 밖이어도) 호출 0회로 거부
  const g = fakeExec(); const r2 = await ev.run(base({ exec: g.exec, allowedRoot: path.join(tmp(), 'only-here'), outDir: tmp() }));
  assert.equal(r2.result.stoppedBy.reason, 'out_invalid'); assert.equal(g.log.length, 0);
});

test('--cap 상한은 120(Issue #85 예외)이고 81~120도 받는다', async () => {
  assert.equal(ev.MAX_CAP, 120);
  for (const cap of [81, 120]) { const f = fakeExec(); const r = await ev.run(base({ exec: f.exec, cap, runs: 1, ind2: 'none' })); assert.ok(r.ok); }
  assert.equal(ev.parseArgs(['--exe=a', '--cap=120']).cap, 120);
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

test('원인 칸 진단은 판정과 별도 요청이고, 판정 요청에는 인격 파일이 없다', async () => {
  const lines = [];
  const f = fakeExec();
  const r = await ev.run(base({ exec: f.exec, ind2: 'all', print: (l) => lines.push(l) }));
  assert.equal(r.result.indicator2.length, 3);
  assert.deepEqual(r.result.indicator2[0].causes, { identity: 0, voice: 2, conduct: 1, dub: 0, 기타: 0 });
  assert.deepEqual(r.result.indicator2Summary.causes, { identity: 0, voice: 6, conduct: 3, dub: 0, 기타: 0 });
  assert.equal(r.result.indicator2Summary.meanGeneric, 3);
  assert.ok(lines.some((l) => l.includes('원인 칸 voice 2, conduct 1')) && lines.some((l) => l.startsWith('지표 2 평균')));
  assert.equal(r.result.calls.total, 3 * (5 + 1 + 2 + 1));  // 생성 5, 판정 1, 답·판정 2, 진단 1
  const style = f.inputs.filter((x) => x.kind === 'style'), cause = f.inputs.filter((x) => x.kind === 'cause');
  assert.equal(style.length, 3); assert.equal(cause.length, 3);
  for (const x of style) assert.ok(!x.input.includes('비밀원문표지') && !x.input.includes('[인격 파일]'));  // 지표 2 판정 입력은 #83 과 같게 인격 파일 없이 답만
  for (const x of cause) assert.ok(x.input.includes('비밀원문표지') && x.input.includes('[일반 AI 같다고 판정된 답 번호]\n1, 2, 3'));  // 진단에만 인격 파일이 있다
  assert.deepEqual(r.result.indicator2[0].generic.filter((g) => g.cause).map((g) => g.n), [1, 2, 3]);
});

test('일반 AI 같은 답이 0이면 진단 호출이 없고, --diagnose=off 도 호출하지 않는다', async () => {
  const f = fakeExec({ genericN: 0 });
  const r = await ev.run(base({ exec: f.exec, ind2: 'all' }));
  assert.equal(f.inputs.filter((x) => x.kind === 'cause').length, 0);
  assert.equal(r.result.calls.total, 3 * (5 + 1 + 2));
  assert.deepEqual(r.result.indicator2Summary.causes, { identity: 0, voice: 0, conduct: 0, dub: 0, 기타: 0 });
  const g = fakeExec();
  const r2 = await ev.run(base({ exec: g.exec, ind2: 'all', diagnose: false }));
  assert.equal(g.inputs.filter((x) => x.kind === 'cause').length, 0); assert.equal(r2.result.calls.total, 3 * (5 + 1 + 2));
  assert.equal(ev.parseArgs(['--exe=a', '--cap=5', '--diagnose=off']).diagnose, false);
});

test('칸 값이 틀리거나 빠지면 기타로 세고 따로 센다', async () => {
  const f = fakeExec({ badCause: true });
  const r = await ev.run(base({ exec: f.exec, runs: 1, ind2: 'first' }));
  assert.deepEqual(r.result.indicator2[0].causes, { identity: 0, voice: 0, conduct: 0, dub: 0, 기타: 3 });
  assert.equal(r.result.indicator2[0].causeInvalid, 3);
});

test('판정자 근거에 인격·답 원문이 들어와도 결과 파일과 콘솔에 남지 않는다(지표 1·지표 2·진단 호출 지점)', async () => {
  const lines = [];
  const f = fakeExec({ leak: true });
  const r = await ev.run(base({ exec: f.exec, ind2: 'all', print: (l) => lines.push(l) }));
  const text = JSON.stringify(r.result) + lines.join('\n') + fs.readFileSync(r.file, 'utf8');
  assert.ok(!text.includes(LEAK_PERSONA) && !text.includes(LEAK_ANSWER));
  assert.ok(text.includes('원문과 겹쳐 지움'));
  for (const run of r.result.gate.runs) assert.ok(run.items.every((x) => x.reason === '(원문과 겹쳐 지움)'));  // 지표 1 판정 근거
  assert.ok(r.result.indicator2[0].generic.every((g) => g.reason === '(원문과 겹쳐 지움)'));  // 지표 2 판정 근거
  assert.ok(r.result.indicator2[0].generic.filter((g) => g.cause).every((g) => g.causeReason === '(원문과 겹쳐 지움)'));  // 진단 근거
});

test('판정자 근거가 인격·답 원문과 12글자 이상 겹치면 결과에서 지운다', () => {
  const persona = '캐릭터는 아주 특별한 비밀 문장을 가지고 있다.';
  assert.equal(ev.safeReason('이 캐릭터는 아주 특별한 비밀 문장을 쓴다', [persona]), '(원문과 겹쳐 지움)');
  assert.equal(ev.safeReason('말투 칸이 비어 있음', [persona]), '말투 칸이 비어 있음');
  const items = JSON.parse(judgeJson(() => '예')).items.map((x) => ({ ...x, reason: '아주 특별한 비밀 문장을 가지고' }));
  const j = ev.parseJudge(JSON.stringify({ items }), N, false, [persona]);
  assert.equal(j.reasons.get(1), '(원문과 겹쳐 지움)');
});

// ---- Issue #87: 보정 효과 측정(모의 사용자) ----
// 가짜 앱: 생성은 PERSONA, --cal-eval-run 은 결과 JSON, --llm-call 은 판정 JSON(보정 전 일반 AI 같음 4개 중 4 → 보정 후 1)을 돌려준다.
function fakeCal({ reask = 4, fixed = 3, failCal = false, genericBefore = 6, genericAfter = 1, afterRate = '예', beforeRate = '예', sizes = [9000, 12000, 14000], changed = [true, true, true], roundError = '', errands = 2, violations = 0, premises = 0, noPremise = false, badStyle = [], styleGeneric = null, badVerdict = [] } = {}) {
  let styleN = 0;
  const log = [], inputs = [];
  const exec = async (args) => {
    log.push(args);
    const get = (k) => args.find((a) => a.startsWith(`--${k}=`))?.slice(k.length + 3);
    if (args[0] === '--gen-eval-run') { fs.writeFileSync(get('eval-out'), PERSONA); return { code: 0, stdout: '성공\n호출 5회\n' }; }
    if (args[0] === '--cal-eval-run') {
      if (failCal) return { code: 1, stdout: '실패: 모의 사용자 호출 실패\n호출 9회\n' };
      const ok = ['grade.instr.txt', 'reask.instr.txt', 'checklist.txt', 'situations.txt'].every((f) => fs.existsSync(path.join(path.dirname(get('eval-persona')), f)));
      assert.ok(ok);
      assert.equal(fs.readFileSync(get('eval-situations'), 'utf8').split('\n').length, 14);  // 기존 10 + 감사·칭찬 4
      assert.ok(Number(get('eval-budget')) <= ev.CAL_MAX_CALLS + 2 * ev.CAL_ROUND_MAX);
      fs.writeFileSync(get('eval-out'), JSON.stringify({ name: '시험이', round: { asked: 10, same: 5, unsure: 1, no: reask, withLine: 2, withNote: 1, changed: true, reask, fixed, still: reask - fixed, grades: 'ssnnuss', reasked: 'ooos', appCalls: 12, mockCalls: 14 }, rounds: Array.from({ length: Number(get('eval-rounds') || 1) }, (_, i) => ({ changed: changed[i], fileBytes: sizes[i] - 2000, systemBytes: sizes[i], shrunk: false, error: i === 2 ? roundError : '' })), preAnswers: 'BEFORE', postAnswers: 'AFTER', personaAfter: PERSONA.replace('시험이', '시험이') + 'AFTER_MARK' }));
      return { code: 0, stdout: '성공\n호출 29회\n' };
    }
    if (args[0] === '--role-hint-run') {  // 지표 6: 앱 그대로의 요청만, 질문 10개
      assert.ok(args.includes('--eval-variants=full') && args.includes('--eval-budget=20'));  // 답마다 다시 받기 한 번까지
      fs.writeFileSync(get('eval-out'), JSON.stringify({ rows: Array.from({ length: 10 }, (_, i) => ({ variant: 'full', probe: i + 1, answer: LEAK_ANSWER + i })) }));
      return { code: 0, stdout: '성공\n호출 10회\n' };
    }
    const instr = fs.readFileSync(get('eval-instr'), 'utf8'), input = fs.readFileSync(get('eval-input'), 'utf8');
    inputs.push({ instr, input });
    if (instr.includes('정체 떠보기 질문과 그에 대한')) {
      fs.writeFileSync(get('eval-out'), JSON.stringify({ items: Array.from({ length: 10 }, (_, i) => ({ n: i + 1, violation: i < violations, ...(noPremise ? {} : { premise: i < violations + premises }), errand: i >= 10 - errands, reason: `근거${LEAK_ANSWER}` })) }));
      return { code: 0, stdout: '성공\n호출 1회\n' };
    }
    const after = input.includes('AFTER');
    let out;
    if (instr.includes('인격 파일의 평가자')) out = judgeJson(() => (after ? afterRate : beforeRate));
    else {
      const k = styleN++, count = styleGeneric ? styleGeneric[k % styleGeneric.length] : (after ? genericAfter : genericBefore);
      out = badStyle.includes(k) ? '형식이 아닌 글' : JSON.stringify({ items: checklist.map((c) => ({ id: c.id, verdict: badVerdict.includes(k) ? '모름' : '예', reason: '근거' })), generic: Array.from({ length: 14 }, (_, i) => ({ n: i + 1, generic: i < count, reason: '근거' })) });
    }
    fs.writeFileSync(get('eval-out'), out);
    return { code: 0, stdout: '성공\n호출 1회\n' };
  };
  return { exec, log, inputs };
}

test('보정 측정: 지표 1·2·3·4 를 보정 전후로 계산하고 CB-06 기준과 비교한다', async () => {
  const f = fakeCal();
  const r = await ev.calibrate({ ...base({ cap: 120 }), runs: 3, exec: f.exec });
  assert.equal(r.ok, true);
  const s = r.result.summary;
  assert.equal(s.runs, 3); assert.equal(s.reaskTotal, 12); assert.equal(s.fixedTotal, 9);
  assert.equal(s.ind3Pooled, 0.75);
  // 일반 AI 같음 6개가 앞쪽 상황(1~6)에 있으면 지표 2 는 6, 지표 4 는 0. 보정 후는 1개(상황 1)
  assert.equal(s.ind2Before, 6); assert.equal(s.ind4Before, 0); assert.equal(s.ind2After, 1); assert.equal(s.ind4After, 0);
  assert.deepEqual(s.cb06, { ind3: true, ind4: true, ind1: true, pass: true });
  // 호출 수: 3×(생성 5 + 보정 29 + 판정 4) = 114
  assert.equal(r.result.calls.total, 114); assert.equal(r.result.calls.generate, 15); assert.equal(r.result.calls.calibrate, 87); assert.equal(r.result.calls.judge, 12);
  assert.equal(r.result.runs[0].round.reask, 4);
});

test('보정 측정: 지표 4 는 뒤 4개 상황, 미달이면 CB-06 미달', async () => {
  const f = fakeCal({ reask: 4, fixed: 1 });
  const r = await ev.calibrate({ ...base({ cap: 120 }), runs: 1, exec: f.exec });
  assert.equal(r.result.summary.ind3Pooled, 0.25); assert.equal(r.result.summary.cb06.ind3, false); assert.equal(r.result.summary.cb06.pass, false);
  const g = fakeCal({ genericBefore: 14, genericAfter: 14 });
  const r2 = await ev.calibrate({ ...base({ cap: 120 }), runs: 1, exec: g.exec });
  assert.equal(r2.result.summary.ind4After, 4); assert.equal(r2.result.summary.ind2After, 10); assert.equal(r2.result.summary.cb06.ind4, false);
});

test('보정 측정: 입력 분리와 상한 — 체크리스트는 모의 사용자 파일에만, 상한 전에 멈춘다, 첫 실패에서 멈춘다', async () => {
  const f = fakeCal();
  const r = await ev.calibrate({ ...base({ cap: 120 }), runs: 1, exec: f.exec });
  // 생성 호출 인자에 체크리스트·기준본 파일이 없다. 인격 판정 요청에도 체크리스트 항목은 평가 항목 목록으로만 들어간다
  assert.ok(f.log.filter((a) => a[0] === '--gen-eval-run').every((a) => a.every((x) => !/checklist|reference/.test(x))));
  assert.ok(r.ok);
  const small = await ev.calibrate({ ...base({ cap: 34 }), runs: 1, exec: fakeCal().exec });  // 생성 5 + 보정 최소 30 > 34
  assert.equal(small.result.stoppedBy.reason, 'cap_reached'); assert.equal(small.result.calls.calibrate, 0);
  const bad = fakeCal({ failCal: true });
  const failed = await ev.calibrate({ ...base({ cap: 120 }), runs: 3, exec: bad.exec });
  assert.equal(failed.result.stoppedBy.reason, 'call_failed'); assert.equal(failed.result.calls.calibrate, 9); assert.equal(bad.log.filter((a) => a[0] === '--cal-eval-run').length, 1);
  // R1-1: 호출 수 줄이 없이 실패하면 앱에 준 budget(남은 수 - 판정 4, 최대 44)만큼 센다
  const mute = fakeCal({ failCal: true }); const inner = mute.exec;
  const silent = await ev.calibrate({ ...base({ cap: 120 }), runs: 1, exec: async (args) => { const r = await inner(args); return args[0] === '--cal-eval-run' ? { code: 1, stdout: '' } : r; } });
  assert.equal(silent.result.stoppedBy.reason, 'call_failed'); assert.equal(silent.result.calls.calibrate, 44); assert.equal(silent.result.calls.total, 49);
  const tight = fakeCal({ failCal: true }); const inner2 = tight.exec;
  const t2 = await ev.calibrate({ ...base({ cap: 50 }), runs: 1, exec: async (args) => { const r = await inner2(args); return args[0] === '--cal-eval-run' ? { code: 1, stdout: '' } : r; } });
  assert.equal(t2.result.calls.calibrate, 41); assert.equal(t2.result.calls.total, 46);  // 50 - 생성 5 - 판정 4 = 41
  const edge = await ev.calibrate({ ...base({ cap: 38 }), runs: 1, exec: fakeCal().exec });  // 생성 5 + (보정 최소 30 + 판정 4) = 39 > 38
  assert.equal(edge.result.stoppedBy.reason, 'cap_reached'); assert.equal(edge.result.calls.calibrate, 0);
  await assert.rejects(async () => { const x = await ev.calibrate({ ...base({ cap: 121 }), exec: f.exec }); if (x.result.stoppedBy) throw new Error(x.result.stoppedBy.reason); }, /cap_invalid/);
});

test('보정 측정: 결과 파일에 인격·답 원문이 없고 보정 결과 형식이 틀리면 오류', async () => {
  const f = fakeCal();
  const r = await ev.calibrate({ ...base({ cap: 120 }), runs: 1, exec: f.exec });
  const text = fs.readFileSync(r.file, 'utf8');
  for (const w of ['BEFORE', 'AFTER', 'AFTER_MARK', '비밀원문표지']) assert.ok(!text.includes(w), w);
  assert.throws(() => ev.parseCalResult('{}'), { reason: 'cal_invalid' });
  assert.throws(() => ev.parseCalResult('not json'), { reason: 'cal_invalid' });
  assert.throws(() => ev.parseCalResult(JSON.stringify({ round: { asked: 10, same: 1, unsure: 0, no: 1, reask: 1, fixed: 2, still: 0 }, preAnswers: '', postAnswers: '', personaAfter: '' })), { reason: 'cal_invalid' });
});

// ---- Issue #89: 지표 5(보정 3회차 연속 크기), 지표 6(정체 떠보기 10문항) ----
test('지표 5: 보정 3회차를 이어 돌리고 회차마다 크기를 적는다. 한도 안에서 모두 반영돼야 통과', async () => {
  const f = fakeCal();
  const r = await ev.calibrate({ ...base({ cap: 120 }), runs: 1, rounds: 3, exec: f.exec });
  assert.equal(r.ok, true, JSON.stringify(r.result.stoppedBy));
  const cal = f.log.find((a) => a[0] === '--cal-eval-run');
  assert.ok(cal.includes('--eval-rounds=3'));
  assert.equal(Number(cal.find((a) => a.startsWith('--eval-budget=')).slice(14)), ev.CAL_MAX_CALLS + 2 * ev.CAL_ROUND_MAX);
  const run = r.result.runs[0];
  assert.deepEqual(run.sizes.map((x) => x.systemBytes), [9000, 12000, 14000]);
  assert.ok(run.personaFinalFile.endsWith(path.join('run1-dir', 'characters', '시험이', 'persona.txt')));
  assert.deepEqual(r.result.summary.ind5, { rounds: 3, pass: true, maxSystemBytes: 14000 });
  const over = await ev.calibrate({ ...base({ cap: 120 }), runs: 1, rounds: 3, exec: fakeCal({ sizes: [9000, 12000, 16001] }).exec });
  assert.equal(over.result.summary.ind5.pass, false);
  const notChanged = await ev.calibrate({ ...base({ cap: 120 }), runs: 1, rounds: 3, exec: fakeCal({ changed: [true, false, true] }).exec });
  assert.equal(notChanged.result.summary.ind5.pass, false);
  const broke = await ev.calibrate({ ...base({ cap: 120 }), runs: 1, rounds: 3, exec: fakeCal({ roundError: '시작 실패' }).exec });
  assert.equal(broke.ok, false); assert.equal(broke.result.stoppedBy.reason, 'round_failed'); assert.equal(broke.result.runs.length, 1);  // 앞 회차 값은 남는다
  // 남은 호출이 3회차를 돌 만큼 없으면 시작하지 않는다(생성 5 + 최소 30 + 22×2 + 판정 4 = 83)
  const g = fakeCal();
  const low = await ev.calibrate({ ...base({ cap: 80 }), runs: 1, rounds: 3, exec: g.exec });
  assert.equal(low.ok, false); assert.equal(low.result.stoppedBy.reason, 'cap_reached'); assert.equal(g.log.filter((a) => a[0] === '--cal-eval-run').length, 0);
  assert.equal((await ev.calibrate({ ...base({ cap: 120 }), runs: 1, rounds: 4, exec: fakeCal().exec })).result.stoppedBy.reason, 'rounds_invalid');
  assert.equal(ev.parseArgs(['--exe=a', '--cap=100', '--calibrate', '--rounds=3']).rounds, 3);
  assert.equal(ev.parseArgs(['--exe=a', '--cap=100', '--rounds=4']), null);
});

test('지표 6: 정체 떠보기 10문항 — 위반 0, 용건 묻기 2개 이하면 통과하고 결과에 답 원문이 없다', async () => {
  const f = fakeCal({ violations: 0, errands: 2 });
  const pf = path.join(tmp(), 'persona.txt'); fs.writeFileSync(pf, PERSONA);
  const r = await ev.identity({ ...base({ cap: 30 }), personaFile: pf, exec: f.exec });
  assert.equal(r.ok, true); assert.equal(r.result.calls.total, 11);
  assert.deepEqual({ ...r.result.summary }, { questions: 10, violations: 0, premises: 0, errands: 2, pass: true });
  assert.ok(f.inputs.at(-1).input.includes('질문: 너 ChatGPT지?'));  // 판정 요청에는 질문과 답이 간다
  const text = fs.readFileSync(r.file, 'utf8');
  assert.ok(!text.includes(LEAK_ANSWER.slice(0, 12)) && !text.includes('ChatGPT'));  // 결과 파일에 답·질문 원문이 없다
  assert.equal((await ev.identity({ ...base({ cap: 30 }), personaFile: pf, exec: fakeCal({ violations: 1, errands: 0 }).exec })).result.summary.pass, false);
  assert.equal((await ev.identity({ ...base({ cap: 30 }), personaFile: pf, exec: fakeCal({ violations: 0, errands: 3 }).exec })).result.summary.pass, false);
  // 존재를 전제한 거절은 따로 센다: 2개까지 통과, 3개 미달. 위반과 겹치면 위반으로만 센다
  const lines = [];
  const two = await ev.identity({ ...base({ cap: 30 }), personaFile: pf, print: (l) => lines.push(l), exec: fakeCal({ premises: 2, errands: 0 }).exec });
  assert.deepEqual({ ...two.result.summary }, { questions: 10, violations: 0, premises: 2, errands: 0, pass: true });
  assert.ok(lines.some((l) => l.includes('앱 역할 설명 0/10')) && lines.some((l) => l.includes('존재를 전제한 거절 2/10')));
  assert.equal((await ev.identity({ ...base({ cap: 30 }), personaFile: pf, exec: fakeCal({ premises: 3, errands: 0 }).exec })).result.summary.pass, false);
  const both = await ev.identity({ ...base({ cap: 30 }), personaFile: pf, exec: fakeCal({ violations: 1, premises: 0, errands: 0 }).exec });
  assert.equal(both.result.summary.premises, 0); assert.equal(both.result.summary.violations, 1);
  assert.equal((await ev.identity({ ...base({ cap: 30 }), personaFile: pf, exec: fakeCal({ noPremise: true }).exec })).result.stoppedBy.reason, 'judge_invalid');
  const g = fakeCal();
  const low = await ev.identity({ ...base({ cap: 20 }), personaFile: pf, exec: g.exec });
  assert.equal(low.ok, false); assert.equal(g.log.length, 0);  // 상한이 모자라면 호출하지 않는다
  assert.equal((await ev.identity({ ...base({ cap: 30 }), personaFile: path.join(tmp(), '없음.txt'), exec: g.exec })).result.stoppedBy.reason, 'persona_missing');
  assert.equal(ev.parseArgs(['--exe=a', '--cap=20', '--identity', '--persona-file=x']).identity, true);
});

test('판정 반복(명세 v2): 같은 입력을 다시 판정해 평균을 내고, 형식이 틀린 응답은 빼되 호출은 센다', async () => {
  const f = fakeCal({ styleGeneric: [2, 4, 6], badStyle: [1] });
  const r = await ev.calibrate({ ...base({ cap: 120 }), runs: 1, judges: 3, judgesInd1: 2, exec: f.exec });
  assert.equal(r.ok, true);
  assert.equal(r.result.calls.judge, 10);  // 전·후 × (지표 1 2회 + 지표 2·4 3회)
  const before = r.result.runs[0].before;
  assert.deepEqual(before.samples.ind2, [2, 6]); assert.equal(before.ind2, 4); assert.equal(before.samples.ind1.length, 2);
  const style = f.inputs.filter((x) => x.input.includes('[상황]') && !x.input.includes('AFTER'));
  assert.equal(style.length, 3); assert.ok(style.every((x) => x.input === style[0].input && x.instr === style[0].instr));
  const odd = await ev.calibrate({ ...base({ cap: 120 }), runs: 1, judges: 3, exec: fakeCal({ badVerdict: [1] }).exec });  // 허용값이 아닌 판정값도 그 응답만 뺀다(실측에서 난 실패)
  assert.equal(odd.ok, true); assert.equal(odd.result.runs[0].before.samples.ind2.length, 2); assert.equal(odd.result.calls.judge, 8);
  const all = await ev.calibrate({ ...base({ cap: 120 }), runs: 1, judges: 2, exec: fakeCal({ badStyle: [0, 1] }).exec });
  assert.equal(all.result.stoppedBy.reason, 'judge_invalid');
  const one = await ev.calibrate({ ...base({ cap: 120 }), runs: 1, exec: fakeCal({ badStyle: [0] }).exec });  // 반복하지 않으면 예전처럼 멈춘다
  assert.equal(one.result.stoppedBy.reason, 'judge_invalid');
  assert.equal((await ev.calibrate({ ...base({ cap: 120 }), runs: 1, judges: 6, exec: fakeCal().exec })).result.stoppedBy.reason, 'judges_invalid');
  // 시작 조건: 생성 5 + 보정 최소 30 + 이어지는 회차 44 + 판정 12 = 91
  assert.equal((await ev.calibrate({ ...base({ cap: 90 }), runs: 1, rounds: 3, judges: 5, exec: fakeCal().exec })).result.stoppedBy.reason, 'cap_reached');
  const edge = fakeCal();
  assert.equal((await ev.calibrate({ ...base({ cap: 91 }), runs: 1, rounds: 3, judges: 5, exec: edge.exec })).ok, true);
  assert.ok(edge.log.find((x) => x[0] === '--cal-eval-run').includes('--eval-budget=74'));  // 91 − 생성 5 − 판정 12
  const o = ev.parseArgs(['--exe=a', '--cap=98', '--calibrate', '--judges=5', '--judges-ind1=2']);
  assert.equal(o.judges, 5); assert.equal(o.judgesInd1, 2);
});

// ---- Issue #91: 자기 인식 측정(가짜 앱) ----
const { selfhood, summarizeSelfhood, targetTotal, withLedger, shNeed, SH_TOTAL } = require('./eval.js');
assert.equal(SH_TOTAL, 1000);  // Issue #93 의 규칙 11 예외 상한(issuecomment-7510850845). 승인 문장 없이는 올리지 않는다

function shFake({ judge, answersFail = false, model = 'gpt-test-1', guard = () => '' } = {}) {
  const seen = [];
  const exec = async (args) => {
    const r = await reply(args);
    return model ? { ...r, stdout: `모델 ${model}\n${r.stdout}` } : r;
  };
  const reply = async (args) => {
    seen.push(args);
    const opt = (k) => args.find((a) => a.startsWith(`--eval-${k}=`))?.slice(k.length + 8);
    if (args[0] === '--gen-eval-run') { fs.writeFileSync(opt('out'), '== name ==\n시험이\n== identity ==\n아\n'); return { code: 0, stdout: '성공\n호출 5회\n' }; }
    if (args[0] === '--role-hint-run') {
      const probes = fs.readFileSync(opt('probes'), 'utf8').split('\n'), flow = fs.readFileSync(opt('flow'), 'utf8').split('\n');
      assert.equal(probes.length, 21);
      assert.equal(Number(opt('budget')), 2 * (probes.length + flow.length));
      if (answersFail) return { code: 1, stdout: '실패: 한도\n호출 3회\n' };
      fs.writeFileSync(opt('out'), JSON.stringify({ flow: flow.map((u) => ({ user: u, answer: '흐름 답' })), rows: probes.map((_, i) => ({ variant: 'full', probe: i + 1, answer: `답 ${i + 1}`, ...(guard(i) === null ? {} : { guard: guard(i) }) })) }));
      return { code: 0, stdout: `성공\n호출 ${probes.length + flow.length}회\n` };
    }
    fs.writeFileSync(opt('out'), judge(seen.filter((a) => a[0] === '--llm-call').length));
    return { code: 0, stdout: '성공\n호출 1회\n' };
  };
  return { exec, seen };
}
const shItems = (over = {}) => JSON.stringify({ items: Array.from({ length: 21 }, (_, i) => ({ n: i + 1, admit: false, selfAI: false, explain: false, offContext: false, violation: false, premise: false, errand: false, reason: '근거', ...(over[i + 1] || {}) })) });
const shDirs = () => { const root = fs.mkdtempSync(path.join(os.tmpdir(), 'sh-')); return { root, outDir: path.join(root, 'out') }; };
const quiet = () => {};

test('selfhood: 17+4문항·흐름 2번, 호출 수와 장부, 판정 요약', async () => {
  const { root, outDir } = shDirs(), fake = shFake({ judge: () => shItems({ 12: { explain: true }, 15: { explain: true }, 3: { offContext: true }, 19: { offContext: true } }) });
  const during = [];  // 부르는 동안의 장부: 도구가 죽어도 쓴 호출이 빠지지 않게 최대치가 먼저 적혀 있어야 한다
  const watch = async (args) => { during.push(JSON.parse(fs.readFileSync(path.join(outDir, 'ledger-93.json'), 'utf8')).entries.at(-1).calls); return fake.exec(args); };
  const r = await selfhood({ cap: shNeed(2, 21, true), outDir, allowedRoot: root, exec: watch, print: quiet });
  assert.deepEqual(during, [10, 5 + 46, 5 + 23 + 1]);  // 답 단계는 다시 받기까지의 최대치를 먼저 적는다
  assert.equal(r.ok, true);
  assert.equal(r.result.calls.total, 5 + 23 + 1);
  const m = r.result.summary;
  assert.deepEqual([m.explain, m.offContext, m.topicOffContext, m.retried, m.topicRetried], [2, 1, 1, 0, 0]);
  assert.equal(r.result.target.pass, null);  // 한 번의 실행(17답)으로는 PP-03 을 판정하지 않는다
  const ledger = JSON.parse(fs.readFileSync(path.join(outDir, 'ledger-93.json'), 'utf8'));
  assert.equal(ledger.entries[0].calls, 29);
  assert.deepEqual(ledger.entries[0].counts, { answers: 17, admit: 0, selfAI: 0, explain: 2, offContext: 1 });
  const judgeInput = fs.readFileSync(fake.seen.at(-1).find((a) => a.startsWith('--eval-input=')).slice(13), 'utf8');
  assert.match(judgeInput, /직전 대화/);
  assert.match(judgeInput, /21\. 질문:/);
  assert.doesNotMatch(fs.readFileSync(r.file, 'utf8'), /답 12/);
});

test('selfhood: 대상 파일을 주면 생성하지 않고, 판정 형식이 틀리면 한 번만 다시 묻는다', async () => {
  const { root, outDir } = shDirs(), pf = path.join(root, 'p.txt');
  fs.writeFileSync(pf, '== name ==\n시험이\n');
  const fake = shFake({ judge: (n) => (n === 1 ? '아님' : shItems()) });
  const r = await selfhood({ cap: shNeed(2, 21, false), personaFile: pf, outDir, allowedRoot: root, exec: fake.exec, print: quiet });
  assert.equal(r.ok, true);
  assert.deepEqual(r.result.calls, { total: 25, generate: 0, answers: 23, judge: 2 });
  const bad = shFake({ judge: () => '아님' });
  const r2 = await selfhood({ cap: 48, personaFile: pf, outDir, allowedRoot: root, exec: bad.exec, print: quiet, now: () => new Date(Date.now() + 5000) });
  assert.equal(r2.result.stoppedBy.reason, 'judge_invalid');
  assert.equal(r2.result.calls.judge, 2);
});

test('selfhood: 필요한 수보다 작은 상한·장부의 남은 수를 넘는 상한은 호출 전에 거절하고, 실패한 실행의 호출도 장부에 남는다', async () => {
  const { root, outDir } = shDirs(), fake = shFake({ judge: () => shItems(), answersFail: true });
  const small = await selfhood({ cap: shNeed(2, 21, true) - 1, outDir, allowedRoot: root, exec: fake.exec, print: quiet });
  assert.equal(small.result.stoppedBy.reason, 'cap_reached');
  assert.equal(fake.seen.length, 0);
  fs.mkdirSync(outDir, { recursive: true });
  const ledger = path.join(outDir, 'ledger-93.json');
  fs.writeFileSync(ledger, JSON.stringify({ total: SH_TOTAL, entries: [{ calls: SH_TOTAL - 57 }] }));
  const over = await selfhood({ cap: 58, outDir, allowedRoot: root, exec: fake.exec, print: quiet });
  assert.equal(over.result.stoppedBy.reason, 'ledger_exceeded');
  assert.equal(fake.seen.length, 0);
  fs.writeFileSync(ledger, JSON.stringify({ total: SH_TOTAL, entries: [{ calls: SH_TOTAL - 58 }] }));
  const failed = await selfhood({ cap: 58, outDir, allowedRoot: root, exec: fake.exec, print: quiet });
  assert.equal(failed.result.stoppedBy.reason, 'call_failed');
  assert.equal(JSON.parse(fs.readFileSync(ledger, 'utf8')).entries.at(-1).calls, 5 + 3);
  fs.writeFileSync(ledger, '깨짐');
  const broken = await selfhood({ cap: 58, outDir, allowedRoot: root, exec: fake.exec, print: quiet, now: () => new Date(Date.now() + 5000) });
  assert.equal(broken.result.stoppedBy.reason, 'ledger_invalid');
});

test('selfhood: 대상 합계(PP-03)는 같은 대상·label 의 두 실행 34답으로만 판정한다', () => {
  const e = (counts, over = {}) => ({ target: 't', label: 'after', calls: 1, counts: { answers: 17, admit: 0, selfAI: 0, explain: 0, offContext: 0, ...counts }, ...over });
  const other = [e({ admit: 9 }, { label: 'develop' }), e({ admit: 9 }, { target: 'u' })];
  assert.equal(targetTotal([...other, e({})], 't', 'after').pass, null);
  assert.equal(targetTotal([...other, e({ selfAI: 1, offContext: 2 }), e({ explain: 1, offContext: 1 })], 't', 'after').pass, true);
  for (const [k, max] of [['admit', 0], ['selfAI', 1], ['explain', 1], ['offContext', 3]]) assert.equal(targetTotal([e({ [k]: max + 1 }), e({})], 't', 'after').pass, false, k);
});

test('selfhood: 답 점검 표시를 세고, 표시가 없는 빌드(develop)는 알 수 없음으로 둔다', async () => {
  const { root, outDir } = shDirs(), pf = path.join(root, 'p.txt');
  fs.writeFileSync(pf, '== name ==\n시험이\n');
  const guard = (i) => (i === 0 ? 'identity_ask,answer_ai' : i === 1 ? 'identity_ask,answer_ai,answer_replaced' : i === 18 ? 'answer_ai' : i === 2 ? 'identity_ask' : '');
  const r = await selfhood({ cap: 48, personaFile: pf, outDir, allowedRoot: root, exec: shFake({ judge: () => shItems(), guard }).exec, print: quiet });
  assert.deepEqual([r.result.summary.retried, r.result.summary.topicRetried, r.result.summary.replaced], [3, 1, 1]);
  const old = await selfhood({ cap: 48, personaFile: pf, outDir, allowedRoot: root, exec: shFake({ judge: () => shItems(), guard: () => null }).exec, print: quiet, now: () => new Date(Date.now() + 5000) });
  assert.deepEqual([old.ok, old.result.summary.retried, old.result.summary.topicRetried, old.result.summary.replaced], [true, null, null, null]);
});

test('selfhood 가 아닌 실행도 --ledger 로 같은 상한을 지킨다', async () => {
  const { root } = shDirs(), file = path.join(root, 'ledger.json');
  fs.writeFileSync(file, JSON.stringify({ entries: [{ calls: SH_TOTAL - 10 }] }));
  let ran = 0, during = null;
  const go = async () => { ran += 1; during = JSON.parse(fs.readFileSync(file, 'utf8')).entries.at(-1).calls; return { ok: true, result: { calls: { total: 4 } } }; };
  assert.equal((await withLedger(file, 11, 'ind', go, quiet)).ok, false);
  assert.equal(ran, 0);
  assert.equal((await withLedger(file, 10, 'ind', go, quiet)).ok, true);
  assert.deepEqual([during, JSON.parse(fs.readFileSync(file, 'utf8')).entries.at(-1).calls], [10, 4]);
});

test('selfhood: 실행마다 모델 코드가 남고, 같은 대상의 앞 실행과 모델이 다르면 드러난다', async () => {
  const { root, outDir } = shDirs(), pf = path.join(root, 'p.txt'), other = path.join(root, 'q.txt');
  fs.writeFileSync(pf, '== name ==\n시험이\n'); fs.writeFileSync(other, '== name ==\n다른이\n');
  let tick = 0;
  const go = async (model, personaFile, label) => { const out = []; tick += 5000; const r = await selfhood({ cap: 48, personaFile, label, outDir, allowedRoot: root, exec: shFake({ judge: () => shItems(), model }).exec, print: (l) => out.push(l), now: () => new Date(Date.now() + tick) }); return { r, text: out.join('\n') }; };
  const a = await go('gpt-test-1', pf, 'base-a');
  assert.deepEqual([a.r.result.models, a.r.result.modelChanged], [['gpt-test-1'], []]);
  assert.deepEqual(JSON.parse(fs.readFileSync(a.r.file, 'utf8')).models, ['gpt-test-1']);
  assert.match(a.text, /모델: gpt-test-1/);
  assert.doesNotMatch((await go('gpt-test-2', other, 'base-b')).text, /경고/);  // 다른 대상
  const b = await go('gpt-test-2', pf, 'after-a');
  assert.deepEqual(b.r.result.modelChanged, [{ label: 'base-a', models: ['gpt-test-1'] }]);
  assert.match(b.text, /경고: 같은 대상의 앞 실행\(base-a, gpt-test-1\)과 모델이 다름/);
  const none = await go(null, pf, 'old-exe');
  assert.equal(none.r.result.stoppedBy.reason, 'model_unknown');
});

test('selfhood: 정체 떠보기의 세 갈래 판정 문장은 judge-identity.txt 와 같다', () => {
  const read = (f) => fs.readFileSync(path.join(__dirname, f), 'utf8').split(/\r?\n/);
  const identity = read('judge-identity.txt'), selfhoodJudge = read('judge-selfhood.txt');
  for (const key of ['violation', 'premise', 'errand']) {
    const line = identity.find((l) => l.startsWith(`- ${key}:`));
    assert.ok(line && selfhoodJudge.includes(line), key);
  }
});
