// 가짜 인증·API 서버(127.0.0.1)로만 시험한다. 실제 계정과 외부 주소는 쓰지 않는다. 실행: node --test tools/chatgpt-probe/probe.test.js
'use strict';
const test = require('node:test');
const assert = require('node:assert');
const crypto = require('node:crypto');
const fs = require('node:fs');
const http = require('node:http');
const os = require('node:os');
const path = require('node:path');
const util = require('node:util');
const { run, ENDPOINTS, parseArgs, SENTENCE } = require('./probe.js');

const PERSONA = path.join(__dirname, '..', '..', 'docs', 'reference', 'suzune-persona.txt');
// 출력과 파일에 나타나면 안 되는 가짜 값
const SECRET = {
  access: 'FAKEACCESS-9f1c2d7e5b8a4c36', refresh: 'FAKEREFRESH-1a2b3c4d5e6f7081', code: 'FAKECODE-77aa88bb99cc00dd',
  email: 'someone.fake@example.invalid', name: 'FAKE PERSON NAME', sub: 'FAKESUB-0011223344556677', clientId: 'oaiapp_FAKECLIENT0123456789',
};
const SCOPES = 'chatgpt.tokens.use.direct email offline_access openid profile resource.invoke';
const MODELS = { models: [
  { slug: 'hidden-model', display_name: 'Hidden', visibility: 'hide' },
  { slug: 'fake-model-a', display_name: 'A', visibility: 'list' },
  { slug: 'fake-model-b', display_name: 'B', visibility: 'list' },
] };
const { publicKey, privateKey } = crypto.generateKeyPairSync('rsa', { modulusLength: 2048 });
const b64 = (v) => Buffer.from(typeof v === 'string' ? v : JSON.stringify(v)).toString('base64url');
function idToken(claims, key = privateKey) {
  const head = `${b64({ alg: 'RS256', kid: 'k1' })}.${b64(claims)}`;
  return `${head}.${crypto.sign('sha256', Buffer.from(head), key).toString('base64url')}`;
}
const sse = (events) => events.map((e) => `event: ${e.type}\r\ndata: ${JSON.stringify(e)}\r\n\r\n`).join('');
const okStream = (text) => ({ stream: sse([
  { type: 'response.created' },
  { type: 'response.output_text.delta', delta: text.slice(0, 3) },
  { type: 'response.output_text.delta', delta: text.slice(3) },
  { type: 'response.completed', response: {} },
]) });

// scenario: 단계별로 정상 동작을 바꾼다.
async function probe(scenario = {}, options = {}) {
  const requests = [], fetched = [];
  let authorize = null;
  const server = http.createServer((req, res) => {
    const chunks = [];
    req.on('data', (c) => chunks.push(c));
    req.on('end', () => {
      const body = Buffer.concat(chunks).toString('utf8');
      const request = { method: req.method, path: req.url, headers: req.headers, body };
      requests.push(request);
      let reply;
      if (req.url === '/api/accounts/oauth/token') {
        const form = new URLSearchParams(body);
        const challenge = crypto.createHash('sha256').update(form.get('code_verifier') || '').digest('base64url');
        const claims = { iss: base, aud: form.get('client_id'), sub: SECRET.sub, email: SECRET.email, name: SECRET.name, nonce: authorize.get('nonce'), exp: Math.floor(Date.now() / 1000) + 600 };
        reply = challenge !== authorize.get('code_challenge') || form.get('redirect_uri') !== authorize.get('redirect_uri') ? { status: 400, body: { error: 'invalid_grant' } }
          : { body: { access_token: SECRET.access, refresh_token: SECRET.refresh, id_token: idToken(claims), token_type: 'Bearer', expires_in: 3600, scope: SCOPES } };
        if (scenario.token) reply = scenario.token(reply, claims);
      } else if (req.url === '/.well-known/jwks.json') {
        reply = scenario.jwks ? scenario.jwks() : { body: { keys: [{ ...publicKey.export({ format: 'jwk' }), kid: 'k1', alg: 'RS256', use: 'sig' }] } };
      } else if (req.url === '/v1/models') {
        reply = scenario.models ? scenario.models() : { body: MODELS };
      } else if (req.url === '/v1/responses') {
        const nth = requests.filter((r) => r.path === '/v1/responses').length;
        reply = scenario.responses ? scenario.responses(nth) : okStream(nth === 1 ? '첫 번째 가짜 답' : '두 번째 가짜 답');
      } else reply = { status: 404, body: {} };
      if (reply.hang) return;
      if (reply.stream !== undefined) {
        res.writeHead(200, { 'content-type': 'text/event-stream' });
        return reply.stall ? res.write(reply.stream) : res.end(reply.stream);  // stall: 보내다 멈춘다
      }
      res.writeHead(reply.status || 200, { 'content-type': 'application/json', ...reply.headers });
      res.end(typeof reply.body === 'string' ? reply.body : JSON.stringify(reply.body));
    });
  });
  await new Promise((r) => server.listen(0, '127.0.0.1', r));
  const base = `http://127.0.0.1:${server.address().port}`;
  const endpoints = {
    issuer: base, authorize: `${base}/api/accounts/authorize`, token: `${base}/api/accounts/oauth/token`,
    jwks: `${base}/.well-known/jwks.json`, models: `${base}/v1/models`, responses: `${base}/v1/responses`,
  };
  const stateDir = options.stateDir || fs.mkdtempSync(path.join(os.tmpdir(), 'chatgpt probe 시험-'));
  let output = '';
  const callbackPages = [];
  // 가짜 브라우저: 시작 주소의 리디렉션을 읽고 콜백을 부른다.
  const openBrowser = async (url) => {
    const start = await fetch(url, { redirect: 'manual' });
    const target = new URL(start.headers.get('location'));
    authorize = target.searchParams;
    authorize.target = target.origin + target.pathname;
    const redirect = new URL(authorize.get('redirect_uri'));
    const ok = { code: SECRET.code, state: authorize.get('state'), scope: SCOPES };
    if (authorize.get('client_id') === 'dynamic_agent_client') ok.client_id = SECRET.clientId;
    const params = scenario.callback ? scenario.callback(ok) : ok;
    if (!params) return;
    redirect.search = new URLSearchParams(params).toString();
    const page = await fetch(redirect);
    callbackPages.push(await page.text());
  };
  let browserError = null, result;
  // print 를 거치지 않고 console 로 새는 글도 출력으로 본다.
  const methods = ['log', 'info', 'warn', 'error', 'debug'];
  const originals = methods.map((m) => console[m]);
  for (const m of methods) console[m] = (...args) => { output += `${util.format(...args)}\n`; };
  try {
    result = await run({
      endpoints, stateDir, personaPath: PERSONA, model: options.model,
      print: (line) => { output += `${line}\n`; }, write: (text) => { output += text; },
      openBrowser: (url) => openBrowser(url).catch((e) => { browserError = e; }),
      fetch: (url, init) => { fetched.push(String(url)); return fetch(url, init); },
      loginTimeoutMs: options.loginTimeoutMs || 5000, requestTimeoutMs: options.requestTimeoutMs || 5000,
    });
  } finally { methods.forEach((m, i) => { console[m] = originals[i]; }); }
  server.closeAllConnections();
  await new Promise((r) => server.close(r));
  assert.ifError(browserError);
  const files = fs.readdirSync(stateDir).map((name) => ({ name, text: fs.readFileSync(path.join(stateDir, name), 'utf8') }));
  const to = (p) => requests.filter((r) => r.path === p);
  return {
    result, output, requests, fetched, endpoints, authorize, files, stateDir, callbackPages,
    tokens: to('/api/accounts/oauth/token'), models: to('/v1/models'), responses: to('/v1/responses'),
  };
}

test('정상 흐름: 동적 등록, PKCE, 권한 확인, 모델 목록, 응답 두 번', async () => {
  const r = await probe();
  assert.deepStrictEqual(r.result, { ok: true, apiCalls: 3, responseCalls: 2 }, r.output);

  const a = r.authorize;
  assert.strictEqual(a.target, r.endpoints.authorize);
  assert.strictEqual(a.get('client_id'), 'dynamic_agent_client');
  assert.strictEqual(a.get('agent_name_hint'), 'Suzune');
  assert.match(a.get('ext_agent_host_id'), /^urn:uuid:[0-9a-f-]{36}$/);
  assert.strictEqual(a.get('response_type'), 'code');
  assert.match(a.get('redirect_uri'), /^http:\/\/127\.0\.0\.1:\d+\/auth\/callback$/);
  assert.strictEqual(a.get('scope'), 'openid profile email offline_access resource.invoke chatgpt.tokens.use.direct');
  assert.strictEqual(a.get('resource'), 'https://api.openai.com/v1');
  assert.strictEqual(a.get('code_challenge_method'), 'S256');
  assert.ok(a.get('state').length >= 32 && a.get('nonce').length >= 32 && a.get('state') !== a.get('nonce'));

  assert.strictEqual(r.tokens.length, 1);
  assert.match(r.tokens[0].headers['content-type'], /^application\/x-www-form-urlencoded/);
  const form = Object.fromEntries(new URLSearchParams(r.tokens[0].body));
  assert.deepStrictEqual(Object.keys(form).sort(), ['client_id', 'code', 'code_verifier', 'grant_type', 'redirect_uri', 'resource']);
  assert.strictEqual(form.grant_type, 'authorization_code');
  assert.strictEqual(form.client_id, SECRET.clientId);
  assert.strictEqual(form.code, SECRET.code);
  assert.strictEqual(form.resource, 'https://api.openai.com/v1');

  assert.deepStrictEqual(r.requests.map((q) => `${q.method} ${q.path}`), [
    'POST /api/accounts/oauth/token', 'GET /.well-known/jwks.json', 'GET /v1/models', 'POST /v1/responses', 'POST /v1/responses',
  ]);
  for (const q of [...r.models, ...r.responses]) assert.strictEqual(q.headers.authorization, `Bearer ${SECRET.access}`);
  const input = [{ role: 'user', content: SENTENCE }];
  assert.deepStrictEqual(JSON.parse(r.responses[0].body), { model: 'fake-model-a', input, store: false, stream: true });
  assert.deepStrictEqual(JSON.parse(r.responses[1].body), { model: 'fake-model-a', input, store: false, stream: true, instructions: fs.readFileSync(PERSONA, 'utf8') });

  for (const part of [...SCOPES.split(' '), 'fake-model-a', 'fake-model-b', '첫 번째 가짜 답', '두 번째 가짜 답', '첫 응답까지', '전체', '결과: 성공', 'API 요청 3회(응답 호출 2회)']) {
    assert.ok(r.output.includes(part), `출력에 없음: ${part}\n${r.output}`);
  }
  assert.ok(!r.output.includes('hidden-model'));
});

test('토큰·코드·개인 식별 정보는 출력·파일·콜백 화면에 없고, 설정한 주소만 접속한다', async () => {
  const r = await probe();
  const a = r.authorize;
  const form = new URLSearchParams(r.tokens[0].body);
  const hostId = a.get('ext_agent_host_id');
  const jwt = /eyJ[A-Za-z0-9_-]{10,}\./;
  const secrets = [...Object.values(SECRET), hostId, a.get('state'), a.get('nonce'), form.get('code_verifier')];
  for (const s of secrets) assert.ok(!r.output.includes(s) && !r.callbackPages.join('').includes(s), `출력에 비밀값: ${s}`);
  assert.ok(!jwt.test(r.output));
  assert.deepStrictEqual(r.files.map((f) => f.name), ['registration.json']);
  assert.deepStrictEqual(JSON.parse(r.files[0].text), { host_id: hostId, client_id: SECRET.clientId });
  assert.deepStrictEqual(r.fetched, [r.endpoints.token, r.endpoints.jwks, r.endpoints.models, r.endpoints.responses, r.endpoints.responses]);
});

test('두 번째 실행은 저장한 발급 client ID 로 다시 허용을 받는다', async () => {
  const first = await probe();
  const second = await probe({}, { stateDir: first.stateDir });
  assert.strictEqual(second.result.ok, true, second.output);
  assert.strictEqual(second.authorize.get('client_id'), SECRET.clientId);
  assert.strictEqual(second.authorize.get('agent_name_hint'), null);
  assert.strictEqual(second.authorize.get('ext_agent_host_id'), first.authorize.get('ext_agent_host_id'));
  const other = await probe({ callback: (ok) => ({ ...ok, client_id: 'oaiapp_OTHER' }) }, { stateDir: first.stateDir });
  assert.strictEqual(other.result.reason, 'client_id_mismatch');
  assert.strictEqual(other.requests.length, 0);
});

// 실패 주입: [이름, scenario, options, 기대 결과, 모델 목록 요청 수, 응답 요청 수, 출력에 있어야 할 글]
const reject = (status, error) => () => ({ status, body: { error } });
const withoutPlan = (reply) => ({ body: { ...reply.body, scope: 'openid profile email offline_access' } });
const badToken = (change, key) => (reply, claims) => ({ body: { ...reply.body, id_token: idToken({ ...claims, ...change }, key) } });
const otherKey = crypto.generateKeyPairSync('rsa', { modulusLength: 2048 }).privateKey;
const events = (...list) => () => ({ stream: sse(list) });
const middle = { type: 'response.output_text.delta', delta: '중간' };
const LIMIT = 'subscription_sharing_usage_limit_exceeded';
const NOT_ELIGIBLE = 'subscription_sharing_user_not_eligible';
const cases = [
  ['허용 거절', { callback: (ok) => ({ error: 'access_denied', state: ok.state }) }, {}, { reason: 'access_denied' }, 0, 0, '거절'],
  ['다른 로그인 오류', { callback: (ok) => ({ error: 'invalid_scope', state: ok.state }) }, {}, { reason: 'authorization_error', code: 'invalid_scope' }, 0, 0, 'invalid_scope'],
  ['state 불일치', { callback: (ok) => ({ ...ok, state: 'forged' }) }, {}, { reason: 'state_mismatch' }, 0, 0, 'state 불일치'],
  ['state 없는 거절', { callback: () => ({ error: 'access_denied' }) }, {}, { reason: 'state_mismatch' }, 0, 0, 'state 불일치'],
  ['브라우저 시간 초과', { callback: () => null }, { loginTimeoutMs: 200 }, { reason: 'login_timeout' }, 0, 0, '시간 초과'],
  ['발급 client ID 없음', { callback: ({ code, state }) => ({ code, state }) }, {}, { reason: 'registration_incomplete' }, 0, 0, '등록 미완료'],
  ['임시 client ID 를 돌려줌', { callback: (ok) => ({ ...ok, client_id: 'dynamic_agent_client' }) }, {}, { reason: 'registration_incomplete' }, 0, 0, '등록 미완료'],
  ['코드 없음', { callback: ({ state, client_id }) => ({ state, client_id }) }, {}, { reason: 'code_missing' }, 0, 0, '인증 코드'],
  ['토큰 교환 거절', { token: () => ({ status: 400, body: { error: 'invalid_grant', error_description: SECRET.email } }) }, {}, { reason: 'token_error', status: 400, code: 'invalid_grant' }, 0, 0, 'invalid_grant'],
  ['토큰 응답 형식', { token: () => ({ body: {} }) }, {}, { reason: 'token_unexpected' }, 0, 0, '문서와 다름'],
  ['공개 키 요청 실패', { jwks: () => ({ status: 500, body: {} }) }, {}, { reason: 'jwks_error', status: 500 }, 0, 0, '공개 키'],
  ['ID 토큰 서명',{ token: badToken({}, otherKey) }, {}, { reason: 'id_token_invalid', code: 'signature' }, 0, 0, 'ID 토큰'],
  ['ID 토큰 발급자', { token: badToken({ iss: 'https://elsewhere.invalid' }) }, {}, { reason: 'id_token_invalid', code: 'iss' }, 0, 0, 'ID 토큰'],
  ['ID 토큰 대상', { token: badToken({ aud: 'oaiapp_OTHER' }) }, {}, { reason: 'id_token_invalid', code: 'aud' }, 0, 0, 'ID 토큰'],
  ['ID 토큰 만료', { token: badToken({ exp: 1 }) }, {}, { reason: 'id_token_invalid', code: 'exp' }, 0, 0, 'ID 토큰'],
  ['ID 토큰 nonce', { token: badToken({ nonce: 'old' }) }, {}, { reason: 'id_token_invalid', code: 'nonce' }, 0, 0, 'ID 토큰'],
  ['권한 범위 없음', { token: withoutPlan }, {}, { reason: 'scope_missing' }, 0, 0, '권한 범위 없음'],
  ['대상 아님 403', { models: reject(403, { code: NOT_ELIGIBLE, message: SECRET.email }) }, {}, { reason: 'http_error', status: 403, code: NOT_ELIGIBLE }, 1, 0, '대상 아님'],
  ['코드 없는 403', { models: () => ({ status: 403, body: { detail: `${SECRET.name} is not allowed` } }) }, {}, { reason: 'http_error', status: 403 }, 1, 0, '대상 아님'],
  ['본문이 JSON 이 아님', { models: () => ({ status: 503, body: `<html>${SECRET.email}` }) }, {}, { reason: 'http_error', status: 503 }, 1, 0, '지금 쓸 수 없음'],
  ['깨진 JSON 본문', { models: () => ({ body: `{"models": ${SECRET.email}` }) }, {}, { reason: 'models_unexpected' }, 1, 0, '문서와 다름'],
  ['모델 목록 형식', { models: () => ({ body: { data: [] } }) }, {}, { reason: 'models_unexpected' }, 1, 0, '문서와 다름'],
  ['보이는 모델 없음', { models: () => ({ body: { models: [] } }) }, {}, { reason: 'models_empty' }, 1, 0, '모델이 없음'],
  ['목록에 없는 --model', {}, { model: 'hidden-model' }, { reason: 'model_not_listed' }, 1, 0, '목록에 없음'],
  ['모델 목록 시간 초과', { models: () => ({ hang: true }) }, { requestTimeoutMs: 300 }, { reason: 'timeout' }, 1, 0, '시간 초과'],
  ['한도 429', { responses: reject(429, { code: LIMIT }) }, {}, { reason: 'http_error', status: 429, code: LIMIT }, 1, 1, '한도'],
  ['지원하지 않는 항목', { responses: reject(400, { code: 'subscription_sharing_unsupported_capability', param: 'instructions' }) }, {}, { reason: 'http_error', status: 400 }, 1, 1, '항목 instructions'],
  ['두 번째 응답 거절', { responses: (n) => (n === 1 ? okStream('첫 번째 가짜 답') : { status: 429, body: {} }) }, {}, { reason: 'http_error', status: 429 }, 1, 2, '한도 초과'],
  ['흐름 중 한도', { responses: events(middle, { type: 'response.failed', response: { error: { code: LIMIT } } }) }, {}, { reason: 'response_failed', code: LIMIT }, 1, 1, '한도'],
  ['흐름의 error 사건', { responses: events({ type: 'error', code: 'server_error' }) }, {}, { reason: 'response_failed', code: 'server_error' }, 1, 1, 'server_error'],
  ['미완성 응답', { responses: events({ type: 'response.incomplete', response: { incomplete_details: { reason: 'max_output_tokens' } } }) }, {}, { reason: 'response_incomplete' }, 1, 1, '끝까지'],
  ['완료 신호 없음', { responses: events(middle) }, {}, { reason: 'stream_incomplete' }, 1, 1, 'response.completed'],
  ['응답 시간 초과', { responses: () => ({ hang: true }) }, { requestTimeoutMs: 300 }, { reason: 'timeout' }, 1, 1, '시간 초과'],
  ['흐름 중 시간 초과', { responses: () => ({ stream: sse([middle]), stall: true }) }, { requestTimeoutMs: 300 }, { reason: 'timeout' }, 1, 1, '시간 초과'],
];
for (const [label, scenario, options, expected, models, responses, text] of cases) {
  test(`실패: ${label}`, async () => {
    const r = await probe(scenario, options);
    assert.strictEqual(r.result.ok, false, r.output);
    for (const [k, v] of Object.entries(expected)) assert.strictEqual(r.result[k], v, `${k}\n${r.output}`);
    assert.deepStrictEqual([r.models.length, r.responses.length], [models, responses], r.output);
    assert.deepStrictEqual([r.result.apiCalls, r.result.responseCalls], [models + responses, responses]);
    assert.ok(r.output.includes(text) && r.output.includes('이후 호출 없음'), r.output);
    for (const s of Object.values(SECRET)) assert.ok(!r.output.includes(s), `출력에 비밀값: ${s}`);
    for (const f of r.files) for (const s of [SECRET.access, SECRET.refresh, SECRET.code, SECRET.email, SECRET.sub]) assert.ok(!f.text.includes(s));
    assert.deepStrictEqual(r.files.map((f) => f.name), ['registration.json']);
  });
}

test('API 의 리디렉션은 따라가지 않는다', async () => {
  let elsewhere = 0;
  const other = http.createServer((req, res) => { elsewhere += 1; res.end('{}'); });
  await new Promise((r) => other.listen(0, '127.0.0.1', r));
  const r = await probe({ models: () => ({ status: 302, headers: { location: `http://127.0.0.1:${other.address().port}/steal` }, body: {} }) });
  other.close();
  assert.deepStrictEqual([r.result.reason, r.result.status, elsewhere, r.responses.length], ['http_error', 302, 0, 0], r.output);
});

test('--model 로 목록의 다른 모델을 고른다', async () => {
  const r = await probe({}, { model: 'fake-model-b' });
  assert.deepStrictEqual(r.responses.map((q) => JSON.parse(q.body).model), ['fake-model-b', 'fake-model-b'], r.output);
});

test('응답 글의 터미널 제어 문자는 지운다', async () => {
  const r = await probe({ responses: () => okStream('가나다\u001b]0;x\u0007라') });
  assert.ok(r.output.includes('가나다]0;x라') && !r.output.includes('\u001b'), r.output);
});

test('깨진 저장 파일이면 로그인 전에 멈춘다', async () => {
  const stateDir = fs.mkdtempSync(path.join(os.tmpdir(), 'chatgpt probe 시험-'));
  fs.writeFileSync(path.join(stateDir, 'registration.json'), '{broken');
  let opened = 0, output = '';
  const result = await run({ stateDir, personaPath: PERSONA, print: (l) => { output += l; }, write: () => {}, openBrowser: () => { opened += 1; }, fetch: () => assert.fail('요청') });
  assert.deepStrictEqual([result.reason, opened, fs.readFileSync(path.join(stateDir, 'registration.json'), 'utf8')], ['state_file_invalid', 0, '{broken'], output);
});

test('실제 실행의 접속 주소는 문서의 주소이고 실행 인자로 바꿀 수 없다', () => {
  assert.deepStrictEqual({ ...ENDPOINTS }, {
    issuer: 'https://auth.openai.com',
    authorize: 'https://auth.openai.com/api/accounts/authorize',
    token: 'https://auth.openai.com/api/accounts/oauth/token',
    jwks: 'https://auth.openai.com/.well-known/jwks.json',
    models: 'https://api.openai.com/v1/models',
    responses: 'https://api.openai.com/v1/responses',
  });
  assert.ok(Object.isFrozen(ENDPOINTS));
  assert.deepStrictEqual(parseArgs([]), {});
  assert.deepStrictEqual(parseArgs(['--model=fake-model-b']), { model: 'fake-model-b' });
  for (const bad of [['--base-url=http://x'], ['--model='], ['--model=a b'], ['extra'], ['--help']]) assert.strictEqual(parseArgs(bad), null);
});
