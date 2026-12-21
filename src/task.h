#pragma once
#include <windows.h>
#include <string>

// "BindLinkExplorer Restore": runs `<exe> restore` as SYSTEM at boot.
HRESULT RegisterRestoreTask(const std::wstring& exePath);
HRESULT DeleteRestoreTask();

// Runs `<exe> <args>` as SYSTEM through a one-shot task (admin only), waits, deletes the task.
// Returns the process exit code, or a failure HRESULT if the task could not run.
DWORD RunAsSystem(const std::wstring& exePath, const std::wstring& args);
