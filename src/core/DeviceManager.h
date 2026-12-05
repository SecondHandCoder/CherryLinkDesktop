#pragma once

#include "core/HardwareTypes.h"
#include "modules/flash/ChipDatabase.h"
#include "protocol/FirmwareImage.h"
#include "protocol/ProgrammerProtocol.h"
#include "transport/UsbDeviceInfo.h"

#include <QObject>
#include <QString>
#include <QVector>
#include <atomic>

class QThread;

namespace CherryLink
{

/**
 * @brief 全局硬件互斥状态机与 USB 设备管理器（所有 libusb 操作运行于独立工作线程）
 */
class DeviceManager final : public QObject
{
    Q_OBJECT

public:
    static DeviceManager &instance();
    static void registerMetaTypes();
    static bool matchesUsbTarget(const UsbDeviceInfo &candidate,
                                 const UsbDeviceInfo &ref,
                                 bool allowReenumeration = false);

    void start();
    void stop();

    DeviceState state() const;
    PinoutMode pinoutMode() const;
    bool isOperationLocked() const;
    UsbDeviceInfo currentDeviceInfo() const;
    DeviceIdentity currentIdentity() const;

public slots:
    void refreshDevices();
    void enterDapMode(CherryLink::PinoutMode swdOrJtag = CherryLink::PinoutMode::Swd);
    void exitDapModeToIdle();
    void enterFlashMode(CherryLink::PinoutMode busMode, uint32_t clkHz = 0);
    void exitFlashModeToIdle();
    void startFirmwareUpgrade(const CherryLink::FirmwareImage &image);
    void requestSafeAbortBootloader();

    // Stage 5: Flash / EEPROM Programmer operations (all execute on worker thread with Idle <-> FlashMode lifecycle)
    void runFlashIdentify(const CherryLink::ChipEntry &chip, quint32 clkHz);
    void runFlashRead(const CherryLink::ChipEntry &chip, quint32 clkHz,
                      quint32 startAddr = 0U, quint32 length = 0U);
    void runFlashErase(const CherryLink::ChipEntry &chip, quint32 clkHz);
    void runFlashWrite(const CherryLink::ChipEntry &chip, quint32 clkHz,
                       const QByteArray &data, bool fullChipErase, bool verifyAfter,
                       quint32 startAddr = 0U);
    void runFlashVerify(const CherryLink::ChipEntry &chip, quint32 clkHz,
                        const QByteArray &expectedData, quint32 startAddr = 0U);
    void runFlashBlankCheck(const CherryLink::ChipEntry &chip, quint32 clkHz);
    void requestAbortFlashOperation();
    void setExternalOperationLocked(bool locked);

signals:
    void stateChanged(CherryLink::DeviceState state, CherryLink::PinoutMode pinMode);
    void usbDeviceInfoChanged(const CherryLink::UsbDeviceInfo &info);
    void deviceIdentityChanged(const CherryLink::DeviceIdentity &identity);
    void availableDevicesChanged(const QVector<CherryLink::UsbDeviceInfo> &devices);
    void operationLockedChanged(bool locked);
    void permissionErrorDetected(bool isLinux, const QString &detail);

    void modeTransitionFailed(const QString &reason);
    void upgradeStageChanged(const QString &stageText);
    void upgradeProgressChanged(int percent, quint32 currentPage, quint32 totalPages);
    void upgradeCancelAllowedChanged(bool allowed);
    void upgradeFinished(bool success, const QString &message);

    void flashProgressChanged(int percent, const QString &stageText, double speedKBps,
                              double elapsedSec);
    void flashIdentifyFinished(bool ok, quint32 jedecOrAddr,
                               const CherryLink::ProgrammerProtocol::SfdpInfo &sfdp,
                               const QString &summary);
    void flashReadFinished(bool ok, const QByteArray &data, const QString &message,
                           double speedKBps, double elapsedSec);
    void flashOperationFinished(bool ok, const QString &message, double speedKBps,
                                double elapsedSec);

private:
    explicit DeviceManager(QObject *parent = nullptr);
    ~DeviceManager() override;

    Q_DISABLE_COPY_MOVE(DeviceManager)

    class Worker;
    QThread *m_workerThread = nullptr;
    Worker *m_worker = nullptr;
    std::atomic_bool m_upgradeCancelRequested {false};
    std::atomic_bool m_flashAbortRequested {false};
};

} // namespace CherryLink
