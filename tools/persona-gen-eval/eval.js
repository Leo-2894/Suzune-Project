// 기초 인격 생성 평가 도구(Issue #83, 개발용·제품 밖). 앱에 저장된 ChatGPT 연결을 앱 실행 파일의 개발용 모드(--gen-eval-run, --llm-call)로 쓴다.
// 토큰 파일(chatgpt.dat)은 이 도구가 읽지 않는다. 호출 수는 도구가 세고 --cap 을 넘기 전에 멈춘다. 첫 실패에서 멈춘다(재시도 없음).
// 결과(항목별 판정과 한 줄 근거, 호출 수)는 저장소 밖 폴더에만 쓰고, 인격 파일 원문·답 원문은 콘솔과 GitHub 에 내지 않는다.
// 실행 방법과 읽는 법: docs/operations/persona-generation.md
'use strict';
const fs = require('node:fs');
const os = require('node:os');
const path = require('node:path');
const { execFile } = require('node:child_process');

const REPO = path.resolve(__dirname, '..', '..');
const MAX_CAP = 120;          // 어떤 --cap 도 이 값을 넘지 못한다(Issue #85 사용자 규칙 11 예외의 상한과 같다)
const GEN_MAX_CALLS = 6;      // 생성 한 번의 최대 호출 수(앱 kMaxCalls 와 같다)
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

function parseJudge(text, count, withGeneric, sources = []) {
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
    for (const it of Array.isArray(data.generic) ? data.generic : []) if (Number.isInteger(it?.n) && it.n >= 1 && it.n <= 10 && typeof it.generic === 'boolean' && !g.has(it.n)) g.set(it.n, { generic: it.generic, reason: safeReason(it.reason, sources) });
    if (g.size !== 10) throw new Stop('judge_invalid', '일반 AI 같음 판정이 10개가 아님');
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
const summaryOf = (stdout) => stdout.split('\n')[0].slice(0, 200);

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

function parseArgs(argv) {
  const o = { general: [] };
  for (const a of argv) {
    let m;
    if ((m = /^--exe=(.+)$/.exec(a))) o.exe = m[1];
    else if ((m = /^--cap=(\d{1,3})$/.exec(a))) o.cap = Number(m[1]);
    else if ((m = /^--runs=([1-5])$/.exec(a))) o.runs = Number(m[1]);
    else if ((m = /^--name=(.+)$/.exec(a))) o.name = m[1];
    else if ((m = /^--work=(.+)$/.exec(a))) o.work = m[1];
    else if ((m = /^--ind2=(none|first|all)$/.exec(a))) o.ind2 = m[1];
    else if ((m = /^--diagnose=(on|off)$/.exec(a))) o.diagnose = m[1] === 'on';
    else if ((m = /^--general=(.+)$/.exec(a))) o.general.push(m[1]);
    else if ((m = /^--out=(.+)$/.exec(a))) o.outDir = m[1];
    else return null;
  }
  return o.exe && o.cap ? o : null;
}

async function main() {
  const o = parseArgs(process.argv.slice(2));
  if (!o) { console.error('사용법: node tools/persona-gen-eval/eval.js --exe=<suzune.exe> --cap=<호출 상한> [--runs=3] [--ind2=first|all|none] [--diagnose=on|off] [--general="이름|작품" ...] [--name=..] [--work=..] [--out=<폴더>]'); process.exitCode = 2; return; }
  const r = await run({ ...o, outDir: o.outDir || defaultRoot() });
  process.exitCode = r.ok ? 0 : 1;
}

if (require.main === module) main();
module.exports = { run, rate, parseJudge, parseCauses, safeReason, CAUSES, formatIssues, parseArgs, loadChecklist, MAX_CAP, TARGET, Stop };
