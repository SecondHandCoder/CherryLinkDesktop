#pragma once

#include <QHash>
#include <QJsonObject>
#include <QObject>
#include <QProcess>
#include <QString>
#include <functional>

namespace CherryLink
{

/**
 * @brief Qt 侧 Rust probe-rs Sidecar 进程管理器与异步 NDJSON JSON-RPC 客户端
 */
class DapSidecarClient final : public QObject
{
    Q_OBJECT

public:
    using RpcCallback = std::function<void(bool ok, const QJsonObject &result, const QString &error)>;

    explicit DapSidecarClient(QObject *parent = nullptr);
    ~DapSidecarClient() override;

    bool ensureStarted(QString *errorOut = nullptr);
    bool isRunning() const;
    void shutdown();

    quint64 sendRequest(const QString &method, const QJsonObject &params, RpcCallback cb = {});

    static QString locateSidecarExecutable();

signals:
    void progressReceived(quint64 reqId, const QString &stage, int percent, quint64 done,
                          quint64 total, const QString &message);
    void logReceived(const QString &level, const QString &message);
    void processExited(int exitCode, QProcess::ExitStatus status);

private slots:
    void onReadyReadStdout();
    void onReadyReadStderr();
    void onFinished(int exitCode, QProcess::ExitStatus status);

private:
    void handleLine(const QByteArray &line);
    void failAllPending(const QString &reason);

    QProcess *m_proc = nullptr;
    QByteArray m_stdoutBuf;
    quint64 m_nextId = 1;
    QHash<quint64, RpcCallback> m_pending;
};

} // namespace CherryLink
