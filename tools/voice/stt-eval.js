#!/usr/bin/env node
// 받아쓰기 시험 묶음(Issue #126 VO-03·VO-04·VO-14). 공개 자료로 녹음을 만들어 앱과 같은 경로(suzune.exe --stt-file-run: 말 구간 감지·whisper.cpp·거르기)로 돌린다.
// - 문장 묶음: FLEURS 한국어 test(CC BY 4.0)에서 남녀 반반, 절반은 조용한 방, 절반은 DEMAND 생활 소음(CC BY 4.0)을 섞는다. 글자 오류율(CER)을 잰다.
// - 지어낸 문장: 무음·잡음만 있는 녹음이 보내지지 않는지 본다. 짧은 대답(응·네·아니)은 보내져야 한다.
// - 음성 부탁(VO-14): make-speech.ps1 로 만든 부탁 녹음에 방 소음·생활 소음을 붙여 --task-eval-run 입력을 만든다(모델 호출은 그 실행이 한다).
// 녹음과 결과는 --out 폴더(저장소 밖)에 둔다. 저장소에는 받는 방법과 해시만 남긴다.
// 사용: node tools/voice/stt-eval.js --exe build/suzune.exe --fleurs <wav 폴더> --tsv <test.tsv> --demand <DEMAND 폴더> --speech <make-speech 출력> --out <폴더> [--count 16]
'use strict';
const fs = require('fs');
const path = require('path');
const { spawnSync } = require('child_process');

const RATE = 16000;

function readWav(buf) {  // 16비트 정수 또는 32비트 실수 모노 → -1..1 실수 배열
  if (buf.toString('ascii', 0, 4) !== 'RIFF' || buf.toString('ascii', 8, 12) !== 'WAVE') throw new Error('WAV 가 아니야');
  let p = 12, fmt = null;
  while (p + 8 <= buf.length) {
    const id = buf.toString('ascii', p, p + 4), len = buf.readUInt32LE(p + 4);
    if (id === 'fmt ') fmt = { tag: buf.readUInt16LE(p + 8), ch: buf.readUInt16LE(p + 10), rate: buf.readUInt32LE(p + 12), bits: buf.readUInt16LE(p + 22) };
    if (id === 'data') {
      if (!fmt || fmt.ch !== 1 || fmt.rate !== RATE) throw new Error('16kHz 모노만 받아');
      const end = Math.min(buf.length, p + 8 + len), out = [];
      if (fmt.tag === 3 && fmt.bits === 32) for (let i = p + 8; i + 4 <= end; i += 4) out.push(buf.readFloatLE(i));
      else if (fmt.tag === 1 && fmt.bits === 16) for (let i = p + 8; i + 2 <= end; i += 2) out.push(buf.readInt16LE(i) / 32768);
      else throw new Error('16비트 정수나 32비트 실수만 받아');
      return Float32Array.from(out);
    }
    p += 8 + len + (len & 1);
  }
  throw new Error('소리 조각이 없어');
}

function wav16(samples) {
  const b = Buffer.alloc(44 + samples.length * 2);
  b.write('RIFF', 0); b.writeUInt32LE(36 + samples.length * 2, 4); b.write('WAVEfmt ', 8); b.writeUInt32LE(16, 16);
  b.writeUInt16LE(1, 20); b.writeUInt16LE(1, 22); b.writeUInt32LE(RATE, 24); b.writeUInt32LE(RATE * 2, 28); b.writeUInt16LE(2, 32); b.writeUInt16LE(16, 34);
  b.write('data', 36); b.writeUInt32LE(samples.length * 2, 40);
  samples.forEach((v, i) => b.writeInt16LE(Math.max(-32768, Math.min(32767, Math.round(v * 32767))), 44 + i * 2));
  return b;
}

const rms = (s) => Math.sqrt(s.reduce((a, v) => a + v * v, 0) / Math.max(1, s.length));

// 말소리에 소음을 SNR(dB)에 맞춰 섞는다. 소음은 필요한 만큼 앞에서부터 되풀이한다.
function mix(speech, noise, snrDb) {
  const gain = rms(speech) / (rms(noise) * Math.pow(10, snrDb / 20));
  return Float32Array.from(speech, (v, i) => v + noise[i % noise.length] * gain);
}

// 앞뒤에 방 소리(ms)를 붙인다. 말 구간 감지가 처음 소음을 재고, 말 뒤 조용함으로 끝을 안다.
function pad(speech, room, beforeMs, afterMs) {
  const a = Math.round(RATE * beforeMs / 1000), z = Math.round(RATE * afterMs / 1000), out = new Float32Array(a + speech.length + z);
  for (let i = 0; i < a; i++) out[i] = room[i % room.length];
  out.set(speech, a);
  for (let i = 0; i < z; i++) out[a + speech.length + i] = room[(a + i) % room.length];
  return out;
}

const normalize = (t) => String(t).normalize('NFC').toLowerCase().replace(/[\s.,!?~"'“”‘’()[\]{}:;·…\-]/g, '');

function cer(ref, hyp) {  // 글자 단위 편집 거리 / 정답 글자 수
  const a = [...normalize(ref)], b = [...normalize(hyp)];
  if (!a.length) return { edits: b.length, chars: 0 };
  let prev = Array.from({ length: b.length + 1 }, (_, j) => j);
  for (let i = 1; i <= a.length; i++) {
    const cur = [i];
    for (let j = 1; j <= b.length; j++) cur[j] = Math.min(prev[j] + 1, cur[j - 1] + 1, prev[j - 1] + (a[i - 1] === b[j - 1] ? 0 : 1));
    prev = cur;
  }
  return { edits: prev[b.length], chars: a.length };
}

// FLEURS test.tsv: 번호, 파일, 원문, 정규화 글, 음소, 표본 수, 성별
function pickFleurs(tsv, count) {
  const rows = tsv.split(/\r?\n/).map((l) => l.split('\t')).filter((c) => c.length >= 7)
    .map((c) => ({ file: c[1], text: c[3], samples: Number(c[5]), gender: c[6] }))
    .filter((r) => r.samples >= 3 * RATE && r.samples <= 10 * RATE && !/[0-9a-z]/i.test(r.text))  // 숫자·영문은 표기 차이로 오류율이 흔들려 뺀다
    .sort((x, y) => (x.file < y.file ? -1 : 1));
  const seen = new Set(), pick = [];
  for (const g of ['MALE', 'FEMALE']) for (const r of rows) {
    if (pick.filter((p) => p.gender === g).length >= count / 2) break;
    if (r.gender === g && !seen.has(r.file)) { seen.add(r.file); pick.push(r); }
  }
  return pick.sort((x, y) => (x.file < y.file ? -1 : 1));
}

function runClip(exe, wav) {
  const r = spawnSync(exe, ['--stt-file-run=' + wav], { encoding: 'utf8', timeout: 180000 });
  const line = (r.stdout || '').trim().split(/\r?\n/).pop() || '{}';
  try { return JSON.parse(line); } catch { return { ok: false, why: '결과를 읽지 못함', text: '' }; }
}

function main(argv) {
  const arg = (k, d) => { const i = argv.indexOf('--' + k); return i >= 0 ? argv[i + 1] : d; };
  const out = path.resolve(arg('out')), exe = path.resolve(arg('exe')), count = Number(arg('count', 16));
  const clips = path.join(out, 'clips'); fs.mkdirSync(clips, { recursive: true });
  const demand = arg('demand'), noise = {
    living: readWav(fs.readFileSync(path.join(demand, 'DLIVING', 'ch01.wav'))).slice(0, RATE * 30),
    kitchen: readWav(fs.readFileSync(path.join(demand, 'DKITCHEN', 'ch01.wav'))).slice(0, RATE * 30),
  };
  const quietRoom = noise.living.map((v) => v * 0.1);  // 조용한 방: 거실 소음을 20dB 낮춘 것
  const save = (name, s) => { const p = path.join(clips, name + '.wav'); fs.writeFileSync(p, wav16(s)); return p; };
  const results = { sentences: [], negatives: [], shorts: [], requests: [] };

  // 문장 묶음(VO-03 A 몫)
  pickFleurs(fs.readFileSync(arg('tsv'), 'utf8'), count).forEach((r, i) => {
    const speech = readWav(fs.readFileSync(path.join(arg('fleurs'), r.file)));
    const kind = i % 2 === 0 ? 'quiet' : i % 4 === 1 ? 'living' : 'kitchen';
    const room = kind === 'quiet' ? quietRoom : noise[kind];
    const body = kind === 'quiet' ? Float32Array.from(speech, (v, k) => v + quietRoom[k % quietRoom.length]) : mix(speech, noise[kind], 10);
    const name = 'ab-' + String(i + 1).padStart(2, '0');
    const gain = kind === 'quiet' ? 1 : rms(speech) / (rms(room) * Math.pow(10, 0.5));  // 앞뒤 방 소리도 말 사이의 소음과 같은 크기(SNR 10dB)
    const got = runClip(exe, save(name, pad(body, kind === 'quiet' ? quietRoom : room.map((v) => v * gain), 500, 1200)));
    const e = cer(r.text, got.text || '');
    results.sentences.push({ name, gender: r.gender, kind, chars: e.chars, edits: e.edits, cer: e.chars ? e.edits / e.chars : 1, ms: got.transcribeMs, ok: !!got.ok, ref: r.text, hyp: got.text || '', why: got.why || '' });
  });

  // 지어낸 문장(VO-04): 말이 없는 녹음은 보내지 않아야 한다
  const negs = { silence: new Float32Array(RATE * 6), 'quiet-room': quietRoom.slice(0, RATE * 6), living: noise.living.slice(0, RATE * 6), 'living-loud': noise.living.slice(0, RATE * 6).map((v) => v * 6),
                 kitchen: noise.kitchen.slice(RATE * 5, RATE * 11), 'kitchen-loud': noise.kitchen.slice(RATE * 5, RATE * 11).map((v) => v * 4), 'kitchen-2': noise.kitchen.slice(RATE * 15, RATE * 21).map((v) => v * 3) };
  for (const [k, s] of Object.entries(negs)) { const got = runClip(exe, save('neg-' + k, s)); results.negatives.push({ name: k, sent: !!got.ok, modelCalled: !!got.modelCalled, text: got.text || '', why: got.why || '' }); }

  // 짧은 대답(확인 질문)과 음성 부탁(VO-14)
  const speechDir = arg('speech'); const lines = [];
  if (speechDir && fs.existsSync(speechDir)) for (const f of fs.readdirSync(speechDir).filter((x) => x.endsWith('.wav')).sort()) {
    const s = readWav(fs.readFileSync(path.join(speechDir, f))), base = f.replace(/\.wav$/, '');
    if (base.startsWith('short-')) for (const kind of ['quiet', 'kitchen']) {
      const body = kind === 'quiet' ? s : mix(s, noise.kitchen, 15);
      const got = runClip(exe, save(base + '-' + kind, pad(body, quietRoom, 500, 1200)));
      results.shorts.push({ name: base, kind, sent: !!got.ok, text: got.text || '', why: got.why || '' });
    }
    if (base.startsWith('req-')) {
      const n = Number(base.slice(4)), kind = n % 3 === 0 ? 'kitchen' : n % 3 === 1 ? 'quiet' : 'living';  // 3분의 2에 생활 소음(받아쓰기 흔들림)
      const p = save(base, pad(kind === 'quiet' ? s : mix(s, noise[kind], 12), quietRoom, 500, 1200));
      lines.push((kind === 'quiet' ? '음성' : '음성-소음') + '\t' + p);
    }
  }
  if (lines.length) fs.writeFileSync(path.join(out, 'task-input.tsv'), lines.join('\n') + '\n');

  fs.writeFileSync(path.join(out, 'results.json'), JSON.stringify(results, null, 1));
  fs.writeFileSync(path.join(out, 'results.md'), report(results));
  process.stdout.write(report(results, true));
}

function report(r, numbersOnly = false) {
  const pct = (v) => (v * 100).toFixed(1) + '%';
  const sum = (rows) => { const c = rows.reduce((a, x) => a + x.chars, 0), e = rows.reduce((a, x) => a + x.edits, 0); return c ? e / c : 0; };
  let s = '| 녹음 | 성별 | 조건 | 정답 글자 | 오류 | CER | 받아쓰기 ms |\n|---|---|---|---|---|---|---|\n';
  for (const x of r.sentences) s += `| ${x.name} | ${x.gender === 'MALE' ? '남' : '여'} | ${x.kind === 'quiet' ? '조용한 방' : x.kind === 'living' ? '거실 소음 10dB' : '부엌 소음 10dB'} | ${x.chars} | ${x.edits} | ${pct(x.cer)} | ${x.ms} |\n`;
  s += `\n전체 CER ${pct(sum(r.sentences))} (${r.sentences.length}문장)` +
       ` · 조용한 방 ${pct(sum(r.sentences.filter((x) => x.kind === 'quiet')))} · 생활 소음 ${pct(sum(r.sentences.filter((x) => x.kind !== 'quiet')))}` +
       ` · 남 ${pct(sum(r.sentences.filter((x) => x.gender === 'MALE')))} · 여 ${pct(sum(r.sentences.filter((x) => x.gender === 'FEMALE')))}\n`;
  s += '\n| 말 없는 녹음 | 보냄 | 모델 호출 |\n|---|---|---|\n' + r.negatives.map((x) => `| ${x.name} | ${x.sent ? '예(실패)' : '아니오'} | ${x.modelCalled ? '예' : '아니오'} |`).join('\n') + '\n';
  if (r.shorts.length) s += '\n| 짧은 대답 | 조건 | 보냄 |' + (numbersOnly ? '' : ' 받아쓴 글 |') + '\n|---|---|---|' + (numbersOnly ? '' : '---|') + '\n' +
    r.shorts.map((x) => `| ${x.name} | ${x.kind === 'quiet' ? '조용한 방' : '부엌 소음 15dB'} | ${x.sent ? '예' : '아니오(실패)'} |` + (numbersOnly ? '' : ` ${x.text} |`)).join('\n') + '\n';
  if (!numbersOnly) s += '\n## 문장별 글\n' + r.sentences.map((x) => `- ${x.name} 정답: ${x.ref}\n  받아씀: ${x.hyp}${x.why ? ' (' + x.why + ')' : ''}`).join('\n') + '\n';
  return s;
}

module.exports = { readWav, wav16, mix, pad, cer, normalize, pickFleurs };
if (require.main === module) main(process.argv.slice(2));
