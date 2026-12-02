#include "modules/dap/DapSidecarClient.h"

#include "core/AppLog.h"

#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QJsonDocument>

namespace CherryLink
{
namespace
{

qint64 jsonToInt64(const QJsonValue &val, qint64 defaultValue = 0)
{
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
    return val.toInteger(defaultValue);
#else
    return val.isDouble() ? static_cast<qint64>(val.toDouble()) : defaultValue;
#endif
}

} // namespace

DapSidecarClient::DapSidecarClient(QObject *parent)
    : QObject(parent)
{
    m_proc = new QProcess(this);
    connect(m_proc, &QProcess::readyReadStandardOutput, this, &DapSidecarClient::onReadyReadStdout);
    connect(m_proc, &QProcess::readyReadStandardError, this, &DapSidecarClient::onReadyReadStderr);
    connect(m_proc,
            qOverload<int, QProcess::ExitStatus>(&QProcess::finished),
            this,
            &DapSidecarClient::onFinished);
}

DapSidecarClient::~DapSidecarClient()
{
    shutdown();
}

QString DapSidecarClient::locateSidecarExecutable()
{
#ifdef Q_OS_WIN
    const QString exeName = QStringLiteral("dap-sidecar.exe");
#else
    const QString exeName = QStringLiteral("dap-sidecar");
#endif

    QStringList candidates;
    if (QCoreApplication::instance())
    {
        const QDir appDir(QCoreApplication::applicationDirPath());
        candidates << appDir.filePath(exeName)
                   << appDir.filePath(QStringLiteral("../dap-sidecar/target/release/") + exeName)
                   << appDir.filePath(QStringLiteral("../../dap-sidecar/target/release/") + exeName);
    }
    candidates << QStringLiteral("dap-sidecar/target/release/") + exeName
               << QStringLiteral("./") + exeName;

    for (const QString &p : candidates)
    {
        if (QFileInfo::exists(p))
        {
            return QFileInfo(p).absoluteFilePath();
        }
    }
    return QString();
}

bool DapSidecarClient::isRunning() const
{
    return m_proc && m_proc->state() == QProcess::Running;
}

bool DapSidecarClient::ensureStarted(QString *errorOut)
{
    if (isRunning())
    {
        return true;
    }

    const QString exePath = locateSidecarExecutable();
    if (exePath.isEmpty())
    {
        const QString msg =
            tr("dap-sidecar binary not found. Please build dap-sidecar with Cargo first.");
        if (errorOut)
        {
            *errorOut = msg;
        }
        return false;
    }

    m_stdoutBuf.clear();
    m_proc->setProgram(exePath);
    m_proc->setWorkingDirectory(QFileInfo(exePath).absolutePath());
    m_proc->start(QIODevice::ReadWrite | QIODevice::Text);
    if (!m_proc->waitForStarted(3000))
    {
        const QString msg =
            tr("Failed to start dap-sidecar (%1): %2").arg(exePath, m_proc->errorString());
        if (errorOut)
        {
            *errorOut = msg;
        }
        return false;
    }
    return true;
}

void DapSidecarClient::shutdown()
{
    if (!m_proc || m_proc->state() == QProcess::NotRunning)
    {
        return;
    }

    const QByteArray discLine =
        QByteArrayLiteral("{\"id\":0,\"method\":\"disconnect\",\"params\":{}}\n");
    m_proc->write(discLine);
    m_proc->waitForBytesWritten(300);
    m_proc->closeWriteChannel();
    if (!m_proc->waitForFinished(1500))
    {
        m_proc->kill();
        m_proc->waitForFinished(1000);
    }
    failAllPending(QStringLiteral("Sidecar shut down"));
}

quint64 DapSidecarClient::sendRequest(const QString &method, const QJsonObject &params,
                                      RpcCallback cb)
{
    QString startErr;
    if (!ensureStarted(&startErr))
    {
        if (cb)
        {
            cb(false, QJsonObject(), startErr);
        }
        return 0;
    }

    const quint64 id = m_nextId++;
    if (cb)
    {
        m_pending.insert(id, std::move(cb));
    }

    QJsonObject req;
    req.insert(QStringLiteral("id"), static_cast<qint64>(id));
    req.insert(QStringLiteral("method"), method);
    req.insert(QStringLiteral("params"), params);

    QByteArray line = QJsonDocument(req).toJson(QJsonDocument::Compact);
    line.append('\n');
    if (m_proc->write(line) != line.size())
    {
        auto callback = m_pending.take(id);
        if (callback)
        {
            callback(false, QJsonObject(), tr("Failed to write RPC request to dap-sidecar stdin"));
        }
        return 0;
    }
    return id;
}

void DapSidecarClient::onReadyReadStdout()
{
    m_stdoutBuf.append(m_proc->readAllStandardOutput());
    while (true)
    {
        const int nl = m_stdoutBuf.indexOf('\n');
        if (nl < 0)
        {
            break;
        }
        const QByteArray line = m_stdoutBuf.left(nl).trimmed();
        m_stdoutBuf.remove(0, nl + 1);
        if (!line.isEmpty())
        {
            handleLine(line);
        }
    }
}

void DapSidecarClient::onReadyReadStderr()
{
    const QByteArray errData = m_proc->readAllStandardError().trimmed();
    if (!errData.isEmpty())
    {
        const QString msg = QString::fromUtf8(errData);
        AppLog::instance().warning(QStringLiteral("Sidecar"), msg);
        emit logReceived(QStringLiteral("warn"), msg);
    }
}

void DapSidecarClient::onFinished(int exitCode, QProcess::ExitStatus status)
{
    failAllPending(tr("dap-sidecar exited unexpectedly (code=%1)").arg(exitCode));
    emit processExited(exitCode, status);
}

void DapSidecarClient::handleLine(const QByteArray &line)
{
    QJsonParseError jerr;
    const QJsonDocument doc = QJsonDocument::fromJson(line, &jerr);
    if (jerr.error != QJsonParseError::NoError || !doc.isObject())
    {
        return;
    }

    const QJsonObject obj = doc.object();
    if (obj.contains(QStringLiteral("event")))
    {
        const QString ev = obj.value(QStringLiteral("event")).toString();
        if (ev == QStringLiteral("progress"))
        {
            emit progressReceived(
                static_cast<quint64>(jsonToInt64(obj.value(QStringLiteral("id")))),
                obj.value(QStringLiteral("stage")).toString(),
                obj.value(QStringLiteral("percent")).toInt(),
                static_cast<quint64>(jsonToInt64(obj.value(QStringLiteral("done")))),
                static_cast<quint64>(jsonToInt64(obj.value(QStringLiteral("total")))),
                obj.value(QStringLiteral("message")).toString());
        }
        else if (ev == QStringLiteral("log"))
        {
            const QString lvl = obj.value(QStringLiteral("level")).toString();
            const QString msg = obj.value(QStringLiteral("message")).toString();
            AppLog::instance().info(QStringLiteral("Sidecar"), msg);
            emit logReceived(lvl, msg);
        }
        return;
    }

    const quint64 id = static_cast<quint64>(jsonToInt64(obj.value(QStringLiteral("id"))));
    if (id == 0)
    {
        return;
    }
    const auto cb = m_pending.take(id);
    if (!cb)
    {
        return;
    }

    const bool ok = obj.value(QStringLiteral("ok")).toBool(false);
    const QJsonObject result = obj.value(QStringLiteral("result")).toObject();
    const QString error = obj.value(QStringLiteral("error")).toString();
    cb(ok, result, error);
}

void DapSidecarClient::failAllPending(const QString &reason)
{
    const auto pending = m_pending;
    m_pending.clear();
    for (auto it = pending.constBegin(); it != pending.constEnd(); ++it)
    {
        if (it.value())
        {
            it.value()(false, QJsonObject(), reason);
        }
    }
}

} // namespace CherryLink
