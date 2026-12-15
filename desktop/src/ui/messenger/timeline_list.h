
#pragma once

#include <QAbstractListModel>
#include <QFont>
#include <QHash>
#include <QImage>
#include <QList>
#include <QPixmap>
#include <QRect>
#include <QString>
#include <QStringList>
#include <QStyledItemDelegate>

#include <memory>

#include "src/core/bubble_text.h"
#include "src/core/store.h"

class QAbstractItemView;
class QTextDocument;

namespace haoma::desktop {

namespace theme {
struct Theme;
}

class TimelineModel final : public QAbstractListModel {
    Q_OBJECT

   public:
    explicit TimelineModel(const TimelinePart* timeline, QObject* parent = nullptr);

    void Show(const QString& chatId);
    bool Follow();
    [[nodiscard]] const QString& ChatId() const { return chatId_; }

    [[nodiscard]] int rowCount(const QModelIndex& parent = {}) const override;
    [[nodiscard]] QVariant data(const QModelIndex& index, int role) const override;

    [[nodiscard]] const TimelineRow& At(int row) const { return rows_.at(row); }
    [[nodiscard]] QList<bubble::Pill> PillsAt(int row) const;
    [[nodiscard]] const QStringList& Keys() const { return keys_; }
    [[nodiscard]] QString KeyNow(const QString& key) const { return renamed_.value(key, key); }
    [[nodiscard]] QStringList TextsOut() const;
    [[nodiscard]] QString FailedLineAt(int row) const { return failedLines_.value(row); }
    [[nodiscard]] static QString MsgKey(const QString& msgId);

   private:
    void Take();

    const TimelinePart* timeline_;
    QString chatId_;
    ChatTimeline held_;
    QList<TimelineRow> rows_;
    QStringList keys_;
    QStringList failedLines_;
    QHash<QString, QString> renamed_;
    Reactions reactions_;
};

class BubbleDelegate final : public QStyledItemDelegate {
    Q_OBJECT

   public:
    BubbleDelegate(const TimelineModel* model, const QAbstractItemView* view, QObject* parent = nullptr);
    ~BubbleDelegate() override;
    BubbleDelegate(const BubbleDelegate&) = delete;
    BubbleDelegate& operator=(const BubbleDelegate&) = delete;
    BubbleDelegate(BubbleDelegate&&) = delete;
    BubbleDelegate& operator=(BubbleDelegate&&) = delete;

    void SetTheme(const theme::Theme& theme);
    void ForgetLeftRows();

    [[nodiscard]] static int OneLineHeight(const QFont& font);

    void SetPulse(const QString& key, qreal strength) {
        pulseKey_ = key;
        pulse_ = strength;
    }
    [[nodiscard]] const QString& PulseKey() const { return pulseKey_; }
    [[nodiscard]] qreal Pulse() const { return pulse_; }

    [[nodiscard]] QString LinkAt(const QFont& font, int row, const QPoint& pos) const;
    [[nodiscard]] QString ChipAt(const QFont& font, int row, const QPoint& pos) const;
    struct Chip {
        QRect place;
        QRect inside;
        QFont font;
        QStringList lines;
    };
    [[nodiscard]] Chip ChipOf(const QFont& font, int row) const;
    [[nodiscard]] QString PillAt(const QFont& font, int row, const QPoint& pos) const;
    void SetImages(const QHash<QString, QImage>* images) { images_ = images; }
    void ForgetGoneImages();
    [[nodiscard]] QString ImageAt(const QFont& font, int row, const QPoint& pos) const;

    [[nodiscard]] const QTextDocument* TextDocument(const QFont& font, int row) const;
    [[nodiscard]] QRect TextPlace(const QFont& font, int row) const;
    [[nodiscard]] QRect BubblePlace(const QFont& font, int row) const;
    [[nodiscard]] QString CopyText(int row) const;
    void SetSelected(const QString& key, int start, int end) {
        selectedKey_ = key;
        selectedStart_ = start;
        selectedEnd_ = end;
    }

    void paint(QPainter* painter, const QStyleOptionViewItem& option, const QModelIndex& index) const override;
    [[nodiscard]] QSize sizeHint(const QStyleOptionViewItem& option, const QModelIndex& index) const override;

    struct Shape;

   private:
    [[nodiscard]] QTextDocument* Document(int row, const QFont& font, int width) const;
    [[nodiscard]] Shape ShapeOf(const QFont& font, int row) const;
    [[nodiscard]] int ViewWidth() const;
    [[nodiscard]] int StartPad() const;
    [[nodiscard]] int EndPad() const;

    [[nodiscard]] const QImage* ImageOf(const QString& msgId) const;
    [[nodiscard]] const QPixmap& ScaledOf(const QString& msgId, const QImage& image, QSize size, qreal ratio) const;

    const TimelineModel* model_;
    const QAbstractItemView* view_;
    const theme::Theme* theme_;
    const QHash<QString, QImage>* images_ = nullptr;
    struct Scaled {
        qint64 cacheKey = 0;
        QPixmap pixmap;
    };
    mutable QHash<QString, Scaled> scaled_;
    struct Cached;
    mutable QHash<QString, std::shared_ptr<Cached>> documents_;
    mutable QFont documentFont_;
    QString pulseKey_;
    qreal pulse_ = 0;
    QString selectedKey_;
    int selectedStart_ = 0;
    int selectedEnd_ = 0;
};

}  
