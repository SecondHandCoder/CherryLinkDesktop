#pragma once

#include "core/HardwareTypes.h"

#include <QObject>
#include <QTranslator>
#include <memory>

namespace CherryLink
{

/**
 * @brief 中英文运行时热切换管理器（支持加载 .qm 与内置兜底翻译表）
 */
class TranslationManager final : public QObject
{
    Q_OBJECT

public:
    static TranslationManager &instance();

    void applyInitialLanguage();
    Language currentLanguage() const { return m_language; }
    void setLanguage(Language language);
    void toggleLanguage();

signals:
    void languageChanged(CherryLink::Language language);

private:
    explicit TranslationManager(QObject *parent = nullptr);
    ~TranslationManager() override = default;

    Q_DISABLE_COPY_MOVE(TranslationManager)

    void installTranslator(Language language);

    Language m_language = Language::ZhCn;
    std::unique_ptr<QTranslator> m_translator;
    std::unique_ptr<QTranslator> m_fallbackTranslator;
};

} // namespace CherryLink
