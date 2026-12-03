// 같은 시스템 글·같은 입력을 Ollama 와 ChatGPT 구독 경로에 한 턴씩 보내 답을 나란히 모으는 도구(Issue #70).
// 제품과 분리돼 있고 새 패키지를 쓰지 않는다. 로그인·응답 읽기는 chatgpt-probe(Issue #66)의 코드를 그대로 쓴다.
// 실행·점수 기록 방법: docs/operations/persona-compare.md
// 키·토큰·인증 코드는 파일·출력에 남기지 않는다. 답(대화 원문)은 저장소 밖 결과 파일에만 쓰고 콘솔에는 내지 않는다.
'use strict';
const fs = require('node:fs');
const os = require('node:os');
const path = require('node:path');
const probe = require('../chatgpt-probe/probe.js');
const { Stop, safe, printable, transportStop, loadRegistration, saveRegistration, signIn, checkIdToken, readJson, httpStop, readStream,
  RESOURCE, PLAN_SCOPE, REASON_TEXT, CODE_TEXT, STATUS_TEXT } = probe.internals;

// 공식 주소. 실행 인자나 환경 변수로 바꿀 수 없다. Ollama 는 제품과 같은 주소·모델이다(src/winhttp.hpp, src/chat.hpp).
const ENDPOINTS = Object.freeze({ ...probe.ENDPOINTS, ollama: 'https://ollama.com/api/chat' });
const OLLAMA_MODEL = 'gpt-oss:120b';
const LIMITS = Object.freeze({ ollama: 12, chatgpt: 14 });  // 호출 상한(한 번 실행 기준, Issue #75)
const REPO = path.resolve(__dirname, '..', '..');
const MAX_SYSTEM_BYTES = 200000;

const REASONS = {
  ...REASON_TEXT,
  system_unreadable: '시스템 글 파일을 읽을 수 없거나 비었음(제품의 --dump-prompt 로 만든 파일을 줘)',
  scenarios_invalid: '시나리오 파일 형식이 맞지 않음',
  too_many_scenarios: `측정 시나리오가 호출 상한(Ollama ${LIMITS.ollama}회)보다 많음`,
  out_inside_repo: '결과 폴더가 저장소 안임(대화 원문이 저장소에 들어가면 안 됨)',
  out_unwritable: '결과 폴더·파일을 쓸 수 없음',
  ollama_key_missing: '키 없음: 환경 변수 OLLAMA_API_KEY 또는 %APPDATA%\\Suzune\\key.env',
  ollama_key_invalid: 'API 키 형식이 올바르지 않음',
  ollama_unexpected: '응답 형식이 제품이 읽는 형식(message.content)과 다름',
  ollama_auth: '인증 실패: API 키를 확인',
  ollama_balance: '잔액 부족: Ollama 크레딧을 확인',
  ollama_limit: '한도 초과: 사용 한도에 도달',
  ollama_server: '서버 오류',
  stream_empty: '응답 글이 비어 있음',
};

const validKey = (k) => typeof k === 'string' && k.length > 0 && k.length <= 256 && /^[\x21-\x7e]+$/.test(k);

// 제품의 src/keyfile.hpp 와 같은 규칙: 환경 변수가 먼저, 없으면 키 파일의 OLLAMA_API_KEY=값 한 줄.
function loadOllamaKey(env = process.env) {
  if (env.OLLAMA_API_KEY) return env.OLLAMA_API_KEY;
  const appdata = env.APPDATA;
  if (!appdata) return '';
  try {
    const data = fs.readFileSync(path.join(appdata, 'Suzune', 'key.env'), 'utf8').replace(/^﻿/, '');
    for (const raw of data.split('\n')) {
      const line = raw.trim();
      if (!line || line.startsWith('#')) continue;
      const eq = line.indexOf('=');
      if (eq < 0 || line.slice(0, eq).trim() !== 'OLLAMA_API_KEY') return ' ';
      let v = line.slice(eq + 1).trim();
      if (/^["']|["']$/.test(v)) {
        if (v.length < 2 || v[0] !== v.at(-1)) return ' ';
        v = v.slice(1, -1).trim();
      }
      return v || ' ';
    }
    return ' ';
  } catch { return ''; }
}

function readScenarios(file) {
  let list;
  try { list = JSON.parse(fs.readFileSync(file, 'utf8')); } catch { throw new Stop('scenarios_invalid'); }
  if (!Array.isArray(list) || !list.length) throw new Stop('scenarios_invalid');
  const ids = new Set();
  for (const s of list) {
    const ok = s && Number.isInteger(s.id) && !ids.has(s.id) && typeof s.title === 'string' && typeof s.input === 'string' && s.input.trim() && s.input.length <= 500 && typeof s.criteria === 'string'
      && (s.measure === undefined || typeof s.measure === 'boolean');
    if (!ok) throw new Stop('scenarios_invalid');
    ids.add(s.id);
  }
  // 파일에는 지난 문항도 남기고(겹침 검사용), 실행은 "measure": true 인 것만 한다(Issue #75)
  const measured = list.filter((s) => s.measure === true);
  if (!measured.length) throw new Stop('scenarios_invalid');
  if (measured.length > LIMITS.ollama) throw new Stop('too_many_scenarios');
  return measured;
}

const insideRepo = (dir) => { const rel = path.relative(REPO, path.resolve(dir)); return !rel.startsWith('..') && !path.isAbsolute(rel); };
const failureText = (stop) => (stop.code && Object.hasOwn(CODE_TEXT, stop.code) && CODE_TEXT[stop.code])
  || (stop.reason === 'http_error' && STATUS_TEXT[stop.status]) || REASONS[stop.reason] || REASONS.internal_error;
const describe = (stop) => ({
  reason: stop.reason, status: stop.status, code: stop.code, param: stop.param,
  text: failureText(stop),
});

// ---- Ollama: 제품과 같은 요청(시스템 한 건 + 사용자 한 건, 스트림 없음, 재시도 없음) ----
async function askOllama({ endpoint, key, system, input, send }) {
  const response = await send(endpoint, {
    method: 'POST',
    headers: { authorization: `Bearer ${key}`, 'content-type': 'application/json' },
    body: JSON.stringify({ model: OLLAMA_MODEL, stream: false, messages: [{ role: 'system', content: system }, { role: 'user', content: input }] }),
  });
  const s = response.status;
  if (s === 401 || s === 403) throw new Stop('ollama_auth', { status: s });
  if (s === 402) throw new Stop('ollama_balance', { status: s });
  if (s === 429) throw new Stop('ollama_limit', { status: s });
  if (s !== 200) throw new Stop('ollama_server', { status: s });
  const text = (await readJson(response))?.message?.content;
  if (typeof text !== 'string' || !text.trim()) throw new Stop('ollama_unexpected', { status: 200 });
  return printable(text);
}

// ---- 결과 파일(HTML 한 장, 두 답을 나란히) ----
const esc = (t) => String(t).replace(/[&<>"]/g, (c) => ({ '&': '&amp;', '<': '&lt;', '>': '&gt;', '"': '&quot;' })[c]);
function cell(entry) {
  if (!entry) return '<p class="skip">호출하지 않음</p>';
  if (entry.text !== undefined) return `<pre>${esc(entry.text)}</pre>`;
  return `<p class="fail">실패: ${esc(entry.fail.reason)}${entry.fail.status ? ` · HTTP ${esc(entry.fail.status)}` : ''}${entry.fail.code ? ` · ${esc(entry.fail.code)}` : ''}</p>`;
}
function page({ scenarios, rows, meta }) {
  const sections = scenarios.map((s) => `<section><h2>${s.id}. ${esc(s.title)}</h2>
<p class="input">입력: ${esc(s.input)}</p><p class="criteria">합격 기준: ${esc(s.criteria)}</p>
<div class="pair"><div><h3>Ollama (${esc(OLLAMA_MODEL)})</h3>${cell(rows[s.id]?.ollama)}</div><div><h3>ChatGPT (${esc(meta.chatgptModel || '-')})</h3>${cell(rows[s.id]?.chatgpt)}</div></div>
<p class="score">점수: 스즈네 같다 1~5 [ ] · 일반 AI 같음 있음/없음 [ ] · 형식 지시 지킴 예/아니오 [ ]</p></section>`).join('\n');
  return `<!doctype html><meta charset="utf-8"><title>인격 비교 결과</title>
<style>body{font:15px/1.5 system-ui,sans-serif;margin:16px;max-width:1100px}pre{white-space:pre-wrap;margin:0}.pair{display:grid;grid-template-columns:1fr 1fr;gap:12px}
.pair>div{border:1px solid #8886;padding:8px;border-radius:6px}h3{margin:0 0 6px;font-size:14px}.input{font-weight:bold}.criteria,.score{color:#666}.fail{color:#b00}.skip{color:#888}section{margin:20px 0}</style>
<h1>인격 비교 결과</h1><p>${esc(meta.summary)}</p><p>이 파일에는 대화 원문이 있다. 저장소나 GitHub 에 올리지 않는다.</p>
${sections}\n`;
}

// 결과 파일을 호출 전에 만들어 둔다(폴더 생성, 쓰기, 소유자만 읽기). 불가능하면 호출 0회로 멈춘다. 결과는 이 파일에만 남는다.
function reserveResult(outDir, now) {
  try {
    fs.mkdirSync(outDir, { recursive: true });
    const stamp = now().toISOString().replace(/[-:]/g, '').replace(/\.(\d+)Z$/, '$1');
    const file = path.join(outDir, `compare-${stamp}.html`);
    fs.writeFileSync(file, '', { mode: 0o600, flag: 'wx' });
    return file;
  } catch { throw new Stop('out_unwritable'); }
}
function writeResult(file, html) {
  try { fs.writeFileSync(file, html); } catch { throw new Stop('out_unwritable'); }
}

// 첫 실패에서 그 공급자의 호출을 멈춘다(재시도 없음). 다른 공급자는 계속한다.
async function run({ endpoints = ENDPOINTS, systemPath, scenariosPath = path.join(__dirname, 'scenarios.json'), outDir, stateDir, model, only,
  ollamaKey = () => loadOllamaKey(), print, openBrowser, fetch = globalThis.fetch, loginTimeoutMs = 300000, requestTimeoutMs = 120000, now = () => new Date() }) {
  const calls = { ollama: 0, chatgpt: 0, chatgptResponses: 0 };
  const rows = {};
  const outcome = { ollama: 'skipped', chatgpt: 'skipped' };
  const failures = [];
  let chatgptModel = '';
  const send = async (url, init) => {
    try { return await fetch(url, { ...init, redirect: 'manual', signal: AbortSignal.timeout(requestTimeoutMs) }); } catch (e) { throw transportStop(e); }
  };
  const fail = (provider, stage, e) => {
    const stop = e instanceof Stop ? e : new Stop('internal_error', { code: safe(e?.name) });
    const d = describe(stop);
    failures.push({ provider, stage, ...d });
    print(`${provider} 실패 · 단계: ${stage}${d.status ? ` · HTTP ${d.status}` : ''}${d.code ? ` · 오류 코드 ${d.code}` : ''}${d.param ? ` · 항목 ${d.param}` : ''}`);
    print(`  사유: ${d.text} (${d.reason}) · 이후 ${provider} 호출 없음`);
    return d;
  };
  let scenarios, system, file = null;
  try {
    try {
      system = fs.readFileSync(systemPath, 'utf8');
      if (!system.trim() || Buffer.byteLength(system) > MAX_SYSTEM_BYTES) throw new Error('bad');
    } catch { throw new Stop('system_unreadable'); }
    scenarios = readScenarios(scenariosPath);
    if (!outDir || insideRepo(outDir)) throw new Stop(outDir ? 'out_inside_repo' : 'out_unwritable');
    file = reserveResult(outDir, now);  // 호출 전에 확인: 결과를 쓸 수 없으면 비용만 쓰고 끝나는 일이 없게 한다
  } catch (e) {
    fail('준비', '준비', e);
    return { ok: false, calls, outcome, failures, rows, file };
  }

  // ---- Ollama ----
  if (only !== 'chatgpt') {
    let stage = 'Ollama 준비';
    try {
      const key = ollamaKey();
      if (!key) throw new Stop('ollama_key_missing');
      if (!validKey(key)) throw new Stop('ollama_key_invalid');
      outcome.ollama = 'ok';
      for (const s of scenarios) {
        if (calls.ollama >= LIMITS.ollama) break;  // 시나리오 수가 상한 안인지 위에서 이미 확인했다
        stage = `Ollama 시나리오 ${s.id}`;
        calls.ollama += 1;
        const text = await askOllama({ endpoint: endpoints.ollama, key, system, input: s.input, send });
        (rows[s.id] ??= {}).ollama = { text };
        print(`Ollama 시나리오 ${s.id}: 답 ${[...text].length}자`);
      }
    } catch (e) {
      outcome.ollama = 'failed';
      const d = fail('Ollama', stage, e);
      const current = scenarios.find((s) => stage === `Ollama 시나리오 ${s.id}`);
      if (current) (rows[current.id] ??= {}).ollama = { fail: d };
    }
  }

  // ---- ChatGPT ----
  if (only !== 'ollama') {
    let stage = 'ChatGPT 준비';
    try {
      const registrationFile = path.join(stateDir, 'registration.json');
      const registration = loadRegistration(registrationFile);
      stage = 'ChatGPT 로그인·허용';
      print(`${stage}: 브라우저에서 권한 화면을 읽고 허용하거나 취소해.`);
      const login = await signIn({ endpoints, registration, openBrowser, print, timeoutMs: loginTimeoutMs });
      if (!registration.client_id) saveRegistration(registrationFile, { ...registration, client_id: login.clientId });
      stage = 'ChatGPT 토큰 교환';
      const tokenResponse = await send(endpoints.token, {
        method: 'POST',
        headers: { accept: 'application/json', 'content-type': 'application/x-www-form-urlencoded' },
        body: new URLSearchParams({
          grant_type: 'authorization_code', client_id: login.clientId, code: login.code,
          code_verifier: login.verifier, redirect_uri: login.redirectUri, resource: RESOURCE,
        }).toString(),
      });
      if (tokenResponse.status !== 200) throw await httpStop('token_error', tokenResponse);
      const tokens = await readJson(tokenResponse);
      if (typeof tokens?.access_token !== 'string' || typeof tokens.id_token !== 'string') throw new Stop('token_unexpected');
      stage = 'ChatGPT ID 토큰 확인';
      const keyResponse = await send(endpoints.jwks, { headers: { accept: 'application/json' } });
      if (keyResponse.status !== 200) throw await httpStop('jwks_error', keyResponse);
      const keys = (await readJson(keyResponse))?.keys;
      const problem = checkIdToken(tokens.id_token, Array.isArray(keys) ? keys : [], { issuer: endpoints.issuer, clientId: login.clientId, nonce: login.nonce });
      if (problem) throw new Stop('id_token_invalid', { code: problem });
      stage = 'ChatGPT 권한 범위';
      if (!String(tokens.scope || '').split(/\s+/).includes(PLAN_SCOPE)) throw new Stop('scope_missing');
      print('ChatGPT 로그인·권한 확인: 통과');

      const api = (url, init) => {
        if (calls.chatgpt >= LIMITS.chatgpt) throw new Stop('internal_error', { code: 'call_cap' });  // 방어: 상한을 넘는 요청은 보내지 않는다
        calls.chatgpt += 1;
        return send(url, { ...init, headers: { ...init.headers, authorization: `Bearer ${tokens.access_token}` } });
      };
      stage = 'ChatGPT 모델 목록';
      const modelResponse = await api(endpoints.models, { headers: { accept: 'application/json' } });
      if (modelResponse.status !== 200) throw await httpStop('http_error', modelResponse);
      const list = (await readJson(modelResponse))?.models;
      if (!Array.isArray(list)) throw new Stop('models_unexpected', { status: 200 });
      const slugs = list.filter((m) => m?.visibility === 'list').map((m) => safe(m.slug)).filter(Boolean);
      if (!slugs.length) throw new Stop('models_empty', { status: 200 });
      chatgptModel = model || slugs[0];
      if (!slugs.includes(chatgptModel)) { chatgptModel = ''; throw new Stop('model_not_listed'); }
      print(`ChatGPT 모델: ${chatgptModel}`);
      outcome.chatgpt = 'ok';
      for (const s of scenarios) {
        stage = `ChatGPT 시나리오 ${s.id}`;
        let text = '';
        const started = performance.now();
        calls.chatgptResponses += 1;
        const response = await api(endpoints.responses, {
          method: 'POST',
          headers: { accept: 'text/event-stream', 'content-type': 'application/json' },
          body: JSON.stringify({ model: chatgptModel, instructions: system, input: [{ role: 'user', content: s.input }], store: false, stream: true }),
        });
        if (response.status !== 200) throw await httpStop('http_error', response);
        await readStream(response, started, (t) => { text += t; });
        text = text.trim();
        if (!text) throw new Stop('stream_empty', { status: 200 });
        (rows[s.id] ??= {}).chatgpt = { text };
        print(`ChatGPT 시나리오 ${s.id}: 답 ${[...text].length}자`);
      }
    } catch (e) {
      outcome.chatgpt = 'failed';
      const d = fail('ChatGPT', stage, e);
      const current = scenarios.find((s) => stage === `ChatGPT 시나리오 ${s.id}`);
      if (current) (rows[current.id] ??= {}).chatgpt = { fail: d };
    }
  }

  // ---- 결과 파일 ----
  const summary = `Ollama ${calls.ollama}회 호출(${outcome.ollama}) · ChatGPT API 요청 ${calls.chatgpt}회(응답 ${calls.chatgptResponses}회, ${outcome.chatgpt})`;
  try {
    writeResult(file, page({ scenarios, rows, meta: { chatgptModel, summary } }));
    print(`결과 파일(대화 원문 포함, 저장소에 올리지 않는다): ${file}`);
  } catch (e) { fail('결과', '결과 파일', e); }
  print(`호출 수: ${summary}`);
  const wanted = [only !== 'chatgpt' && 'ollama', only !== 'ollama' && 'chatgpt'].filter(Boolean);
  const ok = !failures.length && wanted.every((p) => outcome[p] === 'ok');
  return { ok, calls, outcome, failures, rows, file, chatgptModel };
}

function parseArgs(argv) {
  const options = {};
  for (const arg of argv) {
    let m;
    if ((m = /^--system=(.+)$/.exec(arg))) options.systemPath = m[1];
    else if ((m = /^--out=(.+)$/.exec(arg))) options.outDir = m[1];
    else if ((m = /^--model=([A-Za-z0-9_.:/-]{1,80})$/.exec(arg))) options.model = m[1];
    else if ((m = /^--only=(ollama|chatgpt)$/.exec(arg))) options.only = m[1];
    else return null;
  }
  return options.systemPath ? options : null;
}

async function main() {
  const options = parseArgs(process.argv.slice(2));
  if (!options) {
    console.error('사용법: node tools/persona-compare/compare.js --system=<시스템 글 파일> [--out=<결과 폴더>] [--only=ollama|chatgpt] [--model=<ChatGPT 모델 이름>]');
    process.exitCode = 2;
    return;
  }
  const local = process.env.LOCALAPPDATA || path.join(os.homedir(), '.config');
  const result = await run({
    ...options,
    outDir: options.outDir || path.join(local, 'Suzune', 'persona-compare'),
    stateDir: path.join(local, 'Suzune', 'chatgpt-probe'),  // #66 도구와 같은 설치 식별자·client ID 를 쓴다
    print: (line) => console.log(line),
    openBrowser: probe.internals.openBrowser,
  });
  process.exitCode = result.ok ? 0 : 1;
}

if (require.main === module) main();

module.exports = { run, ENDPOINTS, LIMITS, OLLAMA_MODEL, parseArgs, loadOllamaKey, readScenarios };
