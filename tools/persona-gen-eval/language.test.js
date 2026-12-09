'use strict';
const test = require('node:test');
const assert = require('node:assert/strict');
const { lacksKorean, stats } = require('./language.js');

test('lacksKorean: 한글 없는 답만 걸린다', () => {
  assert.equal(lacksKorean('This is an English answer.'), true);
  assert.equal(lacksKorean('これは日本語の答えです'), true);
  assert.equal(lacksKorean('네, 알겠어요. OK'), false);
  assert.equal(lacksKorean('응'), false);        // 짧은 답은 걸지 않는다
  assert.equal(lacksKorean('[scene: sigh]\n네, 그래요.'), false);
});
test('stats: 함수 존재', () => assert.equal(typeof stats, 'function'));
