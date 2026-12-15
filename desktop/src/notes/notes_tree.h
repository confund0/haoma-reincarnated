
#pragma once

#include <QByteArray>
#include <QDateTime>
#include <QJsonArray>
#include <QJsonObject>
#include <QList>
#include <QMap>
#include <QString>
#include <QStringList>
#include <QStringView>
#include <QtGlobal>

#include <cstdint>
#include <functional>
#include <optional>

namespace haoma::desktop::notes {

inline constexpr QLatin1StringView kFolderMarker{".haoma-notes-folder"};
inline constexpr QLatin1StringView kNoteMeta{".note-meta"};
inline constexpr QLatin1StringView kDraft{".draft"};
inline constexpr QLatin1StringView kNoteSuffix{".md"};

inline constexpr QLatin1StringView kKeyName{"name"};
inline constexpr QLatin1StringView kKeySortBy{"sortby"};
inline constexpr QLatin1StringView kKeyOrder{"order"};
inline constexpr QLatin1StringView kKeyCreated{"created"};
inline constexpr QLatin1StringView kKeyTrashed{"trashed"};
inline constexpr QLatin1StringView kKeyRevision{"revision"};
inline constexpr QLatin1StringView kKeyHash{"hash"};
inline constexpr QLatin1StringView kKeyTime{"time"};

inline constexpr qsizetype kTitleBytes = 4096;
inline constexpr qsizetype kTitleChars = 256;
inline constexpr qint64 kEditableBytes = qint64{4} * 1024 * 1024;
inline constexpr qint64 kReadBytes = qint64{64} * 1024 * 1024;
inline constexpr qint64 kAttachBytes = qint64{200} * 1024 * 1024;
inline constexpr qint64 kIniBytes = qint64{64} * 1024;
inline constexpr int kMaxDepth = 32;

[[nodiscard]] bool IsAppFile(QStringView name);
[[nodiscard]] QString NameOf(const QString& path);
[[nodiscard]] QString ParentOf(const QString& path);
[[nodiscard]] bool InNotes(const QString& path);
[[nodiscard]] bool InTrash(const QString& path);
[[nodiscard]] bool SafePath(const QString& path);
[[nodiscard]] QString NoteDir(const QString& notePath);

[[nodiscard]] bool IsId(QStringView name);
[[nodiscard]] QString TimeWord(const QDateTime& utc);
[[nodiscard]] std::optional<QDateTime> ParseTimeWord(QStringView word);
[[nodiscard]] QString MakeId(const QDateTime& utc, quint16 random);
[[nodiscard]] std::optional<QDateTime> IdTime(QStringView id);

class Ini {
   public:
    [[nodiscard]] static Ini Parse(const QByteArray& bytes);

    [[nodiscard]] bool Broken() const { return broken_; }
    [[nodiscard]] bool Has(QLatin1StringView key) const;
    [[nodiscard]] QString Value(QLatin1StringView key) const;
    void Set(QLatin1StringView key, const QString& value);
    void Remove(QLatin1StringView key);
    [[nodiscard]] QByteArray Write() const;

   private:
    QStringList lines_;
    bool broken_ = false;
};

enum class Encoding : std::uint8_t { Utf8, Utf8Bom, Utf16Le, Utf16Be };

struct Decoded {
    QString text;
    std::optional<Encoding> encoding;
    bool crlf = false;
};

[[nodiscard]] Decoded Decode(const QByteArray& bytes);
[[nodiscard]] QByteArray Encode(const QString& text, Encoding encoding, bool crlf);

[[nodiscard]] QString TitleOf(const QByteArray& head);
[[nodiscard]] QString TitleOfText(const QString& text);
struct LinkIds {
    QString from;
    QString to;
};
[[nodiscard]] QString RewriteLinks(const QString& text, const LinkIds& ids);

struct Draft {
    qint64 revision = 0;
    QString hash;
    std::optional<QDateTime> time;
    QString text;
};
[[nodiscard]] QByteArray WriteDraft(const Draft& draft);
[[nodiscard]] Draft ReadDraft(const QByteArray& bytes);

struct Entry {
    bool dir = false;
    qint64 size = 0;
    qint64 mtime = 0;  

    bool operator==(const Entry&) const = default;
};

enum class Garbage : std::uint8_t { Hidden, Symlink, Other };

struct Snapshot {
    QMap<QString, Entry> entries;
    QMap<QString, Garbage> garbage;

    bool operator==(const Snapshot&) const = default;
};

struct SnapshotDiff {
    QStringList added;
    QStringList removed;
    QStringList changed;

    [[nodiscard]] bool Empty() const { return added.isEmpty() && removed.isEmpty() && changed.isEmpty(); }
};

[[nodiscard]] SnapshotDiff Diff(const Snapshot& before, const Snapshot& after);
[[nodiscard]] QJsonObject GarbageCounts(const Snapshot& snapshot);
[[nodiscard]] bool HasFile(const Snapshot& snapshot, const QString& path);
[[nodiscard]] bool HasDir(const Snapshot& snapshot, const QString& path);
[[nodiscard]] QStringList ChildrenOf(const Snapshot& snapshot, const QString& dir);

enum class ItemKind : std::uint8_t { Note, Folder, Imported };

struct Item {
    QString path;
    QString parent;
    ItemKind kind = ItemKind::Imported;
    QString id;
    QString title;  
    QString name;   
    QString created;
    QString modified;
    QString trashed;
    qint64 size = 0;
    bool dir = false;
    bool draft = false;
    bool container = false;
    bool opens = true;
    QString sortBy;  
    QString order;   

    bool operator==(const Item&) const = default;
};

struct ReadArgs {
    QString path;
    qint64 maxBytes = 0;
};
using Reader = std::function<std::optional<QByteArray>(const ReadArgs&)>;

[[nodiscard]] QList<Item> Classify(const Snapshot& snapshot, const Reader& read, bool logDecisions = false);
[[nodiscard]] QJsonArray ItemsJson(const QList<Item>& items);

[[nodiscard]] bool IsNoteDir(const Snapshot& snapshot, const QString& notePath);
[[nodiscard]] bool DirGoesWithNote(const Snapshot& snapshot, const QString& notePath);

enum class StepKind : std::uint8_t {
    Rename,             
    MakeFolder,         
    SetTrashed,         
    ClearTrashed,       
    CopyUnderNewId,     
    Delete,             
    RemoveTree,         
    RemoveEmptyFolder,  
    PruneEmptyParent,   
};

struct Step {
    StepKind kind = StepKind::Rename;
    QString from;
    QString to;
    QString time;

    bool operator==(const Step&) const = default;
};

[[nodiscard]] bool IsCleanup(StepKind kind);

struct Plan {
    QList<Step> steps;
    QString error;
};

struct MoveArgs {
    QString path;
    QString to;  
};

[[nodiscard]] Plan PlanMove(const Snapshot& snapshot, const MoveArgs& args);
[[nodiscard]] Plan PlanTrash(const Snapshot& snapshot, const QString& path, const QDateTime& now);
[[nodiscard]] Plan PlanRestore(const Snapshot& snapshot, const QString& path);
[[nodiscard]] Plan PlanDeleteForever(const Snapshot& snapshot, const QString& path);

}  
