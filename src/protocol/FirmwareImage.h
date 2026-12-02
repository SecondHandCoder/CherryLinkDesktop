#pragma once

#include <QByteArray>
#include <QString>
#include <cstddef>
#include <cstdint>

namespace CherryLink
{

/**
 * @brief 已解析校验的 CherryLink App 升级镜像（仅包含 0x08002000+ 区，已按 256B 页补齐 0xFF）
 */
struct FirmwareImage
{
    QByteArray rawAppBytes;    // 剥离/提取后的原始 App 字节（<= 120 KB）
    QByteArray paddedAppBytes; // 按 256B 页向上补齐 0xFF 后的烧写镜像
    uint32_t totalPages = 0;
    uint32_t hardwareCrc32 = 0;
    bool extractedFromMergedBootApp = false;
    QString sourceFormat; // "BIN" / "HEX"

    bool isValid() const { return !paddedAppBytes.isEmpty() && totalPages > 0; }

    static bool loadFromFile(const QString &filePath, FirmwareImage &out, QString *errorOut = nullptr);
    static bool loadFromBytes(const QByteArray &raw,
                              const QString &fileNameHint,
                              FirmwareImage &out,
                              QString *errorOut = nullptr);

    /**
     * @brief CH32F205 / STM32F1 硬件 CRC-32/MPEG-2（按 32-bit LE word 输入，无最终异或）
     */
    static uint32_t calcCh32HardwareCrc32(const uint8_t *data, size_t byteLen);

    /**
     * @brief 解析 vYYYYMMDD 版本标签为整数日期（非法返回 0）
     */
    static int parseVersionDate(const QString &tagOrVersion);
};

} // namespace CherryLink
