
#include "src/ui/messenger/settings_page.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDir>
#include <QEvent>
#include <QFileDialog>
#include <QFrame>
#include <QHBoxLayout>
#include <QJsonValue>
#include <QLabel>
#include <QLineEdit>
#include <QLoggingCategory>
#include <QPushButton>
#include <QScrollArea>
#include <QSignalBlocker>
#include <QSpinBox>
#include <QStackedWidget>
#include <QStyle>
#include <QToolButton>
#include <QUrl>
#include <QValidator>
#include <QVBoxLayout>

#include <algorithm>
#include <cstddef>
#include <limits>
#include <utility>

#include "src/core/chat_details.h"
#include "src/core/events_map.h"
#include "src/core/settings_draft.h"
#include "src/core/store.h"
#include "src/core/wipe.h"
#include "src/ui/forgetful_file_dialog.h"
#include "src/ui/messenger/copy_route.h"
#include "src/ui/messenger/linked_devices_page.h"
#include "src/ui/messenger/panic_consent_dialog.h"
#include "src/ui/messenger/retention_box.h"
#include "src/ui/messenger/wipe_block.h"

namespace haoma::desktop {
namespace {

Q_LOGGING_CATEGORY(lcSettingsPage, "haoma.messenger.settings")

namespace sd = settings_draft;

constexpr int kPad = 16;
constexpr int kGap = 6;
constexpr int kBodyWidth = 560;
constexpr int kColumnWidth = 220;
constexpr int kMarkWidth = 3;
constexpr int kBlockGap = 14;

QString ToQString(std::string_view text) {
    return QString::fromUtf8(text.data(), static_cast<qsizetype>(text.size()));
}

class NickValidator final : public QValidator {
   public:
    using QValidator::QValidator;

    State validate(QString& input, int& pos) const override {
        pos = static_cast<int>(chatdetails::WithoutControls(input.left(pos)).size());
        input = chatdetails::WithoutControls(input);
        return chatdetails::NickFits(input) ? Acceptable : Invalid;
    }
};

class WheelOnlyWhenFocused final : public QObject {
   public:
    using QObject::QObject;

    static void Guard(QWidget* control) {
        control->setFocusPolicy(Qt::StrongFocus);
        control->installEventFilter(new WheelOnlyWhenFocused(control));
    }

   protected:
    bool eventFilter(QObject* watched, QEvent* event) override {
        if (event->type() == QEvent::Wheel) {
            const auto* control = qobject_cast<QWidget*>(watched);
            if (control != nullptr && !control->hasFocus()) {
                event->ignore();
                return true;
            }
        }
        return QObject::eventFilter(watched, event);
    }
};

QLabel* Words(const QString& text, const char* objectName) {
    auto* label = new QLabel(text);
    label->setObjectName(QLatin1StringView(objectName));
    label->setWordWrap(true);
    return label;
}

QFrame* Divider() {
    auto* line = new QFrame;
    line->setObjectName(QStringLiteral("settingsDivider"));
    line->setFrameShape(QFrame::NoFrame);
    line->setFixedHeight(1);
    line->setAttribute(Qt::WA_StyledBackground);
    return line;
}

QWidget* InfoRow(const QString& text) {
    auto* row = new QWidget;
    row->setObjectName(QStringLiteral("settingsRow"));
    auto* layout = new QHBoxLayout(row);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->addSpacing(kMarkWidth + kGap);
    layout->addWidget(Words(text, "settingsInfo"), 1);
    return row;
}

void SetFlag(QWidget* widget, const char* name, bool on) {
    if (widget->property(name).toBool() == on) {
        return;
    }
    widget->setProperty(name, on);
    widget->style()->unpolish(widget);
    widget->style()->polish(widget);
}

void SetText(QLabel* label, const QString& text) {
    if (label->text() != text) {
        label->setText(text);
    }
}

void SetText(QPushButton* button, const QString& text) {
    if (button->text() != text) {
        button->setText(text);
    }
}

QString ChoiceWord(const sd::Field& field, const QString& value) {
    for (const sd::Choice& choice : sd::Choices(field)) {
        if (ToQString(choice.value) == value) {
            return QString::fromUtf8(choice.label);
        }
    }
    return value;
}

QString FolderWords(const QString& path) {
    return path.isEmpty() ? QStringLiteral("Not set") : QDir::toNativeSeparators(path);
}

QString SavedWords(const sd::Field& field, const QJsonValue& saved) {
    switch (field.control) {
        case sd::Control::Switch:
            return saved.toBool() ? QStringLiteral("On") : QStringLiteral("Off");
        case sd::Control::Text:
            break;
        case sd::Control::Retention:
            return chatdetails::RetentionLabel(saved.toInteger());
        case sd::Control::Choice:
            return ChoiceWord(field, saved.toString());
        case sd::Control::Seconds:
            return QString::number(saved.toInteger());
        case sd::Control::Folder:
            return FolderWords(saved.toString());
    }
    return saved.toString();
}

void SetEnabled(QWidget* widget, bool on) {
    if (widget->isEnabled() != on) {
        widget->setEnabled(on);
    }
}

QString CountWords(int count) {
    if (count == 0) {
        return QStringLiteral("No changes");
    }
    return count == 1 ? QStringLiteral("1 change") : QStringLiteral("%1 changes").arg(count);
}

}  

SettingsPage::SettingsPage(const Store* store, Send send, SecuritySends security, QWidget* parent)
    : QWidget(parent),
      store_(store),
      send_(std::move(send)),
      security_(std::move(security)),
      sections_(new QStackedWidget) {
    setObjectName(QStringLiteral("messengerSettings"));

    auto* column = new QWidget;
    column->setObjectName(QStringLiteral("settingsColumn"));
    column->setFixedWidth(kColumnWidth);
    auto* columnLayout = new QVBoxLayout(column);
    columnLayout->setContentsMargins(0, kGap, 0, kGap);
    columnLayout->setSpacing(0);

    for (std::size_t index = 0; index < sd::kSections.size(); ++index) {
        const sd::Section section = sd::kSections.at(index);
        auto* item = new QPushButton(sd::SectionWord(section));
        item->setObjectName(QStringLiteral("settingsSectionItem"));
        item->setCheckable(true);
        item->setAutoExclusive(true);
        item->setFocusPolicy(Qt::TabFocus);
        connect(item, &QPushButton::clicked, this, [this, index] { Show(static_cast<int>(index)); });
        columnLayout->addWidget(item);
        sectionItems_.append(item);
        sections_->addWidget(BuildSection(static_cast<int>(index)));
    }
    columnLayout->addStretch(1);

    auto* right = new QWidget;
    auto* rightLayout = new QVBoxLayout(right);
    rightLayout->setContentsMargins(0, 0, 0, 0);
    rightLayout->setSpacing(0);
    rightLayout->addWidget(sections_, 1);
    rightLayout->addWidget(BuildBar());

    auto* columns = new QHBoxLayout;
    columns->setContentsMargins(0, 0, 0, 0);
    columns->setSpacing(0);
    columns->addWidget(column);
    columns->addWidget(right, 1);
    auto* title = new QLabel(QStringLiteral("Settings"));
    title->setObjectName(QStringLiteral("settingsTitle"));
    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);
    layout->addWidget(title);
    layout->addLayout(columns, 1);

    Show(0);
    Follow();
}

QWidget* SettingsPage::BuildSection(int section) {
    if (sd::kSections.at(static_cast<std::size_t>(section)) == sd::Section::LinkedDevices) {
        linked_ = new LinkedDevicesPage(store_, send_);
        auto* scroll = new QScrollArea;
        scroll->setObjectName(QStringLiteral("settingsScroll"));
        scroll->setFrameShape(QFrame::NoFrame);
        scroll->setWidgetResizable(true);
        scroll->setWidget(linked_);
        return scroll;
    }
    auto* body = new QWidget;
    body->setObjectName(QStringLiteral("settingsBody"));
    body->setMaximumWidth(kBodyWidth);
    auto* layout = new QVBoxLayout(body);
    layout->setContentsMargins(kPad, kPad, kPad, kPad);
    layout->setSpacing(kGap);
    const sd::Section shown = sd::kSections.at(static_cast<std::size_t>(section));
    bool first = true;
    const auto title = [&first, layout](const char* text) {
        if (!first) {
            layout->addSpacing(kGap);
            layout->addWidget(Divider());
            layout->addSpacing(kGap);
        }
        first = false;
        const QString words = QString::fromUtf8(text);
        QLabel* label = Words(words.toUpper(), "settingsGroup");
        label->setAccessibleName(words);
        layout->addWidget(label);
    };
    const auto infos = [&title, layout, shown](bool afterActions) {
        for (const sd::Info& info : sd::kInfos) {
            if (info.section == shown && info.afterActions == afterActions) {
                title(info.title);
                layout->addWidget(InfoRow(QString::fromUtf8(info.text)));
            }
        }
    };
    infos(false);
    for (const sd::Field& field : sd::kFields) {
        if (field.section != shown) {
            continue;
        }
        if (field.group != nullptr) {
            title(field.group);
        }
        if (field.control != sd::Control::Switch) {
            if (first) {
                title(field.label);
            } else {
                layout->addWidget(Words(QString::fromUtf8(field.label), "settingsLabel"));
            }
        }
        layout->addWidget(BuildRow(field));
        if (field.control == sd::Control::Folder) {
            layout->addSpacing(kBlockGap);
        }
    }
    for (const sd::Action& action : sd::kActions) {
        if (action.section != shown) {
            continue;
        }
        if (action.group != nullptr) {
            title(action.group);
        } else {
            layout->addSpacing(kBlockGap);
        }
        auto* button = new QPushButton(QString::fromUtf8(action.label));
        button->setObjectName(QStringLiteral("settingsAction"));
        button->setProperty("role", QStringLiteral("outline"));
        const sd::ActionKind kind = action.kind;
        connect(button, &QPushButton::clicked, this, [this, kind] { OpenAction(kind); });
        auto* row = new QWidget;
        row->setObjectName(QStringLiteral("settingsRow"));
        auto* rowLayout = new QHBoxLayout(row);
        rowLayout->setContentsMargins(0, 0, 0, 0);
        rowLayout->addSpacing(kMarkWidth + kGap);
        auto* words = new QVBoxLayout;
        if (kind == sd::ActionKind::TorPassword) {
            words->addLayout(BuildTorStatus());
        }
        words->addWidget(button, 0, Qt::AlignLeft);
        if (action.hint != nullptr) {
            words->addWidget(Words(QString::fromUtf8(action.hint), "settingsHint"));
        }
        rowLayout->addLayout(words, 1);
        layout->addWidget(row);
    }
    infos(true);
    if (shown == sd::Section::Advanced) {
        title(wipe::kBlockLabel);
        wipe_ = new WipeBlock(store_, send_, security_.wipePin, kMarkWidth + kGap);
        layout->addWidget(wipe_);
    }
    layout->addStretch(1);

    auto* scroll = new QScrollArea;
    scroll->setObjectName(QStringLiteral("settingsScroll"));
    scroll->setFrameShape(QFrame::NoFrame);
    scroll->setWidgetResizable(true);
    scroll->setWidget(body);
    return scroll;
}

QWidget* SettingsPage::BuildRow(const sd::Field& field) {
    Row row;
    row.field = &field;
    const QString key = ToQString(field.key);

    auto* widget = new QWidget;
    widget->setObjectName(QStringLiteral("settingsRow"));
    row.mark = new QFrame;
    row.mark->setObjectName(QStringLiteral("settingsMark"));
    row.mark->setFixedWidth(kMarkWidth);
    row.mark->setAttribute(Qt::WA_StyledBackground);

    auto* words = new QVBoxLayout;
    words->setContentsMargins(0, 0, 0, 0);
    words->setSpacing(2);
    switch (field.control) {
        case sd::Control::Switch:
            row.box = new QCheckBox(QString::fromUtf8(field.label));
            row.box->setObjectName(QStringLiteral("settingsSwitch"));
            row.box->setProperty("key", key);
            connect(row.box, &QCheckBox::toggled, this, [this, key](bool on) { Edit(key, on); });
            words->addWidget(row.box);
            break;
        case sd::Control::Text:
            row.line = new QLineEdit;
            row.line->setObjectName(QStringLiteral("settingsNick"));
            row.line->setProperty("key", key);
            row.line->setAccessibleName(QString::fromUtf8(field.label));
            row.line->setPlaceholderText(QStringLiteral("(your displayed name)"));
            row.line->setValidator(new NickValidator(row.line));
            connect(row.line, &QLineEdit::textEdited, this, [this, key](const QString& text) { Edit(key, text); });
            connect(CopyRoute::Install(row.line), &CopyRoute::Wanted, this, &SettingsPage::CopyWanted);
            words->addWidget(row.line);
            break;
        case sd::Control::Retention:
            words->addLayout(BuildLevels(row, key));
            break;
        case sd::Control::Choice:
            if (field.key == sd::kThreatProfileKey) {
                row.status = Words(QString(), "settingsHint");
                words->addWidget(row.status);
            }
            words->addLayout(BuildChoices(row, key));
            if (std::ranges::any_of(sd::Choices(field), [](const sd::Choice& choice) { return choice.hint != nullptr; })) {
                row.choiceHint = Words(QString(), "settingsHint");
                words->addWidget(row.choiceHint);
            }
            break;
        case sd::Control::Seconds:
            words->addLayout(BuildSeconds(row, key));
            break;
        case sd::Control::Folder:
            words->addLayout(BuildFolder(row, key));
            break;
    }
    if (field.hint != nullptr) {
        words->addWidget(Words(QString::fromUtf8(field.hint), "settingsHint"));
    }
    row.reason = Words(QString(), "settingsReason");
    row.reason->hide();
    words->addWidget(row.reason);

    row.reset = new QToolButton;
    row.reset->setObjectName(QStringLiteral("settingsReset"));
    row.reset->setText(QStringLiteral("Reset"));
    row.reset->setProperty("key", key);
    row.reset->setAutoRaise(true);
    connect(row.reset, &QToolButton::clicked, this,
            [this, key] { send_(person_actions::kResetSetting, {{QStringLiteral("key"), key}}); });

    auto* layout = new QHBoxLayout(widget);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(kGap);
    layout->addWidget(row.mark);
    layout->addLayout(words, 1);
    layout->addWidget(row.reset, 0, Qt::AlignTop);
    rows_.append(row);
    return widget;
}

QLayout* SettingsPage::BuildLevels(Row& row, const QString& key) {
    row.levels = new RetentionBox;
    row.levels->setObjectName(QStringLiteral("settingsLevels"));
    row.levels->setProperty("key", key);
    row.levels->setAccessibleName(QString::fromUtf8(row.field->label));
    WheelOnlyWhenFocused::Guard(row.levels);
    for (const chatdetails::Level& level : chatdetails::kLevels) {
        row.levels->addItem(QString::fromUtf8(level.label), level.seconds);
    }
    connect(row.levels, &QComboBox::activated, this,
            [this, key, levels = row.levels](int index) { Edit(key, levels->itemData(index).toLongLong()); });
    auto* line = new QHBoxLayout;
    line->setContentsMargins(0, 0, 0, 0);
    line->addWidget(row.levels);
    line->addStretch(1);
    return line;
}

QLayout* SettingsPage::BuildChoices(Row& row, const QString& key) {
    row.choices = new RetentionBox;
    row.choices->setObjectName(QStringLiteral("settingsChoice"));
    row.choices->setProperty("key", key);
    row.choices->setAccessibleName(QString::fromUtf8(row.field->label));
    WheelOnlyWhenFocused::Guard(row.choices);
    for (const sd::Choice& choice : sd::Choices(*row.field)) {
        row.choices->addItem(QString::fromUtf8(choice.label), ToQString(choice.value));
    }
    connect(row.choices, &QComboBox::activated, this,
            [this, key, choices = row.choices](int index) { PickChoice(key, choices->itemData(index).toString()); });
    auto* line = new QHBoxLayout;
    line->setContentsMargins(0, 0, 0, 0);
    line->addWidget(row.choices);
    line->addStretch(1);
    return line;
}

QLayout* SettingsPage::BuildSeconds(Row& row, const QString& key) {
    row.seconds = new QSpinBox;
    row.seconds->setObjectName(QStringLiteral("settingsSeconds"));
    row.seconds->setProperty("key", key);
    row.seconds->setAccessibleName(QString::fromUtf8(row.field->label));
    WheelOnlyWhenFocused::Guard(row.seconds);
    row.seconds->setButtonSymbols(QAbstractSpinBox::NoButtons);
    row.seconds->setRange(sd::Least(*row.field), std::numeric_limits<int>::max());
    connect(row.seconds, &QSpinBox::valueChanged, this, [this, key](int value) { Edit(key, value); });
    auto* line = new QHBoxLayout;
    line->setContentsMargins(0, 0, 0, 0);
    line->addWidget(row.seconds);
    line->addStretch(1);
    return line;
}

QLayout* SettingsPage::BuildFolder(Row& row, const QString& key) {
    row.folder = Words(QString(), "settingsFolder");
    row.folder->setTextInteractionFlags(Qt::TextSelectableByMouse);
    row.choose = new QPushButton(QStringLiteral("Choose…"));
    row.choose->setObjectName(QStringLiteral("settingsChooseFolder"));
    row.choose->setProperty("key", key);
    row.choose->setProperty("role", QStringLiteral("outline"));
    row.choose->setAccessibleName(QStringLiteral("Choose ") + QString::fromUtf8(row.field->label));
    connect(row.choose, &QPushButton::clicked, this, [this, key] { ChooseFolder(key); });
    row.clear = new QPushButton(QStringLiteral("Clear"));
    row.clear->setObjectName(QStringLiteral("settingsClearFolder"));
    row.clear->setProperty("key", key);
    row.clear->setProperty("role", QStringLiteral("link"));
    row.clear->setAccessibleName(QStringLiteral("Clear ") + QString::fromUtf8(row.field->label));
    connect(row.clear, &QPushButton::clicked, this, [this, key] { Edit(key, QString()); });
    auto* buttons = new QHBoxLayout;
    buttons->setContentsMargins(0, 0, 0, 0);
    buttons->addWidget(row.choose);
    buttons->addWidget(row.clear);
    buttons->addStretch(1);
    auto* lines = new QVBoxLayout;
    lines->setContentsMargins(0, 0, 0, 0);
    lines->setSpacing(2);
    lines->addWidget(row.folder);
    lines->addLayout(buttons);
    return lines;
}

QLayout* SettingsPage::BuildTorStatus() {
    torHead_ = Words(QString(), "settingsTorHead");
    torHead_->setWordWrap(false);
    torHead_->setProperty("status", QStringLiteral("ok"));
    torLine_ = Words(QString(), "settingsInfo");
    torLine_->setProperty("status", QString());
    auto* lines = new QVBoxLayout;
    lines->setContentsMargins(0, 0, 0, kGap);
    lines->setSpacing(kGap);
    lines->addWidget(torHead_, 0, Qt::AlignLeft);
    lines->addWidget(torLine_);
    return lines;
}

void SettingsPage::Edit(const QString& key, const QJsonValue& value) {
    send_(person_actions::kEditSetting, {{QStringLiteral("key"), key}, {QStringLiteral("value"), value}});
}

void SettingsPage::PickChoice(const QString& key, const QString& value) {
    const sd::Field* field = sd::FindField(key);
    if (field != nullptr && field->key == sd::kPanicActionKey && value == ToQString(keeper::kPanicActionSelfDestruct) &&
        sd::Value(*store_, *field).toString() != value && sd::Saved(*store_, *field).toString() != value) {
        qCDebug(lcSettingsPage) << "self-destruct picked; the consent dialog opens";
        send_(person_actions::kOpenPanicConsent, {});
        Follow();
        FollowErase();
        return;
    }
    Edit(key, value);
}

void SettingsPage::ChooseFolder(const QString& key) {
    if (folderDialog_ != nullptr) {
        qCDebug(lcSettingsPage) << "a folder dialog is open; no second one";
        return;
    }
    const sd::Field* field = sd::FindField(key);
    if (field == nullptr) {
        return;
    }
    const QString current = sd::Value(*store_, *field).toString();
    auto* dialog = new ForgetfulFileDialog(this, QString::fromUtf8(field->label),
                                             current.isEmpty() ? QDir::homePath() : current);
    dialog->setObjectName(QStringLiteral("settingsFolderDialog"));
    dialog->setFileMode(QFileDialog::Directory);
    dialog->setOptions(QFileDialog::ShowDirsOnly | QFileDialog::DontUseNativeDialog);
    dialog->setAttribute(Qt::WA_DeleteOnClose);
    connect(dialog, &QFileDialog::fileSelected, this, [this, key](const QString& path) {
        qCDebug(lcSettingsPage) << "folder picked for" << key;
        Edit(key, QDir::cleanPath(path));
    });
    folderDialog_ = dialog;
    qCDebug(lcSettingsPage) << "folder dialog opens for" << key;
    dialog->open();
}

QWidget* SettingsPage::BuildBar() {
    auto* bar = new QWidget;
    bar->setObjectName(QStringLiteral("settingsSaveBar"));
    bar->setAttribute(Qt::WA_StyledBackground);
    count_ = new QLabel;
    count_->setObjectName(QStringLiteral("settingsCount"));
    barReasons_ = Words(QString(), "settingsBarReasons");
    barReasons_->hide();
    revert_ = new QPushButton(QStringLiteral("Revert"));
    revert_->setObjectName(QStringLiteral("settingsRevert"));
    revert_->setProperty("role", QStringLiteral("link"));
    connect(revert_, &QPushButton::clicked, this, [this] { send_(person_actions::kRevertSettings, {}); });
    save_ = new QPushButton(QStringLiteral("Save"));
    save_->setObjectName(QStringLiteral("settingsSave"));
    save_->setProperty("role", QStringLiteral("primary"));
    connect(save_, &QPushButton::clicked, this, [this] { send_(person_actions::kSaveSettings, {}); });

    auto* line = new QHBoxLayout;
    line->setContentsMargins(0, 0, 0, 0);
    line->setSpacing(kPad);
    line->addWidget(count_);
    line->addStretch(1);
    line->addWidget(revert_);
    line->addWidget(save_);
    auto* layout = new QVBoxLayout(bar);
    layout->setContentsMargins(kPad, kGap, kPad, kGap);
    layout->setSpacing(kGap);
    layout->addWidget(barReasons_);
    layout->addLayout(line);
    return bar;
}

void SettingsPage::Show(int section) {
    const bool linked = sd::kSections.at(static_cast<std::size_t>(section)) == sd::Section::LinkedDevices;
    if (linked && sections_->currentIndex() != section) {
        send_(person_actions::kOpenLinkedDevices, {});
    }
    sections_->setCurrentIndex(section);
    sectionItems_.at(section)->setChecked(true);
}

void SettingsPage::FollowErase() {
    if (wipe_ != nullptr) {
        wipe_->Follow();
    }
    FollowConsent();
}

void SettingsPage::FollowConsent() {
    const bool running = store_->panicConsent.step != ConsentStep::Closed;
    if (!running) {
        if (consent_ != nullptr) {
            consent_->CloseQuietly();
        }
        return;
    }
    if (consent_ == nullptr) {
        auto* dialog = new PanicConsentDialog(store_, send_, security_.consentPin, this);
        dialog->setAttribute(Qt::WA_DeleteOnClose);
        consent_ = dialog;
        qCDebug(lcSettingsPage) << "consent dialog opens";
        dialog->open();
        return;
    }
    consent_->Follow();
}

void SettingsPage::FollowLinked() {
    if (linked_ != nullptr) {
        linked_->Follow();
    }
}

void SettingsPage::SetTheme(const theme::Theme& theme) {
    if (linked_ != nullptr) {
        linked_->SetTheme(theme);
    }
}

void SettingsPage::OpenAction(sd::ActionKind kind) {
    if (dialog_ != nullptr) {
        qCDebug(lcSettingsPage) << "a Security dialog is open; no second one";
        return;
    }
    switch (kind) {
        case sd::ActionKind::UnlockKeys:
            dialog_ = new UnlockKeysDialog(store_->lock.armKeys, security_, this);
            break;
        case sd::ActionKind::ChangePin:
            dialog_ = new CredentialDialog(CredentialDialog::Kind::Pin, security_, this);
            break;
        case sd::ActionKind::ChangePassphrase:
            dialog_ = new CredentialDialog(CredentialDialog::Kind::Passphrase, security_, this);
            break;
        case sd::ActionKind::TorPassword:
            dialog_ = new TorPasswordDialog(security_, this);
            break;
    }
    qCDebug(lcSettingsPage) << "opens" << dialog_->objectName();
    dialog_->open();
}

void SettingsPage::CloseSecurityDialog() {
    if (folderDialog_ != nullptr) {
        qCDebug(lcSettingsPage) << "the folder dialog closes at a lock";
        folderDialog_->disconnect(this);
        folderDialog_->hide();
        folderDialog_->deleteLater();
        folderDialog_ = nullptr;
    }
    if (linked_ != nullptr) {
        linked_->CloseForLock();
    }
    if (dialog_ == nullptr) {
        return;
    }
    qCDebug(lcSettingsPage) << dialog_->objectName() << "closes at a lock";
    dialog_->hide();
    dialog_->deleteLater();
    dialog_ = nullptr;
}

void SettingsPage::Follow() {
    if (dialog_ != nullptr) {
        dialog_->Follow(*store_);
    }
    const SettingsDraft& draft = store_->drafts.settings;
    const bool waiting = sd::Waiting(draft);
    for (const Row& row : std::as_const(rows_)) {
        FollowRow(row, waiting);
    }
    FollowTorStatus();
    FollowLinked();
    for (std::size_t index = 0; index < sd::kSections.size(); ++index) {
        const sd::Section section = sd::kSections.at(index);
        QPushButton* item = sectionItems_.at(static_cast<qsizetype>(index));
        const bool changed = sd::SectionChanged(*store_, section);
        const QString word = sd::SectionWord(section);
        SetText(item, changed ? word + QStringLiteral("  ●") : word);
        const QString name = changed ? word + QStringLiteral(", changed") : word;
        if (item->accessibleName() != name) {
            item->setAccessibleName(name);
        }
        SetFlag(item, "changed", changed);
    }
    const int count = sd::ChangedCount(*store_);
    SetText(count_, waiting ? QStringLiteral("Saving…") : CountWords(count));
    SetFlag(count_, "changed", count > 0);
    const QString bar = sd::BarReasons(*store_).join(QLatin1Char('\n'));
    SetText(barReasons_, bar);
    barReasons_->setVisible(!bar.isEmpty());
    save_->setEnabled(!waiting && sd::Saveable(*store_));
    const bool reasons = !draft.refused.isEmpty() || !draft.storedRefused.isEmpty();
    revert_->setEnabled(!waiting && (count > 0 || reasons));

    const bool changed = count > 0;
    if (changed != changed_) {
        changed_ = changed;
        emit ChangedNow(changed);
    }
    if (closeAfterSave_ && !waiting) {
        closeAfterSave_ = false;
        const bool allSaved = count == 0 && !reasons;
        qCDebug(lcSettingsPage) << "save all ended; every part saved" << allSaved;
        if (allSaved) {
            emit CloseWanted();
        }
    }
}

void SettingsPage::FollowRow(const Row& row, bool waiting) {
    const sd::Field& field = *row.field;
    const bool editable = sd::Known(*store_, field) && !waiting;
    const QJsonValue value = sd::Value(*store_, field);
    switch (field.control) {
        case sd::Control::Switch: {
            const QSignalBlocker blocker(row.box);
            row.box->setChecked(value.toBool());
            row.box->setEnabled(editable);
            break;
        }
        case sd::Control::Text:
            if (row.line->text() != value.toString()) {
                row.line->setText(value.toString());
            }
            row.line->setEnabled(editable);
            break;
        case sd::Control::Retention:
            FollowLevels(row, value, sd::Saved(*store_, field), editable);
            break;
        case sd::Control::Choice:
            FollowChoices(row, value, sd::Saved(*store_, field), editable);
            if (row.status != nullptr) {
                SetText(row.status, sd::PresetStatus(*store_));
            }
            if (row.choiceHint != nullptr) {
                const std::span<const sd::Choice> choices = sd::Choices(field);
                const auto shown = std::ranges::find_if(
                    choices, [&value](const sd::Choice& choice) { return ToQString(choice.value) == value.toString(); });
                const bool hinted = shown != choices.end() && shown->hint != nullptr;
                SetText(row.choiceHint, hinted ? QString::fromUtf8(shown->hint) : QString());
                row.choiceHint->setVisible(hinted);
            }
            break;
        case sd::Control::Seconds:
            FollowSeconds(row, value, editable);
            break;
        case sd::Control::Folder:
            FollowFolder(row, value, editable);
            break;
    }
    const bool changed = sd::Changed(*store_, field);
    SetFlag(row.mark, "changed", changed);
    row.reset->setVisible(changed);
    row.reset->setEnabled(!waiting);
    const QString tip = QStringLiteral("Saved: ") + SavedWords(field, sd::Saved(*store_, field));
    if (row.reset->toolTip() != tip) {
        row.reset->setToolTip(tip);
    }
    const QString code = sd::Refused(*store_, field);
    SetText(row.reason, code.isEmpty() ? QString() : sd::Reason(code));
    row.reason->setVisible(!code.isEmpty());
}

void SettingsPage::FollowLevels(const Row& row, const QJsonValue& value, const QJsonValue& saved, bool editable) {
    const auto levels = static_cast<int>(chatdetails::kLevels.size());
    const qint64 savedSeconds = saved.toInteger();
    if (chatdetails::LevelIndex(savedSeconds) < 0) {
        const QString label = chatdetails::RetentionLabel(savedSeconds);
        if (row.levels->count() == levels) {
            row.levels->addItem(label, savedSeconds);
        } else if (row.levels->itemData(levels).toLongLong() != savedSeconds) {
            row.levels->setItemText(levels, label);
            row.levels->setItemData(levels, savedSeconds);
        }
    } else if (row.levels->count() > levels) {
        row.levels->removeItem(levels);
    }
    const int level = chatdetails::LevelIndex(value.toInteger());
    const int index = level < 0 ? levels : level;
    if (row.levels->currentIndex() != index) {
        row.levels->setCurrentIndex(index);
    }
    SetEnabled(row.levels, editable);
}

void SettingsPage::FollowChoices(const Row& row, const QJsonValue& value, const QJsonValue& saved, bool editable) {
    const std::span<const sd::Choice> choices = sd::Choices(*row.field);
    const auto items = static_cast<int>(choices.size());
    const QString savedValue = saved.toString();
    const bool listed = std::ranges::any_of(
        choices, [&savedValue](const sd::Choice& choice) { return ToQString(choice.value) == savedValue; });
    if (!listed) {
        if (row.choices->count() == items) {
            row.choices->addItem(savedValue, savedValue);
        } else if (row.choices->itemData(items).toString() != savedValue) {
            row.choices->setItemText(items, savedValue);
            row.choices->setItemData(items, savedValue);
        }
    } else if (row.choices->count() > items) {
        row.choices->removeItem(items);
    }
    const int index = row.choices->findData(value.toString());
    if (index >= 0 && row.choices->currentIndex() != index) {
        row.choices->setCurrentIndex(index);
    }
    SetEnabled(row.choices, editable);
}

void SettingsPage::FollowSeconds(const Row& row, const QJsonValue& value, bool editable) {
    const QSignalBlocker blocker(row.seconds);
    const auto shown = static_cast<int>(
        std::clamp<qint64>(value.toInteger(), row.seconds->minimum(), row.seconds->maximum()));
    if (row.seconds->value() != shown) {
        row.seconds->setValue(shown);
    }
    SetEnabled(row.seconds, editable);
}

void SettingsPage::FollowFolder(const Row& row, const QJsonValue& value, bool editable) {
    const QString path = value.toString();
    SetText(row.folder, FolderWords(path));
    SetFlag(row.folder, "empty", path.isEmpty());
    SetEnabled(row.choose, editable);
    SetEnabled(row.clear, editable && !path.isEmpty());
}

void SettingsPage::FollowTorStatus() {
    if (torHead_ == nullptr) {
        return;
    }
    const sd::TorStatus status = sd::TorStatusOf(*store_);
    SetText(torHead_, QString::fromUtf8(status.head));
    SetText(torLine_, QString::fromUtf8(status.line));
    const QString chip = status.warn ? QStringLiteral("warn") : QString();
    if (torLine_->property("status").toString() != chip) {
        torLine_->setProperty("status", chip);
        torLine_->style()->unpolish(torLine_);
        torLine_->style()->polish(torLine_);
    }
}

bool SettingsPage::Changed() const { return sd::ChangedCount(*store_) > 0; }

QStringList SettingsPage::ChangedFields() const { return sd::ChangedFields(*store_); }

void SettingsPage::SaveAll() {
    closeAfterSave_ = true;
    send_(person_actions::kSaveSettings, {});
    Follow();
}

bool SettingsPage::Saving() const { return sd::Waiting(store_->drafts.settings); }

bool SettingsPage::Saveable() const { return !Saving() && sd::Saveable(*store_); }

void SettingsPage::CloseAfterSave() {
    qCDebug(lcSettingsPage) << "close asked while a save waits; closes once it is saved";
    closeAfterSave_ = true;
    Follow();
}

}  
