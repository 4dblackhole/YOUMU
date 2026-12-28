# Presentation 러너 하나를 돌리고 통과했는지 돌려줍니다. Test.ps1이 dot-source 합니다. 확인: RunTestRunnerTests.
#
# 러너는 실패를 예외로 알립니다. 예외 없이 끝났어도 러너가 실행한 마지막 프로그램의 종료 코드가 0이 아니면 실패입니다
# (검사를 빠뜨린 러너가 통과로 적히지 않게 합니다).
# $LASTEXITCODE는 전역이고 프로그램을 실행할 때만 바뀝니다. 프로그램을 실행하지 않는 러너가 앞 러너의 종료 코드로
# 세어지지 않도록 시작할 때 0으로 둡니다. 그런 러너는 예외로만 실패합니다.
function Invoke-TestRunner([string]$Path, [string]$Configuration, [string]$Log) {
    $global:LASTEXITCODE = 0
    try {
        & $Path -Configuration $Configuration *> $Log
        return $LASTEXITCODE -eq 0
    }
    catch {
        $_ | Out-File $Log -Append
        return $false
    }
}
