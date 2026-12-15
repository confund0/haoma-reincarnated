
#include "src/ui/messenger/qr_words_field.h"

#include <QAction>
#include <QClipboard>
#include <QDir>
#include <QFileInfo>
#include <QFontDatabase>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QImage>
#include <QImageReader>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QLoggingCategory>
#include <QMenu>
#include <QMimeData>
#include <QToolButton>
#include <QVBoxLayout>

#include <optional>

#include "src/core/invites.h"
#include "src/ui/forgetful_file_dialog.h"
#include "src/ui/messenger/copy_route.h"
#include "src/ui/qr.h"
#include "src/ui/theme/apply.h"
#include "src/ui/theme/themes.h"
#include "src/ui/toolbar_icons.h"

namespace haoma::desktop {
namespace {

Q_LOGGING_CATEGORY(lcQrWords, "haoma.messenger.qr")

constexpr int kGlyphIcon = 22;

QString Named(const QString& name, const char* part) { return name + QLatin1StringView(part); }

}  

QrWordsField::QrWordsField(QLatin1StringView name, const QString& placeholder, QWidget* parent)
    : QWidget(parent), name_(name), words_(new QLineEdit), readQr_(new QToolButton), error_(new QLabel) {
    words_->setObjectName(Named(name, "Words"));
    words_->setPlaceholderText(placeholder);
    words_->setFont(QFontDatabase::systemFont(QFontDatabase::FixedFont));
    connect(words_, &QLineEdit::textEdited, this, [this](const QString& text) {
        error_->hide();
        emit Edited(text);
    });
    connect(CopyRoute::Install(words_), &CopyRoute::Wanted, this, &QrWordsField::CopyWanted);
    connect(words_, &QLineEdit::returnPressed, this, &QrWordsField::Submitted);
    words_->installEventFilter(this);

    const QString tip = QString::fromUtf8(invites::kReadQr);
    readQr_->setObjectName(Named(name, "ReadQr"));
    readQr_->setAutoRaise(true);
    readQr_->setToolTip(tip);
    readQr_->setAccessibleName(tip);
    auto* menu = new QMenu(readQr_);
    menu->setObjectName(Named(name, "ReadQrMenu"));
    connect(menu->addAction(QString::fromUtf8(invites::kQrFromFile)), &QAction::triggered, this,
            &QrWordsField::OpenFile);
    connect(menu->addAction(QString::fromUtf8(invites::kQrFromClipboard)), &QAction::triggered, this,
            &QrWordsField::ReadClipboard);
    readQr_->setMenu(menu);
    readQr_->setPopupMode(QToolButton::InstantPopup);
    readQr_->setIconSize(QSize(kGlyphIcon, kGlyphIcon));

    error_->setObjectName(Named(name, "QrError"));
    error_->setWordWrap(true);
    error_->hide();

    auto* field = new QHBoxLayout;
    field->setContentsMargins(0, 0, 0, 0);
    field->addWidget(readQr_, 0, Qt::AlignVCenter);
    field->addWidget(words_, 1);
    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->addLayout(field);
    layout->addWidget(error_);
}

void QrWordsField::SetText(const QString& text) {
    if (words_->text() != text) {
        words_->setText(text);
    }
}

QString QrWordsField::Text() const { return words_->text(); }

void QrWordsField::SetOpen(bool open) {
    words_->setEnabled(open);
    readQr_->setEnabled(open);
    if (!open) {
        error_->hide();
    }
}

void QrWordsField::SetTheme(const theme::Theme& theme) {
    readQr_->setIcon(ToolbarIcon(ToolIcon::QrScan, theme::Color(theme, theme::Role::FgLink)));
}

void QrWordsField::CloseForLock() {
    if (!dialog_) {
        return;
    }
    qCDebug(lcQrWords) << name_ << "picture dialog closes at a lock";
    dialog_->disconnect(this);
    dialog_->hide();
    dialog_->deleteLater();
    dialog_ = nullptr;
}

void QrWordsField::OpenFile() {
    if (dialog_) {
        qCDebug(lcQrWords) << name_ << "a picture dialog is open; no second one";
        return;
    }
    auto* dialog = new ForgetfulFileDialog(this, QString::fromUtf8(invites::kReadQr), QDir::homePath());
    dialog->setObjectName(Named(name_, "QrDialog"));
    dialog->setFileMode(QFileDialog::ExistingFile);
    dialog->setNameFilter(QString::fromUtf8(invites::kQrPictures));
    dialog->setOptions(QFileDialog::DontUseNativeDialog);
    dialog->setAttribute(Qt::WA_DeleteOnClose);
    connect(dialog, &QFileDialog::fileSelected, this, &QrWordsField::ReadFile);
    dialog_ = dialog;
    qCDebug(lcQrWords) << name_ << "picture dialog opens";
    dialog->open();
}

void QrWordsField::ReadFile(const QString& path) {
    const QFileInfo info(path);
    if (info.size() > qr::kMaxPictureBytes) {
        qCDebug(lcQrWords) << name_ << "picture refused:" << info.size() << "bytes";
        ShowError(invites::kQrTooBig);
        return;
    }
    QImageReader reader(path);
    const QByteArray format = reader.format();
    if (!QList<QByteArray>{"png", "jpeg", "jpg", "bmp", "gif", "webp"}.contains(format)) {
        qCDebug(lcQrWords) << name_ << "picture refused: format" << format;
        ShowError(invites::kNoQrCode);
        return;
    }
    if (!qr::Fits(reader.size())) {
        qCDebug(lcQrWords) << name_ << "picture refused:" << reader.size();
        ShowError(invites::kQrTooBig);
        return;
    }
    Take(reader.read());
}

void QrWordsField::ReadClipboard() { Take(QGuiApplication::clipboard()->image()); }

void QrWordsField::Take(const QImage& picture) {
    if (!words_->isEnabled()) {
        qCDebug(lcQrWords) << name_ << "picture dropped: the join waits";
        return;
    }
    if (!picture.isNull() && !qr::Fits(picture.size())) {
        qCDebug(lcQrWords) << name_ << "picture refused:" << picture.size();
        ShowError(invites::kQrTooBig);
        return;
    }
    const std::optional<QString> found = qr::Decode(picture);
    if (!found) {
        ShowError(invites::kNoQrCode);
        return;
    }
    error_->hide();
    words_->setText(found->trimmed());
    emit Edited(words_->text());
}

void QrWordsField::ShowError(const char* line) {
    error_->setText(QString::fromUtf8(line));
    error_->show();
}

bool QrWordsField::eventFilter(QObject* watched, QEvent* event) {
    const auto* key =
        watched == words_ && event->type() == QEvent::KeyPress ? dynamic_cast<QKeyEvent*>(event) : nullptr;
    if (key != nullptr && key->matches(QKeySequence::Paste)) {
        const QMimeData* clip = QGuiApplication::clipboard()->mimeData();
        if (clip != nullptr && clip->hasImage() && !clip->hasText()) {
            qCDebug(lcQrWords) << name_ << "a picture pasted into the words";
            Take(QGuiApplication::clipboard()->image());
            return true;
        }
    }
    return QWidget::eventFilter(watched, event);
}

}  
