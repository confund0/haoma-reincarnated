
#include "src/ui/messenger/linked_device_part.h"

#include <QAction>
#include <QApplication>
#include <QContextMenuEvent>
#include <QDateTime>
#include <QFontDatabase>
#include <QFontMetrics>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QListView>
#include <QLoggingCategory>
#include <QMenu>
#include <QMessageBox>
#include <QMouseEvent>
#include <QPainter>
#include <QPen>
#include <QPointF>
#include <QPushButton>
#include <QStyle>
#include <QToolButton>
#include <QVBoxLayout>

#include <algorithm>
#include <utility>

#include "src/core/contacts.h"
#include "src/core/events_map.h"
#include "src/core/inherited.h"
#include "src/ui/messenger/chat_marks.h"
#include "src/ui/theme/apply.h"
#include "src/ui/theme/themes.h"

namespace haoma::desktop {
namespace {

Q_LOGGING_CATEGORY(lcLinked, "haoma.messenger.linked")

using theme::Role;

constexpr int kPadX = 12;
constexpr int kMarkGap = 10;
constexpr int kNameX = kPadX + chatmarks::kArrowsWidth + kMarkGap;
constexpr double kChipHeight = 8.0;
constexpr float kChipAlpha = 0.55F;
constexpr int kPadY = 8;
constexpr int kLineGap = 2;
constexpr int kPairGap = 10;
constexpr int kPairPadX = 6;
constexpr double kSmallScale = 0.85;
constexpr int kArrowsHeight = 14;

QFont SmallFont(const QFont& base) {
    QFont font = base;
    if (base.pointSizeF() > 0) {
        font.setPointSizeF(base.pointSizeF() * kSmallScale);
    } else {
        font.setPixelSize(std::max(1, qRound(base.pixelSize() * kSmallScale)));
    }
    return font;
}

QFont MonoFont(const QFont& base) {
    const QFont small = SmallFont(base);
    QFont font = QFontDatabase::systemFont(QFontDatabase::FixedFont);
    if (small.pointSizeF() > 0) {
        font.setPointSizeF(small.pointSizeF());
    } else {
        font.setPixelSize(small.pixelSize());
    }
    return font;
}

QFont NameFont(const QFont& base) {
    QFont font = base;
    font.setWeight(QFont::DemiBold);
    return font;
}

QFont PairFont(const QFont& base) {
    QFont font = base;
    font.setWeight(QFont::Medium);
    return font;
}

Role StateRole(PairState state) {
    switch (state) {
        case PairState::Offering:
        case PairState::Unknown:
            return Role::FgAccent;
        case PairState::Offered:
            return Role::FgOk;
        case PairState::Failed:
            return Role::FgBad;
        case PairState::None:
        case PairState::Waiting:
            break;
    }
    return Role::FgDim;
}

Role DetailRole(const QString& line) {
    return line == QString::fromUtf8(inherited::kTorSlow) ? Role::FgAttention : Role::FgDim;
}

struct Line {
    QString text;
    Role role = Role::FgDim;
    bool mono = false;
};

QList<Line> LinesOf(const InheritedListModel::Shown& row) {
    QList<Line> lines;
    if (row.state != PairState::None) {
        lines.append({.text = inherited::StateWords(row.state), .role = StateRole(row.state), .mono = false});
    } else if (const QString info = inherited::InfoLine(row.contact); !info.isEmpty()) {
        lines.append({.text = info, .role = Role::FgDim, .mono = false});
    }
    for (const QString& detail : row.details) {
        lines.append({.text = detail, .role = DetailRole(detail), .mono = false});
    }
    if (row.open) {
        const auto value = [](const QString& text) { return text.isEmpty() ? QStringLiteral("—") : text; };
        lines.append({.text = QStringLiteral("Real nick: ") + value(row.contact.nick), .role = Role::FgSecondary,
                      .mono = false});
        lines.append({.text = QStringLiteral("Local alias: ") + value(row.contact.alias), .role = Role::FgSecondary,
                      .mono = false});
        lines.append({.text = QStringLiteral("Fingerprint: ") + value(contacts::Grouped(row.contact.fingerprint)),
                      .role = Role::FgSecondary,
                      .mono = true});
    }
    return lines;
}

int WrappedHeight(const QFont& font, const QString& text, int width) {
    constexpr int kTall = 100000;
    return QFontMetrics(font).boundingRect(QRect(0, 0, std::max(1, width), kTall), Qt::TextWordWrap, text).height();
}

QJsonObject FingerprintArgs(const QString& fingerprint) { return {{QStringLiteral("fingerprint"), fingerprint}}; }

struct Question {
    QString title;
    QString text;
    QString action;
};

void Ask(QWidget* parent, const Question& question, const std::function<void()>& yes) {
    auto* box = new QMessageBox(parent);
    box->setObjectName(QString::fromUtf8(LinkedDevicePart::kQuestionName));
    box->setAttribute(Qt::WA_DeleteOnClose);
    box->setWindowModality(Qt::WindowModal);
    box->setWindowTitle(question.title);
    box->setText(question.text);
    box->setStandardButtons(QMessageBox::Cancel);
    if (!question.action.isEmpty()) {
        QPushButton* go = box->addButton(question.action, QMessageBox::AcceptRole);
        QObject::connect(go, &QPushButton::clicked, parent, yes);
    }
    box->open();
}

}  

LinkedArrows::LinkedArrows(const Store* store, QWidget* parent)
    : QWidget(parent), store_(store), theme_(&theme::DefaultTheme()) {
    setObjectName(QStringLiteral("linkedArrows"));
    setFixedSize(chatmarks::kArrowsWidth, kArrowsHeight);
}

void LinkedArrows::paintEvent(QPaintEvent*  ) {
    const auto sibling = std::ranges::find_if(store_->contacts.rows, &PeerEntry::sibling);
    const bool accepting = sibling != store_->contacts.rows.cend() && sibling->accepting;
    const bool sending = sibling != store_->contacts.rows.cend() && sibling->sending;
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing);
    chatmarks::PaintArrows(&painter, QPointF(0, QRectF(rect()).center().y()), accepting, sending, *theme_);
}

InheritedListModel::InheritedListModel(const InheritedPairing* pairing, QObject* parent)
    : QAbstractListModel(parent), pairing_(pairing) {}

QList<InheritedListModel::Shown> InheritedListModel::Want(qint64 now) const {
    QList<Shown> want;
    want.reserve(pairing_->rows.size());
    for (const InheritedContact& contact : pairing_->rows) {
        const auto held = std::ranges::find(rows_, contact.fingerprint,
                                            [](const Shown& row) { return row.contact.fingerprint; });
        want.append({.contact = contact,
                     .state = inherited::StateOf(*pairing_, contact.fingerprint, now),
                     .details = inherited::DetailsOf(*pairing_, contact.fingerprint, now),
                     .open = held != rows_.cend() && held->open});
    }
    return want;
}

void InheritedListModel::Follow(qint64 now) {
    const QList<Shown> want = Want(now);
    const auto fingerprintOf = [](const Shown& row) { return row.contact.fingerprint; };
    for (qsizetype row = rows_.size() - 1; row >= 0; --row) {
        if (std::ranges::find(want, rows_.at(row).contact.fingerprint, fingerprintOf) == want.cend()) {
            const int at = static_cast<int>(row);
            beginRemoveRows({}, at, at);
            rows_.removeAt(row);
            endRemoveRows();
        }
    }
    for (qsizetype row = 0; row < want.size(); ++row) {
        const Shown& next = want.at(row);
        const auto held = std::ranges::find(rows_.cbegin() + row, rows_.cend(), next.contact.fingerprint, fingerprintOf);
        const int at = static_cast<int>(row);
        if (held == rows_.cend()) {
            beginInsertRows({}, at, at);
            rows_.insert(row, next);
            endInsertRows();
            continue;
        }
        const auto from = static_cast<int>(held - rows_.cbegin());
        if (from != at) {
            beginMoveRows({}, from, from, {}, at);
            rows_.move(from, row);
            endMoveRows();
        }
        if (rows_.at(row) != next) {
            rows_[row] = next;
            emit dataChanged(index(at), index(at));
        }
    }
}

void InheritedListModel::Toggle(int row) {
    if (row < 0 || row >= rows_.size()) {
        return;
    }
    rows_[row].open = !rows_.at(row).open;
    emit dataChanged(index(row), index(row));
}

int InheritedListModel::rowCount(const QModelIndex& parent) const {
    return parent.isValid() ? 0 : static_cast<int>(rows_.size());
}

QVariant InheritedListModel::data(const QModelIndex& index, int role) const {
    if (!index.isValid() || index.row() >= rows_.size()) {
        return {};
    }
    if (role == Qt::DisplayRole || role == Qt::AccessibleTextRole) {
        return inherited::Name(rows_.at(index.row()).contact);
    }
    return {};
}

InheritedRowDelegate::InheritedRowDelegate(const InheritedListModel* model, QObject* parent)
    : QStyledItemDelegate(parent), model_(model), theme_(&theme::DefaultTheme()) {}

QString InheritedRowDelegate::PairWord(const InheritedListModel::Shown& row) {
    if (row.contact.invited) {
        return {};
    }
    return QString::fromUtf8(row.contact.waiting ? inherited::kPairAnywayAction : inherited::kPairAction);
}

bool InheritedRowDelegate::PairOn(const InheritedListModel::Shown& row) {
    return row.state != PairState::Waiting && row.state != PairState::Offering;
}

QRect InheritedRowDelegate::PairRect(const QRect& row, const QFont& font, const QString& word) {
    if (word.isEmpty()) {
        return {};
    }
    const QFontMetrics metrics(PairFont(font));
    const int width = metrics.horizontalAdvance(word) + (2 * kPairPadX);
    const int nameHeight = QFontMetrics(NameFont(font)).height();
    return {row.right() - kPadX - width + 1, row.top() + kPadY, width, nameHeight};
}

void InheritedRowDelegate::paint(QPainter* painter, const QStyleOptionViewItem& option,
                                 const QModelIndex& index) const {
    QStyleOptionViewItem panel = option;
    initStyleOption(&panel, index);
    panel.text.clear();
    const QWidget* widget = panel.widget;
    const QStyle* style = widget != nullptr ? widget->style() : QApplication::style();
    style->drawPrimitive(QStyle::PE_PanelItemViewItem, &panel, painter, widget);

    const InheritedListModel::Shown& row = model_->At(index.row());
    const theme::Theme& colours = *theme_;
    const QFont name = NameFont(option.font);
    const QFont small = SmallFont(option.font);
    const QFont mono = MonoFont(option.font);
    const QFontMetrics nameMetrics(name);
    const QFontMetrics smallMetrics(small);

    painter->save();
    painter->setPen(QPen(theme::Color(colours, Role::Divider), 1));
    painter->drawLine(option.rect.bottomLeft(), option.rect.bottomRight());
    QRect room = option.rect.adjusted(kPadX, kPadY, -kPadX, -kPadY);

    const QString word = PairWord(row);
    const QRect pairRect = PairRect(option.rect, option.font, word);
    if (!word.isEmpty()) {
        painter->setFont(PairFont(option.font));
        painter->setPen(theme::Color(colours, PairOn(row) ? Role::FgSecondary : Role::FgAccent));
        painter->drawText(pairRect, Qt::AlignCenter, word);
        room.setRight(pairRect.left() - kPairGap);
    }

    QRect line(room.left(), room.top(), room.width(), nameMetrics.height());
    painter->setRenderHint(QPainter::Antialiasing);
    QColor chip = theme::Color(colours, Role::FgMirrored);
    chip.setAlphaF(kChipAlpha);
    painter->setPen(Qt::NoPen);
    painter->setBrush(chip);
    const QRectF chipRect(room.left(), line.center().y() + 1 - (kChipHeight / 2), chatmarks::kArrowsWidth,
                          kChipHeight);
    painter->drawRoundedRect(chipRect, kChipHeight / 2, kChipHeight / 2);
    room.setLeft(option.rect.left() + kNameX);
    line.setLeft(room.left());
    painter->setFont(name);
    painter->setPen(theme::Color(colours, Role::FgInherited));
    painter->drawText(line, Qt::AlignLeft | Qt::AlignVCenter,
                      nameMetrics.elidedText(inherited::Name(row.contact), Qt::ElideRight, std::max(0, room.width())));
    const int width = option.rect.right() - kPadX - room.left();
    for (const Line& under : LinesOf(row)) {
        const QFont& font = under.mono ? mono : small;
        const QRect text(room.left(), line.bottom() + 1 + kLineGap, width, WrappedHeight(font, under.text, width));
        painter->setFont(font);
        painter->setPen(theme::Color(colours, under.role));
        painter->drawText(text, Qt::AlignLeft | Qt::AlignTop | Qt::TextWordWrap, under.text);
        line = text;
    }
    painter->restore();
}

QSize InheritedRowDelegate::sizeHint(const QStyleOptionViewItem& option, const QModelIndex& index) const {
    int height = (2 * kPadY) + QFontMetrics(NameFont(option.font)).height();
    const auto* view = qobject_cast<const QAbstractItemView*>(option.widget);
    const int rowWidth = view != nullptr ? view->viewport()->width() : option.rect.width();
    const int width = std::max(1, rowWidth - kNameX - kPadX);
    if (index.isValid() && index.row() < model_->rowCount()) {
        for (const Line& under : LinesOf(model_->At(index.row()))) {
            height += kLineGap + WrappedHeight(under.mono ? MonoFont(option.font) : SmallFont(option.font),
                                               under.text, width);
        }
    }
    return {rowWidth, height};
}

LinkedDevicePart::LinkedDevicePart(const Store* store, Send send, QWidget* parent)
    : QWidget(parent),
      store_(store),
      send_(std::move(send)),
      model_(new InheritedListModel(&store->contacts.inherited, this)),
      rows_(new InheritedRowDelegate(model_, this)),
      arrows_(new LinkedArrows(store)),
      sync_(new QToolButton),
      failure_(new QLabel),
      failureHint_(new QLabel),
      readAgain_(new QPushButton(QString::fromUtf8(inherited::kReadAgainAction))),
      list_(new QListView),
      synchronized_(new QLabel(QString::fromUtf8(inherited::kSynchronized))),
      pairAll_(new QPushButton(QString::fromUtf8(inherited::kPairAllAction))),
      stop_(new QPushButton(QString::fromUtf8(inherited::kStopAction))),
      note_(new QLabel) {
    setObjectName(QStringLiteral("linkedDevicePart"));

    auto* title = new QLabel(QString::fromUtf8(inherited::kSectionTitle).toUpper());
    title->setObjectName(QStringLiteral("linkedTitle"));
    sync_->setObjectName(QStringLiteral("linkedSync"));
    sync_->setText(QString::fromUtf8(inherited::kSyncAction).toUpper());
    sync_->setPopupMode(QToolButton::MenuButtonPopup);
    sync_->setCursor(Qt::PointingHandCursor);
    auto* syncMenu = new QMenu(sync_);
    syncMenu->setObjectName(QStringLiteral("linkedSyncMenu"));
    QAction* everything = syncMenu->addAction(QString::fromUtf8(inherited::kSyncEverything));
    everything->setObjectName(QStringLiteral("linkedSyncEverything"));
    sync_->setMenu(syncMenu);
    connect(sync_, &QToolButton::clicked, this,
            [this] { send_(person_actions::kSync, {{QStringLiteral("full"), false}}); });
    connect(everything, &QAction::triggered, this,
            [this] { send_(person_actions::kSync, {{QStringLiteral("full"), true}}); });
    auto* headerBand = new QWidget;
    headerBand->setObjectName(QStringLiteral("linkedHeader"));
    auto* header = new QHBoxLayout(headerBand);
    header->setContentsMargins(kPadX, kPadY, kPadX, kPadY);
    header->setSpacing(0);
    header->addWidget(arrows_);
    header->addSpacing(kMarkGap);
    header->addWidget(title);
    header->addStretch(1);
    header->addWidget(sync_);

    failure_->setObjectName(QStringLiteral("linkedFailure"));
    failure_->setWordWrap(true);
    failureHint_->setObjectName(QStringLiteral("linkedFailureHint"));
    failureHint_->setWordWrap(true);
    readAgain_->setObjectName(QStringLiteral("linkedReadAgain"));
    readAgain_->setProperty("role", QStringLiteral("link"));
    connect(readAgain_, &QPushButton::clicked, this, [this] { send_(person_actions::kReadAgain, {}); });

    list_->setObjectName(QStringLiteral("linkedList"));
    list_->setModel(model_);
    list_->setItemDelegate(rows_);
    list_->setSelectionMode(QAbstractItemView::NoSelection);
    list_->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
    list_->setMouseTracking(true);
    list_->setResizeMode(QListView::Adjust);
    list_->installEventFilter(this);
    list_->viewport()->installEventFilter(this);
    connect(model_, &QAbstractItemModel::dataChanged, rows_,
            [this](const QModelIndex& from, const QModelIndex& to) {
                for (int row = from.row(); row <= to.row(); ++row) {
                    rows_->Resized(model_->index(row));
                }
            });

    synchronized_->setObjectName(QStringLiteral("linkedSynchronized"));
    pairAll_->setObjectName(QStringLiteral("linkedPairAll"));
    pairAll_->setProperty("role", QStringLiteral("link"));
    connect(pairAll_, &QPushButton::clicked, this, &LinkedDevicePart::AskPairAll);
    stop_->setObjectName(QStringLiteral("linkedStop"));
    stop_->setProperty("role", QStringLiteral("link"));
    connect(stop_, &QPushButton::clicked, this, [this] { send_(person_actions::kStop, {}); });
    constexpr int kLinkInset = 15;
    auto* actions = new QHBoxLayout;
    actions->setContentsMargins(kNameX - kLinkInset, 0, kPadX, 0);
    actions->addWidget(pairAll_);
    actions->addWidget(stop_);
    actions->addStretch(1);

    note_->setObjectName(QStringLiteral("linkedNote"));
    note_->setWordWrap(true);

    auto* failureBox = new QVBoxLayout;
    failureBox->setContentsMargins(kNameX, 0, kPadX, 0);
    failureBox->setSpacing(kLineGap);
    failureBox->addWidget(failure_);
    failureBox->addWidget(failureHint_);
    failureBox->addWidget(readAgain_, 0, Qt::AlignLeft);
    auto* words = new QVBoxLayout;
    words->setContentsMargins(kNameX, 0, kPadX, kPadY);
    words->addWidget(synchronized_);
    words->addWidget(note_);

    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(kPadY);
    layout->addWidget(headerBand);
    layout->addLayout(failureBox);
    layout->addWidget(list_, 1);
    layout->addLayout(actions);
    layout->addLayout(words);

    Follow();
}

void LinkedDevicePart::SetTheme(const theme::Theme& theme) {
    rows_->SetTheme(theme);
    arrows_->SetTheme(theme);
}

void LinkedDevicePart::Follow() {
    const InheritedPairing& pairing = store_->contacts.inherited;
    model_->Follow(QDateTime::currentSecsSinceEpoch());
    const bool failed = !pairing.listFailure.isEmpty();
    failure_->setText(failed ? pairing.listFailure.first() : QString());
    failureHint_->setText(pairing.listFailure.mid(1).join(QLatin1Char('\n')));
    failure_->setVisible(failed);
    failureHint_->setVisible(failed && pairing.listFailure.size() > 1);
    readAgain_->setVisible(failed);
    const bool rows = !pairing.rows.isEmpty();
    list_->setVisible(rows);
    synchronized_->setVisible(!rows && !failed);
    pairAll_->setVisible(rows);
    stop_->setVisible(rows && inherited::Queued(pairing));
    note_->setText(pairing.note);
    note_->setVisible(!pairing.note.isEmpty());
    const LinkedDevicesPart& devices = store_->linkedDevices;
    sync_->setEnabled(devices.sync.id.isEmpty() && !devices.wantSync);
    arrows_->update();
    qCDebug(lcLinked) << "linked-device rows" << pairing.rows.size() << ", queued" << pairing.queue.size();
}

void LinkedDevicePart::PairAt(int row) {
    if (row < 0 || row >= model_->rowCount()) {
        return;
    }
    const InheritedListModel::Shown& shown = model_->At(row);
    if (InheritedRowDelegate::PairWord(shown).isEmpty() || !InheritedRowDelegate::PairOn(shown)) {
        return;
    }
    const QString fingerprint = shown.contact.fingerprint;
    const std::string_view action = shown.contact.waiting ? person_actions::kPairAnyway : person_actions::kPair;
    const QString question = inherited::RetireQuestion(shown.state);
    if (question.isEmpty()) {
        send_(action, FingerprintArgs(fingerprint));
        return;
    }
    qCDebug(lcLinked) << "pair asks first: an invitation stands or may stand";
    Ask(this,
        {.title = QString::fromUtf8(inherited::kRetireTitle),
         .text = question,
         .action = QString::fromUtf8(inherited::kRetireAction)},
        [this, action, fingerprint] { send_(action, FingerprintArgs(fingerprint)); });
}

void LinkedDevicePart::AskPairAll() {
    const InheritedPairing& pairing = store_->contacts.inherited;
    const qint64 now = QDateTime::currentSecsSinceEpoch();
    const auto candidates = static_cast<int>(inherited::PairAllCandidates(pairing, now).size());
    const int leftAlone = inherited::LeftAloneByPairAll(pairing, now);
    Ask(this,
        {.title = QString::fromUtf8(inherited::kPairAllTitle),
         .text = inherited::PairAllText(candidates, leftAlone),
         .action = candidates > 0 ? QString::fromUtf8(inherited::kPairAllAction) : QString()},
        [this] { send_(person_actions::kPairAll, {}); });
}

void LinkedDevicePart::ShowMenu(int row, const QPoint& globalPos) {
    if (row < 0 || row >= model_->rowCount()) {
        return;
    }
    const InheritedListModel::Shown& shown = model_->At(row);
    const QString fingerprint = shown.contact.fingerprint;
    auto* menu = new QMenu(this);
    menu->setObjectName(QStringLiteral("linkedMenu"));
    menu->setAttribute(Qt::WA_DeleteOnClose);
    const QString word = InheritedRowDelegate::PairWord(shown);
    if (!word.isEmpty()) {
        QAction* pair = menu->addAction(word);
        pair->setEnabled(InheritedRowDelegate::PairOn(shown));
        connect(pair, &QAction::triggered, this, [this, fingerprint] {
            for (int at = 0; at < model_->rowCount(); ++at) {
                if (model_->At(at).contact.fingerprint == fingerprint) {
                    PairAt(at);
                    return;
                }
            }
        });
    }
    QAction* details = menu->addAction(shown.open ? QStringLiteral("Hide details") : QStringLiteral("Show details"));
    connect(details, &QAction::triggered, this, [this, fingerprint] {
        for (int at = 0; at < model_->rowCount(); ++at) {
            if (model_->At(at).contact.fingerprint == fingerprint) {
                model_->Toggle(at);
                return;
            }
        }
    });
    menu->popup(globalPos);
}

bool LinkedDevicePart::eventFilter(QObject* watched, QEvent* event) {
    const auto* mouse = watched == list_->viewport() && event->type() == QEvent::MouseButtonRelease
                            ? dynamic_cast<const QMouseEvent*>(event)
                            : nullptr;
    if (mouse != nullptr) {
        const QPoint at = mouse->position().toPoint();
        const QModelIndex index = list_->indexAt(at);
        if (mouse->button() == Qt::LeftButton && index.isValid()) {
            const QString word = InheritedRowDelegate::PairWord(model_->At(index.row()));
            if (InheritedRowDelegate::PairRect(list_->visualRect(index), list_->font(), word).contains(at)) {
                PairAt(index.row());
            } else {
                model_->Toggle(index.row());
            }
            return true;
        }
    }
    const auto* key =
        watched == list_ && event->type() == QEvent::KeyPress ? dynamic_cast<const QKeyEvent*>(event) : nullptr;
    if (key != nullptr && key->modifiers() == Qt::NoModifier) {
        if (key->key() == Qt::Key_Return || key->key() == Qt::Key_Enter) {
            PairAt(list_->currentIndex().row());
            return true;
        }
        if (key->key() == Qt::Key_Space) {
            model_->Toggle(list_->currentIndex().row());
            return true;
        }
    }
    const auto* menu =
        watched == list_ && event->type() == QEvent::ContextMenu ? dynamic_cast<const QContextMenuEvent*>(event) : nullptr;
    if (menu != nullptr) {
        const QModelIndex index = menu->reason() == QContextMenuEvent::Mouse
                                      ? list_->indexAt(list_->viewport()->mapFromGlobal(menu->globalPos()))
                                      : list_->currentIndex();
        if (index.isValid()) {
            ShowMenu(index.row(), menu->reason() == QContextMenuEvent::Mouse
                                      ? menu->globalPos()
                                      : list_->viewport()->mapToGlobal(list_->visualRect(index).center()));
        }
        return true;
    }
    return QWidget::eventFilter(watched, event);
}

}  
