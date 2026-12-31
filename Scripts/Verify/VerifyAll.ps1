param([string]$Runners = '', [switch]$SkipAnalysis, [switch]$Full, [switch]$Asan)
# 코드 변경의 전체 검증을 차례로 실행합니다. 첫 실패 단계에서 멈춥니다(Docs/Contributing/Verification.md).
#   화면 글자 키 검사(check_text_keys, 빌드 없음)
#   → Debug 빌드 → Debug 테스트 → Release 빌드 → Release 테스트 → QA 빌드 → QA smoke·CrashDiagnosticsTests
#   → Client 코드 분석 Debug/Release → 아키텍처 검사
#   → 조건식 검사(count_conditions/count_expressions) → 스타일 검사(check_style: YOUMU, 서브모듈 엔진)
#   → 같은 색(check_colors) → 똑같은 코드(check_duplicates)
# -Runners를 비우면 Presentation 러너 전부, 'A,B'를 주면 그 러너만 돌립니다.
# 러너의 테스트 exe와 코드 분석은 지난 실행 뒤에 바뀐 부분만 다시 만듭니다(Test.ps1, Build.ps1).
# -Full은 테스트 exe를 전부 다시 빌드하고 코드 분석도 처음부터 다시 합니다(도구·SDK를 바꾼 뒤, 캐시가 의심될 때).
# -Asan은 Debug 테스트 뒤에 같은 러너를 AddressSanitizer로 한 번 더 돌립니다(Test.ps1 -Asan). 기본 실행에는 없고
# 큰 묶음을 병합한 뒤에만 씁니다.
$ErrorActionPreference = 'Continue'
$here = $PSScriptRoot
Set-Location (Split-Path -Parent (Split-Path -Parent $here))
function Stage([string]$name, [scriptblock]$body) {
    "== $name"
    & $body
    if ($LASTEXITCODE -ne 0) { "STAGE FAILED: $name"; exit 1 }
}
# if/else 식으로 고르면 원소 하나짜리 배열이 문자열로 풀려 스플래팅이 깨지므로 배열을 직접 대입합니다.
$runnerArgs = @('-AllRunners')
if ($Runners) { $runnerArgs = @('-Runners', $Runners) }
if ($Full) { $runnerArgs += '-NoBuildCache' }
$analysisArgs = @('-Analyze')
if ($Full) { $analysisArgs += @('-Target', 'Rebuild') }
Stage 'Text keys self-test' { python "$here/check_text_keys.py" --self-test }
Stage 'Text keys' { python "$here/check_text_keys.py" }
Stage 'Debug build' { powershell -NoProfile -ExecutionPolicy Bypass -File "$here/Build.ps1" -Configuration Debug }
Stage 'Debug tests' { powershell -NoProfile -ExecutionPolicy Bypass -File "$here/Test.ps1" -Configuration Debug -Core @runnerArgs }
if ($Asan) { Stage 'Debug ASan tests' { powershell -NoProfile -ExecutionPolicy Bypass -File "$here/Test.ps1" -Configuration Debug -Asan @runnerArgs } }
Stage 'Release build' { powershell -NoProfile -ExecutionPolicy Bypass -File "$here/Build.ps1" -Configuration Release }
Stage 'Release tests' { powershell -NoProfile -ExecutionPolicy Bypass -File "$here/Test.ps1" -Configuration Release -Core @runnerArgs }
# QA(Release + 빌림 검사, 감시 모드 exe)는 smoke 4종과 빌림 위반이 덤프·로그에 남는지(CrashDiagnostics)만 봅니다.
Stage 'QA build' { powershell -NoProfile -ExecutionPolicy Bypass -File "$here/Build.ps1" -Configuration QA }
$qaArgs = @('-Smoke', '-Runners', 'CrashDiagnosticsTests')
if ($Full) { $qaArgs += '-NoBuildCache' }
Stage 'QA tests' { powershell -NoProfile -ExecutionPolicy Bypass -File "$here/Test.ps1" -Configuration QA @qaArgs }
if (-not $SkipAnalysis) {
    Stage 'Debug analysis' { powershell -NoProfile -ExecutionPolicy Bypass -File "$here/Build.ps1" -Configuration Debug @analysisArgs }
    Stage 'Release analysis' { powershell -NoProfile -ExecutionPolicy Bypass -File "$here/Build.ps1" -Configuration Release @analysisArgs }
}
Stage 'Architecture' { powershell -NoProfile -ExecutionPolicy Bypass -File "$here/Architecture.ps1" }
Stage 'Conditions' { python "$here/count_conditions.py" --check }
Stage 'Expressions' { python "$here/count_expressions.py" --check }
Stage 'Style self-test' { python "$here/check_style.py" --self-test }
Stage 'Style' { python "$here/check_style.py" }
$engineStyle = Join-Path (Get-Location) 'Dependencies/PhantomCore/Scripts/Verify/check_style.py'
if (Test-Path $engineStyle) { Stage 'Engine style' { python $engineStyle } }
Stage 'Colours self-test' { python "$here/check_colors.py" --self-test }
Stage 'Colours' { python "$here/check_colors.py" }
Stage 'Duplicates self-test' { python "$here/check_duplicates.py" --self-test }
Stage 'Duplicates' { python "$here/check_duplicates.py" }
'VERIFY ALL PASSED'
