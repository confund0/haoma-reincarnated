
#ifndef HAOMA_DEV_SCRIPT
#error "development code: only a build with HAOMA_DEV_SCRIPT=ON builds it"
#endif

#include "src/dev/script_runner.h"

#include <QByteArray>
#include <QByteArrayView>
#include <QFile>
#include <QHash>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonParseError>
#include <QJsonValue>
#include <QList>
#include <QStringList>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string_view>
#include <utility>

#include "src/core/dispatcher.h"
#include "src/core/events_map.h"
#include "src/core/screens.h"
#include "src/core/secret_text.h"
#include "src/core/store.h"

namespace haoma::desktop::dev {
namespace {

constexpr auto kIndex = MakeIndex(kEventsMap);

bool Answers(const QString& request, const QJsonObject& frame) {
    const QString type = frame.value(QLatin1StringView("type")).toString();
    if (type == ToQString(wire::kError)) {
        return true;
    }
    const QByteArray utf8 = request.toUtf8();
    const std::optional<std::size_t> place = PlaceOf(kIndex, Source::Haoma, Kind::Request, View(utf8));
    if (!place) {
        return false;
    }
    return std::ranges::any_of(kEventsMap.at(*place).links.Items(), [&](const Link& link) {
        return link.source == Source::Haoma && ToQString(link.name) == type;
    });
}

qsizetype SkipSpace(QByteArrayView text, qsizetype at) {
    while (at < text.size() && (text[at] == ' ' || text[at] == '\n' || text[at] == '\t' || text[at] == '\r')) {
        ++at;
    }
    return at;
}

qsizetype SkipString(QByteArrayView text, qsizetype at) {
    for (qsizetype i = at + 1; i < text.size(); ++i) {
        if (text[i] == '\\') {
            ++i;
        } else if (text[i] == '"') {
            return i + 1;
        }
    }
    return -1;
}

qsizetype SkipValue(QByteArrayView text, qsizetype at) {
    if (at >= text.size()) {
        return -1;
    }
    if (text[at] == '"') {
        return SkipString(text, at);
    }
    if (text[at] == '{' || text[at] == '[') {
        int depth = 0;
        qsizetype i = at;
        while (i < text.size()) {
            const char c = text[i];
            if (c == '"') {
                i = SkipString(text, i);
                if (i < 0) {
                    return -1;
                }
                continue;
            }
            if (c == '{' || c == '[') {
                ++depth;
            } else if ((c == '}' || c == ']') && --depth == 0) {
                return i + 1;
            }
            ++i;
        }
        return -1;
    }
    qsizetype i = at;
    while (i < text.size() && text[i] != ',' && text[i] != '}') {
        ++i;
    }
    return i;
}

enum class Field : std::uint8_t { Type, Verb, Id };

QByteArrayView KeyOf(Field field) {
    switch (field) {
        case Field::Type:
            return "type";
        case Field::Verb:
            return "verb";
        case Field::Id:
            return "id";
    }
    return {};
}

std::optional<QString> TopLevelString(QByteArrayView text, Field field) {
    const QByteArrayView key = KeyOf(field);
    qsizetype i = SkipSpace(text, 0);
    if (i >= text.size() || text[i] != '{') {
        return std::nullopt;
    }
    i = SkipSpace(text, i + 1);
    while (i < text.size() && text[i] == '"') {
        const qsizetype keyEnd = SkipString(text, i);
        if (keyEnd < 0) {
            return std::nullopt;
        }
        const QByteArrayView name = text.sliced(i + 1, keyEnd - i - 2);
        i = SkipSpace(text, keyEnd);
        if (i >= text.size() || text[i] != ':') {
            return std::nullopt;
        }
        i = SkipSpace(text, i + 1);
        const qsizetype valueEnd = SkipValue(text, i);
        if (valueEnd < 0) {
            return std::nullopt;
        }
        if (name == key) {
            if (text[i] != '"') {
                return std::nullopt;
            }
            return QString::fromUtf8(text.sliced(i + 1, valueEnd - i - 2));
        }
        i = SkipSpace(text, valueEnd);
        if (i < text.size() && text[i] == ',') {
            i = SkipSpace(text, i + 1);
        }
    }
    return std::nullopt;
}

int LockRank(const QString& mode) {
    const auto ranks = std::to_array<std::string_view>(
        {keeper::kModeUnlocked, keeper::kModeSoftLock, keeper::kModeSafeLock, keeper::kModeHardLock});
    for (std::size_t i = 0; i < ranks.size(); ++i) {
        if (mode == ToQString(ranks.at(i))) {
            return static_cast<int>(i);
        }
    }
    return -1;
}

bool ReasonFits(const QString& reason, ModeMove move) {
    const bool more = move.after > move.before;
    if (reason == ToQString(keeper::kReasonIdle) || reason == ToQString(keeper::kReasonPanic) ||
        reason == ToQString(keeper::kReasonPinValidity) ||
        reason == ToQString(keeper::kReasonPinAttempts) || reason == ToQString(keeper::kReasonDaemonDied)) {
        return more;
    }
    if (reason == ToQString(keeper::kReasonDaemonFailed)) {
        return more || (move.before == LockRank(ToQString(keeper::kModeHardLock)) &&
                        move.after == LockRank(ToQString(keeper::kModeSafeLock)));
    }
    if (reason == ToQString(keeper::kReasonPerson)) {
        return more || move.after == LockRank(ToQString(keeper::kModeUnlocked));
    }
    return false;
}

QString IdleTarget(const QString& action) {
    if (action == ToQString(keeper::kModeSoftLock) || action == ToQString(keeper::kModeHardLock)) {
        return action;
    }
    return ToQString(keeper::kModeSafeLock);
}

QString PanicTarget(const QString& action) {
    if (action.isEmpty()) {
        return ToQString(keeper::kModeSoftLock);
    }
    if (action == ToQString(keeper::kModeHardLock) || action == ToQString(keeper::kPanicActionSelfDestruct)) {
        return ToQString(keeper::kModeHardLock);
    }
    return ToQString(keeper::kModeSafeLock);
}

}  

Runner::Runner(Options options, Print print, Store* store, Dispatcher* dispatcher)
    : options_(std::move(options)), print_(std::move(print)), store_(store), dispatcher_(dispatcher) {}

void Runner::OnText(const QJsonObject& note) {
    ++texts_;
    print_(QStringLiteral("%1 text %2").arg(line_).arg(note.value(QStringLiteral("key")).toString()));
}

void ScriptOutbox::ToHaoma(const QByteArray& frame) {
    Sent sent;
    sent.source = Source::Haoma;
    sent.name = TopLevelString(frame, Field::Type).value_or(QStringLiteral("?"));
    sent.id = TopLevelString(frame, Field::Id).value_or(QString());
    if (View(sent.name.toUtf8()) == wire::kClientLockState) {
        const QJsonValue soft = QJsonDocument::fromJson(frame)
                                    .object()
                                    .value(QLatin1StringView("payload"))
                                    .toObject()
                                    .value(QLatin1StringView("soft_locked"));
        if (soft.isBool()) {
            sent.softLocked = soft.toBool();
        }
    }
    onSent_(std::move(sent));
}

void ScriptOutbox::ToKeeper(const QByteArray& line) {
    Sent sent;
    sent.source = Source::Keeper;
    sent.name = TopLevelString(line, Field::Verb).value_or(QStringLiteral("?"));
    sent.id = TopLevelString(line, Field::Id).value_or(QString());
    onSent_(std::move(sent));
}

void ScriptOutbox::ToDisk(const QJsonObject& request) {
    Sent sent;
    sent.source = Source::Disk;
    sent.name = request.value(QLatin1StringView("verb")).toString();
    sent.id = request.value(QLatin1StringView("id")).toString();
    if (View(sent.name.toUtf8()) == disk::kOpenNote) {
        sent.reload = request.value(QLatin1StringView("reload")).toBool();
        sent.check = request.value(QLatin1StringView("check")).toBool();
    }
    onSent_(std::move(sent));
}

void Runner::OnSent(Sent sent) {
    NoteScreen();
    sent.screen = store_->lock.screen;
    QString text = QStringLiteral("%1 out %2 %3").arg(line_).arg(SourceWord(sent.source), sent.name);
    if (!sent.id.isEmpty()) {
        text += QStringLiteral(" id ") + sent.id;
    }
    print_(text);
    if (sent.source == Source::Keeper && !sent.id.isEmpty()) {
        keeperIds_.append(sent.id);
    }
    if (sent.source == Source::Disk && !sent.id.isEmpty()) {
        diskIds_.append(sent.id);
        diskNames_.insert(sent.id, sent.name);
    }
    sent_.append(std::move(sent));
}

void Runner::Pass(const QString& check) {
    ++result_.passed;
    print_(QStringLiteral("PASS %1 %2").arg(line_).arg(check));
}

void Runner::Failed(const QString& check, const QString& seen) {
    ++result_.failed;
    print_(QStringLiteral("FAIL %1 %2: %3").arg(line_).arg(check, seen));
}

void Runner::NoteScreen() {
    if (store_->lock.screen == screen_) {
        return;
    }
    print_(QStringLiteral("%1 screen %2 -> %3")
               .arg(line_)
               .arg(ToQString(screens::ScreenWord(screen_)), ToQString(screens::ScreenWord(store_->lock.screen))));
    screen_ = store_->lock.screen;
}

QString Runner::NotesActual(const std::pair<QString, QString>& pair) const {
    const QString& key = pair.first;
    const NotesPart& notes = store_->coverNotes;
    const auto keysOrNone = [](const QStringList& keys) {
        return keys.isEmpty() ? QStringLiteral("none") : keys.join(QLatin1Char(','));
    };
    if (key == QLatin1StringView("open")) {
        return keysOrNone(notes.openNotes.keys());
    }
    if (key == QLatin1StringView("tab-order")) {
        return keysOrNone(notes.openOrder);
    }
    if (key == QLatin1StringView("loading")) {
        QStringList loading;
        for (auto it = notes.openNotes.cbegin(); it != notes.openNotes.cend(); ++it) {
            if (it->loading) {
                loading.append(it.key());
            }
        }
        return keysOrNone(loading);
    }
    if (key == QLatin1StringView("active")) {
        return notes.active.isEmpty() ? QStringLiteral("none") : notes.active;
    }
    if (key == QLatin1StringView("fresh")) {
        QStringList keys(notes.fresh.cbegin(), notes.fresh.cend());
        keys.sort();
        return keysOrNone(keys);
    }
    if (key == QLatin1StringView("read-only")) {
        return QString::number(std::ranges::count_if(notes.openNotes, [](const OpenNote& open) { return open.readOnly; }));
    }
    if (key == QLatin1StringView("texts")) {
        return QString::number(texts_);
    }
    if (key == QLatin1StringView("tree-rev")) {
        return QString::number(notes.treeRev);
    }
    if (key == QLatin1StringView("trash-old")) {
        return notes.trashOld ? QStringLiteral("yes") : QStringLiteral("no");
    }
    if (key == QLatin1StringView("disk-error")) {
        return notes.diskError.isEmpty() ? QStringLiteral("none") : notes.diskError;
    }
    if (key == QLatin1StringView("refused-request")) {
        return notes.refusedRequest.isEmpty() ? QStringLiteral("none") : notes.refusedRequest;
    }
    if (key == QLatin1StringView("sort")) {
        const QString folder = pair.second.left(pair.second.indexOf(QLatin1Char(':')));
        const auto item = notes.items.constFind(folder);
        if (item == notes.items.cend() || item->kind != NoteKind::Folder) {
            return folder + QStringLiteral(": no folder");
        }
        return folder + QLatin1Char(':') + item->sortBy + QLatin1Char(':') + item->order;
    }
    if (key == QLatin1StringView("disk-changes")) {
        const QString noteKey = pair.second.left(pair.second.indexOf(QLatin1Char(':')));
        const auto open = notes.openNotes.constFind(noteKey);
        if (open == notes.openNotes.cend()) {
            return noteKey + QStringLiteral(": no open note");
        }
        return noteKey + QLatin1Char(':') + QString::number(open->diskChanges);
    }
    if (key == QLatin1StringView("garbage")) {
        qint64 sum = 0;
        for (const qint64 count : notes.garbage) {
            sum += count;
        }
        return QString::number(sum);
    }
    const auto rootOf = [&notes](const NoteItem& item) {
        const NoteItem* at = &item;
        for (qsizetype steps = 0; steps <= notes.items.size(); ++steps) {
            if (at->parent.isEmpty()) {
                return at->key;
            }
            const auto up = notes.items.constFind(at->parent);
            if (up == notes.items.cend()) {
                return QString();
            }
            at = &*up;
        }
        return QString();
    };
    const QString notesRoot = ToQString(disk::kNotesArea);
    const QString trashRoot = ToQString(disk::kTrashArea);
    qsizetype count = 0;
    for (const NoteItem& item : notes.items) {
        const bool there = item.state != NoteState::Gone;
        const bool inArea = there && !item.parent.isEmpty();
        bool counted = false;
        if (key == QLatin1StringView("notes")) {
            counted = inArea && item.kind == NoteKind::Note && rootOf(item) == notesRoot;
        } else if (key == QLatin1StringView("imported")) {
            counted = inArea && item.kind == NoteKind::Imported && rootOf(item) == notesRoot;
        } else if (key == QLatin1StringView("gone")) {
            counted = !there;
        } else if (key == QLatin1StringView("trash")) {
            counted = inArea && rootOf(item) == trashRoot;
        } else if (key == QLatin1StringView("drafts")) {
            counted = there && item.draft;
        }
        if (counted) {
            ++count;
        }
    }
    return QString::number(count);
}

QString Runner::Actual(const std::pair<QString, QString>& pair) const {
    const QString& key = pair.first;
    const LockPart& lock = store_->lock;
    if (IsNotesCount(key) || IsNotesKeyList(key) || key == QLatin1StringView("disk-error") ||
        key == QLatin1StringView("refused-request") || key == QLatin1StringView("sort") ||
        key == QLatin1StringView("trash-old") || key == QLatin1StringView("disk-changes")) {
        return NotesActual(pair);
    }
    if (key == QLatin1StringView("haoma-addr")) {
        return store_->session.apiAddr.isEmpty() ? QStringLiteral("empty") : QStringLiteral("set");
    }
    if (key == QLatin1StringView("theme")) {
        return store_->settings.theme.isEmpty() ? QStringLiteral("none") : store_->settings.theme;
    }
    if (key == QLatin1StringView("reveal-open-note")) {
        return store_->settings.revealOpenNote ? QStringLiteral("yes") : QStringLiteral("no");
    }
    if (key == QLatin1StringView("restore-tabs")) {
        return store_->settings.restoreTabs ? QStringLiteral("yes") : QStringLiteral("no");
    }
    if (key == QLatin1StringView("zoom")) {
        return qFuzzyCompare(store_->settings.zoom, pair.second.toDouble()) ? pair.second
                                                                          : QString::number(store_->settings.zoom);
    }
    if (key == QLatin1StringView("note-width")) {
        return QString::number(store_->settings.noteMaxWidth);
    }
    if (key == QLatin1StringView("delivery")) {
        const QString msgId = pair.second.left(pair.second.indexOf(QLatin1Char(':')));
        for (const ChatTimeline& chat : store_->timeline.chats) {
            for (const TimelineRow& row : chat.rows) {
                if (row.msgId == msgId) {
                    return msgId + QLatin1Char(':') + row.deliveryState;
                }
            }
        }
        return msgId + QStringLiteral(": no row");
    }
    if (key == QLatin1StringView("screen")) {
        return ToQString(screens::ScreenWord(lock.screen));
    }
    if (key == QLatin1StringView("mode")) {
        return lock.mode.isEmpty() ? QStringLiteral("none") : lock.mode;
    }
    if (key == QLatin1StringView("shown")) {
        return lock.windowShown ? QStringLiteral("yes") : QStringLiteral("no");
    }
    if (key == QLatin1StringView("quitting")) {
        return lock.quitting ? QStringLiteral("yes") : QStringLiteral("no");
    }
    if (key == QLatin1StringView("pin-checks")) {
        return QString::number(lock.pinChecks);
    }
    if (key == QLatin1StringView("locks-out")) {
        return QString::number(lock.locksOut);
    }
    if (key == QLatin1StringView("strikes")) {
        return QString::number(lock.passphraseStrikes);
    }
    if (key == QLatin1StringView("refused")) {
        return lock.refusedCode.isEmpty() ? QStringLiteral("none") : lock.refusedCode;
    }
    if (key == QLatin1StringView("pending")) {
        return QString::number(dispatcher_->PendingCount());
    }
    if (key == QLatin1StringView("haoma")) {
        return store_->session.haomaConnected ? QStringLiteral("up") : QStringLiteral("down");
    }
    if (key == QLatin1StringView("rows")) {
        qsizetype rows = 0;
        for (const ChatTimeline& chat : store_->timeline.chats) {
            rows += chat.rows.size();
        }
        return QString::number(rows);
    }
    return QStringLiteral("?");
}

QString Runner::OldestKeeperId() const {
    for (const QString& id : keeperIds_) {
        if (dispatcher_->IsPending(id)) {
            return id;
        }
    }
    return {};
}

QStringList Runner::Unchecked() const {
    QStringList names;
    for (qsizetype i = checked_; i < sent_.size(); ++i) {
        names.append(SourceWord(sent_.at(i).source) + QLatin1Char(' ') + sent_.at(i).name);
    }
    return names;
}

std::optional<QJsonObject> Runner::LoadFixture(const QString& name) {
    if (options_.corpusDir.isEmpty()) {
        return std::nullopt;
    }
    QFile file(options_.corpusDir + QLatin1Char('/') + name + QStringLiteral(".json"));
    if (!file.open(QIODevice::ReadOnly)) {
        return std::nullopt;
    }
    const QJsonDocument doc = QJsonDocument::fromJson(file.readAll());
    if (!doc.isObject()) {
        return std::nullopt;
    }
    return doc.object();
}

void Runner::Action(const Step& step) {
    const Source source = step.verb == Verb::System ? Source::System : Source::Person;
    print_(QStringLiteral("%1 in %2 %3").arg(line_).arg(SourceWord(source), step.name));
    const QByteArray name = step.name.toUtf8();
    dispatcher_->OnAction(source, View(name), step.json);
}

void Runner::Request(const Step& step) {
    const QByteArray name = step.name.toUtf8();
    if (step.source == Source::Keeper &&
        (View(name) == keeper::kIdle || View(name) == keeper::kLock || View(name) == keeper::kPanic)) {
        Failed(QStringLiteral("request keeper %1 comes only from an action").arg(step.name),
               QStringLiteral("a screen sent it; not sent"));
        return;
    }
    if (step.source == Source::Disk && View(name) != disk::kSaveNote && View(name) != disk::kWriteDraft &&
        View(name) != disk::kWriteBack && View(name) != disk::kReadNote) {
        Failed(QStringLiteral("request disk %1 comes only from an action").arg(step.name),
               QStringLiteral("a screen sent it; not sent"));
        return;
    }
    std::string_view action;
    if (step.source == Source::Keeper && View(name) == keeper::kCheckPin) {
        action = person_actions::kSubmitUnlockPin;
    } else if (step.source == Source::Keeper && View(name) == keeper::kUnlock) {
        action = person_actions::kSubmitPassphrase;
    }
    if (!action.empty()) {
        const QString check =
            QStringLiteral("request keeper %1 right after person %2 moved the screen").arg(step.name, ToQString(action));
        const bool after = lastEvent_ != nullptr && lastEvent_->verb == Verb::Person &&
                           lastEvent_->name == ToQString(action);
        if (!after) {
            Failed(check, lastEvent_ == nullptr
                              ? QStringLiteral("no event before it")
                              : QStringLiteral("line %1 is the event before it").arg(lastEvent_->line));
        } else if (!lastEventMoved_) {
            Failed(check, QStringLiteral("line %1 did not move the screen").arg(lastEvent_->line));
        }
    }
    print_(QStringLiteral("%1 request %2 %3").arg(line_).arg(SourceWord(step.source), step.name));
    if (step.source == Source::Keeper && (View(name) == keeper::kCheckPin || View(name) == keeper::kUnlock)) {
        const bool isPin = View(name) == keeper::kCheckPin;
        const QString field = isPin ? QStringLiteral("pin") : QStringLiteral("passphrase");
        const QJsonValue value = step.json.value(field);
        if (!value.isString()) {
            Failed(QStringLiteral("request keeper %1 needs a \"%2\" field").arg(step.name, field),
                   QStringLiteral("none given"));
            return;
        }
        SecretText secret(isPin ? SecretText::kPinBytes : SecretText::kPassphraseBytes);
        if (!secret.Append(value.toString())) {
            Failed(QStringLiteral("request keeper %1's %2 does not fit").arg(step.name, field),
                   QStringLiteral("refused"));
            return;
        }
        dispatcher_->RequestSecret(View(name), secret);
        return;
    }
    dispatcher_->Request(step.source, View(name), step.json);
}

void Runner::Line(const Step& step) {
    const bool keeper = step.verb == Verb::Keeper;
    const QString what = keeper ? QStringLiteral("keeper") : QStringLiteral("haoma");
    QJsonObject line = step.json;
    QString label = step.label;
    if (step.fixture) {
        const std::optional<QJsonObject> frame = LoadFixture(step.name);
        if (!frame) {
            Failed(QStringLiteral("fixture %1 is read").arg(step.name), QStringLiteral("no such fixture in the corpus"));
            return;
        }
        line = *frame;
        if (line.contains(QLatin1StringView("id")) && label.isEmpty()) {
            Failed(QStringLiteral("fixture %1 is a push or has a $label").arg(step.name),
                   QStringLiteral("it is a reply and has no $label"));
            return;
        }
        if (!line.contains(QLatin1StringView("id")) && !label.isEmpty()) {
            Failed(QStringLiteral("fixture %1 is a reply").arg(step.name), QStringLiteral("it has no id"));
            return;
        }
    } else if (line.contains(QLatin1StringView("id"))) {
        const QJsonValue id = line.value(QLatin1StringView("id"));
        if (!id.isString() || !IsLabel(id.toString())) {
            Failed(QStringLiteral("the %1 line's id is a $label").arg(what), QStringLiteral("a literal id"));
            return;
        }
        label = id.toString();
    }
    if (keeper && label.isEmpty() && !line.contains(QLatin1StringView("event"))) {
        Failed(QStringLiteral("the keeper line has an event or an id"), QStringLiteral("it has neither"));
        return;
    }

    QString id;
    if (!label.isEmpty()) {
        const auto found = labels_.constFind(label);
        if (found == labels_.cend()) {
            Failed(QStringLiteral("%1 is bound").arg(label), QStringLiteral("no line before binds it"));
            return;
        }
        id = *found;
        line.insert(QStringLiteral("id"), id);
        if (keeper) {
            const QString oldest = OldestKeeperId();
            if (id != oldest) {
                Failed(QStringLiteral("%1 answers the oldest keeper request with no answer").arg(label),
                       oldest.isEmpty() ? QStringLiteral("%1 is %2; no keeper request waits").arg(label, id)
                                        : QStringLiteral("%1 is %2; the oldest is %3").arg(label, id, oldest));
            }
        }
        if (!dispatcher_->IsPending(id)) {
            Failed(QStringLiteral("%1 is pending before its reply").arg(label), QStringLiteral("not pending"));
        }
        if (!keeper) {
            const QString request = dispatcher_->PendingName(id);
            const QString type = line.value(QLatin1StringView("type")).toString();
            if (!Answers(request, line)) {
                Failed(QStringLiteral("%1 answers its request").arg(label),
                       QStringLiteral("%1 does not answer %2").arg(type, request.isEmpty() ? QStringLiteral("?") : request));
            }
        }
    }

    QString name;
    if (keeper) {
        if (line.contains(QLatin1StringView("event"))) {
            name = line.value(QLatin1StringView("event")).toString();
        } else {
            const QString request = dispatcher_->PendingName(id);
            const bool ok = line.value(QLatin1StringView("ok")).toBool();
            name = (ok ? QStringLiteral("reply ") : QStringLiteral("refused ")) +
                   (request.isEmpty() ? QStringLiteral("?") : request);
        }
    } else {
        name = line.value(QLatin1StringView("type")).toString();
    }
    QString text = QStringLiteral("%1 in %2 %3").arg(line_).arg(what, name);
    if (!id.isEmpty()) {
        text += QStringLiteral(" id ") + id;
    }
    print_(text);

    if (keeper) {
        CheckKeeperLine(line, dispatcher_->PendingName(id));
    }
    const QByteArray bytes = QJsonDocument(line).toJson(QJsonDocument::Compact);
    if (keeper) {
        dispatcher_->OnKeeperLine(bytes);
    } else {
        dispatcher_->OnHaomaFrame(bytes);
    }
    if (!id.isEmpty() && dispatcher_->IsPending(id)) {
        Failed(QStringLiteral("%1 is gone after its reply").arg(label), QStringLiteral("still pending"));
    }
}

void Runner::DiskLine(const Step& step) {
    QJsonObject line = step.json;
    const QJsonValue labelValue = line.value(QLatin1StringView("id"));
    if (!labelValue.isString() || !IsLabel(labelValue.toString())) {
        Failed(QStringLiteral("the disk line's id is a $label"),
               labelValue.isUndefined() ? QStringLiteral("it has no id") : QStringLiteral("a literal id"));
        return;
    }
    const QString label = labelValue.toString();
    const auto found = labels_.constFind(label);
    if (found == labels_.cend()) {
        Failed(QStringLiteral("%1 is bound").arg(label), QStringLiteral("no line before binds it"));
        return;
    }
    const QString id = *found;
    if (!diskNames_.contains(id)) {
        Failed(QStringLiteral("%1 is a disk request").arg(label), QStringLiteral("%1 is no disk request").arg(id));
        return;
    }
    if (!dispatcher_->IsPending(id) && !dispatcher_->IsForgotten(id)) {
        Failed(QStringLiteral("%1 is pending before its reply, or was when the messenger opened").arg(label),
               QStringLiteral("not pending"));
    }
    const QJsonValue ok = line.value(QLatin1StringView("ok"));
    if (!ok.isBool()) {
        Failed(QStringLiteral("the disk reply's ok is true or false"), QStringLiteral("it is not"));
    } else if (!ok.toBool()) {
        const QString code = line.value(QLatin1StringView("error")).toString();
        if (!std::ranges::any_of(disk::kCodes, [&code](std::string_view known) { return code == ToQString(known); })) {
            Failed(QStringLiteral("the disk refusal's error is a known code"),
                   code.isEmpty() ? QStringLiteral("no error") : QStringLiteral("%1 is no code").arg(code));
        }
    }
    line.insert(QStringLiteral("id"), id);
    print_(QStringLiteral("%1 in disk %2 %3 id %4")
               .arg(line_)
               .arg(ok.toBool() ? QStringLiteral("reply") : QStringLiteral("refused"), diskNames_.value(id), id));
    dispatcher_->OnDiskReply(line);
    if (dispatcher_->IsPending(id) || dispatcher_->IsForgotten(id)) {
        Failed(QStringLiteral("%1 is gone after its reply").arg(label), QStringLiteral("still pending"));
    }
}

void Runner::CheckKeeperLine(const QJsonObject& line, const QString& request) {
    const QString event = line.value(QLatin1StringView("event")).toString();
    const bool first = keeperLines_ == 0;
    ++keeperLines_;
    const bool gone = store_->session.keeperGone;

    if (nextReply_) {
        const NextReply want = *nextReply_;
        nextReply_.reset();
        const bool ok = line.value(QLatin1StringView("ok")).toBool();
        const bool fits = event.isEmpty() && line.value(QLatin1StringView("id")).toString() == want.id &&
                          (want.code.isEmpty() ? ok
                                               : !ok && line.value(QLatin1StringView("code")).toString() == want.code) &&
                          (!want.match || line.value(QLatin1StringView("match")).toBool() == *want.match);
        if (!gone && !fits) {
            Failed(QStringLiteral("the mode_changed at line %1 is followed by %2").arg(want.line).arg(want.what),
                   event.isEmpty() ? QStringLiteral("another reply came") : QStringLiteral("%1 came").arg(event));
        }
    }
    const bool afterPinValidity = afterPinValidity_;
    afterPinValidity_ = false;
    const bool afterDaemonDied = afterDaemonDied_;
    afterDaemonDied_ = false;

    if (event == ToQString(keeper::kDaemonDied)) {
        afterDaemonDied_ = true;
    }
    if (event == ToQString(keeper::kStarted)) {
        if (!first) {
            Failed(QStringLiteral("started is the keeper's first line, once"),
                   QStringLiteral("%1 keeper lines came before it").arg(keeperLines_ - 1));
        }
        const QString mode = line.value(QLatin1StringView("mode")).toString();
        if (mode != ToQString(keeper::kModeHardLock) && mode != ToQString(keeper::kModeSafeLock)) {
            Failed(QStringLiteral("the keeper starts at hard-lock or safe-lock"), QStringLiteral("started at %1").arg(mode));
        }
        keeperMode_ = mode;
        return;
    }
    if (first) {
        Failed(QStringLiteral("the keeper's first line is started"),
               event.isEmpty() ? QStringLiteral("a reply came first") : QStringLiteral("%1 came first").arg(event));
    }
    if (event == ToQString(keeper::kModeChanged)) {
        const QString mode = line.value(QLatin1StringView("mode")).toString();
        const QString reason = line.value(QLatin1StringView("reason")).toString();
        const ModeMove move{LockRank(keeperMode_), LockRank(mode)};
        if (move.after < 0) {
            Failed(QStringLiteral("mode_changed names a mode"), QStringLiteral("%1 is no mode").arg(mode));
        } else if (mode == keeperMode_) {
            Failed(QStringLiteral("mode_changed changes the mode"), QStringLiteral("the keeper is at %1 already").arg(mode));
        } else if (move.before >= 0 && !ReasonFits(reason, move)) {
            Failed(QStringLiteral("mode_changed %1 -> %2 fits its reason %3").arg(keeperMode_, mode, reason),
                   QStringLiteral("the keeper never sends it"));
        }
        if (!gone && move.before >= 0 && move.after >= 0) {
            CheckModeCause(line, move, afterDaemonDied);
        }
        keeperMode_ = mode;
        softLockMisses_ = 0;
        return;
    }
    if (!event.isEmpty()) {
        return;
    }
    if (!line.value(QLatin1StringView("ok")).toBool()) {
        if (line.value(QLatin1StringView("code")).toString() == ToQString(keeper::kCodeDeadlinePassed) &&
            !afterPinValidity) {
            Failed(QStringLiteral("deadline_passed comes right after the deadline's mode_changed safe-lock (pin_validity, or daemon_failed)"),
                   QStringLiteral("it did not"));
        }
        return;
    }
    if (line.contains(QLatin1StringView("mode"))) {
        const QString mode = line.value(QLatin1StringView("mode")).toString();
        if (mode != keeperMode_) {
            Failed(QStringLiteral("the reply's mode is the mode the keeper reported"),
                   QStringLiteral("%1; the keeper reported %2").arg(mode, keeperMode_));
        }
    }
    CheckReplyForItsMode(line, request);
    if (request == ToQString(keeper::kUnlock) || request == ToQString(keeper::kResetTor)) {
        if (keeperMode_ != ToQString(keeper::kModeUnlocked)) {
            Failed(QStringLiteral("an ok %1 reply comes at unlocked").arg(request),
                   QStringLiteral("the keeper reported %1").arg(keeperMode_));
        }
        QStringList missing;
        for (const QLatin1StringView field :
             {QLatin1StringView("api_addr"), QLatin1StringView("cert_path"), QLatin1StringView("token_path")}) {
            if (line.value(field).toString().isEmpty()) {
                missing.append(field);
            }
        }
        if (!missing.isEmpty()) {
            Failed(QStringLiteral("an ok %1 reply carries api_addr, cert_path and token_path").arg(request),
                   QStringLiteral("no ") + missing.join(QStringLiteral(", ")));
        }
    }
    if (request == ToQString(keeper::kUnlock)) {
        unlockedOnce_ = true;
    }
}

void Runner::CheckModeCause(const QJsonObject& line, ModeMove move, bool afterDaemonDied) {
    const QString mode = line.value(QLatin1StringView("mode")).toString();
    const QString reason = line.value(QLatin1StringView("reason")).toString();
    const QString oldestId = OldestKeeperId();
    const QString oldest = oldestId.isEmpty() ? QString() : dispatcher_->PendingName(oldestId);
    const QString seen = oldest.isEmpty() ? QStringLiteral("no keeper request waits")
                                          : QStringLiteral("the oldest keeper request is %1").arg(oldest);
    const int soft = LockRank(ToQString(keeper::kModeSoftLock));
    const int safe = LockRank(ToQString(keeper::kModeSafeLock));
    const int hard = LockRank(ToQString(keeper::kModeHardLock));
    NextReply next;
    next.id = oldestId;
    next.line = line_;
    QString cause;

    if (mode == ToQString(keeper::kModeUnlocked)) {
        cause = move.before == soft ? ToQString(keeper::kCheckPin) : ToQString(keeper::kUnlock);
        next.match = move.before == soft ? std::optional<bool>(true) : std::nullopt;
        next.what = move.before == soft ? QStringLiteral("check_pin's match") : QStringLiteral("unlock's ok reply");
    } else if (reason == ToQString(keeper::kReasonDaemonFailed) && move.before == hard && move.after == safe) {
        cause = ToQString(keeper::kUnlock);
        next.code = ToQString(keeper::kCodeDaemonFailed);
        next.what = QStringLiteral("unlock's refusal daemon_failed");
    } else if (reason == ToQString(keeper::kReasonDaemonFailed) && move.before == soft && move.after == safe) {
        afterPinValidity_ = true;
    } else if (reason == ToQString(keeper::kReasonPinAttempts)) {
        if (softLockMisses_ != 2) {
            Failed(QStringLiteral("pin_attempts comes with the third wrong PIN at soft-lock"),
                   QStringLiteral("%1 wrong PINs came before it").arg(softLockMisses_));
        }
        cause = ToQString(keeper::kCheckPin);
        next.match = false;
        next.what = QStringLiteral("check_pin's miss");
    } else if (reason == ToQString(keeper::kReasonIdle) || reason == ToQString(keeper::kReasonPanic)) {
        cause = reason;
        next.what = QStringLiteral("%1's reply").arg(reason);
        if (reason == ToQString(keeper::kReasonIdle) && !unlockedOnce_) {
            Failed(QStringLiteral("before the first unlock idle keeps the mode"), QStringLiteral("idle moved it"));
        }
        if (unlockedOnce_) {
            KeepTarget(reason == ToQString(keeper::kReasonIdle) ? Policy::Idle : Policy::Panic, mode);
        }
    } else if (reason == ToQString(keeper::kReasonPerson)) {
        cause = ToQString(keeper::kLock);
        next.what = QStringLiteral("lock's reply");
    } else if (reason == ToQString(keeper::kReasonDaemonDied)) {
        if (!afterDaemonDied) {
            Failed(QStringLiteral("mode_changed daemon_died comes right after daemon_died"), QStringLiteral("it did not"));
        }
    } else if (reason == ToQString(keeper::kReasonPinValidity)) {
        afterPinValidity_ = move.after == safe;
    }
    if (cause.isEmpty()) {
        return;
    }
    if (oldest != cause) {
        Failed(QStringLiteral("mode_changed %1 with reason %2 comes from the request %3").arg(mode, reason, cause),
               seen);
        return;
    }
    nextReply_ = next;
}

void Runner::KeepTarget(Policy policy, const QString& mode) {
    QString& target = policy == Policy::Idle ? idleTarget_ : panicTarget_;
    if (target.isEmpty()) {
        target = mode;
    } else if (target != mode) {
        Failed(QStringLiteral("the %1 action is the same for the whole keeper life")
                   .arg(policy == Policy::Idle ? QStringLiteral("idle") : QStringLiteral("panic")),
               QStringLiteral("%1, then %2").arg(target, mode));
    }
}

void Runner::CheckReplyForItsMode(const QJsonObject& line, const QString& request) {
    const QString mode = line.value(QLatin1StringView("mode")).toString();
    const QString unlocked = ToQString(keeper::kModeUnlocked);
    const QString softLock = ToQString(keeper::kModeSoftLock);
    if (request == ToQString(keeper::kPanic)) {
        if (mode == unlocked) {
            Failed(QStringLiteral("an ok panic reply is never unlocked"), mode);
        }
        if (unlockedOnce_ && !panicTarget_.isEmpty() && LockRank(mode) < LockRank(panicTarget_)) {
            Failed(QStringLiteral("panic locks to %1").arg(panicTarget_), mode);
        }
    } else if (request == ToQString(keeper::kIdle)) {
        if (unlockedOnce_ && mode == unlocked) {
            Failed(QStringLiteral("after the first unlock an idle reply is never unlocked"), mode);
        } else if (unlockedOnce_ && !idleTarget_.isEmpty() && LockRank(mode) < LockRank(idleTarget_)) {
            Failed(QStringLiteral("idle locks to %1").arg(idleTarget_), mode);
        }
    } else if (request == ToQString(keeper::kCheckPin) && keeperMode_ == softLock) {
        if (line.value(QLatin1StringView("match")).toBool()) {
            Failed(QStringLiteral("a PIN match at soft-lock comes after mode_changed unlocked"),
                   QStringLiteral("the keeper reported soft-lock"));
        } else if (++softLockMisses_ >= 3) {
            Failed(QStringLiteral("the third wrong PIN at soft-lock comes after mode_changed safe-lock pin_attempts"),
                   QStringLiteral("it did not"));
        }
    } else if (request == ToQString(keeper::kReadSettings) || request == ToQString(keeper::kWriteSettings)) {
        if (keeperMode_ != unlocked) {
            Failed(QStringLiteral("an ok %1 reply comes at unlocked").arg(request),
                   QStringLiteral("the keeper reported %1").arg(keeperMode_));
        }
        const QJsonObject fields = line.value(QLatin1StringView("fields")).toObject();
        const bool write = request == ToQString(keeper::kWriteSettings);
        if (fields.contains(QLatin1StringView("idle_action"))) {
            const QString target = IdleTarget(fields.value(QLatin1StringView("idle_action")).toString());
            if (write) {
                idleTarget_ = target;
            } else {
                KeepTarget(Policy::Idle, target);
            }
        }
        if (fields.contains(QLatin1StringView("panic_action"))) {
            const QString target = PanicTarget(fields.value(QLatin1StringView("panic_action")).toString());
            if (write) {
                panicTarget_ = target;
            } else {
                KeepTarget(Policy::Panic, target);
            }
        }
    }
}

void Runner::ExpectSent(const Step& step) {
    if (checked_ >= sent_.size()) {
        Failed(step.text, QStringLiteral("nothing more was sent"));
        return;
    }
    const Sent& sent = sent_.at(checked_);
    ++checked_;
    QStringList wrong;
    if (sent.source != step.source || sent.name != step.name) {
        wrong.append(QStringLiteral("%1 %2 was sent").arg(SourceWord(sent.source), sent.name));
    }
    if (step.sentOn && *step.sentOn != sent.screen) {
        wrong.append(QStringLiteral("sent on %1").arg(ToQString(screens::ScreenWord(sent.screen))));
    }
    if (step.softLocked && step.softLocked != sent.softLocked) {
        wrong.append(!sent.softLocked ? QStringLiteral("no soft_locked")
                                      : (*sent.softLocked ? QStringLiteral("soft_locked=yes")
                                                          : QStringLiteral("soft_locked=no")));
    }
    if (step.reload && step.reload != sent.reload) {
        wrong.append(!sent.reload ? QStringLiteral("no reload")
                                  : (*sent.reload ? QStringLiteral("reload=yes") : QStringLiteral("reload=no")));
    }
    if (step.check && step.check != sent.check) {
        wrong.append(!sent.check ? QStringLiteral("no check")
                                 : (*sent.check ? QStringLiteral("check=yes") : QStringLiteral("check=no")));
    }
    if (!step.label.isEmpty()) {
        if (sent.id.isEmpty()) {
            wrong.append(QStringLiteral("it has no id: no reply comes"));
        } else if (labels_.contains(step.label)) {
            wrong.append(QStringLiteral("%1 is bound already").arg(step.label));
        } else {
            labels_.insert(step.label, sent.id);
        }
    }
    if (wrong.isEmpty()) {
        Pass(step.text);
    } else {
        Failed(step.text, wrong.join(QStringLiteral("; ")));
    }
}

void Runner::ExpectNothingSent(const Step& step) {
    const QStringList unchecked = Unchecked();
    if (unchecked.isEmpty()) {
        Pass(step.text);
    } else {
        Failed(step.text, unchecked.join(QStringLiteral(", ")));
    }
}

void Runner::ExpectStale(const Step& step) {
    const auto found = labels_.constFind(step.label);
    if (found == labels_.cend()) {
        Failed(step.text, QStringLiteral("no line before binds %1").arg(step.label));
        return;
    }
    if (dispatcher_->IsStale(*found)) {
        Pass(step.text);
    } else if (dispatcher_->IsPending(*found)) {
        Failed(step.text, QStringLiteral("%1 is still waited for").arg(*found));
    } else {
        Failed(step.text, QStringLiteral("%1 is not pending").arg(*found));
    }
}

void Runner::ExpectState(const Step& step) {
    for (const std::pair<QString, QString>& pair : step.pairs) {
        const QString actual = Actual(pair);
        const QString check = pair.first + QLatin1Char('=') + pair.second;
        if (actual == pair.second) {
            Pass(check);
        } else {
            Failed(check, actual);
        }
    }
}

Result Runner::Run(const QList<Step>& steps) {
    for (const Step& step : steps) {
        line_ = step.line;
        const screens::Screen before = store_->lock.screen;
        const bool keeperGone =
            step.verb == Verb::System && View(step.name.toUtf8()) == system_events::kKeeperGone;
        const bool haomaPush = step.verb == Verb::Haoma && step.label.isEmpty() &&
                               !step.json.contains(QLatin1StringView("id"));
        const bool event = (step.verb == Verb::System && !keeperGone) || step.verb == Verb::Person ||
                           step.verb == Verb::Request || (step.verb == Verb::Haoma && !haomaPush);
        if (event && fileQuitLine_ > 0) {
            Failed(QStringLiteral("File, Quit is the last action"),
                   QStringLiteral("File, Quit came at line %1").arg(fileQuitLine_));
        }
        if (step.verb == Verb::Person && View(step.name.toUtf8()) == person_actions::kFileQuit) {
            fileQuitLine_ = step.line;
        }
        switch (step.verb) {
            case Verb::System:
            case Verb::Person:
                ++result_.events;
                Action(step);
                lastEvent_ = &step;
                lastEventMoved_ = store_->lock.screen != before;
                break;
            case Verb::Request:
                ++result_.events;
                Request(step);
                lastEvent_ = &step;
                lastEventMoved_ = store_->lock.screen != before;
                break;
            case Verb::Keeper:
            case Verb::Haoma:
                ++result_.events;
                Line(step);
                lastEvent_ = &step;
                lastEventMoved_ = store_->lock.screen != before;
                break;
            case Verb::Disk:
                ++result_.events;
                DiskLine(step);
                lastEvent_ = &step;
                lastEventMoved_ = store_->lock.screen != before;
                break;
            case Verb::ExpectSent:
                ++expectLines_;
                ExpectSent(step);
                break;
            case Verb::ExpectNothingSent:
                ++expectLines_;
                ExpectNothingSent(step);
                break;
            case Verb::ExpectStale:
                ++expectLines_;
                ExpectStale(step);
                break;
            case Verb::ExpectState:
                ++expectLines_;
                ExpectState(step);
                break;
        }
        NoteScreen();
    }
    const QStringList unchecked = Unchecked();
    if (!unchecked.isEmpty()) {
        Failed(QStringLiteral("every request is checked by expect sent"), unchecked.join(QStringLiteral(", ")));
    }
    QStringList unanswered;
    for (const QString& id : std::as_const(keeperIds_)) {
        if (dispatcher_->IsPending(id)) {
            unanswered.append(dispatcher_->PendingName(id) + QLatin1Char(' ') + id);
        }
    }
    if (!unanswered.isEmpty()) {
        Failed(QStringLiteral("every keeper request is answered"), unanswered.join(QStringLiteral(", ")));
    }
    QStringList unansweredDisk;
    for (const QString& id : std::as_const(diskIds_)) {
        if (dispatcher_->IsPending(id)) {
            unansweredDisk.append(dispatcher_->PendingName(id) + QLatin1Char(' ') + id);
        }
    }
    if (!unansweredDisk.isEmpty()) {
        Failed(QStringLiteral("every disk request is answered"), unansweredDisk.join(QStringLiteral(", ")));
    }
    if (nextReply_ && !store_->session.keeperGone) {
        Failed(QStringLiteral("the mode_changed at line %1 is followed by %2").arg(nextReply_->line).arg(nextReply_->what),
               QStringLiteral("the scenario ended"));
    }
    if (expectLines_ == 0) {
        Failed(QStringLiteral("the scenario checks something"), QStringLiteral("no expect line"));
    }
    return result_;
}

}  
