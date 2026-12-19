#pragma once

#include "modules/serial/SerialTypes.h"

#include <QByteArray>
#include <QString>
#include <QVector>
#include <cstddef>
#include <cstdint>

namespace CherryLink
{

enum class WaveformProtocol
{
    FireWater = 0,
    JustFloat = 1
};

uint16_t calcCrc16Modbus(const uint8_t *data, size_t len);
QByteArray appendSerialChecksum(const QByteArray &payload, SerialChecksumMode mode);

uint16_t calcCrc16Xmodem(const uint8_t *data, size_t len);
QByteArray buildXmodemPacket(uint8_t seq, const QByteArray &payload, bool use1K, bool useCrc);
QByteArray buildYmodemHeaderPacket(const QString &fileName, quint64 fileSize);

/**
 * @brief 串口实时波形流解析器（兼容 VOFA+ FireWater 文本与 JustFloat 二进制帧）
 */
class WaveformStreamParser final
{
public:
    static constexpr int kMaxChannels = 12;

    void setProtocol(WaveformProtocol proto);
    WaveformProtocol protocol() const { return m_protocol; }
    void clear();

    QVector<QVector<double>> feed(const QByteArray &chunk);

private:
    WaveformProtocol m_protocol = WaveformProtocol::FireWater;
    QByteArray m_rxBuffer;
};

} // namespace CherryLink
