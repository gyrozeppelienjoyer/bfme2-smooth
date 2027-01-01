# Builds dinput8.dll and the tests (32-bit). Usage: .\build.ps1
$ErrorActionPreference = 'Stop'
$here = $PSScriptRoot
$out = Join-Path $here 'build'
New-Item -ItemType Directory -Force $out | Out-Null

$vswhere = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe"
if (Test-Path $vswhere) { $vs = & $vswhere -latest -products * -property installationPath }
if (-not $vs) { $vs = Get-ChildItem "$env:ProgramFiles\Microsoft Visual Studio\*\*" -Directory | Where-Object { Test-Path "$($_.FullName)\VC\Auxiliary\Build\vcvars32.bat" } | Select-Object -First 1 -ExpandProperty FullName }
if (-not $vs) { throw 'Visual Studio with C++ was not found' }

if (-not (Test-Path (Join-Path $out 'testkey.bin'))) { & (Join-Path $here 'tools\updatekey.ps1') -Private (Join-Path $out 'testkey.bin') -Header (Join-Path $out 'testkey.h') }
$flags = '/nologo /std:c++17 /O2 /MT /W3 /GS- /arch:SSE2 /fp:precise /D_CRT_SECURE_NO_WARNINGS /DUNICODE'
$cmd = @"
@echo off
call "$vs\VC\Auxiliary\Build\vcvars32.bat" >nul || exit /b 1
cd /d "$out" || exit /b 1
cl $flags /LD ..\src\loader.cpp /Fe:dinput8.dll /link /DEF:..\src\dinput8.def /IMPLIB:starter.lib user32.lib || exit /b 1
cl $flags /LD ..\src\dllmain.cpp ..\src\patch.cpp ..\src\sharpui.cpp /Fe:core.dll /link /SAFESEH:NO user32.lib winmm.lib wsock32.lib || exit /b 1
cl $flags /EHsc ..\src\refresh.cpp /Fe:refresh.exe /link /SUBSYSTEM:WINDOWS /MANIFEST:EMBED "/MANIFESTUAC:level='asInvoker' uiAccess='false'" user32.lib || exit /b 1
cl $flags /EHsc /I. /DTEST_KEY=\"testkey.h\" ..\src\refresh.cpp /Fo:test_refresh.obj /Fe:test_refresh.exe /link /SUBSYSTEM:WINDOWS /MANIFEST:EMBED "/MANIFESTUAC:level='asInvoker' uiAccess='false'" user32.lib || exit /b 1
cl $flags ..\tests\fakegame.cpp /Fe:fakegame.exe /link dinput8.lib || exit /b 1
cl $flags /LD /DMARK=1 ..\tests\fakecore.cpp /Fo:fakecore1.obj /Fe:fakecore1.dll || exit /b 1
cl $flags /LD /DMARK=2 ..\tests\fakecore.cpp /Fo:fakecore2.obj /Fe:fakecore2.dll || exit /b 1
cl $flags /EHsc ..\tests\test_timing.cpp /Fe:test_timing.exe || exit /b 1
cl $flags /EHsc ..\tests\test_patch.cpp ..\src\patch.cpp ..\src\sharpui.cpp /Fe:test_patch.exe /link /MANIFEST:EMBED "/MANIFESTUAC:level='asInvoker' uiAccess='false'" /BASE:0x20000000 /FIXED /DYNAMICBASE:NO user32.lib winmm.lib wsock32.lib || exit /b 1
cl $flags /EHsc ..\tools\upscale_world.cpp /Fe:upscale_world.exe /link user32.lib d3d9.lib || exit /b 1
cl $flags /EHsc ..\tools\upscale.cpp /Fe:upscale.exe /link user32.lib d3d9.lib || exit /b 1
cl $flags /EHsc ..\tests\test_sharpui.cpp ..\src\sharpui.cpp /Fe:test_sharpui.exe /link user32.lib d3d9.lib || exit /b 1
cl $flags /EHsc ..\tests\test_hooks.cpp ..\src\patch.cpp ..\src\sharpui.cpp /Fe:test_hooks.exe /link user32.lib winmm.lib wsock32.lib || exit /b 1
cl $flags /EHsc ..\tests\test_camera.cpp ..\src\sharpui.cpp /Fe:test_camera.exe /link user32.lib winmm.lib wsock32.lib || exit /b 1
cl $flags /EHsc ..\tests\test_hud.cpp ..\src\sharpui.cpp /Fe:test_hud.exe /link user32.lib winmm.lib wsock32.lib || exit /b 1
cl $flags /EHsc ..\tests\test_edges.cpp /Fe:test_edges.exe /link user32.lib d3d9.lib || exit /b 1
cl $flags /EHsc ..\tests\test_steamlan.cpp /Fe:test_steamlan.exe /link user32.lib wsock32.lib || exit /b 1
cl $flags /EHsc ..\tests\test_ground.cpp /Fe:test_ground.exe /link kernel32.lib || exit /b 1
cl $flags /EHsc ..\tests\bench_sheet.cpp /Fe:bench_sheet.exe /link user32.lib d3d9.lib || exit /b 1
cl $flags /EHsc ..\tests\test_text.cpp /Fe:test_text.exe /link user32.lib gdi32.lib || exit /b 1
cl $flags /EHsc ..\tests\test_counter.cpp /Fe:test_counter.exe /link user32.lib d3d9.lib || exit /b 1
"@
$bat = Join-Path $out 'build.cmd'
Set-Content -LiteralPath $bat -Value $cmd -Encoding ascii
& cmd.exe /c "`"$bat`""
if ($LASTEXITCODE) { throw "build failed ($LASTEXITCODE)" }
Get-Item (Join-Path $out 'dinput8.dll'), (Join-Path $out 'core.dll'), (Join-Path $out 'refresh.exe') | Select-Object Name, Length
