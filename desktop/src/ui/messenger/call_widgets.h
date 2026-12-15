
#pragma once

#include <QAbstractButton>
#include <QLoggingCategory>
#include <QPointer>
#include <QString>
#include <QWidget>

#include <chrono>

class QLabel;
class QPaintEvent;
class QPushButton;
class QTimer;
class QVariantAnimation;
class QVBoxLayout;

namespace haoma::desktop {

class CallLevels;
class CallRoutePopup;
class CallStatsPopup;
struct AudioPeaks;
struct CallEntry;
struct CallsPart;
struct CallStream;

namespace theme {
struct Theme;
}

Q_DECLARE_LOGGING_CATEGORY(lcCallUi)

namespace callwidgets {

inline constexpr char16_t kPhone = 0xF095;
inline constexpr char16_t kHeadset = 0xF590;
inline constexpr char16_t kVideo = 0xF03D;
inline constexpr char16_t kVideoSlash = 0xF4E2;
inline constexpr char16_t kMicrophone = 0xF130;
inline constexpr char16_t kMicrophoneSlash = 0xF131;
inline constexpr char16_t kVolumeUp = 0xF028;
inline constexpr char16_t kHeadphones = 0xF025;
inline constexpr char16_t kBluetooth = 0xF294;
inline constexpr char16_t kMinimize = 0xF2D1;
inline constexpr char16_t kDesktop = 0xF390;
inline constexpr char16_t kGear = 0xF013;

inline constexpr std::chrono::milliseconds kWordsFor{4000};

inline constexpr QStringView kNoValue(u"—");

QString IconFamily();

char16_t KindGlyph(const QString& kind);
QString GlyphFont(char16_t glyph);

QString PillStatus(const CallEntry& call, qint64 nowSecs);

}  

class GlyphButton final : public QAbstractButton {
    Q_OBJECT

   public:
    struct Glyph {
        char16_t codePoint;
        double scale;
    };
    explicit GlyphButton(Glyph glyph, QWidget* parent = nullptr);

    void SetLook(const QColor& glyph, const QColor& disc, const QColor& hover);

   protected:
    void paintEvent(QPaintEvent* event) override;
    void enterEvent(QEnterEvent* event) override;
    void leaveEvent(QEvent* event) override;

   private:
    char16_t glyph_;
    double scale_;
    QColor glyphColour_;
    QColor disc_;
    QColor hover_;
};

class CallPill final : public QWidget {
    Q_OBJECT

   public:
    explicit CallPill(QWidget* parent = nullptr);

    void Show(const CallEntry& call);
    void Hide();
    void SetTheme(const theme::Theme& theme);
    void SetCalls(const CallsPart* calls) { calls_ = calls; }
    void ShowWords(const QString& words);
    [[nodiscard]] const QString& CallId() const { return callId_; }
    [[nodiscard]] QString Shown() const { return words_.isEmpty() ? status_ : words_; }
    void ShowPeaks(const AudioPeaks& peaks);
    void SetVideoShown(bool shown);
    void FlashScreen();
    [[nodiscard]] QWidget* ScreenButton() const;

    [[nodiscard]] QSize sizeHint() const override;

   signals:
    void HangUpWanted(const QString& callId);
    void MuteWanted(const QString& callId);
    void CameraWanted(const QString& callId);
    void AudioRouteWanted(const QString& stream, const QString& device);
    void AnswerWanted(const QString& callId);
    void AudioVolumeWanted(const QString& stream, double volume);
    void SoundLevelsWanted(bool show);
    void Resized();
    void VideoWanted(const QString& callId);

   protected:
    void paintEvent(QPaintEvent* event) override;
    void resizeEvent(QResizeEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;

   private:
    void Tick();
    void FollowLive();
    void OpenStats();
    void CloseStats();
    void OpenRoute();
    void CloseRoute();
    [[nodiscard]] QFont StatusFont() const;
    [[nodiscard]] QFont DotFont() const;

    [[nodiscard]] int FillWidth() const;
    [[nodiscard]] int OutsideWidth() const;

    const theme::Theme* theme_;
    GlyphButton* end_;
    GlyphButton* answer_;
    GlyphButton* screen_;
    QVariantAnimation* flash_;
    QLabel* stats_;
    QPushButton* camera_;
    QPushButton* route_;
    QPushButton* mic_;
    CallLevels* levels_;
    QTimer* tick_;
    QTimer* wordsClear_;
    const CallsPart* calls_ = nullptr;
    QPointer<CallStatsPopup> statsPopup_;
    QPointer<CallRoutePopup> routePopup_;
    QString callId_;
    qint64 startedAt_ = 0;
    bool accepted_ = false;
    bool video_ = false;
    bool routeShown_ = false;
    bool ringingIn_ = false;
    bool answerShown_ = false;
    bool levelsShown_ = false;
    bool videoShown_ = false;
    bool screenShown_ = false;
    QString status_;
    QString words_;
};

}  
