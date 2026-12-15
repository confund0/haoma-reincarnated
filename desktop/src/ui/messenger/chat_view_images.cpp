
#include <QListView>
#include <QScrollBar>
#include <QStringList>

#include "src/ui/messenger/chat_view.h"
#include "src/ui/messenger/timeline_list.h"

namespace haoma::desktop {

void ChatView::FollowImages() {
    QScrollBar* bar = list_->verticalScrollBar();
    const bool stuck = stuck_;
    bubbles_->ForgetGoneImages();
    SaveAnchor();
    following_ = true;
    list_->doItemsLayout();
    if (stuck) {
        bar->setValue(bar->maximum());
    } else {
        RestoreAnchor();
    }
    following_ = false;
    list_->viewport()->update();
    FollowScroll();
}

void ChatView::ReportInView() {
    const QString chatId = ChatId();
    QStringList msgIds;
    const QRect area = list_->viewport()->rect();
    const QModelIndex top = list_->indexAt(area.topLeft());
    if (top.isValid() && !VideoShown()) {
        for (int row = top.row(); row < model_->rowCount(); ++row) {
            if (!list_->visualRect(model_->index(row)).intersects(area)) {
                break;
            }
            if (!model_->At(row).msgId.isEmpty()) {
                msgIds.append(model_->At(row).msgId);
            }
        }
    }
    if (chatId == shownInViewChat_ && msgIds == shownInView_) {
        return;
    }
    shownInViewChat_ = chatId;
    shownInView_ = msgIds;
    if (!chatId.isEmpty()) {
        emit InViewChanged(chatId, msgIds);
    }
}

QString ChatView::ImageAt(const QPoint& pos) const {
    const QModelIndex index = list_->indexAt(pos);
    if (!index.isValid()) {
        return {};
    }
    const QRect rect = list_->visualRect(index);
    return bubbles_->ImageAt(list_->font(), index.row(), pos - rect.topLeft());
}

}  
