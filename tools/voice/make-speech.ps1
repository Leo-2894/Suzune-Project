# 시험용 한국어 음성 만들기(Issue #126). Windows 내장 음성(SAPI, 한국어 목소리)으로 글을 16kHz 모노 16비트 WAV 파일에 바로 쓴다. 스피커로 소리를 내지 않는다.
# 사용: powershell -File tools\voice\make-speech.ps1 -List <이름<TAB>빠르기<TAB>글 목록 파일(UTF-8)> -Out <폴더>
param([Parameter(Mandatory)][string]$List, [Parameter(Mandatory)][string]$Out)
$ErrorActionPreference = 'Stop'
Add-Type -AssemblyName System.Speech
$voice = (New-Object System.Speech.Synthesis.SpeechSynthesizer).GetInstalledVoices() | Where-Object { $_.VoiceInfo.Culture.Name -eq 'ko-KR' -and $_.Enabled } | Select-Object -First 1
# 메시지는 ASCII 로 둔다: Windows PowerShell 5.1 은 BOM 없는 UTF-8 스크립트를 시스템 코드 페이지로 읽는다
if (-not $voice) { Write-Output 'no ko-KR voice on this PC'; exit 2 }
New-Item -ItemType Directory -Force $Out | Out-Null
$format = New-Object System.Speech.AudioFormat.SpeechAudioFormatInfo(16000, [System.Speech.AudioFormat.AudioBitsPerSample]::Sixteen, [System.Speech.AudioFormat.AudioChannel]::Mono)
$n = 0
foreach ($line in [IO.File]::ReadAllLines($List, [Text.Encoding]::UTF8)) {
    $cells = $line.Split("`t")
    if ($line.StartsWith('#') -or $cells.Count -lt 3) { continue }
    $s = New-Object System.Speech.Synthesis.SpeechSynthesizer
    $s.SelectVoice($voice.VoiceInfo.Name)
    $s.Rate = [int]$cells[1]
    $s.SetOutputToWaveFile((Join-Path $Out ($cells[0] + '.wav')), $format)
    $s.Speak($cells[2])
    $s.Dispose()
    $n++
}
Write-Output "voice=$($voice.VoiceInfo.Name) files=$n"
