#include "core/AppLog.h"

#include <QMutexLocker>

namespace CherryLink
{

AppLog &AppLog::instance()
{
    static AppLog inst;
    return inst;
}

AppLog::AppLog(QObject *parent)
    : QObject(parent)
{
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
