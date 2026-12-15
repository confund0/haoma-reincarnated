
#pragma once

#include <QWidget>

#include <cstdint>
#include <functional>

class QMenu;
class QPlainTextEdit;
class QPoint;

namespace haoma::desktop {

class NoteEditor : public QWidget {
    Q_OBJECT

   public:
    explicit NoteEditor(QWidget* parent = nullptr) : QWidget(parent) {}

    virtual void SetText(const QString& text) = 0;
    [[nodiscard]] virtual QString Text() const = 0;
    [[nodiscard]] virtual int Length() const = 0;
    [[nodiscard]] virtual bool IsModified() const = 0;
    virtual void MarkSaved() = 0;
    virtual void ReplaceText(const QString& text) = 0;
    virtual void SetReadOnly(bool readOnly) = 0;
    [[nodiscard]] virtual bool IsReadOnly() const = 0;
    virtual void Undo() = 0;
    virtual void Redo() = 0;
    [[nodiscard]] virtual bool CanUndo() const = 0;
    [[nodiscard]] virtual bool CanRedo() const = 0;
    [[nodiscard]] virtual std::uint64_t Revision() const = 0;
    virtual void SetShowDraftBar(std::function<bool()> visible, std::function<void()> onClick) = 0;

   signals:
    void TextChanged();
    void ModificationChanged(bool modified);
};

using NoteEditorFactory = std::function<NoteEditor*()>;

[[nodiscard]] NoteEditorFactory PlainNoteEditorFactory();

class PlainNoteEditor final : public NoteEditor {
    Q_OBJECT

   public:
    explicit PlainNoteEditor(QWidget* parent = nullptr);

    void SetText(const QString& text) override;
    [[nodiscard]] QString Text() const override;
    [[nodiscard]] int Length() const override;
    [[nodiscard]] bool IsModified() const override;
    void MarkSaved() override;
    void ReplaceText(const QString& text) override;
    void SetReadOnly(bool readOnly) override;
    [[nodiscard]] bool IsReadOnly() const override;
    void Undo() override;
    void Redo() override;
    [[nodiscard]] bool CanUndo() const override;
    [[nodiscard]] bool CanRedo() const override;
    [[nodiscard]] std::uint64_t Revision() const override { return revision_; }
    void SetShowDraftBar(std::function<bool()> visible, std::function<void()> onClick) override;

    [[nodiscard]] QPlainTextEdit* Edit() const { return edit_; }

    [[nodiscard]] QMenu* MakeMenu(const QPoint& pos);

   private:
    void OnContentsChange(int position, int charsRemoved, int charsAdded);
    void ShowMenu(const QPoint& pos);

    QPlainTextEdit* edit_;
    std::uint64_t revision_ = 0;
    bool loading_ = false;
    std::function<bool()> showDraftBarVisible_;
    std::function<void()> showDraftBarClicked_;
};

}  
