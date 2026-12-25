#pragma once

namespace wcc {

class AutoStart {
public:
    static bool IsEnabled();
    static bool SetEnabled(bool enabled);
};

} // namespace wcc
