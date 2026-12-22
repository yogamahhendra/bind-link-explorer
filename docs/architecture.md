# Architecture

## 1. Components

```text
┌───────────────────────── explorer.exe (user, unelevated) ─────────────────────────┐
│  BindLinkShell.dll  (IContextMenu + ICopyHookW + IShellIconOverlayIdentifier)       │
│   • Pick Bind Source  → HKCU\Software\BindLinkExplorer\PickedSource                 │
│   • Drop As → BindLink → validate, then ShellExecute "runas"  ─────────┐            │
│   • Remove BindLink    → ShellExecute "runas"                ─────────┤            │
│   • Copy hook: refuses delete/move/rename of a link or a folder holding one         │
│   • Overlay: chain badge on every stored link                                       │
└────────────────────────────────────────────────────────────────────────┼────────────┘
                                                                         │ UAC prompt
┌──────────────── BindLinkExplorer.exe create/remove (Administrator) ────▼────────────┐
│   • validates again, writes/deletes HKLM\SOFTWARE\BindLinkExplorer\Links            │
│   • RunAsSystem(): registers a one-shot task, runs it, reads exit code, deletes it │
└──────────────────────────────────────────────┬──────────────────────────────────────┘
                                               │ Task Scheduler COM
┌──────────────── BindLinkExplorer.exe sys-create/sys-remove (SYSTEM) ───▼────────────┐
│   • CreateBindLink / RemoveBindLink  (bindfltapi.dll → bindflt.sys)                 │
│   • exit code = HRESULT                                                              │
└──────────────────────────────────────────────────────────────────────────────────────┘

Boot:  Task "BindLinkExplorer Restore" (SYSTEM, boot trigger) → BindLinkExplorer.exe restore
```

| File | Responsibility |
|---|---|
| `src/core.h`, `src/core.cpp` | Paths, validation, Bind Link API (loaded at runtime), registry store, picked source |
| `src/shellext.cpp`, `src/shellext.def`, `src/shellext.rc`, `src/overlay.ico` | Explorer context menu, copy hook, icon overlay, COM class factory, self-registration |
| `src/main.cpp` | Command verbs and the Manage BindLinks window |
| `src/task.h`, `src/task.cpp` | Task Scheduler COM: boot restore task and one-shot SYSTEM tasks |
| `src/app.rc`, `src/resource.h`, `src/app.manifest` | Dialog resource, version info, manifest (common controls v6, PerMonitorV2, long paths) |
| `installer/BindLinkExplorer.iss` | Inno Setup script |
| `tests/test_core.cpp`, `tests/e2e.ps1` | Unit, menu, real-link and end-to-end tests |

## 2. Command-line interface

`BindLinkExplorer.exe` is the single executable. The shell extension, the manager window, the installer and the boot task all call it.

| Command | Runs as | Purpose | Exit code |
|---|---|---|---|
| *(none)* | User | Opens **Manage BindLinks** | 0 |
| `create "<source>" "<link>"` | Administrator | Validates, creates the link via SYSTEM, stores it | 0 or 1 |
| `remove "<link>"` | Administrator | Removes the link via SYSTEM, forgets it; source untouched | 0 or 1 |
| `install` | Administrator | Registers the boot restore task | 0 or 1 |
| `uninstall` | Administrator | Closes manager windows, removes all links, deletes store and task | 0 or 1 |
| `restore` | SYSTEM* | Re-creates stored links whose path is missing | number of failures |
| `sys-create "<link>" "<source>"` | SYSTEM* | Raw `CreateBindLink` | HRESULT |
| `sys-remove "<link>"` | SYSTEM* | Raw `RemoveBindLink` | HRESULT |
| `unlink-all` | SYSTEM* | Removes every stored link, deepest first | number of failures |

\* When an administrator runs a SYSTEM verb, the process re-runs itself as SYSTEM through a one-shot task and returns that run's exit code. A non-administrator cannot register the task, so the verb fails.

Setting the environment variable `BL_NO_UI=1` sends error messages to `stderr` instead of a message box. This is for tests.

## 3. Data

| Location | Content | Written by |
|---|---|---|
| `HKLM\SOFTWARE\BindLinkExplorer\Links` | One `REG_SZ` per link: value name = link (virtual) path, data = source (backing) path | Administrator (`create`, `remove`) |
| `HKCU\Software\BindLinkExplorer\PickedSource` | The folder picked with **Pick Bind Source** | Shell extension (user) |
| Task `\BindLinkExplorer Restore` | Boot trigger, action `"<install dir>\BindLinkExplorer.exe" restore` | `install` |
| `HKLM\Software\Classes\CLSID\{6F1C2B7E-4E5A-4C1B-9B7D-2A6E5C3F8D41}` | COM registration of `BindLinkShell.dll` | `DllRegisterServer` |
| `HKLM\Software\Classes\Directory\shellex\ContextMenuHandlers\BindLinkExplorer` | Menu on folders | `DllRegisterServer` |
| `HKLM\Software\Classes\Directory\Background\shellex\ContextMenuHandlers\BindLinkExplorer` | Menu on folder backgrounds | `DllRegisterServer` |
| `HKLM\Software\Classes\Directory\shellex\CopyHookHandlers\BindLinkExplorer` | Delete/move/rename guard | `DllRegisterServer` |
| `HKLM\SOFTWARE\Microsoft\Windows\CurrentVersion\Explorer\ShellIconOverlayIdentifiers\BindLinkExplorer` | Link icon overlay | `DllRegisterServer` |

One COM object (one CLSID) implements the menu, the copy hook and the overlay; each handler key points to the same CLSID.

The HKLM store is writable only by administrators and SYSTEM. The boot task only acts on what is in that store.

## 4. Privilege model

| Fact | Evidence |
|---|---|
| `CreateBindLink` / `RemoveBindLink` fail for an elevated admin with `E_ACCESSDENIED` | Measured on 10.0.26100.10248, with and without `SeLoadDriverPrivilege` |
| The same calls succeed as SYSTEM | Same machine, run through a SYSTEM scheduled task |

The design keeps UAC as the only gate:

1. Explorer is unelevated. Every create or remove starts `BindLinkExplorer.exe` with the `runas` verb, which shows one UAC prompt.
2. The elevated process registers a one-shot task named `BindLinkExplorer Op <pid>` that runs as SYSTEM, with security descriptor `D:P(A;;FA;;;SY)(A;;FA;;;BA)` so that only SYSTEM and Administrators can see or run it.
3. It runs the task, polls until it finishes (up to 60 s), reads `LastTaskResult` (the process exit code, which is the API's HRESULT), and deletes the task.
4. The boot task uses the same SYSTEM principal and security descriptor.

A user-triggerable SYSTEM task without UAC was rejected: any process running as the user could then bind over system folders such as `C:\Windows\System32`, which amounts to a UAC bypass.

## 5. Bind link behaviour

| Topic | Behaviour |
|---|---|
| Link type | Anchorless: the link path must not exist; its parent must exist. Created with `CREATE_BIND_LINK_FLAG_NONE` (read-write) |
| Visibility | System-wide; shows up when its parent folder is listed |
| Writes | Go to the source folder |
| Deletes through the link | Act on the source folder (see [Limitations](limitations.md)) |
| Lifetime | Until removed or until shutdown |
| Nesting | Allowed; restore creates parents first, removal goes deepest first |
| Observed errors | Duplicate link: `0x80070057`. Removing something that is not a link: `0x80070490` (treated as "already gone") |
| Source deleted while linked | The link still shows in its parent but cannot be opened, and `RemoveBindLink` did not return (observed: SYSTEM process still waiting after 5+ minutes). `remove` gives up after 60 s, forgets the entry and says the folder goes away at the next restart |

## 6. Shell extension rules

| Right-click on | Items shown |
|---|---|
| One folder, nothing picked | Pick Bind Source |
| One folder, source picked | Pick Bind Source, Drop As ▸ BindLink |
| A folder that is a stored link | … plus Remove BindLink |
| A stored link whose source was deleted (listed but cannot be opened) | Remove BindLink only |
| Empty area inside a folder, source picked | Drop As ▸ BindLink |
| Several items, a file, or a non-file-system item | Nothing |

**Drop As** creates `<target>\<source folder name>`. It runs `ValidateCreate` before any UAC prompt and refuses when:

- the source is missing or is a drive root;
- the target folder is missing;
- something with that name already exists in the target (existing content is never shadowed);
- the link would be inside its own source;
- a link is already stored at that path.

### Copy hook

Explorer calls `ICopyHookW::CopyCallback` before it deletes (including to the Recycle Bin), moves or renames a folder. BindLinkExplorer answers `IDNO` when the folder is a stored link or contains one, and `IDYES` otherwise; copying is always allowed. A message explains why, unless the caller passed `FOF_NOERRORUI` (or `BL_NO_UI=1` is set). Only callers that go through the shell's file operations (Explorer, `IFileOperation`, `SHFileOperation`) are covered.

### Icon overlay

`IsMemberOf` returns `S_OK` for stored links: one registry lookup per item. The key name has no leading space, so it sorts after OneDrive's `" OneDrive1…7"` entries. Windows uses only the first ~15 overlay identifiers in name order (about 11 for third parties), so other overlays later in the list may be hidden.

Explorer reads both handlers when it starts: they take effect after sign-out or restart.

On Windows 11, classic shell extensions appear under **Show more options**. Putting items in the new top-level menu requires a signed MSIX sparse package, which is out of scope.

## 7. Design decisions

| Decision | Alternatives | Reason |
|---|---|---|
| UAC per operation + one-shot SYSTEM task | User-triggerable SYSTEM task | Keeps UAC as the security boundary |
| Load the API at runtime from `bindfltapi.dll` | Link `bindlink.lib` | Clear error on older Windows instead of a load failure |
| Registry store in HKLM | JSON file | Admin-only ACL for free; readable by Explorer |
| Anchorless links | Placeholder folder + shadow link | No leftover empty folders; verified visible in listings |
| Inno Setup | Self-installing exe | Mature uninstaller; handles a DLL locked by Explorer |
| Static CRT | VC++ Redistributable | Nothing extra to install |
