param([ValidateSet('Debug', 'Release')][string]$Configuration = 'Debug')
$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot 'ClientObjects.ps1')
$repoRoot = Split-Path -Parent (Split-Path -Parent $PSScriptRoot)
$testRoot = Join-Path $repoRoot ('build/skin-tests/' + [guid]::NewGuid().ToString('N') + '/deployment/game')
New-Item -ItemType Directory -Path $testRoot -Force | Out-Null
$runtime = if ($Configuration -eq 'Debug') { @('/MDd', '/D_DEBUG') } else { @('/MT', '/DNDEBUG') }
$units = @('Pch', 'SkinSetSelection', 'SkinManifest', 'SkinTree', 'SkinPlaces', 'SkinChoiceFile', 'SkinVisualComponent', 'GameplayAudioSession', 'GameplayAudioRouter', 'ContinuingMusic', 'LogoView', 'LogoLayout', 'LogoInput', 'LogoTexts', 'TitlePlayerView',
    'MusicSelectView', 'DifficultyPanel', 'DifficultyGraphView', 'DifficultyParameterList', 'DifficultyStyleList', 'LineGraph', 'DrawnOnce', 'SongBrowserPanel', 'SongDeletionPrompt', 'SongInformationPanel', 'LaneKeyBeam', 'SongSearchBar', 'SongSelectBoard', 'SongSelectFooter', 'SongSelectRole', 'OsuImportButton', 'SongBackgroundPreview', 'ChartBackgroundCrossfade', 'ScreenImageRead', 'SongFilterPanel', 'RecordFilterPanel', 'SongFavoriteTabs', 'SongFavoritesPanel', 'SongSelectFavorites', 'SongListView', 'SongSelectInput', 'SongSelectMenu', 'SongContextMenu', 'SongSelectRecords', 'SongRecordView', 'RecordPerfectLamp', 'GameDataPaths', 'PlayOptionsPanel', 'ExportProgressView', 'PlayOptionsLayout', 'UiNameDialog', 'OsuImport', 'OsuImportValidation', 'OsuSongPlacement', 'OsuImportPanel', 'MusicSelectTexts',
    'OptionsPanel', 'OptionsRail', 'OptionsGroup', 'OptionsHeading', 'OptionsSkin', 'OptionsDifficulty', 'OptionsPercentSlider', 'OptionsGeneral', 'OptionsSongFolders', 'SongFolderDialog', 'SkinMixDialog', 'SkinMixModel', 'SkinMixTree', 'SkinMixSample', 'SkinMixChoices', 'SkinPreviewCell', 'SkinSoundPreview', 'FolderDialog', 'OptionsDisplayPosition', 'OptionsDisplayResolution', 'OptionsNumberBox', 'OptionsAudio', 'OptionsInput', 'OptionsModes', 'OptionsTaiko', 'TaikoSettings', 'UiAlert', 'UiModal', 'UiKit', 'UiTheme', 'OptionsDisplay', 'ModePresentation', 'OptionSettings',
    'OptionTexts', 'TextCatalog', 'LanguageFile')
$objects = Get-ClientObjects $Configuration $units
$libraries = @('Assets', 'Difficulty', 'Modes', 'Chart', 'Rhythm', 'ClientLogic') | ForEach-Object { "bin/x64/$Configuration/YOUMU.$_.lib" }
$libraries += "Dependencies/RhythmDifficulty/bin/x64/$Configuration/RhythmDifficulty.Core.lib" # Behind YOUMU.Difficulty.
$testExe = Join-Path $testRoot 'SkinTests.exe'
Push-Location $repoRoot
try {
    & cl /nologo /analyze /W4 /utf-8 /std:c++20 /EHsc @runtime /DNOMINMAX /IClient /IYOUMU.Diagnostics /IDependencies/PhantomCore/Shared /IYOUMU.Text /IYOUMU.Assets/Public `
        /IYOUMU.Modes /IYOUMU.Difficulty /IYOUMU.Chart /IYOUMU.Rhythm /IDependencies/PhantomCore/Engine/SDK `
        Tests/Presentation/SkinTests.cpp @objects @libraries "Dependencies/PhantomCore/bin/x64/$Configuration/PhantomCore.lib" `
        "/Fo$testRoot/SkinTests.obj" "/Fe$testExe" /link /OPT:NOICF /OPT:NOREF `
        "build/obj/YOUMU.Assets/x64/$Configuration/YOUMU.Assets.res" `
        user32.lib gdi32.lib ole32.lib windowscodecs.lib
    if ($LASTEXITCODE -ne 0) { throw 'Skin test compilation failed.' }
    Push-Location $testRoot
    try {
        & $testExe $repoRoot
        if ($LASTEXITCODE -ne 0) { throw 'Skin tests failed.' }
    } finally { Pop-Location }
    # Remove this run's folder (<guid>/deployment/game) after a pass; a failing run keeps it for diagnosis.
    & (Join-Path $PSScriptRoot 'RemoveTestFolder.ps1') -Path (Split-Path -Parent (Split-Path -Parent $testRoot))
} finally { Pop-Location }
