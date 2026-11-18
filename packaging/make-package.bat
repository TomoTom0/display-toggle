@echo off
setlocal

REM ============================================================
REM  MSIX Package Build Script
REM  Requires Windows SDK (MakeAppx.exe)
REM ============================================================

set PROJECT_ROOT=%~dp0..
set PACKAGING_DIR=%~dp0
set OUTPUT_DIR=%PROJECT_ROOT%\dist\msix
set STAGING_DIR=%OUTPUT_DIR%\staging

REM --- Clean staging directory ---
if exist "%STAGING_DIR%" rmdir /s /q "%STAGING_DIR%"
mkdir "%STAGING_DIR%"

REM --- Copy executables ---
copy /y "%PROJECT_ROOT%\bin\display_menu.exe" "%STAGING_DIR%\"
if errorlevel 1 (
    echo ERROR: display_menu.exe not found. Run build-menu first.
    exit /b 1
)

copy /y "%PROJECT_ROOT%\dist\display_toggle.exe" "%STAGING_DIR%\"
if errorlevel 1 (
    echo ERROR: display_toggle.exe not found. Run build first.
    exit /b 1
)

REM --- Refuse placeholder manifests ---
findstr /C:"PLACEHOLDER" "%PACKAGING_DIR%\AppxManifest.xml" >nul
if not errorlevel 1 (
    echo ERROR: AppxManifest.xml contains PLACEHOLDER values. Set the real Publisher first.
    exit /b 2
)

REM --- Copy manifest ---
copy /y "%PACKAGING_DIR%\AppxManifest.xml" "%STAGING_DIR%\"

REM --- Copy assets ---
if not exist "%STAGING_DIR%\assets" mkdir "%STAGING_DIR%\assets"
copy /y "%PACKAGING_DIR%\assets\*" "%STAGING_DIR%\assets\"

REM --- Check assets exist ---
for %%f in (Square44x44Logo.png Square150x150Logo.png StoreLogo.png Wide310x150Logo.png SplashScreen.png) do (
    if not exist "%STAGING_DIR%\assets\%%f" (
        echo WARNING: assets\%%f not found. Generate icons first.
    )
)

REM --- Find MakeAppx ---
set MAKEAPPX=
for /f "delims=" %%i in ('dir /b /ad /o-n "%ProgramFiles(x86)%\Windows Kits\10\bin\10*" 2^>nul') do (
    if exist "%ProgramFiles(x86)%\Windows Kits\10\bin\%%i\x64\MakeAppx.exe" (
        set "MAKEAPPX=%ProgramFiles(x86)%\Windows Kits\10\bin\%%i\x64\MakeAppx.exe"
        goto :found
    )
)
:found

if not exist "%OUTPUT_DIR%" mkdir "%OUTPUT_DIR%"

if "%MAKEAPPX%"=="" (
    echo MakeAppx.exe not found. Falling back to Python MSIX packager...
    python "%PACKAGING_DIR%\make-msix.py" --output "%OUTPUT_DIR%\EasyDisplaySwitcher.msix"
) else (
    echo Using: %MAKEAPPX%
    "%MAKEAPPX%" pack /d "%STAGING_DIR%" /p "%OUTPUT_DIR%\EasyDisplaySwitcher.msix" /o
)

if errorlevel 1 (
    echo ERROR: Failed to create MSIX package.
    exit /b 1
)

echo.
echo CREATED ^(UNSIGNED^): %OUTPUT_DIR%\EasyDisplaySwitcher.msix - signing is still required before Windows will install it.

REM --- Clean staging ---
rmdir /s /q "%STAGING_DIR%"

endlocal
