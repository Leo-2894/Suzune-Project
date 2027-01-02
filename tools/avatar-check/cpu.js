// 앱과 그 화면(WebView2)이 쓴 CPU 를 잰다(Issue #161 AV-08). 아무것도 끄거나 바꾸지 않는다.
// 쓰는 법: node tools/avatar-check/cpu.js <suzune.exe 의 PID> [초=60]   → PC 전체(모든 코어)를 100% 로 본 평균
const { execFileSync } = require("node:child_process"), os = require("node:os");
const root = Number(process.argv[2]), seconds = Number(process.argv[3] || 60);
function family() {  // 그 PID 와 그 아래 프로세스마다 지금까지 쓴 CPU 시간(초)
  const text = execFileSync("powershell", ["-NoProfile", "-Command", "Get-CimInstance Win32_Process | ForEach-Object { \"$($_.ProcessId) $($_.ParentProcessId) $([double]$_.KernelModeTime + [double]$_.UserModeTime)\" }"], { encoding: "utf8", maxBuffer: 1 << 24 });
  const all = text.trim().split(/\r?\n/).map((l) => l.split(" ").map(Number)), ids = new Set([root]);
  for (let before = 0; before !== ids.size;) { before = ids.size; for (const [id, parent] of all) if (ids.has(parent)) ids.add(id); }
  return new Map(all.filter(([id]) => ids.has(id)).map(([id, , time]) => [id, time / 1e7]));
}
const from = family(), start = process.hrtime.bigint();
if (!root || !from.has(root)) { console.error("PID " + process.argv[2] + " 를 찾지 못했어."); process.exit(2); }
setTimeout(() => {
  const to = family(), passed = Number(process.hrtime.bigint() - start) / 1e9; let spent = 0;
  for (const [id, time] of to) spent += time - (from.get(id) || 0);
  console.log((100 * spent / passed / os.cpus().length).toFixed(2) + "% (프로세스 " + to.size + "개, " + passed.toFixed(0) + "초)");
}, seconds * 1000);
