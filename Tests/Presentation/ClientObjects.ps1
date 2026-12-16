# Client .obj files for the Presentation runners (Run*.ps1 dot-source this file).
#
# A runner links the Client objects that the last normal build left in build/obj/YOUMU.Client/x64/<Configuration>.
# Nothing else rebuilds them: `Build.ps1 -Analyze` compiles in its own folder, and merging main or editing a source changes no object.
# A stale object links without an error and makes the test pass or fail for the old code.
# Get-ClientObjects returns the object paths and stops with one error when any of them is older than what it was built from.
#
# "Built from" is the build's own record: MSBuild writes the sources and headers each .cpp read into
# build/obj/YOUMU.Client/x64/<Configuration>/YOUMU.Client.tlog (CL.write: .cpp -> .obj, CL.read: .cpp -> files read).
# This is the same data MSBuild uses to decide a rebuild, so after a normal build every object is newer than all of its inputs,
# and a file that changes only unrelated objects raises no alarm. Only files under this repository count (not the compiler or SDK).
# The precompiled header counts too: an object compiled with it reads Pch.pch instead of Pch.h and the headers inside.
# Project files are not checked: MSBuild rebuilds for a changed compile command, and a merge that only touches the
# project file would keep the objects older than it for good.

$script:ClientObjectRoot = Split-Path -Parent (Split-Path -Parent $PSScriptRoot)
$script:ClientObjectSourceExtensions = @('.cpp', '.h', '.hpp', '.inl', '.ipp', '.pch')
$script:ClientObjectMaxReported = 5

# The text of a .tlog is UTF-16: a line starting with ^ names the source(s) of one compile, the lines below it are its files.
function Read-ClientObjectRecord([string[]]$Files) {
    $groups = @{}
    foreach ($file in $Files) {
        $lines = $null
        foreach ($line in [IO.File]::ReadLines($file, [Text.Encoding]::Unicode)) {
            if ($line.StartsWith('^')) {
                $key = $line.Substring(1)
                if (-not $groups.ContainsKey($key)) { $groups[$key] = [Collections.Generic.List[string]]::new() }
                $lines = $groups[$key]
            } elseif ($null -ne $lines -and $line) { $lines.Add($line) }
        }
    }
    return $groups
}

# The unit's inputs that are older than the object, or $null when the build record has no entry for it.
function Find-ClientObjectChanges([string]$ObjectPath, [string]$Key, $ReadGroups, [hashtable]$Times) {
    $objectTime = [IO.File]::GetLastWriteTimeUtc($ObjectPath)
    $prefix = $script:ClientObjectRoot.TrimEnd('\') + '\'
    $inputs = @($Key -split '\|') + @($ReadGroups[$Key])
    $changed = [Collections.Generic.List[string]]::new()
    $counted = 0
    foreach ($path in $inputs) {
        if (-not $path.StartsWith($prefix, [StringComparison]::OrdinalIgnoreCase)) { continue }
        if ($script:ClientObjectSourceExtensions -notcontains [IO.Path]::GetExtension($path).ToLowerInvariant()) { continue }
        $counted++
        if (-not $Times.ContainsKey($path)) {
            $Times[$path] = if ([IO.File]::Exists($path)) { [IO.File]::GetLastWriteTimeUtc($path) } else { [DateTime]::MaxValue }
        }
        if ($Times[$path] -gt $objectTime) { $changed.Add($path.Substring($prefix.Length)) }
    }
    if ($counted -eq 0) { return $null }
    # The comma keeps an empty or one-item list from being unrolled, so $null still means "no inputs known".
    return ,$changed
}

# Configuration is whatever the runner accepted (Debug, Release, QA): the runner's own parameter is the one list of configurations.
function Get-ClientObjects {
    param([Parameter(Mandatory)][string]$Configuration, [Parameter(Mandatory)][string[]]$Units)
    $directory = "build/obj/YOUMU.Client/x64/$Configuration"
    # Every runner links the game's diagnostics: the game log (YOUMU.Diagnostics/GameLog, built by the Client under its folder's
    # name) and the game's ReportContractFailure, which code calling FailContract (the engine's Shared/Contract) needs.
    foreach ($always in 'YOUMU.Diagnostics.GameLog', 'ContractFailureReport') {
        if ($Units -notcontains $always) { $Units = @($Units) + $always }
    }
    $paths = @($Units | ForEach-Object { "$directory/$_.obj" })
    $fullDirectory = [IO.Path]::GetFullPath((Join-Path $script:ClientObjectRoot $directory))
    $recordDirectory = Join-Path $fullDirectory 'YOUMU.Client.tlog'
    $writeFiles = @(Get-ChildItem -LiteralPath $recordDirectory -Filter '*CL.write.*.tlog' -ErrorAction SilentlyContinue | ForEach-Object FullName)
    $readFiles = @(Get-ChildItem -LiteralPath $recordDirectory -Filter '*CL.read.*.tlog' -ErrorAction SilentlyContinue | ForEach-Object FullName)
    $problems = [Collections.Generic.List[string]]::new()
    $keyOfObject = @{}
    $readGroups = @{}
    if ($writeFiles.Count -gt 0 -and $readFiles.Count -gt 0) {
        $writeGroups = Read-ClientObjectRecord $writeFiles
        $readGroups = Read-ClientObjectRecord $readFiles
        foreach ($key in $writeGroups.Keys) { foreach ($line in $writeGroups[$key]) { if ($line.EndsWith('.OBJ', [StringComparison]::OrdinalIgnoreCase)) { $keyOfObject[$line.ToLowerInvariant()] = $key } } }
    }
    $times = @{}
    foreach ($unit in $Units) {
        $objectPath = Join-Path $fullDirectory "$unit.obj"
        if (-not [IO.File]::Exists($objectPath)) { $problems.Add("$unit.obj is missing"); continue }
        $key = $keyOfObject[$objectPath.ToLowerInvariant()]
        $changed = if ($key) { Find-ClientObjectChanges $objectPath $key $readGroups $times } else { $null }
        if ($null -eq $changed) { $problems.Add("$unit.obj has no build record"); continue }
        if ($changed.Count -gt 0) { $problems.Add("$unit.obj is older than $($changed[0])$(if ($changed.Count -gt 1) { " (+$($changed.Count - 1) more)" })") }
    }
    if ($problems.Count -gt 0) {
        $shown = @($problems | Select-Object -First $script:ClientObjectMaxReported)
        $more = if ($problems.Count -gt $shown.Count) { "`n  ... and $($problems.Count - $shown.Count) more" } else { '' }
        throw ("Client objects ($Configuration) are not current:`n  " + ($shown -join "`n  ") + $more +
            "`nBuild first: Scripts\Verify\Build.ps1 -Configuration $Configuration")
    }
    return $paths
}
