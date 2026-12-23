param(
    [Parameter(Mandatory=$true)][string]$Source,
    [Parameter(Mandatory=$true)][string]$Output
)
$ErrorActionPreference = 'Stop'
[xml]$identity = Get-Content -LiteralPath $Source -Raw -Encoding UTF8
# The property as the inside of a C++ string literal.
function Get-IdentityLiteral([string]$Property) {
    $value = [string]$identity.Project.PropertyGroup.$Property
    if ([string]::IsNullOrWhiteSpace($value) -or $value.Contains("`r") -or $value.Contains("`n")) {
        throw "$Property must be one nonempty line."
    }
    $value.Replace('\', '\\').Replace('"', '\"')
}
$name = Get-IdentityLiteral 'GameDisplayName'
$version = Get-IdentityLiteral 'GameVersion'
$header = "#pragma once`n`n// Generated from GameIdentity.props by GenerateGameIdentity.ps1.`ninline constexpr wchar_t GameName[] = L`"$name`";`ninline constexpr wchar_t GameVersion[] = L`"$version`";`n"
$destination = [IO.Path]::GetFullPath($Output)
if (-not [IO.File]::Exists($destination) -or [IO.File]::ReadAllText($destination) -cne $header) {
    [IO.File]::WriteAllText($destination, $header, [Text.UTF8Encoding]::new($false))
}
