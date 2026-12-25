#include "system/FilePicker.h"
#include "utils/StringUtil.h"

#include <shobjidl.h>
#include <wrl/client.h>
#include <filesystem>

namespace wcc {

using Microsoft::WRL::ComPtr;

PickResult FilePicker::Pick(HWND ownerHwnd, const std::string& type) {
    PickResult result;

    ComPtr<IFileOpenDialog> dialog;
    HRESULT hr = CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&dialog));
    if (FAILED(hr) || !dialog) return result;

    DWORD options = 0;
    dialog->GetOptions(&options);
    options |= FOS_FORCEFILESYSTEM | FOS_PATHMUSTEXIST;

    if (type == "web") {
        options |= FOS_PICKFOLDERS;
        dialog->SetTitle(L"选择网页动态壁纸目录（包含 index.html）");
    } else if (type == "video") {
        options |= FOS_FILEMUSTEXIST;
        dialog->SetTitle(L"选择本地视频壁纸");
        COMDLG_FILTERSPEC filters[] = {
            { L"视频文件 (*.mp4;*.mov;*.mkv;*.webm;*.avi)", L"*.mp4;*.mov;*.mkv;*.webm;*.avi" },
            { L"所有文件 (*.*)", L"*.*" }
        };
        dialog->SetFileTypes(static_cast<UINT>(std::size(filters)), filters);
        dialog->SetFileTypeIndex(1);
    } else {
        options |= FOS_FILEMUSTEXIST;
        dialog->SetTitle(L"选择本地图片或 GIF 动图");
        COMDLG_FILTERSPEC filters[] = {
            { L"图片与动图 (*.png;*.jpg;*.jpeg;*.webp;*.gif;*.bmp)", L"*.png;*.jpg;*.jpeg;*.webp;*.gif;*.bmp" },
            { L"所有文件 (*.*)", L"*.*" }
        };
        dialog->SetFileTypes(static_cast<UINT>(std::size(filters)), filters);
        dialog->SetFileTypeIndex(1);
    }

    dialog->SetOptions(options);

    hr = dialog->Show(ownerHwnd);
    if (hr == HRESULT_FROM_WIN32(ERROR_CANCELLED) || FAILED(hr)) {
        result.cancelled = true;
        return result;
    }

    ComPtr<IShellItem> item;
    if (SUCCEEDED(dialog->GetResult(&item)) && item) {
        PWSTR pszPath = nullptr;
        if (SUCCEEDED(item->GetDisplayName(SIGDN_FILESYSPATH, &pszPath)) && pszPath) {
            std::filesystem::path p(pszPath);
            CoTaskMemFree(pszPath);
            result.cancelled = false;
            result.path = WideToUtf8(p.wstring());
            result.fileName = WideToUtf8(p.filename().wstring());
        }
    }
    return result;
}

} // namespace wcc
