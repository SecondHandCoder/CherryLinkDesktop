#include "core/AppLog.h"

#include <QDir>
#include <QFile>
#include <QMutexLocker>
#include <QStandardPaths>

namespace CherryLink
{
namespace
{
const char *levelTag(LogLevel level)
{
    switch (level)
    {
    case LogLevel::Debug:
        return "DEBUG";
    case LogLevel::Info:
        return "INFO";
    case LogLevel::Warning:
        return "WARN";
    case LogLevel::Error:
        return "ERROR";
    default:
        return "INFO";
    }
}

void writeLogLineLocked(const LogEntry &entry, bool &initialized)
{
    const QString baseDir = QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation);
    if (baseDir.isEmpty())
    {
        return;
    }
    QDir dir(baseDir);
    if (!dir.exists() && !dir.mkpath(QStringLiteral(".")))
    {
        return;
    }

    QFile file(dir.filePath(QStringLiteral("cherrylink.log")));
    const QIODevice::OpenMode mode =
        initialized ? (QIODevice::WriteOnly | QIODevice::Append | QIODevice::Text)
                    : (QIODevice::WriteOnly | QIODevice::Truncate | QIODevice::Text);
    if (!file.open(mode))
    {
        return;
    }
    initialized = true;

    const QString line = QStringLiteral("[%1] [%2] [%3] %4\n")
                             .arg(entry.timestamp.toString(QStringLiteral("yyyy-MM-dd hh:mm:ss.zzz")),
                                  QString::fromLatin1(levelTag(entry.level)),
                                  entry.category,
                                  entry.message);
    file.write(line.toUtf8());
}
} // namespace

AppLog &AppLog::instance()
{
    static AppLog inst;
    return inst;
}

AppLog::AppLog(QObject *parent)
    : QObject(parent)
{
    qRegisterMetaType<LogLevel>("CherryLink::LogLevel");
    qRegisterMetaType<LogEntry>("CherryLink::LogEntry");
}

void AppLog::append(LogLevel level, const QString &category, const QString &message)
{
    LogEntry entry;
    entry.timestamp = QDateTime::currentDateTime();
    entry.level = level;
    entry.category = category;
    entry.message = message;

    {
        QMutexLocker locker(&m_mutex);
        if (m_entries.size() >= kMaxEntries)
        {
            m_entries.removeFirst();
        }
        m_entries.append(entry);

        static bool s_logFileInitialized = false;
        writeLogLineLocked(entry, s_logFileInitialized);
    }

    emit entryAppended(entry);
}

void AppLog::debug(const QString &category, const QString &message)
{
    append(LogLevel::Debug, category, message);
}

void AppLog::info(const QString &category, const QString &message)
{
    append(LogLevel::Info, category, message);
}

void AppLog::warning(const QString &category, const QString &message)
{
    append(LogLevel::Warning, category, message);
}

void AppLog::error(const QString &category, const QString &message)
{
    append(LogLevel::Error, category, message);
}

QVector<LogEntry> AppLog::recentEntries() const
{
    QMutexLocker locker(&m_mutex);
    return m_entries;
}

void AppLog::clear()
{
    QMutexLocker locker(&m_mutex);
    m_entries.clear();
}

} // namespace CherryLink
