# 내장 곡 AngelDream의 음원은 배포하지 않습니다(사용자 결정 12-03). 저장소에는 채보와 YMM만 있고 음원은 각자의 PC에만 있습니다.
# 곡 목록·smoke·플레이 테스트에는 재생할 수 있는 음원이 필요하므로, 음원이 없으면 같은 이름의 소리 없는 WAV를 만듭니다
# (FMOD는 확장자가 아니라 내용으로 형식을 알아봅니다). 이미 있는 파일은 건드리지 않습니다. Git은 이 파일을 무시합니다.
param([string]$Root = (Split-Path -Parent (Split-Path -Parent $PSScriptRoot)))
$ErrorActionPreference = 'Stop'
$path = Join-Path $Root 'Client\Assets\Songs\Takahashi yoko - Angel Dream Handshaking\Music\angel dream hand shaking.mp3'
if (Test-Path -LiteralPath $path) { return }
$sampleRate = 44100
$seconds = 60
$bytesPerSample = 2
$dataBytes = $sampleRate * $seconds * $bytesPerSample
$headerBytes = 44
$bytes = New-Object byte[] ($headerBytes + $dataBytes)
$stream = New-Object IO.MemoryStream(, $bytes)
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
$writer.Flush()
[IO.File]::WriteAllBytes($path, $bytes)
"silent test audio made: $path"
