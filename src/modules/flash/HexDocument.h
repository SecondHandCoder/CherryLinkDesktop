#pragma once

#include <QByteArray>
#include <QHash>
#include <QString>
#include <QVector>
#include <cstdint>
#include <optional>

namespace CherryLink
{

/**
 * @brief 32MB+ 十六进制缓冲区文档（支持稀疏修改追踪、Undo/Redo、BIN/Intel HEX 导入导出与高速搜索）
 */
class HexDocument final
{
public:
    struct EditOp
    {
        uint32_t offset = 0;
        uint8_t oldVal = 0xFFU;
        uint8_t newVal = 0xFFU;
    };

    HexDocument() = default;

    void resizeAndFill(uint32_t size, uint8_t fillByte = 0xFFU);
    void setData(const QByteArray &data);
    void fillAll(uint8_t fillByte = 0xFFU);

    uint32_t size() const { return static_cast<uint32_t>(m_data.size()); }
    bool isEmpty() const { return m_data.isEmpty(); }
    const QByteArray &bytes() const { return m_data; }

    uint8_t byteAt(uint32_t offset) const;
    bool setByte(uint32_t offset, uint8_t value);
    uint32_t fillRange(uint32_t startOffset, uint32_t length, uint8_t value);

    bool isModified(uint32_t offset) const { return m_originalBytes.contains(offset); }
    int modifiedCount() const { return m_originalBytes.size(); }
    void revertAllModifications();
    void clearModified();

    bool canUndo() const { return !m_undoStack.isEmpty(); }
    bool canRedo() const { return !m_redoStack.isEmpty(); }
    std::optional<uint32_t> undo();
    std::optional<uint32_t> redo();

    bool loadFromFile(const QString &filePath, uint32_t padToSize = 0,
                      QString *errorOut = nullptr, uint32_t *baseAddressOut = nullptr);
    bool saveToFile(const QString &filePath, QString *errorOut = nullptr,
                    uint32_t baseAddress = 0U) const;

    std::optional<uint32_t> findBytes(const QByteArray &pattern, uint32_t startOffset = 0) const;
    std::optional<uint32_t> findAscii(const QString &text, uint32_t startOffset = 0,
                                      bool caseSensitive = false) const;

    uint32_t calcCrc32() const;

private:
    void updateDirtyState(uint32_t offset, uint8_t oldVal, uint8_t newVal);

    QByteArray m_data;
    QHash<uint32_t, uint8_t> m_originalBytes;
    QVector<EditOp> m_undoStack;
    QVector<EditOp> m_redoStack;
};

} // namespace CherryLink
