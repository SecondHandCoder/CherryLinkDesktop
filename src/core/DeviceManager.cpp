#include "core/DeviceManager.h"

#include "core/AppLog.h"
#include "protocol/BootloaderProtocol.h"
#include "protocol/DapProtocol.h"
#include "protocol/ProgrammerProtocol.h"
#include "transport/UsbBulkTransport.h"

#include <QCoreApplication>
#include <QElapsedTimer>
#include <QMetaObject>
#include <QMutex>
#include <QMutexLocker>
#include <QThread>
#include <QTimer>

namespace CherryLink
{
namespace
{
constexpr uint32_t kSpiWriteStreamChunkBytes = 256U * 1024U;
constexpr uint32_t kSpiReadStreamChunkBytes = 1024U * 1024U;
constexpr uint32_t kSpiCrcChunkBytes = 4U * 1024U * 1024U;
} // namespace

class DeviceManager::Worker final : public QObject
{
    Q_OBJECT

public:
    explicit Worker(std::atomic_bool &cancelFlag, std::atomic_bool &flashAbortFlag,
                    std::atomic_bool &isdAbortFlag)
        : m_cancelFlag(cancelFlag)
        , m_flashAbortFlag(flashAbortFlag)
        , m_isdAbortFlag(isdAbortFlag)
    {
    }

    DeviceState state() const
    {
        QMutexLocker lock(&m_mutex);
        return m_state;
    }

    PinoutMode pinoutMode() const
    {
        QMutexLocker lock(&m_mutex);
        return m_pinMode;
    }

    bool isLocked() const
    {
        QMutexLocker lock(&m_mutex);
        return m_locked;
    }

    UsbDeviceInfo deviceInfo() const
    {
        QMutexLocker lock(&m_mutex);
        return m_activeInfo;
    }

    DeviceIdentity identity() const
    {
        QMutexLocker lock(&m_mutex);
        return m_identity;
    }

public slots:
    void initialize()
    {
        m_pollTimer = new QTimer(this);
        m_pollTimer->setInterval(500);
        connect(m_pollTimer, &QTimer::timeout, this, &Worker::onPollDevices);
        m_pollTimer->start();
        onPollDevices();
    }

    void shutdown()
    {
        if (m_pollTimer)
        {
            m_pollTimer->stop();
        }
        if (m_transport.isOpen())
        {
            if (state() == DeviceState::FlashMode)
            {
                (void)DapProtocol::exitProgMode(m_transport, nullptr);
            }
            else if (state() == DeviceState::Idle)
            {
                (void)DapProtocol::sendDisconnect(m_transport, nullptr);
            }
            m_transport.close();
        }
        setState(DeviceState::Disconnected, PinoutMode::Idle);
    }

    void onPollDevices()
    {
        if (m_busyOperation)
        {
            return;
        }

        const QVector<UsbDeviceInfo> devs = m_transport.enumerateDevices();
        emit availableDevicesChanged(devs);

        const DeviceState curState = state();
        if (curState == DeviceState::DapMode)
        {
            // In DapMode, dap-sidecar holds WinUSB exclusively so libusb_open() from Qt is expected
            // to fail with ACCESS/NOT_SUPPORTED. Do not raise permissionErrorDetected here.
            m_lastPermErrKey.clear();
            const UsbDeviceInfo active = deviceInfo();
            bool stillThere = false;
            for (const UsbDeviceInfo &d : devs)
            {
                if (matchesTarget(d, active))
                {
                    stillThere = true;
                    break;
                }
            }
            if (!stillThere)
            {
                handleDeviceRemoved();
            }
            return;
        }

        // Surface permission / WinUSB errors if all matching devices failed to open
        if (!devs.isEmpty())
        {
            bool anyAccessible = false;
            UsbDeviceInfo blockedDev;
            for (const UsbDeviceInfo &d : devs)
            {
                if (!d.permissionDenied)
                {
                    anyAccessible = true;
                    break;
                }
                blockedDev = d;
            }
            if (!anyAccessible)
            {
                const QString key = QStringLiteral("%1:%2")
                                        .arg(blockedDev.topologyKey())
                                        .arg(blockedDev.lastLibusbError);
                if (key != m_lastPermErrKey)
                {
                    m_lastPermErrKey = key;
#ifdef Q_OS_LINUX
                    const bool isLinux = true;
#else
                    const bool isLinux = false;
#endif
                    const QString detail =
                        !blockedDev.diagnosticDetail.isEmpty()
                            ? blockedDev.diagnosticDetail
                            : UsbBulkTransport::errorString(blockedDev.lastLibusbError);
                    AppLog::instance().warning(
                        QStringLiteral("USB"),
                        QStringLiteral("Access blocked for CherryLink (%1): %2")
                            .arg(blockedDev.topologyKey(), detail));
                    emit permissionErrorDetected(isLinux, detail);
                }
                return;
            }
            m_lastPermErrKey.clear();
        }
        else
        {
            m_lastPermErrKey.clear();
            m_lastOpenErrKey.clear();
        }

        if (curState == DeviceState::Disconnected)
        {
            for (const UsbDeviceInfo &d : devs)
            {
                if (!d.permissionDenied)
                {
                    attachDevice(d);
                    break;
                }
            }
            return;
        }

        // Idle / FlashMode / UpgradeMode: verify opened device is still present
        if (!m_transport.isDeviceStillPresent(deviceInfo()))
        {
            handleDeviceRemoved();
            return;
        }

        // Periodically verify the live WinUSB/libusb handle in Idle mode to catch silent
        // brownout re-enumerations that keep the exact same winDevicePath string.
        if (curState == DeviceState::Idle && m_transport.isOpen())
        {
            if (++m_idleHealthPollTick >= 2U)
            {
                m_idleHealthPollTick = 0U;
                if (!m_transport.isHandleAlive())
                {
                    AppLog::instance().warning(
                        QStringLiteral("USB"),
                        QStringLiteral("Detected stale CherryLink handle in Idle mode; attempting reopen..."));
                    if (reopenTransportHandle(1000, false))
                    {
                        refreshIdentityAndIdle();
                    }
                    else
                    {
                        handleDeviceRemoved();
                    }
                }
            }
        }
        else
        {
            m_idleHealthPollTick = 0U;
        }
    }

    void handleEnterDapMode(PinoutMode swdOrJtag)
    {
        if (m_busDebugActive)
        {
            handleBusDebugClose();
        }
        const DeviceState cur = state();
        if (cur == DeviceState::FlashMode || cur == DeviceState::UpgradeMode)
        {
            emit modeTransitionFailed(
                QStringLiteral("Forbidden transition: must return to Idle before entering DapMode"));
            return;
        }
        if (cur == DeviceState::Disconnected)
        {
            emit modeTransitionFailed(QStringLiteral("No CherryLink device connected"));
            return;
        }
        if (cur == DeviceState::DapMode)
        {
            const PinoutMode target =
                (swdOrJtag == PinoutMode::Jtag) ? PinoutMode::Jtag : PinoutMode::Swd;
            setState(DeviceState::DapMode, target);
            return;
        }

        // Idle -> DapMode: ensure Hi-Z then completely close libusb handle for dap-sidecar
        (void)DapProtocol::sendDisconnect(m_transport, nullptr);
        m_transport.close();

        const PinoutMode target =
            (swdOrJtag == PinoutMode::Jtag) ? PinoutMode::Jtag : PinoutMode::Swd;
        setState(DeviceState::DapMode, target);
        AppLog::instance().info(
            QStringLiteral("DeviceManager"),
            QStringLiteral("Transition Idle -> DapMode (%1), libusb handle released for sidecar.")
                .arg(pinoutModeTag(target)));
    }

    void handleExitDapModeToIdle()
    {
        if (state() != DeviceState::DapMode)
        {
            return;
        }

        const UsbDeviceInfo prev = deviceInfo();
        const QVector<UsbDeviceInfo> devs = m_transport.enumerateDevices();
        for (const UsbDeviceInfo &d : devs)
        {
            if (!d.isBootloader && matchesTarget(d, prev))
            {
                QString err;
                int libErr = 0;
                if (m_transport.open(d, &err, &libErr))
                {
                    (void)DapProtocol::sendDisconnect(m_transport, nullptr);
                    updateDeviceInfo(m_transport.openedDeviceInfo());
                    setState(DeviceState::Idle, PinoutMode::Idle);
                    AppLog::instance().info(
                        QStringLiteral("DeviceManager"),
                        QStringLiteral("Transition DapMode -> Idle, libusb handle reclaimed."));
                    return;
                }
                emit modeTransitionFailed(err);
                return;
            }
        }
        handleDeviceRemoved();
    }

    void handleEnterFlashMode(PinoutMode busMode, uint32_t clkHz)
    {
        const DeviceState cur = state();
        if (cur == DeviceState::DapMode || cur == DeviceState::UpgradeMode)
        {
            emit modeTransitionFailed(
                QStringLiteral("Forbidden transition: must return to Idle before entering FlashMode"));
            return;
        }
        if (cur == DeviceState::Disconnected || !m_transport.isOpen())
        {
            emit modeTransitionFailed(QStringLiteral("No CherryLink device connected"));
            return;
        }

        DapProtocol::ProgBusMode protoBus = DapProtocol::ProgBusSpi;
        if (busMode == PinoutMode::I2c)
        {
            protoBus = DapProtocol::ProgBusI2c;
        }
        else if (busMode == PinoutMode::Microwire)
        {
            protoBus = DapProtocol::ProgBusMw;
        }

        uint32_t actualHz = 0;
        QString err;
        if (!enterProgModeWithRecovery(protoBus, 0x00, clkHz, &actualHz, err))
        {
            emit modeTransitionFailed(err);
            return;
        }

        setState(DeviceState::FlashMode, busMode);
        AppLog::instance().info(
            QStringLiteral("DeviceManager"),
            QStringLiteral("Entered FlashMode (%1) @ %2 Hz").arg(pinoutModeTag(busMode)).arg(actualHz));
    }

    void handleExitFlashModeToIdle()
    {
        if (state() != DeviceState::FlashMode)
        {
            return;
        }
        QString err;
        if (!DapProtocol::exitProgMode(m_transport, &err))
        {
            AppLog::instance().warning(QStringLiteral("DeviceManager"), err);
        }
        setState(DeviceState::Idle, PinoutMode::Idle);
    }

    void handleStartFirmwareUpgrade(const FirmwareImage &image)
    {
        if (!image.isValid())
        {
            emit upgradeFinished(false, QStringLiteral("Invalid firmware image"));
            return;
        }

        const DeviceState cur = state();
        if (cur != DeviceState::Idle && cur != DeviceState::UpgradeMode)
        {
            emit upgradeFinished(
                false, QStringLiteral("Device must be in Idle or Bootloader state before upgrade"));
            return;
        }

        m_busyOperation = true;
        m_cancelFlag.store(false);
        setLocked(true);
        emit upgradeCancelAllowedChanged(true);

        const UsbDeviceInfo originInfo = deviceInfo();

        if (cur == DeviceState::Idle)
        {
            emit upgradeStageChanged(QStringLiteral("Entering Bootloader mode (0x80 / 0x81)..."));
            QString enterErr;
            if (!DapProtocol::enterBootloader(m_transport, &enterErr))
            {
                finishUpgrade(false, enterErr);
                return;
            }
            m_transport.close();
            setState(DeviceState::UpgradeMode, PinoutMode::Idle);

            emit upgradeStageChanged(QStringLiteral("Waiting for Bootloader USB re-enumeration..."));
            QString openErr;
            int libErr = 0;
            if (!waitForReenumerationAndOpen(originInfo, true, 10000, &openErr, &libErr))
            {
                if (libErr == -12 || libErr == -3)
                {
#ifdef Q_OS_LINUX
                    emit permissionErrorDetected(true, openErr);
#else
                    emit permissionErrorDetected(false, openErr);
#endif
                }
                setState(DeviceState::Disconnected, PinoutMode::Idle);
                finishUpgrade(
                    false,
                    QStringLiteral("Failed to open Bootloader WinUSB interface: %1").arg(openErr));
                return;
            }
        }

        emit upgradeStageChanged(QStringLiteral("Handshaking with Bootloader..."));
        bool cancelledBeforeErase = false;
        QElapsedTimer rateLimitTimer;
        rateLimitTimer.start();

        QString flashErr;
        const bool ok = BootloaderProtocol::flashImage(
            m_transport,
            image,
            m_cancelFlag,
            [this]() {
                emit upgradeCancelAllowedChanged(false);
                emit upgradeStageChanged(QStringLiteral("Erasing & programming Flash pages..."));
            },
            [this, &rateLimitTimer](uint32_t curPage, uint32_t totalPages) {
                if (curPage == totalPages || rateLimitTimer.elapsed() >= 30)
                {
                    rateLimitTimer.restart();
                    const int pct =
                        totalPages > 0 ? static_cast<int>((curPage * 100ULL) / totalPages) : 0;
                    emit upgradeProgressChanged(pct, curPage, totalPages);
                }
            },
            &cancelledBeforeErase,
            &flashErr);

        if (!ok)
        {
            if (cancelledBeforeErase)
            {
                emit upgradeStageChanged(QStringLiteral("Aborted before Flash erase, resetting to App..."));
                bool accepted = false;
                QString abortErr;
                if (BootloaderProtocol::safeAbort(m_transport, accepted, &abortErr) && accepted)
                {
                    m_transport.close();
                    if (waitForReenumerationAndOpen(originInfo, false, 7000))
                    {
                        refreshIdentityAndIdle();
                        finishUpgrade(false, QStringLiteral("Upgrade cancelled safely; returned to App."));
                        return;
                    }
                }
            }
            finishUpgrade(false, flashErr);
            return;
        }

        emit upgradeProgressChanged(100, image.totalPages, image.totalPages);
        emit upgradeStageChanged(
            QStringLiteral("CRC-32 verified! Waiting for device reboot into new Application..."));
        m_transport.close();

        QString reopenErr;
        if (!waitForReenumerationAndOpen(originInfo, false, 9000, &reopenErr, nullptr))
        {
            setState(DeviceState::Disconnected, PinoutMode::Idle);
            finishUpgrade(
                true,
                QStringLiteral("Firmware flashed and CRC verified, waiting for USB re-enumeration (%1).")
                    .arg(reopenErr));
            return;
        }

        refreshIdentityAndIdle();
        const DeviceIdentity id = identity();
        const QString verStr =
            id.productFwVersion.isEmpty() ? QStringLiteral("(legacy)") : id.productFwVersion;
        finishUpgrade(true,
                      QStringLiteral("Firmware upgrade succeeded! Current version: %1").arg(verStr));
    }

    void handleSafeAbortBootloader()
    {
        m_cancelFlag.store(true);
        if (m_busyOperation)
        {
            // Active flash loop will handle pre-erase cancel when reached
            return;
        }
        if (state() != DeviceState::UpgradeMode || !m_transport.isOpen())
        {
            return;
        }

        m_busyOperation = true;
        setLocked(true);
        const UsbDeviceInfo bootInfo = deviceInfo();
        bool accepted = false;
        QString err;
        if (!BootloaderProtocol::safeAbort(m_transport, accepted, &err))
        {
            setLocked(false);
            m_busyOperation = false;
            emit upgradeFinished(false, err);
            return;
        }

        if (!accepted)
        {
            setLocked(false);
            m_busyOperation = false;
            emit upgradeFinished(
                false,
                QStringLiteral(
                    "Bootloader refused exit because Flash was erased or App vector is incomplete."));
            return;
        }

        m_transport.close();
        if (waitForReenumerationAndOpen(bootInfo, false, 7000))
        {
            refreshIdentityAndIdle();
            setLocked(false);
            m_busyOperation = false;
            emit upgradeFinished(true, QStringLiteral("Exited Bootloader safely and returned to App."));
            return;
        }

        setState(DeviceState::Disconnected, PinoutMode::Idle);
        setLocked(false);
        m_busyOperation = false;
    }

    static uint32_t chipEraseTimeoutMs(uint32_t capacityBytes)
    {
        if (capacityBytes >= 128U * 1024U * 1024U)
        {
            return 900000U;
        }
        if (capacityBytes >= 64U * 1024U * 1024U)
        {
            return 600000U;
        }
        if (capacityBytes >= 32U * 1024U * 1024U)
        {
            return 300000U;
        }
        return 180000U;
    }

    void handleFlashIdentify(const ChipEntry &chip, quint32 clkHz)
    {
        ChipEntry probeChip = chip;
        probeChip.fourByteMode = false;

        QString err;
        ProgrammerProtocol::SfdpInfo sfdp;
        if (!beginFlashTask(probeChip, clkHz, err))
        {
            emit flashIdentifyFinished(false, 0U, sfdp, err);
            return;
        }

        bool ok = false;
        quint32 val = 0U;
        QString summary;
        bool transportOrAbortErr = false;
        if (probeChip.busPinoutMode() == PinoutMode::Spi)
        {
            QThread::msleep(2);

            uint32_t jedec = 0U;
            bool jedecOk = ProgrammerProtocol::spiReadJedecId(m_transport, jedec, &err);
            if (jedecOk && (jedec == 0x000000U || jedec == 0xFFFFFFU))
            {
                AppLog::instance().info(
                    QStringLiteral("Flash"),
                    QStringLiteral("Initial JEDEC 0x9F @ %1 Hz returned 0x%2; running SPI wake/reset...")
                        .arg(clkHz)
                        .arg(jedec, 6, 16, QLatin1Char('0'))
                        .toUpper());
                if (ProgrammerProtocol::spiRecoverAndWake(m_transport, &err))
                {
                    jedecOk = ProgrammerProtocol::spiReadJedecId(m_transport, jedec, &err);
                }
                else
                {
                    jedecOk = false;
                }
            }

            QString sfdpErr;
            (void)ProgrammerProtocol::spiReadSfdp(m_transport, sfdp, &sfdpErr);
            if (!sfdp.valid && jedecOk && jedec != 0x000000U && jedec != 0xFFFFFFU)
            {
                QThread::msleep(1);
                sfdpErr.clear();
                (void)ProgrammerProtocol::spiReadSfdp(m_transport, sfdp, &sfdpErr);
            }

            if (!jedecOk && !sfdp.valid)
            {
                transportOrAbortErr = true;
                summary = err;
                AppLog::instance().warning(
                    QStringLiteral("Flash"),
                    QStringLiteral("SPI identify failed @ %1 Hz: %2 (SFDP: %3)")
                        .arg(clkHz)
                        .arg(err, sfdpErr));
            }
            else if (!sfdp.valid && (jedec == 0x000000U || jedec == 0xFFFFFFU))
            {
                uint16_t rems = 0U;
                uint8_t sr1 = 0U;
                uint8_t sr2 = 0U;
                const bool remsOk = ProgrammerProtocol::spiReadRems(m_transport, rems, nullptr);
                const bool sr1Ok =
                    ProgrammerProtocol::spiReadStatusReg(m_transport, 0x05U, sr1, nullptr);
                const bool sr2Ok =
                    ProgrammerProtocol::spiReadStatusReg(m_transport, 0x35U, sr2, nullptr);
                const QString diag = QStringLiteral("RDID=0x%1, REMS=%2, SR1=%3, SR2=%4")
                                         .arg(jedec, 6, 16, QLatin1Char('0'))
                                         .toUpper()
                                         .arg(remsOk ? QStringLiteral("0x%1").arg(rems, 4, 16, QLatin1Char('0')).toUpper()
                                                     : QStringLiteral("ERR"))
                                         .arg(sr1Ok ? QStringLiteral("0x%1").arg(sr1, 2, 16, QLatin1Char('0')).toUpper()
                                                    : QStringLiteral("ERR"))
                                         .arg(sr2Ok ? QStringLiteral("0x%1").arg(sr2, 2, 16, QLatin1Char('0')).toUpper()
                                                    : QStringLiteral("ERR"));
                AppLog::instance().warning(
                    QStringLiteral("Flash"),
                    QStringLiteral("No SPI Flash @ %1 Hz (%2; SFDP: %3)")
                        .arg(clkHz)
                        .arg(diag, sfdpErr));
                summary = QStringLiteral("No SPI Flash detected (%1 - check wiring/HOLD#/VREF)")
                              .arg(diag);
            }
            else
            {
                ok = true;
                val = jedecOk ? jedec : 0U;
                uint8_t sr1 = 0U;
                uint8_t sr2 = 0U;
                uint8_t sr3 = 0U;
                const bool sr1Ok = ProgrammerProtocol::spiReadStatusReg(m_transport, 0x05U, sr1, nullptr);
                const bool sr2Ok = ProgrammerProtocol::spiReadStatusReg(m_transport, 0x35U, sr2, nullptr);
                const bool sr3Ok = ProgrammerProtocol::spiReadStatusReg(m_transport, 0x15U, sr3, nullptr);
                const uint8_t sfdpQer = sfdp.valid ? sfdp.qer : 0xFFU;
                ProgrammerProtocol::SpiStatusRegInfo stInfo;
                ProgrammerProtocol::spiDecodeStatusInfo(val, sfdpQer, sr1, sr1Ok, sr2, sr2Ok,
                                                          sr3, sr3Ok, stInfo);
                const QString jedecText =
                    QStringLiteral("JEDEC 0x%1").arg(val, 6, 16, QLatin1Char('0')).toUpper();
                auto appendStatusBadges = [&](QString &dst) {
                    if (stInfo.qeSupported)
                    {
                        dst += stInfo.qeEnabled ? QStringLiteral(" | QE=1") : QStringLiteral(" | QE=0");
                    }
                    if (stInfo.isProtected)
                    {
                        dst += stInfo.sr2Valid && !stInfo.qeInSr1Bit6 && ((sr2 & 0x40U) != 0U)
                                   ? QStringLiteral(" | Protected (SR1=0x%1, SR2=0x%2)")
                                         .arg(sr1, 2, 16, QLatin1Char('0'))
                                         .arg(sr2, 2, 16, QLatin1Char('0'))
                                         .toUpper()
                                   : QStringLiteral(" | Protected (SR1=0x%1)")
                                         .arg(sr1, 2, 16, QLatin1Char('0'))
                                         .toUpper();
                    }
                };
                if (sfdp.valid)
                {
                    summary = QStringLiteral("%1 | SFDP v%2.%3 (%4)")
                                  .arg(jedecText)
                                  .arg(sfdp.majorRev)
                                  .arg(sfdp.minorRev)
                                  .arg(ChipEntry::formatCapacity(sfdp.capacityBytes));
                    appendStatusBadges(summary);
                    AppLog::instance().info(
                        QStringLiteral("Flash"),
                        QStringLiteral("SPI identify OK @ %1 Hz: %2 (4B=%3, 4BAIT=%4, QER=%5, SR1=%6, SR2=%7, SR3=%8, QE=%9)")
                            .arg(clkHz)
                            .arg(summary)
                            .arg(sfdp.fourByteMode ? 1 : 0)
                            .arg(sfdp.has4Bait ? 1 : 0)
                            .arg(sfdp.qer)
                            .arg(sr1Ok ? QStringLiteral("0x%1").arg(sr1, 2, 16, QLatin1Char('0')).toUpper()
                                       : QStringLiteral("ERR"))
                            .arg(sr2Ok ? QStringLiteral("0x%1").arg(sr2, 2, 16, QLatin1Char('0')).toUpper()
                                       : QStringLiteral("ERR"))
                            .arg(sr3Ok ? QStringLiteral("0x%1").arg(sr3, 2, 16, QLatin1Char('0')).toUpper()
                                       : QStringLiteral("ERR"))
                            .arg(stInfo.qeSupported ? QString::number(stInfo.qeEnabled ? 1 : 0)
                                                    : QStringLiteral("N/A")));
                }
                else
                {
                    summary = QStringLiteral("%1 (no SFDP)").arg(jedecText);
                    appendStatusBadges(summary);
                    AppLog::instance().warning(
                        QStringLiteral("Flash"),
                        QStringLiteral("SPI identify partial @ %1 Hz: %2 (SFDP error: %3, SR1=%4, SR2=%5, SR3=%6, QE=%7)")
                            .arg(clkHz)
                            .arg(jedecText, sfdpErr)
                            .arg(sr1Ok ? QStringLiteral("0x%1").arg(sr1, 2, 16, QLatin1Char('0')).toUpper()
                                       : QStringLiteral("ERR"))
                            .arg(sr2Ok ? QStringLiteral("0x%1").arg(sr2, 2, 16, QLatin1Char('0')).toUpper()
                                       : QStringLiteral("ERR"))
                            .arg(sr3Ok ? QStringLiteral("0x%1").arg(sr3, 2, 16, QLatin1Char('0')).toUpper()
                                       : QStringLiteral("ERR"))
                            .arg(stInfo.qeSupported ? QString::number(stInfo.qeEnabled ? 1 : 0)
                                                    : QStringLiteral("N/A")));
                }
            }
        }
        else if (probeChip.busPinoutMode() == PinoutMode::I2c)
        {
            QVector<uint8_t> ackedAddrs;
            if (ProgrammerProtocol::i2cScanBus(m_transport, ackedAddrs, &err))
            {
                if (!ackedAddrs.isEmpty())
                {
                    ok = true;
                    val = ackedAddrs.contains(probeChip.devAddr7b) ? probeChip.devAddr7b : 0U;
                    if (val == 0U)
                    {
                        for (uint8_t a : ackedAddrs)
                        {
                            if (a >= 0x50U && a <= 0x57U)
                            {
                                val = a;
                                break;
                            }
                        }
                    }
                    if (val == 0U)
                    {
                        val = ackedAddrs.first();
                    }

                    QStringList hexList;
                    hexList.reserve(ackedAddrs.size());
                    for (uint8_t a : ackedAddrs)
                    {
                        hexList.push_back(
                            QStringLiteral("0x%1").arg(a, 2, 16, QLatin1Char('0')).toUpper());
                    }
                    summary = QStringLiteral("I2C ACK: %1 (%2 device(s))")
                                  .arg(hexList.join(QStringLiteral(", ")))
                                  .arg(ackedAddrs.size());
                    AppLog::instance().info(
                        QStringLiteral("Flash"),
                        QStringLiteral("I2C bus scan @ %1 Hz: %2").arg(clkHz).arg(summary));
                }
                else
                {
                    ok = false;
                    val = 0U;
                    summary =
                        QStringLiteral("No I2C device ACK on 0x08..0x77 (check pull-ups & VREF)");
                    AppLog::instance().warning(QStringLiteral("Flash"), summary);
                }
            }
            else
            {
                transportOrAbortErr = true;
                summary = err;
            }
        }
        else
        {
            summary = QStringLiteral("Microwire does not support ID probing");
        }

        endFlashTask(probeChip, transportOrAbortErr, false);
        emit flashIdentifyFinished(ok, val, sfdp, summary);
    }

    void handleFlashRead(const ChipEntry &chip, quint32 clkHz, quint32 startAddr = 0U,
                         quint32 length = 0U)
    {
        const uint32_t readLen = (length == 0U) ? chip.capacityBytes : length;
        if (readLen == 0U || static_cast<uint64_t>(startAddr) >= chip.capacityBytes ||
            static_cast<uint64_t>(startAddr) + static_cast<uint64_t>(readLen) > chip.capacityBytes)
        {
            emit flashReadFinished(
                false, QByteArray(),
                QStringLiteral("Read range 0x%1 + %2 bytes exceeds %3 capacity (%4 bytes)")
                    .arg(startAddr, 4, 16, QLatin1Char('0'))
                    .arg(readLen)
                    .arg(chip.name)
                    .arg(chip.capacityBytes),
                0.0, 0.0);
            return;
        }

        QString err;
        if (!beginFlashTask(chip, clkHz, err))
        {
            emit flashReadFinished(false, QByteArray(), err, 0.0, 0.0);
            return;
        }

        QElapsedTimer totalTimer;
        totalTimer.start();
        QElapsedTimer throttleTimer;
        throttleTimer.start();

        auto onProgress = [&](uint32_t done, uint32_t total) {
            if (done >= total || throttleTimer.elapsed() >= 50)
            {
                throttleTimer.restart();
                const double elapsed = qMax(0.001, totalTimer.elapsed() / 1000.0);
                const double speed = (done / 1024.0) / elapsed;
                const int pct = total > 0 ? static_cast<int>((static_cast<uint64_t>(done) * 100ULL) / total) : 0;
                emit flashProgressChanged(pct, QStringLiteral("Reading %1...").arg(chip.name), speed, elapsed);
            }
        };

        QByteArray data;
        bool ok = false;
        bool streamErr = false;
        if (chip.category == ChipCategory::SpiFlash || chip.category == ChipCategory::SpiEeprom)
        {
            data.reserve(static_cast<qsizetype>(readLen));
            ok = true;
            uint32_t done = 0U;
            while (done < readLen && ok)
            {
                if (m_flashAbortFlag.load())
                {
                    ok = false;
                    err = QStringLiteral("SPI read cancelled by user");
                    break;
                }
                const uint32_t chunkLen = qMin<uint32_t>(readLen - done, kSpiReadStreamChunkBytes);
                QByteArray chunk;
                uint32_t devCrc = 0U;
                auto chunkProg = [&](uint32_t chunkDone, uint32_t) {
                    onProgress(done + chunkDone, readLen);
                };
                QString chunkErr;
                if (!ProgrammerProtocol::spiReadStream(m_transport, chip.readOp, chip.addrBytes, 0U,
                                                       startAddr + done, chunkLen, chunk, &devCrc,
                                                       chunkProg, &m_flashAbortFlag, &chunkErr))
                {
                    ok = false;
                    streamErr = true;
                    err = QStringLiteral("Read failed @ 0x%1: %2")
                              .arg(startAddr + done, 8, 16, QLatin1Char('0'))
                              .toUpper()
                              .arg(chunkErr);
                    break;
                }
                data.append(chunk);
                done += chunkLen;
            }
        }
        else if (chip.category == ChipCategory::I2cEeprom)
        {
            ok = ProgrammerProtocol::i2cReadRange(m_transport, chip.devAddr7b, chip.addrBytes,
                                                  chip.blkBits, startAddr, readLen, data,
                                                  onProgress, &m_flashAbortFlag, &err);
        }
        else
        {
            ok = ProgrammerProtocol::mwReadRange(m_transport, chip.addrBits, chip.org16Bit,
                                                 readLen, data, onProgress,
                                                 &m_flashAbortFlag, &err);
        }

        const double elapsed = qMax(0.001, totalTimer.elapsed() / 1000.0);
        const double speed = (data.size() / 1024.0) / elapsed;
        if (!ok)
        {
            AppLog::instance().warning(
                QStringLiteral("Flash"),
                QStringLiteral("Flash read failed (%1 @ %2 Hz, %3 B): %4")
                    .arg(chip.name)
                    .arg(clkHz)
                    .arg(readLen)
                    .arg(err));
        }
        endFlashTask(chip, !ok, streamErr);
        if (ok)
        {
            emit flashReadFinished(
                true, data,
                QStringLiteral("Read %1 @ 0x%2 (%3 bytes) complete")
                    .arg(chip.name)
                    .arg(startAddr, 4, 16, QLatin1Char('0'))
                    .toUpper()
                    .arg(data.size()),
                speed, elapsed);
        }
        else
        {
            emit flashReadFinished(false, QByteArray(), err, speed, elapsed);
        }
    }

    void handleFlashErase(const ChipEntry &chip, quint32 clkHz)
    {
        QString err;
        if (!beginFlashTask(chip, clkHz, err))
        {
            emit flashOperationFinished(false, err, 0.0, 0.0);
            return;
        }

        QElapsedTimer totalTimer;
        totalTimer.start();
        emit flashProgressChanged(5, QStringLiteral("Erasing %1...").arg(chip.name), 0.0, 0.0);

        bool ok = false;
        bool streamErr = false;
        if (chip.category == ChipCategory::SpiFlash)
        {
            uint8_t mfgId = static_cast<uint8_t>((chip.jedecId >> 16) & 0xFFU);
            if (mfgId == 0U)
            {
                uint32_t liveJedec = 0U;
                if (ProgrammerProtocol::spiReadJedecId(m_transport, liveJedec, nullptr))
                {
                    mfgId = static_cast<uint8_t>((liveJedec >> 16) & 0xFFU);
                }
            }
            bool wasProtected = false;
            uint8_t sr1Before = 0U;
            uint8_t sr2Before = 0U;
            if (!ProgrammerProtocol::spiUnlockProtection(
                    m_transport, mfgId, &wasProtected, &sr1Before, &sr2Before, 0xFFU, &err))
            {
                ok = false;
            }
            else
            {
                if (wasProtected)
                {
                    uint8_t sr1After = 0U;
                    uint8_t sr2After = 0U;
                    (void)ProgrammerProtocol::spiReadStatusReg(m_transport, 0x05U, sr1After, nullptr);
                    (void)ProgrammerProtocol::spiReadStatusReg(m_transport, 0x35U, sr2After, nullptr);
                    AppLog::instance().info(
                        QStringLiteral("Flash"),
                        QStringLiteral("Cleared SPI write protection before erase (SR1: 0x%1->0x%2, SR2: 0x%3->0x%4)")
                            .arg(sr1Before, 2, 16, QLatin1Char('0'))
                            .arg(sr1After, 2, 16, QLatin1Char('0'))
                            .arg(sr2Before, 2, 16, QLatin1Char('0'))
                            .arg(sr2After, 2, 16, QLatin1Char('0'))
                            .toUpper());
                }
                ok = ProgrammerProtocol::spiErase(
                    m_transport, chip.chipEraseOp, 0U, 0U, chipEraseTimeoutMs(chip.capacityBytes),
                    &err);
                if (ok)
                {
                    // Guard against silent chip-erase rejection: spot-check the first 256 bytes.
                    const uint32_t sampleLen = qMin<uint32_t>(256U, chip.capacityBytes);
                    QByteArray sample;
                    QString sampleErr;
                    if (!ProgrammerProtocol::spiReadStream(
                            m_transport, chip.readOp, chip.addrBytes, 0U, 0U, sampleLen, sample,
                            nullptr, {}, &m_flashAbortFlag, &sampleErr))
                    {
                        ok = false;
                        streamErr = true;
                        err = sampleErr;
                    }
                    else
                    {
                        for (int idx = 0; idx < sample.size(); ++idx)
                        {
                            const uint8_t b = static_cast<uint8_t>(sample[idx]);
                            if (b != 0xFFU)
                            {
                                ok = false;
                                err = QStringLiteral(
                                          "Chip erase command returned OK in %1 ms, but address 0x%2 "
                                          "is still non-blank (0x%3). Flash may be write-protected "
                                          "(check WP# pin) or chip erase opcode 0x%4 is unsupported.")
                                          .arg(totalTimer.elapsed())
                                          .arg(QString::number(idx, 16).rightJustified(6, QLatin1Char('0')).toUpper())
                                          .arg(QString::number(b, 16).rightJustified(2, QLatin1Char('0')).toUpper())
                                          .arg(QString::number(chip.chipEraseOp, 16).rightJustified(2, QLatin1Char('0')).toUpper());
                                break;
                            }
                        }
                    }
                }
            }
        }
        else if (chip.category == ChipCategory::MicrowireEeprom)
        {
            ok = ProgrammerProtocol::mwEraseAll(m_transport, chip.addrBits, chip.org16Bit, 100U, &err);
        }
        else
        {
            // 24xx I2C & 25xx SPI EEPROM erase by writing 0xFF across capacity
            const QByteArray ffData(static_cast<qsizetype>(chip.capacityBytes), static_cast<char>(0xFF));
            QElapsedTimer throttleTimer;
            throttleTimer.start();
            auto onProgress = [&](uint32_t done, uint32_t total) {
                if (done >= total || throttleTimer.elapsed() >= 50)
                {
                    throttleTimer.restart();
                    const double el = qMax(0.001, totalTimer.elapsed() / 1000.0);
                    const double spd = (done / 1024.0) / el;
                    const int pct = total > 0 ? static_cast<int>((static_cast<uint64_t>(done) * 100ULL) / total) : 0;
                    emit flashProgressChanged(pct, QStringLiteral("Erasing %1 (0xFF fill)...").arg(chip.name), spd, el);
                }
            };
            if (chip.category == ChipCategory::SpiEeprom)
            {
                ok = writeSpiChunked(chip, ffData, 0U, 0, 100, QStringLiteral("Erasing %1 (0xFF fill)...").arg(chip.name),
                                     totalTimer, throttleTimer, streamErr, err);
                Q_UNUSED(onProgress)
            }
            else
            {
                ok = ProgrammerProtocol::i2cWriteRange(
                    m_transport, chip.devAddr7b, chip.addrBytes, chip.blkBits, chip.pageSize,
                    qMax<uint16_t>(50U, chip.writeDelayMs * 5U), 0U, ffData, onProgress,
                    &m_flashAbortFlag, &err);
            }
        }

        const double elapsed = qMax(0.001, totalTimer.elapsed() / 1000.0);
        const double speed = ok ? ((chip.capacityBytes / 1024.0) / elapsed) : 0.0;
        if (!ok)
        {
            AppLog::instance().warning(
                QStringLiteral("Flash"),
                QStringLiteral("Flash erase failed (%1 @ %2 Hz): %3")
                    .arg(chip.name)
                    .arg(clkHz)
                    .arg(err));
        }
        endFlashTask(chip, !ok, streamErr);
        emit flashProgressChanged(ok ? 100 : 0, ok ? QStringLiteral("Erase complete") : err, speed, elapsed);
        emit flashOperationFinished(
            ok, ok ? QStringLiteral("Erased %1 successfully").arg(chip.name) : err, speed, elapsed);
    }

    void handleFlashWrite(const ChipEntry &chip, quint32 clkHz, const QByteArray &data,
                          bool fullChipErase, bool verifyAfter, quint32 startAddr = 0U)
    {
        QString err;
        if (data.isEmpty())
        {
            emit flashOperationFinished(false, QStringLiteral("Write buffer is empty"), 0.0, 0.0);
            return;
        }
        const uint64_t endAddr =
            static_cast<uint64_t>(startAddr) + static_cast<uint64_t>(data.size());
        if (static_cast<uint64_t>(startAddr) >= static_cast<uint64_t>(chip.capacityBytes) ||
            endAddr > static_cast<uint64_t>(chip.capacityBytes))
        {
            emit flashOperationFinished(
                false,
                QStringLiteral("Write blocked: range 0x%1 + %2 bytes exceeds %3 capacity (%4 bytes)")
                    .arg(startAddr, 4, 16, QLatin1Char('0'))
                    .toUpper()
                    .arg(data.size())
                    .arg(chip.name)
                    .arg(chip.capacityBytes),
                0.0, 0.0);
            return;
        }
        if (!beginFlashTask(chip, clkHz, err))
        {
            emit flashOperationFinished(false, err, 0.0, 0.0);
            return;
        }

        const uint32_t writeLen = static_cast<uint32_t>(data.size());
        const QByteArray &payload = data;

        QElapsedTimer totalTimer;
        totalTimer.start();
        QElapsedTimer throttleTimer;
        throttleTimer.start();
        bool ok = true;
        bool writeStreamingFailed = false;

        if (chip.category == ChipCategory::SpiFlash)
        {
            uint8_t mfgId = static_cast<uint8_t>((chip.jedecId >> 16) & 0xFFU);
            if (mfgId == 0U)
            {
                uint32_t liveJedec = 0U;
                if (ProgrammerProtocol::spiReadJedecId(m_transport, liveJedec, nullptr))
                {
                    mfgId = static_cast<uint8_t>((liveJedec >> 16) & 0xFFU);
                }
            }
            bool wasProtected = false;
            uint8_t sr1Before = 0U;
            uint8_t sr2Before = 0U;
            if (!ProgrammerProtocol::spiUnlockProtection(
                    m_transport, mfgId, &wasProtected, &sr1Before, &sr2Before, 0xFFU, &err))
            {
                ok = false;
            }
            else if (wasProtected)
            {
                uint8_t sr1After = 0U;
                uint8_t sr2After = 0U;
                (void)ProgrammerProtocol::spiReadStatusReg(m_transport, 0x05U, sr1After, nullptr);
                (void)ProgrammerProtocol::spiReadStatusReg(m_transport, 0x35U, sr2After, nullptr);
                AppLog::instance().info(
                    QStringLiteral("Flash"),
                    QStringLiteral("Cleared SPI write protection before write (SR1: 0x%1->0x%2, SR2: 0x%3->0x%4)")
                        .arg(sr1Before, 2, 16, QLatin1Char('0'))
                        .arg(sr1After, 2, 16, QLatin1Char('0'))
                        .arg(sr2Before, 2, 16, QLatin1Char('0'))
                        .arg(sr2After, 2, 16, QLatin1Char('0'))
                        .toUpper());
            }

            if (!ok)
            {
            }
            else if (fullChipErase)
            {
                emit flashProgressChanged(2, QStringLiteral("Chip erasing %1...").arg(chip.name), 0.0,
                                          totalTimer.elapsed() / 1000.0);
                ok = ProgrammerProtocol::spiErase(
                    m_transport, chip.chipEraseOp, 0U, 0U, chipEraseTimeoutMs(chip.capacityBytes),
                    &err);
            }
            else
            {
                const uint32_t secSize = qMax<uint32_t>(4096U, chip.sectorSize);
                const uint32_t blkSize = qMax<uint32_t>(secSize, chip.blockSize);
                const uint32_t eraseEnd = startAddr + writeLen;
                uint32_t addr = (startAddr / secSize) * secSize;
                const uint32_t eraseBase = addr;
                const uint32_t eraseSpan = qMax<uint32_t>(1U, eraseEnd - eraseBase);
                while (addr < eraseEnd && ok)
                {
                    if (m_flashAbortFlag.load())
                    {
                        ok = false;
                        err = QStringLiteral("Operation aborted during erase");
                        break;
                    }
                    const bool useBlock = (chip.blockEraseOp != 0U) && ((addr % blkSize) == 0U) &&
                                          (addr + blkSize <= eraseEnd);
                    const uint32_t step = useBlock ? blkSize : secSize;
                    const uint8_t op = useBlock ? chip.blockEraseOp : chip.sectorEraseOp;
                    ok = ProgrammerProtocol::spiErase(m_transport, op, chip.addrBytes, addr, 10000U, &err);
                    addr += step;
                    if (throttleTimer.elapsed() >= 50 || addr >= eraseEnd)
                    {
                        throttleTimer.restart();
                        const int pct = static_cast<int>(
                            (static_cast<uint64_t>(qMin(addr, eraseEnd) - eraseBase) * 25ULL) /
                            eraseSpan);
                        emit flashProgressChanged(pct, QStringLiteral("Erasing sectors..."), 0.0,
                                                  totalTimer.elapsed() / 1000.0);
                    }
                }
            }
        }
        else if (fullChipErase && chip.category == ChipCategory::MicrowireEeprom)
        {
            emit flashProgressChanged(5, QStringLiteral("Erasing Microwire EEPROM..."), 0.0,
                                      totalTimer.elapsed() / 1000.0);
            ok = ProgrammerProtocol::mwEraseAll(m_transport, chip.addrBits, chip.org16Bit, 100U, &err);
        }

        if (ok)
        {
            const int basePct = (chip.category == ChipCategory::SpiFlash) ? 25 : 0;
            const int endPct = verifyAfter ? 85 : 100;
            const int spanPct = endPct - basePct;
            auto onProgress = [&](uint32_t done, uint32_t total) {
                if (done >= total || throttleTimer.elapsed() >= 50)
                {
                    throttleTimer.restart();
                    const double el = qMax(0.001, totalTimer.elapsed() / 1000.0);
                    const double spd = (done / 1024.0) / el;
                    const int pct = basePct + (total > 0 ? static_cast<int>((static_cast<uint64_t>(done) * spanPct) / total) : 0);
                    emit flashProgressChanged(pct, QStringLiteral("Writing %1...").arg(chip.name), spd, el);
                }
            };

            if (chip.category == ChipCategory::SpiFlash || chip.category == ChipCategory::SpiEeprom)
            {
                ok = writeSpiChunked(chip, payload, startAddr, basePct, endPct,
                                     QStringLiteral("Writing %1...").arg(chip.name),
                                     totalTimer, throttleTimer, writeStreamingFailed, err);
            }
            else if (chip.category == ChipCategory::I2cEeprom)
            {
                ok = ProgrammerProtocol::i2cWriteRange(
                    m_transport, chip.devAddr7b, chip.addrBytes, chip.blkBits, chip.pageSize,
                    qMax<uint16_t>(50U, chip.writeDelayMs * 5U), startAddr, payload, onProgress,
                    &m_flashAbortFlag, &err);
            }
            else
            {
                ok = ProgrammerProtocol::mwWriteRange(
                    m_transport, chip.addrBits, chip.org16Bit,
                    qMax<uint16_t>(30U, chip.writeDelayMs * 2U), payload, onProgress,
                    &m_flashAbortFlag, &err);
            }
        }

        if (ok && verifyAfter)
        {
            if (chip.category == ChipCategory::SpiFlash || chip.category == ChipCategory::SpiEeprom)
            {
                ok = verifySpiRangeChunked(chip, clkHz, startAddr, payload, 85, 100,
                                           totalTimer, throttleTimer, err);
            }
            else
            {
                emit flashProgressChanged(90, QStringLiteral("Verifying on-chip CRC-32..."), 0.0,
                                          totalTimer.elapsed() / 1000.0);
                const uint32_t hostCrc = ProgrammerProtocol::calcIeeeCrc32(
                    reinterpret_cast<const uint8_t *>(payload.constData()),
                    static_cast<size_t>(payload.size()));
                uint32_t devCrc = 0U;
                ok = queryChipCrc32(chip, clkHz, startAddr, writeLen, devCrc, err);
                if (ok && devCrc != hostCrc)
                {
                    ok = false;
                    err = QStringLiteral("CRC-32 mismatch (expected 0x%1, chip 0x%2)")
                              .arg(hostCrc, 8, 16, QLatin1Char('0'))
                              .arg(devCrc, 8, 16, QLatin1Char('0'));
                }
            }
        }

        const double elapsed = qMax(0.001, totalTimer.elapsed() / 1000.0);
        const double speed = (writeLen / 1024.0) / elapsed;
        if (!ok)
        {
            AppLog::instance().warning(
                QStringLiteral("Flash"),
                QStringLiteral("Flash write failed (%1 @ %2 Hz, %3 B): %4")
                    .arg(chip.name)
                    .arg(clkHz)
                    .arg(writeLen)
                    .arg(err));
        }
        endFlashTask(chip, !ok, writeStreamingFailed);
        emit flashProgressChanged(ok ? 100 : 0, ok ? QStringLiteral("Write complete") : err, speed, elapsed);
        emit flashOperationFinished(
            ok,
            ok ? QStringLiteral("Programmed %1 @ 0x%2 (%3 bytes)%4")
                     .arg(chip.name)
                     .arg(startAddr, 4, 16, QLatin1Char('0'))
                     .toUpper()
                     .arg(writeLen)
                     .arg(verifyAfter ? QStringLiteral(" & CRC verified") : QString())
               : err,
            speed, elapsed);
    }

    void handleFlashVerify(const ChipEntry &chip, quint32 clkHz, const QByteArray &expectedData,
                           quint32 startAddr = 0U)
    {
        QString err;
        if (expectedData.isEmpty())
        {
            emit flashOperationFinished(false, QStringLiteral("Buffer is empty"), 0.0, 0.0);
            return;
        }
        const uint64_t endAddr =
            static_cast<uint64_t>(startAddr) + static_cast<uint64_t>(expectedData.size());
        if (static_cast<uint64_t>(startAddr) >= static_cast<uint64_t>(chip.capacityBytes) ||
            endAddr > static_cast<uint64_t>(chip.capacityBytes))
        {
            emit flashOperationFinished(
                false,
                QStringLiteral("Verify range 0x%1 + %2 bytes exceeds %3 capacity (%4 bytes)")
                    .arg(startAddr, 4, 16, QLatin1Char('0'))
                    .toUpper()
                    .arg(expectedData.size())
                    .arg(chip.name)
                    .arg(chip.capacityBytes),
                0.0, 0.0);
            return;
        }
        if (!beginFlashTask(chip, clkHz, err))
        {
            emit flashOperationFinished(false, err, 0.0, 0.0);
            return;
        }

        QElapsedTimer totalTimer;
        totalTimer.start();
        QElapsedTimer throttleTimer;
        throttleTimer.start();
        const uint32_t verifyLen = static_cast<uint32_t>(expectedData.size());
        const uint32_t hostCrc = ProgrammerProtocol::calcIeeeCrc32(
            reinterpret_cast<const uint8_t *>(expectedData.constData()),
            static_cast<size_t>(verifyLen));

        bool ok = false;
        if (chip.category == ChipCategory::SpiFlash || chip.category == ChipCategory::SpiEeprom)
        {
            ok = verifySpiRangeChunked(chip, clkHz, startAddr, expectedData, 5, 100,
                                       totalTimer, throttleTimer, err);
        }
        else
        {
            emit flashProgressChanged(20, QStringLiteral("Computing on-chip CRC-32..."), 0.0, 0.0);
            uint32_t devCrc = 0U;
            ok = queryChipCrc32(chip, clkHz, startAddr, verifyLen, devCrc, err);
            if (ok && devCrc != hostCrc)
            {
                ok = false;
                err = QStringLiteral("Verify FAILED @ 0x%1 (buffer 0x%2 != chip 0x%3)")
                          .arg(startAddr, 4, 16, QLatin1Char('0'))
                          .toUpper()
                          .arg(hostCrc, 8, 16, QLatin1Char('0'))
                          .arg(devCrc, 8, 16, QLatin1Char('0'));
            }
        }

        const double elapsed = qMax(0.001, totalTimer.elapsed() / 1000.0);
        const double speed = (verifyLen / 1024.0) / elapsed;
        if (!ok)
        {
            AppLog::instance().warning(
                QStringLiteral("Flash"),
                QStringLiteral("Flash verify failed (%1 @ %2 Hz, %3 B): %4")
                    .arg(chip.name)
                    .arg(clkHz)
                    .arg(verifyLen)
                    .arg(err));
        }
        endFlashTask(chip, !ok, false);
        emit flashProgressChanged(ok ? 100 : 0, ok ? QStringLiteral("Verified OK") : err, speed, elapsed);
        emit flashOperationFinished(
            ok,
            ok ? QStringLiteral("Verify PASSED @ 0x%1 (CRC32: 0x%2, %3 bytes)")
                     .arg(startAddr, 4, 16, QLatin1Char('0'))
                     .toUpper()
                     .arg(hostCrc, 8, 16, QLatin1Char('0'))
                     .arg(verifyLen)
               : err,
            speed, elapsed);
    }

    void handleFlashBlankCheck(const ChipEntry &chip, quint32 clkHz)
    {
        QString err;
        if (!beginFlashTask(chip, clkHz, err))
        {
            emit flashOperationFinished(false, err, 0.0, 0.0);
            return;
        }

        QElapsedTimer totalTimer;
        totalTimer.start();
        QElapsedTimer throttleTimer;
        throttleTimer.start();

        const uint32_t expectedFfCrc =
            ProgrammerProtocol::calcConstantByteIeeeCrc32(chip.capacityBytes, 0xFFU);
        bool ok = false;
        if (chip.category == ChipCategory::SpiFlash || chip.category == ChipCategory::SpiEeprom)
        {
            ok = blankCheckSpiChunked(chip, clkHz, totalTimer, throttleTimer, err);
        }
        else
        {
            emit flashProgressChanged(20, QStringLiteral("Blank checking via on-chip CRC-32..."), 0.0, 0.0);
            uint32_t devCrc = 0U;
            ok = queryChipCrc32(chip, clkHz, 0U, chip.capacityBytes, devCrc, err);
            if (ok && devCrc != expectedFfCrc)
            {
                ok = false;
                err = QStringLiteral("Chip is NOT blank (chip CRC 0x%1 != empty CRC 0x%2)")
                          .arg(devCrc, 8, 16, QLatin1Char('0'))
                          .arg(expectedFfCrc, 8, 16, QLatin1Char('0'));
            }
        }

        const double elapsed = qMax(0.001, totalTimer.elapsed() / 1000.0);
        const double speed = (chip.capacityBytes / 1024.0) / elapsed;
        if (!ok)
        {
            AppLog::instance().warning(
                QStringLiteral("Flash"),
                QStringLiteral("Flash blank check failed (%1 @ %2 Hz): %3")
                    .arg(chip.name)
                    .arg(clkHz)
                    .arg(err));
        }
        endFlashTask(chip, !ok, false);
        emit flashProgressChanged(ok ? 100 : 0, ok ? QStringLiteral("Blank") : err, speed, elapsed);
        emit flashOperationFinished(
            ok,
            ok ? QStringLiteral("Chip is BLANK (0xFF verified, CRC32: 0x%1)")
                     .arg(expectedFfCrc, 8, 16, QLatin1Char('0'))
               : err,
            speed, elapsed);
    }

    void handleFlashReadStatusRegs(const ChipEntry &chip, quint32 clkHz)
    {
        ProgrammerProtocol::SpiStatusRegInfo info;
        if (chip.category != ChipCategory::SpiFlash)
        {
            emit flashStatusRegsReadFinished(
                false, info,
                QCoreApplication::translate(
                    "CherryLink::FlashPage",
                    "Status registers (SR1/SR2/SR3) & QE are only supported on 25/SPI Flash"));
            return;
        }
        QString err;
        if (!beginFlashTask(chip, clkHz, err))
        {
            emit flashStatusRegsReadFinished(false, info, err);
            return;
        }
        const bool ok = ProgrammerProtocol::spiReadStatusAll(m_transport, info, &err);
        endFlashTask(chip, !ok, false);
        if (ok)
        {
            const QString msg =
                QStringLiteral("JEDEC 0x%1 | SR1=0x%2, SR2=%3, SR3=%4 | QE=%5 (QER=%6)")
                    .arg(info.jedecId, 6, 16, QLatin1Char('0'))
                    .toUpper()
                    .arg(info.sr1, 2, 16, QLatin1Char('0'))
                    .toUpper()
                    .arg(info.sr2Valid
                             ? QStringLiteral("0x%1").arg(info.sr2, 2, 16, QLatin1Char('0')).toUpper()
                             : QStringLiteral("N/A"))
                    .arg(info.sr3Valid
                             ? QStringLiteral("0x%1").arg(info.sr3, 2, 16, QLatin1Char('0')).toUpper()
                             : QStringLiteral("N/A"))
                    .arg(info.qeSupported ? QString::number(info.qeEnabled ? 1 : 0)
                                          : QStringLiteral("N/A"))
                    .arg(info.sfdpQer);
            AppLog::instance().info(QStringLiteral("Flash"),
                                    QStringLiteral("Read status registers: %1").arg(msg));
            emit flashStatusRegsReadFinished(true, info, msg);
        }
        else
        {
            AppLog::instance().warning(
                QStringLiteral("Flash"),
                QStringLiteral("Read status registers failed (%1): %2").arg(chip.name, err));
            emit flashStatusRegsReadFinished(false, info, err);
        }
    }

    void handleFlashWriteStatusRegs(const ChipEntry &chip, quint32 clkHz,
                                    bool writeSr1, quint8 sr1Val,
                                    bool writeSr2, quint8 sr2Val,
                                    bool writeSr3, quint8 sr3Val,
                                    bool volatileOnly)
    {
        ProgrammerProtocol::SpiStatusRegInfo readback;
        if (chip.category != ChipCategory::SpiFlash)
        {
            emit flashStatusRegsWriteFinished(
                false, readback,
                QCoreApplication::translate(
                    "CherryLink::FlashPage",
                    "Status registers (SR1/SR2/SR3) & QE are only supported on 25/SPI Flash"));
            return;
        }
        QString err;
        if (!beginFlashTask(chip, clkHz, err))
        {
            emit flashStatusRegsWriteFinished(false, readback, err);
            return;
        }
        uint8_t mfgId = static_cast<uint8_t>((chip.jedecId >> 16) & 0xFFU);
        if (mfgId == 0U)
        {
            uint32_t liveJedec = 0U;
            if (ProgrammerProtocol::spiReadJedecId(m_transport, liveJedec, nullptr))
            {
                mfgId = static_cast<uint8_t>((liveJedec >> 16) & 0xFFU);
            }
        }
        const bool ok = ProgrammerProtocol::spiWriteStatusRegs(
            m_transport, mfgId, 0xFFU, writeSr1, sr1Val, writeSr2, sr2Val, writeSr3, sr3Val,
            volatileOnly, &readback, &err);
        endFlashTask(chip, !ok, false);
        if (ok)
        {
            const QString msg =
                QStringLiteral("Updated status registers (%1): SR1=0x%2, SR2=%3, SR3=%4, QE=%5")
                    .arg(volatileOnly ? QStringLiteral("volatile 0x50")
                                      : QStringLiteral("non-volatile 0x06"))
                    .arg(readback.sr1, 2, 16, QLatin1Char('0'))
                    .toUpper()
                    .arg(readback.sr2Valid
                             ? QStringLiteral("0x%1").arg(readback.sr2, 2, 16, QLatin1Char('0')).toUpper()
                             : QStringLiteral("N/A"))
                    .arg(readback.sr3Valid
                             ? QStringLiteral("0x%1").arg(readback.sr3, 2, 16, QLatin1Char('0')).toUpper()
                             : QStringLiteral("N/A"))
                    .arg(readback.qeSupported ? QString::number(readback.qeEnabled ? 1 : 0)
                                              : QStringLiteral("N/A"));
            AppLog::instance().info(QStringLiteral("Flash"), msg);
            emit flashStatusRegsWriteFinished(true, readback, msg);
        }
        else
        {
            AppLog::instance().warning(
                QStringLiteral("Flash"),
                QStringLiteral("Write status registers failed (%1): %2").arg(chip.name, err));
            emit flashStatusRegsWriteFinished(false, readback, err);
        }
    }

    void handleFlashReadSecurity(const ChipEntry &chip, quint32 clkHz)
    {
        if (chip.category != ChipCategory::SpiFlash)
        {
            emit flashSecurityReadFinished(
                false, QByteArray(), {},
                QCoreApplication::translate(
                    "CherryLink::FlashPage",
                    "UID & Security Registers are only supported on 25/SPI Flash"));
            return;
        }
        QString err;
        if (!beginFlashTask(chip, clkHz, err))
        {
            emit flashSecurityReadFinished(false, QByteArray(), {}, err);
            return;
        }
        QByteArray uid;
        bool ok = ProgrammerProtocol::spiReadUniqueId(m_transport, uid, &err);
        QVector<QByteArray> regs;
        if (ok)
        {
            for (uint8_t idx = 1U; idx <= 3U; ++idx)
            {
                QByteArray regData;
                if (!ProgrammerProtocol::spiReadSecurityReg(m_transport, idx, 256U, regData, &err))
                {
                    ok = false;
                    break;
                }
                regs.push_back(regData);
            }
        }
        endFlashTask(chip, !ok, false);
        if (ok)
        {
            const QString msg = QStringLiteral("UID: %1 | Read Security Reg 1..3 (256 B each)")
                                    .arg(QString::fromLatin1(uid.left(8).toHex(' ').toUpper()));
            AppLog::instance().info(QStringLiteral("Flash"), msg);
            emit flashSecurityReadFinished(true, uid, regs, msg);
        }
        else
        {
            AppLog::instance().warning(
                QStringLiteral("Flash"),
                QStringLiteral("Read UID/Security Reg failed (%1): %2").arg(chip.name, err));
            emit flashSecurityReadFinished(false, uid, regs, err);
        }
    }

    void handleFlashEraseSecurityReg(const ChipEntry &chip, quint32 clkHz, quint8 regIndex)
    {
        if (chip.category != ChipCategory::SpiFlash)
        {
            emit flashSecurityOpFinished(
                false,
                QCoreApplication::translate(
                    "CherryLink::FlashPage",
                    "UID & Security Registers are only supported on 25/SPI Flash"));
            return;
        }
        QString err;
        if (!beginFlashTask(chip, clkHz, err))
        {
            emit flashSecurityOpFinished(false, err);
            return;
        }
        const bool ok = ProgrammerProtocol::spiEraseSecurityReg(m_transport, regIndex, &err);
        endFlashTask(chip, !ok, false);
        if (ok)
        {
            const QString msg = QStringLiteral("Erased Security Register #%1").arg(regIndex);
            AppLog::instance().info(QStringLiteral("Flash"), msg);
            emit flashSecurityOpFinished(true, msg);
        }
        else
        {
            AppLog::instance().warning(QStringLiteral("Flash"), err);
            emit flashSecurityOpFinished(false, err);
        }
    }

    void handleFlashWriteSecurityReg(const ChipEntry &chip, quint32 clkHz, quint8 regIndex,
                                     const QByteArray &data)
    {
        if (chip.category != ChipCategory::SpiFlash)
        {
            emit flashSecurityOpFinished(
                false,
                QCoreApplication::translate(
                    "CherryLink::FlashPage",
                    "UID & Security Registers are only supported on 25/SPI Flash"));
            return;
        }
        QString err;
        if (!beginFlashTask(chip, clkHz, err))
        {
            emit flashSecurityOpFinished(false, err);
            return;
        }
        const bool ok = ProgrammerProtocol::spiWriteSecurityReg(m_transport, regIndex, data, &err);
        endFlashTask(chip, !ok, false);
        if (ok)
        {
            const QString msg =
                QStringLiteral("Programmed & verified Security Register #%1 (%2 bytes)")
                    .arg(regIndex)
                    .arg(data.size());
            AppLog::instance().info(QStringLiteral("Flash"), msg);
            emit flashSecurityOpFinished(true, msg);
        }
        else
        {
            AppLog::instance().warning(QStringLiteral("Flash"), err);
            emit flashSecurityOpFinished(false, err);
        }
    }

    bool ensureBusDebugSession(PinoutMode mode, uint32_t clkHz, QString &errOut)
    {
        if (m_busyOperation)
        {
            errOut = QStringLiteral("Hardware is busy with another operation");
            return false;
        }
        if (state() == DeviceState::Disconnected || !m_transport.isOpen())
        {
            errOut = QStringLiteral("No CherryLink device connected");
            return false;
        }
        if (m_transport.openedDeviceInfo().isBootloader)
        {
            errOut = QStringLiteral("Device is in Bootloader mode");
            return false;
        }
        if (!m_busDebugActive && state() != DeviceState::Idle)
        {
            errOut = QStringLiteral("Device must return to Idle before Bus Debug");
            return false;
        }
        const PinoutMode targetMode =
            (mode == PinoutMode::I2c) ? PinoutMode::I2c : PinoutMode::Spi;
        if (m_busDebugActive && m_busDebugMode == targetMode && m_busDebugClkHz == clkHz)
        {
            return true;
        }
        if (m_busDebugActive)
        {
            (void)DapProtocol::exitProgMode(m_transport, nullptr);
            m_busDebugActive = false;
            m_busDebugMode = PinoutMode::Idle;
            m_busDebugClkHz = 0U;
        }

        const DapProtocol::ProgBusMode protoBus =
            (targetMode == PinoutMode::I2c) ? DapProtocol::ProgBusI2c : DapProtocol::ProgBusSpi;
        uint32_t actualHz = 0U;
        if (!enterProgModeWithRecovery(protoBus, 0U, clkHz, &actualHz, errOut))
        {
            if (state() != DeviceState::Disconnected)
            {
                setState(DeviceState::Idle, PinoutMode::Idle);
            }
            return false;
        }
        m_busDebugActive = true;
        m_busDebugMode = targetMode;
        m_busDebugClkHz = clkHz;
        setState(DeviceState::FlashMode, targetMode);
        return true;
    }

    void handleBusDebugClose()
    {
        if (!m_busDebugActive)
        {
            emit busDebugClosed();
            return;
        }
        if (m_transport.isOpen())
        {
            (void)DapProtocol::exitProgMode(m_transport, nullptr);
        }
        m_busDebugActive = false;
        m_busDebugMode = PinoutMode::Idle;
        m_busDebugClkHz = 0U;
        if (state() != DeviceState::Disconnected)
        {
            setState(DeviceState::Idle, PinoutMode::Idle);
        }
        emit busDebugClosed();
    }

    void recoverBusDebugAfterFatalError()
    {
        m_busDebugActive = false;
        m_busDebugMode = PinoutMode::Idle;
        m_busDebugClkHz = 0U;
        if (reopenTransportHandle(1500, false))
        {
            setState(DeviceState::Idle, PinoutMode::Idle);
        }
        else
        {
            handleDeviceRemoved();
        }
    }

    void handleBusDebugSpiXfer(quint32 clkHz, bool keepCs, const QByteArray &txData, quint16 rxLen)
    {
        QString err;
        if (!ensureBusDebugSession(PinoutMode::Spi, clkHz, err))
        {
            emit busDebugXferFinished(false, QByteArray(), err);
            return;
        }
        QByteArray rxData;
        if (!ProgrammerProtocol::spiXfer(m_transport, keepCs, txData, rxLen, rxData, &err))
        {
            if (m_transport.lastTransferFatal())
            {
                recoverBusDebugAfterFatalError();
            }
            emit busDebugXferFinished(false, QByteArray(), err);
            return;
        }
        emit busDebugXferFinished(
            true, rxData,
            QStringLiteral("SPI XFER OK (TX %1 B, RX %2 B, CS=%3)")
                .arg(txData.size())
                .arg(rxData.size())
                .arg(keepCs ? QStringLiteral("KEEP_LOW") : QStringLiteral("HIGH")));
    }

    void handleBusDebugI2cXfer(quint32 clkHz, quint8 dev7b, const QByteArray &txData, quint16 rxLen)
    {
        QString err;
        if (!ensureBusDebugSession(PinoutMode::I2c, clkHz, err))
        {
            emit busDebugXferFinished(false, QByteArray(), err);
            return;
        }
        QByteArray rxData;
        if (!ProgrammerProtocol::i2cXfer(m_transport, dev7b, txData, rxLen, rxData, &err))
        {
            if (m_transport.lastTransferFatal())
            {
                recoverBusDebugAfterFatalError();
            }
            emit busDebugXferFinished(false, QByteArray(), err);
            return;
        }
        emit busDebugXferFinished(
            true, rxData,
            QStringLiteral("I2C 0x%1 ACK (TX %2 B, RX %3 B)")
                .arg(dev7b, 2, 16, QLatin1Char('0'))
                .toUpper()
                .arg(txData.size())
                .arg(rxData.size()));
    }

    void handleI2cScanBus(quint32 clkHz)
    {
        QString err;
        QVector<quint8> addrs;
        if (!ensureBusDebugSession(PinoutMode::I2c, clkHz, err))
        {
            emit i2cScanBusFinished(false, addrs, err);
            return;
        }
        QVector<uint8_t> found;
        if (!ProgrammerProtocol::i2cScanBus(m_transport, found, &err))
        {
            if (m_transport.lastTransferFatal())
            {
                recoverBusDebugAfterFatalError();
            }
            emit i2cScanBusFinished(false, addrs, err);
            return;
        }
        addrs.reserve(found.size());
        for (uint8_t a : found)
        {
            addrs.push_back(a);
        }
        emit i2cScanBusFinished(
            true, addrs,
            found.isEmpty() ? QStringLiteral("No I2C device ACK on 0x08..0x77")
                            : QStringLiteral("Found %1 I2C device(s)").arg(found.size()));
    }

    void handleBusDebugSetPin(PinoutMode busMode, quint32 clkHz, quint8 pinMask, quint8 pinVal)
    {
        QString err;
        if (!ensureBusDebugSession(busMode, clkHz, err))
        {
            emit busDebugPinFinished(false, err);
            return;
        }
        if (!ProgrammerProtocol::setPin(m_transport, pinMask, pinVal, &err))
        {
            if (m_transport.lastTransferFatal())
            {
                recoverBusDebugAfterFatalError();
            }
            emit busDebugPinFinished(false, err);
            return;
        }
        emit busDebugPinFinished(
            true, QStringLiteral("SET_PIN OK (mask=0x%1, val=0x%2)")
                      .arg(pinMask, 2, 16, QLatin1Char('0'))
                      .arg(pinVal, 2, 16, QLatin1Char('0'))
                      .toUpper());
    }

    void handleIsdIdentify(const IsdProgOptions &opts)
    {
        QString err;
        ProgrammerProtocol::IsdChipId id;
        if (!beginIsdTask(opts, true, err))
        {
            emit isdIdentifyFinished(false, id, err);
            return;
        }
        emit isdProgress(0, 1,
                         QCoreApplication::translate("CherryLink::Isd2360Page",
                                                     "Reading ISD2360 chip ID..."));
        const bool ok =
            ProgrammerProtocol::isdReadId(m_transport, id, opts.useHardwareRdy, &err);
        endIsdTask(!ok, false);
        if (ok)
        {
            const QString msg =
                QStringLiteral("%1 (Part=0x%2, Man=0x%3, Type=0x%4, Dev=0x%5, Status=0x%6)")
                    .arg(id.modelName)
                    .arg(id.partId, 2, 16, QLatin1Char('0'))
                    .arg(id.manId, 2, 16, QLatin1Char('0'))
                    .arg(id.memType, 2, 16, QLatin1Char('0'))
                    .arg(id.devId, 2, 16, QLatin1Char('0'))
                    .arg(id.statusByte, 2, 16, QLatin1Char('0'))
                    .toUpper();
            emit isdProgress(1, 1, msg);
            emit isdIdentifyFinished(true, id, msg);
        }
        else
        {
            emit isdIdentifyFinished(false, id, err);
        }
    }

    void handleIsdErase(const IsdProgOptions &opts, bool chipErase, quint32 startAddr,
                        quint32 endAddr)
    {
        QString err;
        if (!beginIsdTask(opts, true, err))
        {
            emit isdEraseFinished(false, err);
            return;
        }
        if (!ProgrammerProtocol::isdStopAndWaitIdle(m_transport, 1000U, &err))
        {
            endIsdTask(true, false);
            emit isdProgress(0U, 1U, err);
            emit isdEraseFinished(false, err);
            return;
        }
        emit isdProgress(
            0, 1,
            chipErase
                ? QCoreApplication::translate("CherryLink::Isd2360Page", "Chip erasing ISD2360...")
                : QCoreApplication::translate("CherryLink::Isd2360Page", "Erasing ISD2360 range..."));
        const bool ok = chipErase
                            ? ProgrammerProtocol::isdChipErase(m_transport, 15000U, &err)
                            : ProgrammerProtocol::isdEraseRange(m_transport, startAddr, endAddr,
                                                                10000U, &err);
        endIsdTask(!ok, false);
        emit isdProgress(
            ok ? 1U : 0U, 1U,
            ok ? QCoreApplication::translate("CherryLink::Isd2360Page", "Erase complete") : err);
        emit isdEraseFinished(
            ok, ok ? QCoreApplication::translate("CherryLink::Isd2360Page", "ISD2360 erase completed")
                   : err);
    }

    void handleIsdWrite(const IsdProgOptions &opts, quint32 addr, const QByteArray &data)
    {
        if (data.isEmpty())
        {
            emit isdWriteFinished(
                false, 0U,
                QCoreApplication::translate("CherryLink::Isd2360Page",
                                            "ISD2360 write payload is empty"));
            return;
        }
        QString err;
        if (!beginIsdTask(opts, true, err))
        {
            emit isdWriteFinished(false, 0U, err);
            return;
        }

        const uint32_t totalLen = static_cast<uint32_t>(data.size());
        bool ok = ProgrammerProtocol::isdStopAndWaitIdle(m_transport, 1000U, &err);
        bool streamErr = false;
        uint32_t devCrc = 0U;

        if (ok && opts.chipEraseBeforeWrite)
        {
            emit isdProgress(
                0, totalLen,
                QCoreApplication::translate("CherryLink::Isd2360Page", "Chip erasing ISD2360..."));
            ok = ProgrammerProtocol::isdChipErase(m_transport, 15000U, &err);
        }

        if (ok && opts.useHardwareRdy)
        {
            ok = ProgrammerProtocol::isdEnableRdyPin(m_transport, &err);
        }

        if (ok)
        {
            uint8_t st = 0U;
            uint8_t intr = 0U;
            (void)ProgrammerProtocol::isdReadInt(m_transport, st, intr, nullptr);

            const uint8_t wrFlags = static_cast<uint8_t>(
                (opts.useHardwareRdy ? static_cast<uint8_t>(ProgrammerProtocol::IsdFlagWaitRdy)
                                     : static_cast<uint8_t>(ProgrammerProtocol::IsdFlagFlowDelay)) |
                (opts.checkMisoInt ? static_cast<uint8_t>(ProgrammerProtocol::IsdFlagCheckMisoInt)
                                   : static_cast<uint8_t>(0U)));
            const uint16_t delayUs = opts.useHardwareRdy ? 0U : opts.byteDelayUs;
            emit isdProgress(
                0, totalLen,
                QCoreApplication::translate("CherryLink::Isd2360Page", "Writing ISD2360 memory..."));
            ok = ProgrammerProtocol::isdWriteStream(
                m_transport, wrFlags, delayUs, opts.rdyTimeoutMs, addr, data, &devCrc,
                [this](uint32_t done, uint32_t total) {
                    emit isdProgress(done, total,
                                     QCoreApplication::translate("CherryLink::Isd2360Page",
                                                                 "Writing ISD2360 memory..."));
                },
                &m_isdAbortFlag, &err);
            streamErr = !ok;
            if (ok)
            {
                (void)ProgrammerProtocol::isdReadInt(m_transport, st, intr, nullptr);
            }
        }

        const uint32_t hostCrc = ProgrammerProtocol::calcIeeeCrc32(
            reinterpret_cast<const uint8_t *>(data.constData()), static_cast<size_t>(data.size()));

        if (ok && opts.verifyAfterWrite)
        {
            const uint8_t rdFlags = opts.useHardwareRdy ? ProgrammerProtocol::IsdFlagWaitRdy
                                                        : ProgrammerProtocol::IsdFlagFlowDelay;
            const uint16_t rdDelay = opts.useHardwareRdy ? 0U : opts.addrDelayUs;
            uint32_t chipCrc = 0U;
            emit isdProgress(
                totalLen, totalLen,
                QCoreApplication::translate("CherryLink::Isd2360Page",
                                            "Verifying ISD2360 CRC32..."));
            ok = ProgrammerProtocol::isdVerifyCrc32(m_transport, rdFlags, rdDelay, opts.rdyTimeoutMs,
                                                    addr, totalLen, chipCrc, nullptr, &err);
            if (ok && chipCrc != hostCrc)
            {
                ok = false;
                err = QCoreApplication::translate(
                          "CherryLink::Isd2360Page",
                          "ISD2360 flash CRC32 mismatch (host 0x%1 vs chip 0x%2)")
                          .arg(QStringLiteral("%1").arg(hostCrc, 8, 16, QLatin1Char('0')).toUpper())
                          .arg(QStringLiteral("%1").arg(chipCrc, 8, 16, QLatin1Char('0')).toUpper());
            }
        }

        endIsdTask(!ok, streamErr);
        const QString msg =
            ok ? QCoreApplication::translate("CherryLink::Isd2360Page",
                                             "Programmed %1 bytes (CRC32: 0x%2)")
                     .arg(totalLen)
                     .arg(QStringLiteral("%1").arg(hostCrc, 8, 16, QLatin1Char('0')).toUpper())
               : err;
        emit isdProgress(ok ? totalLen : 0U, totalLen, msg);
        emit isdWriteFinished(ok, hostCrc, msg);
    }

    void handleIsdRead(const IsdProgOptions &opts, quint32 addr, quint32 length)
    {
        QString err;
        if (!beginIsdTask(opts, true, err))
        {
            emit isdReadFinished(false, QByteArray(), 0U, err);
            return;
        }

        if (!ProgrammerProtocol::isdStopAndWaitIdle(m_transport, 1000U, &err) ||
            (opts.useHardwareRdy && !ProgrammerProtocol::isdEnableRdyPin(m_transport, &err)))
        {
            endIsdTask(true, false);
            emit isdProgress(0, length, err);
            emit isdReadFinished(false, QByteArray(), 0U, err);
            return;
        }

        const uint8_t rdFlags = opts.useHardwareRdy ? ProgrammerProtocol::IsdFlagWaitRdy
                                                    : ProgrammerProtocol::IsdFlagFlowDelay;
        const uint16_t rdDelay = opts.useHardwareRdy ? 0U : opts.addrDelayUs;
        QByteArray data;
        uint32_t devCrc = 0U;

        emit isdProgress(
            0, length,
            QCoreApplication::translate("CherryLink::Isd2360Page", "Reading ISD2360 memory..."));
        const bool ok = ProgrammerProtocol::isdReadStream(
            m_transport, rdFlags, rdDelay, opts.rdyTimeoutMs, addr, length, data, &devCrc,
            [this](uint32_t done, uint32_t total) {
                emit isdProgress(done, total,
                                 QCoreApplication::translate("CherryLink::Isd2360Page",
                                                             "Reading ISD2360 memory..."));
            },
            &m_isdAbortFlag, &err);

        endIsdTask(!ok, !ok);
        const QString msg =
            ok ? QCoreApplication::translate("CherryLink::Isd2360Page",
                                             "Read %1 bytes (CRC32: 0x%2)")
                     .arg(data.size())
                     .arg(QStringLiteral("%1").arg(devCrc, 8, 16, QLatin1Char('0')).toUpper())
               : err;
        emit isdProgress(ok ? length : 0U, length, msg);
        emit isdReadFinished(ok, data, devCrc, msg);
    }

    void handleIsdVerify(const IsdProgOptions &opts, quint32 addr, const QByteArray &expectedData)
    {
        if (expectedData.isEmpty())
        {
            emit isdVerifyFinished(
                false, 0U, 0U,
                QCoreApplication::translate("CherryLink::Isd2360Page", "Verify payload is empty"));
            return;
        }
        QString err;
        if (!beginIsdTask(opts, true, err))
        {
            emit isdVerifyFinished(false, 0U, 0U, err);
            return;
        }

        const uint32_t totalLen = static_cast<uint32_t>(expectedData.size());
        const uint32_t hostCrc = ProgrammerProtocol::calcIeeeCrc32(
            reinterpret_cast<const uint8_t *>(expectedData.constData()),
            static_cast<size_t>(expectedData.size()));
        if (!ProgrammerProtocol::isdStopAndWaitIdle(m_transport, 1000U, &err) ||
            (opts.useHardwareRdy && !ProgrammerProtocol::isdEnableRdyPin(m_transport, &err)))
        {
            endIsdTask(true, false);
            emit isdProgress(0, totalLen, err);
            emit isdVerifyFinished(false, hostCrc, 0U, err);
            return;
        }
        const uint8_t rdFlags = opts.useHardwareRdy ? ProgrammerProtocol::IsdFlagWaitRdy
                                                    : ProgrammerProtocol::IsdFlagFlowDelay;
        const uint16_t rdDelay = opts.useHardwareRdy ? 0U : opts.addrDelayUs;
        uint32_t chipCrc = 0U;

        emit isdProgress(0, totalLen,
                         QCoreApplication::translate("CherryLink::Isd2360Page",
                                                     "Computing on-chip ISD2360 CRC32..."));
        bool ok = ProgrammerProtocol::isdVerifyCrc32(
            m_transport, rdFlags, rdDelay, opts.rdyTimeoutMs, addr, totalLen, chipCrc, nullptr,
            &err);
        if (ok && chipCrc != hostCrc)
        {
            ok = false;
            err = QCoreApplication::translate("CherryLink::Isd2360Page",
                                              "CRC32 mismatch (host 0x%1 vs chip 0x%2)")
                      .arg(QStringLiteral("%1").arg(hostCrc, 8, 16, QLatin1Char('0')).toUpper())
                      .arg(QStringLiteral("%1").arg(chipCrc, 8, 16, QLatin1Char('0')).toUpper());
        }
        endIsdTask(!ok, false);
        const QString msg =
            ok ? QCoreApplication::translate("CherryLink::Isd2360Page", "Verify OK (CRC32: 0x%1)")
                     .arg(QStringLiteral("%1").arg(chipCrc, 8, 16, QLatin1Char('0')).toUpper())
               : err;
        emit isdProgress(ok ? totalLen : 0U, totalLen, msg);
        emit isdVerifyFinished(ok, hostCrc, chipCrc, msg);
    }

    void handleIsdControl(const IsdProgOptions &opts, IsdControlAction action, quint16 index,
                          quint8 regAddr, const QByteArray &payload)
    {
        const bool needPowerInit =
            (action != IsdControlAction::PowerDown && action != IsdControlAction::Reset &&
             action != IsdControlAction::ReadStatus);
        QString err;
        if (!beginIsdTask(opts, needPowerInit, err))
        {
            emit isdControlFinished(false, err, QByteArray());
            return;
        }

        bool ok = false;
        QByteArray rxData;
        QString summary;
        const bool waitRdy = opts.useHardwareRdy;

        switch (action)
        {
        case IsdControlAction::PowerUp:
            ok = true; // already powered up via beginIsdTask
            summary = QCoreApplication::translate("CherryLink::Isd2360Page",
                                                  "ISD2360 PWR_UP (0x10) OK");
            break;
        case IsdControlAction::PowerDown:
            ok = ProgrammerProtocol::isdSimpleCmd(m_transport, 0x12U, false, &err);
            summary = ok ? QCoreApplication::translate("CherryLink::Isd2360Page",
                                                       "ISD2360 PWR_DN (0x12) OK")
                         : err;
            break;
        case IsdControlAction::Reset:
            ok = ProgrammerProtocol::isdSimpleCmd(m_transport, 0x14U, false, &err);
            summary = ok ? QCoreApplication::translate("CherryLink::Isd2360Page",
                                                       "ISD2360 RESET (0x14) OK")
                         : err;
            break;
        case IsdControlAction::Stop:
            ok = ProgrammerProtocol::isdSimpleCmd(m_transport, 0x2AU, false, &err);
            summary = ok ? QCoreApplication::translate("CherryLink::Isd2360Page",
                                                       "ISD2360 STOP (0x2A) OK")
                         : err;
            break;
        case IsdControlAction::ReadStatus:
        {
            uint8_t st = 0U;
            uint8_t rdy = 0U;
            uint8_t intr = 0U;
            ok = ProgrammerProtocol::isdReadStatus(m_transport, st, &rdy, &err);
            if (ok)
            {
                (void)ProgrammerProtocol::isdReadInt(m_transport, st, intr, nullptr);
                rxData.append(static_cast<char>(st));
                rxData.append(static_cast<char>(intr));
                rxData.append(static_cast<char>(rdy));
                summary = QStringLiteral("STATUS=0x%1 INT=0x%2 RDY_PIN=%3")
                              .arg(st, 2, 16, QLatin1Char('0'))
                              .arg(intr, 2, 16, QLatin1Char('0'))
                              .arg(rdy)
                              .toUpper();
            }
            else
            {
                summary = err;
            }
            break;
        }
        case IsdControlAction::PlayVp:
        {
            QByteArray pathReg;
            if (ProgrammerProtocol::isdReadCfgReg(m_transport, 0x02U, 1U, pathReg, false, nullptr) &&
                !pathReg.isEmpty() && static_cast<uint8_t>(pathReg[0]) == 0x00U)
            {
                const QByteArray val(1, static_cast<char>(0x44U));
                (void)ProgrammerProtocol::isdWriteCfgReg(m_transport, 0x02U, val, false, nullptr);
            }
            ok = ProgrammerProtocol::isdPlayVp(m_transport, index, false, &err);
            summary = ok ? QCoreApplication::translate("CherryLink::Isd2360Page",
                                                       "PLAY_VP(0xA6, idx=%1) sent")
                               .arg(index)
                         : err;
            break;
        }
        case IsdControlAction::ExeVm:
            ok = ProgrammerProtocol::isdExeVm(m_transport, index, waitRdy, &err);
            summary = ok ? QCoreApplication::translate("CherryLink::Isd2360Page",
                                                       "EXE_VM(0xB0, idx=%1) sent")
                               .arg(index)
                         : err;
            break;
        case IsdControlAction::ReadCfgReg:
        {
            const uint8_t len = static_cast<uint8_t>(qBound<int>(1, static_cast<int>(index), 64));
            ok = ProgrammerProtocol::isdReadCfgReg(m_transport, regAddr, len, rxData, waitRdy, &err);
            summary = ok ? QStringLiteral("CFG[0x%1] = %2")
                               .arg(regAddr, 2, 16, QLatin1Char('0'))
                               .arg(QString::fromLatin1(rxData.toHex(' ')))
                               .toUpper()
                         : err;
            break;
        }
        case IsdControlAction::WriteCfgReg:
            ok = ProgrammerProtocol::isdWriteCfgReg(m_transport, regAddr, payload, waitRdy, &err);
            summary = ok ? QCoreApplication::translate("CherryLink::Isd2360Page",
                                                       "Wrote CFG[0x%1] = %2")
                               .arg(QStringLiteral("%1").arg(regAddr, 2, 16, QLatin1Char('0')).toUpper())
                               .arg(QString::fromLatin1(payload.toHex(' ')).toUpper())
                         : err;
            break;
        }

        endIsdTask(!ok, false);
        emit isdControlFinished(ok, summary, rxData);
    }

    void setExternalLocked(bool locked)
    {
        bool changed = false;
        bool effective = false;
        {
            QMutexLocker lock(&m_mutex);
            m_externalLocked = locked;
            effective = (m_internalLocked || m_externalLocked);
            if (m_locked != effective)
            {
                m_locked = effective;
                changed = true;
            }
        }
        if (changed)
        {
            emit operationLockedChanged(effective);
        }
    }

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
    bool reopenTransportHandle(int waitTimeoutMs = 2000, bool expectBootloader = false)
    {
        UsbDeviceInfo savedInfo = m_transport.openedDeviceInfo();
        if (!savedInfo.isValid())
        {
            savedInfo = deviceInfo();
        }
        if (!savedInfo.isValid())
        {
            return false;
        }

        m_transport.close();

        // Allow Windows kernel/WinUSB stack to finish releasing the stale handle before reopening
        QThread::msleep(120);

        QElapsedTimer timer;
        timer.start();
        QString lastErr;
        do
        {
            const QVector<UsbDeviceInfo> devs = m_transport.enumerateDevices();
            for (const UsbDeviceInfo &d : devs)
            {
                if (d.permissionDenied || d.isBootloader != expectBootloader ||
                    !matchesTarget(d, savedInfo, true))
                {
                    continue;
                }
                QString reopenErr;
                if (m_transport.open(d, &reopenErr, nullptr))
                {
                    updateDeviceInfo(m_transport.openedDeviceInfo());
                    (void)m_transport.drainInPipe(8, 50);
                    AppLog::instance().info(
                        QStringLiteral("USB"),
                        QStringLiteral("Reopened CherryLink USB handle (%1).")
                            .arg(m_transport.openedDeviceInfo().uniqueKey()));
                    return true;
                }
                lastErr = reopenErr;
            }
            if (timer.elapsed() >= waitTimeoutMs)
            {
                break;
            }
            QThread::msleep(150);
        } while (timer.elapsed() < waitTimeoutMs);

        AppLog::instance().warning(
            QStringLiteral("USB"),
            QStringLiteral("Failed to reopen CherryLink USB handle after %1 ms: %2")
                .arg(waitTimeoutMs)
                .arg(lastErr.isEmpty() ? QStringLiteral("device not present") : lastErr));
        return false;
    }

    bool enterProgModeWithRecovery(DapProtocol::ProgBusMode protoBus,
                                   uint8_t flags,
                                   uint32_t clkHz,
                                   uint32_t *actualHz,
                                   QString &errOut)
    {
        m_transport.clearLastTransferFatal();
        if (DapProtocol::enterProgMode(m_transport, protoBus, flags, clkHz, actualHz, &errOut))
        {
            return true;
        }

        const QString firstErr = errOut;
        const bool fatal = m_transport.lastTransferFatal();
        AppLog::instance().warning(
            QStringLiteral("Flash"),
            QStringLiteral("PROG_SUB_ENTER failed (fatal=%1): %2; attempting recovery...")
                .arg(fatal ? 1 : 0)
                .arg(firstErr));

        if (fatal)
        {
            if (!reopenTransportHandle(2000, false))
            {
                handleDeviceRemoved();
                errOut = QStringLiteral("%1 (USB handle reopen failed; device disconnected)")
                             .arg(firstErr);
                return false;
            }
            (void)DapProtocol::sendDisconnect(m_transport, nullptr);
        }
        else
        {
            recoverProgrammerLink(false);
            if (!m_transport.isOpen())
            {
                handleDeviceRemoved();
                errOut = QStringLiteral("%1 (USB link recovery lost device)").arg(firstErr);
                return false;
            }
        }

        m_transport.clearLastTransferFatal();
        if (DapProtocol::enterProgMode(m_transport, protoBus, flags, clkHz, actualHz, &errOut))
        {
            AppLog::instance().info(
                QStringLiteral("Flash"),
                QStringLiteral("PROG_SUB_ENTER succeeded after automatic USB handle recovery."));
            return true;
        }

        if (m_transport.lastTransferFatal())
        {
            handleDeviceRemoved();
        }
        return false;
    }

    bool beginIsdTask(const IsdProgOptions &opts, bool powerUpInit, QString &errOut)
    {
        if (m_busyOperation || state() != DeviceState::Idle || !m_transport.isOpen())
        {
            errOut = QStringLiteral("Device must be connected and Idle before ISD2360 operation");
            return false;
        }
        if (m_transport.openedDeviceInfo().isBootloader)
        {
            errOut = QStringLiteral("Device is in Bootloader mode");
            return false;
        }
        const DeviceIdentity id = identity();
        if ((id.progCapMask & ProgrammerProtocol::ProgCapIsd2360) == 0U)
        {
            errOut = QStringLiteral(
                "Current CherryLink firmware does not advertise PROG_CAP_ISD2360 capability. "
                "Please upgrade probe firmware first.");
            return false;
        }

        m_busyOperation = true;
        m_isdAbortFlag.store(false);
        setLocked(true);

        uint32_t actualHz = 0U;
        if (!enterProgModeWithRecovery(DapProtocol::ProgBusIsd2360, 0x00U,
                                       opts.spiClockHz, &actualHz, errOut))
        {
            setLocked(false);
            m_busyOperation = false;
            return false;
        }
        setState(DeviceState::FlashMode, PinoutMode::Isd2360);

        if (powerUpInit)
        {
            if (!ProgrammerProtocol::isdPowerUpAndInit(m_transport, opts.useHardwareRdy, &errOut))
            {
                endIsdTask(true, false);
                return false;
            }
        }
        return true;
    }

    void endIsdTask(bool hadError, bool wasStreaming)
    {
        if ((hadError || m_isdAbortFlag.load()) && m_transport.isOpen())
        {
            recoverProgrammerLink(wasStreaming);
        }
        if (m_transport.isOpen())
        {
            (void)DapProtocol::exitProgMode(m_transport, nullptr);
        }
        if (state() != DeviceState::Disconnected && m_transport.isOpen())
        {
            setState(DeviceState::Idle, PinoutMode::Idle);
        }
        setLocked(false);
        m_busyOperation = false;
    }
    bool beginFlashTask(const ChipEntry &chip, uint32_t clkHz, QString &errOut)
    {
        if (m_busDebugActive)
        {
            handleBusDebugClose();
        }
        if (m_busyOperation || state() != DeviceState::Idle || !m_transport.isOpen())
        {
            errOut = QStringLiteral("Device must be connected and Idle before programmer operation");
            return false;
        }
        if (m_transport.openedDeviceInfo().isBootloader)
        {
            errOut = QStringLiteral("Device is in Bootloader mode");
            return false;
        }

        DapProtocol::ProgBusMode protoBus = DapProtocol::ProgBusSpi;
        if (chip.busPinoutMode() == PinoutMode::I2c)
        {
            protoBus = DapProtocol::ProgBusI2c;
        }
        else if (chip.busPinoutMode() == PinoutMode::Microwire)
        {
            protoBus = DapProtocol::ProgBusMw;
        }

        m_busyOperation = true;
        m_flashAbortFlag.store(false);
        setLocked(true);

        uint32_t actualHz = 0U;
        if (!enterProgModeWithRecovery(protoBus, 0x00U, clkHz, &actualHz, errOut))
        {
            setLocked(false);
            m_busyOperation = false;
            return false;
        }
        setState(DeviceState::FlashMode, chip.busPinoutMode());

        if (chip.category == ChipCategory::SpiFlash && chip.fourByteMode)
        {
            (void)ProgrammerProtocol::spiEnter4ByteMode(m_transport, true, nullptr);
        }
        return true;
    }

    void recoverProgrammerLink(bool wasStreaming)
    {
        if (!m_transport.isOpen())
        {
            return;
        }

        if (m_transport.lastTransferFatal())
        {
            AppLog::instance().warning(
                QStringLiteral("Flash"),
                QStringLiteral("Fatal USB transport error detected; skipping pipe drain and reopening handle..."));
            if (reopenTransportHandle(2500, false))
            {
                (void)m_transport.drainInPipe(8, 50);
                (void)ProgrammerProtocol::sendAbort(m_transport);
                QThread::msleep(40);
                (void)m_transport.drainInPipe(8, 50);
            }
            else
            {
                handleDeviceRemoved();
            }
            return;
        }

        AppLog::instance().warning(
            QStringLiteral("Flash"),
            QStringLiteral("Recovering programmer USB/SPI link (wasStreaming=%1)...")
                .arg(wasStreaming ? 1 : 0));

        auto probeSync = [this]() -> bool {
            DeviceIdentity probeId;
            return DapProtocol::queryProgInfo(m_transport, probeId, nullptr) && probeId.hasProgSupport;
        };

        // 1. Cancel any stalled host pipe I/O and flush cached IN buffer (without resetting Data Toggle)
        m_transport.abortAndFlushPipes();
        // 2. Drain stale IN packets waiting in device/host buffers
        (void)m_transport.drainInPipe(16, 120);
        // 3. Send ID_DAP_TransferAbort (0x07) to break firmware WIP/CRC/stream loops
        (void)ProgrammerProtocol::sendAbort(m_transport);
        // 4. Give firmware time to emit ERR_ABORT / stream_end and drain it
        QThread::msleep(60);
        (void)m_transport.drainInPipe(16, 200);

        if (probeSync())
        {
            AppLog::instance().info(QStringLiteral("Flash"),
                                    QStringLiteral("Programmer USB link re-synchronized cleanly."));
            return;
        }

        if (wasStreaming)
        {
            // Cover firmware's SPI_USB_TIMEOUT_MS (5000 ms) while discarding any trailing stream packet
            QElapsedTimer window;
            window.start();
            while (window.elapsed() < 5600)
            {
                (void)m_transport.drainInPipe(16, 200);
                (void)ProgrammerProtocol::sendAbort(m_transport);
                QThread::msleep(150);
                (void)m_transport.drainInPipe(16, 150);
                if (probeSync())
                {
                    AppLog::instance().info(
                        QStringLiteral("Flash"),
                        QStringLiteral("Programmer USB streaming link re-synchronized after %1 ms.")
                            .arg(window.elapsed()));
                    return;
                }
            }
        }
        else
        {
            QThread::msleep(300);
            (void)m_transport.drainInPipe(16, 150);
            (void)ProgrammerProtocol::sendAbort(m_transport);
            QThread::msleep(100);
            (void)m_transport.drainInPipe(16, 150);
            if (probeSync())
            {
                AppLog::instance().info(
                    QStringLiteral("Flash"),
                    QStringLiteral("Programmer USB link re-synchronized after retry."));
                return;
            }
        }

        // Last-resort host handle reopen to clear stuck kernel/WinUSB pipe state without replugging
        if (reopenTransportHandle(2000, false))
        {
            (void)m_transport.drainInPipe(16, 100);
            (void)ProgrammerProtocol::sendAbort(m_transport);
            QThread::msleep(50);
            (void)m_transport.drainInPipe(16, 100);
            AppLog::instance().info(
                QStringLiteral("Flash"),
                QStringLiteral("Reopened CherryLink USB handle during programmer link recovery."));
        }
        else
        {
            handleDeviceRemoved();
        }
    }

    bool writeSpiChunked(const ChipEntry &chip, const QByteArray &payload, uint32_t startAddr,
                         int basePct, int endPct, const QString &stageLabel,
                         QElapsedTimer &totalTimer, QElapsedTimer &throttleTimer,
                         bool &streamErrOut, QString &errOut)
    {
        streamErrOut = false;
        const uint32_t totalLen = static_cast<uint32_t>(payload.size());
        const int spanPct = qMax(1, endPct - basePct);
        uint32_t written = 0U;

        while (written < totalLen)
        {
            if (m_flashAbortFlag.load())
            {
                errOut = QStringLiteral("SPI write aborted");
                return false;
            }
            const uint32_t chunkLen = qMin<uint32_t>(totalLen - written, kSpiWriteStreamChunkBytes);
            const QByteArray slice =
                QByteArray::fromRawData(payload.constData() + written, static_cast<qsizetype>(chunkLen));
            auto onChunkProgress = [&](uint32_t chunkDone, uint32_t) {
                const uint32_t done = written + chunkDone;
                if (done >= totalLen || throttleTimer.elapsed() >= 50)
                {
                    throttleTimer.restart();
                    const double el = qMax(0.001, totalTimer.elapsed() / 1000.0);
                    const double spd = (done / 1024.0) / el;
                    const int pct = basePct +
                                    static_cast<int>((static_cast<uint64_t>(done) * spanPct) / totalLen);
                    emit flashProgressChanged(pct, stageLabel, spd, el);
                }
            };
            uint32_t devCrc = 0U;
            QString chunkErr;
            if (!ProgrammerProtocol::spiWriteStream(
                    m_transport, chip.progOp, chip.addrBytes, chip.pageSize, chip.wipTimeoutMs,
                    startAddr + written, slice, &devCrc, onChunkProgress, &m_flashAbortFlag,
                    &chunkErr))
            {
                streamErrOut = true;
                errOut = QStringLiteral("Write failed @ 0x%1: %2")
                             .arg(startAddr + written, 8, 16, QLatin1Char('0'))
                             .toUpper()
                             .arg(chunkErr);
                return false;
            }
            written += chunkLen;
        }
        return true;
    }

    bool verifySpiRangeChunked(const ChipEntry &chip, quint32 clkHz, uint32_t startAddr,
                               const QByteArray &expectedData, int basePct, int endPct,
                               QElapsedTimer &totalTimer, QElapsedTimer &throttleTimer,
                               QString &errOut)
    {
        const uint32_t totalLen = static_cast<uint32_t>(expectedData.size());
        const int spanPct = qMax(1, endPct - basePct);
        uint32_t done = 0U;

        while (done < totalLen)
        {
            if (m_flashAbortFlag.load())
            {
                errOut = QStringLiteral("Verify aborted by user");
                return false;
            }
            const uint32_t chunkLen = qMin<uint32_t>(totalLen - done, kSpiCrcChunkBytes);
            const uint32_t curAddr = startAddr + done;
            if (done == 0U || throttleTimer.elapsed() >= 50)
            {
                throttleTimer.restart();
                const double el = qMax(0.001, totalTimer.elapsed() / 1000.0);
                const double spd = (done / 1024.0) / el;
                const int pct = basePct +
                                static_cast<int>((static_cast<uint64_t>(done) * spanPct) / totalLen);
                emit flashProgressChanged(
                    pct,
                    QStringLiteral("Verifying CRC-32 @ 0x%1...")
                        .arg(curAddr, 8, 16, QLatin1Char('0'))
                        .toUpper(),
                    spd, el);
            }

            const uint32_t hostChunkCrc = ProgrammerProtocol::calcIeeeCrc32(
                reinterpret_cast<const uint8_t *>(expectedData.constData() + done),
                static_cast<size_t>(chunkLen));
            uint32_t devChunkCrc = 0U;
            QString crcErr;
            const int timeoutMs = ProgrammerProtocol::calcSpiCrcTimeoutMs(chunkLen, clkHz);
            if (!ProgrammerProtocol::spiCrc32(m_transport, chip.readOp, chip.addrBytes, 0U,
                                              curAddr, chunkLen, devChunkCrc, &crcErr, timeoutMs))
            {
                errOut = QStringLiteral("Verify failed @ 0x%1: %2")
                             .arg(curAddr, 8, 16, QLatin1Char('0'))
                             .toUpper()
                             .arg(crcErr);
                return false;
            }
            if (devChunkCrc != hostChunkCrc)
            {
                errOut = QStringLiteral("CRC-32 mismatch @ 0x%1 (expected 0x%2, chip 0x%3)")
                             .arg(curAddr, 8, 16, QLatin1Char('0'))
                             .toUpper()
                             .arg(hostChunkCrc, 8, 16, QLatin1Char('0'))
                             .arg(devChunkCrc, 8, 16, QLatin1Char('0'));
                return false;
            }
            done += chunkLen;
        }
        return true;
    }

    bool blankCheckSpiChunked(const ChipEntry &chip, quint32 clkHz, QElapsedTimer &totalTimer,
                              QElapsedTimer &throttleTimer, QString &errOut)
    {
        const uint32_t totalLen = chip.capacityBytes;
        uint32_t done = 0U;
        while (done < totalLen)
        {
            if (m_flashAbortFlag.load())
            {
                errOut = QStringLiteral("Blank check aborted by user");
                return false;
            }
            const uint32_t chunkLen = qMin<uint32_t>(totalLen - done, kSpiCrcChunkBytes);
            if (done == 0U || throttleTimer.elapsed() >= 50)
            {
                throttleTimer.restart();
                const double el = qMax(0.001, totalTimer.elapsed() / 1000.0);
                const double spd = (done / 1024.0) / el;
                const int pct = 5 + static_cast<int>((static_cast<uint64_t>(done) * 95ULL) / totalLen);
                emit flashProgressChanged(
                    pct,
                    QStringLiteral("Blank checking @ 0x%1...")
                        .arg(done, 8, 16, QLatin1Char('0'))
                        .toUpper(),
                    spd, el);
            }

            const uint32_t expectedChunkFf =
                ProgrammerProtocol::calcConstantByteIeeeCrc32(chunkLen, 0xFFU);
            uint32_t devChunkCrc = 0U;
            QString crcErr;
            const int timeoutMs = ProgrammerProtocol::calcSpiCrcTimeoutMs(chunkLen, clkHz);
            if (!ProgrammerProtocol::spiCrc32(m_transport, chip.readOp, chip.addrBytes, 0U,
                                              done, chunkLen, devChunkCrc, &crcErr, timeoutMs))
            {
                errOut = QStringLiteral("Blank check failed @ 0x%1: %2")
                             .arg(done, 8, 16, QLatin1Char('0'))
                             .toUpper()
                             .arg(crcErr);
                return false;
            }
            if (devChunkCrc != expectedChunkFf)
            {
                errOut = QStringLiteral("Chip is NOT blank @ 0x%1 (chip CRC 0x%2 != empty CRC 0x%3)")
                             .arg(done, 8, 16, QLatin1Char('0'))
                             .toUpper()
                             .arg(devChunkCrc, 8, 16, QLatin1Char('0'))
                             .arg(expectedChunkFf, 8, 16, QLatin1Char('0'));
                return false;
            }
            done += chunkLen;
        }
        return true;
    }

    void endFlashTask(const ChipEntry &chip, bool hadError = false, bool wasStreaming = false)
    {
        if ((hadError || m_flashAbortFlag.load()) && m_transport.isOpen())
        {
            recoverProgrammerLink(wasStreaming);
        }
        if (chip.category == ChipCategory::SpiFlash && chip.fourByteMode && m_transport.isOpen())
        {
            (void)ProgrammerProtocol::spiEnter4ByteMode(m_transport, false, nullptr);
        }
        if (m_transport.isOpen())
        {
            (void)DapProtocol::exitProgMode(m_transport, nullptr);
        }
        if (state() != DeviceState::Disconnected && m_transport.isOpen())
        {
            setState(DeviceState::Idle, PinoutMode::Idle);
        }
        setLocked(false);
        m_busyOperation = false;
    }

    bool queryChipCrc32(const ChipEntry &chip, quint32 clkHz, uint32_t startAddr,
                        uint32_t lenBytes, uint32_t &crcOut, QString &errOut)
    {
        if (chip.category == ChipCategory::SpiFlash || chip.category == ChipCategory::SpiEeprom)
        {
            return ProgrammerProtocol::spiCrc32(
                m_transport, chip.readOp, chip.addrBytes, 0U, startAddr, lenBytes, crcOut, &errOut,
                ProgrammerProtocol::calcSpiCrcTimeoutMs(lenBytes, clkHz));
        }
        if (chip.category == ChipCategory::I2cEeprom)
        {
            return ProgrammerProtocol::i2cCrc32(m_transport, chip.devAddr7b, chip.addrBytes,
                                                chip.blkBits, startAddr, lenBytes, crcOut, &errOut);
        }
        const uint32_t unitBytes = chip.org16Bit ? 2U : 1U;
        const uint16_t startUnit = static_cast<uint16_t>(startAddr / unitBytes);
        const uint16_t units = static_cast<uint16_t>(lenBytes / unitBytes);
        return ProgrammerProtocol::mwCrc32(m_transport, chip.addrBits, chip.org16Bit, startUnit,
                                           units, crcOut, &errOut);
    }
    static bool matchesTarget(const UsbDeviceInfo &candidate,
                              const UsbDeviceInfo &ref,
                              bool allowReenumeration = false)
    {
        return DeviceManager::matchesUsbTarget(candidate, ref, allowReenumeration);
    }

    bool waitForReenumerationAndOpen(const UsbDeviceInfo &ref,
                                     bool expectBootloader,
                                     int timeoutMs,
                                     QString *lastErrOut = nullptr,
                                     int *lastLibErrOut = nullptr)
    {
        QThread::msleep(250);
        QString lastErr = QStringLiteral("Timed out waiting for USB re-enumeration");
        int lastLibErr = 0;
        int lastSeenCount = 0;

        QElapsedTimer timer;
        timer.start();
        while (timer.elapsed() < timeoutMs)
        {
            const QVector<UsbDeviceInfo> devs = m_transport.enumerateDevices();
            lastSeenCount = devs.size();
            for (const UsbDeviceInfo &d : devs)
            {
                if (d.isBootloader != expectBootloader || !matchesTarget(d, ref, true))
                {
                    continue;
                }
                if (d.permissionDenied && !d.diagnosticDetail.isEmpty())
                {
                    lastLibErr = d.lastLibusbError;
                    lastErr = d.diagnosticDetail;
                    continue;
                }
                if (d.lastLibusbError != 0 && d.lastLibusbError != -3 && d.lastLibusbError != -12)
                {
                    lastLibErr = d.lastLibusbError;
                    lastErr = UsbBulkTransport::errorString(d.lastLibusbError);
                    continue;
                }

                QString openErr;
                int libErr = 0;
                if (m_transport.open(d, &openErr, &libErr))
                {
                    const UsbDeviceInfo opened = m_transport.openedDeviceInfo();
                    updateDeviceInfo(opened);
                    AppLog::instance().info(
                        QStringLiteral("USB"),
                        QStringLiteral("Re-enumerated into %1 mode (UID=%2, bcdDevice=0x%3).")
                            .arg(opened.isBootloader ? QStringLiteral("Bootloader")
                                                     : QStringLiteral("App"),
                                 opened.serialNumber.isEmpty() ? QStringLiteral("unknown")
                                                               : opened.serialNumber)
                            .arg(opened.bcdDevice, 4, 16, QLatin1Char('0')));
                    return true;
                }
                lastErr = openErr;
                lastLibErr = libErr;
            }
            QThread::msleep(150);
        }

        AppLog::instance().warning(
            QStringLiteral("USB"),
            QStringLiteral("Timed out waiting for %1 USB re-enumeration after %2 ms (seen=%3, lastErr=%4).")
                .arg(expectBootloader ? QStringLiteral("Bootloader") : QStringLiteral("App"))
                .arg(timeoutMs)
                .arg(lastSeenCount)
                .arg(lastErr));

        if (lastErrOut)
        {
            *lastErrOut = lastErr;
        }
        if (lastLibErrOut)
        {
            *lastLibErrOut = lastLibErr;
        }
        return false;
    }

    void attachDevice(const UsbDeviceInfo &dev)
    {
        QString err;
        int libErr = 0;
        if (!m_transport.open(dev, &err, &libErr))
        {
            const QString key = QStringLiteral("open:%1:%2").arg(dev.topologyKey(), err);
            if (key != m_lastOpenErrKey)
            {
                m_lastOpenErrKey = key;
                AppLog::instance().warning(
                    QStringLiteral("USB"),
                    QStringLiteral("Failed to open CherryLink (%1): %2")
                        .arg(dev.topologyKey(), err));
#ifdef Q_OS_LINUX
                emit permissionErrorDetected(true, err);
#else
                emit permissionErrorDetected(false, err);
#endif
            }
            return;
        }
        m_lastPermErrKey.clear();
        m_lastOpenErrKey.clear();

        const UsbDeviceInfo opened = m_transport.openedDeviceInfo();
        updateDeviceInfo(opened);

        if (opened.isBootloader)
        {
            {
                QMutexLocker lock(&m_mutex);
                m_identity = DeviceIdentity {};
                m_identity.product = opened.product;
                m_identity.serialNumber = opened.serialNumber;
                m_identity.packetSize = opened.maxPacketSize;
            }
            emit deviceIdentityChanged(identity());
            emit upgradeCancelAllowedChanged(true);
            setState(DeviceState::UpgradeMode, PinoutMode::Idle);
            AppLog::instance().info(
                QStringLiteral("USB"),
                QStringLiteral("Attached CherryLink in Bootloader mode (%1)").arg(opened.uniqueKey()));
            return;
        }

        refreshIdentityAndIdle();
    }

    void refreshIdentityAndIdle()
    {
        const UsbDeviceInfo opened = m_transport.openedDeviceInfo();
        updateDeviceInfo(opened);

        DeviceIdentity id;
        QString err;
        if (!DapProtocol::queryDeviceIdentity(m_transport, id, &err))
        {
            QThread::msleep(150);
            err.clear();
            if (!DapProtocol::queryDeviceIdentity(m_transport, id, &err))
            {
                AppLog::instance().warning(QStringLiteral("DAP"), err);
                id.product = opened.product;
                id.serialNumber = opened.serialNumber;
                id.packetSize = opened.maxPacketSize;
            }
        }
        (void)DapProtocol::sendDisconnect(m_transport, nullptr);

        {
            QMutexLocker lock(&m_mutex);
            m_identity = id;
        }
        emit deviceIdentityChanged(id);
        setState(DeviceState::Idle, PinoutMode::Idle);
        AppLog::instance().info(
            QStringLiteral("USB"),
            QStringLiteral("Attached CherryLink App (%1, FW=%2, MPS=%3)")
                .arg(opened.uniqueKey(),
                     id.productFwVersion.isEmpty() ? QStringLiteral("unknown") : id.productFwVersion)
                .arg(opened.maxPacketSize));
    }

    void handleDeviceRemoved()
    {
        m_busDebugActive = false;
        m_busDebugMode = PinoutMode::Idle;
        m_busDebugClkHz = 0U;
        m_transport.close();
        {
            QMutexLocker lock(&m_mutex);
            m_activeInfo = UsbDeviceInfo {};
            m_identity = DeviceIdentity {};
        }
        emit usbDeviceInfoChanged(UsbDeviceInfo {});
        emit deviceIdentityChanged(DeviceIdentity {});
        setState(DeviceState::Disconnected, PinoutMode::Idle);
        AppLog::instance().info(QStringLiteral("USB"), QStringLiteral("CherryLink disconnected."));
    }

    void finishUpgrade(bool success, const QString &message)
    {
        emit upgradeCancelAllowedChanged(false);
        setLocked(false);
        m_busyOperation = false;
        emit upgradeFinished(success, message);
    }

    void setState(DeviceState newState, PinoutMode newPinMode)
    {
        bool changed = false;
        {
            QMutexLocker lock(&m_mutex);
            if (m_state != newState || m_pinMode != newPinMode)
            {
                m_state = newState;
                m_pinMode = newPinMode;
                changed = true;
            }
        }
        if (changed)
        {
            emit stateChanged(newState, newPinMode);
        }
    }

    void setLocked(bool locked)
    {
        bool changed = false;
        bool effective = false;
        {
            QMutexLocker lock(&m_mutex);
            m_internalLocked = locked;
            effective = (m_internalLocked || m_externalLocked);
            if (m_locked != effective)
            {
                m_locked = effective;
                changed = true;
            }
        }
        if (changed)
        {
            emit operationLockedChanged(effective);
        }
    }

    void updateDeviceInfo(const UsbDeviceInfo &info)
    {
        {
            QMutexLocker lock(&m_mutex);
            m_activeInfo = info;
        }
        emit usbDeviceInfoChanged(info);
    }

    mutable QMutex m_mutex;
    DeviceState m_state = DeviceState::Disconnected;
    PinoutMode m_pinMode = PinoutMode::Idle;
    bool m_locked = false;
    bool m_internalLocked = false;
    bool m_externalLocked = false;
    bool m_busyOperation = false;
    bool m_busDebugActive = false;
    PinoutMode m_busDebugMode = PinoutMode::Idle;
    uint32_t m_busDebugClkHz = 0U;
    uint8_t m_idleHealthPollTick = 0U;
    UsbDeviceInfo m_activeInfo;
    DeviceIdentity m_identity;
    QString m_lastPermErrKey;
    QString m_lastOpenErrKey;

    std::atomic_bool &m_cancelFlag;
    std::atomic_bool &m_flashAbortFlag;
    std::atomic_bool &m_isdAbortFlag;
    UsbBulkTransport m_transport;
    QTimer *m_pollTimer = nullptr;
};

DeviceManager &DeviceManager::instance()
{
    static DeviceManager inst;
    return inst;
}

void DeviceManager::registerMetaTypes()
{
    qRegisterMetaType<DeviceState>("CherryLink::DeviceState");
    qRegisterMetaType<DeviceState>("DeviceState");
    qRegisterMetaType<PinoutMode>("CherryLink::PinoutMode");
    qRegisterMetaType<PinoutMode>("PinoutMode");
    qRegisterMetaType<ThemeMode>("CherryLink::ThemeMode");
    qRegisterMetaType<Language>("CherryLink::Language");
    qRegisterMetaType<SerialViewMode>("CherryLink::SerialViewMode");
    qRegisterMetaType<UsbDeviceInfo>("CherryLink::UsbDeviceInfo");
    qRegisterMetaType<DeviceIdentity>("CherryLink::DeviceIdentity");
    qRegisterMetaType<QVector<UsbDeviceInfo>>("QVector<CherryLink::UsbDeviceInfo>");
    qRegisterMetaType<FirmwareImage>("CherryLink::FirmwareImage");
    qRegisterMetaType<ChipEntry>("CherryLink::ChipEntry");
    qRegisterMetaType<ProgrammerProtocol::SfdpInfo>("CherryLink::ProgrammerProtocol::SfdpInfo");
    qRegisterMetaType<IsdProgOptions>("CherryLink::IsdProgOptions");
    qRegisterMetaType<IsdControlAction>("CherryLink::IsdControlAction");
    qRegisterMetaType<ProgrammerProtocol::IsdChipId>("CherryLink::ProgrammerProtocol::IsdChipId");
    qRegisterMetaType<ProgrammerProtocol::SpiStatusRegInfo>("CherryLink::ProgrammerProtocol::SpiStatusRegInfo");
    qRegisterMetaType<QVector<quint8>>("QVector<quint8>");
    qRegisterMetaType<QVector<QByteArray>>("QVector<QByteArray>");
}

bool DeviceManager::matchesUsbTarget(const UsbDeviceInfo &candidate,
                                     const UsbDeviceInfo &ref,
                                     bool allowReenumeration)
{
    if (!allowReenumeration && candidate.isBootloader == ref.isBootloader &&
        !ref.winDevicePath.isEmpty() && !candidate.winDevicePath.isEmpty())
    {
        return candidate.winDevicePath.compare(ref.winDevicePath, Qt::CaseInsensitive) == 0;
    }
    if (!ref.serialNumber.isEmpty() && !ref.isLegacyBoard &&
        !candidate.serialNumber.isEmpty() && !candidate.isLegacyBoard)
    {
        return candidate.serialNumber.compare(ref.serialNumber, Qt::CaseInsensitive) == 0;
    }
    if (!ref.portPath.isEmpty() && !candidate.portPath.isEmpty())
    {
        return candidate.busNumber == ref.busNumber && candidate.portPath == ref.portPath;
    }
    return candidate.vid == ref.vid && candidate.pid == ref.pid;
}

DeviceManager::DeviceManager(QObject *parent)
    : QObject(parent)
{
    registerMetaTypes();

    m_workerThread = new QThread(this);
    m_worker = new Worker(m_upgradeCancelRequested, m_flashAbortRequested, m_isdAbortRequested);
    m_worker->moveToThread(m_workerThread);

    connect(m_workerThread, &QThread::finished, m_worker, &QObject::deleteLater);

    connect(m_worker, &Worker::stateChanged, this, &DeviceManager::stateChanged,
            Qt::QueuedConnection);
    connect(m_worker, &Worker::usbDeviceInfoChanged, this, &DeviceManager::usbDeviceInfoChanged,
            Qt::QueuedConnection);
    connect(m_worker, &Worker::deviceIdentityChanged, this, &DeviceManager::deviceIdentityChanged,
            Qt::QueuedConnection);
    connect(m_worker, &Worker::availableDevicesChanged, this,
            &DeviceManager::availableDevicesChanged, Qt::QueuedConnection);
    connect(m_worker, &Worker::operationLockedChanged, this,
            &DeviceManager::operationLockedChanged, Qt::QueuedConnection);
    connect(m_worker, &Worker::permissionErrorDetected, this,
            &DeviceManager::permissionErrorDetected, Qt::QueuedConnection);
    connect(m_worker, &Worker::modeTransitionFailed, this, &DeviceManager::modeTransitionFailed,
            Qt::QueuedConnection);
    connect(m_worker, &Worker::upgradeStageChanged, this, &DeviceManager::upgradeStageChanged,
            Qt::QueuedConnection);
    connect(m_worker, &Worker::upgradeProgressChanged, this,
            &DeviceManager::upgradeProgressChanged, Qt::QueuedConnection);
    connect(m_worker, &Worker::upgradeCancelAllowedChanged, this,
            &DeviceManager::upgradeCancelAllowedChanged, Qt::QueuedConnection);
    connect(m_worker, &Worker::upgradeFinished, this, &DeviceManager::upgradeFinished,
            Qt::QueuedConnection);
    connect(m_worker, &Worker::flashProgressChanged, this, &DeviceManager::flashProgressChanged,
            Qt::QueuedConnection);
    connect(m_worker, &Worker::flashIdentifyFinished, this, &DeviceManager::flashIdentifyFinished,
            Qt::QueuedConnection);
    connect(m_worker, &Worker::flashReadFinished, this, &DeviceManager::flashReadFinished,
            Qt::QueuedConnection);
    connect(m_worker, &Worker::flashOperationFinished, this,
            &DeviceManager::flashOperationFinished, Qt::QueuedConnection);
    connect(m_worker, &Worker::flashStatusRegsReadFinished, this,
            &DeviceManager::flashStatusRegsReadFinished, Qt::QueuedConnection);
    connect(m_worker, &Worker::flashStatusRegsWriteFinished, this,
            &DeviceManager::flashStatusRegsWriteFinished, Qt::QueuedConnection);
    connect(m_worker, &Worker::i2cScanBusFinished, this, &DeviceManager::i2cScanBusFinished,
            Qt::QueuedConnection);
    connect(m_worker, &Worker::flashSecurityReadFinished, this,
            &DeviceManager::flashSecurityReadFinished, Qt::QueuedConnection);
    connect(m_worker, &Worker::flashSecurityOpFinished, this,
            &DeviceManager::flashSecurityOpFinished, Qt::QueuedConnection);
    connect(m_worker, &Worker::busDebugXferFinished, this, &DeviceManager::busDebugXferFinished,
            Qt::QueuedConnection);
    connect(m_worker, &Worker::busDebugPinFinished, this, &DeviceManager::busDebugPinFinished,
            Qt::QueuedConnection);
    connect(m_worker, &Worker::busDebugClosed, this, &DeviceManager::busDebugClosed,
            Qt::QueuedConnection);
    connect(m_worker, &Worker::isdProgress, this, &DeviceManager::isdProgress,
            Qt::QueuedConnection);
    connect(m_worker, &Worker::isdIdentifyFinished, this, &DeviceManager::isdIdentifyFinished,
            Qt::QueuedConnection);
    connect(m_worker, &Worker::isdEraseFinished, this, &DeviceManager::isdEraseFinished,
            Qt::QueuedConnection);
    connect(m_worker, &Worker::isdWriteFinished, this, &DeviceManager::isdWriteFinished,
            Qt::QueuedConnection);
    connect(m_worker, &Worker::isdReadFinished, this, &DeviceManager::isdReadFinished,
            Qt::QueuedConnection);
    connect(m_worker, &Worker::isdVerifyFinished, this, &DeviceManager::isdVerifyFinished,
            Qt::QueuedConnection);
    connect(m_worker, &Worker::isdControlFinished, this, &DeviceManager::isdControlFinished,
            Qt::QueuedConnection);
}

DeviceManager::~DeviceManager()
{
    stop();
}

void DeviceManager::start()
{
    if (m_workerThread->isRunning())
    {
        return;
    }
    m_workerThread->start();
    QMetaObject::invokeMethod(m_worker, &Worker::initialize, Qt::QueuedConnection);
}

void DeviceManager::stop()
{
    if (!m_workerThread->isRunning())
    {
        return;
    }
    QMetaObject::invokeMethod(m_worker, &Worker::shutdown, Qt::BlockingQueuedConnection);
    m_workerThread->quit();
    m_workerThread->wait(3000);
}

DeviceState DeviceManager::state() const
{
    return m_worker ? m_worker->state() : DeviceState::Disconnected;
}

PinoutMode DeviceManager::pinoutMode() const
{
    return m_worker ? m_worker->pinoutMode() : PinoutMode::Idle;
}

bool DeviceManager::isOperationLocked() const
{
    return m_worker ? m_worker->isLocked() : false;
}

UsbDeviceInfo DeviceManager::currentDeviceInfo() const
{
    return m_worker ? m_worker->deviceInfo() : UsbDeviceInfo {};
}

DeviceIdentity DeviceManager::currentIdentity() const
{
    return m_worker ? m_worker->identity() : DeviceIdentity {};
}

void DeviceManager::refreshDevices()
{
    if (m_workerThread->isRunning())
    {
        QMetaObject::invokeMethod(m_worker, &Worker::onPollDevices, Qt::QueuedConnection);
    }
}

void DeviceManager::enterDapMode(PinoutMode swdOrJtag)
{
    if (m_workerThread->isRunning())
    {
        QMetaObject::invokeMethod(
            m_worker,
            [this, swdOrJtag]() { m_worker->handleEnterDapMode(swdOrJtag); },
            Qt::QueuedConnection);
    }
}

void DeviceManager::exitDapModeToIdle()
{
    if (m_workerThread->isRunning())
    {
        QMetaObject::invokeMethod(m_worker, &Worker::handleExitDapModeToIdle, Qt::QueuedConnection);
    }
}

void DeviceManager::enterFlashMode(PinoutMode busMode, uint32_t clkHz)
{
    if (m_workerThread->isRunning())
    {
        QMetaObject::invokeMethod(
            m_worker,
            [this, busMode, clkHz]() { m_worker->handleEnterFlashMode(busMode, clkHz); },
            Qt::QueuedConnection);
    }
}

void DeviceManager::exitFlashModeToIdle()
{
    if (m_workerThread->isRunning())
    {
        QMetaObject::invokeMethod(
            m_worker, &Worker::handleExitFlashModeToIdle, Qt::QueuedConnection);
    }
}

void DeviceManager::startFirmwareUpgrade(const FirmwareImage &image)
{
    if (m_workerThread->isRunning())
    {
        QMetaObject::invokeMethod(
            m_worker,
            [this, image]() { m_worker->handleStartFirmwareUpgrade(image); },
            Qt::QueuedConnection);
    }
}

void DeviceManager::requestSafeAbortBootloader()
{
    m_upgradeCancelRequested.store(true);
    if (m_workerThread->isRunning())
    {
        QMetaObject::invokeMethod(
            m_worker, &Worker::handleSafeAbortBootloader, Qt::QueuedConnection);
    }
}

void DeviceManager::runFlashIdentify(const ChipEntry &chip, quint32 clkHz)
{
    if (m_workerThread->isRunning())
    {
        QMetaObject::invokeMethod(
            m_worker,
            [this, chip, clkHz]() { m_worker->handleFlashIdentify(chip, clkHz); },
            Qt::QueuedConnection);
    }
}

void DeviceManager::runFlashRead(const ChipEntry &chip, quint32 clkHz,
                                 quint32 startAddr, quint32 length)
{
    if (m_workerThread->isRunning())
    {
        QMetaObject::invokeMethod(
            m_worker,
            [this, chip, clkHz, startAddr, length]() {
                m_worker->handleFlashRead(chip, clkHz, startAddr, length);
            },
            Qt::QueuedConnection);
    }
}

void DeviceManager::runFlashErase(const ChipEntry &chip, quint32 clkHz)
{
    if (m_workerThread->isRunning())
    {
        QMetaObject::invokeMethod(
            m_worker,
            [this, chip, clkHz]() { m_worker->handleFlashErase(chip, clkHz); },
            Qt::QueuedConnection);
    }
}

void DeviceManager::runFlashWrite(const ChipEntry &chip, quint32 clkHz, const QByteArray &data,
                                  bool fullChipErase, bool verifyAfter, quint32 startAddr)
{
    if (m_workerThread->isRunning())
    {
        QMetaObject::invokeMethod(
            m_worker,
            [this, chip, clkHz, data, fullChipErase, verifyAfter, startAddr]() {
                m_worker->handleFlashWrite(chip, clkHz, data, fullChipErase, verifyAfter,
                                           startAddr);
            },
            Qt::QueuedConnection);
    }
}

void DeviceManager::runFlashVerify(const ChipEntry &chip, quint32 clkHz,
                                   const QByteArray &expectedData, quint32 startAddr)
{
    if (m_workerThread->isRunning())
    {
        QMetaObject::invokeMethod(
            m_worker,
            [this, chip, clkHz, expectedData, startAddr]() {
                m_worker->handleFlashVerify(chip, clkHz, expectedData, startAddr);
            },
            Qt::QueuedConnection);
    }
}

void DeviceManager::runFlashBlankCheck(const ChipEntry &chip, quint32 clkHz)
{
    if (m_workerThread->isRunning())
    {
        QMetaObject::invokeMethod(
            m_worker,
            [this, chip, clkHz]() { m_worker->handleFlashBlankCheck(chip, clkHz); },
            Qt::QueuedConnection);
    }
}

void DeviceManager::runFlashReadStatusRegs(const ChipEntry &chip, quint32 clkHz)
{
    if (m_workerThread->isRunning())
    {
        QMetaObject::invokeMethod(
            m_worker,
            [this, chip, clkHz]() { m_worker->handleFlashReadStatusRegs(chip, clkHz); },
            Qt::QueuedConnection);
    }
}

void DeviceManager::runFlashWriteStatusRegs(const ChipEntry &chip, quint32 clkHz,
                                            bool writeSr1, quint8 sr1Val,
                                            bool writeSr2, quint8 sr2Val,
                                            bool writeSr3, quint8 sr3Val,
                                            bool volatileOnly)
{
    if (m_workerThread->isRunning())
    {
        QMetaObject::invokeMethod(
            m_worker,
            [this, chip, clkHz, writeSr1, sr1Val, writeSr2, sr2Val, writeSr3, sr3Val,
             volatileOnly]() {
                m_worker->handleFlashWriteStatusRegs(chip, clkHz, writeSr1, sr1Val, writeSr2, sr2Val,
                                                     writeSr3, sr3Val, volatileOnly);
            },
            Qt::QueuedConnection);
    }
}

void DeviceManager::runI2cScanBus(quint32 clkHz)
{
    if (m_workerThread->isRunning())
    {
        QMetaObject::invokeMethod(
            m_worker, [this, clkHz]() { m_worker->handleI2cScanBus(clkHz); }, Qt::QueuedConnection);
    }
}

void DeviceManager::runFlashReadSecurity(const ChipEntry &chip, quint32 clkHz)
{
    if (m_workerThread->isRunning())
    {
        QMetaObject::invokeMethod(
            m_worker,
            [this, chip, clkHz]() { m_worker->handleFlashReadSecurity(chip, clkHz); },
            Qt::QueuedConnection);
    }
}

void DeviceManager::runFlashEraseSecurityReg(const ChipEntry &chip, quint32 clkHz, quint8 regIndex)
{
    if (m_workerThread->isRunning())
    {
        QMetaObject::invokeMethod(
            m_worker,
            [this, chip, clkHz, regIndex]() {
                m_worker->handleFlashEraseSecurityReg(chip, clkHz, regIndex);
            },
            Qt::QueuedConnection);
    }
}

void DeviceManager::runFlashWriteSecurityReg(const ChipEntry &chip, quint32 clkHz, quint8 regIndex,
                                             const QByteArray &data)
{
    if (m_workerThread->isRunning())
    {
        QMetaObject::invokeMethod(
            m_worker,
            [this, chip, clkHz, regIndex, data]() {
                m_worker->handleFlashWriteSecurityReg(chip, clkHz, regIndex, data);
            },
            Qt::QueuedConnection);
    }
}

void DeviceManager::runBusDebugSpiXfer(quint32 clkHz, bool keepCs, const QByteArray &txData,
                                       quint16 rxLen)
{
    if (m_workerThread->isRunning())
    {
        QMetaObject::invokeMethod(
            m_worker,
            [this, clkHz, keepCs, txData, rxLen]() {
                m_worker->handleBusDebugSpiXfer(clkHz, keepCs, txData, rxLen);
            },
            Qt::QueuedConnection);
    }
}

void DeviceManager::runBusDebugI2cXfer(quint32 clkHz, quint8 dev7b, const QByteArray &txData,
                                       quint16 rxLen)
{
    if (m_workerThread->isRunning())
    {
        QMetaObject::invokeMethod(
            m_worker,
            [this, clkHz, dev7b, txData, rxLen]() {
                m_worker->handleBusDebugI2cXfer(clkHz, dev7b, txData, rxLen);
            },
            Qt::QueuedConnection);
    }
}

void DeviceManager::runBusDebugSetPin(PinoutMode busMode, quint32 clkHz, quint8 pinMask,
                                      quint8 pinVal)
{
    if (m_workerThread->isRunning())
    {
        QMetaObject::invokeMethod(
            m_worker,
            [this, busMode, clkHz, pinMask, pinVal]() {
                m_worker->handleBusDebugSetPin(busMode, clkHz, pinMask, pinVal);
            },
            Qt::QueuedConnection);
    }
}

void DeviceManager::runBusDebugClose()
{
    if (m_workerThread->isRunning())
    {
        QMetaObject::invokeMethod(m_worker, &Worker::handleBusDebugClose, Qt::QueuedConnection);
    }
}

void DeviceManager::requestAbortFlashOperation()
{
    m_flashAbortRequested.store(true);
}

void DeviceManager::runIsdIdentify(const IsdProgOptions &opts)
{
    if (m_workerThread->isRunning())
    {
        QMetaObject::invokeMethod(
            m_worker,
            [this, opts]() { m_worker->handleIsdIdentify(opts); },
            Qt::QueuedConnection);
    }
}

void DeviceManager::runIsdErase(const IsdProgOptions &opts, bool chipErase,
                                quint32 startAddr, quint32 endAddr)
{
    if (m_workerThread->isRunning())
    {
        QMetaObject::invokeMethod(
            m_worker,
            [this, opts, chipErase, startAddr, endAddr]() {
                m_worker->handleIsdErase(opts, chipErase, startAddr, endAddr);
            },
            Qt::QueuedConnection);
    }
}

void DeviceManager::runIsdWrite(const IsdProgOptions &opts, quint32 addr, const QByteArray &data)
{
    if (m_workerThread->isRunning())
    {
        QMetaObject::invokeMethod(
            m_worker,
            [this, opts, addr, data]() { m_worker->handleIsdWrite(opts, addr, data); },
            Qt::QueuedConnection);
    }
}

void DeviceManager::runIsdRead(const IsdProgOptions &opts, quint32 addr, quint32 length)
{
    if (m_workerThread->isRunning())
    {
        QMetaObject::invokeMethod(
            m_worker,
            [this, opts, addr, length]() { m_worker->handleIsdRead(opts, addr, length); },
            Qt::QueuedConnection);
    }
}

void DeviceManager::runIsdVerify(const IsdProgOptions &opts, quint32 addr,
                                 const QByteArray &expectedData)
{
    if (m_workerThread->isRunning())
    {
        QMetaObject::invokeMethod(
            m_worker,
            [this, opts, addr, expectedData]() {
                m_worker->handleIsdVerify(opts, addr, expectedData);
            },
            Qt::QueuedConnection);
    }
}

void DeviceManager::runIsdControl(const IsdProgOptions &opts, IsdControlAction action,
                                  quint16 index, quint8 regAddr, const QByteArray &payload)
{
    if (m_workerThread->isRunning())
    {
        QMetaObject::invokeMethod(
            m_worker,
            [this, opts, action, index, regAddr, payload]() {
                m_worker->handleIsdControl(opts, action, index, regAddr, payload);
            },
            Qt::QueuedConnection);
    }
}

void DeviceManager::requestAbortIsdOperation()
{
    m_isdAbortRequested.store(true);
}

void DeviceManager::setExternalOperationLocked(bool locked)
{
    if (m_workerThread->isRunning())
    {
        QMetaObject::invokeMethod(
            m_worker,
            [this, locked]() { m_worker->setExternalLocked(locked); },
            Qt::QueuedConnection);
    }
}

} // namespace CherryLink

#include "DeviceManager.moc"
