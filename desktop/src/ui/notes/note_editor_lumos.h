
#pragma once

#include "src/ui/notes/note_editor.h"

#include <QColor>
#include <QFont>
#include <QStringList>

#include <cstdint>
#include <functional>

namespace lumos::qt {
class SourceEditor;
struct StyleTable;
}  

namespace haoma::desktop {

[[nodiscard]] QFont NoteFont(const QString& family = {});

[[nodiscard]] NoteEditorFactory LumosNoteEditorFactory();

enum class AttachMode : std::uint8_t { Picture, File };

class LumosNoteEditor final : public NoteEditor {
    Q_OBJECT

   public:
    explicit LumosNoteEditor(QWidget* parent = nullptr);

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
    void SetMaxTextWidth(int chars);
    void SetNoteFont(const QString& family);
    void SetStyleTable(const lumos::qt::StyleTable& table);
    void SetListMarkColour(const QColor& colour);
    [[nodiscard]] QColor ListMarkColour() const { return listMarkColour_; }
    [[nodiscard]] std::uint64_t Revision() const override { return revision_; }
    void SetShowDraftBar(std::function<bool()> visible, std::function<void()> onClick) override;
    bool InsertAttachment(const QString& link, const QString& name, bool image, bool breakBefore);
    void SetAttachable(std::function<bool()> attachable) { attachable_ = std::move(attachable); }

    [[nodiscard]] lumos::qt::SourceEditor* Editor() const { return edit_; }

    [[nodiscard]] QMenu* MakeMenu(const QPoint& pos);

    static constexpr int kListMarkLayer = 1;

   signals:
    void ReadOnlyChanged(bool readOnly);
    void Loaded();
    void AttachAsked(AttachMode mode);
    void FilesDropped(const QStringList& paths);
    void OpenAsked(const QString& url, bool image);
    void OpenWebAsked(const QString& url);
    void OpenNotAttachment();

   protected:
    bool eventFilter(QObject* watched, QEvent* event) override;

   private:
    void OnTextChanged();
    void ShowMenu(const QPoint& pos);
    void UpdateListMarks();

    lumos::qt::SourceEditor* edit_;
    QColor listMarkColour_;
    std::uint64_t revision_ = 0;
    std::uint64_t loads_ = 0;
    [[nodiscard]] bool Attachable() const;

    std::function<bool()> attachable_;
    std::function<bool()> showDraftBarVisible_;
    std::function<void()> showDraftBarClicked_;
};

}  
