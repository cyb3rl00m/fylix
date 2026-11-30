#pragma once

#include <QColor>
#include <QObject>
#include <QString>
#include <QStringList>
#include <optional>

class QMenu;

struct Theme {
    QString name;
    bool dark = true;
    QColor base;    // file view and header background
    QColor sidebar; // sidebar column background
    QColor surface; // menus, dialogs, popups
    QColor text;
    QColor muted;  // secondary text, disabled icons
    QColor accent; // selection, focus, checked controls
    QColor border;

    // Text colour that stays readable on a solid accent background.
    [[nodiscard]] QColor onAccent() const;
};

// Owns the built-in themes and applies one application-wide: palette, Fusion
// style and one stylesheet. Widgets that paint themselves (the main window
// background, item delegates, icons) read colours from current() or from the
// application palette, so they follow theme changes without extra wiring.
class ThemeManager final : public QObject {
    Q_OBJECT

  public:
    static constexpr auto DefaultTheme = "Fylix Dark";

    [[nodiscard]] static ThemeManager& instance();

    [[nodiscard]] static QStringList availableThemes();
    [[nodiscard]] static std::optional<Theme> theme(const QString& name);
    [[nodiscard]] static const Theme& current();

    // Returns false (and changes nothing) for unknown names or when there is
    // no QApplication.
    [[nodiscard]] static bool apply(const QString& name);

    // Gives a popup menu rounded corners and the theme's surface colour.
    static void prepareMenu(QMenu* menu);

    // "rgba(r, g, b, a)" for stylesheets, with alpha in 0..1.
    [[nodiscard]] static QString rgba(const QColor& color, qreal alpha = 1.0);

  signals:
    void themeChanged();

  private:
    ThemeManager() = default;
    [[nodiscard]] static QString styleSheetFor(const Theme& theme);
};
