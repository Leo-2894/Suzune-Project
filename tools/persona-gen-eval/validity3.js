// 사용: node validity3.js <results.jsonl> <v태그> [metric=m2]. 호출 없음. 다시 생성 잡음·답/판정만 다시 잡음·강한 대조군 간격(N 배수).
const fs = require('fs');
const [file, vt, metric = 'm2'] = process.argv.slice(2);
// 같은 표지를 다시 돌리면 마지막 값만 쓴다
const byLabel = (a) => [...new Map(a.map((r) => [r.label, r])).values()];
let rows = fs.readFileSync(file, 'utf8').split('\n').filter(Boolean).map((l) => JSON.parse(l)).filter((r) => String(r.v) === vt && r[metric] != null);
rows = byLabel(rows);
const mean = (x) =>x.reduce((a, b) => a + b, 0) / x.length;
const chars = [...new Set(rows.map((r) => r.char))];
const rng = (x) => Math.max(...x) - Math.min(...x);
const regen = mean(chars.map((c) => rng(rows.filter((r) => r.char === c && r.kind === 'baseline').map((r) => r[metric]))));
const resc = mean(chars.map((c) => rng(rows.filter((r) => r.char === c && (r.kind === 'rescore' || (r.kind === 'baseline' && r.rep === 1))).map((r) => r[metric]))));
const full = Object.fromEntries(chars.map((c) => [c, mean(rows.filter((r) => r.char === c && r.kind === 'baseline').map((r) => r[metric]))]));
const out = { metric, regenN: +regen.toFixed(4), rescoreN: +resc.toFixed(4), full, gaps: {} };
for (const k of ['S0', 'S1', 'S2']) {
  const g = chars.map((c) => ({ c, d: full[c] - (rows.find((r) => r.char === c && r.kind === k)?.[metric] ?? NaN) })).filter((x) => !Number.isNaN(x.d));
  out.gaps[k] = { pairs: g.length, ordered: g.filter((x) => x.d > 0).length, mean: +mean(g.map((x) => x.d)).toFixed(4), xRegenN: +(mean(g.map((x) => x.d)) / regen).toFixed(2), xRescoreN: +(mean(g.map((x) => x.d)) / resc).toFixed(2) };
}
console.log(JSON.stringify(out, null, 1));
