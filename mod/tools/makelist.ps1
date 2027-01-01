# Puts a version into a folder that the mod can update from: the files, and the signed list version.txt.
param([Parameter(Mandatory)][string]$Private, [Parameter(Mandatory)][string]$Out, [Parameter(Mandatory)][int]$Number, [Parameter(Mandatory)][string]$Version,
      [Parameter(Mandatory)][string]$Core, [string]$Refresh)
$ErrorActionPreference = 'Stop'
Add-Type -AssemblyName System.Security, System.Core
New-Item -ItemType Directory -Force $Out | Out-Null
$text = "BFME2Smooth 1`nnumber $Number`nversion $Version`n"; $new = @()
foreach ($f in @(@('core.dll', $Core), @('refresh.exe', $Refresh))) {
    if (-not $f[1]) { continue }
    $remote = [IO.Path]::GetFileNameWithoutExtension($f[0]) + "-$Number" + [IO.Path]::GetExtension($f[0]); $new += $remote
    Copy-Item -LiteralPath $f[1] (Join-Path $Out $remote) -Force
    $text += 'file {0} {1} {2} {3}' -f $f[0], $remote, (Get-Item -LiteralPath $f[1]).Length, (Get-FileHash -LiteralPath $f[1] -Algorithm SHA256).Hash.ToLower()
    $text += "`n"
}
$bytes = [Text.Encoding]::ASCII.GetBytes($text)
$secret = [Security.Cryptography.ProtectedData]::Unprotect([IO.File]::ReadAllBytes($Private), $null, 'CurrentUser')
$e = New-Object Security.Cryptography.ECDsaCng ([Security.Cryptography.CngKey]::Import($secret, [Security.Cryptography.CngKeyBlobFormat]::EccPrivateBlob))
$e.HashAlgorithm = [Security.Cryptography.CngAlgorithm]::Sha256
$text += 'signature ' + (($e.SignData($bytes) | ForEach-Object { $_.ToString('x2') }) -join '') + "`n"
[IO.File]::WriteAllText((Join-Path $Out 'version.txt'), $text, (New-Object Text.ASCIIEncoding))
Get-ChildItem -LiteralPath $Out -File | Where-Object { $_.Name -match '^(core|refresh)-\d+\.(dll|exe)$' -and $_.Name -notin $new } | Remove-Item
