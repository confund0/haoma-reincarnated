
#include <QtTest/QtTest>

#include <QDir>
#include <QFile>
#include <QTemporaryDir>

#include "src/app/open_tabs.h"

namespace {

using haoma::desktop::OpenTabs;
using haoma::desktop::OpenTabsRead;

}  

class OpenTabsTest : public QObject {
    Q_OBJECT

   private slots:
    void init();

    void RoundTripKeepsOrderAndActive();
    void UnfitKeysAreLeftOutOthersKept();
    void ControlCharKeyIsNotWritten();
    void Utf8KeyRoundTrips();
    void MissingFileGivesNoKeys();
    void UnreadablePathGivesNoKeys();
    void DeleteRemovesTheFile();
    void DuplicateLineKeptOnce();

   private:
    std::unique_ptr<QTemporaryDir> dir_;
    QString path_;
};

void OpenTabsTest::init() {
    dir_ = std::make_unique<QTemporaryDir>();
    QVERIFY(dir_->isValid());
    path_ = dir_->filePath(QStringLiteral("open-tabs"));
}

void OpenTabsTest::RoundTripKeepsOrderAndActive() {
    const OpenTabs tabs(path_);
    const QStringList keys{QStringLiteral("notes/a.md"), QStringLiteral("notes/b.md"), QStringLiteral("notes/c.md")};
    QVERIFY(tabs.Write(keys, QStringLiteral("notes/b.md")));
    const OpenTabsRead read = tabs.Read();
    QCOMPARE(read.keys, keys);
    QCOMPARE(read.active, QStringLiteral("notes/b.md"));
}

void OpenTabsTest::UnfitKeysAreLeftOutOthersKept() {
    QFile file(path_);
    QVERIFY(file.open(QIODevice::WriteOnly));
    file.write("notes/a.md\n"
               "\n"
               "notes/./x.md\n"
               "notes/../y.md\n"
               "notes/b.md\n");
    file.close();
    const OpenTabsRead read = OpenTabs(path_).Read();
    QCOMPARE(read.keys, (QStringList{QStringLiteral("notes/a.md"), QStringLiteral("notes/b.md")}));
    QVERIFY(read.active.isEmpty());
}

void OpenTabsTest::ControlCharKeyIsNotWritten() {
    const OpenTabs tabs(path_);
    const QString bad = QStringLiteral("notes/a") + QChar(0x0d) + QStringLiteral(".md");
    const QString badLf = QStringLiteral("notes/c") + QChar(0x0a) + QStringLiteral("d.md");
    QVERIFY(tabs.Write({bad, badLf, QStringLiteral("notes/b.md")}, QString()));
    const OpenTabsRead read = tabs.Read();
    QCOMPARE(read.keys, QStringList{QStringLiteral("notes/b.md")});
}

void OpenTabsTest::Utf8KeyRoundTrips() {
    const OpenTabs tabs(path_);
    const QString key = QStringLiteral("notes/été.md");
    QVERIFY(tabs.Write({key}, key));
    const OpenTabsRead read = tabs.Read();
    QCOMPARE(read.keys, QStringList{key});
    QCOMPARE(read.active, key);
}

void OpenTabsTest::MissingFileGivesNoKeys() {
    const OpenTabsRead read = OpenTabs(path_).Read();
    QVERIFY(read.keys.isEmpty());
    QVERIFY(read.active.isEmpty());
}

void OpenTabsTest::UnreadablePathGivesNoKeys() {
    QVERIFY(QDir().mkpath(path_));
    const OpenTabsRead read = OpenTabs(path_).Read();
    QVERIFY(read.keys.isEmpty());
}

void OpenTabsTest::DeleteRemovesTheFile() {
    const OpenTabs tabs(path_);
    QVERIFY(tabs.Write({QStringLiteral("notes/a.md")}, QString()));
    QVERIFY(QFile::exists(path_));
    tabs.Delete();
    QVERIFY(!QFile::exists(path_));
    tabs.Delete();
}

void OpenTabsTest::DuplicateLineKeptOnce() {
    QFile file(path_);
    QVERIFY(file.open(QIODevice::WriteOnly));
    file.write("notes/a.md\n"
               "notes/a.md\n"
               "notes/b.md\n");
    file.close();
    const OpenTabsRead read = OpenTabs(path_).Read();
    QCOMPARE(read.keys, (QStringList{QStringLiteral("notes/a.md"), QStringLiteral("notes/b.md")}));
}

QTEST_GUILESS_MAIN(OpenTabsTest)
#include "open_tabs_test.moc"
