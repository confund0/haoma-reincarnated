
#include "src/ui/messenger/chat_details.h"

#include <QCheckBox>
#include <QComboBox>
#include <QFrame>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QLoggingCategory>
#include <QMessageBox>
#include <QPushButton>
#include <QScrollArea>
#include <QValidator>
#include <QVBoxLayout>

#include <algorithm>
#include <cstddef>

#include "src/core/chat_list.h"
#include "src/core/store.h"
#include "src/ui/messenger/copy_route.h"
#include "src/ui/messenger/retention_box.h"

namespace haoma::desktop {
namespace {

Q_LOGGING_CATEGORY(lcDetails, "haoma.messenger.details")

namespace cd = chatdetails;

constexpr int kPad = 16;
constexpr int kGap = 6;
constexpr int kBodyWidth = 560;
constexpr int kToggleIndent = 26;

class NickValidator final : public QValidator {
   public:
    using QValidator::QValidator;

    State validate(QString& input, int& pos) const override {
        pos = static_cast<int>(cd::WithoutControls(input.left(pos)).size());
        input = cd::WithoutControls(input);
        return cd::NickFits(input) ? Acceptable : Invalid;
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
    line->setObjectName(QStringLiteral("detailsDivider"));
    line->setFrameShape(QFrame::NoFrame);
    line->setFixedHeight(1);
    line->setAttribute(Qt::WA_StyledBackground);
    return line;
}

QVBoxLayout* Section(QVBoxLayout* body) {
    auto* section = new QVBoxLayout;
    section->setContentsMargins(kPad, kPad, kPad, kPad);
    section->setSpacing(kGap);
    body->addLayout(section);
    return section;
}

}  

ChatDetails::ChatDetails(const ChatsPart* chats, const SettingsPart* settings, QWidget* parent)
    : QWidget(parent),
      chats_(chats),
      settings_(settings),
      title_(new QLabel),
      nick_(new QLineEdit),
      retention_(new RetentionBox),
      receipts_(new QCheckBox(QLatin1StringView(cd::kReceiptsWord))),
      mute_(new QCheckBox(QLatin1StringView(cd::kMuteWord))),
      save_(new QPushButton(QStringLiteral("Save"))),
      reset_(new QPushButton(QStringLiteral("Reset"))),
      risks_(new QCheckBox(QStringLiteral("I understand risks"))),
      clear_(new QPushButton(QStringLiteral("Clear chat"))),
      delete_(new QPushButton(QStringLiteral("Delete chat"))) {
    setObjectName(QStringLiteral("messengerDetails"));
    title_->setObjectName(QStringLiteral("detailsTitle"));
    title_->setTextFormat(Qt::PlainText);
    nick_->setObjectName(QStringLiteral("detailsNick"));
    nick_->setValidator(new NickValidator(nick_));
    retention_->setObjectName(QStringLiteral("detailsRetention"));
    retention_->setAccessibleName(QLatin1StringView(cd::kRetentionWord));
    for (const cd::Level& level : cd::kLevels) {
        retention_->addItem(QLatin1StringView(level.label), level.seconds);
    }
    retention_->setSizeAdjustPolicy(QComboBox::AdjustToContents);
    receipts_->setObjectName(QStringLiteral("detailsReceipts"));
    mute_->setObjectName(QStringLiteral("detailsMute"));
    save_->setObjectName(QStringLiteral("detailsSave"));
    save_->setProperty("role", QStringLiteral("primary"));
    reset_->setObjectName(QStringLiteral("detailsReset"));
    reset_->setProperty("role", QStringLiteral("link"));
    reset_->setFlat(true);
    risks_->setObjectName(QStringLiteral("detailsRisks"));
    clear_->setObjectName(QStringLiteral("detailsClear"));
    clear_->setProperty("role", QStringLiteral("danger"));
    delete_->setObjectName(QStringLiteral("detailsDelete"));
    delete_->setProperty("role", QStringLiteral("danger"));

    auto* bodyWidget = new QWidget;
    bodyWidget->setObjectName(QStringLiteral("detailsBody"));
    bodyWidget->setMaximumWidth(kBodyWidth);
    auto* body = new QVBoxLayout(bodyWidget);
    body->setContentsMargins(0, 0, 0, 0);
    body->setSpacing(0);

    QVBoxLayout* nick = Section(body);
    nick->addWidget(Words(QLatin1StringView(cd::kNickWord), "detailsLabel"));
    nick->addWidget(Words(QStringLiteral("Empty = use your global nick. Set to present a different name to this "
                                         "conversation."),
                          "detailsDescription"));
    nick->addWidget(nick_);
    body->addWidget(Divider());

    QVBoxLayout* retention = Section(body);
    retention->addWidget(Words(QLatin1StringView(cd::kRetentionWord), "detailsLabel"));
    retention->addWidget(retention_, 0, Qt::AlignLeft);
    body->addWidget(Divider());

    const auto addToggle = [body](QCheckBox* box, const QString& description) {
        QVBoxLayout* toggle = Section(body);
        toggle->addWidget(box);
        QLabel* words = Words(description, "detailsDescription");
        words->setIndent(kToggleIndent);
        toggle->addWidget(words);
        body->addWidget(Divider());
    };
    addToggle(receipts_, QStringLiteral("Tells the other side when you read their messages."));
    addToggle(mute_, QStringLiteral("This chat won't pop a notification while muted."));

    auto* saveRow = new QHBoxLayout;
    saveRow->setContentsMargins(kPad, kPad, kPad, kPad);
    saveRow->setSpacing(kGap * 2);
    saveRow->addWidget(save_);
    saveRow->addWidget(reset_);
    saveRow->addStretch(1);
    body->addLayout(saveRow);
    body->addWidget(Divider());

    QVBoxLayout* danger = Section(body);
    danger->addWidget(Words(QStringLiteral("DANGER"), "detailsDanger"));
    danger->addWidget(risks_);
    danger->addWidget(clear_);
    danger->addWidget(delete_);
    body->addStretch(1);

    auto* scroll = new QScrollArea;
    scroll->setObjectName(QStringLiteral("detailsScroll"));
    scroll->setFrameShape(QFrame::NoFrame);
    scroll->setWidgetResizable(true);
    scroll->setAlignment(Qt::AlignLeft | Qt::AlignTop);
    scroll->setWidget(bodyWidget);

    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);
    layout->addWidget(title_);
    layout->addWidget(scroll, 1);

    connect(nick_, &QLineEdit::textEdited, this, [this](const QString& text) {
        draft_.nickOverride = text;
        FollowChanged();
    });
    connect(nick_, &QLineEdit::returnPressed, this, &ChatDetails::Save);
    connect(CopyRoute::Install(nick_), &CopyRoute::Wanted, this, &ChatDetails::CopyWanted);
    connect(retention_, &QComboBox::activated, this, [this](int index) {
        draft_.retentionTtl = cd::kLevels.at(static_cast<std::size_t>(index)).seconds;
        FollowChanged();
    });
    connect(receipts_, &QCheckBox::clicked, this, [this](bool checked) {
        draft_.disableReadReceipts = !checked;
        FollowChanged();
    });
    connect(mute_, &QCheckBox::clicked, this, [this](bool checked) {
        draft_.notificationsMuted = checked;
        FollowChanged();
    });
    connect(save_, &QPushButton::clicked, this, &ChatDetails::Save);
    connect(reset_, &QPushButton::clicked, this, [this] {
        qCDebug(lcDetails) << "reset of chat" << chatId_;
        draft_ = saved_;
        Draw();
        FollowChanged();
    });
    connect(risks_, &QCheckBox::toggled, this, [this](bool checked) {
        clear_->setEnabled(checked);
        delete_->setEnabled(checked);
    });
    connect(clear_, &QPushButton::clicked, this, [this] { Confirm(true); });
    connect(delete_, &QPushButton::clicked, this, [this] { Confirm(false); });
    clear_->setEnabled(false);
    delete_->setEnabled(false);
    FollowChanged();
}

const ChatEntry* ChatDetails::Held() const {
    const auto found = std::ranges::find(chats_->rows, chatId_, &ChatEntry::chatId);
    return chatId_.isEmpty() || found == chats_->rows.end() ? nullptr : &*found;
}

void ChatDetails::Show(const QString& chatId) {
    if (chatId == chatId_) {
        return;
    }
    const auto chat = std::ranges::find(chats_->rows, chatId, &ChatEntry::chatId);
    if (chat == chats_->rows.end()) {
        qCDebug(lcDetails) << "details of chat" << chatId << ": not held";
        emit Gone(chatId);
        return;
    }
    chatId_ = chatId;
    saved_ = cd::Of(*chat);
    draft_ = saved_;
    sent_.reset();
    risks_->setChecked(false);
    qCDebug(lcDetails) << "details of chat" << chatId_ << "shown";
    Draw();
    FollowChanged();
}

void ChatDetails::Follow() {
    if (chatId_.isEmpty()) {
        return;
    }
    const ChatEntry* chat = Held();
    if (chat == nullptr) {
        qCDebug(lcDetails) << "chat" << chatId_ << "gone";
        emit Gone(chatId_);
        return;
    }
    const cd::Settings now = cd::Of(*chat);
    if (now != saved_) {
        draft_ = cd::Follow(draft_, saved_, now);
        saved_ = now;
        sent_.reset();
        qCDebug(lcDetails) << "saved values of chat" << chatId_ << "changed; still changed:" << ChangedFields();
    }
    Draw();
    FollowChanged();
}

bool ChatDetails::Changed() const { return cd::Changed(draft_, saved_); }

bool ChatDetails::Unsent() const { return Changed() && (!sent_ || cd::Changed(draft_, *sent_)); }

QStringList ChatDetails::ChangedFields() const { return cd::ChangedFields(draft_, saved_); }

void ChatDetails::Save() {
    if (!Changed()) {
        return;
    }
    qCDebug(lcDetails) << "save of chat" << chatId_ << ChangedFields();
    draft_.nickOverride = draft_.nickOverride.trimmed();
    Draw();
    sent_ = draft_;
    emit SaveWanted(cd::SaveArgs(chatId_, draft_));
}

void ChatDetails::Draw() {
    const ChatEntry* chat = Held();
    title_->setText(chat == nullptr ? QString() : chatlist::Label(*chat));
    const QString& global = settings_->selfNick;
    nick_->setPlaceholderText(QStringLiteral("Use global nick (%1)")
                                  .arg(global.isEmpty() ? QStringLiteral("mynick") : global));
    if (nick_->text() != draft_.nickOverride) {
        nick_->setText(draft_.nickOverride);
    }
    const int level = cd::LevelIndex(draft_.retentionTtl);
    const QString other = level < 0 ? cd::RetentionLabel(draft_.retentionTtl) : QString();
    if (retention_->placeholderText() != other) {
        retention_->setPlaceholderText(other);
        retention_->setAccessibleDescription(other);
        retention_->updateGeometry();
    }
    retention_->setCurrentIndex(level);
    receipts_->setChecked(!draft_.disableReadReceipts);
    mute_->setChecked(draft_.notificationsMuted);
}

void ChatDetails::FollowChanged() {
    const bool changed = Changed();
    save_->setEnabled(changed);
    reset_->setEnabled(changed);
    if (changed != changed_) {
        changed_ = changed;
        emit ChangedNow(changed);
    }
}

void ChatDetails::Confirm(bool clear) {
    const QString title = clear ? QStringLiteral("Clear chat?") : QStringLiteral("Delete chat?");
    const QString body =
        clear ? QStringLiteral("Purges every message in this conversation. The chat row stays but the timeline "
                               "empties on both your devices.")
              : QStringLiteral("Purges messages and drops the chat row entirely. The peer stays paired — you can "
                               "start a new chat from Contacts.");
    auto* box = new QMessageBox(this);
    box->setObjectName(QStringLiteral("detailsConfirm"));
    box->setAttribute(Qt::WA_DeleteOnClose);
    box->setWindowModality(Qt::WindowModal);
    box->setWindowTitle(title);
    box->setText(title);
    box->setInformativeText(body);
    QPushButton* yes = box->addButton(clear ? QStringLiteral("Clear") : QStringLiteral("Delete"),
                                      QMessageBox::DestructiveRole);
    yes->setObjectName(QStringLiteral("detailsConfirmYes"));
    box->setDefaultButton(box->addButton(QMessageBox::Cancel));
    connect(box, &QMessageBox::buttonClicked, this, [this, yes, clear, chatId = chatId_](QAbstractButton* button) {
        if (button != yes) {
            qCDebug(lcDetails) << (clear ? "clear" : "delete") << "of chat" << chatId << "cancelled";
            return;
        }
        qCDebug(lcDetails) << (clear ? "clear" : "delete") << "of chat" << chatId << "confirmed";
        if (clear) {
            emit ClearWanted(chatId);
        } else {
            emit DeleteWanted(chatId);
        }
    });
    box->open();
}

}  
