#pragma once

#include <QByteArray>
#include <QString>
#include <QVector>
#include <cstdint>

namespace CherryLink
{

/**
 * @brief DAP 多固件合并与多格式段解析核心（纯 Qt Core，支持 BIN / Intel HEX / SREC）
 */
class DapFirmwareMerger final
{
public:
    struct FirmwareSegment
    {
        uint64_t address = 0;
        QByteArray data;
        QString sourceLabel;
    };

    struct OverlapConflict
    {
        QString fileA;
        QString fileB;
        uint64_t overlapStart = 0;
        uint64_t overlapEnd = 0;
    };

    static bool isElfPath(const QString &filePath);
    static bool parseAddressOrLength(const QString &text, uint64_t &valueOut);

    static bool parseFirmwareFileSegments(const QString &filePath,
                                          uint64_t binBaseAddress,
                                          QString &formatOut,
                                          QVector<FirmwareSegment> &segmentsOut,
                                          QString *errorOut = nullptr);

    static QVector<OverlapConflict> detectOverlaps(const QVector<FirmwareSegment> &segments);

    static bool writeMergedSrec(const QVector<FirmwareSegment> &segments,
                                const QString &outputPath,
                                QString *errorOut = nullptr);

    static bool writeMergedIntelHex(const QVector<FirmwareSegment> &segments,
                                    const QString &outputPath,
                                    QString *errorOut = nullptr);
};

} // namespace CherryLink
