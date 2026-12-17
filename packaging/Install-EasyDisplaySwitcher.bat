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
> "%CERB64%" echo MIIDBjCCAe6gAwIBAgIQFunMowqvoI9C+zoS1ME+xjANBgkqhkiG9w0BAQsFADAUMRIwEAYDVQQDDAlNdXNlIFRlc3QwHhcNMjYxMjE3MTA1OTM5WhcNMjcxMjE3MTExOTM5WjAUMRIwEAYDVQQDDAlNdXNlIFRlc3QwggEiMA0GCSqGSIb3DQEBAQUAA4IBDwAwggEKAoIBAQDiZNyWSQw3MY3l7O6afLntdGX4JySjqB2lfzerA72kFf1MfiFSZYotANDfI82RhIn9FPFheW0sG6anvMR4IlgkHjQbVfm6zAyu5jjdbiwTcDQqRZepPJpyFqeOHwYw/eYk1ePExrXSAiLL2ZZitkRO+pyeDc/K8pjOO4XSvQ5cTEcdoAtuQEVUAWTodsevz8481OgAh9ZymkgcQVhQ6gEUm9TfbaRgeJ7OCPp6mcsz+nR1rlpRkPwgQTOgQXu4j12yDmHlFxF7iZnKpWyWuADH6ywRYonPoL8GSuR2sI2Xgr/+UHgqaR+P3iJCXLgZqIaT3Nf2KYBTjKVtL9Fm7M0ZAgMBAAGjVDBSMA4GA1UdDwEB/wQEAwIHgDATBgNVHSUEDDAKBggrBgEFBQcDAzAMBgNVHRMBAf8EAjAAMB0GA1UdDgQWBBRteBxF8GfIWfBQ3LzuCOVaM4zicjANBgkqhkiG9w0BAQsFAAOCAQEAGUREW5Mw0CdpokZ0K22T++b/DKcpYyoGLtCfRHD2C26DaGseQ9Ku+GzXFlCcuw3GdIjqCCEgH2lZoMM0FxRrtoJNLAqrp4vVWzkVknl9IAU6IYmykYGF6mrZmCgKtRysJcs7+qkfLAK1hVlx7Q/WdEvGSYkyMDSNA5tdX3QYwbuHK6j4VbaKzVS53FNjrrnlTwFTHkVT0+R4i7qW8IXkS0WgUgiEgPw/tZ6edH8t9ETdfM5FFxhuXgd54hwzQKoziKBtX56HR7pAQZ9iLHi+lmDcLqb7y779oSmXj4XBB2JpMj5lcjmfJd+G40eBrj5h3gObEgFzRhrhA7uhnewGUQ==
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
