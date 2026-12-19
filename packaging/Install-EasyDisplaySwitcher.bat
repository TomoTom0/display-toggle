@echo off
setlocal
rem ============================================================
rem  Easy Display Switcher - one-file installer
rem  Does, in one run (admin):
rem    1. Decodes the embedded signing certificate
rem       (PowerShell base64 decode, verified by thumbprint)
rem    2. Trusts that certificate
rem       (LocalMachine Root + TrustedPublisher)
rem    3. Installs / updates via the .appinstaller URL
rem       (GitHub Releases latest)
rem    4. Shows the installed version
rem  Run this file once per PC. Later updates are checked
rem  inside the app (menu: Check updates).
rem ============================================================

rem --- elevate to admin if needed ---
net session >nul 2>&1
if %errorlevel% neq 0 (
  echo Requesting administrator privileges...
  powershell -NoProfile -ExecutionPolicy Bypass -Command "Start-Process -FilePath '%~f0' -Verb RunAs"
  exit /b
)

set "CER=%TEMP%\MuseTest.cer"
set "EXPECTED=81DAF56B77936EE9886D44DBAB7561A1B3AFD57B"

echo [1/4] Decoding the embedded certificate...
powershell -NoProfile -ExecutionPolicy Bypass -Command "$b64 = 'MIIDBjCCAe6gAwIBAgIQXRyx+6vhwLNGaB5A7aArBzANBgkqhkiG9w0BAQsFADAUMRIwEAYDVQQDDAlNdXNlIFRlc3QwHhcNMjYxMTI2MTY1NTA4WhcNMjcxMTI2MTcxNTA4WjAUMRIwEAYDVQQDDAlNdXNlIFRlc3QwggEiMA0GCSqGSIb3DQEBAQUAA4IBDwAwggEKAoIBAQDHcP0zSw0tvIXYh3aW96L60kl7Qco2Jg0dFdbv2d4qL4XwObj09DSuXjWzyDfSAABOAQfQpxQLSfxBRs+4LrxJbQkvNfuCc1AsNagSjk5E6ennshs6LE/a0OyMzoFxosSo+7ugNY8HeBFl/X9Au2iMz2vH6DZbUwEcyiQwNSHJRIlfYQeC02m8QWdec1LZmIMzP2m5dcmcdnDY+9EStVa1FHUSy4iNoF0ufne1Evin8CK5Dn0wU7/MKG9GTGrPbhZG/INuaGocjaZD1j7nBICn/CfsgSmPGw4mn4CxtHcHO2iS0Z+CcvO+LqjZCXuDBk0kFdtfBv5maxdAc+FyYn7VAgMBAAGjVDBSMA4GA1UdDwEB/wQEAwIHgDATBgNVHSUEDDAKBggrBgEFBQcDAzAMBgNVHRMBAf8EAjAAMB0GA1UdDgQWBBSUOR9rkINAwIlz1ZzSsQnhIgWnOTANBgkqhkiG9w0BAQsFAAOCAQEArJYsVPCmbAhbm1FBUn345mfB3ncWJqbx2fWK4WCCM7/+v7x/kkeKJPrUjg7QdNULXtwcfR0E9mpmvQ8+XLRYjcnhrplCNcaXeznTi5M6q94hwxXTXkWHAD7wFNZw374WBWDnFRccVFW1rO5YGMqOlPWixSyfcnxplH2GoFwCb8xwOu/yFGlQVLhIBaylrsPlUZy6XtPZTZQ1/G3C7bLXeX1Oz6m8rr7xakWwZ5/gqZSDLQD8WEMpppBpAp4FZFzzdILkTJPH2iKBvluyHUubhOPt4a2hx+laHLK6yIMjkHVTLCSBrhjcHz3FZfvjV7yF9tEowopjrtMODVGmDQDOZg=='; try { [IO.File]::WriteAllBytes('%CER%', [Convert]::FromBase64String($b64)) } catch { Write-Host ('decode error: ' + $_.Exception.Message); exit 1 }"
if %errorlevel% neq 0 (
  echo FAILED at step 1/4: decoding the embedded certificate.
  echo The certificate data inside this .bat file could not be decoded.
  echo Re-download Install-EasyDisplaySwitcher.bat from the GitHub release page and try again.
  pause
  exit /b 1
)
powershell -NoProfile -ExecutionPolicy Bypass -Command "$t = (New-Object Security.Cryptography.X509Certificates.X509Certificate2('%CER%')).Thumbprint; Write-Host ('certificate thumbprint: ' + $t); if ($t -ne '%EXPECTED%') { exit 1 }"
if %errorlevel% neq 0 (
  echo FAILED at step 1/4: the decoded certificate does not match the expected signing certificate.
  echo This .bat file is damaged or was modified. Re-download it from the GitHub release page.
  pause
  exit /b 1
)

echo [2/4] Registering the signing certificate...
powershell -NoProfile -ExecutionPolicy Bypass -Command "try { Import-Certificate -FilePath '%CER%' -CertStoreLocation Cert:\LocalMachine\Root | Out-Null; Import-Certificate -FilePath '%CER%' -CertStoreLocation Cert:\LocalMachine\TrustedPublisher | Out-Null } catch { Write-Host ('registration error: ' + $_.Exception.Message); exit 1 }"
if %errorlevel% neq 0 (
  echo FAILED at step 2/4: registering the signing certificate in the LocalMachine stores.
  echo This step needs administrator privileges. Right-click the .bat and choose "Run as administrator".
  pause
  exit /b 2
)

echo [3/4] Installing Easy Display Switcher (latest)...
powershell -NoProfile -ExecutionPolicy Bypass -Command "try { Add-AppxPackage -AppInstallerFile 'https://github.com/TomoTom0/display-toggle/releases/latest/download/EasyDisplaySwitcher.appinstaller' -ErrorAction Stop } catch { Write-Host ('install error: ' + $_.Exception.Message); exit 1 }"
if %errorlevel% neq 0 (
  echo FAILED at step 3/4: installing / updating the app package.
  echo If the error mentions 0x80073D02, the app must be closed: close Display Toggle and run this file again.
  echo If it is a network error, check the internet connection and run this file again.
  pause
  exit /b 3
)

echo [4/4] Installed package:
powershell -NoProfile -ExecutionPolicy Bypass -Command "$p = Get-AppxPackage -Name EasyDisplaySwitcher; if ($p) { $p | Select-Object Name, Version, Status | Format-List } else { Write-Host 'package not found after install'; exit 1 }"
if %errorlevel% neq 0 (
  echo FAILED at step 4/4: the package was not found after the install step.
  pause
  exit /b 4
)

del "%CER%" >nul 2>&1
echo Done. You can launch "Easy Display Switcher" from the Start menu.
pause
endlocal
