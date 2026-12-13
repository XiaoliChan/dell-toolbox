#pragma once

namespace dtb {

// Start-at-login via Task Scheduler (schtasks), importing the UTF-16LE XML
// template in res/autostart-task.xml. Non-Windows builds are no-ops.
class Autostart {
public:
    static bool setEnabled(bool on);
};

} // namespace dtb
