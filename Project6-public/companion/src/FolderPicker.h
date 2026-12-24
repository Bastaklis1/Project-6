// FolderPicker.h
//
// Thin wrapper around the modern Windows "select folder" dialog
// (IFileOpenDialog + FOS_PICKFOLDERS) - the correct, non-deprecated way to
// do this since Vista. No new dependency: IFileOpenDialog and
// Microsoft::WRL::ComPtr both ship with the Windows SDK already.
#pragma once
#include <string>

namespace Project6 {

// Shows the folder picker, owned by ownerHwnd (may be null). Returns true
// and fills outPath if the user picked a folder; false if they cancelled
// or the dialog couldn't be shown at all.
bool PickFolder(void* ownerHwnd, const wchar_t* title, std::wstring& outPath);

} // namespace Project6
