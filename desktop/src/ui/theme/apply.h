
#pragma once

#include <QColor>
#include <QPalette>
#include <QString>
#include <QStringList>
#include <QStringView>

#include "src/ui/theme/themes.h"

class QApplication;

namespace haoma::desktop::theme {

inline constexpr double kBaseFontPt = 11.0;

[[nodiscard]] QString FontSize(double zoom);

[[nodiscard]] QColor Color(const Theme& theme, Role role);

[[nodiscard]] QString CompiledStylesheets();
[[nodiscard]] QStringList StylesheetNames();

[[nodiscard]] QString FillStylesheet(QStringView qss, const Theme& theme, double zoom,
                                     QStringList* unknown = nullptr);

[[nodiscard]] QPalette PaletteFor(const Theme& theme);

void Apply(QApplication& app, const Theme& theme, double zoom);

}  
