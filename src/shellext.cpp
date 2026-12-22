// BindLinkShell.dll: Explorer context menu (folders and folder backgrounds), copy hook (blocks
// delete/move/rename of BindLinks) and icon overlay (marks BindLinks). One object serves all three.
// Runs inside explorer.exe unelevated; anything that needs admin goes to BindLinkExplorer.exe via UAC.
#include "core.h"
#include <shlobj.h>
#include <shellapi.h>
#include <shlwapi.h>
#include <new>

// {6F1C2B7E-4E5A-4C1B-9B7D-2A6E5C3F8D41}
static const CLSID CLSID_BindLinkShell = { 0x6f1c2b7e, 0x4e5a, 0x4c1b, { 0x9b, 0x7d, 0x2a, 0x6e, 0x5c, 0x3f, 0x8d, 0x41 } };
static const wchar_t kClsid[] = L"{6F1C2B7E-4E5A-4C1B-9B7D-2A6E5C3F8D41}";
static const wchar_t kTitle[] = L"BindLinkExplorer";

static HINSTANCE g_inst;
static long g_refs;  // live objects + server locks

static std::wstring ModuleDir() {
    wchar_t buf[MAX_PATH];
    GetModuleFileNameW(g_inst, buf, MAX_PATH);
    std::wstring p = buf;
    return p.substr(0, p.find_last_of(L'\\') + 1);
}

static void RunElevated(HWND owner, const std::wstring& args) {
    std::wstring exe = ModuleDir() + L"BindLinkExplorer.exe";
    SHELLEXECUTEINFOW sei{ sizeof(sei) };
    sei.hwnd = owner;
    sei.lpVerb = L"runas";
    sei.lpFile = exe.c_str();
    sei.lpParameters = args.c_str();
    sei.nShow = SW_SHOWNORMAL;
    ShellExecuteExW(&sei);  // UAC cancel is not an error
}

class ShellExt final : public IShellExtInit, public IContextMenu, public ICopyHookW, public IShellIconOverlayIdentifier {
    enum { PICK, DROP, REMOVE, COUNT };
    long ref_ = 1;
    std::wstring target_;  // the selected folder, or the folder whose background was clicked
    bool background_ = false;
    UINT offset_[COUNT] = {};

public:
    ShellExt() { InterlockedIncrement(&g_refs); }
    ~ShellExt() { InterlockedDecrement(&g_refs); }

    STDMETHODIMP QueryInterface(REFIID riid, void** ppv) override {
        if (riid == IID_IUnknown || riid == IID_IShellExtInit) *ppv = static_cast<IShellExtInit*>(this);
        else if (riid == IID_IContextMenu) *ppv = static_cast<IContextMenu*>(this);
        else if (riid == IID_IShellCopyHookW) *ppv = static_cast<ICopyHookW*>(this);
        else if (riid == IID_IShellIconOverlayIdentifier) *ppv = static_cast<IShellIconOverlayIdentifier*>(this);
        else { *ppv = nullptr; return E_NOINTERFACE; }
        AddRef();
        return S_OK;
    }
    STDMETHODIMP_(ULONG) AddRef() override { return InterlockedIncrement(&ref_); }
    STDMETHODIMP_(ULONG) Release() override {
        long r = InterlockedDecrement(&ref_);
        if (!r) delete this;
        return r;
    }

    STDMETHODIMP Initialize(PCIDLIST_ABSOLUTE folder, IDataObject* data, HKEY) override {
        target_.clear();
        background_ = !data;
        if (data) {
            FORMATETC fe = { CF_HDROP, nullptr, DVASPECT_CONTENT, -1, TYMED_HGLOBAL };
            STGMEDIUM sm;
            if (FAILED(data->GetData(&fe, &sm))) return E_FAIL;
            if (auto drop = static_cast<HDROP>(GlobalLock(sm.hGlobal))) {
                if (DragQueryFileW(drop, 0xFFFFFFFF, nullptr, 0) == 1) {  // single selection only
                    UINT n = DragQueryFileW(drop, 0, nullptr, 0);
                    std::wstring p(n + 1, L'\0');
                    DragQueryFileW(drop, 0, p.data(), n + 1);
                    p.resize(n);
                    if (bl::IsDir(p) || bl::IsStoredLink(bl::FullPath(p))) target_ = p;  // a broken link still needs Remove
                }
                GlobalUnlock(sm.hGlobal);
            }
            ReleaseStgMedium(&sm);
        } else if (folder) {
            PWSTR p = nullptr;
            if (SUCCEEDED(SHGetNameFromIDList(folder, SIGDN_FILESYSPATH, &p))) {
                target_ = p;
                CoTaskMemFree(p);
            }
        }
        return target_.empty() ? E_FAIL : S_OK;
    }

    STDMETHODIMP QueryContextMenu(HMENU menu, UINT index, UINT first, UINT last, UINT flags) override {
        for (auto& o : offset_) o = UINT_MAX;
        if ((flags & CMF_DEFAULTONLY) || last < first + COUNT) return MAKE_HRESULT(SEVERITY_SUCCESS, 0, 0);
        bool pick = !background_ && bl::IsDir(target_);
        bool drop = !bl::GetPicked().empty();
        bool remove = !background_ && bl::IsStoredLink(target_);
        if (!pick && !drop && !remove) return MAKE_HRESULT(SEVERITY_SUCCESS, 0, 0);

        UINT id = first, pos = index;
        InsertMenuW(menu, pos++, MF_BYPOSITION | MF_SEPARATOR, 0, nullptr);
        if (pick) {
            offset_[PICK] = id - first;
            InsertMenuW(menu, pos++, MF_BYPOSITION | MF_STRING, id++, L"Pick Bind Source");
        }
        if (drop) {
            HMENU sub = CreatePopupMenu();
            offset_[DROP] = id - first;
            AppendMenuW(sub, MF_STRING, id++, L"BindLink");
            InsertMenuW(menu, pos++, MF_BYPOSITION | MF_POPUP, (UINT_PTR)sub, L"Drop As");
        }
        if (remove) {
            offset_[REMOVE] = id - first;
            InsertMenuW(menu, pos++, MF_BYPOSITION | MF_STRING, id++, L"Remove BindLink");
        }
        InsertMenuW(menu, pos++, MF_BYPOSITION | MF_SEPARATOR, 0, nullptr);
        return MAKE_HRESULT(SEVERITY_SUCCESS, 0, id - first);
    }

    STDMETHODIMP InvokeCommand(CMINVOKECOMMANDINFO* ici) override {
        bool unicode = ici->cbSize == sizeof(CMINVOKECOMMANDINFOEX) && (ici->fMask & CMIC_MASK_UNICODE);
        if (unicode ? !IS_INTRESOURCE(reinterpret_cast<CMINVOKECOMMANDINFOEX*>(ici)->lpVerbW) : !IS_INTRESOURCE(ici->lpVerb))
            return E_FAIL;  // no string verbs
        UINT off = LOWORD(ici->lpVerb);
        if (off == offset_[PICK]) {
            bl::SetPicked(target_);
        } else if (off == offset_[DROP]) {
            std::wstring src = bl::FullPath(bl::GetPicked());
            std::wstring link = bl::MakeLinkPath(src, target_);
            std::wstring err = link.empty() ? L"A drive root cannot be a bind source. Pick a folder instead." : bl::ValidateCreate(src, link);
            if (!err.empty()) MessageBoxW(ici->hwnd, err.c_str(), kTitle, MB_OK | MB_ICONWARNING);  // before UAC
            else RunElevated(ici->hwnd, L"create \"" + src + L"\" \"" + link + L"\"");
        } else if (off == offset_[REMOVE]) {
            RunElevated(ici->hwnd, L"remove \"" + target_ + L"\"");
        } else {
            return E_FAIL;
        }
        return S_OK;
    }

    STDMETHODIMP GetCommandString(UINT_PTR, UINT, UINT*, CHAR*, UINT) override { return E_NOTIMPL; }

    // Copy hook: Explorer asks before it deletes, moves or renames a folder. Through a bind link a
    // delete reaches the source files, so refuse it for a link or for a folder that holds one.
    STDMETHODIMP_(UINT) CopyCallback(HWND hwnd, UINT func, UINT flags, PCWSTR srcFile, DWORD, PCWSTR, DWORD) override {
        if (func != FO_DELETE && func != FO_MOVE && func != FO_RENAME) return IDYES;
        std::wstring path = bl::FullPath(srcFile);
        for (auto& e : bl::LoadLinks()) {
            if (!bl::IsInside(e.link, path)) continue;
            if (!(flags & FOF_NOERRORUI) && !GetEnvironmentVariableW(L"BL_NO_UI", nullptr, 0)) {
                std::wstring msg = e.link.size() == path.size()
                    ? L"\"" + std::wstring(PathFindFileNameW(path.c_str())) + L"\" is a BindLink to:\n" + e.source +
                      L"\n\nTo protect the source files, a BindLink cannot be deleted, moved or renamed in Explorer."
                      L"\nUse Remove BindLink instead (right-click \u2192 Show more options)."
                    : L"This folder contains a BindLink:\n" + e.link +
                      L"\n\nRemove that BindLink first (right-click it \u2192 Show more options \u2192 Remove BindLink), then try again.";
                MessageBoxW(hwnd, msg.c_str(), kTitle, MB_OK | MB_ICONWARNING);
            }
            return IDNO;
        }
        return IDYES;
    }

    // Icon overlay: the first icon in this DLL on every stored link.
    STDMETHODIMP IsMemberOf(PCWSTR path, DWORD) override { return bl::IsStoredLink(path) ? S_OK : S_FALSE; }
    STDMETHODIMP GetOverlayInfo(PWSTR iconFile, int cch, int* index, DWORD* flags) override {
        if (!GetModuleFileNameW(g_inst, iconFile, cch)) return E_FAIL;
        *index = 0;
        *flags = ISIOI_ICONFILE | ISIOI_ICONINDEX;
        return S_OK;
    }
    STDMETHODIMP GetPriority(int* priority) override { *priority = 0; return S_OK; }
};

class Factory final : public IClassFactory {
public:
    STDMETHODIMP QueryInterface(REFIID riid, void** ppv) override {
        if (riid == IID_IUnknown || riid == IID_IClassFactory) { *ppv = this; return S_OK; }
        *ppv = nullptr;
        return E_NOINTERFACE;
    }
    STDMETHODIMP_(ULONG) AddRef() override { return 2; }  // static object
    STDMETHODIMP_(ULONG) Release() override { return 1; }
    STDMETHODIMP CreateInstance(IUnknown* outer, REFIID riid, void** ppv) override {
        *ppv = nullptr;
        if (outer) return CLASS_E_NOAGGREGATION;
        ShellExt* m = new (std::nothrow) ShellExt();
        if (!m) return E_OUTOFMEMORY;
        HRESULT hr = m->QueryInterface(riid, ppv);
        m->Release();
        return hr;
    }
    STDMETHODIMP LockServer(BOOL lock) override {
        lock ? InterlockedIncrement(&g_refs) : InterlockedDecrement(&g_refs);
        return S_OK;
    }
};
static Factory g_factory;

BOOL WINAPI DllMain(HINSTANCE inst, DWORD reason, void*) {
    if (reason == DLL_PROCESS_ATTACH) {
        g_inst = inst;
        DisableThreadLibraryCalls(inst);
    }
    return TRUE;
}

STDAPI DllGetClassObject(REFCLSID clsid, REFIID riid, void** ppv) {
    if (clsid != CLSID_BindLinkShell) { *ppv = nullptr; return CLASS_E_CLASSNOTAVAILABLE; }
    return g_factory.QueryInterface(riid, ppv);
}

STDAPI DllCanUnloadNow() { return g_refs == 0 ? S_OK : S_FALSE; }

static const std::wstring kClsidKey = std::wstring(L"Software\\Classes\\CLSID\\") + kClsid;
static const wchar_t* const kHandlerKeys[] = {
    L"Software\\Classes\\Directory\\shellex\\ContextMenuHandlers\\BindLinkExplorer",
    L"Software\\Classes\\Directory\\Background\\shellex\\ContextMenuHandlers\\BindLinkExplorer",
    L"Software\\Classes\\Directory\\shellex\\CopyHookHandlers\\BindLinkExplorer",
    // No leading space: sorts after OneDrive's " OneDrive1..7" so it stays within Explorer's overlay limit.
    L"Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\ShellIconOverlayIdentifiers\\BindLinkExplorer",
};

STDAPI DllRegisterServer() {
    wchar_t dll[MAX_PATH];
    GetModuleFileNameW(g_inst, dll, MAX_PATH);
    LSTATUS st = bl::SetRegString(HKEY_LOCAL_MACHINE, kClsidKey, nullptr, kTitle);
    if (!st) st = bl::SetRegString(HKEY_LOCAL_MACHINE, kClsidKey + L"\\InprocServer32", nullptr, dll);
    if (!st) st = bl::SetRegString(HKEY_LOCAL_MACHINE, kClsidKey + L"\\InprocServer32", L"ThreadingModel", L"Apartment");
    for (auto key : kHandlerKeys)
        if (!st) st = bl::SetRegString(HKEY_LOCAL_MACHINE, key, nullptr, kClsid);
    SHChangeNotify(SHCNE_ASSOCCHANGED, SHCNF_IDLIST, nullptr, nullptr);
    return HRESULT_FROM_WIN32(st);
}

STDAPI DllUnregisterServer() {
    for (auto key : kHandlerKeys) RegDeleteTreeW(HKEY_LOCAL_MACHINE, key);
    RegDeleteTreeW(HKEY_LOCAL_MACHINE, kClsidKey.c_str());
    SHChangeNotify(SHCNE_ASSOCCHANGED, SHCNF_IDLIST, nullptr, nullptr);
    return S_OK;
}
