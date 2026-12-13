// 보정 창 확인(Issue #89, 개발용·제품 밖). 앱을 임시 데이터 폴더와 가짜 보정(--mock --cal-fake)으로 띄워 실제 앱 창(WebView2)의 보정 화면을
// 개발자 도구 프로토콜로 눌러 본다. 모델·계정·네트워크를 쓰지 않고, 사용자의 앱·%APPDATA%\Suzune·%LOCALAPPDATA%\Suzune 는 건드리지 않는다
// (APPDATA·LOCALAPPDATA 를 임시 폴더로 바꿔 자식 프로세스에 준다). 결과는 항목별 통과/실패 한 줄이고 화면 글 원문은 남기지 않는다.
// 사용: node tools/cal-window-check/check.js --exe=<suzune.exe 절대 경로> [--shots=<스크린샷 폴더>]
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

const persona = '== name ==\n시험이\n== identity ==\n너는 가상의 작품의 학생 시험이야. 정체는 시험이 하나야.\n== voice ==\n짧은 반말.\n== conduct ==\n- 근거 없는 말은 하지 않는다.\n- 정체를 떠보면 가볍게 넘기고 하던 이야기를 이어 간다.\n== dub ==\n一人称は「私」。\n';

async function main() {
  const tmp = fs.mkdtempSync(path.join(os.tmpdir(), 'suzune-calcheck-'));
  const data = path.join(tmp, 'data'), local = path.join(tmp, 'local'), roam = path.join(tmp, 'roam');
  for (const d of [data, local, roam, path.join(data, 'characters', '시험이')]) fs.mkdirSync(d, { recursive: true });
  const personaFile = path.join(data, 'characters', '시험이', 'persona.txt');
  fs.writeFileSync(personaFile, persona);
  const env = { ...process.env, LOCALAPPDATA: local, APPDATA: roam, WEBVIEW2_ADDITIONAL_BROWSER_ARGUMENTS: `--remote-debugging-port=${DEBUG}` };
  const app = spawn(exe, ['--mock', '--cal-fake', `--data-dir=${data}`, '--persona=시험이', `--port=${PORT}`], { env, stdio: 'ignore', windowsHide: false });
  let ws = null, seq = 0;
  const pending = new Map();
  const send = (method, params = {}) => new Promise((resolve, reject) => { const id = ++seq; pending.set(id, { resolve, reject }); ws.send(JSON.stringify({ id, method, params })); });
  const ev = async (expr) => { const r = await send('Runtime.evaluate', { expression: expr, returnByValue: true, awaitPromise: true }); if (r.exceptionDetails) throw new Error('evaluate 실패'); return r.result.value; };
  const waitFor = async (expr, ms = 8000) => { const end = Date.now() + ms; while (Date.now() < end) { if (await ev(expr)) return true; await sleep(100); } return false; };
  const click = async (sel) => {  // 실제 마우스 입력(가운데 좌표)
    await ev(`document.querySelector(${JSON.stringify(sel)})?.scrollIntoView({ block: 'center' })`);  // 사용자가 창을 스크롤해 누르는 것과 같다
    await sleep(60);
    const box = await ev(`(() => { const e = document.querySelector(${JSON.stringify(sel)}); if (!e) return null; const r = e.getBoundingClientRect(); return { x: r.x + r.width / 2, y: r.y + r.height / 2, w: r.width, h: r.height, dis: !!e.disabled }; })()`);
    if (!box || !box.w) throw new Error(`안 보이는 단추: ${sel}`);
    for (const type of ['mousePressed', 'mouseReleased']) await send('Input.dispatchMouseEvent', { type, x: box.x, y: box.y, button: 'left', clickCount: 1 });
    return box;
  };
  const shot = async (name) => { if (!shots) return; fs.mkdirSync(shots, { recursive: true }); const r = await send('Page.captureScreenshot', { format: 'png' }); fs.writeFileSync(path.join(shots, `${name}.png`), Buffer.from(r.data, 'base64')); };
  const vis = (sel) => ev(`(() => { const e = document.querySelector(${JSON.stringify(sel)}); if (!e || e.hidden) return false; const r = e.getBoundingClientRect(); return r.width > 0 && r.height > 0 && r.bottom > 0 && r.top < innerHeight; })()`);
  const txt = (sel) => ev(`document.querySelector(${JSON.stringify(sel)})?.textContent || ''`);
  const openCal = async () => {  // /cal 명령
    // 입력 칸은 app.js 보다 먼저 보인다. 상태(/api/status)를 읽어 캐릭터를 알아야 /cal 이 창을 연다: 그 뒤에 그려지는 빠른 명령 단추까지 기다린다
    await waitFor('!!document.querySelector("#message-input") && !document.querySelector("#message-input").disabled && document.querySelectorAll("#quick-commands button").length > 0', 15000);
    await ev('(() => { const i = document.querySelector("#message-input"); i.value = ""; i.focus(); })()');  // 창이 뜰 때 다른 곳에서 친 글이 들어와 있어도 /cal 만 보낸다
    await send('Input.insertText', { text: '/cal' });
    for (const type of ['keyDown', 'keyUp']) await send('Input.dispatchKeyEvent', { type, key: 'Enter', code: 'Enter', windowsVirtualKeyCode: 13, text: '\r' });
    const opened = await waitFor('document.querySelector("#calibration-dialog")?.open === true');
    // 실패하면 원인을 가를 화면 상태만 남긴다(글 내용은 남기지 않는다)
    if (!opened) console.log('  /cal 실패 때 화면:', JSON.stringify(await ev('(() => { const i = document.querySelector("#message-input"); return { inputLen: i.value.length, readOnly: i.readOnly, focus: document.hasFocus(), active: document.activeElement?.id || "", quick: document.querySelectorAll("#quick-commands button").length, working: !document.querySelector("#working").hidden, error: !document.querySelector("#error")?.hidden, connection: document.querySelector("#connection")?.textContent, dialogs: [...document.querySelectorAll("dialog")].filter((d) => d.open).map((d) => d.id) }; })()')));
    return opened;
  };
  const gradeRound = async (noAt) => {  // 10문항: noAt 번호는 아니다(이 캐릭터라면 한 줄), 나머지는 같다
    for (let i = 1; i <= 10; i += 1) {
      await waitFor(`document.querySelector("#calibration-field").textContent.length > 0 && !document.querySelector("#calibration-item").hidden && !document.querySelector('[data-grade="same"]').disabled`);
      const before = await txt('#calibration-answer');
      if (noAt.includes(i)) { await ev('(() => { const l = document.querySelector("#calibration-line"); l.value = "이렇게 말해야 해."; })()'); await click('[data-grade="no"]'); } else await click('[data-grade="same"]');
      if (i < 10) await waitFor(`document.querySelector("#calibration-answer").textContent !== ${JSON.stringify(before)} && !document.querySelector("#calibration-item").hidden`);
    }
  };
  // R4-3: 반영 안내(백업·되돌리기·반영 시점)가 완료 칸에 보인다
  const guideShown = async () => (await vis('#calibration-done')) && /persona\.backup\.txt/.test(await txt('#calibration-done-text')) && /'되돌리기'/.test(await txt('#calibration-done-text')) && /다음 답부터 반영돼/.test(await txt('#calibration-done-text'));
  // R4-2: 창에 보이는 "이번 회차 호출 N회"의 값들
  const roundCalls = () => ev('[...document.querySelector("#calibration-dialog").innerText.matchAll(/이번 회차 호출 (\\d+)회/g)].map((m) => m[1])');
  const oneTotal = async () => { const v = await roundCalls(); return v.length >= 2 && new Set(v).size === 1 && /이번 회차 호출 \d+회/.test(await txt('#calibration-done-text')) && !/호출 누계/.test(await txt('#calibration-dialog')); };
  // R4-1: 닫고 다시 열면 안내가 가리키는 단추가 실제로 보인다
  const reopenPoints = async (label) => {
    await click('#calibration-close'); await openCal();
    const named = (/^'([^']+)'/.exec(await txt('#calibration-note')) || [])[1] || '';
    const seen = await ev(`[...document.querySelectorAll("#calibration-dialog button")].filter((b) => !b.hidden && b.getClientRects().length > 0).map((b) => b.textContent)`);
    check(`R4-1 ${label}: 다시 열면 안내의 단추가 보임`, named === '새 회차 시작' && seen.includes(named));
  };
  try {
    let target = null;
    for (let i = 0; i < 80 && !target; i += 1) { await sleep(250); try { target = (await getJson(`http://127.0.0.1:${DEBUG}/json`)).find((t) => t.type === 'page' && t.url.startsWith(`http://127.0.0.1:${PORT}`)); } catch { /* 아직 안 떴다 */ } }
    if (!target) throw new Error('앱 창(WebView2)을 찾지 못함');
    ws = new WebSocket(target.webSocketDebuggerUrl);
    await new Promise((r, j) => { ws.onopen = r; ws.onerror = j; });
    ws.onmessage = (m) => { const d = JSON.parse(m.data); const p = pending.get(d.id); if (p) { pending.delete(d.id); d.error ? p.reject(new Error(d.error.message)) : p.resolve(d.result); } };
    await send('Page.enable'); await send('Runtime.enable');
    check('앱 창(WebView2) 연결', await ev('!!window.chrome?.webview && typeof window.__suzuneToken === "string"'));

    // 창 열기: /cal 명령
    check('/cal 로 보정 창이 열림', await openCal());
    await click('#calibration-retry');
    check('시작 → 첫 문항이 보임', await waitFor('!document.querySelector("#calibration-item").hidden && document.querySelector("#calibration-answer").textContent.length > 0'));
    await shot('1-first-item');

    await gradeRound([3, 5]);
    // 반영 안내: 다시 묻기 첫 문항이 나온 뒤에도 완료 안내가 남아 있어야 한다(N-4)
    check('다시 묻기가 시작됨', await waitFor('document.querySelector("#calibration-field").textContent.startsWith("다시 묻기") && !document.querySelector("#calibration-item").hidden', 15000));
    const doneTitle = await txt('#calibration-done-title'), doneText = await txt('#calibration-done-text');
    check('N-4 반영 완료 안내가 다시 묻기 중에도 보임', (await vis('#calibration-done')) && doneTitle === '반영 완료' && /바이트/.test(doneText) && /호출 \d+회/.test(doneText) && /16,000/.test(doneText));
    check('R4-3 다시 묻기 중에 반영·되돌리기 안내가 보임', await guideShown());
    check('R4-2 다시 묻기 중 "이번 회차 호출"은 한 값', new Set(await roundCalls()).size <= 1);
    check('다시 묻기 중에는 새 회차 시작 단추가 없음', !(await vis('#calibration-restart')));
    await shot('2-applied-while-reasking');
    check('인격 파일이 실제로 다시 써졌고 백업이 있음', fs.existsSync(path.join(data, 'characters', '시험이', 'persona.backup.txt')) && fs.readFileSync(path.join(data, 'characters', '시험이', 'persona.backup.txt'), 'utf8') === persona);

    // 다시 묻기: 첫 문항 된다, 둘째는 '다시 묻기 그만'을 연타(N-3)
    await click('[data-reask="ok"]');
    await waitFor('document.querySelector("#calibration-field").textContent.includes("2/2")');
    await ev('document.querySelector("#calibration-reask-stop").scrollIntoView({ block: "center" })'); await sleep(100);
    const stopBox = await ev('(() => { const r = document.querySelector("#calibration-reask-stop").getBoundingClientRect(); return { x: r.x + r.width / 2, y: r.y + r.height / 2 }; })()');
    for (let k = 0; k < 4; k += 1) for (const type of ['mousePressed', 'mouseReleased']) await send('Input.dispatchMouseEvent', { type, x: stopBox.x, y: stopBox.y, button: 'left', clickCount: k + 1 });
    await sleep(300);
    check('끝: 완료 안내가 남고 보정 끝으로 바뀜', (await txt('#calibration-done-title')) === '보정 끝' && /다시 묻기: 된다 1 · 아직 0/.test(await txt('#calibration-done-text')));
    check('N-3 끝난 직후 연타로도 새 회차가 시작되지 않음', await ev('document.querySelector("#calibration-item").hidden === true && !/만드는 중/.test(document.querySelector("#calibration-note").textContent)'));
    const restartAfter = await ev('(() => { const b = document.querySelector("#calibration-restart"); return { hidden: b.hidden, disabled: b.disabled }; })()');
    check('N-3 새 회차 시작 단추는 끝난 직후 잠겨 있음', !restartAfter.hidden && restartAfter.disabled);
    await shot('3-ended-locked');
    check('R4-3 다시 묻기 그만 뒤에도 반영·되돌리기 안내가 보임', await guideShown());
    check('R4-2 끝 화면의 "이번 회차 호출"은 한 값(합계)', await oneTotal());
    check('N-3 잠금은 잠시 뒤 풀림', await waitFor('document.querySelector("#calibration-restart").disabled === false', 4000));

    await reopenPoints('1회차(다시 묻기 그만) 뒤');
    await shot('3b-reopened');

    // 되돌리기: 확인 칸(RP-06)
    const bakPath = path.join(data, 'characters', '시험이', 'persona.backup.txt');
    const rewritten = fs.readFileSync(personaFile, 'utf8');
    await click('#calibration-undo');
    check('RP-06 되돌리기를 누르면 창 안의 확인 칸이 보임', await vis('#calibration-undo-confirm'));
    check('RP-06 확인 전에는 파일이 그대로(백업 유지)', fs.readFileSync(personaFile, 'utf8') === rewritten && fs.existsSync(bakPath));
    await shot('4-undo-confirm');
    await click('#calibration-undo-no');
    await sleep(200);
    check('RP-06 취소하면 확인 칸이 닫히고 파일이 그대로', !(await vis('#calibration-undo-confirm')) && fs.readFileSync(personaFile, 'utf8') === rewritten && fs.existsSync(bakPath));
    await click('#calibration-undo'); await vis('#calibration-undo-confirm');
    await click('#calibration-undo-yes');
    for (let i = 0; i < 30 && fs.existsSync(bakPath); i += 1) await sleep(100);  // 서버가 파일을 바꿀 때까지
    check('RP-06 확인하면 직전 파일로 돌아감', fs.readFileSync(personaFile, 'utf8') === persona && !fs.existsSync(bakPath));
    await shot('5-undone');
    check('되돌린 뒤에는 백업 안내가 남지 않음', (await txt('#calibration-done-title')) === '되돌렸어' && !/persona\.backup\.txt/.test(await txt('#calibration-done-text')));

    // 새 회차 시작이 실패해도 다시 시작할 단추가 남는다(R1-1): 서버 오류 응답, 연결 끊김 순서로 주입한다
    await ev('(() => { window.__realFetch = window.fetch; window.__failMode = "server"; window.fetch = (u, o) => /calibration\\/start/.test(String(u)) ? (window.__failMode === "server" ? Promise.resolve(new Response(JSON.stringify({ ok: false, error: "시험용 서버 오류" }), { status: 500 })) : Promise.reject(new TypeError("Failed to fetch"))) : window.__realFetch(u, o); return true; })()');
    const retryOk = 'document.querySelector("#calibration-dialog").open && !document.querySelector("#calibration-retry").hidden && !document.querySelector("#calibration-retry").disabled && document.querySelector("#calibration-retry").textContent === "시작"';
    await click('#calibration-restart');
    check('R1-1 시작이 서버 오류로 실패해도 창이 열려 있고 다시 시작 단추가 보임', await waitFor(retryOk, 4000) && /시험용 서버 오류/.test(await txt('#calibration-note')));
    await ev('window.__failMode = "net"; true');
    await click('#calibration-retry');
    check('R1-1 연결이 끊겨 실패해도 다시 시작 단추가 보임', await waitFor(retryOk, 4000) && /서버에 연결하지 못했어/.test(await txt('#calibration-note')));
    await shot('6-start-failed');
    await ev('window.fetch = window.__realFetch; true');

    // 새 회차: 완료 안내가 사라지고 시작됨(실패 뒤 다시 시작 단추로)
    await click('#calibration-retry');
    check('새 회차 시작을 누르면 완료 안내가 사라지고 새 문항이 나옴', await waitFor('document.querySelector("#calibration-done").hidden === true && !document.querySelector("#calibration-item").hidden', 8000));

    // 2회차: 다시 묻기를 끝까지 판정
    await gradeRound([2]);
    await waitFor('document.querySelector("#calibration-field").textContent.startsWith("다시 묻기") && !document.querySelector("#calibration-item").hidden', 15000);
    check('R4-3 2회차 다시 묻기 중에 안내가 보임', await guideShown());
    await click('[data-reask="still"]');
    await waitFor('document.querySelector("#calibration-done-title").textContent === "보정 끝"');
    check('R4-3 2회차 끝(판정 완료)에도 안내가 보임', await guideShown());
    check('R4-2 2회차 끝 화면의 "이번 회차 호출"은 한 값(합계)', await oneTotal());
    await reopenPoints('2회차 뒤');

    // 3회차: 바로 이어서, '아니다' 없이 끝남
    await waitFor('!document.querySelector("#calibration-restart").disabled', 4000);
    await click('#calibration-restart');
    await waitFor('document.querySelector("#calibration-done").hidden === true && !document.querySelector("#calibration-item").hidden', 8000);
    await gradeRound([]);
    check('3회차가 이어서 반영 완료됨', await waitFor('document.querySelector("#calibration-done-title").textContent === "반영 완료" && !document.querySelector("#calibration-restart").hidden', 15000));
    check('R4-3 다시 묻기 없는 회차에도 안내가 보임', await guideShown());
    check('R4-2 다시 묻기 없는 끝 화면의 "이번 회차 호출"은 한 값', await oneTotal());
    await reopenPoints('3회차 뒤');
    await shot('7-third-round-reopened');

    // 서버가 다시 읽기에 실패했다고 하면(restart) 완료 칸은 반영됐다고 하지 않고 다시 시작을 말한다(Issue #91). 응답 값만 바꿔 넣는다.
    await ev('(() => { window.__realFetch = window.fetch; window.fetch = async (u, o) => { const r = await window.__realFetch(u, o); if (!/calibration\\/finish/.test(String(u))) return r; const j = await r.json(); j.restart = true; return new Response(JSON.stringify(j), { status: r.status }); }; return true; })()');
    await waitFor('!document.querySelector("#calibration-restart").disabled', 4000);
    await click('#calibration-restart');
    await waitFor('document.querySelector("#calibration-done").hidden === true && !document.querySelector("#calibration-item").hidden', 8000);
    await gradeRound([]);
    await waitFor('!document.querySelector("#calibration-done").hidden && !document.querySelector("#calibration-restart").hidden', 15000);  // 숨은 칸의 앞 제목을 읽지 않는다
    const stale = await txt('#calibration-done-text');
    check('다시 읽기 실패(restart)면 완료 칸이 다시 시작을 말하고 다음 답부터라고 하지 않음', /앱을 다시 시작해야 반영돼/.test(stale) && !/다음 답부터/.test(stale));
    await shot('8-restart-needed');
    await ev('window.fetch = window.__realFetch; true');

    // 다른 캐릭터로 열면 앞 완료 칸이 남지 않는다(캐릭터 추가 직후의 '보정 대화 시작' 경로)
    await click('#calibration-close');
    await ev('(() => { const b = document.querySelector("#calibrate-new"); b.dataset.id = "다른이"; b.click(); return true; })()');
    check('R4-1 다른 캐릭터로 열면 앞 완료 칸이 없고 시작 단추가 보임', (await waitFor('document.querySelector("#calibration-dialog").open')) && !(await vis('#calibration-done')) && (await vis('#calibration-retry')) && (await txt('#calibration-retry')) === '시작' && /^'시작'/.test(await txt('#calibration-note')));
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
