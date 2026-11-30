[CmdletBinding()]
param(
    [Parameter(Mandatory=$true)][string]$TreeDirectory,
    [string]$BuildDirectory,
    [ValidateSet('Debug','Release')][string]$Configuration = 'Debug',
    [uint32[]]$Seeds = @(1),
    [ValidateRange(1,600)][int]$TimeoutSeconds = 30,
    [string]$ReportDirectory
)
$ErrorActionPreference = 'Stop'
if (!$BuildDirectory) { $BuildDirectory = Join-Path $PSScriptRoot '..\build-x64' }
if (!$ReportDirectory) { $ReportDirectory = Join-Path $PSScriptRoot '..\reports-x64' }
$root = (Resolve-Path -LiteralPath $TreeDirectory).Path
$build = (Resolve-Path -LiteralPath $BuildDirectory).Path
$native = Join-Path $build "$Configuration\amphy-speedtree-test.exe"
$compat = Join-Path $build "$Configuration\amphy-speedtree-legacy-test.exe"
$lib = Join-Path $build "$Configuration\SpeedTreeRT.lib"
foreach ($path in @($native,$compat,$lib)) {
    if (!(Test-Path -LiteralPath $path -PathType Leaf)) { throw "Missing $path" }
}
if ($Seeds.Count -eq 0) { throw 'At least one seed is required.' }
$Seeds = @($Seeds | Sort-Object -Unique)
$files = @(Get-ChildItem -LiteralPath $root -Recurse -Filter '*.spt' -File | Sort-Object FullName)
if (!$files.Count) { throw 'No SPT assets found.' }
function Invoke-Probe([string]$Exe,[string]$Arguments) {
    $psi = New-Object System.Diagnostics.ProcessStartInfo
    $psi.FileName = $Exe
    $psi.Arguments = $Arguments
    $psi.UseShellExecute = $false
    $psi.CreateNoWindow = $true
    $psi.RedirectStandardOutput = $true
    $psi.RedirectStandardError = $true
    $p = [System.Diagnostics.Process]::Start($psi)
    try {
        $stdout = $p.StandardOutput.ReadToEndAsync()
        $stderr = $p.StandardError.ReadToEndAsync()
        $timeout = !$p.WaitForExit($TimeoutSeconds * 1000)
        if ($timeout) { $p.Kill(); $p.WaitForExit() }
        [PSCustomObject]@{ ExitCode = $p.ExitCode; TimedOut = $timeout; Output = ($stdout.GetAwaiter().GetResult() + $stderr.GetAwaiter().GetResult()).Trim() }
    } finally { $p.Dispose() }
}
$spline = Invoke-Probe $native '--spline'
if ($spline.TimedOut -or $spline.ExitCode -ne 0 -or $spline.Output -notmatch 'SPLINE PASS') {
    throw "Spline regression failed: $($spline.Output)"
}
New-Item -ItemType Directory -Path $ReportDirectory -Force | Out-Null
$report = Join-Path $ReportDirectory ("spt-{0}-{1}" -f $Configuration,([Guid]::NewGuid().ToString('N')))
New-Item -ItemType Directory -Path $report | Out-Null
$rows = @(
    foreach ($f in $files) {
        $sha = (Get-FileHash -LiteralPath $f.FullName -Algorithm SHA256).Hash
        foreach ($seed in $Seeds) {
            foreach ($probe in @('Native','Legacy')) {
                $exe = if ($probe -eq 'Native') { $native } else { $compat }
                $r = Invoke-Probe $exe ('"{0}" {1}' -f $f.FullName,$seed)
                $marker = if ($probe -eq 'Native') { 'COMPUTE OK' } else { 'LEGACY GEOMETRY PASS' }
                $ok = !$r.TimedOut -and $r.ExitCode -eq 0 -and $r.Output.Contains($marker)
                $status = if ($ok) { 'PASS' } else { 'FAIL' }
                Write-Host "[$status] $probe seed=$seed $($f.Name)" -ForegroundColor $(if ($ok) {'Green'} else {'Red'})
                [PSCustomObject]@{ Path=$f.FullName; File=$f.Name; SHA256=$sha; Seed=$seed; Probe=$probe; ExitCode=$r.ExitCode; Timeout=$r.TimedOut; Status=$status; Output=$r.Output }
            }
        }
    }
)
$rows | Export-Csv -LiteralPath (Join-Path $report 'corpus.csv') -NoTypeInformation -Encoding UTF8
$bad = @($rows | Where-Object Status -ne 'PASS')
$names = @($files | ForEach-Object Name)
$missingFerns = @(@('n2_cinnamonfern_rt_01.spt','n2_cinnamonfern_rt_02.spt','n2_cinnamonfern_rt_03.spt') | Where-Object { $names -notcontains $_ }).Count
$summary = [ordered]@{
    schema = 1; configuration = $Configuration; treeDirectory = $root; fileCount = $files.Count
    seeds = @($Seeds); total = $rows.Count; failed = $bad.Count; missingCinnamonfern = $missingFerns
    librarySHA256 = (Get-FileHash -LiteralPath $lib -Algorithm SHA256).Hash
    nativeSHA256 = (Get-FileHash -LiteralPath $native -Algorithm SHA256).Hash
    legacySHA256 = (Get-FileHash -LiteralPath $compat -Algorithm SHA256).Hash
    headerSHA256 = (Get-FileHash -LiteralPath (Join-Path $build 'legacy\include\SpeedTreeRT.h') -Algorithm SHA256).Hash
    nativeHeaderSHA256 = (Get-FileHash -LiteralPath (Join-Path $build 'legacy\include\SpeedTree41Native.h') -Algorithm SHA256).Hash
    passed = ($bad.Count -eq 0 -and $missingFerns -eq 0)
}
$summary | ConvertTo-Json -Depth 5 | Set-Content -LiteralPath (Join-Path $report 'summary.json') -Encoding UTF8
Write-Host "Report: $report"
$bad | Select-Object File,Seed,Probe,ExitCode,Timeout | Format-Table -AutoSize
if (!$summary.passed) { throw 'Corpus acceptance failed; do not activate the new SDK in WorldEditor.' }
Write-Host '[PASS] Native and legacy compatibility probes including all three ferns.' -ForegroundColor Green
