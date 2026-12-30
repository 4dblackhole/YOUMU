# Client .obj files and domain/engine .lib files for the Presentation runners (Run*.ps1 dot-source this file).
#
# A runner links the Client objects that the last normal build left in build/obj/YOUMU.Client/x64/<Configuration>, and the libraries
# in bin/x64/<Configuration> (YOUMU.*.lib) and Dependencies/PhantomCore/bin/x64/<Configuration> (PhantomCore.lib).
# A runner that names a unit of $ConverterUnits gets the converter's library (the sibling folder OsuTaikoConverter) with the objects.
# Nothing else rebuilds them: `Build.ps1 -Analyze` compiles in its own folder, and merging main or editing a source changes no output.
# A stale object or library links without an error and makes the test pass or fail for the old code.
# Get-ClientObjects returns the object paths and stops with one error when any object or any library is older than what it was built from.
# Assert-LibrariesCurrent is the library half alone, for a runner that links no Client object.
#
# "Built from" is the build's own record: MSBuild writes the sources and headers each .cpp read into
# <project>/x64/<Configuration>/<project>.tlog/*CL.write.*.tlog (.cpp -> .obj) and *CL.read.*.tlog (.cpp -> files read), and the
# objects each library was made from into Lib-link.write.*.tlog (objects -> .lib).
# This is the same data MSBuild uses to decide a rebuild, so after a normal build every output is newer than all of its inputs,
# and a file that changes only unrelated outputs raises no alarm. Only files under this repository and the converter's count (not the
# compiler or SDK).
# An object's inputs are its own .cpp, the headers it read and the precompiled header (.pch). A library's inputs are the inputs of
# all of its objects: the library is only rewritten when an object changed, so an edit that rebuilt the object but not the
# library (or no build at all) leaves the library older than the source.
# Project files are not checked: MSBuild rebuilds for a changed compile command, and a merge that only touches the
# project file would keep the outputs older than it for good.
# Configuration QA links the Release domain libraries (YOUMU.sln), and the engine's own QA library.
#
# Copy-FmodRuntime puts the FMOD DLL beside a test that is built or copied outside bin/x64/<Configuration>.

$script:ClientObjectRoot = Split-Path -Parent (Split-Path -Parent $PSScriptRoot)
$script:ClientObjectSourceExtensions = @('.cpp', '.h', '.hpp', '.inl', '.ipp', '.pch')
$script:ClientObjectMaxReported = 5

# The text of a .tlog is UTF-16: a line starting with ^ names the source(s) of one step, the lines below it are its files.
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

# One project's build record (a folder <project>.tlog). All three maps are empty when the folder has no record.
#   ObjectKeys:     object path (lower case) -> the compile step's key, which names its .cpp
#   ReadGroups:     compile step's key -> the files that compile read
#   LibraryObjects: library path (lower case) -> the key listing the objects it was made from, separated by |
function Read-BuildRecord([string]$RecordDirectory) {
    $record = @{ ObjectKeys = @{}; ReadGroups = @{}; LibraryObjects = @{} }
    $find = { param($Filter) @(Get-ChildItem -LiteralPath $RecordDirectory -Filter $Filter -ErrorAction SilentlyContinue | ForEach-Object FullName) }
    $writeFiles = & $find '*CL*.write.*.tlog'
    $readFiles = & $find '*CL.read.*.tlog'
    # Lib-link.write is the usual name; a project that also builds a resource (Assets) writes Lib-link-cvtres.write.
    $libraryFiles = & $find 'Lib-link*.write.*.tlog'
    if ($writeFiles.Count -gt 0 -and $readFiles.Count -gt 0) {
        $writeGroups = Read-ClientObjectRecord $writeFiles
        $record.ReadGroups = Read-ClientObjectRecord $readFiles
        foreach ($key in $writeGroups.Keys) { foreach ($line in $writeGroups[$key]) { if ($line.EndsWith('.OBJ', [StringComparison]::OrdinalIgnoreCase)) { $record.ObjectKeys[$line.ToLowerInvariant()] = $key } } }
    }
    if ($libraryFiles.Count -gt 0) {
        $libraryGroups = Read-ClientObjectRecord $libraryFiles
        foreach ($key in $libraryGroups.Keys) { foreach ($line in $libraryGroups[$key]) { if ($line.EndsWith('.LIB', [StringComparison]::OrdinalIgnoreCase)) { $record.LibraryObjects[$line.ToLowerInvariant()] = $key } } }
    }
    return $record
}

# The Client units that call the converter's library.
$script:ConverterUnits = @('OsuChartReader', 'OsuListReader', 'OsuImportSource')

# The converter's folder beside the repository, as the solution finds it.
function Get-ConverterRoot([string]$Root) { return [IO.Path]::GetFullPath((Join-Path $Root '../OsuTaikoConverter')) }

# The inputs (of the given paths) under the repository or the converter's folder that are newer than the output, as paths relative to it.
# $null when none of the paths is a repository source (the record does not know this output).
function Find-ChangedInputs([string]$Root, [DateTime]$OutputTime, [string[]]$Inputs, [hashtable]$Times) {
    $prefixes = @($Root, (Get-ConverterRoot $Root) | ForEach-Object { $_.TrimEnd('\') + '\' })
    $changed = [Collections.Generic.List[string]]::new()
    $seen = [Collections.Generic.HashSet[string]]::new([StringComparer]::OrdinalIgnoreCase)
    $counted = 0
    foreach ($path in $Inputs) {
        $prefix = $prefixes | Where-Object { $path.StartsWith($_, [StringComparison]::OrdinalIgnoreCase) } | Select-Object -First 1
        if (-not $prefix) { continue }
        if ($script:ClientObjectSourceExtensions -notcontains [IO.Path]::GetExtension($path).ToLowerInvariant()) { continue }
        if (-not $seen.Add($path)) { continue }
        $counted++
        if (-not $Times.ContainsKey($path)) {
            $Times[$path] = if ([IO.File]::Exists($path)) { [IO.File]::GetLastWriteTimeUtc($path) } else { [DateTime]::MaxValue }
        }
        if ($Times[$path] -gt $OutputTime) { $changed.Add($path.Substring($prefix.Length)) }
    }
    if ($counted -eq 0) { return $null }
    # The comma keeps an empty or one-item list from being unrolled, so $null still means "no inputs known".
    return ,$changed
}

# The files a compile step read, with its own sources (the key names them).
function Get-CompileInputs($Record, [string]$Key) {
    # One cl run that compiled several sources (a project without UseMultiToolTask) writes its outputs under all of them
    # joined, and what it read under each.
    $sources = @($Key -split '\|')
    return @($sources) + @(@($Key) + $sources | Select-Object -Unique | ForEach-Object { $Record.ReadGroups[$_] } | Where-Object { $_ })
}

# "<name> is older than <first input> (+N more)", nothing when the output is current. Unknown inputs count as a missing record.
function Format-ChangedInputs([string]$Name, $Changed) {
    if ($null -eq $Changed) { return "$Name has no build record" }
    # A bare return writes nothing, so a current output adds no (empty) item to the problem list.
    if ($Changed.Count -eq 0) { return }
    return "$Name is older than $($Changed[0])$(if ($Changed.Count -gt 1) { " (+$($Changed.Count - 1) more)" })"
}

function Stop-OnOutOfDate([string]$What, [string]$Configuration, $Problems) {
    if ($Problems.Count -eq 0) { return }
    $shown = @($Problems | Select-Object -First $script:ClientObjectMaxReported)
    $more = if ($Problems.Count -gt $shown.Count) { "`n  ... and $($Problems.Count - $shown.Count) more" } else { '' }
    throw ("$What ($Configuration) are not current:`n  " + ($shown -join "`n  ") + $more +
        "`nBuild first: Scripts\Verify\Build.ps1 -Configuration $Configuration")
}

function Get-ObjectProblems([string]$Root, [string]$Configuration, [string[]]$Units) {
    $fullDirectory = [IO.Path]::GetFullPath((Join-Path $Root "build/obj/YOUMU.Client/x64/$Configuration"))
    $record = Read-BuildRecord (Join-Path $fullDirectory 'YOUMU.Client.tlog')
    $times = @{}
    foreach ($unit in $Units) {
        $objectPath = Join-Path $fullDirectory "$unit.obj"
        if (-not [IO.File]::Exists($objectPath)) { "$unit.obj is missing"; continue }
        $key = $record.ObjectKeys[$objectPath.ToLowerInvariant()]
        $changed = if ($key) { Find-ChangedInputs $Root ([IO.File]::GetLastWriteTimeUtc($objectPath)) (Get-CompileInputs $record $key) $times } else { $null }
        Format-ChangedInputs "$unit.obj" $changed
    }
}

# The project records of one configuration: <objectRoot>/<project>/x64/<Configuration>/<project>.tlog for every project.
function Get-RecordDirectories([string]$ObjectRoot, [string]$Configuration) {
    if (-not (Test-Path -LiteralPath $ObjectRoot)) { return }
    foreach ($project in Get-ChildItem -LiteralPath $ObjectRoot -Directory) {
        $records = Join-Path $project.FullName "x64/$Configuration"
        if (Test-Path -LiteralPath $records) { Get-ChildItem -LiteralPath $records -Directory -Filter '*.tlog' | ForEach-Object FullName }
    }
}

# Every library the build recorded for the configuration (the domain libraries and the engine's), whichever the runner links:
# one normal build makes all of them, and a runner that links fewer of them still needs that build.
function Get-LibraryProblems([string]$Root, [string]$Configuration) {
    $domainConfiguration = if ($Configuration -eq 'QA') { 'Release' } else { $Configuration }
    $sets = @(
        @{ ObjectRoot = Join-Path $Root 'build/obj'; Configuration = $domainConfiguration },
        @{ ObjectRoot = Join-Path $Root 'Dependencies/RhythmDifficulty/build'; Configuration = $domainConfiguration },
        @{ ObjectRoot = Join-Path (Get-ConverterRoot $Root) 'build'; Configuration = $domainConfiguration },
        @{ ObjectRoot = Join-Path $Root 'Dependencies/PhantomCore/build/obj'; Configuration = $Configuration })
    $times = @{}
    $found = 0
    foreach ($set in $sets) {
        foreach ($directory in Get-RecordDirectories $set.ObjectRoot $set.Configuration) {
            $record = Read-BuildRecord $directory
            foreach ($library in $record.LibraryObjects.Keys) {
                $found++
                $name = [IO.Path]::GetFileName($library)
                # A library is named after its project (the record folder is <project>.tlog), so a missing one keeps that spelling.
                $projectName = [IO.Path]::GetFileNameWithoutExtension($directory) + '.lib'
                if ($projectName -ieq $name) { $name = $projectName }
                if (-not [IO.File]::Exists($library)) { "$name is missing"; continue }
                # The record spells paths in upper case; the directory listing gives the name as it is on disk.
                $name = Split-Path -Leaf ([IO.Directory]::GetFiles((Split-Path -Parent $library), $name)[0])
                $inputs = @()
                $known = $true
                foreach ($object in $record.LibraryObjects[$library] -split '\|') {
                    # The Assets library also holds a .res made from its packed assets: that step is not a compile.
                    if (-not $object.EndsWith('.OBJ', [StringComparison]::OrdinalIgnoreCase)) { continue }
                    $key = $record.ObjectKeys[$object.ToLowerInvariant()]
                    if ($key) { $inputs += Get-CompileInputs $record $key } else { $known = $false }
                }
                $changed = if ($known) { Find-ChangedInputs $Root ([IO.File]::GetLastWriteTimeUtc($library)) $inputs $times } else { $null }
                Format-ChangedInputs $name $changed
            }
        }
    }
    if ($found -eq 0) { "no library build record" }
}

# Stops with one error when a library the last build made is missing or older than its sources.
function Assert-LibrariesCurrent {
    param([Parameter(Mandatory)][string]$Configuration, [string]$Root = $script:ClientObjectRoot)
    Stop-OnOutOfDate 'Libraries' $Configuration @(Get-LibraryProblems $Root $Configuration)
}

# A test that links OptionSettings does not start without the FMOD DLL beside it: the options name the sound libraries
# (App/AudioMiddleware.h), and that table holds the engine's FMOD backend. The normal build puts the DLL of the configuration
# (the logging one for Debug) in bin/x64/<Configuration>; a runner whose exe is elsewhere copies it from there with this.
function Copy-FmodRuntime {
    param([Parameter(Mandatory)][string]$Configuration, [Parameter(Mandatory)][string]$Destination, [string]$Root = $script:ClientObjectRoot)
    $name = if ($Configuration -eq 'Debug') { 'fmodL.dll' } else { 'fmod.dll' }
    Copy-Item -LiteralPath (Join-Path $Root "bin/x64/$Configuration/$name") -Destination $Destination
}

# Configuration is whatever the runner accepted (Debug, Release, QA): the runner's own parameter is the one list of configurations.
# Returns the object paths, and after them the converter's library when a unit calls it ($ConverterUnits); stops when an object or a
# library is not current (see the top of this file).
function Get-ClientObjects {
    param([Parameter(Mandatory)][string]$Configuration, [Parameter(Mandatory)][string[]]$Units, [string]$Root = $script:ClientObjectRoot)
    $directory = "build/obj/YOUMU.Client/x64/$Configuration"
    # Every runner links the game's diagnostics: the game log (YOUMU.Diagnostics/GameLog, built by the Client under its folder's
    # name) and the game's ReportContractFailure, which code calling FailContract (the engine's Shared/Contract) needs.
    foreach ($always in 'YOUMU.Diagnostics.GameLog', 'ContractFailureReport') {
        if ($Units -notcontains $always) { $Units = @($Units) + $always }
    }
    $paths = @($Units | ForEach-Object { "$directory/$_.obj" })
    Stop-OnOutOfDate 'Client objects' $Configuration @(Get-ObjectProblems $Root $Configuration $Units)
    Assert-LibrariesCurrent -Configuration $Configuration -Root $Root
    if (@($Units | Where-Object { $script:ConverterUnits -contains $_ }).Count) {
        $domainConfiguration = if ($Configuration -eq 'QA') { 'Release' } else { $Configuration }
        $paths += Join-Path (Get-ConverterRoot $Root) "bin/x64/$domainConfiguration/OsuTaikoConverter.Core.lib"
    }
    return $paths
}
