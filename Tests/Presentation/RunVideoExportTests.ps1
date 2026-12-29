param(
    [ValidateSet('Debug', 'Release')][string]$Configuration = 'Debug',
    [string]$FmodRoot = $env:FMOD_ROOT
)
$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot 'ClientObjects.ps1')
if (-not $FmodRoot) { throw 'Set FMOD_ROOT or pass -FmodRoot with the installed SDK path.' }
$runtime = if ($Configuration -eq 'Debug') { @('/MDd', '/D_DEBUG') } else { @('/MT', '/DNDEBUG') }
# Song select reaches the editor's and the play loader's code, so the whole Client is linked but its entry point.
$project = [xml](Get-Content -LiteralPath 'Client/YOUMU.Client.vcxproj' -Raw)
# Each source's object is named after the source unless the project names it (ObjectFileName, e.g. the game log's).
$units = @($project.Project.ItemGroup.ClCompile | Where-Object { $_.Include } | ForEach-Object {
    $named = $_.ObjectFileName -replace '^\$\(IntDir\)', ''
    [IO.Path]::GetFileNameWithoutExtension($(if ($named) { $named } else { $_.Include }))
} | Where-Object { $_ -ne 'Main' })
$objects = Get-ClientObjects $Configuration $units
$libraries = @('Editor', 'Difficulty', 'Modes', 'Chart', 'Rhythm', 'ClientLogic', 'Assets') | ForEach-Object { "bin/x64/$Configuration/YOUMU.$_.lib" }
$libraries += "Dependencies/RhythmDifficulty/bin/x64/$Configuration/RhythmDifficulty.Core.lib" # Behind YOUMU.Difficulty.
$objectDirectory = "build/obj/VideoExportTests/$Configuration"
New-Item -ItemType Directory -Path $objectDirectory -Force | Out-Null
& cl /nologo /utf-8 /std:c++20 /EHsc /W4 /analyze @runtime /DNOMINMAX /IClient /IYOUMU.Diagnostics /IDependencies/PhantomCore/Shared /IYOUMU.Text /IYOUMU.Rhythm /IYOUMU.Chart /IYOUMU.Modes /IYOUMU.Difficulty /IYOUMU.Editor /IYOUMU.Assets/Public /IDependencies/PhantomCore/Engine/SDK Tests/Presentation/VideoExportTests.cpp @objects @libraries "Dependencies/PhantomCore/bin/x64/$Configuration/PhantomCore.lib" "/Fo$objectDirectory/" "/Febin/x64/$Configuration/VideoExportTests.exe" /link /OPT:NOICF /OPT:NOREF "/LIBPATH:$FmodRoot/api/core/lib/x64" "build/obj/YOUMU.Assets/x64/$Configuration/YOUMU.Assets.res" user32.lib gdi32.lib ole32.lib shell32.lib mfplat.lib mfreadwrite.lib mfuuid.lib
if ($LASTEXITCODE -ne 0) { throw 'Video export test build failed.' }
& "./bin/x64/$Configuration/VideoExportTests.exe"
if ($LASTEXITCODE -ne 0) { throw 'Video export test failed.' }
& "./bin/x64/$Configuration/VideoExportTests.exe" --failed
if ($LASTEXITCODE -ne 0) { throw 'Failed play video export test failed.' }
