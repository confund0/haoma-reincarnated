
#include "src/ui/notes/notes_pane.h"

#include <QAction>
#include <QApplication>
#include <QClipboard>
#include <QDateTime>
#include <QDragEnterEvent>
#include <QDragMoveEvent>
#include <QDropEvent>
#include <QFont>
#include <QFontDatabase>
#include <QFontInfo>
#include <QPalette>
#include <QFontMetrics>
#include <QGuiApplication>
#include <QJsonValue>
#include <QLabel>
#include <QLoggingCategory>
#include <QMenu>
#include <QMimeData>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPointer>
#include <QHBoxLayout>
#include <QScrollBar>
#include <QSignalBlocker>
#include <QStyle>
#include <QTabBar>
#include <QTabWidget>
#include <QTimer>
#include <QToolButton>
#include <QVBoxLayout>
#include <QVariant>

#include <algorithm>
#include <array>
#include <optional>
#include <utility>

#include <lumos/qt/style_table.hpp>

#include "src/core/events_map.h"
#include "src/core/notes_items.h"
#include "src/ui/notes/note_editor_lumos.h"
#include "src/ui/notes/note_find_bar.h"
#include "src/ui/notes/notes_sort_model.h"
#include "src/ui/notes/version_window.h"
#include "src/ui/theme/apply.h"
#include "src/ui/theme/roles.h"
#include "src/ui/theme/themes.h"

namespace haoma::desktop {
namespace {

Q_LOGGING_CATEGORY(lcPane, "haoma.notes.pane")

class NotesTabBar final : public QTabBar {
   public:
    using QTabBar::QTabBar;

    void SetCorner(QWidget* corner) {
        corner_ = corner;
        updateGeometry();
    }

   protected:
    [[nodiscard]] QSize sizeHint() const override { return KeepHeight(QTabBar::sizeHint()); }
    [[nodiscard]] QSize minimumSizeHint() const override { return KeepHeight(QTabBar::minimumSizeHint()); }

   private:
    [[nodiscard]] QSize KeepHeight(QSize size) const {
        if (corner_ != nullptr) {
            const int overlap = style()->pixelMetric(QStyle::PM_TabBarBaseOverlap, nullptr, this);
            size.setHeight(std::max(size.height(), corner_->sizeHint().height() + overlap));
        }
        return size;
    }

    QPointer<QWidget> corner_;
};

class NotesTabWidget final : public QTabWidget {
   public:
    NotesTabWidget() : bar_(new NotesTabBar(this)) { setTabBar(bar_); }

    [[nodiscard]] NotesTabBar* Bar() const { return bar_; }

   private:
    NotesTabBar* bar_;
};

constexpr int kSaveGlyphGap = 4;

int SaveGlyphSize(const QFont& rowFont) {
    QFont glyphFont = rowFont;
    glyphFont.setPointSizeF(glyphFont.pointSizeF() + 1.0);
    return QFontMetrics(glyphFont).ascent();
}

QString ToQString(std::string_view text) {
    return QString::fromUtf8(text.data(), static_cast<qsizetype>(text.size()));
}

constexpr QLatin1StringView kKeyArg{"key"};
constexpr QLatin1StringView kFolderArg{"folder"};
constexpr QLatin1StringView kParentArg{"parent"};
constexpr QLatin1StringView kNameArg{"name"};
constexpr QLatin1StringView kToArg{"to"};
constexpr QLatin1StringView kSortByArg{"sortby"};
constexpr QLatin1StringView kOrderArg{"order"};

struct SortWord {
    std::string_view word;
    const char* label;
};

constexpr auto kSortFields = std::to_array<SortWord>({
    {disk::kSortName, "Name"},
    {disk::kSortCreated, "Created"},
    {disk::kSortModified, "Modified"},
    {disk::kSortSize, "Size"},
});

constexpr auto kSortOrders = std::to_array<SortWord>({
    {disk::kOrderAsc, "Ascending"},
    {disk::kOrderDesc, "Descending"},
});

NotesRowKind RowKindOf(const QModelIndex& source) {
    return static_cast<NotesRowKind>(source.data(NotesTreeModel::RowKindRole).toInt());
}

void SetCodeFamily(lumos::qt::StyleTable& table, const QString& noteFamily) {
    QString family = QFontDatabase::systemFont(QFontDatabase::FixedFont).family();
    if (!noteFamily.isEmpty() && QFontInfo(QFont(noteFamily)).fixedPitch()) {
        family = noteFamily;
    }
    for (const lumos::NodeKind kind : {lumos::NodeKind::code_block, lumos::NodeKind::code_content,
                                       lumos::NodeKind::code_span, lumos::NodeKind::front_matter}) {
        table[kind].setFontFamilies({family});
    }
}

}  

NotesMarkDelegate::NotesMarkDelegate(QObject* parent) : QStyledItemDelegate(parent) {}

void NotesMarkDelegate::SetTheme(const theme::Theme* theme) { theme_ = theme; }

std::optional<MarkPaint> NotesMarkDelegate::PaintFor(NotesMark mark, bool isContainer, const theme::Theme& theme) {
    switch (mark) {
        case NotesMark::None:
            return std::nullopt;
        case NotesMark::Error:
            return MarkPaint{theme::Color(theme, theme::Role::CDanger), theme::Color(theme, theme::Role::FgOnStatus)};
        case NotesMark::Attention:
            if (isContainer) {
                return std::nullopt;
            }
            return MarkPaint{std::nullopt, theme::Color(theme, theme::Role::CWarn)};
        case NotesMark::Draft:
            return std::nullopt;
        case NotesMark::Dim:
            return MarkPaint{std::nullopt, theme::Color(theme, theme::Role::FgDim)};
        case NotesMark::HoldsSelection:
            return std::nullopt;
    }
    return std::nullopt;
}

const theme::Theme& NotesMarkDelegate::Shown() const { return theme_ != nullptr ? *theme_ : theme::DefaultTheme(); }

void NotesMarkDelegate::SetHint(const QModelIndex& folder) { hint_ = QPersistentModelIndex(folder); }

theme::TreeHintLook NotesMarkDelegate::HintLook() const { return theme::TreeHint(Shown()); }

QColor NotesMarkDelegate::AttentionArrowColor() const { return theme::Color(Shown(), theme::Role::CWarn); }

QColor NotesMarkDelegate::BranchBackground() const { return theme::Color(Shown(), theme::Role::BgBar); }

void NotesMarkDelegate::paint(QPainter* painter, const QStyleOptionViewItem& option, const QModelIndex& index) const {
    if (static_cast<NotesMark>(index.data(NotesTreeModel::MarkRole).toInt()) != NotesMark::Draft) {
        QStyledItemDelegate::paint(painter, option, index);
        return;
    }
    QStyleOptionViewItem styled = option;
    initStyleOption(&styled, index);
    QStyle* style = styled.widget != nullptr ? styled.widget->style() : QApplication::style();
    QRect textRect = style->subElementRect(QStyle::SE_ItemViewItemText, &styled, styled.widget);
    const int margin = style->pixelMetric(QStyle::PM_FocusFrameHMargin, nullptr, styled.widget) + 1;
    textRect.adjust(margin, 0, -margin, 0);
    const int glyphSize = SaveGlyphSize(styled.font);
    const int room = textRect.width() - glyphSize - kSaveGlyphGap;
    if (room <= 0) {
        QStyledItemDelegate::paint(painter, option, index);
        return;
    }
    styled.text = styled.fontMetrics.elidedText(styled.text, Qt::ElideRight, room);
    style->drawControl(QStyle::CE_ItemViewItem, &styled, painter, styled.widget);
    DrawSaveGlyph(painter, styled, textRect, glyphSize);
}

void NotesMarkDelegate::DrawSaveGlyph(QPainter* painter, const QStyleOptionViewItem& styled,
                                      const QRect& textRect, int size) const {
    const int textWidth = styled.fontMetrics.horizontalAdvance(styled.text);
    const int left = std::min(textRect.left() + textWidth + kSaveGlyphGap, textRect.right() - size);
    if (left < textRect.left()) {
        return;
    }
    const QRectF g(left, textRect.center().y() - (size / 2.0), size, size);
    const auto at = [&g](double x, double y) { return QPointF(g.left() + (x * g.width()), g.top() + (y * g.height())); };
    const auto box = [&at](double x1, double y1, double x2, double y2) { return QRectF(at(x1, y1), at(x2, y2)); };
    constexpr double kCorner = 0.22;
    QPainterPath body;
    body.moveTo(at(0, 0));
    body.lineTo(at(1 - kCorner, 0));
    body.lineTo(at(1, kCorner));
    body.lineTo(at(1, 1));
    body.lineTo(at(0, 1));
    body.closeSubpath();
    constexpr std::array<double, 4> kSlot{0.22, 0.0, 0.72, 0.34};
    constexpr std::array<double, 4> kLabel{0.16, 0.52, 0.84, 0.88};
    constexpr std::array<double, 4> kTab{0.52, 0.06, 0.64, 0.28};
    const auto part = [&box](const std::array<double, 4>& f) { return box(f[0], f[1], f[2], f[3]); };
    QPainterPath holes;
    holes.addRect(part(kSlot));
    holes.addRect(part(kLabel));
    QPainterPath shutterTab;
    shutterTab.addRect(part(kTab));
    painter->save();
    painter->setRenderHint(QPainter::Antialiasing, true);
    painter->setPen(Qt::NoPen);
    painter->setBrush(theme::Color(Shown(), styled.state.testFlag(QStyle::State_Selected) ? theme::Role::SelFg
                                                                                        : theme::Role::CWarn));
    painter->drawPath(body.subtracted(holes).united(shutterTab));
    painter->restore();
}

QStyleOptionViewItem NotesMarkDelegate::OptionFor(const QModelIndex& index, QStyle::State state) const {
    QStyleOptionViewItem option;
    option.state = state;
    initStyleOption(&option, index);
    return option;
}

void NotesMarkDelegate::initStyleOption(QStyleOptionViewItem* option, const QModelIndex& index) const {
    QStyledItemDelegate::initStyleOption(option, index);
    const theme::Theme& shown = Shown();
    const auto mark = static_cast<NotesMark>(index.data(NotesTreeModel::MarkRole).toInt());
    const bool container = index.data(NotesTreeModel::ContainerRole).toBool();
    const std::optional<MarkPaint> paint = PaintFor(mark, container, shown);
    if (paint) {
        option->state &= ~QStyle::State_MouseOver;
        if (paint->fill) {
            option->backgroundBrush = QBrush(*paint->fill);
        }
        option->palette.setColor(QPalette::Text, paint->text);
    }
    if (!paint && hint_.isValid() && index == hint_) {
        option->palette.setColor(QPalette::Text, theme::TreeHint(shown).text);
    }
}

NotesTreeView::NotesTreeView(QWidget* parent) : QTreeView(parent) {
    setHeaderHidden(true);
    setEditTriggers(QAbstractItemView::NoEditTriggers);
    setSelectionMode(QAbstractItemView::SingleSelection);
    setDragEnabled(true);
    setAcceptDrops(true);
    setDropIndicatorShown(true);
    setDragDropMode(QAbstractItemView::DragDrop);
    setDragDropOverwriteMode(true);
    setDefaultDropAction(Qt::MoveAction);
    setContextMenuPolicy(Qt::CustomContextMenu);
    setUniformRowHeights(true);
    connect(this, &QTreeView::collapsed, this, &NotesTreeView::KeepCurrentAfterCollapse);
}

void NotesTreeView::mousePressEvent(QMouseEvent* event) {
    const QPersistentModelIndex before(currentIndex());
    QTreeView::mousePressEvent(event);
    if (currentIndex() != before) {
        beforePress_ = before;
        beforePressAt_ = event->timestamp();
    }
}

void NotesTreeView::mouseDoubleClickEvent(QMouseEvent* event) {
    const auto interval = static_cast<quint64>(QApplication::doubleClickInterval());
    inDoubleClick_ = event->timestamp() - beforePressAt_ <= interval;
    QTreeView::mouseDoubleClickEvent(event);
    inDoubleClick_ = false;
    beforePress_ = QPersistentModelIndex();
}

void NotesTreeView::KeepCurrentAfterCollapse(const QModelIndex& folder) {
    const QPersistentModelIndex kept = std::exchange(beforePress_, QPersistentModelIndex());
    if (!inDoubleClick_ || !kept.isValid() || currentIndex() != folder) {
        return;
    }
    bool below = false;
    for (QModelIndex up = kept.parent(); up.isValid() && !below; up = up.parent()) {
        below = up == folder;
    }
    if (!below) {
        return;
    }
    keptAfterCollapse_ = kept;
    Select(kept);
}

void NotesTreeView::mouseReleaseEvent(QMouseEvent* event) {
    QTreeView::mouseReleaseEvent(event);
    const QPersistentModelIndex kept = std::exchange(keptAfterCollapse_, QPersistentModelIndex());
    if (kept.isValid()) {
        Select(kept);
    }
}

void NotesTreeView::Select(const QModelIndex& index) {
    const bool scrolls = hasAutoScroll();
    setAutoScroll(false);
    selectionModel()->setCurrentIndex(index, QItemSelectionModel::ClearAndSelect);
    setAutoScroll(scrolls);
}

void NotesTreeView::drawBranches(QPainter* painter, const QRect& rect, const QModelIndex& index) const {
    QTreeView::drawBranches(painter, rect, index);
    const auto* delegate = qobject_cast<const NotesMarkDelegate*>(itemDelegate());
    if (delegate == nullptr) {
        return;
    }
    if (delegate->Hint() == index) {
        DrawBranchArrow(painter, rect, index, delegate->HintLook().arrow);
        return;
    }
    const auto mark = static_cast<NotesMark>(index.data(NotesTreeModel::MarkRole).toInt());
    const bool container = index.data(NotesTreeModel::ContainerRole).toBool();
    if (mark == NotesMark::Attention && container && !selectionModel()->isSelected(index)) {
        DrawBranchArrow(painter, rect, index, delegate->AttentionArrowColor());
    }
}

void NotesTreeView::DrawBranchArrow(QPainter* painter, const QRect& rect, const QModelIndex& index,
                                    const QColor& color) const {
    const bool rtl = isRightToLeft();
    const QRect logicalSlot(rect.right() - indentation() + 1, rect.top(), indentation(), rect.height());
    const QRect slot = QStyle::visualRect(layoutDirection(), rect, logicalSlot);
    constexpr int kArrowWidth = 9;
    constexpr int kArrowHeight = 11;
    const QRect square(slot.center().x() - kArrowWidth / 2, slot.center().y() - kArrowHeight / 2, kArrowWidth,
                        kArrowHeight);
    QPolygon arrow;
    if (isExpanded(index)) {
        arrow << square.topLeft() << square.topRight() << QPoint(square.center().x(), square.bottom());
    } else if (rtl) {
        arrow << square.topRight() << square.bottomRight() << QPoint(square.left(), square.center().y());
    } else {
        arrow << square.topLeft() << square.bottomLeft() << QPoint(square.right(), square.center().y());
    }
    painter->save();
    const auto* delegate = qobject_cast<const NotesMarkDelegate*>(itemDelegate());
    if (delegate != nullptr) {
        painter->fillRect(square.adjusted(-1, -1, 1, 1), delegate->BranchBackground());
    }
    painter->setRenderHint(QPainter::Antialiasing);
    painter->setPen(Qt::NoPen);
    painter->setBrush(color);
    painter->drawPolygon(arrow);
    painter->restore();
}

void NotesTreeView::SetModels(NotesTreeModel* model, NotesSortModel* proxy) {
    model_ = model;
    proxy_ = proxy;
    setModel(proxy);
}

DropTarget NotesTreeView::TargetAt(const QPoint& pos, const QMimeData* mime) const {
    const QModelIndex source = proxy_->mapToSource(indexAt(pos));
    return model_->TargetFor(NotesTreeModel::ReadDrag(mime), source);
}

void NotesTreeView::DropAt(const QPoint& pos, const QMimeData* mime) {
    const QModelIndex source = proxy_->mapToSource(indexAt(pos));
    model_->Drop(NotesTreeModel::ReadDrag(mime), source);
}

void NotesTreeView::dragEnterEvent(QDragEnterEvent* event) {
    if (!TakesDragFrom(event->source()) || !event->mimeData()->hasFormat(NotesTreeModel::kMimeType)) {
        qCDebug(lcPane) << "drag from elsewhere: refused";
        event->ignore();
        return;
    }
    QTreeView::dragEnterEvent(event);
    event->setDropAction(Qt::MoveAction);
    event->accept();
}

void NotesTreeView::dragMoveEvent(QDragMoveEvent* event) {
    if (!TakesDragFrom(event->source())) {
        event->ignore();
        return;
    }
    MoveDrag(event);
}

void NotesTreeView::MoveDrag(QDragMoveEvent* event) {
    const bool takes = TargetAt(event->position().toPoint(), event->mimeData()).action != NotesDrop::None;
    setDropIndicatorShown(takes);
    QTreeView::dragMoveEvent(event);
    if (!takes) {
        event->ignore();
        viewport()->update();
        return;
    }
    event->setDropAction(Qt::MoveAction);
    event->accept();
}

void NotesTreeView::dragLeaveEvent(QDragLeaveEvent* event) {
    setDropIndicatorShown(true);
    QTreeView::dragLeaveEvent(event);
}

void NotesTreeView::dropEvent(QDropEvent* event) {
    setDropIndicatorShown(true);
    if (!TakesDragFrom(event->source())) {
        qCDebug(lcPane) << "drop from elsewhere: refused";
        event->ignore();
        return;
    }
    DropAt(event->position().toPoint(), event->mimeData());
    event->setDropAction(Qt::IgnoreAction);
    event->accept();
    stopAutoScroll();
    setState(QAbstractItemView::NoState);
    viewport()->update();
}

NotesPane::NotesPane(Setup setup, QObject* parent)
    : QObject(parent),
      part_(setup.part),
      send_(std::move(setup.send)),
      request_(std::move(setup.request)),
      roots_(std::move(setup.roots)),
      makeEditor_(setup.makeEditor ? std::move(setup.makeEditor) : PlainNoteEditorFactory()),
      ask_(std::make_unique<DialogAsk>()),
      tree_(new NotesTreeView),
      tabs_(new NotesTabWidget),
      model_(new NotesTreeModel(roots_, tree_)),
      proxy_(new NotesSortModel(model_, tree_)),
      delegate_(new NotesMarkDelegate(tree_)),
      treeGuard_(tree_),
      tabsGuard_(tabs_) {
    tree_->setObjectName(QStringLiteral("coverTree"));
    tree_->SetModels(model_, proxy_);
    tree_->setItemDelegate(delegate_);
    tabs_->setObjectName(QStringLiteral("coverTabs"));
    tabs_->setTabsClosable(true);
    tabs_->setMovable(false);
    tabs_->tabBar()->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(tabs_->tabBar(), &QWidget::customContextMenuRequested, this, [this](const QPoint& pos) {
        const QString key = KeyOfTab(tabs_->tabBar()->tabAt(pos));
        if (key.isEmpty()) {
            return;
        }
        const std::unique_ptr<QMenu> menu = TabMenuAt(key);
        menu->exec(tabs_->tabBar()->mapToGlobal(pos));
    });
    tabs_->setDocumentMode(true);
    BuildTabCorner();
    model_->SetDropSink([this](const DropTarget& target, const DragItem& item) { Dropped(target, item); });

    connect(tree_, &QAbstractItemView::clicked, this, &NotesPane::Clicked);
    connect(tree_, &QWidget::customContextMenuRequested, this, [this](const QPoint& pos) {
        const std::unique_ptr<QMenu> menu = MenuAt(tree_->indexAt(pos));
        if (!menu->isEmpty()) {
            menu->exec(tree_->viewport()->mapToGlobal(pos));
        }
    });
    connect(tree_->selectionModel(), &QItemSelectionModel::currentChanged, this, [this] {
        UpdateHint();
        emit Changed();
    });
    connect(tree_, &QTreeView::collapsed, this, &NotesPane::UpdateHint);
    connect(tree_, &QTreeView::expanded, this, &NotesPane::UpdateHint);
    connect(tabs_, &QTabWidget::tabCloseRequested, this, [this](int index) {
        const QString key = KeyOfTab(index);
        if (!key.isEmpty()) {
            CloseTabByKey(key);
        }
    });
    connect(tabs_, &QTabWidget::currentChanged, this, [this](int index) {
        const QString key = KeyOfTab(index);
        if (!key.isEmpty() && key != part_->active) {
            qCDebug(lcPane).noquote() << "tab switched:" << key;
            send_(person_actions::kEditNote, {{kKeyArg, key}});
        }
        CheckActivation();
    });
    connect(this, &NotesPane::RetryDue, this, &NotesPane::RetryNewNotes, Qt::QueuedConnection);
    connect(this, &NotesPane::OpenedArrived, this, &NotesPane::HandleOpened, Qt::QueuedConnection);
    connect(this, &NotesPane::SavedArrived, this, &NotesPane::HandleSaved, Qt::QueuedConnection);
    connect(this, &NotesPane::RefusedArrived, this, &NotesPane::HandleRefused, Qt::QueuedConnection);
    connect(this, &NotesPane::ReloadRefusedArrived, this, &NotesPane::HandleReloadRefused, Qt::QueuedConnection);
    connect(this, &NotesPane::DraftArrived, this, &NotesPane::HandleDraft, Qt::QueuedConnection);
    connect(this, &NotesPane::ReadArrived, this, &NotesPane::HandleRead, Qt::QueuedConnection);
    connect(this, &NotesPane::RestoredArrived, this, &NotesPane::HandleRestoreReply, Qt::QueuedConnection);
    connect(this, &NotesPane::SearchReplyArrived, this, &NotesPane::HandleSearchReply, Qt::QueuedConnection);
    connect(this, &NotesPane::AttachedArrived, this, &NotesPane::HandleAttached, Qt::QueuedConnection);
    connect(this, &NotesPane::FoundAttachmentArrived, this, &NotesPane::HandleFoundAttachment, Qt::QueuedConnection);
    connect(this, &NotesPane::TrashDropDue, this, &NotesPane::RunTrashDrop, Qt::QueuedConnection);
    Follow();
}

NotesPane::~NotesPane() {
    if (!treeGuard_.isNull() && treeGuard_->parent() == nullptr) {
        delete treeGuard_.data();
    }
    if (!tabsGuard_.isNull() && tabsGuard_->parent() == nullptr) {
        delete tabsGuard_.data();
    }
}

void NotesPane::SetAsk(std::unique_ptr<NotesAsk> ask) { ask_ = std::move(ask); }

void NotesPane::SetMaxTextWidth(int chars) {
    noteMaxWidth_ = chars;
    for (const NotePage& page : pages_) {
        if (auto* lumos = dynamic_cast<LumosNoteEditor*>(page.editor)) {
            lumos->SetMaxTextWidth(chars);
        }
    }
}

void NotesPane::SetNoteFont(const QString& family) {
    if (family == noteFont_) {
        return;
    }
    noteFont_ = family;
    if (!family.isEmpty() && !QFontDatabase::hasFamily(family)) {
        qCDebug(lcPane) << "note font not installed; a monospace font is drawn";
    }
    SetCodeFamily(lumosStyle_, noteFont_);
    for (const NotePage& page : pages_) {
        if (auto* lumos = dynamic_cast<LumosNoteEditor*>(page.editor)) {
            lumos->SetNoteFont(family);
            lumos->SetStyleTable(lumosStyle_);
        }
    }
}

void NotesPane::ShowTabBy(int step) {
    const int count = tabs_->count();
    if (count < 2) {
        qCDebug(lcPane) << "tab key with" << count << "tabs; nothing to show";
        return;
    }
    const int from = tabs_->currentIndex();
    const int to = (((from + step) % count) + count) % count;
    qCDebug(lcPane) << "tab key: tab" << from << "to" << to << "of" << count;
    tabs_->setCurrentIndex(to);
}

void NotesPane::SetTheme(const theme::Theme& theme) {
    delegate_->SetTheme(&theme);
    tree_->viewport()->update();
    for (const VersionWindowEntry& entry : versionWindows_) {
        if (!entry.window.isNull()) {
            entry.window->Repaint(theme);
        }
    }
    const QPalette palette = QApplication::palette();
    lumosStyle_ = lumos::qt::StyleTable::make_default(QApplication::font(), palette);
    lumosStyle_.page_margin = 0;
    lumosStyle_.outside_background = palette.color(QPalette::Window);
    lumosStyle_.gutter_text = QColor::fromRgb(theme.Rgb(theme::Role::CWarn));
    SetCodeFamily(lumosStyle_, noteFont_);
    listMarkColour_ = QColor::fromRgb(theme.Rgb(theme::Role::CDanger));
    for (const NotePage& page : pages_) {
        if (auto* lumos = dynamic_cast<LumosNoteEditor*>(page.editor)) {
            lumos->SetStyleTable(lumosStyle_);
            lumos->SetListMarkColour(listMarkColour_);
        }
    }
}

QString NotesPane::KeyOfTab(int index) const {
    const QWidget* page = tabs_->widget(index);
    for (auto it = pages_.cbegin(); it != pages_.cend(); ++it) {
        if (it->container == page) {
            return it.key();
        }
    }
    return {};
}

NoteEditor* NotesPane::ShownEditor() const { return PageOf(KeyOfTab(tabs_->currentIndex())); }

QString NotesPane::LineOf(const QString& key) const {
    const NoteBanner* banner = pages_.value(key).banner;
    return banner != nullptr ? banner->Text() : QString();
}

bool NotesPane::Modified(const QString& key) const {
    const NoteEditor* editor = pages_.value(key).editor;
    const auto save = saves_.constFind(key);
    if (editor == nullptr || save == saves_.cend()) {
        return false;
    }
    if (editor->Length() != save->diskText.size()) {
        return true;
    }
    return editor->Text() != save->diskText;
}

void NotesPane::Follow() {
    const NotesPart& part = *part_;
    if (part.treeRev != tabsRev_) {
        if (part.treeRev == tabsRev_ + 1) {
            FollowMovesInTabs(part.moved);
            for (const NoteMove& move : part.moved) {
                if (auto save = saves_.find(move.to);
                    save != saves_.end() && save->restorePending && !IsTrashedOpenNote(move.to)) {
                    qCDebug(lcPane).noquote() << "restore" << move.to << ": ok; the save follows now";
                    save->restorePending = false;
                    SendSave(move.to, save->restoreSaveHash);
                }
            }
            for (const NoteMove& move : part.moved) {
                if (move.from == activeShown_) {
                    activeShown_ = move.to;
                    break;
                }
            }
        }
        tabsRev_ = part.treeRev;
        if (!searchQuery_.isEmpty()) {
            SendSearch(searchQuery_);
        }
    }
    const QPersistentModelIndex top(tree_->verticalScrollBar()->value() > 0 ? tree_->indexAt(QPoint(0, 0))
                                                                           : QModelIndex());
    if (part.active != activeShown_) {
        activeShown_ = part.active;
        if (!part.active.isEmpty()) {
            revealDue_ = revealOpenNote_;
            selectDue_ = !revealOpenNote_;
        }
    }
    model_->Follow(part);
    const QModelIndex active =
        (revealDue_ || selectDue_) ? proxy_->mapFromSource(model_->IndexOf(part.active)) : QModelIndex();
    if (active.isValid() && revealDue_) {
        revealDue_ = false;
        Reveal(active);
    } else if (active.isValid() && selectDue_) {
        selectDue_ = false;
        SelectActive(active);
    } else if (top.isValid() && tree_->indexAt(QPoint(0, 0)) != top && Shown(top)) {
        tree_->scrollTo(top, QAbstractItemView::PositionAtTop);
    }
    UpdateHint();
    SyncTabs();
    SyncGoneLines();
    SyncTrashedLines();
    CheckDiskChanges();
    WatchNewNotes();
    if (!part.running) {
        newNotes_.clear();
        madeHere_.clear();
        retryFolders_.clear();
        pendingReads_.clear();
        pendingCopyReads_.clear();
        pendingAttaches_.clear();
        insertedBatches_.clear();
        pendingOpenings_.clear();
        pendingSearchId_.clear();
        searchQuery_.clear();
        proxy_->ClearSearch();
        closedTabs_.clear();
        if (undoCloseButton_ != nullptr) {
            undoCloseButton_->setEnabled(false);
        }
        EndUndoBlink();
        if (undoBlinkTimer_ != nullptr) {
            undoBlinkTimer_->stop();
        }
    }
    emit Changed();
}

void NotesPane::Reveal(const QModelIndex& proxyIndex) {
    QList<QModelIndex> folders;
    for (QModelIndex up = proxyIndex.parent(); up.isValid(); up = up.parent()) {
        folders.prepend(up);
    }
    for (const QModelIndex& folder : std::as_const(folders)) {
        tree_->expand(folder);
    }
    tree_->selectionModel()->setCurrentIndex(proxyIndex, QItemSelectionModel::ClearAndSelect);
    tree_->scrollTo(proxyIndex);
    qCDebug(lcPane).noquote() << "reveal" << proxyIndex.data(NotesTreeModel::KeyRole).toString();
}

void NotesPane::SelectActive(const QModelIndex& proxyIndex) {
    tree_->Select(proxyIndex);
    if (Shown(proxyIndex)) {
        tree_->scrollTo(proxyIndex);
    }
    qCDebug(lcPane).noquote() << "select" << proxyIndex.data(NotesTreeModel::KeyRole).toString();
}

void NotesPane::UpdateHint() {
    QList<QModelIndex> folders;
    for (QModelIndex up = tree_->currentIndex().parent(); up.isValid(); up = up.parent()) {
        folders.prepend(up);
    }
    QModelIndex hint;
    for (const QModelIndex& folder : std::as_const(folders)) {
        if (!tree_->isExpanded(folder)) {
            hint = folder;
            break;
        }
    }
    if (hint != delegate_->Hint()) {
        delegate_->SetHint(hint);
        tree_->viewport()->update();
    }
}

bool NotesPane::Shown(const QModelIndex& proxyIndex) const {
    for (QModelIndex up = proxyIndex.parent(); up.isValid(); up = up.parent()) {
        if (!tree_->isExpanded(up)) {
            return false;
        }
    }
    return true;
}

void NotesPane::FollowMovesInTabs(const QList<NoteMove>& moved) {
    if (moved.isEmpty() || (pages_.isEmpty() && closedTabs_.isEmpty())) {
        return;
    }
    QHash<QString, QString> to;
    for (const NoteMove& move : moved) {
        to.insert(move.from, move.to);
    }
    for (QString& key : closedTabs_) {
        if (const auto mapped = to.constFind(key); mapped != to.cend()) {
            key = mapped.value();
        }
    }
    for (const NoteMove& move : moved) {
        if (pages_.contains(move.to) && !to.contains(move.to)) {
            qCDebug(lcPane).noquote() << "tab gone:" << move.to << ": a moved note takes its key";
            DropPage(move.to);
        }
    }
    QHash<QString, NotePage> nextPages;
    QHash<QString, NoteSave> nextSaves;
    for (auto it = pages_.cbegin(); it != pages_.cend(); ++it) {
        const QString key = to.value(it.key(), it.key());
        if (key != it.key()) {
            qCDebug(lcPane).noquote() << "tab moved:" << it.key() << "->" << key;
        }
        nextPages.insert(key, it.value());
        if (const auto save = saves_.constFind(it.key()); save != saves_.cend()) {
            nextSaves.insert(key, *save);
        }
    }
    pages_ = nextPages;
    saves_ = nextSaves;
}

void NotesPane::SyncTabs() {
    const NotesPart& part = *part_;
    const QSignalBlocker block(tabs_);
    QStringList gone;
    for (auto it = pages_.cbegin(); it != pages_.cend(); ++it) {
        if (!part.openNotes.contains(it.key())) {
            gone.append(it.key());
        }
    }
    for (const QString& key : std::as_const(gone)) {
        qCDebug(lcPane).noquote() << "tab gone:" << key;
        DropPage(key);
    }
    for (auto it = part.openNotes.cbegin(); it != part.openNotes.cend(); ++it) {
        if (pages_.contains(it.key())) {
            continue;
        }
        qCDebug(lcPane).noquote() << "tab open:" << it.key();
        auto* container = new QWidget;
        container->setObjectName(QStringLiteral("coverNotePage"));
        auto* layout = new QVBoxLayout(container);
        layout->setContentsMargins(0, 0, 0, 0);
        layout->setSpacing(0);
        auto* banner = new NoteBanner;
        NoteEditor* editor = makeEditor_();
        editor->setObjectName(QStringLiteral("coverNote"));
        editor->SetReadOnly(true);
        NoteFindBar* find = nullptr;
        if (auto* lumos = dynamic_cast<LumosNoteEditor*>(editor)) {
            lumos->SetMaxTextWidth(noteMaxWidth_);
            if (!noteFont_.isEmpty()) {
                lumos->SetNoteFont(noteFont_);
            }
            lumos->SetStyleTable(lumosStyle_);
            lumos->SetListMarkColour(listMarkColour_);
            find = new NoteFindBar(lumos);
            lumos->SetAttachable([this, lumos] { return CanAttach(lumos); });
            connect(
                lumos, &LumosNoteEditor::AttachAsked, this,
                [this, target = QPointer<LumosNoteEditor>(lumos)](AttachMode mode) {
                    emit AttachAsked(target.data(), mode);
                },
                Qt::QueuedConnection);
            connect(lumos, &LumosNoteEditor::FilesDropped, this,
                    [this, lumos](const QStringList& files) { Attach(lumos, files, AttachMode::Picture); });
            connect(
                lumos, &LumosNoteEditor::OpenAsked, this,
                [this, target = QPointer<LumosNoteEditor>(lumos)](const QString& url, bool image) {
                    OpenAttachment(target.data(), url, image);
                },
                Qt::QueuedConnection);
            connect(
                lumos, &LumosNoteEditor::OpenWebAsked, this,
                [this, target = QPointer<LumosNoteEditor>(lumos)](const QString& url) {
                    OpenWebLink(target.data(), url);
                },
                Qt::QueuedConnection);
            connect(lumos, &LumosNoteEditor::OpenNotAttachment, this, [this, lumos] {
                const QString key = KeyOfEditor(lumos);
                if (!key.isEmpty()) {
                    ShowLine(key, NoteBanner::Kind::AttachRefused,
                             QStringLiteral("Not opened: only attached files and web links open from here."));
                }
            });
        }
        layout->addWidget(banner);
        layout->addWidget(editor, 1);
        if (find != nullptr) {
            layout->addWidget(find);
        }
        editor->SetShowDraftBar(
            [this, container] {
                const QString now = KeyOfTab(tabs_->indexOf(container));
                const auto save = now.isEmpty() ? saves_.cend() : saves_.constFind(now);
                return save != saves_.cend() && save->broughtBack && save->draftHidden;
            },
            [this, container] {
                const QString now = KeyOfTab(tabs_->indexOf(container));
                if (!now.isEmpty()) {
                    ShowDraftBanner(now);
                }
            });
        connect(editor, &NoteEditor::ModificationChanged, this, [this, container] {
            const QString now = KeyOfTab(tabs_->indexOf(container));
            if (!now.isEmpty()) {
                UpdateTabTitle(now);
                NoteModifiedMayHaveChanged(now);
            }
            emit Changed();
        });
        connect(editor, &NoteEditor::TextChanged, this, [this, container] {
            const QString now = KeyOfTab(tabs_->indexOf(container));
            if (!now.isEmpty()) {
                const bool modified = Modified(now);
                saves_[now].lastChange = QDateTime::currentDateTimeUtc();
                MaybeStartDraftTimer(now, modified);
                UpdateTabTitle(now, modified);
                NoteModifiedMayHaveChanged(now, modified);
            }
            emit Changed();
        });
        connect(banner, &NoteBanner::DiscardClicked, this, [this, container] {
            const QString now = KeyOfTab(tabs_->indexOf(container));
            if (!now.isEmpty()) {
                DiscardDraftBanner(now);
            }
        });
        connect(banner, &NoteBanner::HideClicked, this, [this, container, banner] {
            const QString now = KeyOfTab(tabs_->indexOf(container));
            if (!now.isEmpty() && banner->IsShown(NoteBanner::Kind::Changed)) {
                qCDebug(lcPane).noquote() << "changed banner" << now << ": hidden";
                saves_[now].changedHidden = true;
                ClearLine(now, NoteBanner::Kind::Changed);
                if (saves_[now].broughtBack) {
                    saves_[now].draftHidden = true;
                    ClearLine(now, NoteBanner::Kind::Draft);
                }
                return;
            }
            if (!now.isEmpty() && banner->IsShown(NoteBanner::Kind::AttachRefused)) {
                ClearLine(now, NoteBanner::Kind::AttachRefused);
                return;
            }
            if (!now.isEmpty()) {
                HideDraftBanner(now);
            }
        });
        connect(banner, &NoteBanner::WriteBackClicked, this, [this, container] {
            const QString now = KeyOfTab(tabs_->indexOf(container));
            if (!now.isEmpty()) {
                SendWriteBack(now);
            }
        });
        connect(banner, &NoteBanner::RestoreClicked, this, [this, container] {
            const QString now = KeyOfTab(tabs_->indexOf(container));
            if (!now.isEmpty()) {
                SendSave(now);
            }
        });
        connect(banner, &NoteBanner::SaveAsShownClicked, this, [this, container, banner] {
            const QString now = KeyOfTab(tabs_->indexOf(container));
            if (now.isEmpty()) {
                return;
            }
            if (banner->IsShown(NoteBanner::Kind::Changed)) {
                SaveChangedAsShown(now);
            } else {
                SaveAsShown(now);
            }
        });
        connect(banner, &NoteBanner::ShowChangesClicked, this, [this, container](NoteBanner::Kind kind) {
            const QString now = KeyOfTab(tabs_->indexOf(container));
            if (now.isEmpty()) {
                return;
            }
            const auto save = saves_.constFind(now);
            NoteEditor* ownEditor = pages_.value(now).editor;
            if (save == saves_.cend() || ownEditor == nullptr) {
                return;
            }
            if (kind == NoteBanner::Kind::Changed) {
                SendRead(now, ownEditor, false);
                return;
            }
            ShowVersionWindow(ownEditor, kind, VersionText{save->diskText, ownEditor->Text(), save->diskModified});
        });
        pages_.insert(it.key(), NotePage{container, banner, editor, find});
        tabs_->addTab(container, LabelOf(it.key()));
    }
    for (qsizetype i = 0; i < part.openOrder.size(); ++i) {
        const int from = tabs_->indexOf(pages_.value(part.openOrder.at(i)).container);
        const int to = static_cast<int>(i);
        if (from >= 0 && from != to) {
            tabs_->tabBar()->moveTab(from, to);
        }
    }
    for (auto it = pages_.cbegin(); it != pages_.cend(); ++it) {
        UpdateTabTitle(it.key());
    }
    if (QWidget* active = pages_.value(part.active).container; active != nullptr) {
        tabs_->setCurrentWidget(active);
    }
    CheckActivation();
}

void NotesPane::CheckActivation() {
    QWidget* page = tabs_->currentWidget();
    if (page == shownPage_) {
        return;
    }
    shownPage_ = page;
    const QString key = KeyOfTab(tabs_->currentIndex());
    if (!key.isEmpty()) {
        OnTabActivated(key);
    }
}

void NotesPane::DropPage(const QString& key) {
    const NotePage page = pages_.take(key);
    StopDraftTimer(key);
    saves_.remove(key);
    if (page.editor != nullptr) {
        CloseVersionWindows(page.editor);
    }
    showChangesDue_.removeIf([editor = page.editor](const QPointer<NoteEditor>& entry) {
        return entry.isNull() || entry == editor;
    });
    if (page.container == nullptr) {
        return;
    }
    EndFlash(page.container);
    const QSignalBlocker block(tabs_);
    tabs_->removeTab(tabs_->indexOf(page.container));
    if (page.find != nullptr) {
        page.find->Clear();
    }
    if (page.editor != nullptr) {
        page.editor->SetText(QString());
    }
    page.container->deleteLater();
}

QTabBar::ButtonPosition NotesPane::FlashSide() const {
    const auto close = static_cast<QTabBar::ButtonPosition>(
        tabs_->tabBar()->style()->styleHint(QStyle::SH_TabBar_CloseButtonPosition, nullptr, tabs_->tabBar()));
    return close == QTabBar::LeftSide ? QTabBar::RightSide : QTabBar::LeftSide;
}

void NotesPane::Flash(const QString& key) {
    QWidget* container = pages_.value(key).container;
    const int index = tabs_->indexOf(container);
    if (container == nullptr || index < 0) {
        return;
    }
    EndFlash(container);
    auto* chip = new QLabel(QStringLiteral("Copied"));
    chip->setObjectName(QStringLiteral("coverTabFlash"));
    chip->setProperty("status", QStringLiteral("attention"));
    auto* timer = new QTimer(chip);
    timer->setSingleShot(true);
    timer->setInterval(kFlash);
    connect(timer, &QTimer::timeout, this, [this, container] { EndFlash(container); });
    tabs_->tabBar()->setTabButton(index, FlashSide(), chip);
    flashes_.insert(container, chip);
    timer->start();
    qCDebug(lcPane).noquote() << "tab of" << key << ": its copy was made";
}

void NotesPane::EndFlash(QWidget* container) {
    const QPointer<QLabel> chip = flashes_.take(container);
    if (chip.isNull()) {
        return;
    }
    const int index = tabs_->indexOf(container);
    if (index >= 0 && tabs_->tabBar()->tabButton(index, FlashSide()) == chip.data()) {
        tabs_->tabBar()->setTabButton(index, FlashSide(), nullptr);
    }
    chip->hide();
    chip->deleteLater();
}

QLabel* NotesPane::FlashOf(const QString& key) const { return flashes_.value(pages_.value(key).container).data(); }

void NotesPane::BuildTabCorner() {
    auto* corner = new QWidget(tabs_);
    corner->setObjectName(QStringLiteral("coverNotesTabCorner"));
    auto* layout = new QHBoxLayout(corner);
    constexpr double kRightMm = 4.0;
    constexpr double kMmPerInch = 25.4;
    constexpr int kAboveBelow = 3;
    const int right = static_cast<int>(corner->logicalDpiX() * kRightMm / kMmPerInch);
    layout->setContentsMargins(0, kAboveBelow, right, kAboveBelow);
    layout->setSpacing(2);
    newTabButton_ = new QToolButton(corner);
    newTabButton_->setObjectName(QStringLiteral("coverNotesNewTab"));
    newTabButton_->setText(QStringLiteral("+"));
    newTabButton_->setToolTip(QStringLiteral("New note (Ctrl+T)"));
    connect(newTabButton_, &QToolButton::clicked, this, &NotesPane::NewNoteAtRoot);
    undoCloseButton_ = new QToolButton(corner);
    undoCloseButton_->setObjectName(QStringLiteral("coverNotesUndoCloseTab"));
    undoCloseButton_->setText(QStringLiteral("↶"));
    undoCloseButton_->setToolTip(QStringLiteral("Undo close tab (Ctrl+Shift+T)"));
    undoCloseButton_->setEnabled(false);
    connect(undoCloseButton_, &QToolButton::clicked, this, &NotesPane::ReopenClosedTab);
    layout->addWidget(newTabButton_);
    layout->addWidget(undoCloseButton_);
    tabs_->setCornerWidget(corner, Qt::TopRightCorner);
    if (auto* own = dynamic_cast<NotesTabWidget*>(tabs_); own != nullptr) {
        own->Bar()->SetCorner(corner);
    }
}

void NotesPane::PushClosedTab(const QString& key) {
    closedTabs_.removeAll(key);
    closedTabs_.prepend(key);
    qCDebug(lcPane).noquote() << "closed tabs:" << key << "put on the list of" << closedTabs_.size();
    while (closedTabs_.size() > kClosedTabsCap) {
        closedTabs_.removeLast();
    }
    if (undoCloseButton_ != nullptr) {
        undoCloseButton_->setEnabled(true);
    }
    BlinkUndoButton();
    emit Changed();
}

void NotesPane::BlinkUndoButton() {
    if (undoCloseButton_ == nullptr) {
        return;
    }
    undoCloseButton_->setProperty("status", QStringLiteral("attention"));
    undoCloseButton_->style()->unpolish(undoCloseButton_);
    undoCloseButton_->style()->polish(undoCloseButton_);
    if (undoBlinkTimer_ == nullptr) {
        undoBlinkTimer_ = new QTimer(this);
        undoBlinkTimer_->setSingleShot(true);
        undoBlinkTimer_->setInterval(kFlash);
        connect(undoBlinkTimer_, &QTimer::timeout, this, &NotesPane::EndUndoBlink);
    }
    undoBlinkTimer_->start();
}

void NotesPane::EndUndoBlink() {
    if (undoCloseButton_ == nullptr) {
        return;
    }
    undoCloseButton_->setProperty("status", QVariant());
    undoCloseButton_->style()->unpolish(undoCloseButton_);
    undoCloseButton_->style()->polish(undoCloseButton_);
}

void NotesPane::ReopenClosedTab() {
    while (!closedTabs_.isEmpty()) {
        const QString key = closedTabs_.takeFirst();
        QWidget* container = pages_.value(key).container;
        if (container != nullptr) {
            qCDebug(lcPane).noquote() << "undo close tab" << key << ": open already; its tab made active";
            tabs_->setCurrentWidget(container);
            break;
        }
        if (IsRestorable(*part_, key, roots_.notes)) {
            qCDebug(lcPane).noquote() << "undo close tab" << key << ": opened again";
            send_(person_actions::kEditNote, {{kKeyArg, key}});
            break;
        }
        qCDebug(lcPane).noquote() << "undo close tab" << key << ": no longer restorable; dropped";
    }
    if (undoCloseButton_ != nullptr) {
        undoCloseButton_->setEnabled(!closedTabs_.isEmpty());
    }
    emit Changed();
}

void NotesPane::Duplicate(const Snapshot& item) {
    if (!SameItem(item)) {
        qCDebug(lcPane).noquote() << "duplicate" << item.key << ": the item changed; nothing sent";
        return;
    }
    const bool open = part_->openNotes.contains(item.key);
    send_(person_actions::kDuplicate, {{kKeyArg, item.key}});
    const auto copy = part_->openNotes.constFind(part_->active);
    if (open && part_->active != item.key && copy != part_->openNotes.cend() && !copy->newId.isEmpty()) {
        Flash(item.key);
    }
}

void NotesPane::Copy(const QString& key) {
    const auto open = part_->openNotes.constFind(key);
    if (open != part_->openNotes.cend() && !open->loading) {
        if (NoteEditor* editor = PageOf(key)) {
            QGuiApplication::clipboard()->setText(editor->Text(), QClipboard::Clipboard);
            qCDebug(lcPane).noquote() << "copy" << key << ": open note copied";
            return;
        }
    }
    SendCopyRead(key);
}

std::unique_ptr<QMenu> NotesPane::TabMenuAt(const QString& key) {
    auto menu = std::make_unique<QMenu>();
    Snapshot item;
    item.key = key;
    const auto now = part_->items.constFind(key);
    const bool note = now != part_->items.cend() && now->kind == NoteKind::Note && now->state != NoteState::Gone;
    if (now != part_->items.cend()) {
        item.id = now->id;
        item.kind = now->kind;
        item.gone = now->state == NoteState::Gone;
    }
    const bool trashed = IsTrashedOpenNote(key);
    QAction* duplicate = menu->addAction(QStringLiteral("Duplicate"));
    duplicate->setEnabled(note && !trashed);
    connect(duplicate, &QAction::triggered, this, [this, item] { Duplicate(item); });
    QAction* copy = menu->addAction(QStringLiteral("Copy"));
    connect(copy, &QAction::triggered, this, [this, key] { Copy(key); });
    QAction* trash = menu->addAction(QStringLiteral("Move to trash"));
    trash->setEnabled(now != part_->items.cend() && !item.gone && !trashed);
    connect(trash, &QAction::triggered, this, [this, item] { TrashItem(item); });
    QAction* discard = menu->addAction(QStringLiteral("Discard changes"));
    discard->setEnabled(CanDiscardChanges(key) && !trashed);
    connect(discard, &QAction::triggered, this, [this, key] { DiscardChanges(key); });
    QAction* restore = menu->addAction(QStringLiteral("Restore"));
    restore->setEnabled(trashed);
    connect(restore, &QAction::triggered, this, [this, key] { SendSave(key); });
    QAction* showChanges = menu->addAction(QStringLiteral("Show changes"));
    showChanges->setEnabled(CanShowChanges(key));
    connect(showChanges, &QAction::triggered, this, [this, key] { ShowChanges(key); });
    QAction* show = menu->addAction(QStringLiteral("Show in tree"));
    connect(show, &QAction::triggered, this, [this, key] {
        const QModelIndex at = proxy_->mapFromSource(model_->IndexOf(key));
        if (!at.isValid()) {
            qCDebug(lcPane).noquote() << "show in tree" << key << ": no row";
            return;
        }
        Reveal(at);
    });
    return menu;
}

void NotesPane::SetRevealOpenNote(bool on) { revealOpenNote_ = on; }

QString NotesPane::LabelOf(const QString& key) const {
    const auto item = part_->items.constFind(key);
    const QString label = item == part_->items.cend() ? QString() : NotesTreeModel::DisplayOf(*item);
    return label.isEmpty() ? QStringLiteral("Untitled") : label;
}

void NotesPane::WatchNewNotes() {
    const NotesPart& part = *part_;
    const bool refused = part.refusedCount != refusedSeen_;
    refusedSeen_ = part.refusedCount;
    const QString activeBefore = std::exchange(activeSeen_, part.active);
    const bool newNoteActive = madeHere_.contains(activeBefore);
    for (auto it = madeHere_.begin(); it != madeHere_.end();) {
        it = part.openNotes.contains(*it) ? std::next(it) : madeHere_.erase(it);
    }
    const bool takenCreate = refused && part.diskError == ToQString(disk::kCodeTaken) &&
                             part.refusedRequest == ToQString(disk::kCreateNote);
    for (auto it = newNotes_.begin(); it != newNotes_.end();) {
        const auto open = part.openNotes.constFind(it.key());
        if (open != part.openNotes.cend() && open->loading) {
            ++it;
            continue;
        }
        if (open == part.openNotes.cend() && takenCreate) {
            if (it->retried) {
                qCDebug(lcPane).noquote() << "new note" << it.key() << ": its key was taken again; no more";
            } else if (!newNoteActive) {
                qCDebug(lcPane).noquote() << "new note" << it.key() << ": its key was taken; another note was active";
            } else {
                qCDebug(lcPane).noquote() << "new note" << it.key() << ": its key was taken; a new note again";
                retryFolders_.append(it->folder);
                emit RetryDue();
            }
        }
        it = newNotes_.erase(it);
    }
}

void NotesPane::RetryNewNotes() {
    const QList<QString> folders = std::exchange(retryFolders_, {});
    for (const QString& folder : folders) {
        NewNote(folder, true);
    }
}

void NotesPane::NewNote(const QString& folder, bool retried) {
    const QString before = part_->active;
    QJsonObject args;
    if (!folder.isEmpty()) {
        args.insert(kFolderArg, folder);
    }
    send_(person_actions::kNewNote, args);
    const QString made = part_->active;
    const auto open = part_->openNotes.constFind(made);
    if (made != before && open != part_->openNotes.cend() && open->loading && !open->newId.isEmpty()) {
        newNotes_.insert(made, {folder, retried});
        madeHere_.insert(made);
    }
}

void NotesPane::NewNoteAtRoot() { NewNote({}, false); }

void NotesPane::NewFolderAtRoot() { AskNewFolder(RootSnapshot()); }

void NotesPane::AskNewFolder(const Snapshot& folder) {
    const std::optional<QString> name = ask_->Name(tree_, NotesQuestion::NewFolder, {});
    if (!name) {
        qCDebug(lcPane).noquote() << "new folder in" << folder.key << ": cancelled";
        return;
    }
    Act(folder, person_actions::kNewFolder, {{kParentArg, folder.key}, {kNameArg, *name}});
}

void NotesPane::CloseActiveTab() {
    if (part_->active.isEmpty() || !pages_.contains(part_->active)) {
        qCDebug(lcPane) << "close tab: no tab open";
        return;
    }
    CloseTabByKey(part_->active);
}

void NotesPane::TrashCurrent() {
    if (!CanTrashCurrent()) {
        qCDebug(lcPane) << "move to trash: no item among the notes is current";
        return;
    }
    const Snapshot item = SnapshotOf(proxy_->mapToSource(tree_->currentIndex()));
    TrashItem(item);
}

void NotesPane::Clicked(const QModelIndex& proxyIndex) {
    const QModelIndex source = proxy_->mapToSource(proxyIndex);
    if (!source.isValid() || RowKindOf(source) != NotesRowKind::Item ||
        !source.data(NotesTreeModel::InNotesRole).toBool() || source.data(NotesTreeModel::ContainerRole).toBool() ||
        !source.data(NotesTreeModel::OpensRole).toBool() ||
        static_cast<NoteKind>(source.data(NotesTreeModel::KindRole).toInt()) == NoteKind::Folder ||
        static_cast<NoteState>(source.data(NotesTreeModel::StateRole).toInt()) == NoteState::Gone) {
        return;
    }
    const QString key = source.data(NotesTreeModel::KeyRole).toString();
    qCDebug(lcPane).noquote() << "click opens" << key;
    send_(person_actions::kEditNote, {{kKeyArg, key}});
}

void NotesPane::Dropped(const DropTarget& target, const DragItem& item) {
    if (target.action == NotesDrop::Trash) {
        Snapshot snap;
        snap.key = item.key;
        snap.id = item.id;
        const auto found = part_->items.constFind(item.key);
        if (found != part_->items.cend()) {
            snap.kind = found->kind;
            snap.gone = found->state == NoteState::Gone;
        }
        pendingTrashDrops_.append(snap);
        if (pendingTrashDrops_.size() == 1) {
            emit TrashDropDue();
        }
    } else if (target.action == NotesDrop::Move) {
        send_(person_actions::kMove, {{kKeyArg, item.key}, {kToArg, target.to}});
    }
}

void NotesPane::RunTrashDrop() {
    const QList<Snapshot> items = pendingTrashDrops_;
    pendingTrashDrops_.clear();
    QList<QString> modified;
    for (const Snapshot& item : items) {
        for (const QString& key : ModifiedUnder(item.key)) {
            if (!modified.contains(key)) {
                modified.append(key);
            }
        }
    }
    SendDrafts(modified);
    for (const Snapshot& item : items) {
        Act(item, person_actions::kTrash, {{kKeyArg, item.key}});
    }
}

bool NotesPane::SameItem(const Snapshot& item) const {
    const auto now = part_->items.constFind(item.key);
    return now != part_->items.cend() && now->id == item.id && now->kind == item.kind &&
           (now->state == NoteState::Gone) == item.gone;
}

bool NotesPane::Act(const Snapshot& item, std::string_view action, const QJsonObject& args) {
    if (!SameItem(item)) {
        qCDebug(lcPane).noquote() << ToQString(action) << item.key << ": the item changed; nothing sent";
        return false;
    }
    qCDebug(lcPane).noquote() << ToQString(action) << item.key << ": sent";
    send_(action, args);
    return true;
}

NotesPane::Snapshot NotesPane::SnapshotOf(const QModelIndex& source) const {
    Snapshot item;
    item.key = source.data(NotesTreeModel::KeyRole).toString();
    item.id = source.data(NotesTreeModel::IdRole).toString();
    item.kind = static_cast<NoteKind>(source.data(NotesTreeModel::KindRole).toInt());
    item.gone = static_cast<NoteState>(source.data(NotesTreeModel::StateRole).toInt()) == NoteState::Gone;
    return item;
}

NotesPane::Snapshot NotesPane::RootSnapshot() const {
    Snapshot root;
    root.key = roots_.notes;
    const auto item = part_->items.constFind(roots_.notes);
    if (item != part_->items.cend()) {
        root.id = item->id;
        root.kind = item->kind;
    } else {
        root.kind = NoteKind::Folder;
    }
    return root;
}

std::unique_ptr<QMenu> NotesPane::MenuAt(const QModelIndex& proxyIndex) {
    auto menu = std::make_unique<QMenu>();
    const QModelIndex source = proxy_->mapToSource(proxyIndex);
    if (!source.isValid()) {
        if (!part_->running) {
            return menu;
        }
        const Snapshot root = RootSnapshot();
        QAction* newNote = menu->addAction(QStringLiteral("New note"));
        connect(newNote, &QAction::triggered, this, [this, root] {
            if (!SameItem(root)) {
                qCDebug(lcPane) << "new note at the root: the root changed; nothing sent";
                return;
            }
            NewNote({}, false);
        });
        QAction* newFolder = menu->addAction(QStringLiteral("New folder"));
        connect(newFolder, &QAction::triggered, this, [this, root] { AskNewFolder(root); });
        AddSortMenu(*menu, root);
        return menu;
    }
    const Snapshot item = SnapshotOf(source);
    switch (RowKindOf(source)) {
        case NotesRowKind::ImportedEntry:
            return menu;
        case NotesRowKind::TrashEntry: {
            QAction* empty = menu->addAction(QStringLiteral("Empty trash"));
            empty->setEnabled(!model_->TrashEmpty());
            connect(empty, &QAction::triggered, this, [this, item] {
                if (!ask_->Confirm(tree_, NotesQuestion::EmptyTrash)) {
                    qCDebug(lcPane) << "empty trash: not confirmed";
                    return;
                }
                Act(item, person_actions::kEmptyTrash, {});
            });
            return menu;
        }
        case NotesRowKind::Item:
            break;
    }
    if (item.gone) {
        QAction* remove = menu->addAction(QStringLiteral("Remove from list"));
        connect(remove, &QAction::triggered, this, [this, item] {
            if (SameItem(item)) {
                WriteBackGoneUnder(item.key);
            }
            Act(item, person_actions::kRemoveGone, {{kKeyArg, item.key}});
        });
        return menu;
    }
    if (source.data(NotesTreeModel::InTrashRole).toBool()) {
        QAction* restore = menu->addAction(QStringLiteral("Restore"));
        connect(restore, &QAction::triggered, this,
                [this, item] { Act(item, person_actions::kRestore, {{kKeyArg, item.key}}); });
        QAction* remove = menu->addAction(QStringLiteral("Delete forever"));
        connect(remove, &QAction::triggered, this, [this, item] {
            if (!ask_->Confirm(tree_, NotesQuestion::DeleteForever)) {
                qCDebug(lcPane).noquote() << "delete forever" << item.key << ": not confirmed";
                return;
            }
            Act(item, person_actions::kDeleteForever, {{kKeyArg, item.key}});
        });
        return menu;
    }
    if (!source.data(NotesTreeModel::InNotesRole).toBool()) {
        return menu;
    }
    if (item.kind == NoteKind::Folder) {
        AddFolderMenu(*menu, item);
    } else if (item.kind == NoteKind::Note) {
        QAction* duplicate = menu->addAction(QStringLiteral("Duplicate"));
        connect(duplicate, &QAction::triggered, this,
                [this, item] { Duplicate(item); });
        QAction* copy = menu->addAction(QStringLiteral("Copy"));
        connect(copy, &QAction::triggered, this, [this, item] { Copy(item.key); });
        QAction* showChanges = menu->addAction(QStringLiteral("Show changes"));
        showChanges->setEnabled(CanShowChanges(item.key));
        connect(showChanges, &QAction::triggered, this, [this, item] { ShowChanges(item.key); });
    }
    QAction* trash = menu->addAction(QStringLiteral("Move to trash"));
    connect(trash, &QAction::triggered, this, [this, item] { TrashItem(item); });
    return menu;
}

void NotesPane::AddFolderMenu(QMenu& menu, const Snapshot& folder) {
    QAction* newNote = menu.addAction(QStringLiteral("New note"));
    connect(newNote, &QAction::triggered, this, [this, folder] {
        if (!SameItem(folder)) {
            qCDebug(lcPane).noquote() << "new note in" << folder.key << ": the folder changed; nothing sent";
            return;
        }
        NewNote(folder.key, false);
    });
    QAction* newFolder = menu.addAction(QStringLiteral("New folder"));
    connect(newFolder, &QAction::triggered, this, [this, folder] { AskNewFolder(folder); });
    QAction* rename = menu.addAction(QStringLiteral("Rename"));
    connect(rename, &QAction::triggered, this, [this, folder] {
        const auto now = part_->items.constFind(folder.key);
        const QString current = now == part_->items.cend() ? QString() : now->name;
        const std::optional<QString> name = ask_->Name(tree_, NotesQuestion::Rename, current);
        if (!name) {
            qCDebug(lcPane).noquote() << "rename" << folder.key << ": cancelled";
            return;
        }
        Act(folder, person_actions::kRenameFolder, {{kKeyArg, folder.key}, {kNameArg, *name}});
    });
    AddSortMenu(menu, folder);
}

void NotesPane::AddSortMenu(QMenu& menu, const Snapshot& folder) {
    QMenu* sort = menu.addMenu(QStringLiteral("Sort by"));
    const auto now = part_->items.constFind(folder.key);
    const QString sortBy = now == part_->items.cend() ? QString() : now->sortBy;
    const QString order = now == part_->items.cend() ? QString() : now->order;
    const auto send = [this, folder](bool field, const QString& word) {
        const auto item = part_->items.constFind(folder.key);
        if (item == part_->items.cend()) {
            Act(folder, person_actions::kSortFolder, {});
            return;
        }
        const QString by = field ? word : item->sortBy;
        const QString to = field ? item->order : word;
        Act(folder, person_actions::kSortFolder, {{kKeyArg, folder.key}, {kSortByArg, by}, {kOrderArg, to}});
    };
    for (const SortWord& field : kSortFields) {
        QAction* action = sort->addAction(QString::fromLatin1(field.label));
        action->setCheckable(true);
        action->setChecked(sortBy == ToQString(field.word));
        connect(action, &QAction::triggered, this, [send, word = ToQString(field.word)] { send(true, word); });
    }
    sort->addSeparator();
    for (const SortWord& way : kSortOrders) {
        QAction* action = sort->addAction(QString::fromLatin1(way.label));
        action->setCheckable(true);
        action->setChecked(order == ToQString(way.word));
        connect(action, &QAction::triggered, this, [send, word = ToQString(way.word)] { send(false, word); });
    }
}

}  
