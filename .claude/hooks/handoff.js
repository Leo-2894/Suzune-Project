#!/usr/bin/env node
// 전달 누락 확인 Stop 훅(Issue #50). 표식 A·B 세션의 주 대화가 이번 턴에 PR 결과를 게시(gh pr comment·create)하고
// 그 뒤에 메시지 전송(SendMessage·send_message) 없이 끝내려 하면 한 번 막는다. 수신자와 도착 여부는 보지 않는다.
// 기록을 읽지 못하거나 오류가 나면 아무것도 하지 않고 통과한다(세션을 가두지 않는다). 승인·머지·push 규칙(guard.js)과는 별개다.
// 사용: node handoff.js  (Stop 훅 입력 JSON은 stdin)
'use strict';
const fs = require('fs');
const path = require('path');

const ROLES = ['A', 'B'];
// 명령의 시작이나 이어 쓰는 기호 뒤의 gh. 도움말(--help, -h)은 게시가 아니다. executed() 를 거친 글에만 쓴다.
const POST = /(?:^|[\n;&|(`{}])\s*gh(?:\.exe)?\s+pr\s+(?:comment|create)\b(?![^\n;&|)]*\s(?:--help|-h)(?![\w-]))/;
const SEND = /^(?:SendMessage|(?:mcp__\w+__)?send_message)$/;

const REASON = [
  '[전달 누락 확인] 이번 턴에 PR 결과를 게시했지만(gh pr comment·create) 그 뒤에 마더에게 보낸 메시지가 없다.',
  '마지막 단계로 마더 세션에 SendMessage로 결과(PR 번호, 제출 SHA, 댓글 링크)를 보내라.',
  '전송에 실패하면 한 번 다시 보내고, 그래도 실패하면 PR 댓글과 최종 응답에 "마더 전송 실패"를 남기고 끝낸다. 같은 턴에서 다시 막지 않는다.',
].join(' ');

// 시작 폴더에서 올라가 만나는 첫 저장소(worktree) 루트의 표식. 없으면 ''.
function marker(start) {
  if (typeof start !== 'string' || !start) return '';
  for (let dir = path.resolve(start); ; dir = path.dirname(dir)) {
    if (fs.existsSync(path.join(dir, '.git'))) {
      try {
        return fs.readFileSync(path.join(dir, '.claude', 'session-role'), 'utf8').trim().toUpperCase();
      } catch {
        return '';
      }
    }
    if (path.dirname(dir) === dir) return '';
  }
}

// 셸 명령에서 실행되는 부분만 남긴다: 따옴표 본문, heredoc·here-string, 주석은 뺀다(그 안의 문구는 게시가 아니다).
// 큰따옴표 안의 $( ) (bash 는 역따옴표도) 는 실행되므로 남긴다. powershell 이면 이스케이프가 역따옴표이고 here-string 이 @' '@ 꼴이다.
function executed(command, powershell) {
  const escape = powershell ? '`' : '\\';
  let i = 0;
  const heredocs = [];
  const skipPast = (mark, from) => {
    const at = command.indexOf(mark, from);
    return at < 0 ? command.length : at + mark.length;
  };
  // closer 가 있으면 그 문자(괄호 깊이 0)까지, 없으면 끝까지 읽는다
  function code(closer) {
    let out = '';
    let depth = 0;
    while (i < command.length) {
      const c = command[i];
      const next = command[i + 1];
      if (closer && c === closer && depth === 0) {
        i++;
        return out;
      }
      if (c === escape) {
        out += ' ';
        i += 2;
      } else if (powershell && c === '@' && (next === "'" || next === '"') && /^\r?\n/.test(command.slice(i + 2, i + 4))) {
        if (next === "'") i = skipPast("\n'@", i + 2);
        else {
          i += 2;
          out += quoted('\n"@');
        }
        out += '_';
      } else if (c === "'") {
        i = skipPast("'", i + 1);
        out += '_';
      } else if (c === '"') {
        i++;
        out += `${quoted('"')}_`;
      } else if (powershell && c === '<' && next === '#') {
        i = skipPast('#>', i + 2);
      } else if (c === '#' && (i === 0 || /[\s;&|(]/.test(command[i - 1]))) {
        while (i < command.length && command[i] !== '\n') i++;
      } else if (!powershell && c === '<' && next === '<' && command[i + 2] !== '<' && command[i - 1] !== '<') {
        const m = /^<<(-?)[ \t]*(\\?)(["']?)([A-Za-z_][^\s"';&|<>()]*)\3/.exec(command.slice(i)); // 숫자 시프트($((1<<2)))는 heredoc 이 아니다
        if (m) heredocs.push({ tab: m[1] === '-', word: m[4] });
        out += ' ';
        i += m ? m[0].length : 2;
      } else if (c === '\n' && heredocs.length) {
        out += '\n';
        i++;
        while (heredocs.length && i < command.length) {
          const end = command.indexOf('\n', i);
          const line = command.slice(i, end < 0 ? command.length : end).replace(/\r$/, '');
          i = end < 0 ? command.length : end + 1;
          if ((heredocs[0].tab ? line.replace(/^\t+/, '') : line) === heredocs[0].word) heredocs.shift();
        }
      } else if (!powershell && c === '`' && closer !== '`') {
        i++;
        out += `(${code('`')})`;
      } else {
        if (c === '(') depth++;
        else if (c === ')') depth--;
        out += c;
        i++;
      }
    }
    return out;
  }
  // 큰따옴표 본문: 글은 버리고 그 안에서 실행되는 부분만 돌려준다
  function quoted(end) {
    let out = '';
    while (i < command.length) {
      if (command.startsWith(end, i)) {
        i += end.length;
        break;
      }
      if (command[i] === escape) i += 2;
      else if (command[i] === '$' && command[i + 1] === '(') {
        i += 2;
        out += `(${code(')')})`;
      } else if (!powershell && command[i] === '`') {
        i++;
        out += `(${code('`')})`;
      } else i++;
    }
    return out;
  }
  return code('');
}

const readEntries = (file) =>
  fs
    .readFileSync(file, 'utf8')
    .split('\n')
    .map((line) => {
      try {
        return JSON.parse(line);
      } catch {
        return null;
      }
    })
    .filter((e) => e && typeof e === 'object' && !e.isSidechain);

const blocks = (e) => (e.message && Array.isArray(e.message.content) ? e.message.content : []);

// 턴의 시작: 사람·다른 세션·백그라운드 알림이 보낸 입력. 도구 결과, 중간 안내(isMeta), 압축 요약은 아니다.
function startsTurn(e) {
  if (e.type !== 'user' || e.isCompactSummary) return false;
  if (e.turnOrigin) return true;
  return !e.isMeta && !!e.message && !blocks(e).some((b) => b.type === 'tool_result');
}

const resultText = (content) => (typeof content === 'string' ? content : Array.isArray(content) ? content.map((c) => (c && c.text) || '').join('') : '');

// 전송 도구는 오류 표시 없이 {"success":false}를 돌려줄 수 있다.
function delivered(result) {
  try {
    return JSON.parse(resultText(result.content)).success !== false;
  } catch {
    return true;
  }
}

// 이번 턴의 마지막 성공한 게시 뒤에 성공한 전송이 없는가
function unsent(entries) {
  let from = 0;
  entries.forEach((e, i) => {
    if (startsTurn(e)) from = i;
  });
  const calls = new Map();
  let order = 0;
  let lastPost = -1;
  let lastSend = -1;
  for (const e of entries.slice(from)) {
    for (const b of blocks(e)) {
      if (b.type === 'tool_use' && !calls.has(b.id)) { // 같은 호출이 기록에 두 번 남기도 한다(실측)
        const command = b.input && typeof b.input.command === 'string' ? b.input.command : '';
        if ((b.name === 'Bash' || b.name === 'PowerShell') && POST.test(executed(command, b.name === 'PowerShell'))) calls.set(b.id, { kind: 'post', at: order++ });
        else if (SEND.test(b.name || '')) calls.set(b.id, { kind: 'send', at: order++ });
      } else if (b.type === 'tool_result') {
        const call = calls.get(b.tool_use_id);
        if (!call || b.is_error) continue;
        if (call.kind === 'post') lastPost = Math.max(lastPost, call.at);
        else if (delivered(b)) lastSend = Math.max(lastSend, call.at);
      }
    }
  }
  return lastPost >= 0 && lastSend < lastPost;
}

function handle(input) {
  if (!input || input.stop_hook_active || input.agent_id) return null;
  if (input.agent_type) return null; // 서브에이전트와 CLI --agent(마더·C). A·B 앱 세션의 주 대화에는 없다
  if (typeof input.transcript_path !== 'string') return null;
  let role = marker(input.cwd);
  if (role && !ROLES.includes(role)) return null;
  let entries;
  try {
    entries = readEntries(input.transcript_path);
  } catch {
    return null; // 기록을 읽지 못하면 막지 않는다
  }
  if (!role) {
    // 평가용 worktree 등 표식 없는 폴더로 옮긴 세션: 기록에 남은 처음 작업 폴더의 표식을 본다
    const first = entries.find((e) => typeof e.cwd === 'string');
    role = marker(first && first.cwd);
  }
  if (!ROLES.includes(role)) return null;
  return unsent(entries) ? { decision: 'block', reason: REASON } : null;
}

if (require.main === module) {
  try {
    const out = handle(JSON.parse(fs.readFileSync(0, 'utf8').replace(/^\uFEFF/, '')));
    if (out) process.stdout.write(JSON.stringify(out));
  } catch (e) {
    process.stderr.write(`handoff.js: 처리하지 못해 아무 동작 없이 통과한다 (${e.message})\n`);
  }
}

module.exports = { handle };
