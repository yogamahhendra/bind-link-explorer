# Development

## 1. Prerequisites

| Tool | Version used | Notes |
|---|---|---|
| Visual Studio 2022 Build Tools | 17.14 | Workload *Desktop development with C++* (`Microsoft.VisualStudio.Workload.VCTools`) |
| Windows SDK | 10.0.26100 | `Microsoft.VisualStudio.Component.Windows11SDK.26100` |
| CMake | 3.21+ | Included with the Build Tools (`Microsoft.VisualStudio.Component.VC.CMake.Project`) |
| Inno Setup | 6.7 | Only to build the installer |

Install with winget:

```powershell
winget install --id Microsoft.VisualStudio.2022.BuildTools -e --override "--quiet --wait --norestart --add Microsoft.VisualStudio.Workload.VCTools --add Microsoft.VisualStudio.Component.VC.Tools.x86.x64 --add Microsoft.VisualStudio.Component.Windows11SDK.26100 --add Microsoft.VisualStudio.Component.VC.CMake.Project"
```

```powershell
winget install --id JRSoftware.InnoSetup -e
```

The Build Tools do not put CMake on `PATH`. Either use a *Developer PowerShell for VS 2022*, or add `C:\Program Files (x86)\Microsoft Visual Studio\2022\BuildTools\Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin` to `PATH`.

## 2. Building

```powershell
cmake -S . -B build -G "Visual Studio 17 2022" -A x64
```

```powershell
cmake --build build --config Release
```

Output in `build\Release\`:

| File | Description |
|---|---|
| `BindLinkExplorer.exe` | Manager window and command verbs |
| `BindLinkShell.dll` | Explorer shell extension |
| `test_core.exe` | Test runner |

Builds use `/W4 /permissive- /utf-8` and the static CRT.

## 3. Building the installer

```powershell
& "$env:LOCALAPPDATA\Programs\Inno Setup 6\ISCC.exe" installer\BindLinkExplorer.iss
```

Output: `dist\BindLinkExplorer-Setup-1.1.0.exe`. The script reads binaries from `build\Release`, so build Release first. If Inno Setup was installed for all users, `ISCC.exe` is in `C:\Program Files (x86)\Inno Setup 6`.

## 4. Running from the build folder

The shell extension needs registering before Explorer will load it. From an elevated prompt:

```powershell
regsvr32 build\Release\BindLinkShell.dll
```

```powershell
regsvr32 /u build\Release\BindLinkShell.dll
```

The DLL starts `BindLinkExplorer.exe` from its own folder, so keep both files together. Don't register the build folder while the installed version is registered: both use the same CLSID.

## 5. Testing

| Level | Command | Needs | Covers |
|---|---|---|---|
| Unit | `ctest --test-dir build -C Release` | Nothing | Path helpers, `ValidateCreate` rules, menu items (in-process, without the Remove item) |
| Shell extension, elevated | `test_core --menu <dll>` (inside `e2e.ps1`) | Admin | Adds stored-link cases: Remove BindLink item (also for a broken link), copy hook answers, overlay membership |
| Explorer delete path | `test_core --fileop <dir>` (inside `e2e.ps1`) | Admin, current build installed | Recycle, delete and rename through `IFileOperation` must all be refused |
| Real API | `test_core --system` (inside `e2e.ps1`) | SYSTEM | Create, read and write through the link, listing in parent, duplicate refused, remove, source intact, registry store round-trip |
| End-to-end | `tests\e2e.ps1` | Admin | Every exe verb against real links, including non-ASCII paths with spaces, restore, a missing source, install/uninstall and leftover tasks |

Run the end-to-end suite from an elevated PowerShell:

```powershell
powershell -ExecutionPolicy Bypass -File tests\e2e.ps1
```

It prints `PASS`/`FAIL` per check and exits with the number of failures. It ends with the `uninstall` verb, which removes every stored link, so it refuses to start when the machine has BindLinks: run it on a test machine or VM. `test_core --system` runs as SYSTEM through a temporary scheduled task (`BLTestSystem`) that the script deletes afterwards.

Last verified run (Windows 11 Pro 10.0.26300, `bindflt.sys` 10.0.26100.10248): unit and menu tests pass; 1.0.0 `e2e.ps1` 29/29 PASS. For 1.1.0 the full `e2e.ps1` was not run (the machine had real links); the installed DLL passed `--menu` elevated, and `--fileop` refused recycle/delete/rename on a temporary link and on its parent, with a plain folder still deletable as control. For 1.0.0, install, uninstall with a live link and an open manager window, and reinstall were also checked by hand.

## 6. Coding conventions

- C++20, Win32 and COM only. No third-party libraries.
- One responsibility per file (see [Architecture](architecture.md#1-components)).
- Errors are `HRESULT`/`LSTATUS` values; user-facing text comes from `bl::ErrorText`.
- UI text is English.
- Never delete user data: removal only calls `RemoveBindLink`.

## 7. Releasing

1. Bump the version in `CMakeLists.txt` (`project(... VERSION x.y.z)`), `src/app.rc` (`FILEVERSION`, `PRODUCTVERSION`, the strings) and `installer/BindLinkExplorer.iss` (`AppVer`).
2. Build Release and run all tests, including `e2e.ps1` elevated.
3. Build the installer.
4. Install over the previous version with a Manage BindLinks window open, and confirm it closes and the links remain.
