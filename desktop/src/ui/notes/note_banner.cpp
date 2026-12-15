#include "src/ui/notes/note_banner.h"

#include <QHBoxLayout>
#include <QLabel>
#include <QMargins>
#include <QPushButton>
#include <QStyle>

#include <algorithm>
#include <array>

namespace haoma::desktop {

namespace {

constexpr std::array<QLatin1StringView, NoteBanner::kKindCount> kSeverityOf{
    QLatin1StringView("critical"),  
    QLatin1StringView("warn"),      
    QLatin1StringView("critical"),  
    QLatin1StringView("warn"),      
    QLatin1StringView("warn"),      
    QLatin1StringView("critical"),  
    QLatin1StringView("warn"),      
    QLatin1StringView("info"),      
};

constexpr std::uint8_t kShowChangesButton = 1 << 0;
constexpr std::uint8_t kDiscardButton = 1 << 1;
constexpr std::uint8_t kSaveAsShownButton = 1 << 2;
constexpr std::uint8_t kHideButton = 1 << 3;
constexpr std::uint8_t kWriteBackButton = 1 << 4;
constexpr std::uint8_t kRestoreButton = 1 << 5;

constexpr std::array<std::uint8_t, NoteBanner::kKindCount> kButtonsOf{
    kWriteBackButton,  
    kRestoreButton,    
    static_cast<std::uint8_t>(kShowChangesButton | kSaveAsShownButton | kHideButton),  
    static_cast<std::uint8_t>(kShowChangesButton | kDiscardButton | kSaveAsShownButton | kHideButton),  
    std::uint8_t{0},  
    std::uint8_t{0},  
    kHideButton,      
    std::uint8_t{0},  
};

}  

NoteBanner::NoteBanner(QWidget* parent)
    : QWidget(parent),
      text_(new QLabel(this)),
      discard_(new QPushButton(QStringLiteral("&Discard"), this)),
      saveAsShown_(new QPushButton(QStringLiteral("&Save as shown"), this)),
      hide_(new QPushButton(QStringLiteral("H&ide"), this)),
      showChanges_(new QPushButton(QStringLiteral("Show &changes"), this)),
      writeBack_(new QPushButton(QStringLiteral("&Write back"), this)),
      restore_(new QPushButton(QStringLiteral("&Restore"), this)) {
    setObjectName(QStringLiteral("coverNoteBanner"));
    setAttribute(Qt::WA_StyledBackground, true);
    setFocusPolicy(Qt::NoFocus);
    text_->setObjectName(QStringLiteral("coverNoteBannerText"));
    text_->setWordWrap(true);
    text_->setFocusPolicy(Qt::NoFocus);
    discard_->setObjectName(QStringLiteral("coverNoteBannerButton"));
    discard_->setFocusPolicy(Qt::NoFocus);
    discard_->setVisible(false);
    saveAsShown_->setObjectName(QStringLiteral("coverNoteBannerSaveAsShownButton"));
    saveAsShown_->setFocusPolicy(Qt::NoFocus);
    saveAsShown_->setVisible(false);
    hide_->setObjectName(QStringLiteral("coverNoteBannerHideButton"));
    hide_->setFocusPolicy(Qt::NoFocus);
    hide_->setVisible(false);
    showChanges_->setObjectName(QStringLiteral("coverNoteBannerShowChangesButton"));
    showChanges_->setFocusPolicy(Qt::NoFocus);
    showChanges_->setVisible(false);
    writeBack_->setObjectName(QStringLiteral("coverNoteBannerWriteBackButton"));
    writeBack_->setFocusPolicy(Qt::NoFocus);
    writeBack_->setVisible(false);
    restore_->setObjectName(QStringLiteral("coverNoteBannerRestoreButton"));
    restore_->setFocusPolicy(Qt::NoFocus);
    restore_->setVisible(false);
    connect(writeBack_, &QPushButton::clicked, this, &NoteBanner::WriteBackClicked);
    connect(restore_, &QPushButton::clicked, this, &NoteBanner::RestoreClicked);
    connect(discard_, &QPushButton::clicked, this, &NoteBanner::DiscardClicked);
    connect(saveAsShown_, &QPushButton::clicked, this, &NoteBanner::SaveAsShownClicked);
    connect(hide_, &QPushButton::clicked, this, &NoteBanner::HideClicked);
    connect(showChanges_, &QPushButton::clicked, this, [this] {
        for (std::size_t i = 0; i < kKindCount; ++i) {
            if (!sentences_.at(i).isEmpty()) {
                emit ShowChangesClicked(static_cast<Kind>(i));
                return;
            }
        }
    });
    auto* layout = new QHBoxLayout(this);
    constexpr double kMmPerInch = 25.4;
    constexpr double kLessMm = 2.5;
    const int less = static_cast<int>(logicalDpiY() * kLessMm / kMmPerInch);
    QMargins margins = layout->contentsMargins();
    margins.setTop(std::max(0, margins.top() - less));
    margins.setBottom(std::max(0, margins.bottom() - less));
    layout->setContentsMargins(margins);
    layout->addWidget(text_, 1);
    layout->addWidget(showChanges_, 0);
    layout->addWidget(discard_, 0);
    layout->addWidget(saveAsShown_, 0);
    layout->addWidget(hide_, 0);
    layout->addWidget(writeBack_, 0);
    layout->addWidget(restore_, 0);
    setVisible(false);
}

void NoteBanner::Show(Kind kind, const QString& sentence) {
    sentences_.at(static_cast<std::size_t>(kind)) = sentence;
    Refresh();
}

void NoteBanner::Clear(Kind kind) { Show(kind, QString()); }

QString NoteBanner::Text() const { return isHidden() ? QString() : text_->text(); }

bool NoteBanner::IsShown(Kind kind) const {
    for (std::size_t i = 0; i < kKindCount; ++i) {
        if (!sentences_.at(i).isEmpty()) {
            return static_cast<Kind>(i) == kind;
        }
    }
    return false;
}

void NoteBanner::SetDiscardLabel(const QString& text) { discard_->setText(text); }

void NoteBanner::SetShowChangesVisible(bool visible) {
    showChangesVisible_ = visible;
    Refresh();
}

void NoteBanner::SetSaveAsShownVisible(bool visible) {
    saveAsShownVisible_ = visible;
    Refresh();
}

void NoteBanner::Refresh() {
    for (std::size_t i = 0; i < kKindCount; ++i) {
        if (!sentences_.at(i).isEmpty()) {
            text_->setText(sentences_.at(i));
            const std::uint8_t buttons = kButtonsOf.at(i);
            discard_->setVisible((buttons & kDiscardButton) != 0);
            saveAsShown_->setVisible((buttons & kSaveAsShownButton) != 0 &&
                                      (static_cast<Kind>(i) != Kind::Changed || saveAsShownVisible_));
            hide_->setVisible((buttons & kHideButton) != 0);
            writeBack_->setVisible((buttons & kWriteBackButton) != 0);
            restore_->setVisible((buttons & kRestoreButton) != 0);
            showChanges_->setVisible((buttons & kShowChangesButton) != 0 &&
                                      (showChangesVisible_ || static_cast<Kind>(i) == Kind::Changed));
            setVisible(true);
            SetSeverity(kSeverityOf.at(i));
            return;
        }
    }
    text_->clear();
    discard_->setVisible(false);
    saveAsShown_->setVisible(false);
    hide_->setVisible(false);
    showChanges_->setVisible(false);
    writeBack_->setVisible(false);
    restore_->setVisible(false);
    setVisible(false);
}

void NoteBanner::SetSeverity(QLatin1StringView severity) {
    setProperty("severity", QVariant(QString(severity)));
    style()->unpolish(this);
    style()->polish(this);
}

}  
