
#include "src/notes/notes_key.h"

#include <QLoggingCategory>
#include <QRandomGenerator>

#include "src/notes/notes_tree.h"

namespace haoma::desktop::notes {
namespace {

Q_LOGGING_CATEGORY(lcNotes, "haoma.notes")

constexpr int kKeyAttempts = 16;
constexpr quint32 kDigitsMask = 0xFFFF;

}  

KeySource SystemKeySource() {
    return KeySource{[] { return QDateTime::currentDateTimeUtc(); },
                     [] { return static_cast<quint16>(QRandomGenerator::global()->generate() & kDigitsMask); }};
}

NoteKey NewNoteKey(const QString& folder, const QSet<QString>& ids, const KeySource& source) {
    for (int attempt = 0; attempt < kKeyAttempts; ++attempt) {
        const QString id = MakeId(source.now(), source.digits());
        if (!ids.contains(id)) {
            return NoteKey{folder + QLatin1Char('/') + id + kNoteSuffix, id};
        }
        qCDebug(lcNotes) << "new note: id" << id << "is held; next digits";
    }
    qCDebug(lcNotes) << "new note: no free id after" << kKeyAttempts << "tries";
    return {};
}

}  
