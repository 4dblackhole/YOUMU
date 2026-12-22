param([ValidateSet('Debug', 'Release', 'QA')][string]$Configuration = 'Debug')
# 크래시 진단 기록: 단위 검사(실행 인자, 최근 통계, 로그 파일 보관·폴더 이름 가림, 장치 끊김·치명적 오류·멈춤·크래시 줄,
# 진행 중인 작업 줄, 감시 모드의 작업 시작·끝 줄, 원인 글 줄과 그 소스 경로)를 돌린 뒤,
# 게임 exe를 숨김 창으로 열 번 실행해(정상, 감시 모드, 그래픽 장치 일부러 제거, Update 일부러 멈춤, 예외 던지기, 일부러 죽기,
# 빌림 위반, 계약 위반(FailContract), 크래시 시험 두 개, 알 수 없는 크래시 시험) 로그 파일의 내용과 덤프 파일을 확인합니다.
# QA는 늘 감시 모드라 정상 실행이 mode: watch (QA build)이고, 장치 제거 실행이 -gpu-process.dmp를 남깁니다.
# 로그와 덤프는 --log-dir로 build/ 아래 임시 폴더에 쓰므로 게임 폴더의 Data/Logs·Data/Crash를 건드리지 않습니다.
$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot 'ClientObjects.ps1')
$repoRoot = Split-Path -Parent (Split-Path -Parent $PSScriptRoot)
$testRoot = Join-Path $repoRoot ('build/crash-diagnostics-tests/' + $Configuration + '-' + [guid]::NewGuid().ToString('N'))
$objects = Join-Path $testRoot 'obj'
New-Item -ItemType Directory -Path $objects -Force | Out-Null
$runtime = if ($Configuration -eq 'Debug') { @('/MDd', '/D_DEBUG') } else { @('/MT', '/DNDEBUG') }
# QA: Release with borrow checks (Directory.Build.props). Its domain libraries are the Release build (YOUMU.sln).
if ($Configuration -eq 'QA') { $runtime += @('/DPHANTOMCORE_CHECK_BORROWS=1', '/DYOUMU_QA_BUILD=1') }
$libraryConfiguration = if ($Configuration -eq 'QA') { 'Release' } else { $Configuration }
$checksBorrows = $Configuration -ne 'Release'
$units = @('Pch', 'RecentStatistics', 'BackgroundWorkLog', 'GameDiagnostics', 'CrashDumpLog', 'LaunchDiagnostics')
$clientObjects = Get-ClientObjects $Configuration $units
$testExe = Join-Path $testRoot 'CrashDiagnosticsTests.exe'

# 로그 한 개를 읽어, 있어야 할 줄과 없어야 할 글자를 확인합니다.
function Test-GameLog([string]$Name, [string]$Folder, [string[]]$Expected, [string[]]$Absent) {
    $logs = @(Get-ChildItem -LiteralPath $Folder -Filter 'youmu-*.log' -ErrorAction SilentlyContinue)
    if ($logs.Count -ne 1) { throw "${Name}: expected one log file in $Folder, found $($logs.Count)." }
    $text = [IO.File]::ReadAllText($logs[0].FullName)
    foreach ($part in $Expected) {
        if (-not $text.Contains($part)) { throw "${Name}: the log has no '$part'.`n$text" }
    }
    foreach ($part in $Absent) {
        if ($text.Contains($part)) { throw "${Name}: the log has '$part'.`n$text" }
    }
    # 사용자 이름이 든 프로필 폴더가 로그에 그대로 남으면 안 됩니다(게임 폴더는 <game>으로 바뀝니다).
    if ($env:USERPROFILE -and $text.Contains($env:USERPROFILE)) { throw "${Name}: the log shows the profile folder.`n$text" }
    $text
}

Push-Location $repoRoot
try {
    & cl /nologo /W4 /analyze /utf-8 /std:c++20 /EHsc @runtime /DNOMINMAX /DWIN32_LEAN_AND_MEAN /DUNICODE /D_UNICODE `
        /IClient /IYOUMU.Diagnostics /IDependencies/PhantomCore/Shared /IYOUMU.Text /ITests/Presentation /IYOUMU.Chart /IYOUMU.Assets/Public /IDependencies/PhantomCore/Engine/SDK `
        Tests/Presentation/CrashDiagnosticsTests.cpp @clientObjects "bin/x64/$libraryConfiguration/YOUMU.Assets.lib" `
        "Dependencies/PhantomCore/bin/x64/$Configuration/PhantomCore.lib" `
        "/Fo$objects/" "/Fe$testExe" /link /OPT:NOICF /OPT:NOREF `
        "/LIBPATH:$env:FMOD_ROOT/api/core/lib/x64" user32.lib gdi32.lib ole32.lib shell32.lib
    if ($LASTEXITCODE -ne 0) { throw 'Crash diagnostics test compilation failed.' }

    & $testExe (Join-Path $testRoot 'unit')
    if ($LASTEXITCODE -ne 0) { throw 'Crash diagnostics unit checks failed.' }

    # 게임 exe는 Client 프로젝트의 출력 경로로 찾습니다(Test.ps1의 smoke와 같은 방법).
    $exe = "$(& msbuild Client/YOUMU.Client.vcxproj -nologo -getProperty:TargetPath "-p:Configuration=$Configuration" -p:Platform=x64)".Trim()
    if ($LASTEXITCODE -ne 0 -or -not (Test-Path -LiteralPath $exe -PathType Leaf)) { throw "The game executable was not found: $exe" }
    # The log's first line names the version the window title shows; both read GameIdentity.props.
    [xml]$identity = Get-Content -LiteralPath Client/Texts/GameIdentity.props -Raw -Encoding UTF8
    $gameVersion = $identity.Project.PropertyGroup.GameVersion
    if (-not $gameVersion) { throw 'GameIdentity.props has no GameVersion.' }
    $runs = @(
        @{ Name = 'normal'; Arguments = @('--smoke-lobby'); ExitCode = 0
           Expected = @("YOUMU $gameVersion, built", 'windows ', 'start: scene ', 'engine: graphics adapter: ', 'engine: window: ', 'options: audio ',
               'scene: ', 'mode: normal', 'exit code 0')
           # 메인 루프 밖 작업의 시작·끝 줄은 감시 모드에서만 씁니다.
           Absent = @('work started: ', 'work ended: ') },
        # 감시 모드: Option.ini를 건드리지 않고 이 실행만 DRED를 켭니다(1초 통계 줄은 단위 검사가 봅니다).
        @{ Name = 'watch'; Arguments = @('--smoke-lobby', '--diagnostics=watch'); ExitCode = 0
           Expected = @('mode: watch (--diagnostics=watch)', 'device removed data on', 'main loop watched at 3 s',
                        'work started: read song list (thread ', 'work ended: read song list, ', 'exit code 0') },
        @{ Name = 'device'; Arguments = @('--smoke-lobby', '--crash-test=device'); ExitCode = 1
           Expected = @('crash test device', 'graphics device lost: ', 'reason DXGI_ERROR_DEVICE_REMOVED', 'work in progress:',
               'recent statistics, ',
               'fatal error: ', 'exit code 1') },
        @{ Name = 'stall'; Arguments = @('--smoke-lobby', '--crash-test=stall'); ExitCode = 0; Dump = 'stall'
           Expected = @('crash test stall', 'crash test: holding one Update', 'main loop stalled: no pass for ', 'work in progress:',
               'recent statistics, ',
               'dump requested, ', 'dump written: youmu-', 'main loop resumed after ', 'exit code 0') },
        @{ Name = 'exception'; Arguments = @('--smoke-lobby', '--crash-test=exception'); ExitCode = 1
           Expected = @('crash test exception', 'crash test: throwing from Update',
               'fatal error: Crash test: an exception thrown on purpose.', 'recent statistics, ', 'exit code 1') },
        # 0xC0000005: 아무도 잡지 않은 접근 위반으로 Windows가 프로세스를 끝낸 종료 코드입니다.
        @{ Name = 'crash'; Arguments = @('--smoke-lobby', '--crash-test=crash'); ExitCode = -1073741819; Dump = 'crash'
           Expected = @('crash test crash', 'crash test: faulting in Update', 'crash: unhandled exception, code 0xC0000005 at 0x',
               'dump written: youmu-', 'recent statistics, ') },
        # 크래시 시험은 한 번에 하나입니다. 둘 이상이나 모르는 이름은 시작 오류로 알리고 창을 열기 전에 끝냅니다(어느 시험도 돌지 않음).
        @{ Name = 'several'; Arguments = @('--smoke-lobby', '--crash-test=exception', '--crash-test=crash'); ExitCode = 1
           Expected = @('crash test none', 'startup error: --crash-test= was given 2 times; a run takes one crash test: ')
           Absent = @('scene: ', 'crash test: throwing', 'crash test: faulting', 'exit code') },
        @{ Name = 'unknown'; Arguments = @('--smoke-lobby', '--crash-test=devices'); ExitCode = 1
           Expected = @('crash test none', 'startup error: --crash-test=devices is not a crash test; a run takes one of device, ')
           Absent = @('scene: ', 'crash test: throwing', 'crash test: faulting', 'exit code') })
    # A broken borrow: a checked build (Debug, QA) stops in std::terminate (exit code 3 in an automated run, no box),
    # and the log and the dump's comment name the object and where it was borrowed. Release refuses the test.
    # The QA build always watches: its run without --diagnostics=watch is a watch mode run that names the build.
    if ($Configuration -eq 'QA') {
        $runs[0].Expected = @("YOUMU $gameVersion, built", '(QA)', 'start: scene ', 'mode: watch (QA build)', 'device removed data on',
            'work started: read song list (thread ', 'exit code 0')
        $runs[0].Absent = @('mode: normal')
        # The watch mode records the last frames and the process memory when the device is lost (GPU crash dumps).
        $runs[2].Dump = 'gpu-process'
        $runs[2].Expected += @('frame draws file: ', 'process memory file: youmu-')
    }
    $brokenBorrow = 'Visual2DNode "crash test node" was destroyed while borrowed 1 time(s)'
    if ($checksBorrows) {
        $runs += @{ Name = 'borrow'; Arguments = @('--smoke-lobby', '--crash-test=borrow'); ExitCode = 3; Dump = 'terminate'
            DumpText = $brokenBorrow
            Expected = @('crash test borrow', 'crash test: removing a borrowed node', 'crash: std::terminate, ',
                'dump written: youmu-', "crash cause: PhantomCore: class PhantomCore::$brokenBorrow",
                'borrowed at Client\App\YOUMUGame.cpp(', 'recent statistics, ')
            # The building PC's source folder stays out of the log.
            Absent = @('exit code', "borrowed at $repoRoot") }
    } else {
        $runs += @{ Name = 'borrow'; Arguments = @('--smoke-lobby', '--crash-test=borrow'); ExitCode = 1
            Expected = @('crash test none', 'startup error: --crash-test=borrow needs a build that checks borrows (Debug or QA)')
            Absent = @('scene: ', 'crash test: removing', 'exit code') }
    }
    # A broken contract stops every build in std::terminate (exit code 3 in an automated run): the log's crash cause and the
    # dump's comment carry the report, its source file relative to the repository.
    $brokenContract = 'contract failed: crash test: a precondition broken on purpose at '
    $runs += @{ Name = 'contract'; Arguments = @('--smoke-lobby', '--crash-test=contract'); ExitCode = 3; Dump = 'terminate'
        DumpText = $brokenContract
        Expected = @('crash test contract', 'crash test: breaking a contract', 'crash: std::terminate, ', 'dump written: youmu-',
            "crash cause: ${brokenContract}Client\App\YOUMUGame.cpp(", ') in ', 'recent statistics, ')
        Absent = @('exit code', "at $repoRoot") }
    # The editor smoke needs a chart in Songs: without one its setup ends through FailContract (exit code 3), as a broken
    # stress setup does. A copy of the game runs with an Option.ini that names an empty Songs folder.
    $game = Join-Path $testRoot 'game'
    $emptySongs = Join-Path $testRoot 'empty-songs'
    New-Item -ItemType Directory -Force -Path $game, $emptySongs | Out-Null
    Copy-Item -LiteralPath $exe -Destination $game
    Get-ChildItem -LiteralPath (Split-Path $exe) -Filter '*.dll' | Copy-Item -Destination $game
    [IO.File]::WriteAllText((Join-Path $game 'Option.ini'), "[General]`r`nSongsPath=$emptySongs`r`n")
    $brokenSetup = 'contract failed: Editor smoke requires an external Songs chart. at '
    $runs += @{ Name = 'editor-smoke-setup'; Arguments = @('--smoke-editor'); ExitCode = 3; Dump = 'terminate'
        Exe = Join-Path $game (Split-Path $exe -Leaf); DumpText = $brokenSetup
        Expected = @('crash: std::terminate, ', 'dump written: youmu-', "crash cause: ${brokenSetup}Client\App\YOUMUGame.cpp(")
        Absent = @('exit code', 'startup error: ', "at $repoRoot") }
    foreach ($run in $runs) {
        $logFolder = Join-Path $testRoot ('logs-' + $run.Name)
        $arguments = $run.Arguments + ('--log-dir="' + $logFolder + '"')
        $runExe = if ($run.Exe) { $run.Exe } else { $exe }
        $process = Start-Process -FilePath $runExe -ArgumentList $arguments -WorkingDirectory (Split-Path $runExe) -WindowStyle Hidden -Wait -PassThru
        if ($process.ExitCode -ne $run.ExitCode) { throw "$($run.Name): exit code $($process.ExitCode), expected $($run.ExitCode)." }
        $text = Test-GameLog $run.Name $logFolder $run.Expected $run.Absent
        # 덤프는 덤프를 남겨야 하는 실행에만, 이름에 사유가 든 파일 하나가 있어야 합니다. 미니덤프는 'MDMP'로 시작합니다.
        $dumps = @(Get-ChildItem -LiteralPath (Join-Path $logFolder 'Crash') -Filter 'youmu-*.dmp' -ErrorAction SilentlyContinue)
        $wanted = if ($run.Dump) { 1 } else { 0 }
        if ($dumps.Count -ne $wanted) { throw "$($run.Name): expected $wanted dump file(s), found $($dumps.Count)." }
        foreach ($dump in $dumps) {
            $head = [Text.Encoding]::ASCII.GetString([IO.File]::ReadAllBytes($dump.FullName), 0, 4)
            if ($head -ne 'MDMP' -or $dump.Name -notlike "*-$($run.Dump).dmp") { throw "$($run.Name): $($dump.Name) is not the expected minidump." }
            # The cause rides in the dump as its comment stream, a plain string.
            $bytes = [Text.Encoding]::ASCII.GetString([IO.File]::ReadAllBytes($dump.FullName))
            if ($run.DumpText -and -not $bytes.Contains($run.DumpText)) { throw "$($run.Name): the dump's comment has no '$($run.DumpText)'." }
        }
        Write-Output "PASS $($run.Name): exit $($process.ExitCode), $(@($text -split "`r`n").Count - 1) log lines, $($dumps.Count) dump(s)$(if ($dumps.Count) { ", $([int]($dumps[0].Length / 1KB)) KB" })"
    }
    # A passing run leaves nothing behind; a failing run keeps its logs (the throw above skips this) for diagnosis.
    & (Join-Path $PSScriptRoot 'RemoveTestFolder.ps1') -Path $testRoot
    Write-Output 'Crash diagnostics tests passed; fixtures removed.'
} finally { Pop-Location }
