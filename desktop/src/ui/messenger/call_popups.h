
#pragma once

#include <QString>
#include <QWidget>

class QLabel;
class QPaintEvent;
class QPushButton;
class QTimer;
class QVBoxLayout;

namespace haoma::desktop {

struct CallStream;
struct StreamSide;

namespace theme {
struct Theme;
}

class CallStatsPopup final : public QWidget {
    Q_OBJECT

   public:
    explicit CallStatsPopup(const theme::Theme& theme, QWidget* parent = nullptr);

    void Refresh(const QString& callId, const CallStream& stream, qint64 nowMs);

   protected:
    void paintEvent(QPaintEvent* event) override;

   private:
    struct SideRows {
        QLabel* frames = nullptr;
        QLabel* age = nullptr;
        QLabel* jitter = nullptr;
        qint64 StreamSide::* framesField = nullptr;
    };
    struct Named {
        QString words;
        QString name;
    };
    struct SideSpec {
        Named title;
        QString framesWords;
        qint64 StreamSide::* framesField = nullptr;
    };
    void Title(QVBoxLayout* layout, const QString& words);
    QLabel* Row(QVBoxLayout* layout, const Named& row);
    SideRows Side(QVBoxLayout* layout, const SideSpec& side);

    const theme::Theme* theme_;
    QLabel* callId_ = nullptr;
    SideRows mic_;
    SideRows spk_;
};

class RingPopup final : public QWidget {
    Q_OBJECT

   public:
    explicit RingPopup(QWidget* parent = nullptr);

    bool Ring(const QString& callId, bool video, const QString& from, bool declineOnly);
    void Close();
    void SetTheme(const theme::Theme& theme);
    void ShowWords(const QString& words);
    [[nodiscard]] const QString& CallId() const { return callId_; }

   signals:
    void AnswerWanted(const QString& callId);
    void DeclineWanted(const QString& callId);
    void SilenceWanted(const QString& callId);

   protected:
    void paintEvent(QPaintEvent* event) override;
    bool eventFilter(QObject* watched, QEvent* event) override;

   private:
    void Place();

    const theme::Theme* theme_;
    QLabel* glyph_;
    QLabel* title_;
    QLabel* from_;
    QLabel* words_;
    QPushButton* silence_;
    QPushButton* decline_;
    QPushButton* answer_;
    QTimer* wordsClear_;
    QString callId_;
    QString fromName_;
    bool declineOnly_ = false;
};

class StartCallPopup final : public QWidget {
    Q_OBJECT

   public:
    StartCallPopup(const QString& chatId, const theme::Theme& theme, QWidget* parent = nullptr);

   signals:
    void Picked(const QString& chatId, bool video);

   protected:
    void paintEvent(QPaintEvent* event) override;

   private:
    struct Mode {
        char16_t glyph;
        QStringView name;
        QStringView note;
        bool video;
    };
    QWidget* Row(const Mode& mode);

    QString chatId_;
    const theme::Theme* theme_;
};

}  
