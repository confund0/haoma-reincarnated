
#pragma once

#include <QByteArray>
#include <QDateTime>
#include <QFileInfo>
#include <QHash>
#include <QJsonObject>
#include <QList>
#include <QString>
#include <QtGlobal>

#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string_view>

#include "src/notes/notes_backend.h"
#include "src/notes/notes_picture.h"
#include "src/notes/notes_tree.h"

namespace haoma::desktop::notes {

class NotesDisk final : public NotesBackend {
   public:
    struct Options {
        QString root;
        std::function<QDateTime()> now;
        std::function<quint16()> random;
        qint64 readCap = kReadBytes;
        qint64 attachCap = kAttachBytes;
        qint64 pictureGoal = kPictureGoalBytes;
        std::function<bool(const Step&)> failStep;
        std::function<bool(const Step&)> failUndo;
    };

    explicit NotesDisk(Options options);

    bool Prepare();

    [[nodiscard]] QJsonObject Handle(const QJsonObject& request) override;

    [[nodiscard]] const Snapshot& snapshot() const { return snapshot_; }
    bool RunStep(const Step& step);
    [[nodiscard]] QList<Item> Items(bool logDecisions = false);

   private:
    struct Result {
        QJsonObject fields;
        QString error;
    };

    struct Undo {
        Step step;
        std::optional<QByteArray> oldBytes;  
        bool made = false;                   
        QString copy;                        
    };

    enum class DirResult : std::uint8_t { Exists, Made, Joined, None, Failed };

    struct PathPair {
        QString from;
        QString to;
    };

    struct DirCopy {
        QString from;
        QString to;
        bool top = true;
        bool keepDraft = false;
    };

    struct CopyArgs {
        QString notePath;
        QString folder;
        bool keepDraft = false;
        QString trashedTime;
        QString id{};
    };

    struct CopyResult {
        QString path;
        QString error;
    };

    Result Scan(const QJsonObject& args);
    Result CreateNote(const QJsonObject& args);
    Result CreateFolder(const QJsonObject& args);
    Result OpenNote(const QJsonObject& args);
    Result ReadNote(const QJsonObject& args);
    Result SearchNotes(const QJsonObject& args);
    Result RenameFolder(const QJsonObject& args);
    Result SortFolder(const QJsonObject& args);
    Result Move(const QJsonObject& args);
    Result Trash(const QJsonObject& args);
    Result Restore(const QJsonObject& args);
    Result DeleteForever(const QJsonObject& args);
    Result EmptyTrash(const QJsonObject& args);
    Result Duplicate(const QJsonObject& args);
    [[nodiscard]] bool Taken(const QString& note) const;
    [[nodiscard]] bool HeldElsewhere(const QString& id, const QString& exceptKey, bool withNoteSuffix) const;
    Result DiscardDraft(const QJsonObject& args);
    Result DeleteNew(const QJsonObject& args);
    Result SaveNote(const QJsonObject& args);
    Result WriteDraftFile(const QJsonObject& args);
    Result WriteBack(const QJsonObject& args);
    Result AttachFile(const QJsonObject& args);
    Result FindAttachment(const QJsonObject& args);

    Result Done(QJsonObject fields = {});
    Result Partial(const QString& code);
    [[nodiscard]] static Result Refused(std::string_view code);
    [[nodiscard]] static Result NotFound(QLatin1StringView why, const QString& path);
    [[nodiscard]] QDateTime Now() const;
    [[nodiscard]] quint16 Random() const;
    Result RunPlan(const Plan& plan, const Snapshot& before);
    Result RefusedSince(const Snapshot& before, std::string_view code);
    Result RefusedSince(const Snapshot& before, const QString& code);
    [[nodiscard]] Result WithMoves(Result result, const PathPair& paths, const QList<Item>& before);
    bool RunStep(const Step& step, Undo* undo);
    bool UndoStep(const Undo& undo);

    [[nodiscard]] std::optional<Item> Lookup(const QString& path);

    [[nodiscard]] QString Abs(const QString& path) const;
    [[nodiscard]] bool Exists(const QString& path) const;
    [[nodiscard]] bool IsFileOnDisk(const QString& path) const;
    [[nodiscard]] bool IsDirOnDisk(const QString& path) const;
    [[nodiscard]] std::optional<QByteArray> ReadFile(const QString& path, qint64 maxBytes) const;
    bool WriteFile(const QString& path, const QByteArray& bytes);
    bool MakeDir(const QString& path);
    bool RenamePath(const PathPair& paths);
    [[nodiscard]] QMap<QString, Entry> KeptFileEntries(const QString& from) const;
    void RestoreKeptEntries(const QMap<QString, Entry>& kept, const PathPair& paths);
    bool RemoveTree(const QString& path);
    bool RemoveAll(const QString& path);
    bool RemoveFile(const QString& path);
    bool RemoveEmptyDir(const QString& dir);
    bool CopyDir(const DirCopy& copy);
    [[nodiscard]] Ini ReadIni(const QString& path) const;
    bool HoldsOnlyItsMarker(const QString& folder) const;
    bool HoldsOnlyNoteMeta(const QString& dir) const;
    [[nodiscard]] bool HoldsMd(const QString& dir) const;

    [[nodiscard]] std::optional<Snapshot> Walk() const;
    void WalkDir(const QString& dir, int depth, Snapshot& out) const;
    void AddEntry(const QString& path, int depth, Snapshot& out) const;
    void Touch(const QString& path);
    [[nodiscard]] std::optional<QByteArray> ReadCached(const ReadArgs& args);

    [[nodiscard]] QString NewId(const QString& folder);
    [[nodiscard]] QString CreatedOf(const QString& notePath) const;
    DirResult EnsureNoteDir(const QString& notePath);
    DirResult JoinNoteDir(const QString& notePath);
    [[nodiscard]] QString FindLostDir(const QString& notePath) const;
    [[nodiscard]] QString UniqueName(const QString& dir, const QFileInfo& wanted) const;
    CopyResult CopyNote(const CopyArgs& args);

    struct Cached {
        qint64 size = 0;
        qint64 mtime = 0;
        qint64 maxBytes = 0;
        QByteArray bytes;
    };

    Options options_;
    Snapshot snapshot_;
    bool scanned_ = false;
    QHash<QString, Cached> cache_;
    QString stepError_;
    QHash<QString, QString> copied_;
};

[[nodiscard]] std::function<std::unique_ptr<NotesBackend>()> DiskBackend(NotesDisk::Options options);

}  
