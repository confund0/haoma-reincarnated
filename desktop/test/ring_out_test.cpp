
#include <QtTest/QtTest>

#include <QDBusArgument>
#include <QDBusMessage>
#include <QDBusMetaType>
#include <QDBusVirtualObject>
#include <QStringList>
#include <QVariantMap>

#include <memory>

#include "src/app/ring_out.h"
#include "src/core/ring.h"
#include "test/fake_bus.h"

namespace {

namespace em = haoma::desktop;
namespace ring = haoma::desktop::ring;

constexpr QLatin1StringView kService{"org.freedesktop.Notifications"};
constexpr QLatin1StringView kPath{"/org/freedesktop/Notifications"};
constexpr int kWaitMs = 5000;
constexpr int kReplyMs = 50;

class FakeNotifications : public QDBusVirtualObject {
   public:
    FakeNotifications() = default;
    ~FakeNotifications() override = default;
    FakeNotifications(const FakeNotifications&) = delete;
    FakeNotifications& operator=(const FakeNotifications&) = delete;
    FakeNotifications(FakeNotifications&&) = delete;
    FakeNotifications& operator=(FakeNotifications&&) = delete;

    QList<QVariantList> notifies;
    QList<uint> closed;
    uint last = 0;

    [[nodiscard]] QString introspect(const QString&  ) const override { return {}; }

    bool handleMessage(const QDBusMessage& message, const QDBusConnection& connection) override {
        if (message.interface() != kService) {
            return false;
        }
        if (message.member() == QLatin1StringView("Notify")) {
            if (message.signature() != QLatin1StringView("susssasa{sv}i")) {
                connection.send(message.createErrorReply(QDBusError::InvalidSignature, message.signature()));
                return true;
            }
            notifies.append(message.arguments());
            connection.send(message.createReply(QVariant::fromValue(++last)));
            return true;
        }
        if (message.member() == QLatin1StringView("CloseNotification")) {
            closed.append(message.arguments().value(0).toUInt());
            connection.send(message.createReply());
            return true;
        }
        return false;
    }
};

ring::Plan Alice() {
    return {.callId = QStringLiteral("call-a"),
            .video = false,
            .label = QStringLiteral("Alice <b>&"),
            .buttons = true,
            .declineOnly = false,
            .loop = false};
}

constexpr qsizetype kActionsArg = 5;
constexpr qsizetype kHintsArg = 6;
constexpr uint kOtherBanner = 7;

QStringList Actions(const QVariantList& notify) { return notify.value(kActionsArg).toStringList(); }

QVariantMap Hints(const QVariantList& notify) { return qdbus_cast<QVariantMap>(notify.value(kHintsArg)); }

}  

class RingOutTest : public QObject {
    Q_OBJECT

   private slots:
    void initTestCase();
    void cleanupTestCase();
    void init();
    void cleanup();

    void ShowPostsTheBanner();
    void SamePlanPostsNothing();
    void NameHiddenAndLockedButtons();
    void DeclineOnly();
    void AnswerAsksAndBringsTheWindow();
    void DeclineAndBodyClick();
    void CloseByThePersonIsSilence();
    void CloseAfterAnActionIsNoSilence();
    void StopClosesTheBanner();
    void PlanChangeReplacesTheBanner();
    void LateReplyAfterStopClosesItsBanner();
    void OldBannersActionIsDropped();
    void LateReplyAfterAPlanChangeClosesItsBanner();

   private:
    bool ShowAndWait(const ring::Plan& plan);
    void Signal(const QString& name, const QVariantList& args);

    fake_bus::PrivateBus bus_;
    std::unique_ptr<FakeNotifications> server_;
    std::unique_ptr<em::RingOut> out_;
    QStringList got_;
};

void RingOutTest::initTestCase() {
    QString why;
    QVERIFY2(bus_.Start(why), qPrintable(why));
    qputenv("DBUS_SESSION_BUS_ADDRESS", bus_.Address().toUtf8());
    qputenv("PIPEWIRE_REMOTE", "haoma-ring-test-no-daemon");
    QVERIFY(QDBusConnection::sessionBus().isConnected());
}

void RingOutTest::cleanupTestCase() { bus_.Stop(); }

void RingOutTest::init() {
    server_ = std::make_unique<FakeNotifications>();
    QVERIFY(bus_.Fake().registerVirtualObject(kPath, server_.get()));
    QVERIFY(bus_.Fake().registerService(kService));
    out_ = em::RingOut::Make();
    QVERIFY(out_ != nullptr);
    got_.clear();
    connect(out_.get(), &em::RingOut::AnswerWanted, this, [this](const QString& id) { got_ << "answer " + id; });
    connect(out_.get(), &em::RingOut::DeclineWanted, this, [this](const QString& id) { got_ << "decline " + id; });
    connect(out_.get(), &em::RingOut::SilenceWanted, this, [this](const QString& id) { got_ << "silence " + id; });
    connect(out_.get(), &em::RingOut::WindowWanted, this, [this](const QByteArray& token) {
        got_ << (token.isEmpty() ? QStringLiteral("window") : QStringLiteral("window ") + QString::fromUtf8(token));
    });
}

void RingOutTest::cleanup() {
    out_.reset();
    bus_.Fake().unregisterObject(kPath);
    bus_.Fake().unregisterService(kService);
}

bool RingOutTest::ShowAndWait(const ring::Plan& plan) {
    const qsizetype before = server_->notifies.size();
    out_->Show(plan);
    if (!QTest::qWaitFor([&] { return server_->notifies.size() > before; }, kWaitMs)) {
        return false;
    }
    QTest::qWait(kReplyMs);
    return true;
}

void RingOutTest::Signal(const QString& name, const QVariantList& args) {
    QVERIFY(bus_.Signal(kPath, kService, name, args));
}

void RingOutTest::ShowPostsTheBanner() {
    QVERIFY(ShowAndWait(Alice()));
    QCOMPARE(server_->notifies.size(), 1);
    const QVariantList& notify = server_->notifies.first();
    QCOMPARE(notify.value(0).toString(), QStringLiteral("Notes"));
    QCOMPARE(notify.value(1).toUInt(), 0U);
    QCOMPARE(notify.value(3).toString(), QStringLiteral("Incoming audio call"));
    QCOMPARE(notify.value(4).toString(), QStringLiteral("Alice &lt;b&gt;&amp; is calling"));
    QCOMPARE(Actions(notify), (QStringList{QStringLiteral("default"), QString(), QStringLiteral("decline"),
                                           QStringLiteral("Decline"), QStringLiteral("answer"),
                                           QStringLiteral("Answer")}));
    const QVariantMap hints = Hints(notify);
    QCOMPARE(hints.value(QStringLiteral("urgency")).toUInt(), 2U);
    QCOMPARE(hints.value(QStringLiteral("suppress-sound")).toBool(), true);
    QCOMPARE(notify.value(7).toInt(), 0);
}

void RingOutTest::SamePlanPostsNothing() {
    QVERIFY(ShowAndWait(Alice()));
    out_->Show(Alice());
    QTest::qWait(kReplyMs);
    QCOMPARE(server_->notifies.size(), 1);
    QVERIFY(server_->closed.isEmpty());
}

void RingOutTest::NameHiddenAndLockedButtons() {
    ring::Plan plan = Alice();
    plan.label.clear();
    plan.buttons = false;
    plan.video = true;
    QVERIFY(ShowAndWait(plan));
    const QVariantList& notify = server_->notifies.first();
    QCOMPARE(notify.value(3).toString(), QStringLiteral("Incoming video call"));
    QVERIFY(notify.value(4).toString().isEmpty());
    QCOMPARE(Actions(notify), (QStringList{QStringLiteral("default"), QString()}));
}

void RingOutTest::DeclineOnly() {
    ring::Plan plan = Alice();
    plan.declineOnly = true;
    QVERIFY(ShowAndWait(plan));
    QCOMPARE(Actions(server_->notifies.first()),
             (QStringList{QStringLiteral("default"), QString(), QStringLiteral("decline"), QStringLiteral("Decline")}));
}

void RingOutTest::AnswerAsksAndBringsTheWindow() {
    QVERIFY(ShowAndWait(Alice()));
    Signal(QStringLiteral("ActionInvoked"), {QVariant::fromValue(server_->last + kOtherBanner), QStringLiteral("answer")});
    Signal(QStringLiteral("ActivationToken"),
           {QVariant::fromValue(server_->last + kOtherBanner), QStringLiteral("other-token")});
    Signal(QStringLiteral("ActivationToken"), {QVariant::fromValue(server_->last), QStringLiteral("token-1")});
    Signal(QStringLiteral("ActionInvoked"), {QVariant::fromValue(server_->last), QStringLiteral("answer")});
    QVERIFY(QTest::qWaitFor([&] { return got_.size() >= 2; }, kWaitMs));
    QCOMPARE(got_, (QStringList{QStringLiteral("answer call-a"), QStringLiteral("window token-1")}));
}

void RingOutTest::OldBannersActionIsDropped() {
    ring::Plan locked = Alice();
    locked.buttons = false;
    QVERIFY(ShowAndWait(locked));
    const uint first = server_->last;
    QVERIFY(ShowAndWait(Alice()));
    Signal(QStringLiteral("ActionInvoked"), {QVariant::fromValue(first), QStringLiteral("answer")});
    Signal(QStringLiteral("NotificationClosed"), {QVariant::fromValue(first), QVariant::fromValue(2U)});
    QTest::qWait(kReplyMs);
    QVERIFY(got_.isEmpty());
}

void RingOutTest::DeclineAndBodyClick() {
    QVERIFY(ShowAndWait(Alice()));
    Signal(QStringLiteral("ActionInvoked"), {QVariant::fromValue(server_->last), QStringLiteral("default")});
    Signal(QStringLiteral("ActionInvoked"), {QVariant::fromValue(server_->last), QStringLiteral("decline")});
    QVERIFY(QTest::qWaitFor([&] { return got_.size() >= 2; }, kWaitMs));
    QCOMPARE(got_, (QStringList{QStringLiteral("window"), QStringLiteral("decline call-a")}));
}

void RingOutTest::CloseByThePersonIsSilence() {
    QVERIFY(ShowAndWait(Alice()));
    Signal(QStringLiteral("NotificationClosed"), {QVariant::fromValue(server_->last + kOtherBanner), QVariant::fromValue(2U)});
    Signal(QStringLiteral("NotificationClosed"), {QVariant::fromValue(server_->last), QVariant::fromValue(2U)});
    QVERIFY(QTest::qWaitFor([&] { return !got_.isEmpty(); }, kWaitMs));
    QTest::qWait(kReplyMs);
    QCOMPARE(got_, QStringList{QStringLiteral("silence call-a")});
    out_->Stop();
    QTest::qWait(kReplyMs);
    QVERIFY(server_->closed.isEmpty());
}

void RingOutTest::CloseAfterAnActionIsNoSilence() {
    QVERIFY(ShowAndWait(Alice()));
    Signal(QStringLiteral("ActionInvoked"), {QVariant::fromValue(server_->last), QStringLiteral("default")});
    Signal(QStringLiteral("NotificationClosed"), {QVariant::fromValue(server_->last), QVariant::fromValue(2U)});
    QVERIFY(QTest::qWaitFor([&] { return !got_.isEmpty(); }, kWaitMs));
    QTest::qWait(kReplyMs);
    QCOMPARE(got_, QStringList{QStringLiteral("window")});
}

void RingOutTest::StopClosesTheBanner() {
    QVERIFY(ShowAndWait(Alice()));
    out_->Stop();
    QVERIFY(QTest::qWaitFor([&] { return !server_->closed.isEmpty(); }, kWaitMs));
    QCOMPARE(server_->closed, QList<uint>{server_->last});
    out_->Stop();
    QTest::qWait(kReplyMs);
    QCOMPARE(server_->closed.size(), 1);
}

void RingOutTest::PlanChangeReplacesTheBanner() {
    ring::Plan locked = Alice();
    locked.buttons = false;
    QVERIFY(ShowAndWait(locked));
    const uint first = server_->last;
    QVERIFY(ShowAndWait(Alice()));
    QCOMPARE(server_->notifies.size(), 2);
    QVERIFY(QTest::qWaitFor([&] { return !server_->closed.isEmpty(); }, kWaitMs));
    QCOMPARE(server_->closed, QList<uint>{first});
    QCOMPARE(Actions(server_->notifies.last()).size(), 6);
}

void RingOutTest::LateReplyAfterStopClosesItsBanner() {
    out_->Show(Alice());
    out_->Stop();
    QVERIFY(QTest::qWaitFor([&] { return !server_->closed.isEmpty(); }, kWaitMs));
    QCOMPARE(server_->closed, QList<uint>{server_->last});
}

void RingOutTest::LateReplyAfterAPlanChangeClosesItsBanner() {
    ring::Plan locked = Alice();
    locked.buttons = false;
    const uint first = server_->last + 1;
    out_->Show(locked);
    out_->Show(Alice());
    QVERIFY(QTest::qWaitFor([&] { return server_->notifies.size() == 2 && !server_->closed.isEmpty(); }, kWaitMs));
    QTest::qWait(kReplyMs);
    QCOMPARE(server_->closed, QList<uint>{first});
    Signal(QStringLiteral("ActionInvoked"), {QVariant::fromValue(first + 1), QStringLiteral("decline")});
    QVERIFY(QTest::qWaitFor([&] { return !got_.isEmpty(); }, kWaitMs));
    QCOMPARE(got_, QStringList{QStringLiteral("decline call-a")});
}

QTEST_GUILESS_MAIN(RingOutTest)
#include "ring_out_test.moc"
