param([ValidateSet('Debug', 'Release')][string]$configuration = 'Debug', [string]$SongFilter = '')
$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot 'ClientObjects.ps1')
$runtime = if ($configuration -eq 'Debug') { @('/MDd', '/D_DEBUG') } else { @('/MT', '/DNDEBUG') }
[xml]$clientProject = Get-Content Client/YOUMU.Client.vcxproj
$editorUnits = @($clientProject.Project.ItemGroup.ClCompile | Where-Object { $_.Include -match '^(EditorScene\\|Texts\\EditorScene\\)' } | ForEach-Object { [IO.Path]::GetFileNameWithoutExtension($_.Include) })
$testObjectDirectory = "build/obj/EditorPresentationTests/$configuration"
New-Item -ItemType Directory -Path $testObjectDirectory -Force | Out-Null
$objects = Get-ClientObjects $configuration ($editorUnits + @('Pch', 'UiAlert', 'UiModal', 'UiListDialog', 'UiKit', 'UiTheme', 'TextCatalog', 'LanguageFile', 'SkinSetSelection', 'SkinManifest', 'SkinVisualComponent', 'SongPreviewController', 'ContinuingMusic', 'ModePresentation',
    # Preview shows the play screen's gear and BG.
    'GameplayGearView', 'GameplayNoteView', 'GameplayNoteVisibility', 'GameplayHighlightView', 'GameplayInputView',
    'GameplayStatisticsView', 'LaneKeyBeam', 'PlayBackground', 'ScreenImageRead', 'NoteParts', 'NoteLooks', 'TintedNoteLook',
    'RollNoteLook', 'BuzzNoteLook', 'BalloonNoteLook', 'DengDengNoteLook',
    # The editor saves Preview's switch in Option.ini.
    'OptionSettings'))
$libraries = @('Rhythm', 'Chart', 'Modes', 'Editor', 'Assets', 'ClientLogic') | ForEach-Object { "bin/x64/$configuration/YOUMU.$_.lib" }
$taskFmodRoot = if ($env:FMOD_ROOT) { $env:FMOD_ROOT } else { 'C:/Program Files (x86)/FMOD SoundSystem/FMOD Studio API Windows' }
& cl /nologo /analyze /FC /utf-8 /std:c++20 /EHsc @runtime /DNOMINMAX /IClient /IYOUMU.Diagnostics /IDependencies/PhantomCore/Shared /IYOUMU.Text /IYOUMU.Rhythm /IYOUMU.Chart /IYOUMU.Modes /IYOUMU.Difficulty /IYOUMU.Editor /IYOUMU.Assets/Public /IDependencies/PhantomCore/Engine/SDK Tests/Presentation/EditorAudioViewTests.cpp Tests/Presentation/EditorAudioAnalysisIntegrationTests.cpp Tests/Presentation/EditorModeTests.cpp Tests/Presentation/EditorFoundationTests.cpp Tests/Presentation/EditorListTests.cpp Tests/Presentation/EditorSavedBandTests.cpp Tests/Presentation/EditorEditStressTests.cpp Tests/Presentation/EditorReloadTests.cpp Tests/Presentation/EditorBackgroundDragTests.cpp Tests/Presentation/EditorMenuTests.cpp Tests/Presentation/EditorPlaybackTests.cpp Tests/Presentation/EditorMetronomeTests.cpp @objects @libraries "Dependencies/PhantomCore/bin/x64/$configuration/PhantomCore.lib" "/Fo$testObjectDirectory/" "/Febin/x64/$configuration/EditorAudioViewTests.exe" /link /OPT:NOICF /OPT:NOREF "/LIBPATH:$taskFmodRoot/api/core/lib/x64" "build/obj/YOUMU.Assets/x64/$configuration/YOUMU.Assets.res" user32.lib gdi32.lib ole32.lib shell32.lib mfplat.lib mfreadwrite.lib mfuuid.lib
if ($LASTEXITCODE -ne 0) { throw 'Editor audio view test build failed' }
# Entering the editor without a supported mode or a document ends the process through FailContract: exit code 3 and one
# report line on stderr.
$contractCases = @(
    @{ Name = 'editor-unsupported-mode'; Text = 'The editor requires a supported mode.' },
    @{ Name = 'editor-no-document'; Text = 'The editor requires a chart its mode opened or a new difficulty.' })
foreach ($case in $contractCases) {
    $reportFile = Join-Path $testObjectDirectory "contract-$($case.Name).txt"
    $process = Start-Process -FilePath "./bin/x64/$configuration/EditorAudioViewTests.exe" -ArgumentList "--contract-test=$($case.Name)" `
        -WindowStyle Hidden -Wait -PassThru -RedirectStandardError $reportFile
    if ($process.ExitCode -ne 3) { throw "$($case.Name): exit code $($process.ExitCode), expected 3." }
    $report = Get-Content -LiteralPath $reportFile -Raw
    if ($report -notmatch ('contract failed: ' + [regex]::Escape($case.Text) + ' at ')) {
        throw "$($case.Name): no contract report line: $report"
    }
}
if ($SongFilter) { & "./bin/x64/$configuration/EditorAudioViewTests.exe" $SongFilter }
else { & "./bin/x64/$configuration/EditorAudioViewTests.exe" }
if ($LASTEXITCODE -ne 0) { throw 'Editor audio view tests failed' }
