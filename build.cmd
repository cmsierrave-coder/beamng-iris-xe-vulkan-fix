@echo off
setlocal
set "GCC="
where gcc >nul 2>&1 && set "GCC=gcc"
if not defined GCC if exist "C:\winlibs\mingw64\bin\gcc.exe" set "GCC=C:\winlibs\mingw64\bin\gcc.exe"
if not defined GCC if exist "C:\msys64\mingw64\bin\gcc.exe" set "GCC=C:\msys64\mingw64\bin\gcc.exe"
if not defined GCC if exist "C:\msys64\ucrt64\bin\gcc.exe" set "GCC=C:\msys64\ucrt64\bin\gcc.exe"

if not defined GCC (
    echo [ERROR] MinGW-w64 gcc.exe not found in PATH, C:\winlibs\mingw64\bin, or C:\msys64\mingw64\bin.
    echo Install WinLibs or MSYS2 MinGW-w64 and run build.cmd again.
    exit /b 1
)

echo Compiling VkLayer_intel_pcache_fix.dll using %GCC% ...
"%GCC%" -O2 -Wall -Wextra -Werror -fno-builtin -nostdlib -mno-stack-arg-probe -shared "-Wl,--entry=DllMain" -o "%~dp0VkLayer_intel_pcache_fix.dll" "%~dp0VkLayer_intel_pcache_fix.c" -lkernel32 -luser32
if errorlevel 1 (
    echo [ERROR] Compilation failed.
    exit /b 1
)

echo [OK] Built VkLayer_intel_pcache_fix.dll successfully.
certutil -hashfile "%~dp0VkLayer_intel_pcache_fix.dll" SHA256
endlocal
