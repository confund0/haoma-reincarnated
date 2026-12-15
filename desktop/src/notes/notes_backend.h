
#pragma once

#include <QJsonObject>

namespace haoma::desktop::notes {

class NotesBackend {
   public:
    NotesBackend() = default;
    NotesBackend(const NotesBackend&) = delete;
    NotesBackend& operator=(const NotesBackend&) = delete;
    NotesBackend(NotesBackend&&) = delete;
    NotesBackend& operator=(NotesBackend&&) = delete;
    virtual ~NotesBackend() = default;

    [[nodiscard]] virtual QJsonObject Handle(const QJsonObject& request) = 0;
};

}  
