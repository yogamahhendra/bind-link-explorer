# BindLinkExplorer Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** A Link Shell Extension–style Explorer context menu for Windows Bind Links (`bindfltapi.dll`): Pick Bind Source, Drop As → BindLink, Remove BindLink, and a small Manage BindLinks window.

**Architecture:** One static core library (paths, validation, Bind Link API, registry store) shared by `BindLinkExplorer.exe` (manager window + elevated command verbs + boot restore) and `BindLinkShell.dll` (IContextMenu shell extension). Explorer stays unelevated; each create/remove runs `BindLinkExplorer.exe` through one UAC prompt. A SYSTEM scheduled task (Task Scheduler COM) re-creates stored links at boot, because bind links do not survive shutdown.

**Tech Stack:** C++20, MSVC (VS 2022 Build Tools, x64), CMake, Win32 + COM, static CRT, Inno Setup 6 for the installer.

**Spec:** the design approved in chat on 2026-12-21, recorded in "Design" below.

## Design (approved)

- **Why:** create and remove Bind Links as easily as LSE junctions, from Explorer, without opening an app.
- **Facts it rests on (Microsoft docs + this machine):** `bindfltapi.dll` (10.0.26100) exports `CreateBindLink(virtualPath, backingPath, flags, exceptionCount, exceptionPaths)` and `RemoveBindLink(virtualPath)`. Docs say both need Administrator (in practice: SYSTEM, see below). Links are system-wide and last until removed or shutdown. A virtual path that does not exist on disk is an "anchorless" link; its parent must exist. Deleting through a link deletes the backing (source) content.
- **Found while building (overrides the docs):** on 10.0.26100.10248 both calls return `E_ACCESSDENIED` (0x80070005) to an elevated admin, even with `SeLoadDriverPrivilege` enabled, and succeed as SYSTEM. So every API call runs in a SYSTEM process: the elevated process registers a one-shot task (Task Scheduler COM, SDDL `D:P(A;;FA;;;SY)(A;;FA;;;BA)`), runs it, reads the exit code (= the API's HRESULT) and deletes it. Other observed codes: duplicate link `0x80070057`, removing a non-link `0x80070490`. Anchorless links do show up when their parent folder is listed, so no placeholder folder is needed.
- **Approaches considered:**
  - A (picked): one UAC prompt per create/remove; SYSTEM is reached only from that elevated process (one-shot task) and by the boot restore task. Secure: nothing can create links without consent.
  - B (rejected): a user-triggerable SYSTEM task with no UAC. Any process running as the user could bind over `C:\Windows\System32`; equivalent to a UAC bypass.
  - Installer: Inno Setup (picked; proper uninstaller, handles DLL locked by Explorer) vs. self-installing exe (more custom code to get wrong).
- **UX:**
  - Right-click a folder → `Pick Bind Source` (stored per user).
  - Right-click a folder, or the empty area inside one → `Drop As` ▸ `BindLink`. Shown only when a source is picked. Creates `<target>\<source folder name>`. Refused with a message if that name already exists (never shadows existing content) or the source is a drive root.
  - Right-click a folder that is a registered BindLink → `Remove BindLink`. The source folder is untouched.
  - Start Menu → `Manage BindLinks`: list of Link / Source / Status (Active, Inactive) with Remove, Recreate missing, Refresh; double-click opens the link.
  - On Windows 11 the items live under "Show more options", as with LSE (top-level menu needs a signed MSIX: out of scope).
- **Non-goals:** read-only/merged flags, exception paths, file (non-folder) links, network-source restore at boot, top-level Win11 menu, localization.

## Global Constraints

- Windows 11 x64, build ≥ 26100. Load `CreateBindLink`/`RemoveBindLink` at runtime from `bindfltapi.dll` (`LOAD_LIBRARY_SEARCH_SYSTEM32`); missing export → message "Bind Links need Windows 11 24H2 or later."
- Native only: no .NET, no Electron, no third-party libraries. Static CRT (`CMAKE_MSVC_RUNTIME_LIBRARY = MultiThreaded$<$<CONFIG:Debug>:Debug>`), so no VC++ redist.
- UI text in English, labels exactly: `Pick Bind Source`, `Drop As`, `BindLink`, `Remove BindLink`, `Manage BindLinks`.
- Link store: `HKLM\SOFTWARE\BindLinkExplorer\Links`, REG_SZ, value name = link (virtual) path, data = source (backing) path. Picked source: `HKCU\Software\BindLinkExplorer`, value `PickedSource`.
- Scheduled task name `BindLinkExplorer Restore`, principal SYSTEM, boot trigger, action `BindLinkExplorer.exe restore`.
- Shell extension CLSID `{6F1C2B7E-4E5A-4C1B-9B7D-2A6E5C3F8D41}`, registered under `Directory\shellex\ContextMenuHandlers\BindLinkExplorer` and `Directory\Background\shellex\ContextMenuHandlers\BindLinkExplorer`.
- Never delete user data: removal only calls `RemoveBindLink`; any directory we remove must already be empty.
- Not a git repo: no commit steps.

## Review Focus

1. Paths with spaces and non-ASCII characters (e.g. `Data Saya\Fotö`) must survive the elevated command line → Task 3 e2e uses such a path.
2. Source deleted, or its drive missing, after linking → restore skips it, manager shows Inactive, Remove still clears the entry → Task 3 e2e.
3. Dropping a source into itself or a subfolder of itself → refused before UAC → Task 1 unit test.
4. Picked source deleted before Drop → refused with a message, no broken link → Task 1 unit test.
5. Multi-selection or a file selected → no BindLink items (never act on just the first item silently) → Task 5 menu test.

---

## File Structure

```
CMakeLists.txt              targets: blcore (static), BindLinkExplorer (WIN32 exe), BindLinkShell (DLL), test_core; ctest
src/core.h, src/core.cpp    paths, validation, Bind Link API, registry store, picked source, ErrorText
src/task.h, src/task.cpp    Task Scheduler COM: register/delete restore task
src/main.cpp                exe entry: command verbs + Manage BindLinks dialog
src/app.rc, src/resource.h  manager dialog resource
src/app.manifest            asInvoker, common controls v6, PerMonitorV2
src/shellext.cpp/.def       IShellExtInit + IContextMenu, class factory, Dll* exports, (un)registration
tests/test_core.cpp         unit tests (no admin) + `--system` real-link integration + `--menu` shell ext test
tests/e2e.ps1               elevated end-to-end of exe verbs
installer/BindLinkExplorer.iss
```

### Task 1: Core paths + validation (no admin)

**Files:** Create `CMakeLists.txt`, `src/core.h`, `src/core.cpp`, `tests/test_core.cpp`

**Interfaces — Produces (namespace `bl`):**
- `std::wstring FullPath(const std::wstring& p)` — `GetFullPathNameW`, trailing `\` stripped except for a root.
- `bool IsInside(const std::wstring& child, const std::wstring& parent)` — case-insensitive; true when equal or `child` starts with `parent + L"\\"`.
- `std::wstring MakeLinkPath(const std::wstring& src, const std::wstring& targetDir)` — `targetDir\<leaf of src>`; `L""` when `src` is a drive root.
- `std::wstring ValidateCreate(const std::wstring& src, const std::wstring& link)` — `L""` if OK, else a user message. Checks in order: src is an existing directory; src is not a root; link's parent is an existing directory; link does not exist; link not inside src; link not already in the store.

- [ ] **Step 1:** Write `tests/test_core.cpp` (plain `main`, `CHECK(expr)` macro that prints file:line and counts failures, exit code = failures). Tests use a fresh dir under `%TEMP%\bl_test_<pid>`:
  - `MakeLinkPath(L"C:\\a\\Src", L"D:\\T") == L"D:\\T\\Src"`; `MakeLinkPath(L"D:\\", L"C:\\T") == L""`
  - `IsInside(L"C:\\A\\b", L"c:\\a")`, `!IsInside(L"C:\\Ab", L"C:\\A")`, `IsInside(L"C:\\A", L"C:\\A")`
  - `ValidateCreate(missingDir, x)` non-empty; `ValidateCreate(src, existingName)` non-empty; `ValidateCreate(src, src + L"\\sub")` non-empty; `ValidateCreate(src, tmp + L"\\noParent\\x")` non-empty; `ValidateCreate(src, tmp + L"\\Link")` empty.
- [ ] **Step 2:** `cmake -S . -B build -G "Visual Studio 17 2022" -A x64 && cmake --build build --config Release` → fails to link (functions undefined).
- [ ] **Step 3:** Implement the four functions in `src/core.cpp`.
- [ ] **Step 4:** `ctest --test-dir build -C Release --output-on-failure` → `test_core` passes.

### Task 2: Bind Link API + registry store, proven with a real link

**Files:** Modify `src/core.h`, `src/core.cpp`, `tests/test_core.cpp`

**Interfaces — Produces:**
- `HRESULT CreateLink(const std::wstring& link, const std::wstring& src)` — `CreateBindLink(link, src, 0 /*NONE*/, 0, nullptr)`.
- `HRESULT RemoveLink(const std::wstring& link)`.
- `struct Entry { std::wstring link, source; };` `std::vector<Entry> LoadLinks();` `bool IsStoredLink(const std::wstring& link);` `LSTATUS SaveLink(const Entry&);` `LSTATUS DeleteLink(const std::wstring& link);` `LSTATUS DeleteStore();`
- `std::wstring GetPicked();` `void SetPicked(const std::wstring& src);`
- `std::wstring ErrorText(HRESULT hr)` — `FormatMessageW`, falls back to `0x%08X`.

- [ ] **Step 1:** Add `--system` mode to `test_core` (run as SYSTEM through a throwaway task) (skipped without the flag): make `src\f.txt` = "hi"; `CreateLink(tmp\L, src)` returns `S_OK`; reading `tmp\L\f.txt` gives "hi"; `FindFirstFileW(tmp\*)` lists `L`; writing `tmp\L\new.txt` creates `src\new.txt`; `CreateLink` on the same link again fails; `RemoveLink` returns `S_OK`; afterwards `tmp\L` does not exist and `src\f.txt`, `src\new.txt` still exist. Store: `SaveLink`/`IsStoredLink`/`LoadLinks`/`DeleteLink` round-trip with a test-only value name.
- [ ] **Step 2:** Run as SYSTEM via `tests\e2e.ps1` (elevated) → fails to link.
- [ ] **Step 3:** Implement. The API is resolved once per process via `LoadLibraryExW(L"bindfltapi.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32)`.
- [ ] **Step 4:** Rerun elevated → all pass. If `FindFirstFileW` does **not** list an anchorless link, switch to an empty placeholder directory (create before `CreateLink`, `RemoveDirectoryW` after `RemoveLink`) and record that here.

### Task 3: Exe command verbs + boot restore task

**Files:** Create `src/main.cpp`, `src/task.h`, `src/task.cpp`, `src/app.manifest`, `tests/e2e.ps1`; modify `CMakeLists.txt`

**Interfaces:**
- Consumes: all of `bl::` above.
- Produces (command line, parsed with `CommandLineToArgvW`; exit code 0 = OK):
  - `create "<src>" "<link>"` — `ValidateCreate` → `CreateLink` → `SaveLink` → `SHChangeNotify(SHCNE_MKDIR, SHCNF_PATHW, link)`. Failure: `MessageBoxW` with the reason, exit 1.
  - `remove "<link>"` — `RemoveLink`; on failure, if the link path no longer exists treat as already gone, else message + exit 1. Then `DeleteLink`, `SHChangeNotify(SHCNE_RMDIR, ...)`.
  - `restore` — for each stored entry whose link path does not exist: `CreateLink`. No UI. Exit code = number of failures.
  - `install` — `RegisterRestoreTask(exePath)`. `uninstall` — `unlink-all` (as SYSTEM), `DeleteStore()`, `DeleteRestoreTask()`.
  - SYSTEM verbs `sys-create`, `sys-remove`, `restore`, `unlink-all`: an admin caller re-runs them through `RunAsSystem(exePath, args)` (one-shot task, exit code passed back).
  - no arguments — Manage BindLinks dialog (Task 4).
- `HRESULT RegisterRestoreTask(const std::wstring& exePath); HRESULT DeleteRestoreTask();` — `ITaskService` → root folder → `TASK_CREATE_OR_UPDATE`, user `S-1-5-18`, `TASK_LOGON_SERVICE_ACCOUNT`, `TASK_RUNLEVEL_HIGHEST`, boot trigger, no battery conditions, time limit `PT5M`.

- [ ] **Step 1:** Write `tests/e2e.ps1` (run elevated; writes PASS/FAIL lines to a log): with src `%TEMP%\bl e2e\Data Saya\Fotö` containing `a.txt`, target `%TEMP%\bl e2e\Target`:
  - `create` → exit 0, `Target\Fotö\a.txt` readable, entry in HKLM store.
  - `create` again → exit 1 (shows message; script closes it via timeout — run with env `BL_NO_UI=1` so errors go to stderr instead of a message box).
  - `sys-remove` behind the store's back, then `restore` → exit 0 and `a.txt` readable again.
  - Rename src away, `RemoveLink`, `restore` → exit 1; `remove` → exit 0 and entry gone; src renamed back intact.
  - `install` → `schtasks /query /tn "BindLinkExplorer Restore" /xml` shows SYSTEM + BootTrigger; `uninstall` → task gone, store key gone.
- [ ] **Step 2:** Run it elevated → fails (exe missing).
- [ ] **Step 3:** Implement `main.cpp` verbs and `task.cpp`. `BL_NO_UI=1` env switches message boxes to `stderr` (test hook, one helper `Fail(msg)`).
- [ ] **Step 4:** Rerun elevated → all PASS.

### Task 4: Manage BindLinks window

**Files:** Create `src/app.rc`, `src/resource.h`; modify `src/main.cpp`

- [ ] **Step 1:** `DIALOGEX` (resizable not needed, ~480×260 DLU) with a report-view ListView (columns Link, Source, Status) and buttons Remove, Recreate missing, Refresh, Close. Status = `Active` if the link path exists, else `Inactive`. Remove → elevated `remove` of the selected link via `ShellExecuteExW` verb `runas` + `SEE_MASK_NOCLOSEPROCESS`, wait, refresh. Recreate missing → elevated `restore`, wait, refresh, and show "N link(s) could not be recreated" if the exit code > 0. Double-click → open the link in Explorer.
- [ ] **Step 2:** Verify by hand after Task 3's e2e `create`: start the exe, see the row Active; Remove → UAC → row gone; source intact. Screenshot as evidence.

### Task 5: Explorer context menu (BindLinkShell.dll)

**Files:** Create `src/shellext.cpp`, `src/shellext.def`; modify `CMakeLists.txt`, `tests/test_core.cpp`

**Interfaces:**
- Consumes: `bl::GetPicked/SetPicked/IsStoredLink/MakeLinkPath/ValidateCreate`.
- Produces: exports `DllGetClassObject`, `DllCanUnloadNow`, `DllRegisterServer`, `DllUnregisterServer`; registration under `HKLM\Software\Classes` (InprocServer32, `ThreadingModel=Apartment`, plus the two ContextMenuHandlers keys).

- [ ] **Step 1:** Add `--menu <dllPath>` mode to `test_core`: load the DLL, `DllGetClassObject` → `IClassFactory` → `IShellExtInit`; build data objects with `SHCreateItemFromParsingName` + `BindToHandler(BHID_DataObject)` (multi-select via `SHCreateShellItemArrayFromIDLists`). Collect menu strings (recursing into submenus) after `QueryContextMenu`:
  - folder, nothing picked → exactly `{Pick Bind Source}`
  - folder, picked set → contains `Drop As` with submenu `BindLink`
  - stored-link folder → contains `Remove BindLink`
  - background of folder (`Initialize(pidlFolder, nullptr, nullptr)`), picked set → `Drop As`
  - two folders selected, or one file → no items
  - Saves and restores the user's real `PickedSource`.
- [ ] **Step 2:** Run `test_core --menu build\Release\BindLinkShell.dll` → fails.
- [ ] **Step 3:** Implement. `Initialize`: background → target = folder path; selection → only if exactly one item and it is a directory. `QueryContextMenu`: skip on `CMF_DEFAULTONLY`; items bracketed by separators. `InvokeCommand` (offsets only, `E_FAIL` for string verbs): Pick → `SetPicked`; Drop → `link = MakeLinkPath(picked, target)`, `ValidateCreate` (message box on failure, no UAC), else `ShellExecuteExW runas BindLinkExplorer.exe create "<src>" "<link>"` from the DLL's own directory, no wait; Remove → `runas ... remove "<link>"`.
- [ ] **Step 4:** Rerun → all pass.

### Task 6: Installer + real Explorer check

**Files:** Create `installer/BindLinkExplorer.iss`

- [ ] **Step 1:** Inno script: `AppName=BindLinkExplorer`, `ArchitecturesAllowed=x64compatible`, `ArchitecturesInstallIn64BitMode=x64compatible`, `PrivilegesRequired=admin`, `MinVersion=10.0.26100`, `DefaultDirName={autopf}\BindLinkExplorer`, output `dist\BindLinkExplorer-Setup.exe`. Files: exe; DLL with `regserver restartreplace uninsrestartdelete`. `CloseApplications=yes` + `CloseApplicationsFilter=*.exe` closes an open manager window (never Explorer); `uninstall` closes manager windows itself (no `uninsrestartdelete` on the exe: a reinstall before reboot would lose it). Icon: `{autoprograms}\Manage BindLinks`. `[Run]` exe `install` (runhidden); `[UninstallRun]` exe `uninstall` (runhidden).
- [ ] **Step 2:** `ISCC installer\BindLinkExplorer.iss` → setup exe built.
- [ ] **Step 3:** Install silently (`/VERYSILENT`, elevated). Check: files in Program Files, task exists, CLSID registered. In Explorer (Show more options): Pick a folder, Drop As → BindLink in another folder, approve UAC, open the new folder and see the source files, Remove BindLink, source intact. Screenshots as evidence.
- [ ] **Step 4:** Uninstall silently → files, task, store and menu entries gone.
