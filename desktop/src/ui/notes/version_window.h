
#pragma once

#include <QColor>
#include <QPlainTextEdit>
#include <QString>
#include <QWidget>

#include <array>
#include <cstddef>
#include <cstdint>
#include <vector>

class QCheckBox;
class QLabel;
class QPushButton;
class QPaintEvent;
class QResizeEvent;

namespace haoma::desktop::theme {
struct Theme;
}

namespace haoma::desktop {

struct VersionText {
    QString text{};
    QString editorText{};
    QString modified{};
};

struct ChangedText {
    QString original{};
    QString originalModified{};
    bool originalKnown = true;
    QString external{};
    QString externalModified{};
    QString externalHash{};
    QString draft{};
    QString draftTime{};
    bool canWrite = true;
};

class LineNumberedText final : public QPlainTextEdit {
   public:
    explicit LineNumberedText(QWidget* parent);

    void SetNumbers(std::vector<QString> numbers, const QColor& fg, const QColor& bg);
    [[nodiscard]] const std::vector<QString>& Numbers() const { return numbers_; }
    void PaintGutter(QPaintEvent* event);

   protected:
    void resizeEvent(QResizeEvent* event) override;

   private:
    [[nodiscard]] int GutterWidth() const;
    void UpdateGutterWidth();

    QWidget* gutter_;
    std::vector<QString> numbers_;
    QColor fg_;
    QColor bg_;
};

class VersionWindow : public QWidget {
    Q_OBJECT

   public:
    VersionWindow(const VersionText& shown, const theme::Theme& theme, QWidget* parent);
    VersionWindow(const ChangedText& changed, const theme::Theme& theme, QWidget* parent);

    void Repaint(const theme::Theme& theme);

    enum class PaneId : std::uint8_t { Original, External, Draft };
    static constexpr std::size_t kPaneCount = 3;

    [[nodiscard]] const ChangedText& Changed() const { return changed_; }
    void DisableUse();
    [[nodiscard]] bool UseDisabled() const { return useDisabled_; }

   signals:
    void UseClicked(haoma::desktop::VersionWindow::PaneId pane);

   private:
    void UpdateDisplay();
    void UpdateChanged();
    void AddClose(QLayout* below);

    VersionText shown_;
    const theme::Theme* theme_;
    LineNumberedText* edit_ = nullptr;
    QCheckBox* original_ = nullptr;
    ChangedText changed_;
    bool isChanged_ = false;
    std::array<LineNumberedText*, kPaneCount> panes_{};
    std::array<QLabel*, kPaneCount> headers_{};
    std::array<QPushButton*, kPaneCount> copies_{};
    std::array<QPushButton*, kPaneCount> uses_{};
    bool useDisabled_ = false;
};

}  
