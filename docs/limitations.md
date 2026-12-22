# Limitations and Known Issues

## 1. Inherent to Windows bind links

| Limitation | Impact | Mitigation |
|---|---|---|
| Deleting through a link deletes the source | Any recursive delete of a link folder removes the source files | Explorer refuses it (copy hook). Command-line tools, scripts and other programs are **not** blocked |
| Links have no link attribute | `dir`, robocopy, Git and backup tools treat them as ordinary folders | Explorer shows a chain badge; **Manage BindLinks** lists them |
| Deleting the source while linked | The link stays listed but cannot be opened; `RemoveBindLink` does not return | Remove the link first. If it happened, **Remove BindLink** forgets it and a restart clears it |
| Not persistent | Every link disappears at shutdown | Boot task re-creates them; **Recreate missing** for any left Inactive |
| Requires SYSTEM | Every operation needs UAC plus a SYSTEM task | Handled automatically |
| Windows 11 24H2+ only | Not available on Windows 10 or older Windows 11 | Installer refuses older builds |
| No official enumeration API | Windows cannot list existing bind links | BindLinkExplorer keeps its own list; links made by other tools are not shown |
| Nested links | Must be removed deepest first | Uninstall and restore order links by depth |
| Backup, sync and indexing tools | The same data is seen twice (source and link) | Exclude link folders in those tools |

## 2. Current scope of BindLinkExplorer

| Not supported | Notes |
|---|---|
| Read-only links (`CREATE_BIND_LINK_FLAG_READ_ONLY`) | Every link is read-write |
| Merged links (`CREATE_BIND_LINK_FLAG_MERGED`) and exception paths | Not exposed |
| File (non-folder) links | Folders only |
| Drive roots as source | Refused; pick a folder |
| Custom link names | The link takes the source folder's name |
| Windows 11 top-level context menu | Items are under **Show more options**; needs a signed MSIX sparse package |
| Network sources at boot | SYSTEM usually cannot reach shares before sign-in; use **Recreate missing** |
| Paths longer than `MAX_PATH` in Explorer | The exe is long-path aware; Explorer's shell extension follows Explorer's limits |
| Localization | English UI only |
| Overlay slots | Windows shows about 11 third-party overlays; the BindLink badge sorts after OneDrive's, so overlays named later (for example Link Shell Extension's symbolic link arrow) can be hidden |

## 3. Not yet verified

| Item | Status |
|---|---|
| Restore after a real restart | Boot task registration and the `restore` verb as SYSTEM are tested; a full reboot cycle has not been run in the test suite |
| Claude Desktop Cowork / virtiofs | The motivating use case; not yet tested |
| Recycle Bin on a link | Refused by the copy hook (tested through `IFileOperation`); what Windows would do without the hook was not measured |
| Pressing Delete in Explorer by hand | The copy hook is tested through `IFileOperation`, the API Explorer uses; a manual key press was not automated |
