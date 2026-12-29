#include "FolderDialog.h"
#include "PhantomCore.h"
#include <ShObjIdl.h>
#include <memory>
#include <wrl/client.h>

std::variant<std::optional<std::filesystem::path>, long> AskForFolder(const std::wstring &title)
{
    const auto apartment = PhantomCore::ComApartment::TryEnter(COINIT_APARTMENTTHREADED);
    Microsoft::WRL::ComPtr<IFileOpenDialog> dialog;
    HRESULT result = CoCreateInstance(__uuidof(FileOpenDialog), nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&dialog));
    DWORD options{};
    if (SUCCEEDED(result))
        result = dialog->GetOptions(&options);
    constexpr DWORD FolderOptions = FOS_PICKFOLDERS | FOS_FORCEFILESYSTEM | FOS_PATHMUSTEXIST | FOS_NOCHANGEDIR;
    if (SUCCEEDED(result))
        result = dialog->SetOptions(options | FolderOptions);
    if (SUCCEEDED(result))
        result = dialog->SetTitle(title.c_str());
    if (SUCCEEDED(result))
        result = dialog->Show(GetActiveWindow());
    if (result == HRESULT_FROM_WIN32(ERROR_CANCELLED))
        return std::nullopt;
    Microsoft::WRL::ComPtr<IShellItem> item;
    if (SUCCEEDED(result))
        result = dialog->GetResult(&item);
    PWSTR raw{};
    if (SUCCEEDED(result))
        result = item->GetDisplayName(SIGDN_FILESYSPATH, &raw);
    const std::unique_ptr<wchar_t, decltype(&CoTaskMemFree)> text(raw, &CoTaskMemFree);
    if (FAILED(result))
        return result;
    return std::filesystem::path(text.get());
}
