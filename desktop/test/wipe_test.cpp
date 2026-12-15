
#include <QtTest/QtTest>

#include <QJsonDocument>
#include <QJsonObject>
#include <QList>
#include <QLoggingCategory>

#include <string_view>

#include "src/core/dispatcher.h"
#include "src/core/events_map.h"
#include "src/core/panic_consent.h"
#include "src/core/secret_text.h"
#include "src/core/store.h"
#include "src/core/wipe.h"

namespace {

namespace em = haoma::desktop;
namespace wire = haoma::wire;
namespace keeper = haoma::desktop::keeper;
namespace person = haoma::desktop::person_actions;
namespace system_events = haoma::desktop::system_events;
namespace wipe = haoma::desktop::wipe;
namespace panic_consent = haoma::desktop::panic_consent;
using em::Source;
using em::WipeStep;

QString Word(std::string_view text) { return QString::fromUtf8(text.data(), static_cast<qsizetype>(text.size())); }

QByteArray Json(const QJsonObject& object) { return QJsonDocument(object).toJson(QJsonDocument::Compact); }

constexpr const char* kPin = "861357";

class FakeOutbox : public em::Outbox {
   public:
    void ToHaoma(const QByteArray& frame) override { haoma.append(QJsonDocument::fromJson(frame).object()); }
    void ToKeeper(const QByteArray& line) override { keeper.append(QJsonDocument::fromJson(line).object()); }
    void ToDisk(const QJsonObject&  ) override {}

    QList<QJsonObject> haoma;
    QList<QJsonObject> keeper;
};

QStringList& CapturedLog() {
    static QStringList lines;
    return lines;
}

void CaptureMessage(QtMsgType  , const QMessageLogContext&  , const QString& message) {
    CapturedLog().append(message);
}

struct LogCapture {
    LogCapture() : previous(Start()) {}
    LogCapture(const LogCapture&) = delete;
    LogCapture& operator=(const LogCapture&) = delete;
    LogCapture(LogCapture&&) = delete;
    LogCapture& operator=(LogCapture&&) = delete;
    ~LogCapture() {
        qInstallMessageHandler(previous);
        QLoggingCategory::setFilterRules(QString());
    }
    static QtMessageHandler Start() {
        CapturedLog().clear();
        QLoggingCategory::setFilterRules(QStringLiteral("haoma.*.debug=true"));
        return qInstallMessageHandler(CaptureMessage);
    }
    QtMessageHandler previous = nullptr;
};

struct Rig {
    Rig() {
        dispatcher.SetListener([this](em::PartSet parts, em::ViewSet  ) { heard.append(parts); });
    }

    void Frame(std::string_view type, const QString& id, const QJsonObject& payload) {
        QJsonObject frame{{QStringLiteral("type"), Word(type)}, {QStringLiteral("payload"), payload}};
        if (!id.isEmpty()) {
            frame.insert(QStringLiteral("id"), id);
        }
        dispatcher.OnHaomaFrame(Json(frame));
    }
    void Keeper(const QJsonObject& line) { dispatcher.OnKeeperLine(Json(line)); }
    void KeeperOk(const QString& id, const QJsonObject& fields) {
        QJsonObject line = fields;
        line.insert(QStringLiteral("id"), id);
        line.insert(QStringLiteral("ok"), true);
        Keeper(line);
    }
    void KeeperRefused(const QString& id, std::string_view code) {
        Keeper({{QStringLiteral("id"), id}, {QStringLiteral("ok"), false}, {QStringLiteral("code"), Word(code)}});
    }
    void Mode(std::string_view mode, const QString& reason = QStringLiteral("idle")) {
        Keeper({{QStringLiteral("event"), Word(keeper::kModeChanged)},
                {QStringLiteral("mode"), Word(mode)},
                {QStringLiteral("reason"), reason}});
    }
    void System(std::string_view event, const QJsonObject& args = {}) {
        dispatcher.OnAction(Source::System, event, args);
    }

    void Messenger() {
        store.lock.started = true;
        store.lock.mode = Word(keeper::kModeUnlocked);
        store.lock.screen = em::screens::Screen::Messenger;
        System(system_events::kHaomaConnectionMade);
        Frame(wire::kWelcome, LastHaomaId(wire::kHello), {{QStringLiteral("protocol_version"), wire::kProtocolVersion}});
        outbox.haoma.clear();
        outbox.keeper.clear();
    }

    QString Press(const QString& word, const char* pin = kPin) {
        dispatcher.OnAction(Source::Person, person::kWipe, {{QStringLiteral("word"), word}});
        if (store.wipe.step != WipeStep::PinWanted) {
            return {};
        }
        em::SecretText secret(em::SecretText::kPinBytes);
        if (!secret.Append(QString::fromUtf8(pin))) {
            return {};
        }
        return dispatcher.RequestWipePin(secret);
    }
    void PressToOut() {
        const QString id = Press(QStringLiteral("ERASE"));
        KeeperOk(id, {{QStringLiteral("match"), true}});
    }

    [[nodiscard]] QList<QJsonObject> Frames(std::string_view type) const {
        QList<QJsonObject> found;
        for (const QJsonObject& frame : outbox.haoma) {
            if (frame.value(QStringLiteral("type")).toString() == Word(type)) {
                found.append(frame);
            }
        }
        return found;
    }
    [[nodiscard]] QList<QJsonObject> Lines(std::string_view verb) const {
        QList<QJsonObject> found;
        for (const QJsonObject& line : outbox.keeper) {
            if (line.value(QStringLiteral("verb")).toString() == Word(verb)) {
                found.append(line);
            }
        }
        return found;
    }
    [[nodiscard]] QString LastHaomaId(std::string_view type) const {
        const QList<QJsonObject> frames = Frames(type);
        return frames.isEmpty() ? QString() : frames.last().value(QStringLiteral("id")).toString();
    }
    [[nodiscard]] QString Note() const { return store.wipe.note; }

    QString ConsentPress(const char* pin = kPin) {
        dispatcher.OnAction(Source::Person, person::kTurnOnSelfDestruct, {});
        if (store.panicConsent.step != em::ConsentStep::PinWanted) {
            return {};
        }
        em::SecretText secret(em::SecretText::kPinBytes);
        if (!secret.Append(QString::fromUtf8(pin))) {
            return {};
        }
        return dispatcher.RequestPanicConsentPin(secret);
    }
    void PanicActionRead() {
        store.settings.vaultFieldsRead = true;
        store.settings.vaultFields = {{QStringLiteral("panic_action"), QStringLiteral("hard-lock")}};
    }
    [[nodiscard]] QString DraftPanic() const {
        return store.drafts.settings.fields.value(QStringLiteral("panic_action")).toString();
    }

    em::Store store;
    FakeOutbox outbox;
    em::Dispatcher dispatcher{&store, &outbox};
    QList<em::PartSet> heard;
};

QJsonObject Erased() {
    return {{QStringLiteral("event"), Word(keeper::kErased)},
            {QStringLiteral("first_run"), true},
            {QStringLiteral("vault_exists"), false},
            {QStringLiteral("mode"), Word(keeper::kModeHardLock)},
            {QStringLiteral("arm_keys"), QString()},
            {QStringLiteral("system_tor"), false},
            {QStringLiteral("complete"), true},
            {QStringLiteral("self_destruct"), false}};
}

}  

class WipeTest : public QObject {
    Q_OBJECT

   private slots:
    void WordFirstAndNothingWithoutIt();
    void NoKeeperOrNoDaemonRefuses();
    void PinThroughTheKeeperThenWipeDevice();
    void WrongOrUncheckablePinErasesNothing();
    void EveryAnswerOfWipeDevice();
    void LocksAndTheRun();
    void AnUnlockTheCheckCausedOpensNothing();
    void DestroyOnceThenErased();
    void RefusedEraseForgetsTheDestroy();
    void OnlySelfDestructClearsTheLog();
    void SelfDestructOnlyThroughTheConsent();
    void ConsentEndsAtALockAndOnCancel();
    void NoPinInTheLog();
    void Sentences();
};

void WipeTest::WordFirstAndNothingWithoutIt() {
    Rig r;
    r.Messenger();
    for (const QString& word : {QStringLiteral("erase"), QStringLiteral("ERASED"), QString()}) {
        QVERIFY(r.Press(word).isEmpty());
        QCOMPARE(r.Note(), Word(wipe::kWrongWord));
        QCOMPARE(r.store.wipe.step, WipeStep::None);
    }
    em::SecretText pin(em::SecretText::kPinBytes);
    QVERIFY(pin.Append(QString::fromUtf8(kPin)));
    QVERIFY(r.dispatcher.RequestWipePin(pin).isEmpty());
    QVERIFY(r.outbox.keeper.isEmpty());
    QVERIFY(r.outbox.haoma.isEmpty());
    QVERIFY(!r.Press(QStringLiteral("  ERASE ")).isEmpty());
    QCOMPARE(r.store.wipe.step, WipeStep::PinOut);
    QVERIFY(r.Note().isEmpty());
    QVERIFY(r.Press(QStringLiteral("ERASE")).isEmpty());
    QCOMPARE(r.Lines(keeper::kCheckPin).size(), 1);
}

void WipeTest::NoKeeperOrNoDaemonRefuses() {
    {
        Rig r;
        r.Messenger();
        r.System(system_events::kHaomaConnectionLost);
        QVERIFY(r.Press(QStringLiteral("ERASE")).isEmpty());
        QCOMPARE(r.Note(), Word(wipe::kNoDaemon));
        QVERIFY(r.outbox.keeper.isEmpty());
    }
    Rig r;
    r.Messenger();
    r.System(system_events::kKeeperGone);
    QVERIFY(r.Press(QStringLiteral("ERASE")).isEmpty());
    QCOMPARE(r.Note(), Word(wipe::kNoUnlockCheck));
    QVERIFY(r.outbox.keeper.isEmpty());
}

void WipeTest::PinThroughTheKeeperThenWipeDevice() {
    Rig r;
    r.Messenger();
    const em::LockPart lock = r.store.lock;
    const QString id = r.Press(QStringLiteral("ERASE"));
    const QList<QJsonObject> checks = r.Lines(keeper::kCheckPin);
    QCOMPARE(checks.size(), 1);
    QCOMPARE(checks.first().value(QStringLiteral("args")).toObject().value(QStringLiteral("pin")).toString(),
             QString::fromUtf8(kPin));
    QCOMPARE(r.store.wipe.pinCheckId, id);
    QVERIFY(r.heard.last().Has(em::Part::Erase));
    r.KeeperOk(id, {{QStringLiteral("match"), true}});
    QCOMPARE(r.store.lock, lock);
    QCOMPARE(r.Frames(wire::kWipeDevice).size(), 1);
    QCOMPARE(r.store.wipe.step, WipeStep::Out);
    QCOMPARE(r.Note(), Word(wipe::kAsking));
    QVERIFY(wipe::TimerWanted(r.store));
    r.Frame(wire::kDeviceWiping, r.LastHaomaId(wire::kWipeDevice), {{QStringLiteral("started"), true}});
    QCOMPARE(r.store.wipe.step, WipeStep::Started);
    QCOMPARE(r.Note(), Word(wipe::kStarted));
    QVERIFY(wipe::Busy(r.store.wipe));
    QVERIFY(!wipe::TimerWanted(r.store));
    QCOMPARE(r.Frames(wire::kWipeDevice).size(), 1);
}

void WipeTest::WrongOrUncheckablePinErasesNothing() {
    Rig r;
    r.Messenger();
    const em::LockPart lock = r.store.lock;
    QString id = r.Press(QStringLiteral("ERASE"));
    r.KeeperOk(id, {{QStringLiteral("match"), false}});
    QCOMPARE(r.Note(), Word(wipe::kWrongPin));
    QCOMPARE(r.store.wipe.step, WipeStep::None);
    QVERIFY(r.Frames(wire::kWipeDevice).isEmpty());
    QCOMPARE(r.store.lock, lock);
    id = r.Press(QStringLiteral("ERASE"));
    r.KeeperRefused(id, keeper::kCodeVaultFailed);
    QCOMPARE(r.Note(), Word(wipe::kNoUnlockCheck));
    QVERIFY(r.Frames(wire::kWipeDevice).isEmpty());
    QCOMPARE(r.store.lock, lock);
    r.KeeperOk(id, {{QStringLiteral("match"), true}});
    QVERIFY(r.Frames(wire::kWipeDevice).isEmpty());
}

void WipeTest::EveryAnswerOfWipeDevice() {
    const auto out = [](Rig& r) {
        r.Messenger();
        r.PressToOut();
        return r.store.wipe.step == WipeStep::Out ? r.LastHaomaId(wire::kWipeDevice) : QString();
    };
    {
        Rig r;
        const QString id = out(r);
        QVERIFY(!id.isEmpty());
        r.Frame(wire::kDeviceWiping, id, {{QStringLiteral("started"), false}});
        QCOMPARE(r.Note(), Word(wipe::kRefused));
        QVERIFY(!wipe::Busy(r.store.wipe));
    }
    {
        Rig r;
        const QString id = out(r);
        r.Frame(wire::kError, id, {{QStringLiteral("code"), QStringLiteral("precondition_failed")}});
        QCOMPARE(r.Note(), Word(wipe::kRefused));
    }
    {
        Rig r;
        const QString id = out(r);
        r.Frame(wire::kError, id, {{QStringLiteral("code"), QStringLiteral("no_answer")}});
        QCOMPARE(r.Note(), Word(wipe::kNoAnswer));
    }
    {
        Rig r;
        out(r);
        r.System(system_events::kHaomaConnectionLost);
        QCOMPARE(r.Note(), Word(wipe::kNoAnswer));
    }
    {
        Rig r;
        out(r);
        const qint64 sent = r.store.wipe.ask.sentAt;
        r.System(system_events::kLinkTimer, {{QStringLiteral("now"), sent + wipe::kAskTimeoutMs - 1}});
        QCOMPARE(r.store.wipe.step, WipeStep::Out);
        r.System(system_events::kLinkTimer, {{QStringLiteral("now"), sent + wipe::kAskTimeoutMs}});
        QCOMPARE(r.Note(), Word(wipe::kNoAnswer));
        r.Frame(wire::kDeviceWiping, r.LastHaomaId(wire::kWipeDevice), {{QStringLiteral("started"), true}});
        QCOMPARE(r.Note(), Word(wipe::kNoAnswer));
    }
    {
        Rig r;
        out(r);
        r.Frame(wire::kDeviceWiping, QStringLiteral("h-999"), {{QStringLiteral("started"), true}});
        QCOMPARE(r.store.wipe.step, WipeStep::Out);
    }
}

void WipeTest::LocksAndTheRun() {
    {
        Rig r;
        r.Messenger();
        const QString id = r.Press(QStringLiteral("ERASE"));
        r.Mode(keeper::kModeSoftLock);
        QCOMPARE(r.store.wipe, em::WipePart{});
        r.KeeperOk(id, {{QStringLiteral("match"), true}});
        QVERIFY(r.Frames(wire::kWipeDevice).isEmpty());
    }
    {
        Rig r;
        r.Messenger();
        r.PressToOut();
        r.Mode(keeper::kModeSoftLock);
        QCOMPARE(r.store.wipe.step, WipeStep::Out);
        r.Mode(keeper::kModeSafeLock);
        QCOMPARE(r.store.wipe, em::WipePart{});
    }
}

void WipeTest::AnUnlockTheCheckCausedOpensNothing() {
    Rig r;
    r.Messenger();
    const QString id = r.Press(QStringLiteral("ERASE"));
    r.Mode(keeper::kModeSoftLock);
    QVERIFY(r.store.lock.screen != em::screens::Screen::Messenger);
    r.Mode(keeper::kModeUnlocked, QStringLiteral("person"));
    QVERIFY(r.store.lock.screen != em::screens::Screen::Messenger);
    r.KeeperOk(id, {{QStringLiteral("match"), true}});
    QVERIFY(r.store.lock.screen != em::screens::Screen::Messenger);
    QVERIFY(r.Frames(wire::kWipeDevice).isEmpty());
}

void WipeTest::DestroyOnceThenErased() {
    Rig r;
    r.Messenger();
    r.dispatcher.OnAction(Source::Person, person::kCopy, {{QStringLiteral("text"), QStringLiteral("fingerprint")}});
    const std::uint64_t clears = r.store.clipboard.clears;
    r.store.settings.vaultFields = {{QStringLiteral("idle_action"), QStringLiteral("soft-lock")}};
    r.store.settings.pinSet = true;
    r.store.settings.theme = QStringLiteral("gruvbox-dark");
    r.PressToOut();
    r.Frame(wire::kDeviceWiping, r.LastHaomaId(wire::kWipeDevice), {{QStringLiteral("started"), true}});
    const QJsonObject push{{QStringLiteral("reason"), QStringLiteral("the operator asked")},
                           {QStringLiteral("erase_id"), QStringLiteral("0123456789abcdef")}};
    r.Frame(wire::kDestroyDevice, {}, push);
    QVERIFY(r.store.session.beingDestroyed);
    QCOMPARE(r.store.session.destroySentence, QStringLiteral("This device is being erased: the operator asked"));
    QCOMPARE(r.Lines(keeper::kErase).size(), 1);
    QVERIFY(r.store.clipboard.clears > clears);
    QVERIFY(r.heard.last().Has(em::Part::Erase));
    r.Frame(wire::kDestroyDevice, {}, push);
    QCOMPARE(r.Lines(keeper::kErase).size(), 1);
    r.KeeperOk(r.Lines(keeper::kErase).last().value(QStringLiteral("id")).toString(),
               {{QStringLiteral("mode"), Word(keeper::kModeHardLock)}});
    r.Mode(keeper::kModeHardLock, QStringLiteral("erase"));

    r.Keeper(Erased());
    QVERIFY(!r.store.session.beingDestroyed);
    QVERIFY(r.store.session.destroySentence.isEmpty());
    QCOMPARE(r.store.wipe, em::WipePart{});
    QVERIFY(r.store.lock.firstRun);
    QVERIFY(!r.store.lock.vaultExists);
    QVERIFY(r.store.settings.vaultFields.isEmpty());
    QVERIFY(!r.store.settings.pinSet);
    QCOMPARE(r.store.settings.theme, QStringLiteral("gruvbox-dark"));
    r.Frame(wire::kDestroyDevice, {}, {});
    QCOMPARE(r.store.session.destroySentence,
             QStringLiteral("This device is being erased: ") + Word(wipe::kDestroyReasonUnstated));
    QCOMPARE(r.Lines(keeper::kErase).size(), 2);
}

void WipeTest::OnlySelfDestructClearsTheLog() {
    Rig r;
    r.Messenger();
    r.Keeper(Erased());
    QCOMPARE(r.store.session.selfDestructs, std::uint64_t{0});
    QJsonObject destruct = Erased();
    destruct.insert(QStringLiteral("self_destruct"), true);
    r.Keeper(destruct);
    QCOMPARE(r.store.session.selfDestructs, std::uint64_t{1});
    QVERIFY(r.heard.last().Has(em::Part::Session));
    r.Keeper(destruct);
    QCOMPARE(r.store.session.selfDestructs, std::uint64_t{2});
}

void WipeTest::SelfDestructOnlyThroughTheConsent() {
    Rig r;
    r.Messenger();
    r.PanicActionRead();
    const em::LockPart lock = r.store.lock;
    const auto edit = [&r](const QString& value) {
        r.dispatcher.OnAction(Source::Person, person::kEditSetting,
                              {{QStringLiteral("key"), QStringLiteral("panic_action")}, {QStringLiteral("value"), value}});
    };
    edit(QStringLiteral("self-destruct"));
    QVERIFY(r.DraftPanic().isEmpty());
    edit(QStringLiteral("safe-lock"));
    QCOMPARE(r.DraftPanic(), QStringLiteral("safe-lock"));

    r.dispatcher.OnAction(Source::Person, person::kOpenPanicConsent, {});
    QCOMPARE(r.store.panicConsent.step, em::ConsentStep::Open);
    QCOMPARE(r.DraftPanic(), QStringLiteral("safe-lock"));
    QString id = r.ConsentPress();
    QCOMPARE(r.store.panicConsent.step, em::ConsentStep::PinOut);
    const QList<QJsonObject> checks = r.Lines(keeper::kCheckPin);
    QCOMPARE(checks.size(), 1);
    QCOMPARE(checks.first().value(QStringLiteral("args")).toObject().value(QStringLiteral("pin")).toString(),
             QString::fromUtf8(kPin));
    r.KeeperOk(id, {{QStringLiteral("match"), false}});
    QCOMPARE(r.store.panicConsent.step, em::ConsentStep::Open);
    QCOMPARE(r.store.panicConsent.note, QString::fromUtf8(panic_consent::kWrongPin));
    QCOMPARE(r.DraftPanic(), QStringLiteral("safe-lock"));
    id = r.ConsentPress();
    r.KeeperRefused(id, keeper::kCodeVaultFailed);
    QCOMPARE(r.store.panicConsent.note, QString::fromUtf8(panic_consent::kNoUnlockCheck));
    id = r.ConsentPress();
    r.KeeperOk(id, {{QStringLiteral("match"), true}});
    QCOMPARE(r.store.panicConsent.step, em::ConsentStep::Closed);
    QCOMPARE(r.store.panicConsent.given, std::uint64_t{1});
    QCOMPARE(r.DraftPanic(), QStringLiteral("self-destruct"));
    QVERIFY(r.heard.last().Has(em::Part::Drafts));
    QCOMPARE(r.store.lock, lock);
    r.store.settings.vaultFields.insert(QStringLiteral("panic_action"), QStringLiteral("self-destruct"));
    edit(QStringLiteral("hard-lock"));
    edit(QStringLiteral("self-destruct"));
    QVERIFY(r.DraftPanic().isEmpty());
}

void WipeTest::ConsentEndsAtALockAndOnCancel() {
    Rig r;
    r.Messenger();
    r.PanicActionRead();
    r.dispatcher.OnAction(Source::Person, person::kOpenPanicConsent, {});
    const QString id = r.ConsentPress();
    QVERIFY(!id.isEmpty());
    r.Mode(keeper::kModeSoftLock);
    QCOMPARE(r.store.panicConsent.step, em::ConsentStep::Closed);
    r.KeeperOk(id, {{QStringLiteral("match"), true}});
    QVERIFY(r.DraftPanic().isEmpty());
    QCOMPARE(r.store.panicConsent.given, std::uint64_t{0});

    r.Messenger();
    r.dispatcher.OnAction(Source::Person, person::kOpenPanicConsent, {});
    QCOMPARE(r.store.panicConsent.step, em::ConsentStep::Open);
    r.store.settings.vaultFieldsRead = false;
    r.KeeperOk(r.ConsentPress(), {{QStringLiteral("match"), true}});
    QCOMPARE(r.store.panicConsent.step, em::ConsentStep::Open);
    QCOMPARE(r.store.panicConsent.note, QString::fromUtf8(panic_consent::kDraftBusy));
    QCOMPARE(r.store.panicConsent.given, std::uint64_t{0});
    QVERIFY(r.DraftPanic().isEmpty());
    r.dispatcher.OnAction(Source::Person, person::kCancelPanicConsent, {});
    QCOMPARE(r.store.panicConsent.step, em::ConsentStep::Closed);
    QVERIFY(r.ConsentPress().isEmpty());
    QVERIFY(r.DraftPanic().isEmpty());
}

void WipeTest::RefusedEraseForgetsTheDestroy() {
    Rig r;
    r.Messenger();
    r.Frame(wire::kDestroyDevice, {}, {{QStringLiteral("reason"), QStringLiteral("the operator asked")}});
    QCOMPARE(r.Lines(keeper::kErase).size(), 1);
    r.KeeperRefused(r.Lines(keeper::kErase).last().value(QStringLiteral("id")).toString(), keeper::kCodeNotErasing);
    QVERIFY(!r.store.session.beingDestroyed);
    QVERIFY(r.store.session.destroySentence.isEmpty());
    r.Frame(wire::kDestroyDevice, {}, {});
    QVERIFY(r.store.session.beingDestroyed);
    QCOMPARE(r.Lines(keeper::kErase).size(), 2);
}

void WipeTest::NoPinInTheLog() {
    const LogCapture capture;
    Rig r;
    r.Messenger();
    r.PressToOut();
    r.Frame(wire::kDeviceWiping, r.LastHaomaId(wire::kWipeDevice), {{QStringLiteral("started"), true}});
    QVERIFY(!CapturedLog().isEmpty());
    for (const QString& line : CapturedLog()) {
        QVERIFY2(!line.contains(QString::fromUtf8(kPin)), qPrintable(line));
    }
}

void WipeTest::Sentences() {
    QCOMPARE(wipe::DestroySentence(QStringLiteral("  ")),
             QStringLiteral("This device is being erased: the other device commanded it"));
    QCOMPARE(QString::fromUtf8(wipe::kConfirmWord), QStringLiteral("ERASE"));
    QCOMPARE(QString::fromUtf8(wipe::kFieldWord), QStringLiteral("Type ERASE"));
}

QTEST_GUILESS_MAIN(WipeTest)
#include "wipe_test.moc"
