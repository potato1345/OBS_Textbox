# check-prereq.ps1 - self-check for the Textbox Studio plugin on Windows.
# Checks: VC++ runtime, Windows version, OBS install, plugin files, Qt6, last OBS log.
# Plain ASCII so PowerShell reads it without a UTF-8 BOM.
$ok = $true
function Report([string]$label, [string]$status, [bool]$good) {
    $tag = "OK"
    if (-not $good) { $tag = "FAIL"; $script:ok = $false }
    Write-Output ("[$tag] $label : $status")
}

# 1) Windows version (UCRT needs Windows 10+)
$win = (Get-CimInstance Win32_OperatingSystem).Version
$good = $false
if ([version]$win -ge [version]"10.0") { $good = $true }
Report "Windows" $win $good

# 2) VC++ 2015-2022 Redistributable x64
$reg = Get-ItemProperty "HKLM:\SOFTWARE\Microsoft\VisualStudio\14.0\VC\Runtimes\X64" -ErrorAction SilentlyContinue
if ($reg) {
    Report "VC++ runtime x64" ("installed, version " + $reg.Version) $true
} else {
    $sys = Test-Path "C:\Windows\System32\VCRUNTIME140_1.dll"
    Report "VC++ runtime x64" "NOT installed - run https://aka.ms/vc14/vc_redist.x64.exe" $sys
}
foreach ($d in "VCRUNTIME140.dll", "VCRUNTIME140_1.dll", "MSVCP140.dll") {
    $p = "C:\Windows\System32\$d"
    Report "System32 $d" ($(Test-Path $p)) $(Test-Path $p)
}

# 3) Find the OBS install
$candidates = @()
$obsProc = Get-CimInstance Win32_Process -Filter "name='obs64.exe'" | Select-Object -First 1 -ExpandProperty ExecutablePath
if ($obsProc) { $candidates += (Split-Path (Split-Path $obsProc -Parent) -Parent) }
$candidates += "C:\Program Files\obs-studio"
$candidates += "C:\Program Files (x86)\obs-studio"
$candidates += "C:\Program Files (x86)\Steam\steamapps\common\OBS Studio"
$obsRoot = $null
foreach ($c in $candidates) {
    if (Test-Path ($c + "\bin\64bit\obs.dll")) { $obsRoot = $c; break }
}
if ($obsRoot) {
    Report "OBS folder" $obsRoot $true
} else {
    Report "OBS folder" "no OBS with bin\64bit\obs.dll found" $false
    Write-Output "--- Result: PROBLEMS found"
    exit 1
}

# 4) Qt6 in OBS (the plugin uses Qt6Core/Gui/Widgets)
foreach ($q in "Qt6Core.dll", "Qt6Gui.dll", "Qt6Widgets.dll") {
    $p = Join-Path $obsRoot "bin\64bit\$q"
    Report "OBS $q" ($(Test-Path $p)) $(Test-Path $p)
}

# 5) Plugin files in the right place
$dll = Join-Path $obsRoot "obs-plugins\64bit\textbox-studio.dll"
if (Test-Path $dll) {
    $di = Get-Item $dll
    Report "Plugin DLL" ($di.Length.ToString() + " bytes, " + $di.LastWriteTime.ToString()) $true
} else {
    Report "Plugin DLL" "missing - unzip into the OBS folder (obs-plugins AND data)" $false
}
$data = Join-Path $obsRoot "data\obs-plugins\textbox-studio"
if (Test-Path $data) {
    Report "Data folder" $data $true
} else {
    Report "Data folder" "missing - the data folder from the ZIP is missing (most common mistake)" $false
}

# 6) Last OBS log: plugin loaded?
$logDir = Join-Path $env:APPDATA "obs-studio\logs"
if (Test-Path $logDir) {
    $log = Get-ChildItem $logDir -Filter *.txt | Sort-Object LastWriteTime -Descending | Select-Object -First 1
    if ($log) {
        $txt = Get-Content $log.FullName
        $loaded = $txt | Select-String -Pattern "\[textbox\] Plugin (loaded|erfolgreich geladen)"
        $failed = $txt | Select-String -Pattern "textbox-studio.dll" | Where-Object { $_.Line -match "Failed" }
        if ($loaded) {
            $line = ($loaded | Select-Object -First 1).Line.Trim()
            Report "Last log ($($log.Name))" $line $true
        } elseif ($failed) {
            $msg = ($failed | Select-Object -First 2 | ForEach-Object { $_.Line.Trim() }) -join " ; "
            Report "Last log ($($log.Name))" $msg $false
        } else {
            Report "Last log ($($log.Name))" "no textbox line - plugin never ran (safe mode? DLL missing? VC++ runtime?)" $false
        }
    } else {
        Report "OBS log" "no log found - OBS never ran here" $false
    }
} else {
    Report "OBS log" "no log folder" $false
}

if ($ok) {
    Write-Output "--- Result: all checks OK - the plugin should load"
    exit 0
} else {
    Write-Output "--- Result: PROBLEMS found (see FAIL lines)"
    exit 1
}
