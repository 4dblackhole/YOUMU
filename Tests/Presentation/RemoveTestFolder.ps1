# Deletes a test's own folder under build/. Windows can hold an exe for a moment after it ended, so the folder is tried
# again for a few seconds; a folder that stays is an error.
param([Parameter(Mandatory = $true)][string]$Path)
$ErrorActionPreference = 'Stop'
$attempts = 10
for ($attempt = 1; $attempt -le $attempts; ++$attempt) {
    try { Remove-Item -LiteralPath $Path -Recurse -Force; return }
    catch { if ($attempt -eq $attempts) { throw }; Start-Sleep -Milliseconds 500 }
}
