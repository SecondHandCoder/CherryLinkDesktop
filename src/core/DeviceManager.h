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

struct IsdProgOptions
{
    uint32_t spiClockHz = 2250000U;
    bool useHardwareRdy = true;
    uint16_t byteDelayUs = 24U;
    uint16_t addrDelayUs = 2U;
    uint16_t rdyTimeoutMs = 100U;
    bool checkMisoInt = true;
    bool chipEraseBeforeWrite = true;
    bool verifyAfterWrite = true;
};

enum class IsdControlAction : int
{
    PowerUp = 0,
    PowerDown,
    Reset,
    Stop,
    ReadStatus,
    PlayVp,
    ExeVm,
    ReadCfgReg,
    WriteCfgReg
};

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
    void runFlashReadStatusRegs(const CherryLink::ChipEntry &chip, quint32 clkHz);
    void runFlashWriteStatusRegs(const CherryLink::ChipEntry &chip, quint32 clkHz,
                                 bool writeSr1, quint8 sr1Val,
                                 bool writeSr2, quint8 sr2Val,
                                 bool writeSr3, quint8 sr3Val,
                                 bool volatileOnly);
    void runI2cScanBus(quint32 clkHz);
    void runFlashReadSecurity(const CherryLink::ChipEntry &chip, quint32 clkHz);
    void runFlashEraseSecurityReg(const CherryLink::ChipEntry &chip, quint32 clkHz, quint8 regIndex);
    void runFlashWriteSecurityReg(const CherryLink::ChipEntry &chip, quint32 clkHz, quint8 regIndex,
                                  const QByteArray &data);
    void runBusDebugSpiXfer(quint32 clkHz, bool keepCs, const QByteArray &txData, quint16 rxLen);
    void runBusDebugI2cXfer(quint32 clkHz, quint8 dev7b, const QByteArray &txData, quint16 rxLen);
    void runBusDebugSetPin(CherryLink::PinoutMode busMode, quint32 clkHz, quint8 pinMask,
                           quint8 pinVal);
    void runBusDebugClose();
    void requestAbortFlashOperation();
    void setExternalOperationLocked(bool locked);

    // ISD2360 Voice IC Programmer & Live Control operations
    void runIsdIdentify(const CherryLink::IsdProgOptions &opts);
    void runIsdErase(const CherryLink::IsdProgOptions &opts, bool chipErase,
                     quint32 startAddr = 0U, quint32 endAddr = 0U);
    void runIsdWrite(const CherryLink::IsdProgOptions &opts, quint32 addr,
                     const QByteArray &data);
    void runIsdRead(const CherryLink::IsdProgOptions &opts, quint32 addr, quint32 length);
    void runIsdVerify(const CherryLink::IsdProgOptions &opts, quint32 addr,
                      const QByteArray &expectedData);
    void runIsdControl(const CherryLink::IsdProgOptions &opts,
                       CherryLink::IsdControlAction action,
                       quint16 index = 0U,
                       quint8 regAddr = 0U,
                       const QByteArray &payload = QByteArray());
    void requestAbortIsdOperation();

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
    void flashStatusRegsReadFinished(bool ok,
                                     const CherryLink::ProgrammerProtocol::SpiStatusRegInfo &info,
                                     const QString &message);
    void flashStatusRegsWriteFinished(bool ok,
                                      const CherryLink::ProgrammerProtocol::SpiStatusRegInfo &info,
                                      const QString &message);
    void i2cScanBusFinished(bool ok, const QVector<quint8> &addrs, const QString &message);
    void flashSecurityReadFinished(bool ok, const QByteArray &uid, const QVector<QByteArray> &secRegs,
                                   const QString &message);
    void flashSecurityOpFinished(bool ok, const QString &message);
    void busDebugXferFinished(bool ok, const QByteArray &rxData, const QString &message);
    void busDebugPinFinished(bool ok, const QString &message);
    void busDebugClosed();

    void isdProgress(quint32 done, quint32 total, const QString &stage);
    void isdIdentifyFinished(bool ok, const CherryLink::ProgrammerProtocol::IsdChipId &id,
                             const QString &message);
    void isdEraseFinished(bool ok, const QString &message);
    void isdWriteFinished(bool ok, quint32 crc32, const QString &message);
    void isdReadFinished(bool ok, const QByteArray &data, quint32 crc32,
                           const QString &message);
    void isdVerifyFinished(bool ok, quint32 hostCrc, quint32 chipCrc, const QString &message);
    void isdControlFinished(bool ok, const QString &summary, const QByteArray &rxData);

private:
    explicit DeviceManager(QObject *parent = nullptr);
    ~DeviceManager() override;

    Q_DISABLE_COPY_MOVE(DeviceManager)

    class Worker;
    QThread *m_workerThread = nullptr;
    Worker *m_worker = nullptr;
    std::atomic_bool m_upgradeCancelRequested {false};
    std::atomic_bool m_flashAbortRequested {false};
    std::atomic_bool m_isdAbortRequested {false};
};

} // namespace CherryLink

Q_DECLARE_METATYPE(CherryLink::IsdProgOptions)
Q_DECLARE_METATYPE(CherryLink::IsdControlAction)
Q_DECLARE_METATYPE(CherryLink::ProgrammerProtocol::IsdChipId)
Q_DECLARE_METATYPE(CherryLink::ProgrammerProtocol::SpiStatusRegInfo)
