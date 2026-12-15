
#include "src/ui/messenger/section_tabs.h"

#include <QColor>
#include <QIcon>
#include <QPaintEvent>
#include <QPainter>
#include <QStyleOptionTab>
#include <QStylePainter>
#include <QTabBar>
#include <QToolButton>
#include <QVariant>

#include "src/ui/theme/apply.h"
#include "src/ui/theme/themes.h"

namespace haoma::desktop {
namespace {

constexpr const char* kWordProperty = "haomaTabWord";
constexpr const char* kMarkedProperty = "haomaTabMarked";
constexpr const char* kMarkColourProperty = "haomaTabMarkColour";

class GlyphTabBar final : public QTabBar {
   public:
    explicit GlyphTabBar(QWidget* parent = nullptr) : QTabBar(parent) {
        setIconSize(QSize(SectionTabs::kGlyphSize, SectionTabs::kGlyphSize));
        setExpanding(false);
        setDrawBase(false);
    }

   protected:
    [[nodiscard]] QSize tabSizeHint(int index) const override {
        return {SectionTabs::kHandleWidth, QTabBar::tabSizeHint(index).height()};
    }

    void paintEvent(QPaintEvent*  ) override {
        QStylePainter painter(this);
        for (int pass = 0; pass < 2; ++pass) {
            for (int index = 0; index < count(); ++index) {
                if ((index == currentIndex()) != (pass == 1)) {
                    continue;
                }
                QStyleOptionTab tab;
                initStyleOption(&tab, index);
                const QIcon glyph = tab.icon;
                tab.icon = QIcon();
                tab.text.clear();
                painter.drawControl(QStyle::CE_TabBarTab, tab);
                QRect box(QPoint(0, 0), iconSize());
                box.moveCenter(tab.rect.center());
                glyph.paint(&painter, box);
                if (MarkedAt(index)) {
                    painter.setRenderHint(QPainter::Antialiasing);
                    painter.setPen(Qt::NoPen);
                    painter.setBrush(parentWidget()->property(kMarkColourProperty).value<QColor>());
                    painter.drawEllipse(QRect(box.right() - (SectionTabs::kMarkSize / 2),
                                              box.top() - (SectionTabs::kMarkSize / 2), SectionTabs::kMarkSize,
                                              SectionTabs::kMarkSize));
                }
            }
        }
    }

   private:
    [[nodiscard]] bool MarkedAt(int index) const {
        const auto* tabs = qobject_cast<const QTabWidget*>(parentWidget());
        const QWidget* page = tabs == nullptr ? nullptr : tabs->widget(index);
        return page != nullptr && page->property(kMarkedProperty).toBool();
    }
};

ToolIcon GlyphOf(const QTabBar* bar, int index) { return static_cast<ToolIcon>(bar->tabData(index).toInt()); }

}  

SectionTabs::SectionTabs(QWidget* parent) : QTabWidget(parent), theme_(&theme::DefaultTheme()) {
    setTabBar(new GlyphTabBar(this));
}

int SectionTabs::InsertSection(int index, QWidget* page, ToolIcon glyph, const QString& word, bool closable) {
    const int at = insertTab(index, page, QString());
    QTabBar* bar = tabBar();
    bar->setTabData(at, static_cast<int>(glyph));
    page->setProperty(kWordProperty, word);
    setTabToolTip(at, word);
    bar->setAccessibleTabName(at, word);
    if (closable) {
        auto* close = new QToolButton(bar);
        close->setObjectName(QStringLiteral("messengerTabClose"));
        close->setToolTip(QStringLiteral("Close tab"));
        close->setAccessibleName(QStringLiteral("Close tab"));
        close->setAutoRaise(true);
        close->setFocusPolicy(Qt::NoFocus);
        close->setFixedSize(kCloseSize, kCloseSize);
        close->setIconSize(QSize(kCloseSize - 4, kCloseSize - 4));
        connect(close, &QToolButton::clicked, this, [this, close] {
            for (int i = 0; i < count(); ++i) {
                if (tabBar()->tabButton(i, QTabBar::RightSide) == close) {
                    emit tabCloseRequested(i);
                    return;
                }
            }
        });
        bar->setTabButton(at, QTabBar::RightSide, close);
    }
    PaintGlyphs();
    return at;
}

void SectionTabs::SetTheme(const theme::Theme& theme) {
    theme_ = &theme;
    PaintGlyphs();
}

void SectionTabs::SetMarked(QWidget* page, bool marked) {
    const int index = indexOf(page);
    if (index < 0 || page->property(kMarkedProperty).toBool() == marked) {
        return;
    }
    page->setProperty(kMarkedProperty, marked);
    const QString word = page->property(kWordProperty).toString();
    const QString said = marked ? word + QStringLiteral(" (changed)") : word;
    setTabToolTip(index, said);
    tabBar()->setAccessibleTabName(index, said);
    tabBar()->update();
}

bool SectionTabs::Marked(int index) const {
    const QWidget* page = widget(index);
    return page != nullptr && page->property(kMarkedProperty).toBool();
}

void SectionTabs::PaintGlyphs() {
    const QColor ink = theme::Color(*theme_, theme::Role::FgPrimary);
    QTabBar* bar = tabBar();
    setProperty(kMarkColourProperty, theme::Color(*theme_, theme::Role::CAttention));
    bar->update();
    for (int index = 0; index < count(); ++index) {
        setTabIcon(index, ToolbarIcon(GlyphOf(bar, index), ink));
        if (auto* close = qobject_cast<QToolButton*>(bar->tabButton(index, QTabBar::RightSide))) {
            close->setIcon(ToolbarIcon(ToolIcon::Close, ink));
        }
    }
}

}  
