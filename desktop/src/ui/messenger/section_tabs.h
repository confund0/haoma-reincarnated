
#pragma once

#include <QString>
#include <QTabWidget>

#include "src/ui/toolbar_icons.h"

namespace haoma::desktop {

namespace theme {
struct Theme;
}

class SectionTabs final : public QTabWidget {
    Q_OBJECT

   public:
    explicit SectionTabs(QWidget* parent = nullptr);

    int InsertSection(int index, QWidget* page, ToolIcon glyph, const QString& word, bool closable);
    void SetTheme(const theme::Theme& theme);
    void SetMarked(QWidget* page, bool marked);
    [[nodiscard]] bool Marked(int index) const;

    static constexpr int kHandleWidth = 64;
    static constexpr int kGlyphSize = 18;
    static constexpr int kCloseSize = 14;
    static constexpr int kMarkSize = 6;

   private:
    void PaintGlyphs();

    const theme::Theme* theme_;
};

}  
