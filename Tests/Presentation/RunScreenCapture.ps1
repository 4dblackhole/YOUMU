[CmdletBinding(PositionalBinding = $false)]
param(
    [ValidateSet('Debug', 'Release')][string]$Configuration = 'Release',
    [switch]$BuildOnly,
    # Passed to ScreenCapture.exe: --screen options-audio --options <Option.ini> --out <picture.png> [--open <list>]
    [Parameter(ValueFromRemainingArguments = $true)][string[]]$CaptureArguments
)
# Capture tool, not a pass/fail test: draws one screen in a hidden window with the real renderer and saves the frame as
# a PNG (Tests/Presentation/ScreenCapture.cpp). It sends no mouse or keyboard input. Not part of Test.ps1 -AllRunners.
$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot 'ClientObjects.ps1')
$runtime = if ($Configuration -eq 'Debug') { @('/MDd', '/D_DEBUG') } else { @('/MT', '/DNDEBUG') }
$objectDirectory = "build/obj/ScreenCapture/$Configuration"
New-Item -ItemType Directory -Path $objectDirectory -Force | Out-Null
$objects = Get-ClientObjects $Configuration @('Pch', 'OptionSettings', 'OptionsPanel', 'UiKit', 'UiTheme', 'OptionsRail', 'OptionsCategory', 'OptionsPercentSlider', 'OptionsGeneral', 'OptionsDisplayPosition', 'OptionsDisplayResolution', 'OptionsNumberBox', 'OptionsAudio', 'OptionsInput', 'UiAlert', 'UiModal', 'UiNameDialog', 'OptionsDisplay', 'ModePresentation', 'OptionTexts', 'TextCatalog', 'LanguageFile', 'SkinSetSelection', 'SkinManifest', 'SkinVisualComponent')
& cl /nologo /W4 /analyze /utf-8 /std:c++20 /EHsc @runtime /DNOMINMAX /IClient /IYOUMU.Diagnostics /IDependencies/PhantomCore/Shared /IYOUMU.Text /IYOUMU.Assets/Public /IYOUMU.Modes /IYOUMU.Difficulty /IYOUMU.Rhythm /IYOUMU.Chart `
    /IDependencies/PhantomCore/Engine/SDK /ITests/Presentation Tests/Presentation/ScreenCapture.cpp @objects `
    "bin/x64/$Configuration/YOUMU.Assets.lib" "bin/x64/$Configuration/YOUMU.ClientLogic.lib" "bin/x64/$Configuration/YOUMU.Modes.lib" "bin/x64/$Configuration/YOUMU.Chart.lib" "bin/x64/$Configuration/YOUMU.Rhythm.lib" "Dependencies/PhantomCore/bin/x64/$Configuration/PhantomCore.lib" `
    "/Fo$objectDirectory/" "/Febin/x64/$Configuration/ScreenCapture.exe" /link /OPT:NOICF /OPT:NOREF `
    "/LIBPATH:$env:FMOD_ROOT/api/core/lib/x64" "build/obj/YOUMU.Assets/x64/$Configuration/YOUMU.Assets.res" user32.lib gdi32.lib ole32.lib
if ($LASTEXITCODE -ne 0) { throw 'Screen capture build failed.' }
if ($BuildOnly) { return }
& "./bin/x64/$Configuration/ScreenCapture.exe" @CaptureArguments
if ($LASTEXITCODE -ne 0) { throw 'Screen capture failed.' }
