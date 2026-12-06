param([Parameter(Mandatory=$true)][string]$Source, [Parameter(Mandatory=$true)][string]$Output)
$ErrorActionPreference = 'Stop'
# Embed the authoritative English INI verbatim. Runtime parsing is shared with
# external files, and no generated copy is written unless its content changed.
$encoding = [Text.UTF8Encoding]::new($false, $true)
$text = [IO.File]::ReadAllText([IO.Path]::GetFullPath($Source), $encoding)
if ($text.Contains(')YOUMU_ENGLISH"')) { throw 'English INI contains the reserved C++ raw-string delimiter.' }
# MSVC takes at most about 16 KB in one string literal (C2026), so the INI is split at line ends into adjacent raw
# literals of at most $pieceBytes UTF-8 bytes each, which the compiler joins into one string. The joined string has its
# own limit (65,535 bytes); the INI must stay below it.
$pieceBytes = 8000
$pieces = [Collections.Generic.List[string]]::new()
$piece = [Text.StringBuilder]::new()
$bytes = 0
foreach ($line in [regex]::Split($text, '(?<=\n)')) {
    $size = $encoding.GetByteCount($line)
    if ($piece.Length -gt 0 -and $bytes + $size -gt $pieceBytes) {
        $pieces.Add($piece.ToString())
        $piece.Clear() | Out-Null
        $bytes = 0
    }
    $piece.Append($line) | Out-Null
    $bytes += $size
}
if ($piece.Length -gt 0 -or $pieces.Count -eq 0) { $pieces.Add($piece.ToString()) }
$literals = ($pieces | ForEach-Object { "R`"YOUMU_ENGLISH($_)YOUMU_ENGLISH`"" }) -join "`n    "
$header = "#pragma once`n#include <string_view>`ninline constexpr std::string_view EnglishDefaultIni = $literals;`n"
$destination = [IO.Path]::GetFullPath($Output)
[IO.Directory]::CreateDirectory([IO.Path]::GetDirectoryName($destination)) | Out-Null
# -cne: a case-only edit such as "BASE BPM" -> "Base BPM" is a change; -ne would ignore it.
if (-not [IO.File]::Exists($destination) -or [IO.File]::ReadAllText($destination) -cne $header) {
    [IO.File]::WriteAllText($destination, $header, $encoding)
}
