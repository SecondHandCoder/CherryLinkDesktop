#pragma once

#include <QWidget>

namespace CherryLink
{

/**
 * @brief 现代扁平圆角状态徽章（带彩色状态圆点与文字，自绘跟随主题）
 */
class StatusBadge final : public QWidget
{
    Q_OBJECT

public:
    enum class Tone
    {
        Neutral = 0,
        Success,
        Accent,
        Warning,
        Danger
    };

    explicit StatusBadge(QWidget *parent = nullptr);

    void setStatus(Tone tone, const QString &text);
    Tone tone() const { return m_tone; }
    QString text() const { return m_text; }

    QSize sizeHint() const override;
    QSize minimumSizeHint() const override;

protected:
    void paintEvent(QPaintEvent *event) override;

private:
    Tone m_tone = Tone::Neutral;
    QString m_text;
};

} // namespace CherryLink
