param(
    [ValidateSet('Debug','Release')][string]$Configuration = 'Debug',
    [string]$FmodRoot = $env:FMOD_ROOT
)
$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot 'ClientObjects.ps1')
if (!$FmodRoot) { throw 'Set FMOD_ROOT or pass -FmodRoot.' }
$runtime = if ($Configuration -eq 'Debug') { @('/MDd','/D_DEBUG') } else { @('/MT', '/DNDEBUG') }
$objects = Get-ClientObjects $Configuration @('Pch','GameplayAudioRouter', 'ContinuingMusic', 'SongPreviewController', 'GameplayAudioSession', 'ModePresentation', 'SkinSetSelection', 'SkinManifest')
$libraries = @('Modes','Rhythm','Chart','ClientLogic','Assets') | ForEach-Object { "bin/x64/$Configuration/YOUMU.$_.lib" }
$testObjects = "build/obj/GameplayAudioRetirementTests/$Configuration"
New-Item -ItemType Directory -Path $testObjects -Force | Out-Null
& cl /nologo /utf-8 /std:c++20 /EHsc /W4 /analyze @runtime /DNOMINMAX /IClient /IYOUMU.Diagnostics /IDependencies/PhantomCore/Shared /IYOUMU.Text /IYOUMU.Modes /IYOUMU.Difficulty /IYOUMU.Rhythm /IYOUMU.Chart /IYOUMU.Assets/Public /IDependencies/PhantomCore/Engine/SDK Tests/Presentation/GameplayAudioRetirementTests.cpp @objects @libraries "Dependencies/PhantomCore/bin/x64/$Configuration/PhantomCore.lib" "/Fo$testObjects/" "/Febin/x64/$Configuration/GameplayAudioRetirementTests.exe" /link /OPT:NOICF /OPT:NOREF "/LIBPATH:$FmodRoot/api/core/lib/x64" "build/obj/YOUMU.Assets/x64/$Configuration/YOUMU.Assets.res" user32.lib gdi32.lib ole32.lib mfplat.lib mfreadwrite.lib mfuuid.lib
if ($LASTEXITCODE -ne 0) { throw 'Gameplay audio retirement test build failed.' }
& "./bin/x64/$Configuration/GameplayAudioRetirementTests.exe"
if ($LASTEXITCODE -ne 0) { throw 'Gameplay audio retirement test failed.' }
