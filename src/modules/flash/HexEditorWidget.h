#pragma once

#include <QAbstractScrollArea>
#include <QFont>
#include <cstdint>

namespace CherryLink
{
class HexDocument;

/**
 * @brief 高性能 32MB+ 虚拟滚动十六进制编辑器（行索引驱动滚动条 + 纯 QPainter 渲染 + 双栏编辑）
 */
class HexEditorWidget final : public QAbstractScrollArea
{
    Q_OBJECT

public:
    explicit HexEditorWidget(HexDocument *doc, QWidget *parent = nullptr);
    ~HexEditorWidget() override = default;

    void setReadOnly(bool readOnly);
    bool isReadOnly() const { return m_readOnly; }

    void setBaseAddress(uint64_t baseAddress);
    uint64_t baseAddress() const { return m_baseAddress; }

    void setFileDropEnabled(bool enabled);
    bool isFileDropEnabled() const { return m_fileDropEnabled; }

    void refreshFromDocument();
    void gotoOffset(uint32_t offset);
    void selectRange(uint32_t startOffset, uint32_t length);

    uint32_t cursorOffset() const { return m_cursorOffset; }
    bool hasSelection() const;
    bool selectionRange(uint32_t &startOut, uint32_t &endOut) const;

public slots:
    void copySelectionHex();
    void copySelectionAscii();
    void undoEdit();
    void redoEdit();

signals:
    void cursorChanged(uint32_t offset, uint8_t value, bool modified);
    void documentEdited();
    void gotoAddressRequested();
    void fillSelectionRequested(uint32_t startOffset, uint32_t endOffset);
    void fileDropped(const QString &filePath);

protected:
    bool event(QEvent *e) override;
    void paintEvent(QPaintEvent *event) override;
    void resizeEvent(QResizeEvent *event) override;
    void keyPressEvent(QKeyEvent *event) override;
    void mousePressEvent(QMouseEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;
    void mouseReleaseEvent(QMouseEvent *event) override;
    void contextMenuEvent(QContextMenuEvent *event) override;
    void dragEnterEvent(QDragEnterEvent *event) override;
    void dragMoveEvent(QDragMoveEvent *event) override;
    void dragLeaveEvent(QDragLeaveEvent *event) override;
    void dropEvent(QDropEvent *event) override;

private:
    enum class ActivePane
    {
        Hex = 0,
        Ascii
    };

    void updateLayoutMetrics();
    void updateScrollBars();
    void ensureCursorVisible();
    void emitCursorSignal();
    int totalRows() const;
    int visibleDataRows() const;
    bool hitTest(const QPoint &viewportPos, uint32_t &offsetOut, ActivePane &paneOut) const;
    void normalizedSelection(uint32_t &startOut, uint32_t &endOut) const;
    int hexByteX(int col) const;
    int asciiCharX(int col) const;

    HexDocument *m_doc = nullptr;
    bool m_readOnly = true;
    bool m_fileDropEnabled = false;
    bool m_dragHovering = false;
    uint64_t m_baseAddress = 0ULL;
    QFont m_font;
    int m_charW = 8;
    int m_rowH = 20;
    int m_ascent = 15;
    int m_headerH = 24;
    int m_leftPad = 12;
    int m_hexX = 96;
    int m_asciiX = 480;
    int m_totalPixelW = 640;

    uint32_t m_cursorOffset = 0;
    int m_nibblePos = 0; // 0: high nibble, 1: low nibble
    ActivePane m_activePane = ActivePane::Hex;

    bool m_selecting = false;
    bool m_hasSelAnchor = false;
    uint32_t m_selAnchor = 0;
    uint32_t m_selEnd = 0;
};

} // namespace CherryLink
