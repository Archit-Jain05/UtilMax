# Makes the release files in dist\ from out\ (run .\build.ps1 first):
#   UtilMax-Setup-<v>.exe   UtilMax with DockIt, the colour picker, taskbar auto-hide and Zones
#   DockIt-Setup-<v>.exe    the dock by itself
#   and the same as zips, for anyone who'd rather not install: UtilMax, DockIt, ColourPicker
# Needs Inno Setup 6 (winget install JRSoftware.InnoSetup).
$ErrorActionPreference = 'Stop'
Set-Location $PSScriptRoot
$v = (Get-Content VERSION -TotalCount 1).Trim()
foreach ($t in 'DockIt', 'ColourPicker', 'TaskbarAutohide', 'Zones', 'UtilMax') {
    if ((Get-Item "out\$t.exe").VersionInfo.FileVersion -ne $v) { throw "out\$t.exe isn't version ${v}: run .\build.ps1" }
    $p = Start-Process "out\$t.exe" -ArgumentList '--selftest' -Wait -PassThru -WindowStyle Hidden
    if ($p.ExitCode) { throw "$t.exe fails its checks: not packaged" }
}
$iscc = @("$env:LOCALAPPDATA\Programs\Inno Setup 6\ISCC.exe", "${env:ProgramFiles(x86)}\Inno Setup 6\ISCC.exe", "$env:ProgramFiles\Inno Setup 6\ISCC.exe") |
    Where-Object { Test-Path $_ } | Select-Object -First 1
if (-not $iscc) { throw 'Inno Setup 6 not found (winget install JRSoftware.InnoSetup)' }
New-Item -ItemType Directory -Force dist | Out-Null
$jobs = foreach ($s in 'UtilMax', 'DockIt') {
    Start-ThreadJob -ScriptBlock { $o = & $using:iscc /Q "/DAppVersion=$using:v" "$using:PSScriptRoot\installer\$using:s.iss" 2>&1; if ($LASTEXITCODE) { throw "$using:s.iss: $($o | Out-String)" } }
}
$jobs += Start-ThreadJob -ScriptBlock {
    Set-Location $using:PSScriptRoot
    Compress-Archive -Force -Path out\UtilMax.exe, out\DockIt.exe, out\DockItSettings, out\ColourPicker.exe, out\TaskbarAutohide.exe, out\Zones.exe, out\app, README.md -DestinationPath "dist\UtilMax-$using:v.zip"
    Compress-Archive -Force -Path out\DockIt.exe, out\DockItSettings -DestinationPath "dist\DockIt-$using:v.zip"
    Compress-Archive -Force -Path out\ColourPicker.exe -DestinationPath "dist\ColourPicker-$using:v.zip"
}
$jobs | Receive-Job -Wait -AutoRemoveJob
Get-ChildItem dist\*$v* | Select-Object Name, @{ n = 'MB'; e = { [math]::Round($_.Length / 1MB, 2) } } | Format-Table -AutoSize
