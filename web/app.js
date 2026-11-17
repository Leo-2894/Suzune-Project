// 채팅 화면. 인라인 스크립트 없이 /app.js 만 쓴다(서버가 CSP 로 막는다). 외부 주소를 부르지 않는다.
(() => {
  let token = new URLSearchParams(location.hash.slice(1)).get("token") || "";
  try { if (token) sessionStorage.setItem("suzuneToken", token); else token = sessionStorage.getItem("suzuneToken") || ""; } catch (e) {}  // F5 새로고침 뒤에도 같은 창에서 이어 쓴다
  history.replaceState(null, "", location.pathname);  // 주소창·기록에 토큰을 남기지 않는다

  const $ = (id) => document.getElementById(id);
  const log = $("log"), input = $("input"), form = $("form"), send = $("send"), count = $("count"), toBottom = $("to-bottom"), working = $("working");
  const enc = new TextEncoder();
  let maxBytes = 4000, speaker = "스즈네", busy = false;  // 서버 상태를 받기 전의 기본값. 서버 상한과 같은 값이다.

  const bytes = (s) => enc.encode(s).length;
  const atBottom = () => log.scrollHeight - log.scrollTop - log.clientHeight < 40;
  const hhmm = () => new Date().toLocaleTimeString("ko-KR", { hour: "2-digit", minute: "2-digit", hour12: false });

  function updateCount() {
    const n = bytes(input.value.trim());
    count.textContent = n.toLocaleString("en-US") + " / " + maxBytes.toLocaleString("en-US");
    count.classList.toggle("over", n > maxBytes);
    send.disabled = busy || n === 0 || n > maxBytes;
  }

  function add(kind, who, text) {
    const follow = atBottom() || kind === "user";
    const d = document.createElement("div"); d.className = "entry " + kind;
    if (kind === "fail") d.setAttribute("role", "alert");
    const head = document.createElement("div"); head.className = "entry-head";
    const w = document.createElement("span"); w.className = "speaker"; w.textContent = who;
    const t = document.createElement("time"); t.textContent = hhmm();
    head.append(w, t);
    const p = document.createElement("p"); p.className = "speech"; p.textContent = text;
    d.append(head, p); log.appendChild(d);
    if (follow) { log.scrollTop = log.scrollHeight; toBottom.hidden = true; } else toBottom.hidden = false;
  }

  function setBusy(b) { busy = b; working.hidden = !b; updateCount(); }

  async function post(path, body) {
    const r = await fetch(path, { method: "POST", headers: { "Authorization": "Bearer " + token, "Content-Type": "text/plain; charset=utf-8" }, body });
    return r.json();
  }

  async function loadStatus() {
    try {
      const s = await post("/api/status", "");
      if (!s.ok) throw new Error("status");
      $("dot").className = "dot online"; $("conn").textContent = "연결됨";
      $("model").textContent = s.model;
      const badge = $("badge-mode"); badge.hidden = false;
      badge.textContent = s.mode === "live" ? "LIVE" : s.mode === "mock-fail" ? "MOCK-FAIL" : "MOCK";
      badge.className = "badge " + (s.mode === "live" ? "live" : s.mode === "mock-fail" ? "fail" : "mock");
      if (Number.isInteger(s.maxInputBytes) && s.maxInputBytes > 0) maxBytes = s.maxInputBytes;
      if (s.persona) speaker = s.persona;  // 인격 파일의 name 이 있으면 우선한다
      const pe = $("persona-error"); pe.hidden = !s.personaError; pe.textContent = s.personaError || "";
    } catch (_) {
      $("dot").className = "dot offline"; $("conn").textContent = "연결 끊김";
    }
    updateCount();
  }

  async function submit() {
    const text = input.value.trim();
    if (busy || !text || bytes(text) > maxBytes) return;
    input.value = ""; add("user", "YOU", text); setBusy(true);
    try {
      const j = await post("/api/chat", text);
      if (j.ok) add("bot", speaker, j.reply); else add("fail", "실패", j.error || "알 수 없는 오류");
    } catch (_) { add("fail", "실패", "서버에 연결하지 못했어."); }
    setBusy(false); input.focus();
  }

  form.addEventListener("submit", (e) => { e.preventDefault(); submit(); });
  input.addEventListener("keydown", (e) => {
    // 한국어 IME 조합 중의 Enter 는 글자를 확정하는 키라 전송하지 않는다.
    if (e.key === "Enter" && !e.shiftKey && !e.isComposing && e.keyCode !== 229) { e.preventDefault(); submit(); }
  });
  input.addEventListener("input", updateCount);
  log.addEventListener("scroll", () => { if (atBottom()) toBottom.hidden = true; });
  toBottom.addEventListener("click", () => { log.scrollTop = log.scrollHeight; toBottom.hidden = true; input.focus(); });

  updateCount(); loadStatus(); input.focus();
})();
