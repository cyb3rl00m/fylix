#include "ThemeManager.h"

#include <QApplication>
#include <QColor>
#include <QPalette>

namespace {
struct ThemeColors {
    QString window;
    QString sidebar;
    QString toolbar;
    QString surface;
    QString card;
    QString text;
    QString secondaryText;
    QString accent;
    QString border;
    QString selection;
    QString hover;
};

ThemeColors colorsFor(const QString& name, bool& found) {
    found = true;

    if (name == QStringLiteral("Fylix Dark")) {
        return {"#101318",
                "#151A22",
                "#171D26",
                "#1B222D",
                "#232C39",
                "#F1F4F8",
                "#929EAE",
                "#5795F7",
                "#2C3543",
                "#294A78",
                "#293546"};
    }

    if (name == QStringLiteral("Midnight")) {
        return {"#080A0F",
                "#0D1017",
                "#10141D",
                "#151A24",
                "#1D2430",
                "#F3F5FA",
                "#9AA4B4",
                "#729CFF",
                "#252D3A",
                "#253E68",
                "#232D3D"};
    }

    if (name == QStringLiteral("Arctic")) {
        return {"#F2F5FA",
                "#E8EDF5",
                "#E5EAF2",
                "#FFFFFF",
                "#F8FAFD",
                "#202A38",
                "#64748B",
                "#3478D4",
                "#D5DDE8",
                "#D8E8FF",
                "#E3ECF8"};
    }

    if (name == QStringLiteral("Graphite")) {
        return {"#17191D",
                "#1D2025",
                "#202329",
                "#252A31",
                "#30363F",
                "#F0F1F3",
                "#A0A5AE",
                "#8CA5C8",
                "#3B424C",
                "#384C68",
                "#343B46"};
    }

    if (name == QStringLiteral("Ocean")) {
        return {"#0C1722",
                "#102131",
                "#122638",
                "#173044",
                "#1E3B52",
                "#EDF7FF",
                "#9BB4C8",
                "#48C4E8",
                "#2B485E",
                "#20516D",
                "#23465D"};
    }

    if (name == QStringLiteral("Emerald")) {
        return {"#101815",
                "#16221C",
                "#192720",
                "#202F27",
                "#2A3A31",
                "#EFF8F1",
                "#A0B4A6",
                "#42C98C",
                "#34483A",
                "#235C43",
                "#2B4736"};
    }

    if (name == QStringLiteral("Purple Night")) {
        return {"#15111D",
                "#1D1728",
                "#211B2E",
                "#292235",
                "#342B43",
                "#F6F0FF",
                "#B4A7C6",
                "#A77BEB",
                "#433651",
                "#523A78",
                "#40334F"};
    }

    if (name == QStringLiteral("Rose")) {
        return {"#1B1318",
                "#251920",
                "#2A1D25",
                "#34242D",
                "#40303A",
                "#FFF1F5",
                "#C4A5B0",
                "#F078A1",
                "#51404A",
                "#68364F",
                "#49303C"};
    }

    if (name == QStringLiteral("Dracula")) {
        return {"#282A36",
                "#22232E",
                "#252734",
                "#303342",
                "#3B3E50",
                "#F8F8F2",
                "#B8B8C5",
                "#BD93F9",
                "#45475A",
                "#51416D",
                "#414456"};
    }

    if (name == QStringLiteral("Nord")) {
        return {"#2E3440",
                "#292F3A",
                "#303846",
                "#353E4D",
                "#3D4757",
                "#ECEFF4",
                "#A7B1C2",
                "#88C0D0",
                "#4C566A",
                "#43586D",
                "#424C5D"};
    }

    found = false;
    return {};
}
} // namespace

QStringList ThemeManager::availableThemes() {
    return {QStringLiteral("Fylix Dark"),
            QStringLiteral("Midnight"),
            QStringLiteral("Arctic"),
            QStringLiteral("Graphite"),
            QStringLiteral("Ocean"),
            QStringLiteral("Emerald"),
            QStringLiteral("Purple Night"),
            QStringLiteral("Rose"),
            QStringLiteral("Dracula"),
            QStringLiteral("Nord")};
}

bool ThemeManager::apply(const QString& name) {
    bool found = false;
    const ThemeColors colors = colorsFor(name, found);

    // Styling needs a QApplication; a plain QCoreApplication has no widgets.
    auto* application = qobject_cast<QApplication*>(QCoreApplication::instance());
    if (!found || application == nullptr) {
        return false;
    }

    QApplication::setStyle(QStringLiteral("Fusion"));

    QPalette palette;
    palette.setColor(QPalette::Window, QColor(colors.window));
    palette.setColor(QPalette::WindowText, QColor(colors.text));
    palette.setColor(QPalette::Base, QColor(colors.surface));
    palette.setColor(QPalette::AlternateBase, QColor(colors.card));
    palette.setColor(QPalette::ToolTipBase, QColor(colors.card));
    palette.setColor(QPalette::ToolTipText, QColor(colors.text));
    palette.setColor(QPalette::Text, QColor(colors.text));
    palette.setColor(QPalette::Button, QColor(colors.toolbar));
    palette.setColor(QPalette::ButtonText, QColor(colors.text));
    palette.setColor(QPalette::BrightText, QColor("#FFFFFF"));
    palette.setColor(QPalette::Highlight, QColor(colors.selection));
    palette.setColor(QPalette::HighlightedText, QColor(colors.text));
    palette.setColor(QPalette::Link, QColor(colors.accent));
    palette.setColor(QPalette::PlaceholderText, QColor(colors.secondaryText));

    QApplication::setPalette(palette);

    const QString stylesheet = QString::fromLatin1(R"(
        QMainWindow, QDialog {
            background-color: %1;
            color: %6;
        }

        QToolBar {
            background-color: %3;
            border: none;
            border-bottom: 1px solid %9;
            spacing: 5px;
            padding: 7px;
        }

        QToolButton {
            color: %6;
            background: transparent;
            border: 1px solid transparent;
            border-radius: 6px;
            padding: 7px 9px;
        }

        QToolButton:hover {
            background-color: %11;
            border-color: %9;
        }

        QToolButton:pressed {
            background-color: %10;
        }

        QTabWidget::pane {
            border: none;
            background-color: %1;
        }

        QTabBar::tab {
            color: %7;
            background-color: %2;
            padding: 9px 16px;
            margin-right: 2px;
            border: none;
            border-bottom: 2px solid transparent;
        }

        QTabBar::tab:selected {
            color: %6;
            background-color: %4;
            border-bottom: 2px solid %8;
        }

        QTreeWidget, QListView, QTreeView {
            color: %6;
            background-color: %4;
            border: none;
            outline: none;
            alternate-background-color: %5;
            selection-background-color: %10;
            selection-color: %6;
        }

        QTreeWidget::item, QListView::item, QTreeView::item {
            padding: 5px;
            border-radius: 5px;
        }

        QTreeWidget::item:hover, QListView::item:hover, QTreeView::item:hover {
            background-color: %11;
        }

        QTreeWidget::branch {
            background-color: transparent;
        }

        QHeaderView::section {
            color: %7;
            background-color: %3;
            border: none;
            border-bottom: 1px solid %9;
            padding: 8px;
        }

        QLineEdit, QComboBox, QSpinBox {
            color: %6;
            background-color: %5;
            border: 1px solid %9;
            border-radius: 6px;
            padding: 7px;
            selection-background-color: %10;
        }

        QPushButton {
            color: %6;
            background-color: %5;
            border: 1px solid %9;
            border-radius: 6px;
            padding: 7px 13px;
        }

        QPushButton:hover {
            background-color: %11;
        }

        QPushButton:default {
            border-color: %8;
        }

        QMenu {
            color: %6;
            background-color: %5;
            border: 1px solid %9;
            padding: 5px;
        }

        QMenu::item {
            padding: 7px 24px;
            border-radius: 4px;
        }

        QMenu::item:selected {
            background-color: %10;
        }

        QStatusBar {
            color: %7;
            background-color: %3;
            border-top: 1px solid %9;
        }

        QScrollBar:vertical {
            background-color: %4;
            width: 10px;
            margin: 0;
        }

        QScrollBar::handle:vertical {
            background-color: %9;
            min-height: 24px;
            border-radius: 5px;
        }

        QScrollBar::add-line:vertical,
        QScrollBar::sub-line:vertical {
            height: 0;
        }

        QScrollBar:horizontal {
            background-color: %4;
            height: 10px;
        }

        QScrollBar::handle:horizontal {
            background-color: %9;
            min-width: 24px;
            border-radius: 5px;
        }

        QScrollBar::add-line:horizontal,
        QScrollBar::sub-line:horizontal {
            width: 0;
        }

        QToolTip {
            color: %6;
            background-color: %5;
            border: 1px solid %9;
            padding: 5px;
        }

        QSplitter::handle {
            background-color: %9;
            width: 1px;
        }
    )");

    application->setStyleSheet(stylesheet.arg(colors.window)
                                   .arg(colors.sidebar)
                                   .arg(colors.toolbar)
                                   .arg(colors.surface)
                                   .arg(colors.card)
                                   .arg(colors.text)
                                   .arg(colors.secondaryText)
                                   .arg(colors.accent)
                                   .arg(colors.border)
                                   .arg(colors.selection)
                                   .arg(colors.hover));

    return true;
}
