
#pragma once

#include <QFont>
#include <QString>
#include <QTextEdit>

class QMimeData;
class QTextDocument;

namespace haoma::desktop {

class BubbleSelector final : public QTextEdit {
    Q_OBJECT

   public:
    explicit BubbleSelector(QWidget* list);

    void Take(const QString& key, const QTextDocument& source);
    [[nodiscard]] const QString& Key() const { return key_; }
    void Select(int start, int end);

   signals:
    void Selected(const QString& key, int start, int end);
    void LinkClicked(const QString& url);
    void CopyWanted();
    void ScrollKey(int key);
    void MenuWanted(const QPoint& pos, const QPoint& globalPos);

   protected:
    void paintEvent(QPaintEvent* event) override;
    void keyPressEvent(QKeyEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void mouseReleaseEvent(QMouseEvent* event) override;
    void wheelEvent(QWheelEvent* event) override;
    void contextMenuEvent(QContextMenuEvent* event) override;
    void changeEvent(QEvent* event) override;
    [[nodiscard]] QMimeData* createMimeDataFromSelection() const override;

   private:
    void FollowSelection();

    QString key_;
    bool setting_ = false;
    QString pressedLink_;
    QFont font_;
};

}  
