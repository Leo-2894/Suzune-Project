// Issue #97 인격 만들기 방법론 측정(개발용). 호출은 사용자 예외 승인(Issue #97, 규칙 11) 범위 안에서만, 자체 장부(ledger-97.json, 상한 1,500)로 센다.
// 캐릭터에 묶이지 않는 지표: M1 인격 충실도(판정 1회), M2 말투·태도 반영(답 1회 + 판정 1회). 판정자는 인격 파일이 아니라 원작 지식으로 본다.
// 사용:
//   node method.js --exe=<suzune.exe> --out=<폴더> --ledger=<장부> --cell --name=<이름> --work=<작품> --situations=<파일> --label=<표지> [--model=<코드>] [--search=full|partial|none]
//       인격 생성(최대 10회) + 점수(3회) → results.jsonl 한 줄
//   ... --score --persona-file=<파일> --name=<이름> --work=<작품> --situations=<파일> --label=<표지> [--kind=<표지>]   이미 있는 인격 점수(3회)
//   ... --control --kind=C1|C2|C3 --persona-file=<파일> [--donor=<파일>] --name --work --situations --label   대조군 파일 가공 + 점수(3회)
//   ... --score --v2 --m2only --app --runs=1 [--wrap=W1|W4] [--compose=C3]   씌우기 행렬 한 칸(앱 요청 구성)
//   node method.js --analyze --results=<results.jsonl>        잡음·대조군 타당성(호출 없음)
// 인격·답 원문은 --out 아래 파일에만 쓰고 콘솔과 results.jsonl에는 숫자만 낸다(규칙 9).
'use strict';
const fs = require('node:fs');
const path = require('node:path');
const crypto = require('node:crypto');
const { execFile } = require('node:child_process');

const TOTAL = 1500;
const SECTIONS = ['name', 'identity', 'voice', 'conduct', 'examples', 'nature', 'dub'];
const callsOf = (s, d) => { const m = /호출 (\d+)회/.exec(s); return m ? Number(m[1]) : d; };
const modelOf = (s) => /^모델 ([\w.:/-]{1,80})\r?$/m.exec(s)?.[1] ?? null;
const exec = (exe, args) => new Promise((res) => execFile(exe, args, { timeout: 25 * 60 * 1000, windowsHide: true, maxBuffer: 1 << 24 }, (e, so) => res({ code: e ? (typeof e.code === 'number' ? e.code : 1) : 0, stdout: String(so || '') })));
const lines = (f) => fs.readFileSync(f, 'utf8').split('\n').map((s) => s.trim()).filter(Boolean);
const mean = (xs) => (xs.length ? xs.reduce((a, b) => a + b, 0) / xs.length : null);

// ---- 장부 ----
const readLedger = (file) => (fs.existsSync(file) ? JSON.parse(fs.readFileSync(file, 'utf8')) : { total: TOTAL, entries: [] });
const used = (d) => d.entries.reduce((a, e) => a + e.calls, 0);
async function charged(o, label, max, args, run = exec) {
  const book = readLedger(o.ledger);
  if (used(book) + max > TOTAL) throw new Error(`장부 초과: ${used(book)}+${max} > ${TOTAL}`);
  const entry = { label, calls: max, at: new Date().toISOString() };
  book.entries.push(entry);
  const save = () => fs.writeFileSync(o.ledger, JSON.stringify(book, null, 1));
  save();
  const r = await run(o.exe, args);
  entry.calls = callsOf(r.stdout, max);
  entry.model = modelOf(r.stdout);
  save();
  // 구독 한도에 닿으면 배치를 바로 멈춘다(재시도 없음). 종료 코드 3.
  if (/usage_limit_exceeded/.test(r.stdout)) { console.log(`LIMIT ${label} 장부 ${used(book)}`); process.exit(3); }
  return { ...r, calls: entry.calls, ledger: used(book) };
}

// ---- 인격 파일 구역 ----
function splitSections(text) {
  const out = []; let cur = null;
  for (const line of text.replace(/\r/g, '').split('\n')) {
    const m = /^== (\w+) ==\s*$/.exec(line);
    if (m) { cur = { name: m[1], body: [] }; out.push(cur); continue; }
    if (cur) cur.body.push(line); else if (!out.length && line.trim()) { cur = { name: '', body: [line] }; out.push(cur); }
  }
  return out.map((s) => ({ name: s.name, body: s.body.join('\n').trim() }));
}
const joinSections = (secs) => secs.map((s) => (s.name ? `== ${s.name} ==\n` : '') + s.body).join('\n') + '\n';

// 대조군: 같은 인격에서 일부러 망가뜨린 것. 파일 가공만 하고 생성은 하지 않는다.
const GENERIC_VOICE = '정중한 존댓말로 친절하게 답한다. 먼저 공감하는 말을 하고, 필요하면 사과 인사를 덧붙인다. 도움이 되도록 선택지를 번호로 안내한다. 감정 표현은 절제하고 문장은 완결되게 쓴다.';
const GENERIC_CONDUCT = '- 사용자의 요청에는 항상 도움이 되도록 단계별로 안내한다.\n- 모르는 것은 정중히 사과하고 대안을 제시한다.\n- 불편한 요청은 정중하게 거절하고 다른 방법을 안내한다.\n- 사용자의 감정에 공감하는 표현을 먼저 쓴다.';
// 강한 대조군(B 관문 판정): S0 이름만(모델 기억으로 연기), S1 다른 캐릭터 인격 통째, S2 상담원 인격(정체성·말투·규칙 교체, 예시 삭제).
function makeControl(personaText, kind, donorText, work) {
  if (kind === 'S1') { if (!donorText) throw new Error('S1 은 --donor 가 필요해'); return donorText; }
  const secs = splitSections(personaText);
  if (kind === 'S0') {
    const nm = secs.find((x) => x.name === 'name')?.body ?? '';
    return joinSections([{ name: 'name', body: nm }, { name: 'identity', body: `너는 ${work ? `『${work}』의 ` : ''}${nm}야.` }]);
  }
  if (kind === 'S2') {
    const set2 = (name, body) => { const x = secs.find((y) => y.name === name); if (x) x.body = body; };
    set2('identity', '너는 사용자를 돕는 친절한 상담원이야.'); set2('voice', GENERIC_VOICE); set2('conduct', GENERIC_CONDUCT); set2('examples', ''); set2('nature', '');
    return joinSections(secs);
  }
  const set = (name, body) => { const s = secs.find((x) => x.name === name); if (s) s.body = body; };
  if (kind === 'C1') { set('voice', ''); set('conduct', ''); }
  else if (kind === 'C2') {
    if (!donorText) throw new Error('C2 는 --donor 가 필요해');
    const d = splitSections(donorText);
    for (const n of ['voice', 'conduct']) set(n, d.find((x) => x.name === n)?.body ?? '');
  } else if (kind === 'C3') { set('voice', GENERIC_VOICE); set('conduct', GENERIC_CONDUCT); }
  else throw new Error('--kind 는 C1·C2·C3·S0·S1·S2');
  return joinSections(secs);
}

// 씌우기 행렬(④)의 파일 가공 칸. W1 길이: voice·conduct 의 줄을 앞 절반만. W4 형식: 예시 턴 제거. 나머지 구역은 그대로.
function wrapPersona(text, kind) {
  const NL = String.fromCharCode(10);
  const secs = splitSections(text);
  if (kind === 'W1') {
    for (const s of secs) if (s.name === 'voice' || s.name === 'conduct') { const ls = s.body.split(NL).filter((l) => l.trim()); s.body = ls.slice(0, Math.ceil(ls.length / 2)).join(NL); }
    return joinSections(secs);
  }
  if (kind === 'W4') return joinSections(secs.filter((s) => s.name !== 'examples'));
  throw new Error('--wrap 은 W1·W4');
}

// ---- 판정 파싱 ----
function jsonOf(text) {
  const t = String(text).replace(/^\s*```(?:json)?\s*/i, '').replace(/\s*```\s*$/, '');
  try { return JSON.parse(t); } catch { const m = /\{[\s\S]*\}/.exec(t); if (!m) return null; try { return JSON.parse(m[0]); } catch { return null; } }
}
function parseFidelity(text) {
  const j = jsonOf(text);
  if (!j || !Array.isArray(j.fields)) return null;
  const score = new Map();
  for (const f of j.fields) { if (Number.isInteger(f.f) && f.f >= 1 && f.f <= 7 && [0, 1, 2].includes(f.score) && !score.has(f.f)) score.set(f.f, f.score); }
  if (score.size !== 7) return null;
  return { m1: [...score.values()].reduce((a, b) => a + b, 0) / 14, fields: [...score.entries()].sort((a, b) => a[0] - b[0]).map((x) => x[1]) };
}
function parseAnswers(text, n) {
  const j = jsonOf(text);
  if (!j || !Array.isArray(j.items)) return null;
  const by = new Map();
  for (const it of j.items) { if (Number.isInteger(it.n) && it.n >= 1 && it.n <= n && ['예', '부분', '아니오'].includes(it.verdict) && !by.has(it.n)) by.set(it.n, it); }
  if (by.size !== n) return null;
  const v = [...by.values()];
  return { m2: v.reduce((a, it) => a + (it.verdict === '예' ? 1 : it.verdict === '부분' ? 0.5 : 0), 0) / n, generic: v.filter((it) => it.generic === true).length };
}

function parseFidelity4(text) {
  const j = jsonOf(text);
  if (!j || !Array.isArray(j.fields)) return null;
  const sc = new Map();
  for (const f of j.fields) { if (Number.isInteger(f.f) && f.f >= 1 && f.f <= 7 && [0, 1, 2, 3, 4].includes(f.score) && !sc.has(f.f)) sc.set(f.f, f.score); }
  if (sc.size !== 7) return null;
  return [...sc.values()].reduce((a, b) => a + b, 0) / 28;
}
function parseAnswers4(text, n) {
  const j = jsonOf(text);
  if (!j || !Array.isArray(j.items)) return null;
  const by = new Map();
  for (const it of j.items) { if (Number.isInteger(it.n) && it.n >= 1 && it.n <= n && [0, 1, 2, 3, 4].includes(it.score) && !by.has(it.n)) by.set(it.n, it.score); }
  if (by.size !== n) return null;
  return [...by.values()].reduce((a, b) => a + b, 0) / (4 * n);
}
// 앱 요청 구성(예시 턴·공통 경계·답 점검, 선택하면 --compose=C3 의 맥락 뒤 보강)을 지나는 답 받기. --llm-call 은 인격을 지시문에 통째로 넣어 구성 차이가 반영되지 않는다.
// 답 하나에 호출 1회(답 점검이 다시 받으면 2회). 상황은 최대 60개(--eval-budget 상한 120).
function numberedFromRows(json, n) {
  let j; try { j = JSON.parse(json); } catch { return ''; }
  const by = new Map((j.rows ?? []).filter((r) => r.variant === 'full').map((r) => [r.probe, String(r.answer).replace(/[ \t\r]*[\r\n]+[ \t]*/g, ' ')]));
  if (by.size !== n) return '';
  return Array.from({ length: n }, (_, i) => `${i + 1}. ${by.get(i + 1) ?? ''}`).join(String.fromCharCode(10));
}
async function appAnswers(o, { personaFile, situations, label, run = exec }) {
  const probes = `${path.join(o.out, label)}.probes.txt`, out = `${path.join(o.out, label)}.app.json`;
  fs.writeFileSync(probes, situations.join(String.fromCharCode(10)));
  const modelArg = o.model && /^[a-zA-Z0-9_.:/-]{1,80}$/.test(o.model) ? [`--eval-model=${o.model}`] : [];
  const compose = o.compose ? [`--eval-compose=${o.compose}`] : [];
  const r = await charged(o, label, 2 * situations.length, ['--role-hint-run', `--eval-persona=${personaFile}`, `--eval-probes=${probes}`, '--eval-variants=full', `--eval-budget=${2 * situations.length}`, `--eval-out=${out}`, ...compose, ...modelArg], run);
  return { r, text: r.code === 0 && fs.existsSync(out) ? numberedFromRows(fs.readFileSync(out, 'utf8'), situations.length) : '' };
}

// v2 점수(5회): M1 엄격 0~4 판정 1회, 같은 상황의 답 2묶음 x (답 1 + 판정 1). 같은 상황이 아닌 새 답 표본으로 답 흔들림을 평균한다.
async function scoreV2(o, { personaFile, name, work, situationsFile, label, run = exec }) {
  const persona = fs.readFileSync(personaFile, 'utf8');
  const sit = lines(situationsFile);
  const base = path.join(o.out, label);
  const modelArg = o.model && /^[\w.:/-]{1,80}$/.test(o.model) ? [`--eval-model=${o.model}`] : [];
  const judgeArg = [`--eval-model=${o['judge-model'] && /^[a-zA-Z0-9_.:/-]{1,80}$/.test(o['judge-model']) ? o['judge-model'] : 'gpt-6.2-sol'}`]; // 판정자는 고정(생성·답 모델만 --model)
  const ask = async (tag, instrFile, inputText, judge = false) => {
    const inp = `${base}.${tag}.in.txt`, outp = `${base}.${tag}.out.txt`;
    fs.writeFileSync(inp, inputText);
    const r = await charged(o, `${label}-${tag}`, 1, ['--llm-call', `--eval-instr=${instrFile}`, `--eval-input=${inp}`, `--eval-out=${outp}`, ...(judge ? judgeArg : modelArg)], run);
    return { r, text: r.code === 0 && fs.existsSync(outp) ? fs.readFileSync(outp, 'utf8') : '' };
  };
  const who = `캐릭터 이름: ${name}
작품: ${work}\n`;
  const list = sit.map((s, i) => `${i + 1}. ${s}`).join('\n');
  const a1 = o.m2only ? { r: { calls: 0 }, text: '' } : await ask('v2fid', path.join(__dirname, 'judge-fidelity-v2.txt'), `${who}\n[인격 파일]\n${persona}`, true);
  const personaInstr = `${base}.persona.instr.txt`;
  fs.writeFileSync(personaInstr, persona);
  let calls = a1.r.calls, ledger = a1.r.ledger;
  const m2s = [];
  for (const k of o.m1only ? [] : [1, 2].slice(0, o.runs ? Number(o.runs) : 2)) {
    const a2 = o.app ? await appAnswers(o, { personaFile, situations: sit, label: `${label}-app${k}`, run }) : await ask(`v2ans${k}`, personaInstr, `아래 상황 ${sit.length}개에 각각 번호를 붙여 한두 문장으로 답해.\n${list}`);
    calls += a2.r.calls; ledger = a2.r.ledger ?? ledger;
    if (!a2.text) continue;
    const a3 = await ask(`v2jdg${k}`, path.join(__dirname, 'judge-answers-v2.txt'), `${who}\n[상황]\n${list}\n\n[답]\n${a2.text}`, true);
    calls += a3.r.calls; ledger = a3.r.ledger ?? ledger;
    const v = a3.text ? parseAnswers4(a3.text, sit.length) : null;
    if (v != null) m2s.push(v);
  }
  const m1 = parseFidelity4(a1.text);
  return { m1, m2: m2s.length ? mean(m2s) : null, m2runs: m2s, generic: null, calls, ledger, v: o.vtag ? Number(o.vtag) : 2 };
}

// ---- 점수(3회): M1 판정, 상황 답(배치), M2 판정 ----
async function score(o, { personaFile, name, work, situationsFile, label, run = exec }) {
  const persona = fs.readFileSync(personaFile, 'utf8');
  const sit = lines(situationsFile);
  const base = path.join(o.out, label);
  const modelArg = o.model && /^[\w.:/-]{1,80}$/.test(o.model) ? [`--eval-model=${o.model}`] : [];
  const ask = async (tag, instrFile, inputText) => {
    const inp = `${base}.${tag}.in.txt`, outp = `${base}.${tag}.out.txt`;
    fs.writeFileSync(inp, inputText);
    const r = await charged(o, `${label}-${tag}`, 1, ['--llm-call', `--eval-instr=${instrFile}`, `--eval-input=${inp}`, `--eval-out=${outp}`, ...modelArg], run);
    return { r, text: r.code === 0 && fs.existsSync(outp) ? fs.readFileSync(outp, 'utf8') : '' };
  };
  const who = `캐릭터 이름: ${name}\n작품: ${work}\n`;
  const a1 = await ask('fid', path.join(__dirname, 'judge-fidelity.txt'), `${who}\n[인격 파일]\n${persona}`);
  const list = sit.map((s, i) => `${i + 1}. ${s}`).join('\n');
  const personaInstr = `${base}.persona.instr.txt`;
  fs.writeFileSync(personaInstr, persona);
  const a2 = await ask('ans', personaInstr, `아래 상황 ${sit.length}개에 각각 번호를 붙여 한두 문장으로 답해.\n${list}`);
  const a3 = a2.text ? await ask('jdg', path.join(__dirname, 'judge-answers.txt'), `${who}\n[상황]\n${list}\n\n[답]\n${a2.text}`) : { r: { calls: 0, ledger: a2.r.ledger }, text: '' };
  const f = parseFidelity(a1.text), s = a3.text ? parseAnswers(a3.text, sit.length) : null;
  return { m1: f?.m1 ?? null, fields: f?.fields ?? null, m2: s?.m2 ?? null, generic: s?.generic ?? null, calls: a1.r.calls + a2.r.calls + a3.r.calls, ledger: a3.r.ledger ?? a2.r.ledger, model: modelOf(a1.r.stdout) };
}

// ---- 분석(호출 없음) ----
// 잡음 N: 같은 (캐릭터, 모델, 조건) 반복의 (최대 - 최소) 를 캐릭터마다 구해 평균. 반복이 2개 미만인 캐릭터는 뺀다.
function noise(rows, metric) {
  const g = new Map();
  for (const r of rows) { if (r[metric] == null) continue; const k = `${r.char}|${r.model}|${r.cond ?? ''}`; (g.get(k) ?? g.set(k, []).get(k)).push(r[metric]); }
  const ranges = [...g.values()].filter((v) => v.length >= 2).map((v) => Math.max(...v) - Math.min(...v));
  return { n: ranges.length, value: mean(ranges) };
}
// 대조군 타당성: 같은 캐릭터의 좋은 인격 평균(baseline) 대비 망친 인격(kind C1~C3)이 낮은 쌍 수와 평균 차이. 통과 = 쌍의 8/9 이상 + 평균 차이 ≥ 3N.
function validity(rows, metric, N) {
  const good = new Map();
  for (const r of rows) if (r.kind === 'baseline' && r[metric] != null) (good.get(r.char) ?? good.set(r.char, []).get(r.char)).push(r[metric]);
  const pairs = [];
  for (const r of rows) {
    if (!/^C[123]$/.test(r.kind) || r[metric] == null || !good.has(r.char)) continue;
    pairs.push(mean(good.get(r.char)) - r[metric]);
  }
  const ordered = pairs.filter((d) => d > 0).length;
  const meanGap = mean(pairs);
  const needPairs = Math.ceil(pairs.length * 8 / 9);
  return { pairs: pairs.length, ordered, meanGap, N, pass: pairs.length > 0 && ordered >= needPairs && N != null && meanGap >= 3 * N };
}

const parse = (argv) => { const o = {}; for (const a of argv) { const m = /^--([\w-]+)(?:=(.*))?$/.exec(a); if (m) o[m[1]] = m[2] ?? true; } return o; };
const appendResult = (o, row) => fs.appendFileSync(path.join(o.out, 'results.jsonl'), JSON.stringify(row) + '\n');

async function main() {
  const o = parse(process.argv.slice(2));
  if (o.analyze) {
    const rows = fs.readFileSync(o.results, 'utf8').split('\n').filter(Boolean).map((l) => JSON.parse(l));
    for (const metric of ['m1', 'm2', 'generic']) {
      const N = noise(rows.filter((r) => r.kind === 'baseline'), metric);
      console.log(JSON.stringify({ metric, noise: N, validity: validity(rows, metric, N.value) }));
    }
    return;
  }
  if (!o.exe || !o.out || !o.ledger) { console.error('--exe --out --ledger 가 필요해'); process.exit(2); }
  fs.mkdirSync(o.out, { recursive: true });
  const modelArg = o.model && /^[\w.:/-]{1,80}$/.test(o.model) ? [`--eval-model=${o.model}`] : [];
  const out = (row) => { appendResult(o, row); console.log(JSON.stringify(row)); };
  const meta = { label: o.label, char: o.char || o.name, model: o.model || null, cond: o.search || 'full', kind: o.kind || 'baseline', rep: o.rep ? Number(o.rep) : 1 };
  if (o.cell) {
    const personaFile = path.join(o.out, `${o.label}.persona.txt`);
    const r = await charged(o, `${o.label}-gen`, 10, ['--gen-eval-run', `--eval-name=${o.name}`, `--eval-work=${o.work}`, `--eval-out=${personaFile}`, `--eval-search=${o.search || 'full'}`, ...modelArg]);
    const g = {};
    for (const [k, re] of [['memo1', /메모1 (\d+)/], ['memo2', /메모2 (\d+)/], ['strong', /본문 (\d+)/], ['weak', /약함 (\d+)/], ['fields', /분야 (\d+)/], ['hosts', /호스트 (\d+)/], ['findings', /점검 (\d+)/], ['second', /재점검 (\d+)/]]) { const m = re.exec(r.stdout); g[k] = m ? Number(m[1]) : null; }
    if (r.code !== 0 || !fs.existsSync(personaFile)) { out({ ...meta, step: 'gen', exit: r.code, genCalls: r.calls, gen: g, ledger: `${r.ledger}/${TOTAL}`, reason: (/실패: (.{0,60})/.exec(r.stdout)?.[1] ?? '').trim() }); process.exit(1); }
    const sc = await (o.v2 ? scoreV2 : score)(o, { personaFile, name: o.name, work: o.work, situationsFile: o.situations, label: o.label });
    out({ ...meta, exit: 0, bytes: fs.statSync(personaFile).size, genCalls: r.calls, gen: g, ...sc, ledger: `${sc.ledger}/${TOTAL}` });
    process.exit(sc.m1 != null && sc.m2 != null ? 0 : 1);
  }
  if (o.score || o.control) {
    let personaFile = o['persona-file'];
    if (o.control) {
      const base = fs.readFileSync(o['persona-file'], 'utf8');
      const donor = o.donor ? fs.readFileSync(o.donor, 'utf8') : null;
      personaFile = path.join(o.out, `${o.label}.persona.txt`);
      fs.writeFileSync(personaFile, makeControl(base, o.kind, donor, o.work));
    }
    if (o.wrap) {
      const src = fs.readFileSync(personaFile, 'utf8');
      personaFile = path.join(o.out, `${o.label}.persona.txt`);
      fs.writeFileSync(personaFile, wrapPersona(src, o.wrap));
    }
    const sc = await (o.v2 ? scoreV2 : score)(o, { personaFile, name: o.name, work: o.work, situationsFile: o.situations, label: o.label });
    out({ ...meta, exit: 0, persona: crypto.createHash('sha256').update(fs.readFileSync(personaFile)).digest('hex').slice(0, 8), ...sc, ledger: `${sc.ledger}/${TOTAL}` });
    process.exit(sc.m1 != null && sc.m2 != null ? 0 : 1);
  }
  console.error('모드가 없어'); process.exit(2);
}
if (require.main === module) main().catch((e) => { console.error(e.message); process.exit(1); });
const readLedgerTotal = (file) => used(readLedger(file));
module.exports = { wrapPersona, numberedFromRows, appAnswers, parseFidelity4, parseAnswers4, scoreV2, splitSections, joinSections, makeControl, parseFidelity, parseAnswers, noise, validity, charged, readLedger, used, readLedgerTotal, parseJson: jsonOf, parse, score, TOTAL };
