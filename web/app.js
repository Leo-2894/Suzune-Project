// 채팅 화면. 인라인 스크립트 없이 /app.js 만 쓴다(서버가 CSP 로 막는다). 외부 주소를 부르지 않는다.
// 화면 구성은 CPP_A web/index.html 을 따르되, 이 저장소 서버가 하는 일(채팅, 상태)만 연결한다. 준비 중인 요소는 disabled 라 아무 호출도 하지 않는다.
(() => {
  let token = new URLSearchParams(location.hash.slice(1)).get("token") || "";
  try { if (token) sessionStorage.setItem("suzuneToken", token); else token = sessionStorage.getItem("suzuneToken") || ""; } catch (e) {}  // F5 새로고침 뒤에도 같은 창에서 이어 쓴다
  history.replaceState(null, "", location.pathname);  // 주소창·기록에 토큰을 남기지 않는다

  const $ = (id) => document.getElementById(id);
  const log = $("messages"), input = $("message-input"), form = $("chat-form"), send = $("send-button"), count = $("byte-count"),
        toBottom = $("scroll-bottom"), working = $("working"), errorBar = $("error");
  const enc = new TextEncoder();
  let maxBytes = 4000, name = "스즈네", busy = false;  // 서버 상태를 받기 전의 기본값. 서버 상한과 같은 값이다.

  const bytes = (s) => enc.encode(s).length;
  const atBottom = () => log.scrollHeight - log.scrollTop - log.clientHeight < 40;
  const hhmm = () => new Date().toLocaleTimeString("ko-KR", { hour: "2-digit", minute: "2-digit", hour12: false });

  function updateCount() {
    const n = bytes(input.value.replace(/\s+$/, ""));
    count.textContent = n.toLocaleString("en-US") + " / " + maxBytes.toLocaleString("en-US");
    count.classList.toggle("over", n > maxBytes);
    send.disabled = busy || n === 0 || n > maxBytes;
  }

  function add(cls, who, text) {
    const follow = atBottom() || cls === "user";
    const d = document.createElement("div"); d.className = "entry " + cls;
    if (cls.includes("failed")) d.setAttribute("role", "alert");
    const head = document.createElement("div"); head.className = "entry-head";
    const w = document.createElement("span"); w.className = "speaker"; w.textContent = who;
    const t = document.createElement("time"); t.textContent = hhmm();
    head.append(w, t);
    const p = document.createElement("p"); p.className = "speech"; p.textContent = text;
    d.append(head, p); log.appendChild(d);
    if (follow) { log.scrollTop = log.scrollHeight; toBottom.hidden = true; } else toBottom.hidden = false;
  }

  function setName(n) {
    name = n; $("persona-name").textContent = n; input.placeholder = n + "에게 말 걸기…";
    $("working-text").textContent = n + "의 답을 정리하고 있어요";
  }
  function setBusy(b) { busy = b; working.hidden = !b; updateCount(); }
  function showError(msg) { errorBar.hidden = !msg; errorBar.textContent = msg || ""; }

  async function post(path, body) {
    const r = await fetch(path, { method: "POST", headers: { "Authorization": "Bearer " + token, "Content-Type": "text/plain; charset=utf-8" }, body });
    return r.json();
  }

  async function loadStatus() {
    try {
      const s = await post("/api/status", "");
      if (!s.ok) throw new Error("status");
      $("connection-dot").className = "dot online"; $("connection").textContent = "연결됨";
      $("model").textContent = s.model;
      const live = s.mode === "live", badge = $("badge-mode"); badge.hidden = false;
      badge.textContent = live ? "LIVE" : s.mode === "mock-fail" ? "MOCK-FAIL" : "MOCK";
      badge.className = "mode-badge " + (live ? "live" : s.mode === "mock-fail" ? "fail" : "mock");
      // 문구는 실제 동작을 따른다: 라이브는 클라우드로 전송, 모의는 어디로도 보내지 않는다.
      $("welcome-note").textContent = live ? "대화는 Ollama Cloud(" + s.model + ")로 전송되며 이 앱은 대화를 저장하지 않습니다."
                                           : "모의 모드입니다. 대화는 어디로도 전송되지 않고 저장되지 않습니다.";
      $("private-label").replaceChildren(live ? "OLLAMA CLOUD" : "MOCK MODE", document.createElement("br"), live ? "UNSAVED SESSION" : "NO TRANSMISSION");
      $("footnote-text").textContent = live ? "대화는 Ollama Cloud로 전송 · 앱은 대화를 저장하지 않음 · Powered by " + s.model
                                            : "모의 모드 · 전송과 저장 없음";
      if (Number.isInteger(s.maxInputBytes) && s.maxInputBytes > 0) maxBytes = s.maxInputBytes;
      if (s.persona) setName(s.persona);  // 인격 파일의 name 이 있으면 우선한다
      showError(s.personaError);
    } catch (_) {
      $("connection-dot").className = "dot offline"; $("connection").textContent = "연결 끊김";
    }
    updateCount();
  }

  async function submit() {
    const text = input.value.replace(/\s+$/, "");  // 앞 공백은 남긴다: 앞이 공백이면 "/" 명령이 아니다
    if (busy || !text.trim() || bytes(text) > maxBytes) return;
    input.value = ""; showError(""); add("user", "YOU", text); setBusy(true);
    try {
      const j = await post("/api/chat", text);
      if (j.ok && j.system) add("result", "시스템 안내", j.reply);
      else if (j.ok) add("assistant", name, j.reply);
      else add("result failed", "실패", j.error || "알 수 없는 오류");
    } catch (_) { add("result failed", "실패", "서버에 연결하지 못했어."); }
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

  const tick = () => { $("clock").textContent = hhmm(); }; tick(); setInterval(tick, 30000);
  updateCount(); loadStatus(); input.focus();
})();
