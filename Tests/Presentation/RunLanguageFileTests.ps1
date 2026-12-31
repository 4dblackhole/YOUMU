param([ValidateSet('Debug','Release')][string]$Configuration='Debug')
$ErrorActionPreference='Stop'
. (Join-Path $PSScriptRoot 'ClientObjects.ps1')
# Every literal UI key must have an English default in the authoritative INI.
python Scripts/Verify/check_text_keys.py
if ($LASTEXITCODE -ne 0) { throw 'Missing English UI key.' }
$runtime = if ($Configuration -eq 'Debug') { @('/MDd','/D_DEBUG') } else { @('/MT', '/DNDEBUG') }
$units = @('Pch','TextCatalog','LanguageFile','LogoTexts','OptionTexts', 'ModePresentation','EditorTexts','TaikoEditorTexts',
    'MusicSelectTexts','GameplayTexts','PauseTexts','ResultTexts')
$objects = Get-ClientObjects $Configuration $units
$directory = "build/obj/LanguageFileTests/$Configuration"
New-Item -ItemType Directory -Force $directory | Out-Null
& cl /nologo /W4 /analyze /utf-8 /std:c++20 /EHsc @runtime /DNOMINMAX /IClient /IYOUMU.Diagnostics /IDependencies/PhantomCore/Shared /IYOUMU.Text /IDependencies/PhantomCore/Engine/SDK `
    Tests/Presentation/LanguageFileTests.cpp @objects "bin/x64/$Configuration/YOUMU.Assets.lib" `
    "Dependencies/PhantomCore/bin/x64/$Configuration/PhantomCore.lib" "/Fo$directory/" "/Febin/x64/$Configuration/LanguageFileTests.exe" `
    /link /OPT:NOICF /OPT:NOREF user32.lib gdi32.lib ole32.lib
if ($LASTEXITCODE -ne 0) { throw 'Language-file test build failed.' }
& "bin/x64/$Configuration/LanguageFileTests.exe"
if ($LASTEXITCODE -ne 0) { throw 'Language-file test failed.' }
