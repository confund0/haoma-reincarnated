
#pragma once

#include <QtTest/QtTest>

#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonObject>
#include <QLoggingCategory>
#include <QTemporaryDir>
#include <QTimeZone>

#include <functional>
#include <string_view>

#include "src/core/dispatcher.h"
#include "src/core/events_map.h"
#include "src/notes/notes_disk.h"
#include "src/notes/notes_tree.h"

namespace notes_disk_rig {

namespace em = haoma::desktop;
namespace notes = haoma::desktop::notes;
namespace disk = haoma::desktop::disk;

constexpr int kYear = 2026;
constexpr int kMonth = 10;
constexpr int kDay = 12;
constexpr int kHour = 22;
constexpr int kMinute = 14;
constexpr int kSecond = 30;
constexpr int kLater = 3600;

inline const QDateTime& When() {
    static const QDateTime when(QDate(kYear, kMonth, kDay), QTime(kHour, kMinute, kSecond), QTimeZone::UTC);
    return when;
}

inline QString Word(std::string_view word) { return QString::fromUtf8(word.data(), static_cast<qsizetype>(word.size())); }

constexpr QLatin1StringView kNote{"notes/20261001-080000-a3f9.md"};
constexpr QLatin1StringView kNoteDir{"notes/20261001-080000-a3f9"};
constexpr QLatin1StringView kFolder{"notes/20261001-090000-b7c1"};
constexpr QLatin1StringView kOther{"notes/20261001-100000-0c4e"};

struct Rig {
    QTemporaryDir dir;
    QDateTime now = When();
    quint16 random = 1;
    std::function<bool(const notes::Step&)> failStep;
    std::function<bool(const notes::Step&)> failUndo;
    qint64 readCap = notes::kReadBytes;
    qint64 attachCap = notes::kAttachBytes;
    qint64 pictureGoal = notes::kPictureGoalBytes;
    notes::NotesDisk disk{Options()};
    int nextId = 1;

    struct AttachCap {
        qint64 value;
    };

    struct PictureGoal {
        qint64 value;
    };

    Rig() { disk.Prepare(); }
    explicit Rig(qint64 cap) : readCap(cap) { disk.Prepare(); }
    explicit Rig(AttachCap cap) : attachCap(cap.value) { disk.Prepare(); }
    explicit Rig(PictureGoal goal) : pictureGoal(goal.value) { disk.Prepare(); }

    notes::NotesDisk::Options Options() {
        notes::NotesDisk::Options options;
        options.root = dir.path();
        options.now = [this] { return now; };
        options.random = [this] { return random++; };
        options.readCap = readCap;
        options.attachCap = attachCap;
        options.pictureGoal = pictureGoal;
        options.failStep = [this](const notes::Step& step) { return failStep && failStep(step); };
        options.failUndo = [this](const notes::Step& step) { return failUndo && failUndo(step); };
        return options;
    }

    [[nodiscard]] QString Abs(const QString& path) const { return dir.path() + QLatin1Char('/') + path; }

    void Put(const QString& path, const QByteArray& bytes) const {
        QDir().mkpath(QFileInfo(Abs(path)).absolutePath());
        QFile file(Abs(path));
        QVERIFY(file.open(QIODevice::WriteOnly | QIODevice::Truncate));
        QCOMPARE(file.write(bytes), bytes.size());
    }

    void MakeDir(const QString& path) const { QVERIFY(QDir().mkpath(Abs(path))); }

    [[nodiscard]] QByteArray Get(const QString& path) const {
        QFile file(Abs(path));
        if (!file.open(QIODevice::ReadOnly)) {
            return {};
        }
        return file.readAll();
    }

    [[nodiscard]] bool Has(const QString& path) const {
        const QFileInfo info(Abs(path));
        return info.exists() || info.isSymLink();
    }

    QJsonObject Do(std::string_view verb, const QJsonObject& args = {}) {
        const QJsonObject request{{QStringLiteral("id"), QStringLiteral("d%1").arg(nextId++)},
                                  {QStringLiteral("verb"), Word(verb)},
                                  {QStringLiteral("args"), args}};
        return disk.Handle(request);
    }

    void PutNote(const QString& folder) const {
        Put(folder + QStringLiteral("/20261001-080000-a3f9.md"), "# Crash me\n![](20261001-080000-a3f9/photo.jpg)\n");
        Put(folder + QStringLiteral("/20261001-080000-a3f9/.note-meta"), "created=20261001-080000\n");
        Put(folder + QStringLiteral("/20261001-080000-a3f9/photo.jpg"), "photo bytes");
    }

    void PutFolder(const QString& path, const QByteArray& name) const {
        Put(path + QStringLiteral("/.haoma-notes-folder"), "name=" + name + "\n");
    }

    [[nodiscard]] QMap<QString, QByteArray> Listing() const {
        QMap<QString, QByteArray> out;
        QDirIterator it(dir.path(), QDir::AllEntries | QDir::Hidden | QDir::System | QDir::NoDotAndDotDot,
                        QDirIterator::Subdirectories);
        while (it.hasNext()) {
            it.next();
            const QFileInfo info = it.fileInfo();
            const QString path = QDir(dir.path()).relativeFilePath(info.filePath());
            QByteArray value = info.isDir() ? QByteArray("dir") : Get(path);
            value += QByteArray::number(info.lastModified(QTimeZone::UTC).toMSecsSinceEpoch());
            out.insert(path, value);
        }
        return out;
    }

    [[nodiscard]] QStringList Holding(const QByteArray& start) const {
        QStringList out;
        const QMap<QString, QByteArray> listing = Listing();
        for (auto it = listing.cbegin(); it != listing.cend(); ++it) {
            if (!QFileInfo(Abs(it.key())).isDir() && Get(it.key()).startsWith(start)) {
                out.append(it.key());
            }
        }
        return out;
    }
};

inline bool Ok(const QJsonObject& reply) { return reply.value(QStringLiteral("ok")).toBool(); }
inline QString Error(const QJsonObject& reply) { return reply.value(QStringLiteral("error")).toString(); }

inline QJsonObject ItemAt(const QJsonObject& reply, const QString& path) {
    for (const QJsonValue& value : reply.value(QStringLiteral("items")).toArray()) {
        if (value.toObject().value(QStringLiteral("key")).toString() == path) {
            return value.toObject();
        }
    }
    return {};
}

inline QJsonObject Path(const QString& path) { return {{QStringLiteral("key"), path}}; }

inline QJsonObject FolderEntry(const QString& key, const QString& id, const QString& name,
                               const QString& sortBy = {}, const QString& order = {}) {
    return {{QStringLiteral("key"), key},
            {QStringLiteral("id"), id},
            {QStringLiteral("name"), name},
            {QStringLiteral("sortby"), sortBy},
            {QStringLiteral("order"), order}};
}

inline QString Text(const QJsonObject& reply) { return reply.value(QStringLiteral("text")).toString(); }

struct Logged {
    QtMsgType type = QtDebugMsg;
    QString text;
};

inline QList<Logged>& Captured() {
    static QList<Logged> lines;
    return lines;
}

inline void Capture(QtMsgType type, const QMessageLogContext&  , const QString& text) {
    Captured().append(Logged{type, text});
}

class DiskOutbox : public em::Outbox {
   public:
    void ToHaoma(const QByteArray&  ) override {}
    void ToKeeper(const QByteArray&  ) override {}
    void ToDisk(const QJsonObject& request) override { replies.append(disk->Handle(request)); }

    void Flush(em::Dispatcher& dispatcher) {
        while (!replies.isEmpty()) {
            dispatcher.OnDiskReply(replies.takeFirst());
        }
    }

    notes::NotesDisk* disk = nullptr;
    QList<QJsonObject> replies;
};

class NotesDiskTest : public QObject {
    Q_OBJECT

   private slots:
    static void initTestCase() { QLoggingCategory::setFilterRules(QStringLiteral("haoma.notes.debug=false")); }

    void PrepareMakesBothFolders();
    void ScanNeverWrites();
    void BrokenTrees();
    void LostMarker();
    void LostNoteDirectory();
    void ImportedNoteGetsItsDirectoryWhenOpened();
    void SameIdInTwoPlaces();
    void EncodingsAreKept();
    void ReadOnlyIsNeverWritten();
    void FourMiBCapAtItsEdge();
    void TitleFromTheFirstFourKiB();
    void SaveAfterAMove();
    void SaveOverAChangeOnDisk();
    void DraftThatDiffersFromAnOlderNote();
    void RestoreToATakenPath();
    void TrashIntoAFolderPartlyInTheTrash();
    void MoveUndoesTheFirstRenameWhenTheSecondFails();
    void FoldersRenameAndSort();
    void DuplicateRewritesLinks();
    void DuplicateRefusesADotPartOrTrash();
    void DeleteForeverAndEmptyTrash();
    void WriteBack();
    void WriteBackMakesTheMissingFolderChain();
    void WriteBackUsesAFolderThereAndNeverWritesItsMarker();
    void WriteBackReusesTheNotesDirectory();
    void WriteBackRefusesTaken();
    void WriteBackRefusesABadChain();
    void WriteBackRefusesTooLargeBeforeMakingFolders();
    void WriteBackRefusesAFailedDirectory();
    void AttachFileCopiesAFileIntoTheNoteDirectory();
    void AttachFileStripsExecuteBits();
    void AttachFileAvoidsANameCollision();
    void AttachFileRejectsAMarkdownSource();
    void AttachFileRefusesAMissingSource();
    void AttachFileRefusesANoteInTrash();
    void AttachFileMakesTheDirectoryWhenMissing();
    void AttachFileReplyCarriesLinkAndImage();
    void AttachFilePictureBecomesAJpegWithNoExif();
    void AttachFilePictureNameCollisionUsesTheJpgName();
    void AttachFileKeepsGifAndSvgAsTheyAre();
    void AttachFilePictureThatDoesNotDecodeGoesInAsAFile();
    void AttachFilePictureOverTheGoalIsStillKept();
    void AttachFileRefusesAMissingOrUnknownMode();
    void AttachFileRejectsADotfileSource();
    void AttachFileRefusesASymlinkSource();
    void AttachFileRefusesATooLargeSource();
    void AttachFileAllowsASecondCollision();
    void AttachFileWorksOnAnImportedNote();
    void FindAttachmentOpensALinkAndAPicture();
    void FindAttachmentOpensANameWithASpaceRawAndEncoded();
    void FindAttachmentPrefersTheAsWrittenName();
    void FindAttachmentOpensInATrashedNote();
    void FindAttachmentOpensInAReadOnlyNote();
    void FindAttachmentRefusesAMissingFile();
    void FindAttachmentRefusesAGoneNote();
    void FindAttachmentRefusesEscapingTheNoteDirectory();
    void FindAttachmentRefusesASiblingNoteDirectory();
    void FindAttachmentRefusesASymlinkToAFile();
    void FindAttachmentRefusesASymlinkToADirectoryOnTheWay();
    void FindAttachmentRefusesADirectory();
    void FindAttachmentRefusesAnExecuteBit();
    void FindAttachmentRefusesADesktopFileWithoutExecuteBit();
    void FindAttachmentRefusesAShellScriptByContent();
    void FindAttachmentRefusesAnElfByContent();
    void FindAttachmentRefusesAShByName();
    void FindAttachmentRefusesWindowsAndJavaTypesByName();
    void FindAttachmentRefusesAHiddenFile();
    void FindAttachmentRefusesANoteDirectoryThatIsASymlink();
    void FindAttachmentNeverLogsTheUrlOrAPath();
    void OwnWritesAreNotNews();
    void EditKeepingSizeAndTimeIsNotSeen();
    void BadRequestsAreRefused();
    void CrashAfterEachStep();

    void UndoKeepsAFolderThatHoldsMore();
    void UndoRemovesTheFoldersItMade();
    void CleanupWaitsForEveryWorkStep();
    void FailedUndoCarriesTheTree();
    void DeleteForeverStoppedHalfWayCarriesTheTree();
    void EmptyTrashStoppedHalfWayCarriesTheTree();
    void ForeignDirectoryStaysWithItsFolder();
    void RestoreToATakenPathKeepsTheDraft();
    void TrashOntoATakenNoteCopies();
    void CopyOverTheCapIsRefused();
    void SaveOverAChangeToAReadOnlyText();
    void MovedItemsNameTheirNewPath();
    void MovedListsTheImportedItemsOfANotesDirectory();
    void MergeMovesANotesDirectoryIntoItsCopy();
    void ItemsNameTheirParentAndTrashTime();
    void CreateNoteTakesTheKey();
    void UnreadableFolderIsNotGone();
    void TitlesAndTextNeverReachTheLog();
    void SaveOverANoteGrownPastTheCap();
    void JoinedDirectoryCountsAsAChange();
    void RestoreRemakesTheFolderAndPrunesOnlyEmptyParents();
    void NewIdSkipsAnIdInTheTrash();
    void DeleteNewRemovesTheUntouchedNote();
    void DeleteNewKeepsAnEditedNote();
    void DeleteNewKeepsANoteWithAnAttachment();
    void DeleteNewOnANoteNotUnderNotesIsNotFound();
    void WriteDraftWritesTheHeaderLines();
    void WriteDraftOfTheNotesOwnTextWritesNothing();
    void WriteDraftUnderTrashWrites();
    void DiscardDraftUnderTrashDeletes();
    void OpenDeletesAnEqualDraft();
    void OpenCarriesADifferingDraft();
    void OpenWithAFileAtTheNoteDirectory();
    void OpenWithADirectoryHoldingAnMdFile();
    void TooLargeNoteWithADraftCarriesNoDraft();
    void OpenNoteCarriesModifiedTime();
    void SaveReplyCarriesModified();
    void ReadNoteMatchesAnOpen();
    void ReadNoteNeverMakesTheDirectory();
    void ReadNoteOfAMissingKeyIsNotFound();
    void ReadNoteOverTheCapIsTooLarge();
    void ReadNoteReadsFromTrash();
    void SearchNotesMatchesTheTitle();
    void SearchNotesMatchesTheBody();
    void SearchNotesNeverMatchesTheTrash();
    void SearchNotesEmptyQueryMatchesNothing();
    void SearchNotesSkipsAnImportedFileThatDoesNotOpen();
    void ScanCarriesEditedForAChangeOutside();
    void ScanOmitsEditedForTheAppsOwnSave();
    void MoveCarriesEditedForAChangeOutsideBeforeTheMove();
    void MoveCarriesEditedForAFolderMovedWithAChangedNoteInside();
    void TrashCarriesEditedForAChangeOutsideBeforeTheTrash();
    void MoveOmitsEditedForANoteNotChangedOutside();
};

}  
