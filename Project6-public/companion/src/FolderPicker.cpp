#include "FolderPicker.h"

#include <Windows.h>
#include <shobjidl.h>
#include <wrl/client.h>

using Microsoft::WRL::ComPtr;

namespace Project6 {

bool PickFolder(void* ownerHwnd, const wchar_t* title, std::wstring& outPath) {
    HRESULT hr = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
    // RPC_E_CHANGED_MODE just means something else (ImGui's own message
    // pump setup, typically) already initialized COM differently on this
    // thread - that's fine, we simply don't own uninitializing it below.
    bool weInitialized = (hr == S_OK);
    bool comUsable = SUCCEEDED(hr) || hr == RPC_E_CHANGED_MODE;
    if (!comUsable) return false;

    bool picked = false;
    {
        ComPtr<IFileOpenDialog> dialog;
        hr = CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER,
                               IID_PPV_ARGS(&dialog));
        if (SUCCEEDED(hr)) {
            DWORD opts = 0;
            dialog->GetOptions(&opts);
            dialog->SetOptions(opts | FOS_PICKFOLDERS | FOS_FORCEFILESYSTEM | FOS_PATHMUSTEXIST);
            if (title) dialog->SetTitle(title);

            hr = dialog->Show(reinterpret_cast<HWND>(ownerHwnd));
            // A non-success HRESULT here is almost always just "the user
            // hit Cancel" - not worth treating as an error.
            if (SUCCEEDED(hr)) {
                ComPtr<IShellItem> item;
                hr = dialog->GetResult(&item);
                if (SUCCEEDED(hr)) {
                    PWSTR pathStr = nullptr;
                    hr = item->GetDisplayName(SIGDN_FILESYSPATH, &pathStr);
                    if (SUCCEEDED(hr) && pathStr) {
                        outPath.assign(pathStr);
                        CoTaskMemFree(pathStr);
                        picked = true;
                    }
                }
            }
        }
    } // dialog/item ComPtrs release here, before CoUninitialize

    if (weInitialized) CoUninitialize();
    return picked;
}

} // namespace Project6
