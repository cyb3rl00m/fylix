#pragma once

#include <QString>
#include <QWidget>

class QHBoxLayout;
class QLineEdit;
class QToolButton;

// Breadcrumb location bar. Shows the current folder as clickable path
// segments; clicking empty space, pressing Ctrl+L or typing switches it to a
// text field. Long paths drop their leading segments behind a "…" button.
class PathBar final : public QWidget {
    Q_OBJECT
    Q_PROPERTY(bool editing READ isEditing NOTIFY editingChanged)

  public:
    explicit PathBar(QWidget* parent = nullptr);

    [[nodiscard]] QString path() const;
    [[nodiscard]] QLineEdit* lineEdit() const noexcept;
    [[nodiscard]] bool isEditing() const noexcept;
    // Paths of the breadcrumb buttons currently shown, in order.
    [[nodiscard]] QStringList visibleCrumbPaths() const;

    void setPath(const QString& path);
    void startEditing();
    void finishEditing();

  signals:
    void crumbActivated(const QString& path);
    void editSubmitted(const QString& text);
    void editCancelled();
    void editingChanged(bool editing);

  protected:
    void mousePressEvent(QMouseEvent* event) override;
    void resizeEvent(QResizeEvent* event) override;
    bool eventFilter(QObject* watched, QEvent* event) override;

  private:
    void rebuildCrumbs();
    void fitCrumbs();
    void setEditing(bool editing);

    QString m_path;
    bool m_editing = false;

    QWidget* m_crumbArea = nullptr;
    QHBoxLayout* m_crumbLayout = nullptr;
    QToolButton* m_overflowButton = nullptr;
    QLineEdit* m_edit = nullptr;

    struct Crumb {
        QString path;
        QToolButton* button = nullptr;
        QToolButton* separator = nullptr;
    };
    QList<Crumb> m_crumbs;
};
