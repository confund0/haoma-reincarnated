
#include "src/ui/passphrase_field.h"

#include <QClipboard>
#include <QFocusEvent>
#include <QFontMetrics>
#include <QGuiApplication>
#include <QKeyEvent>
#include <QKeySequence>
#include <QMouseEvent>
#include <QPainter>
#include <QPalette>
#include <QStyle>
#include <QStyleOption>
#include <QTextLayout>
#include <QToolButton>

#include <algorithm>
#include <cstdlib>
#include <iterator>

#include "src/ui/toolbar_icons.h"
#include "src/ui/typed_key.h"

namespace haoma::desktop {

Q_LOGGING_CATEGORY(lcPassphraseField, "haoma.passphrase")

namespace {

constexpr int kHorizontalMargin = 8;
constexpr int kVerticalMargin = 4;
constexpr int kMinimumWidthChars = 20;
constexpr int kCaretWidth = 1;
constexpr QChar kBulletChar(0x2022);
constexpr int kShowInset = 2;
constexpr int kShowIconPercent = 70;
constexpr int kPercent = 100;

bool AllTypable(const QString& text) {
    for (qsizetype i = 0; i < text.size(); ++i) {
        const QChar unit = text.at(i);
        char32_t code = unit.unicode();
        if (unit.isHighSurrogate() && i + 1 < text.size() && text.at(i + 1).isLowSurrogate()) {
            code = QChar::surrogateToUcs4(unit, text.at(i + 1));
            ++i;
        }
        if (!Typable(code)) {
            return false;
        }
    }
    return true;
}

void LayOutOneLine(QTextLayout& layout) {
    layout.beginLayout();
    layout.createLine();
    layout.endLayout();
}

}  

PassphraseField::PassphraseField(Hooks hooks, QWidget* parent) : PassphraseField(std::move(hooks), Options{}, parent) {}

PassphraseField::PassphraseField(Hooks hooks, Options options, QWidget* parent)
    : QWidget(parent),
      hooks_(std::move(hooks)),
      options_(std::move(options)),
      text_(options_.pin ? SecretText::kPinBytes : SecretText::kPassphraseBytes),
      show_(new QToolButton(this)) {
    if (options_.placeholder.isEmpty()) {
        options_.placeholder = options_.pin ? tr("PIN") : tr("Passphrase");
    }
    setObjectName(QStringLiteral("passphraseField"));
    setFocusPolicy(Qt::StrongFocus);
    setAttribute(Qt::WA_InputMethodEnabled, false);
    setContextMenuPolicy(Qt::NoContextMenu);
    setAcceptDrops(false);
    show_->setObjectName(QStringLiteral("passphraseShow"));
    show_->setFocusPolicy(Qt::NoFocus);
    show_->setAutoRaise(true);
    show_->setCursor(Qt::ArrowCursor);
    connect(show_, &QToolButton::clicked, this, [this] {
        SetShown(!shown_);
        qCDebug(lcPassphraseField) << (shown_ ? "shown" : "hidden");
        if (hooks_.showToggled) {
            hooks_.showToggled();
        }
    });
    SetShown(false);
}

void PassphraseField::SetShown(bool shown) {
    shown_ = shown;
    show_->setIcon(ToolbarIcon(shown_ ? ToolIcon::Eye : ToolIcon::EyeOff));
    if (options_.pin) {
        show_->setToolTip(shown_ ? tr("Hide PIN") : tr("Show PIN"));
    } else {
        show_->setToolTip(shown_ ? tr("Hide passphrase") : tr("Show passphrase"));
    }
    update();
}

bool PassphraseField::Takes(const QString& text) const {
    if (!options_.pin) {
        return true;
    }
    return std::ranges::all_of(text, [](QChar c) { return c >= QLatin1Char('0') && c <= QLatin1Char('9'); });
}

int PassphraseField::TextRoom() const {
    return std::max(0, show_->x() - kHorizontalMargin - kCaretWidth);
}

void PassphraseField::resizeEvent(QResizeEvent* event) {
    QWidget::resizeEvent(event);
    const int side = std::max(0, height() - (2 * kShowInset));
    show_->setGeometry(width() - side - kShowInset, kShowInset, side, side);
    const int icon = (side * kShowIconPercent) / kPercent;
    show_->setIconSize(QSize(icon, icon));
}

void PassphraseField::Clear() {
    text_.Clear();
    caret_ = 0;
    scroll_ = 0;
    update();
}

bool PassphraseField::IsEmpty() const {
    return text_.IsEmpty();
}

std::vector<int> PassphraseField::CaretStops() const {
    std::vector<int> stops;
    const std::size_t count = text_.CodePoints();
    stops.reserve(count + 1);
    if (!shown_) {
        const int bulletAdvance = std::max(1, QFontMetrics(font()).horizontalAdvance(kBulletChar));
        for (std::size_t i = 0; i <= count; ++i) {
            stops.push_back(static_cast<int>(i) * bulletAdvance);
        }
        return stops;
    }
    QString plain = QString::fromUtf8(text_.View());
    {
        QTextLayout layout(plain, font());
        LayOutOneLine(layout);
        const QTextLine line = layout.lineAt(0);
        stops.push_back(qRound(line.cursorToX(0)));
        for (qsizetype i = 0; i < plain.size();) {
            i += plain.at(i).isHighSurrogate() && i + 1 < plain.size() ? 2 : 1;
            stops.push_back(qRound(line.cursorToX(static_cast<int>(i))));
        }
    }
    plain.fill(QChar(u'\0'));
    return stops;
}

void PassphraseField::KeepCaretInView(const std::vector<int>& stops) {
    const int room = TextRoom();
    const int caret = stops.at(caret_);
    const int wide = std::ranges::max(stops);
    scroll_ = std::clamp(scroll_, caret - room, caret);
    scroll_ = std::clamp(scroll_, 0, std::max(0, wide - room));
}

bool PassphraseField::InsertAtCaret(QStringView text) {
    const std::size_t before = text_.CodePoints();
    if (!text_.Insert(caret_, text)) {
        return false;
    }
    caret_ += text_.CodePoints() - before;
    Changed();
    return true;
}

void PassphraseField::Changed() {
    update();
    if (hooks_.changed) {
        hooks_.changed();
    }
}

bool PassphraseField::MoveCaret(const QKeyEvent& event) {
    const Qt::KeyboardModifiers modifiers = event.modifiers() & ~Qt::KeypadModifier;
    const bool plain = modifiers == Qt::NoModifier;
    if (!plain && modifiers != Qt::ControlModifier) {
        return false;
    }
    const std::size_t end = text_.CodePoints();
    switch (event.key()) {
        case Qt::Key_Left:
            caret_ = plain && caret_ > 0 ? caret_ - 1 : 0;
            break;
        case Qt::Key_Right:
            caret_ = plain ? std::min(caret_ + 1, end) : end;
            break;
        case Qt::Key_Home:
            caret_ = 0;
            break;
        case Qt::Key_End:
            caret_ = end;
            break;
        default:
            return false;
    }
    update();
    return true;
}

void PassphraseField::mousePressEvent(QMouseEvent* event) {
    if (event->button() != Qt::LeftButton) {
        QWidget::mousePressEvent(event);
        return;
    }
    event->accept();
    const std::vector<int> stops = CaretStops();
    const int x = qRound(event->position().x()) - kHorizontalMargin + scroll_;
    const auto nearest = std::ranges::min_element(stops, {}, [x](int stop) { return std::abs(stop - x); });
    caret_ = static_cast<std::size_t>(std::distance(stops.begin(), nearest));
    update();
}

QSize PassphraseField::sizeHint() const {
    const QFontMetrics metrics(font());
    const int height = metrics.height() + 2 * kVerticalMargin;
    const int width = (metrics.horizontalAdvance(kBulletChar) * kMinimumWidthChars) + (2 * kHorizontalMargin) + height;
    return QSize(width, height);
}

void PassphraseField::Submit() {
    if (text_.IsEmpty()) {
        return;
    }
    if (hooks_.submit) {
        hooks_.submit(text_);
    }
    Clear();
}

void PassphraseField::keyPressEvent(QKeyEvent* event) {
    if (event->key() == Qt::Key_Return || event->key() == Qt::Key_Enter) {
        if (!hooks_.submit) {
            event->ignore();
            return;
        }
        event->accept();
        Submit();
        return;
    }
    if (event->key() == Qt::Key_Backspace) {
        event->accept();
        if (caret_ > 0) {
            --caret_;
            text_.RemoveAt(caret_);
            Changed();
        }
        return;
    }
    if (event->matches(QKeySequence::Delete)) {
        event->accept();
        if (caret_ < text_.CodePoints()) {
            text_.RemoveAt(caret_);
            Changed();
        }
        return;
    }
    if (MoveCaret(*event)) {
        event->accept();
        return;
    }
    if (event->matches(QKeySequence::Paste)) {
        event->accept();
        QString clipped = QGuiApplication::clipboard()->text();
        while (clipped.endsWith(QLatin1Char('\n')) || clipped.endsWith(QLatin1Char('\r'))) {
            clipped.chop(1);
        }
        const bool typable = AllTypable(clipped);
        const bool taken = typable && Takes(clipped);
        const bool inserted = taken && !clipped.isEmpty() && InsertAtCaret(clipped);
        if (!typable) {
            qCDebug(lcPassphraseField) << "a paste with a control character; dropped";
        } else if (!taken) {
            qCDebug(lcPassphraseField) << "a paste with a character that is not a digit; dropped";
        } else if (!clipped.isEmpty() && !inserted) {
            qCDebug(lcPassphraseField) << "a paste past" << Capacity() << "bytes; dropped";
        }
        clipped.fill(QChar(u'\0'));
        return;
    }
    if (TypesText(*event)) {
        event->accept();
        if (!Takes(event->text())) {
            qCDebug(lcPassphraseField) << "a key that is not a digit; dropped";
        } else if (!InsertAtCaret(event->text())) {
            qCDebug(lcPassphraseField) << "a key past" << Capacity() << "bytes; dropped";
        }
        return;
    }
    event->ignore();
}

void PassphraseField::paintEvent(QPaintEvent*  ) {
    QPainter painter(this);
    QStyleOption opt;
    opt.initFrom(this);
    style()->drawPrimitive(QStyle::PE_Widget, &opt, &painter, this);

    const QFontMetrics metrics(font());
    const int baseline = (height() + metrics.ascent() - metrics.descent()) / 2;
    const QColor text = palette().color(foregroundRole());
    const std::vector<int> stops = CaretStops();
    KeepCaretInView(stops);
    const int start = kHorizontalMargin - scroll_;
    painter.setClipRect(kHorizontalMargin, 0, TextRoom() + kCaretWidth, height());
    if (text_.IsEmpty()) {
        painter.setPen(palette().color(QPalette::PlaceholderText));
        painter.drawText(kHorizontalMargin, baseline, options_.placeholder);
    } else if (shown_) {
        painter.setPen(text);
        QString plain = QString::fromUtf8(text_.View());
        {
            QTextLayout layout(plain, font());
            LayOutOneLine(layout);
            layout.draw(&painter, QPointF(start, baseline - layout.lineAt(0).ascent()));
        }
        plain.fill(QChar(u'\0'));
    } else {
        painter.setPen(text);
        for (std::size_t i = 0; i + 1 < stops.size(); ++i) {
            painter.drawText(start + stops.at(i), baseline, QString(kBulletChar));
        }
    }
    if (hasFocus()) {
        painter.fillRect(start + stops.at(caret_), kVerticalMargin, kCaretWidth, height() - (2 * kVerticalMargin), text);
    }
}

void PassphraseField::focusInEvent(QFocusEvent* event) {
    QWidget::focusInEvent(event);
    update();
}

void PassphraseField::focusOutEvent(QFocusEvent* event) {
    QWidget::focusOutEvent(event);
    update();
}

QVariant PassphraseField::inputMethodQuery(Qt::InputMethodQuery  ) const {
    return QVariant();
}

}  
