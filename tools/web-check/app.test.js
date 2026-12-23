// 대화 답 한 건이 화면에 어떤 줄로 그려지는가(web/app.js chatLines). 창 없이 node --test tools/web-check/app.test.js 로 돈다.
const test = require("node:test");
const assert = require("node:assert");
const { chatLines, foldText, sourceBlock, proactiveLines, powerText, choreButtons, choresOf, follower, jobWatcher, voicePlayer } = require("../../web/app.js");

const kinds = (j) => chatLines(j, "스즈").map((l) => l[0]);

test("대사 없이 작업만 온 정상 답은 실패 줄 없이 안내만 그린다(PR #123 R2-1)", () => {
  assert.deepStrictEqual(chatLines({ ok: true, reply: "", notice: "작업 완료: 창 전면화" }, "스즈"), [["result", "시스템 안내", "작업 완료: 창 전면화"]]);
  assert.deepStrictEqual(kinds({ ok: true, reply: "", notice: "승인 대기", task: { id: 1 } }), ["result"]);
});

test("대사가 있는 답, 시스템 안내, 실패는 전과 같다", () => {
  assert.deepStrictEqual(chatLines({ ok: true, reply: "응", scene: "끄덕" }, "스즈"), [["assistant", "스즈", "응", "끄덕"]]);
  assert.deepStrictEqual(kinds({ ok: true, system: true, reply: "안내" }), ["result"]);
  assert.deepStrictEqual(chatLines({ ok: false, error: "연결 안 됨" }, "스즈"), [["result failed", "실패", "연결 안 됨"]]);
  assert.deepStrictEqual(kinds({ ok: false }), ["result failed"]);
  assert.deepStrictEqual(kinds({ ok: true, reply: "응", notice: "기억함" }), ["assistant", "result"]);
});

test("대화로 검색을 부탁하면 검색 전의 첫 답이 검색 결과로 한 답보다 먼저 보인다(#126 범위 0-2)", () => {
  assert.deepStrictEqual(chatLines({ ok: true, first: "찾아볼게.", reply: "맑아", notice: "작업 완료: 웹 검색" }, "스즈"),
    [["assistant", "스즈", "찾아볼게."], ["assistant", "스즈", "맑아", undefined], ["result", "시스템 안내", "작업 완료: 웹 검색"]]);
  assert.deepStrictEqual(kinds({ ok: false, first: "찾아볼게.", error: "검색 실패" }), ["assistant", "result failed"]);
  assert.deepStrictEqual(kinds({ ok: true, system: true, first: "x", reply: "안내" }), ["result"]);  // 시스템 안내에는 붙이지 않는다
});

test("웹 검색 답 아래에 검색어와 http(s) 출처만 보인다(Issue #121 ④ PC-09)", () => {
  assert.deepStrictEqual(sourceBlock({ ok: true, reply: "맑아", sources: ["https://a.example/x", "javascript:alert(1)", "file:///C:/x", "http://b.example"], queries: ["서울 날씨", ""] }),
    { queries: "검색어: 서울 날씨", urls: ["https://a.example/x", "http://b.example"] });
  assert.strictEqual(sourceBlock({ ok: true, reply: "응" }), null);  // 검색이 아닌 답에는 없다
  assert.deepStrictEqual(sourceBlock({ ok: false, error: "실패", queries: ["q"] }), { queries: "검색어: q", urls: [] });
});

test("알림과 먼저 말 걸기는 대화 기록의 줄로 그린다(Issue #126 범위 3)", () => {
  assert.deepStrictEqual(proactiveLines({ ok: true, fired: [{ id: 1, text: "스즈: 알림이야. 물 마셔", voice: true }], talk: { reply: "뭐 해?", scene: "기지개" } }, "스즈"),
    [["result reminder", "알림", "스즈: 알림이야. 물 마셔"], ["assistant", "스즈", "뭐 해?", "기지개"]]);
  assert.deepStrictEqual(proactiveLines({ ok: true, fired: [], reminders: [] }, "스즈"), []);  // 할 일 없는 poll 은 아무것도 그리지 않는다
  assert.deepStrictEqual(proactiveLines({ ok: true, missed: "놓친 알림 1개\n- 회의", fired: [{ id: 2, text: "스즈: 알림이야. 약" }] }, "스즈"),
    [["result reminder", "알림", "놓친 알림 1개\n- 회의"], ["result reminder", "알림", "스즈: 알림이야. 약"]]);  // 놓친 알림은 모아서 먼저(Issue #131 §6)
  assert.deepStrictEqual(proactiveLines({ ok: false, error: "x" }, "스즈"), []);
  assert.deepStrictEqual(proactiveLines({ ok: true, fired: [{ id: 0, wait: true, text: "다운로드가 끝났어" }] }, "스즈"), [["result reminder", "기다리기", "다운로드가 끝났어"]]);  // 기다리기(#142 §4-1)
  assert.strictEqual(powerText({ id: 1, off: true, left: 42 }), "42초 뒤 PC를 끌게. 멈추려면 취소를 눌러.");
  assert.strictEqual(powerText({ id: 1, off: false, left: 5 }), "5초 뒤 PC를 절전 모드로 할게. 멈추려면 취소를 눌러.");
  assert.strictEqual(powerText(undefined), "");
  assert.deepStrictEqual(proactiveLines({ ok: true, talk: { reply: "" } }, "스즈"), []);
});

test("할 일에는 상태에 맞는 단추만 보인다(Issue #139 §4-3)", () => {
  const verbs = (c) => choreButtons(c).map((b) => b[1]);
  assert.deepStrictEqual(verbs({ state: "open", asked: true }), ["했어", "30분 뒤", "오늘은 안 해"]);
  assert.deepStrictEqual(verbs({ state: "open", asked: false }), ["했어", "오늘은 안 해"]);
  assert.deepStrictEqual(verbs({ state: "done", asked: true }), ["되돌리기"]);
  assert.deepStrictEqual(verbs({ state: "skip", asked: true }), ["되돌리기"]);
  const a = { id: 1, at: 5 }, b = { id: 2, at: 6 };
  assert.deepStrictEqual(choresOf({ ok: true, fired: [{ id: 1, text: "x", chore: a }, { id: 3, text: "알림" }], chores: [b] }), [a, b]);  // 1차 알림에는 단추가 없다
  assert.deepStrictEqual(choresOf({ ok: true, reply: "응" }), []);
  assert.deepStrictEqual(choresOf({ ok: false, chores: [b] }), []);
  assert.deepStrictEqual(choresOf(null), []);
});

test("막 켠 앱과 대화 칸이 줄어든 뒤에는 새 줄을 따라가고, 사용자가 위로 올리면 멈춘다(#131 결정 7726925383 §3-2)", () => {
  const log = { scrollHeight: 400, scrollTop: 0, clientHeight: 38, addEventListener(_, f) { this.scrolled = f; } };
  const follow = follower(log);
  assert.strictEqual(follow(), true);  // 한 번도 움직이지 않았다(안내 글이 이미 넘쳐 있어도)
  log.scrollTop = 362; log.scrolled();
  assert.strictEqual(follow(), true);
  log.clientHeight = 20;  // 그림 칸이 열려 줄었다: 스크롤 이벤트는 없다
  assert.strictEqual(follow(), true);
  log.scrollTop = 100; log.scrolled();
  assert.strictEqual(follow(), false);
  log.scrollTop = 380; log.scrolled();
  assert.strictEqual(follow(), true);
});

test("`.` 명령의 답은 캐릭터의 말이고, 안내 줄은 있을 때만 아래에 붙는다(#131 결정 7726925383 §1)", () => {
  assert.deepStrictEqual(chatLines({ ok: true, reply: "볼륨을 30으로 맞췄어." }, "스즈"), [["assistant", "스즈", "볼륨을 30으로 맞췄어.", undefined]]);
  assert.deepStrictEqual(kinds({ ok: true, reply: "a.txt를 문서로 옮겼어.", notice: "새 경로: …" }), ["assistant", "result"]);
});

test("하는 일의 진행 한 줄을 보이고, 멈춤을 보내고, 끝나면 늦게 온 답은 그리지 않는다(Issue #139 §3)", async () => {
  const sent = [], seen = []; let late;
  const w = jobWatcher((body) => { sent.push(body); return late || Promise.resolve({ ok: true, line: body ? "멈추는 중이야" : "유튜브에서 찾는 중이야" }); }, (line) => seen.push(line), 5);
  w.start(); w.start();
  await new Promise((r) => setTimeout(r, 30));
  assert.strictEqual(seen.at(-1), "유튜브에서 찾는 중이야");
  await w.stop();
  assert.ok(sent.includes("stop"));
  assert.ok(seen.includes("멈추는 중이야"));
  let done; late = new Promise((r) => { done = r; });
  await new Promise((r) => setTimeout(r, 20));
  w.end(); done({ ok: true, line: "늦은 줄" });
  await new Promise((r) => setTimeout(r, 20));
  assert.strictEqual(seen.at(-1), "");
  const n = sent.length; await new Promise((r) => setTimeout(r, 20));
  assert.strictEqual(sent.length, n);  // 끝난 뒤에는 묻지 않는다
});

test("폴더 정리의 파일별 목록은 \"▼ \" 줄부터 접어 두고, 그 줄이 없으면 접지 않는다(Issue #142 §4-3)", () => {
  assert.deepStrictEqual(foldText("문서 2개\n승인 대기\n▼ 파일별로 보기 (파일 2개)\n1. a.pdf → 문서\n2. b.pdf → 문서"),
    { head: "문서 2개\n승인 대기", label: "파일별로 보기 (파일 2개)", body: "1. a.pdf → 문서\n2. b.pdf → 문서" });
  assert.deepStrictEqual(foldText("▼ 그대로 둔 파일 (1개)\na.pdf — 바뀜"), { head: "", label: "그대로 둔 파일 (1개)", body: "a.pdf — 바뀜" });
  assert.strictEqual(foldText("작업 완료: 창 전면화"), null);
  assert.strictEqual(foldText("화살표 ▼ 가 가운데 있는 글"), null);
  assert.strictEqual(foldText(undefined), null);
});

// 소리 없는 가짜 출력: 시계는 손으로 돌리고, 소리 하나가 끝나는 것도 손으로 알린다
function fakeOut(over = {}) {
  const made = [];
  const make = () => {
    const c = { currentTime: 0, destination: "out", closed: 0, quiet: null, nodes: [], resume: async () => {}, close: async () => { c.closed++; }, decodeAudioData: async (b) => ({ duration: b.sec }),
      createConstantSource: () => (c.quiet = { offset: { value: 1 }, connect() {}, start() { this.on = true; } }),
      createBufferSource: () => { const n = { connect() {}, start(at) { this.at = at; }, stop() { this.stopped = true; } }; c.nodes.push(n); return n; }, ...over };
    made.push(c); return c;
  };
  return { made, player: voicePlayer(make) };
}
const turn = () => new Promise((r) => setTimeout(r, 5));

test("출력을 미리 열어 두면 조각마다 새로 열지 않고 바로 튼다. 막 열었으면 깨는 시간만큼 기다린다(Issue #158)", async () => {
  const { made, player } = fakeOut(); player.open(); player.open();
  assert.strictEqual(made.length, 1); assert.ok(made[0].quiet.on && made[0].quiet.offset.value > 0 && made[0].quiet.offset.value <= 0.0001);  // 들리지 않는 크기
  made[0].currentTime = 3; const begun = [];
  for (let i = 0; i < 2; i++) {
    const now = performance.now(), done = player.play({ sec: 1 }, (at) => begun.push(at - now)); await turn();
    assert.strictEqual(made[0].nodes[i].at, 3); made[0].nodes[i].onended(); await done;
  }
  assert.strictEqual(made.length, 1); assert.ok(begun.length === 2 && begun.every((ms) => ms >= 0 && ms < 50));
  player.close(); assert.strictEqual(made[0].closed, 1);
  const now = performance.now(); let at = 0; const done = player.play({ sec: 1 }, (t) => { at = t - now; }); await turn();  // 열어 두지 않은 때: 새로 연다
  assert.ok(made.length === 2 && made[1].nodes[0].at === 0.25 && at >= 249 && at < 300); made[1].nodes[0].onended(); await done; player.close();
});

test("멈추면 틀던 소리와 출력이 바로 닫히고, 준비하던 소리는 나지 않는다(Issue #158 DB-04)", async () => {
  const { made, player } = fakeOut(); let done = player.play({ sec: 9 }); await turn();
  player.close(); await done; assert.ok(made[0].nodes[0].stopped && made[0].closed === 1);
  let ready; const late = fakeOut({ decodeAudioData: () => new Promise((r) => { ready = r; }) }); done = late.player.play({ sec: 1 }); await turn();
  late.player.close(); await done; ready({ duration: 1 }); await turn(); assert.strictEqual(late.made[0].nodes.length, 0);
  player.close(); assert.strictEqual(made[0].closed, 1);  // 열려 있지 않으면 할 일이 없다
});

test("풀 수 없는 소리와 열 수 없는 출력은 실패로 알린다", async () => {
  await assert.rejects(fakeOut({ decodeAudioData: async () => { throw new Error("bad"); } }).player.play({}));
  await assert.rejects(voicePlayer(() => { throw new Error("none"); }).play({}));
});
