#pragma once

#include <QMetaType>
#include <QString>
#include <cstdint>

namespace CherryLink
{

/**
 * @brief DeviceManager 核心硬件互斥状态机状态
 */
enum class DeviceState
{
    Disconnected = 0,
    Idle,
    DapMode,
    FlashMode,
    UpgradeMode
};

/**
 * @brief CN1 (MTB10-12R) 当前硬件引脚复用模式
 */
enum class PinoutMode
{
    Idle = 0,
    Swd,
    Jtag,
    Spi,
    I2c,
    Microwire,
    Isd2360
};

/**
 * @brief 软件界面主题模式
 */
enum class ThemeMode
{
    Light = 0,
    Dark
};

/**
 * @brief 软件界面语言
 */
enum class Language
{
    ZhCn = 0,
    EnUs
};

/**
 * @brief 串口工具展示形态
 */
enum class SerialViewMode
{
    EmbeddedPage = 0,
    FloatingWindow
};

/**
 * @brief 严格对齐 PROTOCOL.md 的双端协议常量
 */
namespace ProtocolConstants
{
inline constexpr uint16_t kUsbVid = 0x1A86U;
inline constexpr uint16_t kUsbPid = 0x0204U;
inline constexpr uint16_t kBcdDeviceApp = 0x0100U;
inline constexpr uint16_t kBcdDeviceBoot = 0x0101U;

inline constexpr uint8_t kDapInterfaceNumber = 0x00U;
inline constexpr uint8_t kCdcControlInterfaceNumber = 0x01U;
inline constexpr uint8_t kDapOutEndpoint = 0x02U;
inline constexpr uint8_t kDapInEndpoint = 0x81U;

inline constexpr const char *kProductStringApp = "CherryLink CMSIS-DAP";
inline constexpr const char *kProductStringBoot = "CherryLink Boot CMSIS-DAP";
inline constexpr const char *kLegacySerialNumber = "13140521314";

inline constexpr uint32_t kFlashPageSize = 256U;
inline constexpr uint32_t kBootPartitionSize = 0x2000U;
inline constexpr uint32_t kAppStartAddress = 0x08002000U;
inline constexpr uint32_t kAppMaxSize = 122880U;
inline constexpr uint32_t kChipSramEnd = 0x20008000U;

inline constexpr const char *kDefaultGithubRepo = "SecondHandCoder/CherryLink";
inline constexpr const char *kDefaultDesktopGithubRepo = "SecondHandCoder/CherryLinkDesktop";
inline constexpr const char *kDesktopVersionTag = "v20261214";
inline constexpr const char *kGithubApiLatestTemplate =
    "https://api.github.com/repos/%1/releases/latest";
} // namespace ProtocolConstants

inline QString pinoutModeTag(PinoutMode mode)
{
    switch (mode)
    {
    case PinoutMode::Swd:
        return QStringLiteral("SWD");
    case PinoutMode::Jtag:
        return QStringLiteral("JTAG");
    case PinoutMode::Spi:
        return QStringLiteral("SPI");
    case PinoutMode::I2c:
        return QStringLiteral("I2C");
    case PinoutMode::Microwire:
        return QStringLiteral("MW");
    case PinoutMode::Isd2360:
        return QStringLiteral("ISD");
    case PinoutMode::Idle:
    default:
        return QStringLiteral("IDLE");
    }
}

} // namespace CherryLink

Q_DECLARE_METATYPE(CherryLink::DeviceState)
Q_DECLARE_METATYPE(CherryLink::PinoutMode)
Q_DECLARE_METATYPE(CherryLink::ThemeMode)
Q_DECLARE_METATYPE(CherryLink::Language)
Q_DECLARE_METATYPE(CherryLink::SerialViewMode)
