[CmdletBinding()]
param([Parameter(Mandatory=$true)][string]$AC)
$ErrorActionPreference='Stop'
$AC=(Resolve-Path -LiteralPath $AC).Path
if ((Split-Path -Leaf $AC) -ne 'AC_work-editor-test') { throw 'Only AC_work-editor-test is supported.' }
if (Get-Process -Name 'WorldEditor_Debug_x64' -ErrorAction SilentlyContinue) { throw 'Close WorldEditor.' }
$overlay=Join-Path $AC 'amphy-speedtree41-overlay'
$manifest=@(Get-Content -LiteralPath (Join-Path $overlay 'restore.json') -Raw | ConvertFrom-Json)
foreach ($item in $manifest) {
    if (!$item.path.StartsWith($AC+'\',[StringComparison]::OrdinalIgnoreCase) -or
        !$item.backup.StartsWith($overlay+'\',[StringComparison]::OrdinalIgnoreCase)) { throw 'Invalid backup path.' }
    if ((Get-FileHash -LiteralPath $item.path -Algorithm SHA256).Hash -ne $item.patchedSHA256) {
        throw "File modified after staging; reconcile manually: $($item.path)"
    }
    if (!(Test-Path -LiteralPath $item.backup -PathType Leaf)) { throw "Missing $($item.backup)" }
}
foreach ($item in $manifest) { Copy-Item -LiteralPath $item.backup -Destination $item.path -Force }
$archive=Join-Path $AC ('amphy-speedtree41-restored-'+[Guid]::NewGuid().ToString('N'))
Move-Item -LiteralPath $overlay -Destination $archive
Write-Host "Original files restored; backup archive: $archive. Rebuild before starting WorldEditor."
