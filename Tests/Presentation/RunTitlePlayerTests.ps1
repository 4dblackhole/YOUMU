param([ValidateSet('Debug', 'Release')][string]$Configuration = 'Debug')
$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot 'ClientObjects.ps1')
$runtime = if ($Configuration -eq 'Debug') { @('/MDd', '/D_DEBUG') } else { @('/MT', '/DNDEBUG') }
$units = @('Pch', 'SkinSetSelection', 'SkinManifest', 'SkinTree', 'SkinPlaces', 'SkinChoiceFile', 'SkinVisualComponent', 'LogoView', 'LogoLayout', 'LogoInput', 'LogoTexts', 'TitlePlayerView',
    'OptionsPanel', 'UiKit', 'UiTheme', 'OptionsRail', 'OptionsGroup', 'OptionsHeading', 'OptionsSkin', 'OptionsDifficulty', 'OptionsPercentSlider', 'OptionsGeneral', 'OptionsSongFolders', 'SongFolderDialog', 'SkinMixDialog', 'SkinMixModel', 'SkinMixTree', 'SkinMixSample', 'SkinMixChoices', 'SkinPreviewCell', 'ScreenImageRead', 'SkinSoundPreview', 'FolderDialog', 'UiModal', 'OptionsDisplayPosition', 'OptionsDisplayResolution', 'OptionsNumberBox', 'OptionsAudio', 'OptionsInput', 'OptionsModes', 'OptionsTaiko', 'TaikoSettings', 'OptionsDisplay', 'ModePresentation', 'OptionSettings',
    'OptionTexts', 'TextCatalog', 'LanguageFile')
$objects = Get-ClientObjects $Configuration $units
$libraries = @('Assets', 'Difficulty', 'Modes', 'Chart', 'Rhythm', 'ClientLogic') | ForEach-Object { "bin/x64/$Configuration/YOUMU.$_.lib" }
$libraries += "Dependencies/RhythmDifficulty/bin/x64/$Configuration/RhythmDifficulty.Core.lib" # Behind YOUMU.Difficulty.
$testObjects = "build/obj/TitlePlayerTests/$Configuration"
New-Item -ItemType Directory -Path $testObjects -Force | Out-Null
& cl /nologo /analyze /W4 /utf-8 /std:c++20 /EHsc @runtime /DNOMINMAX /IClient /IYOUMU.Diagnostics /IDependencies/PhantomCore/Shared /IYOUMU.Text /IYOUMU.Assets/Public /IYOUMU.Modes /IYOUMU.Difficulty /IYOUMU.Chart /IYOUMU.Rhythm `
    /IDependencies/PhantomCore/Engine/SDK Tests/Presentation/TitlePlayerTests.cpp @objects @libraries "Dependencies/PhantomCore/bin/x64/$Configuration/PhantomCore.lib" `
    "/Fo$testObjects/" "/Febin/x64/$Configuration/TitlePlayerTests.exe" /link /OPT:NOICF /OPT:NOREF `
    "build/obj/YOUMU.Assets/x64/$Configuration/YOUMU.Assets.res" user32.lib gdi32.lib ole32.lib comdlg32.lib
if ($LASTEXITCODE -ne 0) { throw 'Title player test compilation failed.' }
& "./bin/x64/$Configuration/TitlePlayerTests.exe"
if ($LASTEXITCODE -ne 0) { throw 'Title player tests failed.' }
