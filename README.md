# BindLinkExplorer

Create and manage **Windows bind links** from the Explorer context menu, the way [Link Shell Extension](https://schinagl.priv.at/nt/hardlinkshellext/linkshellextension.html) does for junctions and symbolic links.

![Platform](https://img.shields.io/badge/platform-Windows%2011%2024H2%2B%20x64-0078D6)
![Language](https://img.shields.io/badge/language-C%2B%2B20-00599C)
![Version](https://img.shields.io/badge/version-1.1.0-informational)

---

## Overview

BindLinkExplorer makes a folder appear inside another folder without copying or moving it. It uses the Windows Bind Filter (`CreateBindLink` in `bindfltapi.dll`). To applications the result looks like an ordinary directory, not a shortcut, junction or symbolic link.

It was built so **Claude Desktop Cowork** can reach project folders spread across several drives through a single workspace. Read the full [project background](docs/background.md).

```text
C:\ClaudeWorkspace\
├── Projects\    → D:\Projects     (bind link)
└── Documents\   → E:\Documents    (bind link)
```

## Features

| Feature | Description |
|---|---|
| **Pick Bind Source** | Right-click a folder to choose it as the source |
| **Drop As → BindLink** | Right-click a folder, or the empty area inside one, to create the link there |
| **Remove BindLink** | Remove a link; the source folder is untouched |
| **Delete protection** | Explorer refuses to delete, move or rename a BindLink (or a folder that holds one), because that would act on the source files |
| **Link icon** | BindLink folders carry a small blue chain badge in Explorer |
| **Manage BindLinks** | List every link with its status; remove or recreate them |
| **Survives restarts** | A boot task re-creates links, since Windows drops them at shutdown |
| **Native and small** | C++, Win32 and COM; no .NET, Electron or redistributable runtime |

## Requirements

| Item | Requirement |
|---|---|
| OS | Windows 11 x64, version 24H2 (build 26100) or later |
| Account | Administrator; each create or remove asks for UAC approval |
| Build (optional) | Visual Studio 2022 Build Tools 17.14+, Windows SDK 10.0.26100, CMake 3.21+, Inno Setup 6 |

## Installation

Run `BindLinkExplorer-Setup-1.1.0.exe` and approve the UAC prompt. For unattended deployment:

```powershell
BindLinkExplorer-Setup-1.1.0.exe /VERYSILENT /SUPPRESSMSGBOXES /NORESTART
```

Sign out and back in (or restart Windows) after installing: Explorer loads the link icon and the delete protection only when it starts.

## Quick start

On Windows 11 the items are under **Show more options** (Shift+F10).

1. Right-click `D:\Projects` → **Pick Bind Source**.
2. Right-click `C:\ClaudeWorkspace` → **Drop As** → **BindLink** → approve UAC.
3. Open `C:\ClaudeWorkspace\Projects`: it shows the contents of `D:\Projects`.
4. To undo, right-click `C:\ClaudeWorkspace\Projects` → **Remove BindLink**.

> [!WARNING]
> **Remove a bind link only with Remove BindLink or Manage BindLinks → Remove.** A delete through a bind link reaches the **source folder**. Explorer's Delete, Shift+Delete, move and rename are refused on BindLinks, but command-line tools (`rmdir /s`, `Remove-Item -Recurse`, `git clean`) are not blocked.

See the [User Guide](docs/user-guide.md) for details.

## How it works

```text
Explorer (user) ── BindLinkShell.dll ──runas/UAC──▶ BindLinkExplorer.exe (Administrator)
                                                          │ one-shot task (Task Scheduler COM)
                                                          ▼
                                                  BindLinkExplorer.exe (SYSTEM) ── CreateBindLink / RemoveBindLink
Boot ── task "BindLinkExplorer Restore" (SYSTEM) ── re-creates stored links
```

On current Windows 11 builds the Bind Link API refuses elevated administrators and works only as SYSTEM, although Microsoft's documentation says Administrator is enough. BindLinkExplorer keeps UAC as the security gate. The approved administrator process runs each API call through a short-lived SYSTEM task that only administrators can register, then deletes it. See [Architecture](docs/architecture.md) and [Security](docs/security.md).

## Building from source

```powershell
cmake -S . -B build -G "Visual Studio 17 2022" -A x64
```

```powershell
cmake --build build --config Release
```

```powershell
ctest --test-dir build -C Release
```

```powershell
& "$env:LOCALAPPDATA\Programs\Inno Setup 6\ISCC.exe" installer\BindLinkExplorer.iss
```

The installer is written to `dist\`. Prerequisites, the elevated end-to-end suite and the release checklist are in [Development](docs/development.md).

## Project structure

```text
BindLinkExplorer/
├── CMakeLists.txt
├── src/
│   ├── core.h / core.cpp          paths, validation, Bind Link API, registry store
│   ├── shellext.cpp / .def        Explorer context menu (COM)
│   ├── main.cpp                   command verbs, Manage BindLinks window
│   ├── task.h / task.cpp          Task Scheduler COM (boot task, SYSTEM tasks)
│   └── app.rc, resource.h, app.manifest
├── tests/
│   ├── test_core.cpp              unit, menu and real-link tests
│   └── e2e.ps1                    elevated end-to-end suite
├── installer/BindLinkExplorer.iss
├── docs/
└── plan.md                        original design and implementation plan
```

## Documentation

| Document | Contents |
|---|---|
| [Background](docs/background.md) | The Cowork workspace problem, why bind links, goals and principles |
| [User Guide](docs/user-guide.md) | Install, create, remove, manage, restart behaviour, uninstall |
| [Architecture](docs/architecture.md) | Components, CLI verbs, data locations, privilege model, design decisions |
| [Security](docs/security.md) | Trust boundaries and data safety |
| [Development](docs/development.md) | Build, test, release |
| [Limitations](docs/limitations.md) | Inherent bind link limits, current scope, unverified items |
| [Troubleshooting](docs/troubleshooting.md) | Common problems and diagnostics |

## Known limitations

- Links are read-write only. Read-only and merged links are not exposed yet.
- Explorer is protected against deleting a link; command-line and other non-Explorer deletes still reach the source content.
- Deleting the **source** folder while its link exists leaves the link stuck until the next restart.
- Windows shows at most about 11 third-party overlay icons; with many installed (OneDrive, TortoiseGit, …) one may be hidden.
- Menu items are under **Show more options** on Windows 11.
- Network sources usually cannot be restored at boot; use **Recreate missing**.
- Compatibility with Claude Desktop Cowork (virtiofs) has not been tested yet.

The full list is in [Limitations](docs/limitations.md).

## Security

Do not report security issues in public issues; contact the maintainers privately. See [Security](docs/security.md).

## License

Not yet specified.

## Acknowledgements

- [Link Shell Extension](https://schinagl.priv.at/nt/hardlinkshellext/linkshellextension.html) by Hermann Schinagl, for the workflow this project follows.
- Anthropic GitHub issue #25092, where the bind link approach for Cowork was found.
- Microsoft [Bind Link API documentation](https://learn.microsoft.com/en-us/windows/win32/bindlink/bindlink-overview).
