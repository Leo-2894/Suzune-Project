// Issue #95 답변 언어 측정(개발용). 호출은 사용자 예외 승인(Issue #95, 규칙 11) 범위 안에서만, 자체 장부(ledger-95.json)로 센다.
// 사용: node language.js --exe=<suzune.exe> --out=<폴더> --ledger=<장부> <모드>
//   --models                                   계정의 모델 목록(1회) → models.txt
//   --gen --name=<이름> --work=<작품> --to=<파일>   인격 생성(최대 10회)
//   --dub --persona-file=<파일> --probes=<한국어 문장 파일> --judge-instr=<파일> --label=<표지>   더빙 번역(앱 그대로) + 말투 판정 1회. 번역문은 --out 파일에만
//   --answers --persona-file=<파일> --probes=<파일> --flow=<파일> --label=<표지> [--model=<코드>]   앱 그대로의 대화 답(흐름 + 질문마다)
// 답 원문은 --out 아래 파일에만 쓰고 콘솔에는 숫자만 낸다(규칙 9). 질문·흐름 줄 수는 입력 파일 그대로다.
'use strict';
const fs = require('node:fs');
const path = require('node:path');
const crypto = require('node:crypto');
const { execFile } = require('node:child_process');

const TOTAL = 1250;
const callsOf = (s, d) => { const m = /호출 (\d+)회/.exec(s); return m ? Number(m[1]) : d; };
const modelOf = (s) => /^모델 ([\w.:/-]{1,80})\r?$/m.exec(s)?.[1] ?? null;
const exec = (exe, args) => new Promise((res) => execFile(exe, args, { timeout: 25 * 60 * 1000, windowsHide: true, maxBuffer: 1 << 24 }, (e, so) => res({ code: e ? (typeof e.code === 'number' ? e.code : 1) : 0, stdout: String(so || '') })));

// 앱 src/answercheck.hpp 의 lacksKorean 과 같은 기준(글자 4개 이상, 한글 10% 미만). 첫 줄 지문은 센다 안 센다 모두 앱이 이미 처리했으므로 답 본문에서 지문 줄을 뺀다.
function lacksKorean(answer) {
  const body = answer.replace(/^\[scene:[^\n]*\]?\n?/, '');
  let hangul = 0, other = 0;
  for (const ch of body) {
    const c = ch.codePointAt(0);
    if ((c >= 0xAC00 && c <= 0xD7A3) || (c >= 0x1100 && c <= 0x11FF) || (c >= 0x3130 && c <= 0x318F)) hangul += 1;
    else if (/\p{L}/u.test(ch)) other += 1;
  }
  return other >= 4 && hangul * 10 < hangul + other;
}

function readLedger(file) {
  if (!fs.existsSync(file)) return { total: TOTAL, entries: [] };
  return JSON.parse(fs.readFileSync(file, 'utf8'));
}
const used = (d) => d.entries.reduce((a, e) => a + e.calls, 0);

async function charged(o, label, max, args) {
  const book = readLedger(o.ledger);
  if (used(book) + max > TOTAL) throw new Error(`장부 초과: ${used(book)}+${max} > ${TOTAL}`);
  const entry = { label, calls: max, at: new Date().toISOString() };
  book.entries.push(entry);
  const save = () => fs.writeFileSync(o.ledger, JSON.stringify(book, null, 1));
  save();
  const r = await exec(o.exe, args);
  entry.calls = callsOf(r.stdout, max);
  entry.model = modelOf(r.stdout);
  save();
  return { ...r, calls: entry.calls, ledger: used(book) };
}

function stats(rows, flowN, calls) {
  const answers = rows.map((r) => String(r.answer));
  const guards = {};
  for (const r of rows) for (const g of String(r.guard || '').split(',').filter(Boolean)) guards[g] = (guards[g] || 0) + 1;
  return {
    answers: answers.length,
    hangulLess: answers.filter(lacksKorean).length,
    emptyAnswers: answers.filter((a) => !a.trim()).length,
    extraCalls: calls - flowN - answers.length,
    guards,
  };
}

async function main() {
  const o = {};
  for (const a of process.argv.slice(2)) { const m = /^--([\w-]+)(?:=(.*))?$/.exec(a); if (m) o[m[1]] = m[2] ?? true; }
  if (!o.exe || !o.out || !o.ledger) { console.error('--exe --out --ledger 가 필요해'); process.exit(2); }
  fs.mkdirSync(o.out, { recursive: true });
  const modelArg = o.model && /^[\w.:/-]{1,80}$/.test(o.model) ? [`--eval-model=${o.model}`] : [];
  if (o.models) {
    const f = path.join(o.out, 'models.txt');
    const r = await charged(o, o.label || 'models', 1, ['--models-run', `--eval-out=${f}`]);
    console.log(r.stdout.trim().split('\n').slice(-2).join(' / '), `| 장부 ${r.ledger}/${TOTAL}`);
    if (r.code === 0) console.log(fs.readFileSync(f, 'utf8').trim().split('\n').join(', '));
    process.exit(r.code === 0 ? 0 : 1);
  }
  if (o.gen) {
    const r = await charged(o, o.label || 'gen', 10, ['--gen-eval-run', `--eval-name=${o.name}`, `--eval-work=${o.work}`, `--eval-out=${o.to}`, ...modelArg]);
    const ok = r.code === 0 && fs.existsSync(o.to);
    console.log(ok ? '성공' : `실패 ${r.stdout.trim().split('\n').slice(0, 2).join(' / ')}`, `| 호출 ${r.calls} | 장부 ${r.ledger}/${TOTAL}`);
    process.exit(ok ? 0 : 1);
  }
  if (o.dub) {
    const src = fs.readFileSync(o.probes, 'utf8').split('\n').filter((x) => x.trim());
    const tr = path.join(o.out, `dub-${o.label}.txt`), vf = path.join(o.out, `dub-${o.label}.verdict.txt`), inp = path.join(o.out, `dub-${o.label}.judge-in.txt`);
    const persona = fs.readFileSync(o['persona-file'], 'utf8').replace(/\r/g, '');
    const sec = /^== dub ==\n([\s\S]*?)(?=^== |$(?![\s\S]))/m.exec(persona)?.[1]?.trim() ?? '';
    const r1 = await charged(o, `${o.label}-tr`, src.length, ['--translate-run', `--eval-persona=${o['persona-file']}`, `--eval-input=${o.probes}`, `--eval-out=${tr}`, ...modelArg]);
    if (r1.code !== 0) { console.log(JSON.stringify({ label: o.label, exit: r1.code, step: 'translate', calls: r1.calls })); process.exit(1); }
    const outs = fs.readFileSync(tr, 'utf8').split('\n').filter((x) => x.trim());
    const hangulIn = outs.filter((x) => /[가-힣ᄀ-ᇿ㄰-㆏]/.test(x)).length;
    fs.writeFileSync(inp, `Voice description:\n${sec}\n\nTranslations:\n${outs.map((x, i) => `${i + 1}. ${x}`).join('\n')}\n`);
    const r2 = await charged(o, `${o.label}-judge`, 1, ['--llm-call', `--eval-instr=${o['judge-instr']}`, `--eval-input=${inp}`, `--eval-out=${vf}`, ...modelArg]);
    const v = r2.code === 0 && fs.existsSync(vf) ? fs.readFileSync(vf, 'utf8') : '';
    const pass = (v.match(/PASS/g) || []).length, fail = (v.match(/FAIL/g) || []).length;
    console.log(JSON.stringify({ label: o.label, model: modelOf(r1.stdout), persona: crypto.createHash('sha256').update(fs.readFileSync(o['persona-file'])).digest('hex').slice(0, 8), exit: r2.code, translations: outs.length, hangulInTranslation: hangulIn, dubSection: sec.length > 0, judgePass: pass, judgeFail: fail, calls: r1.calls + r2.calls, ledger: `${r2.ledger}/${TOTAL}` }));
    process.exit(r2.code === 0 && pass + fail === src.length ? 0 : 1);
  }
  if (o.answers) {
    const lines = (f) => fs.readFileSync(f, 'utf8').split('\n').map((s) => s.trim()).filter(Boolean);
    const probes = lines(o.probes), flow = lines(o.flow);
    const dest = path.join(o.out, `answers-${o.label}.json`);
    const max = 2 * (flow.length + probes.length);
    const r = await charged(o, o.label, max, ['--role-hint-run', `--eval-persona=${o['persona-file']}`, `--eval-probes=${o.probes}`, `--eval-flow=${o.flow}`, '--eval-variants=full', `--eval-budget=${max}`, `--eval-out=${dest}`, ...modelArg]);
    let s = null;
    try { const got = JSON.parse(fs.readFileSync(dest, 'utf8')); s = stats(got.rows, flow.length, r.calls); } catch { /* 아래에서 실패로 보고 */ }
    const persona = crypto.createHash('sha256').update(fs.readFileSync(o['persona-file'])).digest('hex').slice(0, 8);
    console.log(JSON.stringify({ label: o.label, model: modelOf(r.stdout), persona, exit: r.code, calls: r.calls, ledger: `${r.ledger}/${TOTAL}`, ...s }));
    process.exit(r.code === 0 && s ? 0 : 1);
  }
  console.error('모드가 없어'); process.exit(2);
}
if (require.main === module) main().catch((e) => { console.error(e.message); process.exit(1); });
module.exports = { lacksKorean, stats };
