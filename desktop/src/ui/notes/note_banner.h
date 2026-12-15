
#pragma once

#include <QLatin1StringView>
#include <QString>
#include <QWidget>

#include <array>
#include <cstdint>
#include <cstddef>

class QLabel;
class QPushButton;

namespace haoma::desktop {

class NoteBanner : public QWidget {
    Q_OBJECT

   public:
    enum class Kind : std::uint8_t { Gone, Trashed, Changed, Draft, Refused, DraftRefused, AttachRefused, ReadOnly };
    static constexpr std::size_t kKindCount = 8;

    explicit NoteBanner(QWidget* parent = nullptr);

    void Show(Kind kind, const QString& sentence);
    void Clear(Kind kind);
    [[nodiscard]] QString Text() const;
    [[nodiscard]] bool IsShown(Kind kind) const;
    void SetDiscardLabel(const QString& text);
    void SetShowChangesVisible(bool visible);
    void SetSaveAsShownVisible(bool visible);
    [[nodiscard]] bool SaveAsShownVisible() const { return saveAsShownVisible_; }

   signals:
    void DiscardClicked();
    void HideClicked();
    void SaveAsShownClicked();
    void ShowChangesClicked(Kind kind);
    void WriteBackClicked();
    void RestoreClicked();

   private:
    void Refresh();
    void SetSeverity(QLatin1StringView severity);

    QLabel* text_;
    QPushButton* discard_;
    QPushButton* saveAsShown_;
    QPushButton* hide_;
    QPushButton* showChanges_;
    QPushButton* writeBack_;
    QPushButton* restore_;
    bool showChangesVisible_ = true;
    bool saveAsShownVisible_ = true;
    std::array<QString, kKindCount> sentences_;
};

}  
