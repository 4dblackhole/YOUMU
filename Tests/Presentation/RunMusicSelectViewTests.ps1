param([ValidateSet('Debug', 'Release')][string]$Configuration = 'Debug')
$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot 'ClientObjects.ps1')
$runtime = if ($Configuration -eq 'Debug') { @('/MDd', '/D_DEBUG') } else { @('/MT', '/DNDEBUG') }
$units = @('Pch', 'PlayOptionsPanel', 'ExportProgressView', 'PlayOptionsLayout', 'UiNameDialog', 'SongSelectRecords', 'SongRecordView', 'RecordPerfectLamp', 'GameDataPaths', 'MusicSelectView', 'SongBrowserPanel', 'SongDeletionPrompt', 'SongInformationPanel', 'LaneKeyBeam', 'SongLibrary', 'SongPreviewController', 'ContinuingMusic', 'SongSearchBar', 'SongSelectBoard', 'SongSelectFooter', 'SongSelectRole', 'RecordLaunch', 'RecordWriter', 'OsuImportButton', 'SongBackgroundPreview', 'ChartBackgroundCrossfade', 'ScreenImageRead', 'SongFilterPanel', 'RecordFilterPanel', 'SongFavoriteTabs', 'SongFavoritesPanel', 'SongSelectFavorites', 'SongListView', 'SongSelectInput', 'SongSelectMenu', 'SongContextMenu', 'EditorOsuImport', 'OsuImportValidation', 'OsuSongPlacement', 'OsuImportAlert', 'OsuImportPanel',
    'MusicSelectTexts', 'OptionsPanel', 'OptionsRail', 'OptionsCategory', 'OptionsPercentSlider', 'OptionsGeneral', 'OptionsDisplayPosition', 'OptionsDisplayResolution', 'OptionsNumberBox', 'OptionsAudio', 'OptionsInput', 'UiAlert', 'PerformanceBand', 'ToastStack', 'VolumeOverlay', 'UiModal', 'UiKit', 'UiTheme', 'OptionsDisplay', 'ModePresentation', 'OptionSettings', 'OptionTexts', 'TextCatalog', 'LanguageFile', 'SkinSetSelection', 'SkinManifest', 'SkinVisualComponent')
$objects = Get-ClientObjects $Configuration $units
$libraries = @('Difficulty', 'Modes', 'Chart', 'Rhythm', 'ClientLogic', 'Assets') | ForEach-Object { "bin/x64/$Configuration/YOUMU.$_.lib" }
$libraries += "Dependencies/RhythmDifficulty/bin/x64/$Configuration/RhythmDifficulty.Core.lib" # Behind YOUMU.Difficulty.
$testObjects = "build/obj/MusicSelectViewTests/$Configuration"
New-Item -ItemType Directory -Path $testObjects -Force | Out-Null
& cl /nologo /analyze /W4 /utf-8 /std:c++20 /EHsc @runtime /DNOMINMAX /IClient /IYOUMU.Diagnostics /IDependencies/PhantomCore/Shared /IYOUMU.Text /IYOUMU.Modes /IYOUMU.Difficulty /IYOUMU.Chart /IYOUMU.Rhythm /IYOUMU.Assets/Public /IDependencies/PhantomCore/Engine/SDK Tests/Presentation/MusicSelectViewTests.cpp Tests/Presentation/SongSearchInputTests.cpp Tests/Presentation/PlayOptionsPanelTests.cpp @objects @libraries "Dependencies/PhantomCore/bin/x64/$Configuration/PhantomCore.lib" "/Fo$testObjects/" "/Febin/x64/$Configuration/MusicSelectViewTests.exe" /link /OPT:NOICF /OPT:NOREF "/LIBPATH:$env:FMOD_ROOT/api/core/lib/x64" "build/obj/YOUMU.Assets/x64/$Configuration/YOUMU.Assets.res" user32.lib gdi32.lib ole32.lib
if ($LASTEXITCODE -ne 0) { throw 'MusicSelect view test compilation failed.' }
& "./bin/x64/$Configuration/MusicSelectViewTests.exe"
if ($LASTEXITCODE -ne 0) { throw 'MusicSelect view tests failed.' }
