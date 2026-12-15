
#include "src/ui/messenger/panic_consent_dialog.h"

#include <QDialogButtonBox>
#include <QHBoxLayout>
#include <QHideEvent>
#include <QLabel>
#include <QLoggingCategory>
#include <QPushButton>
#include <QVBoxLayout>

#include <utility>

#include "src/core/events_map.h"
#include "src/core/panic_consent.h"
#include "src/core/store.h"
#include "src/ui/passphrase_field.h"

namespace haoma::desktop {
namespace {

Q_LOGGING_CATEGORY(lcConsentDialog, "haoma.messenger.consent")

constexpr int kGap = 8;
constexpr int kWidth = 520;

QLabel* Words(const QString& text, const char* objectName) {
    auto* label = new QLabel(text);
    label->setObjectName(QLatin1StringView(objectName));
    label->setWordWrap(true);
    return label;
}

QString Utf8(const char* text) { return QString::fromUtf8(text); }

}  

PanicConsentDialog::PanicConsentDialog(const Store* store, Send send, SendPin sendPin, QWidget* parent)
    : QDialog(parent),
      store_(store),
      send_(std::move(send)),
      sendPin_(std::move(sendPin)),
      pin_(new PassphraseField({.changed = {}, .submit = {}, .showToggled = {}},
                               {.pin = true, .placeholder = Utf8(panic_consent::kFieldUnlock)})),
      turnOn_(new QPushButton(Utf8(panic_consent::kAction))),
      cancel_(new QPushButton(QStringLiteral("Cancel"))),
      note_(Words(QString(), "consentNote")) {
    setObjectName(QStringLiteral("panicConsentDialog"));
    setWindowTitle(Utf8(panic_consent::kTitle));
    setFixedWidth(kWidth);

    auto* layout = new QHBoxLayout(this);
    layout->setSpacing(2 * kGap);
    auto* sign = new QLabel(Utf8(panic_consent::kSign));
    sign->setObjectName(QStringLiteral("consentSign"));
    sign->setAlignment(Qt::AlignHCenter | Qt::AlignTop);
    sign->setAccessibleName(QStringLiteral("Danger"));
    layout->addWidget(sign, 0, Qt::AlignTop);

    auto* column = new QVBoxLayout;
    column->setSpacing(kGap);
    column->addWidget(Words(Utf8(panic_consent::kTitle), "consentTitle"));
    column->addWidget(Words(Utf8(panic_consent::kGoes), "consentDanger"));
    column->addWidget(Words(Utf8(panic_consent::kNoQuestion), "consentDanger"));
    column->addWidget(Words(Utf8(panic_consent::kStays), "settingsInfo"));
    column->addSpacing(kGap);
    column->addWidget(Words(Utf8(panic_consent::kFieldUnlock), "settingsLabel"));
    pin_->setObjectName(QStringLiteral("consentPin"));
    column->addWidget(pin_);
    column->addWidget(Words(Utf8(panic_consent::kHintUnlock), "settingsHint"));
    note_->hide();
    column->addWidget(note_);

    auto* buttons = new QDialogButtonBox;
    turnOn_->setObjectName(QStringLiteral("consentTurnOn"));
    turnOn_->setProperty("role", QStringLiteral("danger"));
    turnOn_->setAutoDefault(false);
    cancel_->setObjectName(QStringLiteral("consentCancel"));
    cancel_->setDefault(true);
    buttons->addButton(cancel_, QDialogButtonBox::RejectRole);
    buttons->addButton(turnOn_, QDialogButtonBox::ActionRole);
    connect(cancel_, &QPushButton::clicked, this, &PanicConsentDialog::reject);
    connect(turnOn_, &QPushButton::clicked, this, &PanicConsentDialog::Press);
    column->addSpacing(kGap);
    column->addWidget(buttons);
    layout->addLayout(column, 1);

    Follow();
}

void PanicConsentDialog::Follow() {
    const PanicConsentPart& part = store_->panicConsent;
    const bool waiting = part.step == ConsentStep::PinWanted || part.step == ConsentStep::PinOut;
    pin_->setEnabled(!waiting);
    turnOn_->setEnabled(!waiting);
    if (note_->text() != part.note) {
        note_->setText(part.note);
    }
    note_->setVisible(!part.note.isEmpty());
}

void PanicConsentDialog::CloseQuietly() {
    quiet_ = true;
    qCDebug(lcConsentDialog) << "the run ended; the dialog closes";
    done(QDialog::Accepted);
}

QString PanicConsentDialog::Note() const { return note_->isVisible() ? note_->text() : QString(); }

void PanicConsentDialog::reject() {
    if (!quiet_) {
        qCDebug(lcConsentDialog) << "cancelled";
        quiet_ = true;
        send_(person_actions::kCancelPanicConsent, {});
    }
    QDialog::reject();
}

void PanicConsentDialog::Press() {
    if (store_->panicConsent.step != ConsentStep::Open) {
        return;
    }
    qCDebug(lcConsentDialog) << "turn on pressed";
    send_(person_actions::kTurnOnSelfDestruct, {});
    if (store_->panicConsent.step == ConsentStep::PinWanted) {
        sendPin_(pin_->Text());
    }
    pin_->Clear();
    Follow();
}

void PanicConsentDialog::hideEvent(QHideEvent* event) {
    pin_->Clear();
    QDialog::hideEvent(event);
}

}  
