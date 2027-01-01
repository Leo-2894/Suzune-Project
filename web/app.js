// 채팅 화면. 인라인 스크립트 없이 /app.js 만 쓴다(서버가 CSP 로 막는다). 외부 주소를 부르지 않는다.
// 화면 구성은 CPP_A web/index.html 을 따르되, 이 저장소 서버가 하는 일(채팅, 상태)만 연결한다. 준비 중인 요소는 disabled 라 아무 호출도 하지 않는다.
// 대화 답 한 건(/api/chat)을 화면 줄 [종류, 이름, 글, 지문] 로 바꾼다. 창 없이 시험하려고 밖에 둔다(tools/web-check/app.test.js).
function chatLines(j, who) {
  const out = [];
  const told = !!j.live;  // 첫 답은 문장마다 이미 보였다(Issue #168)
  if (j.first && !j.system && !told) out.push(["assistant", who, j.first]);  // 대화로 검색을 부탁했을 때 검색 전의 첫 답(#126 범위 0-2)
  if (j.ok && j.system) out.push(["result", "시스템 안내", j.reply]);
  else if (j.ok) { if (j.reply && (!told || j.first)) out.push(["assistant", who, j.reply, j.scene]); }  // 대사 없이 작업만 온 답도 정상이다(PR #123 R2-1)
  else out.push(["result failed", "실패", j.error || "알 수 없는 오류"]);
  if (j.notice) out.push(["result", "시스템 안내", j.notice]);
  return out;
}
// 새 입력으로 멈춘 답의 마지막 줄에서 보일 것: 이미 한 일의 결과뿐이다(PR #172 R1-2). 늦게 온 문장과 끊김 안내는 보이지 않는다
function lateLines(j, who) {
  const out = [], notice = (j.notice || "").split("\n").filter((l) => l !== j.cut).join("\n");
  if (j.added) out.push(["assistant", who, j.added]);
  if (notice) out.push(["result", "시스템 안내", notice]);
  if (j.task) out.push(["result", "시스템 안내", "다음 입력이 와서 이 승인 칸은 닫혔어. 하지 않았으니 필요하면 다시 부탁해 줘."]);
  return out;
}
// 문장마다 오는 답(Issue #168): 한 줄에 JSON 하나. 문장({say} 또는 {wait})마다 each 를 부르고, 맨 마지막 줄(/api/chat 의 답)을 돌려준다. 그 줄 없이 끊기면 던진다
async function readLive(body, each) {
  const reader = body.getReader(), text = new TextDecoder();
  let left = "", last = null;
  for (;;) {
    const { done, value } = await reader.read();
    left += done ? text.decode() : text.decode(value, { stream: true });
    for (let at; (at = left.indexOf("\n")) >= 0; left = left.slice(at + 1)) { const j = JSON.parse(left.slice(0, at)); if ("ok" in j) last = j; else each(j); }
    if (done) break;
  }
  if (!last) throw new Error("live");
  return last;
}
// 긴 목록을 접어 둘 안내 줄(Issue #142 §4-3 폴더 정리의 파일별 목록). "▼ "로 시작하는 줄부터 끝까지를 접는다. 없으면 null
function foldText(text) {
  if (typeof text !== "string") return null;
  const at = text.startsWith("▼ ") ? 0 : text.indexOf("\n▼ ") + 1;
  if (at === 0 && !text.startsWith("▼ ")) return null;
  const rest = text.slice(at), cut = rest.indexOf("\n");
  return { head: text.slice(0, at).replace(/\n$/, ""), label: (cut < 0 ? rest : rest.slice(0, cut)).slice(2), body: cut < 0 ? "" : rest.slice(cut + 1) };
}
// 웹 검색 답 아래에 붙일 출처(Issue #121 ④). 검색어 줄과 http(s) 주소 목록이다. 출처·검색어가 없으면 null.
function sourceBlock(j) {
  const urls = (j.sources || []).filter((u) => typeof u === "string" && /^https?:\/\/\S+$/.test(u));
  const queries = (j.queries || []).filter((q) => typeof q === "string" && q);
  if (!urls.length && !queries.length && !j.small) return null;
  return { queries: queries.length ? "검색어: " + queries.join(" · ") : "", urls, ...(j.small ? { small: j.small } : {}) };  // small: 딥 서치의 호출 수(#177)
}
// 최저가 찾기의 표와 단추(Issue #177 §4). 앱이 정한 값과 차례를 그대로 그리고 여기서 고르거나 세우지 않는다. 표가 없는 답이면 null.
const BOARD_HEAD = ["판매처", "물건값", "배송비", "합계", "상태", "본 시각", "확인", "링크"];
function boardBlock(j) {
  const b = j && j.board, link = (u) => typeof u === "string" && /^https?:\/\/\S+$/.test(u);
  if (!b || !Array.isArray(b.sections)) return null;
  const rows = (v) => (v || []).filter((r) => link(r.url)).map((r) => ({ name: r.name, url: r.url, cells: [r.seller, r.price, r.ship, r.total, r.state, r.seen, r.check] }));
  const parts = [];
  for (const s of b.sections) for (const [title, list, first] of [[s.title, s.rows, s.first], ["더 싸게 나온 곳이 있는데 확인은 못 했어", s.cheaper], ["너무 싸서 의심됨", s.weird], ["같은 모델인지 모름", s.unsure]]) {
    const r = rows(list); if (r.length) parts.push({ title, first: !!first, rows: r });
  }
  const buttons = (b.buttons || []).filter((x) => x.name && link(x.url));
  return parts.length || buttons.length ? { item: b.item || "", parts, note: b.note || "", buttons } : null;
}
// 먼저 말 걸기·알림(Issue #126 범위 3)의 poll 응답 한 건을 화면 줄로 바꾼다. 때가 된 알림과 말 걸기 답만 그린다.
function proactiveLines(j, who) {
  if (!j || !j.ok) return [];
  const out = j.missed ? [["result reminder", "알림", j.missed]] : [];  // 앱이 꺼져 있던 동안 지난 알림(Issue #131 §6)
  for (const f of j.fired || []) out.push(["result reminder", f.wait ? "기다리기" : f.watch ? "지켜보기" : "알림", f.text]);  // 기다렸다가 이어서 하기(Issue #142 §4-1)
  if (j.talk && j.talk.reply) out.push(["assistant", who, j.talk.reply, j.talk.scene]);
  return out;
}
// 지켜보기(Issue #159)의 설정 화면 안내 한 줄. 읽지 못하는 값은 살피지 않는다고 적는다
function watchNote(w) {
  if (!w || !w.on) return "";
  return w.pc && (w.unread || []).length ? "읽지 못해서 살피지 않는 것: " + w.unread.join(", ") : "";
}
// PC 끄기·절전 전 60초 세기(Issue #142 §4-1)의 한 줄. 세는 중이 아니면 빈 글
function powerText(p) { return p && p.left > 0 ? p.left + "초 뒤 PC를 " + (p.off ? "끌게." : "절전 모드로 할게.") + " 멈추려면 취소를 눌러." : ""; }
// 할 일 하나(Issue #139 §4-3)에 보일 단추 [보낼 말, 이름]. 아직 물을 때가 아니면 "30분 뒤"는 없고, 답한 것은 되돌리기만 있다.
function choreButtons(c) {
  if (c.state !== "open") return [["undo", "되돌리기"]];
  return c.asked ? [["done", "했어"], ["later", "30분 뒤"], ["skip", "오늘은 안 해"]] : [["done", "했어"], ["skip", "오늘은 안 해"]];
}
// 응답 한 건에서 단추를 보일 할 일: 방금 물은 것, 놓친 것과 답에 딸린 것
function choresOf(j) { return j && j.ok ? (j.fired || []).filter((f) => f.chore).map((f) => f.chore).concat(j.chores || []) : []; }
// 새 줄이 왔을 때 아래로 내려갈지. 사용자가 직접 위로 올렸을 때만 멈춘다. 그림 칸이 열려 대화 칸이 줄어든 것은 올린 것이 아니다(#131 결정 7726925383 §3-2).
function follower(log) {
  let on = true, last, high, wide;
  const seen = () => { last = log.scrollTop; high = log.clientHeight; wide = log.clientWidth; };
  seen();
  // 스크롤 신호는 늦게 온다(Issue #157). 새 줄로 내려간 직후 승인 칸이나 창 크기로 칸이 바뀌면 맨 아래가 아니어도 사용자가 올린 것이 아니다.
  // shortcut: 칸이 바뀐 그 순간(한 화면 갱신)에 200px 안으로 올린 것은 놓친다. 다음에 올리면 멈춘다
  log.addEventListener("scroll", () => {
    const same = log.clientHeight === high && log.clientWidth === wide, bottom = log.scrollHeight - log.scrollTop - log.clientHeight < 40;
    on = bottom || (on && log.scrollTop >= last - (same ? 8 : 200));  // 8px: 글의 폭이 바뀔 때 브라우저가 스스로 맞추는 만큼
    const from = last; seen();
    if (on && same && !bottom) last = Math.max(from, last);  // 조금씩 올린 것도 쌓이면 올린 것이다
  });
  if (typeof ResizeObserver !== "undefined") new ResizeObserver(seen).observe(log);
  return () => on;
}
// 하는 일의 진행 한 줄과 멈춤(Issue #139 §3). ask(본문) 는 /api/job, view(줄) 는 그리기다. 줄이 비면 평소 문구로 돌아가고 멈춤 단추를 숨긴다.
function jobWatcher(ask, view, every = 700) {
  let timer = null, run = 0;
  const look = async (body, mine) => {
    try { const j = await ask(body); if (mine === run && timer) view((j && j.ok && j.line) || ""); } catch (_) { /* 다음 번에 다시 묻는다 */ }
  };
  return {
    start() { if (timer) return; const mine = ++run; timer = setInterval(() => look("", mine), every); },
    end() { clearInterval(timer); timer = null; ++run; view(""); },
    stop() { return look("stop", run); },
  };
}
// 더빙의 소리 내기(Issue #158). 출력 하나를 열어 두고 조각마다 그 위에서 튼다. 조각마다 새로 열면 여는 시간이 들고, 쉬던 소리 장치가 깨는 동안 앞소리가 묻힐 수 있다.
// open: 답을 기다리는 동안 미리 연다. 들리지 않는 아주 작은 신호(-80dB)만 흘려 장치를 깨워 둔다. hush: 틀던 것만 바로 멈추고 출력은 둔다. close: 틀던 것을 바로 멈추고 출력을 닫는다. 말하지 않을 때는 열려 있지 않다.
// shortcut: 막 열었을 때의 첫 소리는 연 지 wakeMs 가 될 때까지 기다린다. 장치가 깨는 데 걸리는 시간은 재지 못해 어림한 값이다. 앞이 끊긴다는 말이 또 나오면 늘린다
// lips: 입을 움직일 수 있으면 벌림(true)과 다뭄(false)을 받는 함수를 준다. 소리를 재지 못해도 소리는 그대로 난다(Issue #161)
function voicePlayer(make, wakeMs = 250, lips = () => null) {
  let ctx = null, halt = null;
  const open = () => {
    if (ctx) return;
    ctx = make();
    const quiet = ctx.createConstantSource(); quiet.offset.value = 0.0001; quiet.connect(ctx.destination); quiet.start();
    ctx.resume().catch(() => {});
  };
  const hush = () => { if (halt) halt(); };
  const close = () => { hush(); const c = ctx; ctx = null; if (c) c.close().catch(() => {}); };
  // 끝나거나 중단되면 resolve, 재생할 수 없으면 reject. started 는 소리가 나기 시작하는 때(performance.now 기준)를 받는다
  const play = async (bytes, started) => {
    open();
    const c = ctx; let node = null, timer = 0, live = true, end, shut = () => {};
    const over = new Promise((resolve, reject) => { end = (failed) => { if (!live) return; live = false; halt = null; clearTimeout(timer); shut(); if (node) node.stop(); if (failed) reject(new Error("play")); else resolve(); }; });
    halt = () => end(false);
    timer = setTimeout(() => end(true), 3000);  // 출력을 열지 못하면 여기서 끝난다
    Promise.all([c.decodeAudioData(bytes), c.resume()]).then(([sound]) => {
      if (!live) return;
      const at = Math.max(c.currentTime, wakeMs / 1000), wait = (at - c.currentTime) * 1000;
      node = c.createBufferSource(); node.buffer = sound; node.connect(c.destination); node.onended = () => end(false); node.start(at);
      clearTimeout(timer); timer = setTimeout(() => end(true), wait + sound.duration * 1000 + 3000);  // 장치가 사라지면 끝났다는 알림이 오지 않는다
      if (started) started(performance.now() + wait);
      try { const say = lips(); if (say) shut = followMouth(mouthTimes(sound.getChannelData(0), sound.sampleRate), () => c.currentTime - at - (c.outputLatency || 0), say); } catch (_) { /* 입만 움직이지 않는다 */ }
    }).catch(() => end(true));
    return over;
  };
  return { open, hush, close, play };
}
// 소리의 크기로 입을 벌리고 다무는 때를 정한다: [초, 벌림]의 줄. 0.05초마다 크기를 재고, 이 소리의 큰 곳에 견주어 크면 벌리고 작으면 다문다. 마지막은 늘 다뭄이다.
// 틀기 전에 풀어 둔 소리가 통째로 있으므로 미리 재 둔다. 트는 동안 화면 장마다 재지 않아도 된다
function mouthTimes(data, rate) {
  const step = Math.max(1, Math.round(rate * 0.05)), loud = [], out = [];
  for (let i = 0; i < data.length; i += step) { let sum = 0; const n = Math.min(step, data.length - i); for (let k = i; k < i + n; k++) sum += data[k] * data[k]; loud.push(Math.sqrt(sum / n)); }
  const top = [...loud].sort((a, b) => a - b)[Math.floor(loud.length * 0.9)] || 0, up = Math.max(0.01, top * 0.5), down = Math.max(0.007, top * 0.3);
  let open = false, since = -2;
  loud.forEach((v, i) => { if (i - since >= 2 && (open ? v < down : v > up)) { open = !open; since = i; out.push([i * step / rate, open]); } });  // 0.1초보다 잦게 바꾸지 않는다
  if (open) out.push([data.length / rate, false]);
  return out;
}
// 그 줄을 재생 시각(now, 초)에 맞춰 say 로 알린다. 돌려주는 함수를 부르면 바로 다물고 끝난다
function followMouth(times, now, say) {
  let i = 0, timer = 0;
  const next = () => {
    const t = now(); let open = null;
    while (i < times.length && times[i][0] <= t + 0.005) open = times[i++][1];
    if (open !== null) say(open);
    if (i < times.length) timer = setTimeout(next, Math.max(5, (times[i][0] - t) * 1000));
  };
  next();
  return () => { clearTimeout(timer); i = times.length; say(false); };
}
// 눈 깜빡임. 켜져 있는 동안 3~6초마다 show(true)와 0.15초 뒤 show(false)를 부른다. 앞의 간격들과 0.02초 넘게 다르게 고른다
function blinker(show, random = Math.random, wait = setTimeout, drop = clearTimeout) {
  let on = false, timer = 0, back = 0; const past = [];
  const plan = () => {
    let gap; do gap = 3000 + random() * 2900; while (past.some((g) => Math.abs(g - gap) < 20));
    past.push(gap); if (past.length > 20) past.shift();
    timer = wait(() => { plan(); show(true); back = wait(() => show(false), 150); }, gap);
  };
  return (want) => { if (want === on) return; on = want; if (on) plan(); else { drop(timer); drop(back); } };
}
// 출처 목록의 틀. 딥 서치의 답은 번호로 출처를 가리켜서 번호 목록이다
function sourceList(doc, b) {
  const l = doc.createElement(b.small ? "ol" : "ul");
  l.setAttribute("aria-label", "출처 주소 " + b.urls.length + "개");
  return l;
}
if (typeof module !== "undefined") module.exports = { voicePlayer, mouthTimes, blinker, chatLines, lateLines, readLive, foldText, sourceBlock, sourceList, boardBlock, proactiveLines, watchNote, powerText, choreButtons, choresOf, follower, jobWatcher };

typeof document !== "undefined" && (() => {
  let token = new URLSearchParams(location.hash.slice(1)).get("token") || window.__suzuneToken || "";  // 자체 창(셸)은 주소 대신 스크립트로 토큰을 넣는다
  try { if (token) sessionStorage.setItem("suzuneToken", token); else token = sessionStorage.getItem("suzuneToken") || ""; } catch (e) {}  // F5 새로고침 뒤에도 같은 창에서 이어 쓴다
  history.replaceState(null, "", location.pathname);  // 주소창·기록에 토큰을 남기지 않는다

  const $ = (id) => document.getElementById(id);
  const log = $("messages"), input = $("message-input"), form = $("chat-form"), send = $("send-button"), count = $("byte-count"),
        toBottom = $("scroll-bottom"), working = $("working"), errorBar = $("error");
  const enc = new TextEncoder();
  let maxBytes = 4000, name = "", busy = false;  // 서버 상태를 받기 전의 기본값. 서버 상한과 같은 값이다. name 은 고른 캐릭터의 이름
  let choosing = false, restarting = false;  // 캐릭터를 아직 고르지 않음, 바꾸려고 다시 시작하는 중

  const bytes = (s) => enc.encode(s).length;
  const atBottom = follower(log);
  const hhmm = () => new Date().toLocaleTimeString("ko-KR", { hour: "2-digit", minute: "2-digit", hour12: false });

  function updateCount() {
    const n = bytes(input.value.replace(/\s+$/, ""));
    count.textContent = n.toLocaleString("en-US") + " / " + maxBytes.toLocaleString("en-US");
    count.classList.toggle("over", n > maxBytes);
    send.disabled = busy || n === 0 || n > maxBytes;
  }

  function add(cls, who, text, scene, before) {  // before: 이 줄의 앞에 넣는다. 없으면 맨 아래
    const follow = atBottom() || cls === "user";
    const d = document.createElement("div"); d.className = "entry " + cls;
    if (cls.includes("failed")) d.setAttribute("role", "alert");
    const head = document.createElement("div"); head.className = "entry-head";
    const w = document.createElement("span"); w.className = "speaker"; w.textContent = who;
    const t = document.createElement("time"); t.textContent = hhmm();
    head.append(w, t);
    const fold = cls.startsWith("result") ? foldText(text) : null;
    const p = document.createElement("p"); p.className = "speech"; p.textContent = fold ? fold.head : text;
    d.appendChild(head);
    if (scene) { const s = document.createElement("p"); s.className = "scene"; s.textContent = scene; d.appendChild(s); }  // 모델 글은 글자로만 넣는다
    if (!fold || fold.head) d.appendChild(p);
    if (fold) {  // 파일별 목록은 접어 두고 누르면 펼친다
      const box = document.createElement("details"), sum = document.createElement("summary"), body = document.createElement("p");
      box.className = "fold"; sum.textContent = fold.label; body.className = "speech"; body.textContent = fold.body;
      box.append(sum, body); d.appendChild(box);
    }
    log.insertBefore(d, before || null);
    if (follow) { log.scrollTop = log.scrollHeight; toBottom.hidden = true; } else toBottom.hidden = false;
    return p;
  }
  function rewrite(p, text) {  // 문장마다 오는 답을 같은 줄에 잇는다
    const follow = atBottom();
    p.textContent = text;
    if (follow) log.scrollTop = log.scrollHeight; else toBottom.hidden = false;
  }

  // 할 일의 답 단추(Issue #139 §4-3). 누르면 그 줄이 앱이 저장한 결과로 바뀐다. 실패하면 이유를 보이고 단추는 남는다
  function addChores(list) {
    if (!list.length) return;
    const follow = atBottom(), box = document.createElement("div"); box.className = "entry chores";
    for (const c of list) {
      const row = document.createElement("div"), text = document.createElement("span"); row.className = "chore"; text.setAttribute("role", "status");
      const draw = (now, say) => {
        text.textContent = say; row.replaceChildren(text);
        for (const [verb, label] of choreButtons(now)) {
          const b = document.createElement("button"); b.type = "button"; b.textContent = label; b.setAttribute("aria-label", c.text + ": " + label);
          b.addEventListener("click", async () => {
            for (const x of row.querySelectorAll("button")) x.disabled = true;  // 두 번 누르지 않는다
            const j = await talkPost("chore " + verb + " " + c.id + " " + c.at);
            if (j && j.ok) draw(j.chore, j.say); else draw(now, c.text + " · " + ((j && j.error) || "서버에 연결하지 못했어."));
            const first = row.querySelector("button"); if (first) first.focus();
          });
          row.appendChild(b);
        }
      };
      draw(c, c.text); box.appendChild(row);
    }
    log.appendChild(box);
    if (follow) log.scrollTop = log.scrollHeight; else toBottom.hidden = false;
  }

  // PC 끄기·절전 세기(Issue #142 §4-1): 한 줄과 취소 단추. 서버가 세고, 화면은 poll 마다 남은 초를 고친다
  let powerRow = null;
  function showPower(p) {
    const text = powerText(p);
    if (!text) { if (powerRow) { powerRow.remove(); powerRow = null; } return; }
    if (!powerRow || powerRow.dataset.id !== String(p.id)) {
      if (powerRow) powerRow.remove();
      powerRow = document.createElement("div"); powerRow.className = "entry chores"; powerRow.dataset.id = String(p.id);
      const span = document.createElement("span"), b = document.createElement("button");
      span.setAttribute("role", "status"); b.type = "button"; b.textContent = "취소"; b.setAttribute("aria-label", "PC 끄기 취소");
      b.addEventListener("click", async () => {
        b.disabled = true;
        const j = await talkPost("power-cancel " + p.id);
        span.textContent = (j && (j.say || j.error)) || "서버에 연결하지 못했어."; b.remove(); powerRow = null;
      });
      powerRow.append(span, b); log.appendChild(powerRow);
      if (atBottom()) log.scrollTop = log.scrollHeight;
    }
    powerRow.querySelector("span").textContent = text;
  }

  // 출처 목록(Issue #121 ④). 주소를 누르면 서버가 기본 브라우저로 연다(이 창은 앱 밖으로 이동하지 않는다). 서버는 검색 결과로 받은 주소만 연다.
  async function openLink(u) {
    let r; try { r = await post("/api/open", u); } catch (_) { r = { ok: false, error: "서버에 연결하지 못했어." }; }
    if (!r.ok) showError(r.error || "주소를 열지 못했어.");
  }
  function linkTo(u, text) {
    const a = document.createElement("a"); a.href = u; a.textContent = text; a.title = "기본 브라우저로 열기";
    a.addEventListener("click", (e) => { e.preventDefault(); openLink(u); });
    return a;
  }
  // 최저가 찾기의 표(Issue #177 §4). 링크와 단추는 누를 때만 연다
  function addBoard(j) {
    const b = boardBlock(j); if (!b) return;
    const make = (tag, text, cls) => { const e = document.createElement(tag); if (text) e.textContent = text; if (cls) e.className = cls; return e; };
    const follow = atBottom(), d = make("div", "", "entry result board"), head = make("div", "", "entry-head");
    head.appendChild(make("span", "찾은 값: " + b.item, "speaker")); d.appendChild(head);
    for (const p of b.parts) {
      const wrap = make("div", "", "board-scroll"), t = make("table"), h = make("tr"); wrap.tabIndex = 0; wrap.setAttribute("role", "region"); wrap.setAttribute("aria-label", p.title);
      t.appendChild(make("caption", p.title));
      for (const c of BOARD_HEAD) { const th = make("th", c); th.scope = "col"; h.appendChild(th); }
      t.appendChild(h);
      p.rows.forEach((r, i) => {
        const tr = make("tr", "", p.first && i === 0 ? "first" : "");
        r.cells.forEach((c, n) => { const td = make("td", (p.first && i === 0 && n === 0 ? "1위 " : "") + c); if (n === 0) td.appendChild(make("small", r.name)); tr.appendChild(td); });
        const td = make("td"), a = linkTo(r.url, "열기"); a.setAttribute("aria-label", r.cells[0] + " 열기"); td.appendChild(a); tr.appendChild(td); t.appendChild(tr);
      });
      wrap.appendChild(t); d.appendChild(wrap);
    }
    if (b.note) d.appendChild(make("p", b.note, "board-note"));
    if (b.buttons.length) {
      const row = make("div", "", "board-buttons");
      for (const x of b.buttons) { const e = make("button", x.name); e.type = "button"; e.title = "기본 브라우저로 열기"; e.addEventListener("click", () => openLink(x.url)); row.appendChild(e); }
      d.appendChild(row);
    }
    log.appendChild(d);
    if (follow) { log.scrollTop = log.scrollHeight; toBottom.hidden = true; } else toBottom.hidden = false;
  }
  function addSources(j) {
    addBoard(j);
    const b = sourceBlock(j);
    if (!b) return;
    const follow = atBottom();
    const d = document.createElement("div"); d.className = "entry result sources";
    const head = document.createElement("div"); head.className = "entry-head";
    const w = document.createElement("span"); w.className = "speaker"; w.textContent = "출처";
    head.appendChild(w); d.appendChild(head);
    if (b.queries) { const q = document.createElement("p"); q.className = "speech"; q.textContent = b.queries; d.appendChild(q); }
    if (b.urls.length) {
      const ul = sourceList(document, b);
      for (const u of b.urls) {
        const li = document.createElement("li"); li.appendChild(linkTo(u, u)); ul.appendChild(li);
      }
      d.appendChild(ul);
    }
    if (b.small) { const p = document.createElement("p"); p.className = "call-count"; p.textContent = b.small; d.appendChild(p); }
    log.appendChild(d);
    if (follow) { log.scrollTop = log.scrollHeight; toBottom.hidden = true; } else toBottom.hidden = false;
  }

  // ---- 일본어 더빙 ----
  // 답을 보인 뒤에 읽을 일본어(/api/dub)와 조각별 음성(/api/dub/audio)을 요청해 차례로 튼다. dubRun 이 바뀌면 늦게 온 결과를 버린다.
  const dubBar = $("dub"), dubText = $("dub-text"), dubStopButton = $("dub-stop");
  let dubRun = 0, dubbing = false;  // dubbing: 지금 답을 더빙으로 읽는가(서버가 알려 준다)
  const player = voicePlayer(() => new AudioContext(), undefined, () => (parts.mouth ? setMouth : null));
  let awaiting = false;  // 답을 기다리며 출력을 열어 두었다. 그동안 다른 소리가 끝나거나 멈춰도 출력은 닫지 않는다
  const quiet = () => (awaiting ? player.hush() : player.close());
  const wake = () => { try { player.open(); } catch (_) { /* 틀 때 실패를 보인다 */ } };
  let listenState = null;  // 호출 대기 상태(아래 호출 대기 부분이 채운다)
  function showDub(text, active) {
    dubBar.hidden = !text; dubText.textContent = text; dubStopButton.hidden = !active;
    dubBar.classList.toggle("failed", !!text && !active);
    if (!active) { setSpeaking(false); quiet(); }  // 끝, 중단, 실패
  }
  function stopDub() {
    dubRun++;
    showDub("", false);
  }
  async function dubAudio(id, part) {
    const r = await fetch("/api/dub/audio", { method: "POST", headers: { "Authorization": "Bearer " + token, "Content-Type": "text/plain; charset=utf-8" }, body: id + " " + part });
    if ((r.headers.get("content-type") || "").startsWith("audio/")) return { ok: true, blob: await r.blob() };
    return r.json();
  }
  const playBlob = async (blob, started) => player.play(await blob.arrayBuffer(), started);
  // sent 는 답을 부탁한 때. 있으면 답이 보인 때와 첫 소리가 난 때를 서버에 알려 /debug 에 남긴다
  async function playDub(id, sent) {
    wake();
    const shown = performance.now(), run = ++dubRun, lost = { ok: false, error: "음성 실패: 서버에 연결하지 못했어." };
    const fail = (r) => showDub(r.cancelled ? "" : r.error || "음성 실패", false);
    showDub("일본어 음성 준비 중…", true);
    const t = await post("/api/dub", String(id)).catch(() => lost);
    if (run !== dubRun) return;
    if (!t.ok) return fail(t);
    let next = dubAudio(id, 0).catch(() => lost);
    const parts = t.live ? Infinity : t.parts;  // 일본어가 아직 오는 중이면 몇 조각인지 모른다. 다 읽으면 서버가 끝을 알린다
    for (let i = 0; i < parts; i++) {
      const part = await next;
      if (run !== dubRun) return;
      if (!part.ok) return fail(part);
      next = i + 1 < parts ? dubAudio(id, i + 1).catch(() => lost) : null;  // 재생하는 동안 다음 조각을 만든다
      showDub("일본어 음성 재생 중", true); setSpeaking(true);
      try { await playBlob(part.blob, i || sent === undefined ? undefined : (at) => { post("/api/dub/times", [id, Math.round(shown - sent), Math.round(at - sent)].join(" ")).catch(() => {}); }); } catch (_) { if (run === dubRun) showDub("음성 실패: 이 창에서 재생하지 못했어.", false); return; }
      if (run !== dubRun) return;
    }
    showDub("", false);
  }
  dubStopButton.addEventListener("click", () => { stopDub(); post("/api/dub/stop", "").catch(() => {}); });

  // ---- /fm 투명 모드 ----
  // 켜고 끄는 것은 앱 창이 정한다. 화면은 알림을 받아 모양만 바꾼다. 대화 기록은 그대로라 돌아오면 모두 보인다.
  const inFm = () => document.body.classList.contains("fm");
  let focusKey = "", keyError = "";  // 켜져 있는 동안의 앞으로 가져오기 단축키와 그 안내
  function setPlaceholder() {  // 단축키로 켜도 가로챈다는 점이 보이게 빈 입력칸에 적는다
    input.placeholder = restarting ? "다시 시작하는 중…" : choosing ? "먼저 캐릭터를 골라 줘…"
      : inFm() && focusKey ? focusKey + ": 앞으로 가져오기 (켜진 동안 다른 앱은 못 받아)" : (name ? name + "에게 " : "") + "말 걸기…";
  }
  function setFm(on) {
    if (!on) {
      focusKey = "";
      if (keyError && errorBar.textContent === keyError) showError("");
      keyError = "";
    }
    if (inFm() === on) return;
    document.body.classList.toggle("fm", on);
    if (!on) document.body.classList.remove("clear");
    if (on && micKeyNote && errorBar.hidden) showError(micKeyNote);  // 투명 모드에서도 음성 입력 단축키가 없는 이유와 대신 쓸 방법이 보인다
    setPlaceholder();
    log.scrollTop = log.scrollHeight; toBottom.hidden = true; input.focus();
  }
  // 투명 모드에서 창을 끌어 줄이거나 승인 칸이 떠서 대화 칸이 줄어도 맨 아래를 보고 있었으면 맨 아래에 둔다. 위로 올려 둔 자리는 건드리지 않는다(Issue #157)
  new ResizeObserver(() => { if (inFm() && atBottom()) log.scrollTop = log.scrollHeight; }).observe(log);
  window.chrome?.webview?.addEventListener("message", (e) => {
    const m = String(e.data);
    if (m === "fm:on" || m === "fm:off") setFm(m === "fm:on");
    else if (m === "fm:clear") document.body.classList.toggle("clear", inFm());  // 배경을 창이 비치게 그린다. 이 알림이 없으면 창 전체가 반투명한 모양이다
    else if (m === "fm:focus") input.focus();
    else if (m.startsWith("fm:key:")) { focusKey = m.slice(7); setPlaceholder(); }
    else if (m.startsWith("fm:key-error:")) { keyError = m.slice(13); showError(keyError); }
    else if (m.startsWith("fm:error:")) showError(m.slice(9));
    else if (m === "mic:start") toggleMic();  // 음성 입력 전역 단축키(기본 Ctrl+Alt+J). 듣는 중이면 멈춘다
    else if (m.startsWith("listen:call:")) called(m.slice(12));  // 호출 대기가 이름을 들었다(창은 이미 앞으로 나왔다)
    else if (m === "listen:changed") refreshListen();  // 호출 대기 단축키(기본 Ctrl+Alt+L)
    else if (m === "view:min" || m === "view:back") { away = m === "view:min"; drawFx(); }  // 창을 최소화하거나 되돌렸다
    else if (m === "talk:poll") pollTalk();  // 자체 창의 타이머(5초): 창을 최소화해도 늦춰지지 않는다
  });
  window.addEventListener("focus", () => { if (inFm()) input.focus(); });  // 다른 앱을 쓰다 입력창을 누르면 바로 입력한다
  // 답을 기다리는 중에도 돌아올 수 있게 입력 흐름(busy)을 거치지 않고 /n 명령을 보낸다. 서버의 같은 검사를 거친다.
  $("fm-close").addEventListener("click", () => post("/api/chat", "/n").catch(() => showError("서버에 연결하지 못했어. Alt+F4 로도 돌아갈 수 있어.")));

  // 캐릭터를 가리키는 문구는 고른 이름을 따른다. 앱 이름은 Suzune 이다.
  function setName(n) {
    name = n; $("persona-name").textContent = n || "Suzune"; $("title-name").textContent = n; $("title-separator").hidden = !n; setPlaceholder();
    $("working-text").textContent = (n ? n + "의 " : "") + "답을 정리하고 있어요";
    document.querySelector(".terminal-window").setAttribute("aria-label", (n || "Suzune") + " 채팅");
    $("avatar-img").alt = (n ? n + " " : "") + "아바타" + stillWord();
  }
  let apart = 0;  // 새 말에 밀려났지만 앱이 아직 하고 있는 앞 답의 일. 입력은 풀려 있어도 진행 줄과 "멈춤"은 남는다(PR #172 R2-1)
  function setBusy(b) { busy = b; updateCount(); showWork(); }
  function showWork() { const on = busy || apart > 0; working.hidden = !on; $("character-open").disabled = on; if (on) job.start(); else job.end(); }
  const job = jobWatcher((body) => post("/api/job", body), (line) => {
    $("working-text").textContent = line || (name ? name + "의 " : "") + "답을 정리하고 있어요";
    $("job-stop").hidden = !line; if (!line) $("job-stop").disabled = false;
  });
  $("job-stop").addEventListener("click", () => { $("job-stop").disabled = true; job.stop(); });  // 다음 단계 앞에서 멈춘다
  function showError(msg) { errorBar.hidden = !msg; errorBar.textContent = msg || ""; }

  async function post(path, body, extra, each) {  // each: 문장마다 오는 답(readLive)의 문장을 받는다
    const r = await fetch(path, { method: "POST", headers: { "Authorization": "Bearer " + token, "Content-Type": "text/plain; charset=utf-8", ...(extra || {}) }, body });
    const j = each && (r.headers.get("content-type") || "").startsWith("application/x-ndjson") ? await readLive(r.body, each) : await r.json();
    if (/^\/api\/(chat$|calibration\/|characters\/generate$)/.test(path)) refreshRequests();  // ChatGPT 요청 누적 수(Issue #87): 호출을 일으킬 수 있는 요청 뒤에 상태에서 다시 읽는다
    return j;
  }
  async function refreshRequests() {
    try {
      const r = await fetch("/api/status", { method: "POST", headers: { "Authorization": "Bearer " + token, "Content-Type": "text/plain; charset=utf-8" }, body: "" });
      showRequests((await r.json()).requests);
    } catch (_) { /* 표시만 못 갱신한다 */ }
  }
  function showRequests(n) {
    const has = Number.isInteger(n);
    $("requests").hidden = $("requests-divider").hidden = !has;
    if (has) $("requests").textContent = "요청 " + n + "회";
  }

  // ---- 아바타 패널. portrait.png 는 움직이지 않고, 더 넣은 그림이 있으면 그 위에 겹친다(Issue #161) ----
  const panel = $("avatar-panel"), avImg = $("avatar-img"), avEmpty = $("avatar-empty"), avNote = $("avatar-note");
  let avUrl = null, avLoaded = false;
  let avPath = "";
  const parts = {}, still = matchMedia("(prefers-reduced-motion: reduce)");  // parts: 잘라 둔 입, 눈, 얼굴 { part: 캔버스, box: 자리 }. still: Windows 에서 애니메이션 효과를 껐다
  const stillWord = () => (Object.keys(parts).length ? "" : " (정지 그림)");
  // 파일 검사를 통과해도 압축 데이터가 깨졌으면 브라우저가 그리지 못한다. 그때도 이유와 경로를 보인다.
  avImg.addEventListener("error", () => { avImg.hidden = true; avEmpty.hidden = false; avEmpty.textContent = "그림을 그리지 못했어(파일이 깨졌을 수 있어): " + avPath; avNote.hidden = true; dropParts(); });
  function setPanel(on) { panel.hidden = !on; $("avatar-open").setAttribute("aria-pressed", on ? "true" : "false"); drawFx(); }
  async function loadAvatar(a) {
    if (avLoaded) return;
    avLoaded = true;
    avPath = a.path || ""; headBox = a.head || null;
    if (!a.servable) { avImg.hidden = true; avEmpty.hidden = false; avEmpty.textContent = a.message || "그림이 없어."; avNote.hidden = true; return; }
    try {
      const r = await fetch("/avatar/portrait", { method: "POST", headers: { "Authorization": "Bearer " + token } });  // 고정 경로 하나. 파일 이름을 보내지 않는다
      if (!r.ok) throw new Error("avatar");
      if (avUrl) URL.revokeObjectURL(avUrl);
      avUrl = URL.createObjectURL(await r.blob());
      avImg.src = avUrl; avImg.hidden = false; avEmpty.hidden = true;
      avImg.style.paddingBottom = Math.round((a.bottom || 0) * 100) + "%";  // portrait.json framing.bottom: 하단 여백 비율
      const caption = (why) => {
        avImg.alt = (a.label ? a.label + " · " : "") + (name ? name + " " : "") + "아바타" + stillWord();
        const said = [a.message, a.credit ? "그림: " + a.credit : "", a.partsNote, ...why].filter(Boolean); avNote.hidden = !said.length; avNote.textContent = said.join(" · ");
      };
      drawFx(); caption([]);
      if (a.parts) loadParts(a.parts).then((why) => why && caption(why));
    } catch (_) { avImg.hidden = true; avEmpty.hidden = false; avEmpty.textContent = "그림을 불러오지 못했어."; avNote.hidden = true; }
  }
  // 더 넣은 그림에서 입, 눈, 얼굴 자리만 잘라 가장자리를 부드럽게 해 둔다. 그리지 못하는 그림은 그것만 빼고 이유를 돌려준다. 그사이 캐릭터를 바꾸면 null
  let partRun = 0;
  function dropParts() { partRun++; for (const key of Object.keys(parts)) delete parts[key]; eyesShut = mouthOpen = false; }
  async function loadParts(list) {
    const run = ++partRun, why = [];
    for (const [key, at] of Object.entries(list)) {
      try {
        const r = await fetch("/avatar/" + key, { method: "POST", headers: { "Authorization": "Bearer " + token } });
        if (!r.ok) throw new Error("part");
        const whole = await createImageBitmap(await r.blob());
        if (run !== partRun) { whole.close(); return null; }
        const cut = document.createElement("canvas"), w = whole.width, h = whole.height, box = { x: w * (at.x - at.rx), y: h * (at.y - at.ry), w: w * at.rx * 2, h: h * at.ry * 2 };
        cut.width = Math.max(1, Math.round(box.w)); cut.height = Math.max(1, Math.round(box.h));
        const g = cut.getContext("2d");
        g.drawImage(whole, -box.x * cut.width / box.w, -box.y * cut.height / box.h, w * cut.width / box.w, h * cut.height / box.h); whole.close();
        g.globalCompositeOperation = "destination-in"; g.translate(cut.width / 2, cut.height / 2); g.scale(cut.width / 2, cut.height / 2);
        const soft = g.createRadialGradient(0, 0, 0, 0, 0, 1); soft.addColorStop(0.7, "#000"); soft.addColorStop(1, "transparent"); g.fillStyle = soft; g.fillRect(-1, -1, 2, 2);
        parts[key] = { part: cut, box: { x: at.x - at.rx, y: at.y - at.ry, w: at.rx * 2, h: at.ry * 2 } };
      } catch (_) { if (run !== partRun) return null; why.push(key + ".png를 그리지 못했어(파일이 깨졌을 수 있어)"); }
    }
    drawFx();
    return why;
  }
  // ---- 아바타 위의 감정·상태 기호(Issue #58)와 겹친 입, 눈, 얼굴(Issue #161) ----
  // 그림 위의 투명한 캔버스에 그린다. portrait.png 는 바꾸지도 움직이지도 않는다. 바뀔 때만 다시 그린다.
  // 출처: CPP_A web/avatar2d.js 의 cueSpot, drawDrop, drawBubble, drawVoiceBars, drawCheekLines, drawVein, drawExclaim, drawWorry, drawSparkle, drawGloom.
  const fx = $("avatar-fx");
  const EMOTIONS = { shy: drawCheekLines, annoyed: drawVein, surprised: drawExclaim, concerned: drawWorry, pleased: drawSparkle, tired: drawGloom };
  const BIG = 1.5;  // 감정 기호 6종의 크기 배율(Issue #60). 생각 중·말하는 중 기호에는 곱하지 않는다
  let headBox = null, emotion = "", thinking = false, speaking = false;
  let away = false, eyesShut = false, mouthOpen = false;  // away: 창이 최소화되어 있다
  const blink = blinker((shut) => { eyesShut = shut; drawFx(); });
  function setMouth(open) { open = open && !still.matches; if (mouthOpen !== open) { mouthOpen = open; drawFx(); } }
  still.addEventListener("change", () => { mouthOpen = false; drawFx(); });
  document.addEventListener("visibilitychange", () => drawFx());
  function setEmotion(name) {  // 감정 기호는 다음 입력까지 남는다
    emotion = Object.prototype.hasOwnProperty.call(EMOTIONS, name) ? name : "";
    drawFx();
  }
  function setThinking(on) { thinking = on; drawFx(); }
  function setSpeaking(on) {
    speaking = on; drawFx();
    // 캐릭터가 말하는 동안 호출 대기는 마이크를 닫는다(VO-09). 서버는 재생 조각마다 받은 알림을 60초 동안 믿는다
    if (listenState && listenState.on) post("/api/voice/standby", on ? "speaking on" : "speaking off").catch(() => {});
  }
  function drawFx() {
    if (away || document.hidden) { eyesShut = false; return blink(false); }  // 최소화: 되돌리면 view:back 이 다시 그린다
    const ratio = Math.min(2, window.devicePixelRatio || 1);
    fx.width = Math.max(1, Math.round(fx.clientWidth * ratio)); fx.height = Math.max(1, Math.round(fx.clientHeight * ratio));  // 크기를 넣으면 지워진다
    const shown = !!headBox && !avImg.hidden && avImg.naturalWidth > 0 && fx.clientWidth > 0;  // 패널이 닫혔거나 그림이 없으면 그리지 않는다
    const bubble = thinking && !emotion;  // 커진 감정 기호와 말풍선은 한 화면에 그리지 않는다
    const bars = speaking && !parts.mouth;  // 입이 움직이면 음성 막대는 그리지 않는다
    const cues = shown ? [emotion, bubble ? "thinking" : "", bars ? "speaking" : ""].filter(Boolean) : [];
    fx.dataset.cues = cues.join(" ");  // 지금 그린 기호(검사용)
    const moving = shown && !!parts.eyes && !still.matches; blink(moving); if (!moving) eyesShut = false;
    const over = shown ? ["face-" + emotion, eyesShut ? "eyes" : "", mouthOpen ? "mouth" : ""].filter((key) => parts[key]) : [];  // 얼굴 위에 눈, 입
    if (over.length || fx.dataset.parts) fx.dataset.parts = over.join(" ");
    if (!cues.length && !over.length) return;
    // 그림이 실제로 그려지는 자리: 비율 유지, 아래 가운데 정렬, 아래 여백은 padding
    const pad = parseFloat(getComputedStyle(avImg).paddingBottom) || 0, w = avImg.clientWidth, h = avImg.clientHeight - pad;
    const scale = Math.min(w / avImg.naturalWidth, h / avImg.naturalHeight) * ratio, bw = avImg.naturalWidth * scale, bh = avImg.naturalHeight * scale;
    const x = (w * ratio - bw) / 2, y = h * ratio - bh, g = fx.getContext("2d");
    const f = { cx: x + bw * headBox.x, cy: y + bh * headBox.y, rx: bw * headBox.rx, ry: bh * headBox.ry, cheek: headBox.cheek, pad: 6 * ratio, width: fx.width };
    if (over.length) g.imageSmoothingQuality = "high";
    for (const key of over) { const { part, box } = parts[key]; g.drawImage(part, x + bw * box.x, y + bh * box.y, bw * box.w, bh * box.h); }
    if (emotion) EMOTIONS[emotion](g, f);
    if (bubble) drawBubble(g, f);
    if (bars) drawVoiceBars(g, f, emotion === "surprised" ? -1 : 1);  // 느낌표와 겹치지 않게
  }
  // 기호는 얼굴 위나 입 옆에 두지 않는다. 머리 위 빈자리를 쓰고, 없으면 눈높이의 머리 옆으로 민다.
  const inside = (f, x, half) => Math.min(Math.max(x, half + f.pad), f.width - half - f.pad);  // 가로로 패널 안에 둔다
  function cueSpot(f, side, size) {
    const room = Math.max(4, size);
    let x = f.cx + side * f.rx * 1.3, y = f.cy - f.ry * 1.35;
    if (y - room < f.pad) { y = f.cy - f.ry * 0.15; x = f.cx + side * f.rx * 1.55; }
    return { x: Math.min(Math.max(x, room + 2), f.width - room - 2), y: Math.max(y, room + f.pad) };
  }
  function drawBubble(g, f) {  // 생각 중
    const w = f.rx * 1.5, h = f.ry * 0.8, y = Math.max(f.cy - f.ry * 1.3, f.pad);
    let x = f.cx - f.rx * 1.2 - w;
    if (x < 4) x = f.cx + f.rx * 1.2;
    g.save();
    g.beginPath(); g.roundRect(x, y, w, h, h * 0.45);
    g.fillStyle = "rgba(18,24,26,.88)"; g.fill();
    g.lineWidth = Math.max(1.5, f.rx * 0.035); g.strokeStyle = "rgba(127,212,160,.9)"; g.stroke();
    g.fillStyle = "rgba(214,225,219,.95)";
    for (let i = 0; i < 3; ++i) { g.beginPath(); g.arc(x + w * (0.3 + 0.2 * i), y + h / 2, Math.max(2, h * 0.09), 0, Math.PI * 2); g.fill(); }
    g.restore();
  }
  function drawVoiceBars(g, f, side) {  // 말하는 중
    const unit = Math.max(3, f.rx * 0.09), spot = cueSpot(f, side, unit * 3);
    g.save(); g.fillStyle = "rgba(127,212,160,.9)";
    [0.55, 1, 0.7].forEach((k, i) => { const h = unit * 3.2 * k; g.fillRect(spot.x + i * unit * 1.6, spot.y - h / 2, unit, h); });
    g.restore();
  }
  function drawCheekLines(g, f) {  // 부끄러움: 두 뺨의 빗금
    const y = f.cy + f.ry * f.cheek, length = f.rx * 0.16 * BIG, gap = f.rx * 0.075 * BIG;
    g.save(); g.strokeStyle = "rgba(232,92,112,.85)"; g.lineWidth = Math.max(1.2, f.rx * 0.028) * BIG; g.lineCap = "round";
    for (const side of [-1, 1]) for (let i = -1; i <= 1; ++i) {
      const x = inside(f, f.cx + side * f.rx * 0.43, gap + length) + i * gap;  // 커진 만큼 바깥으로: 입 쪽 끝은 전과 같다
      g.beginPath(); g.moveTo(x - length * 0.35, y + length * 0.35); g.lineTo(x + length * 0.35, y - length * 0.35); g.stroke();
    }
    g.restore();
  }
  function drawVein(g, f) {  // 언짢음: 네 갈래 핏대
    const s = Math.max(5, f.rx * 0.17) * BIG, x = inside(f, f.cx - f.rx * 0.6 - s * 1.05, s * 1.05), y = Math.max(f.cy - f.ry * 0.95, s * 1.05 + f.pad);
    g.save(); g.strokeStyle = "rgba(224,70,80,.95)"; g.lineWidth = Math.max(1.6 * BIG, s * 0.26); g.lineCap = "round";
    for (const [dx, dy] of [[-1, -1], [1, -1], [1, 1], [-1, 1]]) {
      g.beginPath(); g.moveTo(x + dx * s * 0.25, y + dy * s * 1.05); g.quadraticCurveTo(x + dx * s * 0.25, y + dy * s * 0.25, x + dx * s * 1.05, y + dy * s * 0.25); g.stroke();
    }
    g.restore();
  }
  function drawExclaim(g, f) {  // 놀람: 느낌표
    const h = f.ry * 0.55 * BIG, w = Math.max(3, f.rx * 0.07) * BIG, spot = cueSpot(f, 1, h * 0.6), x = spot.x, y = spot.y - h * 0.5;
    g.save(); g.fillStyle = "rgba(235,240,244,.95)"; g.strokeStyle = "rgba(40,50,55,.65)"; g.lineWidth = Math.max(BIG, w * 0.2);
    g.beginPath(); g.moveTo(x - w, y); g.lineTo(x + w, y); g.lineTo(x + w * 0.45, y + h * 0.72); g.lineTo(x - w * 0.45, y + h * 0.72); g.closePath(); g.fill(); g.stroke();
    g.beginPath(); g.arc(x, y + h * 0.92, w * 0.72, 0, Math.PI * 2); g.fill(); g.stroke();
    g.restore();
  }
  function drawDrop(g, x, y, size) {
    g.save(); g.beginPath(); g.moveTo(x, y - size * 1.4);
    g.bezierCurveTo(x + size, y - size * 0.2, x + size * 0.9, y + size, x, y + size);
    g.bezierCurveTo(x - size * 0.9, y + size, x - size, y - size * 0.2, x, y - size * 1.4);
    g.fillStyle = "rgba(160,214,255,.92)"; g.fill();
    g.lineWidth = Math.max(BIG, size * 0.18); g.strokeStyle = "rgba(60,110,150,.85)"; g.stroke();
    g.beginPath(); g.arc(x - size * 0.3, y + size * 0.1, size * 0.22, 0, Math.PI * 2); g.fillStyle = "rgba(255,255,255,.85)"; g.fill();
    g.restore();
  }
  function drawWorry(g, f) {  // 걱정: 식은땀
    const s = Math.max(4, f.rx * 0.13) * BIG;
    drawDrop(g, inside(f, f.cx - f.rx * 1.12, s), Math.max(f.cy - f.ry * 0.45, s * 1.4 + f.pad), s);
  }
  function drawSparkle(g, f) {  // 누그러짐: 반짝임
    const r = Math.max(5, f.rx * 0.2) * BIG, x = inside(f, f.cx - f.rx * 0.95 - r, r), y = Math.max(f.cy - f.ry * 0.35, r + f.pad);
    g.save(); g.fillStyle = "rgba(255,240,190,.95)"; g.beginPath();
    for (let i = 0; i < 8; ++i) { const a = i / 8 * Math.PI * 2 - Math.PI / 2, k = i % 2 === 0 ? r : r * 0.28; g[i ? "lineTo" : "moveTo"](x + Math.cos(a) * k, y + Math.sin(a) * k); }
    g.closePath(); g.fill(); g.restore();
  }
  function drawGloom(g, f) {  // 지침: 이마의 그늘선
    const length = f.ry * 0.42 * BIG, top = Math.max(f.cy - f.ry * 0.3 - length, f.pad);  // 눈 쪽 끝은 두고 위로 늘린다
    g.save(); g.strokeStyle = "rgba(70,90,140,.7)"; g.lineWidth = Math.max(1.4, f.rx * 0.03) * BIG; g.lineCap = "round";
    const gap = f.rx * 0.13 * BIG, mid = inside(f, f.cx, gap * 2);
    for (let i = -2; i <= 2; ++i) { const x = mid + i * gap; g.beginPath(); g.moveTo(x, top); g.lineTo(x, top + length * (i % 2 === 0 ? 1 : 0.75)); g.stroke(); }
    g.restore();
  }
  avImg.addEventListener("load", drawFx);
  new ResizeObserver(drawFx).observe(fx);  // 창 크기, 패널 열고 닫기

  async function togglePanel(on) {
    try { const s = await post("/api/avatar", on ? "on" : "off"); if (s.ok) setPanel(s.avatarOn); } catch (_) {}
  }

  // ---- 캐릭터 목록과 전환(Issue #64) ----
  // 서버에 보내는 값은 목록의 식별자뿐이다. 바꾸면 앱이 다시 시작하므로 그 전에 경고창을 띄운다(기본 선택은 취소). 글은 글자로만 넣는다.
  const charDialog = $("character-dialog"), confirmDialog = $("character-confirm"), charOpen = $("character-open");
  let pendingId = "";
  function span(tag, text) { const e = document.createElement(tag); e.textContent = text; return e; }
  async function openCharacters() {
    if (busy || restarting || charDialog.open || confirmDialog.open) return;
    let j;
    try { j = await post("/api/characters", ""); } catch (_) { j = { ok: false, error: "서버에 연결하지 못했어." }; }
    if (!j.ok) return showError(j.error || "캐릭터 목록을 받지 못했어.");
    if (busy || charDialog.open || confirmDialog.open) return;
    const list = $("character-list"); list.replaceChildren();
    for (const c of j.items) {
      const li = document.createElement("li"), b = document.createElement("button"); b.type = "button"; b.dataset.id = c.id; b.disabled = !c.usable;
      if (c.id === j.current) b.setAttribute("aria-current", "true");
      const kind = (c.id === j.current ? "지금 캐릭터 · " : "") + (c.builtin ? "내장" : "추가한 폴더: " + c.id);
      b.append(span("span", c.name), span("small", c.usable ? kind : kind + " · " + c.reason));
      b.addEventListener("click", () => chooseCharacter(c, j.current));
      li.appendChild(b); list.appendChild(li);
    }
    const notes = (choosing ? ["처음 쓸 캐릭터를 골라 줘. 목록에 없으면 아래 '캐릭터 추가'로 만들어."] : []).concat(j.notes || []);
    $("character-note").textContent = notes.join("\n"); $("character-note").hidden = !notes.length;
    // 더빙은 캐릭터별 설정이다(Issue #79). 바꾸면 앱이 다시 시작한다
    const cur = j.items.find((c) => c.id === j.current), vt = $("voice-toggle");
    vt.hidden = !cur; voiceOn = !!(cur && cur.voice);
    vt.textContent = voiceOn ? "이 캐릭터 더빙 끄기" : "이 캐릭터 더빙 켜기";
    $("voice-pick").hidden = !cur;
    fillVoices(j); voiceNote(""); fillReading(cur);
    vt.title = "일본어 더빙(음성) 사용 여부. 바꾸면 앱이 다시 시작한다";
    installConfirming = false; refreshInstall();
    charDialog.showModal();
  }
  let voiceOn = false, voiceSaved = "", voiceEngine = false;
  const kokoroOptions = $("voice-preset").innerHTML;
  // VOICEVOX 가 있으면(Issue #113) 서버가 준 목소리 목록을, 없으면 전의 여섯 가지를 보인다. 크레딧과 약관 주소는 VOICEVOX 를 쓸 때만 보인다
  function fillVoices(j) {
    const cur = j.items.find((c) => c.id === j.current), select = $("voice-preset"), credits = $("voice-credit-list");
    voiceEngine = !!j.engine;
    select.innerHTML = kokoroOptions;
    credits.textContent = "";
    $("voice-credits").hidden = !voiceEngine;
    if (voiceEngine) {
      select.length = 1;
      for (const v of j.voices) select.add(new Option((v.gender === "female" ? "여성 · " : "남성 · ") + v.label, v.key));
      for (const line of new Set(j.voices.map((v) => v.credit + " — " + v.terms))) credits.appendChild(Object.assign(document.createElement("li"), { textContent: line }));
    }
    voiceSaved = (cur && (voiceEngine ? cur.voicevox : cur.preset)) || "";
    select.value = voiceSaved; $("voice-listen").disabled = !voiceSaved;
  }
  // 음성 설치(Issue #103). "확인, 설치 시작"을 누르기 전에는 서버가 아무것도 내려받지 않는다
  let installConfirming = false, installTimer = 0;
  const mb = (n) => Math.round(n / 1000000) + "MB";
  async function refreshInstall(action) {
    clearTimeout(installTimer);
    let j;
    try { j = await post("/api/voice/install", action || "status"); } catch (_) { return; }
    $("voice-install").hidden = !j.offer;
    if (!j.offer) return;
    const running = j.state === "running", done = j.state === "done", confirming = installConfirming && !running && !done;
    $("install-open").hidden = running || done || confirming;
    $("install-open").textContent = j.state === "failed" ? "다시 시도" : "음성 설치";
    $("install-start").hidden = $("install-back").hidden = !confirming;
    $("install-cancel").hidden = $("install-bar").hidden = !running;
    $("install-bar").value = Math.floor((j.done * 100) / j.download);
    let text = "일본어 음성(VOICEVOX)이 아직 설치되지 않았어.";
    if (confirming) text = "VOICEVOX 엔진 약 " + mb(j.download) + "를 내려받아 설치해(설치 후 약 " + mb(j.installed) + ", 설치 중 여유 공간 " + mb(j.needed) + " 필요).\n설치 위치: " + j.path + "\n받는 곳: GitHub(VOICEVOX 공식 릴리스)\n목소리마다 크레딧 표기와 금지 용도가 있는 약관을 따라야 해. 설치하면 이 화면에서 볼 수 있어.\n설치 중에도 대화할 수 있어. 앱을 끄거나 캐릭터를 바꾸면 처음부터 다시 받아.";
    else if (running) text = j.step + " (" + mb(j.done) + " / " + mb(j.download) + ")";
    else if (done) text = "음성을 설치했어. 이제 들어 보고 더빙을 켤 수 있어.";
    else if (j.state === "failed") text = j.error === "취소했어." ? "설치를 취소했어." : "설치하지 못했어: " + j.error;
    $("install-note").textContent = text;
    if (done && !voiceEngine) { try { fillVoices(await post("/api/characters", "")); } catch (_) {} }  // 다시 열지 않아도 목록이 바뀐다
    if (running && charDialog.open) installTimer = setTimeout(refreshInstall, 500);
    else if (running) installTimer = setTimeout(refreshInstall, 2000);
  }
  $("install-open").addEventListener("click", () => { installConfirming = true; refreshInstall(); });
  $("install-back").addEventListener("click", () => { installConfirming = false; refreshInstall(); });
  $("install-start").addEventListener("click", () => { installConfirming = false; refreshInstall("start"); });
  $("install-cancel").addEventListener("click", () => refreshInstall("cancel"));
  // 목소리 고르기·듣기(Issue #101). 듣기는 이 PC 에서 합성하고 모델을 부르지 않는다
  function voiceNote(text) { $("voice-note").hidden = !text; $("voice-note").textContent = text; }
  $("voice-preset").addEventListener("change", async () => {
    const picked = $("voice-preset").value;
    let j;
    try { j = await post("/api/character/preset", picked); } catch (_) { j = { ok: false, error: "서버에 연결하지 못했어." }; }
    if (!j.ok) { $("voice-preset").value = voiceSaved; return voiceNote(j.error || "목소리를 바꾸지 못했어."); }
    voiceSaved = picked; $("voice-listen").disabled = false; voiceNote("저장했어. 다음 더빙부터 이 목소리야.");
  });
  // 이름 읽는 법(Issue #162). 저장하면 앱이 다시 바꾸지 않는다
  function fillReading(cur) {
    $("reading-write").value = (cur && cur.nameWrite) || ""; $("reading-read").value = (cur && cur.nameRead) || "";
    $("reading-note").textContent = cur && cur.readingBy === "user" ? "직접 고친 값이야. 앱이 바꾸지 않아."
      : cur && cur.readingBy === "app" ? "앱이 채운 값이야. 틀렸으면 고쳐 줘."
      : cur && cur.readingBy === "failed" ? "앱이 읽는 법을 알아내지 못했어. 적어 주면 더빙이 그대로 읽어."
      : "더빙을 켜면 앱이 한 번 물어서 채워. 직접 적어도 돼.";
  }
  $("reading-form").addEventListener("submit", async (e) => {
    e.preventDefault();
    let j;
    try { j = await post("/api/character/reading", $("reading-write").value.trim() + "\n" + $("reading-read").value.trim()); } catch (_) { j = { ok: false, error: "서버에 연결하지 못했어." }; }
    if (!j.ok) { $("reading-note").textContent = j.error || "읽는 법을 저장하지 못했어."; return; }
    fillReading({ nameWrite: j.write, nameRead: j.read, readingBy: "user" });
    $("reading-note").textContent = "저장했어. 다음 더빙부터 이렇게 읽어.";
  });
  $("voice-listen").addEventListener("click", async () => {
    stopDub();
    const run = dubRun;
    $("voice-listen").disabled = true; voiceNote("음성 준비 중…");
    try {
      const r = await fetch("/api/voice/preview", { method: "POST", headers: { "Authorization": "Bearer " + token, "Content-Type": "text/plain; charset=utf-8" }, body: $("voice-preset").value });
      if ((r.headers.get("Content-Type") || "").startsWith("audio/")) {
        const blob = await r.blob();
        if (run === dubRun) { voiceNote("재생 중"); await playBlob(blob); }
        if (run === dubRun) quiet();
        voiceNote("");
      } else voiceNote((await r.json()).error || "음성을 만들지 못했어.");
    } catch (_) { voiceNote("음성 실패: 재생하지 못했어."); }
    $("voice-listen").disabled = false;
  });
  async function setVoice() {
    if (busy || restarting) return;
    if (!confirm((voiceOn ? "이 캐릭터의 더빙을 끌까?" : "이 캐릭터의 더빙을 켤까?") + " 앱이 다시 시작되고 화면의 대화가 지워져.")) return;
    charDialog.close(); showError(""); setBusy(true); working.hidden = true;
    let j;
    try { j = await post("/api/character/voice", voiceOn ? "off" : "on"); } catch (_) { j = { ok: false, error: "서버에 연결하지 못했어." }; }
    if (!j.ok || !j.restart) { setBusy(false); if (!j.ok) showError(j.error || "더빙 설정을 바꾸지 못했어."); return; }
    beginRestart("더빙 설정을 바꾸려고 앱을 다시 시작하는 중이야. 이 창이 남아 있으면 닫아.");
  }
  // 캐릭터 추가(Issue #79): 서버에 보내는 값은 이름과 작품명 두 줄뿐이다. 실패하면 파일이 남지 않고 이유만 보인다
  async function generate(e) {
    e.preventDefault();
    const name = $("generate-name").value.trim(), work = $("generate-work").value.trim(), note = $("generate-note");
    if (!name || !work || busy || restarting) return;
    if (name.includes("\n") || work.includes("\n")) return;
    $("generate-button").disabled = true; note.hidden = false; note.textContent = "만드는 중이야. 웹 검색과 작성에 몇 분 걸릴 수 있어.";
    // 진행 단계와 호출 수: 만드는 동안 서버에 단계를 따로 묻는다(본문 없음). 호출은 한 번 만들 때 6~7회이고, 검색 근거가 없어 다시 조사하면 최대 10회다
    const poll = setInterval(async () => {
      try { const p = await post("/api/characters/generate/status", ""); if (p.ok && p.running && p.step) note.textContent = "만드는 중이야 · " + p.label + " · 호출 " + p.calls + "회. 몇 분 걸릴 수 있어."; } catch (_) {}
    }, 1500);
    let j;
    try { j = await post("/api/characters/generate", name + "\n" + work); } catch (_) { j = { ok: false, error: "서버에 연결하지 못했어." }; }
    clearInterval(poll);
    $("generate-button").disabled = false;
    if (!j.ok) { note.textContent = j.error || "만들지 못했어."; return; }
    note.textContent = (j.ungrounded ? "주의: 검색 근거 없이 모델의 기억으로 만들었어. 원작과 다를 수 있어. " : "") + (j.sparse ? "자료가 적어 일부만 반영했어. " : "") + (j.foreignGuess ? "원작이 일본어가 아니라 일본어 말투는 추정이야. " : j.speechGuessed ? "일본어 말투는 검색 근거 없이 추정했어. " : "") + (j.voiceUnknown ? "목소리 특징을 찾지 못해 기본 목소리야. " : "") + (j.tempoGuessed ? "말 빠르기는 검색 근거 없이 성격에서 정했어. " : "") + (j.defaulted ? "근거를 찾지 못한 목소리 항목(" + j.defaulted + ")은 기본값이야. " : "") + "만들었어(호출 " + j.calls + "회, 출처 " + j.sources + "개). 목록에서 골라 대화할 수 있어. '보정 대화 시작'으로 답을 채점해 인격을 다듬을 수 있어.";
    $("generate-name").value = ""; $("generate-work").value = "";
    charDialog.close(); await openCharacters(); $("generate-note").hidden = false; $("generate-note").textContent = note.textContent;
    const cb = $("calibrate-new"); cb.dataset.id = j.id; cb.hidden = false;  // 생성 직후 보정 대화 단추(Issue #81)
  }

  // ---- 보정 대화(Issue #81): 서버에 보내는 값은 캐릭터 식별자, 채점(same|unsure|no), '이 캐릭터라면' 한 줄뿐이다. 글은 글자로만 넣는다 ----
  const calDialog = $("calibration-dialog");
  let calId = "", calActive = false, calBusy = false, calReasking = false, calEnded = false, calLocked = false, calLockTimer = 0, calDoneBase = "";  // calReasking: 인격을 다시 쓴 뒤 "아니다"였던 상황을 새 인격으로 다시 묻는 단계(Issue #87)
  const calDone = $("calibration-done"), calRestart = $("calibration-restart"), calUndoBox = $("calibration-undo-confirm");
  const calGradeBox = calDialog.querySelector("[data-grade]").parentElement, calLineLabel = $("calibration-line").parentElement;
  function calMode() {  // 채점 단계와 다시 묻기 단계는 보이는 단추가 다르다
    calGradeBox.hidden = calLineLabel.hidden = calReasking; $("calibration-reask-actions").hidden = !calReasking;
    $("calibration-reask-stop").hidden = !(calActive && calReasking); $("calibration-finish").hidden = !(calActive && !calReasking);
  }
  function calShow(note, j) {
    $("calibration-note").hidden = !note; $("calibration-note").textContent = note || "";
    if (j && Number.isInteger(j.calls)) $("calibration-progress").textContent = (j.index ? "문항 " + j.index + "/" + j.total + " · " : j.graded ? "채점 " + j.graded + "/" + (j.total || 10) + " · " : "") + "이번 회차 호출 " + j.calls + "회";
    calMode();
  }
  // 완료 안내(Issue #89): 진행 안내(calibration-note)와 따로 두어 다음 단계가 덮지 않는다. 끝난 직후에는 새 회차 시작 단추를 잠시 잠가 연타로 새 회차가 열리지 않게 한다.
  function calDoneShow(title, text, ended) {
    $("calibration-done-title").textContent = title; $("calibration-done-text").textContent = text; calDone.hidden = false; calRestart.hidden = !ended;
    if (!ended) return;
    calEnded = true; calLocked = true; calRestart.disabled = true; clearTimeout(calLockTimer);
    calLockTimer = setTimeout(() => { calLocked = false; if (!calBusy) calRestart.disabled = false; }, 1500);
  }
  function calSummary(j) {
    const size = j.changed ? "인격 파일 " + j.fileBytes.toLocaleString() + "바이트 · 시스템 글 " + j.systemBytes.toLocaleString() + "/" + j.limit.toLocaleString() + "바이트" + (j.shrunk ? " · 크기가 넘어 줄여 쓰기를 한 번 더 했어" : "") : "인격 파일은 바뀌지 않았어";
    // 반영 안내(백업·되돌리기·반영 시점)는 완료 칸에 둔다: 아래 안내 줄은 다시 묻기가 바로 덮는다(R4-3)
    return j.changed ? size + " · 직전 버전은 persona.backup.txt 에 있고 '되돌리기'로 돌릴 수 있어. " + (j.restart ? "지금 대화에는 아직 반영되지 않았어. 앱을 다시 시작해야 반영돼." : "이 캐릭터와의 대화에는 다음 답부터 반영돼.") : (j.note || "") + " " + size;
  }
  function calApplied(j, ended) {
    calDoneBase = calSummary(j);
    calDoneShow(j.changed ? "반영 완료" : "반영하지 않았어", calDoneBase + (j.reask > 0 ? " · 반영까지 호출 " + j.calls + "회 · '아니다'였던 " + j.reask + "개를 이어서 다시 물어" : " · 이번 회차 호출 " + j.calls + "회"), ended);  // "이번 회차 호출"은 아래 진행 줄과 같은 값일 때만 쓴다(R4-2)
  }
  async function calPost(path, body) {
    calBusy = true; calDialog.querySelectorAll("button").forEach((b) => { b.disabled = true; });
    let j;
    try { j = await post("/api/calibration/" + path, body); } catch (_) { j = { ok: false, error: "서버에 연결하지 못했어." }; }
    calBusy = false; calDialog.querySelectorAll("button").forEach((b) => { b.disabled = b === calRestart && calLocked; });
    return j;
  }
  function openCalibration(id) {
    if (!id) return showError("보정할 캐릭터가 없어. 먼저 캐릭터를 골라.");
    if (charDialog.open) charDialog.close();
    if (calDialog.open) return;
    if (!calActive && id !== calId) { calEnded = false; calDone.hidden = true; calRestart.hidden = true; calDoneBase = ""; calId = id; }  // 다른 캐릭터에 앞 완료 칸을 남기지 않는다
    $("calibration-item").hidden = true; $("calibration-retry").hidden = true; $("calibration-progress").textContent = "";
    calShow(calActive ? "" : "'" + (calEnded ? "새 회차 시작" : "시작") + "'을 누르면 상황 10개를 만들어(호출 1회).", null);  // 보이는 단추 이름을 가리킨다(R4-1)
    $("calibration-retry").hidden = calActive || calEnded; $("calibration-retry").textContent = calActive ? "다시 받기" : "시작"; calUndoBox.hidden = true;
    calDialog.showModal();
    if (calActive) { if (calReasking) calReask(); else calNext(); }
  }
  async function calStart() {
    calEnded = false; calDone.hidden = true; calRestart.hidden = true; calDoneBase = "";
    calShow("상황을 만드는 중이야.", null);
    const j = await calPost("start", calId);
    if (!j.ok) { calShow(j.error || "시작하지 못했어.", j); $("calibration-retry").textContent = "시작"; $("calibration-retry").hidden = false; return; }  // 실패해도 다시 시작할 단추를 남긴다(서버 오류·연결 끊김 모두 j.ok=false)
    calActive = true; calReasking = !!j.reasking; calShow("", j);
    if (calReasking) calReask(); else calNext();
  }
  async function calNext() {
    $("calibration-retry").hidden = true; calShow("답을 받는 중이야.", null);
    const j = await calPost("next", "");
    if (!j.ok) { calShow(j.error || "답을 받지 못했어.", j); $("calibration-retry").textContent = "다시 받기"; $("calibration-retry").hidden = !calActive; return; }
    $("calibration-field").textContent = j.field; $("calibration-situation").textContent = j.situation; $("calibration-answer").textContent = j.answer;
    $("calibration-line").value = ""; $("calibration-item").hidden = false; calShow("", j);
  }
  async function calGrade(g) {
    const line = $("calibration-line").value.trim();
    if (line && g === "same") return calShow("한 줄은 '아니다'(이 캐릭터라면)나 '애매'(무엇이 애매한가)를 누를 때만 반영돼. 그 둘 중 하나를 누르거나 한 줄을 비워 줘.", null);
    const j = await calPost("grade", (g === "no" || g === "unsure") && line ? g + "\n" + line : g);
    if (!j.ok) return calShow(j.error || "채점을 저장하지 못했어.", j);
    $("calibration-item").hidden = true; calShow("", j);
    if (j.done) calFinish(); else calNext();
  }
  async function calFinish() {
    if (!calActive) return;
    $("calibration-item").hidden = true; calShow("반영하는 중이야.", null);
    const j = await calPost("finish", "");
    if (!j.ok) return calShow(j.error || "끝내지 못했어.", j);
    if (j.reask > 0) { calReasking = true; calApplied(j, false); calShow(j.note, j); return calReask(); }  // 인격을 새로 썼고 '아니다'가 있었다
    calActive = false; calShow(j.note, j); calApplied(j, true); $("calibration-retry").hidden = true;
  }
  async function calReask() {
    $("calibration-retry").hidden = true; calShow("새 인격으로 다시 답하는 중이야.", null);
    const j = await calPost("reask", "");
    if (!j.ok) { calShow(j.error || "답을 받지 못했어.", j); $("calibration-retry").textContent = "다시 받기"; $("calibration-retry").hidden = false; return; }
    $("calibration-field").textContent = "다시 묻기 " + j.index + "/" + j.total + " · " + j.field; $("calibration-situation").textContent = j.situation; $("calibration-answer").textContent = j.answer;
    $("calibration-item").hidden = false; calShow("새 답이 이 캐릭터답게 됐어? 된다·아직을 골라.", j);
  }
  async function calRegrade(v) {
    const j = await calPost("regrade", v);
    if (!j.ok) return calShow(j.error || "판정을 저장하지 못했어.", j);
    $("calibration-item").hidden = true;
    if (j.done) return calReaskEnd(j);
    calReask();
  }
  async function calReaskStop() { const j = await calPost("reask-stop", ""); if (!j.ok) return calShow(j.error || "끝내지 못했어.", j); $("calibration-item").hidden = true; calReaskEnd(j); }
  function calReaskEnd(j) { calActive = false; calReasking = false; calShow(j.note, j); calDoneShow("보정 끝", calDoneBase + " · 다시 묻기: 된다 " + j.fixed + " · 아직 " + j.still + " · 이번 회차 호출 " + j.calls + "회(다시 묻기까지 합계)", true); $("calibration-retry").hidden = true; }
  // 되돌리기(Issue #89): 브라우저 confirm 대신 창 안의 확인 칸을 쓴다. 첫 단추는 확인 칸만 열고, '되돌리기 확인'을 눌러야 서버에 보낸다.
  function calUndo() { calUndoBox.hidden = false; $("calibration-undo-no").focus(); }
  async function calUndoYes() {
    calUndoBox.hidden = true;
    const j = await calPost("undo", calId);
    calShow(j.ok ? j.note : j.error || "되돌리지 못했어.", null);
    if (j.ok && !calDone.hidden) { $("calibration-done-title").textContent = "되돌렸어"; $("calibration-done-text").textContent = j.note; }  // 되돌린 뒤에는 백업 안내가 맞지 않는다
  }
  $("calibrate-new").addEventListener("click", (e) => openCalibration(e.currentTarget.dataset.id));
  $("calibration-retry").addEventListener("click", () => { if (!calBusy) (calActive ? (calReasking ? calReask() : calNext()) : calStart()); });
  $("calibration-reask-stop").addEventListener("click", () => { if (!calBusy) calReaskStop(); });
  calDialog.querySelectorAll("[data-reask]").forEach((b) => b.addEventListener("click", () => { if (!calBusy) calRegrade(b.dataset.reask); }));
  $("calibration-finish").addEventListener("click", () => { if (!calBusy) calFinish(); });
  $("calibration-undo").addEventListener("click", () => { if (!calBusy) calUndo(); });
  $("calibration-undo-no").addEventListener("click", () => { calUndoBox.hidden = true; });
  $("calibration-undo-yes").addEventListener("click", () => { if (!calBusy) calUndoYes(); });
  calRestart.addEventListener("click", () => { if (!calBusy && !calLocked) calStart(); });
  $("calibration-close").addEventListener("click", () => { if (!calBusy) calDialog.close(); });  // 닫아도 회차는 서버에 남는다. 다시 열면 이어 하고 '멈추고 반영'으로 끝낸다
  calDialog.addEventListener("cancel", (e) => { if (calBusy) e.preventDefault(); });
  calDialog.querySelectorAll("[data-grade]").forEach((b) => b.addEventListener("click", () => { if (!calBusy) calGrade(b.dataset.grade); }));
  function beginRestart(text) {
    restarting = true; choosing = false; stopDub(); log.replaceChildren(); toBottom.hidden = true; input.value = ""; input.disabled = true;
    emotion = ""; setName(""); avImg.removeAttribute("src"); avImg.hidden = true; avEmpty.hidden = false; avEmpty.textContent = "다시 시작하는 중"; avNote.hidden = true; dropParts(); drawFx();
    if (avUrl) { URL.revokeObjectURL(avUrl); avUrl = null; }
    add("result", "시스템 안내", text);
    if (!window.chrome?.webview) window.close();
  }
  function chooseCharacter(c, current) {
    charDialog.close();
    pendingId = c.id;
    // 처음 고를 때는 지워지는 것이 없다. 지금 캐릭터는 서버가 그대로 둔다(읽지 못했던 캐릭터를 고친 경우에만 다시 시작한다).
    if (choosing || c.id === current) return switchCharacter();
    $("confirm-target").textContent = "바꿀 캐릭터: " + c.name;
    confirmDialog.showModal(); $("confirm-cancel").focus();
  }
  async function switchCharacter() {
    const id = pendingId; pendingId = "";
    if (!id || busy || restarting) return;
    showError(""); setBusy(true); working.hidden = true;
    let j;
    try { j = await post("/api/character", id); } catch (_) { j = { ok: false, error: "서버에 연결하지 못했어." }; }
    if (!j.ok || !j.restart) { setBusy(false); if (!j.ok) showError(j.error || "캐릭터를 바꾸지 못했어."); return; }
    // 이전 캐릭터의 대화·이름·그림을 이 창에서 지운다. 자체 앱 창은 곧 닫히고, 브라우저 창은 스스로 닫아 본다.
    beginRestart("캐릭터를 바꾸려고 앱을 다시 시작하는 중이야. 이 창이 남아 있으면 닫아.");
  }
  // ---- 연결 화면(Issue #77): 공급자 선택, ChatGPT 로그인·해제, 모델 선택. 앱은 권장만 표시한다 ----
  const connDialog = $("connection-dialog");
  let connPoll = null;
  const providerNames = { ollama: "Ollama Cloud", chatgpt: "ChatGPT 구독" };
  const keyText = { ok: "있음", missing: "없음(환경 변수 OLLAMA_API_KEY 또는 key.env)", bad: "형식 오류" };
  const gptText = { none: "연결 안 됨", stored: "저장된 연결 있음(첫 요청 때 갱신)", connected: "연결됨", broken: "저장 파일을 읽지 못함(해제 뒤 다시 로그인)", login: "로그인 중(브라우저 확인)", unavailable: "이 실행에서는 쓸 수 없음" };
  function choice(label, detail, current, onClick) {
    const li = document.createElement("li"), b = document.createElement("button"); b.type = "button";
    if (current) b.setAttribute("aria-current", "true");
    b.append(span("span", label), span("small", detail)); b.addEventListener("click", onClick);
    li.appendChild(b); return li;
  }
  function renderConnection(j) {
    const note = $("connection-note");
    if (!j.ok) { note.hidden = false; note.textContent = j.error || "연결 정보를 받지 못했어."; return; }
    const list = $("provider-list"); list.replaceChildren();
    for (const id of ["ollama", "chatgpt"]) {
      const detail = id === "ollama" ? "모델 " + j.ollama.model + " · 키 " + (keyText[j.ollama.key] || j.ollama.key) : "브라우저에서 로그인 · " + (gptText[j.chatgpt.state] || j.chatgpt.state);
      list.appendChild(choice(providerNames[id] + (id === j.recommended ? " (권장)" : ""), (id === j.provider ? "사용 중 · " : "") + detail, id === j.provider,
                              () => connAction("/api/connection/provider", id)));
    }
    const g = j.chatgpt;
    $("chatgpt-box").hidden = j.provider !== "chatgpt";
    $("chatgpt-state").textContent = "상태: " + (gptText[g.state] || g.state) + " · 모델: " + (g.model || "미선택");
    $("chatgpt-login").disabled = g.state === "login" || g.state === "unavailable";
    $("chatgpt-models").disabled = g.state !== "connected" && g.state !== "stored";
    $("chatgpt-logout").disabled = g.state === "unavailable";
    const models = $("model-list"); models.replaceChildren();
    for (const m of g.models) models.appendChild(choice(m, (m === g.model ? "사용 중" : "") + (m === g.recommendedModel ? (m === g.model ? " · " : "") + "권장(시험한 모델)" : ""), m === g.model,
                                                        () => connAction("/api/connection/model", m)));
    note.textContent = j.note || ""; note.hidden = !j.note;
    clearTimeout(connPoll);
    if (g.state === "login" && connDialog.open) connPoll = setTimeout(() => connAction("/api/connection", ""), 1500);
  }
  async function connAction(path, body) {
    let j;
    try { j = await post(path, body); } catch (_) { j = { ok: false, error: "서버에 연결하지 못했어." }; }
    renderConnection(j);
    if (j.ok && path !== "/api/connection") loadStatus();
  }
  async function openConnection() {
    if (busy || restarting || connDialog.open || charDialog.open || confirmDialog.open) return;
    await connAction("/api/connection", "");
    if (!connDialog.open) connDialog.showModal();
  }
  $("settings-button").addEventListener("click", openConnection);
  $("connection-close").addEventListener("click", () => { clearTimeout(connPoll); connDialog.close(); });
  $("chatgpt-login").addEventListener("click", () => connAction("/api/connection/login", ""));
  $("chatgpt-models").addEventListener("click", () => connAction("/api/connection/models", ""));
  $("chatgpt-logout").addEventListener("click", () => {
    if (confirm("앱에 저장한 ChatGPT 토큰과 등록 정보를 지울까? ChatGPT 설정의 연결된 앱에서도 따로 해제해야 해.")) connAction("/api/connection/disconnect", "");
  });

  charOpen.addEventListener("click", openCharacters);
  $("voice-toggle").addEventListener("click", setVoice);
  $("generate-form").addEventListener("submit", generate);
  $("character-close").addEventListener("click", () => charDialog.close());
  $("confirm-cancel").addEventListener("click", () => { pendingId = ""; confirmDialog.close(); });
  confirmDialog.addEventListener("cancel", () => { pendingId = ""; });  // Esc 도 취소다
  $("confirm-ok").addEventListener("click", () => { confirmDialog.close(); switchCharacter(); });

  // 빠른 명령 단추: 이름과 사용 가능 여부는 서버의 명령 등록표에서만 온다. 사용 가능은 입력한 것과 같이 처리하고 준비 중은 비활성이다.
  function buildQuick(cmds) {
    const nav = $("quick-commands"); nav.replaceChildren();
    for (const c of cmds || []) {
      const b = document.createElement("button"); b.type = "button"; b.textContent = c.name;
      if (c.ready) b.addEventListener("click", () => submit(c.name));
      else { b.disabled = true; b.className = "soon"; b.setAttribute("aria-disabled", "true"); b.title = "준비 중"; }
      nav.appendChild(b);
    }
  }

  let currentId = "";  // 지금 캐릭터의 식별자. /cal 이 보정 대화 창을 열 때 쓴다
  let startChecked = false;  // 연결이 없을 때 연결 화면은 시작할 때 한 번 연다
  async function loadStatus() {
    try {
      const s = await post("/api/status", "");
      if (!s.ok) throw new Error("status");
      dubbing = !!s.dubbing;
      const live = s.mode === "live", badge = $("badge-mode"); badge.hidden = false;
      // 상단 상태는 고른 공급자로 보낼 수 있는지다(Issue #79). ChatGPT 연결을 해제했거나 Ollama 키가 없으면 "연결 안 됨"
      const linked = !live || (s.provider && s.ready !== false);
      $("connection-dot").className = "dot " + (linked ? "online" : "offline"); $("connection").textContent = linked ? "연결됨" : "연결 안 됨";
      $("model").textContent = s.model; showRequests(s.requests);
      badge.textContent = live ? "LIVE" : s.mode === "mock-fail" ? "MOCK-FAIL" : "MOCK";
      badge.className = "mode-badge " + (live ? "live" : s.mode === "mock-fail" ? "fail" : "mock");
      // 문구는 실제 동작을 따른다: 라이브는 클라우드로 전송, 모의는 어디로도 보내지 않는다. 기억은 파일에 저장하는 실행만 저장한다고 쓴다.
      const saved = s.memory === "file" || s.memory === "broken";
      const memoryNote = saved ? "대화 전체는 저장하지 않고, 중요한 기억 항목만 이 PC에 암호화해 저장합니다" + (live ? "(대화할 때 함께 전송)" : "") + ". /mem으로 보고 지웁니다."
                       : s.memory === "volatile" ? "대화는 저장하지 않고, 기억 항목은 메모리에만 있어 앱을 끄면 사라집니다."
                       : "대화는 저장하지 않으며, 지금은 기억을 쓰지 않습니다.";
      const via = s.provider === "chatgpt" ? "ChatGPT" : s.provider === "ollama" ? "Ollama Cloud" : "";  // 연결 화면에서 고른 공급자(Issue #77)
      const offline = s.provider === "chatgpt" ? "ChatGPT 연결이 없어 대화를 보내지 않습니다. ⚙에서 로그인하세요. " : "Ollama Cloud 키가 없어 대화를 보내지 않습니다. ⚙에서 확인하세요. ";
      $("welcome-note").textContent = (!live ? "모의 모드입니다. 대화는 어디로도 전송되지 않습니다. " : !via ? "공급자를 아직 고르지 않아 대화를 보내지 않습니다. ⚙에서 고르세요. "
                                       : !linked ? offline : "대화는 " + via + "(" + s.model + ")로 전송됩니다. ") + memoryNote;
      $("private-label").replaceChildren(live ? (via ? via.toUpperCase() : "NO PROVIDER") : "MOCK MODE", document.createElement("br"), saved ? "ENCRYPTED MEMORY" : "UNSAVED SESSION");
      $("footnote-text").textContent = live ? (!via ? "공급자 미선택 · " : !linked ? via + " 연결 안 됨 · " : via + "로 전송 · ") + (saved ? "기억 항목만 이 PC에 저장" : "저장 없음") + " · Powered by " + s.model
                                            : "모의 모드 · 전송 없음 · " + (saved ? "기억 항목만 저장" : "저장 없음");
      if (Number.isInteger(s.maxInputBytes) && s.maxInputBytes > 0) maxBytes = s.maxInputBytes;
      const who = s.character || {};
      choosing = !!who.choose; setName(who.name || ""); currentId = who.id || "";
      showError([s.personaError, who.note, s.overlayNote, s.memoryNote].filter(Boolean).join(" · "));
      buildQuick(s.commands); setPanel(s.avatarOn !== false); $("deep-badge").hidden = !s.deep; if (s.avatar) loadAvatar(s.avatar);
      if (choosing) openCharacters();
      else if (live && (!s.provider || (!linked && !startChecked))) openConnection();  // 공급자를 고르지 않았거나 연결이 없으면 시작할 때 연결 화면을 연다(Issue #79)
      startChecked = true;
    } catch (_) {
      $("connection-dot").className = "dot offline"; $("connection").textContent = "연결 끊김";
    }
    updateCount();
  }

  // PC 작업 승인 칸(Issue #121): 동작과 대상을 보이고, 실행은 이 단추로만 한다. 서버가 만료·대상 재확인을 다시 검사한다.
  const taskBox = $("task-box"); let taskTimer = 0, taskId = 0;
  function hideTask() { clearTimeout(taskTimer); taskId = 0; taskBox.hidden = true; $("task-choices").replaceChildren(); }
  function showTask(t) {
    hideTask(); taskId = t.id;
    $("task-title").textContent = "승인이 필요해: " + t.action + "\n" + t.why;  // 서버 글도 글자로만 넣는다
    for (const [i, c] of (t.choices || []).entries()) {
      const b = document.createElement("button"); b.type = "button"; b.textContent = "실행: " + c;
      b.setAttribute("aria-label", t.action + " 실행: " + c);
      b.addEventListener("click", () => answerTask("approve " + t.id + " " + i));
      $("task-choices").appendChild(b);
    }
    $("task-cancel").setAttribute("aria-label", t.action + " 취소");
    taskBox.hidden = false;
    taskTimer = setTimeout(hideTask, (t.seconds || 120) * 1000);
  }
  async function answerTask(body) {
    if (!taskId) return;
    for (const b of taskBox.querySelectorAll("button")) b.disabled = true;  // 두 번 누르지 않는다
    let j;
    setBusy(true); setThinking(body.startsWith("approve"));  // 창 읽기는 승인 뒤 대화 호출을 한 번 한다
    const sent = performance.now();
    try { j = await post("/api/task", body); } catch (_) { j = { ok: false, error: "서버에 연결하지 못했어." }; }
    setThinking(false); setBusy(false);
    hideTask();
    if (!j.ok) return add("result failed", "실패", j.error || "알 수 없는 오류");
    if (j.notice) add(j.done ? "result" : "result failed", "시스템 안내", j.notice);  // 이미 끝난 칸. 나머지는 캐릭터가 답한다
    if ("reply" in j || "error" in j) {  // 창 읽기 뒤의 답(Issue #121 ③)
      stopDub();
      for (const l of chatLines({ ok: "reply" in j, reply: j.reply, first: j.first, scene: j.scene, error: j.error, notice: j.taskNotice }, name || "응답")) add(...l);
      addSources(j);
      if (j.reply) setEmotion(j.emotion || "");
      if (j.dub) playDub(j.dub, sent); else if (j.dubNote) showDub(j.dubNote, false);
    }
    if (j.task) showTask(j.task);  // 대상이 바뀌어 다시 묻거나, 화면 자료가 든 답이 낸 제안
  }
  $("task-cancel").addEventListener("click", () => answerTask("cancel " + taskId));

  // 누르고 말하기(Issue #126): 서버가 이 PC 의 마이크로 한 번 듣고 받아쓴다(소리는 화면으로 오지 않는다). 받아쓴 글은 입력 칸에 보인 뒤 그대로 보낸다.
  // 받아쓰기 모델이 없으면 설치 동의 창을 먼저 연다. 음성으로 들어온 부탁의 PC 작업은 서버가 항상 승인을 묻는다.
  let listening = false, sttTimer = 0;
  const sttDialog = $("stt-dialog"), micStatus = $("mic-status"), micButton = $("mic-button");
  let micKey = "", micKeyNote = "";  // 앱 창이 실제로 등록한 음성 입력 단축키와, 못 했을 때의 안내(이유와 대신 쓸 방법)
  function setMic(on, text) {
    listening = on; micButton.setAttribute("aria-pressed", on ? "true" : "false");
    input.readOnly = on; $("send-button").disabled = on;  // 듣는 동안은 입력·보내기를 막는다(권고 1)
    micButton.setAttribute("aria-label", on ? "듣기 멈추기" : "말로 입력하기" + (micKey ? " (" + micKey + ")" : ""));
    micButton.title = micKeyNote || "말로 입력하기 · " + (micKey ? micKey + " · " : "") + "/mic";
    micStatus.hidden = !text; micStatus.textContent = text || "";
  }
  function useMicKey(j) {  // 상태에서 단축키를 받아 단추 이름·툴팁·안내를 실제와 맞춘다
    micKey = j.hotkey || ""; micKeyNote = j.hotkeyNote || "";
    if (!listening) setMic(false, "");
  }
  post("/api/voice/stt", "status").then(useMicKey).catch(() => {});
  async function toggleMic(fromCall) {  // fromCall: 이름만 불러 호출된 뒤 이어 듣기(말이 없으면 조용히 호출 대기로 돌아간다). 단추 누름은 이벤트가 온다
    const call = fromCall === true;
    if (listening) { if (!call) post("/api/voice/listen", "stop").catch(() => {}); return; }
    if (busy || restarting) return;
    if (choosing) return openCharacters();
    let st;
    try { st = await post("/api/voice/stt", "status"); } catch (_) { return showError("서버에 연결하지 못했어."); }
    useMicKey(st);
    if (!st.installed) return openStt(st);
    showError(""); setMic(true, call ? "불렀어 · 말해 줘" : "듣는 중");
    let j = null;
    try { j = await post("/api/voice/listen", "start"); } catch (_) { showError("서버에 연결하지 못했어."); }
    setMic(false, "");
    if (!j) return;
    if (!j.ok || !j.text) { if (!call || j.transcribeMs >= 0) add("result", "시스템 안내", j.why || "못 들었어."); return; }  // 보내지 않는다
    input.value = j.text.startsWith("/") ? "/" + j.text : j.text;  // 받아쓴 글이 명령으로 읽히지 않게 한다
    updateCount();
    submit(undefined, j);
  }
  micButton.addEventListener("click", toggleMic);
  function openStt(st) { if (!sttDialog.open) sttDialog.showModal(); fillStt(st); }
  function fillStt(j) {
    clearTimeout(sttTimer);
    const running = j.state === "running";
    $("stt-small").hidden = $("stt-base").hidden = running || !j.offer;
    $("stt-cancel").hidden = $("stt-bar").hidden = !running;
    if (running) $("stt-bar").value = Math.floor((j.done * 100) / (j.download || 1));
    let text;
    if (!j.offer) text = j.installed ? "받아쓰기 모델을 쓸 수 있어." : "이 실행에서는 받아쓰기 모델을 설치하지 않아(모의 모드나 개발용 폴더).";
    else if (running) text = j.step + " (" + mb(j.done) + " / " + mb(j.download) + ")";
    else if (j.state === "failed") text = (j.error === "취소했어." ? "설치를 취소했어." : "설치하지 못했어: " + j.error) + "\n다시 고르면 처음부터 받아.";
    else if (j.installed) text = "받아쓰기 모델(" + j.model + ")을 설치했어." + (j.speedMs >= 0 ? " 이 PC 에서 3초 소리를 받아쓰는 데 " + (j.speedMs / 1000).toFixed(1) + "초 걸렸어." : "") +
                               (j.slow ? "\n이 PC 에서는 느린 편이라 더 가벼운 base 를 권해. 이름 불러 호출하기도 끄고 누르고 말하기만 쓰는 걸 권해. 바꾸려면 base 설치를 눌러." : "") + "\n이제 MIC 단추" + (j.hotkey ? ", " + j.hotkey : "") + ", /mic 로 말할 수 있어." + (j.hotkeyNote ? "\n" + j.hotkeyNote : "");
    else text = "말로 입력하려면 이 PC 에서 받아쓰는 모델이 필요해. 처음 한 번만 설치해.\n" +
                "· small(권장): 약 " + mb(j.small.download) + " 받음, 설치 후 약 " + mb(j.small.installed) + "\n· base(가벼움, 정확도 낮음): 약 " + mb(j.base.download) + " 받음, 설치 후 약 " + mb(j.base.installed) +
                "\n설치 위치: " + j.path + "\n받는 곳: GitHub(whisper.cpp 공식 릴리스), Hugging Face(Whisper 모델)\n" +
                "마이크 소리는 이 PC 안에서만 받아쓰고, 받아쓴 직후 지워. 소리를 PC 밖으로 보내거나 저장하지 않아. 받아쓴 글은 타이핑한 말과 똑같이 대화로 보내져.";
    $("stt-note").textContent = text;
    if (j.installed && j.model) { $("stt-small").textContent = j.model === "small" ? "small 다시 설치 안 함" : "small 로 바꾸기"; $("stt-small").hidden = $("stt-small").hidden || j.model === "small"; $("stt-base").hidden = $("stt-base").hidden || j.model === "base"; }
    if (running) sttTimer = setTimeout(async () => { try { fillStt(await post("/api/voice/stt", "status")); } catch (_) {} }, 500);
  }
  const sttDo = async (body) => { try { const j = await post("/api/voice/stt", body); if (j.ok === false && j.error) $("stt-note").textContent = j.error; else fillStt(j); } catch (_) { showError("서버에 연결하지 못했어."); } };
  $("stt-small").addEventListener("click", () => sttDo("start small"));
  $("stt-base").addEventListener("click", () => sttDo("start base"));
  $("stt-cancel").addEventListener("click", () => sttDo("cancel"));
  $("stt-close").addEventListener("click", () => { clearTimeout(sttTimer); sttDialog.close(); input.focus(); });

  // 호출 대기(Issue #126 범위 2): 서버가 마이크를 듣다가 맨 앞에 부르는 이름이 들리면 앱 창이 앞으로 나오고 이 화면에 알린다.
  // 이름 뒤에 부탁이 있으면 그대로 보내고(음성 입력이라 PC 작업은 늘 승인을 묻는다), 이름만이면 짧은 소리로 대답한 뒤 이어서 듣는다.
  // 소리와 받아쓴 글은 화면으로 오지 않는다. 화면은 켜기·끄기·이름·말하는 중 알림만 보낸다.
  const listenDialog = $("listen-dialog"), listenStatus = $("listen-status"), listenButton = $("listen-button");
  let listenTimer = 0;
  const listenConsent = "켜면 앱이 켜져 있는 동안 이 PC 의 마이크를 계속 들어. 말소리가 들릴 때만 이 PC 안에서 짧게 받아써 맨 앞이 부르는 이름인지 보고 바로 버려. " +
    "소리와 받아쓴 글은 PC 밖으로 보내지 않고 저장·기억하지 않으며 /debug 에도 남기지 않아. 캐릭터가 말하는 동안은 듣지 않아. 앱을 끄면 마이크도 닫혀.\n끄기: 이 창의 '끄기', /listen off";
  const listenRest = { model: "받아쓰기 모델 없음", names: "부르는 이름 없음", speaking: "말하는 중이라 쉼", mic: "음성 입력 중", fullscreen: "전체 화면이라 쉼" };
  function showListen(j) {
    clearTimeout(listenTimer);
    if (!j || j.offer === false) { listenButton.hidden = true; listenStatus.hidden = true; return; }
    listenState = j; listenButton.hidden = false;
    listenButton.setAttribute("aria-pressed", j.on ? "true" : "false");
    const rest = listenRest[j.resting] || "";
    listenStatus.hidden = !j.on;  // 켜 둔 동안 늘 보인다(투명 모드 포함). 스크린 리더는 바뀔 때 읽는다
    listenStatus.classList.toggle("resting", !!rest || !!j.problem);
    listenStatus.textContent = !j.on ? "" : j.problem ? "호출 대기 · " + j.problem : rest ? "호출 대기 · " + rest : "듣는 중 · 호출 대기";
    listenStatus.title = j.on ? "부르는 이름: " + j.names.join(", ") + " · 끄기: " + (j.hotkey ? j.hotkey + " · " : "") + "/listen off" : "";
    if (j.on) listenTimer = setTimeout(() => refreshListen(), 3000);
  }
  async function refreshListen(body) {
    let j = null;
    try { j = await post("/api/voice/standby", body || "status"); } catch (_) { return null; }
    if (j.ok === false) { $("listen-note").textContent = j.error || ""; return j; }
    showListen(j); if (listenDialog.open) fillListen(j);
    return j;
  }
  function fillListen(j) {
    const names = $("listen-names");
    if (document.activeElement !== names) names.value = (j.names || []).join(", ");
    $("listen-fullscreen").checked = j.fullscreenPause !== false;
    $("listen-on").hidden = j.on; $("listen-off").hidden = !j.on;
    $("listen-on").textContent = j.consented ? "켜기" : "동의하고 켜기";
    let t = j.on ? "호출 대기 켜짐. 이름을 맨 앞에 불러 줘(예: \"" + (j.names[0] || "이름") + ", 메모장 열어 줘\").\n끄기: 이 창의 '끄기', /listen off" : listenConsent;
    if (!j.installed) t += "\n먼저 받아쓰기 모델이 필요해. '켜기'를 누르면 설치 창을 열어.";
    if (!j.names.length) t += "\n캐릭터 이름이 한글이 아니면 부르는 이름을 먼저 정해 줘.";
    t += j.hotkey ? "\n단축키 " + j.hotkey + " 로 바로 끄고 켜." : j.hotkeyNote ? "\n" + j.hotkeyNote : "";
    $("listen-note").textContent = t;
  }
  async function saveNames() {
    const j = await refreshListen("names " + $("listen-names").value.trim());
    if (!j || j.ok === false) return false;
    $("listen-note").textContent = j.short ? "짧은 이름은 잘 못 알아들을 수 있어요. 세 글자 이상이 잘 됩니다" : "부르는 이름을 저장했어.";  // v2: 두 글자 이하면 한 번 보이고 막지 않는다
    return true;
  }
  async function openListen() {
    const j = await refreshListen();
    if (!j) return showError("서버에 연결하지 못했어.");
    if (!listenDialog.open) listenDialog.showModal();
    if (listenState) fillListen(listenState);
  }
  listenButton.addEventListener("click", openListen);
  $("listen-save").addEventListener("click", saveNames);
  $("listen-on").addEventListener("click", async () => {
    if (listenState && !listenState.installed) { listenDialog.close(); try { openStt(await post("/api/voice/stt", "status")); } catch (_) { showError("서버에 연결하지 못했어."); } return; }
    const typed = $("listen-names").value.trim();
    if (listenState && typed !== listenState.names.join(", ") && !(await saveNames())) return;
    const j = await refreshListen("on");
    if (j && j.ok !== false) input.focus();
  });
  $("listen-off").addEventListener("click", () => refreshListen("off"));
  $("listen-close").addEventListener("click", () => { listenDialog.close(); input.focus(); });
  $("listen-fullscreen").addEventListener("change", (e) => refreshListen(e.target.checked ? "fullscreen pause" : "fullscreen listen"));
  function chime() {  // 호출 대답: 모델을 부르지 않는 짧은 두 음
    try {
      const ctx = new AudioContext(), g = ctx.createGain(); g.gain.value = 0.08; g.connect(ctx.destination);
      [[880, 0], [1320, 0.12]].forEach(([f, t]) => { const o = ctx.createOscillator(); o.frequency.value = f; o.connect(g); o.start(ctx.currentTime + t); o.stop(ctx.currentTime + t + 0.1); });
      setTimeout(() => ctx.close(), 600);
    } catch (_) {}
  }
  function called(request) {
    chime(); refreshListen();
    if (busy || restarting || listening) return;  // 답을 기다리거나 듣는 중이면 창만 앞으로 나온다
    if (request) { input.value = request.startsWith("/") ? "/" + request : request; updateCount(); submit(undefined, { recordMs: 0, transcribeMs: 0 }); }
    else setTimeout(() => toggleMic(true), 300);  // 대답 소리가 끝난 뒤 듣는다
  }
  refreshListen();

  // ---- 먼저 말 걸기·알림(Issue #126 범위 3) ----
  // 5초마다 서버에 묻는다. 때가 된 알림은 모델 없이 정해진 틀로 보이고(음성은 일본어 고정 틀), 말 걸기는 서버가 조건을 볼 때만 대화 호출을 한 번 한다.
  const talkDialog = $("talk-dialog"), talkStatus = $("talk-status");
  let talkState = null, polling = false, ringing = Promise.resolve();  // ringing: 알림 음성은 앞의 것이 끝난 뒤 차례로
  async function reminderVoice(id) {
    while (listening) await new Promise((r) => setTimeout(r, 300));  // 듣는 동안은 글만 보이고, 말은 듣기가 끝난 뒤 한다
    const r = await fetch("/api/proactive", { method: "POST", headers: { "Authorization": "Bearer " + token, "Content-Type": "text/plain; charset=utf-8" }, body: "audio " + id });
    if (!(r.headers.get("content-type") || "").startsWith("audio/")) return;
    stopDub(); const run = dubRun; showDub("알림 음성 재생 중", true); setSpeaking(true);
    try { await playBlob(await r.blob()); } catch (_) {}
    if (run === dubRun) showDub("", false);  // 그사이 답이 왔으면 출력은 그 답의 것이다
  }
  function showTalk(j) {
    talkState = j;
    const n = (j.reminders || []).length;
    talkStatus.hidden = !n && !j.on && !j.problem;  // 투명 모드에서도 보인다. 스크린 리더는 바뀔 때 읽는다
    talkStatus.textContent = [j.on ? "말 걸기 켜짐" : "", j.problem ? "알림 파일 오류" : n ? "알림 " + n + "개" : ""].filter(Boolean).join(" · ");
    talkStatus.title = j.problem || (j.reminders || []).map((r) => r.at + " " + r.text).join("\n");
    $("watch-status").hidden = !(j.watch && j.watch.on);  // 켜져 있는 동안 늘 보인다(투명 모드 포함)
    if (talkDialog.open) fillTalk(j);
  }
  async function talkPost(body) {
    let j = null;
    try { j = await post("/api/proactive", body); } catch (_) { return null; }
    if (j.ok === false) { if (talkDialog.open) $("talk-note").textContent = j.error || ""; return j; }
    showTalk(j);
    return j;
  }
  async function pollTalk() {
    if (polling || restarting) return;
    polling = true;
    const j = await talkPost(busy || choosing || listening ? "ring" : "poll");  // 답을 기다리거나 듣는 동안은 알림만 받는다(알림 시각을 놓치지 않는다, Issue #131 §6)
    polling = false;
    if (!j || j.ok === false) return;
    for (const l of proactiveLines(j, name || "응답")) add(...l);
    addChores(choresOf(j));
    showPower(j.power);
    for (const f of j.fired || []) if (f.voice) ringing = ringing.then(() => reminderVoice(f.id)).catch(() => {});
    if (j.talk) { await ringing; setEmotion(j.talk.emotion || ""); if (j.talk.dub) playDub(j.talk.dub); else if (j.talk.dubNote) showDub(j.talk.dubNote, false); }
  }
  function fillTalk(j) {
    if (!talkDialog.contains(document.activeElement) || document.activeElement.tagName === "BUTTON") {
      $("talk-on").checked = j.on; $("talk-minutes").value = j.minutes; $("talk-cap").value = j.cap; $("talk-quiet-from").value = j.quietFrom; $("talk-quiet-to").value = j.quietTo;
    }
    $("watch-box").hidden = !j.watch;
    if (j.watch) { $("watch-on").checked = j.watch.on; $("watch-pc").checked = j.watch.pc; $("watch-chat").checked = j.watch.chat; $("watch-pc").disabled = $("watch-chat").disabled = !j.watch.on; $("watch-unread").textContent = watchNote(j.watch); $("watch-unread").hidden = !watchNote(j.watch); }
    const list = $("talk-reminders"); list.textContent = "";
    for (const r of j.reminders || []) {
      const li = document.createElement("li"), b = document.createElement("button");
      li.textContent = r.at + " · " + r.text + " ";
      b.type = "button"; b.textContent = "지우기"; b.setAttribute("aria-label", r.at + " 알림 지우기");
      b.addEventListener("click", async () => { const d = await talkPost("delete " + r.id); if (d && d.ok) $("talk-note").textContent = "알림을 지웠어."; });
      li.appendChild(b); list.appendChild(li);
    }
    $("talk-empty").textContent = j.problem || "맞춘 알림이 없어."; $("talk-empty").hidden = (j.reminders || []).length > 0;
  }
  async function openTalk() {
    const j = await talkPost("state");
    if (!j) return showError("서버에 연결하지 못했어.");
    $("talk-note").textContent = "";
    if (!talkDialog.open) talkDialog.showModal();
    if (talkState) fillTalk(talkState);
  }
  $("talk-button").addEventListener("click", openTalk);
  talkStatus.addEventListener("click", openTalk);
  $("watch-status").addEventListener("click", openTalk);
  for (const [id, part] of [["watch-on", ""], ["watch-pc", "pc "], ["watch-chat", "chat "]]) $(id).addEventListener("change", async (e) => {  // 지켜보기는 누르면 바로 바뀐다
    const j = await talkPost("watch " + part + (e.target.checked ? "on" : "off"));
    if (j && j.ok) $("talk-note").textContent = j.say || ""; else if (talkState) fillTalk(talkState);
  });
  $("talk-save").addEventListener("click", async () => {
    const sets = ["talk " + ($("talk-on").checked ? "on" : "off"), "minutes " + $("talk-minutes").value.trim(), "cap " + $("talk-cap").value.trim(),
                  "quiet " + $("talk-quiet-from").value.trim() + "-" + $("talk-quiet-to").value.trim()];
    for (const s of sets) { const j = await talkPost(s); if (!j || j.ok === false) return; }
    $("talk-note").textContent = "저장했어.";
  });
  $("talk-close").addEventListener("click", () => { talkDialog.close(); input.focus(); });
  talkPost("state");
  // shortcut: 브라우저 앱 창(WebView2 런타임이 없을 때)은 화면 타이머로 묻는다. 뒤에 두면 최대 1분 늦을 수 있다. 서버가 화면에 알리는 길이 생기면 바꾼다
  if (!window.chrome?.webview) setInterval(pollTalk, 5000);

  const asked = [];  // 차례마다 사용자의 줄. 늦게 온 결과를 그 답 아래, 다음 말 위에 넣는다
  let chatRun = 0, flowing = false;  // chatRun: 지금 보이는 답을 부탁한 차례. flowing: 답이 문장마다 오는 중이다
  async function submit(fixed, voice) {
    const text = typeof fixed === "string" ? fixed : input.value.replace(/\s+$/, "");  // 앞 공백은 남긴다: 앞이 공백이면 "/" 명령이 아니다
    if (busy || restarting || !text.trim() || bytes(text) > maxBytes) return;
    if (listening && !voice) return;  // 듣는 동안 타이핑으로 보내지 않는다(받아쓴 글이 음성 표시 없이 남지 않게)
    const talk = !text.startsWith("/") || text.startsWith("//");  // 모델에게 가는 말
    if (choosing && talk) return openCharacters();  // 고르기 전에는 보내지 않는다(서버도 막는다). 입력은 남긴다
    if (typeof fixed !== "string") input.value = "";  // 단추로 보낸 명령은 입력창을 건드리지 않는다
    const run = ++chatRun, cutting = flowing; flowing = false;  // 문장마다 오던 앞 답은 여기서 멈춘다. 늦게 온 문장은 보이지 않는다
    showError(""); hideTask(); add("user", "YOU", text); asked[run] = log.lastElementChild; setBusy(true);  // 새 입력은 승인 대기를 끝낸다(서버도 만료한다)
    if (talk || cutting) stopDub();  // 새 말은 답을 기다리지 않고 바로 멈춘다. 명령은 서버의 dubStop 을 따른다
    awaiting = talk && dubbing; if (awaiting) wake();
    const sent = performance.now();
    setEmotion(""); setThinking(talk || /^\/(search|검색)\s/i.test(text));  // /search 는 모델을 부른다(검색 1회 + 답 1회)
    let mic = false, held = true, line = null, dub = 0;  // held: 입력을 막고 기다리는 중, line: 문장을 이어 붙이는 줄, dub: 이미 읽고 있는 더빙
    const hold = (on) => { if (held !== on) { held = on; setBusy(on); setThinking(on); if (!on) input.focus(); } };
    let late = false; const alone = (on) => { if (late !== on) { late = on; apart += on ? 1 : -1; if (!restarting) showWork(); } };
    const piece = (p) => {
      if (restarting) return;
      if (run !== chatRun) { if (p.wait) alone(true); return; }
      flowing = !p.wait; hold(!!p.wait);  // 첫 문장이 보이면 바로 다음 말을 할 수 있다
      if (p.wait) return;
      if (line) rewrite(line, line.textContent + p.say); else { line = add("assistant", name || "응답", p.say, p.scene); setEmotion(p.emotion || ""); }
      if (p.dub && !dub) { dub = p.dub; awaiting = false; playDub(dub, sent); }
    };
    try {
      if (cutting) await post("/api/dub/stop", "").catch(() => {});
      const j = await post("/api/chat", text, { "X-Suzune-Live": "1", ...(voice ? { "X-Suzune-Voice": Math.max(0, voice.recordMs | 0) + "," + Math.max(0, voice.transcribeMs | 0) } : {}) }, piece);
      alone(false);
      if (restarting) return;
      if (run !== chatRun) { for (const [cls, who, said] of lateLines(j, name || "응답")) add(cls, who, said, "", asked[run + 1]); return; }
      mic = !!j.mic;
      if (j.ok) dubbing = !!j.dubbing;  // 실패한 답에는 이 값이 없다
      if (j.dubStop && !(dub && j.dub === dub)) stopDub();  // 기다리던 출력은 둔다. 이 답을 그 위에서 읽는다
      awaiting = false;
      if (j.ok) $("deep-badge").hidden = !j.deep;
      if (typeof j.avatarOn === "boolean") setPanel(j.avatarOn);  // /2dOn·/2dOff 결과를 패널에 반영
      if (j.live && line) rewrite(line, j.first || j.reply);  // 앱이 뒤에 이은 문장까지
      for (const l of chatLines(j, name || "응답")) add(...l);
      addChores(choresOf(j));
      addSources(j);
      if (j.ok && !j.system && j.reply) setEmotion(j.emotion || "");
      if (j.task) showTask(j.task);
      if (j.alarm) openTalk();  // /alarm(Issue #131 §6)
      if (j.calibrate) openCalibration(currentId);  // /cal(Issue #81)  // 기억 안내. 음성으로 읽지 않는다(번역은 답만 한다)
      if (j.dub && j.dub === dub) { /* 첫 문장부터 읽고 있다 */ } else if (j.dub) playDub(j.dub, sent); else if (j.dubNote) showDub(j.dubNote, false); else if (talk) player.close();
    } catch (_) { alone(false); if (run !== chatRun || restarting) return; awaiting = false; if (talk && !dub) player.close(); add("result failed", "실패", "서버에 연결하지 못했어."); }
    flowing = false;
    if (held) { setThinking(false); setBusy(false); input.focus(); }
    if (mic) toggleMic();  // /mic
  }

  form.addEventListener("submit", (e) => { e.preventDefault(); submit(); });
  input.addEventListener("keydown", (e) => {
    // 한국어 IME 조합 중의 Enter 는 글자를 확정하는 키라 전송하지 않는다.
    if (e.key === "Enter" && !e.shiftKey && !e.isComposing && e.keyCode !== 229) { e.preventDefault(); submit(); }
  });
  input.addEventListener("input", updateCount);
  $("avatar-open").addEventListener("click", () => togglePanel(panel.hidden));
  $("avatar-close").addEventListener("click", () => togglePanel(false));
  log.addEventListener("scroll", () => { if (atBottom()) toBottom.hidden = true; });
  toBottom.addEventListener("click", () => { log.scrollTop = log.scrollHeight; toBottom.hidden = true; input.focus(); });

  const tick = () => { $("clock").textContent = hhmm(); }; tick(); setInterval(tick, 30000);
  updateCount(); loadStatus(); input.focus();
})();
