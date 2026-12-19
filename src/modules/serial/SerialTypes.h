#pragma once

#include <QByteArray>
#include <QMetaType>
#include <QSerialPort>
#include <QString>
#include <cstdint>

namespace CherryLink
{

enum class SerialDisplayMode
{
    PrintfMode = 0,
    Vt100Mode = 1,
    WaveformMode = 2
};

enum class SerialChecksumMode
{
    None = 0,
    Crc16ModbusLe,
    Crc16ModbusBe,
    Sum8,
    Xor8
};

enum class SerialEncoding
{
    Utf8 = 0,
    Gbk,
    Ascii,
    Hex
};

enum class SerialLineEnding
{
    None = 0,
    Lf,
    CrLf,
    Cr
};

struct SerialSettings
{
    QString portName;
    qint32 baudRate = 115200;
    QSerialPort::DataBits dataBits = QSerialPort::Data8;
    QSerialPort::Parity parity = QSerialPort::NoParity;
    QSerialPort::StopBits stopBits = QSerialPort::OneStop;
    bool dtr = false;
    bool rts = false;
};

struct SerialPortDescriptor
{
    QString portName;
    QString description;
    QString manufacturer;
    QString serialNumber;
    QString systemLocation;
    uint16_t vid = 0;
    uint16_t pid = 0;
    bool isCherryLink = false;
    bool matchesActiveDevice = false;
};

/**
 * @brief 解析十六进制字符串（支持空格、逗号、换行及 0x 前缀）
 */
inline QByteArray parseHexString(const QString &input, bool *ok, QString *errorOut = nullptr)
{
    if (ok)
    {
        *ok = false;
    }

    QString cleaned;
    cleaned.reserve(input.size());

    const QString trimmed = input.trimmed();
    for (int i = 0; i < trimmed.size(); ++i)
    {
        const QChar c = trimmed.at(i);
        if (c.isSpace() || c == QLatin1Char(',') || c == QLatin1Char(';'))
        {
            continue;
        }
        if (c == QLatin1Char('0') && i + 1 < trimmed.size() &&
            (trimmed.at(i + 1) == QLatin1Char('x') || trimmed.at(i + 1) == QLatin1Char('X')))
        {
            ++i;
            continue;
        }
        const ushort uc = c.unicode();
        const bool isHex = (uc >= '0' && uc <= '9') || (uc >= 'a' && uc <= 'f') ||
                           (uc >= 'A' && uc <= 'F');
        if (!isHex)
        {
            if (errorOut)
            {
                *errorOut = QStringLiteral("Invalid hex character '%1'").arg(c);
            }
            return {};
        }
        cleaned.append(c);
    }

    if (cleaned.isEmpty())
    {
        if (errorOut)
        {
            *errorOut = QStringLiteral("Hex input is empty");
        }
        return {};
    }

    if ((cleaned.size() % 2) != 0)
    {
        if (errorOut)
        {
            *errorOut = QStringLiteral("Hex input length must be even (nibbles incomplete)");
        }
        return {};
    }

    QByteArray out;
    out.reserve(cleaned.size() / 2);
    for (int i = 0; i < cleaned.size(); i += 2)
    {
        bool convOk = false;
        const int byteVal = cleaned.mid(i, 2).toInt(&convOk, 16);
        if (!convOk)
        {
            if (errorOut)
            {
                *errorOut = QStringLiteral("Failed to parse hex byte");
            }
            return {};
        }
        out.append(static_cast<char>(byteVal & 0xFF));
    }

    if (ok)
    {
        *ok = true;
    }
    return out;
}

} // namespace CherryLink

Q_DECLARE_METATYPE(CherryLink::SerialDisplayMode)
Q_DECLARE_METATYPE(CherryLink::SerialEncoding)
Q_DECLARE_METATYPE(CherryLink::SerialLineEnding)
Q_DECLARE_METATYPE(CherryLink::SerialSettings)
Q_DECLARE_METATYPE(CherryLink::SerialPortDescriptor)
