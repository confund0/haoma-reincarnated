
#pragma once

#include <QString>

#include <cstdint>
#include <optional>

class QWidget;

namespace haoma::desktop {

enum class NotesQuestion : std::uint8_t { NewFolder, Rename, DeleteForever, EmptyTrash };

class NotesAsk {
   public:
    NotesAsk() = default;
    NotesAsk(const NotesAsk&) = delete;
    NotesAsk& operator=(const NotesAsk&) = delete;
    NotesAsk(NotesAsk&&) = delete;
    NotesAsk& operator=(NotesAsk&&) = delete;
    virtual ~NotesAsk() = default;

    [[nodiscard]] virtual std::optional<QString> Name(QWidget* parent, NotesQuestion question,
                                                      const QString& current) = 0;
    [[nodiscard]] virtual bool Confirm(QWidget* parent, NotesQuestion question) = 0;
};

class DialogAsk final : public NotesAsk {
   public:
    [[nodiscard]] std::optional<QString> Name(QWidget* parent, NotesQuestion question, const QString& current) override;
    [[nodiscard]] bool Confirm(QWidget* parent, NotesQuestion question) override;
};

}  
