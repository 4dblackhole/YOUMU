param([ValidateSet('Debug', 'Release', 'QA')][string]$Configuration = 'Debug', [string]$Target = 'Build', [switch]$Analyze)
# 솔루션을 빌드하거나(-Analyze) Client 프로젝트를 MSVC Code Analysis로 분석합니다. 로그: build/verify/
# - 솔루션 빌드는 Engine 잠금을 씁니다. 형제 폴더의 OsuTaikoConverter 프로젝트도 이 워크트리의 YOUMU 소스(YOUMURoot)로 다시 빌드합니다.
#   솔루션의 모든 프로젝트(게임, 도메인 라이브러리, 테스트, 엔진, 변환기)의 컴파일·링크·라이브러리 경고는 오류입니다
#   (BuildWarnings.targets). 경고가 난 파일은 오브젝트가 생기지 않아 고칠 때까지 빌드할 때마다 다시 컴파일되어 실패합니다.
# - 코드 분석은 이 워크트리 안에만 쓰므로 공유 Build 잠금을 씁니다. 분석 전용 오브젝트 폴더(build/obj/YOUMU.Client.Analysis)에서
#   컴파일과 분석 결과 보고(RunNativeCodeAnalysis)만 하고 링크하지 않습니다. 일반 빌드의 오브젝트와 exe를 건드리지 않고,
#   지난 분석 뒤에 바뀐 파일과 그 헤더를 쓰는 파일만 다시 분석합니다.
#   경고는 오류입니다. 분석 경고는 파일별 결과 파일에 남아 고칠 때까지 매번 실패하고(CodeAnalysisTreatWarningsAsErrors),
#   컴파일 경고가 난 파일은 오브젝트가 생기지 않아 매번 다시 컴파일됩니다(Analysis.targets의 /WX).
#   `-Analyze -Target Rebuild`는 분석 폴더를 지우고 전부 다시 분석합니다.
# - 종료 코드는 msbuild의 종료 코드와 로그의 오류 줄을 함께 봅니다. 솔루션 빌드는 XML이 깨져 읽지 못하는 프로젝트를
#   오류가 아니라 경고(MSB4078)로 건너뛰고 종료 코드 0을 내므로, 그 경고를 오류로 올리고(-warnaserror:MSB4078)
#   로그에 오류 줄이 있으면 msbuild가 0을 내도 실패로 끝냅니다.
# - 솔루션 빌드가 손상된 obj·pdb(LNK1103, LNK4209, LNK1236)로 실패하면 그 구성의 중간 파일 폴더(솔루션 프로젝트의 IntDir)를 지우고
#   한 번만 다시 빌드합니다. 첫 로그는 build-<구성>.log.first로 남습니다. 다시 실패하면 그대로 실패합니다.
$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot 'Common.ps1')
. (Join-Path $script:EngineVerifyDir 'BuildRetry.ps1')
Enter-YoumuDevShell
$root = $script:RepoRoot
$lock = Enter-VerifyLock -Kind $(if ($Analyze) { 'Build' } else { 'Engine' })
try {
    $watch = [Diagnostics.Stopwatch]::StartNew()
    if ($Analyze) {
        $log = Join-Path $script:VerifyLogDir "analysis-$Configuration.log"
        $analysisDir = Join-Path $root "build\obj\YOUMU.Client.Analysis\x64\$Configuration"
        if ($Target -eq 'Rebuild') { Remove-Item -LiteralPath $analysisDir -Recurse -Force -ErrorAction SilentlyContinue }
        $analysisTargets = Join-Path $PSScriptRoot 'Analysis.targets'
        # IgnoreWarnIntDirSharingDetected: 참조 프로젝트도 이 IntDir를 넘겨받아 상태 폴더를 만들 뿐 컴파일하지 않으므로 MSB8028을 끕니다.
        msbuild Client/YOUMU.Client.vcxproj /m /nologo /v:m /t:RunNativeCodeAnalysis /p:Configuration=$Configuration /p:Platform=x64 /p:BuildProjectReferences=false /p:RunCodeAnalysis=true /p:CodeAnalysisTreatWarningsAsErrors=true /p:IgnoreWarnIntDirSharingDetected=true "/p:IntDir=$analysisDir\" "/p:ForceImportAfterCppTargets=$analysisTargets" *> $log
    } else {
        $log = Join-Path $script:VerifyLogDir "build-$Configuration.log"
        $buildWarnings = Join-Path $PSScriptRoot 'BuildWarnings.targets'
        $buildSolution = { msbuild YOUMU.sln /m /nologo /v:m /t:$Target /p:Configuration=$Configuration /p:Platform=x64 "/p:YOUMURoot=$root\" "/p:ForceImportAfterCppTargets=$buildWarnings" /warnaserror:MSB4078 *> $log }
        & $buildSolution
        if (Test-CorruptIntermediates $log) {
            # 중간에 멈춘 빌드가 남긴 깨진 obj·pdb입니다. 이 구성의 중간 파일을 지우고 한 번만 다시 빌드합니다.
            "corrupt intermediates (LNK1103/LNK4209/LNK1236) -> removing $Configuration intermediates and retrying once"
            Copy-Item -LiteralPath $log -Destination "$log.first" -Force
            # 엔진은 서브모듈, 엔진의 오디오 라이브러리(PhantomAudio)는 그 안의 서브모듈, 난이도 모듈(RhythmDifficulty)은 서브모듈, 변환기는 형제 폴더의 자기 build 아래에
            # 중간 파일을 둡니다. 분석 전용 폴더는 따로 관리하므로 뺍니다.
            $intermediateRoots = @((Join-Path $root 'build\obj'), (Join-Path $root 'Dependencies\PhantomCore\build\obj'),
                (Join-Path $root 'Dependencies\PhantomCore\Dependencies\PhantomAudio\build\obj'),
                (Join-Path $root 'Dependencies\RhythmDifficulty\build'),
                (Join-Path (Split-Path -Parent $root) 'OsuTaikoConverter\build'))
            $configurations = Get-SolutionProjectConfigurations -Solution (Join-Path $root 'YOUMU.sln') -Configuration $Configuration
            Get-IntermediateDirs -Roots $intermediateRoots -Configurations $configurations -Exclude @('YOUMU.Client.Analysis') |
                ForEach-Object { "  remove $_"; Remove-Item -LiteralPath $_ -Recurse -Force }
            & $buildSolution
        }
    }
    $code = $LASTEXITCODE
}
finally { Exit-VerifyLock $lock }
# MSBuild 표준 오류 줄은 로캘과 상관없이 ': error MSBxxxx:' 꼴입니다(컴파일러·링커는 'error C1234:', 'fatal error LNK1104:').
$errorLines = @(Select-String -LiteralPath $log -Pattern ': (fatal )?error [A-Za-z]+\d+' | Select-Object -First 40)
if ($code -eq 0 -and $errorLines.Count -gt 0) { $code = 1; "msbuild exit 0 but the log has $($errorLines.Count)+ error lines -> failing" }
"exit $code in $([int]$watch.Elapsed.TotalSeconds)s -> $log"
Get-Content $log | Select-String -Pattern ' error |warning ' | Select-Object -First 40
exit $code
