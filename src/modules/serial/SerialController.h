#pragma once

#include "modules/serial/SerialTypes.h"

#include <QByteArray>
#include <QObject>
#include <QString>
#include <QVector>
#include <atomic>

class QThread;

namespace CherryLink
{

/**
 * @brief 串口独立工作线程控制器（所有 QSerialPort 读写与 16ms 接收合包均在后台线程执行）
 */
class SerialController final : public QObject
{
    Q_OBJECT

public:
    explicit SerialController(QObject *parent = nullptr);
    ~SerialController() override;

    static QVector<SerialPortDescriptor> enumeratePorts(const QString &activeDeviceUid = QString());

    bool isOpen() const { return m_isOpen.load(); }
    QString openPortName() const;

public slots:
    void openPort(const CherryLink::SerialSettings &settings);
    void closePort();
    void sendData(const QByteArray &data);
    void setDtr(bool enabled);
    void setRts(bool enabled);
    void resetCounters();

signals:
    void connectionChanged(bool open, const QString &portName, const QString &detail);
    void dataReceived(const QByteArray &chunk);
    void errorOccurred(const QString &message);
    void statsUpdated(quint64 rxTotal, quint64 txTotal, double rxBytesPerSec);

private:
    class Worker;
    QThread *m_thread = nullptr;
    Worker *m_worker = nullptr;
    std::atomic_bool m_isOpen{false};
};

} // namespace CherryLink
