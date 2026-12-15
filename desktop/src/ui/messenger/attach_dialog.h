
#pragma once

#include <QSize>
#include <QString>

#include <optional>

#include "src/core/files.h"
#include "src/ui/messenger/in_window_popup.h"

class QLabel;
class QPlainTextEdit;
class QPushButton;

namespace haoma::desktop {

namespace attach {

inline constexpr qint64 kMinToggleBytes = 500'000;
inline constexpr int kDaemonLongEdge = 1920;

[[nodiscard]] bool Compressible(const QString& mime);
[[nodiscard]] bool ShowsToggle(const QString& mime, qint64 size);
[[nodiscard]] bool KeepsMetadata(const QString& mime);
[[nodiscard]] std::optional<qint64> EstimateBytes(qint64 size, QSize dims);
[[nodiscard]] QString ExtensionLabel(const QString& name);
struct Subtitle {
    QString mime;
    qint64 size = 0;
    std::optional<qint64> estimate;
    bool compressed = true;
};
[[nodiscard]] QString SubtitleOf(const Subtitle& subtitle);

}  

class AttachDialog final : public InWindowPopup {
    Q_OBJECT

   public:
    struct Pick {
        QString chatId;
        QString label;
        QString path;
    };
    AttachDialog(const Pick& pick, const theme::Theme& theme, QWidget* parent);

    [[nodiscard]] const QString& ChatId() const { return pick_.chatId; }
    [[nodiscard]] const QString& Path() const { return pick_.path; }
    [[nodiscard]] QPlainTextEdit* Caption() const { return caption_; }

   signals:
    void SendWanted(const files::SendAt& at);

   protected:
    bool eventFilter(QObject* watched, QEvent* event) override;

   private:
    void FollowToggle();

    Pick pick_;
    QString mime_;
    qint64 size_ = 0;
    QSize dims_;
    bool compressed_ = true;
    QLabel* details_;
    QPushButton* toggle_;
    QPlainTextEdit* caption_;
    QPushButton* send_ = nullptr;
};

}  
