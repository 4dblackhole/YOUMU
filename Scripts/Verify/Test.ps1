[CmdletBinding()]
param([ValidateSet('Debug', 'Release', 'QA')][string]$Configuration = 'Debug', [string[]]$Runners = @(), [switch]$AllRunners, [switch]$Core,
      [switch]$Smoke, [switch]$NoBuildCache, [switch]$Asan, [ValidateSet('FMOD', 'PhantomAudio')][string]$AudioMiddleware = 'PhantomAudio')
# 로직·카탈로그 테스트, smoke 4종(-Core), 이름을 준 Presentation 러너(-Runners A,B 또는 -AllRunners)를 차례로 돌립니다.
# -Smoke는 로직 테스트 없이 smoke 4종만 돌립니다(QA: 도메인 라이브러리는 Release 빌드를 쓰므로 로직 테스트는 Release가 봅니다).
# smoke는 Client 프로젝트가 만든 게임 exe(msbuild의 TargetPath)만 실행하고, 실행한 경로를 출력합니다. 없으면 실패합니다.
# 실행하는 동안 Engine 잠금을 쥐므로 다른 세션의 빌드·엔진 검사와 겹치지 않습니다. 로그: build/verify/
# 데모(바탕화면 youmu-demo)나 EternalReturn이 떠 있으면 잠금을 잡기 전, smoke마다, 러너마다 끝날 때까지 기다립니다
# (Common.ps1의 Wait-UserApps). 실행 중에 기다릴 때는 엔진 검증처럼 잠금을 쥔 채로 기다립니다.
# -AllRunners는 Tests/Presentation/Run*.ps1 전부입니다(통과/실패가 없는 도구 RunGameplayTimingProbe·RunScreenCapture 제외).
# 러너의 테스트 exe는 입력이 지난번과 같으면 다시 컴파일하지 않고 지난번 것을 실행합니다(TestBuildCache.ps1).
# 테스트는 언제나 실행합니다. -NoBuildCache는 테스트 exe도 언제나 다시 빌드합니다.
# -Asan은 러너의 테스트 소스를 AddressSanitizer로 빌드해 돌립니다(TestBuildCache.ps1). 보관한 exe를 쓰지 않고 늘 다시
# 빌드하므로 링크한 PDB와 exe가 어긋나지 않습니다. 게임 exe·로직 테스트는 계측하지 않으므로 -Core와 함께 쓰지 않습니다.
# -AudioMiddleware FMOD는 러너의 테스트가 엔진의 백엔드로 섞는 소리를 기본인 PhantomAudio 대신 FMOD로 섞게 합니다(환경 변수
# YOUMU_TEST_AUDIO_MIDDLEWARE, Tests/Presentation/TestAudioMiddleware.h). 로그 이름에 -FMOD가 붙습니다. 게임 exe(smoke)는
# Option.ini의 [Audio] Middleware를 읽으므로 이 인자와 상관없습니다.
# 모르는 인자·러너 이름이나 아무 시험도 고르지 않은 실행(-Core·-Smoke·러너가 모두 없음)은 시험 없이 실패로 끝납니다.
$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot 'Common.ps1')
Enter-YoumuDevShell
if (-not $env:FMOD_ROOT) { throw 'FMOD_ROOT를 설정하세요(Presentation 러너가 FMOD import library를 링크합니다).' }
if ($Asan -and ($Core -or $Smoke)) { throw '-Asan은 러너만 계측합니다. -Core·-Smoke 없이 실행하세요.' }
# 스위치가 켠 환경 변수는 끝날 때(아래 finally) 원래 값으로 돌립니다. 셸에서 & 나 dot-source로 실행해도 다음 실행에
# 남지 않습니다. 바꾸는 것은 try 안에서만 합니다.
$savedTestEnvironment = @{ YOUMU_TEST_BUILD_CACHE = $env:YOUMU_TEST_BUILD_CACHE; YOUMU_TEST_ASAN = $env:YOUMU_TEST_ASAN
    YOUMU_TEST_AUDIO_MIDDLEWARE = $env:YOUMU_TEST_AUDIO_MIDDLEWARE }

# 테스트하는 동안 이 워크트리의 게임·테스트 exe 소리를 그 앱 볼륨으로 줄입니다(엔진의 TestAudioVolume.ps1, Windows 전체 볼륨은 그대로).
# 크기는 YOUMU_TEST_AUDIO_VOLUME(0~1, 기본 0.1)이고 1이면 감시를 띄우지 않습니다. 감시 프로세스는 이 스크립트가 소유합니다.
function Start-TestAudioVolume {
    $level = 0.1
    if ($env:YOUMU_TEST_AUDIO_VOLUME) {
        $level = [double]::Parse($env:YOUMU_TEST_AUDIO_VOLUME, [Globalization.CultureInfo]::InvariantCulture)
        if ($level -lt 0 -or $level -gt 1) { throw "YOUMU_TEST_AUDIO_VOLUME은 0~1이어야 합니다: $env:YOUMU_TEST_AUDIO_VOLUME" }
    }
    # 돌려주는 값은 감시 프로세스 하나뿐이어야 하므로 안내 줄은 Write-Host로 씁니다.
    if ($level -ge 1) { Write-Host 'test app volume: unchanged (YOUMU_TEST_AUDIO_VOLUME=1)'; return $null }
    $log = Join-Path $script:VerifyLogDir 'test-audio-volume.log'
    Remove-Item -LiteralPath $log -Force -ErrorAction SilentlyContinue
    $arguments = @('-NoProfile', '-ExecutionPolicy', 'Bypass', '-File', "`"$(Join-Path $script:EngineVerifyDir 'TestAudioVolume.ps1')`"",
        '-Root', "`"$($script:RepoRoot.TrimEnd('\'))`"", '-Level', $level.ToString([Globalization.CultureInfo]::InvariantCulture),
        '-OwnerProcessId', $PID, '-Log', "`"$log`"")
    $watch = Start-Process -FilePath powershell -ArgumentList $arguments -WindowStyle Hidden -PassThru
    # C# 도우미를 컴파일하는 1~2초 동안 시작한 테스트는 줄어들지 않으므로 준비 줄을 기다립니다(최대 20초).
    $deadline = (Get-Date).AddSeconds(20)
    while ((Get-Date) -lt $deadline -and -not $watch.HasExited) {
        if ((Test-Path -LiteralPath $log) -and (Select-String -LiteralPath $log -Pattern 'watching' -Quiet)) { break }
        Start-Sleep -Milliseconds 100
    }
    if ($watch.HasExited) { Write-Host "test app volume: the watcher stopped at start (log: $log)"; return $null }
    Write-Host "test app volume: $([int]($level * 100))% while testing (log: $log)"
    return $watch
}

function Stop-TestAudioVolume($Watch) {
    if ($null -eq $Watch -or $Watch.HasExited) { return }
    Stop-Process -Id $Watch.Id -Force -ErrorAction SilentlyContinue
}
$Runners = @($Runners | ForEach-Object { $_ -split ',' } | ForEach-Object { $_.Trim() } | Where-Object { $_ })
$knownRunners = @(Get-ChildItem -LiteralPath (Join-Path $script:RepoRoot 'Tests\Presentation') -Filter 'Run*.ps1' |
    ForEach-Object { $_.BaseName.Substring(3) } | Sort-Object)
$tools = @('GameplayTimingProbe', 'ScreenCapture')
if ($AllRunners) { $Runners = @($knownRunners | Where-Object { $tools -notcontains $_ }) }
# 이름이 틀린 러너나 아무것도 고르지 않은 실행은 시험 없이 통과한 것처럼 보이므로, 잠금을 잡기 전에 실패로 끝냅니다.
$unknownRunners = @($Runners | Where-Object { $knownRunners -notcontains $_ })
if ($unknownRunners.Count) {
    throw "모르는 러너: $($unknownRunners -join ', '). Tests/Presentation/Run<이름>.ps1의 <이름>을 쓰세요: $($knownRunners -join ', ')"
}
if (-not ($Core -or $Smoke -or $Runners.Count)) { throw '돌릴 시험이 없습니다. -Core, -Smoke, -Runners A,B, -AllRunners 중 하나를 주세요.' }
$lock = $null
$audioWatch = $null
try {
    if ($NoBuildCache -or $Asan) { $env:YOUMU_TEST_BUILD_CACHE = '0' }
    if ($Asan) { $env:YOUMU_TEST_ASAN = '1' }
    $env:YOUMU_TEST_AUDIO_MIDDLEWARE = $AudioMiddleware
    $middlewareSuffix = if ($AudioMiddleware -eq 'PhantomAudio') { '' } else { "-$AudioMiddleware" }
    # try 블록은 새 범위를 만들지 않으므로 cl 래퍼는 스크립트 범위에 정의됩니다.
    . (Join-Path $PSScriptRoot 'TestBuildCache.ps1')
    Wait-UserApps
    $lock = Enter-VerifyLock -Kind Engine
    & (Join-Path $PSScriptRoot 'EnsureTestSong.ps1')
    $audioWatch = Start-TestAudioVolume
    $failed = @()
    if ($Core) {
        $log = Join-Path $script:VerifyLogDir "logic-$Configuration.log"
        & "./bin/x64/$Configuration/YOUMU.Rhythm.Tests.exe" --catalog-root Client/Assets/Songs *> $log
        if ($LASTEXITCODE -ne 0) { $failed += 'logic'; Get-Content $log -Tail 15 } else { "PASS logic: $(Get-Content $log -Tail 1)" }
    }
    if ($Core -or $Smoke) {
        # 게임 exe는 Client 프로젝트의 출력 경로로 찾습니다. 폴더의 다른 exe(측정·진단용)를 게임으로 잘못 고르지 않습니다.
        $exe = "$(& msbuild Client/YOUMU.Client.vcxproj -nologo -getProperty:TargetPath "-p:Configuration=$Configuration" -p:Platform=x64)".Trim()
        if ($LASTEXITCODE -ne 0 -or -not $exe) { throw 'Client 프로젝트의 출력 경로(TargetPath)를 읽지 못했습니다.' }
        if (-not (Test-Path -LiteralPath $exe -PathType Leaf)) { throw "게임 실행 파일이 없습니다: $exe. 먼저 Build.ps1을 실행하세요." }
        "smoke exe: $exe"
        $options = Join-Path (Split-Path $exe) 'Option.ini'
        $before = if (Test-Path -LiteralPath $options) { (Get-FileHash -LiteralPath $options).Hash } else { '' }
        foreach ($route in '--smoke-test', '--smoke-lobby', '--smoke-gameplay', '--smoke-editor') {
            # 로그는 검증 로그 폴더에 둡니다. 실패하면(던진 예외는 종료 코드 3) 그 로그의 해당 줄을 보여 줍니다.
            $smokeLogs = Join-Path $script:VerifyLogDir "$($route.TrimStart('-'))-$Configuration"
            Remove-Item -LiteralPath $smokeLogs -Recurse -Force -ErrorAction SilentlyContinue
            New-Item -ItemType Directory -Force -Path $smokeLogs | Out-Null
            # stderr: the C runtime's abort and assertion text and, in Debug, a broken borrow's report (object, file:line).
            $stderr = Join-Path $smokeLogs 'stderr.txt'
            Wait-UserApps
            $process = Start-Process -FilePath $exe -ArgumentList @($route, "--log-dir=`"$smokeLogs`"") -WorkingDirectory (Split-Path $exe) -WindowStyle Hidden -Wait -PassThru -RedirectStandardError $stderr
            # A screen's image that is still leased when the game ends belongs to an owner that outlived it (YOUMUGame).
            $leftLeases = Get-ChildItem -LiteralPath $smokeLogs -Filter *.log -ErrorAction SilentlyContinue |
                Select-String -Pattern 'image leases left at shutdown' | Select-Object -First 1
            if ($process.ExitCode -eq 0 -and -not $leftLeases) { "PASS $route"; continue }
            $failed += "smoke $route"
            if ($leftLeases) { "FAIL $route $($leftLeases.Line) (log: $smokeLogs)"; continue }
            "FAIL $route exit $($process.ExitCode) (log: $smokeLogs)"
            Get-ChildItem -LiteralPath $smokeLogs -Filter *.log -ErrorAction SilentlyContinue | Get-Content |
                Select-String -Pattern 'threw|\]\s+thread |\]\s+at |error' | Select-Object -First 40 | ForEach-Object { "  $($_.Line)" }
            Get-Content -LiteralPath $stderr -ErrorAction SilentlyContinue | Select-Object -First 20 | ForEach-Object { "  stderr: $_" }
        }
        $after = if (Test-Path -LiteralPath $options) { (Get-FileHash -LiteralPath $options).Hash } else { '' }
        # 새 워크트리에는 Option.ini가 없으므로 첫 smoke가 기본 파일을 만드는 것은 변경이 아닙니다.
        if ($before -and $before -ne $after) { $failed += 'Option.ini changed' }
    }
    foreach ($runner in $Runners) {
        Wait-UserApps
        $log = Join-Path $script:VerifyLogDir "$runner-$Configuration$middlewareSuffix.log"
        $watch = [Diagnostics.Stopwatch]::StartNew()
        $ok = $true
        try { & "./Tests/Presentation/Run$runner.ps1" -Configuration $Configuration *> $log; if ($LASTEXITCODE -ne 0) { $ok = $false } }
        catch { $ok = $false; $_ | Out-File $log -Append }
        if ($ok) { "PASS $runner$middlewareSuffix ($([int]$watch.Elapsed.TotalSeconds)s)" }
        else { $failed += $runner; "FAIL $runner$middlewareSuffix ($([int]$watch.Elapsed.TotalSeconds)s)"; Get-Content $log -Tail 12 }
    }
}
finally {
    Stop-TestAudioVolume $audioWatch
    if ($null -ne $lock) { Exit-VerifyLock $lock }
    # 원래 없던 변수는 null을 넣어 지웁니다.
    foreach ($name in $savedTestEnvironment.Keys) { [Environment]::SetEnvironmentVariable($name, $savedTestEnvironment[$name]) }
}
if ($failed.Count) { "FAILED: $($failed -join ', ')"; exit 1 }
'ALL PASSED'
