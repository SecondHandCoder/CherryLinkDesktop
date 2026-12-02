#pragma once

#include <QString>

namespace CherryLink
{

class Win7DriverInstaller final
{
public:
    static bool isWindows7();
    static QString osDisplayName();
    static QString driverDirectory();
    static bool hasBundledDrivers();
    static bool installDriversElevated(QString *messageOut = nullptr);
};

} // namespace CherryLink
