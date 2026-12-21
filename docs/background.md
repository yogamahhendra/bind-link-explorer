# Project Background

## 1. The problem

BindLinkExplorer exists to give **Claude Desktop Cowork** access to folders spread across several Windows drives, without moving or duplicating any data.

A typical machine:

```text
D:\
├── Projects\
├── Laravel\
└── React\

E:\
├── Documents\
├── Database\
└── Backups\

C:\
└── Users\<Username>\ClaudeWorkspace\
```

Cowork works inside its own workspace. Folders outside that workspace cannot always be browsed through Cowork's file navigation. Claude may be able to read a specific folder through the access mechanisms available, but that folder is not guaranteed to appear and be navigable in the workspace sidebar.

The consequences:

| Impact | Why it hurts |
|---|---|
| Folders must be moved into the workspace | The original project layout breaks; other tools lose their paths |
| Files must be duplicated | Wasted disk space |
| Copies drift out of sync | Changes in a copy never reach the original, and vice versa |
| Many locations are hard to manage | Working across projects on different drives becomes tedious |

## 2. The solution found

An investigation in Anthropic GitHub issue #25092 surfaced an approach based on the **Windows Bind Filter** (`bindfltapi.dll`) and its `CreateBindLink` function.

A bind link makes a folder appear at a second, virtual location without moving or copying the data. The mapping is done by the file system filter driver `bindflt.sys`, not by an NTFS reparse point, so to applications the mapped folder looks like an ordinary directory.

## 3. Why not a symbolic link or a junction?

| Method | Mechanism | Notes |
|---|---|---|
| Copy | Physical copy | Duplicates data, drifts out of sync |
| Hard link | Extra NTFS entry for the same file | Files only, not directories |
| Junction | NTFS reparse point | Applications can see it is a link |
| Symbolic link | NTFS reparse point | Applications can see it is a link; often needs extra rights |
| **Bind link** | **Mapping by the Windows Bind Filter** | **Looks like an ordinary directory** |

Cowork runs its environment on virtiofs. In that environment, ordinary junctions and symbolic links do not give the behaviour needed. A bind link was chosen because the mapped folder presents itself as a plain directory.

> **Note:** compatibility of bind links with Cowork/virtiofs has not been tested in this project. What has been verified is the bind link behaviour on Windows itself (see [Testing](development.md#5-testing)).

## 4. Goal

Build a native Windows application that makes managing bind links as easy as [Link Shell Extension](https://schinagl.priv.at/nt/hardlinkshellext/linkshellextension.html) makes managing junctions. Users should not need a terminal, scripts or configuration files.

Workflow:

1. Right-click the source folder → **Pick Bind Source**.
2. Open the target workspace folder.
3. Right-click → **Drop As → BindLink**.
4. The virtual folder is available in the workspace.

## 5. Principles

| Principle | Meaning |
|---|---|
| No file duplication | Files and folders are never copied |
| No data migration | Data stays where it is |
| Native Windows | C++, Win32 and COM only |
| Explorer integration | Everyday operations from the Explorer context menu |
| Simple workflow | Feels like Link Shell Extension |
| Safe removal | Removing a link never deletes source data |
| Minimal dependencies | No .NET, Electron, Python or VC++ Redistributable |

## 6. Before and after

**Before**: folders scattered across drives.

```text
D:\Projects
E:\Documents
C:\ClaudeWorkspace
```

**After**: one workspace, several sources, no duplication.

```text
C:\ClaudeWorkspace\
├── Projects\    (bind link → D:\Projects)
└── Documents\   (bind link → E:\Documents)
```

BindLinkExplorer is not a shortcut or junction maker. It bridges local Windows folders into a single workspace structure that Claude Desktop Cowork can reach.

## 7. Findings during development

Some facts differ from the official documentation or from the original workaround:

1. **SYSTEM is required, not Administrator.** Microsoft documents `CreateBindLink` as requiring Administrator rights. On Windows 11 build 26100+ (tested with `bindflt.sys` 10.0.26100.10248), an elevated administrator gets `E_ACCESSDENIED` (0x80070005), even with `SeLoadDriverPrivilege` enabled. The same call succeeds as SYSTEM. See [Privilege model](architecture.md#4-privilege-model).
2. **Links do not persist.** A bind link disappears at shutdown or restart. BindLinkExplorer stores its links and re-creates them at boot.
3. **Official API vs. workaround.** This project uses the documented `CreateBindLink` / `RemoveBindLink` API (`bindlink.h`), exported by `bindfltapi.dll`. That API is different from the lower-level `BfSetupFilter` calls a workaround may use.
4. **Read-only is not supported yet.** Links are always read-write. See [Limitations](limitations.md).
