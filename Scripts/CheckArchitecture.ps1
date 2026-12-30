param([switch]$AllowMissingConverter)
$ErrorActionPreference = 'Stop'
$repoRoot = Split-Path -Parent $PSScriptRoot
$problems = [System.Collections.Generic.List[string]]::new()
$projectPaths = @(& rg --files $repoRoot -g '*.vcxproj' -g '!Dependencies/**' -g '!build/**' -g '!bin/**' |
    Where-Object { $_ -notmatch '[\\/]Dependencies[\\/]' })
$converterRoot = Join-Path (Split-Path -Parent $repoRoot) 'OsuTaikoConverter'
$converterRoot = [IO.Path]::GetFullPath($converterRoot)
$allowAbsentConverter = $AllowMissingConverter -and !(Test-Path -LiteralPath $converterRoot)
$domainTestsRoot = Join-Path $repoRoot 'Tests\Rhythm'
foreach ($name in 'OsuTaikoConverter.Core', 'OsuTaikoConverter', 'YmpToOsuConverter', 'OsuPackNames', 'OsuTaikoConverter.Tests') {
    $projectPath = Join-Path $converterRoot "$name.vcxproj"
    if (Test-Path -LiteralPath $projectPath) { $projectPaths += $projectPath }
    elseif ($allowAbsentConverter) { Write-Warning "Missing converter project: $projectPath (allowed without sibling repository)." }
    else { $problems.Add("Missing converter project: $projectPath (clone the sibling repository).") }
}
$modulePrograms = @((Join-Path $repoRoot 'Client\YOUMU.Client.vcxproj'), (Join-Path $domainTestsRoot 'YOUMU.Rhythm.Tests.vcxproj'))
$modulePath = Join-Path $repoRoot 'Dependencies\RhythmDifficulty\RhythmDifficulty.Core.vcxproj'
if ((Test-Path -LiteralPath $modulePath) -and (Get-Content -Raw -LiteralPath $modulePath) -match '<ProjectReference') {
    $problems.Add("RhythmDifficulty.Core references another project: $modulePath")
}
$edges = @{}
foreach ($projectPath in $projectPaths) {
    $directory = Split-Path -Parent $projectPath
    [xml]$project = Get-Content -Raw -LiteralPath $projectPath
    [xml]$filters = Get-Content -Raw -LiteralPath ($projectPath + '.filters')
    $entries = @($project.SelectNodes('//*[local-name()="ClCompile" or local-name()="ClInclude"][@Include]'))
    $filterEntries = @($filters.SelectNodes('//*[local-name()="ClCompile" or local-name()="ClInclude"][@Include]'))
    foreach ($entry in $entries) {
        $source = Join-Path $directory $entry.Include
        if (!(Test-Path -LiteralPath $source)) { $problems.Add("Missing source: $source") }
        $matching = @($filterEntries | Where-Object { $_.LocalName -eq $entry.LocalName -and $_.Include -eq $entry.Include })
        if ($matching.Count -ne 1) { $problems.Add("Missing/duplicate filter: $projectPath / $($entry.Include)"); continue }
        $expected = Split-Path -Parent $entry.Include
        $actual = [string]$matching[0].Filter
        if ($actual -ne $expected) { $problems.Add("Filter differs from directory: $($entry.Include): $actual != $expected") }
    }
    foreach ($entry in $filterEntries) {
        if (!($entries | Where-Object { $_.LocalName -eq $entry.LocalName -and $_.Include -eq $entry.Include })) {
            $problems.Add("Stale filter: $projectPath / $($entry.Include)")
        }
    }
    $references = @($project.SelectNodes('//*[local-name()="ProjectReference"]'))
    $edges[[IO.Path]::GetFullPath($projectPath)] = @($references | ForEach-Object {
        [IO.Path]::GetFullPath([IO.Path]::Combine($directory, $_.Include.Replace('$(YOUMURoot)', ($repoRoot + '\'))))
    })
    foreach ($reference in $edges[[IO.Path]::GetFullPath($projectPath)]) {
        if (!(Test-Path -LiteralPath $reference)) {
            if ($allowAbsentConverter -and $reference.StartsWith(
                    $converterRoot + [IO.Path]::DirectorySeparatorChar, [StringComparison]::OrdinalIgnoreCase)) {
                Write-Warning "Missing converter project reference: $reference (allowed without sibling repository)."
            }
            else { $problems.Add("Missing project reference: $reference") }
        }
        # The difficulty module is a leaf library: YOUMU.Difficulty is its only door, and the programs link it.
        if ($reference -match '[\\/]Dependencies[\\/]RhythmDifficulty[\\/]') {
            if ($directory -notmatch '[\\/]YOUMU\.Difficulty$' -and $projectPath -notin $modulePrograms) {
                $problems.Add("Only YOUMU.Difficulty and the programs reference RhythmDifficulty: $projectPath")
            }
            continue
        }
        if ($directory -match 'YOUMU\.(Rhythm|Chart|Modes|Difficulty|Editor)$' -and $reference -match '[\\/](Client|Dependencies)[\\/]') {
            $problems.Add("Domain depends on Client/engine: $projectPath -> $reference")
        }
        if ($reference -like '*\OsuTaikoConverter.Core.vcxproj' -and $directory -ne $converterRoot -and
            $projectPath -ne (Join-Path $repoRoot 'Client\YOUMU.Client.vcxproj')) {
            $problems.Add("Only YOUMU.Client links the converter: $projectPath -> $reference")
        }
        if ($directory -eq $converterRoot -and $reference -match '[\\/](Client|Dependencies)[\\/]') {
            $problems.Add("Converter depends on Client/engine: $projectPath -> $reference")
        }
        if ($directory -eq $domainTestsRoot -and $reference -match '[\\/]Dependencies[\\/]') {
            $problems.Add("Domain tests depend on engine: $projectPath -> $reference")
        }
    }
}
function Visit-Project([string]$path, [string[]]$ancestors) {
    if ($ancestors -contains $path) { $problems.Add("Project cycle: $($ancestors -join ' -> ') -> $path"); return }
    if ($edges.ContainsKey($path)) {
        foreach ($target in $edges[$path]) { Visit-Project $target ($ancestors + $path) }
    }
}
foreach ($projectPath in $edges.Keys) { Visit-Project $projectPath @() }

$sources = @(& rg --files $repoRoot -g '*.cpp' -g '*.h' -g '!Dependencies/**' -g '!build/**' -g '!bin/**' |
    Where-Object { $_ -notmatch '[\\/](Dependencies|build|bin)[\\/]' })
if (Test-Path -LiteralPath $converterRoot) {
    $sources += @(& rg --files $converterRoot -g '*.cpp' -g '*.h')
}
foreach ($source in $sources) {
    $body = Get-Content -Raw -LiteralPath $source
    if ($body -match '#include\s*[<"][^">]+\.cpp[">]') { $problems.Add("Implementation include: $source") }
    if ($source -notmatch '[\\/]YOUMU\.Difficulty[\\/]' -and $body -match '#include\s*[<"][^">]*RhythmDifficulty/') {
        $problems.Add("Only YOUMU.Difficulty includes the RhythmDifficulty module: $source")
    }
    # The rest of the game takes the interfaces (Mode/IOsuChartReader.h, Catalog/IOsuListReader.h).
    if ($source.StartsWith($repoRoot + [IO.Path]::DirectorySeparatorChar, [StringComparison]::OrdinalIgnoreCase) -and
        $source -notmatch '[\\/]GameFlow[\\/]Osu(Chart|List)Reader\.cpp$' -and $body -match '#include\s*[<"][^">]*OsuChartReading\.h[">]') {
        $problems.Add("Only GameFlow/OsuChartReader and OsuListReader include the converter: $source")
    }
    if ($source -match '[\\/]YOUMU\.(Rhythm|Chart|Modes|Difficulty|Editor)[\\/]' -and
        $body -match '#include\s*[<"](?:PhantomCore|.*(?:Client/|Client\\|Dependencies/|Engine/))') {
        $problems.Add("Domain includes Client/engine: $source")
    }
    # YOUMU.Diagnostics/GameLog may become a static library unchanged: the standard library, Win32, its own header and
    # YOUMU.Text's Utf8; the domain libraries do not use it. YOUMU.Text: the standard library only (every layer includes it).
    # FailContract ("Contract/ContractFailure.h") is the engine's Shared/Contract, which keeps its own rules.
    if ($source -match '[\\/]YOUMU\.Text[\\/]' -and $body -match '#include\s*(?:"|<(?:Windows|PhantomCore)\.h>)') {
        $problems.Add("YOUMU.Text includes more than the standard library: $source")
    }
    if ($source -match '[\\/]YOUMU\.Diagnostics[\\/]GameLog[\\/]' -and $body -match '#include\s*(?:"(?!GameLog\.h"|Utf8/Utf8\.h")|<PhantomCore\.h>)') {
        $problems.Add("YOUMU.Diagnostics/GameLog includes more than the standard library and Win32: $source")
    }
    if ($source -match '[\\/]YOUMU\.(Rhythm|Chart|Modes|Difficulty|Editor|Assets)[\\/]' -and $body -match '#include\s*"GameLog/') {
        $problems.Add("Domain uses the game log: $source")
    }
    if ($source -match '[\\/]Client[\\/]' -and
        $body -match '#include\s*[<"][^">]*(?:PhantomCore[/\\]|Engine/|Engine\\)[^">]*[">]') {
        $problems.Add("Client bypasses PhantomCore.h: $source")
    }
    if ($source.StartsWith($converterRoot + [IO.Path]::DirectorySeparatorChar, [StringComparison]::OrdinalIgnoreCase) -and
        $body -match '#include\s*[<"][^">]*(?:PhantomCore\.h|TaikoMode\.h|PlaySession\.h|PlayGameModeFactory\.h)[">]') {
        $problems.Add("Converter includes Client playback verification: $source")
    }
    if ($source.StartsWith($domainTestsRoot + [IO.Path]::DirectorySeparatorChar, [StringComparison]::OrdinalIgnoreCase) -and
        $body -match '#include\s*[<"][^">]*(?:PhantomCore\.h|Engine[/\\])') {
        $problems.Add("Domain tests include engine integration: $source")
    }
    if ($body -match 'class\s+(\w+Scene)\s+final\s*:\s*public\s+GameScene') {
        if ((Split-Path -Leaf (Split-Path -Parent $source)) -ne $Matches[1]) {
            $problems.Add("Scene lacks its own directory: $source")
        }
    }
}
if ($problems.Count) { throw ($problems -join "`n") }
Write-Output "Architecture OK: $($projectPaths.Count) projects; source/filter paths, project cycles and engine boundaries checked."
