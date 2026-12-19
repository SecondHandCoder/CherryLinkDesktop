#include "modules/serial/SerialProtocolHelpers.h"

#include <QRegularExpression>
#include <cmath>
#include <cstring>

namespace CherryLink
{
namespace
{
constexpr int kMaxStreamBufferBytes = 4096;
} // namespace

uint16_t calcCrc16Modbus(const uint8_t *data, size_t len)
{
    if (!data || len == 0U)
    {
        return 0xFFFFU;
    }
    uint16_t crc = 0xFFFFU;
    for (size_t i = 0; i < len; ++i)
    {
        crc ^= static_cast<uint16_t>(data[i]);
        for (int b = 0; b < 8; ++b)
        {
            crc = (crc & 0x0001U) ? static_cast<uint16_t>((crc >> 1) ^ 0xA001U)
                                  : static_cast<uint16_t>(crc >> 1);
        }
    }
    return crc;
}

QByteArray appendSerialChecksum(const QByteArray &payload, SerialChecksumMode mode)
{
    if (mode == SerialChecksumMode::None || payload.isEmpty())
    {
        return payload;
    }
    QByteArray out = payload;
    const auto *ptr = reinterpret_cast<const uint8_t *>(payload.constData());
    const size_t n = static_cast<size_t>(payload.size());

    switch (mode)
    {
    case SerialChecksumMode::Crc16ModbusLe:
    {
        const uint16_t crc = calcCrc16Modbus(ptr, n);
        out.append(static_cast<char>(crc & 0xFFU));
        out.append(static_cast<char>((crc >> 8) & 0xFFU));
        break;
    }
    case SerialChecksumMode::Crc16ModbusBe:
    {
        const uint16_t crc = calcCrc16Modbus(ptr, n);
        out.append(static_cast<char>((crc >> 8) & 0xFFU));
        out.append(static_cast<char>(crc & 0xFFU));
        break;
    }
    case SerialChecksumMode::Sum8:
    {
        uint8_t sum = 0U;
        for (size_t i = 0; i < n; ++i)
        {
            sum = static_cast<uint8_t>(sum + ptr[i]);
        }
        out.append(static_cast<char>(sum));
        break;
    }
    case SerialChecksumMode::Xor8:
    {
        uint8_t x = 0U;
        for (size_t i = 0; i < n; ++i)
        {
            x ^= ptr[i];
        }
        out.append(static_cast<char>(x));
        break;
    }
    case SerialChecksumMode::None:
    default:
        break;
    }
    return out;
}

uint16_t calcCrc16Xmodem(const uint8_t *data, size_t len)
{
    if (!data || len == 0U)
    {
        return 0U;
    }
    uint16_t crc = 0x0000U;
    for (size_t i = 0; i < len; ++i)
    {
        crc ^= static_cast<uint16_t>(data[i]) << 8;
        for (int b = 0; b < 8; ++b)
        {
            crc = (crc & 0x8000U) ? static_cast<uint16_t>((crc << 1) ^ 0x1021U)
                                  : static_cast<uint16_t>(crc << 1);
        }
    }
    return crc;
}

QByteArray buildXmodemPacket(uint8_t seq, const QByteArray &payload, bool use1K, bool useCrc)
{
    const int dataSize = use1K ? 1024 : 128;
    const uint8_t hdr = use1K ? 0x02U : 0x01U;

    QByteArray block(dataSize, static_cast<char>(0x1A));
    const int copyLen = qMin(dataSize, payload.size());
    if (copyLen > 0)
    {
        std::memcpy(block.data(), payload.constData(), static_cast<size_t>(copyLen));
    }

    QByteArray pkt;
    pkt.reserve(3 + dataSize + (useCrc ? 2 : 1));
    pkt.append(static_cast<char>(hdr));
    pkt.append(static_cast<char>(seq));
    pkt.append(static_cast<char>(static_cast<uint8_t>(~seq)));
    pkt.append(block);

    if (useCrc)
    {
        const uint16_t crc = calcCrc16Xmodem(
            reinterpret_cast<const uint8_t *>(block.constData()), static_cast<size_t>(dataSize));
        pkt.append(static_cast<char>((crc >> 8) & 0xFFU));
        pkt.append(static_cast<char>(crc & 0xFFU));
    }
    else
    {
        uint8_t sum = 0U;
        const auto *p = reinterpret_cast<const uint8_t *>(block.constData());
        for (int i = 0; i < dataSize; ++i)
        {
            sum = static_cast<uint8_t>(sum + p[i]);
        }
        pkt.append(static_cast<char>(sum));
    }
    return pkt;
}

QByteArray buildYmodemHeaderPacket(const QString &fileName, quint64 fileSize)
{
    QByteArray block(128, '\0');
    if (!fileName.isEmpty())
    {
        QByteArray meta = fileName.toUtf8();
        meta.append('\0');
        meta.append(QByteArray::number(fileSize));
        meta.append('\0');
        const int copyLen = qMin(128, meta.size());
        std::memcpy(block.data(), meta.constData(), static_cast<size_t>(copyLen));
    }

    QByteArray pkt;
    pkt.reserve(3 + 128 + 2);
    pkt.append(static_cast<char>(0x01U));
    pkt.append(static_cast<char>(0x00U));
    pkt.append(static_cast<char>(0xFFU));
    pkt.append(block);
    const uint16_t crc =
        calcCrc16Xmodem(reinterpret_cast<const uint8_t *>(block.constData()), 128U);
    pkt.append(static_cast<char>((crc >> 8) & 0xFFU));
    pkt.append(static_cast<char>(crc & 0xFFU));
    return pkt;
}

void WaveformStreamParser::setProtocol(WaveformProtocol proto)
{
    if (m_protocol != proto)
    {
        m_protocol = proto;
        m_rxBuffer.clear();
    }
}

void WaveformStreamParser::clear()
{
    m_rxBuffer.clear();
}

QVector<QVector<double>> WaveformStreamParser::feed(const QByteArray &chunk)
{
    QVector<QVector<double>> rows;
    if (chunk.isEmpty())
    {
        return rows;
    }

    m_rxBuffer.append(chunk);
    if (m_rxBuffer.size() > kMaxStreamBufferBytes)
    {
        m_rxBuffer = m_rxBuffer.right(kMaxStreamBufferBytes);
    }

    if (m_protocol == WaveformProtocol::FireWater)
    {
        static const QRegularExpression kSepRe(QStringLiteral("[,\\s]+"));
        while (true)
        {
            const int nlIdx = m_rxBuffer.indexOf('\n');
            if (nlIdx < 0)
            {
                break;
            }
            QString line = QString::fromUtf8(m_rxBuffer.left(nlIdx)).trimmed();
            m_rxBuffer.remove(0, nlIdx + 1);
            if (line.isEmpty())
            {
                continue;
            }
            const int colonIdx = line.lastIndexOf(QLatin1Char(':'));
            if (colonIdx >= 0)
            {
                line = line.mid(colonIdx + 1).trimmed();
            }
            const QStringList parts = line.split(kSepRe, Qt::SkipEmptyParts);
            QVector<double> vals;
            vals.reserve(qMin(kMaxChannels, parts.size()));
            for (const QString &tok : parts)
            {
                bool ok = false;
                const double v = tok.toDouble(&ok);
                if (ok && std::isfinite(v))
                {
                    vals.push_back(v);
                    if (vals.size() >= kMaxChannels)
                    {
                        break;
                    }
                }
            }
            if (!vals.isEmpty())
            {
                rows.push_back(std::move(vals));
            }
        }
    }
    else
    {
        static const QByteArray kTail = QByteArray::fromHex("0000807F");
        while (true)
        {
            const int tailIdx = m_rxBuffer.indexOf(kTail);
            if (tailIdx < 0)
            {
                break;
            }
            const int usable = qMin(tailIdx - (tailIdx % 4), kMaxChannels * 4);
            const int startOff = tailIdx - usable;
            if (usable >= 4)
            {
                const int chCount = usable / 4;
                QVector<double> vals;
                vals.reserve(chCount);
                bool allFinite = true;
                for (int c = 0; c < chCount; ++c)
                {
                    float f = 0.0f;
                    std::memcpy(&f, m_rxBuffer.constData() + startOff + c * 4, 4);
                    const double d = static_cast<double>(f);
                    if (!std::isfinite(d))
                    {
                        allFinite = false;
                        break;
                    }
                    vals.push_back(d);
                }
                if (allFinite && !vals.isEmpty())
                {
                    rows.push_back(std::move(vals));
                }
            }
            m_rxBuffer.remove(0, tailIdx + 4);
        }
    }

    return rows;
}

} // namespace CherryLink
