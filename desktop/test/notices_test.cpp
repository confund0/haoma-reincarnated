
#include <QtTest/QtTest>

#include <QJsonObject>
#include <QList>
#include <QString>

#include "src/core/missing_parts.h"
#include "src/core/notices.h"
#include "src/core/store.h"

namespace {

namespace em = haoma::desktop;
namespace notices = haoma::desktop::notices;
namespace missing_parts = haoma::desktop::missing_parts;

em::StatusPart Ready() {
    em::StatusPart status;
    status.noticeSnoozeRead = true;
    return status;
}

constexpr qint64 kSecondMs = 1000;
constexpr qint64 kDaySec = 86400;
constexpr qint64 kMsPerDay = kDaySec * kSecondMs;
constexpr qint64 kSomeTime = 1'700'000'000;

}  

class NoticesTest : public QObject {
    Q_OBJECT

   private slots:
    void NothingBeforeSnoozeRead();
    void OrderAndSeverities();
    void HiddenWhenSettingsDoNotSayIt();
    void DestroyCountZeroShowsNothing();
    void DestroyAttemptsBodyWords();
    void MissingPartTitleAndBody();
    void LiveHidesSnoozedUntilNow();
    void OutlineSevereWarnOrNone();
    void CadenceStepsLabels();
    void CardTakesTheLowestStep();
    void NextSnoozeUntilIsDaysFromNow();
};

void NoticesTest::NothingBeforeSnoozeRead() {
    em::StatusPart status;
    status.passphraseIsDefault = true;
    status.destroyAttempts = em::DestroyAttempts{.count = 1, .lastAt = 0};
    status.missingParts = {QStringLiteral("gdbus")};
    QVERIFY(notices::All(status).isEmpty());
}

void NoticesTest::OrderAndSeverities() {
    em::StatusPart status = Ready();
    status.passphraseIsDefault = true;
    status.destroyAttempts = em::DestroyAttempts{.count = 2, .lastAt = 0};
    status.missingParts = {QStringLiteral("gdbus"), QStringLiteral("xdg-open")};
    const QList<notices::Notice> all = notices::All(status);
    QCOMPARE(all.size(), 4);
    QCOMPARE(all.at(0).id, notices::kPassphraseIsDefault);
    QCOMPARE(all.at(0).severity, notices::Severity::Severe);
    QCOMPARE(all.at(1).id, notices::kDestroyAttempts);
    QCOMPARE(all.at(1).severity, notices::Severity::Warn);
    QCOMPARE(all.at(2).id, notices::kMissingPartPrefix + QStringLiteral("gdbus"));
    QCOMPARE(all.at(2).severity, notices::Severity::Warn);
    QCOMPARE(all.at(3).id, notices::kMissingPartPrefix + QStringLiteral("xdg-open"));
}

void NoticesTest::HiddenWhenSettingsDoNotSayIt() {
    em::StatusPart status = Ready();
    status.passphraseIsDefault = true;
    status.saysPassphraseIsDefault = false;
    QVERIFY(notices::All(status).isEmpty());
}

void NoticesTest::DestroyCountZeroShowsNothing() {
    em::StatusPart status = Ready();
    status.destroyAttempts = em::DestroyAttempts{.count = 0, .lastAt = kSomeTime};
    QVERIFY(notices::All(status).isEmpty());
}

void NoticesTest::DestroyAttemptsBodyWords() {
    const QString one = notices::DestroyAttemptsBody({.count = 1, .lastAt = 0});
    QVERIFY(one.contains(QStringLiteral("One wrong attempt.")));
    QVERIFY(!one.contains(QStringLiteral("at ")));

    const QString three = notices::DestroyAttemptsBody({.count = 3, .lastAt = 0});
    QVERIFY(three.contains(QStringLiteral("3 wrong attempts.")));

    QVERIFY(!three.contains(QStringLiteral(":")));
    const QString oneWithTime = notices::DestroyAttemptsBody({.count = 1, .lastAt = kSomeTime});
    QVERIFY(oneWithTime.contains(QStringLiteral("It was at")));
    const QString threeWithTime = notices::DestroyAttemptsBody({.count = 3, .lastAt = kSomeTime});
    QVERIFY(threeWithTime.contains(QStringLiteral("The last one was at")));
}

void NoticesTest::MissingPartTitleAndBody() {
    em::StatusPart status = Ready();
    status.missingParts = {QStringLiteral("gdbus")};
    for (const QString& osId : {QStringLiteral("debian"), QStringLiteral("alpine"), QStringLiteral("no-such-os")}) {
        status.osId = osId;
        const QList<notices::Notice> all = notices::All(status);
        QCOMPARE(all.size(), 1);
        const missing_parts::Words words = missing_parts::WordsOf(QStringLiteral("gdbus"), osId);
        QCOMPARE(all.at(0).title, QStringLiteral("%1 missing").arg(words.name));
        QCOMPARE(all.at(0).body, words.without + QLatin1Char(' ') + words.install);
    }
}

void NoticesTest::LiveHidesSnoozedUntilNow() {
    em::StatusPart status = Ready();
    status.destroyAttempts = em::DestroyAttempts{.count = 1, .lastAt = 0};
    status.noticeSnooze.insert(notices::kDestroyAttempts, em::NoticeSnooze{.until = kSecondMs, .step = 0});
    QCOMPARE(notices::Live(status, kSecondMs).size(), 1);
    QVERIFY(notices::Live(status, kSecondMs - 1).isEmpty());
}

void NoticesTest::OutlineSevereWarnOrNone() {
    QVERIFY(!notices::Outline({}).has_value());
    const notices::Notice warn{.id = {}, .severity = notices::Severity::Warn, .title = {}, .body = {}};
    QCOMPARE(notices::Outline({warn}), std::optional(notices::Severity::Warn));
    const notices::Notice severe{.id = {}, .severity = notices::Severity::Severe, .title = {}, .body = {}};
    QCOMPARE(notices::Outline({warn, severe}), std::optional(notices::Severity::Severe));
}

void NoticesTest::CadenceStepsLabels() {
    em::StatusPart status = Ready();
    status.destroyAttempts = em::DestroyAttempts{.count = 1, .lastAt = 0};
    const QList<notices::Notice> live = notices::Live(status, 0);
    QCOMPARE(notices::SnoozeLabel(status, live), QStringLiteral("Snooze 1d"));
    for (const int days : {1, 2, 3, 7, 7}) {
        QCOMPARE(notices::SnoozeLabel(status, live), QStringLiteral("Snooze %1d").arg(days));
        const em::NoticeSnooze next = notices::NextSnooze(status, live, 0);
        status.noticeSnooze.insert(notices::kDestroyAttempts, next);
    }
    QCOMPARE(notices::SnoozeLabel(status, live), QStringLiteral("Snooze 7d"));
}

void NoticesTest::CardTakesTheLowestStep() {
    em::StatusPart status = Ready();
    status.destroyAttempts = em::DestroyAttempts{.count = 1, .lastAt = 0};
    status.missingParts = {QStringLiteral("gdbus")};
    status.noticeSnooze.insert(notices::kDestroyAttempts, em::NoticeSnooze{.until = 0, .step = 2});
    const QList<notices::Notice> live = notices::Live(status, 0);
    QCOMPARE(live.size(), 2);
    QCOMPARE(notices::SnoozeLabel(status, live), QStringLiteral("Snooze 1d"));
}

void NoticesTest::NextSnoozeUntilIsDaysFromNow() {
    em::StatusPart status = Ready();
    status.destroyAttempts = em::DestroyAttempts{.count = 1, .lastAt = 0};
    const QList<notices::Notice> live = notices::Live(status, 500);
    const em::NoticeSnooze next = notices::NextSnooze(status, live, 500);
    QCOMPARE(next.step, 0);
    QCOMPARE(next.until, 500 + kMsPerDay);
}

QTEST_GUILESS_MAIN(NoticesTest)
#include "notices_test.moc"
