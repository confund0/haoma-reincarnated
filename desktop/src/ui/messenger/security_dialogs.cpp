
#include "src/ui/messenger/security_dialogs.h"

#include <QAction>
#include <QDialogButtonBox>
#include <QElapsedTimer>
#include <QKeyEvent>
#include <QKeyCombination>
#include <QLabel>
#include <QMenu>
#include <QPushButton>
#include <QSet>
#include <QShortcut>
#include <QStackedLayout>
#include <QVBoxLayout>

#include <algorithm>

#include <cstddef>
#include <utility>

#include "src/core/events_map.h"
#include "src/core/secret_text.h"
#include "src/core/store.h"
#include "src/ui/passphrase_field.h"

namespace haoma::desktop {

Q_LOGGING_CATEGORY(lcSecurity, "haoma.security")

namespace {

QString ToQString(std::string_view text) {
    return QString::fromUtf8(text.data(), static_cast<qsizetype>(text.size()));
}

constexpr QLatin1StringView kArmKeysName("coverArmKeys");

const QKeySequence& PanicKeys() {
    static const QKeySequence keys(Qt::CTRL | Qt::SHIFT | Qt::Key_P);
    return keys;
}

const QKeySequence& UnicodeEntryKeys() {
    static const QKeySequence keys(Qt::CTRL | Qt::SHIFT | Qt::Key_U);
    return keys;
}

const QKeySequence& DefaultArmKeys() {
    static const QKeySequence keys(Qt::CTRL | Qt::SHIFT | Qt::Key_L);
    return keys;
}

QString CommonReason(const QString& code) {
    if (code == ToQString(keeper::kCodeResealFailed) || code == ToQString(keeper::kCodeVaultFailed)) {
        return QObject::tr("The vault could not be saved. Nothing changed.");
    }
    if (code == ToQString(keeper::kCodeRestorePending)) {
        return QObject::tr("A restore did not finish. Nothing changed.");
    }
    if (code == ToQString(keeper::kCodeLocked)) {
        return QObject::tr("The app is locked. Nothing changed.");
    }
    return QObject::tr("Not saved.");
}

QStringList CommonReasons() {
    return {CommonReason(ToQString(keeper::kCodeResealFailed)), CommonReason(ToQString(keeper::kCodeRestorePending)),
            CommonReason(ToQString(keeper::kCodeLocked)), CommonReason(QString())};
}

QLabel* Line(const QString& text, const char* name, QWidget* parent) {
    auto* label = new QLabel(text, parent);
    label->setObjectName(QLatin1StringView(name));
    label->setWordWrap(true);
    return label;
}

}  

QKeySequence ArmKeys(const QString& saved) {
    if (saved.isEmpty()) {
        return DefaultArmKeys();
    }
    const QKeySequence keys = QKeySequence::fromString(saved, QKeySequence::PortableText);
    if (keys.count() != 1 || keys[0].key() == Qt::Key_unknown) {
        qCDebug(lcSecurity) << "the saved arm keys are not one key combination; the default holds";
        return DefaultArmKeys();
    }
    return keys;
}

SecurityDialog::SecurityDialog(SecuritySends sends, QWidget* parent) : QDialog(parent), sends_(std::move(sends)) {
    setModal(true);
    setAttribute(Qt::WA_DeleteOnClose);
}

void SecurityDialog::Finish(QWidget* body) {
    auto* layout = new QVBoxLayout(this);
    layout->addWidget(body);
    auto* line = new QWidget(this);
    messageLine_ = new QStackedLayout(line);
    messageLine_->setContentsMargins(0, 0, 0, 0);
    reason_ = Line(QString(), "securityReason", line);
    saving_ = Line(tr("Saving…"), "securitySaving", line);
    for (QLabel* label : {reason_, saving_}) {
        label->setWordWrap(false);
        label->ensurePolished();
        messageLine_->addWidget(label);
    }
    line->setFixedHeight(reason_->fontMetrics().height());
    layout->addWidget(line);
    constexpr int kWidthChars = 48;
    int widest = fontMetrics().averageCharWidth() * kWidthChars;
    const QMargins margins = layout->contentsMargins();
    for (const QString& message : Messages()) {
        widest = std::max(widest, reason_->fontMetrics().horizontalAdvance(message) + margins.left() + margins.right());
    }
    setMinimumWidth(widest);
    buttons_ = new QDialogButtonBox(this);
    save_ = buttons_->addButton(tr("Save"), QDialogButtonBox::AcceptRole);
    save_->setObjectName(QStringLiteral("securitySave"));
    save_->setDefault(true);
    cancel_ = buttons_->addButton(tr("Cancel"), QDialogButtonBox::RejectRole);
    cancel_->setObjectName(QStringLiteral("securityCancel"));
    cancel_->setAutoDefault(false);
    connect(save_, &QPushButton::clicked, this, &SecurityDialog::Save);
    connect(cancel_, &QPushButton::clicked, this, &SecurityDialog::reject);
    layout->addWidget(buttons_);
    FollowReady();
}

void SecurityDialog::FollowReady(const QString& line) {
    if (waiting_.isEmpty()) {
        save_->setEnabled(Ready());
    }
    ShowReason(line);
}

void SecurityDialog::ShowReason(const QString& reason) {
    reason_->setText(reason);
    messageLine_->setCurrentWidget(reason_);
}

void SecurityDialog::ShowDoneOnly() {
    save_->hide();
    cancel_->setText(tr("Close"));
    cancel_->setEnabled(true);
    cancel_->setDefault(true);
    SetControlsEnabled(false);
}

void SecurityDialog::Save() {
    if (!waiting_.isEmpty() || !Ready()) {
        return;
    }
    const QString id = Send();
    if (id.isEmpty()) {
        qCDebug(lcSecurity) << objectName() << "nothing sent";
        ShowReason(tr("Not saved."));
        return;
    }
    qCDebug(lcSecurity) << objectName() << "sent; waits for id" << id;
    waiting_ = id;
    reason_->clear();
    messageLine_->setCurrentWidget(saving_);
    save_->setEnabled(false);
    cancel_->setEnabled(false);
    SetControlsEnabled(false);
}

void SecurityDialog::Follow(const Store& store) {
    if (waiting_.isEmpty() || store.settings.actionAnswerId != waiting_) {
        return;
    }
    waiting_.clear();
    messageLine_->setCurrentWidget(reason_);
    const QString& code = store.settings.actionAnswerCode;
    if (code.isEmpty()) {
        qCDebug(lcSecurity) << objectName() << "done";
        if (Done(store)) {
            accept();
        }
        return;
    }
    qCDebug(lcSecurity) << objectName() << "refused, code" << code;
    cancel_->setEnabled(true);
    SetControlsEnabled(true);
    FollowReady(Reason(code));
}

bool SecurityDialog::Done(const Store&  ) { return true; }

void SecurityDialog::reject() {
    if (!waiting_.isEmpty()) {
        qCDebug(lcSecurity) << objectName() << "close while saving; ignored";
        return;
    }
    QDialog::reject();
}

CredentialDialog::CredentialDialog(Kind kind, SecuritySends sends, QWidget* parent)
    : SecurityDialog(std::move(sends), parent), kind_(kind) {
    const bool pin = kind_ == Kind::Pin;
    setObjectName(pin ? QStringLiteral("changePinDialog") : QStringLiteral("changePassphraseDialog"));
    setWindowTitle(pin ? tr("Change PIN") : tr("Change passphrase"));
    auto* body = new QWidget(this);
    auto* layout = new QVBoxLayout(body);
    layout->setContentsMargins(0, 0, 0, 0);
    if (!pin) {
        QLabel* warning = Line(QStringLiteral("<p align=\"center\"><b>%1</b></p><p>%2</p>")
                                   .arg(tr("Master vault key"),
                                        tr("No recovery if forgotten — vault contents become permanently "
                                           "unreadable.")),
                               "securityWarning", body);
        warning->setTextFormat(Qt::RichText);
        warning->setProperty("status", QStringLiteral("warn"));
        layout->addWidget(warning);
        layout->addWidget(
            Line(tr("Default passphrase is good-girls-go-to-heaven until changed."), "settingsInfo", body));
    }
    const auto field = [this, body, layout, pin](const QString& label, const char* name) {
        layout->addWidget(Line(label, "settingsLabel", body));
        auto* made = new PassphraseField({.changed = [this] { Changed(); }, .submit = {}, .showToggled = {}},
                                         {.pin = pin, .placeholder = {}}, body);
        made->setObjectName(QLatin1StringView(name));
        made->setAccessibleName(label);
        layout->addWidget(made);
        return made;
    };
    current_ = field(pin ? tr("Current PIN") : tr("Current passphrase"), "securityCurrent");
    next_ = field(pin ? tr("New PIN") : tr("New passphrase"), "securityNew");
    repeat_ = field(pin ? tr("Repeat new PIN") : tr("Repeat new passphrase"), "securityRepeat");
    Finish(body);
    current_->setFocus();
}

bool CredentialDialog::Matching() const { return next_->Text().View() == repeat_->Text().View(); }

bool CredentialDialog::Ready() const {
    const std::size_t least = kind_ == Kind::Pin ? 4 : 1;
    return next_->Text().CodePoints() >= least && Matching();
}

QString CredentialDialog::VaultCopyNotUpdated() { return tr("PIN changed; the vault's copy was not updated."); }

QString CredentialDialog::Mismatch() const {
    return kind_ == Kind::Pin ? tr("PINs don't match") : tr("Passphrases don't match");
}

void CredentialDialog::Changed() {
    const bool mismatch = !repeat_->IsEmpty() && !Matching();
    FollowReady(mismatch ? Mismatch() : QString());
}

QStringList CredentialDialog::Messages() const {
    QStringList all = CommonReasons();
    all << Mismatch() << VaultCopyNotUpdated()
        << Reason(ToQString(kind_ == Kind::Pin ? keeper::kCodeWrongPin : keeper::kCodeWrongPassphrase))
        << Reason(ToQString(keeper::kCodeInvalidValue));
    return all;
}

QString CredentialDialog::Send() {
    const bool pin = kind_ == Kind::Pin;
    if (!sends_.change) {
        return {};
    }
    if (sends_.action) {
        sends_.action(pin ? person_actions::kChangeUnlockPin : person_actions::kChangePassphrase, {});
    }
    return sends_.change(pin ? keeper::kChangePin : keeper::kChangePassphrase, current_->Text(), next_->Text());
}

QString CredentialDialog::Reason(const QString& code) const {
    if (code == ToQString(keeper::kCodeWrongPin)) {
        return tr("The current PIN is wrong.");
    }
    if (code == ToQString(keeper::kCodeWrongPassphrase)) {
        return tr("The current passphrase is wrong.");
    }
    if (code == ToQString(keeper::kCodeInvalidValue)) {
        return kind_ == Kind::Pin ? tr("The new PIN must be 4 or more digits.")
                                  : tr("The new passphrase cannot be empty.");
    }
    return CommonReason(code);
}

bool CredentialDialog::Done(const Store& store) {
    if (kind_ == Kind::Pin && !store.settings.actionAnswerVaultCopy) {
        ShowReason(VaultCopyNotUpdated());
        ShowDoneOnly();
        return false;
    }
    return true;
}

void CredentialDialog::SetControlsEnabled(bool enabled) {
    current_->setEnabled(enabled);
    next_->setEnabled(enabled);
    repeat_->setEnabled(enabled);
}

TorPasswordDialog::TorPasswordDialog(SecuritySends sends, QWidget* parent) : SecurityDialog(std::move(sends), parent) {
    setObjectName(QStringLiteral("torPasswordDialog"));
    setWindowTitle(tr("Change Tor password"));
    auto* body = new QWidget(this);
    auto* layout = new QVBoxLayout(body);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->addWidget(Line(tr("New control-port password (leave blank to clear)."), "settingsInfo", body));
    password_ = new PassphraseField({.changed = [this] { FollowReady(); }, .submit = {}, .showToggled = {}},
                                    {.pin = false, .placeholder = tr("(blank to clear)")}, body);
    password_->setObjectName(QStringLiteral("securityNew"));
    password_->setAccessibleName(tr("New control-port password"));
    layout->addWidget(password_);
    Finish(body);
    password_->setFocus();
}

bool TorPasswordDialog::Ready() const { return true; }

QStringList TorPasswordDialog::Messages() const {
    QStringList all = CommonReasons();
    all << Reason(ToQString(keeper::kCodeInvalidValue));
    return all;
}

QString TorPasswordDialog::Send() {
    if (!sends_.secret) {
        return {};
    }
    if (sends_.action) {
        sends_.action(person_actions::kChangeTorPassword, {});
    }
    return sends_.secret(keeper::kWriteTorPassword, password_->Text());
}

QString TorPasswordDialog::Reason(const QString& code) const {
    if (code == ToQString(keeper::kCodeInvalidValue)) {
        return tr("At most 512 bytes, with no control character.");
    }
    return CommonReason(code);
}

void TorPasswordDialog::SetControlsEnabled(bool enabled) { password_->setEnabled(enabled); }

KeysField::KeysField(const QKeySequence& keys, QWidget* parent) : QLineEdit(parent) {
    setReadOnly(true);
    setAttribute(Qt::WA_InputMethodEnabled, false);
    setContextMenuPolicy(Qt::NoContextMenu);
    setAcceptDrops(false);
    setFocusPolicy(Qt::StrongFocus);
    SetKeys(keys);
}

void KeysField::SetKeys(const QKeySequence& keys) {
    keys_ = keys;
    setText(keys_.toString(QKeySequence::NativeText));
    deselect();
    emit KeysChanged();
}

void KeysField::focusInEvent(QFocusEvent* event) {
    QLineEdit::focusInEvent(event);
    deselect();
}

std::optional<QKeyCombination> KeysField::Taken(const QKeyEvent& event) {
    const int key = event.key();
    switch (key) {
        case Qt::Key_Control:
        case Qt::Key_Shift:
        case Qt::Key_Alt:
        case Qt::Key_AltGr:
        case Qt::Key_Meta:
        case Qt::Key_Super_L:
        case Qt::Key_Super_R:
        case Qt::Key_Hyper_L:
        case Qt::Key_Hyper_R:
        case Qt::Key_unknown:
            return std::nullopt;
        default:
            break;
    }
    const Qt::KeyboardModifiers held = event.modifiers() & ~Qt::KeypadModifier;
    const bool plain = (held & ~Qt::ShiftModifier) == Qt::NoModifier;
    if (plain && (key == Qt::Key_Tab || key == Qt::Key_Backtab || key == Qt::Key_Escape)) {
        return std::nullopt;
    }
    return QKeyCombination(held, static_cast<Qt::Key>(key));
}

bool KeysField::event(QEvent* event) {
    if (event->type() == QEvent::ShortcutOverride) {
        const auto* key = dynamic_cast<const QKeyEvent*>(event);
        if (key != nullptr && Taken(*key)) {
            event->accept();
            return true;
        }
    }
    return QLineEdit::event(event);
}

void KeysField::keyPressEvent(QKeyEvent* event) {
    const std::optional<QKeyCombination> taken = Taken(*event);
    if (!taken) {
        if (event->key() == Qt::Key_Escape) {
            event->ignore();
        } else {
            event->accept();
        }
        return;
    }
    event->accept();
    SetKeys(QKeySequence(*taken));
}

UnlockKeysDialog::UnlockKeysDialog(const QString& saved, SecuritySends sends, QWidget* parent)
    : SecurityDialog(std::move(sends), parent), saved_(ArmKeys(saved)) {
    setObjectName(QStringLiteral("unlockKeysDialog"));
    setWindowTitle(tr("Unlock keys"));
    auto* body = new QWidget(this);
    auto* layout = new QVBoxLayout(body);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->addWidget(Line(tr("Enter PIN keys"), "settingsLabel", body));
    edit_ = new KeysField(saved_, body);
    edit_->setObjectName(QStringLiteral("securityKeys"));
    layout->addWidget(edit_);
    layout->addWidget(
        Line(tr("On the cover, press these keys to start entering the unlock PIN in the search field."),
             "settingsInfo", body));
    connect(edit_, &KeysField::KeysChanged, this, &UnlockKeysDialog::KeysChanged);
    Finish(body);
    edit_->setFocus();
}

QString UnlockKeysDialog::TakenBy(const QKeySequence& keys) const {
    if (keys.matches(PanicKeys()) == QKeySequence::ExactMatch) {
        return tr("Panic");
    }
    if (keys.matches(UnicodeEntryKeys()) == QKeySequence::ExactMatch) {
        return tr("the input method");
    }
    const QWidget* top = parentWidget() != nullptr ? parentWidget()->window() : nullptr;
    if (top == nullptr) {
        return {};
    }
    for (const QAction* action : top->findChildren<QAction*>()) {
        for (const QKeySequence& held : action->shortcuts()) {
            if (held.matches(keys) == QKeySequence::ExactMatch) {
                return action->text().remove(QLatin1Char('&'));
            }
        }
    }
    for (const QShortcut* shortcut : top->findChildren<QShortcut*>()) {
        if (shortcut->objectName() != kArmKeysName && shortcut->key().matches(keys) == QKeySequence::ExactMatch) {
            return tr("a shortcut of the window");
        }
    }
    const QList<QMenu*> menus = top->findChildren<QMenu*>();
    QSet<const QAction*> inMenus;
    for (const QMenu* menu : menus) {
        for (const QAction* item : menu->actions()) {
            inMenus.insert(item);
        }
    }
    for (const QMenu* menu : menus) {
        if (!inMenus.contains(menu->menuAction()) &&
            QKeySequence::mnemonic(menu->title()).matches(keys) == QKeySequence::ExactMatch) {
            return tr("the %1 menu").arg(menu->title().remove(QLatin1Char('&')));
        }
    }
    return {};
}

QString UnlockKeysDialog::Refusal() const {
    const QKeySequence& keys = edit_->Keys();
    if (keys.isEmpty()) {
        return {};
    }
    const QKeyCombination combination = keys[0];
    const Qt::KeyboardModifiers held = combination.keyboardModifiers();
    if ((held & (Qt::ControlModifier | Qt::AltModifier | Qt::MetaModifier)) == Qt::NoModifier) {
        return tr("Use Ctrl, Alt or Meta with a key.");
    }
    const QString taken = TakenBy(keys);
    if (!taken.isEmpty()) {
        return tr("These keys are taken by %1.").arg(taken);
    }
    return {};
}

bool UnlockKeysDialog::Ready() const {
    const QKeySequence& keys = edit_->Keys();
    return !keys.isEmpty() && keys != saved_ && refusal_.isEmpty();
}

void UnlockKeysDialog::KeysChanged() {
    QElapsedTimer took;
    took.start();
    refusal_ = Refusal();
    FollowReady(refusal_);
    qCDebug(lcSecurity) << "arm keys changed; refused" << !refusal_.isEmpty() << "checked in" << took.elapsed()
                        << "ms";
}

QString UnlockKeysDialog::Send() {
    if (!sends_.keeper) {
        return {};
    }
    const QKeySequence& keys = edit_->Keys();
    const QString text = keys == DefaultArmKeys() ? QString() : keys.toString(QKeySequence::PortableText);
    const QJsonObject args{{QStringLiteral("arm_keys"), text}};
    if (sends_.action) {
        sends_.action(person_actions::kChangeUnlockKeys, args);
    }
    return sends_.keeper(keeper::kWriteUnlockKeys, args);
}

QString UnlockKeysDialog::Reason(const QString& code) const {
    if (code == ToQString(keeper::kCodeInvalidValue)) {
        return tr("These keys cannot be saved.");
    }
    if (code == ToQString(keeper::kCodeVaultFailed)) {
        return tr("The keys could not be saved. Nothing changed.");
    }
    return CommonReason(code);
}

void UnlockKeysDialog::SetControlsEnabled(bool enabled) { edit_->setEnabled(enabled); }

QStringList UnlockKeysDialog::Messages() const {
    QStringList takers{tr("Panic"), tr("the input method"), tr("a shortcut of the window")};
    if (const QWidget* top = parentWidget() != nullptr ? parentWidget()->window() : nullptr) {
        for (const QAction* action : top->findChildren<QAction*>()) {
            if (!action->shortcuts().isEmpty()) {
                takers << action->text().remove(QLatin1Char('&'));
            }
        }
        for (const QMenu* menu : top->findChildren<QMenu*>()) {
            takers << tr("the %1 menu").arg(menu->title().remove(QLatin1Char('&')));
        }
    }
    QStringList all = CommonReasons();
    all << tr("Use Ctrl, Alt or Meta with a key.") << Reason(ToQString(keeper::kCodeInvalidValue))
        << Reason(ToQString(keeper::kCodeVaultFailed));
    for (const QString& taker : std::as_const(takers)) {
        all << tr("These keys are taken by %1.").arg(taker);
    }
    return all;
}

}  
