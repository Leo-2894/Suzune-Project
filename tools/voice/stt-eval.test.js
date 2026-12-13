'use strict';
const test = require('node:test');
const assert = require('node:assert');
const fs = require('fs');
const os = require('os');
const path = require('path');
const { readWav, wav16, mix, pad, cer, pickFleurs, burstNegatives, afterBurst, resample, escSounds, soundPauseSpeech, lastLoudMs } = require('./stt-eval');

test('44.1kHz 녹음은 16kHz 로 바꾸며 높이와 길이를 지킨다', () => {
  const s = Array.from({ length: 44100 }, (_, i) => Math.sin(2 * Math.PI * 200 * i / 44100) * 0.5);
  const r = resample(s, 44100);
  assert.strictEqual(r.length, 16000);
  let cross = 0; for (let i = 1; i < r.length; i++) if (r[i - 1] < 0 && r[i] >= 0) cross++;
  assert.ok(Math.abs(cross - 200) <= 1);  // 1초에 200번 오른다
  const hi = resample(Array.from({ length: 44100 }, (_, i) => Math.sin(2 * Math.PI * 12000 * i / 44100)), 44100);
  assert.ok(Math.sqrt(hi.slice(200, -200).reduce((a, v) => a + v * v, 0) / (hi.length - 400)) < 0.05);  // 8kHz 위는 남기지 않는다
});

test('ESC-50 고르기: 분류·fold 로 고르고 앞뒤 무음을 뗀다. 소리 → 쉼 → 말 녹음 길이', () => {
  const dir = fs.mkdtempSync(path.join(os.tmpdir(), 'esc-')); fs.mkdirSync(path.join(dir, 'audio'));
  const tone = Float32Array.from({ length: 8000 }, (_, i) => (i >= 2000 && i < 6000 ? Math.sin(i / 5) * 0.3 : 0));
  const csv = ['filename,fold,target,category,esc10,src_file,take', '3-1-A-30.wav,3,30,door_wood_knock,False,1,A', '1-1-A-30.wav,1,30,door_wood_knock,False,1,A', '3-2-A-0.wav,3,0,dog,True,2,A'].join('\n');
  for (const f of ['3-1-A-30.wav', '1-1-A-30.wav', '3-2-A-0.wav']) fs.writeFileSync(path.join(dir, 'audio', f), wav16(tone));
  const got = escSounds(csv, path.join(dir, 'audio'), [3, 4, 5]);
  assert.deepStrictEqual(got.map((x) => x.name), ['3-1-A-30']);
  assert.ok(Math.abs(got[0].s.length - 4000) < 10);
  const speech = new Float32Array(3200), room = new Float32Array(160);
  assert.strictEqual(soundPauseSpeech(got[0].s, 1000, 1200, speech, room).length, 9600 + got[0].s.length + 19200 + 3200 + 24000);
  fs.rmSync(dir, { recursive: true, force: true });
});

test('말 끝은 파일 끝의 조용한 꼬리가 아니라 마지막 큰 조각에서 잰다', () => {
  const s = new Float32Array(16000 * 3);  // 1.2초 말 + 1.8초 거의 조용
  for (let i = 0; i < s.length; i++) s[i] = i < 19200 ? Math.sin(i * 0.1) * 0.3 : Math.sin(i * 0.1) * 0.001;
  assert.strictEqual(lastLoudMs(s), 1200);
});

test('조용한 방 뒤 갑작 소음 녹음: 처음 0.6초는 조용하고, 소리는 정한 크기이며, 매번 같다', () => {
  const kitchen = Float32Array.from({ length: 16000 * 200 }, (_, i) => Math.sin(i * 0.37) * 0.02 * (i % 4000 < 800 ? 1 : 0));
  const room = Float32Array.from({ length: 16000 }, (_, i) => Math.sin(i * 1.3) * 0.0015);
  const a = burstNegatives(kitchen, room), b = burstNegatives(kitchen, room);
  const rms = (s) => Math.sqrt(s.reduce((x, v) => x + v * v, 0) / s.length) * 32768;
  assert.strictEqual(Object.keys(a).length, 14);
  for (const [k, s] of Object.entries(a)) {
    assert.strictEqual(s.length, 16000 * 8.6, k);
    assert.ok(rms(s.slice(0, 9600)) < 60, k);  // 방 소음만
    assert.deepStrictEqual(s, b[k]);
  }
  const speech = Float32Array.from({ length: 16000 }, (_, i) => Math.sin(i / 7) * 0.3);
  const p = afterBurst(speech, 'door', room);
  assert.strictEqual(p.length, 16000 * (0.6 + 1.5 + 1 + 1.5));
  assert.ok(rms(p.slice(9600, 9600 + 8000)) > 300);  // 말 앞에 소리가 난다
});

test('글자 오류율은 공백·문장부호를 빼고 글자 단위로 센다', () => {
  assert.deepStrictEqual(cer('메모장 열어 줘', '메모장 열어줘.'), { edits: 0, chars: 6 });
  assert.deepStrictEqual(cer('메모장 열어 줘', '메모장 열어 죠'), { edits: 1, chars: 6 });
  assert.deepStrictEqual(cer('스즈네', ''), { edits: 3, chars: 3 });
});

test('16비트 WAV 를 쓰고 읽으면 같은 소리다', () => {
  const s = Float32Array.from({ length: 1600 }, (_, i) => Math.sin(i / 10) * 0.5);
  const back = readWav(wav16(s));
  assert.strictEqual(back.length, s.length);
  assert.ok(Math.abs(back[100] - s[100]) < 1e-3);
});

test('섞은 소음은 정한 SNR 에 맞다', () => {
  const speech = Float32Array.from({ length: 16000 }, (_, i) => Math.sin(i / 7) * 0.3);
  const noise = Float32Array.from({ length: 16000 }, (_, i) => Math.sin(i * 1.7) * 0.05);
  const m = mix(speech, noise, 10), rms = (a) => Math.sqrt(a.reduce((x, v) => x + v * v, 0) / a.length);
  const n = Float32Array.from(m, (v, i) => v - speech[i]);
  assert.ok(Math.abs(20 * Math.log10(rms(speech) / rms(n)) - 10) < 0.1);
  assert.strictEqual(pad(speech, noise, 500, 1000).length, 16000 + 8000 + 16000);
});

test('FLEURS 고르기는 남녀 반반이고 숫자 문장을 뺀다', () => {
  const row = (i, g, t) => [i, `${i}.wav`, t, t, '', 16000 * 5, g].join('\t');
  const tsv = [row(1, 'MALE', '가나다'), row(2, 'MALE', '3월'), row(3, 'FEMALE', '라마'), row(4, 'MALE', '바사'), row(5, 'FEMALE', '아자')].join('\n');
  const p = pickFleurs(tsv, 4);
  assert.deepStrictEqual(p.map((r) => r.file), ['1.wav', '3.wav', '4.wav', '5.wav']);
});
