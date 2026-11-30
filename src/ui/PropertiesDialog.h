#pragma once

#include <QDialog>
#include <QStringList>
#include <atomic>

class QCheckBox;
class QLabel;
class QThread;

// Details for one or more items: type, location, size (counted in the
// background for folders), dates, owner and editable permissions.
class PropertiesDialog final : public QDialog {
    Q_OBJECT

  public:
    explicit PropertiesDialog(const QStringList& paths, QWidget* parent = nullptr);
    ~PropertiesDialog() override;

    // For tests: the text shown in the Size row.
    [[nodiscard]] QString sizeText() const;
    [[nodiscard]] bool isCounting() const noexcept;

  protected:
    void done(int result) override;

  private:
    void startCounting();
    void applyPermissions();

    QStringList m_paths;
    QLabel* m_sizeLabel = nullptr;
    QLabel* m_containsLabel = nullptr;
    QCheckBox* m_permissions[3][3] = {};
    unsigned m_originalMode = 0;
    bool m_permissionsEditable = false;

    QThread* m_counter = nullptr;
    std::atomic_bool m_cancel{false};
};
