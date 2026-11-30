#pragma once

#include <QString>
#include <QStringList>

class ThemeManager final {
  public:
    [[nodiscard]] static QStringList availableThemes();
    [[nodiscard]] static bool apply(const QString& name);
};
