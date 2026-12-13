#!/usr/bin/env node
// 받아쓰기 시험 묶음(Issue #126 VO-03·VO-04·VO-14). 공개 자료로 녹음을 만들어 앱과 같은 경로(suzune.exe --stt-file-run: 말 구간 감지·whisper.cpp·거르기)로 돌린다.
// - 문장 묶음: FLEURS 한국어 test(CC BY 4.0)에서 남녀 반반, 절반은 조용한 방, 절반은 DEMAND 생활 소음(CC BY 4.0)을 섞는다. 글자 오류율(CER)을 잰다.
// - 지어낸 문장: 무음·잡음만 있는 녹음이 보내지지 않는지 본다. 짧은 대답(응·네·아니)은 보내져야 한다.
// - 음성 부탁(VO-14): make-speech.ps1 로 만든 부탁 녹음에 방 소음·생활 소음을 붙여 --task-eval-run 입력을 만든다(모델 호출은 그 실행이 한다).
// 녹음과 결과는 --out 폴더(저장소 밖)에 둔다. 저장소에는 받는 방법과 해시만 남긴다.
// 사용: node tools/voice/stt-eval.js --exe build/suzune.exe --fleurs <wav 폴더> --tsv <test.tsv> --demand <DEMAND 폴더> --speech <make-speech 출력> --out <폴더> [--count 16]
//       [--esc50 <esc50.csv 와 audio/ 가 든 폴더> --esc-folds 3,4,5 --esc-per 8]
'use strict';
const fs = require('fs');
const path = require('path');
const { spawnSync } = require('child_process');

const RATE = 16000;

function readWav(buf, anyRate = false) {  // 16비트 정수 또는 32비트 실수 모노 → -1..1 실수 배열. anyRate 면 16kHz 로 바꾼다
  if (buf.toString('ascii', 0, 4) !== 'RIFF' || buf.toString('ascii', 8, 12) !== 'WAVE') throw new Error('WAV 가 아니야');
  let p = 12, fmt = null;
  while (p + 8 <= buf.length) {
    const id = buf.toString('ascii', p, p + 4), len = buf.readUInt32LE(p + 4);
    if (id === 'fmt ') fmt = { tag: buf.readUInt16LE(p + 8), ch: buf.readUInt16LE(p + 10), rate: buf.readUInt32LE(p + 12), bits: buf.readUInt16LE(p + 22) };
    if (id === 'data') {
      if (!fmt || fmt.ch !== 1 || (fmt.rate !== RATE && !anyRate)) throw new Error('16kHz 모노만 받아');
      const end = Math.min(buf.length, p + 8 + len), out = [];
      if (fmt.tag === 3 && fmt.bits === 32) for (let i = p + 8; i + 4 <= end; i += 4) out.push(buf.readFloatLE(i));
      else if (fmt.tag === 1 && fmt.bits === 16) for (let i = p + 8; i + 2 <= end; i += 2) out.push(buf.readInt16LE(i) / 32768);
      else throw new Error('16비트 정수나 32비트 실수만 받아');
      return fmt.rate === RATE ? Float32Array.from(out) : resample(out, fmt.rate);
    }
    p += 8 + len + (len & 1);
  }
  throw new Error('소리 조각이 없어');
}

// 16kHz 로 바꾼다: 한 표본마다 7.2kHz 아래만 남기는 Hann 창 sinc(양쪽 16 출력 표본 폭)
function resample(x, from) {
  const ratio = from / RATE, fc = 0.45 / ratio, w = Math.ceil(16 * ratio), out = new Float32Array(Math.floor(x.length / ratio));
  for (let n = 0; n < out.length; n++) {
    const t = n * ratio, c = Math.floor(t); let s = 0;
    for (let k = Math.max(0, c - w); k <= Math.min(x.length - 1, c + w); k++) {
      const u = t - k, h = u === 0 ? 2 * fc : Math.sin(2 * Math.PI * fc * u) / (Math.PI * u);
      s += x[k] * h * (0.5 + 0.5 * Math.cos(Math.PI * u / (w + 1)));
    }
    out[n] = s;
  }
  return out;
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

// 갑자기 나는 생활 소리(R1-1). 조용한 방에서 누른 뒤 나는 소리라 방 소음 재기에 들어가지 않는다. 같은 씨앗이면 같은 소리다.
function rng(seed) { let s = seed; return () => { s = (s * 1103515245 + 12345) % 2147483648; return s / 2147483648; }; }
const gauss = (r) => { let u = 0; for (let i = 0; i < 6; i++) u += r(); return (u - 3) * 1.41; };
const ms = (v) => Math.round(RATE * v / 1000);
function door(len, r) {  // 문 닫는 소리 두 번: 50ms 만에 잦아드는 넓은 띠 잡음과 낮은 울림
  const o = new Float32Array(ms(len));
  for (const h of [ms(300), ms(1800 + r() * 2000)]) for (let i = 0; i < ms(400) && h + i < o.length; i++) { const t = i / RATE; o[h + i] += 0.25 * Math.exp(-t / 0.05) * gauss(r) + 0.18 * Math.exp(-t / 0.12) * Math.sin(2 * Math.PI * 90 * t); }
  return o;
}
function typing(len, r) {  // 빠른 타자: 15ms 딸깍이 40~90ms 간격
  const o = new Float32Array(ms(len));
  for (let at = ms(100); at < o.length; at += ms(55 + r() * 50)) for (let i = 0; i < ms(15) && at + i < o.length; i++) o[at + i] += 0.27 * Math.exp(-i / 60) * gauss(r);
  return o;
}
function chewing(len, r) {  // 씹는 소리: 60~120ms 거친 잡음 덩어리가 0.5초쯤마다
  const o = new Float32Array(ms(len)); let prev = 0;
  for (let at = ms(200); at < o.length; at += ms(400 + r() * 200)) { const n = ms(60 + r() * 60); for (let i = 0; i < n && at + i < o.length; i++) { prev = 0.6 * prev + gauss(r); o[at + i] += 0.08 * Math.sin(Math.PI * i / n) * prev; } }
  return o;
}
const atLevel = (s, rms16) => { const k = rms16 / 32768 / (rms(s.filter((v) => v)) || 1); return Float32Array.from(s, (v) => v * k); };  // 소리 난 부분의 RMS(16비트 값)
const join = (...parts) => { const o = new Float32Array(parts.reduce((a, p) => a + p.length, 0)); let k = 0; for (const p of parts) { o.set(p, k); k += p.length; } return o; };
const under = (s, room) => Float32Array.from(s, (v, i) => v + room[i % room.length]);
// 조용한 방 0.6초 뒤 8초 동안 나는 소리. 부엌 소리는 DEMAND DKITCHEN 의 그릇·수저 소리 구간. 거실(DLIVING)은 사람 목소리가 섞인 구간이 있어 뺀다
function burstNegatives(kitchen, quietRoom) {
  const out = {}, r = rng(11);
  const sounds = { door: door(8000, r), typing: typing(8000, r), chewing: chewing(8000, r) };
  for (let k = 0; k < 4; k++) sounds['kitchen' + k] = kitchen.slice(ms(20000 + k * 40000), ms(28000 + k * 40000));
  for (const [name, s] of Object.entries(sounds)) for (const level of [300, 1000]) out[`quiet-then-${name}-${level}`] = under(join(new Float32Array(ms(600)), atLevel(s, level)), quietRoom);
  return out;
}
// 그 소리 뒤에 이어 한 말: 조용 0.6초 → 문·타자 1.5초(RMS 1000) → 말 → 조용 1.5초
function afterBurst(speech, kind, quietRoom) {
  const r = rng(kind === 'door' ? 21 : 22), s = kind === 'door' ? door(1700, r).slice(0, ms(1500)) : typing(1500, r);
  return under(join(new Float32Array(ms(600)), atLevel(s, 1000), speech, new Float32Array(ms(1500))), quietRoom);
}

// 실제로 녹음된 생활 소리(ESC-50, CC BY-NC 3.0, 시험에만 쓴다). 문틀·걸쇠·키의 울림이 있어 합성 소리로는 재현되지 않았다(R2 판정).
// 앞뒤의 디지털 무음(0)을 떼고, 소리 난 부분만 돌려준다. folds 로 조정용(1·2)과 확인용(3~5)을 나눈다
const ESC_KINDS = ['door_wood_knock', 'door_wood_creaks', 'keyboard_typing', 'mouse_click'];
function escSounds(csv, dir, folds, perKind = Infinity) {
  const rows = csv.split(/\r?\n/).slice(1).map((l) => l.split(',')).filter((c) => ESC_KINDS.includes(c[3]) && folds.includes(Number(c[1])))
    .sort((a, b) => (a[0] < b[0] ? -1 : 1));
  const out = [];
  for (const kind of ESC_KINDS) for (const c of rows.filter((r) => r[3] === kind).slice(0, perKind)) {
    const file = path.join(dir, c[0]);
    if (!fs.existsSync(file)) continue;
    const s = readWav(fs.readFileSync(file), true);
    let a = 0, z = s.length; while (a < z && Math.abs(s[a]) < 3e-4) a++; while (z > a && Math.abs(s[z - 1]) < 3e-4) z--;
    if (z - a >= ms(100)) out.push({ name: c[0].replace(/\.wav$/, ''), kind, fold: Number(c[1]), s: s.slice(a, z) });
  }
  return out;
}
// 조용 0.6초 → 실제 소리(최대 2초) → 쉼 → 말 → 조용 1.5초. 쉼이 끝을 알리는 0.9초보다 길면 "소리를 버리고 계속 듣는" 길을 탄다
// 말이 실제로 끝나는 때(ms): 마지막으로 가장 큰 30ms 조각의 10% 넘는 조각의 끝. FLEURS 파일은 끝에 조용한 꼬리가 있어 파일 길이로 재면 안 된다
function lastLoudMs(s) {
  const f = ms(30), r = [];
  for (let i = 0; i + f <= s.length; i += f) r.push(rms(s.subarray(i, i + f)));
  const top = Math.max(0, ...r);
  for (let k = r.length - 1; k >= 0; k--) if (r[k] >= top * 0.1) return (k + 1) * 30;
  return 0;
}

function soundPauseSpeech(sound, level, pauseMs, speech, quietRoom) {
  return under(join(new Float32Array(ms(600)), atLevel(sound.slice(0, ms(2000)), level), new Float32Array(ms(pauseMs)), speech, new Float32Array(ms(1500))), quietRoom);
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
  const results = { sentences: [], negatives: [], shorts: [], afterNoise: [], requests: [] };

  // 문장 묶음(VO-03 A 몫)
  const picked = pickFleurs(fs.readFileSync(arg('tsv'), 'utf8'), count);
  picked.forEach((r, i) => {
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
                 kitchen: noise.kitchen.slice(RATE * 5, RATE * 11), 'kitchen-loud': noise.kitchen.slice(RATE * 5, RATE * 11).map((v) => v * 4), 'kitchen-2': noise.kitchen.slice(RATE * 15, RATE * 21).map((v) => v * 3),
                 ...burstNegatives(noise.kitchen, quietRoom) };
  for (const [k, s] of Object.entries(negs)) { const got = runClip(exe, save('neg-' + k, s)); results.negatives.push({ name: k, sent: !!got.ok, modelCalled: !!got.modelCalled, text: got.text || '', why: got.why || '' }); }

  // 갑자기 난 소리 뒤에 이어 한 말은 받아써 보내야 한다(R1-1). 남녀 한 문장씩 × 문·타자
  for (const r of [picked.find((p) => p.gender === 'MALE'), picked.find((p) => p.gender === 'FEMALE')].filter(Boolean)) for (const kind of ['door', 'typing']) {
    const name = `after-${kind}-${r.gender === 'MALE' ? 'm' : 'f'}`;
    const got = runClip(exe, save(name, afterBurst(readWav(fs.readFileSync(path.join(arg('fleurs'), r.file))), kind, quietRoom)));
    const e = cer(r.text, got.text || '');
    results.afterNoise.push({ name, kind, sent: !!got.ok, chars: e.chars, edits: e.edits, text: got.text || '', why: got.why || '' });
  }

  // 실제로 녹음된 생활 소리(R2): 소리만 있으면 보내지 않고, 소리 → 쉼 → 말이면 소리에서 끝나지 않고 말을 받는다
  const esc = arg('esc50'), speechDir = arg('speech');
  const shortClips = speechDir && fs.existsSync(speechDir) ? fs.readdirSync(speechDir).filter((f) => /^short-/.test(f) && !/fast/.test(f)).sort().map((f) => ({ name: f.replace(/\.wav$/, ''), s: readWav(fs.readFileSync(path.join(speechDir, f))) })) : [];
  if (esc) {
    const sounds = escSounds(fs.readFileSync(path.join(esc, 'esc50.csv'), 'utf8'), path.join(esc, 'audio'), String(arg('esc-folds', '3,4,5')).split(',').map(Number), Number(arg('esc-per', 8)));
    const talk = [picked.find((p) => p.gender === 'MALE'), picked.find((p) => p.gender === 'FEMALE')].filter(Boolean).map((r) => ({ name: r.gender === 'MALE' ? 'm' : 'f', ref: r.text, s: readWav(fs.readFileSync(path.join(arg('fleurs'), r.file))) }));
    results.real = [];
    sounds.forEach((snd, i) => {
      for (const level of [300, 1000]) {
        const got = runClip(exe, save(`real-${snd.name}-${level}`, under(join(new Float32Array(ms(600)), atLevel(snd.s, level), new Float32Array(ms(1500))), quietRoom)));
        results.real.push({ test: 'neg', name: snd.name, kind: snd.kind, level, pause: 0, sent: !!got.ok, modelCalled: !!got.modelCalled, text: got.text || '', why: got.why || '' });
      }
      if (i % 2) return;  // 쉼 뒤 말은 절반만(받아쓰기 시간)
      const speeches = [talk[(i / 2) % talk.length], ...shortClips.map((c) => ({ ...c, ref: '' }))];
      for (const sp of speeches) for (const [level, pause] of [[300, 1200], [1000, 1200], [1000, 300]]) {
        const clip = soundPauseSpeech(snd.s, level, pause, sp.s, quietRoom), speechEnd = 600 + Math.min(snd.s.length, ms(2000)) * 1000 / RATE + pause + lastLoudMs(sp.s);
        const got = runClip(exe, save(`real-${snd.name}-${level}-${pause}-${sp.name}`, clip)), e = cer(sp.ref, got.text || '');
        results.real.push({ test: sp.ref ? 'talk' : 'short', name: snd.name, kind: snd.kind, level, pause, speech: sp.name, sent: !!got.ok, heardAll: (got.recordMs || 0) >= speechEnd, chars: e.chars, edits: e.edits, text: got.text || '', why: got.why || '' });
      }
    });
  }

  // 짧은 대답(확인 질문)과 음성 부탁(VO-14)
  const lines = [];
  if (speechDir && fs.existsSync(speechDir)) for (const f of fs.readdirSync(speechDir).filter((x) => x.endsWith('.wav')).sort()) {
    const s = readWav(fs.readFileSync(path.join(speechDir, f))), base = f.replace(/\.wav$/, '');
    if (base.startsWith('short-')) for (const kind of ['quiet', 'kitchen', 'door', 'typing']) {
      const clip = kind === 'quiet' ? pad(s, quietRoom, 500, 1200) : kind === 'kitchen' ? pad(mix(s, noise.kitchen, 15), quietRoom, 500, 1200) : afterBurst(s, kind, quietRoom);
      const got = runClip(exe, save(base + '-' + kind, clip));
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

const KIND = { quiet: '조용한 방', kitchen: '부엌 소음 15dB', door: '문 닫는 소리 뒤', typing: '타자 소리 뒤' };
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
    r.shorts.map((x) => `| ${x.name} | ${KIND[x.kind]} | ${x.sent ? '예' : '아니오(실패)'} |` + (numbersOnly ? '' : ` ${x.text} |`)).join('\n') + '\n';
  if (r.afterNoise && r.afterNoise.length) s += '\n| 소리 뒤 이어 한 말 | 보냄 | 오류/글자 |\n|---|---|---|\n' +
    r.afterNoise.map((x) => `| ${x.name} | ${x.sent ? '예' : '아니오(실패)'} | ${x.edits}/${x.chars} |`).join('\n') + '\n';
  if (r.real && r.real.length) {
    const row = (rows, f) => `${rows.filter(f).length}/${rows.length}`;
    s += '\n| 실제 소리(ESC-50) | 소리만: 보내지 않음 | 1.2초 쉼 뒤 문장: 받음 | 0.3초 쉼 뒤 문장: 받음 | 1.2초 쉼 뒤 짧은 대답: 받음 |\n|---|---|---|---|---|\n';
    for (const k of ESC_KINDS) {
      const x = r.real.filter((y) => y.kind === k), ok = (y) => y.sent && y.heardAll;
      s += `| ${k} | ${row(x.filter((y) => y.test === 'neg'), (y) => !y.sent)} | ${row(x.filter((y) => y.test === 'talk' && y.pause === 1200), ok)} | ${row(x.filter((y) => y.test === 'talk' && y.pause === 300), ok)} | ${row(x.filter((y) => y.test === 'short' && y.pause === 1200), ok)} |\n`;
    }
  }
  if (!numbersOnly) s += '\n## 문장별 글\n' + r.sentences.map((x) => `- ${x.name} 정답: ${x.ref}\n  받아씀: ${x.hyp}${x.why ? ' (' + x.why + ')' : ''}`).join('\n') + '\n';
  return s;
}

module.exports = { readWav, wav16, mix, pad, cer, normalize, pickFleurs, burstNegatives, afterBurst, resample, escSounds, soundPauseSpeech, lastLoudMs, atLevel, under, join, ms };
if (require.main === module) main(process.argv.slice(2));
