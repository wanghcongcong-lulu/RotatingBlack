#pragma once

#include <windows.h>
#include <string>

namespace wcc {

struct PickResult {
    bool cancelled = true;
    std::string path;
    std::string fileName;
};

class FilePicker {
public:
    // type: "video" | "web" | "image"
    static PickResult Pick(HWND ownerHwnd, const std::string& type);
};

} // namespace wcc
