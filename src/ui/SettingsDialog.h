#pragma once

#include <QDialog>
#include <QString>

class QButtonGroup;
class QCheckBox;
class QLabel;
class QSlider;

// Appearance settings. Every change is applied immediately (live preview)
// through the signals; the dialog itself stores nothing.
class SettingsDialog final : public QDialog {
    Q_OBJECT

  public:
    SettingsDialog(const QString& theme, int opacity, bool blur, QWidget* parent = nullptr);

    [[nodiscard]] static QIcon themePreview(const QString& themeName);

  signals:
    void themeSelected(const QString& theme);
    void opacityChanged(int percent);
    void blurChanged(bool enabled);

  private:
    void updateBlurState();

    QButtonGroup* m_themeGroup = nullptr;
    QSlider* m_opacitySlider = nullptr;
    QLabel* m_opacityValue = nullptr;
    QCheckBox* m_blurCheck = nullptr;
    QLabel* m_blurHint = nullptr;
};
