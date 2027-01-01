// 재는 도구의 시험: 예시 시험지 하나를 가짜 답만으로 돌리고 기록이 맞는지 본다. 진짜 요청은 없다. 쓰는 법: node check.test.js deep_trial.exe 빈폴더
const fs = require('fs'), path = require('path'), { spawnSync } = require('child_process'), assert = require('assert');
const [exe, out] = process.argv.slice(2); fs.rmSync(out, { recursive: true, force: true });
const paper = path.join(__dirname, 'samples', 'one.json');
const run = (file, ...more) => spawnSync(exe, [file, '--out=' + out, ...more], { encoding: 'utf8', timeout: 100000 });
const first = run(paper); assert.strictEqual(first.status, 0, first.stdout);
const file = path.join(out, 'one', 'record.jsonl'), raw = fs.readFileSync(file, 'utf8'), rows = raw.trim().split('\n').map(l => JSON.parse(l));
const asks = rows.filter(r => r.kind === '요청'), inputs = rows.filter(r => r.kind === '입력' && r.phase === '재기');
const of = i => asks.filter(r => r.input === inputs[i].no), steps = i => of(i).map(r => r.step).sort();
assert.deepStrictEqual(inputs.map(r => r.route), ['딥 서치', '딥 서치', '평소 대화', '빠른 검색', '딥 서치', '딥 서치', '먼저 묻기', '승인 칸', '모드 끄기', '모드 켜기', undefined, '모드 켜기', undefined, undefined, '켜지 않음']);
const whole = ['나누기', '답하기', '더 찾기', '맞춰 보기', '찾기', '찾기'].sort();
assert.deepStrictEqual(steps(0), whole); assert.deepStrictEqual(steps(1), whole);
assert.deepStrictEqual(steps(2), ['평소 대화']); assert.deepStrictEqual(steps(3), ['빠른 검색 답하기', '빠른 검색 찾기'].sort());
// 나가는 글: 기억, 평소 대화, PC 상태는 어디에도 없고 인격은 답하기에만. 새 물음이면 앞 딥 서치도 없다
const never = ['기억표시', '상태표시', '평소말표시', '평소답표시', '빠른물음표시', '빠른결과표시', '빠른답표시', '화면표시', '화면답표시', '작업말표시', '작업결과표시', '옛물음표시', '옛결론표시', '옛사실표시', '앞사실표시'];
for (const i of [0, 1]) for (const r of of(i)) { for (const w of never) assert(!r.body.includes(w), r.step + ' ' + w); assert.strictEqual(r.body.includes('인격표시'), r.step === '답하기', r.step); }
for (const r of of(0)) assert(!/앞(물음|결론)표시/.test(r.body), r.step);
// 오늘 날짜: 나누기, 맞춰 보기, 답하기에만 한 줄. 찾기, 더 찾기, 빠른 검색의 찾기에는 없다
for (const i of [0, 1]) for (const r of of(i)) assert.strictEqual(r.body.split('오늘: 2031-02-03').length - 1, ['나누기', '맞춰 보기', '답하기'].includes(r.step) ? 1 : 0, r.step);
assert(!of(3).find(r => r.step === '빠른 검색 찾기').body.includes('오늘:')); assert(of(2)[0].body.includes('오늘: 2031-02-03'));
for (const r of of(1)) assert.strictEqual(r.body.includes('등대는 20미터고 1910년에'), ['나누기', '답하기'].includes(r.step), r.step);
for (const w of ['기억표시', '상태표시', '인격표시']) assert(of(2)[0].body.includes(w), w);  // 평소 대화에는 전처럼 간다. 넣은 시작 상태가 정말 들어갔다는 뜻이기도 하다
for (const w of never.filter(x => !/^(옛사실|앞사실|기억|상태)/.test(x))) assert(asks.some(r => r.body.includes(w) || r.response.includes(w)), w);
// 출처: 연 적만 있는 주소는 치지 않고, 목록과 연 것과 인용을 따로 볼 수 있다
const a = inputs[0]; assert(!a.reply.includes('지어낸표시') && !a.sources.join().includes('made.example')); assert(a.reply.includes('두 곳에서 확인') && a.reply.includes('한 곳에서만') && a.reply.includes('등대 색')); assert.strictEqual(a.callNote, '이번에 6번 불렀어');
const found = of(0).find(r => r.ask.includes('높이') && r.step === '찾기'); assert.deepStrictEqual([found.listed.length, found.opened, found.web], [2, ['https://made.example/x'], true]); assert(found.body.includes('web_search_call.action.sources') && found.queries[0] === '등대 높이');
assert(of(0).every(r => r.from === '가짜' && r.receivedAt >= r.sentAt && r.usage)); assert(a.progress.some(l => /찾는 중 \d\/\d/.test(l)));
// 멈춤: 3초 안에 풀리고, 새 요청이 없고, 늦은 답은 늦었다고 적힌다
const s = inputs[4]; assert(s.stop && s.stop.freedMs < 3000 && s.stop.sentAfter === 0, JSON.stringify(s.stop)); assert(of(4).filter(r => r.step === '찾기').every(r => r.late)); assert(!of(4).some(r => r.step === '답하기'));
assert(!inputs[5].ok || inputs[5].reply); assert.deepStrictEqual(steps(5), ['나누기']);  // 실패하면 다시 하지 않는다
assert(inputs[6].askBox && inputs[6].tasks[0].status === '묻는 중' && of(6).length === 0); assert.strictEqual(inputs[7].requests, 0);
assert.deepStrictEqual(inputs.slice(8).map(r => r.mode), ['꺼짐', '켜짐', '꺼짐', '켜짐', '꺼짐', '꺼짐', '꺼짐']);
// 기억은 늘지 않고, 이미 잰 것은 다시 재지 않는다. 진짜 요청은 허락 없이 가지 않는다
assert.deepStrictEqual(inputs[7].memory, ['기억표시: 사용자는 등산을 좋아한다']); run(paper); assert.strictEqual(fs.readFileSync(file, 'utf8'), raw);
const real = path.join(out, 'real.json'); fs.writeFileSync(real, JSON.stringify({ mode: '켜짐', steps: { '맞춰 보기': '진짜' }, inputs: ['등대는 언제 지었어?'] })); assert.notStrictEqual(run(real).status, 0); assert(!fs.existsSync(path.join(out, 'real')));
console.log('통과');
