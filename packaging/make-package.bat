@echo off
setlocal

REM ============================================================
REM  MSIX Package Build Script
REM  Requires Windows SDK (MakeAppx.exe)
REM
REM  Optional environment variables:
REM    DT_PUBLISHER            e.g. CN=Muse Test - substituted for
REM                            CN=PUBLISHER_PLACEHOLDER in the *staged*
REM                            manifest (the repo manifest stays a
REM                            template). Must match the signing cert.
REM    DT_PUBLISHER_DISPLAY_NAME  substituted for
REM                            PUBLISHER_NAME_PLACEHOLDER in staging.
REM    DT_APPINSTALLER_URI / DT_PACKAGE_URI
REM                            Update locations written into the
REM                            generated .appinstaller (defaults:
REM                            GitHub Releases latest URLs).
REM  A package is never built from a manifest that still contains
REM  PLACEHOLDER values: if substitution does not remove them all,
REM  this script stops.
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

REM --- Copy manifest ---
copy /y "%PACKAGING_DIR%\AppxManifest.xml" "%STAGING_DIR%\"

REM --- Substitute Publisher into the staged manifest (repo file untouched) ---
if defined DT_PUBLISHER (
    powershell -NoProfile -Command "(Get-Content \"%STAGING_DIR%\AppxManifest.xml\") -replace 'CN=PUBLISHER_PLACEHOLDER', $env:DT_PUBLISHER -replace 'PUBLISHER_NAME_PLACEHOLDER', $env:DT_PUBLISHER_DISPLAY_NAME | Set-Content \"%STAGING_DIR%\AppxManifest.xml\""
    if errorlevel 1 (
        echo ERROR: Failed to substitute Publisher into the staged manifest.
        exit /b 2
    )
)

REM --- Refuse placeholder manifests (checked on the staged copy) ---
findstr /C:"PLACEHOLDER" "%STAGING_DIR%\AppxManifest.xml" >nul
if not errorlevel 1 (
    echo ERROR: Staged AppxManifest.xml still contains PLACEHOLDER values. Set DT_PUBLISHER / DT_PUBLISHER_DISPLAY_NAME or edit packaging\AppxManifest.xml first.
    exit /b 2
)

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

REM --- Generate .appinstaller for automatic updates ---
REM (the Python fallback above already generated one via make-msix.py;
REM  regenerating from the same staged manifest is idempotent)
python "%PACKAGING_DIR%\make-appinstaller.py" --manifest "%STAGING_DIR%\AppxManifest.xml" --output "%OUTPUT_DIR%\EasyDisplaySwitcher.appinstaller"
if errorlevel 1 (
    echo ERROR: Failed to generate EasyDisplaySwitcher.appinstaller.
    exit /b 1
)

echo.
echo CREATED ^(UNSIGNED^): %OUTPUT_DIR%\EasyDisplaySwitcher.msix - signing is still required before Windows will install it.
echo CREATED: %OUTPUT_DIR%\EasyDisplaySwitcher.appinstaller - install through this file to enable automatic updates.

REM --- Clean staging ---
rmdir /s /q "%STAGING_DIR%"

endlocal
