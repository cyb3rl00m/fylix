#pragma once

#include <QString>
#include <QVector>
#include <QWidget>

class FileBrowser;

class BrowserTab final : public QWidget {
    Q_OBJECT

  public:
    explicit BrowserTab(const QString& initialPath, QWidget* parent = nullptr);

    [[nodiscard]] FileBrowser* browser() const noexcept;
    [[nodiscard]] QString currentPath() const;
    [[nodiscard]] QString tabTitle() const;
    [[nodiscard]] bool canGoBack() const noexcept;
    [[nodiscard]] bool canGoForward() const noexcept;
    [[nodiscard]] QVector<QString> history() const;
    [[nodiscard]] qsizetype historyIndex() const noexcept;

    // Returns false when path is not an existing directory.
    bool navigateTo(const QString& path);
    void goBack();
    void goForward();
    void goUp();
    void refresh();
    // A thin accent line marks the active pane of a split tab.
    void setActiveIndicator(bool active);

  signals:
    void locationChanged(const QString& path);
    void tabTitleChanged(const QString& title);
    void navigationStateChanged();

  private:
    void stepHistory(int direction);

    FileBrowser* m_browser = nullptr;
    QWidget* m_indicator = nullptr;
    QVector<QString> m_history;
    qsizetype m_historyIndex = -1;
};
