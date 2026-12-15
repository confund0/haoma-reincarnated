#include "src/ui/messenger/file_list_popup.h"

#include <QDateTime>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QListWidget>
#include <QPainter>
#include <QPushButton>
#include <QStackedWidget>
#include <QStyledItemDelegate>
#include <QVBoxLayout>

#include <algorithm>

#include "src/core/bubble_text.h"
#include "src/core/files_list.h"
#include "src/ui/messenger/bubble_menu.h"
#include "src/ui/theme/apply.h"
#include "src/ui/theme/themes.h"

namespace haoma::desktop {
namespace {

using theme::Role;

constexpr int kListWidth = 460;
constexpr int kListHeight = 320;
constexpr int kRowPad = 6;
constexpr int kRowGap = 3;
constexpr double kRowRadius = 8;
constexpr double kOutline = 1.5;
constexpr int kSpace = 8;
constexpr int kTimeRole = Qt::UserRole;
constexpr int kOutRole = Qt::UserRole + 1;
constexpr int kSizeRole = Qt::UserRole + 2;
constexpr int kMimeRole = Qt::UserRole + 3;
constexpr int kStateRole = Qt::UserRole + 4;
constexpr int kStateColourRole = Qt::UserRole + 5;
constexpr int kListPage = 0;
constexpr int kConfirmPage = 1;

Role StateRole(const QString& state) {
    if (state == QLatin1StringView("downloading") || state == QLatin1StringView("awaiting_key") ||
        state == QLatin1StringView("pending")) {
        return Role::FgAccent;
    }
    if (state.startsWith(QLatin1StringView("failed")) || state == QLatin1StringView("expired")) {
        return Role::FgBad;
    }
    return Role::FgDim;
}

class FileRowDelegate final : public QStyledItemDelegate {
   public:
    FileRowDelegate(const InWindowPopup& popup, QObject* parent) : QStyledItemDelegate(parent), popup_(&popup) {}

    void paint(QPainter* painter, const QStyleOptionViewItem& option, const QModelIndex& index) const override {
        const theme::Theme& theme = popup_->Theme();
        const auto color = [&theme](Role role) { return theme::Color(theme, role); };
        const bool selected = (option.state & QStyle::State_Selected) != 0;
        const bool out = index.data(kOutRole).toBool();
        painter->save();
        painter->setRenderHint(QPainter::Antialiasing);
        const QRect bubble = option.rect.adjusted(kRowGap, kRowGap, -kRowGap, 0);
        painter->setPen(selected ? QPen(color(Role::FgLink), kOutline) : QPen(Qt::NoPen));
        painter->setBrush(color(out ? Role::BgBubbleOut : Role::BgBubbleIn));
        painter->drawRoundedRect(QRectF(bubble).adjusted(kOutline / 2, kOutline / 2, -kOutline / 2, -kOutline / 2),
                                 kRowRadius, kRowRadius);

        const QRect area = bubble.adjusted(kRowPad, kRowPad, -kRowPad, -kRowPad);
        const QFontMetrics& metrics = option.fontMetrics;
        const int line = metrics.lineSpacing();
        QRect upper(area.left(), area.top(), area.width(), line);
        const auto put = [&](const QString& text, Role role, Qt::Alignment align) {
            painter->setPen(color(role));
            painter->drawText(upper, static_cast<int>((align | Qt::AlignVCenter).toInt()), text);
        };
        painter->setFont(option.font);
        const QString time = index.data(kTimeRole).toString();
        const QString arrow = out ? QStringLiteral("→") : QStringLiteral("←");
        const QString size = index.data(kSizeRole).toString();
        put(time, Role::FgDim, Qt::AlignLeft);
        upper.setLeft(upper.left() + metrics.horizontalAdvance(time) + kSpace);
        put(arrow, out ? Role::FgAccent : Role::FgOk, Qt::AlignLeft);
        upper.setLeft(upper.left() + metrics.horizontalAdvance(arrow) + kSpace);
        put(size, Role::FgDim, Qt::AlignRight);
        upper.setRight(upper.right() - metrics.horizontalAdvance(size) - kSpace);
        put(metrics.elidedText(index.data().toString(), Qt::ElideMiddle, upper.width()), Role::FgPrimary,
            Qt::AlignLeft);

        QRect lower(area.left(), area.top() + line, area.width(), line);
        const QString mime = index.data(kMimeRole).toString();
        const QString state = index.data(kStateRole).toString();
        const QString between = mime.isEmpty() || state.isEmpty() ? QString() : QStringLiteral(" · ");
        painter->setPen(color(Role::FgDim));
        painter->drawText(lower, Qt::AlignLeft | Qt::AlignVCenter, mime + between);
        lower.setLeft(lower.left() + metrics.horizontalAdvance(mime + between));
        painter->setPen(color(static_cast<Role>(index.data(kStateColourRole).toInt())));
        painter->drawText(lower, Qt::AlignLeft | Qt::AlignVCenter, state);
        painter->restore();
    }

    [[nodiscard]] QSize sizeHint(const QStyleOptionViewItem& option, const QModelIndex&  ) const override {
        return {0, (option.fontMetrics.lineSpacing() * 2) + (kRowPad * 2) + kRowGap};
    }

   private:
    const InWindowPopup* popup_;
};

}  

FileListPopup::FileListPopup(const QString& chatId, const theme::Theme& theme, QWidget* parent)
    : InWindowPopup(theme, parent),
      chatId_(chatId),
      pages_(new QStackedWidget(this)),
      words_(new QLabel(this)),
      list_(new QListWidget(this)),
      view_(new QPushButton(QStringLiteral("View"), this)),
      saveAs_(new QPushButton(QStringLiteral("Save as…"), this)),
      open_(new QPushButton(QStringLiteral("Open"), this)),
      delete_(new QPushButton(QStringLiteral("Delete"), this)),
      confirm_(new QLabel(this)),
      confirmDelete_(new QPushButton(QStringLiteral("Delete"), this)) {
    setObjectName(QStringLiteral("fileListPopup"));
    setAccessibleName(QStringLiteral("Files"));
    auto* title = new QLabel(QStringLiteral("Files"), this);
    title->setObjectName(QStringLiteral("fileListTitle"));
    words_->setObjectName(QStringLiteral("fileListWords"));
    words_->setAlignment(Qt::AlignCenter);
    list_->setObjectName(QStringLiteral("fileListRows"));
    list_->setMinimumSize(kListWidth, kListHeight);
    list_->setItemDelegate(new FileRowDelegate(*this, list_));
    list_->setSelectionMode(QAbstractItemView::SingleSelection);
    list_->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    view_->setObjectName(QStringLiteral("fileListView"));
    saveAs_->setObjectName(QStringLiteral("fileListSaveAs"));
    open_->setObjectName(QStringLiteral("fileListOpen"));
    delete_->setObjectName(QStringLiteral("fileListDelete"));
    auto* close = new QPushButton(QStringLiteral("Close"), this);
    close->setObjectName(QStringLiteral("fileListClose"));

    auto* listPage = new QWidget(this);
    auto* listLayout = new QVBoxLayout(listPage);
    listLayout->setContentsMargins({});
    listLayout->addWidget(words_);
    listLayout->addWidget(list_, 1);
    auto* buttons = new QHBoxLayout;
    buttons->addWidget(view_);
    buttons->addWidget(saveAs_);
    buttons->addWidget(open_);
    buttons->addWidget(delete_);
    buttons->addStretch(1);
    buttons->addWidget(close);
    listLayout->addLayout(buttons);

    auto* confirmPage = new QWidget(this);
    auto* confirmLayout = new QVBoxLayout(confirmPage);
    confirmLayout->setContentsMargins({});
    auto* confirmTitle = new QLabel(QStringLiteral("Delete attachment?"), this);
    confirmTitle->setObjectName(QStringLiteral("fileListConfirmTitle"));
    confirm_->setObjectName(QStringLiteral("fileListConfirm"));
    confirm_->setTextFormat(Qt::PlainText);
    confirm_->setWordWrap(true);
    confirmCancel_ = new QPushButton(QStringLiteral("Cancel"), this);
    confirmCancel_->setObjectName(QStringLiteral("fileListConfirmCancel"));
    confirmDelete_->setObjectName(QStringLiteral("fileListConfirmDelete"));
    confirmLayout->addWidget(confirmTitle);
    confirmLayout->addWidget(confirm_, 1);
    auto* confirmButtons = new QHBoxLayout;
    confirmButtons->addStretch(1);
    confirmButtons->addWidget(confirmCancel_);
    confirmButtons->addWidget(confirmDelete_);
    confirmLayout->addLayout(confirmButtons);

    pages_->addWidget(listPage);
    pages_->addWidget(confirmPage);
    auto* layout = new QVBoxLayout(Panel());
    layout->addWidget(title);
    layout->addWidget(pages_);

    connect(list_, &QListWidget::currentRowChanged, this, &FileListPopup::FollowSelection);
    connect(list_, &QListWidget::itemDoubleClicked, this, &FileListPopup::Activate);
    list_->installEventFilter(this);
    connect(view_, &QPushButton::clicked, this, [this] {
        const FileEntry* entry = Selected();
        if (entry != nullptr && files::CanView(*entry)) {
            emit ViewWanted(chatId_, entry->msgId);
        }
    });
    connect(saveAs_, &QPushButton::clicked, this, [this] {
        if (const FileEntry* entry = Selected()) {
            emit SaveAsWanted(chatId_, entry->msgId);
        }
    });
    connect(open_, &QPushButton::clicked, this, [this] {
        const FileEntry* entry = Selected();
        if (entry != nullptr && files::CanOpen(*entry)) {
            emit OpenWanted(chatId_, entry->msgId);
        }
    });
    connect(delete_, &QPushButton::clicked, this, &FileListPopup::AskDelete);
    connect(close, &QPushButton::clicked, this, &InWindowPopup::Close);
    connect(confirmCancel_, &QPushButton::clicked, this, [this] {
        deleteAsked_.clear();
        pages_->setCurrentIndex(kListPage);
        list_->setFocus();
    });
    connect(confirmDelete_, &QPushButton::clicked, this, [this] {
        const QString msgId = deleteAsked_;
        deleteAsked_.clear();
        pages_->setCurrentIndex(kListPage);
        list_->setFocus();
        if (!msgId.isEmpty()) {
            emit DeleteWanted(chatId_, msgId);
        }
    });
    Show(FilesList{});
}

QWidget* FileListPopup::Rows() const { return list_; }

void FileListPopup::Show(const FilesList& list) {
    if (shown_ && *shown_ == list) {
        return;
    }
    shown_ = list;
    const FileEntry* before = Selected();
    const QString selected = before == nullptr ? QString() : before->msgId;
    rows_ = list.loaded ? list.rows : QList<FileEntry>{};
    QString words;
    if (list.failed) {
        words = QStringLiteral("The files could not be listed.");
    } else if (!list.loaded) {
        words = QStringLiteral("Loading…");
    } else if (rows_.isEmpty()) {
        words = QStringLiteral("No attachments in this chat.");
    }
    words_->setText(words);
    words_->setVisible(!words.isEmpty());
    list_->setVisible(words.isEmpty());
    const QSignalBlocker block(list_);
    list_->clear();
    int keep = rows_.isEmpty() ? -1 : 0;
    const QDateTime now = QDateTime::currentDateTime();
    for (qsizetype at = 0; at < rows_.size(); ++at) {
        const FileEntry& entry = rows_.at(at);
        auto* item = new QListWidgetItem(
            entry.originalName.isEmpty() ? QStringLiteral("(unnamed)") : entry.originalName, list_);
        item->setData(kTimeRole, files::ListedWhen(entry.displayTs, now));
        item->setData(kOutRole, entry.direction == QLatin1StringView("out"));
        item->setData(kSizeRole, bubble::HumanBytes(entry.size));
        item->setData(kMimeRole, entry.mime);
        QString state = entry.state.isEmpty() ? QStringLiteral("?") : entry.state;
        if (state == QLatin1StringView("ready")) {
            state.clear();
        }
        item->setData(kStateRole, state);
        item->setData(kStateColourRole, static_cast<int>(StateRole(entry.state)));
        item->setToolTip(QStringLiteral("<p style='white-space:pre'>%1</p>").arg(entry.originalName.toHtmlEscaped()));
        if (entry.msgId == selected) {
            keep = static_cast<int>(at);
        }
    }
    list_->setCurrentRow(keep);
    if (!deleteAsked_.isEmpty() && std::ranges::find(rows_, deleteAsked_, &FileEntry::msgId) == rows_.cend()) {
        deleteAsked_.clear();
        pages_->setCurrentIndex(kListPage);
    }
    FollowSelection();
}

const FileEntry* FileListPopup::Selected() const {
    const int row = list_->currentRow();
    return row < 0 || row >= rows_.size() ? nullptr : &rows_.at(row);
}

void FileListPopup::FollowSelection() {
    const FileEntry* entry = Selected();
    view_->setEnabled(entry != nullptr && files::CanView(*entry));
    saveAs_->setEnabled(entry != nullptr && files::CanSaveAs(*entry));
    open_->setEnabled(entry != nullptr && files::CanOpen(*entry));
    delete_->setEnabled(entry != nullptr && entry->deletable);
}

void FileListPopup::AskDelete() {
    const FileEntry* entry = Selected();
    if (entry == nullptr || !entry->deletable) {
        return;
    }
    deleteAsked_ = entry->msgId;
    confirm_->setText(DeleteMessage::FileWords(entry->originalName));
    pages_->setCurrentIndex(kConfirmPage);
    confirmCancel_->setFocus();
}

void FileListPopup::Activate() {
    const FileEntry* entry = Selected();
    (entry != nullptr && files::CanView(*entry) ? view_ : open_)->click();
}

bool FileListPopup::eventFilter(QObject* watched, QEvent* event) {
    const auto* key = dynamic_cast<const QKeyEvent*>(event);
    if (watched == list_ && key != nullptr && event->type() == QEvent::KeyPress &&
        (key->key() == Qt::Key_Return || key->key() == Qt::Key_Enter)) {
        Activate();
        return true;
    }
    return InWindowPopup::eventFilter(watched, event);
}

}  
