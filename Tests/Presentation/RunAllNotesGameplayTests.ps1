param(
    [ValidateSet('Debug', 'Release')][string]$Configuration = 'Debug',
    [string]$FmodRoot = $env:FMOD_ROOT,
    [string]$SongFilter = '',
    [switch]$Effects,
    [switch]$FullResult
)
$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot 'ClientObjects.ps1')
if (-not $FmodRoot) { throw 'Set FMOD_ROOT or pass -FmodRoot with the installed SDK path.' }
$runtime = if ($Configuration -eq 'Debug') { @('/MDd', '/D_DEBUG') } else { @('/MT', '/DNDEBUG') }
if ($Effects) { $runtime += '/DTEST_YME_EFFECTS' }
$units = @('Pch', 'GameplayPresenter', 'GameplayLayout', 'GameplayNoteView', 'NoteParts', 'TintedNoteLook', 'RollNoteLook', 'BuzzNoteLook', 'BalloonNoteLook', 'DengDengNoteLook', 'NoteLooks', 'GameplayNoteVisibility', 'ModePresentation',
    'GameplayFeedbackVisuals', 'GameplayInputView', 'GameplayHighlightView', 'GameplayGearView', 'GameplayJudgementView', 'GameplayProgressView', 'GameplayHpView', 'GameplayFailView', 'ScreenCut', 'GameplayStatisticsView', 'LaneKeyBeam', 'GameplayTexts',
    'TextCatalog', 'LanguageFile', 'SkinSetSelection', 'SkinManifest', 'SkinVisualComponent', 'GameplayAudioRouter', 'ContinuingMusic',
    'ResultViewFactory', 'TaikoResultView', 'TaikoResultGraphs', 'LineGraph', 'DrawnOnce', 'TaikoResultPanels', 'TaikoResultGraphView',
    'TaikoResultHero', 'TaikoResultRing', 'ExportProgressView', 'ResultTexts', 'UiTheme', 'UiKit')
$objects = Get-ClientObjects $Configuration $units
$libraries = @('Rhythm', 'Chart', 'Modes', 'Assets', 'ClientLogic') | ForEach-Object { "bin/x64/$Configuration/YOUMU.$_.lib" }
$objectDirectory = "build/obj/AllNotesGameplayTests/$Configuration"
New-Item -ItemType Directory -Path $objectDirectory -Force | Out-Null
& cl /nologo /utf-8 /std:c++20 /EHsc /W4 /analyze @runtime /DNOMINMAX /IClient /IYOUMU.Diagnostics /IDependencies/PhantomCore/Shared /IYOUMU.Text /IYOUMU.Rhythm /IYOUMU.Chart /IYOUMU.Modes /IYOUMU.Difficulty /IYOUMU.Editor /IYOUMU.Assets/Public /IDependencies/PhantomCore/Engine/SDK Tests/Presentation/AllNotesGameplayTests.cpp @objects @libraries "Dependencies/PhantomCore/bin/x64/$Configuration/PhantomCore.lib" "/Fo$objectDirectory/" "/Febin/x64/$Configuration/AllNotesGameplayTests.exe" /link /OPT:NOICF /OPT:NOREF "/LIBPATH:$FmodRoot/api/core/lib/x64" "build/obj/YOUMU.Assets/x64/$Configuration/YOUMU.Assets.res" user32.lib gdi32.lib ole32.lib mfplat.lib mfreadwrite.lib mfuuid.lib
if ($LASTEXITCODE -ne 0) { throw 'All-notes gameplay test build failed.' }
if ($FullResult) { & "./bin/x64/$Configuration/AllNotesGameplayTests.exe" $SongFilter --full-result }
elseif ($SongFilter) { & "./bin/x64/$Configuration/AllNotesGameplayTests.exe" $SongFilter }
else { & "./bin/x64/$Configuration/AllNotesGameplayTests.exe" }
if ($LASTEXITCODE -ne 0) { throw 'All-notes gameplay test failed.' }
