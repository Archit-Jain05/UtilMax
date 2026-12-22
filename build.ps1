# Builds everything into out\: UtilMax.exe, DockIt.exe, ColourPicker.exe and app\UtilMaxSettings.exe.
#   .\build.ps1            all of it, side by side
#   .\build.ps1 dockit     one part: host, dockit, picker or settings
# Needs TDM-GCC (g++, windres) and the .NET 10 SDK. Close a program before building it: Windows locks running files.
param([string[]]$Parts = @('host', 'dockit', 'picker', 'settings'))
$ErrorActionPreference = 'Stop'
Set-Location $PSScriptRoot
$version = (Get-Content VERSION -TotalCount 1).Trim()   # the one place the version is set
New-Item -ItemType Directory -Force out, obj | Out-Null

$native = @{
    host   = @{ src = 'host\utilmax.cpp'; exe = 'UtilMax'; ico = 'utilmax'; about = 'UtilMax'; libs = '-lole32 -lshell32 -ladvapi32 -luser32 -lversion' }
    dockit = @{ src = 'dockit\dockit.cpp'; exe = 'DockIt'; ico = 'dockit'; about = 'DockIt'; libs = '-lole32 -loleaut32 -luuid -ldwmapi -lgdiplus -lgdi32 -lshell32 -ladvapi32 -luser32 -lcomdlg32' }
    picker = @{ src = 'picker\picker.cpp'; exe = 'ColourPicker'; ico = 'picker'; about = 'Colour picker'; libs = '-lgdiplus -lgdi32 -lshell32 -ladvapi32 -luser32' }
}

$jobs = foreach ($p in $Parts) {
    if ($p -eq 'settings') {
        Start-ThreadJob -Name settings -ScriptBlock {
            Set-Location $using:PSScriptRoot
            $o = dotnet publish settings -c Release -r win-x64 --self-contained false -o out\app -nologo -v q -p:Version=$using:version 2>&1
            if ($LASTEXITCODE) { throw "settings: $($o | Out-String)" }
        }
        continue
    }
    $n = $native[$p]; if (-not $n) { throw "No part called '$p'" }
    Start-ThreadJob -Name $p -ScriptBlock {
        Set-Location $using:PSScriptRoot
        $n = $using:n; $v = $using:version; $c = $v.Replace('.', ',') + ',0'
        # icon and version number, for Explorer and for UtilMax's window
        @"
1 ICON "../icons/$($n.ico).ico"
1 VERSIONINFO
FILEVERSION $c
PRODUCTVERSION $c
FILEOS 0x40004
FILETYPE 0x1
BEGIN
  BLOCK "StringFileInfo" BEGIN BLOCK "040904b0" BEGIN
    VALUE "FileDescription", "$($n.about)"
    VALUE "ProductName", "$($n.about)"
    VALUE "FileVersion", "$v"
    VALUE "ProductVersion", "$v"
  END END
  BLOCK "VarFileInfo" BEGIN VALUE "Translation", 0x409, 1200 END
END
"@ | Set-Content "obj\$($n.exe).rc" -Encoding ascii
        # windres calls the preprocessor by its full path, which breaks on a space in it: name it bare
        $o = windres --preprocessor=gcc --preprocessor-arg=-E --preprocessor-arg=-xc --preprocessor-arg=-DRC_INVOKED "obj\$($n.exe).rc" -O coff -o "obj\$($n.exe).o" 2>&1
        if ($LASTEXITCODE) { throw "$($n.exe): $($o | Out-String)" }
        $o = g++ -O2 -std=c++17 -municode -mwindows -static -s -Wall -Wno-misleading-indentation -Wno-unused-function -Wno-missing-field-initializers $n.src "obj\$($n.exe).o" -o "out\$($n.exe).exe" @($n.libs.Split(' ')) 2>&1
        if ($LASTEXITCODE) { throw "$($n.exe): $($o | Out-String)" }
        if ($o) { $o | Out-String }
    }
}
$bad = $false
foreach ($j in $jobs) { try { Receive-Job $j -Wait -ErrorAction Stop } catch { $bad = $true; Write-Host $_ -ForegroundColor Red }; Remove-Job $j }
if ($bad) { Write-Host 'BUILD FAILED' -ForegroundColor Red; exit 1 }
Get-ChildItem out\*.exe, out\app\UtilMaxSettings.exe -ErrorAction SilentlyContinue | Select-Object Name, Length, LastWriteTime | Format-Table -AutoSize
