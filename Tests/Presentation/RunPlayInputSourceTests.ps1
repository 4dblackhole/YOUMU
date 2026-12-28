param([ValidateSet('Debug', 'Release')][string]$Configuration = 'Debug')
$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot 'ClientObjects.ps1')
$runtime = if ($Configuration -eq 'Debug') { @('/MDd', '/D_DEBUG') } else { @('/MT', '/DNDEBUG') }
$objects = Get-ClientObjects $Configuration @('Pch', 'KeyboardInputSource')
$libraries = @('Rhythm', 'Chart', 'Modes') | ForEach-Object { "bin/x64/$Configuration/YOUMU.$_.lib" }
$directory = "build/obj/PlayInputSourceTests/$Configuration"
New-Item -ItemType Directory -Force $directory | Out-Null
& cl /nologo /W4 /analyze /utf-8 /std:c++20 /EHsc @runtime /DNOMINMAX /IClient /IYOUMU.Diagnostics /IDependencies/PhantomCore/Shared /IYOUMU.Text /IYOUMU.Rhythm /IYOUMU.Chart /IYOUMU.Modes /IYOUMU.Difficulty `
    /IDependencies/PhantomCore/Engine/SDK Tests/Presentation/PlayInputSourceTests.cpp @objects @libraries `
    "Dependencies/PhantomCore/bin/x64/$Configuration/PhantomCore.lib" "/Fo$directory/" `
    "/Febin/x64/$Configuration/PlayInputSourceTests.exe" /link /OPT:NOICF /OPT:NOREF `
    "/LIBPATH:$env:FMOD_ROOT/api/core/lib/x64" user32.lib gdi32.lib ole32.lib bcrypt.lib
if ($LASTEXITCODE -ne 0) { throw 'Play input source test build failed.' }
& "bin/x64/$Configuration/PlayInputSourceTests.exe"
if ($LASTEXITCODE -ne 0) { throw 'Play input source test failed.' }
