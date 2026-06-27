#include "platform/file_dialog.h"

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <shobjidl.h> // IFileOpenDialog

namespace dione::host {

std::optional<std::string> PickFolder(const char* title)
{
    std::optional<std::string> result;

    // Scope COM to this call; CoInitializeEx returns S_FALSE (still success) if
    // the apartment is already initialized, in which case we must not uninit.
    HRESULT hrInit = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
    bool ownInit = SUCCEEDED(hrInit);

    IFileOpenDialog* dialog = nullptr;
    if (SUCCEEDED(CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER,
                                   IID_PPV_ARGS(&dialog))))
    {
        DWORD opts = 0;
        if (SUCCEEDED(dialog->GetOptions(&opts)))
            dialog->SetOptions(opts | FOS_PICKFOLDERS | FOS_FORCEFILESYSTEM);

        if (title)
        {
            int wlen = MultiByteToWideChar(CP_UTF8, 0, title, -1, nullptr, 0);
            if (wlen > 0)
            {
                std::wstring wtitle(static_cast<size_t>(wlen), L'\0');
                MultiByteToWideChar(CP_UTF8, 0, title, -1, wtitle.data(), wlen);
                dialog->SetTitle(wtitle.c_str());
            }
        }

        if (SUCCEEDED(dialog->Show(nullptr)))
        {
            IShellItem* item = nullptr;
            if (SUCCEEDED(dialog->GetResult(&item)) && item)
            {
                PWSTR raw = nullptr;
                if (SUCCEEDED(item->GetDisplayName(SIGDN_FILESYSPATH, &raw)) && raw)
                {
                    int len = WideCharToMultiByte(CP_UTF8, 0, raw, -1, nullptr, 0, nullptr, nullptr);
                    if (len > 0)
                    {
                        std::string path(static_cast<size_t>(len - 1), '\0');
                        WideCharToMultiByte(CP_UTF8, 0, raw, -1, path.data(), len, nullptr, nullptr);
                        result = std::move(path);
                    }
                    CoTaskMemFree(raw);
                }
                item->Release();
            }
        }
        dialog->Release();
    }

    if (ownInit) CoUninitialize();
    return result;
}

} // namespace dione::host
