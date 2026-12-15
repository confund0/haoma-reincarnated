
#include "src/ui/messenger/timeline_list.h"

#include <QAbstractItemView>
#include <QAbstractTextDocumentLayout>
#include <QPalette>
#include <QFontDatabase>
#include <QFontMetrics>
#include <QIcon>
#include <QPainter>
#include <QPainterPath>
#include <QRect>
#include <QSet>
#include <QTextCharFormat>
#include <QTextCursor>
#include <QTextDocument>
#include <QTextLayout>
#include <QTextOption>

#include <algorithm>
#include <cmath>
#include <optional>

#include "src/core/timeline.h"
#include "src/ui/messenger/compose_bar.h"
#include "src/ui/messenger/styled_text.h"
#include "src/ui/theme/apply.h"
#include "src/ui/theme/roles.h"
#include "src/ui/theme/themes.h"
#include "src/ui/toolbar_icons.h"

namespace haoma::desktop {
namespace {

using bubble::Look;
using bubble::Tone;
using theme::Role;

constexpr int kRowPadEndMin = 4;
constexpr int kRowPadY = 2;
constexpr int kBubblePadX = 10;
constexpr int kBubblePadY = 6;
constexpr qreal kBubbleRadius = 12;
constexpr qreal kPulseAlpha = 0x66 / 255.0;
constexpr double kBubbleShare = 0.7;
constexpr int kFooterGap = 2;
constexpr int kFooterSpace = 4;
constexpr int kCaptionGap = 4;
constexpr int kImageMaxHeight = 360;
constexpr qreal kImageRadius = 8;
constexpr int kIconGap = 4;
constexpr int kPillLift = 6;
constexpr int kPillGap = 4;
constexpr int kPillPadX = 8;
constexpr int kPillPadY = 2;
constexpr int kSystemPadX = 24;
constexpr int kSystemPadY = 4;
constexpr int kFailedPadX = 12;
constexpr int kFailedPadY = 2;
constexpr int kChipMin = 28;
constexpr int kChipStripe = 3;
constexpr int kChipPadX = 8;
constexpr int kChipPadY = 4;
constexpr int kChipLines = 3;
constexpr int kChipGap = 4;
constexpr qreal kChipRadius = 6;
constexpr double kSmallScale = 0.8;

QFont Scaled(QFont font, const QFont& base) {
    if (base.pointSizeF() > 0) {
        font.setPointSizeF(base.pointSizeF() * kSmallScale);
    } else {
        font.setPixelSize(std::max(1, qRound(base.pixelSize() * kSmallScale)));
    }
    return font;
}

QFont SmallFont(const QFont& base) { return Scaled(base, base); }

QFont SystemFont(const QFont& base) { return Scaled(QFontDatabase::systemFont(QFontDatabase::FixedFont), base); }

QFont NameFont(const QFont& base) {
    QFont font = base;
    font.setWeight(QFont::Medium);
    return font;
}

Role RoleOf(Tone tone, bool onBubble) {
    switch (tone) {
        case Tone::Plain:
            return Role::FgPrimary;
        case Tone::Dim:
            return onBubble ? Role::FgSecondary : Role::FgDim;
        case Tone::Accent:
            return Role::FgAccent;
        case Tone::Good:
            return Role::FgOk;
        case Tone::Purple:
            return Role::FgMirrored;
        case Tone::Bad:
            return Role::FgBad;
    }
    return Role::FgPrimary;
}

bool IsMine(const TimelineRow& row) { return row.direction == kDirectionOut; }

struct Quote {
    QString msgId;
    QString text;
};

std::optional<Quote> QuoteOf(const TimelineRow& row, Look look) {
    if (look != Look::Text || row.kind != QLatin1StringView("text") || row.deletedAt > 0) {
        return std::nullopt;
    }
    const QJsonObject reply = row.body.value(QLatin1StringView("reply_to")).toObject();
    const QString msgId = reply.value(QLatin1StringView("msg_id")).toString();
    if (msgId.isEmpty()) {
        return std::nullopt;
    }
    return Quote{.msgId = msgId, .text = reply.value(QLatin1StringView("text")).toString()};
}

QString ChipText(const Quote& quote) { return quote.text.isEmpty() ? QStringLiteral("(empty)") : quote.text; }

QStringList ChipLines(const QString& text, const QFont& font, int width) {
    QString flat = text.trimmed();
    flat.replace(QLatin1Char('\n'), QChar::LineSeparator);
    QTextLayout layout(flat, font);
    QTextOption option;
    option.setWrapMode(QTextOption::WrapAtWordBoundaryOrAnywhere);
    layout.setTextOption(option);
    QStringList lines;
    layout.beginLayout();
    for (QTextLine line = layout.createLine(); line.isValid() && lines.size() < kChipLines;
         line = layout.createLine()) {
        line.setLineWidth(width);
        const QString shown = flat.mid(line.textStart(), line.textLength()).trimmed();
        if (lines.size() == kChipLines - 1 && !flat.mid(line.textStart() + line.textLength()).trimmed().isEmpty()) {
            lines.append(QFontMetrics(font).elidedText(shown + QStringLiteral("…"), Qt::ElideRight, width));
            break;
        }
        lines.append(shown);
    }
    layout.endLayout();
    return lines;
}

bool Edited(const TimelineRow& row) { return row.editedAt > 0 && row.deletedAt <= 0; }

QString DocumentText(const TimelineRow& row, Look look) {
    switch (look) {
        case Look::Text:
            return bubble::BodyText(row);
        case Look::File:
            return row.body.value(QLatin1StringView("caption")).toString();
        case Look::Deleted:
        case Look::DecryptFailed:
        case Look::PeerTooOld:
            return bubble::NoticeText(look, row);
        case Look::System:
        case Look::None:
            break;
    }
    return {};
}

Role TextRole(Look look) {
    switch (look) {
        case Look::Deleted:
        case Look::PeerTooOld:
            return Role::FgSecondary;
        case Look::DecryptFailed:
            return Role::FgBad;
        case Look::Text:
        case Look::File:
        case Look::System:
        case Look::None:
            break;
    }
    return Role::FgPrimary;
}

Role FillOf(const TimelineRow& row, Look look) {
    if (look == Look::DecryptFailed || look == Look::PeerTooOld) {
        return Role::BgBubbleFailed;
    }
    return IsMine(row) ? Role::BgBubbleOut : Role::BgBubbleIn;
}

QString Key(const TimelineRow& row) {
    return row.msgId.isEmpty() ? QStringLiteral("seq:%1").arg(row.recvSeq) : TimelineModel::MsgKey(row.msgId);
}

struct FooterPiece {
    QString text;
    Role role;
    bool italic = false;
    bool joined = false;
};

QList<FooterPiece> FooterOf(const TimelineRow& row) {
    QList<FooterPiece> pieces;
    pieces.append({.text = bubble::TimeOfDay(row.displayTs), .role = Role::FgSecondary});
    if (Edited(row)) {
        pieces.append({.text = QStringLiteral("(edited)"), .role = Role::FgSecondary, .italic = true});
    }
    const QList<bubble::GlyphPiece> glyph = bubble::DeliveryGlyph(row);
    for (qsizetype i = 0; i < glyph.size(); ++i) {
        pieces.append({.text = glyph.at(i).text, .role = RoleOf(glyph.at(i).tone, true), .joined = i > 0});
    }
    return pieces;
}

QFont PieceFont(const QFont& small, const FooterPiece& piece) {
    QFont font = small;
    font.setItalic(piece.italic);
    return font;
}

int SpaceBefore(const QList<FooterPiece>& pieces, qsizetype i) {
    return i > 0 && !pieces.at(i).joined ? kFooterSpace : 0;
}

int FooterWidth(const QList<FooterPiece>& pieces, const QFont& small) {
    int width = 0;
    for (qsizetype i = 0; i < pieces.size(); ++i) {
        width += SpaceBefore(pieces, i) + QFontMetrics(PieceFont(small, pieces.at(i))).horizontalAdvance(pieces.at(i).text);
    }
    return width;
}

}  

QString TimelineModel::MsgKey(const QString& msgId) { return QStringLiteral("msg:") + msgId; }

TimelineModel::TimelineModel(const TimelinePart* timeline, QObject* parent)
    : QAbstractListModel(parent), timeline_(timeline) {}

void TimelineModel::Show(const QString& chatId) {
    beginResetModel();
    chatId_ = chatId;
    Take();
    endResetModel();
}

bool TimelineModel::Follow() {
    const auto chat = timeline_->chats.constFind(chatId_);
    if (chat == timeline_->chats.cend() ? held_ == ChatTimeline{} : held_ == *chat) {
        return false;
    }
    beginResetModel();
    Take();
    endResetModel();
    return true;
}

void TimelineModel::Take() {
    rows_.clear();
    keys_.clear();
    failedLines_.clear();
    renamed_.clear();
    reactions_.clear();
    held_ = {};
    const auto chat = timeline_->chats.constFind(chatId_);
    if (chatId_.isEmpty() || chat == timeline_->chats.cend()) {
        return;
    }
    held_ = *chat;
    for (const TimelineRow& row : chat->rows) {
        if (bubble::LookOf(row) == Look::None) {
            continue;
        }
        rows_.append(row);
        keys_.append(Key(row));
        failedLines_.append(QString());
    }
    for (const PendingText& text : chat->pending) {
        rows_.append(bubble::RowOfPending(text));
        const QString serialKey = QStringLiteral("pending:%1").arg(text.serial);
        if (text.msgId.isEmpty()) {
            keys_.append(serialKey);
        } else {
            keys_.append(MsgKey(text.msgId));
            renamed_.insert(serialKey, keys_.last());
        }
        failedLines_.append(bubble::FailedLine(text));
    }
    for (const PendingFile& file : chat->files) {
        rows_.append(bubble::RowOfPendingFile(file));
        keys_.append(QStringLiteral("sending:") + file.requestId);
        failedLines_.append(bubble::FailedLine(file));
    }
    reactions_ = chat->reactions;
}

QStringList TimelineModel::TextsOut() const {
    QStringList texts;
    for (const PendingText& text : held_.pending) {
        if (text.msgId.isEmpty() && text.failReason.isEmpty()) {
            texts.append(text.text);
        }
    }
    return texts;
}

int TimelineModel::rowCount(const QModelIndex& parent) const {
    return parent.isValid() ? 0 : static_cast<int>(rows_.size());
}

QVariant TimelineModel::data(const QModelIndex& index, int role) const {
    if (!index.isValid() || index.row() >= rows_.size() || (role != Qt::DisplayRole && role != Qt::AccessibleTextRole)) {
        return {};
    }
    const TimelineRow& row = rows_.at(index.row());
    const Look look = bubble::LookOf(row);
    switch (look) {
        case Look::System:
            return bubble::SystemLineOf(row).text;
        case Look::File:
            return bubble::FileStripOf(row).name;
        case Look::Text:
        case Look::Deleted:
        case Look::DecryptFailed:
        case Look::PeerTooOld:
        case Look::None:
            break;
    }
    return DocumentText(row, look);
}

QList<bubble::Pill> TimelineModel::PillsAt(int row) const {
    const TimelineRow& at = rows_.at(row);
    if (at.msgId.isEmpty() || at.deletedAt > 0) {
        return {};
    }
    return bubble::PillsOf(reactions_, at.msgId);
}

struct BubbleDelegate::Shape {
    Look look = Look::None;
    QRect line;
    QRect bubble;
    QRect name;
    QRect details;
    QRect image;
    Chip chip;
    QRect text;
    int maxText = 0;
    QRect footer;
    QRect failed;
    QList<QRect> pills;
    int height = 0;
};

struct BubbleDelegate::Cached {
    QTextDocument document;
    QString text;
    Look look = Look::None;
    int width = -1;
};

BubbleDelegate::BubbleDelegate(const TimelineModel* model, const QAbstractItemView* view, QObject* parent)
    : QStyledItemDelegate(parent), model_(model), view_(view), theme_(&theme::DefaultTheme()) {
    connect(model, &QAbstractItemModel::modelReset, this, &BubbleDelegate::ForgetLeftRows);
}

BubbleDelegate::~BubbleDelegate() = default;

void BubbleDelegate::ForgetLeftRows() {
    const QSet<QString> held(model_->Keys().cbegin(), model_->Keys().cend());
    documents_.removeIf([&held](const auto& entry) { return !held.contains(entry.key()); });
}

int BubbleDelegate::ViewWidth() const { return view_->viewport()->width(); }

int BubbleDelegate::StartPad() const {
    return std::max(0, ComposeBar::kSideStart - view_->viewport()->geometry().left());
}

int BubbleDelegate::EndPad() const {
    const int outside = view_->width() - (view_->viewport()->geometry().right() + 1);
    return std::max(kRowPadEndMin, ComposeBar::kButtonCentre - outside);
}

int BubbleDelegate::OneLineHeight(const QFont& font) {
    return (2 * kRowPadY) + (2 * kBubblePadY) + QFontMetrics(font).height() + kFooterGap +
           QFontMetrics(SmallFont(font)).height();
}

QTextDocument* BubbleDelegate::Document(int row, const QFont& font, int width) const {
    if (font != documentFont_) {
        documents_.clear();
        documentFont_ = font;
    }
    const TimelineRow& at = model_->At(row);
    const Look look = bubble::LookOf(at);
    const QString text = DocumentText(at, look);
    std::shared_ptr<Cached>& cached = documents_[model_->Keys().at(row)];
    if (cached == nullptr || cached->text != text || cached->look != look) {
        cached = std::make_shared<Cached>();
        cached->text = text;
        cached->look = look;
        QTextDocument& document = cached->document;
        document.setDocumentMargin(0);
        document.setDefaultFont(font);
        if (look == Look::Text) {
            styled_text::Build(document, text, font, theme::Color(*theme_, Role::FgLinkBubble));
        } else {
            QTextCharFormat format;
            format.setFontItalic(look == Look::Deleted);
            if (look == Look::DecryptFailed) {
                format.setFontWeight(QFont::Bold);
            }
            QTextCursor cursor(&document);
            cursor.insertText(text, format);
        }
    }
    if (cached->width != width) {
        QTextDocument& document = cached->document;
        document.setTextWidth(width);
        const qreal ideal = std::ceil(document.idealWidth());
        if (ideal < width) {
            document.setTextWidth(ideal);
        }
        cached->width = width;
    }
    return &cached->document;
}

void BubbleDelegate::SetTheme(const theme::Theme& theme) {
    if (&theme != theme_) {
        documents_.clear();
    }
    theme_ = &theme;
}

QString BubbleDelegate::LinkAt(const QFont& font, int row, const QPoint& pos) const {
    const Shape shape = ShapeOf(font, row);
    if (shape.text.isNull() || !shape.text.contains(pos)) {
        return {};
    }
    const QTextDocument* document = Document(row, font, shape.maxText);
    return document->documentLayout()->anchorAt(pos - shape.text.topLeft());
}

QString BubbleDelegate::ChipAt(const QFont& font, int row, const QPoint& pos) const {
    if (!ChipOf(font, row).place.contains(pos)) {
        return {};
    }
    const TimelineRow& at = model_->At(row);
    return QuoteOf(at, bubble::LookOf(at)).value_or(Quote{}).msgId;
}

BubbleDelegate::Chip BubbleDelegate::ChipOf(const QFont& font, int row) const { return ShapeOf(font, row).chip; }

const QImage* BubbleDelegate::ImageOf(const QString& msgId) const {
    if (images_ == nullptr || msgId.isEmpty()) {
        return nullptr;
    }
    const auto image = images_->constFind(msgId);
    return image == images_->cend() || image->isNull() ? nullptr : &*image;
}

const QPixmap& BubbleDelegate::ScaledOf(const QString& msgId, const QImage& image, QSize size, qreal ratio) const {
    Scaled& scaled = scaled_[msgId];
    const QSize device = (QSizeF(size) * ratio).toSize();
    if (scaled.cacheKey != image.cacheKey() || scaled.pixmap.size() != device) {
        scaled.cacheKey = image.cacheKey();
        scaled.pixmap = QPixmap::fromImage(image.scaled(device, Qt::IgnoreAspectRatio, Qt::SmoothTransformation));
        scaled.pixmap.setDevicePixelRatio(ratio);
    }
    return scaled.pixmap;
}

void BubbleDelegate::ForgetGoneImages() {
    for (auto it = scaled_.begin(); it != scaled_.end();) {
        if (images_ == nullptr || !images_->contains(it.key())) {
            it = scaled_.erase(it);
        } else {
            ++it;
        }
    }
}

QString BubbleDelegate::ImageAt(const QFont& font, int row, const QPoint& pos) const {
    return ShapeOf(font, row).image.contains(pos) ? model_->At(row).msgId : QString();
}

QString BubbleDelegate::PillAt(const QFont& font, int row, const QPoint& pos) const {
    const Shape shape = ShapeOf(font, row);
    const QList<bubble::Pill> pills = model_->PillsAt(row);
    for (qsizetype i = 0; i < pills.size() && i < shape.pills.size(); ++i) {
        if (shape.pills.at(i).contains(pos)) {
            return pills.at(i).emoji;
        }
    }
    return {};
}

const QTextDocument* BubbleDelegate::TextDocument(const QFont& font, int row) const {
    const Shape shape = ShapeOf(font, row);
    if (shape.look != Look::Text || shape.text.isNull()) {
        return nullptr;
    }
    return Document(row, font, shape.maxText);
}

QRect BubbleDelegate::TextPlace(const QFont& font, int row) const {
    const Shape shape = ShapeOf(font, row);
    return shape.look == Look::Text ? shape.text : QRect();
}

QRect BubbleDelegate::BubblePlace(const QFont& font, int row) const {
    const Shape shape = ShapeOf(font, row);
    return shape.look == Look::Text || shape.look == Look::File ? shape.bubble : QRect();
}

QString BubbleDelegate::CopyText(int row) const {
    const TimelineRow& at = model_->At(row);
    return bubble::LookOf(at) == Look::Text ? DocumentText(at, Look::Text) : QString();
}

BubbleDelegate::Shape BubbleDelegate::ShapeOf(const QFont& font, int row) const {
    const TimelineRow& at = model_->At(row);
    Shape shape;
    shape.look = bubble::LookOf(at);
    const int viewWidth = ViewWidth();
    if (shape.look == Look::System) {
        const int height = QFontMetrics(SystemFont(font)).height();
        shape.line = QRect(kSystemPadX, kSystemPadY, std::max(0, viewWidth - (2 * kSystemPadX)), height);
        shape.height = height + (2 * kSystemPadY);
        return shape;
    }

    const int startPad = StartPad();
    const int endPad = EndPad();
    const int maxBubble = std::max(2 * kBubblePadX + 1, std::min(static_cast<int>(viewWidth * kBubbleShare),
                                                                 viewWidth - startPad - endPad));
    const int maxContent = maxBubble - (2 * kBubblePadX);
    shape.maxText = maxContent;
    const QFontMetrics nameMetrics(NameFont(font));
    const QFontMetrics smallMetrics(SmallFont(font));
    int content = 0;
    int y = kBubblePadY;

    const QImage* image = shape.look == Look::File ? ImageOf(at.msgId) : nullptr;
    if (image != nullptr) {
        const double ratio = static_cast<double>(image->height()) / std::max(1, image->width());
        int width = std::min(maxContent, image->width());
        int height = static_cast<int>(std::lround(width * ratio));
        if (height > kImageMaxHeight) {
            height = kImageMaxHeight;
            width = static_cast<int>(std::lround(height / ratio));
        }
        shape.image = QRect(kBubblePadX, y, std::max(1, width), std::max(1, height));
        content = shape.image.width();
        y += shape.image.height();
    } else if (shape.look == Look::File) {
        const bubble::FileStrip strip = bubble::FileStripOf(at);
        const int icon = nameMetrics.height();
        const int nameWidth = std::min(maxContent, icon + kIconGap + nameMetrics.horizontalAdvance(strip.name));
        shape.name = QRect(kBubblePadX, y, nameWidth, nameMetrics.height());
        content = nameWidth;
        y += nameMetrics.height();
        if (!strip.details.isEmpty()) {
            const int detailsWidth = std::min(maxContent, smallMetrics.horizontalAdvance(strip.details));
            shape.details = QRect(kBubblePadX, y, detailsWidth, smallMetrics.height());
            content = std::max(content, detailsWidth);
            y += smallMetrics.height();
        }
    }
    const std::optional<Quote> quote = QuoteOf(at, shape.look);
    int chipLinesHeight = 0;
    if (quote) {
        shape.chip.font = SmallFont(font);
        const int textWidth = maxContent - kChipStripe - (2 * kChipPadX);
        shape.chip.lines = ChipLines(ChipText(*quote), shape.chip.font, std::max(1, textWidth));
        const QFontMetricsF metrics(shape.chip.font);
        int widest = 0;
        for (const QString& line : shape.chip.lines) {
            widest = std::max(widest, static_cast<int>(std::ceil(metrics.horizontalAdvance(line))));
        }
        chipLinesHeight = static_cast<int>(shape.chip.lines.size()) * smallMetrics.height();
        const int height = std::max(kChipMin, chipLinesHeight + (2 * kChipPadY));
        shape.chip.place = QRect(kBubblePadX, y, 0, height);
        content = std::min(maxContent, widest + kChipStripe + (2 * kChipPadX));
        y += height + kChipGap;
    }
    if (!DocumentText(at, shape.look).isEmpty()) {
        if (shape.look == Look::File) {
            y += kCaptionGap;
        }
        const QTextDocument* document = Document(row, font, maxContent);
        const QSize size(static_cast<int>(std::ceil(document->textWidth())),
                         static_cast<int>(std::ceil(document->size().height())));
        shape.text = QRect(QPoint(kBubblePadX, y), size);
        content = std::max(content, size.width());
        y += size.height();
    }
    y += kFooterGap;
    const int footerWidth = std::min(maxContent, FooterWidth(FooterOf(at), SmallFont(font)));
    shape.footer = QRect(kBubblePadX, y, footerWidth, smallMetrics.height());
    content = std::max(content, footerWidth);
    y += smallMetrics.height() + kBubblePadY;

    const int bubbleWidth = content + (2 * kBubblePadX);
    const int left = IsMine(at) ? viewWidth - endPad - bubbleWidth : startPad;
    shape.bubble = QRect(left, kRowPadY, bubbleWidth, y);
    if (quote) {
        QRect& place = shape.chip.place;
        place.setWidth(content);
        const int linesTop = place.top() + ((place.height() - chipLinesHeight) / 2);
        shape.chip.inside = QRect(place.left() + kChipStripe + kChipPadX, linesTop,
                                  content - kChipStripe - (2 * kChipPadX), chipLinesHeight);
    }
    for (QRect* part :
         {&shape.name, &shape.details, &shape.image, &shape.chip.place, &shape.chip.inside, &shape.text,
          &shape.footer}) {
        if (!part->isNull()) {
            part->translate(left, kRowPadY);
        }
    }
    int bottom = shape.bubble.bottom() + 1;

    const QString failed = model_->FailedLineAt(row);
    if (!failed.isEmpty()) {
        const int advance = static_cast<int>(std::ceil(QFontMetricsF(SmallFont(font)).horizontalAdvance(failed))) + 1;
        const int width = std::min(maxBubble - (2 * kFailedPadX), advance);
        const int failedLeft = IsMine(at) ? shape.bubble.right() + 1 - kFailedPadX - width : left + kFailedPadX;
        shape.failed = QRect(failedLeft, bottom + kFailedPadY, width, smallMetrics.height());
        bottom = shape.failed.bottom() + 1 + kFailedPadY;
    }

    const QList<bubble::Pill> pills = model_->PillsAt(row);
    if (!pills.isEmpty()) {
        const QFontMetrics pillMetrics(font);
        const int pillHeight = pillMetrics.height() + (2 * kPillPadY);
        int x = 0;
        int top = 0;
        int blockWidth = 0;
        for (const bubble::Pill& pill : pills) {
            const int width =
                std::max(pillHeight, pillMetrics.horizontalAdvance(bubble::PillText(pill)) + (2 * kPillPadX));
            if (x > 0 && x + width > maxBubble) {
                x = 0;
                top += pillHeight + kPillGap;
            }
            shape.pills.append(QRect(x, top, width, pillHeight));
            x += width + kPillGap;
            blockWidth = std::max(blockWidth, x - kPillGap);
        }
        const int blockLeft = IsMine(at) ? shape.bubble.right() + 1 - blockWidth : shape.bubble.left();
        for (QRect& pill : shape.pills) {
            pill.translate(blockLeft, bottom - kPillLift);
        }
        bottom = shape.pills.last().bottom() + 1;
    }
    shape.height = bottom + kRowPadY;
    return shape;
}

void BubbleDelegate::paint(QPainter* painter, const QStyleOptionViewItem& option, const QModelIndex& index) const {
    const TimelineRow& at = model_->At(index.row());
    const Shape shape = ShapeOf(option.font, index.row());
    const theme::Theme& colours = *theme_;
    painter->save();
    painter->setRenderHint(QPainter::Antialiasing);
    painter->setClipRect(option.rect);
    painter->translate(option.rect.topLeft());

    if (shape.look == Look::System) {
        const bubble::SystemLine line = bubble::SystemLineOf(at);
        const QFont font = SystemFont(option.font);
        painter->setFont(font);
        painter->setPen(theme::Color(colours, RoleOf(line.tone, false)));
        Qt::Alignment side = Qt::AlignHCenter;
        if (line.side == bubble::Side::Mine) {
            side = Qt::AlignRight;
        } else if (line.side == bubble::Side::Theirs) {
            side = Qt::AlignLeft;
        }
        const QString text = QFontMetrics(font).elidedText(line.text, Qt::ElideRight, shape.line.width());
        painter->drawText(shape.line, static_cast<int>((side | Qt::AlignVCenter).toInt()), text);
        painter->restore();
        return;
    }

    painter->setPen(Qt::NoPen);
    painter->setBrush(theme::Color(colours, FillOf(at, shape.look)));
    painter->drawRoundedRect(shape.bubble, kBubbleRadius, kBubbleRadius);

    if (const QImage* image = shape.image.isNull() ? nullptr : ImageOf(at.msgId); image != nullptr) {
        painter->save();
        QPainterPath rounded;
        rounded.addRoundedRect(shape.image, kImageRadius, kImageRadius);
        painter->setClipPath(rounded, Qt::IntersectClip);
        const qreal ratio = painter->device() != nullptr ? painter->device()->devicePixelRatioF() : 1.0;
        painter->drawPixmap(shape.image, ScaledOf(at.msgId, *image, shape.image.size(), ratio));
        painter->restore();
    } else if (shape.look == Look::File) {
        const bubble::FileStrip strip = bubble::FileStripOf(at);
        const QFont name = NameFont(option.font);
        const int icon = shape.name.height();
        const QColor text = theme::Color(colours, Role::FgPrimary);
        ToolbarIcon(ToolIcon::Attach, text).paint(painter, QRect(shape.name.topLeft(), QSize(icon, icon)));
        const QRect nameRect = shape.name.adjusted(icon + kIconGap, 0, 0, 0);
        painter->setFont(name);
        painter->setPen(text);
        painter->drawText(nameRect, Qt::AlignLeft | Qt::AlignVCenter,
                          QFontMetrics(name).elidedText(strip.name, Qt::ElideMiddle, nameRect.width()));
        if (!shape.details.isNull()) {
            const QFont small = SmallFont(option.font);
            painter->setFont(small);
            painter->setPen(theme::Color(colours, RoleOf(strip.tone, true)));
            painter->drawText(shape.details, Qt::AlignLeft | Qt::AlignVCenter,
                              QFontMetrics(small).elidedText(strip.details, Qt::ElideRight, shape.details.width()));
        }
    }

    const BubbleDelegate::Chip& chip = shape.chip;
    if (!chip.place.isNull()) {
        painter->save();
        QPainterPath rounded;
        rounded.addRoundedRect(chip.place, kChipRadius, kChipRadius);
        painter->setClipPath(rounded);
        painter->setPen(Qt::NoPen);
        painter->setBrush(theme::Color(colours, IsMine(at) ? Role::BgReplyChipOut : Role::BgReplyChipIn));
        painter->drawRoundedRect(chip.place, kChipRadius, kChipRadius);
        painter->setBrush(theme::Color(colours, Role::FgAccent));
        painter->drawRect(QRect(chip.place.topLeft(), QSize(kChipStripe, chip.place.height())));
        painter->setFont(chip.font);
        painter->setPen(theme::Color(colours, Role::FgSecondary));
        const int lineHeight = QFontMetrics(chip.font).height();
        for (qsizetype i = 0; i < chip.lines.size(); ++i) {
            const QRect lineRect(chip.inside.left(), chip.inside.top() + (static_cast<int>(i) * lineHeight),
                                 chip.inside.width(), lineHeight);
            painter->drawText(lineRect, Qt::AlignLeft | Qt::AlignVCenter, chip.lines.at(i));
        }
        painter->restore();
    }

    if (!shape.text.isNull()) {
        QTextDocument* document = Document(index.row(), option.font, shape.maxText);
        QAbstractTextDocumentLayout::PaintContext context;
        context.palette.setColor(QPalette::Text, theme::Color(colours, TextRole(shape.look)));
        if (selectedStart_ < selectedEnd_ && selectedEnd_ < document->characterCount() &&
            model_->Keys().value(index.row()) == selectedKey_) {
            QAbstractTextDocumentLayout::Selection selected;
            selected.cursor = QTextCursor(document);
            selected.cursor.setPosition(selectedStart_);
            selected.cursor.setPosition(selectedEnd_, QTextCursor::KeepAnchor);
            selected.format.setBackground(theme::Color(colours, Role::SelBg));
            selected.format.setForeground(theme::Color(colours, Role::SelFg));
            context.selections.append(selected);
        }
        painter->save();
        painter->translate(shape.text.topLeft());
        document->documentLayout()->draw(painter, context);
        painter->restore();
    }

    const QFont small = SmallFont(option.font);
    int x = shape.footer.left();
    const QList<FooterPiece> pieces = FooterOf(at);
    for (qsizetype i = 0; i < pieces.size(); ++i) {
        const FooterPiece& piece = pieces.at(i);
        const QFont font = PieceFont(small, piece);
        x += SpaceBefore(pieces, i);
        painter->setFont(font);
        painter->setPen(theme::Color(colours, piece.role));
        const int width = QFontMetrics(font).horizontalAdvance(piece.text);
        painter->drawText(QRect(x, shape.footer.top(), width, shape.footer.height()), Qt::AlignLeft | Qt::AlignVCenter,
                          piece.text);
        x += width;
    }

    if (!shape.failed.isNull()) {
        painter->setFont(small);
        painter->setPen(theme::Color(colours, RoleOf(Tone::Bad, false)));
        const QString failed = model_->FailedLineAt(index.row());
        painter->drawText(shape.failed, Qt::AlignLeft | Qt::AlignVCenter,
                          QFontMetrics(small).elidedText(failed, Qt::ElideRight, shape.failed.width()));
    }

    if (pulse_ > 0 && model_->Keys().value(index.row()) == pulseKey_) {
        QColor overlay = theme::Color(colours, Role::CWarn);
        overlay.setAlphaF(static_cast<float>(kPulseAlpha * pulse_));
        painter->setPen(Qt::NoPen);
        painter->setBrush(overlay);
        painter->drawRoundedRect(shape.bubble, kBubbleRadius, kBubbleRadius);
    }

    const QList<bubble::Pill> pills = model_->PillsAt(index.row());
    painter->setFont(option.font);
    for (qsizetype i = 0; i < pills.size() && i < shape.pills.size(); ++i) {
        const QRect& rect = shape.pills.at(i);
        painter->setPen(Qt::NoPen);
        painter->setBrush(theme::Color(colours, pills.at(i).mine ? Role::BgBubbleOut : Role::BgBubbleIn));
        const qreal round = qreal(rect.height()) / 2;
        painter->drawRoundedRect(rect, round, round);
        painter->setPen(theme::Color(colours, Role::FgPrimary));
        painter->drawText(rect, Qt::AlignCenter, bubble::PillText(pills.at(i)));
    }
    painter->restore();
}

QSize BubbleDelegate::sizeHint(const QStyleOptionViewItem& option, const QModelIndex& index) const {
    return {ViewWidth(), ShapeOf(option.font, index.row()).height};
}

}  
