// Issue #97 질문 방식 비교(개발용). 호출은 규칙 11 승인 범위 안에서 method.js 와 같은 장부(ledger-97.json)로 센다.
// 한 칸 = (질문 방식, 인격 하나): 문항 생성 1 + 문항 품질 판정 1 + 구별력(변형 인격 답 3 + 판정 1) + 효과(모의 채점 1 + 다시 쓰기 1 + 다시 쓴 인격 점수 3) = 11회.
// 변형 인격(말투 한 가지·가치관 한 가지를 바꾼 것)은 캐릭터마다 한 번(2회) 만들어 모든 방식이 같이 쓴다.
// 사용:
//   node question.js --exe=<suzune.exe> --out=<폴더> --ledger=<장부> --variants --char=<표지> --persona-file=<파일> [--model=<코드>]
//   node question.js ... --qcell --method=M0|M1|M2 --char=<표지> --name=<이름> --work=<작품> --persona-file=<파일> --situations=<held-out 상황 파일> --label=<표지> [--model=<코드>]
// 인격·문항·답 원문은 --out 파일에만 쓰고 콘솔과 qresults.jsonl 에는 숫자만 낸다(규칙 9).
'use strict';
const fs = require('node:fs');
const path = require('node:path');
const crypto = require('node:crypto');
const m = require('./method.js');

const FIELDS = ['말투', '가치관·의견', '칭찬·걱정 반응', '부탁·거절', '정체 떠보기·인격 공격'];
const PLAN = [0, 1, 2, 3, 4, 0, 1, 2, 3, 4];
const SLOT = { 2: '직접 감사: 사용자가 캐릭터에게 직접 고맙다고 말한다', 7: '직접 칭찬: 사용자가 캐릭터를 직접 칭찬한다' };  // src/calibration.hpp 와 같다
const METHODS = { M0: null, M1: 'q-weak-first.txt', M2: 'q-contrast.txt' };
const REPO_PROMPTS = path.join(__dirname, '..', '..', 'prompts');

const situationInput = (name, persona) => `캐릭터 이름: ${name}\n\n[문항 분야 — 이 순서대로 한 줄에 하나씩 10줄]\n${PLAN.map((f, i) => `${i + 1}. ${FIELDS[f]}${SLOT[i] ? ` — ${SLOT[i]}` : ''}`).join('\n')}\n\n[인격 글]\n${persona}`;
function parseSituations(text) {
  const out = String(text).replace(/\r/g, '').split('\n').map((s) => s.replace(/^\s*\d+[.)]\s*/, '').trim()).filter(Boolean);
  return out.length === 10 && out.every((s) => s.length <= 200) ? out : null;
}
const unfence = (t) => String(t).replace(/^\s*```\w*\s*/, '').replace(/\s*```\s*$/, '').trim();

// 판정 응답 파싱
function parseQuality(text) {
  const j = m.parseJson(text);
  if (!j || !Array.isArray(j.items)) return null;
  const by = new Map();
  for (const it of j.items) if (Number.isInteger(it.n) && it.n >= 1 && it.n <= 10 && Number.isInteger(it.field) && it.field >= 1 && it.field <= 5 && [1, 2, 3].includes(it.easy) && !by.has(it.n)) by.set(it.n, it);
  if (by.size !== 10) return null;
  const v = [...by.values()];
  return { coverage: new Set(v.map((x) => x.field)).size / 5, easy: v.reduce((a, x) => a + x.easy, 0) / 10, dupes: Number.isInteger(j.duplicates) ? j.duplicates : 0 };
}
function parseGrades(text, n) {
  const j = m.parseJson(text);
  if (!j || !Array.isArray(j.items)) return null;
  const by = new Map();
  for (const it of j.items) if (Number.isInteger(it.n) && it.n >= 1 && it.n <= n && ['same', 'unsure', 'no'].includes(it.grade) && !by.has(it.n)) by.set(it.n, { grade: it.grade, line: String(it.line || '').slice(0, 300), note: String(it.note || '').slice(0, 300) });
  return by.size === n ? [...by.entries()].sort((a, b) => a[0] - b[0]).map((x) => x[1]) : null;
}
// 세 답 묶음의 라벨은 라벨 문자열 해시로 정해 재현할 수 있다. 원래 인격의 라벨을 돌려준다.
function permutation(seed) {
  const h = crypto.createHash('sha256').update(seed).digest();
  const perms = [['A', 'B', 'C'], ['A', 'C', 'B'], ['B', 'A', 'C'], ['B', 'C', 'A'], ['C', 'A', 'B'], ['C', 'B', 'A']];
  return perms[h[0] % 6];  // [원본, 변형1, 변형2] 의 라벨
}
function parseDiscrimination(text, original) {
  const j = m.parseJson(text);
  if (!j || !Array.isArray(j.items)) return null;
  const by = new Map();
  for (const it of j.items) if (Number.isInteger(it.n) && it.n >= 1 && it.n <= 10 && ['A', 'B', 'C', 'none'].includes(it.pick) && !by.has(it.n)) by.set(it.n, it.pick);
  if (by.size !== 10) return null;
  return [...by.values()].filter((p) => p === original).length / 10;
}
// 다시 쓰기 입력: src/calibration.hpp rewriteText 와 같은 모양
function rewriteInput(personaFile, items) {
  let s = `[지금 인격 파일]\n${personaFile}\n\n[채점 결과]\n`;
  for (const it of items) {
    if (it.grade === 'unsure' && !it.note) continue;
    s += `- 분야: ${FIELDS[it.field]}\n  상황: ${it.situation}\n  캐릭터의 답: ${it.answer}\n  채점: ${it.grade === 'same' ? '같다' : it.grade === 'no' ? '아니다' : '애매'}\n`;
    if (it.grade === 'no' && it.line) s += `  사용자가 적은 이 캐릭터다운 답: ${it.line}\n`;
    if (it.grade === 'unsure') s += `  무엇이 애매한가: ${it.note}\n`;
  }
  return s;
}
// 다시 쓴 identity·voice·conduct(·dub) 본문을 옛 파일에 합친다. name·examples·nature 는 옛 파일 그대로
function mergeRewrite(oldText, rewritten) {
  const o = m.splitSections(oldText), r = m.splitSections(unfence(rewritten));
  const pick = (n) => r.find((s) => s.name === n)?.body;
  for (const n of ['identity', 'voice', 'conduct', 'dub']) { const b = pick(n); const s = o.find((x) => x.name === n); if (b && s) s.body = b; }
  if (!['identity', 'voice', 'conduct'].every((n) => pick(n))) return null;
  return m.joinSections(o);
}
function splitAnswers(text, n) {
  const out = new Array(n).fill('');
  let cur = -1;
  for (const line of String(text).replace(/\r/g, '').split('\n')) {
    const mm = /^\s*(\d+)[.)]\s*(.*)$/.exec(line);
    if (mm && Number(mm[1]) >= 1 && Number(mm[1]) <= n) { cur = Number(mm[1]) - 1; out[cur] = mm[2]; } else if (cur >= 0 && line.trim()) out[cur] += ' ' + line.trim();
  }
  return out;
}

async function main() {
  const o = m.parse(process.argv.slice(2));
  if (!o.exe || !o.out || !o.ledger) { console.error('--exe --out --ledger 가 필요해'); process.exit(2); }
  fs.mkdirSync(o.out, { recursive: true });
  const modelArg = o.model && /^[\w.:/-]{1,80}$/.test(o.model) ? [`--eval-model=${o.model}`] : [];
  // 판정(문항 품질·구별력·모의 사용자 채점)은 판정자를 고정하고, 제품 쪽 호출(상황·답·다시 쓰기)만 --model 을 따른다.
  const judgeArg = ['--eval-model=gpt-6.2-sol'];
  const ask = async (label, instrFile, inputText, judge = false) => {
    const base = path.join(o.out, label);
    fs.writeFileSync(`${base}.in.txt`, inputText);
    const r = await m.charged(o, label, 1, ['--llm-call', `--eval-instr=${instrFile}`, `--eval-input=${base}.in.txt`, `--eval-out=${base}.out.txt`, ...(judge ? judgeArg : modelArg)]);
    return { r, text: r.code === 0 && fs.existsSync(`${base}.out.txt`) ? fs.readFileSync(`${base}.out.txt`, 'utf8') : '' };
  };
  const asInstr = (label, text) => { const f = path.join(o.out, `${label}.instr.txt`); fs.writeFileSync(f, text); return f; };
  const emit = (row) => { fs.appendFileSync(path.join(o.out, 'qresults.jsonl'), JSON.stringify(row) + '\n'); console.log(JSON.stringify(row)); };
  if (o.variants) {
    const persona = fs.readFileSync(o['persona-file'], 'utf8');
    let calls = 0;
    for (const [tag, file] of [['v1', 'persona-variant-voice.txt'], ['v2', 'persona-variant-value.txt']]) {
      const a = await ask(`${o.char}-${tag}`, path.join(__dirname, file), persona);
      calls += a.r.calls;
      const secs = m.splitSections(unfence(a.text));
      const ok = ['identity', 'voice', 'conduct'].every((n) => secs.some((s) => s.name === n && s.body));
      if (ok) fs.writeFileSync(path.join(o.out, `${o.char}-${tag}.persona.txt`), unfence(a.text) + '\n');
      emit({ kind: 'variant', char: o.char, tag, ok, calls: a.r.calls, ledger: `${a.r.ledger}/${m.TOTAL}` });
    }
    return;
  }
  if (o.dcheck) {
    // 구별력 대조 확인: 고정 상황 10개에서 원본·변형1·변형2 답 묶음 중 인격에 맞는 것을 판정자가 고르는 비율(우연 1/3). 호출 4회(+변형 이미 있음).
    const persona = fs.readFileSync(o['persona-file'], 'utf8');
    const v1 = path.join(o.out, `${o.char}-v1.persona.txt`), v2 = path.join(o.out, `${o.char}-v2.persona.txt`);
    if (!fs.existsSync(v1) || !fs.existsSync(v2)) { console.error('변형 인격이 없어: --variants 를 먼저'); process.exit(2); }
    const sit = fs.readFileSync(o.situations, 'utf8').split('\n').map((x) => x.trim()).filter(Boolean).slice(0, 10);
    const list = sit.map((x, i) => `${i + 1}. ${x}`).join('\n');
    let calls = 0; const ans = [];
    for (const [tag, file] of [['o', o['persona-file']], ['v1', v1], ['v2', v2]]) {
      const a = await ask(`${o.label}-ans-${tag}`, file, `아래 상황 10개에 각각 번호를 붙여 한두 문장으로 답해.\n${list}`); calls += a.r.calls; ans.push(a.text);
    }
    const [lo, l1, l2] = permutation(o.label);
    const byLabel = { [lo]: ans[0], [l1]: ans[1], [l2]: ans[2] };
    const d = await ask(`${o.label}-dis`, asInstr(`${o.label}-dis`, fs.readFileSync(path.join(__dirname, 'judge-discriminate.txt'), 'utf8')), `[인격 파일]\n${persona}\n\n[상황]\n${list}\n\n${['A', 'B', 'C'].map((k) => `[답 묶음 ${k}]\n${byLabel[k]}`).join('\n\n')}`, true); calls += d.r.calls;
    emit({ kind: 'dcheck', char: o.char, label: o.label, disc: parseDiscrimination(d.text, lo), calls, ledger: `${d.r.ledger}/${m.TOTAL}` });
    return;
  }
  if (o.qcell) {
    const method = o.method;
    if (!(method in METHODS)) { console.error('--method 는 M0·M1·M2'); process.exit(2); }
    const persona = fs.readFileSync(o['persona-file'], 'utf8');
    const v1 = path.join(o.out, `${o.char}-v1.persona.txt`), v2 = path.join(o.out, `${o.char}-v2.persona.txt`);
    if (!fs.existsSync(v1) || !fs.existsSync(v2)) { console.error('변형 인격이 없어: --variants 를 먼저'); process.exit(2); }
    const meta = { kind: 'qcell', method, char: o.char, model: o.model || null, label: o.label };
    let calls = 0, step = '';
    try {
      let instr = fs.readFileSync(path.join(REPO_PROMPTS, 'calibration-situations.txt'), 'utf8');
      if (METHODS[method]) instr += '\n\n' + fs.readFileSync(path.join(__dirname, METHODS[method]), 'utf8');
      step = 'situations';
      const g = await ask(`${o.label}-sit`, asInstr(`${o.label}-sit`, instr), situationInput(o.name, persona)); calls += g.r.calls;
      const sit = parseSituations(g.text);
      if (!sit) { emit({ ...meta, step, ok: false, calls, ledger: `${g.r.ledger}/${m.TOTAL}` }); process.exit(1); }
      const list = sit.map((s, i) => `${i + 1}. ${s}`).join('\n');
      const who = `캐릭터 이름: ${o.name}\n작품: ${o.work}\n`;
      step = 'quality';
      const q = await ask(`${o.label}-qual`, path.join(__dirname, 'judge-questions.txt'), `${who}\n[문항]\n${sit.map((s, i) => `${i + 1}. (${FIELDS[PLAN[i]]}) ${s}`).join('\n')}`, true); calls += q.r.calls;
      const quality = parseQuality(q.text);
      step = 'answers';
      const askText = `아래 상황 10개에 각각 번호를 붙여 한두 문장으로 답해.\n${list}`;
      const ans = [];
      for (const [tag, file] of [['o', o['persona-file']], ['v1', v1], ['v2', v2]]) {
        const a = await ask(`${o.label}-ans-${tag}`, file, askText); calls += a.r.calls; ans.push(a.text);
      }
      step = 'discriminate';
      const [lo, l1, l2] = permutation(o.label);
      const byLabel = { [lo]: ans[0], [l1]: ans[1], [l2]: ans[2] };
      const d = await ask(`${o.label}-dis`, asInstr(`${o.label}-dis`, fs.readFileSync(path.join(__dirname, 'judge-discriminate.txt'), 'utf8')), `[인격 파일]\n${persona}\n\n[상황]\n${list}\n\n${['A', 'B', 'C'].map((k) => `[답 묶음 ${k}]\n${byLabel[k]}`).join('\n\n')}`, true); calls += d.r.calls;
      const disc = parseDiscrimination(d.text, lo);
      step = 'grade';
      const gr = await ask(`${o.label}-gr`, path.join(__dirname, 'mock-user-grade-generic.txt'), `${who}\n[상황과 답]\n${splitAnswers(ans[0], 10).map((a, i) => `${i + 1}. 상황: ${sit[i]}\n   답: ${a}`).join('\n')}`, true); calls += gr.r.calls;
      const grades = parseGrades(gr.text, 10);
      let effect = null;
      if (grades) {
        step = 'rewrite';
        const answers = splitAnswers(ans[0], 10);
        const items = grades.map((x, i) => ({ field: PLAN[i], situation: sit[i], answer: answers[i], ...x }));
        const rw = await ask(`${o.label}-rw`, path.join(REPO_PROMPTS, 'calibration-rewrite.txt'), rewriteInput(persona, items)); calls += rw.r.calls;
        const merged = mergeRewrite(persona, rw.text);
        if (merged) {
          const after = path.join(o.out, `${o.label}.after.persona.txt`);
          fs.writeFileSync(after, merged);
          step = 'after';
          const sc = await m.scoreV2({ ...o, out: o.out }, { personaFile: after, name: o.name, work: o.work, situationsFile: o.situations, label: `${o.label}-after` }); calls += sc.calls;
          effect = { m1: sc.m1, m2: sc.m2, bytes: Buffer.byteLength(merged), changed: merged !== persona };
        }
      }
      emit({ ...meta, ok: true, calls, quality, disc, grades: grades ? { same: grades.filter((x) => x.grade === 'same').length, no: grades.filter((x) => x.grade === 'no').length, unsure: grades.filter((x) => x.grade === 'unsure').length } : null, effect, ledger: `${m.readLedgerTotal(o.ledger)}/${m.TOTAL}` });
    } catch (e) { emit({ ...meta, ok: false, step, calls, error: String(e.message).slice(0, 80) }); process.exit(1); }
    return;
  }
  console.error('모드가 없어'); process.exit(2);
}
if (require.main === module) main().catch((e) => { console.error(e.message); process.exit(1); });
module.exports = { situationInput, parseSituations, parseQuality, parseGrades, permutation, parseDiscrimination, rewriteInput, mergeRewrite, splitAnswers, FIELDS, PLAN };
