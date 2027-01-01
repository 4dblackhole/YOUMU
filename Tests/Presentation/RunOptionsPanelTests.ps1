param([ValidateSet('Debug', 'Release')][string]$Configuration = 'Debug')
$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot 'ClientObjects.ps1')
$runtime = if ($Configuration -eq 'Debug') { @('/MDd', '/D_DEBUG') } else { @('/MT', '/DNDEBUG') }
$testObjects = "build/obj/OptionsPanelTests/$Configuration"
New-Item -ItemType Directory -Path $testObjects -Force | Out-Null
$objects = Get-ClientObjects $Configuration @('Pch', 'OptionSettings', 'OptionsPanel', 'UiKit', 'UiTheme', 'OptionsRail', 'OptionsGroup', 'OptionsHeading', 'OptionsSkin', 'OptionsDifficulty', 'OptionsPercentSlider', 'OptionsGeneral', 'OptionsSongFolders', 'SongFolderDialog', 'SkinMixDialog', 'SkinMixModel', 'SkinMixTree', 'SkinMixSample', 'SkinMixChoices', 'SkinPreviewCell', 'ScreenImageRead', 'SkinSoundPreview', 'FolderDialog', 'OptionsDisplayPosition', 'OptionsDisplayResolution', 'OptionsNumberBox', 'OptionsAudio', 'OptionsInput', 'OptionsModes', 'OptionsTaiko', 'TaikoSettings', 'UiAlert', 'UiModal', 'UiNameDialog', 'OptionsDisplay', 'ModePresentation', 'OptionTexts', 'TextCatalog', 'LanguageFile', 'SkinSetSelection', 'SkinManifest', 'SkinTree', 'SkinPlaces', 'SkinChoiceFile', 'SkinVisualComponent')
& cl /nologo /analyze /utf-8 /std:c++20 /EHsc @runtime /DNOMINMAX /IClient /IYOUMU.Diagnostics /IDependencies/PhantomCore/Shared /IYOUMU.Text /IYOUMU.Assets/Public /IYOUMU.Modes /IYOUMU.Difficulty /IYOUMU.Rhythm /IYOUMU.Chart `
    /IDependencies/PhantomCore/Engine/SDK Tests/Presentation/OptionsPanelTests.cpp @objects `
    "bin/x64/$Configuration/YOUMU.Assets.lib" "bin/x64/$Configuration/YOUMU.ClientLogic.lib" "bin/x64/$Configuration/YOUMU.Difficulty.lib" "Dependencies/RhythmDifficulty/bin/x64/$Configuration/RhythmDifficulty.Core.lib" "bin/x64/$Configuration/YOUMU.Modes.lib" "bin/x64/$Configuration/YOUMU.Chart.lib" "bin/x64/$Configuration/YOUMU.Rhythm.lib" "Dependencies/PhantomCore/bin/x64/$Configuration/PhantomCore.lib" `
    "/Fo$testObjects/" "/Febin/x64/$Configuration/OptionsPanelTests.exe" /link /OPT:NOICF /OPT:NOREF `
    "build/obj/YOUMU.Assets/x64/$Configuration/YOUMU.Assets.res" user32.lib gdi32.lib ole32.lib
if ($LASTEXITCODE -ne 0) { throw 'Options test compilation failed.' }
& "./bin/x64/$Configuration/OptionsPanelTests.exe"
if ($LASTEXITCODE -ne 0) { throw 'Options tests failed.' }
