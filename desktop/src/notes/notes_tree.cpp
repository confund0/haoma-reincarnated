
#include "src/notes/notes_tree.h"

#include <QByteArrayView>
#include <QDate>
#include <QHash>
#include <QLoggingCategory>
#include <QSet>
#include <QStringConverter>
#include <QStringDecoder>
#include <QStringEncoder>
#include <QTime>
#include <QTimeZone>

#include <algorithm>
#include <string_view>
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

QString TimeFormat() { return QStringLiteral("yyyyMMdd-HHmmss"); }

constexpr qsizetype kTimeWordSize = 15;
constexpr qsizetype kIdSize = 20;
constexpr qsizetype kDateSize = 8;
constexpr qsizetype kRandomAt = 16;
constexpr int kRandomDigits = 4;
constexpr int kHexBase = 16;
constexpr qsizetype kTitleKeySize = 6;  

constexpr QByteArrayView kUtf8Bom("\xEF\xBB\xBF", 3);
constexpr QByteArrayView kUtf16LeBom("\xFF\xFE", 2);
constexpr QByteArrayView kUtf16BeBom("\xFE\xFF", 2);
constexpr QByteArrayView kUtf32LeBom("\xFF\xFE\x00\x00", 4);
constexpr QByteArrayView kUtf32BeBom("\x00\x00\xFE\xFF", 4);

bool IsDigit(QChar c) { return c >= QLatin1Char('0') && c <= QLatin1Char('9'); }
bool IsLowerHex(QChar c) { return IsDigit(c) || (c >= QLatin1Char('a') && c <= QLatin1Char('f')); }

bool HasLoneSurrogate(const QString& text) {
    for (qsizetype i = 0; i < text.size(); ++i) {
        const QChar c = text.at(i);
        if (c.isHighSurrogate() && i + 1 < text.size() && text.at(i + 1).isLowSurrogate()) {
            ++i;
        } else if (c.isSurrogate()) {
            return true;
        }
    }
    return false;
}

std::optional<QString> Strict(QByteArrayView body, QStringConverter::Encoding encoding) {
    const bool utf16 = encoding == QStringConverter::Utf16LE || encoding == QStringConverter::Utf16BE;
    if (utf16 && body.size() % 2 != 0) {
        return std::nullopt;
    }
    QStringDecoder decoder(encoding, QStringConverter::Flag::Stateless | QStringConverter::Flag::ConvertInitialBom);
    QString text = decoder.decode(body);
    if (decoder.hasError() || (utf16 && HasLoneSurrogate(text))) {
        return std::nullopt;
    }
    return text;
}

QString Lenient(QByteArrayView body, QStringConverter::Encoding encoding) {
    QStringDecoder decoder(encoding, QStringConverter::Flag::Stateless);
    return decoder.decode(body);
}

QByteArray Encoded(const QString& text, QStringConverter::Encoding encoding) {
    QStringEncoder encoder(encoding, QStringConverter::Flag::Stateless);
    return encoder.encode(text);
}

void TakeLineEnds(Decoded& decoded) {
    const qsizetype lf = decoded.text.count(QLatin1Char('\n'));
    if (lf > 0 && lf == decoded.text.count(QLatin1StringView("\r\n"))) {
        decoded.crlf = true;
        decoded.text.replace(QLatin1StringView("\r\n"), QLatin1StringView("\n"));
    }
}

bool IsBlank(QChar c) {
    return c == QLatin1Char(' ') || c == QLatin1Char('\t') || c == QLatin1Char('\f') || c == QLatin1Char('\r');
}

QString StripBlanks(QStringView line) {
    qsizetype from = 0;
    qsizetype to = line.size();
    while (from < to && IsBlank(line.at(from))) {
        ++from;
    }
    while (to > from && IsBlank(line.at(to - 1))) {
        --to;
    }
    return line.sliced(from, to - from).toString();
}

QString CapTitle(QString title) {
    if (title.size() > kTitleChars) {
        title.truncate(kTitleChars);
        if (title.back().isHighSurrogate()) {
            title.chop(1);
        }
    }
    return title;
}

QString Unquoted(const QString& value) {
    if (value.size() >= 2 && (value.front() == QLatin1Char('"') || value.front() == QLatin1Char('\'')) &&
        value.back() == value.front()) {
        return value.sliced(1, value.size() - 2).trimmed();
    }
    return value;
}

bool IsFence(const QString& line) {
    const QString stripped = StripBlanks(line);
    return stripped == QLatin1StringView("---");
}

bool IsFenceEnd(const QString& line) {
    const QString stripped = StripBlanks(line);
    return stripped == QLatin1StringView("---") || stripped == QLatin1StringView("...");
}

qsizetype FrontMatterEnd(const QStringList& lines) {
    if (lines.isEmpty() || !IsFence(lines.front())) {
        return 0;
    }
    for (qsizetype i = 1; i < lines.size(); ++i) {
        if (IsFenceEnd(lines.at(i))) {
            return i + 1;
        }
    }
    return 0;
}

bool IsTitleLine(const QString& line) { return line.startsWith(QLatin1StringView("title:")); }

struct AreaMove {
    QString from;
    QString to;
};

QString Rebase(const QString& path, const AreaMove& areas) { return areas.to + path.mid(areas.from.size()); }

QStringList AncestorsTopDown(const QString& path) {
    QStringList out;
    QString parent = ParentOf(path);
    while (!parent.isEmpty() && parent != NotesArea() && parent != TrashArea()) {
        out.prepend(parent);
        parent = ParentOf(parent);
    }
    return out;
}

bool IsDirOrRoot(const Snapshot& snapshot, const QString& path) {
    return path == NotesArea() || path == TrashArea() || HasDir(snapshot, path);
}

bool IsNotePath(const Snapshot& snapshot, const QString& path) {
    return path.endsWith(kNoteSuffix) && HasFile(snapshot, path);
}

QString MarkerOf(const QString& folder) { return Join(folder, kFolderMarker); }

QString MarkerIfAny(const Snapshot& snapshot, const QString& folder) {
    const QString marker = MarkerOf(folder);
    return HasFile(snapshot, marker) ? marker : QString();
}

Step MakeStep(StepKind kind, const QString& from, const QString& to) { return Step{kind, from, to, QString()}; }

bool Taken(const Snapshot& snapshot, const QString& target, bool hasDir) {
    return snapshot.entries.contains(target) || (hasDir && snapshot.entries.contains(NoteDir(target)));
}

Step CopyStep(const QString& note, const QString& folder, const QString& time) {
    return Step{StepKind::CopyUnderNewId, note, folder, time};
}

struct Merge {
    const Snapshot* from = nullptr;
    QString trashedTime;
    QList<Step> steps;

    QString Into(const MoveArgs& args) {
        const Snapshot& snapshot = *from;
        const QString& src = args.path;
        const QString& dst = args.to;
        const QStringList names = ChildrenOf(snapshot, src);
        QSet<QString> noteDirs;
        for (const QString& name : names) {
            if (IsNotePath(snapshot, Join(src, name)) && DirGoesWithNote(snapshot, Join(src, name))) {
                noteDirs.insert(NoteDir(name));
            }
        }
        for (const QString& name : names) {
            if (IsAppFile(name)) {
                continue;
            }
            const QString child = Join(src, name);
            const QString target = Join(dst, name);
            if (IsNotePath(snapshot, child)) {
                const bool hasDir = noteDirs.contains(NoteDir(name));
                if (Taken(snapshot, target, hasDir)) {
                    steps.append(CopyStep(child, dst, trashedTime));
                    steps.append(MakeStep(StepKind::RemoveTree, QString(), child));
                    if (hasDir) {
                        steps.append(MakeStep(StepKind::RemoveTree, QString(), NoteDir(child)));
                    }
                    continue;
                }
                steps.append(MakeStep(StepKind::Rename, child, target));
                if (hasDir) {
                    steps.append(MakeStep(StepKind::Rename, NoteDir(child), NoteDir(target)));
                }
            } else if (HasDir(snapshot, child)) {
                if (noteDirs.contains(name)) {
                    continue;
                }
                if (HasDir(snapshot, target)) {
                    const QString error = Into(MoveArgs{child, target});
                    if (!error.isEmpty()) {
                        return error;
                    }
                    steps.append(MakeStep(StepKind::RemoveEmptyFolder, QString(), child));
                } else if (snapshot.entries.contains(target)) {
                    return ToQString(disk::kCodeTaken);
                } else {
                    steps.append(MakeStep(StepKind::Rename, child, target));
                }
            } else if (snapshot.entries.contains(target)) {
                return ToQString(disk::kCodeTaken);
            } else {
                steps.append(MakeStep(StepKind::Rename, child, target));
            }
        }
        return {};
    }
};

Plan Refuse(std::string_view code) {
    Plan plan;
    plan.error = ToQString(code);
    return plan;
}

class Classifier {
   public:
    Classifier(const Snapshot& snapshot, const Reader& read, bool logDecisions)
        : snapshot_(&snapshot), read_(&read), log_(logDecisions) {
        for (auto it = snapshot_->entries.cbegin(); it != snapshot_->entries.cend(); ++it) {
            children_[ParentOf(it.key())].append(NameOf(it.key()));
        }
    }

    QList<Item> Run() {
        for (const QString& area : {NotesArea(), TrashArea()}) {
            Item root;
            root.path = area;
            root.kind = ItemKind::Folder;
            root.container = true;
            TakeSort(root, ReadIni(MarkerOf(root.path)));
            items_.append(root);
        }
        Folder(NotesArea(), false);
        Folder(TrashArea(), false);
        SetParents();
        std::ranges::sort(items_, {}, &Item::path);
        return items_;
    }

   private:
    std::optional<QByteArray> Read(const QString& path, qint64 maxBytes) const {
        ReadArgs args;
        args.path = path;
        args.maxBytes = maxBytes;
        return (*read_)(args);
    }

    Ini ReadIni(const QString& path) const {
        if (!HasFile(*snapshot_, path)) {
            return {};
        }
        const std::optional<QByteArray> bytes = Read(path, kIniBytes + 1);
        if (!bytes) {
            Ini broken = Ini::Parse(QByteArray(1, '\0'));
            return broken;
        }
        return Ini::Parse(*bytes);
    }

    static QString Known(const QString& value, std::string_view fallback, bool known) {
        return known ? value : ToQString(fallback);
    }

    static void TakeSort(Item& item, const Ini& marker) {
        const QString sortBy = marker.Value(kKeySortBy);
        const QString order = marker.Value(kKeyOrder);
        const bool sortKnown = std::ranges::any_of(disk::kSorts, [&](std::string_view w) { return sortBy == ToQString(w); });
        const bool orderKnown =
            std::ranges::any_of(disk::kOrders, [&](std::string_view w) { return order == ToQString(w); });
        item.sortBy = Known(sortBy, disk::kSortModified, sortKnown);
        item.order = Known(order, disk::kOrderDesc, orderKnown);
    }

    void Decision(const QString& path, QLatin1StringView why) const {
        if (log_) {
            qCDebug(lcNotes).noquote() << "classify:" << path << why;
        }
    }

    void SetParents() {
        QSet<QString> paths;
        for (const Item& item : std::as_const(items_)) {
            paths.insert(item.path);
        }
        for (Item& item : items_) {
            QString parent = ParentOf(item.path);
            while (!parent.isEmpty() && !paths.contains(parent)) {
                parent = ParentOf(parent);
            }
            item.parent = parent;
        }
    }

    static QString TrashedIn(const QString& path, const Ini& ini) {
        if (!InTrash(path)) {
            return {};
        }
        const std::optional<QDateTime> trashed = ParseTimeWord(ini.Value(kKeyTrashed));
        return trashed ? TimeWord(*trashed) : QString();
    }

    bool HoldsNoteWithMeta(const QString& dir) const {
        const QStringList names = children_.value(dir);
        return std::ranges::any_of(names, [&](const QString& name) {
            const QString path = Join(dir, name);
            return IsNotePath(*snapshot_, path) && HasFile(*snapshot_, Join(NoteDir(path), kNoteMeta));
        });
    }

    void Folder(const QString& dir, bool imported) {
        const QStringList names = children_.value(dir);
        QSet<QString> noteDirs;
        if (!imported) {
            for (const QString& name : names) {
                const QString path = Join(dir, name);
                if (IsNotePath(*snapshot_, path) && DirGoesWithNote(*snapshot_, path)) {
                    noteDirs.insert(NoteDir(name));
                }
            }
        }
        for (const QString& name : names) {
            if (IsAppFile(name)) {
                continue;
            }
            const QString path = Join(dir, name);
            const Entry entry = snapshot_->entries.value(path);
            if (imported) {
                AddImported(path, entry);
                if (entry.dir) {
                    Folder(path, true);
                }
                continue;
            }
            if (!entry.dir) {
                if (name.endsWith(kNoteSuffix)) {
                    AddNote(path, entry);
                } else {
                    Decision(path, QLatin1StringView("is no note; imported"));
                    AddImported(path, entry);
                }
                continue;
            }
            if (noteDirs.contains(name)) {
                NoteDirContents(path);
                continue;
            }
            if (IsId(name) && HasFile(*snapshot_, MarkerOf(path))) {
                AddFolder(path, entry, false);
                Folder(path, false);
                continue;
            }
            if (IsId(name) && HoldsNoteWithMeta(path)) {
                Decision(path, QLatin1StringView("lost its marker; a folder still"));
                AddFolder(path, entry, true);
                Folder(path, false);
                continue;
            }
            Decision(path, QLatin1StringView("is no folder and no note's directory; imported"));
            AddImported(path, entry);
            Folder(path, true);
        }
    }

    void NoteDirContents(const QString& dir) {
        for (const QString& name : children_.value(dir)) {
            if (IsAppFile(name)) {
                continue;
            }
            const QString path = Join(dir, name);
            const Entry entry = snapshot_->entries.value(path);
            if (entry.dir || name.endsWith(kNoteSuffix)) {
                Decision(path, QLatin1StringView("in a note's directory; imported"));
                AddImported(path, entry);
                if (entry.dir) {
                    Folder(path, true);
                }
            }
        }
    }

    static QString Time(qint64 mtime) {
        return TimeWord(QDateTime::fromMSecsSinceEpoch(mtime, QTimeZone::UTC));
    }

    bool DraftDiffers(const QString& notePath) const {
        const std::optional<QByteArray> note = Read(notePath, kReadBytes);
        const std::optional<QByteArray> draft = Read(Join(NoteDir(notePath), kDraft), kReadBytes);
        if (!note || !draft) {
            return draft.has_value();
        }
        return ReadDraft(*draft).text != Decode(*note).text;
    }

    Item MdItem(const QString& path, const Entry& entry) const {
        Item item;
        item.path = path;
        const QString base = NoteDir(NameOf(path));
        item.kind = IsId(base) ? ItemKind::Note : ItemKind::Imported;
        if (item.kind == ItemKind::Note) {
            item.id = base;
        } else {
            item.name = NameOf(path);
        }
        item.title = TitleOf(Read(path, kTitleBytes).value_or(QByteArray()));
        item.modified = Time(entry.mtime);
        item.size = entry.size;
        item.dir = DirGoesWithNote(*snapshot_, path);
        const QString dir = NoteDir(path);
        std::optional<QDateTime> created;
        if (item.dir) {
            const Ini meta = ReadIni(Join(dir, kNoteMeta));
            created = ParseTimeWord(meta.Value(kKeyCreated));
            item.trashed = TrashedIn(path, meta);
            item.draft = HasFile(*snapshot_, Join(dir, kDraft)) && DraftDiffers(path);
        }
        if (!created) {
            created = IdTime(base);
        }
        item.created = created ? TimeWord(*created) : item.modified;
        return item;
    }

    void AddNote(const QString& path, const Entry& entry) {
        const Item item = MdItem(path, entry);
        if (item.kind == ItemKind::Imported) {
            Decision(path, QLatin1StringView("is named by no id; imported"));
        } else if (!item.dir) {
            Decision(path, QLatin1StringView("has no directory"));
        }
        items_.append(item);
    }

    void AddImported(const QString& path, const Entry& entry) {
        if (!entry.dir && path.endsWith(kNoteSuffix)) {
            Item item = MdItem(path, entry);
            item.kind = ItemKind::Imported;
            item.id.clear();
            item.name = NameOf(path);
            items_.append(item);
            return;
        }
        Item item;
        item.path = path;
        item.kind = ItemKind::Imported;
        item.name = NameOf(path);
        item.container = entry.dir;
        item.opens = false;
        item.size = entry.size;
        item.modified = entry.dir ? QString() : Time(entry.mtime);
        item.created = item.modified;
        items_.append(item);
    }

    void AddFolder(const QString& path, const Entry&  , bool lostMarker) {
        Item item;
        item.path = path;
        item.kind = ItemKind::Folder;
        item.container = true;
        item.id = NameOf(path);
        const Ini marker = lostMarker ? Ini() : ReadIni(MarkerOf(path));
        item.name = marker.Value(kKeyName);
        item.trashed = TrashedIn(path, marker);
        TakeSort(item, marker);
        const std::optional<QDateTime> created = IdTime(item.id);
        item.created = created ? TimeWord(*created) : QString();
        const auto markerEntry = snapshot_->entries.constFind(MarkerOf(path));
        if (markerEntry != snapshot_->entries.cend()) {
            item.modified = Time(markerEntry->mtime);
        }
        items_.append(item);
    }

    const Snapshot* snapshot_;
    const Reader* read_;
    bool log_ = false;
    QHash<QString, QStringList> children_;
    QList<Item> items_;
};

QString KindWord(ItemKind kind) {
    switch (kind) {
        case ItemKind::Note:
            return ToQString(disk::kKindNote);
        case ItemKind::Folder:
            return ToQString(disk::kKindFolder);
        case ItemKind::Imported:
            return ToQString(disk::kKindImported);
    }
    return ToQString(disk::kKindImported);
}

}  

bool IsAppFile(QStringView name) { return name == kFolderMarker || name == kNoteMeta || name == kDraft; }

QString NameOf(const QString& path) { return path.mid(path.lastIndexOf(QLatin1Char('/')) + 1); }

QString ParentOf(const QString& path) {
    const qsizetype slash = path.lastIndexOf(QLatin1Char('/'));
    return slash < 0 ? QString() : path.left(slash);
}

bool InNotes(const QString& path) {
    return path == NotesArea() || path.startsWith(NotesArea() + QLatin1Char('/'));
}

bool InTrash(const QString& path) { return path.startsWith(TrashArea() + QLatin1Char('/')); }

bool SafePath(const QString& path) {
    if (path == NotesArea()) {
        return true;
    }
    if (!InNotes(path) && !InTrash(path)) {
        return false;
    }
    if (path.contains(QLatin1Char('\\')) || path.contains(QChar(0))) {
        return false;
    }
    const QStringList parts = path.split(QLatin1Char('/'));
    return std::ranges::none_of(parts, [](const QString& part) {
        return part.isEmpty() || part.startsWith(QLatin1Char('.'));
    });
}

QString NoteDir(const QString& notePath) {
    return notePath.endsWith(kNoteSuffix) ? notePath.chopped(kNoteSuffix.size()) : notePath;
}

bool IsId(QStringView name) {
    if (name.size() != kIdSize) {
        return false;
    }
    for (qsizetype i = 0; i < name.size(); ++i) {
        const QChar c = name.at(i);
        bool fits = false;
        if (i == kDateSize || i == kTimeWordSize) {
            fits = c == QLatin1Char('-');
        } else if (i >= kRandomAt) {
            fits = IsLowerHex(c);
        } else {
            fits = IsDigit(c);
        }
        if (!fits) {
            return false;
        }
    }
    return true;
}

QString TimeWord(const QDateTime& utc) { return utc.toUTC().toString(TimeFormat()); }

std::optional<QDateTime> ParseTimeWord(QStringView word) {
    if (word.size() != kTimeWordSize || word.at(kDateSize) != QLatin1Char('-')) {
        return std::nullopt;
    }
    for (qsizetype i = 0; i < word.size(); ++i) {
        if (i != kDateSize && !IsDigit(word.at(i))) {
            return std::nullopt;
        }
    }
    const QDate date = QDate::fromString(word.left(kDateSize).toString(), QStringLiteral("yyyyMMdd"));
    const QTime time = QTime::fromString(word.mid(kDateSize + 1).toString(), QStringLiteral("HHmmss"));
    if (!date.isValid() || !time.isValid()) {
        return std::nullopt;
    }
    return QDateTime(date, time, QTimeZone::UTC);
}

QString MakeId(const QDateTime& utc, quint16 random) {
    return TimeWord(utc) + QLatin1Char('-') + QStringLiteral("%1").arg(random, kRandomDigits, kHexBase, QLatin1Char('0'));
}

std::optional<QDateTime> IdTime(QStringView id) {
    if (!IsId(id)) {
        return std::nullopt;
    }
    return ParseTimeWord(id.left(kTimeWordSize));
}

Ini Ini::Parse(const QByteArray& bytes) {
    Ini ini;
    if (bytes.size() > kIniBytes || bytes.contains('\0')) {
        ini.broken_ = true;
        return ini;
    }
    const std::optional<QString> text = Strict(bytes, QStringConverter::Utf8);
    if (!text) {
        ini.broken_ = true;
        return ini;
    }
    QStringList lines = text->split(QLatin1Char('\n'));
    if (!lines.isEmpty() && lines.back().isEmpty()) {
        lines.removeLast();
    }
    for (QString& line : lines) {
        if (line.endsWith(QLatin1Char('\r'))) {
            line.chop(1);
        }
        const QString trimmed = line.trimmed();
        const bool fits = trimmed.isEmpty() || trimmed.startsWith(QLatin1Char('#')) ||
                          trimmed.startsWith(QLatin1Char(';')) || trimmed.startsWith(QLatin1Char('[')) ||
                          trimmed.contains(QLatin1Char('='));
        if (!fits) {
            ini.broken_ = true;
        }
    }
    ini.lines_ = std::move(lines);
    return ini;
}

namespace {

bool LineHasKey(const QString& line, QLatin1StringView key) {
    const qsizetype eq = line.indexOf(QLatin1Char('='));
    if (eq < 0) {
        return false;
    }
    const QString trimmed = line.trimmed();
    if (trimmed.startsWith(QLatin1Char('#')) || trimmed.startsWith(QLatin1Char(';'))) {
        return false;
    }
    return QStringView(line).left(eq).trimmed() == key;
}

}  

bool Ini::Has(QLatin1StringView key) const {
    return std::ranges::any_of(lines_, [key](const QString& line) { return LineHasKey(line, key); });
}

QString Ini::Value(QLatin1StringView key) const {
    for (const QString& line : lines_) {
        if (LineHasKey(line, key)) {
            return line.mid(line.indexOf(QLatin1Char('=')) + 1).trimmed();
        }
    }
    return {};
}

void Ini::Set(QLatin1StringView key, const QString& value) {
    QString clean = value;
    clean.replace(QLatin1Char('\n'), QLatin1Char(' '));
    clean.replace(QLatin1Char('\r'), QLatin1Char(' '));
    const QString line = QString(key) + QLatin1Char('=') + clean;
    for (QString& old : lines_) {
        if (LineHasKey(old, key)) {
            old = line;
            return;
        }
    }
    lines_.append(line);
}

void Ini::Remove(QLatin1StringView key) {
    lines_.removeIf([key](const QString& line) { return LineHasKey(line, key); });
}

QByteArray Ini::Write() const {
    QByteArray out;
    for (const QString& line : lines_) {
        out += line.toUtf8();
        out += '\n';
    }
    return out;
}

Decoded Decode(const QByteArray& bytes) {
    Decoded decoded;
    const QByteArrayView view(bytes);
    if (view.startsWith(kUtf32BeBom) || view.startsWith(kUtf32LeBom)) {
        decoded.text = Lenient(view.sliced(kUtf32LeBom.size()),
                               view.startsWith(kUtf32BeBom) ? QStringConverter::Utf32BE : QStringConverter::Utf32LE);
        return decoded;
    }
    struct Bom {
        QByteArrayView bytes;
        Encoding encoding;
        QStringConverter::Encoding qt;
    };
    const auto boms = std::to_array<Bom>({
        {kUtf8Bom, Encoding::Utf8Bom, QStringConverter::Utf8},
        {kUtf16LeBom, Encoding::Utf16Le, QStringConverter::Utf16LE},
        {kUtf16BeBom, Encoding::Utf16Be, QStringConverter::Utf16BE},
    });
    for (const Bom& bom : boms) {
        if (!view.startsWith(bom.bytes)) {
            continue;
        }
        const QByteArrayView body = view.sliced(bom.bytes.size());
        const bool nul = bom.encoding == Encoding::Utf8Bom && body.contains('\0');
        if (const std::optional<QString> text = nul ? std::nullopt : Strict(body, bom.qt)) {
            decoded.text = *text;
            decoded.encoding = bom.encoding;
            TakeLineEnds(decoded);
        } else {
            decoded.text = Lenient(body, bom.qt);
        }
        return decoded;
    }
    if (bytes.contains('\0')) {
        decoded.text = Lenient(view, QStringConverter::Utf8);
        return decoded;
    }
    if (const std::optional<QString> text = Strict(view, QStringConverter::Utf8)) {
        decoded.text = *text;
        decoded.encoding = Encoding::Utf8;
        TakeLineEnds(decoded);
    } else {
        decoded.text = Lenient(view, QStringConverter::Utf8);
    }
    return decoded;
}

QByteArray Encode(const QString& text, Encoding encoding, bool crlf) {
    QString lines = text;
    if (crlf) {
        lines.replace(QLatin1Char('\n'), QLatin1StringView("\r\n"));
    }
    switch (encoding) {
        case Encoding::Utf8:
            return lines.toUtf8();
        case Encoding::Utf8Bom:
            return kUtf8Bom.toByteArray() + lines.toUtf8();
        case Encoding::Utf16Le:
            return kUtf16LeBom.toByteArray() + Encoded(lines, QStringConverter::Utf16LE);
        case Encoding::Utf16Be:
            return kUtf16BeBom.toByteArray() + Encoded(lines, QStringConverter::Utf16BE);
    }
    return lines.toUtf8();
}

QString TitleOf(const QByteArray& head) {
    const QByteArrayView view(head);
    QString text;
    if (view.startsWith(kUtf32BeBom) || view.startsWith(kUtf32LeBom)) {
        text = Lenient(view.sliced(kUtf32LeBom.size()),
                       view.startsWith(kUtf32BeBom) ? QStringConverter::Utf32BE : QStringConverter::Utf32LE);
    } else if (view.startsWith(kUtf8Bom)) {
        text = Lenient(view.sliced(kUtf8Bom.size()), QStringConverter::Utf8);
    } else if (view.startsWith(kUtf16LeBom)) {
        text = Lenient(view.sliced(kUtf16LeBom.size()), QStringConverter::Utf16LE);
    } else if (view.startsWith(kUtf16BeBom)) {
        text = Lenient(view.sliced(kUtf16BeBom.size()), QStringConverter::Utf16BE);
    } else {
        text = Lenient(view, QStringConverter::Utf8);
    }
    return TitleOfText(text);
}

QString TitleOfText(const QString& text) {
    const QStringList lines = text.split(QLatin1Char('\n'));
    const qsizetype start = FrontMatterEnd(lines);
    for (qsizetype i = 1; i + 1 < start; ++i) {
        const QString& line = lines.at(i);
        if (IsTitleLine(line)) {
            const QString title = Unquoted(line.mid(kTitleKeySize).trimmed());
            if (!title.isEmpty()) {
                return CapTitle(title);
            }
        }
    }
    for (qsizetype i = start; i < lines.size(); ++i) {
        QString line = StripBlanks(lines.at(i));
        qsizetype marks = 0;
        while (marks < line.size() && line.at(marks) == QLatin1Char('#')) {
            ++marks;
        }
        line = StripBlanks(QStringView(line).mid(marks));
        if (!line.isEmpty()) {
            return CapTitle(line);
        }
    }
    return QStringLiteral("Untitled");
}

QString RewriteLinks(const QString& text, const LinkIds& ids) {
    QString out = text;
    for (const QLatin1StringView start : {QLatin1StringView("]("), QLatin1StringView("](./"), QLatin1StringView("](<")}) {
        out.replace(start + ids.from + QLatin1Char('/'), start + ids.to + QLatin1Char('/'));
    }
    return out;
}

QByteArray WriteDraft(const Draft& draft) {
    QByteArray head = QString(kKeyRevision).toUtf8() + '=' + QByteArray::number(draft.revision) + '\n';
    head += QString(kKeyHash).toUtf8() + '=' + draft.hash.toUtf8() + '\n';
    if (draft.time) {
        head += QString(kKeyTime).toUtf8() + '=' + TimeWord(*draft.time).toUtf8() + '\n';
    } else {
        head += QString(kKeyTime).toUtf8() + '=' + '\n';
    }
    return head + '\n' + draft.text.toUtf8();
}

QByteArray DropTrailingCr(QByteArray line) {
    if (line.endsWith('\r')) {
        line.chop(1);
    }
    return line;
}

Draft ReadDraft(const QByteArray& bytes) {
    Draft draft;
    qsizetype pos = 0;
    qsizetype headEnd = -1;
    while (true) {
        const qsizetype newline = bytes.indexOf('\n', pos);
        if (newline < 0) {
            break;
        }
        if (DropTrailingCr(bytes.mid(pos, newline - pos)).isEmpty()) {
            headEnd = newline;
            break;
        }
        pos = newline + 1;
    }
    if (headEnd < 0) {
        draft.text = QString::fromUtf8(bytes);
        return draft;
    }
    const QByteArray head = bytes.left(headEnd);
    draft.text = QString::fromUtf8(bytes.sliced(headEnd + 1));
    const QByteArray revisionHead = QString(kKeyRevision).toUtf8() + '=';
    const QByteArray hashHead = QString(kKeyHash).toUtf8() + '=';
    const QByteArray timeHead = QString(kKeyTime).toUtf8() + '=';
    for (const QByteArray& rawLine : head.split('\n')) {
        const QByteArray line = DropTrailingCr(rawLine);
        if (line.startsWith(revisionHead)) {
            draft.revision = line.sliced(revisionHead.size()).toLongLong();
        } else if (line.startsWith(hashHead)) {
            draft.hash = QString::fromUtf8(line.sliced(hashHead.size()));
        } else if (line.startsWith(timeHead)) {
            const QByteArray word = line.sliced(timeHead.size());
            if (!word.isEmpty()) {
                draft.time = ParseTimeWord(QString::fromUtf8(word));
            }
        }
    }
    return draft;
}

SnapshotDiff Diff(const Snapshot& before, const Snapshot& after) {
    SnapshotDiff diff;
    for (auto it = after.entries.cbegin(); it != after.entries.cend(); ++it) {
        const auto old = before.entries.constFind(it.key());
        if (old == before.entries.cend()) {
            diff.added.append(it.key());
        } else if (*old != *it) {
            diff.changed.append(it.key());
        }
    }
    for (auto it = before.entries.cbegin(); it != before.entries.cend(); ++it) {
        if (!after.entries.contains(it.key())) {
            diff.removed.append(it.key());
        }
    }
    return diff;
}

QJsonObject GarbageCounts(const Snapshot& snapshot) {
    qint64 hidden = 0;
    qint64 symlink = 0;
    qint64 other = 0;
    for (const Garbage kind : snapshot.garbage) {
        switch (kind) {
            case Garbage::Hidden:
                ++hidden;
                break;
            case Garbage::Symlink:
                ++symlink;
                break;
            case Garbage::Other:
                ++other;
                break;
        }
    }
    return {{QLatin1StringView("hidden"), hidden},
            {QLatin1StringView("symlink"), symlink},
            {QLatin1StringView("other"), other}};
}

bool HasFile(const Snapshot& snapshot, const QString& path) {
    const auto entry = snapshot.entries.constFind(path);
    return entry != snapshot.entries.cend() && !entry->dir;
}

bool HasDir(const Snapshot& snapshot, const QString& path) {
    const auto entry = snapshot.entries.constFind(path);
    return entry != snapshot.entries.cend() && entry->dir;
}

QStringList ChildrenOf(const Snapshot& snapshot, const QString& dir) {
    QStringList names;
    const QString prefix = dir + QLatin1Char('/');
    for (auto it = snapshot.entries.lowerBound(prefix); it != snapshot.entries.cend() && it.key().startsWith(prefix);
         ++it) {
        const QString rest = it.key().mid(prefix.size());
        if (!rest.contains(QLatin1Char('/'))) {
            names.append(rest);
        }
    }
    return names;
}

bool IsNoteDir(const Snapshot& snapshot, const QString& notePath) {
    const QString dir = NoteDir(notePath);
    return dir != notePath && HasDir(snapshot, dir) && HasFile(snapshot, Join(dir, kNoteMeta));
}

bool DirGoesWithNote(const Snapshot& snapshot, const QString& notePath) {
    const QString dir = NoteDir(notePath);
    if (dir == notePath || !HasDir(snapshot, dir)) {
        return false;
    }
    if (HasFile(snapshot, Join(dir, kNoteMeta))) {
        return true;
    }
    const QString below = dir + QLatin1Char('/');
    for (auto it = snapshot.entries.lowerBound(below); it != snapshot.entries.cend() && it.key().startsWith(below);
         ++it) {
        if (!it->dir && it.key().endsWith(kNoteSuffix)) {
            return false;
        }
    }
    return true;
}

QList<Item> Classify(const Snapshot& snapshot, const Reader& read, bool logDecisions) {
    return Classifier(snapshot, read, logDecisions).Run();
}

QJsonArray ItemsJson(const QList<Item>& items) {
    QJsonArray out;
    for (const Item& item : items) {
        QJsonObject o{{QLatin1StringView("key"), item.path}, {QLatin1StringView("kind"), KindWord(item.kind)}};
        if (!item.parent.isEmpty()) {
            o.insert(QLatin1StringView("parent"), item.parent);
        }
        if (!item.trashed.isEmpty()) {
            o.insert(QLatin1StringView("trashed"), item.trashed);
        }
        if (item.container) {
            o.insert(QLatin1StringView("container"), true);
        }
        if (!item.id.isEmpty()) {
            o.insert(QLatin1StringView("id"), item.id);
        }
        if (item.kind == ItemKind::Folder) {
            o.insert(QLatin1StringView("name"), item.name);
            o.insert(QLatin1StringView("sortby"), item.sortBy);
            o.insert(QLatin1StringView("order"), item.order);
        } else if (!item.title.isEmpty()) {
            o.insert(QLatin1StringView("title"), item.title);
        }
        if (item.kind == ItemKind::Imported) {
            o.insert(QLatin1StringView("name"), item.name);
        }
        if (!item.opens) {
            o.insert(QLatin1StringView("opens"), false);
        }
        if (!item.created.isEmpty()) {
            o.insert(QLatin1StringView("created"), item.created);
        }
        if (!item.modified.isEmpty()) {
            o.insert(QLatin1StringView("modified"), item.modified);
        }
        o.insert(QLatin1StringView("size"), item.size);
        o.insert(QLatin1StringView("dir"), item.dir);
        o.insert(QLatin1StringView("draft"), item.draft);
        out.append(o);
    }
    return out;
}

bool IsCleanup(StepKind kind) {
    switch (kind) {
        case StepKind::RemoveTree:
        case StepKind::RemoveEmptyFolder:
        case StepKind::PruneEmptyParent:
            return true;
        case StepKind::Rename:
        case StepKind::MakeFolder:
        case StepKind::SetTrashed:
        case StepKind::ClearTrashed:
        case StepKind::CopyUnderNewId:
        case StepKind::Delete:
            return false;
    }
    return false;
}

Plan PlanMove(const Snapshot& snapshot, const MoveArgs& args) {
    Plan plan;
    if (!InNotes(args.path) || args.path == NotesArea() || !InNotes(args.to) || !IsDirOrRoot(snapshot, args.to)) {
        return Refuse(disk::kCodeNotFound);
    }
    const QString target = Join(args.to, NameOf(args.path));
    if (target == args.path) {
        return plan;
    }
    if (IsNotePath(snapshot, args.path)) {
        const bool hasDir = DirGoesWithNote(snapshot, args.path);
        if (Taken(snapshot, target, hasDir)) {
            return Refuse(disk::kCodeTaken);
        }
        plan.steps.append(MakeStep(StepKind::Rename, args.path, target));
        if (hasDir) {
            plan.steps.append(MakeStep(StepKind::Rename, NoteDir(args.path), NoteDir(target)));
        }
        return plan;
    }
    if (!HasDir(snapshot, args.path) || args.to == args.path || args.to.startsWith(args.path + QLatin1Char('/'))) {
        return Refuse(disk::kCodeNotFound);
    }
    if (snapshot.entries.contains(target)) {
        return Refuse(disk::kCodeTaken);
    }
    plan.steps.append(MakeStep(StepKind::Rename, args.path, target));
    return plan;
}

namespace {

QString MakeParents(const Snapshot& snapshot, const QString& path, const AreaMove& areas, QList<Step>& steps) {
    for (const QString& folder : AncestorsTopDown(path)) {
        const QString made = Rebase(folder, areas);
        if (HasDir(snapshot, made)) {
            continue;
        }
        if (snapshot.entries.contains(made)) {
            return ToQString(disk::kCodeTaken);
        }
        steps.append(MakeStep(StepKind::MakeFolder, MarkerIfAny(snapshot, folder), made));
    }
    return {};
}

void PruneEmptyParents(const QString& path, QList<Step>& steps) {
    QStringList emptyParents = AncestorsTopDown(path);
    std::ranges::reverse(emptyParents);
    for (const QString& parent : emptyParents) {
        steps.append(MakeStep(StepKind::PruneEmptyParent, QString(), parent));
    }
}

}  

Plan PlanTrash(const Snapshot& snapshot, const QString& path, const QDateTime& now) {
    Plan plan;
    if (!InNotes(path) || path == NotesArea() || !snapshot.entries.contains(path)) {
        return Refuse(disk::kCodeNotFound);
    }
    const AreaMove areas{NotesArea(), TrashArea()};
    const QString target = Rebase(path, areas);
    const QString error = MakeParents(snapshot, path, areas, plan.steps);
    if (!error.isEmpty()) {
        plan.steps.clear();
        plan.error = error;
        return plan;
    }
    const QString time = TimeWord(now);
    if (IsNotePath(snapshot, path)) {
        const QString dir = NoteDir(path);
        const bool hasDir = DirGoesWithNote(snapshot, path);
        if (Taken(snapshot, target, hasDir)) {
            plan.steps.append(CopyStep(path, ParentOf(target), time));
            plan.steps.append(MakeStep(StepKind::RemoveTree, QString(), path));
            if (hasDir) {
                plan.steps.append(MakeStep(StepKind::RemoveTree, QString(), dir));
            }
            return plan;
        }
        plan.steps.append(MakeStep(StepKind::Rename, path, target));
        if (hasDir) {
            plan.steps.append(MakeStep(StepKind::Rename, dir, NoteDir(target)));
        }
        if (hasDir || (IsId(NameOf(dir)) && !snapshot.entries.contains(dir) &&
                       !snapshot.entries.contains(NoteDir(target)))) {
            Step step = MakeStep(StepKind::SetTrashed, QString(), Join(NoteDir(target), kNoteMeta));
            step.time = time;
            plan.steps.append(step);
        }
        return plan;
    }
    const bool folder = HasDir(snapshot, path) && IsId(NameOf(path));
    if (!snapshot.entries.contains(target)) {
        plan.steps.append(MakeStep(StepKind::Rename, path, target));
        if (folder) {
            Step step = MakeStep(StepKind::SetTrashed, QString(), MarkerOf(target));
            step.time = time;
            plan.steps.append(step);
        }
        return plan;
    }
    if (!HasDir(snapshot, path) || !HasDir(snapshot, target)) {
        return Refuse(disk::kCodeTaken);
    }
    Merge merge{&snapshot, time, {}};
    const QString mergeError = merge.Into(MoveArgs{path, target});
    if (!mergeError.isEmpty()) {
        plan.steps.clear();
        plan.error = mergeError;
        return plan;
    }
    plan.steps.append(merge.steps);
    if (folder) {
        Step step = MakeStep(StepKind::SetTrashed, MarkerIfAny(snapshot, path), MarkerOf(target));
        step.time = time;
        plan.steps.append(step);
    }
    plan.steps.append(MakeStep(StepKind::RemoveEmptyFolder, QString(), path));
    return plan;
}

Plan PlanRestore(const Snapshot& snapshot, const QString& path) {
    Plan plan;
    if (!InTrash(path) || !snapshot.entries.contains(path)) {
        return Refuse(disk::kCodeNotFound);
    }
    const AreaMove areas{TrashArea(), NotesArea()};
    const QString target = Rebase(path, areas);
    const QString error = MakeParents(snapshot, path, areas, plan.steps);
    if (!error.isEmpty()) {
        plan.steps.clear();
        plan.error = error;
        return plan;
    }
    if (IsNotePath(snapshot, path)) {
        const QString dir = NoteDir(path);
        const bool hasDir = DirGoesWithNote(snapshot, path);
        if (Taken(snapshot, target, hasDir)) {
            plan.steps.append(CopyStep(path, ParentOf(target), QString()));
            plan.steps.append(MakeStep(StepKind::RemoveTree, QString(), path));
            if (hasDir) {
                plan.steps.append(MakeStep(StepKind::RemoveTree, QString(), dir));
            }
        } else {
            plan.steps.append(MakeStep(StepKind::Rename, path, target));
            if (hasDir) {
                plan.steps.append(MakeStep(StepKind::Rename, dir, NoteDir(target)));
                plan.steps.append(MakeStep(StepKind::ClearTrashed, QString(), Join(NoteDir(target), kNoteMeta)));
            }
        }
        PruneEmptyParents(path, plan.steps);
        return plan;
    }
    const bool folder = HasDir(snapshot, path) && IsId(NameOf(path));
    if (!snapshot.entries.contains(target)) {
        plan.steps.append(MakeStep(StepKind::Rename, path, target));
        if (folder) {
            plan.steps.append(MakeStep(StepKind::ClearTrashed, QString(), MarkerOf(target)));
        }
        PruneEmptyParents(path, plan.steps);
        return plan;
    }
    if (!HasDir(snapshot, path) || !HasDir(snapshot, target)) {
        return Refuse(disk::kCodeTaken);
    }
    Merge merge{&snapshot, QString(), {}};
    const QString mergeError = merge.Into(MoveArgs{path, target});
    if (!mergeError.isEmpty()) {
        plan.steps.clear();
        plan.error = mergeError;
        return plan;
    }
    plan.steps.append(merge.steps);
    plan.steps.append(MakeStep(StepKind::RemoveEmptyFolder, QString(), path));
    PruneEmptyParents(path, plan.steps);
    return plan;
}

Plan PlanDeleteForever(const Snapshot& snapshot, const QString& path) {
    Plan plan;
    if (!InTrash(path) || !snapshot.entries.contains(path)) {
        return Refuse(disk::kCodeNotFound);
    }
    plan.steps.append(MakeStep(StepKind::Delete, QString(), path));
    if (IsNotePath(snapshot, path) && DirGoesWithNote(snapshot, path)) {
        plan.steps.append(MakeStep(StepKind::Delete, QString(), NoteDir(path)));
    }
    PruneEmptyParents(path, plan.steps);
    return plan;
}

}  
