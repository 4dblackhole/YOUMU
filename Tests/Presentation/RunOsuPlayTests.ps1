param([ValidateSet('Debug','Release')][string]$Configuration = 'Debug', [string]$Folder, [int]$DifficultyEvery)
# Opens .osu charts the way the game does, with its real reader. -Folder also runs every taiko .osu under a folder (an osu! Songs
# folder; it is only read) and -DifficultyEvery N measures the difficulty of every Nth file too (seconds for a long chart).
$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot 'ClientObjects.ps1')
$runtime = if ($Configuration -eq 'Debug') { @('/MDd','/D_DEBUG') } else { @('/MT', '/DNDEBUG') }
$objects = Get-ClientObjects $Configuration @('Pch','OsuChartReader','OsuListReader')
$libraries = @('Difficulty','Modes','Chart','Rhythm','ClientLogic') | ForEach-Object { "bin/x64/$Configuration/YOUMU.$_.lib" }
$libraries += "Dependencies/RhythmDifficulty/bin/x64/$Configuration/RhythmDifficulty.Core.lib" # Behind YOUMU.Difficulty.
$testObjects = "build/obj/OsuPlayTests/$Configuration"
New-Item -ItemType Directory -Force $testObjects | Out-Null
& cl /nologo /analyze /W4 /utf-8 /std:c++20 /EHsc @runtime /DNOMINMAX /IClient /IYOUMU.Diagnostics /IDependencies/PhantomCore/Shared /IYOUMU.Text /IYOUMU.Chart /IYOUMU.Modes /IYOUMU.Difficulty /IYOUMU.Rhythm /IDependencies/PhantomCore/Engine/SDK Tests/Presentation/OsuPlayTests.cpp @objects @libraries "Dependencies/PhantomCore/bin/x64/$Configuration/PhantomCore.lib" "/Fo$testObjects/" "/Febin/x64/$Configuration/OsuPlayTests.exe" /link /OPT:NOICF /OPT:NOREF "/LIBPATH:$env:FMOD_ROOT/api/core/lib/x64" user32.lib
if ($LASTEXITCODE -ne 0) { throw 'Osu play tests failed to compile.' }
$arguments = @()
if ($Folder) { $arguments += @('--folder', $Folder) }
if ($DifficultyEvery -gt 0) { $arguments += @('--difficulty', $DifficultyEvery) }
& "./bin/x64/$Configuration/OsuPlayTests.exe" @arguments
if ($LASTEXITCODE -ne 0) { throw 'Osu play tests failed.' }
