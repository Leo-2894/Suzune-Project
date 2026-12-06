// ChatGPT 구독 사용 권한(Sign in with ChatGPT 의 ChatGPT plan usage)으로 응답을 받을 수 있는지 한 번 확인하는 도구.
// 제품과 분리돼 있고 새 패키지를 쓰지 않는다(Issue #66). 실행·해제 방법: docs/operations/chatgpt-probe.md
// 토큰·인증 코드·ID 토큰은 메모리에만 두고, 파일에는 설치 식별자와 발급 client ID 만 저장한다.
'use strict';
const crypto = require('node:crypto');
const fs = require('node:fs');
const http = require('node:http');
const os = require('node:os');
const path = require('node:path');
const { spawn } = require('node:child_process');

// 공식 문서(developers.openai.com/siwc)에 적힌 주소. 실행 인자나 환경 변수로 바꿀 수 없다.
const ENDPOINTS = Object.freeze({
  issuer: 'https://auth.openai.com',
  authorize: 'https://auth.openai.com/api/accounts/authorize',
  token: 'https://auth.openai.com/api/accounts/oauth/token',
  jwks: 'https://auth.openai.com/.well-known/jwks.json',
  models: 'https://api.openai.com/v1/models',
  responses: 'https://api.openai.com/v1/responses',
});
const RESOURCE = 'https://api.openai.com/v1';
const SCOPE = 'openid profile email offline_access resource.invoke chatgpt.tokens.use.direct';
const PLAN_SCOPE = 'chatgpt.tokens.use.direct';
const APP_NAME = 'Suzune';
const SENTENCE = '오늘 하루가 너무 길었어. 짧게 한마디만 해 줘.';

const REASON_TEXT = {
  persona_unreadable: '인격 파일(docs/reference/suzune-persona.txt)을 읽을 수 없음',
  state_file_invalid: '설치 식별자 저장 파일을 읽거나 쓸 수 없음',
  access_denied: '거절: 브라우저에서 허용하지 않음',
  authorization_error: '로그인·허용 화면이 오류를 돌려줌',
  state_mismatch: 'state 불일치: 이번 실행이 보낸 요청의 응답이 아님',
  login_timeout: '시간 초과: 정해진 시간 안에 브라우저 응답이 없음',
  registration_incomplete: '등록 미완료: 발급 client ID 가 오지 않음',
  client_id_mismatch: '저장한 client ID 와 다른 값이 옴',
  code_missing: '인증 코드가 오지 않음',
  token_error: '토큰 교환 거절',
  token_unexpected: '토큰 응답 형식이 문서와 다름',
  jwks_error: 'ID 토큰 확인용 공개 키를 받지 못함',
  id_token_invalid: 'ID 토큰 확인 실패',
  scope_missing: '권한 범위 없음: ChatGPT 요금제 사용 권한(chatgpt.tokens.use.direct)을 받지 못함',
  http_error: '요청 거절',
  models_unexpected: '모델 목록 형식이 문서와 다름',
  models_empty: '목록에 보이는 모델이 없음',
  model_not_listed: '--model 로 준 이름이 목록에 없음',
  response_failed: '응답 생성 실패',
  response_incomplete: '응답이 끝까지 생성되지 않음',
  stream_incomplete: '완료 신호(response.completed) 없이 흐름이 끝남',
  timeout: '시간 초과: 서버 응답이 없음',
  network: '연결 실패',
  internal_error: '확인 도구 내부 오류',
};
// 공식 문서의 "Errors and recovery" 표에 있는 오류 코드
const CODE_TEXT = {
  subscription_sharing_user_not_eligible: '대상 아님: 이 계정·작업 공간·정책에서는 ChatGPT 요금제 사용을 할 수 없음',
  subscription_sharing_usage_limit_exceeded: '한도: ChatGPT 설정의 Usage 에서 요금제 한도와 앱 한도를 확인',
  subscription_sharing_usage_unavailable: '사용량을 지금 확인할 수 없음(일시적일 수 있음)',
  subscription_sharing_unsupported_capability: '지원하지 않는 요청 항목 또는 모델',
  subscription_sharing_route_not_supported: '이 호출 경로는 지원하지 않음',
  subscription_sharing_invalid_user: '사용자 확인 실패',
  subscription_sharing_user_unavailable: '사용자 정보를 지금 확인할 수 없음',
  chatpass_v2_scope_not_authorized: '받은 권한이 이 작업을 허용하지 않음',
  chatpass_v2_invalid_authorization_context: '받은 권한이 이 작업을 허용하지 않음',
};
// 오류 코드 없이 상태만 올 때(문서의 직접 경로 입장 거절)
const STATUS_TEXT = {
  401: '인증 또는 직접 사용 권한이 받아들여지지 않음',
  403: '대상 아님 또는 정책 거절(지원 지역 등)',
  429: '한도 초과',
  503: '이 경로를 지금 쓸 수 없음(일시적이거나 열려 있지 않음)',
};

class Stop extends Error {
  constructor(reason, detail) { super(reason); this.reason = reason; Object.assign(this, detail); }
}
// 서버가 준 글은 식별자 모양일 때만 화면에 낸다(자유 글에는 개인 정보가 있을 수 있다).
const safe = (v) => (typeof v === 'string' && /^[A-Za-z0-9_.:/-]{1,80}$/.test(v) ? v : undefined);
const printable = (text) => text.replace(/[\x00-\x08\x0b-\x1f\x7f-\x9f]/g, '');
const random = () => crypto.randomBytes(32).toString('base64url');
const validClientId = (v) => typeof v === 'string' && /^[A-Za-z0-9_-]{1,200}$/.test(v) && v !== 'dynamic_agent_client';
const transportStop = (e) => new Stop(e?.name === 'TimeoutError' ? 'timeout' : 'network', { code: safe(e?.cause?.code) });

function loadRegistration(file) {
  try {
    if (fs.existsSync(file)) {
      const saved = JSON.parse(fs.readFileSync(file, 'utf8'));
      if (/^urn:uuid:[0-9a-f-]{36}$/.test(saved.host_id) && (saved.client_id === undefined || validClientId(saved.client_id))) return saved;
    } else {
      const created = { host_id: `urn:uuid:${crypto.randomUUID()}` };
      saveRegistration(file, created);  // 첫 로그인 전에 저장한다
      return created;
    }
  } catch { /* 아래에서 같은 사유로 멈춘다 */ }
  throw new Stop('state_file_invalid');
}

function saveRegistration(file, registration) {
  try {
    fs.mkdirSync(path.dirname(file), { recursive: true });
    fs.writeFileSync(`${file}.tmp`, JSON.stringify(registration), { mode: 0o600 });
    fs.renameSync(`${file}.tmp`, file);
  } catch { throw new Stop('state_file_invalid'); }
}

// 127.0.0.1 콜백을 한 번 받는다. 브라우저에는 로컬 시작 주소를 열어 인증 주소로 넘긴다
// (식별자가 든 긴 주소를 화면과 프로세스 명령줄에 두지 않기 위해서다).
async function signIn({ endpoints, registration, openBrowser, print, timeoutMs }) {
  const state = random(), nonce = random(), verifier = random();
  const startPath = `/start/${random()}`;
  let authorizeUrl, received;
  const callback = new Promise((resolve) => { received = resolve; });
  const server = http.createServer((req, res) => {
    const at = req.url.indexOf('?');
    const route = at < 0 ? req.url : req.url.slice(0, at);
    if (req.method === 'GET' && route === startPath) {
      res.writeHead(302, { location: authorizeUrl, 'cache-control': 'no-store' });
      return res.end();
    }
    if (req.method !== 'GET' || route !== '/auth/callback') { res.writeHead(404); return res.end(); }
    res.once('close', () => received(new URLSearchParams(at < 0 ? '' : req.url.slice(at + 1))));
    res.writeHead(200, { 'content-type': 'text/html; charset=utf-8', 'cache-control': 'no-store', connection: 'close' });
    res.end('<!doctype html><meta charset="utf-8"><title>Suzune</title><p>확인 도구가 응답을 받았어. 이 창을 닫고 콘솔을 봐.</p>');
  });
  let timer, params, redirectUri;
  try {
    await new Promise((resolve, reject) => { server.once('error', reject); server.listen(0, '127.0.0.1', resolve); });
    const origin = `http://127.0.0.1:${server.address().port}`;
    redirectUri = `${origin}/auth/callback`;
    authorizeUrl = `${endpoints.authorize}?${new URLSearchParams({
      client_id: registration.client_id || 'dynamic_agent_client',
      ...(registration.client_id ? {} : { agent_name_hint: APP_NAME }),
      ext_agent_host_id: registration.host_id,
      response_type: 'code',
      redirect_uri: redirectUri,
      scope: SCOPE,
      resource: RESOURCE,
      state,
      nonce,
      code_challenge_method: 'S256',
      code_challenge: crypto.createHash('sha256').update(verifier).digest('base64url'),
    })}`;
    print(`  브라우저가 안 열리면 이 주소를 열어: ${origin}${startPath}`);
    openBrowser(`${origin}${startPath}`);
    params = await Promise.race([callback, new Promise((resolve) => { timer = setTimeout(resolve, timeoutMs, null); })]);
  } finally {
    clearTimeout(timer);
    server.close();
    server.closeAllConnections();
  }
  if (!params) throw new Stop('login_timeout');
  if (params.get('state') !== state) throw new Stop('state_mismatch');
  const error = params.get('error');
  if (error !== null) throw new Stop(error === 'access_denied' ? 'access_denied' : 'authorization_error', { code: safe(error) });
  const issued = params.get('client_id');
  if (registration.client_id) {
    if (issued !== null && issued !== registration.client_id) throw new Stop('client_id_mismatch');
  } else if (!validClientId(issued)) throw new Stop('registration_incomplete');
  const code = params.get('code');
  if (!code) throw new Stop('code_missing');
  return { code, nonce, verifier, redirectUri, clientId: registration.client_id || issued };
}

// 통과하면 null, 아니면 실패한 항목 이름. 토큰 내용은 밖으로 내보내지 않는다.
function checkIdToken(token, keys, { issuer, clientId, nonce }) {
  try {
    const [head, body, signature] = token.split('.');
    const decode = (part) => JSON.parse(Buffer.from(part, 'base64url').toString('utf8'));
    const header = decode(head), claims = decode(body);
    if (header.alg !== 'RS256' && header.alg !== 'ES256') return 'alg';
    const jwk = keys.find((k) => k.kid === header.kid && k.kty === (header.alg === 'RS256' ? 'RSA' : 'EC'));
    if (!jwk) return 'kid';
    const key = { key: crypto.createPublicKey({ key: jwk, format: 'jwk' }), dsaEncoding: 'ieee-p1363' };
    if (!crypto.verify('sha256', Buffer.from(`${head}.${body}`), key, Buffer.from(signature, 'base64url'))) return 'signature';
    if (claims.iss !== issuer) return 'iss';
    if (![].concat(claims.aud).includes(clientId)) return 'aud';
    if (!(claims.exp > Date.now() / 1000 - 60)) return 'exp';
    if (claims.nonce !== nonce) return 'nonce';
    if (typeof claims.sub !== 'string' || !claims.sub) return 'sub';
    return null;
  } catch { return 'format'; }
}

async function readJson(res) {
  try { return await res.json(); } catch (e) {
    if (e.name === 'SyntaxError') return null;
    throw transportStop(e);
  }
}

async function httpStop(reason, res) {
  const error = (await readJson(res))?.error;
  return new Stop(reason, {
    status: res.status,
    code: safe(typeof error === 'string' ? error : error?.code) || safe(error?.type),
    param: safe(error?.param),
  });
}

// 응답 흐름(SSE)을 response.completed 까지 읽는다. 첫 글자까지 걸린 시간(ms)을 돌려준다.
async function readStream(res, started, write) {
  const decoder = new TextDecoder();
  let buffer = '', first = null;
  try {
    for await (const chunk of res.body) {
      const blocks = (buffer + decoder.decode(chunk, { stream: true })).split(/\r?\n\r?\n/);
      buffer = blocks.pop();
      for (const block of blocks) {
        let event;
        try {
          event = JSON.parse(block.split(/\r?\n/).filter((l) => l.startsWith('data:')).map((l) => l.slice(5)).join('\n'));
        } catch { continue; }
        if (event?.type === 'response.output_text.delta' && typeof event.delta === 'string') {
          first ??= performance.now() - started;
          write(printable(event.delta));
        } else if (event?.type === 'response.completed') {
          return first;
        } else if (event?.type === 'response.failed') {
          throw new Stop('response_failed', { status: res.status, code: safe(event.response?.error?.code) });
        } else if (event?.type === 'response.incomplete') {
          throw new Stop('response_incomplete', { status: res.status, code: safe(event.response?.incomplete_details?.reason) });
        } else if (event?.type === 'error') {
          throw new Stop('response_failed', { status: res.status, code: safe(event.code) || safe(event.error?.code) });
        }
      }
    }
  } catch (e) {
    throw e instanceof Stop ? e : transportStop(e);
  } finally {
    if (first !== null) write('\n');
  }
  throw new Stop('stream_incomplete', { status: res.status });
}

const seconds = (ms) => (ms === null ? '글 없음' : `${(ms / 1000).toFixed(2)}초`);

// API 요청은 모델 목록 1회와 응답 2회가 전부다. 재시도하지 않고 첫 실패에서 멈춘다.
async function run({ endpoints = ENDPOINTS, stateDir, personaPath, model, print, write, openBrowser,
  fetch = globalThis.fetch, loginTimeoutMs = 300000, requestTimeoutMs = 120000 }) {
  let stage = '준비', apiCalls = 0, responseCalls = 0;
  // 리디렉션은 따라가지 않는다(토큰이 다른 주소로 가지 않게).
  const send = async (url, init) => {
    try { return await fetch(url, { ...init, redirect: 'manual', signal: AbortSignal.timeout(requestTimeoutMs) }); } catch (e) { throw transportStop(e); }
  };
  const pass = (note = '') => print(`${stage}: 통과${note}`);
  try {
    let instructions;
    try { instructions = fs.readFileSync(personaPath, 'utf8'); } catch { throw new Stop('persona_unreadable'); }
    const file = path.join(stateDir, 'registration.json');
    const registration = loadRegistration(file);

    stage = '로그인·허용';
    print(`${stage}: 브라우저에서 권한 화면을 읽고 허용하거나 취소해.`);
    const login = await signIn({ endpoints, registration, openBrowser, print, timeoutMs: loginTimeoutMs });
    if (!registration.client_id) saveRegistration(file, { ...registration, client_id: login.clientId });
    pass();

    stage = '토큰 교환';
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
    pass(' · HTTP 200');

    stage = 'ID 토큰 확인';
    const keyResponse = await send(endpoints.jwks, { headers: { accept: 'application/json' } });
    if (keyResponse.status !== 200) throw await httpStop('jwks_error', keyResponse);
    const keys = (await readJson(keyResponse))?.keys;
    const problem = checkIdToken(tokens.id_token, Array.isArray(keys) ? keys : [], { issuer: endpoints.issuer, clientId: login.clientId, nonce: login.nonce });
    if (problem) throw new Stop('id_token_invalid', { code: problem });
    pass();

    stage = '권한 범위';
    const scopes = String(tokens.scope || '').split(/\s+/).filter(Boolean);
    print(`받은 권한 범위: ${scopes.map(safe).filter(Boolean).sort().join(' ') || '(없음)'}`);
    if (!scopes.includes(PLAN_SCOPE)) throw new Stop('scope_missing');
    pass();

    const api = (url, init) => {
      apiCalls += 1;
      return send(url, { ...init, headers: { ...init.headers, authorization: `Bearer ${tokens.access_token}` } });
    };
    stage = '모델 목록';
    const modelResponse = await api(endpoints.models, { headers: { accept: 'application/json' } });
    if (modelResponse.status !== 200) throw await httpStop('http_error', modelResponse);
    const list = (await readJson(modelResponse))?.models;
    if (!Array.isArray(list)) throw new Stop('models_unexpected', { status: 200 });
    const slugs = list.filter((m) => m?.visibility === 'list').map((m) => safe(m.slug)).filter(Boolean);
    print(`모델 목록(${slugs.length}개): ${slugs.join(', ')}`);
    if (!slugs.length) throw new Stop('models_empty', { status: 200 });
    const chosen = model || slugs[0];
    if (!slugs.includes(chosen)) throw new Stop('model_not_listed');
    pass(' · HTTP 200');
    print(`쓰는 모델: ${chosen}`);

    for (const [label, extra] of [['응답 ① 시험 문장', {}], ['응답 ② 같은 문장 + 스즈네 인격', { instructions }]]) {
      stage = label;
      print(`${stage}: "${SENTENCE}"`);
      responseCalls += 1;
      const started = performance.now();
      const response = await api(endpoints.responses, {
        method: 'POST',
        headers: { accept: 'text/event-stream', 'content-type': 'application/json' },
        body: JSON.stringify({ model: chosen, input: [{ role: 'user', content: SENTENCE }], store: false, stream: true, ...extra }),
      });
      if (response.status !== 200) throw await httpStop('http_error', response);
      const first = await readStream(response, started, write);
      pass(` · HTTP 200 · 첫 응답까지 ${seconds(first)} · 전체 ${seconds(performance.now() - started)}`);
    }
    print(`결과: 성공 · 모델 ${chosen} · API 요청 ${apiCalls}회(응답 호출 ${responseCalls}회)`);
    return { ok: true, apiCalls, responseCalls };
  } catch (e) {
    const stop = e instanceof Stop ? e : new Stop('internal_error', { code: safe(e?.name) });
    const { reason, status, code, param } = stop;
    const text = (code && Object.hasOwn(CODE_TEXT, code) && CODE_TEXT[code]) || (reason === 'http_error' && STATUS_TEXT[status]) || REASON_TEXT[reason];
    print(`결과: 실패 · 단계: ${stage}${status ? ` · HTTP ${status}` : ''}${code ? ` · 오류 코드 ${code}` : ''}${param ? ` · 항목 ${param}` : ''}`);
    print(`사유: ${text} (${reason})`);
    print(`이후 호출 없음 · API 요청 ${apiCalls}회(응답 호출 ${responseCalls}회)`);
    return { ok: false, reason, status, code, apiCalls, responseCalls };
  }
}

function parseArgs(argv) {
  const options = {};
  for (const arg of argv) {
    const match = /^--model=([A-Za-z0-9_.:/-]{1,80})$/.exec(arg);
    if (!match) return null;
    options.model = match[1];
  }
  return options;
}

function openBrowser(url) {
  if (process.platform !== 'win32') return;  // 화면에 낸 로컬 주소를 직접 연다
  // 전체 경로로 부른다(현재 폴더의 같은 이름 실행 파일을 쓰지 않게).
  const exe = path.join(process.env.SystemRoot || 'C:\\Windows', 'System32', 'rundll32.exe');
  spawn(exe, ['url.dll,FileProtocolHandler', url], { detached: true, stdio: 'ignore' }).on('error', () => {}).unref();
}

async function main() {
  const options = parseArgs(process.argv.slice(2));
  if (!options) {
    console.error('사용법: node tools/chatgpt-probe/probe.js [--model=<모델 이름>]');
    process.exitCode = 2;
    return;
  }
  const local = process.env.LOCALAPPDATA || path.join(os.homedir(), '.config');
  const result = await run({
    ...options,
    stateDir: path.join(local, 'Suzune', 'chatgpt-probe'),
    personaPath: path.join(__dirname, '..', '..', 'docs', 'reference', 'suzune-persona.txt'),
    print: (line) => console.log(line),
    write: (text) => process.stdout.write(text),
    openBrowser,
  });
  process.exitCode = result.ok ? 0 : 1;
}

if (require.main === module) main();

// 인격 비교 도구(Issue #70)가 같은 로그인·응답 읽기 코드를 쓰도록 내보낸다. 이 파일의 동작은 바꾸지 않았다.
const internals = {
  Stop, safe, printable, transportStop, loadRegistration, saveRegistration, signIn, checkIdToken, readJson, httpStop, readStream,
  openBrowser, RESOURCE, PLAN_SCOPE, REASON_TEXT, CODE_TEXT, STATUS_TEXT,
};

module.exports = { run, ENDPOINTS, parseArgs, SENTENCE, internals };
