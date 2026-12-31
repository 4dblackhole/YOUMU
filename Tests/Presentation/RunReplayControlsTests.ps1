param([ValidateSet('Debug', 'Release')][string]$Configuration = 'Debug')
$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot 'ClientObjects.ps1')
$runtime = if ($Configuration -eq 'Debug') { @('/MDd', '/D_DEBUG') } else { @('/MT', '/DNDEBUG') }
$testObjects = "build/obj/ReplayControlsTests/$Configuration"
New-Item -ItemType Directory -Path $testObjects -Force | Out-Null
$objects = Get-ClientObjects $Configuration @('Pch', 'ReplayControls', 'ReplayMarks', 'UiKit', 'UiTheme', 'TextCatalog', 'LanguageFile', 'SkinSetSelection', 'SkinManifest', 'SkinTree', 'SkinPlaces', 'SkinChoiceFile', 'SkinVisualComponent')
& cl /nologo /analyze /utf-8 /std:c++20 /EHsc /W4 @runtime /DNOMINMAX /IClient /IYOUMU.Diagnostics /IDependencies/PhantomCore/Shared /IYOUMU.Text /IYOUMU.Assets/Public /IYOUMU.Modes /IYOUMU.Difficulty /IYOUMU.Rhythm /IYOUMU.Chart `
    /IDependencies/PhantomCore/Engine/SDK Tests/Presentation/ReplayControlsTests.cpp @objects `
    "bin/x64/$Configuration/YOUMU.Assets.lib" "bin/x64/$Configuration/YOUMU.ClientLogic.lib" "bin/x64/$Configuration/YOUMU.Modes.lib" "bin/x64/$Configuration/YOUMU.Chart.lib" "bin/x64/$Configuration/YOUMU.Rhythm.lib" "Dependencies/PhantomCore/bin/x64/$Configuration/PhantomCore.lib" `
    "/Fo$testObjects/" "/Febin/x64/$Configuration/ReplayControlsTests.exe" /link /OPT:NOICF /OPT:NOREF `
    "build/obj/YOUMU.Assets/x64/$Configuration/YOUMU.Assets.res" user32.lib gdi32.lib ole32.lib
if ($LASTEXITCODE -ne 0) { throw 'Replay controls test compilation failed.' }
& "./bin/x64/$Configuration/ReplayControlsTests.exe"
if ($LASTEXITCODE -ne 0) { throw 'Replay controls tests failed.' }
