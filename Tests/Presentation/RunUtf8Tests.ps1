param([ValidateSet('Debug', 'Release')][string]$Configuration = 'Debug')
$ErrorActionPreference = 'Stop'
$runtime = if ($Configuration -eq 'Debug') { @('/MDd', '/D_DEBUG') } else { @('/MT', '/DNDEBUG') }
$objectDirectory = "build/obj/Utf8Tests/$Configuration"
New-Item -ItemType Directory -Path $objectDirectory -Force | Out-Null
# Header only: nothing from the game is linked.
& cl /nologo /utf-8 /std:c++20 /EHsc /W4 /analyze @runtime /DNOMINMAX /IYOUMU.Text Tests/Presentation/Utf8Tests.cpp "/Fo$objectDirectory/" "/Febin/x64/$Configuration/Utf8Tests.exe" /link user32.lib
if ($LASTEXITCODE -ne 0) { throw 'UTF-8 test build failed.' }
& "./bin/x64/$Configuration/Utf8Tests.exe"
if ($LASTEXITCODE -ne 0) { throw 'UTF-8 tests failed.' }
