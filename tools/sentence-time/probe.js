// 실제 앱에서 첫 소리와 조각 사이의 빈 시간을 잰다(Issue #168 SS-01·SS-02, docs/operations/dubbing.md 의 "실제 앱에서 재기").
// 앱 창(--devtools)의 콘솔에 이 글을 통째로 붙여 넣는다. 화면 코드는 그대로 두고 요청과 소리 출력에 시계만 단다. 부탁과 답의 글은 담지 않고 글자 수만 센다.
// suzuneTimes() 가 지금까지의 표와 요약을 준다. await suzuneAsk(["부탁", …]) 는 부탁을 하나씩 보내고 다 읽을 때까지 기다린다(실제 호출이 들고 소리가 난다).
const LONG = 300;  // 빈칸을 뺀 답이 이만큼이면 긴 답(순서 0의 기준)
const median = (v) => { const s = [...v].sort((a, b) => a - b), m = s.length >> 1; return !s.length ? null : s.length % 2 ? s[m] : (s[m - 1] + s[m]) / 2; };
// turns: [{sent, shown, chars, sounds: [{at, ms}]}] (모두 performance.now 기준 ms)
function summarize(turns) {
  const rows = turns.filter((t) => t.chars).map((t) => ({
    long: t.chars >= LONG, chars: t.chars, shownMs: t.shown === undefined ? null : Math.round(t.shown - t.sent), soundMs: t.sounds.length ? Math.round(t.sounds[0].at - t.sent) : null,
    gaps: t.sounds.slice(1).map((s, i) => Math.max(0, Math.round(s.at - (t.sounds[i].at + t.sounds[i].ms)))),
  }));
  const of = (long) => rows.filter((r) => r.long === long && r.soundMs !== null).map((r) => r.soundMs), gaps = rows.flatMap((r) => r.gaps), all = [...of(false), ...of(true)];
  return { rows, short: { count: of(false).length, medianMs: median(of(false)) }, long: { count: of(true).length, medianMs: median(of(true)) }, slowestMs: all.length ? Math.max(...all) : null, silent: rows.filter((r) => r.soundMs === null).length, gaps: { count: gaps.length, within1s: gaps.filter((g) => g <= 1000).length, longestMs: gaps.length ? Math.max(...gaps) : null } };
}
if (typeof module !== "undefined" && module.exports) module.exports = { summarize };
else (() => {
  const turns = [], real = window.fetch, make = AudioContext.prototype.createBufferSource;
  window.fetch = async function (url, options) {
    if (url !== "/api/chat") return real.apply(this, arguments);
    const turn = { sent: performance.now(), sounds: [], chars: 0 }; turns.push(turn);
    const response = await real.apply(this, arguments).catch((e) => { turn.done = true; throw e; });
    (async () => {
      const reader = response.clone().body.getReader(), text = new TextDecoder(); let all = "";
      for (;;) { const { done, value } = await reader.read(); if (value && turn.shown === undefined) turn.shown = performance.now(); if (done) break; all += text.decode(value, { stream: true }); }
      const last = JSON.parse(all.trim().split("\n").pop()); if (last.ok && !last.system) turn.chars = (last.reply || "").replace(/\s/g, "").length;
    })().catch(() => {}).finally(() => { turn.done = true; });
    return response;
  };
  AudioContext.prototype.createBufferSource = function () {
    const node = make.call(this), start = node.start.bind(node), context = this;
    node.start = (at = 0) => { if (turns.length) turns.at(-1).sounds.push({ at: performance.now() + Math.max(0, at - context.currentTime) * 1000, ms: node.buffer.duration * 1000 }); start(at); };
    return node;
  };
  window.suzuneTimes = () => { const s = summarize(turns); console.table(s.rows); return s; };
  window.suzuneAsk = async (list) => {
    const input = document.getElementById("message-input"), dub = document.getElementById("dub"), rest = (ms) => new Promise((r) => setTimeout(r, ms));
    for (const text of list) { input.value = text; document.getElementById("chat-form").requestSubmit(); for (let quiet = 0; quiet < 15;) { await rest(100); quiet = input.disabled || !dub.hidden || !turns.at(-1)?.done ? 0 : quiet + 1; } }
    return window.suzuneTimes();
  };
})();
