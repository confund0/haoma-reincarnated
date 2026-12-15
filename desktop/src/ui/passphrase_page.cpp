
#include "src/ui/passphrase_page.h"

#include <QAction>
#include <QKeyEvent>
#include <QKeySequence>
#include <QLabel>
#include <QLoggingCategory>
#include <QMenu>
#include <QPushButton>
#include <QTimer>
#include <QVBoxLayout>
#include <QWheelEvent>

#include <initializer_list>
#include <utility>

#include "src/core/events_map.h"
#include "src/core/screens.h"
#include "src/ui/cover_window.h"
#include "src/ui/passphrase_field.h"
#include "src/ui/theme/apply.h"

namespace haoma::desktop {
namespace {

Q_LOGGING_CATEGORY(lcPassphrasePage, "haoma.passphrase.page")

QString ToQString(std::string_view text) {
    return QString::fromUtf8(text.data(), static_cast<qsizetype>(text.size()));
}

constexpr QStringView kWrongPassphrase = u"Wrong passphrase.";
constexpr QStringView kWrongDefault = u"The default passphrase does not apply. Type yours.";
constexpr QStringView kVaultLocked = u"Another copy of the app has the vault open. Close it and try again.";
constexpr QStringView kDaemonFailed = u"The messenger did not start. Try again.";
constexpr QStringView kVaultFailed = u"The vault could not be opened. Try again.";
constexpr QStringView kRestorePending =
    u"The restore did not finish, so the messenger cannot be opened. Restore your backup again.";
constexpr QStringView kNotUnlocked = u"Not unlocked. Try again.";

constexpr int kColumnWidth = 360;
constexpr double kHeadingScale = 2.0;
constexpr int kWheelNotch = 120;
constexpr int kColumnSpacing = 12;

}  

PassphrasePage::PassphrasePage(const Store* store, Sends sends, QWidget* parent)
    : QWidget(parent), store_(store), sends_(std::move(sends)), wait_(new QTimer(this)) {
    setObjectName(QStringLiteral("passphrasePage"));
    wait_->setObjectName(QStringLiteral("passphraseWait"));
    wait_->setSingleShot(true);
    BuildMenus();
    BuildLayout();
    connect(wait_, &QTimer::timeout, this, [this] {
        qCDebug(lcPassphrasePage) << "no change in the field for" << wait_->interval() << "ms";
        if (sends_.system) {
            sends_.system(system_events::kPassphraseTimeout);
        }
    });
}

void PassphrasePage::BuildMenus() {
    auto* file = new QMenu(QStringLiteral("&File"), this);
    QAction* closeWindow = file->addAction(QStringLiteral("Close &window"));
    closeWindow->setShortcut(QKeySequence(Qt::ALT | Qt::Key_F4));
    connect(closeWindow, &QAction::triggered, this, [this] { window()->close(); });
    QAction* quit = file->addAction(QStringLiteral("&Quit"));
    quit->setShortcut(QKeySequence(Qt::CTRL | Qt::Key_Q));
    connect(quit, &QAction::triggered, this, [this] {
        if (auto* cover = qobject_cast<CoverWindow*>(window())) {
            cover->Quit();
        }
    });

    auto* view = new QMenu(QStringLiteral("&View"), this);
    zoomIn_ = view->addAction(QStringLiteral("Zoom &in"));
    zoomIn_->setShortcuts({QKeySequence::ZoomIn, QKeySequence(QStringLiteral("Ctrl+="))});
    connect(zoomIn_, &QAction::triggered, this, [this] { SetZoom(CoverWindow::ZoomIn(zoom_)); });
    zoomOut_ = view->addAction(QStringLiteral("Zoom &out"));
    zoomOut_->setShortcut(QKeySequence::ZoomOut);
    connect(zoomOut_, &QAction::triggered, this, [this] { SetZoom(CoverWindow::ZoomOut(zoom_)); });
    resetZoom_ = view->addAction(QStringLiteral("&Reset zoom"));
    resetZoom_->setShortcut(QKeySequence(QStringLiteral("Ctrl+0")));
    connect(resetZoom_, &QAction::triggered, this, [this] { SetZoom(1.0); });

    menus_ = {file, view};
}

void PassphrasePage::BuildLayout() {
    heading_ = new QLabel(QStringLiteral("Haoma"));
    heading_->setObjectName(QStringLiteral("passphraseHeading"));
    heading_->setAlignment(Qt::AlignHCenter);
    createsVault_ = new QLabel(QStringLiteral("This passphrase creates your vault."));
    createsVault_->setObjectName(QStringLiteral("passphraseCreatesVault"));
    createsVault_->setAlignment(Qt::AlignHCenter);
    createsVault_->setWordWrap(true);
    field_ = new PassphraseField({.changed =
                                      [this] {
                                          error_->hide();
                                          FollowUnlockButton();
                                          wait_->start(kWait);
                                      },
                                  .submit = [this](const SecretText& passphrase) { Submit(passphrase, false); },
                                  .showToggled = [this] { wait_->start(kWait); }});
    unlock_ = new QPushButton(QStringLiteral("&Unlock"));
    unlock_->setObjectName(QStringLiteral("passphraseUnlock"));
    connect(unlock_, &QPushButton::clicked, field_, &PassphraseField::Submit);
    busy_ = new QLabel(QStringLiteral("Unlocking…"));
    busy_->setObjectName(QStringLiteral("passphraseBusy"));
    busy_->setAlignment(Qt::AlignHCenter);
    busy_->hide();
    error_ = new QLabel;
    error_->setObjectName(QStringLiteral("passphraseError"));
    error_->setAlignment(Qt::AlignHCenter);
    error_->setWordWrap(true);
    error_->hide();
    restorePending_ = new QLabel(kRestorePending.toString());
    restorePending_->setObjectName(QStringLiteral("passphraseRestorePending"));
    restorePending_->setAlignment(Qt::AlignHCenter);
    restorePending_->setWordWrap(true);
    restorePending_->hide();
    useDefault_ = new QPushButton(QStringLiteral("Use &default passphrase"));
    useDefault_->setObjectName(QStringLiteral("passphraseUseDefault"));
    useDefault_->setFlat(true);
    useDefault_->setCursor(Qt::PointingHandCursor);
    connect(useDefault_, &QPushButton::clicked, this, [this] {
        field_->Clear();
        const SecretText empty(0);
        Submit(empty, true);
    });

    auto* column = new QWidget;
    column->setMaximumWidth(kColumnWidth);
    auto* columnLayout = new QVBoxLayout(column);
    columnLayout->setSpacing(kColumnSpacing);
    for (QWidget* widget : std::initializer_list<QWidget*>{heading_, createsVault_, field_, unlock_, busy_, error_,
                                                           restorePending_, useDefault_}) {
        columnLayout->addWidget(widget);
    }
    auto* outer = new QVBoxLayout(this);
    outer->addStretch(1);
    outer->addWidget(column, 0, Qt::AlignHCenter);
    outer->addStretch(1);
    FollowUnlockButton();
}

void PassphrasePage::Follow() {
    const screens::Screen screen = store_->lock.screen;
    if (!screens::OnPassphrase(screen)) {
        if (open_) {
            Leave();
        }
        return;
    }
    if (!open_) {
        Open();
    }
    const bool unlocking = screen == screens::Screen::Unlocking;
    const bool wasUnlocking = unlocking_;
    unlocking_ = unlocking;
    field_->setEnabled(!unlocking && !restoreShown_);
    useDefault_->setEnabled(!unlocking && !restoreShown_);
    busy_->setVisible(unlocking);
    FollowUnlockButton();
    if (unlocking) {
        wait_->stop();
        return;
    }
    if (store_->lock.refusedCount != refusalsSeen_) {
        refusalsSeen_ = store_->lock.refusedCount;
        if (store_->lock.refusedVerb == ToQString(keeper::kUnlock)) {
            ShowRefusal(store_->lock.refusedCode);
            return;
        }
    }
    if (wasUnlocking) {
        wait_->start(kWait);
        field_->setFocus();
    }
}

void PassphrasePage::Open() {
    open_ = true;
    unlocking_ = false;
    byDefault_ = false;
    error_->hide();
    restorePending_->hide();
    restoreShown_ = false;
    field_->Clear();
    field_->setEnabled(true);
    useDefault_->setEnabled(true);
    field_->show();
    unlock_->show();
    useDefault_->show();
    createsVault_->setVisible(!store_->lock.vaultExists);
    SetZoom(store_->settings.zoom);
    if (store_->lock.resetFailed) {
        qCDebug(lcPassphrasePage) << "reset tor failed before; daemon failed shown";
        ShowError(kDaemonFailed);
    }
    wait_->start(kWait);
    field_->setFocus();
    qCDebug(lcPassphrasePage) << "opened";
}

void PassphrasePage::Leave() {
    open_ = false;
    unlocking_ = false;
    wait_->stop();
    wheelDelta_ = 0;
    field_->Clear();
    field_->SetShown(false);
    error_->hide();
    qCDebug(lcPassphrasePage) << "left";
}

void PassphrasePage::Submit(const SecretText& passphrase, bool byDefault) {
    if (store_->lock.screen != screens::Screen::PassphraseWindow) {
        qCDebug(lcPassphrasePage) << "submit while not waiting for a passphrase; dropped";
        return;
    }
    byDefault_ = byDefault;
    error_->hide();
    refusalsSeen_ = store_->lock.refusedCount;
    qCDebug(lcPassphrasePage) << "submit";
    if (sends_.person) {
        sends_.person(person_actions::kSubmitPassphrase);
    }
    if (sends_.secret) {
        sends_.secret(keeper::kUnlock, passphrase);
    }
}

void PassphrasePage::ShowRefusal(const QString& code) {
    qCDebug(lcPassphrasePage) << "unlock refused:" << code;
    field_->Clear();
    if (code == ToQString(keeper::kCodeRestorePending)) {
        field_->hide();
        unlock_->hide();
        useDefault_->hide();
        createsVault_->hide();
        error_->hide();
        restorePending_->show();
        restoreShown_ = true;
        wait_->start(kRestoreRead);
        setFocus();
        return;
    }
    if (code == ToQString(keeper::kCodeWrongPassphrase)) {
        ShowError(byDefault_ ? kWrongDefault : kWrongPassphrase);
    } else if (code == ToQString(keeper::kCodeVaultLocked)) {
        ShowError(kVaultLocked);
    } else if (code == ToQString(keeper::kCodeDaemonFailed)) {
        ShowError(kDaemonFailed);
    } else if (code == ToQString(keeper::kCodeVaultFailed)) {
        ShowError(kVaultFailed);
    } else {
        ShowError(kNotUnlocked);
    }
    wait_->start(kWait);
    field_->setFocus();
}

void PassphrasePage::ShowError(QStringView sentence) {
    error_->setText(sentence.toString());
    error_->show();
}

void PassphrasePage::SetZoom(double zoom) {
    zoom_ = zoom;
    setStyleSheet(QStringLiteral("#passphrasePage, #passphrasePage * { font-size: %1; }"
                                 " #passphraseHeading { font-size: %2; }")
                      .arg(theme::FontSize(zoom_), theme::FontSize(zoom_ * kHeadingScale)));
    field_->setFixedHeight(unlock_->sizeHint().height());
    zoomIn_->setEnabled(zoom_ < SettingsPart::kMaxZoom);
    zoomOut_->setEnabled(zoom_ > SettingsPart::kMinZoom);
}

void PassphrasePage::FollowUnlockButton() {
    unlock_->setEnabled(!unlocking_ && !field_->IsEmpty());
}

void PassphrasePage::keyPressEvent(QKeyEvent* event) {
    if (event->key() == Qt::Key_Escape && event->modifiers() == Qt::NoModifier) {
        if (store_->lock.screen == screens::Screen::PassphraseWindow && sends_.person) {
            qCDebug(lcPassphrasePage) << "Escape";
            sends_.person(person_actions::kClosePassphrase);
        }
        event->accept();
        return;
    }
    QWidget::keyPressEvent(event);
}

void PassphrasePage::wheelEvent(QWheelEvent* event) {
    if (!event->modifiers().testFlag(Qt::ControlModifier)) {
        wheelDelta_ = 0;
        QWidget::wheelEvent(event);
        return;
    }
    wheelDelta_ += event->angleDelta().y();
    for (; wheelDelta_ >= kWheelNotch; wheelDelta_ -= kWheelNotch) {
        zoomIn_->trigger();
    }
    for (; wheelDelta_ <= -kWheelNotch; wheelDelta_ += kWheelNotch) {
        zoomOut_->trigger();
    }
    event->accept();
}

}  
