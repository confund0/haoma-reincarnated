
#include <QDir>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPointer>
#include <QPushButton>
#include <QRegularExpression>
#include <QTemporaryDir>
#include <QTimer>
#include <QToolButton>

#include "src/app/binaries.h"
#include "src/core/status.h"
#include "src/ui/messenger/reset_tor_dialog.h"
#include "src/ui/messenger/status_tab.h"
#include "test/window_messenger_rig.h"
#include "test/window_rig.h"

namespace window_rig {

class WindowStatusTabTest final : public WindowTest {
    Q_OBJECT

   private slots:
    void ExportWordsPerAnswer();
    void ExportDialogCancelThenOkSendsOne();
    void ExportDroppedAtLockAndKeeperGone();
    void ExportReplaceQuestionClosedAtLock();
    void TakeSystemInfoReadsTheFrame();
    void LockAndResetDropSystemKeepBinaries();
    void BinariesAskedOnceFirstResultKept();
    void HashFilesOfAFakeTree();
    void FilesFollowTheFlags();
    void OpenStatusAsksSystemInfoNoTorInfo();
    void TorReadyAsksSystemInfoOnceWhileTorEmpty();
    void LateSystemInfoAfterALockFillsNothing();
    void KeeperPathResolved();
    void HashOnlyRegularFiles();
    void SelfProbeFreshestThenSmallestId();
    void SectionsAndInfoRows();
    void TorRowsAndTheNoOnionsLine();
    void ResetTorButtonAsksAndIsOffWhileOut();
    void NoOnionAddressInAnyWidget();
    void TickRunsOnlyWhileShown();
};

namespace {

constexpr qint64 kTwoHours = 7200;
constexpr qint64 kNinetySecs = 90;
constexpr int kBootstrapPart = 40;
constexpr int kBootstrapDone = 100;
constexpr int kFullBootstrap = 100;
constexpr int kTiedPeers = 20;
constexpr int kSlots = 3;
constexpr QLatin1StringView kAbcSha256("ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");
constexpr QLatin1StringView kOnionId("abcdefghijklmnopqrstuvwxyz234567abcdefghijklmnopqrstuvwx");

QJsonObject SystemFrame(const QString& started, bool withTor) {
    const QJsonObject process{{QStringLiteral("version"), QStringLiteral("v1.2.3")},
                              {QStringLiteral("started_at"), started}};
    const QJsonObject tor = withTor ? QJsonObject{{QStringLiteral("version"), QStringLiteral("0.4.8.13")},
                                                  {QStringLiteral("started_at"), started}}
                                    : QJsonObject{{QStringLiteral("version"), QString()},
                                                  {QStringLiteral("started_at"), QString()}};
    return {{QStringLiteral("haoma"), process}, {QStringLiteral("haomad"), process}, {QStringLiteral("tor"), tor}};
}

QString StartedAgo(qint64 secs) {
    return QDateTime::fromSecsSinceEpoch(QDateTime::currentSecsSinceEpoch() - secs, QTimeZone::UTC)
        .toString(Qt::ISODate);
}

QJsonObject BinariesArgs(const QString& hash) {
    return {{QStringLiteral("binaries"),
             QJsonArray{QJsonObject{{QStringLiteral("name"), QStringLiteral("haoma")},
                                    {QStringLiteral("sha256"), hash}}}}};
}

void AnswerSystem(NotesWindow& r, const QJsonObject& payload) {
    const QList<QJsonObject> sent = HaomaFrames(r, haoma::wire::kSystemInfo);
    const QJsonObject frame{
        {QStringLiteral("type"), nr::Word(haoma::wire::kSystemInfoResponse)},
        {QStringLiteral("id"), sent.isEmpty() ? QString() : sent.last().value(QStringLiteral("id")).toString()},
        {QStringLiteral("payload"), payload}};
    r.core.dispatcher.OnHaomaFrame(QJsonDocument(frame).toJson(QJsonDocument::Compact));
}

em::StatusTab* OpenStatus(NotesWindow& r) {
    SearchConnected(r);
    r.window.findChild<QToolButton*>(QStringLiteral("messengerStatusLight"))->click();
    QApplication::processEvents();
    return r.window.findChild<em::StatusTab*>();
}

QString Value(const em::StatusTab& tab, const QString& name, int skip = 0) {
    for (QLabel* label : tab.findChildren<QLabel*>(QStringLiteral("statusName"))) {
        if (label->text() != name) {
            continue;
        }
        if (skip-- > 0) {
            continue;
        }
        const auto values = label->parentWidget()->findChildren<QLabel*>(QStringLiteral("statusValue"));
        return values.isEmpty() ? QString() : values.first()->text();
    }
    return QStringLiteral("<no row %1>").arg(name);
}

bool HasText(const em::StatusTab& tab, const QString& text) {
    const auto labels = tab.findChildren<QLabel*>();
    return std::any_of(labels.cbegin(), labels.cend(), [&text](const QLabel* label) { return label->text() == text; });
}

QPushButton* ExportButton(em::StatusTab& tab) {
    tab.Show(2);
    for (QPushButton* each : tab.findChildren<QPushButton*>()) {
        if (each->text() == QStringLiteral("Export")) {
            return each;
        }
    }
    return nullptr;
}

QFileDialog* ExportDialog(NotesWindow& r) {
    for (QFileDialog* each : r.window.findChildren<QFileDialog*>(QStringLiteral("fileSaveAsDialog"))) {
        if (each->isVisible()) {
            return each;
        }
    }
    return nullptr;
}

void RefuseExport(NotesWindow& r, std::string_view code) {
    AnswerKeeper(r, em::keeper::kExportLogs, {{QStringLiteral("ok"), false}, {QStringLiteral("code"), nr::Word(code)}});
}

QString BarWords(NotesWindow& r) {
    return r.window.findChild<QLabel*>(QStringLiteral("messengerStatusWords"))->text();
}

void SendExport(NotesWindow& r, const QString& path) {
    r.core.dispatcher.OnAction(em::Source::Person, em::person_actions::kExportLogs, {{QStringLiteral("path"), path}});
    QApplication::processEvents();
}

QJsonObject ExportArgs(NotesWindow& r) {
    const QJsonObject sent = KeeperLines(r, em::keeper::kExportLogs).last();
    const QJsonObject args = sent.value(QStringLiteral("args")).toObject();
    return args.isEmpty() ? sent : args;
}

}  

void WindowStatusTabTest::ExportWordsPerAnswer() {
    NotesWindow r;
    QVERIFY(OpenAlice(r));
    r.core.dispatcher.OnAction(em::Source::System, em::system_events::kLocalSettingsRead,
                               {{QStringLiteral("state_dir"), QStringLiteral("/s/state")}});
    ClearWindowLines();
    const QtMessageHandler before = qInstallMessageHandler(KeepWindowLine);
    const QString name = QStringLiteral("haoma-logs-20261203-101010.zip");
    SendExport(r, QStringLiteral("/d/") + name);
    SendExport(r, QStringLiteral("/d/second.zip"));
    QCOMPARE(KeeperLines(r, em::keeper::kExportLogs).size(), 1);
    QCOMPARE(ExportArgs(r).value(QStringLiteral("path")).toString(), QStringLiteral("/d/") + name);
    QCOMPARE(ExportArgs(r).value(QStringLiteral("state_dir")).toString(), QStringLiteral("/s/state"));
    AnswerKeeper(r, em::keeper::kExportLogs, {{QStringLiteral("files"), 4}});
    QCOMPARE(BarWords(r), QStringLiteral("export: 4 files → ") + name);
    QVERIFY(r.core.store.status.exportId.isEmpty());
    SendExport(r, QStringLiteral("rel.zip"));
    QCOMPARE(KeeperLines(r, em::keeper::kExportLogs).size(), 1);
    const QList<std::pair<std::string_view, QString>> refusals{
        {em::keeper::kCodeNoLogs, QStringLiteral("export: no log files to zip")},
        {em::keeper::kCodeRedactFailed, QStringLiteral("export failed: the logs could not be cleaned")},
        {em::keeper::kCodeWriteFailed, QStringLiteral("export failed: the zip could not be written")},
        {em::keeper::kCodeBusy, QStringLiteral("export failed: an export is already running")},
        {em::keeper::kCodeBadRequest, QStringLiteral("export failed: that folder is gone")},
        {em::keeper::kCodeErasing, QStringLiteral("export failed: the device is being erased")},
        {em::keeper::kCodeUnknownVerb, QStringLiteral("export failed: the keeper is too old")},
    };
    for (const auto& [code, words] : refusals) {
        SendExport(r, QStringLiteral("/d/x.zip"));
        RefuseExport(r, code);
        QCOMPARE(BarWords(r), words);
        QVERIFY(r.core.store.status.exportId.isEmpty());
    }
    SendExport(r, QStringLiteral("/d/old.zip"));
    const QString oldId = r.core.store.status.exportId;
    RefuseExport(r, em::keeper::kCodeBusy);
    SendExport(r, QStringLiteral("/d/new.zip"));
    const QString newId = r.core.store.status.exportId;
    QVERIFY(!oldId.isEmpty() && !newId.isEmpty() && newId != oldId);
    const quint64 count = r.core.store.status.exportWordsCount;
    const QString words = BarWords(r);
    Keeper(r, {{QStringLiteral("id"), oldId}, {QStringLiteral("ok"), true}, {QStringLiteral("files"), 3}});
    QApplication::processEvents();
    QCOMPARE(r.core.store.status.exportWordsCount, count);
    QCOMPARE(BarWords(r), words);
    QCOMPARE(r.core.store.status.exportId, newId);
    qInstallMessageHandler(before);
    const QStringList lines = WindowLinesNow();
    QVERIFY(!lines.isEmpty());
    QVERIFY(std::none_of(lines.cbegin(), lines.cend(), [&name](const QString& line) { return line.contains(name); }));
    QVERIFY(std::none_of(lines.cbegin(), lines.cend(),
                         [](const QString& line) { return line.contains(QStringLiteral("x.zip")); }));
}

void WindowStatusTabTest::ExportDialogCancelThenOkSendsOne() {
    NotesWindow r;
    QVERIFY(OpenAlice(r));
    r.core.store.settings.vaultFields.insert(QStringLiteral("default_save_dir"), TestDir().path());
    em::StatusTab* tab = OpenStatus(r);
    QVERIFY(tab != nullptr);
    QPushButton* button = ExportButton(*tab);
    QVERIFY(button != nullptr);
    QVERIFY(button->isEnabled());
    button->click();
    QApplication::processEvents();
    QPointer<QFileDialog> dialog = ExportDialog(r);
    QVERIFY(dialog != nullptr);
    QVERIFY(dialog->testOption(QFileDialog::DontUseNativeDialog));
    QCOMPARE(dialog->acceptMode(), QFileDialog::AcceptSave);
    QCOMPARE(dialog->windowModality(), Qt::WindowModal);
    QCOMPARE(QFileInfo(dialog->directory().absolutePath()).canonicalFilePath(),
             QFileInfo(TestDir().path()).canonicalFilePath());
    const QRegularExpression pattern(QStringLiteral("^haoma-logs-\\d{8}-\\d{6}\\.zip$"));
    QVERIFY(pattern.match(QFileInfo(dialog->selectedFiles().value(0)).fileName()).hasMatch());
    dialog->reject();
    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    QVERIFY(dialog.isNull());
    QVERIFY(KeeperLines(r, em::keeper::kExportLogs).isEmpty());

    button->click();
    QApplication::processEvents();
    dialog = ExportDialog(r);
    QVERIFY(dialog != nullptr);
    static_cast<QDialog*>(dialog.data())->accept();
    QApplication::processEvents();
    QCOMPARE(KeeperLines(r, em::keeper::kExportLogs).size(), 1);
    QVERIFY(QDir::isAbsolutePath(ExportArgs(r).value(QStringLiteral("path")).toString()));
    QVERIFY(!button->isEnabled());
    AnswerKeeper(r, em::keeper::kExportLogs, {{QStringLiteral("files"), 2}});
    QApplication::processEvents();
    QVERIFY(button->isEnabled());
    QVERIFY(BarWords(r).startsWith(QStringLiteral("export: 2 files → haoma-logs-")));
    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    r.window.activateWindow();
    QVERIFY(QTest::qWaitForWindowActive(&r.window));
}

void WindowStatusTabTest::ExportReplaceQuestionClosedAtLock() {
    QTemporaryDir folder;
    QVERIFY(folder.isValid());
    NotesWindow r;
    QVERIFY(OpenAlice(r));
    r.core.store.settings.vaultFields.insert(QStringLiteral("default_save_dir"), folder.path());
    em::StatusTab* tab = OpenStatus(r);
    QVERIFY(tab != nullptr);
    ExportButton(*tab)->click();
    QApplication::processEvents();
    QPointer<QFileDialog> dialog = ExportDialog(r);
    QVERIFY(dialog != nullptr);
    QFile target(dialog->selectedFiles().value(0));
    QVERIFY(target.open(QIODevice::WriteOnly));
    target.close();
    static_cast<QDialog*>(dialog.data())->accept();
    QApplication::processEvents();
    const QPointer<QMessageBox> question = r.window.findChild<QMessageBox*>(QStringLiteral("replaceQuestion"));
    QVERIFY(question != nullptr);
    QVERIFY(question->isVisible());
    QCOMPARE(question->windowTitle(), QStringLiteral("Replace the file?"));
    QCOMPARE(question->text(), QStringLiteral("A file with this name already exists. Replace it?"));
    QCOMPARE(question->defaultButton()->objectName(), QStringLiteral("replaceCancel"));
    QVERIFY(KeeperLines(r, em::keeper::kExportLogs).isEmpty());
    Keeper(r, {{QStringLiteral("event"), QStringLiteral("mode_changed")},
               {QStringLiteral("mode"), QStringLiteral("soft-lock")},
               {QStringLiteral("reason"), QStringLiteral("idle")}});
    QVERIFY(question.isNull() || !question->isVisible());
    QApplication::processEvents();
    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    QVERIFY(question.isNull());
    QVERIFY(KeeperLines(r, em::keeper::kExportLogs).isEmpty());
    QVERIFY(r.core.store.status.exportId.isEmpty());
    r.window.activateWindow();
    QVERIFY(QTest::qWaitForWindowActive(&r.window));
}

void WindowStatusTabTest::ExportDroppedAtLockAndKeeperGone() {
    NotesWindow r;
    QVERIFY(OpenAlice(r));
    em::StatusTab* tab = OpenStatus(r);
    QVERIFY(tab != nullptr);
    ExportButton(*tab)->click();
    QApplication::processEvents();
    QPointer<QFileDialog> dialog = ExportDialog(r);
    QVERIFY(dialog != nullptr);
    SendExport(r, QStringLiteral("/d/a.zip"));
    QVERIFY(!r.core.store.status.exportId.isEmpty());
    Keeper(r, {{QStringLiteral("event"), QStringLiteral("mode_changed")},
               {QStringLiteral("mode"), QStringLiteral("soft-lock")},
               {QStringLiteral("reason"), QStringLiteral("idle")}});
    QApplication::processEvents();
    QVERIFY(dialog.isNull() || !dialog->isVisible());
    QCOMPARE(KeeperLines(r, em::keeper::kExportLogs).size(), 1);
    QVERIFY(r.core.store.status.exportId.isEmpty());
    const quint64 count = r.core.store.status.exportWordsCount;
    AnswerKeeper(r, em::keeper::kExportLogs, {{QStringLiteral("files"), 3}});
    RefuseExport(r, em::keeper::kCodeLocked);
    QCOMPARE(r.core.store.status.exportWordsCount, count);
    SendExport(r, QStringLiteral("/d/c.zip"));
    QCOMPARE(KeeperLines(r, em::keeper::kExportLogs).size(), 1);

    NotesWindow gone;
    QVERIFY(OpenAlice(gone));
    SendExport(gone, QStringLiteral("/d/b.zip"));
    QVERIFY(!gone.core.store.status.exportId.isEmpty());
    gone.core.dispatcher.OnAction(em::Source::System, em::system_events::kKeeperGone);
    QVERIFY(gone.core.store.status.exportId.isEmpty());
    AnswerKeeper(gone, em::keeper::kExportLogs, {{QStringLiteral("files"), 3}});
    QCOMPARE(gone.core.store.status.exportWordsCount, 0U);
}

void WindowStatusTabTest::TakeSystemInfoReadsTheFrame() {
    em::Store store;
    const QString started = QStringLiteral("2026-12-03T10:00:00Z");
    QVERIFY(em::status::TakeSystemInfo(store, SystemFrame(started, false)));
    QVERIFY(store.status.systemRead);
    QCOMPARE(store.status.system.haoma.version, QStringLiteral("v1.2.3"));
    QCOMPARE(store.status.system.haomad.startedAt, started);
    QVERIFY(store.status.system.tor.version.isEmpty());
    QVERIFY(!em::status::TakeSystemInfo(store, SystemFrame(started, false)));
    QVERIFY(em::status::TakeSystemInfo(store, SystemFrame(started, true)));
    QCOMPARE(store.status.system.tor.version, QStringLiteral("0.4.8.13"));
}

void WindowStatusTabTest::LockAndResetDropSystemKeepBinaries() {
    em::Store store;
    const auto fill = [&store] {
        QVERIFY(em::status::TakeSystemInfo(store, SystemFrame(QStringLiteral("2026-12-03T10:00:00Z"), true)));
    };
    store.status.binaries = {em::BinaryHash{.name = QStringLiteral("haoma"), .sha256 = QString(kAbcSha256)}};
    fill();
    QVERIFY(!em::status::TakeLock(store, false));
    QVERIFY(store.status.systemRead);
    QVERIFY(em::status::TakeLock(store, true));
    QVERIFY(!store.status.systemRead);
    QCOMPARE(store.status.system, em::SystemInfo{});
    QCOMPARE(store.status.binaries.size(), 1);
    store.status.exportWords = QStringLiteral("export: 2 files → a.zip");
    store.status.exportWordsCount = 1;
    QVERIFY(!em::status::TakeLock(store, false));
    QVERIFY(!store.status.exportWords.isEmpty());
    QVERIFY(em::status::TakeLock(store, true));
    QVERIFY(store.status.exportWords.isEmpty());
    QCOMPARE(store.status.exportWordsCount, 1U);
    fill();
    QVERIFY(em::status::TakeReset(store));
    QVERIFY(!store.status.systemRead);
    QCOMPARE(store.status.system, em::SystemInfo{});
    QCOMPARE(store.status.binaries.size(), 1);
}

void WindowStatusTabTest::BinariesAskedOnceFirstResultKept() {
    em::Store store;
    QVERIFY(em::status::AskBinaries(store));
    QVERIFY(store.status.binariesAsked);
    QVERIFY(!em::status::AskBinaries(store));
    QVERIFY(em::status::TakeBinaries(store, BinariesArgs(QString(kAbcSha256))));
    QVERIFY(!em::status::TakeBinaries(store, BinariesArgs(QStringLiteral("missing"))));
    QCOMPARE(store.status.binaries.size(), 1);
    QCOMPARE(store.status.binaries.first().sha256, QString(kAbcSha256));
}

void WindowStatusTabTest::HashFilesOfAFakeTree() {
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    QFile file(dir.filePath(QStringLiteral("haoma")));
    QVERIFY(file.open(QIODevice::WriteOnly));
    QCOMPARE(file.write("abc"), 3);
    file.close();
    const QJsonObject result = em::binaries::HashFiles(
        {{.name = QStringLiteral("haoma"), .path = file.fileName()},
         {.name = QStringLiteral("haomad"), .path = dir.filePath(QStringLiteral("haomad"))},
         {.name = QStringLiteral("tor"), .path = QString()}});
    const QJsonArray list = result.value(QStringLiteral("binaries")).toArray();
    QCOMPARE(list.size(), 3);
    QCOMPARE(list.at(0).toObject().value(QStringLiteral("name")).toString(), QStringLiteral("haoma"));
    QCOMPARE(list.at(0).toObject().value(QStringLiteral("sha256")).toString(), QString(kAbcSha256));
    QCOMPARE(list.at(1).toObject().value(QStringLiteral("sha256")).toString(), QStringLiteral("missing"));
    QCOMPARE(list.at(2).toObject().value(QStringLiteral("sha256")).toString(), QStringLiteral("missing"));
}

void WindowStatusTabTest::FilesFollowTheFlags() {
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    QFile tor(dir.filePath(QStringLiteral("faketor")));
    QVERIFY(tor.open(QIODevice::WriteOnly));
    tor.close();
    QVERIFY(tor.setPermissions(QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner));
    const QByteArray oldPath = qgetenv("PATH");
    qputenv("PATH", dir.path().toUtf8());
    em::CommandLine line;
    line.torBin = QStringLiteral("faketor");
    const QString keeper = dir.filePath(QStringLiteral("haoma-keeper"));
    const QList<em::binaries::File> files =
        em::binaries::Files(line, {.appFile = QStringLiteral("/x/haoma-notes"), .keeperProgram = keeper});
    qputenv("PATH", oldPath);
    QCOMPARE(files.size(), 5);
    QCOMPARE(files.at(0).name, QStringLiteral("haoma-notes"));
    QCOMPARE(files.at(1).path, keeper);
    QCOMPARE(files.at(2).path, dir.filePath(QStringLiteral("haoma")));
    QCOMPARE(files.at(3).path, dir.filePath(QStringLiteral("haomad")));
    QCOMPARE(files.at(4).path, tor.fileName());
    line.torBin.clear();
    line.systemTor = true;
    const QList<em::binaries::File> system =
        em::binaries::Files(line, {.appFile = QStringLiteral("/x/haoma-notes"), .keeperProgram = keeper});
    QCOMPARE(system.size(), 4);
    QVERIFY(std::none_of(system.cbegin(), system.cend(),
                         [](const em::binaries::File& f) { return f.name == QStringLiteral("tor"); }));
}

void WindowStatusTabTest::KeeperPathResolved() {
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    QDir root(dir.path());
    QVERIFY(root.mkdir(QStringLiteral("real")));
    QVERIFY(root.mkdir(QStringLiteral("link")));
    QFile keeper(dir.filePath(QStringLiteral("real/haoma-keeper")));
    QVERIFY(keeper.open(QIODevice::WriteOnly));
    keeper.close();
    QVERIFY(keeper.setPermissions(QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner));
    QVERIFY(keeper.link(dir.filePath(QStringLiteral("link/haoma-keeper"))));
    const QString realDir = QFileInfo(dir.filePath(QStringLiteral("real"))).canonicalFilePath();
    const em::CommandLine line;
    const QList<em::binaries::File> linked =
        em::binaries::Files(line, {.appFile = QStringLiteral("/x/haoma-notes"),
                                   .keeperProgram = dir.filePath(QStringLiteral("link/haoma-keeper"))});
    QCOMPARE(linked.at(1).path, realDir + QStringLiteral("/haoma-keeper"));
    QCOMPARE(linked.at(2).path, realDir + QStringLiteral("/haoma"));
    const QByteArray oldPath = qgetenv("PATH");
    qputenv("PATH", dir.filePath(QStringLiteral("link")).toUtf8());
    const QList<em::binaries::File> bare =
        em::binaries::Files(line, {.appFile = QStringLiteral("/x/haoma-notes"),
                                   .keeperProgram = QStringLiteral("haoma-keeper")});
    qputenv("PATH", oldPath);
    QCOMPARE(bare.at(1).path, realDir + QStringLiteral("/haoma-keeper"));
    QCOMPARE(bare.at(3).path, realDir + QStringLiteral("/haomad"));
}

void WindowStatusTabTest::HashOnlyRegularFiles() {
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    QFile file(dir.filePath(QStringLiteral("haoma")));
    QVERIFY(file.open(QIODevice::WriteOnly));
    QCOMPARE(file.write("abc"), 3);
    file.close();
    QVERIFY(file.link(dir.filePath(QStringLiteral("haoma-link"))));
    const QJsonObject result = em::binaries::HashFiles(
        {{.name = QStringLiteral("link"), .path = dir.filePath(QStringLiteral("haoma-link"))},
         {.name = QStringLiteral("dir"), .path = dir.path()},
         {.name = QStringLiteral("device"), .path = QStringLiteral("/dev/null")}});
    const QJsonArray list = result.value(QStringLiteral("binaries")).toArray();
    QCOMPARE(list.size(), 3);
    QCOMPARE(list.at(0).toObject().value(QStringLiteral("sha256")).toString(), QString(kAbcSha256));
    QCOMPARE(list.at(1).toObject().value(QStringLiteral("sha256")).toString(), QStringLiteral("missing"));
    QCOMPARE(list.at(2).toObject().value(QStringLiteral("sha256")).toString(), QStringLiteral("missing"));
}

void WindowStatusTabTest::SelfProbeFreshestThenSmallestId() {
    NotesWindow r;
    QVERIFY(OpenAlice(r));
    em::StatusTab* tab = OpenStatus(r);
    QVERIFY(tab != nullptr);
    const qint64 at = QDateTime::currentSecsSinceEpoch() - kNinetySecs;
    QHash<QString, em::ReachState>& selfReach = r.core.store.status.selfReach;
    for (int i = kTiedPeers; i > 0; --i) {
        selfReach.insert(QStringLiteral("peer") + QString::number(kTiedPeers + i), em::ReachState{.ok = true, .at = at});
    }
    tab->Follow();
    QVERIFY(HasText(*tab, QStringLiteral("Tor self-probe (peer21)")));
    selfReach.insert(QStringLiteral("peer39"), em::ReachState{.ok = true, .at = at + 1});
    tab->Follow();
    QVERIFY(HasText(*tab, QStringLiteral("Tor self-probe (peer39)")));
}

void WindowStatusTabTest::OpenStatusAsksSystemInfoNoTorInfo() {
    NotesWindow r;
    QVERIFY(OpenAlice(r));
    SearchConnected(r);
    const qsizetype before = HaomaFrames(r, haoma::wire::kSystemInfo).size();
    QVERIFY(OpenStatus(r) != nullptr);
    QCOMPARE(HaomaFrames(r, haoma::wire::kSystemInfo).size(), before + 1);
    QVERIFY(HaomaFrames(r, haoma::wire::kTorInfo).isEmpty());
    QVERIFY(r.core.store.status.binariesAsked);
    QVERIFY(OpenStatus(r) != nullptr);
    QCOMPARE(HaomaFrames(r, haoma::wire::kSystemInfo).size(), before + 2);
}

void WindowStatusTabTest::TorReadyAsksSystemInfoOnceWhileTorEmpty() {
    NotesWindow r;
    QVERIFY(OpenAlice(r));
    SearchConnected(r);
    const auto asked = [&r] { return HaomaFrames(r, haoma::wire::kSystemInfo).size(); };
    const auto push = [&r](bool ready) {
        PushHaoma(r, haoma::wire::kBackendStatus,
                  {{QStringLiteral("backend_reachable"), true},
                   {QStringLiteral("tor"), QJsonObject{{QStringLiteral("bootstrap"), ready ? kFullBootstrap : kBootstrapPart},
                                                       {QStringLiteral("ready"), ready}}},
                   {QStringLiteral("onion_count"), 0}});
    };
    AnswerSystem(r, SystemFrame(StartedAgo(kTwoHours), false));
    push(false);
    const qsizetype before = asked();
    push(false);
    QCOMPARE(asked(), before);
    push(true);
    QCOMPARE(asked(), before + 1);
    push(true);
    QCOMPARE(asked(), before + 1);
    AnswerSystem(r, SystemFrame(StartedAgo(kTwoHours), true));
    push(false);
    push(true);
    QCOMPARE(asked(), before + 1);
}

void WindowStatusTabTest::LateSystemInfoAfterALockFillsNothing() {
    NotesWindow r;
    QVERIFY(OpenAlice(r));
    SearchConnected(r);
    QVERIFY(OpenStatus(r) != nullptr);
    Keeper(r, {{QStringLiteral("event"), QStringLiteral("mode_changed")},
               {QStringLiteral("mode"), QStringLiteral("hard-lock")},
               {QStringLiteral("reason"), QStringLiteral("person")}});
    QApplication::processEvents();
    AnswerSystem(r, SystemFrame(StartedAgo(kTwoHours), true));
    QVERIFY(!r.core.store.status.systemRead);
    r.core.dispatcher.OnAction(em::Source::System, em::system_events::kHaomaConnectionLost);
    QVERIFY(!r.core.store.status.systemRead);
}

void WindowStatusTabTest::SectionsAndInfoRows() {
    NotesWindow r;
    QVERIFY(OpenAlice(r));
    em::StatusTab* tab = OpenStatus(r);
    QVERIFY(tab != nullptr);
    QStringList items;
    for (QPushButton* item : tab->findChildren<QPushButton*>(QStringLiteral("settingsSectionItem"))) {
        items.append(item->text());
    }
    QCOMPARE(items, (QStringList{QStringLiteral("Info"), QStringLiteral("Tor"), QStringLiteral("Logs")}));
    r.core.store.session.haomaConnected = false;
    tab->Follow();
    QCOMPARE(Value(*tab, QStringLiteral("IPC ↔ haoma")), QStringLiteral("down"));
    QCOMPARE(Value(*tab, QStringLiteral("haoma")), QStringLiteral("(unwired)"));
    QVERIFY(HasText(*tab, QStringLiteral("(computing…)")));
    QCOMPARE(Value(*tab, QStringLiteral("Tor external probe")), QStringLiteral("pending"));
    QCOMPARE(Value(*tab, QStringLiteral("Tor self-probe")), QStringLiteral("pending"));

    em::Store& store = r.core.store;
    store.session.haomaConnected = true;
    store.settings.selfNick.clear();
    store.status.externalReach = em::ReachState{.ok = true, .at = QDateTime::currentSecsSinceEpoch() - kNinetySecs};
    store.status.binaries = {em::BinaryHash{.name = QStringLiteral("haoma"), .sha256 = QString(kAbcSha256)},
                             em::BinaryHash{.name = QStringLiteral("tor"), .sha256 = QStringLiteral("missing")}};
    PushHaoma(r, haoma::wire::kBackendStatus,
              {{QStringLiteral("backend_reachable"), true},
               {QStringLiteral("tor"), QJsonObject{{QStringLiteral("bootstrap"), kBootstrapPart}}},
               {QStringLiteral("onion_count"), 0}});
    AnswerSystem(r,SystemFrame(StartedAgo(kTwoHours), false));
    QVERIFY(store.status.systemRead);
    tab->Follow();
    QCOMPARE(Value(*tab, QStringLiteral("IPC ↔ haoma")), QStringLiteral("ok"));
    QCOMPARE(Value(*tab, QStringLiteral("haomad reachable")), QStringLiteral("ok"));
    QCOMPARE(Value(*tab, QStringLiteral("Tor bootstrap")), QStringLiteral("bootstrapping 40%"));
    QCOMPARE(Value(*tab, QStringLiteral("Tor external probe")), QStringLiteral("ok · 1m ago"));
    QCOMPARE(Value(*tab, QStringLiteral("Self-nick")), QStringLiteral("(unset)"));
    QCOMPARE(Value(*tab, QStringLiteral("haoma-notes")), QCoreApplication::applicationVersion());
    QCOMPARE(Value(*tab, QStringLiteral("haoma")), QStringLiteral("v1.2.3"));
    QCOMPARE(Value(*tab, QStringLiteral("tor")), QStringLiteral("(unwired)"));
    QCOMPARE(Value(*tab, QStringLiteral("haoma"), 1), QStringLiteral("2h"));
    QCOMPARE(Value(*tab, QStringLiteral("tor"), 1), QStringLiteral("(unwired)"));
    QCOMPARE(Value(*tab, QStringLiteral("haoma"), 2), QString(kAbcSha256));
    QCOMPARE(Value(*tab, QStringLiteral("tor"), 3), QStringLiteral("missing"));
    QVERIFY(!HasText(*tab, QStringLiteral("(computing…)")));
    int selectable = 0;
    for (QLabel* label : tab->findChildren<QLabel*>()) {
        selectable += (label->textInteractionFlags() & Qt::TextSelectableByMouse) != 0 ? 1 : 0;
    }
    QCOMPARE(selectable, 2);
}

void WindowStatusTabTest::TorRowsAndTheNoOnionsLine() {
    NotesWindow r;
    QVERIFY(OpenAlice(r));
    em::StatusTab* tab = OpenStatus(r);
    QVERIFY(tab != nullptr);
    tab->Show(1);
    const QString noOnions = QStringLiteral("No onions published yet — pair a peer to mint one.");
    const auto noOnionsShown = [tab, &noOnions] {
        for (QLabel* label : tab->findChildren<QLabel*>()) {
            if (label->text() == noOnions) {
                return label->isVisible();
            }
        }
        return false;
    };
    QVERIFY(HasText(*tab, QStringLiteral("tor: …")));
    QVERIFY(!noOnionsShown());
    PushHaoma(r, haoma::wire::kBackendStatus,
              {{QStringLiteral("backend_reachable"), true},
               {QStringLiteral("tor"), QJsonObject{{QStringLiteral("bootstrap"), kBootstrapPart}}},
               {QStringLiteral("onion_count"), 0}});
    tab->Follow();
    QVERIFY(HasText(*tab, QStringLiteral("tor: bootstrapping 40%")));
    QVERIFY(HasText(*tab, QStringLiteral("Onion slots (0)")));
    QVERIFY(noOnionsShown());
    PushHaoma(r, haoma::wire::kBackendStatus,
              {{QStringLiteral("backend_reachable"), true},
               {QStringLiteral("tor"), QJsonObject{{QStringLiteral("bootstrap"), kBootstrapDone}, {QStringLiteral("ready"), true}}},
               {QStringLiteral("onion_count"), kSlots}});
    AnswerSystem(r,SystemFrame(StartedAgo(kTwoHours), true));
    tab->Follow();
    QVERIFY(HasText(*tab, QStringLiteral("tor: ready (100%)")));
    QVERIFY(HasText(*tab, QStringLiteral("Onion slots (3)")));
    QVERIFY(!noOnionsShown());
    QCOMPARE(Value(*tab, QStringLiteral("tor"), 2), QStringLiteral("0.4.8.13"));
}

void WindowStatusTabTest::ResetTorButtonAsksAndIsOffWhileOut() {
    NotesWindow r;
    QVERIFY(OpenAlice(r));
    em::StatusTab* tab = OpenStatus(r);
    QVERIFY(tab != nullptr);
    tab->Show(1);
    QPushButton* button = nullptr;
    for (QPushButton* each : tab->findChildren<QPushButton*>()) {
        button = each->text() == QStringLiteral("Reset Tor") ? each : button;
    }
    QVERIFY(button != nullptr);
    QVERIFY(button->isEnabled());
    button->click();
    QApplication::processEvents();
    auto* dialog = r.window.findChild<em::ResetTorDialog*>();
    QVERIFY(dialog != nullptr);
    dialog->findChild<QPushButton*>(QStringLiteral("resetTorReset"))->click();
    QApplication::processEvents();
    QCOMPARE(KeeperLines(r, em::keeper::kResetTor).size(), 1);
    QVERIFY(!r.core.store.status.resetId.isEmpty());
    QVERIFY(!button->isEnabled());
    AnswerSystem(r, SystemFrame(StartedAgo(kTwoHours), true));
    QVERIFY(!r.core.store.status.systemRead);
    tab->Follow();
    QVERIFY(!button->isEnabled());
    QVERIFY(!ExportButton(*tab)->isEnabled());
    SendExport(r, QStringLiteral("/d/during-reset.zip"));
    QVERIFY(KeeperLines(r, em::keeper::kExportLogs).isEmpty());
}

void WindowStatusTabTest::NoOnionAddressInAnyWidget() {
    NotesWindow r;
    QVERIFY(OpenAlice(r));
    em::StatusTab* tab = OpenStatus(r);
    QVERIFY(tab != nullptr);
    const QString url = QString(kOnionId) + QStringLiteral(".onion");
    const QJsonArray slotList{QJsonObject{{QStringLiteral("slot"), 1},
                                          {QStringLiteral("service_id"), QString(kOnionId)},
                                          {QStringLiteral("url"), url}}};
    PushHaoma(r, haoma::wire::kBackendStatus,
              {{QStringLiteral("backend_reachable"), true},
               {QStringLiteral("tor"), QJsonObject{{QStringLiteral("ready"), true}, {QStringLiteral("bootstrap"), kBootstrapDone}}},
               {QStringLiteral("onion_count"), 1},
               {QStringLiteral("slots"), slotList}});
    AnswerSystem(r,SystemFrame(StartedAgo(kTwoHours), true));
    r.core.store.status.binaries = {em::BinaryHash{.name = QStringLiteral("haoma"), .sha256 = QString(kAbcSha256)}};
    for (int section = 0; section < 3; ++section) {
        tab->Show(section);
        tab->Follow();
        const QRegularExpression base32(QStringLiteral("[a-z2-7]{56}"));
        for (QLabel* label : tab->findChildren<QLabel*>()) {
            QVERIFY2(!label->text().contains(QStringLiteral(".onion")), qPrintable(label->text()));
            QVERIFY2(!base32.match(label->text()).hasMatch(), qPrintable(label->text()));
        }
        for (QLineEdit* field : tab->findChildren<QLineEdit*>()) {
            QVERIFY2(!field->text().contains(QStringLiteral(".onion")), qPrintable(field->text()));
        }
    }
}

void WindowStatusTabTest::TickRunsOnlyWhileShown() {
    NotesWindow r;
    QVERIFY(OpenAlice(r));
    em::StatusTab* tab = OpenStatus(r);
    QVERIFY(tab != nullptr);
    const auto ticking = [tab] {
        const auto timers = tab->findChildren<QTimer*>(Qt::FindDirectChildrenOnly);
        return std::any_of(timers.cbegin(), timers.cend(), [](const QTimer* t) { return t->isActive(); });
    };
    QVERIFY(QTest::qWaitFor([tab] { return tab->isVisible(); }));
    QVERIFY(ticking());
    tab->hide();
    QVERIFY(!ticking());
    tab->show();
    QVERIFY(ticking());
}

namespace {
const Area kArea{&MakeArea<WindowStatusTabTest>};
}  

}  

#include "window_status_tab_test.moc"
