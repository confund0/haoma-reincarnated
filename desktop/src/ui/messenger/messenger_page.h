
#pragma once

#include <QJsonObject>
#include <QList>
#include <QPoint>
#include <QPointer>
#include <QString>
#include <QWidget>

#include <array>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <optional>
#include <string_view>

#include "src/core/video_frame.h"
#include "src/ui/messenger/security_dialogs.h"

class QAction;
class QImage;
class QLabel;
class QTimer;
class QListView;
class QMenu;
class QMessageBox;
class QStackedWidget;
class QTabWidget;
class QToolButton;
class QUrl;

namespace haoma::desktop {

class ChatDetails;
class ChatListModel;
class ChatRowDelegate;
class ChatView;
class FileListPopup;
class ImageViewer;
class InWindowPopup;
class AddContactPage;
class ContactsTab;
class LandingPage;
class LinkDialog;
class OpenQuestion;
class ResetTorDialog;
class RingPopup;
struct OpenReady;
struct AudioPeaks;
class SectionTabs;
class SettingsPage;
class StatusLight;
struct ChatEntry;
struct ChatsPart;
struct StatusPart;
struct Store;
struct TimelinePart;

namespace theme {
struct Theme;
}

class MessengerPage final : public QWidget {
    Q_OBJECT

   public:
    enum class Section : std::uint8_t {
        Chat,
        Details,
        Contacts,
        AddContact,
        Settings,
        Status,
    };
    static constexpr std::size_t kSectionCount = 6;

    struct ViewActions {
        QList<QAction*> themes;
        QAction* zoomIn = nullptr;
        QAction* zoomOut = nullptr;
        QAction* resetZoom = nullptr;
    };

    using Send = std::function<void(std::string_view action, const QJsonObject& args)>;

    MessengerPage(const Store* store, const ViewActions& view, Send send, SecuritySends security,
                  QWidget* parent = nullptr);

    [[nodiscard]] const QList<QMenu*>& Menus() const { return menus_; }
    void SetTheme(const theme::Theme& theme);
    void FollowChats();
    void ShowPeaks(const AudioPeaks& peaks);
    void SetVideoFrames(const video::CallFrames* frames);
    void FollowDrafts();
    void FollowTimeline();
    void FollowStatus();
    void FollowLinkedDevices();
    void FollowInvites();
    void FollowErase();
    void FollowFiles();
    [[nodiscard]] QString StatusWords() const;
    void CloseLinkedQuestions();
    void FollowSelf();
    void FollowLinks();
    void CloseLinkDialog();
    void CloseSecurityDialog();
    void CloseDialogs();
    void AskResetTor();
    void OpenChat(const QString& chatId);
    void OpenSearch(const QString& chatId);
    void OpenDetails(const QString& chatId);

    static constexpr std::chrono::seconds kClockTick{60};

   protected:
    bool eventFilter(QObject* watched, QEvent* event) override;

   private:
    void Open(Section section);
    void CloseShownTab();
    void BuildMenus(const ViewActions& view);
    [[nodiscard]] QWidget* BuildSide();
    [[nodiscard]] QWidget* MakePage(Section section);
    void Close(int index);
    void Drop(Section section);
    [[nodiscard]] ChatDetails* Details() const;
    void AskBeforeLeaving(const std::function<void()>& next);
    [[nodiscard]] SettingsPage* Settings() const;
    void AskBeforeClosingSettings();
    [[nodiscard]] ContactsTab* Contacts() const;
    [[nodiscard]] AddContactPage* AddContact() const;
    [[nodiscard]] bool ContactChatOpen(const QString& peerId) const;
    void OpenContactChat(const QString& peerId);
    [[nodiscard]] Section SectionAt(int index) const;
    void FollowShownTab();
    [[nodiscard]] QString ShownPeer() const;
    void FollowShownPeer();
    void SendShownPeer();
    void FollowFresh();
    void FollowStatusTab();
    void SendShownTab();
    void SendBottom(const QString& chatId, bool atBottom);
    void ShowChatMenu(const QString& chatId, const QPoint& globalPos);
    void PhoneClicked(const ChatEntry& chat, const QPoint& globalPos);
    void ShowPhoneMenu(const ChatEntry& chat, const QPoint& globalPos);
    void CloseChat();
    void MarkOpenChat();
    void OpenChatToType(const QString& chatId);

    SectionTabs* tabs_ = nullptr;
    const Store* store_;
    const ChatsPart* chats_;
    const TimelinePart* timeline_;
    const StatusPart* status_;
    const theme::Theme* theme_;
    Send send_;
    SecuritySends security_;
    QStackedWidget* chatTab_ = nullptr;
    LandingPage* landing_ = nullptr;
    ChatView* chatView_ = nullptr;
    StatusLight* light_ = nullptr;
    QToolButton* ownState_ = nullptr;
    ChatListModel* chatModel_ = nullptr;
    ChatRowDelegate* chatRows_ = nullptr;
    QListView* chatList_ = nullptr;
    QPoint chatPressAt_;
    QPoint chatReleaseAt_;
    QLabel* noChats_ = nullptr;
    QAction* closeTab_ = nullptr;
    std::array<QPointer<QWidget>, kSectionCount> pages_{};
    std::array<QToolButton*, kSectionCount> sectionButtons_{};
    QList<QMenu*> menus_;
    QPointer<LinkDialog> linkDialog_;
    QString chatAskedFor_;
    QLabel* statusWords_ = nullptr;
    quint64 shownWords_ = 0;
    QTimer* statusClear_ = nullptr;
    std::uint64_t shownFileWords_ = 0;
    std::uint64_t shownOpenReady_ = 0;
    void AskSaveAs(const QString& chatId, const QString& msgId);
    void AskExportLogs();
    void AskReplace(const QString& path, std::function<void()> send);
    QPointer<QMessageBox> replace_;
    [[nodiscard]] QString SaveFolder() const;
    void AskAttach(const QString& chatId);
    void ShowAttach(const QString& chatId, const QString& path);
    void AttachPastedImage(const QString& chatId, const QImage& image);
    void EmptyPastes();
    void AskOpen(const OpenReady& ready);
    QPointer<OpenQuestion> openQuestion_;
    std::uint64_t openVisit_ = 0;
    void FollowOpenQuestion();
    void OpenCopy(const QUrl& url);
    std::uint64_t shownImages_ = 0;
    quint64 shownExportWords_ = 0;
    RingPopup* ring_ = nullptr;
    std::uint64_t shownCallError_ = 0;
    std::uint64_t shownCallStatus_ = 0;
    void WireCalls();
    void FollowCalls();
    QPointer<ImageViewer> viewer_;
    QPointer<ResetTorDialog> resetTor_;
    void OpenViewer(const QString& chatId, const QString& msgId);
    void FollowViewer();
    void OpenPopup(InWindowPopup* popup, QWidget* focus = nullptr);
    QPointer<FileListPopup> fileList_;
    void OpenFileList(const QString& chatId);
    void FollowFileList();
    std::optional<Section> lastSection_;
    bool shownPeerDue_ = false;
};

}  
