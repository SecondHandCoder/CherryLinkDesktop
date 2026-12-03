#include "modules/serial/SerialController.h"

#include "core/HardwareTypes.h"

#include <QElapsedTimer>
#include <QMutex>
#include <QMutexLocker>
#include <QSerialPort>
#include <QSerialPortInfo>
#include <QThread>
#include <QTimer>
#include <algorithm>

namespace CherryLink
{
namespace
{
constexpr int kFlushIntervalMs = 16;
constexpr int kFlushThresholdBytes = 65536;
} // namespace

class SerialController::Worker final : public QObject
{
    Q_OBJECT

public:
    explicit Worker(std::atomic_bool &isOpenFlag, QObject *parent = nullptr)
        : QObject(parent)
        , m_isOpenFlag(isOpenFlag)
    {
    }

    ~Worker() override
    {
        cleanupPort(false);
    }

    QString currentPortName() const
    {
        QMutexLocker locker(&m_nameMutex);
        return m_activePortName;
    }

public slots:
    void init()
    {
        m_port = new QSerialPort(this);
        m_port->setReadBufferSize(1024 * 1024);

        m_flushTimer = new QTimer(this);
        m_flushTimer->setInterval(kFlushIntervalMs);
        m_flushTimer->setSingleShot(false);

        m_statsTimer = new QTimer(this);
        m_statsTimer->setInterval(1000);
        m_statsTimer->setSingleShot(false);

        connect(m_port, &QSerialPort::readyRead, this, &Worker::onReadyRead);
        connect(m_port, &QSerialPort::errorOccurred, this, &Worker::onSerialError);
        connect(m_flushTimer, &QTimer::timeout, this, &Worker::flushPendingRx);
        connect(m_statsTimer, &QTimer::timeout, this, &Worker::emitStatsTick);
    }

    void openPort(const SerialSettings &settings)
    {
        if (!m_port)
        {
            init();
        }
        cleanupPort(false);

        if (settings.portName.trimmed().isEmpty())
        {
            emit errorOccurred(tr("No serial port selected."));
            return;
        }

        m_port->setPortName(settings.portName);
        m_port->setBaudRate(settings.baudRate);
        m_port->setDataBits(settings.dataBits);
        m_port->setParity(settings.parity);
        m_port->setStopBits(settings.stopBits);
        m_port->setFlowControl(QSerialPort::NoFlowControl);

        if (!m_port->open(QIODevice::ReadWrite))
        {
            const QString err = m_port->errorString();
            emit errorOccurred(tr("Failed to open %1: %2").arg(settings.portName, err));
            emit connectionChanged(false, settings.portName, err);
            return;
        }

        m_port->setDataTerminalReady(settings.dtr);
        m_port->setRequestToSend(settings.rts);

        {
            QMutexLocker locker(&m_nameMutex);
            m_activePortName = settings.portName;
        }
        m_isOpenFlag.store(true);
        m_rxWindowBytes = 0;
        m_rateElapsed.restart();
        m_flushTimer->start();
        m_statsTimer->start();

        emit connectionChanged(
            true, settings.portName, QStringLiteral("%1 bps").arg(settings.baudRate));
        emit statsUpdated(m_rxTotal, m_txTotal, 0.0);
    }

    void closePort()
    {
        cleanupPort(true);
    }

    void sendData(const QByteArray &data)
    {
        if (!m_port || !m_port->isOpen() || data.isEmpty())
        {
            return;
        }
        const qint64 written = m_port->write(data);
        if (written > 0)
        {
            m_txTotal += static_cast<quint64>(written);
        }
        else if (written < 0)
        {
            emit errorOccurred(tr("Serial write failed: %1").arg(m_port->errorString()));
        }
    }

    void setDtr(bool enabled)
    {
        if (m_port && m_port->isOpen())
        {
            m_port->setDataTerminalReady(enabled);
        }
    }

    void setRts(bool enabled)
    {
        if (m_port && m_port->isOpen())
        {
            m_port->setRequestToSend(enabled);
        }
    }

    void resetCounters()
    {
        m_rxTotal = 0;
        m_txTotal = 0;
        m_rxWindowBytes = 0;
        m_rateElapsed.restart();
        emit statsUpdated(0, 0, 0.0);
    }

signals:
    void connectionChanged(bool open, const QString &portName, const QString &detail);
    void dataReceived(const QByteArray &chunk);
    void errorOccurred(const QString &message);
    void statsUpdated(quint64 rxTotal, quint64 txTotal, double rxBytesPerSec);

private slots:
    void onReadyRead()
    {
        if (!m_port || !m_port->isOpen())
        {
            return;
        }
        const QByteArray chunk = m_port->readAll();
        if (chunk.isEmpty())
        {
            return;
        }
        m_rxTotal += static_cast<quint64>(chunk.size());
        m_rxWindowBytes += static_cast<quint64>(chunk.size());
        m_rxPending.append(chunk);
        if (m_rxPending.size() >= kFlushThresholdBytes)
        {
            flushPendingRx();
        }
    }

    void flushPendingRx()
    {
        if (m_rxPending.isEmpty())
        {
            return;
        }
        QByteArray out;
        out.swap(m_rxPending);
        emit dataReceived(out);
    }

    void emitStatsTick()
    {
        const qint64 ms = qMax<qint64>(1, m_rateElapsed.restart());
        const double bytesPerSec = (static_cast<double>(m_rxWindowBytes) * 1000.0) /
                                   static_cast<double>(ms);
        m_rxWindowBytes = 0;
        emit statsUpdated(m_rxTotal, m_txTotal, bytesPerSec);
    }

    void onSerialError(QSerialPort::SerialPortError err)
    {
        if (err == QSerialPort::NoError || !m_port)
        {
            return;
        }
        const QString detail = m_port->errorString();
        const bool fatalDisconnect = (err == QSerialPort::ResourceError ||
                                      err == QSerialPort::DeviceNotFoundError ||
                                      err == QSerialPort::PermissionError);
        if (fatalDisconnect && m_port->isOpen())
        {
            emit errorOccurred(tr("Serial device disconnected (%1).").arg(detail));
            cleanupPort(true);
        }
        else if (err != QSerialPort::TimeoutError)
        {
            emit errorOccurred(detail);
        }
    }

private:
    void cleanupPort(bool emitSignal)
    {
        if (m_flushTimer)
        {
            m_flushTimer->stop();
        }
        if (m_statsTimer)
        {
            m_statsTimer->stop();
        }
        flushPendingRx();

        const bool wasOpen = (m_port && m_port->isOpen());
        QString closedName;
        {
            QMutexLocker locker(&m_nameMutex);
            closedName = m_activePortName;
            m_activePortName.clear();
        }

        if (wasOpen)
        {
            m_port->close();
        }
        m_isOpenFlag.store(false);
        if (emitSignal && wasOpen)
        {
            emit connectionChanged(false, closedName, QString());
            emit statsUpdated(m_rxTotal, m_txTotal, 0.0);
        }
    }

    std::atomic_bool &m_isOpenFlag;
    QSerialPort *m_port = nullptr;
    QTimer *m_flushTimer = nullptr;
    QTimer *m_statsTimer = nullptr;
    QByteArray m_rxPending;
    QElapsedTimer m_rateElapsed;
    quint64 m_rxTotal = 0;
    quint64 m_txTotal = 0;
    quint64 m_rxWindowBytes = 0;
    mutable QMutex m_nameMutex;
    QString m_activePortName;
};

SerialController::SerialController(QObject *parent)
    : QObject(parent)
{
    qRegisterMetaType<SerialSettings>("CherryLink::SerialSettings");
    qRegisterMetaType<SerialSettings>("SerialSettings");
    qRegisterMetaType<SerialPortDescriptor>("CherryLink::SerialPortDescriptor");

    m_thread = new QThread(this);
    m_worker = new Worker(m_isOpen);
    m_worker->moveToThread(m_thread);

    connect(m_thread, &QThread::started, m_worker, &Worker::init);
    connect(m_thread, &QThread::finished, m_worker, &QObject::deleteLater);

    connect(m_worker, &Worker::connectionChanged, this, &SerialController::connectionChanged,
            Qt::QueuedConnection);
    connect(m_worker, &Worker::dataReceived, this, &SerialController::dataReceived,
            Qt::QueuedConnection);
    connect(m_worker, &Worker::errorOccurred, this, &SerialController::errorOccurred,
            Qt::QueuedConnection);
    connect(m_worker, &Worker::statsUpdated, this, &SerialController::statsUpdated,
            Qt::QueuedConnection);

    m_thread->start();
}

SerialController::~SerialController()
{
    if (m_thread && m_thread->isRunning())
    {
        QMetaObject::invokeMethod(m_worker, &Worker::closePort, Qt::BlockingQueuedConnection);
        m_thread->quit();
        m_thread->wait(2000);
    }
}

QString SerialController::openPortName() const
{
    return m_worker ? m_worker->currentPortName() : QString();
}

void SerialController::openPort(const SerialSettings &settings)
{
    QMetaObject::invokeMethod(
        m_worker, [w = m_worker, settings]() { w->openPort(settings); }, Qt::QueuedConnection);
}

void SerialController::closePort()
{
    QMetaObject::invokeMethod(m_worker, &Worker::closePort, Qt::QueuedConnection);
}

void SerialController::sendData(const QByteArray &data)
{
    if (data.isEmpty())
    {
        return;
    }
    QMetaObject::invokeMethod(
        m_worker, [w = m_worker, data]() { w->sendData(data); }, Qt::QueuedConnection);
}

void SerialController::setDtr(bool enabled)
{
    QMetaObject::invokeMethod(
        m_worker, [w = m_worker, enabled]() { w->setDtr(enabled); }, Qt::QueuedConnection);
}

void SerialController::setRts(bool enabled)
{
    QMetaObject::invokeMethod(
        m_worker, [w = m_worker, enabled]() { w->setRts(enabled); }, Qt::QueuedConnection);
}

void SerialController::resetCounters()
{
    QMetaObject::invokeMethod(m_worker, &Worker::resetCounters, Qt::QueuedConnection);
}

QVector<SerialPortDescriptor> SerialController::enumeratePorts(const QString &activeDeviceUid)
{
    QVector<SerialPortDescriptor> result;
    const QList<QSerialPortInfo> ports = QSerialPortInfo::availablePorts();
    result.reserve(ports.size());

    const QString uidTrimmed = activeDeviceUid.trimmed();
    for (const QSerialPortInfo &info : ports)
    {
        SerialPortDescriptor desc;
        desc.portName = info.portName();
        desc.description = info.description();
        desc.manufacturer = info.manufacturer();
        desc.serialNumber = info.serialNumber();
        desc.systemLocation = info.systemLocation();
        desc.vid = info.hasVendorIdentifier() ? info.vendorIdentifier() : 0U;
        desc.pid = info.hasProductIdentifier() ? info.productIdentifier() : 0U;

        desc.isCherryLink = (desc.vid == ProtocolConstants::kUsbVid &&
                             desc.pid == ProtocolConstants::kUsbPid);
        if (desc.isCherryLink && !uidTrimmed.isEmpty())
        {
            desc.matchesActiveDevice =
                (desc.serialNumber.compare(uidTrimmed, Qt::CaseInsensitive) == 0);
        }
        result.push_back(std::move(desc));
    }

    std::sort(result.begin(), result.end(),
              [](const SerialPortDescriptor &a, const SerialPortDescriptor &b) {
                  if (a.matchesActiveDevice != b.matchesActiveDevice)
                  {
                      return a.matchesActiveDevice;
                  }
                  if (a.isCherryLink != b.isCherryLink)
                  {
                      return a.isCherryLink;
                  }
                  return a.portName.compare(b.portName, Qt::CaseInsensitive) < 0;
              });

    return result;
}

} // namespace CherryLink

#include "SerialController.moc"
