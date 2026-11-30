#include "SettingsDialog.h"

#include "platform/WindowEffects.h"
#include "themes/ThemeManager.h"

#include <QButtonGroup>
#include <QCheckBox>
#include <QDialogButtonBox>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QPainter>
#include <QPainterPath>
#include <QPushButton>
#include <QSlider>
#include <QToolButton>
#include <QVBoxLayout>

namespace {

QLabel* sectionTitle(const QString& text, QWidget* parent) {
    auto* label = new QLabel(text, parent);
    label->setObjectName(QStringLiteral("sectionTitle"));
    return label;
}

} // namespace

QIcon SettingsDialog::themePreview(const QString& themeName) {
    const std::optional<Theme> theme = ThemeManager::theme(themeName);
    if (!theme) {
        return {};
    }

    // A miniature window: sidebar, header line, a few "files" and an accent.
    const qreal ratio = 2.0;
    QPixmap pixmap(QSize(120, 72) * ratio);
    pixmap.setDevicePixelRatio(ratio);
    pixmap.fill(Qt::transparent);

    QPainter p(&pixmap);
    p.setRenderHint(QPainter::Antialiasing, true);
    const QRectF frame(0.5, 0.5, 119, 71);

    QPainterPath clip;
    clip.addRoundedRect(frame, 7, 7);
    p.setClipPath(clip);
    p.fillRect(frame, theme->base);
    p.fillRect(QRectF(0, 0, 34, 72), theme->sidebar);
    p.fillRect(QRectF(34, 16, 86, 1), theme->border);

    QColor faint = theme->text;
    faint.setAlpha(qRound(255.0 * (0.22)));
    p.setPen(Qt::NoPen);
    for (int row = 0; row < 4; ++row) {
        p.setBrush(row == 1 ? theme->accent : faint);
        p.drawRoundedRect(QRectF(6, 8 + row * 10, row == 1 ? 22 : 18, 4), 2, 2);
    }
    p.setBrush(faint);
    p.drawRoundedRect(QRectF(42, 6, 52, 5), 2.5, 2.5);
    for (int column = 0; column < 4; ++column) {
        const qreal x = 42 + column * 19;
        QColor tile = column == 1 ? theme->accent : theme->text;
        tile.setAlpha(qRound(255.0 * (column == 1 ? 0.9 : 0.30)));
        p.setBrush(tile);
        p.drawRoundedRect(QRectF(x, 26, 13, 11), 2.5, 2.5);
        p.setBrush(faint);
        p.drawRoundedRect(QRectF(x, 41, 13, 3), 1.5, 1.5);
        p.drawRoundedRect(QRectF(x, 52, 13, 11), 2.5, 2.5);
    }

    p.setClipping(false);
    p.setBrush(Qt::NoBrush);
    QColor outline = theme->dark ? QColor(255, 255, 255, 40) : QColor(0, 0, 0, 40);
    p.setPen(QPen(outline, 1));
    p.drawRoundedRect(frame, 7, 7);
    p.end();

    return QIcon(pixmap);
}

SettingsDialog::SettingsDialog(const QString& theme, int opacity, bool blur, QWidget* parent)
    : QDialog(parent) {
    setObjectName(QStringLiteral("settingsDialog"));
    setWindowTitle(QStringLiteral("Appearance"));
    setModal(true);

    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(20, 18, 20, 16);
    layout->setSpacing(10);

    // Themes ------------------------------------------------------------------
    layout->addWidget(sectionTitle(QStringLiteral("Theme"), this));

    auto* grid = new QGridLayout;
    grid->setSpacing(6);
    m_themeGroup = new QButtonGroup(this);
    m_themeGroup->setExclusive(true);

    const QStringList themes = ThemeManager::availableThemes();
    for (qsizetype index = 0; index < themes.size(); ++index) {
        const QString& name = themes.at(index);
        auto* card = new QToolButton(this);
        card->setObjectName(QStringLiteral("themeCard"));
        card->setProperty("themeName", name);
        card->setCheckable(true);
        card->setChecked(name == theme);
        card->setToolButtonStyle(Qt::ToolButtonTextUnderIcon);
        card->setIcon(themePreview(name));
        card->setIconSize(QSize(120, 72));
        card->setText(name);
        card->setAccessibleName(QStringLiteral("%1 theme").arg(name));
        m_themeGroup->addButton(card);
        grid->addWidget(card, static_cast<int>(index / 4), static_cast<int>(index % 4));
    }
    layout->addLayout(grid);

    connect(m_themeGroup, &QButtonGroup::buttonClicked, this, [this](QAbstractButton* button) {
        emit themeSelected(button->property("themeName").toString());
    });

    // Transparency --------------------------------------------------------------
    layout->addSpacing(8);
    layout->addWidget(sectionTitle(QStringLiteral("Window"), this));

    auto* opacityRow = new QHBoxLayout;
    opacityRow->addWidget(new QLabel(QStringLiteral("Opacity"), this));
    m_opacitySlider = new QSlider(Qt::Horizontal, this);
    m_opacitySlider->setObjectName(QStringLiteral("opacitySlider"));
    m_opacitySlider->setRange(30, 100);
    m_opacitySlider->setSingleStep(5);
    m_opacitySlider->setPageStep(10);
    m_opacitySlider->setValue(opacity);
    m_opacitySlider->setMinimumWidth(260);
    opacityRow->addWidget(m_opacitySlider, 1);
    m_opacityValue = new QLabel(this);
    m_opacityValue->setMinimumWidth(44);
    m_opacityValue->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
    opacityRow->addWidget(m_opacityValue);
    layout->addLayout(opacityRow);

    m_blurCheck = new QCheckBox(QStringLiteral("Blur what is behind the window"), this);
    m_blurCheck->setObjectName(QStringLiteral("blurCheck"));
    m_blurCheck->setChecked(blur);
    layout->addWidget(m_blurCheck);

    m_blurHint = new QLabel(this);
    m_blurHint->setObjectName(QStringLiteral("hint"));
    m_blurHint->setWordWrap(true);
    layout->addWidget(m_blurHint);

    const auto showOpacity = [this](int value) {
        m_opacityValue->setText(QStringLiteral("%1%").arg(value));
    };
    showOpacity(opacity);

    connect(m_opacitySlider, &QSlider::valueChanged, this, [this, showOpacity](int value) {
        showOpacity(value);
        updateBlurState();
        emit opacityChanged(value);
    });
    connect(m_blurCheck, &QCheckBox::toggled, this, &SettingsDialog::blurChanged);

    updateBlurState();

    // Buttons -------------------------------------------------------------------
    layout->addSpacing(6);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Close, this);
    if (QPushButton* close = buttons->button(QDialogButtonBox::Close)) {
        close->setDefault(true);
        close->setIcon(QIcon()); // no platform icon on the button
    }
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::accept);
    layout->addWidget(buttons);
}

void SettingsDialog::updateBlurState() {
    const bool supported = WindowEffects::blurSupported();
    const bool translucent = m_opacitySlider->value() < 100;

    m_blurCheck->setEnabled(supported && translucent);

    if (!supported) {
        m_blurHint->setText(
            WindowEffects::blurCompiledIn()
                ? QStringLiteral(
                      "Your desktop does not offer blur to applications. On Hyprland, "
                      "Wayfire, SwayFX or picom, enable blur in the compositor's settings.")
                : QStringLiteral("This build has no KDE blur support. On Hyprland, Wayfire, SwayFX "
                                 "or picom, enable blur in the compositor's settings."));
        m_blurHint->show();
    } else if (!translucent) {
        m_blurHint->setText(QStringLiteral("Lower the opacity to see the blur."));
        m_blurHint->show();
    } else {
        m_blurHint->hide();
    }
}
