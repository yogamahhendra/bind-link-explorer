# Security

## 1. Why this matters

A bind link changes what a path shows for every process on the machine. Anyone who can create one as SYSTEM could bind a folder they control over `C:\Windows\System32` and run code as SYSTEM. Creating bind links must therefore be limited to administrators who have explicitly approved it.

## 2. Trust boundaries

| Boundary | Control |
|---|---|
| User → Administrator | UAC prompt for every create, remove and recreate |
| Administrator → SYSTEM | One-shot task that only an administrator can register. Its security descriptor `D:P(A;;FA;;;SY)(A;;FA;;;BA)` lets only SYSTEM and Administrators see or run it, and it is deleted as soon as it finishes |
| Boot restore | Runs as SYSTEM, but only re-creates entries from `HKLM\SOFTWARE\BindLinkExplorer\Links`, which only administrators and SYSTEM can write |
| Binaries | Installed in `C:\Program Files\BindLinkExplorer`, writable only by administrators |

A standard user who runs `BindLinkExplorer.exe sys-create …` cannot register the SYSTEM task, so the command fails.

## 3. What the shell extension does

`BindLinkShell.dll` runs inside `explorer.exe` with the user's rights. It:

- reads `HKCU\Software\BindLinkExplorer\PickedSource` and `HKLM\SOFTWARE\BindLinkExplorer\Links`;
- writes only `PickedSource`;
- validates the request before asking for UAC;
- starts `BindLinkExplorer.exe` from its own install folder.

It never calls the Bind Link API itself.

## 4. Data safety

- **Remove** only calls `RemoveBindLink`. It never deletes files.
- **Drop As** refuses to create a link where anything already exists, so existing content is never hidden.
- **Uninstall** removes every link but leaves all source folders.
- **Explorer delete guard:** a copy hook refuses Explorer's delete, Recycle Bin, move and rename of a link or of a folder that contains one.
- **Risk outside the app's control:** deletes that do not go through the shell (command line, scripts, other programs) still reach the source content. This is how bind links work in Windows (see [Limitations](limitations.md)).

## 5. Reporting

Report security issues privately to the maintainers rather than in a public issue.
