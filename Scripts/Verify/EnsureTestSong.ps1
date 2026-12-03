# 시험 곡 AngelDream Handshaking은 Git에 없습니다(사용자 결정 12-03: Songs 폴더만 커밋하고 안의 파일은 커밋하지 않음).
# 곡 목록·판정 회귀·smoke·플레이·에디터 테스트가 이 곡의 채보와 음원을 쓰므로, 이 워크트리에 없는 파일을 주 체크아웃에서 복사합니다.
# 이미 있는 파일은 건드리지 않습니다. 예전 스크립트가 음원 자리에 만든 시험용 음(WAV)만 실제 음원으로 바꿉니다.
param([string]$Root = (Split-Path -Parent (Split-Path -Parent $PSScriptRoot)))
$ErrorActionPreference = 'Stop'
$song = 'Client\Assets\Songs\Takahashi yoko - Angel Dream Handshaking'
$audio = 'Music\angel dream hand shaking.mp3'
$required = $audio, 'Music\Takahashi yoko - Angel Dream Handshaking.ymm',
    'Chart\Konpaku Sariel - Dream\angeldream.ymp', 'Chart\Konpaku Sariel - Dream\angeldream.yme',
    'Chart\Konpaku Sariel - measure test\angeldream [measure test].ymp', 'Chart\Konpaku Sariel - measure test\angeldream [measure test].yme',
    'Chart\Konpaku Sariel - test\angeldream [test].ymp', 'Chart\Konpaku Sariel - test\angeldream [test].yme',
    'Chart\Unknown - All Notes Verification\angeldream [all notes test].ymp', 'Chart\Unknown - All Notes Verification\angeldream [all notes test].yme',
    'Chart\Unknown - YME Effects Verification\angeldream [effects test].ymp', 'Chart\Unknown - YME Effects Verification\angeldream [effects test].yme',
    'Chart\Unknown - YME Effects Verification\Sounds\don.wav', 'Chart\Unknown - YME Effects Verification\Sounds\kat.wav'

# 앞 네 바이트가 RIFF인 WAV면 예전 시험용 음입니다(실제 음원은 MP3).
function Test-OldTone([string]$path) {
    $stream = [IO.File]::OpenRead($path)
    try {
        $head = New-Object byte[] 4
        return $stream.Read($head, 0, 4) -eq 4 -and [Text.Encoding]::ASCII.GetString($head) -eq 'RIFF'
    }
    finally { $stream.Dispose() }
}
function Test-Wanted([string]$relative) {
    $path = Join-Path (Join-Path $Root $song) $relative
    if (-not (Test-Path -LiteralPath $path -PathType Leaf)) { return $true }
    return $relative -eq $audio -and (Test-OldTone $path)
}

$wanted = @($required | Where-Object { Test-Wanted $_ })
if ($wanted.Count -eq 0) { return }
# 워크트리들이 함께 쓰는 .git이 있는 곳이 주 체크아웃입니다.
$common = "$(git -C $Root rev-parse --path-format=absolute --git-common-dir)".Trim()
if ($LASTEXITCODE -ne 0) { throw "시험 곡이 없고, 주 체크아웃을 찾지 못했습니다: $Root" }
$source = Join-Path (Split-Path -Parent $common) $song
foreach ($relative in $wanted) {
    $from = Join-Path $source $relative
    $to = Join-Path (Join-Path $Root $song) $relative
    $usable = (Test-Path -LiteralPath $from -PathType Leaf) -and ([IO.Path]::GetFullPath($from) -ne [IO.Path]::GetFullPath($to))
    if (-not $usable) { throw "시험 곡의 파일이 없습니다: $from. 이 곡은 Git에 없으므로 주 체크아웃에 두어야 합니다(Docs/Features/Assets.md)." }
    New-Item -ItemType Directory -Force -Path (Split-Path -Parent $to) | Out-Null
    Copy-Item -LiteralPath $from -Destination $to -Force
}
"test song: $($wanted.Count) files copied from $source"
