#include "core.h"
#include <shlwapi.h>
#include <cstdio>
#include <cwchar>
#include <cwctype>

namespace bl {

static const wchar_t kAppKey[] = L"SOFTWARE\\BindLinkExplorer";
static const wchar_t kStoreKey[] = L"SOFTWARE\\BindLinkExplorer\\Links";
static const HRESULT kNoApi = HRESULT_FROM_WIN32(ERROR_PROC_NOT_FOUND);

std::wstring FullPath(const std::wstring& p) {
    if (p.empty()) return p;
    DWORD n = GetFullPathNameW(p.c_str(), 0, nullptr, nullptr);
    if (!n) return p;
    std::wstring r(n, L'\0');
    n = GetFullPathNameW(p.c_str(), n, r.data(), nullptr);
    r.resize(n);
    while (r.size() > 3 && r.back() == L'\\') r.pop_back();
    return r;
}

bool Exists(const std::wstring& p) {
    if (GetFileAttributesW(p.c_str()) != INVALID_FILE_ATTRIBUTES) return true;
    DWORD e = GetLastError();
    return e != ERROR_FILE_NOT_FOUND && e != ERROR_PATH_NOT_FOUND;
}

bool IsDir(const std::wstring& p) {
    DWORD a = GetFileAttributesW(p.c_str());
    return a != INVALID_FILE_ATTRIBUTES && (a & FILE_ATTRIBUTE_DIRECTORY);
}

bool IsInside(const std::wstring& child, const std::wstring& parent) {
    if (parent.empty() || child.size() < parent.size()) return false;
    if (CompareStringOrdinal(child.c_str(), (int)parent.size(), parent.c_str(), (int)parent.size(), TRUE) != CSTR_EQUAL)
        return false;
    return child.size() == parent.size() || parent.back() == L'\\' || child[parent.size()] == L'\\';
}

static std::wstring ParentOf(const std::wstring& p) {
    size_t i = p.find_last_of(L'\\');
    if (i == std::wstring::npos) return L"";
    std::wstring r = p.substr(0, i);
    if (r.size() == 2 && r[1] == L':') r += L'\\';
    return r;
}

std::wstring MakeLinkPath(const std::wstring& src, const std::wstring& targetDir) {
    std::wstring s = FullPath(src);
    if (s.empty() || PathIsRootW(s.c_str())) return L"";
    std::wstring t = FullPath(targetDir);
    if (t.back() != L'\\') t += L'\\';
    return t + PathFindFileNameW(s.c_str());
}

std::wstring ValidateCreate(const std::wstring& srcIn, const std::wstring& linkIn) {
    std::wstring src = FullPath(srcIn), link = FullPath(linkIn), parent = ParentOf(link);
    if (!IsDir(src)) return L"The source folder does not exist:\n" + src;
    if (PathIsRootW(src.c_str())) return L"A drive root cannot be a bind source. Pick a folder instead.";
    if (!IsDir(parent)) return L"The target folder does not exist:\n" + parent;
    if (Exists(link)) return L"Something named \"" + std::wstring(PathFindFileNameW(link.c_str())) +
                             L"\" already exists in the target folder:\n" + parent;
    if (IsInside(link, src)) return L"A BindLink cannot be placed inside its own source folder.";
    if (IsStoredLink(link)) return L"A BindLink is already registered at:\n" + link + L"\n\nRemove it in Manage BindLinks first.";
    return L"";
}

static FARPROC Api(const char* name) {
    static HMODULE mod = LoadLibraryExW(L"bindfltapi.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
    return mod ? GetProcAddress(mod, name) : nullptr;
}

HRESULT CreateLink(const std::wstring& link, const std::wstring& src) {
    using Fn = HRESULT(WINAPI*)(PCWSTR, PCWSTR, UINT32, UINT32, PCWSTR const*);
    auto fn = reinterpret_cast<Fn>(Api("CreateBindLink"));
    return fn ? fn(link.c_str(), src.c_str(), 0 /*CREATE_BIND_LINK_FLAG_NONE*/, 0, nullptr) : kNoApi;
}

HRESULT RemoveLink(const std::wstring& link) {
    using Fn = HRESULT(WINAPI*)(PCWSTR);
    auto fn = reinterpret_cast<Fn>(Api("RemoveBindLink"));
    return fn ? fn(link.c_str()) : kNoApi;
}

std::vector<Entry> LoadLinks() {
    std::vector<Entry> out;
    HKEY k;
    if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, kStoreKey, 0, KEY_READ, &k) != ERROR_SUCCESS) return out;
    DWORD maxName = 0, maxData = 0;
    RegQueryInfoKeyW(k, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, &maxName, &maxData, nullptr, nullptr);
    std::wstring name(maxName + 1, L'\0'), data(maxData / sizeof(wchar_t) + 1, L'\0');
    for (DWORD i = 0;; ++i) {
        DWORD nameLen = maxName + 1, dataLen = (DWORD)(data.size() * sizeof(wchar_t)), type = 0;
        if (RegEnumValueW(k, i, name.data(), &nameLen, nullptr, &type, (BYTE*)data.data(), &dataLen) != ERROR_SUCCESS) break;
        if (type != REG_SZ) continue;
        std::wstring v(data.data(), dataLen / sizeof(wchar_t));
        while (!v.empty() && v.back() == L'\0') v.pop_back();
        out.push_back({ name.substr(0, nameLen), v });
    }
    RegCloseKey(k);
    return out;
}

bool IsStoredLink(const std::wstring& link) {
    return RegGetValueW(HKEY_LOCAL_MACHINE, kStoreKey, link.c_str(), RRF_RT_REG_SZ, nullptr, nullptr, nullptr) == ERROR_SUCCESS;
}

LSTATUS SetRegString(HKEY root, const std::wstring& key, const wchar_t* name, const std::wstring& value) {
    HKEY k;
    LSTATUS st = RegCreateKeyExW(root, key.c_str(), 0, nullptr, 0, KEY_SET_VALUE, nullptr, &k, nullptr);
    if (st != ERROR_SUCCESS) return st;
    st = RegSetValueExW(k, name, 0, REG_SZ, (const BYTE*)value.c_str(), (DWORD)((value.size() + 1) * sizeof(wchar_t)));
    RegCloseKey(k);
    return st;
}

LSTATUS SaveLink(const Entry& e) { return SetRegString(HKEY_LOCAL_MACHINE, kStoreKey, e.link.c_str(), e.source); }
LSTATUS DeleteLink(const std::wstring& link) { return RegDeleteKeyValueW(HKEY_LOCAL_MACHINE, kStoreKey, link.c_str()); }
LSTATUS DeleteStore() {
    LSTATUS st = RegDeleteTreeW(HKEY_LOCAL_MACHINE, kAppKey);  // with a subkey name this removes the key itself too
    return st == ERROR_FILE_NOT_FOUND ? ERROR_SUCCESS : st;
}

std::wstring GetPicked() {
    DWORD size = 0;
    if (RegGetValueW(HKEY_CURRENT_USER, L"Software\\BindLinkExplorer", L"PickedSource", RRF_RT_REG_SZ, nullptr, nullptr, &size) != ERROR_SUCCESS)
        return L"";
    std::wstring s(size / sizeof(wchar_t) + 1, L'\0');
    size = (DWORD)(s.size() * sizeof(wchar_t));
    if (RegGetValueW(HKEY_CURRENT_USER, L"Software\\BindLinkExplorer", L"PickedSource", RRF_RT_REG_SZ, nullptr, s.data(), &size) != ERROR_SUCCESS)
        return L"";
    s.resize(wcslen(s.c_str()));
    return s;
}

LSTATUS SetPicked(const std::wstring& src) { return SetRegString(HKEY_CURRENT_USER, L"Software\\BindLinkExplorer", L"PickedSource", src); }

std::wstring ErrorText(HRESULT hr) {
    if (hr == kNoApi) return L"Bind Links need Windows 11 24H2 or later.";
    wchar_t* msg = nullptr;
    DWORD n = FormatMessageW(FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS,
                             nullptr, (DWORD)hr, 0, (LPWSTR)&msg, 0, nullptr);
    std::wstring r = n ? std::wstring(msg, n) : L"";
    LocalFree(msg);
    while (!r.empty() && iswspace(r.back())) r.pop_back();
    wchar_t code[16];
    swprintf_s(code, L"0x%08X", (unsigned)hr);
    return r.empty() ? code : r + L" (" + code + L")";
}

}  // namespace bl
