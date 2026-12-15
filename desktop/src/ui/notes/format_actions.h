
#pragma once

#include <QDialog>
#include <QMetaObject>
#include <QObject>
#include <QPointer>
#include <QString>

#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <optional>
#include <utility>

class QAction;
class QComboBox;
class QMenu;
class QToolBar;
class QToolButton;
class QWidget;

namespace haoma::desktop {

class LumosNoteEditor;

enum class FormatItem : std::uint8_t {
    Bold,
    Italic,
    Strike,
    Code,
    Link,
    BulletList,
    OrderedList,
    TaskList,
    Quote,
    Renumber,
    HorizontalLine,
    CodeBlock,
};

enum class TableItem : std::uint8_t {
    Insert,
    NextCell,
    PreviousCell,
    NextRow,
    PreviousRow,
    Format,
};

class FormatActions final : public QObject {
    Q_OBJECT

   public:
    struct Link {
        QString text;
        QString url;
    };
    using AskLink = std::function<std::optional<Link>(QWidget* parent, const QString& text)>;

    struct Places {
        QMenu* insert = nullptr;
        QMenu* format = nullptr;
        QMenu* table = nullptr;
        QToolBar* bar = nullptr;
        QWidget* dialogParent = nullptr;
    };
    explicit FormatActions(const Places& places);

    void SetEditor(LumosNoteEditor* editor);
    void SetAskLink(AskLink ask) { askLink_ = std::move(ask); }

    [[nodiscard]] QAction* Action(FormatItem item) const { return actions_.at(static_cast<std::size_t>(item)); }
    [[nodiscard]] QComboBox* HeadingBox() const { return heading_; }
    [[nodiscard]] QAction* HeadingAction(int level) const { return headings_.at(static_cast<std::size_t>(level)); }
    [[nodiscard]] QAction* Action(TableItem item) const { return tableActions_.at(static_cast<std::size_t>(item)); }
    [[nodiscard]] QToolButton* TableButton() const { return tableButton_; }
    [[nodiscard]] QWidget* TablePicker() const { return tablePicker_; }

   private:
    static constexpr std::size_t kItems = static_cast<std::size_t>(FormatItem::CodeBlock) + 1;
    static constexpr std::size_t kTableItems = static_cast<std::size_t>(TableItem::Format) + 1;
    static constexpr int kLevels = 7;

    QAction* Add(FormatItem item, QMenu* menu, const QString& name);
    void Run(FormatItem item);
    void SetHeading(int level);
    void ToggleLink();
    void BuildTable(const Places& places);
    void InsertTable(LumosNoteEditor* target, int rows, int columns);
    void RunTable(TableItem item);
    void Update();
    [[nodiscard]] std::optional<Link> DialogLink(QWidget* parent, const QString& text);

    QWidget* dialogParent_;
    QToolBar* bar_;
    QPointer<LumosNoteEditor> editor_;
    std::array<QMetaObject::Connection, 3> editorConnections_;
    std::array<QAction*, kItems> actions_{};
    std::array<QAction*, kLevels> headings_{};
    QComboBox* heading_ = nullptr;
    std::array<QAction*, kTableItems> tableActions_{};
    QToolButton* tableButton_ = nullptr;
    QWidget* tablePicker_ = nullptr;
    QPointer<LumosNoteEditor> tableTarget_;
    AskLink askLink_ = [this](QWidget* parent, const QString& text) { return DialogLink(parent, text); };
    QPointer<QDialog> dialog_;
};

}  
