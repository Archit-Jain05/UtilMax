# Makes the release files in dist\: UtilMax with its own two utilities, and each of those two by itself.
# Run .\build.ps1 first.
$ErrorActionPreference = 'Stop'
Set-Location $PSScriptRoot
foreach ($t in 'DockIt', 'ColourPicker', 'UtilMax') {
    $p = Start-Process "out\$t.exe" -ArgumentList '--selftest' -Wait -PassThru -WindowStyle Hidden
    if ($p.ExitCode) { throw "$t.exe fails its checks: not packaged" }
}
$v = (Get-Item out\UtilMax.exe).VersionInfo.FileVersion
New-Item -ItemType Directory -Force dist | Out-Null
Compress-Archive -Force -Path out\UtilMax.exe, out\DockIt.exe, out\ColourPicker.exe, out\app, README.md -DestinationPath "dist\UtilMax-$v.zip"
Compress-Archive -Force -Path out\DockIt.exe -DestinationPath "dist\DockIt-$v.zip"
Compress-Archive -Force -Path out\ColourPicker.exe -DestinationPath "dist\ColourPicker-$v.zip"
Get-ChildItem dist\*.zip | Select-Object Name, @{ n = 'MB'; e = { [math]::Round($_.Length / 1MB, 2) } } | Format-Table -AutoSize
