#pragma once
#include <windows.h>
#include <string>
#include <vector>

namespace bl {

// Paths
std::wstring FullPath(const std::wstring& p);
bool Exists(const std::wstring& p);  // true unless the path is definitely absent
bool IsDir(const std::wstring& p);
bool IsInside(const std::wstring& child, const std::wstring& parent);
std::wstring MakeLinkPath(const std::wstring& src, const std::wstring& targetDir);  // "" for a drive root
std::wstring ValidateCreate(const std::wstring& src, const std::wstring& link);    // "" = OK, else a message

// Bind Link API (bindfltapi.dll, resolved at runtime)
HRESULT CreateLink(const std::wstring& link, const std::wstring& src);
HRESULT RemoveLink(const std::wstring& link);

// Link store: HKLM\SOFTWARE\BindLinkExplorer\Links, value name = link path, data = source path
struct Entry { std::wstring link, source; };
std::vector<Entry> LoadLinks();
bool IsStoredLink(const std::wstring& link);
LSTATUS SaveLink(const Entry& e);
LSTATUS DeleteLink(const std::wstring& link);
LSTATUS DeleteStore();

// Picked source: HKCU\Software\BindLinkExplorer, value PickedSource
std::wstring GetPicked();
LSTATUS SetPicked(const std::wstring& src);

LSTATUS SetRegString(HKEY root, const std::wstring& key, const wchar_t* name, const std::wstring& value);
std::wstring ErrorText(HRESULT hr);

}  // namespace bl
