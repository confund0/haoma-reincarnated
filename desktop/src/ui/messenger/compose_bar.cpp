
#include "src/ui/messenger/compose_bar.h"

#include <QAbstractTextDocumentLayout>
#include <QEvent>
#include <QFontMetricsF>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QLoggingCategory>
#include <QPainter>
#include <QPen>
#include <QPlainTextEdit>
#include <QResizeEvent>
#include <QStyle>
#include <QTextBlock>
#include <QTextDocument>
#include <QTextLayout>
#include <QTimer>
#include <QToolButton>
#include <QVBoxLayout>
#include <QtMath>

#include <algorithm>
#include <array>
#include <cstddef>
#include <optional>
#include <utility>

#include "src/ui/messenger/copy_route.h"
#include "src/ui/messenger/emoji_picker.h"
#include "src/ui/messenger/style_box.h"
#include "src/ui/messenger/styled_text.h"
#include "src/ui/theme/apply.h"
#include "src/ui/theme/themes.h"
#include "src/ui/toolbar_icons.h"

namespace haoma::desktop {
namespace {

Q_LOGGING_CATEGORY(lcCompose, "haoma.messenger.compose")

using theme::Role;

constexpr int kPillMin = 46;
constexpr int kTextPadding = 8;
constexpr int kTextEnd = 14;
constexpr int kButtonIcon = 24;
constexpr int kGap = 6;
constexpr int kEmoji = 32;
constexpr int kEmojiIcon = 22;
constexpr int kEmojiStart = 7;
constexpr double kPickerShare = 0.75;
constexpr double kFromInk = 0.65;
constexpr int kReplyChars = 40;
constexpr int kBannerFont = 11;
constexpr int kBannerClose = 28;
constexpr int kBannerCloseIcon = 18;
constexpr int kBannerTop = 4;

}  

class ComposePill final : public QWidget {
   public:
    ComposePill(const QPlainTextEdit* text, const theme::Theme* theme) : text_(text), theme_(theme) {
        setObjectName(QStringLiteral("messengerComposeField"));
    }

    void SetTheme(const theme::Theme* theme) {
        theme_ = theme;
        update();
    }

    void SetRadius(int radius) {
        radius_ = radius;
        update();
    }

    void SetEditing(bool editing) {
        editing_ = editing;
        update();
    }

   protected:
    void paintEvent(QPaintEvent*  ) override {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        const Role border = editing_ ? Role::FgAccent : (text_->hasFocus() ? Role::FgLink : Role::Divider);
        painter.setPen(QPen(theme::Color(*theme_, border), 1));
        painter.setBrush(theme::Color(*theme_, Role::BgBubbleIn));
        constexpr double kHalfPen = 0.5;
        painter.drawRoundedRect(QRectF(rect()).adjusted(kHalfPen, kHalfPen, -kHalfPen, -kHalfPen), radius_, radius_);
    }

   private:
    const QPlainTextEdit* text_;
    const theme::Theme* theme_;
    int radius_ = kPillMin / 2;
    bool editing_ = false;
};

ComposeBar::ComposeBar(QWidget* parent)
    : QWidget(parent),
      banner_(new QWidget),
      bannerText_(new QLabel),
      bannerClose_(new QToolButton),
      refused_(new QLabel),
      text_(new MarkedTextBox),
      pill_(new ComposePill(text_, &theme::DefaultTheme())),
      emoji_(new QToolButton),
      send_(new QToolButton),
      picker_(new EmojiPicker(this)),
      refit_(new QTimer(this)),
      theme_(&theme::DefaultTheme()) {
    setObjectName(QStringLiteral("messengerCompose"));
    setAttribute(Qt::WA_StyledBackground);

    text_->setObjectName(QStringLiteral("messengerComposeText"));
    text_->setAccessibleName(QStringLiteral("Message"));
    text_->setPlaceholderText(QStringLiteral("Type a message"));
    text_->setFrameShape(QFrame::NoFrame);
    text_->setTabChangesFocus(true);
    text_->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    text_->document()->setDocumentMargin(0);
    text_->installEventFilter(this);
    connect(text_->document(), &QTextDocument::contentsChange, this,
            [this](int position, int  , int added) { FormatEmoji(position, added); });
    connect(text_, &QPlainTextEdit::selectionChanged, this, &ComposeBar::FollowSelection);
    connect(CopyRoute::Install(text_), &CopyRoute::Wanted, this, &ComposeBar::CopyWanted);
    connect(picker_, &EmojiPicker::CopyWanted, this, &ComposeBar::CopyWanted);

    emoji_->setObjectName(QStringLiteral("messengerComposeEmoji"));
    emoji_->setToolTip(QStringLiteral("Emoji"));
    emoji_->setAccessibleName(QStringLiteral("Emoji"));
    emoji_->setFixedSize(kEmoji, kEmoji);
    emoji_->setIconSize(QSize(kEmojiIcon, kEmojiIcon));

    send_->setObjectName(QStringLiteral("messengerComposeSend"));
    send_->setFixedSize(kButton, kButton);
    send_->setIconSize(QSize(kButtonIcon, kButtonIcon));
    emoji_->setFocusPolicy(Qt::NoFocus);
    send_->setFocusPolicy(Qt::NoFocus);

    auto* inside = new QHBoxLayout(pill_);
    inside->setContentsMargins(kEmojiStart, 0, kTextEnd, 0);
    inside->setSpacing(0);
    inside->addWidget(emoji_);
    inside->addWidget(text_, 1);

    banner_->setObjectName(QStringLiteral("messengerComposeBanner"));
    bannerText_->setObjectName(QStringLiteral("messengerBannerText"));
    bannerText_->setTextFormat(Qt::PlainText);
    QFont replyFont = bannerText_->font();
    replyFont.setPixelSize(kBannerFont);
    bannerText_->setFont(replyFont);
    bannerClose_->setObjectName(QStringLiteral("messengerBannerCancel"));
    bannerClose_->setToolTip(QStringLiteral("Cancel reply"));
    bannerClose_->setAccessibleName(QStringLiteral("Cancel reply"));
    bannerClose_->setAutoRaise(true);
    bannerClose_->setFocusPolicy(Qt::NoFocus);
    bannerClose_->setFixedSize(kBannerClose, kBannerClose);
    bannerClose_->setIconSize(QSize(kBannerCloseIcon, kBannerCloseIcon));
    connect(bannerClose_, &QToolButton::clicked, this, &ComposeBar::CancelBanner);
    refused_->setObjectName(QStringLiteral("messengerEditRefused"));
    refused_->setTextFormat(Qt::PlainText);
    refused_->setWordWrap(true);
    refused_->setFont(replyFont);
    refused_->hide();
    auto* lines = new QVBoxLayout;
    lines->setContentsMargins(0, 0, 0, 0);
    lines->setSpacing(0);
    lines->addWidget(bannerText_);
    lines->addWidget(refused_);
    auto* banner = new QHBoxLayout(banner_);
    banner->setContentsMargins(kSideStart, kBannerTop, kSideEnd, 0);
    banner->setSpacing(0);
    banner->addLayout(lines, 1);
    banner->addWidget(bannerClose_);
    banner_->hide();

    auto* row = new QHBoxLayout;
    row->setContentsMargins(kSideStart, kGap, kSideEnd, kGap);
    row->setSpacing(kGap);
    row->addWidget(pill_, 1);
    row->addWidget(send_);
    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);
    layout->addWidget(banner_);
    layout->addLayout(row);

    connect(emoji_, &QToolButton::clicked, this, [this] {
        const QPoint bottomLeft(emoji_->mapToGlobal(QPoint(0, 0)).x(), pill_->mapToGlobal(QPoint(0, 0)).y());
        picker_->Open(emoji_, QRect(bottomLeft, QSize(emoji_->width(), pill_->height())), qRound(y() * kPickerShare));
    });
    connect(picker_, &EmojiPicker::Picked, this, [this](const QString& glyph) {
        if (std::optional<send::ReactPick> react = std::exchange(reactTo_, std::nullopt)) {
            react->emoji = glyph;
            emit ReactPicked(*react);
            return;
        }
        text_->insertPlainText(glyph);
        text_->setFocus();
    });
    picker_->installEventFilter(this);
    connect(text_, &QPlainTextEdit::textChanged, this, &ComposeBar::FollowText);
    connect(text_, &MarkedTextBox::FilePasted, this, &ComposeBar::FilePasted);
    connect(text_, &MarkedTextBox::ImagePasted, this, &ComposeBar::ImagePasted);
    connect(send_, &QToolButton::clicked, this, [this] {
        if (ready_) {
            Submit();
        } else {
            emit AttachWanted();
        }
    });
    connect(text_->document()->documentLayout(), &QAbstractTextDocumentLayout::documentSizeChanged, this,
            &ComposeBar::Fit);
    refit_->setSingleShot(true);
    refit_->setInterval(0);
    connect(refit_, &QTimer::timeout, this, &ComposeBar::Fit);
    text_->viewport()->installEventFilter(this);
    SetReady(false);
    Fit();
}

ComposeBar::~ComposeBar() { delete styleBox_; }

int ComposeBar::TextHeight(const QFont& font, int lines) {
    return qCeil(lines * QFontMetricsF(font).height()) + 1;
}

int ComposeBar::OneLineHeight(const QFont& font) {
    return std::max(kPillMin, TextHeight(font, 1) + (2 * kTextPadding));
}

void ComposeBar::SetTheme(const theme::Theme& theme) {
    theme_ = &theme;
    pill_->SetTheme(theme_);
    picker_->SetTheme(theme);
    PaintIcons();
    PaintFrom();
}

void ComposeBar::SetFrom(const QString& text, const QString& state) {
    if (text == fromText_ && state == fromState_) {
        return;
    }
    fromText_ = text;
    fromState_ = state;
    PaintFrom();
}

void ComposeBar::FocusText() { text_->setFocus(Qt::MouseFocusReason); }

void ComposeBar::SetText(const QString& text) {
    setting_ = true;
    text_->setPlainText(text);
    text_->moveCursor(QTextCursor::End);
    setting_ = false;
}

QString ComposeBar::ReplyLine(const QString& quote) { return QStringLiteral("Reply: ") + Cut(quote); }

QString ComposeBar::EditLine(const QString& before) {
    return QStringLiteral("Editing: ") + (before.isEmpty() ? QStringLiteral("[message deleted]") : Cut(before));
}

QString ComposeBar::Cut(const QString& quote) {
    QString line = quote;
    line.replace(QLatin1Char('\n'), QLatin1Char(' '));
    qsizetype cut = kReplyChars;
    if (line.size() > cut && line.at(cut - 1).isHighSurrogate()) {
        --cut;
    }
    const bool longer = line.size() > cut;
    return line.left(cut) + (longer ? QStringLiteral("…") : QString());
}

void ComposeBar::SetReply(const std::optional<QString>& quote) {
    replyQuote_ = quote;
    FollowBanner();
}

void ComposeBar::SetEdit(const std::optional<EditShown>& edit) {
    if (edit == edit_) {
        return;
    }
    const bool flips = edit.has_value() != edit_.has_value();
    const bool saving = edit.has_value() && edit->saving;
    edit_ = edit;
    text_->setReadOnly(saving);
    FollowBanner();
    if (!flips) {
        return;
    }
    qCDebug(lcCompose) << (edit_ ? "edit mode on" : "edit mode off");
    pill_->SetEditing(edit_.has_value());
    PaintFrom();
    SetReady(ready_);
}

void ComposeBar::FollowBanner() {
    const bool shown = edit_ || replyQuote_;
    if (edit_) {
        bannerText_->setText(EditLine(edit_->before));
        refused_->setText(edit_->refused);
        refused_->setVisible(!edit_->refused.isEmpty());
    } else if (replyQuote_) {
        bannerText_->setText(ReplyLine(*replyQuote_));
        refused_->hide();
    }
    const QString close = edit_ ? QStringLiteral("Cancel edit") : QStringLiteral("Cancel reply");
    bannerClose_->setToolTip(close);
    bannerClose_->setAccessibleName(close);
    if (shown == banner_->isHidden()) {
        qCDebug(lcCompose) << (shown ? "banner shown" : "banner hidden");
        banner_->setVisible(shown);
    }
}

void ComposeBar::CancelBanner() {
    if (edit_) {
        emit EditCancelWanted();
    } else if (replyQuote_) {
        emit ReplyCancelWanted();
    }
}

void ComposeBar::Submit() {
    const QString text = text_->toPlainText();
    if (text.trimmed().isEmpty()) {
        return;
    }
    if (edit_) {
        if (edit_->saving) {
            qCDebug(lcCompose) << "save edit: one is out already; nothing sent";
            return;
        }
        qCDebug(lcCompose) << "save edit";
        emit SaveWanted(text);
        return;
    }
    setting_ = true;
    text_->clear();
    setting_ = false;
    qCDebug(lcCompose) << "send";
    emit SendWanted(text);
}

void ComposeBar::PaintFrom() {
    if (edit_) {
        text_->setPlaceholderText(QStringLiteral("Edit message…"));
    } else {
        text_->setPlaceholderText(fromText_.isEmpty() ? QStringLiteral("Type a message")
                                                      : QStringLiteral("From: ") + fromText_);
    }
    std::optional<Role> shade;
    if (fromState_ == QLatin1StringView("away")) {
        shade = Role::CPresenceAway;
    } else if (fromState_ == QLatin1StringView("busy")) {
        shade = Role::CPresenceBusy;
    }
    if (!shade) {
        text_->setStyleSheet({});
        return;
    }
    const QColor ink = theme::Color(*theme_, *shade);
    const QColor fill = theme::Color(*theme_, Role::BgBubbleIn);
    const auto mix = [](int a, int b) { return qRound((a * kFromInk) + (b * (1 - kFromInk))); };
    const QColor dim(mix(ink.red(), fill.red()), mix(ink.green(), fill.green()), mix(ink.blue(), fill.blue()));
    text_->setStyleSheet(
        QStringLiteral("QPlainTextEdit#messengerComposeText { placeholder-text-color: %1; }").arg(dim.name()));
}

void ComposeBar::ClosePicker() {
    if (picker_->isVisible()) {
        qCDebug(lcCompose) << "emoji picker closed: its box left";
        picker_->close();
    }
}

void ComposeBar::hideEvent(QHideEvent* event) {
    ClosePicker();
    if (styleBox_ != nullptr) {
        styleBox_->hide();
    }
    QWidget::hideEvent(event);
}

void ComposeBar::OpenReact(const ReactOpen& open) {
    reactTo_ = send::ReactPick{.chatId = open.chatId, .msgId = open.msgId, .emoji = {}};
    qCDebug(lcCompose) << "emoji picker opens to react on" << open.msgId;
    picker_->Open(nullptr, open.anchor, qRound(y() * kPickerShare));
}

bool ComposeBar::eventFilter(QObject* watched, QEvent* event) {
    if (watched == picker_ && event->type() == QEvent::Hide && reactTo_) {
        qCDebug(lcCompose) << "emoji picker closed: no reaction on" << reactTo_->msgId;
        reactTo_.reset();
    }
    if (watched == text_ && (event->type() == QEvent::FocusIn || event->type() == QEvent::FocusOut)) {
        pill_->update();
    }
    const auto* key =
        watched == text_ && event->type() == QEvent::KeyPress ? dynamic_cast<const QKeyEvent*>(event) : nullptr;
    if (key != nullptr) {
        const Qt::KeyboardModifiers mods = key->modifiers() & ~Qt::KeypadModifier;
        const bool enter = key->key() == Qt::Key_Return || key->key() == Qt::Key_Enter;
        if (enter && mods == Qt::NoModifier) {
            Submit();
            return true;
        }
        if (enter && mods == Qt::ShiftModifier) {
            text_->insertPlainText(QStringLiteral("\n"));
            return true;
        }
        if (key->key() == Qt::Key_Escape && mods == Qt::NoModifier && !banner_->isHidden()) {
            qCDebug(lcCompose) << (edit_ ? "esc; edit cancel" : "esc; reply cancel");
            CancelBanner();
            return true;
        }
        if (key->key() == Qt::Key_Up && mods == Qt::NoModifier && banner_->isHidden() &&
            text_->document()->isEmpty()) {
            qCDebug(lcCompose) << "up in an empty box; last edit asked";
            emit LastEditWanted();
            return true;
        }
        std::optional<styling::Mark> mark;
        if (mods == Qt::ControlModifier && key->key() == Qt::Key_B) {
            mark = styling::Mark::Bold;
        } else if (mods == Qt::ControlModifier && key->key() == Qt::Key_I) {
            mark = styling::Mark::Italic;
        } else if (mods == Qt::ControlModifier && key->key() == Qt::Key_U) {
            mark = styling::Mark::Underline;
        } else if (mods == (Qt::ControlModifier | Qt::ShiftModifier) && key->key() == Qt::Key_X) {
            mark = styling::Mark::Strike;
        }
        if (mark && text_->textCursor().hasSelection()) {
            ApplyStyle(*mark);
            return true;
        }
    }
    if (watched == text_ && event->type() == QEvent::FocusOut) {
        FollowSelection();
    }
    if (watched == text_ && event->type() == QEvent::FontChange) {
        FormatEmoji(0, text_->document()->characterCount());
    }
    const auto* resize = watched == text_->viewport() ? dynamic_cast<const QResizeEvent*>(event) : nullptr;
    if (resize != nullptr && resize->size().width() != resize->oldSize().width()) {
        refit_->start();
    }
    return QWidget::eventFilter(watched, event);
}

void ComposeBar::Fit() {
    const QFont& font = text_->font();
    double height = 0;
    int lines = 0;
    for (QTextBlock block = text_->document()->begin(); block.isValid() && lines < kMaxLines; block = block.next()) {
        const QTextLayout* layout = block.layout();
        const int count = layout == nullptr ? 0 : layout->lineCount();
        if (count == 0) {
            height += QFontMetricsF(font).height();
            ++lines;
        }
        for (int i = 0; i < count && lines < kMaxLines; ++i, ++lines) {
            height += layout->lineAt(i).height();
        }
    }
    const int text = std::max(TextHeight(font, 1), qCeil(height) + 1);
    text_->setFixedHeight(text);
    const int oneLine = OneLineHeight(text_->font());
    pill_->setFixedHeight(std::max(oneLine, text + (2 * kTextPadding)));
    pill_->SetRadius(oneLine / 2);
}

void ComposeBar::FollowText() {
    const bool ready = !text_->toPlainText().trimmed().isEmpty();
    if (ready != ready_) {
        SetReady(ready);
    }
    if (!setting_) {
        emit Typed(text_->toPlainText());
    }
}

void ComposeBar::FollowSelection() {
    const QTextCursor cursor = text_->textCursor();
    const QString text = text_->document()->toRawText();
    std::array<styling::Toggle, 4> toggles{};
    bool any = false;
    if (cursor.hasSelection() && text_->hasFocus() && isVisible()) {
        for (std::size_t i = 0; i < toggles.size(); ++i) {
            toggles.at(i) = styling::ToggleOf(text, cursor.selectionStart(), cursor.selectionEnd(),
                                              static_cast<styling::Mark>(i));
            any = any || toggles.at(i) != styling::Toggle::None;
        }
    }
    if (!any) {
        if (styleBox_ != nullptr && styleBox_->isVisible()) {
            styleBox_->hide();
        }
        return;
    }
    QWidget* area = window();
    if (styleBox_ == nullptr) {
        styleBox_ = new StyleBox(area);
        connect(styleBox_, &StyleBox::Toggled, this, &ComposeBar::ApplyStyle);
    }
    styleBox_->SetToggles(toggles);
    QTextCursor start = cursor;
    start.setPosition(cursor.selectionStart());
    const QRect line = text_->cursorRect(start);
    styleBox_->PlaceAbove(QRect(text_->viewport()->mapTo(area, line.topLeft()), line.size()));
    styleBox_->show();
}

void ComposeBar::ApplyStyle(styling::Mark mark) {
    QTextCursor cursor = text_->textCursor();
    if (!cursor.hasSelection()) {
        return;
    }
    const QString text = text_->document()->toRawText();
    const styling::Edit edit = styling::ApplyToggle(text, cursor.selectionStart(), cursor.selectionEnd(), mark);
    if (edit.text == text) {
        qCDebug(lcCompose) << "style" << static_cast<int>(mark) << ": no marker fits; nothing changed";
        return;
    }
    qsizetype head = 0;
    while (head < text.size() && head < edit.text.size() && text.at(head) == edit.text.at(head)) {
        ++head;
    }
    qsizetype tail = 0;
    while (tail < text.size() - head && tail < edit.text.size() - head &&
           text.at(text.size() - 1 - tail) == edit.text.at(edit.text.size() - 1 - tail)) {
        ++tail;
    }
    cursor.beginEditBlock();
    cursor.setPosition(static_cast<int>(head));
    cursor.setPosition(static_cast<int>(text.size() - tail), QTextCursor::KeepAnchor);
    cursor.insertText(edit.text.sliced(head, edit.text.size() - head - tail));
    cursor.endEditBlock();
    cursor.setPosition(static_cast<int>(edit.selectionStart));
    cursor.setPosition(static_cast<int>(edit.selectionEnd), QTextCursor::KeepAnchor);
    text_->setTextCursor(cursor);
    qCDebug(lcCompose) << "style" << static_cast<int>(mark) << "toggled";
}

void ComposeBar::FormatEmoji(int position, int length) {
    if (formatting_) {
        return;
    }
    formatting_ = true;
    QTextDocument* document = text_->document();
    const QTextCharFormat emoji = styled_text::EmojiFormat(text_->font(), styled_text::kEmojiScale);
    const QTextBlock last = document->findBlock(position + length);
    for (QTextBlock block = document->findBlock(position); block.isValid(); block = block.next()) {
        QList<QTextLayout::FormatRange> ranges;
        for (const styling::Run& run : styling::EmojiRuns(block.text())) {
            ranges.append({static_cast<int>(run.start), static_cast<int>(run.end - run.start), emoji});
        }
        if (ranges != block.layout()->formats()) {
            block.layout()->setFormats(ranges);
            document->markContentsDirty(block.position(), block.length());
        }
        if (block == last) {
            break;
        }
    }
    formatting_ = false;
}

void ComposeBar::SetReady(bool ready) {
    ready_ = ready;
    qCDebug(lcCompose) << "send button ready" << ready;
    const QString send = edit_ ? QStringLiteral("Save edit") : QStringLiteral("Send");
    const QString name = ready ? send : QStringLiteral("Attach file");
    send_->setToolTip(name);
    send_->setAccessibleName(name);
    send_->setProperty("ready", ready);
    send_->style()->unpolish(send_);
    send_->style()->polish(send_);
    PaintIcons();
}

void ComposeBar::PaintIcons() {
    emoji_->setIcon(ToolbarIcon(ToolIcon::Smile, theme::Color(*theme_, Role::FgSecondary)));
    send_->setIcon(ready_ ? ToolbarIcon(ToolIcon::Send, theme::Color(*theme_, Role::FgOnStatus))
                          : ToolbarIcon(ToolIcon::Plus, theme::Color(*theme_, Role::FgSecondary)));
    bannerClose_->setIcon(ToolbarIcon(ToolIcon::Close, theme::Color(*theme_, Role::FgSecondary)));
    bannerText_->setStyleSheet(QStringLiteral("QLabel#messengerBannerText { color: %1; }")
                              .arg(theme::Color(*theme_, Role::FgAccent).name()));
    refused_->setStyleSheet(QStringLiteral("QLabel#messengerEditRefused { color: %1; }")
                                .arg(theme::Color(*theme_, Role::FgSecondary).name()));
}

}  
