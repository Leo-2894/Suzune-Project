// 작업 승인 칸 확인(Issue #121 PC-12, 개발용·제품 밖). 앱을 임시 데이터 폴더와 가짜 실행기(--mock --pc-fake)로 띄워 실제 앱 창(WebView2)의
// 승인 칸을 개발자 도구 프로토콜로 눌러 본다. 일반 창과 투명 모드(/fm)에서 칸이 보이는지, 단추로만 실행되는지, 접근성 이름에 동작과 대상이 있는지 본다.
// 모델·계정·네트워크를 쓰지 않고 실제 앱 실행·창 읽기도 없다. 사용자의 앱·%APPDATA%\Suzune·%LOCALAPPDATA%\Suzune 는 건드리지 않는다.
// 사용: node tools/task-window-check/check.js --exe=<suzune.exe 절대 경로> [--shots=<스크린샷 폴더>]
'use strict';
const fs = require('node:fs');
const os = require('node:os');
const path = require('node:path');
const http = require('node:http');
const { spawn } = require('node:child_process');

const arg = (k) => { const m = process.argv.find((a) => a.startsWith(`--${k}=`)); return m ? m.slice(k.length + 3) : ''; };
const exe = arg('exe'), shots = arg('shots');
if (!exe || !path.isAbsolute(exe) || !fs.existsSync(exe)) { console.error('사용: node check.js --exe=<suzune.exe 절대 경로>'); process.exit(2); }

const PORT = 18765 + Math.floor(Math.random() * 500), DEBUG = 19765 + Math.floor(Math.random() * 500);
const sleep = (ms) => new Promise((r) => setTimeout(r, ms));
const getJson = (url) => new Promise((resolve, reject) => http.get(url, (res) => { let s = ''; res.on('data', (d) => { s += d; }); res.on('end', () => { try { resolve(JSON.parse(s)); } catch (e) { reject(e); } }); }).on('error', reject));
const results = [];
const check = (name, ok) => { results.push([name, !!ok]); console.log(`${ok ? '통과' : '실패'} · ${name}`); };

async function main() {
  const tmp = fs.mkdtempSync(path.join(os.tmpdir(), 'suzune-taskcheck-'));
  const data = path.join(tmp, 'data'), local = path.join(tmp, 'local'), roam = path.join(tmp, 'roam');
  for (const d of [data, local, roam]) fs.mkdirSync(d, { recursive: true });
  const env = { ...process.env, LOCALAPPDATA: local, APPDATA: roam, WEBVIEW2_ADDITIONAL_BROWSER_ARGUMENTS: `--remote-debugging-port=${DEBUG}` };
  const app = spawn(exe, ['--mock', '--pc-fake', `--data-dir=${data}`, `--port=${PORT}`], { env, stdio: 'ignore', windowsHide: false });
  let ws = null, seq = 0;
  const pending = new Map();
  const send = (method, params = {}) => new Promise((resolve, reject) => { const id = ++seq; pending.set(id, { resolve, reject }); ws.send(JSON.stringify({ id, method, params })); });
  const ev = async (expr) => { const r = await send('Runtime.evaluate', { expression: expr, returnByValue: true, awaitPromise: true }); if (r.exceptionDetails) throw new Error('evaluate 실패'); return r.result.value; };
  const waitFor = async (expr, ms = 8000) => { const end = Date.now() + ms; while (Date.now() < end) { if (await ev(expr)) return true; await sleep(100); } return false; };
  const click = async (sel) => {  // 실제 마우스 입력(가운데 좌표)
    await ev(`document.querySelector(${JSON.stringify(sel)})?.scrollIntoView({ block: 'center' })`);
    await sleep(60);
    const box = await ev(`(() => { const e = document.querySelector(${JSON.stringify(sel)}); if (!e) return null; const r = e.getBoundingClientRect(); return { x: r.x + r.width / 2, y: r.y + r.height / 2, w: r.width }; })()`);
    if (!box || !box.w) throw new Error(`안 보이는 단추: ${sel}`);
    for (const type of ['mousePressed', 'mouseReleased']) await send('Input.dispatchMouseEvent', { type, x: box.x, y: box.y, button: 'left', clickCount: 1 });
  };
  const say = async (text) => {  // 입력창에 쓰고 Enter
    await waitFor('!!document.querySelector("#message-input") && !document.querySelector("#message-input").disabled');
    await ev('document.querySelector("#message-input").focus()');
    await send('Input.insertText', { text });
    for (const type of ['keyDown', 'keyUp']) await send('Input.dispatchKeyEvent', { type, key: 'Enter', code: 'Enter', windowsVirtualKeyCode: 13, text: '\r' });
    await waitFor('!document.querySelector("#message-input").disabled');
  };
  const shot = async (name) => { if (!shots) return; fs.mkdirSync(shots, { recursive: true }); const r = await send('Page.captureScreenshot', { format: 'png' }); fs.writeFileSync(path.join(shots, `${name}.png`), Buffer.from(r.data, 'base64')); };
  const boxShown = () => ev('(() => { const e = document.querySelector("#task-box"); if (!e || e.hidden) return false; const r = e.getBoundingClientRect(); return r.width > 0 && r.height > 0 && r.bottom > 0 && r.top < innerHeight; })()');
  const lastNotice = () => ev('[...document.querySelectorAll(".entry.result .speech")].map((e) => e.textContent).pop() || ""');
  const axNames = async () => {  // 스크린 리더가 읽는 이름(접근성 트리)
    const { nodes } = await send('Accessibility.getFullAXTree');
    return nodes.filter((n) => !n.ignored && n.name && n.name.value).map((n) => `${n.role?.value || ''}:${n.name.value}`);
  };
  try {
    let target = null;
    for (let i = 0; i < 80 && !target; i += 1) { await sleep(250); try { target = (await getJson(`http://127.0.0.1:${DEBUG}/json`)).find((t) => t.type === 'page' && t.url.startsWith(`http://127.0.0.1:${PORT}`)); } catch { /* 아직 안 떴다 */ } }
    if (!target) throw new Error('앱 창(WebView2)을 찾지 못함');
    ws = new WebSocket(target.webSocketDebuggerUrl);
    await new Promise((r, j) => { ws.onopen = r; ws.onerror = j; });
    ws.onmessage = (m) => { const d = JSON.parse(m.data); const p = pending.get(d.id); if (p) { pending.delete(d.id); d.error ? p.reject(new Error(d.error.message)) : p.resolve(d.result); } };
    await send('Page.enable'); await send('Runtime.enable'); await send('Accessibility.enable');
    check('앱 창(WebView2) 연결', await ev('!!window.chrome?.webview && typeof window.__suzuneToken === "string"'));

    await say('/dubOff');  // 시험 중 소리를 내지 않는다

    // 일반 창: 창 읽기 제안 → 승인 칸
    await say('모의작업 read 지금 창');
    check('승인이 필요한 작업이면 승인 칸이 보임', await waitFor('!document.querySelector("#task-box").hidden') && await boxShown());
    const names = await axNames();
    check('PC-12 스크린 리더 이름에 동작과 대상이 있음(실행 단추)', names.some((n) => n.startsWith('button:') && n.includes('지금 창 읽기 실행') && n.includes('지금 창')));
    check('PC-12 스크린 리더 이름에 동작이 있음(취소 단추)', names.some((n) => n === 'button:지금 창 읽기 취소'));
    check('승인 칸 제목이 동작을 말함', /승인이 필요해: 지금 창 읽기/.test(await ev('document.querySelector("#task-title").textContent')));
    await shot('1-box');
    await click('#task-cancel');
    check('취소하면 칸이 닫히고 실행하지 않았다고 알림', await waitFor('document.querySelector("#task-box").hidden') && /작업을 취소했어/.test(await lastNotice()));

    // 대화로 쓴 승인은 승인이 아니다(PC-03)
    await say('모의작업 read 지금 창');
    await waitFor('!document.querySelector("#task-box").hidden');
    await say('응 승인');
    check('PC-03 대화로 "응 승인"을 보내면 칸이 닫히고 실행 안 됨', (await ev('document.querySelector("#task-box").hidden')) && !/작업 완료/.test(await ev('document.querySelector("#messages")?.innerText || document.body.innerText')));

    // 단추로 실행
    await say('모의작업 read 지금 창');
    await waitFor('!document.querySelector("#task-box").hidden');
    await click('#task-choices button');
    check('실행 단추를 누르면 실행되고 완료가 보임', await waitFor('document.querySelector("#task-box").hidden') && /작업 완료: 지금 창 읽기/.test(await lastNotice()));

    // 투명 모드: 후보 둘 → 승인 칸이 보이고 동작한다
    await say('/fm');
    const fmOn = await waitFor('document.body.classList.contains("fm")', 5000);
    check('투명 모드로 바뀜', fmOn);
    if (fmOn) {
      await say('모의작업 launch 앱둘');
      check('PC-12 투명 모드에서 승인 칸이 보임', await waitFor('!document.querySelector("#task-box").hidden') && await boxShown());
      check('PC-12 투명 모드에서 후보 두 개가 단추로 보임', (await ev('document.querySelectorAll("#task-choices button").length')) === 2);
      const fmNames = await axNames();
      check('PC-12 투명 모드에서도 스크린 리더 이름에 동작과 대상이 있음', fmNames.some((n) => n.startsWith('button:') && n.includes('앱 실행 실행') && n.includes('앱둘 2')));
      await shot('2-fm-box');
      await click('#task-choices button:nth-child(2)');
      check('PC-12 투명 모드에서 고른 후보가 실행됨', await waitFor('document.querySelector("#task-box").hidden') && /작업 완료: 앱 실행 · 앱둘 2/.test(await ev('document.body.innerText')));
      await say('/n');
    }

    // 대상이 바뀌면 다시 묻는다
    await say('모의작업 read 바뀜 창');
    await waitFor('!document.querySelector("#task-box").hidden');
    await click('#task-choices button');
    check('PC-02 대상이 바뀌면 실행하지 않고 칸이 다시 보임', await waitFor('!document.querySelector("#task-box").hidden') && /바뀌어서 실행하지 않았어/.test(await ev('document.querySelector("#task-title").textContent')));
    await shot('3-changed');
  } catch (e) {
    check(`예외 없이 끝남(${String(e.message).slice(0, 80)})`, false);
  } finally {
    try { ws?.close(); } catch { /* 이미 닫힘 */ }
    app.kill();
    await sleep(500);
    try { fs.rmSync(tmp, { recursive: true, force: true }); } catch { /* 남아도 임시 폴더 */ }
  }
  const failed = results.filter((r) => !r[1]).length;
  console.log(`\n${results.length - failed}/${results.length} 통과${failed ? ` · 실패 ${failed}` : ''}`);
  process.exitCode = failed ? 1 : 0;
}
main();
