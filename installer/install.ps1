# BFME2 Smooth - puts the mod into the game's folder, or takes it out again. Started by Install.cmd and Uninstall.cmd.
param([string]$Folder, [switch]$Remove, [switch]$Quiet, [string]$For = [Security.Principal.WindowsIdentity]::GetCurrent().User.Value)
$ErrorActionPreference = 'Stop'
$here = Split-Path -Parent $MyInvocation.MyCommand.Path
$files = Join-Path $here 'files'
function Say($t, $c = 'Gray') { Write-Host $t -ForegroundColor $c }
function Done($code) { if (-not $Quiet) { Write-Host ''; Read-Host 'Press Enter to close' | Out-Null }; exit $code }
function IsGame($f) { $f -and (Test-Path -LiteralPath (Join-Path $f 'game.dat')) -and (Test-Path -LiteralPath (Join-Path $f 'lotrbfme2.exe')) }

try {
    Say 'BFME2 Smooth' 'White'; Say ''

    # 1. where is the game?
    if (-not $Folder) {
        foreach ($k in 'HKLM:\SOFTWARE\WOW6432Node\Electronic Arts\Electronic Arts\The Battle for Middle-earth II', 'HKLM:\SOFTWARE\Electronic Arts\Electronic Arts\The Battle for Middle-earth II') {
            $f = (Get-ItemProperty -LiteralPath $k -Name InstallPath -ErrorAction SilentlyContinue).InstallPath
            if (IsGame $f) { $Folder = $f; break }
        }
    }
    if (-not (IsGame $Folder) -and -not $Quiet) {
        Add-Type -AssemblyName System.Windows.Forms
        Say 'Please show me the folder of The Battle for Middle-earth II (the one with lotrbfme2.exe).'
        $d = New-Object System.Windows.Forms.FolderBrowserDialog; $d.Description = 'Folder of The Battle for Middle-earth II (with lotrbfme2.exe)'
        if ($d.ShowDialog() -eq 'OK') { $Folder = $d.SelectedPath }
    }
    if (-not (IsGame $Folder)) { Say 'The game was not found there. Nothing was changed.' 'Yellow'; Done 1 }
    $Folder = $Folder.TrimEnd('\')
    Say "Game: $Folder"

    if (Get-Process | Where-Object { try { $_.Path -and $_.Path.StartsWith($Folder + '\', 'OrdinalIgnoreCase') } catch { $false } }) { Say 'The game is running. Please close it and start this again. Nothing was changed.' 'Yellow'; Done 1 }

    # 2. may we write there? If not, ask Windows for permission
    $probe = Join-Path $Folder 'BFME2Smooth.probe'
    try { [IO.File]::WriteAllText($probe, 'x'); Remove-Item -LiteralPath $probe }
    catch {
        if ($Quiet) { throw }
        Say 'Windows protects this folder, so it will ask you for permission.'
        $a = "-NoProfile -ExecutionPolicy Bypass -File `"$($MyInvocation.MyCommand.Path)`" -Folder `"$Folder`" -For $For"; if ($Remove) { $a += ' -Remove' }
        Start-Process powershell.exe -Verb RunAs -ArgumentList $a; exit 0
    }

    $backup = Join-Path $Folder 'BFME2Smooth-backup'
    $ours = 'dinput8.dll', 'BFME2Smooth.ini', 'BFME2SmoothUI.pak', 'BFME2SmoothWorld.pak', 'steam_api.dll', 'steam_appid.txt'
    $parts = 'core.dll', 'refresh.exe', 'installed.ini'             # in their own folder, so the mod can update itself

    # the game's own file: one mark in it allows the game to use 4 GB of memory instead of 2
    function MemoryMark([string]$file, [bool]$on) {
        $s = [IO.File]::Open($file, 'Open', 'ReadWrite', 'None')
        try {
            $r = New-Object IO.BinaryReader $s
            if ($r.ReadUInt16() -ne 0x5A4D) { return 'unknown' }
            $s.Position = 0x3C; $pe = $r.ReadInt32(); if ($pe -lt 64 -or $pe -gt 4096) { return 'unknown' }
            $s.Position = $pe; if ($r.ReadUInt32() -ne 0x4550 -or $r.ReadUInt16() -ne 0x14C) { return 'unknown' }
            $s.Position = $pe + 22; $c = $r.ReadUInt16(); $n = if ($on) { $c -bor 0x20 } else { $c -band (-bnot 0x20) }
            if ($n -eq $c) { return 'same' }
            $s.Position = $pe + 22; $s.WriteByte($n -band 255); $s.WriteByte($n -shr 8); return 'changed'
        } finally { $s.Close() }
    }

    if ($Remove) {
        foreach ($n in $ours + 'BFME2Smooth.log') { $t = Join-Path $Folder $n; if (Test-Path -LiteralPath $t) { Remove-Item -LiteralPath $t -Force; Say "removed $n" } }
        foreach ($n in 'dinput8.dll', 'steam_api.dll', 'steam_appid.txt') { $t = Join-Path $backup $n; if (Test-Path -LiteralPath $t) { Copy-Item -LiteralPath $t (Join-Path $Folder $n); Say "your own $n is back" } }
        $own = Join-Path $Folder 'BFME2Smooth'; if (Test-Path -LiteralPath (Join-Path $own 'refresh.exe')) { Remove-Item -LiteralPath $own -Recurse -Force; Say 'removed the folder BFME2Smooth' }
        if (Test-Path -LiteralPath (Join-Path $backup 'memory-mark-set')) { [void](MemoryMark (Join-Path $Folder 'game.dat') $false); Say 'game.dat is as it was' }
        if (Test-Path -LiteralPath $backup) { Remove-Item -LiteralPath $backup -Recurse -Force }
        Say ''; Say 'The mod is gone. The game is as before.' 'Green'; Done 0
    }

    # 3. copy
    if (-not (Test-Path -LiteralPath (Join-Path $files 'dinput8.dll'))) { Say 'The folder "files" is missing. Please unpack the whole zip first.' 'Yellow'; Done 1 }
    $first = -not (Test-Path -LiteralPath $backup); if ($first) { New-Item -ItemType Directory -Path $backup | Out-Null }
    foreach ($n in $ours) {
        $from = Join-Path $files $n; $to = Join-Path $Folder $n
        if (-not (Test-Path -LiteralPath $from)) { continue }
        if ($n -eq 'BFME2Smooth.ini' -and (Test-Path -LiteralPath $to)) {
            # keep the settings, but the address for updates always comes from this package
            $old = [IO.File]::ReadAllText($to) -replace '(?s)\r?\n\[update\].*$', ''; $new = [IO.File]::ReadAllText($from)
            $auto = if ([IO.File]::ReadAllText($to) -match '(?m)^auto=0') { 'auto=0' } else { 'auto=1' }
            [IO.File]::WriteAllText($to, $old.TrimEnd() + "`r`n`r`n" + ($new.Substring($new.IndexOf('[update]')) -replace '(?m)^auto=1', $auto)); Say 'kept your settings (BFME2Smooth.ini)'; continue
        }
        if ($first -and (Test-Path -LiteralPath $to)) { Copy-Item -LiteralPath $to $backup }
        Copy-Item -LiteralPath $from $to -Force; Say "copied $n"
    }
    $own = Join-Path $Folder 'BFME2Smooth'; New-Item -ItemType Directory -Force $own | Out-Null
    foreach ($n in $parts) { Copy-Item -LiteralPath (Join-Path $files "BFME2Smooth\$n") (Join-Path $own $n) -Force }
    Say 'copied the mod itself (folder BFME2Smooth)'
    # in a protected folder the player needs the right to write there, or updates can't be stored. Only this one folder
    if (([Security.Principal.WindowsPrincipal][Security.Principal.WindowsIdentity]::GetCurrent()).IsInRole('Administrators')) { & icacls.exe $own /grant "*${For}:(OI)(CI)M" /Q | Out-Null }
    switch (MemoryMark (Join-Path $Folder 'game.dat') $true) {
        'changed' { New-Item -ItemType File -Path (Join-Path $backup 'memory-mark-set') -Force | Out-Null; Say 'game.dat may use 4 GB of memory now (one mark changed, can be undone)' }
        'unknown' { Say 'game.dat looks unusual, so it was left alone. The mod works, but has less memory for sharp textures.' 'Yellow' }
    }

    # 4. resolution
    $ini = Join-Path $env:APPDATA 'My Battle for Middle-earth(tm) II Files\Options.ini'
    if (-not $Quiet -and (Test-Path -LiteralPath $ini)) {
        $v = Get-CimInstance Win32_VideoController | Where-Object { $_.CurrentHorizontalResolution } | Select-Object -First 1
        $want = "$($v.CurrentHorizontalResolution) $($v.CurrentVerticalResolution)"; $t = [IO.File]::ReadAllText($ini)
        if ($v -and $t -notmatch "(?m)^Resolution = $want\s*$") {
            Say ''; $a = Read-Host "Set the game to your screen's size ($($want -replace ' ', ' x '))? y/n"
            if ($a -match '^(y|j)') {
                if (-not (Test-Path -LiteralPath "$ini.before-BFME2Smooth")) { Copy-Item -LiteralPath $ini "$ini.before-BFME2Smooth" }
                $t = if ($t -match '(?m)^Resolution = ') { $t -replace '(?m)^Resolution = [^\r\n]*', "Resolution = $want" } else { "Resolution = $want`r`n" + $t }
                [IO.File]::WriteAllText($ini, $t); Say 'done (the old settings are next to it, ending in .before-BFME2Smooth)'
            }
        }
    }
    # Windows starts programs in XP mode as administrator, and then Steam refuses to talk to them
    $xp = foreach ($k in 'HKCU:', 'HKLM:') { $p = Get-ItemProperty "$k\Software\Microsoft\Windows NT\CurrentVersion\AppCompatFlags\Layers" -ErrorAction SilentlyContinue; if ($p) { $p.PSObject.Properties | Where-Object { $_.Name -in "$Folder\lotrbfme2.exe", "$Folder\game.dat" -and $_.Value -match 'WIN|RUNASADMIN' } } }
    if ($xp) { Say ''; Say 'The game is set to run in an old Windows mode or as administrator. Playing over Steam does not work that way. See README.txt, "If something goes wrong".' 'Yellow' }
    Say ''; Say 'Finished. Start the game as usual.' 'Green'
    if (-not (Test-Path -LiteralPath (Join-Path $Folder 'steam_api.dll'))) { Say 'Playing over Steam is not included yet (steam_api.dll is missing). Everything else works.' 'Yellow' }
    Done 0
}
catch { Say ''; Say "Something went wrong: $($_.Exception.Message)" 'Red'; Done 1 }
