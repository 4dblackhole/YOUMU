param([string]$Root = '')
# 작업 세션의 작업 폴더(YOUMU, PhantomCore, OsuTaikoConverter 워크트리)를 최신 origin/main으로 맞춥니다.
# YOUMU 빌드는 형제 폴더의 변환기와 서브모듈의 엔진을 함께 빌드하므로, 하나라도 낡으면 빌드가 실패합니다.
# - $Root: 세 폴더를 담은 작업 폴더(기본: 이 저장소의 상위 폴더, 예: w\<세션>). 없는 저장소 폴더는 건너뜁니다.
# - 먼저 모든 폴더를 확인하고, 하나라도 아래에 걸리면 아무것도 바꾸지 않고 이유를 적은 뒤 실패(exit 1)로 끝납니다.
#     커밋하지 않은 변경(추적하지 않는 파일 포함), 서브모듈 안의 변경, origin/main에 없는 커밋, 저장소의 주 체크아웃
# - 통과하면 각 폴더를 origin/main에 detached로 둡니다(작업 브랜치는 지우지 않음). 서브모듈은 gitlink 커밋으로 맞춥니다:
#   YOUMU는 난이도 모듈(RhythmDifficulty), 엔진과 그 안의 PhantomAudio까지(--recursive), 엔진 워크트리는 PhantomAudio를.
#   서브모듈은 submodule update만 씁니다. submodule deinit은 모든 워크트리의 서브모듈 등록을 지우므로 쓰지 않습니다.
$ErrorActionPreference = 'Stop'
$youmuRoot = Split-Path -Parent $PSScriptRoot
if (-not $Root) { $Root = Split-Path -Parent $youmuRoot }
$names = @('YOUMU', 'PhantomCore', 'OsuTaikoConverter')
# 저장소 폴더 이름 -> 그 저장소의 서브모듈 경로.
$submodules = @{ YOUMU = @('Dependencies/PhantomCore', 'Dependencies/RhythmDifficulty'); PhantomCore = @('Dependencies/PhantomAudio') }

function Get-GitLines([string]$Path, [string[]]$Arguments) {
    $lines = @(& git -C $Path @Arguments)
    if ($LASTEXITCODE -ne 0) { throw "git $($Arguments -join ' ') 실패: $Path" }
    return $lines
}

# 맞추면 안 되는 이유들. 비어 있으면 맞춰도 됩니다.
function Get-SyncBlockers([string]$Path, [string[]]$Submodules) {
    $dirs = Get-GitLines $Path @('rev-parse', '--path-format=absolute', '--git-dir', '--git-common-dir')
    if ($dirs[0] -eq $dirs[1]) { 'the main checkout (only worktrees are synced)' }
    # 서브모듈이 gitlink와 다른 커밋에 있는 것은 낡은 것뿐이므로 여기서 보지 않고 안의 변경만 따로 봅니다.
    $changes = @(Get-GitLines $Path @('status', '--porcelain', '--ignore-submodules=all'))
    if ($changes.Count) { "uncommitted changes: $(($changes | Select-Object -First 5) -join '; ')" }
    foreach ($submodule in $Submodules) {
        # 서브모듈 안의 서브모듈(엔진 안의 PhantomAudio)에 있는 변경도 이 status에 나옵니다.
        $inner = Join-Path $Path $submodule
        if (Test-Path -LiteralPath (Join-Path $inner '.git')) {
            $innerChanges = @(Get-GitLines $inner @('status', '--porcelain'))
            if ($innerChanges.Count) { "changes inside ${submodule}: $(($innerChanges | Select-Object -First 5) -join '; ')" }
        }
    }
    & git -C $Path merge-base --is-ancestor HEAD origin/main
    if ($LASTEXITCODE -ne 0) {
        $ahead = @(Get-GitLines $Path @('log', '--oneline', 'origin/main..HEAD'))
        "$($ahead.Count) commit(s) not in origin/main: $(($ahead | Select-Object -First 3) -join '; ')"
    }
}

$repos = @($names | ForEach-Object { Join-Path $Root $_ } | Where-Object { Test-Path -LiteralPath (Join-Path $_ '.git') })
if (-not $repos.Count) { throw "작업 폴더가 없습니다: $Root" }
$blocked = $false
foreach ($repo in $repos) {
    Get-GitLines $repo @('fetch', '--quiet', 'origin') | Out-Null
    $blockers = @(Get-SyncBlockers $repo @($submodules[(Split-Path -Leaf $repo)] | Where-Object { $_ }))
    if ($blockers.Count) { $blocked = $true; $blockers | ForEach-Object { "BLOCKED $repo - $_" } }
}
if ($blocked) { 'nothing changed: commit, push or move the work above first'; exit 1 }

foreach ($repo in $repos) {
    Get-GitLines $repo @('checkout', '--quiet', '--detach', 'origin/main') | Out-Null
    # protocol.file.allow: Workflow.md의 워크트리 만들기와 같은 옵션입니다(서브모듈 URL이 로컬 경로일 때).
    foreach ($submodule in @($submodules[(Split-Path -Leaf $repo)] | Where-Object { $_ })) {
        Get-GitLines $repo @('-c', 'protocol.file.allow=always', 'submodule', 'update', '--init', '--recursive', '--quiet', $submodule) | Out-Null
    }
    "SYNCED $repo -> $(@(Get-GitLines $repo @('log', '-1', '--format=%h %s'))[0])"
}
