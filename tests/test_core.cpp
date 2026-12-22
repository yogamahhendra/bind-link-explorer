// test_core                 unit tests (no admin)
// test_core --system        real bind link + HKLM store (must run as SYSTEM: the API refuses admins)
// test_core --menu <dll>    shell extension in-process: menu items, copy hook, overlay (link cases only when elevated)
// test_core --fileop <dir>  Explorer-style recycle/delete/rename via IFileOperation must all be refused
//                           (uses the registered copy hook, so the current build must be installed)
#include "core.h"
#include <shlobj.h>
#include <wrl/client.h>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>

using Microsoft::WRL::ComPtr;

static int g_fail = 0;
#define CHECK(x) do { if (!(x)) { ++g_fail; wprintf(L"FAIL %hs:%d: %hs\n", __FILE__, __LINE__, #x); } } while (0)

static void WriteText(const std::wstring& p, const char* s) { std::ofstream(p, std::ios::binary) << s; }
static std::string ReadText(const std::wstring& p) {
    std::ifstream f(p, std::ios::binary);
    return std::string(std::istreambuf_iterator<char>(f), {});
}
static bool Listed(const std::wstring& dir, const std::wstring& name) {
    WIN32_FIND_DATAW fd;
    HANDLE h = FindFirstFileW((dir + L"\\*").c_str(), &fd);
    bool found = false;
    if (h == INVALID_HANDLE_VALUE) return false;
    do found |= name == fd.cFileName; while (FindNextFileW(h, &fd));
    FindClose(h);
    return found;
}

static void UnitTests(const std::wstring& tmp) {
    CHECK(bl::MakeLinkPath(L"C:\\a\\Src", L"D:\\T") == L"D:\\T\\Src");
    CHECK(bl::MakeLinkPath(L"C:\\a\\Src\\", L"D:\\") == L"D:\\Src");
    CHECK(bl::MakeLinkPath(L"D:\\", L"C:\\T").empty());
    CHECK(bl::IsInside(L"C:\\A\\b", L"c:\\a"));
    CHECK(!bl::IsInside(L"C:\\Ab", L"C:\\A"));
    CHECK(bl::IsInside(L"C:\\A", L"C:\\A"));
    CHECK(bl::IsInside(L"C:\\A", L"C:\\"));

    std::wstring src = tmp + L"\\Src", tgt = tmp + L"\\Tgt";
    CreateDirectoryW(src.c_str(), nullptr);
    CreateDirectoryW(tgt.c_str(), nullptr);
    CreateDirectoryW((tgt + L"\\Taken").c_str(), nullptr);
    CHECK(!bl::ValidateCreate(tmp + L"\\Missing", tgt + L"\\Missing").empty());  // picked source deleted
    CHECK(!bl::ValidateCreate(src, tgt + L"\\Taken").empty());                  // never shadow existing content
    CHECK(!bl::ValidateCreate(src, src + L"\\Src").empty());                    // into itself
    CHECK(!bl::ValidateCreate(src, tmp + L"\\NoParent\\Src").empty());
    CHECK(!bl::ValidateCreate(L"C:\\", tgt + L"\\C").empty());
    CHECK(bl::ValidateCreate(src, tgt + L"\\Src").empty());
}

static void SystemTests(const std::wstring& tmp) {
    std::wstring src = tmp + L"\\ASrc", link = tmp + L"\\ALink";
    CreateDirectoryW(src.c_str(), nullptr);
    WriteText(src + L"\\f.txt", "hi");

    HRESULT hr = bl::CreateLink(link, src);
    wprintf(L"CreateLink -> 0x%08X\n", (unsigned)hr);
    CHECK(hr == S_OK);
    CHECK(ReadText(link + L"\\f.txt") == "hi");
    CHECK(Listed(tmp, L"ALink"));
    WriteText(link + L"\\new.txt", "x");
    CHECK(ReadText(src + L"\\new.txt") == "x");
    hr = bl::CreateLink(link, src);
    wprintf(L"CreateLink (duplicate) -> 0x%08X\n", (unsigned)hr);
    CHECK(FAILED(hr));

    hr = bl::RemoveLink(link);
    wprintf(L"RemoveLink -> 0x%08X\n", (unsigned)hr);
    CHECK(hr == S_OK);
    CHECK(!bl::Exists(link));
    CHECK(ReadText(src + L"\\f.txt") == "hi");
    CHECK(ReadText(src + L"\\new.txt") == "x");
    hr = bl::RemoveLink(link);
    wprintf(L"RemoveLink (not a link) -> 0x%08X %s\n", (unsigned)hr, bl::ErrorText(hr).c_str());
    CHECK(FAILED(hr));

    std::wstring key = tmp + L"\\StoreTest";
    CHECK(bl::SaveLink({ key, src }) == ERROR_SUCCESS);
    CHECK(bl::IsStoredLink(key));
    bool found = false;
    for (auto& e : bl::LoadLinks()) found |= e.link == key && e.source == src;
    CHECK(found);
    CHECK(bl::DeleteLink(key) == ERROR_SUCCESS);
    CHECK(!bl::IsStoredLink(key));
}

// ---- shell extension menu ----
static void Collect(HMENU m, std::vector<std::wstring>& out) {
    for (int i = 0; i < GetMenuItemCount(m); ++i) {
        wchar_t buf[256] = {};
        MENUITEMINFOW mi{ sizeof(mi) };
        mi.fMask = MIIM_STRING | MIIM_SUBMENU | MIIM_FTYPE;
        mi.dwTypeData = buf;
        mi.cch = 256;
        GetMenuItemInfoW(m, i, TRUE, &mi);
        if (mi.fType & MFT_SEPARATOR) continue;
        out.push_back(buf);
        if (mi.hSubMenu) Collect(mi.hSubMenu, out);
    }
}

using GetClassFn = HRESULT(STDAPICALLTYPE*)(REFCLSID, REFIID, void**);
static const CLSID kClsid = { 0x6f1c2b7e, 0x4e5a, 0x4c1b, { 0x9b, 0x7d, 0x2a, 0x6e, 0x5c, 0x3f, 0x8d, 0x41 } };

// selection: one or more paths; background: folder path with no data object
static std::vector<std::wstring> Items(GetClassFn getClass, const std::vector<std::wstring>& sel, const wchar_t* background) {
    std::vector<std::wstring> out;
    ComPtr<IClassFactory> cf;
    ComPtr<IShellExtInit> init;
    if (FAILED(getClass(kClsid, IID_PPV_ARGS(&cf))) || FAILED(cf->CreateInstance(nullptr, IID_PPV_ARGS(&init)))) {
        out.push_back(L"<no object>");
        return out;
    }
    HRESULT hr;
    if (background) {
        PIDLIST_ABSOLUTE pidl = nullptr;
        SHParseDisplayName(background, nullptr, &pidl, 0, nullptr);
        hr = init->Initialize(pidl, nullptr, nullptr);
        CoTaskMemFree(pidl);
    } else {
        std::vector<PIDLIST_ABSOLUTE> pidls(sel.size());
        for (size_t i = 0; i < sel.size(); ++i)  // a broken link cannot be parsed; Explorer still lists it
            if (FAILED(SHParseDisplayName(sel[i].c_str(), nullptr, &pidls[i], 0, nullptr))) pidls[i] = SHSimpleIDListFromPath(sel[i].c_str());
        ComPtr<IShellItemArray> arr;
        ComPtr<IDataObject> data;
        SHCreateShellItemArrayFromIDLists((UINT)pidls.size(), (PCIDLIST_ABSOLUTE_ARRAY)pidls.data(), &arr);
        arr->BindToHandler(nullptr, BHID_DataObject, IID_PPV_ARGS(&data));
        hr = init->Initialize(nullptr, data.Get(), nullptr);
        for (auto p : pidls) CoTaskMemFree(p);
    }
    if (FAILED(hr)) return out;  // Explorer skips a handler whose Initialize fails
    ComPtr<IContextMenu> cm;
    init.As(&cm);
    HMENU m = CreatePopupMenu();
    cm->QueryContextMenu(m, 0, 1, 0x7FFF, CMF_NORMAL);
    Collect(m, out);
    DestroyMenu(m);
    return out;
}

static bool Has(const std::vector<std::wstring>& v, const wchar_t* s) {
    for (auto& x : v) if (x == s) return true;
    return false;
}

static void MenuTests(const std::wstring& tmp, const wchar_t* dll) {
    HMODULE mod = LoadLibraryW(dll);
    CHECK(mod != nullptr);
    if (!mod) return;
    auto getClass = reinterpret_cast<GetClassFn>(GetProcAddress(mod, "DllGetClassObject"));
    std::wstring a = tmp + L"\\MenuA", b = tmp + L"\\MenuB", file = tmp + L"\\menu.txt";
    CreateDirectoryW(a.c_str(), nullptr);
    CreateDirectoryW(b.c_str(), nullptr);
    WriteText(file, "x");
    std::wstring saved = bl::GetPicked();

    bl::SetPicked(L"");
    auto v = Items(getClass, { a }, nullptr);
    CHECK(v.size() == 1 && v[0] == L"Pick Bind Source");
    CHECK(Items(getClass, {}, a.c_str()).empty());  // background, nothing picked

    bl::SetPicked(a);
    v = Items(getClass, { b }, nullptr);
    CHECK(Has(v, L"Pick Bind Source") && Has(v, L"Drop As") && Has(v, L"BindLink") && !Has(v, L"Remove BindLink"));
    v = Items(getClass, {}, b.c_str());
    CHECK(Has(v, L"Drop As") && Has(v, L"BindLink") && !Has(v, L"Pick Bind Source"));
    CHECK(Items(getClass, { a, b }, nullptr).empty());  // multi-select
    CHECK(Items(getClass, { file }, nullptr).empty());  // a file

    ComPtr<IClassFactory> cf;
    ComPtr<ICopyHookW> hook;
    ComPtr<IShellIconOverlayIdentifier> overlay;
    getClass(kClsid, IID_PPV_ARGS(&cf));
    CHECK(cf && SUCCEEDED(cf->CreateInstance(nullptr, IID_IShellCopyHookW, (void**)hook.GetAddressOf())));
    CHECK(cf && SUCCEEDED(cf->CreateInstance(nullptr, IID_IShellIconOverlayIdentifier, (void**)overlay.GetAddressOf())));
    if (!hook || !overlay) return;
    auto Hook = [&](UINT func, const std::wstring& p) { return hook->CopyCallback(nullptr, func, FOF_NOERRORUI, p.c_str(), FILE_ATTRIBUTE_DIRECTORY, nullptr, 0); };
    wchar_t icon[MAX_PATH] = {};
    int index = -1;
    DWORD flags = 0;
    CHECK(SUCCEEDED(overlay->GetOverlayInfo(icon, MAX_PATH, &index, &flags)) && index == 0 && (flags & ISIOI_ICONFILE));
    CHECK(ExtractIconExW(icon, -1, nullptr, nullptr, 0) >= 1);  // the DLL carries the overlay icon
    CHECK(Hook(FO_DELETE, b) == IDYES);                         // not a link: Explorer goes ahead
    CHECK(overlay->IsMemberOf(b.c_str(), FILE_ATTRIBUTE_DIRECTORY) == S_FALSE);

    if (bl::SaveLink({ b, a }) == ERROR_SUCCESS) {
        CHECK(Has(Items(getClass, { b }, nullptr), L"Remove BindLink"));
        CHECK(overlay->IsMemberOf(b.c_str(), FILE_ATTRIBUTE_DIRECTORY) == S_OK);
        CHECK(overlay->IsMemberOf(a.c_str(), FILE_ATTRIBUTE_DIRECTORY) == S_FALSE);
        CHECK(Hook(FO_DELETE, b) == IDNO);
        CHECK(Hook(FO_MOVE, b) == IDNO);
        CHECK(Hook(FO_RENAME, b) == IDNO);
        CHECK(Hook(FO_DELETE, tmp) == IDNO);        // a folder that holds a link
        CHECK(Hook(FO_COPY, b) == IDYES);           // copying out only reads
        CHECK(Hook(FO_DELETE, a) == IDYES);         // the source itself is the user's to delete
        CHECK(Hook(FO_DELETE, b + L"x") == IDYES);  // name prefix is not containment
        bl::DeleteLink(b);
        std::wstring broken = tmp + L"\\Broken";  // stored, but its path no longer opens (source deleted)
        if (bl::SaveLink({ broken, a }) == ERROR_SUCCESS) {
            v = Items(getClass, { broken }, nullptr);
            CHECK(Has(v, L"Remove BindLink") && !Has(v, L"Pick Bind Source"));
            bl::DeleteLink(broken);
        }
    } else {
        wprintf(L"SKIP link cases: Remove BindLink item, copy hook, overlay (needs admin)\n");
    }
    bl::SetPicked(saved);
}

// Explorer's own delete path: every attempt on dir must be refused and dir must survive.
static void FileOpTests(const std::wstring& dir) {
    struct { const wchar_t* name; DWORD flags; bool rename; } ops[] = {
        { L"recycle", FOF_ALLOWUNDO, false }, { L"delete", 0, false }, { L"rename", 0, true } };
    for (auto& op : ops) {
        ComPtr<IFileOperation> fo;
        ComPtr<IShellItem> item;
        BOOL aborted = FALSE;
        CHECK(SUCCEEDED(CoCreateInstance(CLSID_FileOperation, nullptr, CLSCTX_ALL, IID_PPV_ARGS(&fo))));
        CHECK(SUCCEEDED(SHCreateItemFromParsingName(dir.c_str(), nullptr, IID_PPV_ARGS(&item))));
        if (!fo || !item) return;
        fo->SetOperationFlags(op.flags | FOF_NOCONFIRMATION | FOF_NOERRORUI | FOF_SILENT);
        if (op.rename) fo->RenameItem(item.Get(), L"bl_renamed", nullptr);
        else fo->DeleteItem(item.Get(), nullptr);
        HRESULT hr = fo->PerformOperations();
        fo->GetAnyOperationsAborted(&aborted);
        bool kept = bl::IsDir(dir);
        wprintf(L"%s -> 0x%08X aborted=%d kept=%d\n", op.name, (unsigned)hr, aborted, kept);
        CHECK(kept);
    }
}

int wmain(int argc, wchar_t** argv) {
    std::wstring mode = argc > 1 ? argv[1] : L"";
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    wchar_t tmpBuf[MAX_PATH];
    GetTempPathW(MAX_PATH, tmpBuf);
    std::wstring tmp = bl::FullPath(std::wstring(tmpBuf) + L"bl_test_" + std::to_wstring(GetCurrentProcessId()));
    CreateDirectoryW(tmp.c_str(), nullptr);

    if (mode == L"--system") SystemTests(tmp);
    else if (mode == L"--menu" && argc == 3) MenuTests(tmp, argv[2]);
    else if (mode == L"--fileop" && argc == 3) FileOpTests(bl::FullPath(argv[2]));
    else UnitTests(tmp);

    std::error_code ec;
    std::filesystem::remove_all(tmp, ec);
    wprintf(L"%s: %d failure(s)\n", mode.empty() ? L"unit" : mode.c_str(), g_fail);
    CoUninitialize();
    return g_fail;
}
