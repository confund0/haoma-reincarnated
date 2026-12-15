
#pragma once

#include <QImage>
#include <QPointer>
#include <QWidget>

#include <optional>

#include "src/core/send.h"
#include "src/core/styling.h"

class QFont;
class QLabel;
class QPlainTextEdit;
class QTimer;
class QToolButton;

namespace haoma::desktop {

class ComposePill;
class EmojiPicker;
class MarkedTextBox;
class StyleBox;

namespace theme {
struct Theme;
}

class ComposeBar final : public QWidget {
    Q_OBJECT

   public:
    explicit ComposeBar(QWidget* parent = nullptr);
    ~ComposeBar() override;
    ComposeBar(const ComposeBar&) = delete;
    ComposeBar& operator=(const ComposeBar&) = delete;
    ComposeBar(ComposeBar&&) = delete;
    ComposeBar& operator=(ComposeBar&&) = delete;

    void SetTheme(const theme::Theme& theme);

    void ClosePicker();
    struct ReactOpen {
        QString chatId;
        QString msgId;
        QRect anchor;
    };
    void OpenReact(const ReactOpen& open);
    [[nodiscard]] const std::optional<send::ReactPick>& ReactingTo() const { return reactTo_; }
    void SetFrom(const QString& nick, const QString& state);
    void FocusText();
    void SetText(const QString& text);
    void SetReply(const std::optional<QString>& quote);
    [[nodiscard]] static QString ReplyLine(const QString& quote);
    struct EditShown {
        QString before;
        QString refused;
        bool saving = false;
        bool operator==(const EditShown&) const = default;
    };
    void SetEdit(const std::optional<EditShown>& edit);
    [[nodiscard]] static QString EditLine(const QString& before);

   signals:
    void SaveWanted(const QString& text);
    void EditCancelWanted();
    void LastEditWanted();
    void ReplyCancelWanted();
    void Typed(const QString& text);
    void SendWanted(const QString& text);
    void AttachWanted();
    void FilePasted(const QString& path);
    void ImagePasted(const QImage& image);
    void CopyWanted(const QString& text);
    void ReactPicked(const send::ReactPick& pick);

   public:

    [[nodiscard]] static int TextHeight(const QFont& font, int lines);
    [[nodiscard]] static int OneLineHeight(const QFont& font);

    static constexpr int kMaxLines = 5;
    static constexpr int kSideStart = 16;
    static constexpr int kSideEnd = 8;
    static constexpr int kButton = 40;
    static constexpr int kButtonCentre = kSideEnd + (kButton / 2);

   protected:
    bool eventFilter(QObject* watched, QEvent* event) override;
    void hideEvent(QHideEvent* event) override;

   private:
    void Fit();
    void FollowText();
    void Submit();
    void FollowBanner();
    [[nodiscard]] static QString Cut(const QString& quote);
    void CancelBanner();
    void SetReady(bool ready);
    void PaintIcons();
    void PaintFrom();
    void FollowSelection();
    void ApplyStyle(styling::Mark mark);
    void FormatEmoji(int position, int length);

    QWidget* banner_;
    QLabel* bannerText_;
    QToolButton* bannerClose_;
    QLabel* refused_;
    std::optional<EditShown> edit_;
    std::optional<QString> replyQuote_;
    std::optional<send::ReactPick> reactTo_;
    MarkedTextBox* text_;
    ComposePill* pill_;
    QToolButton* emoji_;
    QToolButton* send_;
    EmojiPicker* picker_;
    QTimer* refit_;
    const theme::Theme* theme_;
    bool ready_ = false;
    bool setting_ = false;
    QString fromText_;
    QString fromState_;
    QPointer<StyleBox> styleBox_;
    bool formatting_ = false;
};

}  
