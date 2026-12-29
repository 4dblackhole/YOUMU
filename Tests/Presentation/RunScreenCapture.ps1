[CmdletBinding(PositionalBinding = $false)]
param(
    [ValidateSet('Debug', 'Release')][string]$Configuration = 'Release',
    [switch]$BuildOnly,
    # Passed to ScreenCapture.exe: --screen options-general|options-audio|options-taiko --options <Option.ini> --out <picture.png> [--open <list>],
    # or --screen hp-gauge|hp-result|hp-result-failed|hp-lamps --out <picture.png>
    [Parameter(ValueFromRemainingArguments = $true)][string[]]$CaptureArguments
)
# Capture tool, not a pass/fail test: draws one screen in a hidden window with the real renderer and saves the frame as
# a PNG (Tests/Presentation/ScreenCapture.cpp). It sends no mouse or keyboard input. Not part of Test.ps1 -AllRunners.
$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot 'ClientObjects.ps1')
$runtime = if ($Configuration -eq 'Debug') { @('/MDd', '/D_DEBUG') } else { @('/MT', '/DNDEBUG') }
$objectDirectory = "build/obj/ScreenCapture/$Configuration"
New-Item -ItemType Directory -Path $objectDirectory -Force | Out-Null
# Every Client object but the game's entry: the screens it draws reach most of the Client.
$project = [xml](Get-Content -LiteralPath 'Client/YOUMU.Client.vcxproj' -Raw)
$units = @($project.Project.ItemGroup.ClCompile | Where-Object { $_.Include } | ForEach-Object {
    $named = $_.ObjectFileName -replace '^\$\(IntDir\)', ''
    [IO.Path]::GetFileNameWithoutExtension($(if ($named) { $named } else { $_.Include }))
} | Where-Object { $_ -ne 'Main' })
$objects = Get-ClientObjects $Configuration $units
$libraries = @('Editor', 'Difficulty', 'Modes', 'Chart', 'Rhythm', 'ClientLogic', 'Assets') | ForEach-Object { "bin/x64/$Configuration/YOUMU.$_.lib" }
$libraries += "Dependencies/RhythmDifficulty/bin/x64/$Configuration/RhythmDifficulty.Core.lib" # Behind YOUMU.Difficulty.
& cl /nologo /W4 /analyze /utf-8 /std:c++20 /EHsc @runtime /DNOMINMAX /IClient /IYOUMU.Diagnostics /IDependencies/PhantomCore/Shared /IYOUMU.Text /IYOUMU.Assets/Public /IYOUMU.Modes /IYOUMU.Difficulty /IYOUMU.Rhythm /IYOUMU.Chart /IYOUMU.Editor `
    /IDependencies/PhantomCore/Engine/SDK /ITests/Presentation Tests/Presentation/ScreenCapture.cpp Tests/Presentation/ScreenCaptureHp.cpp @objects @libraries `
    "Dependencies/PhantomCore/bin/x64/$Configuration/PhantomCore.lib" `
    "/Fo$objectDirectory/" "/Febin/x64/$Configuration/ScreenCapture.exe" /link /OPT:NOICF /OPT:NOREF `
    "/LIBPATH:$env:FMOD_ROOT/api/core/lib/x64" "build/obj/YOUMU.Assets/x64/$Configuration/YOUMU.Assets.res" user32.lib gdi32.lib ole32.lib shell32.lib mfplat.lib mfreadwrite.lib mfuuid.lib
if ($LASTEXITCODE -ne 0) { throw 'Screen capture build failed.' }
if ($BuildOnly) { return }
& "./bin/x64/$Configuration/ScreenCapture.exe" @CaptureArguments
if ($LASTEXITCODE -ne 0) { throw 'Screen capture failed.' }
