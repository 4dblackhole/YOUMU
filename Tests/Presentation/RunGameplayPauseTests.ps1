param(
    [ValidateSet('Debug', 'Release')][string]$Configuration = 'Debug',
    [string]$FmodRoot = $env:FMOD_ROOT
)
$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot 'ClientObjects.ps1')
if (-not $FmodRoot) { throw 'Set FMOD_ROOT or pass -FmodRoot.' }
$runtime = if ($Configuration -eq 'Debug') { @('/MDd', '/D_DEBUG') } else { @('/MT', '/DNDEBUG') }
$units = @('Pch', 'GameplaySessionController', 'GameplaySessionFactory', 'OsuChartReader', 'GameplayInput', 'KeyboardInputSource', 'ReplayInputSource', 'ReplayStage', 'ReplayControls', 'ReplayMarks', 'UiKit', 'UiTheme', 'GameplayAudioSession', 'AudioDriftLog', 'ModePresentation',
    'GameplayState', 'GameplayPause', 'GameplayPauseMenu', 'GameplayPauseLayout', 'PauseTexts', 'GameplayAudioRouter', 'ContinuingMusic', 'TextCatalog', 'LanguageFile', 'SkinSetSelection', 'SkinManifest', 'SkinVisualComponent',
    'RhythmTestScene', 'PlayPresentation', 'UiErrorLine', 'GameplayScreenFade', 'GameplayOffsetNotice', 'GameplaySkipButton', 'GameplayLoadingSettings', 'LoadingStartWait', 'OptionSettings', 'GameDataPaths', 'GameplayPresenter', 'PlayBackground', 'ScreenImageRead', 'GameplayLayout', 'GameplayNoteView', 'NoteParts', 'TintedNoteLook', 'RollNoteLook', 'BuzzNoteLook', 'BalloonNoteLook', 'DengDengNoteLook', 'NoteLooks', 'GameplayNoteVisibility', 'GameplayFeedbackVisuals',
    'GameplayInputView', 'GameplayHighlightView', 'GameplayGearView', 'GameplayJudgementView', 'GameplayProgressView', 'GameplayHpView', 'GameplayFailView', 'ScreenCut', 'GameplayStatisticsView', 'LaneKeyBeam', 'GameplayTexts')
$objects = Get-ClientObjects $Configuration $units
$libraries = @('Rhythm', 'Chart', 'Modes', 'Assets', 'ClientLogic') | ForEach-Object { "bin/x64/$Configuration/YOUMU.$_.lib" }
$objectDirectory = "build/obj/GameplayPauseTests/$Configuration"
New-Item -ItemType Directory -Path $objectDirectory -Force | Out-Null
& cl /nologo /utf-8 /std:c++20 /EHsc /W4 /analyze @runtime /DNOMINMAX /IClient /IYOUMU.Diagnostics /IDependencies/PhantomCore/Shared /IYOUMU.Text /IYOUMU.Rhythm /IYOUMU.Chart /IYOUMU.Modes /IYOUMU.Difficulty /IYOUMU.Assets/Public /IDependencies/PhantomCore/Engine/SDK Tests/Presentation/GameplayPauseTests.cpp @objects @libraries "Dependencies/PhantomCore/bin/x64/$Configuration/PhantomCore.lib" "/Fo$objectDirectory/" "/Febin/x64/$Configuration/GameplayPauseTests.exe" /link /OPT:NOICF /OPT:NOREF "/LIBPATH:$FmodRoot/api/core/lib/x64" "build/obj/YOUMU.Assets/x64/$Configuration/YOUMU.Assets.res" user32.lib gdi32.lib ole32.lib mfplat.lib mfreadwrite.lib mfuuid.lib
if ($LASTEXITCODE -ne 0) { throw 'Pause test build failed.' }
& "./bin/x64/$Configuration/GameplayPauseTests.exe"
if ($LASTEXITCODE -ne 0) { throw 'Pause test failed.' }
& "./bin/x64/$Configuration/GameplayPauseTests.exe" --cold-start
if ($LASTEXITCODE -ne 0) { throw 'Cold-start input test failed.' }

& "./bin/x64/$Configuration/GameplayPauseTests.exe" --cold-start-options
if ($LASTEXITCODE -ne 0) { throw 'Accelerated cold-start pitch test failed.' }

& "./bin/x64/$Configuration/GameplayPauseTests.exe" --broken-skin-image
if ($LASTEXITCODE -ne 0) { throw 'Broken skin image loading test failed.' }

& "./bin/x64/$Configuration/GameplayPauseTests.exe" --broken-skin-read
if ($LASTEXITCODE -ne 0) { throw 'Skin image read failure loading test failed.' }

& "./bin/x64/$Configuration/GameplayPauseTests.exe" --broken-chart-background
if ($LASTEXITCODE -ne 0) { throw 'Broken chart background loading test failed.' }

& "./bin/x64/$Configuration/GameplayPauseTests.exe" --broken-music
if ($LASTEXITCODE -ne 0) { throw 'Unreadable music warning test failed.' }

& "./bin/x64/$Configuration/GameplayPauseTests.exe" --skip-scene
if ($LASTEXITCODE -ne 0) { throw 'SKIP scene test failed.' }

& "./bin/x64/$Configuration/GameplayPauseTests.exe" --fail-scene
if ($LASTEXITCODE -ne 0) { throw 'Failure scene test failed.' }

& "./bin/x64/$Configuration/GameplayPauseTests.exe" --rest-skip-scene
if ($LASTEXITCODE -ne 0) { throw 'Rest SKIP scene test failed.' }

& "./bin/x64/$Configuration/GameplayPauseTests.exe" --loading-escape
if ($LASTEXITCODE -ne 0) { throw 'Loading screen Esc test failed.' }

& "./bin/x64/$Configuration/GameplayPauseTests.exe" --broken-chart
if ($LASTEXITCODE -ne 0) { throw 'Broken chart loading test failed.' }

& "./bin/x64/$Configuration/GameplayPauseTests.exe" --window-size
if ($LASTEXITCODE -ne 0) { throw 'Window size test failed.' }

& "./bin/x64/$Configuration/GameplayPauseTests.exe" --play-background
if ($LASTEXITCODE -ne 0) { throw 'Play background screen step test failed.' }
