
#pragma once

#include <QPointer>
#include <QWidget>

#include <lumos/commands.hpp>
#include <lumos/types.hpp>

#include <cstddef>
#include <optional>
#include <vector>

class QCheckBox;
class QLabel;
class QLineEdit;
class QPushButton;
class QShortcut;
class QToolButton;

namespace lumos {
struct FindOptions;
}  

namespace haoma::desktop {

class LumosNoteEditor;

class NoteFindBar final : public QWidget {
    Q_OBJECT

   public:
    static constexpr int kMatchLayer = 2;
    static constexpr int kCurrentLayer = 3;

    explicit NoteFindBar(LumosNoteEditor* editor, QWidget* parent = nullptr);

    void OpenFind();
    void OpenReplace();
    void FindNext(bool forward);
    void Clear();

    [[nodiscard]] QLineEdit* PatternField() const { return pattern_; }
    [[nodiscard]] QLineEdit* ReplacementField() const { return replacement_; }
    [[nodiscard]] QCheckBox* CaseBox() const { return case_; }
    [[nodiscard]] QCheckBox* WordBox() const { return word_; }
    [[nodiscard]] QCheckBox* RegexBox() const { return regex_; }
    [[nodiscard]] QPushButton* ReplaceButton() const { return replace_; }
    [[nodiscard]] QPushButton* ReplaceAllButton() const { return replaceAll_; }
    [[nodiscard]] QString CountText() const;
    [[nodiscard]] bool ReplaceShown() const;

   protected:
    bool eventFilter(QObject* watched, QEvent* event) override;

   private:
    void Open(bool replace);
    [[nodiscard]] lumos::FindOptions Options() const;
    bool Recompute();
    void Search();
    void MoveTo(bool forward);
    void ReplaceOne();
    void ReplaceAll();
    void Close();
    void FollowReadOnly();
    [[nodiscard]] std::optional<std::size_t> Nearest(std::size_t pos, bool forward, bool wrap) const;
    void ShowResult();

    QPointer<LumosNoteEditor> editor_;
    QLineEdit* pattern_ = nullptr;
    QLineEdit* replacement_ = nullptr;
    QCheckBox* case_ = nullptr;
    QCheckBox* word_ = nullptr;
    QCheckBox* regex_ = nullptr;
    QToolButton* previous_ = nullptr;
    QToolButton* next_ = nullptr;
    QPushButton* replace_ = nullptr;
    QPushButton* replaceAll_ = nullptr;
    QLabel* count_ = nullptr;
    QToolButton* close_ = nullptr;
    QPointer<QShortcut> textEsc_;
    bool replaceAsked_ = false;
    lumos::FindStatus status_ = lumos::FindStatus::ok;
    bool emptyMatches_ = false;
    bool applying_ = false;
    std::vector<lumos::ByteRange> matches_;
    std::optional<std::size_t> current_;
};

}  
