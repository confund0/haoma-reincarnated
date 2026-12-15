
#include "src/ui/messenger/wipe_block.h"

#include <QHBoxLayout>
#include <QHideEvent>
#include <QLabel>
#include <QLineEdit>
#include <QLoggingCategory>
#include <QPushButton>
#include <QVBoxLayout>

#include <utility>

#include "src/core/events_map.h"
#include "src/core/store.h"
#include "src/core/wipe.h"
#include "src/ui/passphrase_field.h"

namespace haoma::desktop {
namespace {

Q_LOGGING_CATEGORY(lcWipeBlock, "haoma.messenger.wipe")

constexpr int kGap = 6;
constexpr int kBlockGap = 14;

QLabel* Words(const QString& text, const char* objectName) {
    auto* label = new QLabel(text);
    label->setObjectName(QLatin1StringView(objectName));
    label->setWordWrap(true);
    return label;
}

QString Utf8(const char* text) { return QString::fromUtf8(text); }

}  

WipeBlock::WipeBlock(const Store* store, Send send, SendPin sendPin, int indent, QWidget* parent)
    : QWidget(parent),
      store_(store),
      send_(std::move(send)),
      sendPin_(std::move(sendPin)),
      pin_(new PassphraseField({.changed = [this] { Follow(); }, .submit = {}, .showToggled = {}},
                               {.pin = true, .placeholder = Utf8(wipe::kFieldUnlock)})),
      word_(new QLineEdit),
      button_(new QPushButton(Utf8(wipe::kAction))),
      note_(Words(QString(), "wipeNote")) {
    setObjectName(QStringLiteral("wipeBlock"));
    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(kGap);
    const auto indented = [layout, indent](QWidget* widget, bool stretch = true) {
        auto* row = new QHBoxLayout;
        row->setContentsMargins(0, 0, 0, 0);
        row->addSpacing(indent);
        row->addWidget(widget, stretch ? 1 : 0);
        if (!stretch) {
            row->addStretch(1);
        }
        layout->addLayout(row);
    };

    indented(Words(Utf8(wipe::kBodyGoes), "wipeDanger"));
    for (const char* item : wipe::kBodyItems) {
        indented(Words(QStringLiteral("- ") + Utf8(item), "wipeItem"));
    }
    indented(Words(Utf8(wipe::kBodyNoUndo), "wipeDanger"));
    layout->addSpacing(kGap);
    indented(Words(Utf8(wipe::kBodyStays), "settingsInfo"));
    indented(Words(Utf8(wipe::kBodySavedFiles), "settingsHint"));
    layout->addSpacing(kBlockGap);

    layout->addWidget(Words(Utf8(wipe::kFieldUnlock), "settingsLabel"));
    pin_->setObjectName(QStringLiteral("wipePin"));
    indented(pin_);
    indented(Words(Utf8(wipe::kHintUnlock), "settingsHint"));
    layout->addSpacing(kGap);

    layout->addWidget(Words(Utf8(wipe::kFieldWord), "settingsLabel"));
    word_->setObjectName(QStringLiteral("wipeWord"));
    word_->setPlaceholderText(Utf8(wipe::kConfirmWord));
    word_->setContextMenuPolicy(Qt::NoContextMenu);
    connect(word_, &QLineEdit::returnPressed, this, &WipeBlock::Press);
    indented(word_);
    layout->addSpacing(kBlockGap);

    button_->setObjectName(QStringLiteral("wipeButton"));
    button_->setProperty("role", QStringLiteral("danger"));
    connect(button_, &QPushButton::clicked, this, &WipeBlock::Press);
    indented(button_, false);

    note_->hide();
    indented(note_);

    Follow();
}

void WipeBlock::Follow() {
    const WipePart& part = store_->wipe;
    const bool busy = wipe::Busy(part);
    pin_->setEnabled(!busy);
    word_->setEnabled(!busy);
    button_->setEnabled(!busy);
    if (note_->text() != part.note) {
        note_->setText(part.note);
    }
    note_->setVisible(!part.note.isEmpty());
}

QString WipeBlock::Note() const { return note_->isVisible() ? note_->text() : QString(); }

void WipeBlock::Press() {
    if (wipe::Busy(store_->wipe)) {
        return;
    }
    const QString word = word_->text();
    qCDebug(lcWipeBlock) << "erase pressed";
    send_(person_actions::kWipe, {{QStringLiteral("word"), word}});
    if (store_->wipe.step == WipeStep::PinWanted) {
        sendPin_(pin_->Text());
    }
    ClearFields();
    Follow();
}

void WipeBlock::ClearFields() {
    pin_->Clear();
    word_->clear();
}

void WipeBlock::hideEvent(QHideEvent* event) {
    ClearFields();
    QWidget::hideEvent(event);
}

}  
