# User Guide

## 1. Requirements

- Windows 11 x64, version 24H2 (build 26100) or later.
- An administrator account. Each create or remove asks for UAC approval.

## 2. Installing

1. Run `BindLinkExplorer-Setup-1.0.0.exe` and approve the UAC prompt.
2. Follow the wizard.

The installer:

- copies `BindLinkExplorer.exe` and `BindLinkShell.dll` to `C:\Program Files\BindLinkExplorer`;
- registers the Explorer context menu;
- creates the boot task `BindLinkExplorer Restore`;
- adds **Manage BindLinks** to the Start menu.

Silent install for deployment:

```powershell
BindLinkExplorer-Setup-1.0.0.exe /VERYSILENT /SUPPRESSMSGBOXES /NORESTART
```

## 3. Creating a bind link

On Windows 11, the items are under **Show more options**, or press **Shift+F10**.

1. Right-click the folder you want to share, for example `D:\Projects` → **Pick Bind Source**.
2. Right-click the target folder (for example `C:\ClaudeWorkspace`), or the empty area inside it → **Drop As** → **BindLink**.
3. Approve the UAC prompt.

`C:\ClaudeWorkspace\Projects` now shows the contents of `D:\Projects`. The picked source stays picked, so you can drop it into several folders.

The link is **read-write**: anything created, changed or deleted inside it happens in the source folder.

## 4. Removing a bind link

> **Never delete a bind link folder with Delete or Shift+Delete.** Explorer sees an ordinary folder and deletes the files inside it, and those deletes reach the **source folder**.

Remove a link safely in one of two ways:

- Right-click the link folder → **Remove BindLink** → approve UAC.
- Start → **Manage BindLinks** → select the row → **Remove** → approve UAC.

Only the link is removed. The source folder and its files stay as they are.

## 5. Manage BindLinks

Start → **Manage BindLinks**.

| Column | Meaning |
|---|---|
| Link | The virtual folder |
| Source | The real folder |
| Status | **Active**: the link works. **Inactive**: it is stored but not present (for example, the source drive was missing at boot) |

| Button | Action |
|---|---|
| Remove | Removes the selected link (UAC) |
| Recreate missing | Re-creates every Inactive link (UAC) and reports any that still fail |
| Refresh | Reloads the list |
| Double-click a row | Opens the link in Explorer |

## 6. After a restart

Windows drops every bind link at shutdown. The `BindLinkExplorer Restore` task re-creates them at boot, before sign-in. If a source was not available at that moment (USB drive, network share, a drive mounted later), the link shows as **Inactive**. Use **Recreate missing** once the source is back.

## 7. Uninstalling

Settings → Apps → Installed apps → **BindLinkExplorer** → Uninstall, or run `unins000.exe` in the install folder.

The uninstaller closes any open Manage BindLinks window, removes every bind link (source folders are kept), deletes the stored list and the boot task, and unregisters the context menu. If Explorer still has the shell extension loaded, `BindLinkShell.dll` is deleted at the next restart.

Silent uninstall:

```powershell
"C:\Program Files\BindLinkExplorer\unins000.exe" /VERYSILENT /SUPPRESSMSGBOXES /NORESTART
```
