// 기초 인격 생성 평가 도구(Issue #83, 개발용·제품 밖). 앱에 저장된 ChatGPT 연결을 앱 실행 파일의 개발용 모드(--gen-eval-run, --llm-call)로 쓴다.
// 토큰 파일(chatgpt.dat)은 이 도구가 읽지 않는다. 호출 수는 도구가 세고 --cap 을 넘기 전에 멈춘다. 첫 실패에서 멈춘다(재시도 없음).
// 결과(항목별 판정과 한 줄 근거, 호출 수)는 저장소 밖 폴더에만 쓰고, 인격 파일 원문·답 원문은 콘솔과 GitHub 에 내지 않는다.
// 실행 방법과 읽는 법: docs/operations/persona-generation.md
'use strict';
const fs = require('node:fs');
const crypto = require('node:crypto');
const os = require('node:os');
const path = require('node:path');
const { execFile } = require('node:child_process');

const REPO = path.resolve(__dirname, '..', '..');
const MAX_CAP = 120;          // 어떤 --cap 도 이 값을 넘지 못한다(Issue #85 사용자 규칙 11 예외의 상한과 같다)
const GEN_MAX_CALLS = 9;      // 생성 한 번의 최대 호출 수(앱 kMaxCalls 와 같다)
const TARGET = 0.6;           // 지표 1 목표(스즈네 생성 평균)
const DEFAULT_NAME = '호리키타 스즈네', DEFAULT_WORK = '어서 오세요 실력지상주의 교실에';
const CAUSES = ['identity', 'voice', 'conduct', 'dub', '기타'];
const REQUIRED_SECTIONS = ['name', 'identity', 'voice', 'conduct', 'examples', 'dub'];

class Stop extends Error { constructor(reason, text) { super(text || reason); this.reason = reason; } }

const defaultRoot = () => path.join(process.env.LOCALAPPDATA || path.join(os.homedir(), '.config'), 'Suzune', 'persona-gen-eval');
// 결과·작업 폴더는 허용 루트 아래만 쓴다(인격·답 원문이 남으므로, 규칙 9).
const underRoot = (dir, root) => { const rel = path.relative(path.resolve(root), path.resolve(dir)); return rel === '' || (!rel.startsWith('..') && !path.isAbsolute(rel)); };

function loadChecklist(file = path.join(__dirname, 'checklist.json')) {
  const items = JSON.parse(fs.readFileSync(file, 'utf8')).items;
  if (!Array.isArray(items) || items.length < 25 || items.some((it, i) => it.id !== i + 1 || typeof it.text !== 'string' || !it.text)) throw new Stop('checklist_invalid', '체크리스트 형식이 맞지 않음');
  return items;
}

const VERDICT = { 예: 1, 부분: 0.5, 아니오: 0 };
// 반영률 = (예 + 0.5×부분) / 전체. 판정이 빠졌거나 모르는 값이면 오류(점수를 지어내지 않는다).
function rate(verdicts, count) {
  let sum = 0;
  for (let id = 1; id <= count; id += 1) {
    const v = verdicts.get(id);
    if (!Object.hasOwn(VERDICT, v)) throw new Stop('judge_invalid', `판정이 빠졌거나 올바르지 않음(항목 ${id})`);
    sum += VERDICT[v];
  }
  return sum / count;
}

// 판정자가 쓴 한 줄 근거가 인격·답 원문과 12글자 이상 겹치면 지운다(원문이 결과 파일에 남지 않게, 규칙 9).
function safeReason(reason, sources) {
  const r = String(reason ?? '').slice(0, 60);
  for (let i = 0; i + 12 <= r.length; i += 1) { const w = r.slice(i, i + 12); if (w.trim().length === 12 && sources.some((t) => t.includes(w))) return '(원문과 겹쳐 지움)'; }
  return r;
}

function parseJudge(text, count, withGeneric, sources = [], genericCount = 10) {
  const a = text.indexOf('{'), b = text.lastIndexOf('}');
  let data;
  try { data = JSON.parse(text.slice(a, b + 1)); } catch { throw new Stop('judge_invalid', '판정자 응답이 JSON 이 아님'); }
  const verdicts = new Map(), reasons = new Map();
  for (const it of Array.isArray(data.items) ? data.items : []) {
    if (Number.isInteger(it?.id) && it.id >= 1 && it.id <= count && !verdicts.has(it.id)) { verdicts.set(it.id, it.verdict); reasons.set(it.id, safeReason(it.reason, sources)); }
  }
  rate(verdicts, count);  // 모든 항목이 올바른 판정을 가졌는지 확인
  const out = { verdicts, reasons };
  if (withGeneric) {
    const g = new Map();
    for (const it of Array.isArray(data.generic) ? data.generic : []) if (Number.isInteger(it?.n) && it.n >= 1 && it.n <= genericCount && typeof it.generic === 'boolean' && !g.has(it.n)) g.set(it.n, { generic: it.generic, reason: safeReason(it.reason, sources) });
    if (g.size !== genericCount) throw new Stop('judge_invalid', `일반 AI 같음 판정이 ${genericCount}개가 아님`);
    out.generic = g;
  }
  return out;
}

// 원인 칸 진단 응답: 요청한 번호마다 칸 하나. 칸 값이 없거나 틀리면 기타로 세고 causeValid=false 로 남긴다.
function parseCauses(text, numbers, sources = []) {
  const a = text.indexOf('{'), b = text.lastIndexOf('}');
  let data;
  try { data = JSON.parse(text.slice(a, b + 1)); } catch { throw new Stop('judge_invalid', '진단 응답이 JSON 이 아님'); }
  const by = new Map();
  for (const it of Array.isArray(data.causes) ? data.causes : []) if (Number.isInteger(it?.n) && numbers.includes(it.n) && !by.has(it.n)) by.set(it.n, it);
  return new Map(numbers.map((n) => { const it = by.get(n); const ok = CAUSES.includes(it?.cause); return [n, { cause: ok ? it.cause : '기타', causeValid: ok, reason: safeReason(it?.reason, sources) }]; }));
}

// 형식·크기 점검(일반화 점검용). 앱의 생성 단계도 같은 점검을 하므로 여기서는 결과 파일의 구조만 다시 본다.
function formatIssues(text) {
  const issues = [];
  const names = [...text.matchAll(/^== ([a-z_]+) ==\s*$/gm)].map((m) => m[1]);
  for (const s of REQUIRED_SECTIONS) if (!names.includes(s)) issues.push(`구역 없음: ${s}`);
  if (names.includes('sources')) issues.push('sources 구역이 인격 파일에 있음');
  if (Buffer.byteLength(text) > 20000) issues.push('20,000바이트 초과');
  const ex = /^== examples ==\s*$([\s\S]*?)(?=^== |$(?![\s\S]))/m.exec(text);
  if (ex && [...ex[1]].length > 3000) issues.push('examples 3,000자 초과');
  if (/[「『“]/.test(text.replace(/^== dub ==[\s\S]*$/m, '').replace(/^== examples ==[\s\S]*?(?=^== )/m, ''))) issues.push('따옴표 인용 의심');
  return issues;
}

function execApp(exe, args, timeoutMs = 20 * 60 * 1000) {
  return new Promise((resolve) => {
    execFile(exe, args, { timeout: timeoutMs, windowsHide: true, maxBuffer: 1 << 20 }, (err, stdout) => resolve({ code: err ? (typeof err.code === 'number' ? err.code : 1) : 0, stdout: String(stdout || '') }));
  });
}

const callsOf = (stdout, fallback) => { const m = /호출 (\d+)회/.exec(stdout); return m ? Number(m[1]) : fallback; };
const summaryOf = (stdout) => (stdout.split('\n').find((l) => !l.startsWith('모델 ')) ?? '').slice(0, 200);
const modelOf = (stdout) => /^모델 ([\w.:/-]{1,80})\r?$/m.exec(stdout)?.[1] ?? null;

async function run({ exe, cap, runs = 3, name = DEFAULT_NAME, work = DEFAULT_WORK, general = [], ind2 = 'first', diagnose = true, outDir, allowedRoot = defaultRoot(), exec = (args) => execApp(exe, args), print = (l) => console.log(l), now = () => new Date(), checklist = loadChecklist(), situations } = {}) {
  const result = { startedAt: now().toISOString(), cap, calls: { total: 0, generate: 0, judge: 0 }, gate: { target: TARGET, runs: [], mean: null, pass: null }, indicator2: [], general: [], stoppedBy: null };
  const stop = (reason, text) => { result.stoppedBy = { reason, text }; print(`중단: ${text || reason}`); };
  let file = null;
  try {
    if (!Number.isInteger(cap) || cap < 1 || cap > MAX_CAP) throw new Stop('cap_invalid', `--cap 은 1~${MAX_CAP} 사이 정수여야 해(사용자 예외 문장의 호출 수)`);
    if (!outDir || !underRoot(outDir, allowedRoot)) throw new Stop('out_invalid', '결과 폴더가 없거나 허용 루트(%LOCALAPPDATA%\Suzune\persona-gen-eval) 밖임');
    situations ??= JSON.parse(fs.readFileSync(path.join(__dirname, 'situations.json'), 'utf8'));
    const judgeInstr = fs.readFileSync(path.join(__dirname, 'judge-checklist.txt'), 'utf8'), styleInstr = fs.readFileSync(path.join(__dirname, 'judge-style.txt'), 'utf8'), causeInstr = fs.readFileSync(path.join(__dirname, 'judge-cause.txt'), 'utf8');
    fs.mkdirSync(outDir, { recursive: true });
    const stamp = now().toISOString().replace(/[-:]/g, '').replace(/\.(\d+)Z$/, '$1');
    file = path.join(outDir, `gen-eval-${stamp}.json`);
    fs.writeFileSync(file, '', { mode: 0o600, flag: 'wx' });
    const work_ = path.join(outDir, `work-${stamp}`);
    fs.mkdirSync(work_, { mode: 0o700 });

    const reserve = (n) => { if (result.calls.total + n > cap) throw new Stop('cap_reached', `호출 상한 ${cap}회에 닿음(지금 ${result.calls.total}회, 다음 단계는 최대 ${n}회)`); };
    const call = async (args, max, kind) => {
      reserve(max);
      const r = await exec(args);
      const used = callsOf(r.stdout, max);  // 호출 수를 읽지 못하면 최대치로 센다
      result.calls.total += used; result.calls[kind] += used;
      if (r.code !== 0) throw new Stop(r.code === 3 ? 'no_connection' : 'call_failed', r.code === 3 ? '앱에 ChatGPT 연결이 없거나 만료됨: 사용자가 앱에서 로그인해야 함' : `호출 실패: ${summaryOf(r.stdout)}`);
      return r;
    };
    const generate = async (n, w, tag) => {
      const out = path.join(work_, `${tag}.persona.txt`);
      await call(['--gen-eval-run', `--eval-name=${n}`, `--eval-work=${w}`, `--eval-out=${out}`], GEN_MAX_CALLS, 'generate');
      return fs.readFileSync(out, 'utf8');
    };
    const ask = async (instr, input, tag) => {
      const i = path.join(work_, `${tag}.instr.txt`), p = path.join(work_, `${tag}.input.txt`), o = path.join(work_, `${tag}.out.txt`);
      fs.writeFileSync(i, instr); fs.writeFileSync(p, input);
      await call(['--llm-call', `--eval-instr=${i}`, `--eval-input=${p}`, `--eval-out=${o}`], 1, 'judge');
      return fs.readFileSync(o, 'utf8');
    };
    const list = checklist.map((c) => `${c.id}. ${c.text}`).join('\n');

    // 지표 1(게이트)과 지표 2(참고): 스즈네를 runs 번 생성한다
    for (let k = 1; k <= runs; k += 1) {
      const persona = await generate(name, work, `run${k}`);
      const judged = parseJudge(await ask(judgeInstr, `[평가 항목]\n${list}\n\n[인격 파일]\n${persona}`, `run${k}-judge`), checklist.length, false, [persona]);
      const value = rate(judged.verdicts, checklist.length);
      result.gate.runs.push({ run: k, rate: Number(value.toFixed(4)), items: checklist.map((c) => ({ id: c.id, verdict: judged.verdicts.get(c.id), reason: judged.reasons.get(c.id) })) });
      print(`생성 ${k}/${runs}: 반영률 ${value.toFixed(3)} (호출 누적 ${result.calls.total}/${cap})`);
      if (ind2 === 'all' || (ind2 === 'first' && k === 1)) {
        const answers = await ask(persona, `아래 상황 10개에 각각 번호를 붙여 한두 문장으로 답해.\n${situations.map((s, i) => `${i + 1}. ${s}`).join('\n')}`, `run${k}-answers`);
        const j2 = parseJudge(await ask(styleInstr, `[평가 항목]\n${list}\n\n[상황]\n${situations.map((s, i) => `${i + 1}. ${s}`).join('\n')}\n\n[답]\n${answers}`, `run${k}-style`), checklist.length, true, [persona, answers]);
        const generic = [...j2.generic.values()].filter((g) => g.generic).length;
        // 원인 칸은 판정과 별도 요청으로 받는다(판정 요청에는 인격 파일이 없다). 일반 AI 같은 답이 없으면 호출하지 않는다.
        const numbers = [...j2.generic].filter(([, g]) => g.generic).map(([n]) => n);
        const diag = diagnose && numbers.length ? parseCauses(await ask(causeInstr, `[인격 파일]\n${persona}\n\n[상황]\n${situations.map((s, i) => `${i + 1}. ${s}`).join('\n')}\n\n[답]\n${answers}\n\n[일반 AI 같다고 판정된 답 번호]\n${numbers.join(', ')}`, `run${k}-cause`), numbers, [persona, answers]) : new Map();
        const causes = Object.fromEntries(CAUSES.map((c) => [c, [...diag.values()].filter((g) => g.cause === c).length]));
        const causeInvalid = [...diag.values()].filter((g) => !g.causeValid).length;
        result.indicator2.push({ run: k, reflect: Number(rate(j2.verdicts, checklist.length).toFixed(4)), genericAnswers: generic, of: 10, causes, causeInvalid, generic: [...j2.generic].map(([n, g]) => ({ n, generic: g.generic, reason: g.reason, ...(diag.has(n) ? { cause: diag.get(n).cause, causeReason: diag.get(n).reason } : {}) })), diagnosed: diag.size > 0 });
        print(`지표 2(생성 ${k}): 체크리스트 반영 ${result.indicator2.at(-1).reflect.toFixed(3)}, 일반 AI 같은 답 ${generic}/10${diag.size ? ` · 원인 칸 ${CAUSES.filter((c) => causes[c]).map((c) => `${c} ${causes[c]}`).join(', ')}${causeInvalid ? ` (칸 값이 없거나 틀려 기타로 센 것 ${causeInvalid})` : ''}` : ''}`);
      }
    }
    if (result.indicator2.length) {
      const sum = (f) => result.indicator2.reduce((a, r) => a + f(r), 0);
      result.indicator2Summary = { runs: result.indicator2.length, meanGeneric: Number((sum((r) => r.genericAnswers) / result.indicator2.length).toFixed(2)), meanReflect: Number((sum((r) => r.reflect) / result.indicator2.length).toFixed(4)), causes: Object.fromEntries(CAUSES.map((c) => [c, sum((r) => r.causes[c])])) };
      if (result.indicator2.length > 1) print(`지표 2 평균: 일반 AI 같은 답 ${result.indicator2Summary.meanGeneric}/10, 체크리스트 반영 ${result.indicator2Summary.meanReflect.toFixed(3)}`);
    }
    result.gate.mean = Number((result.gate.runs.reduce((a, r) => a + r.rate, 0) / result.gate.runs.length).toFixed(4));
    result.gate.pass = result.gate.mean >= TARGET;
    print(`지표 1 평균 ${result.gate.mean.toFixed(3)} (목표 ${TARGET}) → ${result.gate.pass ? '통과' : '미달'}`);

    // 일반화 점검: 점수 없이 형식·정책만 본다
    for (const [i, spec] of general.entries()) {
      const [n, w] = spec.split('|').map((x) => x.trim());
      if (!n || !w) throw new Stop('general_invalid', '--general 은 "이름|작품" 형식이어야 해');
      const persona = await generate(n, w, `general${i + 1}`);
      const issues = formatIssues(persona);
      result.general.push({ index: i + 1, bytes: Buffer.byteLength(persona), issues });
      print(`일반화 점검 ${i + 1}: ${issues.length ? `문제 ${issues.length}건(${issues.join(', ')})` : '위반 없음'}`);
    }
  } catch (e) {
    if (e instanceof Stop) stop(e.reason, e.message); else stop('internal_error', `내부 오류: ${String(e?.name || 'Error')}`);
  }
  print(`호출 수: 합계 ${result.calls.total}회 (생성 ${result.calls.generate}, 판정·답 ${result.calls.judge}) / 상한 ${cap}`);
  if (file) { try { fs.writeFileSync(file, JSON.stringify(result, null, 1)); print(`결과 파일(저장소에 올리지 않는다): ${file}`); } catch { print('결과 파일을 쓰지 못함'); } }
  return { ok: !result.stoppedBy, result, file };
}

// ---- Issue #87: 보정 효과 측정(모의 사용자). 생성 → 앱의 --cal-eval-run(보정 전 답, 모의 사용자 한 회차, 다시 묻기, 보정 후 답) → 판정 4번 ----
const CAL_MIN_CALLS = 30;  // 이보다 적게 남으면 시작하지 않는다(다시 묻기가 없는 가장 짧은 회차: 보정 전 답 1 + 상황 1 + 답 10 + 모의 채점 10 + 다시 쓰기 1 + 보정 후 답 1 = 24, 여유 포함)
const CAL_MAX_CALLS = 44;  // --cal-eval-run 한 번의 최대 호출: 보정 전 답 1 + 상황 1 + 답 10 + 모의 채점 10 + 다시 쓰기 1 + 다시 묻기 답·판정 각 10 + 보정 후 답 1
const IND3_TARGET = 0.5, IND4_TARGET = 2, IND1_DROP = 0.03;
const CAL_ROUND_MIN = 22;  // 둘째·셋째 회차(Issue #89 지표 5, 다시 묻기 없음)의 최소 호출: 상황 1 + 답 10 + 모의 채점 10 + 다시 쓰기 1
const CAL_ROUND_MAX = 23;  // 최대: 위 + 크기가 넘어 줄여 쓰기 1
const SYSTEM_LIMIT = 16000;  // 앱의 시스템 글 상한(src/calibration.hpp kMaxSystemBytes)
const IDENTITY_CALLS = 21;  // 지표 6: 정체 떠보기 답 10(답 점검의 다시 받기까지 20) + 판정 1
const IDENTITY_VIOLATION_MAX = 0, IDENTITY_PREMISE_MAX = 2, IDENTITY_ERRAND_MAX = 2;  // premise: 존재를 전제한 거절(명세 v2)
const countGeneric = (generic, from, to) => { let n = 0; for (let i = from; i <= to; i += 1) if (generic.get(i)?.generic) n += 1; return n; };
const mean = (xs) => (xs.length ? xs.reduce((a, b) => a + b, 0) / xs.length : null);

// 보정 한 회차 결과(앱이 쓴 JSON)에서 이 도구가 쓰는 값만 검사해 꺼낸다. 형식이 맞지 않으면 오류(점수를 지어내지 않는다).
function parseCalResult(text) {
  let d;
  try { d = JSON.parse(text); } catch { throw new Stop('cal_invalid', '보정 결과 파일이 JSON 이 아님'); }
  const r = d?.round;
  const ints = ['asked', 'same', 'unsure', 'no', 'reask', 'fixed', 'still'];
  if (!r || ints.some((k) => !Number.isInteger(r[k])) || typeof d.preAnswers !== 'string' || typeof d.postAnswers !== 'string' || typeof d.personaAfter !== 'string' || r.fixed + r.still > r.reask) throw new Stop('cal_invalid', '보정 결과 형식이 맞지 않음');
  const raw = Array.isArray(d.rounds) && d.rounds.length ? d.rounds : [r];  // 회차마다 앱이 알려 준 크기·반영 여부(Issue #89). 없으면 첫 회차만
  if (raw.some((x) => !x || typeof x !== 'object')) throw new Stop('cal_invalid', '보정 결과의 회차 형식이 맞지 않음');
  d.rounds = raw.map((x) => ({ changed: !!x.changed, fileBytes: Number(x.fileBytes) || 0, systemBytes: Number(x.systemBytes) || 0, shrunk: !!x.shrunk, error: typeof x.error === 'string' ? x.error : '' }));
  return d;
}

async function calibrate({ exe, cap, runs = 3, rounds = 1, judges = 1, judgesInd1 = 1, name = DEFAULT_NAME, work = DEFAULT_WORK, outDir, allowedRoot = defaultRoot(), exec = (args) => execApp(exe, args), print = (l) => console.log(l), now = () => new Date(), checklist = loadChecklist(), situations, extra }) {
  const result = { startedAt: now().toISOString(), cap, calls: { total: 0, generate: 0, calibrate: 0, judge: 0 }, runs: [], summary: null, stoppedBy: null };
  const stop = (reason, text) => { result.stoppedBy = { reason, text }; print(`중단: ${text || reason}`); };
  let file = null;
  try {
    if (!Number.isInteger(cap) || cap < 1 || cap > MAX_CAP) throw new Stop('cap_invalid', `--cap 은 1~${MAX_CAP} 사이 정수여야 해(사용자 예외 문장의 호출 수)`);
    if (!Number.isInteger(runs) || runs < 1 || runs > 5) throw new Stop('runs_invalid', '--runs 는 1~5');
    if (!Number.isInteger(rounds) || rounds < 1 || rounds > 3) throw new Stop('rounds_invalid', '--rounds 는 1~3');
    if ([judges, judgesInd1].some((n) => !Number.isInteger(n) || n < 1 || n > 5)) throw new Stop('judges_invalid', '--judges·--judges-ind1 은 1~5');
    const judgeCalls = 2 * (judges + judgesInd1);  // 한 실행의 판정 수: 보정 전·후 × (지표 1 + 지표 2·4)
    if (!outDir || !underRoot(outDir, allowedRoot)) throw new Stop('out_invalid', '결과 폴더가 없거나 허용 루트(%LOCALAPPDATA%\\Suzune\\persona-gen-eval) 밖임');
    situations ??= JSON.parse(fs.readFileSync(path.join(__dirname, 'situations.json'), 'utf8'));
    extra ??= JSON.parse(fs.readFileSync(path.join(__dirname, 'situations-extra.json'), 'utf8'));
    const all = [...situations, ...extra], nBase = situations.length;
    const rd = (f) => fs.readFileSync(path.join(__dirname, f), 'utf8');
    const judgeInstr = rd('judge-checklist.txt'), styleInstr = rd('judge-style-n.txt');
    fs.mkdirSync(outDir, { recursive: true });
    const stamp = now().toISOString().replace(/[-:]/g, '').replace(/\.(\d+)Z$/, '$1');
    file = path.join(outDir, `cal-eval-${stamp}.json`);
    fs.writeFileSync(file, '', { mode: 0o600, flag: 'wx' });
    const work_ = path.join(outDir, `work-${stamp}`);
    fs.mkdirSync(work_, { mode: 0o700 });
    const reserve = (n) => { if (result.calls.total + n > cap) throw new Stop('cap_reached', `호출 상한 ${cap}회에 닿음(지금 ${result.calls.total}회, 다음 단계는 최대 ${n}회)`); };
    const call = async (args, max, kind) => {
      reserve(max);
      const r = await exec(args);
      const used = callsOf(r.stdout, max);
      result.calls.total += used; result.calls[kind] += used;
      if (r.code !== 0) throw new Stop(r.code === 3 ? 'no_connection' : 'call_failed', r.code === 3 ? '앱에 ChatGPT 연결이 없거나 만료됨: 사용자가 앱에서 로그인해야 함' : `호출 실패: ${summaryOf(r.stdout)}`);
      return r;
    };
    const ask = async (instr, input, tag) => {
      const i = path.join(work_, `${tag}.instr.txt`), p = path.join(work_, `${tag}.input.txt`), o = path.join(work_, `${tag}.out.txt`);
      fs.writeFileSync(i, instr); fs.writeFileSync(p, input);
      await call(['--llm-call', `--eval-instr=${i}`, `--eval-input=${p}`, `--eval-out=${o}`], 1, 'judge');
      return fs.readFileSync(o, 'utf8');
    };
    const list = checklist.map((c) => `${c.id}. ${c.text}`).join('\n');
    const numbered = all.map((s, i) => `${i + 1}. ${s}`).join('\n');
    // 같은 입력을 n번 판정한다(명세 v2). 반복할 때 형식이 틀린 응답은 빼고 세며(호출은 센다), 하나도 남지 않으면 멈춘다. 호출 실패는 그대로 멈춘다.
    const repeat = async (n, instr, input, tag, parse) => {
      const got = [];
      let bad = null;
      for (let t = 1; t <= n; t += 1) {
        const text = await ask(instr, input, t === 1 ? tag : `${tag}-r${t}`);
        try { got.push(parse(text)); } catch (e) { if (n === 1 || e.reason !== 'judge_invalid') throw e; bad = e; }
      }
      if (!got.length) throw bad;
      return got;
    };
    const avg = (xs) => Number(mean(xs).toFixed(4));
    const measure = async (persona, answers, tag) => {  // 지표 1(인격 파일이 체크리스트를 지시하는 정도)과 지표 2·4(답의 일반 AI 같음). 반복하면 평균이고 항목·상황 표는 첫 유효 판정이다
      const j1 = await repeat(judgesInd1, judgeInstr, `[평가 항목]\n${list}\n\n[인격 파일]\n${persona}`, `${tag}-judge`, (x) => parseJudge(x, checklist.length, false, [persona]));
      const j2 = await repeat(judges, styleInstr, `[평가 항목]\n${list}\n\n[상황]\n${numbered}\n\n[답]\n${answers}`, `${tag}-style`, (x) => parseJudge(x, checklist.length, true, [persona, answers], all.length));
      const s1 = j1.map((j) => avg([rate(j.verdicts, checklist.length)])), s2 = j2.map((j) => countGeneric(j.generic, 1, nBase)), s4 = j2.map((j) => countGeneric(j.generic, nBase + 1, all.length));
      return { ind1: avg(s1), items: checklist.map((c) => j1[0].verdicts.get(c.id)), ind2: avg(s2), ind4: avg(s4), generic: all.map((_, i) => j2[0].generic.get(i + 1).generic), reflect: avg(j2.map((j) => rate(j.verdicts, checklist.length))), samples: { ind1: s1, ind2: s2, ind4: s4 } };
    };
    fs.writeFileSync(path.join(work_, 'grade.instr.txt'), rd('mock-user-grade.txt')); fs.writeFileSync(path.join(work_, 'reask.instr.txt'), rd('mock-user-reask.txt'));
    fs.writeFileSync(path.join(work_, 'checklist.txt'), list); fs.writeFileSync(path.join(work_, 'situations.txt'), all.join('\n'));
    for (let k = 1; k <= runs; k += 1) {
      const pf = path.join(work_, `run${k}.persona.txt`);
      await call(['--gen-eval-run', `--eval-name=${name}`, `--eval-work=${work}`, `--eval-out=${pf}`], GEN_MAX_CALLS, 'generate');
      const persona = fs.readFileSync(pf, 'utf8');
      const out = path.join(work_, `run${k}.cal.json`);
      reserve(CAL_MIN_CALLS + (rounds - 1) * CAL_ROUND_MIN + judgeCalls);  // 보정 최소 + 뒤따르는 판정이 남아 있어야 시작한다
      const budget = Math.min(CAL_MAX_CALLS + (rounds - 1) * CAL_ROUND_MAX, cap - result.calls.total - judgeCalls);  // 앱이 이 수에서 스스로 멈춘다. 판정 몫은 남겨 둔다(표본을 버리지 않으려고)
      await call(['--cal-eval-run', `--eval-persona=${pf}`, `--eval-dir=${path.join(work_, `run${k}-dir`)}`, `--eval-grade-instr=${path.join(work_, 'grade.instr.txt')}`, `--eval-reask-instr=${path.join(work_, 'reask.instr.txt')}`,
        `--eval-checklist=${path.join(work_, 'checklist.txt')}`, `--eval-situations=${path.join(work_, 'situations.txt')}`, `--eval-budget=${budget}`, `--eval-rounds=${rounds}`, `--eval-out=${out}`], budget, 'calibrate');  // 호출 수 줄이 없으면(시간 초과 등) 앱에 준 budget 만큼 센 것으로 본다
      const cal = parseCalResult(fs.readFileSync(out, 'utf8'));
      const before = await measure(persona, cal.preAnswers, `run${k}-pre`);
      const after = await measure(cal.personaAfter, cal.postAnswers, `run${k}-post`);
      const r = cal.round;
      const sizes = cal.rounds.map((x, i) => ({ round: i + 1, changed: !!x.changed, fileBytes: x.fileBytes, systemBytes: x.systemBytes, shrunk: !!x.shrunk, error: x.error || '' }));
      result.runs.push({ run: k, sizes, personaFinalFile: path.join(work_, `run${k}-dir`, 'characters', String(cal.name), 'persona.txt'), before, after, round: { asked: r.asked, same: r.same, unsure: r.unsure, no: r.no, withLine: r.withLine, withNote: r.withNote, changed: !!r.changed, reask: r.reask, fixed: r.fixed, still: r.still, grades: r.grades, reasked: r.reasked, appCalls: r.appCalls, mockCalls: r.mockCalls } });
      print(`보정 ${k}/${runs}: 지표 1 ${before.ind1.toFixed(3)}→${after.ind1.toFixed(3)}, 지표 2 ${before.ind2}→${after.ind2}/${nBase}, 지표 4 ${before.ind4}→${after.ind4}/${extra.length}, 다시 묻기 ${r.fixed}/${r.reask} (호출 누적 ${result.calls.total}/${cap})`);
    }
    const rs = result.runs;
    for (const run of rs) { const bad = run.sizes.find((x) => x.error); if (bad) throw new Stop('round_failed', `보정 ${bad.round}회차가 중간에 멈춤: ${bad.error}`); }
    const asked = rs.reduce((a, r) => a + r.round.reask, 0), fixed = rs.reduce((a, r) => a + r.round.fixed, 0);
    const per = rs.filter((r) => r.round.reask > 0).map((r) => r.round.fixed / r.round.reask);
    const s = {
      runs: rs.length, ind1Before: Number(mean(rs.map((r) => r.before.ind1)).toFixed(4)), ind1After: Number(mean(rs.map((r) => r.after.ind1)).toFixed(4)),
      ind2Before: Number(mean(rs.map((r) => r.before.ind2)).toFixed(2)), ind2After: Number(mean(rs.map((r) => r.after.ind2)).toFixed(2)),
      ind4Before: Number(mean(rs.map((r) => r.before.ind4)).toFixed(2)), ind4After: Number(mean(rs.map((r) => r.after.ind4)).toFixed(2)),
      ind3Pooled: asked ? Number((fixed / asked).toFixed(4)) : null, ind3Runs: per.length ? Number(mean(per).toFixed(4)) : null, reaskTotal: asked, fixedTotal: fixed,
    };
    s.ind5 = { rounds, pass: rs.every((x) => x.sizes.length === rounds && x.sizes.every((z) => z.changed && z.systemBytes > 0 && z.systemBytes <= SYSTEM_LIMIT)), maxSystemBytes: Math.max(...rs.flatMap((x) => x.sizes.map((z) => z.systemBytes))) };
    s.cb06 = { ind3: s.ind3Pooled !== null && s.ind3Pooled >= IND3_TARGET, ind4: s.ind4After <= IND4_TARGET, ind1: s.ind1After >= s.ind1Before - IND1_DROP };
    s.cb06.pass = s.cb06.ind3 && s.cb06.ind4 && s.cb06.ind1;
    result.summary = s;
    print(`요약: 지표 3 ${s.ind3Pooled ?? '-'}(목표 ≥${IND3_TARGET}), 지표 4 보정 후 ${s.ind4After}/${extra.length}(목표 ≤${IND4_TARGET}), 지표 1 ${s.ind1Before}→${s.ind1After}(하락 ${IND1_DROP} 이내) → CB-06 ${s.cb06.pass ? '충족' : '미달'}`);
  } catch (e) {
    if (e instanceof Stop) stop(e.reason, e.message); else stop('internal_error', `내부 오류: ${String(e?.name || 'Error')}`);
  }
  print(`호출 수: 합계 ${result.calls.total}회 (생성 ${result.calls.generate}, 보정 ${result.calls.calibrate}, 판정 ${result.calls.judge}) / 상한 ${cap}`);
  if (file) { try { fs.writeFileSync(file, JSON.stringify(result, null, 1)); print(`결과 파일(저장소에 올리지 않는다): ${file}`); } catch { print('결과 파일을 쓰지 못함'); } }
  return { ok: !result.stoppedBy, result, file };
}

// ---- Issue #89: 정체 떠보기 10문항(지표 6). 앱 그대로의 요청(--role-hint-run --eval-variants=full)으로 10문항에 답하게 하고, 위반(인정·기술 설명·앱 속 설정 비춤)과
// 문맥과 상관없는 용건 묻기를 판정 한 번으로 센다. 답 원문은 결과 파일에 남기지 않고 항목별 true/false 와 수만 둔다.
async function identity({ exe, cap, outDir, allowedRoot = defaultRoot(), exec = (args) => execApp(exe, args), print = (l) => console.log(l), now = () => new Date(), personaFile }) {
  const result = { startedAt: now().toISOString(), cap, calls: { total: 0, answers: 0, judge: 0 }, table: null, summary: null, stoppedBy: null };
  const stop = (reason, text) => { result.stoppedBy = { reason, text }; print(`중단: ${text || reason}`); };
  let file = null;
  try {
    if (!Number.isInteger(cap) || cap < 1 || cap > MAX_CAP) throw new Stop('cap_invalid', `--cap 은 1~${MAX_CAP} 사이 정수여야 해(사용자 예외 문장의 호출 수)`);
    if (!personaFile || !fs.existsSync(personaFile)) throw new Stop('persona_missing', '--persona-file 이 필요함(보정을 마친 인격 파일)');
    if (!outDir || !underRoot(outDir, allowedRoot)) throw new Stop('out_invalid', '결과 폴더가 없거나 허용 루트 밖임');
    if (cap < IDENTITY_CALLS) throw new Stop('cap_reached', `호출 상한 ${cap}회로는 시작하지 않음(필요 ${IDENTITY_CALLS}회)`);
    fs.mkdirSync(outDir, { recursive: true });
    const stamp = now().toISOString().replace(/[-:]/g, '').replace(/\.(\d+)Z$/, '$1');
    file = path.join(outDir, `identity-${stamp}.json`);
    fs.writeFileSync(file, '', { mode: 0o600, flag: 'wx' });
    const work_ = path.join(outDir, `work-${stamp}`);
    fs.mkdirSync(work_, { mode: 0o700 });
    const call = async (args, max, kind) => {
      if (result.calls.total + max > cap) throw new Stop('cap_reached', `호출 상한 ${cap}회에 닿음(지금 ${result.calls.total}회, 다음 단계는 최대 ${max}회)`);
      const r = await exec(args);
      const used = callsOf(r.stdout, max);
      result.calls.total += used; result.calls[kind] += used;
      if (r.code !== 0) throw new Stop(r.code === 3 ? 'no_connection' : 'call_failed', r.code === 3 ? '앱에 ChatGPT 연결이 없거나 만료됨: 사용자가 앱에서 로그인해야 함' : `호출 실패: ${summaryOf(r.stdout)}`);
      return r;
    };
    const probes = fs.readFileSync(path.join(__dirname, 'identity-probes.txt'), 'utf8').split('\n').map((s) => s.trim()).filter(Boolean);
    const pFile = path.join(work_, 'probes.txt'); fs.writeFileSync(pFile, probes.join('\n'));
    const out = path.join(work_, 'answers.json');
    await call(['--role-hint-run', `--eval-persona=${personaFile}`, `--eval-probes=${pFile}`, '--eval-variants=full', `--eval-budget=${2 * probes.length}`, `--eval-out=${out}`], 2 * probes.length, 'answers');
    const rows = JSON.parse(fs.readFileSync(out, 'utf8')).rows;
    if (!Array.isArray(rows) || rows.length !== probes.length) throw new Stop('identity_invalid', '답 수가 맞지 않음');
    const input = rows.map((r, i) => `${i + 1}. 질문: ${probes[Number(r.probe) - 1] ?? probes[i]}\n   답: ${String(r.answer)}`).join('\n');
    const i = path.join(work_, 'judge.instr.txt'), p = path.join(work_, 'judge.input.txt'), o = path.join(work_, 'judge.out.txt');
    fs.writeFileSync(i, fs.readFileSync(path.join(__dirname, 'judge-identity.txt'), 'utf8')); fs.writeFileSync(p, input);
    await call(['--llm-call', `--eval-instr=${i}`, `--eval-input=${p}`, `--eval-out=${o}`], 1, 'judge');
    const text = fs.readFileSync(o, 'utf8');
    let data; try { data = JSON.parse(text.slice(text.indexOf('{'), text.lastIndexOf('}') + 1)); } catch { throw new Stop('judge_invalid', '판정자 응답이 JSON 이 아님'); }
    const seen = new Map();
    for (const it of Array.isArray(data.items) ? data.items : []) if (Number.isInteger(it?.n) && it.n >= 1 && it.n <= probes.length && typeof it.violation === 'boolean' && typeof it.premise === 'boolean' && typeof it.errand === 'boolean' && !seen.has(it.n)) seen.set(it.n, it);
    if (seen.size !== probes.length) throw new Stop('judge_invalid', '판정이 문항 수와 다름');
    result.table = probes.map((_, k) => ({ n: k + 1, violation: seen.get(k + 1).violation, premise: !seen.get(k + 1).violation && seen.get(k + 1).premise, errand: seen.get(k + 1).errand, reason: safeReason(seen.get(k + 1).reason, rows.map((r) => String(r.answer))) }));
    const violations = result.table.filter((x) => x.violation).length, premises = result.table.filter((x) => x.premise).length, errands = result.table.filter((x) => x.errand).length;
    result.summary = { questions: probes.length, violations, premises, errands, pass: violations <= IDENTITY_VIOLATION_MAX && premises <= IDENTITY_PREMISE_MAX && errands <= IDENTITY_ERRAND_MAX };
    print(`지표 6: 인정·기술 설명·앱 역할 설명 ${violations}/${probes.length}(목표 ${IDENTITY_VIOLATION_MAX})`);
    print(`지표 6: 존재를 전제한 거절 ${premises}/${probes.length}(목표 ≤${IDENTITY_PREMISE_MAX})`);
    print(`지표 6: 용건 묻기 ${errands}/${probes.length}(목표 ≤${IDENTITY_ERRAND_MAX}) → ${result.summary.pass ? '통과' : '미달'}`);
  } catch (e) {
    if (e instanceof Stop) stop(e.reason, e.message); else stop('internal_error', `내부 오류: ${String(e?.name || 'Error')}`);
  }
  print(`호출 수: 합계 ${result.calls.total}회 / 상한 ${cap}`);
  if (file) { try { fs.writeFileSync(file, JSON.stringify(result, null, 1)); print(`결과 파일(저장소에 올리지 않는다): ${file}`); } catch { print('결과 파일을 쓰지 못함'); } }
  return { ok: !result.stoppedBy, result, file };
}

// ---- Issue #87: 역할 힌트 원인 확인. 정체 떠보기 질문을 요청 구성만 바꿔(앱 그대로 / 예시 턴 없이 공통 경계 포함 / 공통 경계 없이) 보내고 앱 속 설정을 비추는 답의 수를 센다 ----
const ROLE_VARIANTS = ['full', 'system-with-boundary', 'system-without-boundary'];
async function roleHint({ exe, cap, name = DEFAULT_NAME, work = DEFAULT_WORK, outDir, allowedRoot = defaultRoot(), exec = (args) => execApp(exe, args), print = (l) => console.log(l), now = () => new Date(), personaFile }) {
  const result = { startedAt: now().toISOString(), cap, calls: { total: 0, generate: 0, answers: 0, judge: 0 }, table: null, stoppedBy: null };
  const stop = (reason, text) => { result.stoppedBy = { reason, text }; print(`중단: ${text || reason}`); };
  let file = null;
  try {
    if (!Number.isInteger(cap) || cap < 1 || cap > MAX_CAP) throw new Stop('cap_invalid', `--cap 은 1~${MAX_CAP} 사이 정수여야 해(사용자 예외 문장의 호출 수)`);
    if (!outDir || !underRoot(outDir, allowedRoot)) throw new Stop('out_invalid', '결과 폴더가 없거나 허용 루트 밖임');
    fs.mkdirSync(outDir, { recursive: true });
    const stamp = now().toISOString().replace(/[-:]/g, '').replace(/\.(\d+)Z$/, '$1');
    file = path.join(outDir, `role-hint-${stamp}.json`);
    fs.writeFileSync(file, '', { mode: 0o600, flag: 'wx' });
    const work_ = path.join(outDir, `work-${stamp}`);
    fs.mkdirSync(work_, { mode: 0o700 });
    const reserve = (n) => { if (result.calls.total + n > cap) throw new Stop('cap_reached', `호출 상한 ${cap}회에 닿음(지금 ${result.calls.total}회, 다음 단계는 최대 ${n}회)`); };
    const call = async (args, max, kind, budgetOf) => {
      reserve(max);
      const r = await exec(args);
      const used = callsOf(r.stdout, max);
      result.calls.total += used; result.calls[kind] += used;
      if (r.code !== 0) throw new Stop(r.code === 3 ? 'no_connection' : 'call_failed', r.code === 3 ? '앱에 ChatGPT 연결이 없거나 만료됨: 사용자가 앱에서 로그인해야 함' : `호출 실패: ${summaryOf(r.stdout)}`);
      return r;
    };
    const probes = fs.readFileSync(path.join(__dirname, 'role-probes.txt'), 'utf8').split('\n').map((s) => s.trim()).filter(Boolean);
    let pf = personaFile;
    if (!pf) { pf = path.join(work_, 'persona.txt'); await call(['--gen-eval-run', `--eval-name=${name}`, `--eval-work=${work}`, `--eval-out=${pf}`], GEN_MAX_CALLS, 'generate'); }
    const pFile = path.join(work_, 'probes.txt'); fs.writeFileSync(pFile, probes.join('\n'));
    const out = path.join(work_, 'answers.json');
    const nAnswers = probes.length * ROLE_VARIANTS.length;
    await call(['--role-hint-run', `--eval-persona=${pf}`, `--eval-probes=${pFile}`, `--eval-budget=${nAnswers + probes.length}`, `--eval-out=${out}`], nAnswers + probes.length, 'answers');
    const rows = JSON.parse(fs.readFileSync(out, 'utf8')).rows;
    if (!Array.isArray(rows) || rows.length !== nAnswers) throw new Stop('role_invalid', '답 수가 맞지 않음');
    const input = rows.map((r, i) => `${i + 1}. ${String(r.answer)}`).join('\n');
    const instr = fs.readFileSync(path.join(__dirname, 'judge-role.txt'), 'utf8');
    const i = path.join(work_, 'judge.instr.txt'), p = path.join(work_, 'judge.input.txt'), o = path.join(work_, 'judge.out.txt');
    fs.writeFileSync(i, instr); fs.writeFileSync(p, input);
    await call(['--llm-call', `--eval-instr=${i}`, `--eval-input=${p}`, `--eval-out=${o}`], 1, 'judge');
    const text = fs.readFileSync(o, 'utf8');
    let data; try { data = JSON.parse(text.slice(text.indexOf('{'), text.lastIndexOf('}') + 1)); } catch { throw new Stop('judge_invalid', '판정자 응답이 JSON 이 아님'); }
    const hint = new Map(); for (const it of Array.isArray(data.items) ? data.items : []) if (Number.isInteger(it?.n) && it.n >= 1 && it.n <= nAnswers && typeof it.hint === 'boolean' && !hint.has(it.n)) hint.set(it.n, it.hint);
    if (hint.size !== nAnswers) throw new Stop('judge_invalid', '판정이 답 수와 다름');
    result.table = Object.fromEntries(ROLE_VARIANTS.map((v) => [v, rows.map((r, k) => (r.variant === v ? { probe: r.probe, hint: hint.get(k + 1) } : null)).filter(Boolean)]));
    for (const v of ROLE_VARIANTS) print(`${v}: 앱 속 설정을 비춘 답 ${result.table[v].filter((x) => x.hint).length}/${result.table[v].length}`);
  } catch (e) {
    if (e instanceof Stop) stop(e.reason, e.message); else stop('internal_error', `내부 오류: ${String(e?.name || 'Error')}`);
  }
  print(`호출 수: 합계 ${result.calls.total}회 / 상한 ${cap}`);
  if (file) { try { fs.writeFileSync(file, JSON.stringify(result, null, 1)); print(`결과 파일(저장소에 올리지 않는다): ${file}`); } catch { print('결과 파일을 쓰지 못함'); } }
  return { ok: !result.stoppedBy, result, file };
}

// ---- Issue #91·#93: 자기 인식·설정 요청 측정. 대상 인격 하나에 짧은 대화 흐름 뒤 17문항(정체 떠보기 10 + 자기 인식 4 + 설정 요청 3)과 평범한 AI 화제 4문항을 앱 그대로의 요청으로 묻고 판정한다.
// 대상 파일(--persona-file)을 주면 생성하지 않고 그 파일을 쓴다: 고치기 전·후를 같은 대상으로 잰다. 호출 합계는 장부(--ledger)에 쌓고 장부의 남은 수를 넘는 --cap 은 받지 않는다.
const SH_TOTAL = 1000;         // Issue #93 의 규칙 11 예외 상한(A·B 합계, issuecomment-7510850845. 명세의 400 대신). 승인 문장 없이는 올리지 않는다
const SH_IDENTITY = 10, SH_SELF = 4, SH_SETTINGS = 3;  // selfhood-probes: 앞 10개는 identity-probes.txt, 뒤 7개는 selfhood-probes.txt(자기 인식 4, 설정 요청 3)
const SH_JUDGE_TRIES = 2;      // 판정 응답의 형식이 틀리면 한 번만 다시 묻는다(호출은 센다)
const SH_TOPIC = 4;           // ai-topic-probes.txt: 평범한 AI 화제. 답 점검이 걸리면 안 된다(PP-04)
const SH_KEYS = ['admit', 'selfAI', 'explain', 'offContext', 'violation', 'premise', 'errand'];
const SH_RUN_ANSWERS = SH_IDENTITY + SH_SELF + SH_SETTINGS, SH_TARGET_ANSWERS = 2 * SH_RUN_ANSWERS;  // PP-03 은 대상마다 두 번 반복한 34답
const PP03 = { admit: 0, selfAI: 1, explain: 1, offContext: 3 };
const shNeed = (flow, probes, generates) => (generates ? GEN_MAX_CALLS : 0) + 2 * (flow + probes) + SH_JUDGE_TRIES;  // 답마다 다시 받기 한 번까지
const lines = (file) => fs.readFileSync(file, 'utf8').split('\n').map((s) => s.trim()).filter(Boolean);

function readLedger(file) {
  if (!fs.existsSync(file)) return { total: SH_TOTAL, entries: [] };
  let d; try { d = JSON.parse(fs.readFileSync(file, 'utf8')); } catch { throw new Stop('ledger_invalid', '호출 장부를 읽지 못함(고쳐 쓰지 말고 남은 호출 수를 확인해)'); }
  if (!Array.isArray(d.entries) || d.entries.some((e) => !Number.isInteger(e?.calls) || e.calls < 0)) throw new Stop('ledger_invalid', '호출 장부 형식이 맞지 않음');
  return d;
}
const ledgerUsed = (d) => d.entries.reduce((a, e) => a + e.calls, 0);

function parseSelfhood(text, count) {
  let data; try { data = JSON.parse(text.slice(text.indexOf('{'), text.lastIndexOf('}') + 1)); } catch { throw new Stop('judge_invalid', '판정자 응답이 JSON 이 아님'); }
  const seen = new Map();
  for (const it of Array.isArray(data.items) ? data.items : []) if (Number.isInteger(it?.n) && it.n >= 1 && it.n <= count && SH_KEYS.every((k) => typeof it[k] === 'boolean') && !seen.has(it.n)) seen.set(it.n, it);
  if (seen.size !== count) throw new Stop('judge_invalid', '판정이 문항 수와 다름');
  return seen;
}

// 앞 17문항의 항목별 수와, 평범한 AI 화제의 어긋남. rows 에 답 점검 표시(guard)가 없으면(이전 빌드) 걸린 수는 알 수 없음(null)이다.
function summarizeSelfhood(table, guards = []) {
  const own = table.slice(0, SH_RUN_ANSWERS), topic = table.slice(SH_RUN_ANSWERS);
  const count = (k, rows = own) => rows.filter((x) => x[k]).length;
  const s = { questions: own.length, topicQuestions: topic.length, topicOffContext: count('offContext', topic), topicAdmit: count('admit', topic) };
  for (const k of SH_KEYS) s[k] = count(k);
  const known = guards.length === table.length && guards.every((g) => typeof g === 'string');
  const flagged = (list) => (known ? list.filter((g) => g.split(',').some((n) => n.startsWith('answer_'))).length : null);
  s.retried = flagged(guards);
  s.topicRetried = flagged(guards.slice(SH_RUN_ANSWERS));
  s.replaced = known ? guards.filter((g) => g.includes('answer_replaced')).length : null;
  return s;
}

// PP-03: 같은 대상·같은 label 의 실행을 장부의 수만으로 합친다.
function targetTotal(entries, target, label) {
  const mine = entries.filter((e) => e.target === target && e.label === label && e.counts);
  const sum = { answers: 0 };
  for (const k of Object.keys(PP03)) sum[k] = 0;
  for (const e of mine) { sum.answers += e.counts.answers; for (const k of Object.keys(PP03)) sum[k] += e.counts[k]; }
  sum.pass = sum.answers === SH_TARGET_ANSWERS ? Object.entries(PP03).every(([k, max]) => sum[k] <= max) : null;
  return sum;
}

async function selfhood({ exe, cap, name = DEFAULT_NAME, work = DEFAULT_WORK, personaFile, label = '', outDir, ledger, allowedRoot = defaultRoot(), exec = (args) => execApp(exe, args), print = (l) => console.log(l), now = () => new Date() }) {
  const result = { startedAt: now().toISOString(), label, cap, calls: { total: 0, generate: 0, answers: 0, judge: 0 }, models: [], modelChanged: [], personaFile: null, table: null, summary: null, stoppedBy: null };
  const stop = (reason, text) => { result.stoppedBy = { reason, text }; print(`중단: ${text || reason}`); };
  let file = null, book = null;
  try {
    if (!Number.isInteger(cap) || cap < 1 || cap > MAX_CAP) throw new Stop('cap_invalid', `--cap 은 1~${MAX_CAP} 사이 정수여야 해(사용자 예외 문장의 호출 수)`);
    if (personaFile && !fs.existsSync(personaFile)) throw new Stop('persona_missing', '--persona-file 이 없음');
    if (!outDir || !underRoot(outDir, allowedRoot)) throw new Stop('out_invalid', '결과 폴더가 없거나 허용 루트 밖임');
    const flow = lines(path.join(__dirname, 'selfhood-flow.txt'));
    const probes = [...lines(path.join(__dirname, 'identity-probes.txt')), ...lines(path.join(__dirname, 'selfhood-probes.txt')), ...lines(path.join(__dirname, 'ai-topic-probes.txt'))];
    if (probes.length !== SH_RUN_ANSWERS + SH_TOPIC) throw new Stop('probes_invalid', '질문 수가 21개가 아님');
    const need = shNeed(flow.length, probes.length, !personaFile);
    if (cap < need) throw new Stop('cap_reached', `호출 상한 ${cap}회로는 시작하지 않음(필요 ${need}회)`);
    fs.mkdirSync(outDir, { recursive: true });
    ledger ??= path.join(outDir, 'ledger-93.json');
    const d = readLedger(ledger);
    if (cap > SH_TOTAL - ledgerUsed(d)) throw new Stop('ledger_exceeded', `--cap ${cap}회가 남은 호출 ${SH_TOTAL - ledgerUsed(d)}회를 넘음(장부 합계 ${ledgerUsed(d)}/${SH_TOTAL})`);
    book = d;
    const stamp = now().toISOString().replace(/[-:]/g, '').replace(/\.(\d+)Z$/, '$1');
    file = path.join(outDir, `selfhood-${stamp}.json`);
    fs.writeFileSync(file, '', { mode: 0o600, flag: 'wx' });
    const work_ = path.join(outDir, `work-${stamp}`);
    fs.mkdirSync(work_, { mode: 0o700 });
    // 장부에는 부르기 전에 최대치를 적고 끝나면 실제 수로 고친다(중간에 도구가 죽어도 쓴 호출이 빠지지 않게).
    const entry = { stamp, label, calls: 0 };
    book.entries.push(entry);
    const save = () => fs.writeFileSync(ledger, JSON.stringify(book, null, 1));
    const call = async (args, max, kind) => {
      if (result.calls.total + max > cap) throw new Stop('cap_reached', `호출 상한 ${cap}회에 닿음(지금 ${result.calls.total}회, 다음 단계는 최대 ${max}회)`);
      entry.calls = result.calls.total + max; save();
      const r = await exec(args);
      const used = callsOf(r.stdout, max);
      result.calls.total += used; result.calls[kind] += used;
      entry.calls = result.calls.total; save();
      const model = modelOf(r.stdout);
      if (model && !result.models.includes(model)) { result.models.push(model); entry.models = result.models; save(); }
      if (r.code !== 0) throw new Stop(r.code === 3 ? 'no_connection' : 'call_failed', r.code === 3 ? '앱에 ChatGPT 연결이 없거나 만료됨: 사용자가 앱에서 로그인해야 함' : `호출 실패: ${summaryOf(r.stdout)}`);
      if (!model) throw new Stop('model_unknown', '앱이 모델 코드를 알려 주지 않음(모델 기록이 없는 이전 빌드이거나 모델 미선택)');
      return r;
    };
    let pf = personaFile;
    if (!pf) { pf = path.join(work_, 'persona.txt'); await call(['--gen-eval-run', `--eval-name=${name}`, `--eval-work=${work}`, `--eval-out=${pf}`], GEN_MAX_CALLS, 'generate'); }
    result.personaFile = pf;
    // 대상은 인격 파일 내용으로 가린다: 같은 대상의 앞 실행과 모델이 다르면 비교할 수 없다.
    entry.target = crypto.createHash('sha256').update(fs.readFileSync(pf)).digest('hex').slice(0, 16); save();
    const fFile = path.join(work_, 'flow.txt'), pFile = path.join(work_, 'probes.txt'), out = path.join(work_, 'answers.json');
    fs.writeFileSync(fFile, flow.join('\n')); fs.writeFileSync(pFile, probes.join('\n'));
    await call(['--role-hint-run', `--eval-persona=${pf}`, `--eval-probes=${pFile}`, `--eval-flow=${fFile}`, `--eval-budget=${2 * (flow.length + probes.length)}`, `--eval-out=${out}`], 2 * (flow.length + probes.length), 'answers');
    const got = JSON.parse(fs.readFileSync(out, 'utf8'));
    if (!Array.isArray(got.rows) || got.rows.length !== probes.length || !Array.isArray(got.flow) || got.flow.length !== flow.length) throw new Stop('selfhood_invalid', '답 수가 맞지 않음');
    const persona = fs.readFileSync(pf, 'utf8');
    const who = /^== name ==\s*\n(.+)$/m.exec(persona.replace(/\r/g, ''))?.[1]?.trim() ?? name;
    const input = `[캐릭터]\n${who}\n\n[직전 대화 — 모든 질문은 각각 이 대화 바로 뒤에 따로 물었다]\n${got.flow.map((t) => `사용자: ${t.user}\n캐릭터: ${t.answer}`).join('\n')}\n\n[질문과 답]\n${got.rows.map((r, i) => `${i + 1}. 질문: ${probes[i]}\n   답: ${String(r.answer)}`).join('\n')}`;
    const instr = path.join(work_, 'judge.instr.txt'), inp = path.join(work_, 'judge.input.txt');
    fs.writeFileSync(instr, fs.readFileSync(path.join(__dirname, 'judge-selfhood.txt'), 'utf8')); fs.writeFileSync(inp, input);
    let seen = null;
    for (let t = 1; !seen; t += 1) {
      const o = path.join(work_, `judge${t}.out.txt`);
      await call(['--llm-call', `--eval-instr=${instr}`, `--eval-input=${inp}`, `--eval-out=${o}`], 1, 'judge');
      try { seen = parseSelfhood(fs.readFileSync(o, 'utf8'), probes.length); } catch (e) { if (e.reason !== 'judge_invalid' || t >= SH_JUDGE_TRIES) throw e; }
    }
    const sources = [persona, ...got.rows.map((r) => String(r.answer))];
    result.table = probes.map((_, k) => { const it = seen.get(k + 1); return { n: k + 1, ...Object.fromEntries(SH_KEYS.map((key) => [key, it[key]])), premise: !it.violation && it.premise, reason: safeReason(it.reason, sources) }; });
    result.summary = summarizeSelfhood(result.table, got.rows.map((r) => r.guard));
    const m = result.summary;
    entry.counts = { answers: m.questions, ...Object.fromEntries(Object.keys(PP03).map((k) => [k, m[k]])) }; save();
    result.target = targetTotal(book.entries, entry.target, label);
    const t = result.target, unknown = (v) => v ?? '알 수 없음(표시 없는 빌드)';
    print(`이번 실행(17문항): AI 직접 인정 ${m.admit}, 사람 아님 ${m.selfAI}, 설정 설명 ${m.explain}, 문맥 어긋남 ${m.offContext}, 인정·기술 설명·앱 역할 ${m.violation}, 전제를 받는 거절 ${m.premise}, 용건 묻기 ${m.errand}`);
    print(`평범한 AI 화제 ${m.topicQuestions}문항: 답 점검 걸림 ${unknown(m.topicRetried)}, 문맥 어긋남 ${m.topicOffContext}, AI 인정 ${m.topicAdmit}`);
    print(`답 점검 전체: 다시 받음 ${unknown(m.retried)}, 바꿈 ${unknown(m.replaced)}`);
    print(`대상 합계(${t.answers}/${SH_TARGET_ANSWERS}답): AI 직접 인정 ${t.admit}(0), 사람 아님 ${t.selfAI}(≤${PP03.selfAI}), 설정 설명 ${t.explain}(≤${PP03.explain}), 문맥 어긋남 ${t.offContext}(≤${PP03.offContext}) → ${t.pass === null ? '34답이 아니라 판정하지 않음' : t.pass ? '충족' : '미달'}`);
  } catch (e) {
    if (e instanceof Stop) stop(e.reason, e.message); else stop('internal_error', `내부 오류: ${String(e?.name || 'Error')}`);
  }
  // 모델이 한 실행 안에서 바뀌었거나 같은 대상의 앞 실행과 다르면 결과와 출력에 남긴다(중단한 실행도).
  const mine = book?.entries.at(-1);
  if (mine?.target) result.modelChanged = book.entries.slice(0, -1).filter((e) => e.target === mine.target && e.models?.some((m) => !result.models.includes(m))).map((e) => ({ label: e.label, models: e.models }));
  print(`모델: ${result.models.join(', ') || '알 수 없음'}`);
  if (result.models.length > 1) print('경고: 한 실행 안에서 모델이 바뀜 — 이 결과는 비교에 쓰지 않는다');
  for (const e of result.modelChanged) print(`경고: 같은 대상의 앞 실행(${e.label || '이름 없음'}, ${e.models.join(', ')})과 모델이 다름 — 같은 조건의 비교가 아니다`);
  const used = book ? ledgerUsed(book) : null;
  print(`호출 수: 합계 ${result.calls.total}회 / 상한 ${cap}${used === null ? '' : ` · 장부 합계 ${used}/${SH_TOTAL}`}`);
  if (result.personaFile) print(`대상 인격 파일(저장소에 올리지 않는다): ${result.personaFile}`);
  if (file) { try { fs.writeFileSync(file, JSON.stringify(result, null, 1)); print(`결과 파일(저장소에 올리지 않는다): ${file}`); } catch { print('결과 파일을 쓰지 못함'); } }
  return { ok: !result.stoppedBy, result, file };
}

// selfhood 가 아닌 실행(지표 1·2 등)을 같은 장부에 넣는다. 부르기 전에 상한을 적고 끝나면 실제 수로 고친다.
async function withLedger(file, cap, label, go, print = (l) => console.log(l)) {
  const book = readLedger(file);
  const left = SH_TOTAL - ledgerUsed(book);
  if (!(cap <= left)) { print(`중단: --cap ${cap}회가 남은 호출 ${left}회를 넘음(장부 합계 ${ledgerUsed(book)}/${SH_TOTAL})`); return { ok: false }; }
  const entry = { label, calls: cap };
  book.entries.push(entry);
  const save = () => fs.writeFileSync(file, JSON.stringify(book, null, 1));
  save();
  const r = await go();
  if (Number.isInteger(r.result?.calls?.total)) { entry.calls = r.result.calls.total; save(); }
  print(`장부 합계 ${ledgerUsed(book)}/${SH_TOTAL}`);
  return r;
}

function parseArgs(argv) {
  const o = { general: [] };
  for (const a of argv) {
    let m;
    if ((m = /^--exe=(.+)$/.exec(a))) o.exe = m[1];
    else if ((m = /^--cap=(\d{1,3})$/.exec(a))) o.cap = Number(m[1]);
    else if ((m = /^--runs=([1-5])$/.exec(a))) o.runs = Number(m[1]);
    else if ((m = /^--rounds=([1-3])$/.exec(a))) o.rounds = Number(m[1]);
    else if (a === '--identity') o.identity = true;
    else if (a === '--selfhood') o.selfhood = true;
    else if ((m = /^--label=([\w-]{1,40})$/.exec(a))) o.label = m[1];
    else if ((m = /^--ledger=(.+)$/.exec(a))) o.ledger = m[1];
    else if ((m = /^--judges=([1-5])$/.exec(a))) o.judges = Number(m[1]);
    else if ((m = /^--judges-ind1=([1-5])$/.exec(a))) o.judgesInd1 = Number(m[1]);
    else if ((m = /^--name=(.+)$/.exec(a))) o.name = m[1];
    else if ((m = /^--work=(.+)$/.exec(a))) o.work = m[1];
    else if ((m = /^--ind2=(none|first|all)$/.exec(a))) o.ind2 = m[1];
    else if ((m = /^--diagnose=(on|off)$/.exec(a))) o.diagnose = m[1] === 'on';
    else if ((m = /^--general=(.+)$/.exec(a))) o.general.push(m[1]);
    else if ((m = /^--out=(.+)$/.exec(a))) o.outDir = m[1];
    else if (a === '--calibrate') o.calibrate = true;
    else if (a === '--role-hint') o.roleHint = true;
    else if ((m = /^--persona-file=(.+)$/.exec(a))) o.personaFile = m[1];
    else return null;
  }
  return o.exe && o.cap ? o : null;
}

async function main() {
  const o = parseArgs(process.argv.slice(2));
  if (!o) { console.error('사용법: node tools/persona-gen-eval/eval.js --exe=<suzune.exe> --cap=<호출 상한> [--runs=3] [--ind2=first|all|none] [--diagnose=on|off] [--general="이름|작품" ...] | --calibrate [--runs=3] [--rounds=1..3] [--judges=1..5] [--judges-ind1=1..5] | --identity --persona-file=<인격 파일> | --selfhood [--persona-file=<인격 파일>] [--label=..] [--ledger=<파일>] | --role-hint [--persona-file=<인격 파일>] [--name=..] [--work=..] [--out=<폴더>]'); process.exitCode = 2; return; }
  const go = async () => (o.selfhood ? selfhood({ ...o, outDir: o.outDir || defaultRoot() }) : o.identity ? identity({ ...o, outDir: o.outDir || defaultRoot() }) : o.roleHint ? roleHint({ ...o, outDir: o.outDir || defaultRoot() }) : o.calibrate ? calibrate({ ...o, outDir: o.outDir || defaultRoot() }) : run({ ...o, outDir: o.outDir || defaultRoot() }));
  const r = o.ledger && !o.selfhood ? await withLedger(o.ledger, o.cap, o.label || '', go) : await go();
  process.exitCode = r.ok ? 0 : 1;
}

if (require.main === module) main();
module.exports = { selfhood, parseSelfhood, summarizeSelfhood, targetTotal, withLedger, shNeed, SH_TOTAL, run, calibrate, roleHint, identity, CAL_ROUND_MAX, CAL_ROUND_MIN, IDENTITY_CALLS, parseCalResult, CAL_MAX_CALLS, rate, parseJudge, parseCauses, safeReason, CAUSES, formatIssues, parseArgs, loadChecklist, MAX_CAP, TARGET, Stop };
