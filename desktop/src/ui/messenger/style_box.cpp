
#include "src/ui/messenger/style_box.h"

#include <QHBoxLayout>
#include <QToolButton>

#include <algorithm>
#include <cstddef>

namespace haoma::desktop {
namespace {

constexpr int kGapAbove = 4;

struct ButtonText {
    const char* glyph;
    const char* name;
    const char* objectName;
};

constexpr std::array<ButtonText, 4> kButtons = {{
    {"B", "Bold", "styleBold"},
    {"I", "Italic", "styleItalic"},
    {"U", "Underline", "styleUnderline"},
    {"S", "Strikethrough", "styleStrike"},
}};

}  

StyleBox::StyleBox(QWidget* parent) : QWidget(parent) {
    setObjectName(QStringLiteral("messengerStyleBox"));
    setAttribute(Qt::WA_StyledBackground);
    auto* layout = new QHBoxLayout(this);
    layout->setContentsMargins(3, 3, 3, 3);
    layout->setSpacing(2);
    for (std::size_t i = 0; i < kButtons.size(); ++i) {
        auto* button = new QToolButton(this);
        const ButtonText& text = kButtons.at(i);
        button->setObjectName(QLatin1StringView(text.objectName));
        button->setText(QLatin1StringView(text.glyph));
        button->setToolTip(QLatin1StringView(text.name));
        button->setAccessibleName(QLatin1StringView(text.name));
        button->setCheckable(true);
        button->setFocusPolicy(Qt::NoFocus);
        QFont font = button->font();
        const auto mark = static_cast<styling::Mark>(i);
        font.setBold(mark == styling::Mark::Bold);
        font.setItalic(mark == styling::Mark::Italic);
        font.setUnderline(mark == styling::Mark::Underline);
        font.setStrikeOut(mark == styling::Mark::Strike);
        button->setFont(font);
        connect(button, &QToolButton::clicked, this, [this, mark] { emit Toggled(mark); });
        layout->addWidget(button);
        buttons_.at(i) = button;
    }
    hide();
}

void StyleBox::SetToggles(const std::array<styling::Toggle, 4>& toggles) {
    for (std::size_t i = 0; i < buttons_.size(); ++i) {
        QToolButton* button = buttons_.at(i);
        const styling::Toggle toggle = toggles.at(i);
        button->setChecked(toggle == styling::Toggle::Remove);
        button->setEnabled(toggle == styling::Toggle::Add || toggle == styling::Toggle::Remove);
    }
}

void StyleBox::PlaceAbove(const QRect& anchor) {
    adjustSize();
    const QWidget* area = parentWidget();
    const int x = std::clamp(anchor.left(), 0, std::max(0, area->width() - width()));
    int y = anchor.top() - height() - kGapAbove;
    if (y < 0) {
        y = anchor.bottom() + kGapAbove;
    }
    move(x, y);
    raise();
}

}  
