# 설치 프로그램을 처음부터 끝까지 시험한다(Issue #105 ST-01~ST-08). GitHub Actions 전용: 설치·제거를 실제로 하고 창을 띄운다.
# 저장소를 받지 않은 job 에서 돈다. 모의 모드만 쓰므로 ChatGPT·Ollama 호출은 없다.
param([Parameter(Mandatory)][string]$Setup, [Parameter(Mandatory)][string]$OldSetup)
$ErrorActionPreference = 'Stop'
if (-not $env:GITHUB_ACTIONS) { throw 'GitHub Actions 에서만 실행해. 이 PC 에는 설치하지 않아.' }

function Check($ok, $what) { if (-not $ok) { throw "실패: $what" }; Write-Host "  ok  $what" }
function Step($name) { Write-Host "`n== $name" }

$base = Join-Path $env:RUNNER_TEMP '스즈네 시험'
$app = Join-Path $base '설치 폴더\Suzune'
$exe = Join-Path $app 'suzune.exe'
$data = Join-Path $env:APPDATA 'Suzune'
$local = Join-Path $env:LOCALAPPDATA 'Suzune'
$uninstallKey = 'Software\Microsoft\Windows\CurrentVersion\Uninstall\{6B1E2C8A-4F57-4E0B-9C0A-5D1B7C3E9A21}_is1'
$startLink = Join-Path ([Environment]::GetFolderPath('Programs')) 'Suzune.lnk'
$deskLink = Join-Path ([Environment]::GetFolderPath('Desktop')) 'Suzune.lnk'
New-Item -ItemType Directory -Force $base | Out-Null

Step '시작 전: 저장소도 빌드 폴더도 없다'
Check (-not (Test-Path (Join-Path $env:GITHUB_WORKSPACE 'CMakeLists.txt'))) '저장소를 받지 않았다'
Check (-not (Test-Path $data) -and -not (Test-Path $local)) '이전 사용자 데이터가 없다'

function Install($file, $extra) {
    $log = Join-Path $base 'setup.log'
    $a = @('/VERYSILENT', '/SUPPRESSMSGBOXES', '/NORESTART', "/DIR=`"$app`"", "/LOG=`"$log`"") + $extra
    $p = Start-Process -FilePath $file -ArgumentList $a -PassThru
    if (-not $p.WaitForExit(180000)) { throw '설치가 3분 안에 끝나지 않았어(확인 창이 떴을 수 있어)' }
    if ($p.ExitCode) { Get-Content $log -Tail 40; throw "설치 종료 코드 $($p.ExitCode)" }
}

Step 'ST-01 ST-03 관리자 권한 없이 조용히 설치 (한글·공백 경로)'
$bytes = [Text.Encoding]::GetEncoding(28591).GetString([IO.File]::ReadAllBytes($OldSetup))
Check ($bytes -match 'requestedExecutionLevel\s+level="asInvoker"') '설치 파일이 관리자 권한을 요구하지 않는다(asInvoker)'
Install $OldSetup @('/TASKS=desktopicon')
Check (Test-Path -LiteralPath $exe) "설치됨: $app"
Check (Test-Path "HKCU:\$uninstallKey") '설치된 앱 목록에 현재 사용자로 등록됐다'
Check (-not (Test-Path "HKLM:\$uninstallKey")) '컴퓨터 전체 등록은 없다'
Check ((Test-Path $startLink) -and (Test-Path $deskLink)) '시작 메뉴와 바탕화면 바로 가기가 있다'

Step 'ST-02 설치된 실행 파일의 의존 DLL'
& (Join-Path $PSScriptRoot 'check-deps.ps1') -Root $app

Step 'ST-08 설치 폴더에 개인 파일·키·그림이 없고 고지가 있다'
$files = @(Get-ChildItem -LiteralPath $app -Recurse -File)
$files | ForEach-Object { Write-Host "  $($_.FullName.Substring($app.Length + 1))  $($_.Length)" }
# unins000.dat 는 Inno Setup 이 제거할 때 쓰는 기록이다(내용은 아래 키 검사가 본다)
Check (-not ($files | Where-Object { $_.Name -ne 'unins000.dat' -and $_.Extension -in '.png', '.jpg', '.jpeg', '.webp', '.gif', '.bmp', '.dat', '.env', '.pdb', '.wav' })) '그림·인증 파일·디버그 파일이 없다'
$secret = 'sk-[A-Za-z0-9_-]{32,}|gh[pousr]_[A-Za-z0-9]{30,}|eyJ[A-Za-z0-9_-]{20,}\.eyJ[A-Za-z0-9_-]{20,}\.'
$leaks = @($files | Where-Object { [Text.Encoding]::GetEncoding(28591).GetString([IO.File]::ReadAllBytes($_.FullName)) -cmatch $secret })
Check ($leaks.Count -eq 0) '키·토큰 모양의 글이 없다'
foreach ($n in 'THIRD_PARTY.md', 'WebView2-LICENSE.txt', 'WebView2-NOTICE.txt', 'Microsoft-VC-runtime.txt') { Check (Test-Path -LiteralPath (Join-Path $app "licenses\$n")) "고지: $n" }

# 앱을 띄울 때는 runner 의 파이썬·컴파일러가 PATH 에 없게 한다
$env:PATH = "$env:SystemRoot\System32;$env:SystemRoot"
Remove-Item Env:SUZUNE_KOKORO_RUNTIME, Env:PYTHONHOME, Env:PYTHONPATH -ErrorAction SilentlyContinue

function Start-Server([string[]]$extra, $port) {
    $log = Join-Path $base "server-$port.log"
    $p = Start-Process -FilePath $exe -ArgumentList (@('--no-open', "--port=$port") + $extra) -RedirectStandardOutput $log -RedirectStandardError "$log.err" -PassThru
    foreach ($i in 1..100) {
        if ((Test-Path $log) -and ((Get-Content $log -Raw -Encoding utf8) -match '#token=([0-9a-f]+)')) { return @{ process = $p; port = $port; token = $Matches[1] } }
        if ($p.HasExited) { break }
        Start-Sleep -Milliseconds 300
    }
    Get-Content $log, "$log.err" -ErrorAction SilentlyContinue
    throw '서버가 시작하지 않았어'
}
function Api($server, $path, $body) {
    $o = "http://127.0.0.1:$($server.port)"
    Invoke-RestMethod -Method Post -Uri "$o$path" -Headers @{ Origin = $o; Authorization = "Bearer $($server.token)" } -ContentType 'text/plain; charset=utf-8' -Body ([Text.Encoding]::UTF8.GetBytes([string]$body)) -TimeoutSec 60
}

Step 'ST-01 ST-04 설치한 앱이 화면·인격·지시문을 읽고, 모의 대화와 /debug 를 사용자 폴더에 저장한다'
$s = Start-Server @('--mock', '--persona=garam') 8765
foreach ($path in '/', '/app.js', '/app.css') { Check ((Invoke-WebRequest "http://127.0.0.1:8765$path" -TimeoutSec 30).StatusCode -eq 200) "화면 요청 $path" }
Check (((Api $s '/api/characters' '') | ConvertTo-Json -Depth 6) -match '가람') '내장 인격 목록을 읽었다'
Check ((Api $s '/api/chat' '안녕').ok) '모의 대화 한 번'
Check ((Api $s '/api/chat' '/debug').ok) '/debug'
Check (@(Get-ChildItem (Join-Path $data 'debug') -Filter *.md -ErrorAction SilentlyContinue).Count -ge 1) '/debug 가 %APPDATA%\Suzune\debug 에 저장됐다'
Check (-not (Test-Path -LiteralPath (Join-Path (Split-Path $app) 'debug'))) '설치 폴더 밖의 상위 폴더에는 쓰지 않았다'
Stop-Process -Id $s.process.Id -Force; $s.process.WaitForExit()

$mine = Join-Path $data 'characters\mine'
New-Item -ItemType Directory -Force $mine | Out-Null
Copy-Item -LiteralPath (Join-Path $app 'personas\garam.txt') (Join-Path $mine 'persona.txt')
$s = Start-Server @('--mock', '--cal-fake', "--data-dir=`"$data`"", '--persona=garam') 8766
$cal = Api $s '/api/calibration/start' 'mine'
Check $cal.ok "지시문 파일을 읽어 보정 대화를 시작했다 $($cal.error)"
Stop-Process -Id $s.process.Id -Force; $s.process.WaitForExit()

Step 'ST-05 설치한 앱에서 가벼운 음성(Kokoro) 설치부터 합성까지 (약 213MB. VOICEVOX 설치는 voice-install 작업이 확인한다)'
$log = Join-Path $base 'voice.log'
$p = Start-Process -FilePath $exe -ArgumentList '--voice-install-run=kokoro' -RedirectStandardOutput $log -PassThru
if (-not $p.WaitForExit(900000)) { throw '음성 설치가 15분 안에 끝나지 않았어' }
Get-Content $log -Encoding utf8
Check ($p.ExitCode -eq 0) '음성 설치와 앱의 합성 확인'
$runtime = Join-Path $local 'kokoro'
$python = Join-Path $runtime 'python\python.exe'
foreach ($n in 'msvcp140.dll', 'msvcp140_1.dll') { Check (Test-Path (Join-Path $runtime "python\$n")) "설치 프로그램에 담긴 $n 이 앱 전용 파이썬 옆에 있다" }
$env:SUZUNE_KOKORO_RUNTIME = $runtime
$env:SUZUNE_KOKORO_OUT = $base
& $python -I -B (Join-Path $app 'kokoro\kokoro_worker.py') --check
Check ($LASTEXITCODE -eq 0) '설치한 작업자로 합성'
$probe = Join-Path $base 'which-dll.py'
@'
import ctypes, onnxruntime
k = ctypes.windll.kernel32
k.GetModuleHandleW.restype = ctypes.c_void_p
k.GetModuleFileNameW.argtypes = [ctypes.c_void_p, ctypes.c_wchar_p, ctypes.c_uint]
buf = ctypes.create_unicode_buffer(1000)
k.GetModuleFileNameW(k.GetModuleHandleW("msvcp140.dll"), buf, 1000)
print(buf.value)
'@ | Set-Content -Path $probe -Encoding utf8
$loaded = (& $python -I -B $probe | Select-Object -Last 1)
Check ($loaded -like "$runtime\python\*") "합성 엔진이 System32 가 아니라 함께 온 DLL 을 쓴다: $loaded"
& (Join-Path $PSScriptRoot 'check-deps.ps1') -Root (Join-Path $runtime 'python')  # 받은 음성 엔진도 Windows 와 함께 온 DLL 만으로 돈다
Remove-Item Env:SUZUNE_KOKORO_RUNTIME, Env:SUZUNE_KOKORO_OUT

Step 'ST-07 시작 실패와 WebView2 없음은 창으로 알린다'
Add-Type -TypeDefinition @'
using System;
using System.Text;
using System.Runtime.InteropServices;
public static class Dialogs {
    delegate bool Proc(IntPtr h, IntPtr l);
    [DllImport("user32.dll")] static extern bool EnumWindows(Proc p, IntPtr l);
    [DllImport("user32.dll")] static extern bool EnumChildWindows(IntPtr h, Proc p, IntPtr l);
    [DllImport("user32.dll")] static extern uint GetWindowThreadProcessId(IntPtr h, out uint pid);
    [DllImport("user32.dll", CharSet = CharSet.Unicode)] static extern int GetClassName(IntPtr h, StringBuilder s, int n);
    [DllImport("user32.dll", CharSet = CharSet.Unicode)] static extern IntPtr SendMessage(IntPtr h, uint m, IntPtr w, StringBuilder l);
    static string TextOf(IntPtr h) { var s = new StringBuilder(2000); SendMessage(h, 0x000D, (IntPtr)s.Capacity, s); return s.ToString(); }
    // 그 프로세스의 메시지 창 제목과 글. 없으면 null
    public static string Read(int pid) {
        string found = null;
        EnumWindows((h, l) => {
            uint owner; GetWindowThreadProcessId(h, out owner);
            var cls = new StringBuilder(64); GetClassName(h, cls, 64);
            if (owner != pid || cls.ToString() != "#32770") return true;
            var all = new StringBuilder(TextOf(h));
            EnumChildWindows(h, (c, x) => { all.Append('\n').Append(TextOf(c)); return true; }, IntPtr.Zero);
            found = all.ToString();
            return false;
        }, IntPtr.Zero);
        return found;
    }
}
'@
function Expect-Dialog($process, $pattern, $what) {
    $text = $null
    foreach ($i in 1..100) { $text = [Dialogs]::Read($process.Id); if ($text) { break }; Start-Sleep -Milliseconds 300 }
    Write-Host "  창: $text"
    Check ($text -match $pattern) $what
}
$s = Start-Server @('--mock', '--persona=garam') 8770
$second = Start-Process -FilePath $exe -ArgumentList '--mock', '--port=8770' -PassThru
Expect-Dialog $second '이미 켜져' '두 번 켜면 "이미 켜져 있어" 창'
Stop-Process -Id $second.Id -Force
$quiet = Start-Process -FilePath $exe -ArgumentList '--mock', '--no-open', '--port=8770' -PassThru
Check ($quiet.WaitForExit(15000) -and $quiet.ExitCode -eq 1) '--no-open 은 창 없이 종료 코드 1'
Stop-Process -Id $s.process.Id -Force; $s.process.WaitForExit()

$other = [Net.Sockets.TcpListener]::new([Net.IPAddress]::Loopback, 8771); $other.Start()
$p = Start-Process -FilePath $exe -ArgumentList '--mock', '--port=8771' -PassThru
Expect-Dialog $p '다른 프로그램' '다른 프로그램이 포트를 쓰면 그렇게 알리는 창'
Stop-Process -Id $p.Id -Force; $other.Stop()

$p = Start-Process -FilePath $exe -ArgumentList '--mock', '--persona=garam', '--port=8772', '--force-no-webview2' -PassThru
Expect-Dialog $p 'developer\.microsoft\.com/microsoft-edge/webview2' 'WebView2 가 없으면 설치 주소가 있는 창'
Check ((Invoke-WebRequest 'http://127.0.0.1:8772/' -TimeoutSec 30).StatusCode -eq 200) '창을 닫지 않아도 앱은 돈다(Edge/Chrome 대체)'
Stop-Process -Id $p.Id -Force
Get-Process msedge, chrome -ErrorAction SilentlyContinue | Stop-Process -Force -ErrorAction SilentlyContinue

Step 'ST-06 업그레이드와 제거 뒤에도 사용자 데이터가 남는다'
Set-Content -Path (Join-Path $data 'settings.txt') -Value 'persona=garam' -Encoding utf8
Set-Content -Path (Join-Path $data 'chatgpt.dat') -Value 'not a real token' -Encoding ascii
Set-Content -Path (Join-Path $mine 'memory.txt') -Value '시험용 기억' -Encoding utf8
New-Item -ItemType Directory -Force (Join-Path $local 'WebView2') | Out-Null
Set-Content -Path (Join-Path $local 'WebView2\marker.txt') -Value 'x'
function Snapshot { Get-ChildItem -LiteralPath $data, $local -Recurse -File | ForEach-Object { "$($_.FullName)|$((Get-FileHash -LiteralPath $_.FullName).Hash)" } | Sort-Object }
$before = @(Snapshot)
Write-Host "  사용자 파일 $($before.Count)개"
$stale = Join-Path $app 'prompts\old-version-only.txt'
Set-Content -LiteralPath $stale -Value 'x'
$oldVersion = (Get-ItemProperty "HKCU:\$uninstallKey").DisplayVersion
Install $Setup @()
$newVersion = (Get-ItemProperty "HKCU:\$uninstallKey").DisplayVersion
Check ($oldVersion -ne $newVersion) "같은 폴더에서 업그레이드 $oldVersion → $newVersion"
Check (-not (Test-Path -LiteralPath $stale)) '이전 버전의 남은 파일은 지웠다'
Check (-not (Compare-Object $before @(Snapshot))) '업그레이드 뒤 사용자 파일이 그대로다'
$s = Start-Server @('--mock', '--persona=garam') 8765
Check ((Api $s '/api/chat' '안녕').ok) '업그레이드한 앱이 돈다'
Stop-Process -Id $s.process.Id -Force; $s.process.WaitForExit()

$p = Start-Process -FilePath (Join-Path $app 'unins000.exe') -ArgumentList '/VERYSILENT', '/SUPPRESSMSGBOXES', '/NORESTART' -PassThru -Wait
Check ($p.ExitCode -eq 0) '조용히 제거'
foreach ($i in 1..60) { if (-not (Test-Path -LiteralPath $app)) { break }; Start-Sleep -Seconds 1 }
Check (-not (Test-Path -LiteralPath $app)) '설치 폴더가 없다'
Check (-not (Test-Path $startLink) -and -not (Test-Path $deskLink)) '바로 가기가 없다'
Check (-not (Test-Path "HKCU:\$uninstallKey")) '설치된 앱 목록에서 빠졌다'
Check (-not (Compare-Object $before @(Snapshot))) '제거 뒤 사용자 파일이 그대로다'

Write-Host "`n설치 시험을 모두 통과했어."
