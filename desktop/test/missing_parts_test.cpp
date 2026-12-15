
#include <QtTest/QtTest>

#include <QFile>
#include <QJsonArray>
#include <QTemporaryDir>

#include "src/app/missing_parts.h"
#include "src/core/missing_parts.h"
#include "src/core/status.h"
#include "src/core/store.h"

namespace {

namespace parts = haoma::desktop::missing_parts;
using haoma::desktop::Store;

constexpr QFile::Permissions kRunnable = QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner;

bool Put(const QTemporaryDir& dir, const QString& name, bool runnable) {
    QFile file(dir.filePath(name));
    if (!file.open(QIODevice::WriteOnly)) {
        return false;
    }
    file.close();
    return file.setPermissions(runnable ? kRunnable : QFile::ReadOwner | QFile::WriteOwner);
}

QStringList Parts(const QJsonObject& body) {
    QStringList out;
    for (const QJsonValue& value : body.value(QStringLiteral("parts")).toArray()) {
        out.append(value.toString());
    }
    return out;
}

QJsonObject Event(const QStringList& parts, const QString& os) {
    return {{QStringLiteral("parts"), QJsonArray::fromStringList(parts)}, {QStringLiteral("os"), os}};
}

}  

class MissingPartsTest final : public QObject {
    Q_OBJECT

   private slots:
    void ToolsMissingFromAFakePath();
    void EmojiFontInTheList();
    void OsIdFromTheIdLine();
    void DefaultMetadataIsTheSessionManager();
    void BodyInTheNoticesOrder();
    void TakeReplacesTheLastResult();
    void WordsPerDistribution();
};

void MissingPartsTest::ToolsMissingFromAFakePath() {
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    QVERIFY(Put(dir, QStringLiteral("notify-send"), true));
    QVERIFY(Put(dir, QStringLiteral("xdg-open"), true));
    QVERIFY(Put(dir, QStringLiteral("gdbus"), false));
    QCOMPARE(parts::MissingTools({dir.path()}), QStringList{QStringLiteral("gdbus")});
    QTemporaryDir empty;
    QVERIFY(empty.isValid());
    QCOMPARE(parts::MissingTools({empty.path()}),
             (QStringList{QStringLiteral("notify-send"), QStringLiteral("gdbus"), QStringLiteral("xdg-open")}));
}

void MissingPartsTest::EmojiFontInTheList() {
    QVERIFY(parts::HasEmojiFont({QStringLiteral("DejaVu Sans"), QStringLiteral("Noto Color Emoji")}));
    QVERIFY(parts::HasEmojiFont({QStringLiteral("noto color emoji")}));
    QVERIFY(!parts::HasEmojiFont({QStringLiteral("DejaVu Sans"), QStringLiteral("Noto Emoji")}));
    QVERIFY(!parts::HasEmojiFont({}));
}

void MissingPartsTest::OsIdFromTheIdLine() {
    QCOMPARE(parts::OsId("NAME=\"Alpine Linux\"\nID=alpine\nVERSION_ID=3.23.0\n"), QStringLiteral("alpine"));
    QCOMPARE(parts::OsId("PRETTY_NAME=\"Debian GNU/Linux 13 (trixie)\"\nID=\"debian\"\n"), QStringLiteral("debian"));
    QCOMPARE(parts::OsId("ID='arch'"), QStringLiteral("arch"));
    QCOMPARE(parts::OsId("ID_LIKE=debian\nNAME=Mint\n"), QString());
    QCOMPARE(parts::OsId(""), QString());
}

void MissingPartsTest::DefaultMetadataIsTheSessionManager() {
    QVERIFY(parts::IsDefaultMetadata(parts::kMetadataType, "default"));
    QVERIFY(!parts::IsDefaultMetadata(parts::kMetadataType, "settings"));
    QVERIFY(!parts::IsDefaultMetadata(parts::kMetadataType, ""));
    QVERIFY(!parts::IsDefaultMetadata("PipeWire:Interface:Node", "default"));
}

void MissingPartsTest::BodyInTheNoticesOrder() {
    QCOMPARE(parts::Body({}), Event({}, QString()));
    const parts::Found none{.pipewire = false,
                            .sessionManager = false,
                            .notificationServer = false,
                            .missingTools = {QStringLiteral("xdg-open"), QStringLiteral("notify-send"),
                                             QStringLiteral("gdbus")},
                            .emojiFont = false,
                            .osId = QStringLiteral("debian")};
    QCOMPARE(Parts(parts::Body(none)),
             (QStringList{QStringLiteral("pipewire"), QStringLiteral("notify-send"), QStringLiteral("gdbus"),
                          QStringLiteral("xdg-open"), QStringLiteral("notification_server"),
                          QStringLiteral("emoji_font")}));
    QCOMPARE(parts::Body(none).value(QStringLiteral("os")).toString(), QStringLiteral("debian"));
    const parts::Found noManager{.pipewire = true,
                                 .sessionManager = false,
                                 .notificationServer = true,
                                 .missingTools = {},
                                 .emojiFont = true,
                                 .osId = QStringLiteral("alpine")};
    QCOMPARE(parts::Body(noManager), Event({QStringLiteral("session_manager")}, QStringLiteral("alpine")));
}

void MissingPartsTest::TakeReplacesTheLastResult() {
    Store store;
    const QJsonObject first = Event({QStringLiteral("pipewire"), QStringLiteral("emoji_font")}, QStringLiteral("alpine"));
    QVERIFY(haoma::desktop::status::TakeMissingParts(store, first));
    QCOMPARE(store.status.missingParts, (QStringList{QStringLiteral("pipewire"), QStringLiteral("emoji_font")}));
    QCOMPARE(store.status.osId, QStringLiteral("alpine"));
    QVERIFY(!haoma::desktop::status::TakeMissingParts(store, first));
    QVERIFY(haoma::desktop::status::TakeMissingParts(store, Event({}, QStringLiteral("alpine"))));
    QVERIFY(store.status.missingParts.isEmpty());
}

void MissingPartsTest::WordsPerDistribution() {
    const parts::Words debian = parts::WordsOf(parts::kNotifySend, parts::kOsDebian);
    QCOMPARE(debian.name, QStringLiteral("notify-send"));
    QCOMPARE(debian.without, QStringLiteral("No banners for new messages."));
    QCOMPARE(debian.install, QStringLiteral("Install: libnotify-bin"));
    QCOMPARE(parts::WordsOf(parts::kNotifySend, parts::kOsAlpine).install, QStringLiteral("Install: libnotify"));
    QCOMPARE(parts::WordsOf(parts::kGdbus, parts::kOsDebian).install, QStringLiteral("Install: libglib2.0-bin"));
    QCOMPARE(parts::WordsOf(parts::kEmojiFont, parts::kOsAlpine).install, QStringLiteral("Install: font-noto-emoji"));
    QCOMPARE(parts::WordsOf(parts::kEmojiFont, parts::kOsDebian).install,
             QStringLiteral("Install: fonts-noto-color-emoji"));
    QCOMPARE(parts::WordsOf(parts::kSessionManager, parts::kOsDebian).install, QStringLiteral("Install: wireplumber"));
    QCOMPARE(parts::WordsOf(parts::kPipeWire, QStringLiteral("arch")).install, QStringLiteral("Install: PipeWire"));
    QCOMPARE(parts::WordsOf(parts::kEmojiFont, QString()).install, QStringLiteral("Install: Noto Color Emoji"));
    QCOMPARE(parts::WordsOf(parts::kNotificationServer, parts::kOsDebian).install,
             QStringLiteral("Install a notification service for your desktop."));
    const parts::Words unknown = parts::WordsOf(QStringLiteral("warp_drive"), parts::kOsDebian);
    QCOMPARE(unknown.name, QStringLiteral("warp_drive"));
    QVERIFY(unknown.install.isEmpty());
}

QTEST_GUILESS_MAIN(MissingPartsTest)

#include "missing_parts_test.moc"
