#include "src/ui/messenger/attach_dialog.h"

#include <QBuffer>
#include <QByteArray>
#include <QDialogButtonBox>
#include <QFile>
#include <QFileInfo>
#include <QImage>
#include <QImageReader>
#include <QKeyEvent>
#include <QLabel>
#include <QLatin1StringView>
#include <QMimeDatabase>
#include <QPixmap>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QVBoxLayout>

#include <algorithm>

#include "src/core/bubble_text.h"
#include "src/core/image_decode.h"
#include "src/core/withheld_text.h"

namespace haoma::desktop {
namespace attach {
namespace {

constexpr QLatin1StringView kJpeg("image/jpeg");
constexpr QLatin1StringView kPng("image/png");
constexpr QLatin1StringView kWebp("image/webp");
constexpr double kStripOnly = 0.95;
constexpr qsizetype kMaxExtension = 5;

}  

bool Compressible(const QString& mime) { return mime == kJpeg || mime == kPng || mime == kWebp; }

bool ShowsToggle(const QString& mime, qint64 size) { return Compressible(mime) && size >= kMinToggleBytes; }

bool KeepsMetadata(const QString& mime) {
    return mime.startsWith(QLatin1StringView("image/")) && !Compressible(mime);
}

std::optional<qint64> EstimateBytes(qint64 size, QSize dims) {
    const int longEdge = std::max(dims.width(), dims.height());
    if (size <= 0 || longEdge <= 0) {
        return std::nullopt;
    }
    if (longEdge <= kDaemonLongEdge) {
        return static_cast<qint64>(static_cast<double>(size) * kStripOnly);
    }
    const double ratio = static_cast<double>(kDaemonLongEdge) / longEdge;
    return static_cast<qint64>(static_cast<double>(size) * ratio * ratio);
}

QString ExtensionLabel(const QString& name) {
    const qsizetype dot = name.lastIndexOf(QLatin1Char('.'));
    if (dot <= 0 || dot >= name.size() - 1) {
        return QStringLiteral("FILE");
    }
    return name.mid(dot + 1).toUpper().left(kMaxExtension);
}

QString SubtitleOf(const Subtitle& subtitle) {
    const QString mime = subtitle.mime.isEmpty() ? QStringLiteral("unknown") : subtitle.mime;
    const QString size = subtitle.compressed && subtitle.estimate && *subtitle.estimate > 0
                             ? QStringLiteral("~") + bubble::HumanBytes(subtitle.estimate.value_or(0))
                             : bubble::HumanBytes(subtitle.size);
    return size + QStringLiteral(" · ") + mime;
}

}  

namespace {

constexpr int kPictureSide = 320;
constexpr int kCaptionLines = 3;
constexpr int kCaptionPadding = 12;

QSize DimsOf(const QByteArray& bytes, const QString& mime) {
    const QByteArray format = mime == QLatin1StringView("image/jpeg")  ? QByteArray("jpeg")
                              : mime == QLatin1StringView("image/png") ? QByteArray("png")
                              : mime == QLatin1StringView("image/webp")
                                  ? QByteArray("webp")
                                  : QByteArray();
    if (format.isEmpty()) {
        return {};
    }
    QBuffer buffer;
    buffer.setData(bytes);
    QImageReader reader(&buffer, format);
    reader.setAutoDetectImageFormat(false);
    const log::WithheldText withheld;
    return reader.size();
}

}  

AttachDialog::AttachDialog(const Pick& pick, const theme::Theme& theme, QWidget* parent)
    : InWindowPopup(theme, parent),
      pick_(pick),
      details_(new QLabel(this)),
      toggle_(new QPushButton(this)),
      caption_(new QPlainTextEdit(this)) {
    setObjectName(QStringLiteral("attachDialog"));
    setAccessibleName(pick.label);
    const QFileInfo info(pick.path);
    size_ = info.size();
    const QMimeType type = info.isFile() ? QMimeDatabase().mimeTypeForFile(pick.path, QMimeDatabase::MatchContent)
                                         : QMimeType();
    if (type.isValid() && !type.isDefault()) {
        mime_ = type.name();
    }

    auto* layout = new QVBoxLayout(Panel());
    auto* title = new QLabel(pick.label, this);
    title->setObjectName(QStringLiteral("attachTitle"));
    layout->addWidget(title);

    QImage image;
    const bool decodes = attach::Compressible(mime_) || mime_ == QLatin1StringView("image/gif");
    if (decodes && info.isFile() && size_ <= files::kMaxSendBytes) {
        QFile file(pick.path);
        if (file.open(QIODevice::ReadOnly)) {
            QByteArray bytes = file.read(files::kMaxSendBytes + 1);
            dims_ = DimsOf(bytes, mime_);
            image = image_decode::Decode(bytes, mime_, kPictureSide);
            bytes.fill('\0');
        }
    }
    auto* picture = new QLabel(this);
    picture->setObjectName(QStringLiteral("attachPicture"));
    picture->setAlignment(Qt::AlignCenter);
    if (image.isNull()) {
        picture->setText(attach::ExtensionLabel(info.fileName()));
        picture->setProperty("placeholder", true);
    } else {
        picture->setPixmap(QPixmap::fromImage(image));
    }
    layout->addWidget(picture);

    auto* name = new QLabel(info.fileName(), this);
    name->setObjectName(QStringLiteral("attachName"));
    name->setTextFormat(Qt::PlainText);
    name->setWordWrap(true);
    layout->addWidget(name);
    details_->setObjectName(QStringLiteral("attachDetails"));
    layout->addWidget(details_);

    toggle_->setObjectName(QStringLiteral("attachSizeToggle"));
    toggle_->setFlat(true);
    toggle_->setVisible(attach::ShowsToggle(mime_, size_));
    connect(toggle_, &QPushButton::clicked, this, [this] {
        compressed_ = !compressed_;
        FollowToggle();
    });
    layout->addWidget(toggle_);

    if (attach::KeepsMetadata(mime_)) {
        auto* metadata = new QLabel(QStringLiteral("This picture keeps its metadata (place, time, camera). "
                                                   "Remove it before sending if it is sensitive."),
                                    this);
        metadata->setObjectName(QStringLiteral("attachMetadata"));
        metadata->setWordWrap(true);
        layout->addWidget(metadata);
    }

    caption_->setObjectName(QStringLiteral("attachCaption"));
    caption_->setPlaceholderText(QStringLiteral("Add a caption…"));
    caption_->setTabChangesFocus(true);
    caption_->setFixedHeight((caption_->fontMetrics().lineSpacing() * kCaptionLines) + kCaptionPadding);
    layout->addWidget(caption_);

    auto* buttons = new QDialogButtonBox(this);
    buttons->addButton(QDialogButtonBox::Cancel);
    send_ = buttons->addButton(QStringLiteral("Send attachment"), QDialogButtonBox::AcceptRole);
    send_->setObjectName(QStringLiteral("attachSend"));
    SetDefaultButton(send_);
    caption_->installEventFilter(this);
    connect(buttons, &QDialogButtonBox::rejected, this, &InWindowPopup::Close);
    connect(buttons, &QDialogButtonBox::accepted, this, [this] {
        const bool compressed = !toggle_->isVisibleTo(this) || compressed_;
        emit SendWanted({.chatId = pick_.chatId,
                         .path = pick_.path,
                         .caption = caption_->toPlainText(),
                         .compressed = compressed});
        Close();
    });
    layout->addWidget(buttons);
    FollowToggle();
}

bool AttachDialog::eventFilter(QObject* watched, QEvent* event) {
    const auto* key = dynamic_cast<const QKeyEvent*>(event);
    if (watched == caption_ && key != nullptr && event->type() == QEvent::KeyPress &&
        (key->key() == Qt::Key_Return || key->key() == Qt::Key_Enter) &&
        (key->modifiers() & Qt::ShiftModifier) == 0) {
        send_->click();
        return true;
    }
    return InWindowPopup::eventFilter(watched, event);
}

void AttachDialog::FollowToggle() {
    toggle_->setText(compressed_ ? QStringLiteral("size: compressed (click for original)")
                                 : QStringLiteral("size: original (click for compressed)"));
    const bool compressed = !toggle_->isVisibleTo(this) || compressed_;
    const std::optional<qint64> estimate =
        attach::Compressible(mime_) ? attach::EstimateBytes(size_, dims_) : std::nullopt;
    details_->setText(
        attach::SubtitleOf({.mime = mime_, .size = size_, .estimate = estimate, .compressed = compressed}));
}

}  
