# C++/WinRT headers (vendored subset)

C++/WinRT projection headers, vendored so the MinGW build does not
depend on a Windows SDK install for the WinRT headers used by
`src/app_update.cpp`.

- **Version**: C++/WinRT 2.0.240405.15 (generated from the Windows
  SDK 10.0.26100 metadata)
- **Source**: MSYS2 package `mingw-w64-x86_64-cppwinrt-2.0.240405.15-1`
  (https://www.msys2.org), which repackages Microsoft's C++/WinRT
  headers for MinGW-w64
- **License**: MIT (see `LICENSE` in this directory; also recorded in
  `docs/third-party.md`)
- **Contents**: only the headers reachable from
  `winrt/Windows.ApplicationModel.h`, `winrt/Windows.Foundation.h`
  and `winrt/Windows.Management.Deployment.h` (39 files). If
  `app_update.cpp` starts using another WinRT namespace, add the
  headers it pulls in from the same package.
- **Compiler note**: the headers require coroutine support. The
  MinGW build compiles them with `-std=c++17 -fcoroutines`
  (see `mise.toml`).
