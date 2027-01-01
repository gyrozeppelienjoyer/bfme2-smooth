# Makes the key pair for signing updates: the private half (only readable by this Windows user) and a header with the public half.
param([Parameter(Mandatory)][string]$Private, [Parameter(Mandatory)][string]$Header)
$ErrorActionPreference = 'Stop'
if (Test-Path -LiteralPath $Private) { throw "There is a key already: $Private. A new one would lock out everybody who has the mod." }
Add-Type -AssemblyName System.Security, System.Core
$p = New-Object Security.Cryptography.CngKeyCreationParameters; $p.ExportPolicy = 'AllowPlaintextExport'
$k = [Security.Cryptography.CngKey]::Create([Security.Cryptography.CngAlgorithm]::ECDsaP256, [NullString]::Value, $p)
$secret = [Security.Cryptography.ProtectedData]::Protect($k.Export([Security.Cryptography.CngKeyBlobFormat]::EccPrivateBlob), $null, 'CurrentUser')
[IO.File]::WriteAllBytes($Private, $secret)
$open = $k.Export([Security.Cryptography.CngKeyBlobFormat]::EccPublicBlob)
if ($open.Length -ne 72) { throw 'unexpected key' }
[IO.File]::WriteAllText($Header, "// The public half of the key that signs updates. Made by tools\\updatekey.ps1.`nstatic const BYTE kKey[72] = {" + (($open | ForEach-Object { [string]$_ }) -join ',') + "};`n")
