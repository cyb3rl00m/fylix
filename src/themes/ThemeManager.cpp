#include "ThemeManager.h"

#include <QApplication>
#include <QMenu>
#include <QPalette>
#include <QStyle>
#include <QStyleFactory>

namespace {

Theme make(const char* name,
           bool dark,
           const char* base,
           const char* sidebar,
           const char* surface,
           const char* text,
           const char* muted,
           const char* accent,
           const char* border) {
    return Theme{QString::fromUtf8(name),
                 dark,
                 QColor(QLatin1String(base)),
                 QColor(QLatin1String(sidebar)),
                 QColor(QLatin1String(surface)),
                 QColor(QLatin1String(text)),
                 QColor(QLatin1String(muted)),
                 QColor(QLatin1String(accent)),
                 QColor(QLatin1String(border))};
}

const QList<Theme>& builtInThemes() {
    // clang-format off
    static const QList<Theme> themes = {
        //    name                dark   base       sidebar    surface    text       muted      accent     border
        make("Fylix Dark",        true,  "#17191E", "#111317", "#202329", "#E6E8EC", "#8B919C", "#6E9BFF", "#262A31"),
        make("Fylix Light",       false, "#FBFBFC", "#F1F2F5", "#FFFFFF", "#1F2328", "#6B7280", "#3B6FE0", "#E3E5EA"),
        make("Midnight",          true,  "#000000", "#0A0A0C", "#141418", "#EDEDED", "#7D7D86", "#8AB4FF", "#1C1C21"),
        make("Graphite",          true,  "#1E1E1E", "#181818", "#2A2A2A", "#E4E4E4", "#999999", "#C2C7D0", "#2E2E2E"),
        make("Nord",              true,  "#2E3440", "#292E39", "#3B4252", "#ECEFF4", "#9AA3B5", "#88C0D0", "#3B4252"),
        make("Dracula",           true,  "#282A36", "#21222C", "#343746", "#F8F8F2", "#8C93B8", "#BD93F9", "#343746"),
        make("Catppuccin Mocha",  true,  "#1E1E2E", "#181825", "#313244", "#CDD6F4", "#9399B2", "#CBA6F7", "#313244"),
        make("Catppuccin Latte",  false, "#EFF1F5", "#E6E9EF", "#FBFBFD", "#4C4F69", "#7C7F93", "#8839EF", "#CCD0DA"),
        make("Gruvbox",           true,  "#282828", "#1D2021", "#3C3836", "#EBDBB2", "#A89984", "#FABD2F", "#3C3836"),
        make("Tokyo Night",       true,  "#1A1B26", "#16161E", "#24283B", "#C0CAF5", "#787C99", "#7DCFFF", "#292E42"),
        make("Rosé Pine",         true,  "#191724", "#14121F", "#26233A", "#E0DEF4", "#908CAA", "#EBBCBA", "#26233A"),
        make("Everforest",        true,  "#2D353B", "#272E33", "#3D484D", "#D3C6AA", "#9DA9A0", "#A7C080", "#3D484D"),
    };
    // clang-format on
    return themes;
}

Theme& currentTheme() {
    static Theme theme = builtInThemes().constFirst();
    return theme;
}

} // namespace

QColor Theme::onAccent() const {
    // Relative luminance decides between near-black and white text.
    const qreal luminance =
        0.2126 * accent.redF() + 0.7152 * accent.greenF() + 0.0722 * accent.blueF();
    return luminance > 0.55 ? QColor(QStringLiteral("#14161A")) : QColor(Qt::white);
}

ThemeManager& ThemeManager::instance() {
    static ThemeManager manager;
    return manager;
}

QStringList ThemeManager::availableThemes() {
    QStringList names;
    for (const Theme& theme : builtInThemes()) {
        names.append(theme.name);
    }
    return names;
}

std::optional<Theme> ThemeManager::theme(const QString& name) {
    for (const Theme& theme : builtInThemes()) {
        if (theme.name == name) {
            return theme;
        }
    }
    return std::nullopt;
}

const Theme& ThemeManager::current() {
    return currentTheme();
}

QString ThemeManager::rgba(const QColor& color, qreal alpha) {
    return QStringLiteral("rgba(%1, %2, %3, %4)")
        .arg(color.red())
        .arg(color.green())
        .arg(color.blue())
        .arg(QString::number(qBound(0.0, alpha * color.alphaF(), 1.0), 'f', 3));
}

void ThemeManager::prepareMenu(QMenu* menu) {
    if (menu == nullptr) {
        return;
    }
    // A frameless, translucent popup lets the stylesheet's rounded corners show.
    menu->setWindowFlag(Qt::FramelessWindowHint, true);
    menu->setWindowFlag(Qt::NoDropShadowWindowHint, true);
    menu->setAttribute(Qt::WA_TranslucentBackground, true);
}

bool ThemeManager::apply(const QString& name) {
    const std::optional<Theme> found = theme(name);
    auto* application = qobject_cast<QApplication*>(QCoreApplication::instance());
    if (!found || application == nullptr) {
        return false;
    }

    const Theme& t = *found;
    currentTheme() = t;

    if (application->style()->name().compare(QStringLiteral("fusion"), Qt::CaseInsensitive) != 0) {
        QApplication::setStyle(QStyleFactory::create(QStringLiteral("Fusion")));
    }

    QPalette palette;
    const auto setAll = [&palette](QPalette::ColorRole role, const QColor& color) {
        palette.setColor(QPalette::Active, role, color);
        palette.setColor(QPalette::Inactive, role, color);
        palette.setColor(QPalette::Disabled, role, color);
    };

    setAll(QPalette::Window, t.base);
    setAll(QPalette::WindowText, t.text);
    setAll(QPalette::Base, t.surface);
    setAll(QPalette::AlternateBase, QColor(t.text.red(), t.text.green(), t.text.blue(), 8));
    setAll(QPalette::ToolTipBase, t.surface);
    setAll(QPalette::ToolTipText, t.text);
    setAll(QPalette::Text, t.text);
    setAll(QPalette::Button, t.surface);
    setAll(QPalette::ButtonText, t.text);
    setAll(QPalette::BrightText, t.onAccent());
    setAll(QPalette::Highlight, t.accent);
    setAll(QPalette::HighlightedText, t.onAccent());
    setAll(QPalette::Link, t.accent);
    setAll(QPalette::LinkVisited, t.accent);
    setAll(QPalette::PlaceholderText, t.muted);
    setAll(QPalette::Light, t.border.lighter(130));
    setAll(QPalette::Midlight, t.border);
    setAll(QPalette::Mid, t.border);
    setAll(QPalette::Dark, t.border.darker(130));
    setAll(QPalette::Shadow, QColor(0, 0, 0, 120));

    palette.setColor(QPalette::Disabled, QPalette::WindowText, t.muted);
    palette.setColor(QPalette::Disabled, QPalette::Text, t.muted);
    palette.setColor(QPalette::Disabled, QPalette::ButtonText, t.muted);

    QApplication::setPalette(palette);
    application->setStyleSheet(styleSheetFor(t));

    emit instance().themeChanged();
    return true;
}

QString ThemeManager::styleSheetFor(const Theme& t) {
    // Item views, the sidebar and the window background are painted in code
    // (delegates and MainWindow::paintEvent); the stylesheet only covers
    // chrome. Placeholders are replaced below.
    QString css = QStringLiteral(R"(
* { outline: 0; }

QToolTip {
    color: @text; background-color: @surface; border: 1px solid @border;
    border-radius: 6px; padding: 4px 8px;
}

#centralWidget, #contentPanel, #sidebarPanel, QStackedWidget, QSplitter { background: transparent; }

QSplitter::handle { background-color: @border; }

#headerBar { background: transparent; border-bottom: 1px solid @border; }
#sidebarHeader { background: transparent; }
#appTitle { color: @text; font-weight: 600; }

QToolButton {
    color: @text; background: transparent; border: none;
    border-radius: 8px; padding: 6px;
}
QToolButton:hover { background-color: @hover; }
QToolButton:pressed { background-color: @pressed; }
QToolButton:checked { background-color: @accentSoft; }
QToolButton:disabled { background: transparent; }
QToolButton::menu-indicator { image: none; width: 0; }

#segmented { background-color: @faint; border-radius: 9px; }
#segmented QToolButton { border-radius: 7px; padding: 5px; }
#segmented QToolButton:checked { background-color: @accentSoft; }

#pathBar { background-color: @faint; border: 1px solid transparent; border-radius: 9px; }
#pathBar[editing="true"] { border: 1px solid @accent; background-color: @field; }
#pathBar QToolButton#crumb { color: @muted; padding: 3px 7px; border-radius: 6px; }
#pathBar QToolButton#crumb:hover { color: @text; background-color: @hover; }
#pathBar QToolButton#currentCrumb { color: @text; padding: 3px 7px; border-radius: 6px; font-weight: 600; }
#pathBar QToolButton#crumbSeparator { padding: 0; }
#pathBar QLineEdit {
    background: transparent; border: none; padding: 0 8px; color: @text;
    selection-background-color: @accentStrong;
}

QLineEdit {
    color: @text; background-color: @field; border: 1px solid @border;
    border-radius: 8px; padding: 6px 9px; selection-background-color: @accentStrong;
}
QLineEdit:focus { border: 1px solid @accent; }

QTabWidget::pane { border: none; background: transparent; }
QTabWidget::tab-bar { left: 8px; }
QTabBar { background: transparent; }
QTabBar::tab {
    color: @muted; background: transparent; border: none;
    border-radius: 8px; padding: 5px 6px 5px 12px; margin: 6px 2px 2px 0;
    min-width: 72px;
}
QTabBar::tab:hover { color: @text; background-color: @faint; }
QTabBar::tab:selected { color: @text; background-color: @hover; }
QTabBar QToolButton#tabClose { padding: 2px; border-radius: 5px; }
QTabBar QToolButton#tabClose:hover { background-color: @pressed; }

QAbstractItemView { background: transparent; border: none; color: @text; }
QAbstractScrollArea::corner { background: transparent; }

QHeaderView { background: transparent; border: none; }
QHeaderView::section {
    color: @muted; background: transparent; border: none;
    border-bottom: 1px solid @border; padding: 6px 10px; font-weight: 500;
}
QHeaderView::section:hover { color: @text; }

QScrollBar:vertical { background: transparent; width: 10px; margin: 2px; }
QScrollBar:horizontal { background: transparent; height: 10px; margin: 2px; }
QScrollBar::handle:vertical { background-color: @scroll; border-radius: 3px; min-height: 32px; margin: 0 2px; }
QScrollBar::handle:horizontal { background-color: @scroll; border-radius: 3px; min-width: 32px; margin: 2px 0; }
QScrollBar::handle:hover { background-color: @scrollHover; }
QScrollBar::add-line, QScrollBar::sub-line { width: 0; height: 0; }
QScrollBar::add-page, QScrollBar::sub-page { background: transparent; }

#statusBar { background: transparent; border-top: 1px solid @border; }
#searchBar, #infoBar { background: transparent; border-bottom: 1px solid @border; }
#filterBar { background: transparent; border-top: 1px solid @border; }
#infoBar QLabel { color: @text; }
#paneIndicator { background-color: @accent; }
#tabPage::handle { background-color: @border; }
#splitButton { padding: 0 8px; }
#statusBar QLabel { color: @muted; padding: 0 12px; }

QMenu {
    color: @text; background-color: @surface; border: 1px solid @border;
    border-radius: 10px; padding: 5px;
}
QMenu::item { padding: 6px 28px 6px 10px; border-radius: 6px; background: transparent; }
QMenu::item:selected { background-color: @accentSoft; }
QMenu::item:disabled { color: @muted; }
QMenu::icon { padding-left: 8px; }
QMenu::separator { height: 1px; background-color: @border; margin: 5px 8px; }

QDialog, QMessageBox, QInputDialog { background-color: @surface; }
QDialogButtonBox { dialogbuttonbox-buttons-have-icons: 0; }
QDialog QLabel, QMessageBox QLabel { color: @text; background: transparent; }
QLabel#hint { color: @muted; }
QLabel#sectionTitle { color: @muted; font-weight: 600; }

QPushButton {
    color: @text; background-color: @hover; border: 1px solid @border;
    border-radius: 8px; padding: 6px 16px; min-width: 64px;
}
QPushButton:hover { background-color: @pressed; }
QPushButton:default { color: @onAccent; background-color: @accent; border: 1px solid @accent; }
QPushButton:default:hover { background-color: @accentHover; }

QComboBox {
    color: @text; background-color: @field; border: 1px solid @border;
    border-radius: 8px; padding: 5px 10px;
}
QComboBox:focus { border: 1px solid @accent; }
QComboBox QAbstractItemView {
    color: @text; background-color: @surface; border: 1px solid @border;
    selection-background-color: @accentSoft; selection-color: @text; outline: 0;
}
QListWidget#appList {
    color: @text; background-color: @field; border: 1px solid @border;
    border-radius: 8px; padding: 4px; outline: 0;
}
QListWidget#appList::item { padding: 4px; border-radius: 6px; }
QListWidget#appList::item:selected { color: @text; background-color: @accentSoft; }
QProgressBar#jobProgress {
    background-color: @pressed; border: 0; border-radius: 2px;
    max-height: 4px; min-height: 4px;
}
QProgressBar#jobProgress::chunk { background-color: @accent; border-radius: 2px; }
#statusBar QToolButton#jobCancel { padding: 2px; border-radius: 5px; }
#statusBar QToolButton#jobCancel:hover { background-color: @pressed; }

QCheckBox { color: @text; spacing: 8px; }
QCheckBox:disabled { color: @muted; }

QSlider::groove:horizontal { height: 4px; border-radius: 2px; background-color: @pressed; }
QSlider::sub-page:horizontal { height: 4px; border-radius: 2px; background-color: @accent; }
QSlider::handle:horizontal {
    width: 16px; height: 16px; margin: -6px 0; border-radius: 8px;
    background-color: @accent; border: 2px solid @surface;
}

QToolButton#themeCard {
    color: @text; background: transparent; border: 1px solid transparent;
    border-radius: 10px; padding: 6px;
}
QToolButton#themeCard:hover { background-color: @hover; }
QToolButton#themeCard:checked { border: 1px solid @accent; background-color: @accentSoft; }
)");

    const QColor& ink = t.text;
    const QList<QPair<QString, QString>> tokens = {
        {QStringLiteral("@accentStrong"), rgba(t.accent, 0.40)},
        {QStringLiteral("@accentSoft"), rgba(t.accent, 0.20)},
        {QStringLiteral("@accentHover"), t.accent.lighter(110).name()},
        {QStringLiteral("@accent"), t.accent.name()},
        {QStringLiteral("@onAccent"), t.onAccent().name()},
        {QStringLiteral("@surface"), t.surface.name()},
        {QStringLiteral("@border"), t.border.name()},
        {QStringLiteral("@muted"), t.muted.name()},
        {QStringLiteral("@text"), t.text.name()},
        {QStringLiteral("@scrollHover"), rgba(ink, 0.35)},
        {QStringLiteral("@scroll"), rgba(ink, 0.18)},
        {QStringLiteral("@pressed"), rgba(ink, 0.13)},
        {QStringLiteral("@hover"), rgba(ink, 0.08)},
        {QStringLiteral("@faint"), rgba(ink, 0.05)},
        {QStringLiteral("@field"),
         t.dark ? rgba(QColor(Qt::black), 0.18) : rgba(QColor(Qt::white), 0.9)},
    };

    for (const auto& [token, value] : tokens) {
        css.replace(token, value);
    }
    return css;
}
