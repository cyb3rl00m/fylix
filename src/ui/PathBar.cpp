#include "PathBar.h"

#include "Icons.h"

#include <QDir>
#include <QEvent>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLineEdit>
#include <QMouseEvent>
#include <QStyle>
#include <QToolButton>

PathBar::PathBar(QWidget* parent) : QWidget(parent) {
    setObjectName(QStringLiteral("pathBar"));
    setAttribute(Qt::WA_StyledBackground, true);
    setCursor(Qt::IBeamCursor);
    setFixedHeight(34);
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);

    auto* layout = new QHBoxLayout(this);
    layout->setContentsMargins(4, 0, 4, 0);
    layout->setSpacing(0);

    m_crumbArea = new QWidget(this);
    m_crumbArea->setCursor(Qt::ArrowCursor);
    m_crumbLayout = new QHBoxLayout(m_crumbArea);
    m_crumbLayout->setContentsMargins(0, 0, 0, 0);
    m_crumbLayout->setSpacing(0);

    m_overflowButton = new QToolButton(m_crumbArea);
    m_overflowButton->setObjectName(QStringLiteral("crumb"));
    m_overflowButton->setText(QStringLiteral("…"));
    m_overflowButton->setToolTip(QStringLiteral("Show parent folders"));
    m_overflowButton->hide();
    m_crumbLayout->addWidget(m_overflowButton);
    connect(m_overflowButton, &QToolButton::clicked, this, [this]() {
        // Go to the deepest hidden ancestor.
        for (int index = static_cast<int>(m_crumbs.size()) - 1; index >= 0; --index) {
            if (m_crumbs.at(index).button->isHidden()) {
                emit crumbActivated(m_crumbs.at(index).path);
                return;
            }
        }
    });

    layout->addWidget(m_crumbArea, 0);
    layout->addStretch(1);

    m_edit = new QLineEdit(this);
    m_edit->setObjectName(QStringLiteral("locationEdit"));
    m_edit->setPlaceholderText(QStringLiteral("Type a folder path"));
    m_edit->setClearButtonEnabled(false);
    m_edit->hide();
    m_edit->installEventFilter(this);
    layout->addWidget(m_edit, 1);

    connect(
        m_edit, &QLineEdit::returnPressed, this, [this]() { emit editSubmitted(m_edit->text()); });

    setFocusProxy(m_edit);
}

QString PathBar::path() const {
    return m_path;
}

QLineEdit* PathBar::lineEdit() const noexcept {
    return m_edit;
}

bool PathBar::isEditing() const noexcept {
    return m_editing;
}

QStringList PathBar::visibleCrumbPaths() const {
    QStringList paths;
    for (const Crumb& crumb : m_crumbs) {
        if (!crumb.button->isHidden()) {
            paths.append(crumb.path);
        }
    }
    return paths;
}

void PathBar::setPath(const QString& path) {
    const QString cleanPath = QDir::cleanPath(path);
    // The text field always mirrors the current location, even while hidden.
    if (!m_editing || !m_edit->hasFocus()) {
        m_edit->setText(cleanPath);
    }
    if (cleanPath == m_path) {
        return;
    }
    m_path = cleanPath;
    rebuildCrumbs();
}

void PathBar::startEditing() {
    setEditing(true);
    m_edit->setText(m_path);
    m_edit->setFocus(Qt::ShortcutFocusReason);
    m_edit->selectAll();
}

void PathBar::finishEditing() {
    m_edit->setText(m_path);
    setEditing(false);
}

void PathBar::setEditing(bool editing) {
    if (m_editing == editing) {
        return;
    }
    m_editing = editing;
    m_crumbArea->setVisible(!editing);
    m_edit->setVisible(editing);

    // Re-polish so the [editing="true"] stylesheet rule applies.
    style()->unpolish(this);
    style()->polish(this);
    update();

    emit editingChanged(editing);
    if (!editing) {
        fitCrumbs();
    }
}

void PathBar::rebuildCrumbs() {
    for (const Crumb& crumb : std::as_const(m_crumbs)) {
        delete crumb.button;
        delete crumb.separator;
    }
    m_crumbs.clear();

    const QString home = QDir::cleanPath(QDir::homePath());
    QStringList segments;
    QString prefix;

    if (m_path == home || m_path.startsWith(home + QLatin1Char('/'))) {
        prefix = home;
        segments = m_path.mid(home.size()).split(QLatin1Char('/'), Qt::SkipEmptyParts);
    } else {
        prefix = QStringLiteral("/");
        segments = m_path.split(QLatin1Char('/'), Qt::SkipEmptyParts);
    }

    const auto addCrumb =
        [this](const QString& crumbPath, const QString& label, const QIcon& icon) {
            Crumb crumb;
            crumb.path = crumbPath;

            if (!m_crumbs.isEmpty()) {
                crumb.separator = new QToolButton(m_crumbArea);
                crumb.separator->setObjectName(QStringLiteral("crumbSeparator"));
                crumb.separator->setIcon(Icons::icon(Icons::Name::ChevronRight));
                crumb.separator->setIconSize(QSize(12, 12));
                crumb.separator->setEnabled(false);
                crumb.separator->setAttribute(Qt::WA_TransparentForMouseEvents);
                m_crumbLayout->addWidget(crumb.separator);
            }

            crumb.button = new QToolButton(m_crumbArea);
            crumb.button->setObjectName(QStringLiteral("crumb"));
            crumb.button->setText(label);
            crumb.button->setToolTip(crumbPath);
            crumb.button->setCursor(Qt::PointingHandCursor);
            if (!icon.isNull()) {
                crumb.button->setIcon(icon);
                crumb.button->setIconSize(QSize(15, 15));
                crumb.button->setToolButtonStyle(label.isEmpty() ? Qt::ToolButtonIconOnly
                                                                 : Qt::ToolButtonTextBesideIcon);
            }
            connect(crumb.button, &QToolButton::clicked, this, [this, crumbPath]() {
                emit crumbActivated(crumbPath);
            });
            m_crumbLayout->addWidget(crumb.button);
            m_crumbs.append(crumb);
        };

    if (prefix == home) {
        addCrumb(home, QStringLiteral("Home"), Icons::icon(Icons::Name::Home));
    } else {
        addCrumb(QStringLiteral("/"), QString(), Icons::icon(Icons::Name::Drive));
        m_crumbs.last().button->setToolTip(QStringLiteral("Root filesystem"));
    }

    QString accumulated = prefix;
    for (const QString& segment : std::as_const(segments)) {
        accumulated = QDir::cleanPath(accumulated + QLatin1Char('/') + segment);
        addCrumb(accumulated, segment, QIcon());
    }

    if (!m_crumbs.isEmpty()) {
        QToolButton* last = m_crumbs.last().button;
        last->setObjectName(QStringLiteral("currentCrumb"));
        last->setCursor(Qt::ArrowCursor);
        last->style()->unpolish(last);
        last->style()->polish(last);
    }

    fitCrumbs();
}

void PathBar::fitCrumbs() {
    if (m_crumbs.isEmpty()) {
        return;
    }

    const int available = width() - 16;
    for (const Crumb& crumb : std::as_const(m_crumbs)) {
        crumb.button->show();
        if (crumb.separator != nullptr) {
            crumb.separator->show();
        }
    }
    m_overflowButton->hide();

    const auto widthOf = [](const QWidget* widget) {
        return widget == nullptr || widget->isHidden() ? 0 : widget->sizeHint().width();
    };

    int total = 0;
    for (const Crumb& crumb : std::as_const(m_crumbs)) {
        total += widthOf(crumb.button) + widthOf(crumb.separator);
    }

    // Drop leading crumbs until the rest fits; the current folder always stays.
    int hideIndex = 0;
    const int overflowWidth = m_overflowButton->sizeHint().width();
    while (total > available && hideIndex < m_crumbs.size() - 1) {
        const Crumb& crumb = m_crumbs.at(hideIndex);
        total -= widthOf(crumb.button) + widthOf(crumb.separator);
        crumb.button->hide();
        if (crumb.separator != nullptr) {
            crumb.separator->hide();
        }
        if (hideIndex == 0) {
            total += overflowWidth;
        }
        ++hideIndex;
    }

    if (hideIndex > 0) {
        m_overflowButton->show();
        // The first visible crumb's separator follows the "…" button.
    }

    // If even the last crumb alone is too wide, let it elide via max width.
    QToolButton* last = m_crumbs.last().button;
    last->setMaximumWidth(qMax(80, available - (hideIndex > 0 ? overflowWidth + 16 : 0)));
}

void PathBar::mousePressEvent(QMouseEvent* event) {
    if (event->button() == Qt::LeftButton && !m_editing) {
        startEditing();
        event->accept();
        return;
    }
    QWidget::mousePressEvent(event);
}

void PathBar::resizeEvent(QResizeEvent* event) {
    QWidget::resizeEvent(event);
    if (!m_editing) {
        fitCrumbs();
    }
}

bool PathBar::eventFilter(QObject* watched, QEvent* event) {
    if (watched == m_edit) {
        if (event->type() == QEvent::KeyPress) {
            const auto* keyEvent = static_cast<QKeyEvent*>(event);
            if (keyEvent->key() == Qt::Key_Escape) {
                finishEditing();
                emit editCancelled();
                return true;
            }
        } else if (event->type() == QEvent::FocusOut) {
            const auto* focusEvent = static_cast<QFocusEvent*>(event);
            // Leaving the field (but not for a popup such as its context menu)
            // returns to the breadcrumbs.
            if (m_editing && focusEvent->reason() != Qt::PopupFocusReason) {
                finishEditing();
            }
        }
    }
    return QWidget::eventFilter(watched, event);
}
