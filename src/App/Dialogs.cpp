#include "pch.h"

#include "Dialogs.h"

#include <filesystem>

namespace Downloader {

namespace {

void startIn(IFileDialog& dialog, const std::wstring& folder)
{
    winrt::com_ptr<IShellItem> start;

    if (folder.empty() || FAILED(SHCreateItemFromParsingName(folder.c_str(), nullptr, IID_PPV_ARGS(start.put())))) {
        return;
    }

    dialog.SetFolder(start.get());
}

std::optional<std::wstring> showAndRead(IFileDialog& dialog, HWND owner)
{
    if (FAILED(dialog.Show(owner))) {
        return std::nullopt;
    }

    winrt::com_ptr<IShellItem> chosen;
    PWSTR path = nullptr;

    if (FAILED(dialog.GetResult(chosen.put())) || FAILED(chosen->GetDisplayName(SIGDN_FILESYSPATH, &path))) {
        return std::nullopt;
    }

    std::wstring result(path);
    CoTaskMemFree(path);

    return result;
}

}  // namespace

std::optional<std::wstring> pickFolder(HWND owner, const std::wstring& initialFolder)
{
    const auto dialog = winrt::create_instance<IFileOpenDialog>(CLSID_FileOpenDialog);
    FILEOPENDIALOGOPTIONS options = 0;
    dialog->GetOptions(&options);
    dialog->SetOptions(options | FOS_PICKFOLDERS | FOS_FORCEFILESYSTEM);
    startIn(*dialog, initialFolder);

    return showAndRead(*dialog, owner);
}

std::optional<std::wstring> pickSaveFile(HWND owner, const std::wstring& initialPath)
{
    const auto dialog = winrt::create_instance<IFileSaveDialog>(CLSID_FileSaveDialog);
    FILEOPENDIALOGOPTIONS options = 0;
    dialog->GetOptions(&options);
    dialog->SetOptions(options | FOS_FORCEFILESYSTEM | FOS_OVERWRITEPROMPT);
    const std::filesystem::path path(initialPath);
    startIn(*dialog, path.parent_path().wstring());
    dialog->SetFileName(path.filename().c_str());

    return showAndRead(*dialog, owner);
}

std::optional<std::wstring> pickOpenFile(HWND owner, const std::wstring& initialPath, const wchar_t* filterName,
                                         const wchar_t* filterPattern)
{
    const auto dialog = winrt::create_instance<IFileOpenDialog>(CLSID_FileOpenDialog);
    FILEOPENDIALOGOPTIONS options = 0;
    dialog->GetOptions(&options);
    dialog->SetOptions(options | FOS_FORCEFILESYSTEM | FOS_FILEMUSTEXIST);
    const COMDLG_FILTERSPEC filter{.pszName = filterName, .pszSpec = filterPattern};
    dialog->SetFileTypes(1, &filter);
    startIn(*dialog, std::filesystem::path(initialPath).parent_path().wstring());

    return showAndRead(*dialog, owner);
}

}  // namespace Downloader
