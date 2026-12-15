
#pragma once

#include <QList>
#include <QString>
#include <QWidget>

class QCheckBox;
class QCloseEvent;
class QGridLayout;
class QKeyEvent;
class QPaintEvent;
class QPushButton;
class QVBoxLayout;

namespace haoma::desktop {

struct AudioDevice;
struct AudioDevices;
struct CameraLine;

namespace theme {
struct Theme;
}

class CallRoutePopup final : public QWidget {
    Q_OBJECT

   public:
    static constexpr int kShownLines = 10;

    explicit CallRoutePopup(const theme::Theme& theme, QWidget* parent = nullptr);

    void Refresh(const AudioDevices& route, bool showLevels, bool cameras);
    void CloseFor(const char* why);

   signals:
    void Picked(const QString& stream, const QString& device);
    void LevelsWanted(bool show);

   protected:
    void paintEvent(QPaintEvent* event) override;
    void keyPressEvent(QKeyEvent* event) override;
    void closeEvent(QCloseEvent* event) override;

   private:
    void BuildMatrix(const AudioDevices& route);
    void AddLine(QGridLayout* grid, int row, const AudioDevice& device, const AudioDevices& route);
    void AddCameras(QGridLayout* grid, int row, const AudioDevices& route);
    struct Heading {
        QString words;
        QString objectName;
        QList<char16_t> heads;
    };
    int AddHeading(QGridLayout* grid, int row, const Heading& heading);
    [[nodiscard]] QPushButton* Cell(const QString& stream, const QString& sideId, const QString& deviceName,
                                    bool current);

    const theme::Theme* theme_;
    QVBoxLayout* layout_;
    QWidget* body_ = nullptr;
    QCheckBox* levels_;
    QList<AudioDevice> devices_;
    QString speaker_;
    QString mic_;
    QList<CameraLine> cameras_;
    QString camera_;
    bool camerasShown_ = false;
    bool built_ = false;
    const char* closeWhy_ = "a click outside";
};

}  
