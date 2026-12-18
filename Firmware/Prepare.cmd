@echo off
setlocal
pushd "%~dp0" || exit /b 1
powershell.exe -NoProfile -NonInteractive -Command "$ErrorActionPreference='Stop'; $path='Smart_safe.cydsn\taplab\seed.h'; $v=New-Object byte[] 32; $rng=[System.Security.Cryptography.RandomNumberGenerator]::Create(); $rng.GetBytes($v); $rng.Dispose(); $line='static const uint8_t tl_seed[32] = {'+($v -join ',')+'};'; [IO.File]::WriteAllText((Join-Path $PWD.Path $path), $line, [Text.Encoding]::ASCII)"
if errorlevel 1 (
 echo Seed generation FAILED. Do not build.
 popd
 pause
 exit /b 1
)
echo TapLab seed ready. Keep seed.h and firmware private. Clean and Build now.
popd
pause
