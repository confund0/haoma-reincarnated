
#include <QtTest/QtTest>

#include <QDBusConnection>
#include <QDBusConnectionInterface>
#include <QGuiApplication>
#include <QLoggingCategory>
#include <QStringList>

#include <algorithm>
#include <array>
#include <chrono>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "src/app/system_events.h"
#include "src/core/events_map.h"
#include "test/fake_bus.h"

using fake_bus::FakeLogind;
using fake_bus::kLogind;
using fake_bus::kLogindPath;
using fake_bus::kManager;
using fake_bus::kOurSession;
using fake_bus::LetGo;
using haoma::desktop::SystemEvents;
namespace system_events = haoma::desktop::system_events;
using std::chrono::milliseconds;
using std::chrono::nanoseconds;
using std::chrono::seconds;

namespace {

constexpr int kWait = 5000;
constexpr int kCapWait = 12000;
constexpr int kBeforeCap = 1000;
constexpr int kSettle = 500;
constexpr int kValgrindSettle = 2000;
constexpr int kPokeEvery = 100;

constexpr QLatin1StringView kOtherSession{"/org/freedesktop/login1/session/c2"};
constexpr QLatin1StringView kUpower{"org.freedesktop.UPower"};
constexpr QLatin1StringView kFreedesktopSaver{"org.freedesktop.ScreenSaver"};
constexpr QLatin1StringView kGnomeSaver{"org.gnome.ScreenSaver"};
constexpr auto kServices = std::to_array<QLatin1StringView>({kLogind, kUpower, kFreedesktopSaver, kGnomeSaver});
constexpr QLatin1StringView kSaverPath{"/org/freedesktop/ScreenSaver"};
constexpr int kLogindRetries = 5;
constexpr int kPastRetry = 1500;
constexpr int kRetriesWait = 10000;

QStringList& InfoLines() {
    static QStringList lines;
    return lines;
}

QtMessageHandler& ForwardedHandler() {
    static QtMessageHandler handler = nullptr;
    return handler;
}

void KeepInfo(QtMsgType type, const QMessageLogContext& context, const QString& message) {
    if (type == QtInfoMsg && QLatin1StringView(context.category) == QLatin1StringView("haoma.system")) {
        InfoLines().append(message);
    }
    if (ForwardedHandler() != nullptr) {
        ForwardedHandler()(type, context, message);
    }
}

struct InfoCapture {
    InfoCapture() : previous(Begin()) {}
    InfoCapture(const InfoCapture&) = delete;
    InfoCapture& operator=(const InfoCapture&) = delete;
    InfoCapture(InfoCapture&&) = delete;
    InfoCapture& operator=(InfoCapture&&) = delete;
    ~InfoCapture() {
        qInstallMessageHandler(previous);
        QLoggingCategory::setFilterRules(QString());
    }

    static QtMessageHandler Begin() {
        InfoLines().clear();
        QLoggingCategory::setFilterRules(QStringLiteral("haoma.system.info=true"));
        ForwardedHandler() = qInstallMessageHandler(KeepInfo);
        return ForwardedHandler();
    }

    QtMessageHandler previous = nullptr;
};

}  

class SystemEventsTest : public QObject {
    Q_OBJECT

   private slots:
    void initTestCase();
    void cleanupTestCase();
    void init();
    void cleanup();

    void SleepGivesSuspendThenResume();
    void ShutdownGivesSessionEnding();
    void OurSessionsLockOnly();
    void BothScreensavers_data();
    void BothScreensavers();
    void LidClosedOnly();
    void InhibitorTakenAtStart();
    void InhibitorHeldUntilSleepReady();
    void InhibitorLetGoAfterTheCap();
    void SleepReadyFromInsideTheEvent();
    void SleepReadyWithNoSleepKeepsIt();
    void InhibitorAskedAgainWhileLogindIsBusy();
    void NoLogindKeepsTheScreensaver();
    void KeepAwakeHoldsTheIdleFd();
    void KeepAwakeHoldsAScreensaverCookie();
    void KeepAwakeWithNoScreensaverHoldsLogindOnly();
    void KeepAwakeLateRepliesAreLetGo();
    void KeepAwakeOnOffOnHoldsOneEach();
    void KeepAwakeAskedAgainWhileLogindIsBusy();
    void KeepAwakeRetryAfterTheOffAsksNothing();
    void KeepAwakeRetriesUsedUp();
    void KeepAwakePlainRefusalNotAskedAgain();
    void KeepAwakeScreensaverRefusalIsNo();
    void ClockSteps_data();
    void ClockSteps();
    void JumpUnderASecondIsNoSleep();

   private:
    void Start();
    void Signal(const QString& path, const QString& interface, const QString& name, const QVariantList& args = {});
    bool Poke(const QString& path, const QString& interface, const QString& name, const QVariantList& args,
              std::string_view event);
    bool WaitForEvents(int count);
    [[nodiscard]] int Count(std::string_view event) const;
    [[nodiscard]] QList<std::size_t> IdleAsks() const;
    [[nodiscard]] int IdleOpen() const;

    fake_bus::PrivateBus bus_;
    std::unique_ptr<FakeLogind> logind_;
    std::unique_ptr<fake_bus::FakeSaver> saver_;
    std::unique_ptr<SystemEvents> events_;
    std::vector<std::string> got_;
    bool readyInside_ = false;
};

void SystemEventsTest::initTestCase() {
    QString why;
    QVERIFY2(bus_.Start(why), qPrintable(why));
    qputenv("DBUS_SYSTEM_BUS_ADDRESS", bus_.Address().toUtf8());
    qputenv("DBUS_SESSION_BUS_ADDRESS", bus_.Address().toUtf8());
    QVERIFY(QDBusConnection::systemBus().isConnected());
    QVERIFY(QDBusConnection::systemBus().connectionCapabilities() & QDBusConnection::UnixFileDescriptorPassing);
}

void SystemEventsTest::cleanupTestCase() { bus_.Stop(); }

void SystemEventsTest::init() {
    logind_ = std::make_unique<FakeLogind>();
    QVERIFY(bus_.Fake().registerVirtualObject(kLogindPath, logind_.get()));
    saver_ = std::make_unique<fake_bus::FakeSaver>();
    QVERIFY(bus_.Fake().registerVirtualObject(kSaverPath, saver_.get()));
    for (const QLatin1StringView name : kServices) {
        QVERIFY(bus_.Fake().registerService(name));
    }
    got_.clear();
    readyInside_ = false;
}

void SystemEventsTest::cleanup() {
    events_.reset();
    bus_.Fake().unregisterObject(kLogindPath);
    bus_.Fake().unregisterObject(kSaverPath);
    for (const QLatin1StringView name : kServices) {
        bus_.Fake().unregisterService(name);
    }
    logind_.reset();
    saver_.reset();
}

QList<std::size_t> SystemEventsTest::IdleAsks() const {
    QList<std::size_t> found;
    for (qsizetype i = 0; i < logind_->inhibits.size(); ++i) {
        const QVariantList& args = logind_->inhibits.at(i);
        if (args.value(0).toString() == QLatin1StringView("idle") &&
            args.value(3).toString() == QLatin1StringView("block")) {
            found.append(static_cast<std::size_t>(i));
        }
    }
    return found;
}

int SystemEventsTest::IdleOpen() const {
    const QList<std::size_t> asks = IdleAsks();
    return static_cast<int>(std::ranges::count_if(asks, [this](std::size_t n) { return !LetGo(*logind_, n); }));
}

void SystemEventsTest::Start() {
    events_ = SystemEvents::Start(*qGuiApp, [this](std::string_view event) {
        got_.emplace_back(event);
        if (readyInside_ && event == system_events::kSuspend) {
            events_->SleepReady();
        }
    });
    QVERIFY(QTest::qWaitFor([this] { return !logind_->inhibits.isEmpty(); }, kWait));
    QTest::qWait(qEnvironmentVariableIsEmpty("HAOMA_UNDER_VALGRIND") ? kSettle : kValgrindSettle);
}

void SystemEventsTest::Signal(const QString& path, const QString& interface, const QString& name,
                              const QVariantList& args) {
    QVERIFY(bus_.Signal(path, interface, name, args));
}

bool SystemEventsTest::Poke(const QString& path, const QString& interface, const QString& name,
                            const QVariantList& args, std::string_view event) {
    for (int waited = 0; waited < kWait; waited += kPokeEvery) {
        Signal(path, interface, name, args);
        if (QTest::qWaitFor([this, event] { return Count(event) > 0; }, kPokeEvery)) {
            return true;
        }
    }
    return false;
}

bool SystemEventsTest::WaitForEvents(int count) {
    return QTest::qWaitFor([this, count] { return std::ssize(got_) >= count; }, kWait);
}

int SystemEventsTest::Count(std::string_view event) const {
    return static_cast<int>(std::count(got_.begin(), got_.end(), event));
}

void SystemEventsTest::SleepGivesSuspendThenResume() {
    Start();
    Signal(kLogindPath, kManager, QStringLiteral("PrepareForSleep"), {true});
    Signal(kLogindPath, kManager, QStringLiteral("PrepareForSleep"), {false});
    QVERIFY(WaitForEvents(2));
    QCOMPARE(got_, (std::vector<std::string>{"suspend", "resume"}));
}

void SystemEventsTest::ShutdownGivesSessionEnding() {
    Start();
    Signal(kLogindPath, kManager, QStringLiteral("PrepareForShutdown"), {false});
    Signal(kLogindPath, kManager, QStringLiteral("PrepareForShutdown"), {true});
    QVERIFY(WaitForEvents(1));
    QTest::qWait(kSettle);
    QCOMPARE(got_, (std::vector<std::string>{"session_ending"}));
}

void SystemEventsTest::OurSessionsLockOnly() {
    Start();
    const QString session = QStringLiteral("org.freedesktop.login1.Session");
    QVERIFY(Poke(kOurSession, session, QStringLiteral("Lock"), {}, system_events::kScreenLock));
    const int seen = Count(system_events::kScreenLock);
    Signal(kOtherSession, session, QStringLiteral("Lock"));
    Signal(kOurSession, session, QStringLiteral("Lock"));
    QVERIFY(WaitForEvents(seen + 1));
    QTest::qWait(kSettle);
    QCOMPARE(Count(system_events::kScreenLock), seen + 1);
    QCOMPARE(std::ssize(got_), seen + 1);
}

void SystemEventsTest::BothScreensavers_data() {
    QTest::addColumn<QString>("service");
    QTest::addColumn<QString>("path");
    QTest::newRow("freedesktop") << QString(kFreedesktopSaver) << QStringLiteral("/org/freedesktop/ScreenSaver");
    QTest::newRow("gnome") << QString(kGnomeSaver) << QStringLiteral("/org/gnome/ScreenSaver");
}

void SystemEventsTest::BothScreensavers() {
    QFETCH(QString, service);
    QFETCH(QString, path);
    Start();
    QVERIFY(Poke(path, service, QStringLiteral("ActiveChanged"), {true}, system_events::kScreensaver));
    const int seen = Count(system_events::kScreensaver);
    Signal(path, service, QStringLiteral("ActiveChanged"), {false});
    Signal(QStringLiteral("/ScreenSaver"), service, QStringLiteral("ActiveChanged"), {true});
    Signal(path, service, QStringLiteral("ActiveChanged"), {true});
    QVERIFY(WaitForEvents(seen + 1));
    QTest::qWait(kSettle);
    QCOMPARE(std::ssize(got_), seen + 1);
}

void SystemEventsTest::LidClosedOnly() {
    Start();
    const QString path = QStringLiteral("/org/freedesktop/UPower");
    const QString properties = QStringLiteral("org.freedesktop.DBus.Properties");
    const QString changed = QStringLiteral("PropertiesChanged");
    Signal(path, properties, changed, {kUpower, QVariantMap{{QStringLiteral("LidIsClosed"), false}}, QStringList{}});
    Signal(path, properties, changed, {kUpower, QVariantMap{{QStringLiteral("OnBattery"), true}}, QStringList{}});
    Signal(path, properties, changed,
           {QStringLiteral("org.freedesktop.UPower.Device"), QVariantMap{{QStringLiteral("LidIsClosed"), true}},
            QStringList{}});
    Signal(path, properties, changed, {kUpower, QVariantMap{{QStringLiteral("LidIsClosed"), true}}, QStringList{}});
    QVERIFY(WaitForEvents(1));
    QTest::qWait(kSettle);
    QCOMPARE(got_, (std::vector<std::string>{"lid_closed"}));
}

void SystemEventsTest::InhibitorTakenAtStart() {
    Start();
    QCOMPARE(logind_->inhibits.size(), 1);
    const QVariantList args = logind_->inhibits.first();
    QCOMPARE(args.size(), 4);
    QCOMPARE(args.at(0).toString(), QStringLiteral("sleep"));
    QCOMPARE(args.at(1).toString(), QStringLiteral("Notes"));
    QCOMPARE(args.at(3).toString(), QStringLiteral("delay"));
    QVERIFY(!LetGo(*logind_, 0));
}

void SystemEventsTest::InhibitorHeldUntilSleepReady() {
    Start();
    Signal(kLogindPath, kManager, QStringLiteral("PrepareForSleep"), {true});
    QVERIFY(WaitForEvents(1));
    QTest::qWait(kSettle);
    QVERIFY(!LetGo(*logind_, 0));
    events_->SleepReady();
    QVERIFY(QTest::qWaitFor([this] { return LetGo(*logind_, 0); }, kBeforeCap));
    Signal(kLogindPath, kManager, QStringLiteral("PrepareForSleep"), {false});
    QVERIFY(QTest::qWaitFor([this] { return logind_->inhibits.size() == 2; }, kWait));
    QCOMPARE(got_, (std::vector<std::string>{"suspend", "resume"}));
}

void SystemEventsTest::InhibitorLetGoAfterTheCap() {
    Start();
    Signal(kLogindPath, kManager, QStringLiteral("PrepareForSleep"), {true});
    QVERIFY(WaitForEvents(1));
    QTest::qWait(kSettle);
    QVERIFY(!LetGo(*logind_, 0));
    QVERIFY(QTest::qWaitFor([this] { return LetGo(*logind_, 0); }, kCapWait));
}

void SystemEventsTest::SleepReadyFromInsideTheEvent() {
    readyInside_ = true;
    Start();
    Signal(kLogindPath, kManager, QStringLiteral("PrepareForSleep"), {true});
    QVERIFY(WaitForEvents(1));
    QVERIFY(QTest::qWaitFor([this] { return LetGo(*logind_, 0); }, kBeforeCap));
}

void SystemEventsTest::SleepReadyWithNoSleepKeepsIt() {
    Start();
    events_->SleepReady();
    QTest::qWait(kSettle);
    QVERIFY(!LetGo(*logind_, 0));
}

void SystemEventsTest::InhibitorAskedAgainWhileLogindIsBusy() {
    Start();
    Signal(kLogindPath, kManager, QStringLiteral("PrepareForSleep"), {true});
    QVERIFY(WaitForEvents(1));
    events_->SleepReady();
    QVERIFY(QTest::qWaitFor([this] { return LetGo(*logind_, 0); }, kBeforeCap));
    logind_->busy = 2;
    Signal(kLogindPath, kManager, QStringLiteral("PrepareForSleep"), {false});
    QVERIFY(QTest::qWaitFor([this] { return logind_->inhibits.size() == 2; }, kWait));
    QCOMPARE(logind_->refused, 2);
    QTest::qWait(kSettle);
    QVERIFY(!LetGo(*logind_, 1));
}

void SystemEventsTest::NoLogindKeepsTheScreensaver() {
    bus_.Fake().unregisterService(kLogind);
    events_ = SystemEvents::Start(*qGuiApp, [this](std::string_view event) { got_.emplace_back(event); });
    QVERIFY(Poke(QStringLiteral("/org/freedesktop/ScreenSaver"), kFreedesktopSaver, QStringLiteral("ActiveChanged"),
                 {true}, system_events::kScreensaver));
    QVERIFY(logind_->inhibits.isEmpty());
}

void SystemEventsTest::KeepAwakeHoldsTheIdleFd() {
    Start();
    QVERIFY(IdleAsks().isEmpty());
    events_->KeepAwake(true);
    QVERIFY(QTest::qWaitFor([this] { return IdleAsks().size() == 1; }, kWait));
    const QVariantList args = logind_->inhibits.at(static_cast<qsizetype>(IdleAsks().first()));
    QCOMPARE(args.at(1).toString(), QStringLiteral("Notes"));
    QTest::qWait(kSettle);
    QCOMPARE(IdleOpen(), 1);
    QVERIFY(!LetGo(*logind_, 0));
    events_->KeepAwake(false);
    QVERIFY(QTest::qWaitFor([this] { return IdleOpen() == 0; }, kBeforeCap));
    QVERIFY(!LetGo(*logind_, 0));
}

void SystemEventsTest::KeepAwakeHoldsAScreensaverCookie() {
    Start();
    events_->KeepAwake(true);
    QVERIFY(QTest::qWaitFor([this] { return saver_->inhibited.size() == 1; }, kWait));
    QTest::qWait(kSettle);
    QVERIFY(saver_->uninhibited.isEmpty());
    events_->KeepAwake(false);
    QVERIFY(QTest::qWaitFor([this] { return saver_->uninhibited.size() == 1; }, kWait));
    QCOMPARE(saver_->uninhibited.first(), saver_->inhibited.first());
}

void SystemEventsTest::KeepAwakeWithNoScreensaverHoldsLogindOnly() {
    QVERIFY(bus_.Fake().unregisterService(kFreedesktopSaver));
    const InfoCapture capture;
    Start();
    events_->KeepAwake(true);
    QVERIFY(QTest::qWaitFor([] { return InfoLines().contains(QStringLiteral("screensaver hold none")); }, kWait));
    QVERIFY(QTest::qWaitFor([] { return InfoLines().contains(QStringLiteral("logind idle hold yes")); }, kWait));
    QVERIFY(!InfoLines().contains(QStringLiteral("screensaver hold no")));
    QVERIFY(saver_->inhibited.isEmpty());
    QCOMPARE(IdleOpen(), 1);
}

void SystemEventsTest::KeepAwakeLateRepliesAreLetGo() {
    Start();
    saver_->delay = true;
    logind_->delay = true;
    events_->KeepAwake(true);
    QVERIFY(QTest::qWaitFor([this] { return saver_->waiting.size() == 1 && logind_->waiting.size() == 1; }, kWait));
    events_->KeepAwake(false);
    saver_->Release();
    logind_->Release();
    QVERIFY(QTest::qWaitFor([this] { return saver_->uninhibited.size() == 1; }, kWait));
    QCOMPARE(saver_->uninhibited.first(), saver_->inhibited.first());
    QCOMPARE(IdleAsks().size(), 1);
    QVERIFY(QTest::qWaitFor([this] { return IdleOpen() == 0; }, kBeforeCap));
}

void SystemEventsTest::KeepAwakeRetryAfterTheOffAsksNothing() {
    Start();
    logind_->busy = 1;
    events_->KeepAwake(true);
    QVERIFY(QTest::qWaitFor([this] { return logind_->refused == 1; }, kWait));
    events_->KeepAwake(false);
    QTest::qWait(kPastRetry);
    QVERIFY(IdleAsks().isEmpty());
}

void SystemEventsTest::KeepAwakeRetriesUsedUp() {
    const InfoCapture capture;
    Start();
    logind_->busy = kLogindRetries + 1;
    events_->KeepAwake(true);
    QVERIFY(QTest::qWaitFor([this] { return logind_->refused == kLogindRetries + 1; }, kRetriesWait));
    QTest::qWait(kPastRetry);
    QCOMPARE(logind_->refused, kLogindRetries + 1);
    QVERIFY(IdleAsks().isEmpty());
    QCOMPARE(InfoLines().count(QStringLiteral("logind idle hold no")), 1);
}

void SystemEventsTest::KeepAwakePlainRefusalNotAskedAgain() {
    const InfoCapture capture;
    Start();
    logind_->deny = 1;
    events_->KeepAwake(true);
    QVERIFY(QTest::qWaitFor([] { return InfoLines().contains(QStringLiteral("logind idle hold no")); }, kWait));
    QTest::qWait(kPastRetry);
    QCOMPARE(logind_->refused, 1);
    QVERIFY(IdleAsks().isEmpty());
}

void SystemEventsTest::KeepAwakeScreensaverRefusalIsNo() {
    const InfoCapture capture;
    Start();
    saver_->refuse = true;
    events_->KeepAwake(true);
    QVERIFY(QTest::qWaitFor([] { return InfoLines().contains(QStringLiteral("screensaver hold no")); }, kWait));
    QVERIFY(!InfoLines().contains(QStringLiteral("screensaver hold none")));
    QVERIFY(saver_->inhibited.isEmpty());
}

void SystemEventsTest::KeepAwakeOnOffOnHoldsOneEach() {
    Start();
    saver_->delay = true;
    events_->KeepAwake(true);
    events_->KeepAwake(false);
    events_->KeepAwake(true);
    QVERIFY(QTest::qWaitFor([this] { return !saver_->waiting.isEmpty(); }, kWait));
    QTest::qWait(kSettle);
    saver_->Release();
    QTest::qWait(kSettle);
    saver_->Release();
    QTest::qWait(kSettle);
    QCOMPARE(saver_->Held().size(), 1);
    QCOMPARE(IdleAsks().size(), 1);
    QCOMPARE(saver_->inhibited.size(), 1);
    QCOMPARE(IdleOpen(), 1);
    events_->KeepAwake(false);
    QVERIFY(QTest::qWaitFor([this] { return saver_->Held().isEmpty() && IdleOpen() == 0; }, kWait));
}

void SystemEventsTest::KeepAwakeAskedAgainWhileLogindIsBusy() {
    Start();
    logind_->busy = 1;
    events_->KeepAwake(true);
    QVERIFY(QTest::qWaitFor([this] { return IdleAsks().size() == 1; }, kWait));
    QCOMPARE(logind_->refused, 1);
    QTest::qWait(kSettle);
    QCOMPARE(IdleOpen(), 1);
}

void SystemEventsTest::ClockSteps_data() {
    QTest::addColumn<QString>("steps");
    QTest::addColumn<int>("suspends");
    QTest::newRow("sleep, no source") << QStringLiteral("J") << 1;
    QTest::newRow("every sleep, no source") << QStringLiteral("J.JJ") << 3;
    QTest::newRow("sleep after a source's suspend") << QStringLiteral("S..J") << 0;
    QTest::newRow("a jump uses the suspend up") << QStringLiteral("SJJ") << 1;
    QTest::newRow("a jump uses it up, ticks between") << QStringLiteral("SJ..J") << 1;
    QTest::newRow("covered to the last tick") << QStringLiteral("S....J") << 0;
    QTest::newRow("the count ends") << QStringLiteral("S.....J") << 1;
    QTest::newRow("a new suspend starts it again") << QStringLiteral("S....S....J") << 0;
}

void SystemEventsTest::ClockSteps() {
    QFETCH(QString, steps);
    QFETCH(int, suspends);
    constexpr seconds kSleptAtStart{100};
    constexpr seconds kOneSleep{60};
    std::optional<int> ticks;
    nanoseconds slept = kSleptAtStart;
    int sent = 0;
    for (const QChar step : steps) {
        if (step == QLatin1Char('S')) {
            ticks = 0;
            continue;
        }
        const nanoseconds before = slept;
        slept += step == QLatin1Char('J') ? nanoseconds(kOneSleep) : nanoseconds(milliseconds(1));
        const SystemEvents::ClockStep next = SystemEvents::StepClock(ticks, before, slept);
        ticks = next.ticks;
        sent += next.suspend ? 1 : 0;
    }
    QCOMPARE(sent, suspends);
}

void SystemEventsTest::JumpUnderASecondIsNoSleep() {
    const nanoseconds before = seconds(100);
    QVERIFY(!SystemEvents::StepClock(std::nullopt, before, before + milliseconds(999)).suspend);
    QVERIFY(SystemEvents::StepClock(std::nullopt, before, before + seconds(1)).suspend);
}

QTEST_MAIN(SystemEventsTest)
#include "system_events_test.moc"
