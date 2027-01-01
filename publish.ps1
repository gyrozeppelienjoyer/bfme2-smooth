# Builds the mod, tests it, signs it and puts it where everybody's game finds it. Usage: .\publish.ps1 ["what is new"]
# -Local: everything except the upload.
param([string]$Note = '', [switch]$Local, [string]$Trailer = '')
$ErrorActionPreference = 'Stop'
$root = $PSScriptRoot; $mod = "$root\mod"; $latest = "$root\latest"; $pack = "$root\for-friends\BFME2 Smooth"; $utf8 = New-Object Text.UTF8Encoding $false
function Step($t) { Write-Host ''; Write-Host $t -ForegroundColor Cyan }
function Git { & git.exe -C $root @args; if ($LASTEXITCODE) { throw "git $($args[0]) failed" } }

# where do the games look?
$origin = & git.exe -C $root config --get remote.origin.url
if ($origin -match 'github\.com[/:]([\w.-]+)/([\w.-]+?)(\.git)?$') { $from = "https://raw.githubusercontent.com/$($Matches[1])/$($Matches[2])/main/latest/" }
elseif ($Local) { $from = '' } else { throw 'This folder is not connected to GitHub yet.' }

# a number nobody has yet
$old = [IO.File]::ReadAllText("$mod\src\version.h"); $null = $old -match 'MOD_NAME "(\d+)\.(\d+)"'; $major = [int]$Matches[1]; $minor = [int]$Matches[2]
$out = 0; if ((Test-Path "$latest\version.txt") -and [IO.File]::ReadAllText("$latest\version.txt") -match '(?m)^number (\d+)') { $out = [int]$Matches[1] }
while ($major * 1000 + $minor -le $out) { $minor++ }
$number = $major * 1000 + $minor; $name = "$major.$minor"
Step "Version $name"
$ini = [IO.File]::ReadAllText("$mod\BFME2Smooth.ini")
try {
    [IO.File]::WriteAllText("$mod\src\version.h", ($old -replace 'MOD_NAME "[^"]*"', "MOD_NAME `"$name`"" -replace 'MOD_NUMBER \d+', "MOD_NUMBER $number"), $utf8)
    [IO.File]::WriteAllText("$mod\BFME2Smooth.ini", ($ini -replace '(?m)^from=[^\r\n]*', "from=$from"), $utf8)

    Step 'Building'
    & powershell.exe -NoProfile -ExecutionPolicy Bypass -File "$mod\build.ps1" | Select-Object -Last 6; if ($LASTEXITCODE) { throw 'The build failed.' }

    Step 'Testing'
    $tmp = Join-Path ([IO.Path]::GetTempPath()) 'bfme2smooth-test'
    foreach ($t in 'timing', 'hooks', 'camera', 'steamlan') { $r = & "$mod\build\test_$t.exe"; if ($LASTEXITCODE -or ($r -match 'WRONG')) { $r | Where-Object { $_ -match 'WRONG' }; throw "The test $t failed." }; "  $t ok" }
    $r = & python.exe -X utf8 "$mod\tests\test_update.py" $tmp; if ($LASTEXITCODE) { $r | Where-Object { $_ -match 'WRONG' }; throw 'The update test failed.' }; '  update ok'
}
catch { [IO.File]::WriteAllText("$mod\src\version.h", $old, $utf8); [IO.File]::WriteAllText("$mod\BFME2Smooth.ini", $ini, $utf8); throw }

Step 'Signing'
& "$mod\tools\makelist.ps1" -Private "$root\private\update-key.bin" -Out $latest -Number $number -Version $name -Core "$mod\build\core.dll" -Refresh "$mod\build\refresh.exe"

Step 'Package for new friends'
New-Item -ItemType Directory -Force "$pack\files\BFME2Smooth" | Out-Null
Copy-Item "$mod\build\dinput8.dll", "$mod\BFME2Smooth.ini" "$pack\files" -Force
Copy-Item "$mod\build\core.dll", "$mod\build\refresh.exe" "$pack\files\BFME2Smooth" -Force
[IO.File]::WriteAllText("$pack\files\BFME2Smooth\installed.ini", "[installed]`r`nnumber=$number`r`n")
if (Test-Path "$pack\source") { Remove-Item "$pack\source" -Recurse -Force }; New-Item -ItemType Directory "$pack\source" | Out-Null
foreach ($n in 'src', 'tests', 'tools', 'build.ps1', 'BFME2Smooth.ini') { Copy-Item "$mod\$n" "$pack\source" -Recurse }; Copy-Item "$root\DESIGN.md" "$pack\source"
Get-ChildItem "$pack\source" -Recurse -Directory -Filter '__pycache__' | Remove-Item -Recurse -Force
New-Item -ItemType Directory -Force "$root\installer" | Out-Null; Copy-Item "$pack\Install.cmd", "$pack\Uninstall.cmd", "$pack\install.ps1", "$pack\README.txt" "$root\installer" -Force; Copy-Item "$pack\LICENSE.txt" $root -Force
Add-Type -AssemblyName System.IO.Compression, System.IO.Compression.FileSystem
Get-ChildItem "$root\for-friends" -Filter 'BFME2-Smooth-0*.zip' | Remove-Item
$z = "$root\for-friends\BFME2-Smooth-$name.zip"; if (Test-Path $z) { Remove-Item $z }; $a = [IO.Compression.ZipFile]::Open($z, 'Create')
Get-ChildItem $pack -Recurse -File | ForEach-Object { [void][IO.Compression.ZipFileExtensions]::CreateEntryFromFile($a, $_.FullName, $_.FullName.Substring("$root\for-friends\".Length).Replace('\', '/'), 'Optimal') }
$a.Dispose(); "  for-friends\BFME2-Smooth-$name.zip"

if ($Local) { Step "Version $name is ready here, but not uploaded."; return }
Step 'Uploading'
Git add -A
$text = "Version $name"; if ($Note) { $text += ": $Note" }
if ($Trailer) { Git commit -q -m $text -m $Trailer } else { Git commit -q -m $text }
try { Git push -q -u origin HEAD:main } catch { throw "Version $name is ready, but the upload did not work. Once you are online and signed in, run: git -C `"$root`" push -u origin HEAD:main" }
Step "Version $name is out. Within about 5 minutes every game gets it at its next start."
