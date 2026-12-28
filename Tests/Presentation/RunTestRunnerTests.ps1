param([ValidateSet('Debug', 'Release', 'QA')][string]$Configuration = 'Debug')
# How Test.ps1 counts a runner (Scripts/Verify/TestRunner.ps1), on small fake runners run one after another: no compiler, no game build.
# Each runner is counted by its own result, whatever the one before it left in $LASTEXITCODE.
$ErrorActionPreference = 'Stop'
$repoRoot = Split-Path -Parent (Split-Path -Parent $PSScriptRoot)
. (Join-Path $repoRoot 'Scripts/Verify/TestRunner.ps1')
$fixture = Join-Path $repoRoot ('build/test-runner-tests/' + [guid]::NewGuid().ToString('N'))
New-Item -ItemType Directory -Force -Path $fixture | Out-Null

# Passes: whether the runner is to be counted as passed. Text: a line its log must have.
$runners = @{
    ProgramFailsAndThrows = @{ Passes = $false; Text = 'the program failed'; Body = "cmd /c exit 2`nif (`$LASTEXITCODE -ne 0) { throw 'the program failed' }" }
    ProgramFailsUnchecked = @{ Passes = $false; Text = 'ran'; Body = "cmd /c exit 2`n'ran'" }
    ProgramPasses         = @{ Passes = $true; Text = 'ran'; Body = "cmd /c exit 0`n'ran'" }
    NoProgramPasses       = @{ Passes = $true; Text = 'checked'; Body = "'checked'" }
    NoProgramThrows       = @{ Passes = $false; Text = 'a check failed'; Body = "throw 'a check failed'" }
}
# Every runner comes right after every one of them, itself included.
$order = foreach ($first in $runners.Keys) { foreach ($second in $runners.Keys) { $first; $second } }

$failures = [Collections.Generic.List[string]]::new()
$before = 'nothing'
try {
    foreach ($name in $runners.Keys) {
        "param([string]`$Configuration)`n$($runners[$name].Body)" | Set-Content -LiteralPath (Join-Path $fixture "$name.ps1") -Encoding utf8
    }
    foreach ($name in $order) {
        $log = Join-Path $fixture "$name.log"
        $result = Invoke-TestRunner (Join-Path $fixture "$name.ps1") $Configuration $log
        if ($result -isnot [bool]) { $failures.Add("$name after ${before}: the result is not one yes or no") }
        elseif ($result -ne $runners[$name].Passes) { $failures.Add("$name after ${before}: counted as $(if ($result) { 'passed' } else { 'failed' })") }
        if (-not (Select-String -LiteralPath $log -SimpleMatch $runners[$name].Text -Quiet)) { $failures.Add("$name after ${before}: its log has no '$($runners[$name].Text)'") }
        $before = $name
    }
} finally {
    Remove-Item -LiteralPath $fixture -Recurse -Force -ErrorAction SilentlyContinue
    # The failing programs above were meant to fail: they are not this runner's exit code.
    $global:LASTEXITCODE = 0
}
if ($failures.Count) { $failures; throw "$($failures.Count) test runner checks failed." }
"All $(@($order).Count) test runner runs counted right."
