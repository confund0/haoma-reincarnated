
#include "src/notes/notes_disk.h"

#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QLoggingCategory>
#include <QRandomGenerator>
#include <QSaveFile>
#include <QSet>
#include <QTimeZone>

#include <algorithm>
#include <cerrno>
#include <cstdio>
#include <cstring>
#include <span>
#include <utility>

#include "src/core/events_map.h"

namespace haoma::desktop::notes {
namespace {

Q_LOGGING_CATEGORY(lcNotes, "haoma.notes")

QString ToQString(std::string_view text) {
    return QString::fromUtf8(text.data(), static_cast<qsizetype>(text.size()));
}

QString NotesArea() { return ToQString(disk::kNotesArea); }
QString TrashArea() { return ToQString(disk::kTrashArea); }

QString Join(const QString& dir, const QString& name) { return dir + QLatin1Char('/') + name; }

constexpr QLatin1StringView kIdKey{"id"};
constexpr QLatin1StringView kKeyKey{"key"};
constexpr QLatin1StringView kItemsKey{"items"};
constexpr QLatin1StringView kMovedKey{"moved"};
constexpr QLatin1StringView kUntitledText{"# Untitled\n"};

constexpr QDir::Filters kAllEntries = QDir::AllEntries | QDir::Hidden | QDir::System | QDir::NoDotAndDotDot;

constexpr int kIdAttempts = 16;
constexpr quint32 kRandomMask = 0xFFFF;

QString Hash(const QByteArray& bytes) {
    return QString::fromLatin1(QCryptographicHash::hash(bytes, QCryptographicHash::Sha256).toHex());
}

QString SystemError() { return QString::fromLocal8Bit(std::strerror(errno)); }

QString Arg(const QJsonObject& args, QLatin1StringView key) { return args.value(key).toString(); }

bool IsOneOf(const QString& value, std::span<const std::string_view> words) {
    return std::ranges::any_of(words, [&value](std::string_view word) { return value == ToQString(word); });
}

}  

NotesDisk::NotesDisk(Options options) : options_(std::move(options)) {}

std::function<std::unique_ptr<NotesBackend>()> DiskBackend(NotesDisk::Options options) {
    return [options = std::move(options)]() -> std::unique_ptr<NotesBackend> {
        auto disk = std::make_unique<NotesDisk>(options);
        disk->Prepare();
        return disk;
    };
}

bool NotesDisk::Prepare() {
    bool ok = true;
    for (const QString& area : {NotesArea(), TrashArea()}) {
        if (IsDirOnDisk(area)) {
            continue;
        }
        if (!QDir().mkpath(Abs(area))) {
            qCDebug(lcNotes).noquote() << "failed mkpath" << Abs(area) << ":" << SystemError();
            ok = ok && area != NotesArea();
        } else {
            qCDebug(lcNotes).noquote() << "made" << area;
        }
    }
    return ok;
}

QJsonObject NotesDisk::Handle(const QJsonObject& request) {
    using Op = Result (NotesDisk::*)(const QJsonObject&);
    struct OpEntry {
        std::string_view verb;
        Op op;
    };
    static constexpr auto kOps = std::to_array<OpEntry>({
        {disk::kScan, &NotesDisk::Scan},
        {disk::kCreateNote, &NotesDisk::CreateNote},
        {disk::kCreateFolder, &NotesDisk::CreateFolder},
        {disk::kOpenNote, &NotesDisk::OpenNote},
        {disk::kReadNote, &NotesDisk::ReadNote},
        {disk::kSearchNotes, &NotesDisk::SearchNotes},
        {disk::kRenameFolder, &NotesDisk::RenameFolder},
        {disk::kSortFolder, &NotesDisk::SortFolder},
        {disk::kMove, &NotesDisk::Move},
        {disk::kTrash, &NotesDisk::Trash},
        {disk::kRestore, &NotesDisk::Restore},
        {disk::kDeleteForever, &NotesDisk::DeleteForever},
        {disk::kEmptyTrash, &NotesDisk::EmptyTrash},
        {disk::kDuplicate, &NotesDisk::Duplicate},
        {disk::kDiscardDraft, &NotesDisk::DiscardDraft},
        {disk::kDeleteNew, &NotesDisk::DeleteNew},
        {disk::kSaveNote, &NotesDisk::SaveNote},
        {disk::kWriteDraft, &NotesDisk::WriteDraftFile},
        {disk::kWriteBack, &NotesDisk::WriteBack},
        {disk::kAttachFile, &NotesDisk::AttachFile},
        {disk::kFindAttachment, &NotesDisk::FindAttachment},
    });
    const QString id = request.value(kIdKey).toString();
    const QString verb = request.value(QLatin1StringView("verb")).toString();
    const QJsonObject args = request.value(QLatin1StringView("args")).toObject();
    const bool scan = verb == ToQString(disk::kScan);
    if (!scan) {
        qCDebug(lcNotes).noquote() << "request" << verb << "id" << id << Arg(args, kKeyKey);
    }
    const auto* found =
        std::ranges::find_if(kOps, [&verb](const OpEntry& entry) { return verb == ToQString(entry.verb); });
    Result result;
    if (found == kOps.end()) {
        qCDebug(lcNotes).noquote() << "request id" << id << ": no request is called" << verb;
        result = Refused(disk::kCodeNotFound);
    } else {
        result = (this->*(found->op))(args);
    }
    QJsonObject reply = result.fields;
    reply.insert(kIdKey, id);
    reply.insert(QLatin1StringView("ok"), result.error.isEmpty());
    if (!result.error.isEmpty()) {
        reply.insert(QLatin1StringView("error"), result.error);
    }
    const bool quiet = scan && result.error.isEmpty() && !result.fields.value(QLatin1StringView("changed")).toBool();
    if (!quiet) {
        qCDebug(lcNotes).noquote() << "reply" << verb << "id" << id
                                   << (result.error.isEmpty() ? QStringLiteral("ok")
                                                              : QStringLiteral("refused ") + result.error);
    }
    return reply;
}

NotesDisk::Result NotesDisk::Done(QJsonObject fields) {
    fields.insert(kItemsKey, ItemsJson(Items()));
    return Result{std::move(fields), {}};
}

NotesDisk::Result NotesDisk::Partial(const QString& code) {
    Result result = Done();
    result.error = code;
    return result;
}

NotesDisk::Result NotesDisk::Refused(std::string_view code) { return Result{{}, ToQString(code)}; }

NotesDisk::Result NotesDisk::NotFound(QLatin1StringView why, const QString& path) {
    qCDebug(lcNotes).noquote() << "refused:" << path << why;
    return Refused(disk::kCodeNotFound);
}

QDateTime NotesDisk::Now() const {
    return options_.now ? options_.now().toUTC() : QDateTime::currentDateTimeUtc();
}

quint16 NotesDisk::Random() const {
    return options_.random ? options_.random()
                           : static_cast<quint16>(QRandomGenerator::global()->generate() & kRandomMask);
}

QString NotesDisk::Abs(const QString& path) const { return options_.root + QLatin1Char('/') + path; }

bool NotesDisk::Exists(const QString& path) const {
    const QFileInfo info(Abs(path));
    return info.exists() || info.isSymLink();
}

bool NotesDisk::IsFileOnDisk(const QString& path) const {
    const QFileInfo info(Abs(path));
    return info.isFile() && !info.isSymLink();
}

bool NotesDisk::IsDirOnDisk(const QString& path) const {
    const QFileInfo info(Abs(path));
    return info.isDir() && !info.isSymLink();
}

std::optional<QByteArray> NotesDisk::ReadFile(const QString& path, qint64 maxBytes) const {
    QFile file(Abs(path));
    if (!file.open(QIODevice::ReadOnly)) {
        qCDebug(lcNotes).noquote() << "failed read" << path << ":" << file.errorString();
        return std::nullopt;
    }
    QByteArray bytes = file.read(maxBytes);
    if (file.error() != QFileDevice::NoError) {
        qCDebug(lcNotes).noquote() << "failed read" << path << ":" << file.errorString();
        return std::nullopt;
    }
    return bytes;
}

bool NotesDisk::WriteFile(const QString& path, const QByteArray& bytes) {
    QSaveFile file(Abs(path));
    const bool ok = file.open(QIODevice::WriteOnly) && file.write(bytes) == bytes.size() && file.commit();
    if (!ok) {
        qCDebug(lcNotes).noquote() << "failed write" << path << ":" << file.errorString();
        file.cancelWriting();
    }
    Touch(path);
    return ok;
}

bool NotesDisk::MakeDir(const QString& path) {
    if (!QDir().mkdir(Abs(path))) {
        qCDebug(lcNotes).noquote() << "failed mkdir" << path << ":" << SystemError();
        return false;
    }
    Touch(path);
    return true;
}

QMap<QString, Entry> NotesDisk::KeptFileEntries(const QString& from) const {
    QMap<QString, Entry> kept;
    const QString below = from + QLatin1Char('/');
    if (const auto it = snapshot_.entries.constFind(from); it != snapshot_.entries.cend() && !it->dir) {
        kept.insert(from, *it);
    }
    for (auto it = snapshot_.entries.lowerBound(below); it != snapshot_.entries.cend() && it.key().startsWith(below);
         ++it) {
        if (!it->dir) {
            kept.insert(it.key(), *it);
        }
    }
    return kept;
}

void NotesDisk::RestoreKeptEntries(const QMap<QString, Entry>& kept, const PathPair& paths) {
    for (auto it = kept.cbegin(); it != kept.cend(); ++it) {
        const QString newPath = paths.to + it.key().mid(paths.from.size());
        const auto found = snapshot_.entries.find(newPath);
        if (found != snapshot_.entries.end() && !found->dir) {
            found->size = it->size;
            found->mtime = it->mtime;
        }
    }
}

bool NotesDisk::RenamePath(const PathPair& paths) {
    if (Exists(paths.to)) {
        qCDebug(lcNotes).noquote() << "failed rename" << paths.from << "->" << paths.to << ": the target exists";
        return false;
    }
    const QMap<QString, Entry> kept = KeptFileEntries(paths.from);
    const QByteArray from = QFile::encodeName(Abs(paths.from));
    const QByteArray to = QFile::encodeName(Abs(paths.to));
    const bool ok = std::rename(from.constData(), to.constData()) == 0;
    if (!ok) {
        qCDebug(lcNotes).noquote() << "failed rename" << paths.from << "->" << paths.to << ":" << SystemError();
    }
    Touch(paths.from);
    Touch(paths.to);
    if (ok) {
        RestoreKeptEntries(kept, paths);
    }
    return ok;
}

bool NotesDisk::RemoveTree(const QString& path) {
    const bool ok = RemoveAll(path);
    Touch(path);
    return ok;
}

bool NotesDisk::RemoveAll(const QString& path) {
    const QFileInfo info(Abs(path));
    if (!info.exists() && !info.isSymLink()) {
        return true;
    }
    if (!info.isDir() || info.isSymLink()) {
        QFile file(Abs(path));
        if (!file.remove()) {
            qCDebug(lcNotes).noquote() << "failed remove" << path << ":" << file.errorString();
            return false;
        }
        return true;
    }
    bool ok = true;
    for (const QString& name : QDir(Abs(path)).entryList(kAllEntries)) {
        ok = RemoveAll(Join(path, name)) && ok;
    }
    if (!QDir().rmdir(Abs(path))) {
        qCDebug(lcNotes).noquote() << "failed rmdir" << path << ":" << SystemError();
        return false;
    }
    return ok;
}

bool NotesDisk::RemoveFile(const QString& path) {
    const bool ok = RemoveAll(path);
    Touch(path);
    return ok;
}

bool NotesDisk::RemoveEmptyDir(const QString& dir) {
    if (!IsDirOnDisk(dir)) {
        return !Exists(dir);
    }
    if (!HoldsOnlyItsMarker(dir)) {
        qCDebug(lcNotes).noquote() << dir << "holds more than its marker; kept";
        return false;
    }
    const QString marker = Join(dir, kFolderMarker);
    bool ok = !Exists(marker) || RemoveAll(marker);
    if (ok && !QDir().rmdir(Abs(dir))) {
        qCDebug(lcNotes).noquote() << "failed rmdir" << dir << ":" << SystemError();
        ok = false;
    }
    Touch(dir);
    return ok;
}

bool NotesDisk::HoldsMd(const QString& dir) const {
    if (dir.count(QLatin1Char('/')) >= kMaxDepth) {
        return false;
    }
    const QStringList names = QDir(Abs(dir)).entryList(kAllEntries, QDir::Unsorted);
    for (const QString& name : names) {
        if (name.startsWith(QLatin1Char('.'))) {
            continue;
        }
        const QString path = Join(dir, name);
        const QFileInfo info(Abs(path));
        if (info.isSymLink()) {
            continue;
        }
        if (info.isDir() ? HoldsMd(path) : info.isFile() && name.endsWith(kNoteSuffix)) {
            return true;
        }
    }
    return false;
}

bool NotesDisk::CopyDir(const DirCopy& copy) {
    const QStringList names = QDir(Abs(copy.from)).entryList(kAllEntries, QDir::Name);
    for (const QString& name : names) {
        const QString from = Join(copy.from, name);
        const QString to = Join(copy.to, name);
        const QFileInfo info(Abs(from));
        if (info.isSymLink()) {
            qCDebug(lcNotes).noquote() << "copy:" << from << "is a symbolic link; not copied";
            continue;
        }
        if (copy.top && (name == kNoteMeta || (name == kDraft && !copy.keepDraft))) {
            continue;
        }
        if (info.isDir()) {
            if (!MakeDir(to) || !CopyDir(DirCopy{from, to, false, true})) {
                return false;
            }
            continue;
        }
        QFile file(Abs(from));
        if (!file.copy(Abs(to))) {
            qCDebug(lcNotes).noquote() << "failed copy" << from << "->" << to << ":" << file.errorString();
            Touch(copy.to);
            return false;
        }
    }
    Touch(copy.to);
    return true;
}

Ini NotesDisk::ReadIni(const QString& path) const {
    const std::optional<QByteArray> bytes = ReadFile(path, kIniBytes + 1);
    if (!bytes) {
        return Ini::Parse(QByteArray(1, '\0'));
    }
    return Ini::Parse(*bytes);
}

bool NotesDisk::HoldsOnlyItsMarker(const QString& folder) const {
    const QStringList names = QDir(Abs(folder)).entryList(kAllEntries);
    return names.isEmpty() || (names.size() == 1 && names.front() == kFolderMarker);
}

bool NotesDisk::HoldsOnlyNoteMeta(const QString& dir) const {
    const QStringList names = QDir(Abs(dir)).entryList(kAllEntries);
    return names.size() == 1 && names.front() == kNoteMeta;
}

std::optional<Snapshot> NotesDisk::Walk() const {
    const QFileInfo root(Abs(NotesArea()));
    if (!root.isDir() || !root.isReadable()) {
        qCDebug(lcNotes).noquote() << "scan:" << Abs(NotesArea()) << "cannot be read";
        return std::nullopt;
    }
    Snapshot snapshot;
    WalkDir(NotesArea(), 1, snapshot);
    if (QFileInfo(Abs(TrashArea())).isDir()) {
        WalkDir(TrashArea(), 1, snapshot);
    }
    return snapshot;
}

void NotesDisk::WalkDir(const QString& dir, int depth, Snapshot& out) const {
    const QFileInfo info(Abs(dir));
    if (!info.isReadable() || !info.isExecutable()) {
        qCDebug(lcNotes).noquote() << "scan:" << dir << "cannot be read; its last entries are kept";
        if (&out == &snapshot_) {
            return;
        }
        const QString below = dir + QLatin1Char('/');
        for (auto it = snapshot_.entries.lowerBound(below); it != snapshot_.entries.cend() && it.key().startsWith(below);
             ++it) {
            out.entries.insert(it.key(), *it);
        }
        for (auto it = snapshot_.garbage.lowerBound(below); it != snapshot_.garbage.cend() && it.key().startsWith(below);
             ++it) {
            out.garbage.insert(it.key(), *it);
        }
        return;
    }
    const QStringList names = QDir(Abs(dir)).entryList(kAllEntries, QDir::Unsorted);
    for (const QString& name : names) {
        AddEntry(Join(dir, name), depth, out);
    }
}

void NotesDisk::AddEntry(const QString& path, int depth, Snapshot& out) const {
    const QFileInfo info(Abs(path));
    const QString name = info.fileName();
    if (info.isSymLink()) {
        out.garbage.insert(path, Garbage::Symlink);
        return;
    }
    const bool dir = info.isDir();
    if (name.startsWith(QLatin1Char('.')) && (dir || !IsAppFile(name))) {
        out.garbage.insert(path, Garbage::Hidden);
        return;
    }
    if (!dir && !info.isFile()) {
        out.garbage.insert(path, Garbage::Other);
        return;
    }
    Entry entry;
    entry.dir = dir;
    if (!dir) {
        entry.size = info.size();
        entry.mtime = info.lastModified(QTimeZone::UTC).toMSecsSinceEpoch();
    }
    out.entries.insert(path, entry);
    if (!dir) {
        return;
    }
    if (depth >= kMaxDepth) {
        qCDebug(lcNotes).noquote() << "scan:" << path << "is too deep; not walked";
        return;
    }
    WalkDir(path, depth + 1, out);
}

void NotesDisk::Touch(const QString& path) {
    const QString below = path + QLatin1Char('/');
    snapshot_.entries.remove(path);
    snapshot_.garbage.remove(path);
    for (auto it = snapshot_.entries.lowerBound(below); it != snapshot_.entries.end() && it.key().startsWith(below);) {
        it = snapshot_.entries.erase(it);
    }
    for (auto it = snapshot_.garbage.lowerBound(below); it != snapshot_.garbage.end() && it.key().startsWith(below);) {
        it = snapshot_.garbage.erase(it);
    }
    if (path == NotesArea() || path == TrashArea()) {
        if (QFileInfo(Abs(path)).isDir()) {
            WalkDir(path, 1, snapshot_);
        }
        return;
    }
    const QFileInfo info(Abs(path));
    if (!info.exists() && !info.isSymLink()) {
        return;
    }
    AddEntry(path, static_cast<int>(path.count(QLatin1Char('/'))), snapshot_);
}

std::optional<QByteArray> NotesDisk::ReadCached(const ReadArgs& args) {
    const auto entry = snapshot_.entries.constFind(args.path);
    if (entry == snapshot_.entries.cend() || entry->dir) {
        return std::nullopt;
    }
    const auto cached = cache_.constFind(args.path);
    if (cached != cache_.cend() && cached->size == entry->size && cached->mtime == entry->mtime &&
        (cached->maxBytes >= args.maxBytes || cached->bytes.size() >= entry->size)) {
        return cached->bytes.left(args.maxBytes);
    }
    std::optional<QByteArray> bytes = ReadFile(args.path, args.maxBytes);
    if (!bytes) {
        cache_.remove(args.path);
        return std::nullopt;
    }
    cache_.insert(args.path, Cached{entry->size, entry->mtime, args.maxBytes, *bytes});
    return bytes;
}

QList<Item> NotesDisk::Items(bool logDecisions) {
    for (auto it = cache_.begin(); it != cache_.end();) {
        if (snapshot_.entries.contains(it.key())) {
            ++it;
        } else {
            it = cache_.erase(it);
        }
    }
    return Classify(snapshot_, [this](const ReadArgs& args) { return ReadCached(args); }, logDecisions);
}

std::optional<Item> NotesDisk::Lookup(const QString& path) {
    if (!SafePath(path)) {
        return std::nullopt;
    }
    const QList<Item> items = Items();
    const auto found = std::ranges::find_if(items, [&path](const Item& item) { return item.path == path; });
    if (found == items.end()) {
        return std::nullopt;
    }
    return *found;
}

QString NotesDisk::NewId(const QString& folder) {
    QSet<QString> names;
    for (auto it = snapshot_.entries.cbegin(); it != snapshot_.entries.cend(); ++it) {
        names.insert(NameOf(it.key()));
    }
    for (int attempt = 0; attempt < kIdAttempts; ++attempt) {
        const QString id = MakeId(Now(), Random());
        const QString note = id + kNoteSuffix;
        if (!names.contains(id) && !names.contains(note) && !Exists(Join(folder, id)) && !Exists(Join(folder, note))) {
            return id;
        }
        qCDebug(lcNotes) << "id" << id << "exists; new random digits";
    }
    qCDebug(lcNotes) << "no free id after" << kIdAttempts << "tries";
    return {};
}

QString NotesDisk::CreatedOf(const QString& notePath) const {
    const QString meta = Join(NoteDir(notePath), kNoteMeta);
    if (IsFileOnDisk(meta)) {
        if (const std::optional<QDateTime> created = ParseTimeWord(ReadIni(meta).Value(kKeyCreated))) {
            return TimeWord(*created);
        }
    }
    if (const std::optional<QDateTime> created = IdTime(NameOf(NoteDir(notePath)))) {
        return TimeWord(*created);
    }
    const QFileInfo info(Abs(notePath));
    const QDateTime birth = info.birthTime(QTimeZone::UTC);
    return TimeWord(birth.isValid() ? birth : info.lastModified(QTimeZone::UTC));
}

QString NotesDisk::FindLostDir(const QString& notePath) const {
    const QString dir = NoteDir(notePath);
    const QString id = NameOf(dir);
    if (!IsId(id)) {
        return {};
    }
    QStringList found;
    for (auto it = snapshot_.entries.cbegin(); it != snapshot_.entries.cend(); ++it) {
        const QString& path = it.key();
        if (it->dir && path != dir && NameOf(path) == id && HasFile(snapshot_, Join(path, kNoteMeta)) &&
            !HasFile(snapshot_, path + kNoteSuffix)) {
            found.append(path);
        }
    }
    if (found.size() > 1) {
        qCDebug(lcNotes).noquote() << "id" << id << "has" << found.size() << "lost directories; the first is joined";
    }
    return found.isEmpty() ? QString() : found.front();
}

NotesDisk::DirResult NotesDisk::JoinNoteDir(const QString& notePath) {
    const QString dir = NoteDir(notePath);
    if (Exists(dir)) {
        return DirResult::Exists;
    }
    const QString lost = FindLostDir(notePath);
    if (lost.isEmpty()) {
        return DirResult::None;
    }
    if (!RenamePath({lost, dir})) {
        return DirResult::Failed;
    }
    qCDebug(lcNotes).noquote() << "joined" << lost << "beside" << notePath;
    return DirResult::Joined;
}

NotesDisk::DirResult NotesDisk::EnsureNoteDir(const QString& notePath) {
    const QString dir = NoteDir(notePath);
    const QString meta = Join(dir, kNoteMeta);
    if (dir == notePath) {
        return DirResult::None;
    }
    if (IsDirOnDisk(dir)) {
        if (Exists(meta)) {
            return DirResult::Exists;
        }
        if (HoldsMd(dir)) {
            qCDebug(lcNotes).noquote() << dir << "holds a .md file; not touched, the note has no directory";
            return DirResult::None;
        }
        Ini ini;
        ini.Set(kKeyCreated, CreatedOf(notePath));
        if (!WriteFile(meta, ini.Write())) {
            return DirResult::Failed;
        }
        qCDebug(lcNotes).noquote() << "wrote" << meta << "again; the directory is the note's";
        return DirResult::Made;
    }
    if (Exists(dir)) {
        qCDebug(lcNotes).noquote() << dir << "is no directory; the note has none";
        return DirResult::None;
    }
    const DirResult joined = JoinNoteDir(notePath);
    if (joined != DirResult::None) {
        return joined;
    }
    Ini ini;
    ini.Set(kKeyCreated, CreatedOf(notePath));
    if (!MakeDir(dir)) {
        return DirResult::Failed;
    }
    if (!WriteFile(meta, ini.Write())) {
        RemoveEmptyDir(dir);
        return DirResult::Failed;
    }
    qCDebug(lcNotes).noquote() << "made the directory of" << notePath;
    return DirResult::Made;
}

QString NotesDisk::UniqueName(const QString& dir, const QFileInfo& wanted) const {
    QString name = wanted.fileName();
    const QString baseName = wanted.completeBaseName();
    const QString suffix = wanted.suffix();
    int n = 1;
    while (Exists(Join(dir, name))) {
        name = suffix.isEmpty() ? QStringLiteral("%1-%2").arg(baseName).arg(n)
                                 : QStringLiteral("%1-%2.%3").arg(baseName).arg(n).arg(suffix);
        ++n;
    }
    return name;
}

NotesDisk::CopyResult NotesDisk::CopyNote(const CopyArgs& args) {
    const CopyResult failed{QString(), ToQString(disk::kCodeIo)};
    if (QFileInfo(Abs(args.notePath)).size() > options_.readCap) {
        qCDebug(lcNotes).noquote() << "refused copy:" << args.notePath << "is over the cap";
        return CopyResult{QString(), ToQString(disk::kCodeTooLarge)};
    }
    const QString id = args.id.isEmpty() ? NewId(args.folder) : args.id;
    if (id.isEmpty()) {
        return failed;
    }
    const QString sourceDir = NoteDir(args.notePath);
    const LinkIds ids{NameOf(sourceDir), id};
    QByteArray out;
    const std::optional<QByteArray> bytes = ReadFile(args.notePath, options_.readCap);
    if (!bytes) {
        return failed;
    }
    const Decoded decoded = Decode(*bytes);
    out = decoded.encoding ? Encode(RewriteLinks(decoded.text, ids), *decoded.encoding, decoded.crlf) : *bytes;
    const bool withDir = DirGoesWithNote(snapshot_, args.notePath) && IsDirOnDisk(sourceDir);
    const QString sourceMeta = Join(sourceDir, kNoteMeta);
    Ini meta = withDir && IsFileOnDisk(sourceMeta) ? ReadIni(sourceMeta) : Ini();
    if (meta.Broken()) {
        meta = Ini();
    }
    meta.Set(kKeyCreated, CreatedOf(args.notePath));
    meta.Remove(kKeyTrashed);
    if (!args.trashedTime.isEmpty()) {
        meta.Set(kKeyTrashed, args.trashedTime);
    }
    const QString target = Join(args.folder, id + kNoteSuffix);
    const QString dir = Join(args.folder, id);
    if (Exists(target)) {
        qCDebug(lcNotes).noquote() << "failed copy:" << target << "appeared meanwhile";
        return failed;
    }
    const bool madeTarget = WriteFile(target, out);
    const bool madeDir = madeTarget && MakeDir(dir);
    const bool copied = madeDir && (!withDir || CopyDir(DirCopy{sourceDir, dir, true, args.keepDraft})) &&
                        WriteFile(Join(dir, kNoteMeta), meta.Write());
    if (!copied) {
        if (madeDir) {
            RemoveTree(dir);
        }
        if (madeTarget) {
            RemoveFile(target);
        }
        return failed;
    }
    qCDebug(lcNotes).noquote() << "copied" << args.notePath << "under the new id" << id;
    return CopyResult{target, QString()};
}

NotesDisk::Result NotesDisk::RunPlan(const Plan& plan, const Snapshot& before) {
    if (!plan.error.isEmpty()) {
        qCDebug(lcNotes) << "plan refused:" << plan.error;
        return RefusedSince(before, plan.error);
    }
    stepError_.clear();
    copied_.clear();
    QList<Undo> done;
    QList<Step> cleanup;
    for (const Step& step : plan.steps) {
        if (IsCleanup(step.kind)) {
            cleanup.append(step);
            continue;
        }
        Undo undo;
        undo.step = step;
        if (!RunStep(step, &undo)) {
            qCDebug(lcNotes) << "a step failed; undoing" << done.size() << "steps";
            bool undone = true;
            for (auto it = done.crbegin(); it != done.crend(); ++it) {
                undone = UndoStep(*it) && undone;
            }
            const QString code = stepError_.isEmpty() ? ToQString(disk::kCodeIo) : stepError_;
            if (!undone || snapshot_ != before) {
                qCDebug(lcNotes) << "the plan stopped part way; the reply carries the tree";
                return Partial(code);
            }
            return Result{{}, code};
        }
        done.append(undo);
    }
    for (const Step& step : cleanup) {
        if (!RunStep(step, nullptr)) {
            qCDebug(lcNotes).noquote() << "cleanup failed on" << step.to << "; the work is done";
        }
    }
    return Done();
}

bool NotesDisk::RunStep(const Step& step) { return RunStep(step, nullptr); }

bool NotesDisk::RunStep(const Step& step, Undo* undo) {
    if (options_.failStep && options_.failStep(step)) {
        qCDebug(lcNotes).noquote() << "failed step on" << step.to << ": made to fail";
        return false;
    }
    switch (step.kind) {
        case StepKind::Rename:
            if (!Exists(step.from)) {
                qCDebug(lcNotes).noquote() << "failed rename" << step.from << ": it is not there";
                return false;
            }
            return RenamePath({step.from, step.to});
        case StepKind::MakeFolder: {
            if (IsDirOnDisk(step.to)) {
                return true;
            }
            if (!MakeDir(step.to)) {
                return false;
            }
            if (undo != nullptr) {
                undo->made = true;
            }
            if (step.from.isEmpty() || !IsFileOnDisk(step.from)) {
                return true;
            }
            Ini marker = ReadIni(step.from);
            if (marker.Broken()) {
                marker = Ini();
            }
            marker.Remove(kKeyTrashed);
            if (!WriteFile(Join(step.to, kFolderMarker), marker.Write())) {
                RemoveEmptyDir(step.to);
                return false;
            }
            return true;
        }
        case StepKind::SetTrashed: {
            const QString parent = ParentOf(step.to);
            bool madeParent = false;
            if (!IsDirOnDisk(parent)) {
                if (!MakeDir(parent)) {
                    return false;
                }
                madeParent = true;
                if (undo != nullptr) {
                    undo->made = true;
                }
            }
            const std::optional<QByteArray> old = IsFileOnDisk(step.to) ? ReadFile(step.to, kIniBytes + 1) : std::nullopt;
            if (undo != nullptr) {
                undo->oldBytes = old;
            }
            Ini ini;
            if (!step.from.isEmpty() && IsFileOnDisk(step.from)) {
                ini = ReadIni(step.from);
            } else if (old) {
                ini = Ini::Parse(*old);
            }
            if (ini.Broken()) {
                qCDebug(lcNotes).noquote() << step.to << "was broken; written again";
                ini = Ini();
            }
            ini.Set(kKeyTrashed, step.time);
            if (!WriteFile(step.to, ini.Write())) {
                if (madeParent) {
                    RemoveEmptyDir(parent);
                }
                return false;
            }
            return true;
        }
        case StepKind::ClearTrashed: {
            if (!IsFileOnDisk(step.to)) {
                return true;
            }
            const std::optional<QByteArray> old = ReadFile(step.to, kIniBytes + 1);
            if (!old) {
                return false;
            }
            Ini ini = Ini::Parse(*old);
            if (ini.Broken() || !ini.Has(kKeyTrashed)) {
                return true;
            }
            if (undo != nullptr) {
                undo->oldBytes = old;
            }
            ini.Remove(kKeyTrashed);
            return WriteFile(step.to, ini.Write());
        }
        case StepKind::CopyUnderNewId: {
            const CopyResult copy = CopyNote(CopyArgs{step.from, step.to, true, step.time});
            if (copy.path.isEmpty()) {
                stepError_ = copy.error;
                return false;
            }
            copied_.insert(step.from, copy.path);
            if (undo != nullptr) {
                undo->copy = copy.path;
            }
            return true;
        }
        case StepKind::Delete:
        case StepKind::RemoveTree:
            return !Exists(step.to) || RemoveTree(step.to);
        case StepKind::RemoveEmptyFolder:
            return !IsDirOnDisk(step.to) || !HoldsOnlyItsMarker(step.to) || RemoveEmptyDir(step.to);
        case StepKind::PruneEmptyParent:
            if (!IsDirOnDisk(step.to) || !HoldsOnlyItsMarker(step.to)) {
                return true;
            }
            if (IsFileOnDisk(Join(step.to, kFolderMarker)) && ReadIni(Join(step.to, kFolderMarker)).Has(kKeyTrashed)) {
                return true;
            }
            return RemoveEmptyDir(step.to);
    }
    return false;
}

bool NotesDisk::UndoStep(const Undo& undo) {
    const Step& step = undo.step;
    if (options_.failUndo && options_.failUndo(step)) {
        qCDebug(lcNotes).noquote() << "failed undo of a step on" << step.to << ": made to fail";
        return false;
    }
    bool ok = true;
    switch (step.kind) {
        case StepKind::Rename:
            ok = RenamePath({step.to, step.from});
            break;
        case StepKind::MakeFolder:
            ok = !undo.made || RemoveEmptyDir(step.to);
            break;
        case StepKind::SetTrashed:
            ok = undo.oldBytes ? WriteFile(step.to, *undo.oldBytes) : RemoveFile(step.to);
            if (undo.made) {
                ok = RemoveEmptyDir(ParentOf(step.to)) && ok;
            }
            break;
        case StepKind::ClearTrashed:
            ok = !undo.oldBytes || WriteFile(step.to, *undo.oldBytes);
            break;
        case StepKind::CopyUnderNewId:
            ok = undo.copy.isEmpty() || (RemoveTree(undo.copy) && RemoveTree(NoteDir(undo.copy)));
            break;
        case StepKind::Delete:
        case StepKind::RemoveTree:
        case StepKind::RemoveEmptyFolder:
        case StepKind::PruneEmptyParent:
            break;
    }
    if (!ok) {
        qCDebug(lcNotes).noquote() << "failed undo of a step on" << step.to;
    }
    return ok;
}

NotesDisk::Result NotesDisk::Scan(const QJsonObject&  ) {
    std::optional<Snapshot> walked = Walk();
    if (!walked) {
        return Refused(disk::kCodeIo);
    }
    if (scanned_ && *walked == snapshot_) {
        return Result{{{QLatin1StringView("changed"), false}}, {}};
    }
    const bool hadScan = scanned_;
    const SnapshotDiff diff = Diff(snapshot_, *walked);
    qCDebug(lcNotes) << "scan:" << diff.added.size() << "added," << diff.removed.size() << "removed,"
                     << diff.changed.size() << "changed";
    if (scanned_) {
        for (const QString& path : diff.added) {
            qCDebug(lcNotes).noquote() << "scan: added" << path;
        }
        for (const QString& path : diff.removed) {
            qCDebug(lcNotes).noquote() << "scan: removed" << path;
        }
        for (const QString& path : diff.changed) {
            qCDebug(lcNotes).noquote() << "scan: changed" << path;
        }
    }
    const QJsonObject before = GarbageCounts(snapshot_);
    snapshot_ = std::move(*walked);
    scanned_ = true;
    const QJsonObject garbage = GarbageCounts(snapshot_);
    if (garbage != before) {
        qCDebug(lcNotes) << "scan: garbage found:" << garbage;
        for (auto it = snapshot_.garbage.cbegin(); it != snapshot_.garbage.cend(); ++it) {
            qCDebug(lcNotes).noquote() << "scan: garbage" << it.key();
        }
    }
    QJsonObject fields{{QLatin1StringView("changed"), true}, {QLatin1StringView("garbage"), garbage}};
    const QList<Item> items = Items(true);
    fields.insert(kItemsKey, ItemsJson(items));
    QJsonArray edited;
    if (hadScan) {
        QSet<QString> fileKeys;
        for (const Item& it : items) {
            if (it.kind != ItemKind::Folder) {
                fileKeys.insert(it.path);
            }
        }
        QStringList editedPaths;
        for (const QString& path : diff.changed) {
            if (fileKeys.contains(path)) {
                editedPaths.append(path);
            }
        }
        editedPaths.sort();
        for (const QString& path : editedPaths) {
            edited.append(path);
        }
    }
    fields.insert(QLatin1StringView("edited"), edited);
    return Result{fields, {}};
}

bool NotesDisk::Taken(const QString& note) const {
    const QString id = NoteDir(NameOf(note));
    if (Exists(note) || Exists(NoteDir(note))) {
        qCDebug(lcNotes).noquote() << "refused:" << note << "is taken";
        return true;
    }
    for (auto it = snapshot_.entries.cbegin(); it != snapshot_.entries.cend(); ++it) {
        const QString name = NameOf(it.key());
        if (name == id || name == id + kNoteSuffix) {
            qCDebug(lcNotes).noquote() << "refused: id" << id << "is held at" << it.key();
            return true;
        }
    }
    return false;
}

bool NotesDisk::HeldElsewhere(const QString& id, const QString& exceptKey, bool withNoteSuffix) const {
    for (auto it = snapshot_.entries.cbegin(); it != snapshot_.entries.cend(); ++it) {
        if (it.key() == exceptKey) {
            continue;
        }
        const QString name = NameOf(it.key());
        if (name == id || (withNoteSuffix && name == id + kNoteSuffix)) {
            qCDebug(lcNotes).noquote() << "refused: id" << id << "is held at" << it.key();
            return true;
        }
    }
    return false;
}

NotesDisk::Result NotesDisk::CreateNote(const QJsonObject& args) {
    const QString note = Arg(args, kKeyKey);
    const QString folder = ParentOf(note);
    const QString id = NoteDir(NameOf(note));
    if (!SafePath(note) || !note.endsWith(kNoteSuffix) || !IsId(id)) {
        return NotFound(QLatin1StringView("is no key of a new note"), note);
    }
    const std::optional<Item> item = Lookup(folder);
    if (!item || item->kind != ItemKind::Folder || !InNotes(folder) ||
        !(folder == NotesArea() || IsDirOnDisk(folder))) {
        return NotFound(QLatin1StringView("is in no folder under notes/"), note);
    }
    const QString dir = NoteDir(note);
    if (Taken(note)) {
        return Refused(disk::kCodeTaken);
    }
    if (!WriteFile(note, Encode(kUntitledText.toString(), Encoding::Utf8, false))) {
        return Refused(disk::kCodeIo);
    }
    Ini meta;
    meta.Set(kKeyCreated, CreatedOf(note));
    if (!MakeDir(dir) || !WriteFile(Join(dir, kNoteMeta), meta.Write())) {
        RemoveEmptyDir(dir);
        RemoveFile(note);
        return Refused(disk::kCodeIo);
    }
    qCDebug(lcNotes).noquote() << "made" << note << "with its directory";
    return Done();
}

NotesDisk::Result NotesDisk::CreateFolder(const QJsonObject& args) {
    const QString parent = Arg(args, QLatin1StringView("parent"));
    const std::optional<Item> item = Lookup(parent);
    if (!item || item->kind != ItemKind::Folder || !InNotes(parent) ||
        !(parent == NotesArea() || IsDirOnDisk(parent))) {
        return NotFound(QLatin1StringView("is no folder under notes/"), parent);
    }
    const QString id = NewId(parent);
    if (id.isEmpty()) {
        return Refused(disk::kCodeIo);
    }
    const QString folder = Join(parent, id);
    Ini marker;
    marker.Set(kKeyName, Arg(args, kKeyName));
    if (!MakeDir(folder)) {
        return Refused(disk::kCodeIo);
    }
    if (!WriteFile(Join(folder, kFolderMarker), marker.Write())) {
        RemoveEmptyDir(folder);
        return Refused(disk::kCodeIo);
    }
    qCDebug(lcNotes).noquote() << "made the folder" << folder;
    return Done();
}

NotesDisk::Result NotesDisk::OpenNote(const QJsonObject& args) {
    const QString path = Arg(args, kKeyKey);
    const std::optional<Item> item = Lookup(path);
    if (!item || item->kind == ItemKind::Folder || !InNotes(path)) {
        return NotFound(QLatin1StringView("is no note under notes/"), path);
    }
    const QFileInfo info(Abs(path));
    if (!info.isFile() || info.isSymLink()) {
        return NotFound(QLatin1StringView("is not there"), path);
    }
    if (!path.endsWith(kNoteSuffix)) {
        qCDebug(lcNotes).noquote() << "refused:" << path << "is no .md file";
        return Refused(disk::kCodeReadOnly);
    }
    if (info.size() > options_.readCap) {
        return Refused(disk::kCodeTooLarge);
    }
    const std::optional<QByteArray> bytes = ReadFile(path, options_.readCap);
    if (!bytes) {
        return Refused(disk::kCodeIo);
    }
    const Decoded decoded = Decode(*bytes);
    const bool tooLarge = bytes->size() > kEditableBytes;
    const bool readOnly = tooLarge || !decoded.encoding;
    const QDateTime modified = info.lastModified(QTimeZone::UTC);
    QJsonObject fields{{kKeyKey, path},
                       {QLatin1StringView("read_only"), readOnly},
                       {QLatin1StringView("hash"), Hash(*bytes)},
                       {QLatin1StringView("text"), decoded.text},
                       {QLatin1StringView("modified"), modified.toUTC().toString(Qt::ISODate)}};
    if (readOnly) {
        const std::string_view reason = tooLarge ? disk::kReasonTooLarge : disk::kReasonEncoding;
        qCDebug(lcNotes).noquote() << path << "opens read-only:" << ToQString(reason);
        fields.insert(QLatin1StringView("reason"), ToQString(reason));
        return Result{fields, {}};
    }
    const DirResult dir = EnsureNoteDir(path);
    if (dir == DirResult::None || dir == DirResult::Failed) {
        qCDebug(lcNotes).noquote() << path << "opens read-only: no_directory";
        fields.insert(QLatin1StringView("read_only"), true);
        fields.insert(QLatin1StringView("reason"), ToQString(disk::kReasonNoDirectory));
        return Result{fields, {}};
    }
    bool diskChanged = dir == DirResult::Made || dir == DirResult::Joined;
    const QString draftPath = Join(NoteDir(path), kDraft);
    if (IsFileOnDisk(draftPath)) {
        if (const std::optional<QByteArray> draftBytes = ReadFile(draftPath, kReadBytes)) {
            const Draft draft = ReadDraft(*draftBytes);
            if (draft.text == decoded.text) {
                if (RemoveFile(draftPath)) {
                    diskChanged = true;
                } else {
                    qCDebug(lcNotes).noquote() << "the draft of" << path << "stays";
                }
            } else {
                const QString hash = draft.hash.isEmpty() ? Hash(*bytes) : draft.hash;
                const QDateTime time =
                    draft.time ? *draft.time : QFileInfo(Abs(draftPath)).lastModified(QTimeZone::UTC);
                fields.insert(QLatin1StringView("draft"), QJsonObject{{QLatin1StringView("text"), draft.text},
                                                                       {QLatin1StringView("revision"), draft.revision},
                                                                       {QLatin1StringView("hash"), hash},
                                                                       {QLatin1StringView("time"), time.toUTC().toString(Qt::ISODate)}});
            }
        } else {
            qCDebug(lcNotes).noquote() << "the draft of" << path << "could not be read";
        }
    }
    return diskChanged ? Done(fields) : Result{fields, {}};
}

NotesDisk::Result NotesDisk::ReadNote(const QJsonObject& args) {
    const QString path = Arg(args, kKeyKey);
    const std::optional<Item> item = Lookup(path);
    if (!item || item->kind == ItemKind::Folder || !(InNotes(path) || InTrash(path))) {
        return NotFound(QLatin1StringView("is no note under notes/ or trash/"), path);
    }
    const QFileInfo info(Abs(path));
    if (!info.isFile() || info.isSymLink()) {
        return NotFound(QLatin1StringView("is not there"), path);
    }
    if (info.size() > options_.readCap) {
        return Refused(disk::kCodeTooLarge);
    }
    const std::optional<QByteArray> bytes = ReadFile(path, options_.readCap);
    if (!bytes) {
        return Refused(disk::kCodeIo);
    }
    const Decoded decoded = Decode(*bytes);
    const QDateTime modified = info.lastModified(QTimeZone::UTC);
    return Result{{{kKeyKey, path},
                   {QLatin1StringView("hash"), Hash(*bytes)},
                   {QLatin1StringView("modified"), modified.toUTC().toString(Qt::ISODate)},
                   {QLatin1StringView("text"), decoded.text}},
                  {}};
}

NotesDisk::Result NotesDisk::SearchNotes(const QJsonObject& args) {
    const QString query = Arg(args, QLatin1StringView("query"));
    QJsonArray keys;
    if (!query.isEmpty()) {
        for (const Item& item : Items()) {
            if (item.container || !item.opens || !InNotes(item.path)) {
                continue;
            }
            bool matched = item.title.contains(query, Qt::CaseInsensitive);
            if (!matched) {
                const QFileInfo info(Abs(item.path));
                if (info.isFile() && !info.isSymLink() && info.size() <= options_.readCap) {
                    if (const std::optional<QByteArray> bytes = ReadFile(item.path, options_.readCap)) {
                        matched = Decode(*bytes).text.contains(query, Qt::CaseInsensitive);
                    }
                }
            }
            if (matched) {
                keys.append(item.path);
            }
        }
    }
    return Result{{{QLatin1StringView("keys"), keys}}, {}};
}

NotesDisk::Result NotesDisk::RenameFolder(const QJsonObject& args) {
    const QString path = Arg(args, kKeyKey);
    const std::optional<Item> item = Lookup(path);
    if (!item || item->kind != ItemKind::Folder || !InNotes(path) || path == NotesArea() || !IsDirOnDisk(path)) {
        return NotFound(QLatin1StringView("is no folder under notes/ but the root"), path);
    }
    const QString markerPath = Join(path, kFolderMarker);
    Ini marker = IsFileOnDisk(markerPath) ? ReadIni(markerPath) : Ini();
    if (marker.Broken()) {
        qCDebug(lcNotes).noquote() << markerPath << "was broken; written again";
        marker = Ini();
    }
    marker.Set(kKeyName, Arg(args, kKeyName));
    if (!WriteFile(markerPath, marker.Write())) {
        return Refused(disk::kCodeIo);
    }
    return Done();
}

NotesDisk::Result NotesDisk::SortFolder(const QJsonObject& args) {
    const QString path = Arg(args, kKeyKey);
    const QString sortBy = Arg(args, kKeySortBy);
    const QString order = Arg(args, kKeyOrder);
    const std::optional<Item> item = Lookup(path);
    if (!item || item->kind != ItemKind::Folder || !InNotes(path) || !(path == NotesArea() || IsDirOnDisk(path))) {
        return NotFound(QLatin1StringView("is no folder under notes/"), path);
    }
    if (!IsOneOf(sortBy, disk::kSorts) || !IsOneOf(order, disk::kOrders)) {
        return NotFound(QLatin1StringView("has no known sort"), path);
    }
    const QString markerPath = Join(path, kFolderMarker);
    Ini marker = IsFileOnDisk(markerPath) ? ReadIni(markerPath) : Ini();
    if (marker.Broken()) {
        qCDebug(lcNotes).noquote() << markerPath << "was broken; written again";
        marker = Ini();
    }
    marker.Set(kKeySortBy, sortBy);
    marker.Set(kKeyOrder, order);
    if (!WriteFile(markerPath, marker.Write())) {
        return Refused(disk::kCodeIo);
    }
    return Done();
}

NotesDisk::Result NotesDisk::Move(const QJsonObject& args) {
    const QString path = Arg(args, kKeyKey);
    const QString to = Arg(args, QLatin1StringView("to"));
    const std::optional<Item> item = Lookup(path);
    const std::optional<Item> folder = Lookup(to);
    if (!item || item->kind == ItemKind::Imported || !InNotes(path) || path == NotesArea() || !Exists(path)) {
        return NotFound(QLatin1StringView("is no note or folder under notes/"), path);
    }
    if (!folder || folder->kind != ItemKind::Folder || !InNotes(to)) {
        return NotFound(QLatin1StringView("is no folder under notes/"), to);
    }
    const Snapshot before = snapshot_;
    const QList<Item> items = Items();
    if (item->kind == ItemKind::Note && JoinNoteDir(path) == DirResult::Failed) {
        return RefusedSince(before, disk::kCodeIo);
    }
    return WithMoves(RunPlan(PlanMove(snapshot_, MoveArgs{path, to}), before), PathPair{path, Join(to, NameOf(path))},
                     items);
}

NotesDisk::Result NotesDisk::Trash(const QJsonObject& args) {
    const QString path = Arg(args, kKeyKey);
    const std::optional<Item> item = Lookup(path);
    if (!item || !InNotes(path) || path == NotesArea() || !Exists(path)) {
        return NotFound(QLatin1StringView("is no item under notes/ but the root"), path);
    }
    const Snapshot before = snapshot_;
    const QList<Item> items = Items();
    if (item->kind == ItemKind::Note && JoinNoteDir(path) == DirResult::Failed) {
        return RefusedSince(before, disk::kCodeIo);
    }
    return WithMoves(RunPlan(PlanTrash(snapshot_, path, Now()), before),
                     PathPair{path, TrashArea() + path.mid(NotesArea().size())}, items);
}

NotesDisk::Result NotesDisk::Restore(const QJsonObject& args) {
    const QString path = Arg(args, kKeyKey);
    const std::optional<Item> item = Lookup(path);
    if (!item || !InTrash(path) || !Exists(path)) {
        return NotFound(QLatin1StringView("is no item under trash/"), path);
    }
    const Snapshot before = snapshot_;
    const QList<Item> items = Items();
    if (item->kind == ItemKind::Note && JoinNoteDir(path) == DirResult::Failed) {
        return RefusedSince(before, disk::kCodeIo);
    }
    return WithMoves(RunPlan(PlanRestore(snapshot_, path), before),
                     PathPair{path, NotesArea() + path.mid(TrashArea().size())}, items);
}

NotesDisk::Result NotesDisk::WithMoves(Result result, const PathPair& paths, const QList<Item>& before) {
    if (!result.fields.contains(kItemsKey)) {
        return result;
    }
    QSet<QString> after;
    for (const QJsonValue& item : result.fields.value(kItemsKey).toArray()) {
        after.insert(item.toObject().value(kKeyKey).toString());
    }
    const QString newKey = copied_.value(paths.from, paths.to);
    const auto newPathOf = [this, &paths, &newKey](const QString& path) -> QString {
        for (auto copy = copied_.cbegin(); copy != copied_.cend(); ++copy) {
            const QString sourceDir = NoteDir(copy.key());
            if (sourceDir != copy.key() && path.startsWith(sourceDir + QLatin1Char('/'))) {
                return NoteDir(copy.value()) + path.mid(sourceDir.size());
            }
        }
        if (path == paths.from || path.startsWith(paths.from + QLatin1Char('/'))) {
            return copied_.value(path, paths.to + path.mid(paths.from.size()));
        }
        const QString noteDir = NoteDir(paths.from);
        if (noteDir != paths.from && path.startsWith(noteDir + QLatin1Char('/'))) {
            return NoteDir(newKey) + path.mid(noteDir.size());
        }
        return {};
    };
    QJsonArray moved;
    for (const Item& item : before) {
        const QString to = newPathOf(item.path);
        if (to.isEmpty() || after.contains(item.path) || !after.contains(to)) {
            continue;
        }
        moved.append(QJsonObject{{QLatin1StringView("from"), item.path}, {QLatin1StringView("to"), to}});
    }
    qCDebug(lcNotes).noquote() << paths.from << ":" << moved.size() << "keys changed";
    if (!moved.isEmpty()) {
        result.fields.insert(kMovedKey, moved);
    }
    if (result.error.isEmpty()) {
        result.fields.insert(kKeyKey, newKey);
    }
    return result;
}

NotesDisk::Result NotesDisk::RefusedSince(const Snapshot& before, std::string_view code) {
    return RefusedSince(before, ToQString(code));
}

NotesDisk::Result NotesDisk::RefusedSince(const Snapshot& before, const QString& code) {
    if (snapshot_ != before) {
        qCDebug(lcNotes) << "refused after a change on disk; the reply carries the tree";
        return Partial(code);
    }
    return Result{{}, code};
}

NotesDisk::Result NotesDisk::DeleteForever(const QJsonObject& args) {
    const QString path = Arg(args, kKeyKey);
    const std::optional<Item> item = Lookup(path);
    if (!item || !InTrash(path) || !Exists(path)) {
        return NotFound(QLatin1StringView("is no item under trash/"), path);
    }
    const Snapshot before = snapshot_;
    return RunPlan(PlanDeleteForever(snapshot_, path), before);
}

NotesDisk::Result NotesDisk::EmptyTrash(const QJsonObject&  ) {
    const Snapshot before = snapshot_;
    bool ok = true;
    for (const QString& name : QDir(Abs(TrashArea())).entryList(kAllEntries)) {
        ok = RemoveTree(Join(TrashArea(), name)) && ok;
    }
    Touch(TrashArea());
    if (!ok) {
        return snapshot_ != before ? Partial(ToQString(disk::kCodeIo)) : Refused(disk::kCodeIo);
    }
    return Done();
}

NotesDisk::Result NotesDisk::Duplicate(const QJsonObject& args) {
    const QString path = Arg(args, kKeyKey);
    const std::optional<Item> item = Lookup(path);
    if (!item || item->kind != ItemKind::Note || !InNotes(path) || !IsFileOnDisk(path)) {
        return NotFound(QLatin1StringView("is no note under notes/"), path);
    }
    const QString to = Arg(args, QLatin1StringView("to"));
    const QString id = NoteDir(NameOf(to));
    if (!SafePath(to) || !to.endsWith(kNoteSuffix) || !IsId(id) || ParentOf(to) != ParentOf(path)) {
        return NotFound(QLatin1StringView("has no copy's key in its folder"), to);
    }
    if (Taken(to)) {
        return Refused(disk::kCodeTaken);
    }
    const Snapshot before = snapshot_;
    if (JoinNoteDir(path) == DirResult::Failed) {
        return RefusedSince(before, disk::kCodeIo);
    }
    const CopyResult copy = CopyNote(CopyArgs{path, ParentOf(path), false, QString(), id});
    if (copy.path.isEmpty()) {
        return RefusedSince(before, copy.error);
    }
    return Done();
}

NotesDisk::Result NotesDisk::DiscardDraft(const QJsonObject& args) {
    const QString path = Arg(args, kKeyKey);
    const std::optional<Item> item = Lookup(path);
    if (!item || item->kind == ItemKind::Folder || !(InNotes(path) || InTrash(path)) || !IsFileOnDisk(path)) {
        return NotFound(QLatin1StringView("is no note under notes/ or trash/"), path);
    }
    const Snapshot before = snapshot_;
    if (JoinNoteDir(path) == DirResult::Failed) {
        return RefusedSince(before, disk::kCodeIo);
    }
    const QString draft = Join(NoteDir(path), kDraft);
    if (Exists(draft) && !RemoveTree(draft)) {
        return RefusedSince(before, disk::kCodeIo);
    }
    return Done();
}

NotesDisk::Result NotesDisk::DeleteNew(const QJsonObject& args) {
    const QString path = Arg(args, kKeyKey);
    if (!SafePath(path) || !InNotes(path) || !path.endsWith(kNoteSuffix)) {
        return NotFound(QLatin1StringView("is no note path under notes/"), path);
    }
    const QString dir = NoteDir(path);
    const QByteArray want = Encode(kUntitledText.toString(), Encoding::Utf8, false);
    const std::optional<QByteArray> bytes = IsFileOnDisk(path) ? ReadFile(path, options_.readCap) : std::nullopt;
    const bool bytesMatch = bytes.has_value() && *bytes == want;
    const bool dirOk = IsDirOnDisk(dir) && HoldsOnlyNoteMeta(dir);
    if (!bytesMatch || !dirOk) {
        qCDebug(lcNotes).noquote() << "delete_new:" << path
                                   << (bytesMatch ? "its directory holds more than .note-meta" : "its bytes changed")
                                   << "; kept";
        return Result{{}, {}};
    }
    const Snapshot before = snapshot_;
    if (!RemoveTree(path) || !RemoveTree(dir)) {
        return RefusedSince(before, disk::kCodeIo);
    }
    qCDebug(lcNotes).noquote() << "deleted the never-touched note" << path << "and its directory";
    return Done();
}

NotesDisk::Result NotesDisk::SaveNote(const QJsonObject& args) {
    const QString path = Arg(args, kKeyKey);
    if (!SafePath(path) || !InNotes(path) || !path.endsWith(kNoteSuffix)) {
        return NotFound(QLatin1StringView("is no note path under notes/"), path);
    }
    const QFileInfo info(Abs(path));
    if (!info.isFile() || info.isSymLink()) {
        return NotFound(QLatin1StringView("is not there; the save makes no file"), path);
    }
    if (info.size() > options_.readCap) {
        qCDebug(lcNotes).noquote() << "save:" << path << "grew over the cap since it was loaded";
        return Refused(disk::kCodeChanged);
    }
    const std::optional<QByteArray> bytes = ReadFile(path, options_.readCap);
    if (!bytes) {
        return Refused(disk::kCodeIo);
    }
    if (Hash(*bytes) != Arg(args, QLatin1StringView("hash"))) {
        qCDebug(lcNotes).noquote() << "save:" << path << "changed on disk since it was loaded";
        return Refused(disk::kCodeChanged);
    }
    const Decoded decoded = Decode(*bytes);
    if (!decoded.encoding || bytes->size() > kEditableBytes) {
        qCDebug(lcNotes).noquote() << "refused save:" << path << "is read-only";
        return Refused(disk::kCodeReadOnly);
    }
    const Snapshot before = snapshot_;
    if (JoinNoteDir(path) == DirResult::Failed) {
        return RefusedSince(before, disk::kCodeIo);
    }
    const QByteArray out = Encode(Arg(args, QLatin1StringView("text")), *decoded.encoding, decoded.crlf);
    if (out.size() > options_.readCap) {
        return RefusedSince(before, disk::kCodeTooLarge);
    }
    if (!WriteFile(path, out)) {
        return RefusedSince(before, disk::kCodeIo);
    }
    const QString draft = Join(NoteDir(path), kDraft);
    if (Exists(draft) && !RemoveTree(draft)) {
        qCDebug(lcNotes).noquote() << "the draft of" << path << "stays";
    }
    const QDateTime modified = QFileInfo(Abs(path)).lastModified(QTimeZone::UTC);
    return Done({{QLatin1StringView("revision"), args.value(QLatin1StringView("revision"))},
                 {QLatin1StringView("hash"), Hash(out)},
                 {QLatin1StringView("modified"), modified.toUTC().toString(Qt::ISODate)}});
}

NotesDisk::Result NotesDisk::WriteDraftFile(const QJsonObject& args) {
    const QString path = Arg(args, kKeyKey);
    if (!SafePath(path) || !(InNotes(path) || InTrash(path)) || !path.endsWith(kNoteSuffix) || !IsFileOnDisk(path)) {
        return NotFound(QLatin1StringView("is no note under notes/ or trash/"), path);
    }
    const Snapshot before = snapshot_;
    const DirResult dir = EnsureNoteDir(path);
    if (dir == DirResult::Failed) {
        return RefusedSince(before, disk::kCodeIo);
    }
    if (dir == DirResult::None) {
        qCDebug(lcNotes).noquote() << path << "has no directory for a draft";
        return RefusedSince(before, disk::kCodeIo);
    }
    const std::optional<QByteArray> noteBytes = ReadFile(path, options_.readCap);
    if (!noteBytes) {
        return RefusedSince(before, disk::kCodeIo);
    }
    const QString draftPath = Join(NoteDir(path), kDraft);
    const QString text = Arg(args, QLatin1StringView("text"));
    if (text == Decode(*noteBytes).text) {
        if (Exists(draftPath) && !RemoveFile(draftPath)) {
            return RefusedSince(before, disk::kCodeIo);
        }
        return Done();
    }
    Draft draft;
    draft.revision = args.value(QLatin1StringView("revision")).toInteger();
    draft.hash = Arg(args, QLatin1StringView("hash"));
    draft.time = Now();
    draft.text = text;
    if (!WriteFile(draftPath, WriteDraft(draft))) {
        return RefusedSince(before, disk::kCodeIo);
    }
    return Done();
}

NotesDisk::Result NotesDisk::WriteBack(const QJsonObject& args) {
    const QString path = Arg(args, kKeyKey);
    if (!SafePath(path) || !InNotes(path) || !path.endsWith(kNoteSuffix)) {
        return NotFound(QLatin1StringView("is no note path under notes/"), path);
    }
    constexpr QLatin1StringView kFieldId{"id"};
    constexpr QLatin1StringView kFieldFolders{"folders"};
    struct FolderStep {
        QString key;
        QString name;
        QString sortBy;
        QString order;
        bool make = false;
    };
    QList<FolderStep> steps;
    QString parent = NotesArea();
    for (const QJsonValue& value : args.value(kFieldFolders).toArray()) {
        const QJsonObject entry = value.toObject();
        const QString key = entry.value(kKeyKey).toString();
        const QString id = entry.value(kFieldId).toString();
        if (!SafePath(key) || ParentOf(key) != parent || NameOf(key) != id) {
            return NotFound(QLatin1StringView("has a folder chain that does not lead to it"), path);
        }
        steps.append(FolderStep{key, entry.value(kKeyName).toString(), entry.value(kKeySortBy).toString(),
                                 entry.value(kKeyOrder).toString(), false});
        parent = key;
    }
    if (parent != ParentOf(path)) {
        return NotFound(QLatin1StringView("has a folder chain that does not lead to it"), path);
    }
    for (FolderStep& step : steps) {
        const bool marked = IsDirOnDisk(step.key) && IsFileOnDisk(Join(step.key, kFolderMarker));
        if ((!marked && Exists(step.key)) || HeldElsewhere(NameOf(step.key), step.key,  false)) {
            qCDebug(lcNotes).noquote() << "refused write back:" << step.key << "is taken";
            return Refused(disk::kCodeTaken);
        }
        step.make = !marked;
    }
    const QString dir = NoteDir(path);
    if (Exists(path) || HeldElsewhere(NameOf(dir), dir,  true)) {
        qCDebug(lcNotes).noquote() << "refused write back:" << path << "is taken";
        return Refused(disk::kCodeTaken);
    }

    const QByteArray out = Encode(Arg(args, QLatin1StringView("text")), Encoding::Utf8, false);
    if (out.size() > options_.readCap) {
        return Refused(disk::kCodeTooLarge);
    }
    const Snapshot before = snapshot_;
    for (const FolderStep& step : steps) {
        if (!step.make) {
            continue;
        }
        Ini marker;
        marker.Set(kKeyName, step.name);
        if (!step.sortBy.isEmpty()) {
            marker.Set(kKeySortBy, step.sortBy);
        }
        if (!step.order.isEmpty()) {
            marker.Set(kKeyOrder, step.order);
        }
        if (!MakeDir(step.key)) {
            return RefusedSince(before, disk::kCodeIo);
        }
        if (!WriteFile(Join(step.key, kFolderMarker), marker.Write())) {
            RemoveEmptyDir(step.key);
            return RefusedSince(before, disk::kCodeIo);
        }
        qCDebug(lcNotes).noquote() << "made the folder" << step.key;
    }
    const DirResult dirMade = EnsureNoteDir(path);
    if (dirMade == DirResult::Failed) {
        return RefusedSince(before, disk::kCodeIo);
    }
    if (dirMade == DirResult::None) {
        qCDebug(lcNotes).noquote() << path << "has no directory for its write back";
        return RefusedSince(before, disk::kCodeIo);
    }
    if (!WriteFile(path, out)) {
        return RefusedSince(before, disk::kCodeIo);
    }
    const QDateTime modified = QFileInfo(Abs(path)).lastModified(QTimeZone::UTC);
    return Done({{QLatin1StringView("revision"), args.value(QLatin1StringView("revision"))},
                 {QLatin1StringView("hash"), Hash(out)},
                 {QLatin1StringView("modified"), modified.toUTC().toString(Qt::ISODate)}});
}

}  
