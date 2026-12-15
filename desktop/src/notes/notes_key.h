
#pragma once

#include <QDateTime>
#include <QSet>
#include <QString>
#include <QtGlobal>

#include <functional>

#include "src/core/store.h"

namespace haoma::desktop::notes {

struct KeySource {
    std::function<QDateTime()> now;
    std::function<quint16()> digits;
};

[[nodiscard]] KeySource SystemKeySource();

[[nodiscard]] NoteKey NewNoteKey(const QString& folder, const QSet<QString>& ids, const KeySource& source);

}  
