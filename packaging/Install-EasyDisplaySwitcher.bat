@echo off
setlocal
rem ============================================================
rem  Easy Display Switcher - one-file installer
rem  Does, in one run (admin):
rem    1. Trusts the self-signed signing certificate
rem       (LocalMachine Root + TrustedPublisher)
rem    2. Installs / updates via the .appinstaller URL
rem       (GitHub Releases latest)
rem    3. Shows the installed version
rem  Run this file once per PC. After that, updates are
rem  automatic (on-launch check / in-app "Check for updates").
rem ============================================================

rem --- elevate to admin if needed ---
net session >nul 2>&1
if %errorlevel% neq 0 (
  echo Requesting administrator privileges...
  powershell -NoProfile -ExecutionPolicy Bypass -Command "Start-Process -FilePath '%~f0' -Verb RunAs"
  exit /b
)

set "CER=%TEMP%\MuseTest.cer"
set "CERB64=%TEMP%\MuseTest.b64"

rem --- embedded certificate (CN=Muse Test, public key only) ---
> "%CERB64%" echo MIIDBjCCAe6gAwIBAgIQXRyx+6vhwLNGaB5A7aArBzANBgkqhkiG9w0BAQsFADAUMRIwEAYDVQQDDAlNdXNlIFRlc3QwHhcNMjYxMTI2MTY1NTA4WhcNMjcxMTI2MTcxNTA4WjAUMRIwEAYDVQQDDAlNdXNlIFRlc3QwggEiMA0GCSqGSIb3DQEBAQUAA4IBDwAwggEKAoIBAQDHcP0zSw0tvIXYh3aW96L60kl7Qco2Jg0dFdbv2d4qL4XwObj09DSuXjWzyDfSAABOAQfQpxQLSfxBRs+4LrxJbQkvNfuCc1AsNagSjk5E6ennshs6LE/a0OyMzoFxosSo+7ugNY8HeBFl/X9Au2iMz2vH6DZbUwEcyiQwNSHJRIlfYQeC02m8QWdec1LZmIMzP2m5dcmcdnDY+9EStVa1FHUSy4iNoF0ufne1Evin8CK5Dn0wU7/MKG9GTGrPbhZG/INuaGocjaZD1j7nBICn/CfsgSmPGw4mn4CxtHcHO2iS0Z+CcvO+LqjZCXuDBk0kFdtfBv5maxdAc+FyYn7VAgMBAAGjVDBSMA4GA1UdDwEB/wQEAwIHgDATBgNVHSUEDDAKBggrBgEFBQcDAzAMBgNVHRMBAf8EAjAAMB0GA1UdDgQWBBSUOR9rkINAwIlz1ZzSsQnhIgWnOTANBgkqhkiG9w0BAQsFAAOCAQEArJYsVPCmbAhbm1FBUn345mfB3ncWJqbx2fWK4WCCM7/+v7x/kkeKJPrUjg7QdNULXtwcfR0E9mpmvQ8+XLRYjcnhrplCNcaXeznTi5M6q94hwxXTXkWHAD7wFNZw374WBWDnFRccVFW1rO5YGMqOlPWixSyfcnxplH2GoFwCb8xwOu/yFGlQVLhIBaylrsPlUZy6XtPZTZQ1/G3C7bLXeX1Oz6m8rr7xakWwZ5/gqZSDLQD8WEMpppBpAp4FZFzzdILkTJPH2iKBvluyHUubhOPt4a2hx+laHLK6yIMjkHVTLCSBrhjcHz3FZfvjV7yF9tEowopjrtMODVGmDQDOZg==
certutil -decode "%CERB64%" "%CER%" >nul
if %errorlevel% neq 0 (
  echo Failed to decode the embedded certificate.
  pause
  exit /b 1
)

echo [1/3] Registering the signing certificate...
powershell -NoProfile -ExecutionPolicy Bypass -Command "Import-Certificate -FilePath '%CER%' -CertStoreLocation Cert:\LocalMachine\Root | Out-Null; Import-Certificate -FilePath '%CER%' -CertStoreLocation Cert:\LocalMachine\TrustedPublisher | Out-Null"
if %errorlevel% neq 0 (
  echo Certificate registration failed.
  pause
  exit /b 1
)

echo [2/3] Installing Easy Display Switcher (latest)...
powershell -NoProfile -ExecutionPolicy Bypass -Command "Add-AppxPackage -AppInstallerFile 'https://github.com/TomoTom0/display-toggle/releases/latest/download/EasyDisplaySwitcher.appinstaller'"
if %errorlevel% neq 0 (
  echo Install failed.
  pause
  exit /b 1
)

echo [3/3] Installed package:
powershell -NoProfile -ExecutionPolicy Bypass -Command "Get-AppxPackage -Name EasyDisplaySwitcher | Select-Object Name, Version, Status | Format-List"

del "%CER%" "%CERB64%" >nul 2>&1
echo Done. You can launch "Easy Display Switcher" from the Start menu.
pause
endlocal
