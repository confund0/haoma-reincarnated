
#pragma once

#include <QHash>
#include <QImage>
#include <QPoint>
#include <QPointer>
#include <QString>
#include <QStringList>
#include <QWidget>

#include <array>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <utility>

#include "src/core/send.h"
#include "src/core/video_frame.h"

class QLabel;
class QListView;
class QResizeEvent;
class QStackedWidget;
class QTextDocument;
class QTimer;
class QToolButton;
class QVariantAnimation;

namespace haoma::desktop {

class BubbleDelegate;
class BubbleSelector;
class ChatHeader;
class ComposeBar;
class OriginalMessage;
class DeleteMessage;
class SearchBar;
class TimelineModel;
class VideoCallView;
struct AudioPeaks;
struct CallError;
struct CallsPart;
struct ChatsPart;
struct ContactsPart;
struct DraftsPart;
struct TimelinePart;

namespace theme {
struct Theme;
}

class ChatView final : public QWidget {
    Q_OBJECT

   public:
    ChatView(const ChatsPart* chats, const ContactsPart* contacts, const TimelinePart* timeline,
             const DraftsPart* drafts, const CallsPart* calls, QWidget* parent = nullptr);
    ~ChatView() override;
    ChatView(const ChatView&) = delete;
    ChatView& operator=(const ChatView&) = delete;
    ChatView(ChatView&&) = delete;
    ChatView& operator=(ChatView&&) = delete;

    void Show(const QString& chatId);
    void Follow();
    void FollowChats();
    void SetVideoFrames(const video::CallFrames* frames);
    [[nodiscard]] bool VideoShown() const;
    bool ShowCallWords(const CallError& error);
    void ShowPeaks(const AudioPeaks& peaks);
    void FollowDrafts();
    void CloseDialogs();
    struct RowAt {
        QString chatId;
        QString msgId;
    };
    void SetFrom(const QString& text, const QString& state);
    void FocusMessageBox();
    [[nodiscard]] const QString& ChatId() const;
    void SetTheme(const theme::Theme& theme);

    [[nodiscard]] bool NearBottom() const;
    [[nodiscard]] bool Unseen() const { return unseen_; }

    void FocusSearch();
    [[nodiscard]] QString PulseKey() const;
    static constexpr std::chrono::milliseconds kPulseTime{2000};

    bool CopySelected();

   signals:
    void OlderWanted(const QString& chatId);
    void BottomSeen(const QString& chatId, bool atBottom);
    void MenuWanted(const QString& chatId, const QPoint& globalPos);
    void SearchWanted(const QString& chatId);
    void DetailsWanted(const QString& chatId);
    void CallWanted(const QString& chatId, bool video);
    void HangUpWanted(const QString& callId);
    void MuteWanted(const QString& callId);
    void CameraWanted(const QString& callId);
    void AudioRouteWanted(const QString& stream, const QString& device);
    void AnswerWanted(const QString& callId);
    void AudioVolumeWanted(const QString& stream, double volume);
    void SoundLevelsWanted(bool show);
    void OpenChatWanted(const QString& chatId);
    void Searched(const QString& chatId, const QString& query, int delta);
    void SearchClosed(const QString& chatId);
    void Typed(const QString& chatId, const QString& text);
    void SendWanted(const QString& chatId, const QString& text);
    void AttachWanted(const QString& chatId);
    void FilePasted(const QString& chatId, const QString& path);
    void ImagePasted(const QString& chatId, const QImage& image);
    void ReplyWanted(const QString& chatId, const QString& msgId);
    void ReplyCancelWanted(const QString& chatId);
    void ReplyChipClicked(const QString& chatId, const QString& msgId);
    void EditWanted(const QString& chatId, const QString& msgId);
    void DeleteWanted(const QString& chatId, const QString& msgId);
    void RetryWanted(const QString& chatId, const QString& msgId);
    void OpenWanted(const QString& chatId, const QString& msgId);
    void SaveAsWanted(const QString& chatId, const QString& msgId);
    void CopyImageWanted(const QString& chatId, const QString& msgId);
    void ReactWanted(const send::ReactPick& pick);
    void EditCancelWanted(const QString& chatId);
    void EditSaveWanted(const send::EditSave& save);
    void LinkClicked(const QString& url);
    void CopyWanted(const QString& text, const QString& html);
    void InViewChanged(const QString& chatId, const QStringList& msgIds);
    void ImageClicked(const QString& chatId, const QString& msgId);

   public:
    void SetImages(const QHash<QString, QImage>* images);
    void FollowImages();

   protected:
    void resizeEvent(QResizeEvent* event) override;
    bool eventFilter(QObject* watched, QEvent* event) override;

   private:
    void ReportInView();
    [[nodiscard]] QString ImageAt(const QPoint& pos) const;
    QString shownInViewChat_;
    QStringList shownInView_;
    QString pressedImage_;

    void FollowScroll();
    void FollowRange();
    void FollowTop();
    void SaveAnchor();
    void RestoreAnchor();
    [[nodiscard]] std::pair<qsizetype, std::size_t> FindAnchor() const;
    struct Before {
        QStringList keys;
        QStringList textsOut;
    };
    [[nodiscard]] bool NewRowAfter(Before before) const;
    void SetUnseen(bool unseen);
    void PlaceJump();
    void JumpToLatest();
    void FollowSearch();
    void Land(qsizetype row);
    void FollowReplyMiss();
    [[nodiscard]] QString LinkAt(const QPoint& pos) const;
    [[nodiscard]] QString ChipAt(const QPoint& pos) const;
    [[nodiscard]] std::optional<send::ReactPick> PillAt(const QPoint& pos) const;
    void React(const send::ReactPick& pick);
    bool FollowLinkMouse(QEvent* event);
    void ShowLinkMenu(const QString& url, const QPoint& globalPos);
    bool FollowSelectorMouse(QEvent* event);
    void HoverSelector(const QPoint& pos);
    void PlaceSelector();
    struct Selected {
        QString key;
        int start = 0;
        int end = 0;
        QString text;
    };
    void SetSelected(Selected selected);
    void FollowSelected();
    struct MenuAt {
        QPoint pos;
        QPoint globalPos;
    };
    bool ShowBubbleMenu(const MenuAt& at);
    void AskDelete(const RowAt& at);
    void ConfirmDelete(const RowAt& at);
    void FollowDeleting();
    void FollowReacting();
    bool ScrollByKey(int key);

    [[nodiscard]] QString LastEditable() const;

    void FollowVideo();
    void ShowVideo(const QString& callId);
    void ShowChat();
    void Minimize();

    const TimelinePart* timeline_;
    const DraftsPart* drafts_;
    const CallsPart* calls_;
    QStackedWidget* body_;
    QWidget* chatBody_;
    VideoCallView* video_;
    QString videoOpened_;
    QPointer<QLabel> ghost_;
    QString shownEdit_;
    ChatHeader* header_;
    SearchBar* search_;
    TimelineModel* model_;
    QListView* list_;
    BubbleDelegate* bubbles_;
    QToolButton* jump_;
    ComposeBar* compose_;
    const theme::Theme* theme_;
    bool stuck_ = true;
    bool unseen_ = false;
    struct Anchor {
        QString key;
        int top = 0;
    };
    std::array<Anchor, 2> anchors_{};
    bool following_ = false;
    int olderWantedAt_ = -1;
    std::uint64_t landedCount_ = 0;
    QVariantAnimation* pulse_;
    QString pressedLink_;
    QString pressedChip_;
    std::optional<send::ReactPick> pressedPill_;
    struct ChipClick {
        QString chatId;
        QString msgId;
        QString replyMsgId;
        QString quote;
    };
    std::optional<ChipClick> chipClicked_;
    std::uint64_t missCount_ = 0;
    QPointer<OriginalMessage> original_;
    QPointer<DeleteMessage> deleting_;
    BubbleSelector* selector_;
    QTimer* inViewLater_;
    Selected selected_;
    QString takenText_;
    QMetaObject::Connection focusFollow_;
};

}  
