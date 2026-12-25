#include "system/AutoStart.h"
#include "utils/Logger.h"

#include <windows.h>
#include <string>

namespace wcc {

namespace {
constexpr wchar_t kRunKeyPath[] = L"Software\\Microsoft\\Windows\\CurrentVersion\\Run";
constexpr wchar_t kValueName[] = L"RotatingBlack";
} // namespace

bool AutoStart::IsEnabled() {
    HKEY hKey = nullptr;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, kRunKeyPath, 0, KEY_READ, &hKey) != ERROR_SUCCESS) {
        return false;
    }
    DWORD type = 0;
    DWORD size = 0;
    LONG res = RegQueryValueExW(hKey, kValueName, nullptr, &type, nullptr, &size);
    RegCloseKey(hKey);
    return (res == ERROR_SUCCESS && (type == REG_SZ || type == REG_EXPAND_SZ) && size > 0);
}

bool AutoStart::SetEnabled(bool enabled) {
    HKEY hKey = nullptr;
    if (RegCreateKeyExW(HKEY_CURRENT_USER, kRunKeyPath, 0, nullptr, 0, KEY_WRITE, nullptr, &hKey, nullptr) != ERROR_SUCCESS) {
        Logger::Error("AutoStart: Failed to open Run registry key.");
        return false;
    }

    LONG res = ERROR_SUCCESS;
    if (enabled) {
        wchar_t exePath[MAX_PATH * 4]{};
        GetModuleFileNameW(nullptr, exePath, static_cast<DWORD>(std::size(exePath)));
        std::wstring cmd = std::wstring(L"\"") + exePath + L"\" --minimized";
        res = RegSetValueExW(
            hKey,
            kValueName,
            0,
            REG_SZ,
            reinterpret_cast<const BYTE*>(cmd.c_str()),
            static_cast<DWORD>((cmd.size() + 1) * sizeof(wchar_t))
        );
    } else {
        res = RegDeleteValueW(hKey, kValueName);
        if (res == ERROR_FILE_NOT_FOUND) res = ERROR_SUCCESS;
    }

    RegCloseKey(hKey);
    return res == ERROR_SUCCESS;
}

} // namespace wcc
