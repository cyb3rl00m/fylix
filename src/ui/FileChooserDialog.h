#pragma once

#include "platform/Portal.h"

#include <QDialog>
#include <QList>
#include <QString>
#include <QStringList>

class BrowserTab;
class FileBrowser;
class PathBar;
class QCheckBox;
class QComboBox;
class QLineEdit;
class QPushButton;
class QToolButton;
class Sidebar;

// The open/save dialog Fylix shows for other applications (through
// xdg-desktop-portal): sidebar, breadcrumbs and the normal file view, plus a
// name field, a file type list and Save/Open and Cancel buttons.
class FileChooserDialog final : public QDialog {
    Q_OBJECT

  public:
    enum class Mode { Open, Save, SaveFiles };

    explicit FileChooserDialog(Mode mode, QWidget* parent = nullptr);
    ~FileChooserDialog() override;

    void setAcceptLabel(const QString& label);
    void setMultiple(bool multiple);
    // Open mode only: pick folders instead of files.
    void setDirectoryMode(bool directories);
    void setFilters(const QList<Portal::Filter>& filters, int current);
    void setChoices(const QList<Portal::Choice>& choices);
    void setCurrentFolder(const QString& path);
    // Save mode: the suggested file name ("photo.jpg").
    void setCurrentName(const QString& name);
    // SaveFiles mode: names of the files that will be written to the folder.
    void setFileNames(const QStringList& names);

    // After the dialog was accepted: the chosen files or folders.
    [[nodiscard]] QStringList selectedFiles() const;
    [[nodiscard]] int currentFilter() const;
    // (choice id, value) for every choice.
    [[nodiscard]] QList<Portal::ChoiceOption> choiceValues() const;

    [[nodiscard]] FileBrowser* browser() const;
    [[nodiscard]] QLineEdit* nameField() const noexcept;
    [[nodiscard]] QComboBox* filterBox() const noexcept;
    [[nodiscard]] QPushButton* acceptButton() const noexcept;

  public slots:
    // Checks the name and folder, asks about overwriting, then accepts.
    void tryAccept();

  protected:
    bool eventFilter(QObject* watched, QEvent* event) override;

  private:
    void applyFilter();
    void updateNameFromSelection();
    void updateNavigation();
    void navigate(const QString& path);
    [[nodiscard]] QString resolve(const QString& text) const;

    Mode m_mode;
    bool m_directories = false;
    bool m_multiple = false;
    QList<Portal::Filter> m_filters;
    QList<Portal::Choice> m_choices;
    QList<QWidget*> m_choiceWidgets;
    QStringList m_fileNames;
    QStringList m_result;

    Sidebar* m_sidebar = nullptr;
    PathBar* m_pathBar = nullptr;
    BrowserTab* m_tab = nullptr;
    QToolButton* m_back = nullptr;
    QToolButton* m_forward = nullptr;
    QToolButton* m_up = nullptr;
    QLineEdit* m_name = nullptr;
    QComboBox* m_filterBox = nullptr;
    QCheckBox* m_autoExtension = nullptr;
    QWidget* m_choiceRow = nullptr;
    QPushButton* m_accept = nullptr;
};
