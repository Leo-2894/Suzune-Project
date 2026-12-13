'use strict';
const test = require('node:test');
const assert = require('node:assert');
const { readWav, wav16, mix, pad, cer, pickFleurs, burstNegatives, afterBurst } = require('./stt-eval');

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
