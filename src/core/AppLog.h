#pragma once

#include <QDateTime>
#include <QMutex>
#include <QObject>
#include <QString>
#include <QVector>

namespace CherryLink
{

enum class LogLevel
{
    Debug = 0,
    Info,
    Warning,
    Error
};

struct LogEntry
{
    QDateTime timestamp;
    LogLevel level = LogLevel::Info;
    QString category;
    QString message;
};

/**
 * @brief 线程安全的全局应用日志枢纽
 */
class AppLog final : public QObject
{
    Q_OBJECT

public:
    static AppLog &instance();

    void append(LogLevel level, const QString &category, const QString &message);
    void debug(const QString &category, const QString &message);
    void info(const QString &category, const QString &message);
    void warning(const QString &category, const QString &message);
    void error(const QString &category, const QString &message);

    QVector<LogEntry> recentEntries() const;
    void clear();

signals:
    void entryAppended(const CherryLink::LogEntry &entry);

private:
    explicit AppLog(QObject *parent = nullptr);
    ~AppLog() override = default;

    Q_DISABLE_COPY_MOVE(AppLog)

    static constexpr int kMaxEntries = 1000;
    mutable QMutex m_mutex;
    QVector<LogEntry> m_entries;
};

} // namespace CherryLink

Q_DECLARE_METATYPE(CherryLink::LogEntry)
