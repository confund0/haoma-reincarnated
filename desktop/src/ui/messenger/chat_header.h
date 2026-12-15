
#pragma once

#include <QPoint>
#include <QRect>
#include <QString>
#include <QWidget>

class QContextMenuEvent;
class QLabel;
class QTimer;
class QMouseEvent;
class QPaintEvent;
class QPushButton;
class QResizeEvent;
class QToolButton;

namespace haoma::desktop {

class CallPill;
class GlyphButton;
struct AudioPeaks;
struct CallEntry;
struct CallError;
struct CallsPart;
struct ChatEntry;
struct ChatsPart;
struct ContactsPart;

namespace theme {
struct Theme;
}

class ChatHeader final : public QWidget {
    Q_OBJECT

   public:
    ChatHeader(const ChatsPart* chats, const ContactsPart* contacts, const CallsPart* calls,
               QWidget* parent = nullptr);

    void Show(const QString& chatId);
    [[nodiscard]] const QString& ChatId() const { return chatId_; }
    void Follow();
    void SetTheme(const theme::Theme& theme);

    [[nodiscard]] QString RenamedFrom() const;
    [[nodiscard]] bool ShowsMuted() const;
    [[nodiscard]] QString RetentionShown() const;
    [[nodiscard]] QString NameShown() const;

    [[nodiscard]] QSize sizeHint() const override;

    bool ShowCallWords(const CallError& error);
    void ShowPeaks(const AudioPeaks& peaks);
    void SetVideoShown(bool shown);
    [[nodiscard]] QWidget* ScreenButton() const;
    void FlashScreen();
    void ClosePopup();

   signals:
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
    void VideoWanted(const QString& callId);

   protected:
    void paintEvent(QPaintEvent* event) override;
    void contextMenuEvent(QContextMenuEvent* event) override;
    void resizeEvent(QResizeEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;

   private:
    [[nodiscard]] const ChatEntry* Held() const;
    [[nodiscard]] const CallEntry* LiveCall() const;
    struct NameLine {
        QRect line;
        QString name;
        int marks = 0;
        int end = 0;
    };
    [[nodiscard]] NameLine MeasureName(const ChatEntry& chat) const;
    void FollowCall();
    void FollowElsewhere();
    void PlaceButtons();
    [[nodiscard]] QWidget* Beside() const;
    [[nodiscard]] int ButtonsLeft() const;
    void CallClicked();

    const ChatsPart* chats_;
    const ContactsPart* contacts_;
    const CallsPart* calls_;
    const theme::Theme* theme_;
    QString chatId_;
    QToolButton* search_;
    GlyphButton* call_;
    QPushButton* elsewhere_;
    QString elsewhereChat_;
    CallPill* pill_;
    QLabel* words_;
    QTimer* wordsClear_;
    QString callId_;
    QRect nickRect_;
};

}  
