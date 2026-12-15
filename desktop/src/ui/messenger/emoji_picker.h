
#pragma once

#include <QList>
#include <QWidget>

class QButtonGroup;
class QLabel;
class QLineEdit;
class QListView;
class QModelIndex;
class QStackedWidget;

namespace haoma::desktop {

class EmojiCellDelegate;
class EmojiGridModel;

namespace emoji {
struct Emoji;
}

namespace theme {
struct Theme;
}

class EmojiPicker final : public QWidget {
    Q_OBJECT

   public:
    explicit EmojiPicker(QWidget* parent);

    void SetTheme(const theme::Theme& theme);

    void Open(const QWidget* opener, QRect anchor, int maxHeight);

    static constexpr int kColumns = 8;
    static constexpr int kMinRows = 3;
    static constexpr int kRecentMax = 10;

   signals:
    void Picked(const QString& glyph);
    void CopyWanted(const QString& text);

   protected:
    bool eventFilter(QObject* watched, QEvent* event) override;
    void paintEvent(QPaintEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;

   private:
    void ShowCategory(int button);
    void FollowSearch(const QString& text);
    void Pick(const QModelIndex& index);
    void Fit(int maxHeight);
    void SetCurrent(int row);

    QLineEdit* search_;
    QButtonGroup* categories_;
    QListView* grid_;
    QLabel* none_;
    QStackedWidget* stack_;
    EmojiGridModel* model_;
    EmojiCellDelegate* delegate_;
    const theme::Theme* theme_;
    const QWidget* opener_ = nullptr;
    QList<const emoji::Emoji*> recent_;
    int category_ = 0;
};

}  
