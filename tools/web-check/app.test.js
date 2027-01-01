// 대화 답 한 건이 화면에 어떤 줄로 그려지는가(web/app.js chatLines). 창 없이 node --test tools/web-check/app.test.js 로 돈다.
const test = require("node:test");
const assert = require("node:assert");
const { chatLines, readLive, foldText, sourceBlock, sourceList, boardBlock, proactiveLines, watchNote, powerText, choreButtons, choresOf, follower, jobWatcher, voicePlayer } = require("../../web/app.js");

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
  {  // 최저가 찾기의 표(#177 §4): 앱이 준 차례 그대로, 링크가 http(s)가 아닌 줄과 단추는 뺀다
    const row = (seller, url) => ({ seller, name: "가나 K55", price: "30,000원", ship: "무료", total: "30,000원", state: "새것", seen: "02-03 10:00", check: "확인함", url });
    const b = boardBlock({ board: { item: "가나 K55", note: "쿠폰은 몰라.", sections: [{ title: "국내 새것", first: true, rows: [row("나", "https://b.example"), row("가", "https://a.example"), row("다", "javascript:alert(1)")], cheaper: [row("라", "https://c.example")], weird: [], unsure: [] }], buttons: [{ name: "보러 가기", url: "https://b.example" }, { name: "나쁨", url: "file:///C:/x" }] } });
    assert.deepStrictEqual(b.parts.map((p) => [p.title, p.first, p.rows.map((r) => r.cells[0])]), [["국내 새것", true, ["나", "가"]], ["더 싸게 나온 곳이 있는데 확인은 못 했어", false, ["라"]]]);
    assert.deepStrictEqual(b.parts[0].rows[0].cells, ["나", "30,000원", "무료", "30,000원", "새것", "02-03 10:00", "확인함"]); assert.deepStrictEqual(b.buttons.map((x) => x.name), ["보러 가기"]);
    assert.strictEqual(boardBlock({ ok: true, reply: "응" }), null);
  }
  assert.deepStrictEqual(sourceBlock({ ok: false, error: "실패", queries: ["q"] }), { queries: "검색어: q", urls: [] });
  assert.deepStrictEqual(sourceBlock({ ok: true, reply: "답", small: "이번에 7번 불렀어" }), { queries: "", urls: [], small: "이번에 7번 불렀어" });  // 딥 서치의 호출 수(#177)
});

test("출처 목록에는 화면 읽기용 이름표가 있고, 딥 서치만 번호 목록이다(#177 DS-11)", () => {
  const doc = { createElement: (tag) => ({ tag, attrs: {}, setAttribute(k, v) { this.attrs[k] = v; } }) };
  assert.deepStrictEqual([sourceList(doc, { urls: ["https://a.example", "https://b.example"] })].map((l) => [l.tag, l.attrs]), [["ul", { "aria-label": "출처 주소 2개" }]]);
  assert.deepStrictEqual([sourceList(doc, { urls: ["https://a.example"], small: "이번에 7번 불렀어" })].map((l) => [l.tag, l.attrs]), [["ol", { "aria-label": "출처 주소 1개" }]]);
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

test("지켜보기의 말은 따로 이름 붙여 그리고, 읽지 못하는 값은 살피지 않는다고 적는다(#159)", () => {
  assert.deepStrictEqual(proactiveLines({ ok: true, fired: [{ id: 0, watch: true, text: "D 드라이브가 8GB밖에 안 남았어.", voice: false }] }, "스즈"), [["result reminder", "지켜보기", "D 드라이브가 8GB밖에 안 남았어."]]);
  assert.strictEqual(watchNote({ on: true, pc: true, chat: true, unread: ["메모리", "그래픽카드 온도(센서 없음)"] }), "읽지 못해서 살피지 않는 것: 메모리, 그래픽카드 온도(센서 없음)");
  for (const w of [undefined, { on: false, pc: true, unread: ["메모리"] }, { on: true, pc: false, unread: ["메모리"] }, { on: true, pc: true, unread: [] }]) assert.strictEqual(watchNote(w), "");
});

test("지켜보기는 설정 화면에서 바로 켜고 끄고, 켜져 있는 동안 창에 표시가 있다(#159)", async () => {
  const w = { on: false, pc: true, chat: true, unread: [] }, posts = [];
  const p = page(async (url, body) => {
    if (url === "/api/status") return { ok: true, mode: "live", model: "m", requests: 0 };
    if (url !== "/api/proactive") return null;
    posts.push(body); if (body.startsWith("watch ")) { const [, a, b] = body.split(" "); if (b) w[a] = b === "on"; else w.on = a === "on"; return { ok: true, say: "바꿨어", watch: w, reminders: [] }; }
    return { ok: true, watch: w, reminders: [] };
  });
  await rest(20); p.part("watch-on").checked = true; p.part("watch-on").fire("change", { target: p.part("watch-on") }); await rest(20);
  assert.ok(posts.includes("watch on")); assert.strictEqual(p.part("watch-status").hidden, false); assert.strictEqual(p.part("talk-note").textContent, "바꿨어");
  p.part("watch-chat").checked = false; p.part("watch-chat").fire("change", { target: p.part("watch-chat") }); await rest(20); assert.ok(posts.includes("watch chat off"));
  p.part("watch-on").checked = false; p.part("watch-on").fire("change", { target: p.part("watch-on") }); await rest(20); assert.strictEqual(p.part("watch-status").hidden, true);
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

test("새 줄로 내려간 직후 승인 칸이나 창 크기로 대화 칸이 줄어도, 늦게 온 스크롤 신호를 사용자가 올린 것으로 보지 않는다(Issue #157)", () => {
  const log = { scrollHeight: 400, scrollTop: 0, clientHeight: 200, addEventListener(_, f) { this.scrolled = f; } };
  const follow = follower(log);
  log.scrollTop = 200; log.clientHeight = 100; log.scrolled();  // 맨 아래로 내린 뒤 신호가 오기 전에 칸이 줄었다
  assert.strictEqual(follow(), true);
  log.scrollTop = 150; log.scrolled();  // 사용자가 올렸다
  assert.strictEqual(follow(), false);
  log.scrollTop = 170; log.scrolled();  // 조금 내렸지만 맨 아래는 아니다
  assert.strictEqual(follow(), false);
  log.scrollTop = 300; log.scrolled();
  assert.strictEqual(follow(), true);
  log.scrollTop = 265; log.clientHeight = 75; log.scrolled();  // 대기 표시가 사라져 칸이 커졌다가 승인 칸으로 다시 줄었다
  assert.strictEqual(follow(), true);
  log.scrollTop = 263; log.scrolled();  // 브라우저가 스스로 맞춘 2px
  assert.strictEqual(follow(), true);
  for (const top of [260, 257, 254]) { log.scrollTop = top; log.scrolled(); }  // 터치패드로 조금씩 올렸다
  assert.strictEqual(follow(), false);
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

test("투명 모드는 지난 대화와 맨 아래로 단추를 숨기지 않는다(Issue #157 FW-04)", () => {
  const css = require("node:fs").readFileSync(require("node:path").join(__dirname, "../../web/app.css"), "utf8");
  const hidden = css.match(/body\.fm :is\(([^{]*)\)\{display:none!important\}/)[1];
  for (const part of [".entry", ".scroll-bottom", ".task-box", ".error", ".messages", ".composer-area"]) assert.ok(!hidden.includes(part), part);
});

// ---- 보내기부터 재생까지의 차례(Issue #158 R1-1). app.js 전체를 가짜 화면, 가짜 서버, 가짜 소리 출력 위에서 그대로 돌린다 ----
const fs = require("node:fs"), path = require("node:path");
function page(server) {
  const events = [], start = performance.now(), note = (what) => events.push({ what, ms: performance.now() - start }), all = {}, made = [];
  const element = () => {
    const on = {}, own = { value: "", textContent: "", hidden: false, disabled: false, dataset: {}, style: { setProperty() {} }, children: [], scrollHeight: 0, scrollTop: 0, clientHeight: 0, classList: { add() {}, remove() {}, toggle() {}, contains: () => false },
      addEventListener: (type, f) => { (on[type] ||= []).push(f); }, fire: (type, e = {}) => { for (const f of on[type] || []) f({ preventDefault() {}, ...e }); }, querySelectorAll: () => [], querySelector: () => element(), contains: () => false, getContext: () => null, getAttribute: () => null };
    return new Proxy(own, { get: (o, k) => (k in o ? o[k] : typeof k === "symbol" ? undefined : () => {}), set: (o, k, v) => { o[k] = v; return true; } });
  };
  const document = Object.assign(element(), { getElementById: (id) => (all[id] ||= element()), createElement: () => { const e = element(); made.push(e); return e; }, body: element(), documentElement: element(), activeElement: null, hidden: false });
  class AudioContext {
    constructor() { this.born = performance.now(); this.destination = {}; note("open"); }
    get currentTime() { return (performance.now() - this.born) / 1000; }
    async resume() {} async close() { note("close"); } async decodeAudioData() { return { duration: 0.02 }; }
    createConstantSource() { return { offset: {}, connect() {}, start() {} }; }
    createBufferSource() {
      const c = this, n = { connect() {}, stop() { if (!n.over) { n.over = true; clearTimeout(n.timer); note("stop"); } }, start(at) { n.timer = setTimeout(() => { note("sound"); n.timer = setTimeout(() => { if (n.over) return; n.over = true; note("end"); n.onended(); }, n.buffer.duration * 1000); }, Math.max(0, at - c.currentTime) * 1000); } };
      return n;
    }
  }
  const answer = (v) => (v instanceof ReadableStream ? { headers: { get: () => "application/x-ndjson; charset=utf-8" }, body: v } : v === "wav" ? { headers: { get: () => "audio/wav" }, blob: async () => ({ arrayBuffer: async () => new ArrayBuffer(8) }) } : { headers: { get: () => "application/json" }, json: async () => v });
  const fetch = async (url, o = {}) => { const v = await server(url, String(o.body ?? ""), note); return answer(v || { ok: false }); };
  const window = Object.assign(element(), { chrome: undefined }); let poll = null;
  const names = { document, window, fetch, AudioContext, location: { hash: "#token=t", pathname: "/" }, history: { replaceState() {} }, sessionStorage: { setItem() {}, getItem: () => "" }, localStorage: { setItem() {}, getItem: () => null }, matchMedia: () => element(), requestAnimationFrame: () => 0, confirm: () => false, navigator: {}, setInterval: (f, ms) => { if (ms === 5000) poll = f; return ms === 700 ? setInterval(f, 30) : 0; }, ResizeObserver: class { observe() {} }, module: undefined };
  new Function(...Object.keys(names), fs.readFileSync(path.join(__dirname, "../../web/app.js"), "utf8"))(...Object.values(names));
  return { events, texts: () => made.map((e) => e.textContent).filter(Boolean), poll: () => poll(), order: () => events.map((e) => e.what).join(" "), at: (what) => events.find((e) => e.what === what)?.ms, click: (id) => all[id].fire("click"), part: (id) => all[id], send: (text) => { all["message-input"].value = text; all["chat-form"].fire("submit"); } };
}
const rest = (ms) => new Promise((r) => setTimeout(r, ms));
// 가짜 서버: 답은 waitMs 뒤에, 조각은 synthMs 뒤에 온다. reply 는 답에 덧붙일 것
const talking = ({ waitMs = 300, synthMs = 20, parts = 2, reply = { dub: 1 }, dubbing = true } = {}) => async (url, body, note) => {
  if (url === "/api/status") return { ok: true, dubbing, mode: "live", model: "m", requests: 0 };
  if (url === "/api/chat") { await rest(waitMs); note("reply"); return { ok: true, reply: "응", dubStop: true, dubbing, ...reply }; }
  if (url === "/api/dub") return { ok: true, live: true, parts: 0 };
  if (url === "/api/dub/audio") { await rest(synthMs); return +body.split(" ")[1] < parts ? "wav" : { ok: false, cancelled: true }; }
};

test("보낼 때 연 출력 하나를 그 답의 마지막 조각까지 이어 쓴다(R1-1)", async () => {
  const p = page(talking()); await rest(20); p.send("안녕"); await rest(700);
  assert.strictEqual(p.order(), "open reply sound end sound end close");
  assert.ok(p.at("sound") - p.at("reply") < 100, String(p.at("sound") - p.at("reply")));  // 답을 기다리며 이미 깼으므로 0.25초를 다시 기다리지 않는다
});

test("읽을 것이 없거나 실패한 답, 더빙을 끈 명령 뒤에는 열린 출력이 없다(R1-1)", async () => {
  for (const [reply, text] of [[{}, "안녕"], [{ dubNote: "음성 없음" }, "안녕"], [{ ok: false, error: "실패" }, "안녕"], [{ dubStop: false }, "안녕"]]) {
    const p = page(talking({ waitMs: 50, reply })); await rest(20); p.send(text); await rest(120); assert.strictEqual(p.order(), "open reply close", JSON.stringify(reply));
  }
  { const p = page(talking({ waitMs: 50, reply: { ok: false, error: "실패", dubbing: undefined } })); await rest(20); p.send("안녕"); await rest(120); p.send("다시"); await rest(120); assert.strictEqual(p.order(), "open reply close open reply close"); }  // 실패한 뒤의 말도 미리 연다
  { const s = talking({ waitMs: 50 }), p = page((u, b, n) => { if (u === "/api/chat") throw new Error("lost"); return s(u, b, n); }); await rest(20); p.send("안녕"); await rest(80); assert.strictEqual(p.order(), "open close"); }
  { const p = page(talking({ waitMs: 50, dubbing: false, reply: {} })); await rest(20); p.send("안녕"); await rest(120); assert.strictEqual(p.order(), "reply"); }
  { const p = page(talking({ waitMs: 50, reply: { system: true, dubbing: false } })); await rest(20); p.send("/dubOff"); await rest(120); assert.strictEqual(p.order(), "reply"); }
});

test("읽는 중에 새 말을 하거나 멈추면 앞의 소리가 바로 멈추고, 새 답은 다시 연 출력 하나로 읽는다(R1-1, DB-04)", async () => {
  { const p = page(talking({ parts: 9 })); await rest(20); p.send("안녕"); await rest(345); p.send("새 말"); const n = p.events.length; await rest(150); assert.ok(p.events.slice(n).every((e) => e.what === "open"), p.order()); await rest(400);
    const last = p.order().slice(p.order().lastIndexOf("open")); assert.match(last, /^open reply sound end /); }
  { const p = page(talking({ parts: 9 })); await rest(20); p.send("안녕"); await rest(380); p.click("dub-stop"); const n = p.events.length; await rest(150); assert.strictEqual(p.events.at(-1).what, "close"); assert.strictEqual(p.events.length, n); }
});

test("답을 기다리는 동안 알림 음성이 나도 연 출력은 닫히지 않고, 답이 오면 알림 음성은 멈춘다(R1-1)", async () => {
  await Promise.all([[300, "open sound end reply sound end close"], [120, "open reply stop sound end close"]].map(async ([waitMs, want]) => {
    let told = false; const s = talking({ waitMs, parts: 1 });
    const p = page(async (u, b, n) => { if (u !== "/api/proactive") return s(u, b, n); if (b.startsWith("audio")) { if (waitMs < 200) await rest(60); return "wav"; } if (b !== "ring" || told) return { ok: true, fired: [] }; told = true; return { ok: true, fired: [{ id: 1, text: "약", voice: true }] }; });
    await rest(20); p.send("안녕"); p.poll(); await rest(700);
    assert.strictEqual(p.order(), want);
  }));
});

// ---- 문장마다 오는 답(Issue #168) ----
const feed = (steps) => new ReadableStream({ async start(c) { for (const [ms, line] of steps) { await rest(ms); if (line === "cut") return c.error(new Error("cut")); c.enqueue(new TextEncoder().encode(JSON.stringify(line) + "\n")); } c.close(); } });
const live = (chats, extra = {}) => { let n = 0, stops = 0; const base = talking({ parts: 2, ...extra }); return async (u, b, note) => {
  if (u === "/api/chat") { note("chat"); return feed(chats[n++]); }
  if (u === "/api/dub/stop") { note("halt"); stops++; return { ok: true }; }
  return base(u, b, note);
}; };

test("문장마다 온 줄은 어디서 잘려 와도 차례대로 읽히고, 마지막 줄이 답이다(#168)", async () => {
  const bytes = new TextEncoder().encode('{"say":"알았어.","dub":3}\n{"say":"\\n바로 열게."}\n{"wait":true}\n{"ok":true,"reply":"끝"}\n');
  for (const step of [1, 2, 5, 1000]) {
    const got = [], body = new ReadableStream({ start(c) { for (let i = 0; i < bytes.length; i += step) c.enqueue(bytes.slice(i, i + step)); c.close(); } });
    assert.deepStrictEqual(await readLive(body, (e) => got.push(e)), { ok: true, reply: "끝" });
    assert.deepStrictEqual(got, [{ say: "알았어.", dub: 3 }, { say: "\n바로 열게." }, { wait: true }]);
  }
  await assert.rejects(readLive(feed([[0, { say: "알았어." }]]), () => {}));  // 마지막 줄 없이 끊김
});

test("이미 보인 답은 다시 그리지 않고, 그 뒤의 안내와 검색한 답만 더한다(#168)", () => {
  assert.deepStrictEqual(chatLines({ ok: true, live: true, reply: "알았어.", notice: "기억함" }, "스즈"), [["result", "시스템 안내", "기억함"]]);
  assert.deepStrictEqual(kinds({ ok: true, live: true, first: "찾아볼게.", reply: "맑아" }), ["assistant"]);
});

test("첫 문장이 오면 바로 보이고 읽기 시작하며, 답이 끝나도 음성을 다시 시작하지 않는다(#168)", async () => {
  const p = page(live([[[60, { say: "알았어.", dub: 7 }], [300, { say: " 바로 열게." }], [200, { ok: true, live: true, reply: "알았어. 바로 열게. 앱이 이은 말.", dub: 7, dubStop: true, dubbing: true }]]]));
  await rest(20); p.send("안녕"); await rest(330); assert.ok(p.texts().includes("알았어."), p.texts().join("|")); assert.strictEqual(p.at("sound") > 0, true, p.order()); await rest(500);
  assert.strictEqual(p.order(), "open chat sound end sound end close"); assert.ok(p.texts().includes("알았어. 바로 열게. 앱이 이은 말.") && !p.texts().includes("알았어."), p.texts().join("|"));
});

test("말하는 도중의 새 입력은 앞 답을 멈추고, 늦게 온 문장은 보이지도 들리지도 않는다(#168)", async () => {
  const p = page(live([[[30, { say: "첫 답.", dub: 7 }], [250, { say: " 늦은 문장." }], [10, { ok: true, live: true, reply: "첫 답. 늦은 문장.", dub: 7, dubStop: true, notice: "답을 여기서 멈췄어.", cut: "답을 여기서 멈췄어.", dubbing: true }]], [[40, { say: "새 답.", dub: 8 }], [20, { ok: true, live: true, reply: "새 답.", dub: 8, dubStop: true, dubbing: true }]]], { parts: 9 }));
  await rest(20); p.send("안녕"); await rest(150); p.send("새 말"); await rest(500);
  const order = p.order(); assert.match(order, /halt chat/); assert.ok(p.texts().includes("첫 답.") && p.texts().includes("새 답.") && !p.texts().some((t) => /늦은|멈췄어/.test(t)), p.texts().join("|"));
});

test("작업이 도는 동안 새 말을 보내도 앞 작업의 결과는 한 번 보이고, 늦은 문장과 끊김 안내는 보이지 않는다(PR #172 R1-2)", async () => {
  const say = { say: "응, 해 볼게.", dub: 1 }, late = { say: " 늦은 문장." }, end = (more) => ({ ok: true, live: true, dubbing: true, dub: 1, reply: "응, 해 볼게. 늦은 문장.", ...more });
  const count = (p, w) => p.texts().filter((t) => t.includes(w)).length;
  for (const [more, seen, unseen] of [
    [{ notice: "작업 완료: 앱 실행 · 메모장" }, ["작업 완료: 앱 실행 · 메모장"], []],
    [{ notice: "작업 안 함(실행 실패): 앱 실행 · 메모장\n열지 못했어" }, ["작업 안 함(실행 실패)"], []],
    [{ reply: "응, 해 볼게.\n검색 화면을 열었어.", added: "검색 화면을 열었어.", notice: "주소: https://a.example.com/" }, ["검색 화면을 열었어.", "주소: https://a.example.com/"], []],
    [{ notice: "승인 대기: 창 닫기", task: { id: 7, action: "창 닫기", why: "", choices: ["메모장"] } }, ["승인 대기: 창 닫기", "승인 칸은 닫혔어"], ["승인이 필요해", "실행: 메모장"]],
    [{ notice: "기억했어: 차\n답을 여기서 멈췄어.", cut: "답을 여기서 멈췄어." }, ["기억했어: 차"], ["답을 여기서 멈췄어."]],
    [{ notice: "답을 여기서 멈췄어.", cut: "답을 여기서 멈췄어." }, [], ["답을 여기서 멈췄어."]],
  ]) {
    const p = page(live([[[20, say], [100, late], [60, end(more)]], [[140, { say: "그래.", dub: 2 }], [10, { ok: true, live: true, dubbing: true, dub: 2, reply: "그래." }]]]));
    await rest(20); p.send("해 줘"); await rest(60); p.send("새 말"); await rest(400);
    for (const w of seen) assert.strictEqual(count(p, w), 1, w + " / " + p.texts().join(" | "));
    for (const w of [...unseen, "늦은 문장"]) assert.strictEqual(count(p, w), 0, w + " / " + p.texts().join(" | "));
    assert.strictEqual(count(p, "그래."), 1);
  }
  {  // 새 말이 없으면 지금처럼: 끊김 안내와 승인 칸이 보인다
    const p = page(live([[[20, say], [40, end({ reply: "응, 해 볼게.", notice: "답을 여기서 멈췄어.", cut: "답을 여기서 멈췄어.", task: { id: 7, action: "창 닫기", why: "", choices: ["메모장"], seconds: 1 } })]]]));  // seconds: 시험이 승인 칸의 2분을 기다리지 않게
    await rest(20); p.send("해 줘"); await rest(150); assert.strictEqual(count(p, "답을 여기서 멈췄어."), 1); assert.strictEqual(count(p, "실행: 메모장"), 1); assert.strictEqual(count(p, "승인 칸은 닫혔어"), 0);
  }
});

test("답이 오는 중에 연결이 끊기면 보인 문장은 남기고 알린다. 검색을 기다리는 동안에는 입력을 막는다(#168)", async () => {
  { const p = page(live([[[30, { say: "첫 답.", dub: 7 }], [30, "cut"]]])); await rest(20); p.send("안녕"); await rest(250); assert.ok(p.texts().includes("첫 답.") && p.texts().includes("서버에 연결하지 못했어."), p.texts().join("|")); }
  { const p = page(live([[[20, { say: "찾아볼게.", dub: 7 }], [20, { wait: true }], [150, { ok: true, live: true, first: "찾아볼게.", reply: "맑아.", dub: 8, dubStop: true, dubbing: true }]], []]));
    await rest(20); p.send("날씨"); await rest(100); p.send("끼어들기"); await rest(300); assert.strictEqual(p.order().split("chat").length, 2, p.order()); assert.deepStrictEqual(p.texts().filter((t) => /찾아볼게|맑아/.test(t)), ["찾아볼게.", "맑아."]); }
});

test("대사 없이 기억이나 알림 줄만 온 답은 안내만 그리고, 빈 말풍선도 소리도 없다(#168)", async () => {
  for (const [answer, notice] of [[{ ok: true, reply: "", notice: "기억함: 차", dubbing: true }, "기억함: 차"], [{ ok: true, live: true, reply: "", notice: "알림 만들기", dubbing: true }, "알림 만들기"]]) {
    const p = page(live([[[30, answer]]])); await rest(20); const before = p.texts().length; p.send("안녕"); await rest(200);
    assert.deepStrictEqual(p.texts().slice(before).filter((t) => !/^\d\d:\d\d$/.test(t)), ["YOU", "안녕", "시스템 안내", notice]); assert.strictEqual(p.order(), "open chat close");
  }
});

test("실제 앱에서 잴 때의 셈: 첫 소리, 빈 시간, 짧은 답과 긴 답(#168 SS-01·SS-02)", () => {
  const { summarize } = require("../sentence-time/probe.js");
  const s = summarize([{ sent: 1000, shown: 2500, chars: 20, sounds: [{ at: 3000, ms: 1000 }, { at: 4200, ms: 500 }, { at: 4700, ms: 500 }] }, { sent: 9000, shown: 9900, chars: 300, sounds: [{ at: 13000, ms: 1000 }, { at: 15500, ms: 100 }] }, { sent: 20000, chars: 5, sounds: [] }, { sent: 30000, chars: 0, sounds: [] }]);
  assert.deepStrictEqual(s.rows.map((r) => [r.long, r.shownMs, r.soundMs, r.gaps]), [[false, 1500, 2000, [200, 0]], [true, 900, 4000, [1500]], [false, null, null, []]]);
  assert.deepStrictEqual([s.short, s.long, s.slowestMs, s.silent, s.gaps], [{ count: 1, medianMs: 2000 }, { count: 1, medianMs: 4000 }, 4000, 1, { count: 3, within1s: 2, longestMs: 1500 }]);
});

// PR #172 R2-1: 첫 문장이 나간 뒤 앱이 오래 일한다. at 은 일을 시작한다고 알리는 때, 일은 멈추거나 endMs 가 되면 끝난다
const working = (chats, { at = 20, endMs = 5000 } = {}) => { let n = 0, on = false, over = false, asked = []; const base = talking({ parts: 2 });
  const server = async (u, b, note) => {
    if (u === "/api/job") { asked.push(b); if (b === "stop" && on) over = true; return { ok: true, line: on ? (over ? "멈추는 중이야" : "창이 보이면 이어서 할게") : "" }; }
    if (u !== "/api/chat") return base(u, b, note);
    if (n++) return feed(chats[n - 2]);
    return new ReadableStream({ async start(c) {
      const put = (line) => c.enqueue(new TextEncoder().encode(JSON.stringify(line) + "\n"));
      put({ say: "골라 볼게.", dub: 1 }); await rest(at); on = true; put({ wait: true });
      for (const t0 = performance.now(); performance.now() - t0 < endMs && !over;) await rest(10);
      await rest(40); on = false; put({ ok: true, live: true, dubbing: true, dub: 1, reply: "골라 볼게.", notice: over ? "작업 안 함: 유튜브" : "작업 완료: 유튜브" }); c.close();
    } });
  };
  return { server, asked }; };

test("앱이 오래 일하는 동안 진행 줄과 멈춤이 보이고, 누르면 멈추고, 끝나면 입력이 풀린다(PR #172 R2-1)", async () => {
  for (const stop of [true, false]) {
    const w = working([], { endMs: 600 }), p = page(w.server), count = (t) => p.texts().filter((x) => x.includes(t)).length;
    await rest(20); p.send("틀어 줘"); await rest(200);
    assert.ok(!p.part("working").hidden && !p.part("job-stop").hidden && p.part("working-text").textContent === "창이 보이면 이어서 할게", p.part("working-text").textContent);
    p.send("새 말"); assert.strictEqual(count("새 말"), 0);  // 일하는 동안은 입력을 막는다
    if (stop) { p.click("job-stop"); await rest(200); assert.ok(w.asked.includes("stop")); } else await rest(700);
    assert.ok(p.part("working").hidden && p.part("job-stop").hidden); assert.strictEqual(count(stop ? "작업 안 함: 유튜브" : "작업 완료: 유튜브"), 1);
    await rest(200); assert.ok(!p.order().includes("stop") && p.order().split(" ").filter((x) => x === "end").length === 2, p.order());  // 첫 문장의 소리는 끝까지 난다
    p.part("message-input").value = "다음"; p.part("message-input").fire("input"); assert.strictEqual(p.part("send-button").disabled, false);
  }
});

test("일을 시작한다는 알림보다 먼저 보낸 말이 있어도 앞 일의 진행 줄과 멈춤이 남는다(PR #172 R2-1)", async () => {
  const w = working([[[20, { ok: true, system: true, reply: "도움말", dubbing: true }]]], { at: 100 }), p = page(w.server), count = (t) => p.texts().filter((x) => x.includes(t)).length;
  await rest(20); p.send("틀어 줘"); await rest(40); p.send("/help"); await rest(250); assert.strictEqual(count("도움말"), 1);
  assert.ok(!p.part("working").hidden && !p.part("job-stop").hidden && p.part("working-text").textContent === "창이 보이면 이어서 할게", p.part("working-text").textContent);
  p.part("message-input").value = "다음"; p.part("message-input").fire("input"); assert.strictEqual(p.part("send-button").disabled, false);  // 새 말은 할 수 있다
  p.click("job-stop"); await rest(200); assert.ok(p.part("working").hidden && p.part("job-stop").hidden); assert.strictEqual(count("작업 안 함: 유튜브"), 1);
});
