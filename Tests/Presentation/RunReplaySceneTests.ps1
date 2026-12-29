param(
    [ValidateSet('Debug', 'Release')][string]$Configuration = 'Debug',
    [string]$FmodRoot = $env:FMOD_ROOT
)
$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot 'ClientObjects.ps1')
if (-not $FmodRoot) { throw 'Set FMOD_ROOT or pass -FmodRoot with the installed SDK path.' }
$runtime = if ($Configuration -eq 'Debug') { @('/MDd', '/D_DEBUG') } else { @('/MT', '/DNDEBUG') }
$units = @('Pch', 'TaikoResultHero', 'TaikoResultRing', 'ResultScene', 'RecordWriter', 'UiAlert', 'ResultViewFactory', 'TaikoResultView', 'TaikoResultGraphs', 'LineGraph', 'DrawnOnce', 'ResultTexts', 'UiTheme', 'UiKit',
    'TaikoResultPanels', 'TaikoResultGraphView',
    'RhythmTestScene', 'PlayPresentation', 'GameplayReplay', 'UiErrorLine', 'GameplayScreenFade', 'GameplayOffsetNotice', 'GameplaySkipButton', 'GameplayLoadingSettings', 'LoadingStartWait', 'OptionSettings', 'GameDataPaths', 'GameplaySessionController', 'GameplaySessionFactory', 'OsuChartReader', 'GameplayInput', 'KeyboardInputSource', 'ReplayInputSource', 'ReplayStage', 'ReplayControls', 'ReplayMarks', 'GameplayAudioSession', 'AudioDriftLog', 'ModePresentation',
    'GameplayState', 'GameplayPause', 'GameplayPauseMenu', 'GameplayPauseLayout', 'PauseTexts',
    'GameplayPresenter', 'PlayBackground', 'ScreenImageRead', 'GameplayLayout', 'GameplayNoteView', 'NoteParts', 'TintedNoteLook', 'RollNoteLook', 'BuzzNoteLook', 'BalloonNoteLook', 'DengDengNoteLook', 'NoteLooks', 'GameplayNoteVisibility', 'GameplayFeedbackVisuals', 'GameplayInputView', 'GameplayHighlightView', 'GameplayGearView',
    'GameplayJudgementView', 'GameplayProgressView', 'GameplayHpView', 'GameplayFailView', 'ScreenCut', 'GameplayStatisticsView', 'LaneKeyBeam', 'GameplayTexts', 'TextCatalog', 'LanguageFile', 'SkinSetSelection', 'SkinManifest', 'SkinVisualComponent', 'GameplayAudioRouter', 'ContinuingMusic',
    # The result screen makes videos.
    'ReplayExport', 'ScreenExport', 'ExportedPlay', 'ExportProgressView', 'OffscreenReplay', 'ExportNotice', 'ToastStack', 'FolderOpener')
$objects = Get-ClientObjects $Configuration $units
$libraries = @('Rhythm', 'Chart', 'Modes', 'ClientLogic', 'Assets') | ForEach-Object { "bin/x64/$Configuration/YOUMU.$_.lib" }
$objectDirectory = "build/obj/ReplaySceneTests/$Configuration"
New-Item -ItemType Directory -Path $objectDirectory -Force | Out-Null
& cl /nologo /utf-8 /std:c++20 /EHsc /W4 /analyze @runtime /DNOMINMAX /IClient /IYOUMU.Diagnostics /IDependencies/PhantomCore/Shared /IYOUMU.Text /IYOUMU.Rhythm /IYOUMU.Chart /IYOUMU.Modes /IYOUMU.Difficulty /IYOUMU.Assets/Public /IDependencies/PhantomCore/Engine/SDK Tests/Presentation/ReplaySceneTests.cpp @objects @libraries "Dependencies/PhantomCore/bin/x64/$Configuration/PhantomCore.lib" "/Fo$objectDirectory/" "/Febin/x64/$Configuration/ReplaySceneTests.exe" /link /OPT:NOICF /OPT:NOREF "/LIBPATH:$FmodRoot/api/core/lib/x64" "build/obj/YOUMU.Assets/x64/$Configuration/YOUMU.Assets.res" user32.lib shell32.lib gdi32.lib ole32.lib mfplat.lib mfreadwrite.lib mfuuid.lib
if ($LASTEXITCODE -ne 0) { throw 'Replay scene test build failed.' }
& "./bin/x64/$Configuration/ReplaySceneTests.exe"
if ($LASTEXITCODE -ne 0) { throw 'Replay scene test failed.' }
& "./bin/x64/$Configuration/ReplaySceneTests.exe" --osu
if ($LASTEXITCODE -ne 0) { throw 'Replay scene test on a .osu chart failed.' }
