param([ValidateSet('Debug', 'Release', 'QA')][string]$Configuration = 'Debug')
# The stale-output check of ClientObjects.ps1 (Get-ClientObjects, Assert-LibrariesCurrent) on a fake build tree: no compiler, no game build.
# A current tree passes; an older object or library, a missing library and a missing record stop with a message that names the file.
$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot 'ClientObjects.ps1')
$repoRoot = Split-Path -Parent (Split-Path -Parent $PSScriptRoot)
$fixture = Join-Path $repoRoot ('build/build-record-tests/' + [guid]::NewGuid().ToString('N'))
$old = [DateTime]::UtcNow.AddHours(-3)
$middle = $old.AddHours(1)
$new = $old.AddHours(2)

function Write-Tlog([string]$Path, [string[]]$Lines) {
    New-Item -ItemType Directory -Force -Path (Split-Path -Parent $Path) | Out-Null
    [IO.File]::WriteAllText($Path, ($Lines -join "`r`n") + "`r`n", [Text.Encoding]::Unicode)
}

function Write-File([string]$Path, [DateTime]$Time) {
    New-Item -ItemType Directory -Force -Path (Split-Path -Parent $Path) | Out-Null
    [IO.File]::WriteAllText($Path, 'x')
    [IO.File]::SetLastWriteTimeUtc($Path, $Time)
}

# One project that compiled each <name>.cpp (reading <name>.h) into <name>.obj and put the objects in one library ($null for no library).
# $Folder is where the sources are, under $Root. Sources and headers are old; objects and library are middle.
function New-FakeProject([string]$Root, [string]$Folder, [string]$Project, [string]$Configuration, [string[]]$Names, [string]$LibraryPath) {
    $objects = Join-Path $Root "build/obj/$Project/x64/$Configuration"
    if ($Folder -like '../OsuTaikoConverter*') { $objects = [IO.Path]::GetFullPath((Join-Path $Root "../OsuTaikoConverter/build/$Project/x64/$Configuration")) }
    if ($Folder -like 'Dependencies*') { $objects = Join-Path $Root "Dependencies/PhantomCore/build/obj/$Project/x64/$Configuration" }
    $record = Join-Path $objects "$Project.tlog"
    $writes = [Collections.Generic.List[string]]::new()
    $reads = [Collections.Generic.List[string]]::new()
    $objectPaths = [Collections.Generic.List[string]]::new()
    foreach ($name in $Names) {
        $source = [IO.Path]::GetFullPath((Join-Path $Root "$Folder/$name.cpp"))
        $header = [IO.Path]::GetFullPath((Join-Path $Root "$Folder/$name.h"))
        $object = Join-Path $objects "$name.obj"
        Write-File $source $old
        Write-File $header $old
        Write-File $object $middle
        $writes.AddRange([string[]]@("^$($source.ToUpperInvariant())", $object.ToUpperInvariant()))
        $reads.AddRange([string[]]@("^$($source.ToUpperInvariant())", 'C:\WINDOWS\SYSTEM32\TZRES.DLL', $header.ToUpperInvariant(), $source.ToUpperInvariant()))
        $objectPaths.Add($object.ToUpperInvariant())
    }
    Write-Tlog (Join-Path $record 'Microsoft.Build.CPPTasks.CL.write.1.tlog') $writes
    Write-Tlog (Join-Path $record 'Microsoft.Build.CPPTasks.CL.read.1.tlog') $reads
    if ($LibraryPath) {
        Write-File $LibraryPath $middle
        Write-Tlog (Join-Path $record 'Lib-link.write.1.tlog') @("^$($objectPaths -join '|')", $LibraryPath.ToUpperInvariant())
    }
}

# A tree with one domain library (YOUMU.Fake), one engine library (PhantomCore) and the Client objects (Window and the two every runner links), all current.
function New-FakeTree([string]$Name, [string]$Configuration) {
    $root = Join-Path $fixture $Name
    $domainConfiguration = if ($Configuration -eq 'QA') { 'Release' } else { $Configuration }
    New-FakeProject $root 'YOUMU.Fake' 'YOUMU.Fake' $domainConfiguration @('Fake') (Join-Path $root "bin/x64/$domainConfiguration/YOUMU.Fake.lib")
    New-FakeProject $root 'Dependencies/PhantomCore/Engine' 'PhantomCore' $Configuration @('Engine') (Join-Path $root "Dependencies/PhantomCore/bin/x64/$Configuration/PhantomCore.lib")
    New-FakeProject $root 'Client' 'YOUMU.Client' $Configuration @('Window', 'YOUMU.Diagnostics.GameLog', 'ContractFailureReport') $null
    return $root
}
$results = [Collections.Generic.List[string]]::new()
function Expect([string]$Case, [scriptblock]$Action, [string]$Pattern) {
    $message = $null
    try { & $Action | Out-Null } catch { $message = $_.Exception.Message }
    $ok = if ($Pattern) { $null -ne $message -and $message -match $Pattern } else { $null -eq $message }
    if ($ok) { $script:results.Add("PASS $Case"); return }
    $script:results.Add("FAIL $Case`: expected $(if ($Pattern) { "an error matching '$Pattern'" } else { 'no error' }), got $(if ($message) { "'$message'" } else { 'no error' })")
}

try {
    foreach ($config in 'Debug', 'Release', 'QA') {
        $root = New-FakeTree "current-$config" $config
        Expect "current libraries pass ($config)" { Assert-LibrariesCurrent -Configuration $config -Root $root } ''
        Expect "current objects and libraries pass ($config)" { Get-ClientObjects -Configuration $config -Root $root -Units @('Window') } ''
    }

    $root = New-FakeTree 'stale-domain' 'Debug'
    Write-File (Join-Path $root 'YOUMU.Fake/Fake.h') $new
    Expect 'newer header makes the domain library stale' { Assert-LibrariesCurrent -Configuration 'Debug' -Root $root } 'YOUMU\.Fake\.lib is older than YOUMU\.Fake\\Fake\.h(?s).*Build first: Scripts\\Verify\\Build\.ps1 -Configuration Debug'

    $root = New-FakeTree 'stale-engine' 'Release'
    Write-File (Join-Path $root 'Dependencies/PhantomCore/Engine/Engine.cpp') $new
    Expect 'newer engine source makes PhantomCore.lib stale' { Assert-LibrariesCurrent -Configuration 'Release' -Root $root } 'PhantomCore\.lib is older than Dependencies\\PhantomCore\\Engine\\Engine\.cpp'

    $root = New-FakeTree 'stale-qa' 'QA'
    Write-File (Join-Path $root 'YOUMU.Fake/Fake.cpp') $new
    Expect 'QA checks the Release domain library' { Assert-LibrariesCurrent -Configuration 'QA' -Root $root } 'YOUMU\.Fake\.lib is older than'

    $root = New-FakeTree 'unrelated' 'Debug'
    Write-File (Join-Path $root 'YOUMU.Fake/Unrelated.h') $new
    Write-File (Join-Path $root 'Client/Window.h') $new
    Expect 'a file no library read raises no alarm' { Assert-LibrariesCurrent -Configuration 'Debug' -Root $root } ''

    $root = New-FakeTree 'missing-library' 'Debug'
    Remove-Item -LiteralPath (Join-Path $root 'bin/x64/Debug/YOUMU.Fake.lib')
    Expect 'a recorded library that is gone is reported' { Assert-LibrariesCurrent -Configuration 'Debug' -Root $root } '(?-i)YOUMU\.Fake\.lib is missing'

    $root = Join-Path $fixture 'nothing-built'
    New-Item -ItemType Directory -Force -Path $root | Out-Null
    Expect 'no library record at all is reported' { Assert-LibrariesCurrent -Configuration 'Debug' -Root $root } 'no library build record'

    $root = Join-Path $fixture 'other-configuration'
    $null = New-FakeTree 'other-configuration' 'Release'
    Expect 'a Debug check does not read the Release record' { Assert-LibrariesCurrent -Configuration 'Debug' -Root $root } 'no library build record'

    $root = New-FakeTree 'no-object-record' 'Debug'
    Remove-Item -LiteralPath (Join-Path $root 'build/obj/YOUMU.Fake/x64/Debug/YOUMU.Fake.tlog/Microsoft.Build.CPPTasks.CL.write.1.tlog')
    Expect 'a library whose objects have no compile record is reported' { Assert-LibrariesCurrent -Configuration 'Debug' -Root $root } 'YOUMU\.Fake\.lib has no build record'

    $root = New-FakeTree 'stale-object' 'Debug'
    Write-File (Join-Path $root 'Client/Window.h') $new
    Expect 'a newer header makes the Client object stale' { Get-ClientObjects -Configuration 'Debug' -Root $root -Units @('Window') } 'Client objects \(Debug\) are not current(?s).*Window\.obj is older than Client\\Window\.h'

    $root = New-FakeTree 'stale-library-only' 'Debug'
    Write-File (Join-Path $root 'YOUMU.Fake/Fake.h') $new
    Expect 'Get-ClientObjects also stops for a stale library' { Get-ClientObjects -Configuration 'Debug' -Root $root -Units @('Window') } 'Libraries \(Debug\) are not current(?s).*YOUMU\.Fake\.lib is older than'

    # A library that also holds a resource (YOUMU.Assets): its record is Lib-link-cvtres.write and lists a .res next to the objects.
    $root = New-FakeTree 'resource-library' 'Debug'
    $assets = Join-Path $root 'build/obj/YOUMU.Assets/x64/Debug'
    $assetsLibrary = Join-Path $root 'bin/x64/Debug/YOUMU.Assets.lib'
    New-FakeProject $root 'YOUMU.Assets' 'YOUMU.Assets' 'Debug' @('Pack') $assetsLibrary
    $record = Join-Path $assets 'YOUMU.Assets.tlog'
    $resource = (Join-Path $assets 'YOUMU.Assets.res').ToUpperInvariant()
    $objectList = (Join-Path $assets 'Pack.obj').ToUpperInvariant()
    Remove-Item -LiteralPath (Join-Path $record 'Lib-link.write.1.tlog')
    Write-Tlog (Join-Path $record 'Lib-link-cvtres.write.1.tlog') @("^$objectList|$resource", $assetsLibrary.ToUpperInvariant())
    Expect 'a library with a resource entry passes when current' { Assert-LibrariesCurrent -Configuration 'Debug' -Root $root } ''
    Write-File (Join-Path $root 'YOUMU.Assets/Pack.h') $new
    Expect 'a library with a resource entry is still checked' { Assert-LibrariesCurrent -Configuration 'Debug' -Root $root } 'YOUMU\.Assets\.lib is older than YOUMU\.Assets\\Pack\.h'
    Write-File (Join-Path $root 'YOUMU.Assets/Pack.h') $old
    Remove-Item -LiteralPath $assetsLibrary
    Expect 'a missing library with a resource entry is reported' { Assert-LibrariesCurrent -Configuration 'Debug' -Root $root } '(?-i)YOUMU\.Assets\.lib is missing'

    # The converter's library, in the folder beside the repository; its own parent folder keeps it from the trees above.
    foreach ($config in 'Debug', 'QA') {
        $built = if ($config -eq 'QA') { 'Release' } else { $config }
        $root = New-FakeTree "with-converter-$config/YOUMU" $config
        New-FakeProject $root 'Client' 'YOUMU.Client' $config @('OsuChartReader', 'YOUMU.Diagnostics.GameLog', 'ContractFailureReport') $null
        $converter = [IO.Path]::GetFullPath((Join-Path $root '../OsuTaikoConverter'))
        $library = Join-Path $converter "bin/x64/$built/OsuTaikoConverter.Core.lib"
        New-FakeProject $root '../OsuTaikoConverter/Core' 'OsuTaikoConverter.Core' $built @('Reading') $library
        $paths = @(Get-ClientObjects -Configuration $config -Root $root -Units @('OsuChartReader'))
        Expect "the .osu reader brings the converter's library ($config)" { if ($paths[-1] -ne $library) { throw $paths[-1] } } ''
        Write-File (Join-Path $converter 'Core/Reading.h') $new
        Expect "a newer converter header makes its library stale ($config)" { Assert-LibrariesCurrent -Configuration $config -Root $root } 'OsuTaikoConverter\.Core\.lib is older than Core\\Reading\.h'
    }
} finally {
    Remove-Item -LiteralPath $fixture -Recurse -Force -ErrorAction SilentlyContinue
}

$results
$failures = @($results | Where-Object { $_ -like 'FAIL*' })
if ($failures.Count) { throw "$($failures.Count) of $($results.Count) build record checks failed." }
"All $($results.Count) build record checks passed."
