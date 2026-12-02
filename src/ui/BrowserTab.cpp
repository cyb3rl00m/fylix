#include "BrowserTab.h"

#include "FileBrowser.h"

#include <QDir>
#include <QFileInfo>
#include <QVBoxLayout>

BrowserTab::BrowserTab(const QString& initialPath, QWidget* parent) : QWidget(parent) {
    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);

    m_indicator = new QWidget(this);
    m_indicator->setObjectName(QStringLiteral("paneIndicator"));
    m_indicator->setAttribute(Qt::WA_StyledBackground);
    m_indicator->setFixedHeight(2);
    m_indicator->hide();
    layout->addWidget(m_indicator);

    // FileBrowser falls back to the home directory when initialPath is unusable.
    m_browser = new FileBrowser(initialPath, this);
    layout->addWidget(m_browser);

    connect(m_browser, &FileBrowser::directoryActivated, this, &BrowserTab::navigateTo);

    connect(m_browser, &FileBrowser::directoryChanged, this, [this](const QString& path) {
        emit locationChanged(path);
        emit tabTitleChanged(tabTitle());
    });

    m_history.append(m_browser->currentPath());
    m_historyIndex = 0;
}

FileBrowser* BrowserTab::browser() const noexcept {
    return m_browser;
}

QString BrowserTab::currentPath() const {
    return m_browser->currentPath();
}

QString BrowserTab::tabTitle() const {
    const QString path = currentPath();

    if (path == QDir::cleanPath(QDir::homePath())) {
        return QStringLiteral("Home");
    }

    const QString name = QFileInfo(path).fileName();
    return name.isEmpty() ? QStringLiteral("Filesystem") : name;
}

bool BrowserTab::canGoBack() const noexcept {
    return m_historyIndex > 0;
}

bool BrowserTab::canGoForward() const noexcept {
    return m_historyIndex >= 0 && m_historyIndex < m_history.size() - 1;
}

QVector<QString> BrowserTab::history() const {
    return m_history;
}

qsizetype BrowserTab::historyIndex() const noexcept {
    return m_historyIndex;
}

bool BrowserTab::navigateTo(const QString& path) {
    const QFileInfo target(path);
    if (!target.exists() || !target.isDir()) {
        return false;
    }

    const QString cleanPath = QDir::cleanPath(target.absoluteFilePath());
    if (cleanPath == currentPath()) {
        m_browser->closeList(); // e.g. opening the current folder from search results
        return true;
    }

    if (!m_browser->setDirectory(cleanPath)) {
        return false;
    }

    // Drop any forward history, then record the new location.
    m_history.resize(m_historyIndex + 1);
    m_history.append(cleanPath);
    m_historyIndex = m_history.size() - 1;

    emit navigationStateChanged();
    return true;
}

void BrowserTab::stepHistory(int direction) {
    // Entries whose directory has since been deleted are skipped and pruned so
    // the history index always matches what the view shows.
    qsizetype candidate = m_historyIndex + direction;

    while (candidate >= 0 && candidate < m_history.size()) {
        if (m_browser->setDirectory(m_history.at(candidate))) {
            m_historyIndex = candidate;
            emit navigationStateChanged();
            return;
        }

        m_history.removeAt(candidate);
        if (direction < 0) {
            --m_historyIndex;
            --candidate;
        }
    }

    emit navigationStateChanged();
}

void BrowserTab::goBack() {
    if (canGoBack()) {
        stepHistory(-1);
    }
}

void BrowserTab::goForward() {
    if (canGoForward()) {
        stepHistory(1);
    }
}

void BrowserTab::goUp() {
    const QString path = currentPath();
    const QString parentPath = QFileInfo(path).absolutePath();
    if (!parentPath.isEmpty() && parentPath != path) {
        navigateTo(parentPath);
    }
}

void BrowserTab::refresh() {
    m_browser->refresh();
}

void BrowserTab::setActiveIndicator(bool active) {
    m_indicator->setVisible(active);
}
