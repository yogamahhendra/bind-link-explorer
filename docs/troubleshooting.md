# Troubleshooting

## The menu items are missing

- On Windows 11, open **Show more options** (or press Shift+F10). The items are not in the compact menu.
- **Drop As** appears only after **Pick Bind Source**.
- **Remove BindLink** appears only on folders created by BindLinkExplorer.
- Nothing appears when several items or a file are selected.
- Check that the handler is registered:

  ```powershell
  Get-ItemProperty 'HKLM:\SOFTWARE\Classes\Directory\shellex\ContextMenuHandlers\BindLinkExplorer'
  ```

  If it is missing, reinstall.

## "Could not create the BindLink"

| Error text / code | Cause | Fix |
|---|---|---|
| Access is denied (`0x80070005`) | The API was called without SYSTEM rights, or the source folder cannot be read | Make sure the task service is running (`Get-Service Schedule`); check the source folder permissions |
| The parameter is incorrect (`0x80070057`) | A link already exists at that path | Remove it first in **Manage BindLinks** |
| Bind Links need Windows 11 24H2 or later | `bindfltapi.dll` does not export `CreateBindLink` | Update Windows |
| The operation timed out | The SYSTEM task did not finish within 60 s | Check Task Scheduler and the event log |

## A link shows "Inactive"

The link is stored but not present, usually because the source was not available when the machine booted.

1. Make sure the source folder exists and its drive is connected.
2. **Manage BindLinks → Recreate missing**.
3. If it still fails, check the boot task's history:

   ```powershell
   Get-ScheduledTaskInfo -TaskName 'BindLinkExplorer Restore'
   ```

   `LastTaskResult` is the number of links that could not be re-created.

## Links are gone after a restart

1. Confirm the boot task exists (elevated prompt):

   ```powershell
   schtasks /query /tn "BindLinkExplorer Restore" /v /fo list
   ```

2. If it is missing, reinstall, or run `"C:\Program Files\BindLinkExplorer\BindLinkExplorer.exe" install` from an elevated prompt.
3. Use **Recreate missing** to restore them now.

## A file disappeared from the source folder

A delete inside a link folder, or a delete of the link folder itself, acts on the source. Check the Recycle Bin and your backups. See [Limitations](limitations.md#1-inherent-to-windows-bind-links).

## The installer cannot replace files

Close **Manage BindLinks** and run the installer again. The installer closes it automatically when possible. If Explorer holds `BindLinkShell.dll`, the new DLL is put in place at the next restart.

## Collecting diagnostics

From an elevated prompt:

```powershell
Get-ItemProperty 'HKLM:\SOFTWARE\BindLinkExplorer\Links'
```

```powershell
fltmc instances -f bindflt
```

```powershell
schtasks /query /fo csv | Select-String BindLinkExplorer
```
