param([ValidateSet('Debug', 'Release')][string]$Configuration = 'Debug')
$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot 'ClientObjects.ps1')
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
$testObjects = "build/obj/SongSelectOptionsTests/$Configuration"
New-Item -ItemType Directory -Path $testObjects -Force | Out-Null
& cl /nologo /analyze /W4 /utf-8 /std:c++20 /EHsc @runtime /DNOMINMAX /IClient /IYOUMU.Diagnostics /IDependencies/PhantomCore/Shared /IYOUMU.Text /IYOUMU.Modes /IYOUMU.Difficulty /IYOUMU.Chart /IYOUMU.Rhythm /IYOUMU.Editor /IYOUMU.Assets/Public /IDependencies/PhantomCore/Engine/SDK Tests/Presentation/SongSelectOptionsTests.cpp @objects @libraries "Dependencies/PhantomCore/bin/x64/$Configuration/PhantomCore.lib" "/Fo$testObjects/" "/Febin/x64/$Configuration/SongSelectOptionsTests.exe" /link /OPT:NOICF /OPT:NOREF "/LIBPATH:$env:FMOD_ROOT/api/core/lib/x64" "build/obj/YOUMU.Assets/x64/$Configuration/YOUMU.Assets.res" user32.lib gdi32.lib ole32.lib shell32.lib mfplat.lib mfreadwrite.lib mfuuid.lib
if ($LASTEXITCODE -ne 0) { throw 'Song select options test compilation failed.' }
& "./bin/x64/$Configuration/SongSelectOptionsTests.exe"
if ($LASTEXITCODE -ne 0) { throw 'Song select options tests failed.' }
