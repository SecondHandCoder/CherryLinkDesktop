#include "core/DeviceManager.h"

#include "core/AppLog.h"
#include "protocol/BootloaderProtocol.h"
#include "protocol/DapProtocol.h"
#include "protocol/ProgrammerProtocol.h"
#include "transport/UsbBulkTransport.h"

#include <QElapsedTimer>
#include <QMetaObject>
#include <QMutex>
#include <QMutexLocker>
#include <QThread>
#include <QTimer>

namespace CherryLink
{

class DeviceManager::Worker final : public QObject
{
    Q_OBJECT

public:
    explicit Worker(std::atomic_bool &cancelFlag, std::atomic_bool &flashAbortFlag)
        : m_cancelFlag(cancelFlag)
        , m_flashAbortFlag(flashAbortFlag)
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
        }
    }

    void handleEnterDapMode(PinoutMode swdOrJtag)
    {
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
        if (!DapProtocol::enterProgMode(m_transport, protoBus, 0x00, clkHz, &actualHz, &err))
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
            if (!waitForReenumerationAndOpen(originInfo, true, 7000, &openErr, &libErr))
            {
                if (libErr == -12 || libErr == -3)
                {
#ifdef Q_OS_LINUX
                    emit permissionErrorDetected(true, openErr);
#else
                    emit permissionErrorDetected(false, openErr);
#endif
                }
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
        if (probeChip.busPinoutMode() == PinoutMode::Spi)
        {
            uint32_t jedec = 0U;
            const bool jedecOk = ProgrammerProtocol::spiReadJedecId(m_transport, jedec, &err);
            (void)ProgrammerProtocol::spiReadSfdp(m_transport, sfdp, nullptr);
            if (!jedecOk && !sfdp.valid)
            {
                summary = err;
            }
            else if (!sfdp.valid && (jedec == 0x000000U || jedec == 0xFFFFFFU))
            {
                summary = QStringLiteral("No SPI Flash detected (JEDEC ID: 0x%1 - check wiring & VREF)")
                              .arg(jedec, 6, 16, QLatin1Char('0'))
                              .toUpper();
            }
            else
            {
                ok = true;
                val = jedecOk ? jedec : 0U;
                const QString jedecText =
                    QStringLiteral("JEDEC 0x%1").arg(val, 6, 16, QLatin1Char('0')).toUpper();
                if (sfdp.valid)
                {
                    summary = QStringLiteral("%1 | SFDP v%2.%3 (%4)")
                                  .arg(jedecText)
                                  .arg(sfdp.majorRev)
                                  .arg(sfdp.minorRev)
                                  .arg(ChipEntry::formatCapacity(sfdp.capacityBytes));
                }
                else
                {
                    summary = QStringLiteral("%1 (no SFDP)").arg(jedecText);
                }
            }
        }
        else if (probeChip.busPinoutMode() == PinoutMode::I2c)
        {
            bool acked = false;
            if (ProgrammerProtocol::i2cProbe(m_transport, probeChip.devAddr7b, acked, &err))
            {
                val = probeChip.devAddr7b;
                ok = acked;
                summary = acked
                              ? QStringLiteral("I2C 0x%1 ACK").arg(probeChip.devAddr7b, 2, 16, QLatin1Char('0')).toUpper()
                              : QStringLiteral("I2C 0x%1 NACK (check pull-ups & VREF)")
                                    .arg(probeChip.devAddr7b, 2, 16, QLatin1Char('0'))
                                    .toUpper();
            }
            else
            {
                summary = err;
            }
        }
        else
        {
            summary = QStringLiteral("Microwire does not support ID probing");
        }

        endFlashTask(probeChip);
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
        if (chip.category == ChipCategory::SpiFlash || chip.category == ChipCategory::SpiEeprom)
        {
            uint32_t devCrc = 0U;
            ok = ProgrammerProtocol::spiReadStream(m_transport, chip.readOp, chip.addrBytes, 0U,
                                                   startAddr, readLen, data, &devCrc, onProgress,
                                                   &m_flashAbortFlag, &err);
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
        endFlashTask(chip);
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
        if (chip.category == ChipCategory::SpiFlash)
        {
            ok = ProgrammerProtocol::spiErase(m_transport, chip.chipEraseOp, 0U, 0U, 180000U, &err);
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
                ok = ProgrammerProtocol::spiWriteStream(
                    m_transport, chip.progOp, chip.addrBytes, chip.pageSize, chip.wipTimeoutMs, 0U,
                    ffData, nullptr, onProgress, &m_flashAbortFlag, &err);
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
        endFlashTask(chip);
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

        if (chip.category == ChipCategory::SpiFlash)
        {
            if (fullChipErase)
            {
                emit flashProgressChanged(2, QStringLiteral("Chip erasing %1...").arg(chip.name), 0.0,
                                          totalTimer.elapsed() / 1000.0);
                ok = ProgrammerProtocol::spiErase(m_transport, chip.chipEraseOp, 0U, 0U, 180000U, &err);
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
            const int spanPct = verifyAfter ? (85 - basePct) : (100 - basePct);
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
                uint32_t devCrc = 0U;
                ok = ProgrammerProtocol::spiWriteStream(
                    m_transport, chip.progOp, chip.addrBytes, chip.pageSize, chip.wipTimeoutMs,
                    startAddr, payload, &devCrc, onProgress, &m_flashAbortFlag, &err);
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
            emit flashProgressChanged(90, QStringLiteral("Verifying on-chip CRC-32..."), 0.0,
                                      totalTimer.elapsed() / 1000.0);
            const uint32_t hostCrc = ProgrammerProtocol::calcIeeeCrc32(
                reinterpret_cast<const uint8_t *>(payload.constData()),
                static_cast<size_t>(payload.size()));
            uint32_t devCrc = 0U;
            ok = queryChipCrc32(chip, startAddr, writeLen, devCrc, err);
            if (ok && devCrc != hostCrc)
            {
                ok = false;
                err = QStringLiteral("CRC-32 mismatch (expected 0x%1, chip 0x%2)")
                          .arg(hostCrc, 8, 16, QLatin1Char('0'))
                          .arg(devCrc, 8, 16, QLatin1Char('0'));
            }
        }

        const double elapsed = qMax(0.001, totalTimer.elapsed() / 1000.0);
        const double speed = (writeLen / 1024.0) / elapsed;
        endFlashTask(chip);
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
        const uint32_t verifyLen = static_cast<uint32_t>(expectedData.size());
        emit flashProgressChanged(20, QStringLiteral("Computing on-chip CRC-32..."), 0.0, 0.0);

        const uint32_t hostCrc = ProgrammerProtocol::calcIeeeCrc32(
            reinterpret_cast<const uint8_t *>(expectedData.constData()),
            static_cast<size_t>(verifyLen));
        uint32_t devCrc = 0U;
        bool ok = queryChipCrc32(chip, startAddr, verifyLen, devCrc, err);
        if (ok && devCrc != hostCrc)
        {
            ok = false;
            err = QStringLiteral("Verify FAILED @ 0x%1 (buffer 0x%2 != chip 0x%3)")
                      .arg(startAddr, 4, 16, QLatin1Char('0'))
                      .toUpper()
                      .arg(hostCrc, 8, 16, QLatin1Char('0'))
                      .arg(devCrc, 8, 16, QLatin1Char('0'));
        }

        const double elapsed = qMax(0.001, totalTimer.elapsed() / 1000.0);
        const double speed = (verifyLen / 1024.0) / elapsed;
        endFlashTask(chip);
        emit flashProgressChanged(ok ? 100 : 0, ok ? QStringLiteral("Verified OK") : err, speed, elapsed);
        emit flashOperationFinished(
            ok,
            ok ? QStringLiteral("Verify PASSED @ 0x%1 (CRC32: 0x%2, %3 bytes)")
                     .arg(startAddr, 4, 16, QLatin1Char('0'))
                     .toUpper()
                     .arg(devCrc, 8, 16, QLatin1Char('0'))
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
        emit flashProgressChanged(20, QStringLiteral("Blank checking via on-chip CRC-32..."), 0.0, 0.0);

        const uint32_t expectedFfCrc =
            ProgrammerProtocol::calcConstantByteIeeeCrc32(chip.capacityBytes, 0xFFU);
        uint32_t devCrc = 0U;
        bool ok = queryChipCrc32(chip, 0U, chip.capacityBytes, devCrc, err);
        if (ok && devCrc != expectedFfCrc)
        {
            ok = false;
            err = QStringLiteral("Chip is NOT blank (chip CRC 0x%1 != empty CRC 0x%2)")
                      .arg(devCrc, 8, 16, QLatin1Char('0'))
                      .arg(expectedFfCrc, 8, 16, QLatin1Char('0'));
        }

        const double elapsed = qMax(0.001, totalTimer.elapsed() / 1000.0);
        const double speed = (chip.capacityBytes / 1024.0) / elapsed;
        endFlashTask(chip);
        emit flashProgressChanged(ok ? 100 : 0, ok ? QStringLiteral("Blank") : err, speed, elapsed);
        emit flashOperationFinished(
            ok,
            ok ? QStringLiteral("Chip is BLANK (0xFF verified, CRC32: 0x%1)")
                     .arg(devCrc, 8, 16, QLatin1Char('0'))
               : err,
            speed, elapsed);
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

private:
    bool beginFlashTask(const ChipEntry &chip, uint32_t clkHz, QString &errOut)
    {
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
        if (!DapProtocol::enterProgMode(m_transport, protoBus, 0x00U, clkHz, &actualHz, &errOut))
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

    void endFlashTask(const ChipEntry &chip)
    {
        if (chip.category == ChipCategory::SpiFlash && chip.fourByteMode && m_transport.isOpen())
        {
            (void)ProgrammerProtocol::spiEnter4ByteMode(m_transport, false, nullptr);
        }
        if (m_transport.isOpen())
        {
            (void)DapProtocol::exitProgMode(m_transport, nullptr);
        }
        setState(DeviceState::Idle, PinoutMode::Idle);
        setLocked(false);
        m_busyOperation = false;
    }

    bool queryChipCrc32(const ChipEntry &chip, uint32_t startAddr, uint32_t lenBytes,
                        uint32_t &crcOut, QString &errOut)
    {
        if (chip.category == ChipCategory::SpiFlash || chip.category == ChipCategory::SpiEeprom)
        {
            return ProgrammerProtocol::spiCrc32(m_transport, chip.readOp, chip.addrBytes, 0U,
                                                startAddr, lenBytes, crcOut, &errOut);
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
    static bool matchesTarget(const UsbDeviceInfo &candidate, const UsbDeviceInfo &ref)
    {
        if (!ref.winDevicePath.isEmpty() && !candidate.winDevicePath.isEmpty())
        {
            return candidate.winDevicePath.compare(ref.winDevicePath, Qt::CaseInsensitive) == 0;
        }
        if (!ref.serialNumber.isEmpty() && !ref.isLegacyBoard &&
            !candidate.serialNumber.isEmpty() && !candidate.isLegacyBoard)
        {
            return candidate.serialNumber == ref.serialNumber;
        }
        if (!ref.portPath.isEmpty() && !candidate.portPath.isEmpty())
        {
            return candidate.busNumber == ref.busNumber && candidate.portPath == ref.portPath;
        }
        return candidate.vid == ref.vid && candidate.pid == ref.pid;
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

        QElapsedTimer timer;
        timer.start();
        while (timer.elapsed() < timeoutMs)
        {
            const QVector<UsbDeviceInfo> devs = m_transport.enumerateDevices();
            for (const UsbDeviceInfo &d : devs)
            {
                if (d.isBootloader != expectBootloader || !matchesTarget(d, ref))
                {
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
                    updateDeviceInfo(m_transport.openedDeviceInfo());
                    return true;
                }
                lastErr = openErr;
                lastLibErr = libErr;
            }
            QThread::msleep(150);
        }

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
    UsbDeviceInfo m_activeInfo;
    DeviceIdentity m_identity;
    QString m_lastPermErrKey;
    QString m_lastOpenErrKey;

    std::atomic_bool &m_cancelFlag;
    std::atomic_bool &m_flashAbortFlag;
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
}

DeviceManager::DeviceManager(QObject *parent)
    : QObject(parent)
{
    registerMetaTypes();

    m_workerThread = new QThread(this);
    m_worker = new Worker(m_upgradeCancelRequested, m_flashAbortRequested);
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

void DeviceManager::requestAbortFlashOperation()
{
    m_flashAbortRequested.store(true);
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
