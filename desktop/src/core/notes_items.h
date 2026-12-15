
#pragma once

#include <QString>

#include "src/core/store.h"

namespace haoma::desktop {

inline QString RootOfItem(const NotesPart& notes, const QString& key) {
    QString at = key;
    for (qsizetype steps = 0; steps <= notes.items.size(); ++steps) {
        const auto item = notes.items.constFind(at);
        if (item == notes.items.cend()) {
            return {};
        }
        if (item->parent.isEmpty()) {
            return at;
        }
        at = item->parent;
    }
    return {};
}

inline bool InTrashItem(const NotesPart& notes, const QString& key, const QString& trashRoot) {
    return RootOfItem(notes, key) == trashRoot;
}

inline bool IsRestorable(const NotesPart& notes, const QString& key, const QString& notesRoot) {
    const auto item = notes.items.constFind(key);
    if (item == notes.items.cend() || item->state == NoteState::Gone) {
        return false;
    }
    return item->kind == NoteKind::Note && RootOfItem(notes, key) == notesRoot;
}

}  
