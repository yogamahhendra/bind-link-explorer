// BindLinkExplorer.exe
//   (no args)                    Manage BindLinks window
//   create "<source>" "<link>"   create a bind link and remember it   (admin)
//   remove "<link>"              remove a bind link, source untouched (admin)
//   install / uninstall          register / remove the boot task, uninstall also drops all links (installer)
// SYSTEM verbs: an admin caller re-runs them as SYSTEM through a one-shot task, because
// CreateBindLink/RemoveBindLink return E_ACCESSDENIED to elevated admins (verified on 10.0.26100.10248).
//   restore                      re-create remembered links (boot task; exit code = failures)
//   sys-create "<link>" "<source>" / sys-remove "<link>"   raw API call, exit code = HRESULT
//   unlink-all                   remove every remembered link (exit code = failures)
#include "core.h"
#include "task.h"
#include "resource.h"
#include <shellapi.h>
#include <shlobj.h>
#include <shlwapi.h>
#include <commctrl.h>
#include <algorithm>
#include <cstdio>

static bool g_noUi = false;  // BL_NO_UI=1: errors go to stderr (tests)

static int Fail(const std::wstring& msg) {
    if (g_noUi) fwprintf(stderr, L"%s\n", msg.c_str());
    else MessageBoxW(nullptr, msg.c_str(), L"BindLinkExplorer", MB_OK | MB_ICONERROR | MB_SETFOREGROUND);
    return 1;
}

static std::wstring ExePath() {
    wchar_t buf[MAX_PATH];
    GetModuleFileNameW(nullptr, buf, MAX_PATH);
    return buf;
}

static bool IsNotFound(HRESULT hr) {
    return hr == HRESULT_FROM_WIN32(ERROR_NOT_FOUND) || hr == HRESULT_FROM_WIN32(ERROR_FILE_NOT_FOUND) ||
           hr == HRESULT_FROM_WIN32(ERROR_PATH_NOT_FOUND);
}

static bool IsSystem() {
    HANDLE tok;
    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &tok)) return false;
    BYTE buf[SECURITY_MAX_SID_SIZE + sizeof(TOKEN_USER)];
    DWORD n;
    bool sys = GetTokenInformation(tok, TokenUser, buf, sizeof(buf), &n) &&
               IsWellKnownSid(reinterpret_cast<TOKEN_USER*>(buf)->User.Sid, WinLocalSystemSid);
    CloseHandle(tok);
    return sys;
}

static std::wstring Quote(const std::wstring& s) { return L"\"" + s + L"\""; }

static int CmdCreate(const std::wstring& srcIn, const std::wstring& linkIn) {
    std::wstring src = bl::FullPath(srcIn), link = bl::FullPath(linkIn);
    std::wstring err = bl::ValidateCreate(src, link);
    if (!err.empty()) return Fail(err);
    HRESULT hr = (HRESULT)RunAsSystem(ExePath(), L"sys-create " + Quote(link) + L" " + Quote(src));
    if (hr != S_OK) return Fail(L"Could not create the BindLink\n" + link + L"\n\n" + bl::ErrorText(hr));
    LSTATUS st = bl::SaveLink({ link, src });
    if (st != ERROR_SUCCESS) {
        RunAsSystem(ExePath(), L"sys-remove " + Quote(link));
        return Fail(L"Could not save the BindLink:\n" + bl::ErrorText(HRESULT_FROM_WIN32(st)));
    }
    SHChangeNotify(SHCNE_MKDIR, SHCNF_PATHW | SHCNF_FLUSH, link.c_str(), nullptr);
    return 0;
}

static int CmdRemove(const std::wstring& linkIn) {
    std::wstring link = bl::FullPath(linkIn);
    HRESULT hr = (HRESULT)RunAsSystem(ExePath(), L"sys-remove " + Quote(link));
    // An inactive link (e.g. source missing at boot) has nothing to remove; still forget it.
    if (hr != S_OK && !IsNotFound(hr) && bl::Exists(link))
        return Fail(L"Could not remove the BindLink\n" + link + L"\n\n" + bl::ErrorText(hr));
    bl::DeleteLink(link);
    SHChangeNotify(SHCNE_RMDIR, SHCNF_PATHW | SHCNF_FLUSH, link.c_str(), nullptr);
    // Seen when the source was deleted while linked: RemoveBindLink did not return. Bind links end at shutdown.
    if (hr == HRESULT_FROM_WIN32(ERROR_TIMEOUT))
        return Fail(L"Windows did not finish removing the BindLink\n" + link +
                    L"\n\nIt has been removed from the list and will be gone after the next restart.");
    return 0;
}

static std::vector<bl::Entry> SortedLinks(bool deepestFirst) {
    auto v = bl::LoadLinks();
    std::sort(v.begin(), v.end(), [=](auto& a, auto& b) { return deepestFirst ? a.link.size() > b.link.size() : a.link.size() < b.link.size(); });
    return v;
}

static int CmdRestore() {
    int failed = 0;
    for (auto& e : SortedLinks(false))  // parents before nested links
        if (!bl::Exists(e.link) && FAILED(bl::CreateLink(e.link, e.source))) ++failed;
    return failed;
}

static int CmdUnlinkAll() {
    int failed = 0;
    for (auto& e : SortedLinks(true))  // nested links must go first
        if (FAILED(bl::RemoveLink(e.link)) && bl::Exists(e.link)) ++failed;
    return failed;
}

// Close open Manage BindLinks windows so the uninstaller can delete the exe.
static void CloseManagers() {
    std::vector<HANDLE> procs;
    for (HWND w = nullptr; (w = FindWindowExW(nullptr, w, L"#32770", L"Manage BindLinks"));) {
        DWORD pid = 0;
        GetWindowThreadProcessId(w, &pid);
        if (pid == GetCurrentProcessId()) continue;
        if (HANDLE h = OpenProcess(SYNCHRONIZE, FALSE, pid)) procs.push_back(h);
        PostMessageW(w, WM_CLOSE, 0, 0);
    }
    for (HANDLE h : procs) {
        WaitForSingleObject(h, 5000);
        CloseHandle(h);
    }
}

static int CmdUninstall() {
    CloseManagers();
    RunAsSystem(ExePath(), L"unlink-all");
    bl::DeleteStore();
    HRESULT hr = DeleteRestoreTask();
    return FAILED(hr) ? Fail(L"Could not delete the restore task:\n" + bl::ErrorText(hr)) : 0;
}

// ---- Manage BindLinks window ----

// Runs this exe elevated and waits; returns its exit code, or -1 if UAC was cancelled.
static DWORD RunElevated(HWND owner, const std::wstring& args) {
    std::wstring exe = ExePath();
    SHELLEXECUTEINFOW sei{ sizeof(sei) };
    sei.fMask = SEE_MASK_NOCLOSEPROCESS;
    sei.hwnd = owner;
    sei.lpVerb = L"runas";
    sei.lpFile = exe.c_str();
    sei.lpParameters = args.c_str();
    sei.nShow = SW_SHOWNORMAL;
    if (!ShellExecuteExW(&sei) || !sei.hProcess) return (DWORD)-1;
    EnableWindow(owner, FALSE);
    while (MsgWaitForMultipleObjects(1, &sei.hProcess, FALSE, INFINITE, QS_ALLINPUT) == WAIT_OBJECT_0 + 1) {
        MSG m;
        while (PeekMessageW(&m, nullptr, 0, 0, PM_REMOVE)) { TranslateMessage(&m); DispatchMessageW(&m); }
    }
    EnableWindow(owner, TRUE);
    SetForegroundWindow(owner);
    DWORD code = (DWORD)-1;
    GetExitCodeProcess(sei.hProcess, &code);
    CloseHandle(sei.hProcess);
    return code;
}

static void FillList(HWND dlg) {
    HWND lv = GetDlgItem(dlg, IDC_LIST);
    ListView_DeleteAllItems(lv);
    int i = 0;
    for (auto& e : bl::LoadLinks()) {
        LVITEMW it{};
        it.mask = LVIF_TEXT;
        it.iItem = i;
        it.pszText = const_cast<wchar_t*>(e.link.c_str());
        ListView_InsertItem(lv, &it);
        ListView_SetItemText(lv, i, 1, const_cast<wchar_t*>(e.source.c_str()));
        ListView_SetItemText(lv, i, 2, const_cast<wchar_t*>(bl::Exists(e.link) ? L"Active" : L"Inactive"));
        ++i;
    }
}

static std::wstring SelectedLink(HWND dlg) {
    HWND lv = GetDlgItem(dlg, IDC_LIST);
    int i = ListView_GetNextItem(lv, -1, LVNI_SELECTED);
    if (i < 0) return L"";
    std::wstring buf(32768, L'\0');
    ListView_GetItemText(lv, i, 0, buf.data(), (int)buf.size());
    buf.resize(wcslen(buf.c_str()));
    return buf;
}

static INT_PTR CALLBACK ManagerProc(HWND dlg, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
    case WM_INITDIALOG: {
        HWND lv = GetDlgItem(dlg, IDC_LIST);
        ListView_SetExtendedListViewStyle(lv, LVS_EX_FULLROWSELECT | LVS_EX_DOUBLEBUFFER);
        RECT rc;
        GetClientRect(lv, &rc);
        int w = rc.right - GetSystemMetricsForDpi(SM_CXVSCROLL, GetDpiForWindow(dlg));
        const wchar_t* names[] = { L"Link", L"Source", L"Status" };
        int widths[] = { w * 42 / 100, w * 42 / 100, w - 2 * (w * 42 / 100) };
        for (int c = 0; c < 3; ++c) {
            LVCOLUMNW col{};
            col.mask = LVCF_TEXT | LVCF_WIDTH;
            col.pszText = const_cast<wchar_t*>(names[c]);
            col.cx = widths[c];
            ListView_InsertColumn(lv, c, &col);
        }
        FillList(dlg);
        return TRUE;
    }
    case WM_COMMAND:
        switch (LOWORD(wp)) {
        case IDC_REMOVE: {
            std::wstring link = SelectedLink(dlg);
            if (link.empty()) {
                MessageBoxW(dlg, L"Select a BindLink first.", L"Manage BindLinks", MB_OK | MB_ICONINFORMATION);
            } else {
                RunElevated(dlg, L"remove \"" + link + L"\"");
                FillList(dlg);
            }
            return TRUE;
        }
        case IDC_RECREATE: {
            DWORD failed = RunElevated(dlg, L"restore");
            FillList(dlg);
            std::wstring m;
            if (failed == (DWORD)-1 || failed == 0) {}  // UAC cancelled / all fine
            else if ((LONG)failed < 0) m = L"Could not recreate BindLinks:\n" + bl::ErrorText((HRESULT)failed);
            else m = std::to_wstring(failed) + L" BindLink(s) could not be recreated.\nCheck that their source folders exist.";
            if (!m.empty()) MessageBoxW(dlg, m.c_str(), L"Manage BindLinks", MB_OK | MB_ICONWARNING);
            return TRUE;
        }
        case IDC_REFRESH:
            FillList(dlg);
            return TRUE;
        case IDCANCEL:
            EndDialog(dlg, 0);
            return TRUE;
        }
        break;
    case WM_NOTIFY: {
        auto* nm = reinterpret_cast<NMHDR*>(lp);
        if (nm->idFrom == IDC_LIST && nm->code == NM_DBLCLK) {
            std::wstring link = SelectedLink(dlg);
            if (!link.empty()) ShellExecuteW(dlg, L"open", link.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
            return TRUE;
        }
        break;
    }
    }
    return FALSE;
}

int WINAPI wWinMain(HINSTANCE inst, HINSTANCE, PWSTR, int) {
    g_noUi = GetEnvironmentVariableW(L"BL_NO_UI", nullptr, 0) > 0;
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
    int argc = 0;
    PWSTR* argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    std::wstring cmd = argc > 1 ? argv[1] : L"";
    bool systemVerb = cmd == L"restore" || cmd == L"sys-create" || cmd == L"sys-remove" || cmd == L"unlink-all";
    int rc;
    if (systemVerb && !IsSystem()) rc = (int)RunAsSystem(ExePath(), PathGetArgsW(GetCommandLineW()));
    else if (cmd == L"sys-create" && argc == 4) rc = (int)bl::CreateLink(argv[2], argv[3]);
    else if (cmd == L"sys-remove" && argc == 3) rc = (int)bl::RemoveLink(argv[2]);
    else if (cmd == L"restore" && argc == 2) rc = CmdRestore();
    else if (cmd == L"unlink-all" && argc == 2) rc = CmdUnlinkAll();
    else if (cmd == L"create" && argc == 4) rc = CmdCreate(argv[2], argv[3]);
    else if (cmd == L"remove" && argc == 3) rc = CmdRemove(argv[2]);
    else if (cmd == L"install" && argc == 2) {
        HRESULT hr = RegisterRestoreTask(ExePath());
        rc = FAILED(hr) ? Fail(L"Could not register the restore task:\n" + bl::ErrorText(hr)) : 0;
    } else if (cmd == L"uninstall" && argc == 2) rc = CmdUninstall();
    else if (cmd.empty()) {
        INITCOMMONCONTROLSEX icc{ sizeof(icc), ICC_LISTVIEW_CLASSES };
        InitCommonControlsEx(&icc);
        rc = (int)DialogBoxW(inst, MAKEINTRESOURCEW(IDD_MANAGER), nullptr, ManagerProc);
    } else rc = Fail(L"Usage: BindLinkExplorer [create <source> <link> | remove <link> | restore | install | uninstall]");
    LocalFree(argv);
    CoUninitialize();
    return rc;
}
