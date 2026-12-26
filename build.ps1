# Builds everything into out\: UtilMax.exe, DockIt.exe, ColourPicker.exe, TaskbarAutohide.exe, Zones.exe and app\UtilMaxSettings.exe.
#   .\build.ps1            all of it, side by side
#   .\build.ps1 dockit     one part: host, dockit, picker, taskbar, zones, settings or docksettings (several: dockit,picker)
# Needs TDM-GCC (g++, windres), the .NET 10 SDK and Flutter (no Visual Studio). Close a program before building it: Windows locks running files.
param([string[]]$Parts = @('host', 'dockit', 'picker', 'taskbar', 'zones', 'settings', 'docksettings'))
$ErrorActionPreference = 'Stop'
Set-Location $PSScriptRoot
$version = (Get-Content VERSION -TotalCount 1).Trim()   # the one place the version is set
New-Item -ItemType Directory -Force out, obj | Out-Null

$eph = 'dockit_settings\windows\flutter\ephemeral'   # the Flutter engine files `flutter assemble` puts there
$native = @{
    host   = @{ src = 'host\utilmax.cpp'; exe = 'UtilMax'; ico = 'utilmax'; about = 'UtilMax'; libs = '-lole32 -lshell32 -ladvapi32 -luser32 -lversion' }
    dockit = @{ src = 'dockit\dockit.cpp'; exe = 'DockIt'; ico = 'dockit'; about = 'DockIt'; libs = '-lole32 -loleaut32 -luuid -ldwmapi -lgdiplus -lgdi32 -lshell32 -ladvapi32 -luser32 -lcomdlg32' }
    picker = @{ src = 'picker\picker.cpp'; exe = 'ColourPicker'; ico = 'picker'; about = 'Colour picker'; libs = '-lgdiplus -lgdi32 -lshell32 -ladvapi32 -luser32' }
    taskbar = @{ src = 'taskbar\taskbar.cpp'; exe = 'TaskbarAutohide'; ico = 'utilmax'; about = 'Taskbar auto-hide'; libs = '-lgdi32 -lole32 -loleaut32 -luuid -ldwmapi -lshell32 -ladvapi32 -luser32' }
    zones = @{ src = 'zones\zones.cpp'; exe = 'Zones'; ico = 'utilmax'; about = 'Zones'; libs = '-ldwmapi -lgdi32 -lole32 -luuid -lshell32 -ladvapi32 -luser32' }
    # DockIt's settings window: a Flutter app, with a launcher built here instead of by Visual Studio
    docksettings = @{ src = 'dockit_settings\launcher\launcher.cpp'; exe = 'DockItSettings'; dir = 'out\DockItSettings'; flutter = 'dockit_settings'; ico = 'dockit'; about = 'DockIt settings'
                      libs = "-I$eph $eph\flutter_windows.dll.lib -ldwmapi -lole32 -lshell32 -luser32" }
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
        $n = $using:n; $v = $using:version; $c = $v.Replace('.', ',') + ',0'; $dir = if ($n.dir) { $n.dir } else { 'out' }
        if ($n.flutter) {   # the app's Dart code, compiled ahead of time; also puts the engine files in windows\flutter\ephemeral
            Push-Location $n.flutter
            $o = flutter assemble --no-version-check --output=build '-dTargetPlatform=windows-x64' '-dTrackWidgetCreation=false' '-dBuildMode=release' '-dTargetFile=lib/main.dart' '-dTreeShakeIcons=false'   <# (trimming dropped icons it should have kept) #> '-dDartObfuscation=false' release_bundle_windows-x64_assets 2>&1
            $bad = $LASTEXITCODE; Pop-Location; if ($bad) { throw "$($n.exe): $($o | Out-String)" }
        }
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
        New-Item -ItemType Directory -Force $dir | Out-Null
        $o = g++ -O2 -std=c++17 -municode -mwindows -static -s -Wall -Wno-misleading-indentation -Wno-unused-function -Wno-missing-field-initializers $n.src "obj\$($n.exe).o" -o "$dir\$($n.exe).exe" @($n.libs.Split(' ')) 2>&1
        if ($LASTEXITCODE) { throw "$($n.exe): $($o | Out-String)" }
        if ($n.flutter) {   # what the launcher loads: the engine, and data\ with the app
            $e = "$($n.flutter)\windows\flutter\ephemeral"; Remove-Item "$dir\data" -Recurse -Force -ErrorAction SilentlyContinue; New-Item -ItemType Directory -Force "$dir\data" | Out-Null
            Copy-Item "$e\flutter_windows.dll" $dir -Force; Copy-Item "$e\icudtl.dat", "$($n.flutter)\build\windows\app.so" "$dir\data"; Copy-Item "$($n.flutter)\build\flutter_assets" "$dir\data" -Recurse
        }
        if ($o) { $o | Out-String }
    }
}
$bad = $false
foreach ($j in $jobs) { try { Receive-Job $j -Wait -ErrorAction Stop } catch { $bad = $true; Write-Host $_ -ForegroundColor Red }; Remove-Job $j }
if ($bad) { Write-Host 'BUILD FAILED' -ForegroundColor Red; exit 1 }
Get-ChildItem out\*.exe, out\app\UtilMaxSettings.exe, out\DockItSettings\DockItSettings.exe -ErrorAction SilentlyContinue | Select-Object Name, Length, LastWriteTime | Format-Table -AutoSize
