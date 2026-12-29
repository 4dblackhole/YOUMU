param(
    [ValidateSet('Debug', 'Release')][string]$Configuration = 'Debug',
    [string]$FmodRoot = $env:FMOD_ROOT
)
$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot 'ClientObjects.ps1')
if (-not $FmodRoot) { throw 'Set FMOD_ROOT or pass -FmodRoot with the installed SDK path.' }
$runtime = if ($Configuration -eq 'Debug') { @('/MDd', '/D_DEBUG') } else { @('/MT', '/DNDEBUG') }
$units = @('Pch', 'GameplayPresenter', 'PlayBackground', 'ScreenImageRead', 'GameplayLayout', 'GameplayNoteView', 'NoteParts', 'TintedNoteLook', 'RollNoteLook', 'BuzzNoteLook', 'BalloonNoteLook', 'DengDengNoteLook', 'NoteLooks', 'GameplayNoteVisibility',
    'GameplayFeedbackVisuals', 'GameplayInputView', 'GameplayHighlightView', 'GameplayGearView', 'UiErrorLine', 'GameplayJudgementView', 'GameplayProgressView', 'GameplayHpView', 'GameplayFailView', 'ScreenCut', 'GameplayStatisticsView', 'LaneKeyBeam',
    'GameplayTexts', 'TextCatalog', 'LanguageFile', 'SkinSetSelection', 'SkinManifest', 'SkinVisualComponent', 'ModePresentation')
$objects = Get-ClientObjects $Configuration $units
$libraries = @('Rhythm', 'Chart', 'Modes', 'Assets', 'ClientLogic') | ForEach-Object { "bin/x64/$Configuration/YOUMU.$_.lib" }
$objectDirectory = "build/obj/GameplayJudgementTests/$Configuration"
New-Item -ItemType Directory -Path $objectDirectory -Force | Out-Null
& cl /nologo /utf-8 /std:c++20 /EHsc /W4 /analyze @runtime /DNOMINMAX /IClient /IYOUMU.Diagnostics /IDependencies/PhantomCore/Shared /IYOUMU.Text /IYOUMU.Rhythm /IYOUMU.Chart /IYOUMU.Modes /IYOUMU.Difficulty /IYOUMU.Assets/Public /IDependencies/PhantomCore/Engine/SDK Tests/Presentation/GameplayJudgementTests.cpp @objects @libraries "Dependencies/PhantomCore/bin/x64/$Configuration/PhantomCore.lib" "/Fo$objectDirectory/" "/Febin/x64/$Configuration/GameplayJudgementTests.exe" /link /OPT:NOICF /OPT:NOREF "/LIBPATH:$FmodRoot/api/core/lib/x64" "build/obj/YOUMU.Assets/x64/$Configuration/YOUMU.Assets.res" user32.lib gdi32.lib ole32.lib mfplat.lib mfreadwrite.lib mfuuid.lib
if ($LASTEXITCODE -ne 0) { throw 'Gameplay judgement test build failed.' }
& "./bin/x64/$Configuration/GameplayJudgementTests.exe"
if ($LASTEXITCODE -ne 0) { throw 'Gameplay judgement test failed.' }
# The lane key beam's own regression (fade, grade colours, POOR, layout, clip and node reuse) links only its unit.
$beamObjects = Get-ClientObjects $Configuration @('Pch', 'LaneKeyBeam')
$beamDirectory = "build/obj/LaneKeyBeamTests/$Configuration"
New-Item -ItemType Directory -Path $beamDirectory -Force | Out-Null
& cl /nologo /utf-8 /std:c++20 /EHsc /W4 /analyze @runtime /DNOMINMAX /IClient /IYOUMU.Diagnostics /IDependencies/PhantomCore/Shared /IYOUMU.Text /IYOUMU.Rhythm /IYOUMU.Chart /IYOUMU.Modes /IYOUMU.Difficulty /IYOUMU.Assets/Public /IDependencies/PhantomCore/Engine/SDK Tests/Presentation/LaneKeyBeamTests.cpp @beamObjects @libraries "Dependencies/PhantomCore/bin/x64/$Configuration/PhantomCore.lib" "/Fo$beamDirectory/" "/Febin/x64/$Configuration/LaneKeyBeamTests.exe" /link /OPT:NOICF /OPT:NOREF "/LIBPATH:$FmodRoot/api/core/lib/x64" user32.lib gdi32.lib ole32.lib
if ($LASTEXITCODE -ne 0) { throw 'Lane key beam test build failed.' }
& "./bin/x64/$Configuration/LaneKeyBeamTests.exe"
if ($LASTEXITCODE -ne 0) { throw 'Lane key beam test failed.' }
