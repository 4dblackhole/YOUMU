# 내장 곡 AngelDream의 음원은 배포하지 않습니다(사용자 결정 12-03). 저장소에는 채보와 YMM만 있고 음원은 각자의 PC에만 있습니다.
# 곡 목록·smoke·플레이·에디터 분석 테스트에는 소리가 든 음원이 필요하므로, 음원이 없으면 같은 이름의 WAV를 만듭니다
# (FMOD는 확장자가 아니라 내용으로 형식을 알아봅니다). 1초마다 되풀이되는 사인파 세 개라 누구의 곡도 아닙니다.
# 이미 있는 파일은 건드리지 않습니다. Git은 이 파일을 무시합니다.
param([string]$Root = (Split-Path -Parent (Split-Path -Parent $PSScriptRoot)))
$ErrorActionPreference = 'Stop'
$path = Join-Path $Root 'Client\Assets\Songs\Takahashi yoko - Angel Dream Handshaking\Music\angel dream hand shaking.mp3'
if (Test-Path -LiteralPath $path) { return }
$sampleRate = 44100
$seconds = 60
$bytesPerSample = 2
$tones = 220.0, 880.0, 3520.0
$amplitude = 0.15
$dataBytes = $sampleRate * $seconds * $bytesPerSample
$headerBytes = 44
# 한 초를 만들어 되풀이합니다. 음은 초마다 앞 절반만 나므로 파형에 시작점이 보입니다.
$second = New-Object byte[] ($sampleRate * $bytesPerSample)
for ($i = 0; $i -lt $sampleRate / 2; ++$i) {
    $value = 0.0
    foreach ($tone in $tones) { $value += [Math]::Sin(2 * [Math]::PI * $tone * $i / $sampleRate) * $amplitude }
    [BitConverter]::GetBytes([int16]($value * [int16]::MaxValue)).CopyTo($second, $i * $bytesPerSample)
}
$stream = New-Object IO.MemoryStream
$writer = New-Object IO.BinaryWriter($stream)
$ascii = [Text.Encoding]::ASCII
$writer.Write($ascii.GetBytes('RIFF'))
$writer.Write([int]($headerBytes - 8 + $dataBytes))
$writer.Write($ascii.GetBytes('WAVEfmt '))
$writer.Write([int]16)                              # fmt 크기
$writer.Write([int16]1)                             # PCM
$writer.Write([int16]1)                             # mono
$writer.Write([int]$sampleRate)
$writer.Write([int]($sampleRate * $bytesPerSample)) # 초당 바이트
$writer.Write([int16]$bytesPerSample)
$writer.Write([int16]($bytesPerSample * 8))
$writer.Write($ascii.GetBytes('data'))
$writer.Write([int]$dataBytes)
for ($i = 0; $i -lt $seconds; ++$i) { $writer.Write($second) }
$writer.Flush()
[IO.File]::WriteAllBytes($path, $stream.ToArray())
"test audio made: $path"
