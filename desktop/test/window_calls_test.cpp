
#include <QAbstractButton>
#include <QCheckBox>
#include <QContextMenuEvent>
#include <QDateTime>
#include <QJsonArray>
#include <QJsonDocument>
#include <QLabel>
#include <QPointer>
#include <QPushButton>
#include <QRegularExpression>

#include "src/app/audio_route.h"
#include "src/core/calls.h"
#include "src/core/contacts.h"
#include "src/core/events_map.h"
#include "src/ui/messenger/call_popups.h"
#include "src/ui/messenger/call_widgets.h"
#include "src/ui/messenger/chat_header.h"
#include "src/ui/theme/apply.h"
#include "src/ui/theme/themes.h"
#include "test/window_messenger_rig.h"
#include "test/window_rig.h"

namespace window_rig {

class WindowCallsTest final : public WindowTest {
    Q_OBJECT

   private slots:
    void CallButtonOnDirectChatsOnly();
    void StartPopupRowsSendCall();
    void PickAfterAChatChangeSendsNothing();
    void InACallTheButtonHangsUp();
    void PillWordsPerStatus();
    void RingAnswersAndDeclinesItsCall();
    void RingClosesOnATerminalPush();
    void RingSilenceClosesThePopup();
    void RingClosesAtALock();
    void NewerRingTakesThePopup();
    void PillShowsTheNewestCallOfItsChat();
    void StatusLineFallbackNamesThePeer();
    void RingPlacesItselfAgainAfterTheWords();
    void DeclineOnlyDuringAnAcceptedCall();
    void ErrorWordsShowAndClear();
    void ACallTakesTheErrorLinesPlace();
    void LongNameLeavesThePillItsRoom();
    void LockClosesTheStartPopup();
    void ChatChangeOrACallClosesTheStartPopup();
    void CallStatusLineShowsOnThePage();
    void ChipsOnlyWhileAccepted();
    void ArrowsFollowTheHealth();
    void MicMutesTheShownCall();
    void CameraTurnsOffAndOn();
    void CameraFailedHasNoClick();
    void StatsPopupShowsAndRefreshes();
    void StatsPopupClosesAtALock();
    void SameRingIsNotShownAgain();
    void RouteChipOnlyWithDevicesWhileAccepted();
    void RouteChipIsAGear();
    void RoutePopupMatrixAndCurrent();
    void RouteCellClickSendsRouteAndStaysOpen();
    void RoutePopupFollowsTheLists();
    void RouteCameraGroupOnAVideoCall();
    void RouteCameraGroupFollowsTheCamera();
    void RouteCameraGroupHidden_data();
    void RouteCameraGroupHidden();
    void RouteScrollCountsTheCameras_data();
    void RouteScrollCountsTheCameras();
    void RoutePopupClosesWhenTheChipHides();
    void RoutePopupClosesOnATerminalPush();
    void PillPopupsCloseAtALockAtOnce();
    void RoutePopupCloseButton();
    void RoutePopupClosesOnEsc();
    void LevelsCheckShowsTheBars();
    void LevelBarSetsTheStreamVolume();
    void PillAnswersARingingCall();
    void SystemMuteFillsTheChip();
    void SystemMuteBothInAppAndSystem();
};

namespace {

QAbstractButton* CallButton(NotesWindow& r) {
    return r.window.findChild<QAbstractButton*>(QStringLiteral("messengerChatCallButton"));
}

em::ChatHeader& Header(NotesWindow& r) { return *r.window.findChild<em::ChatHeader*>(); }

QWidget* StartPopup(NotesWindow& r) { return r.window.findChild<QWidget*>(QStringLiteral("messengerStartCall")); }

em::RingPopup* Ring(NotesWindow& r) { return r.window.findChild<em::RingPopup*>(); }

em::CallPill* Pill(NotesWindow& r) { return r.window.findChild<em::CallPill*>(); }

QPushButton* RingButton(NotesWindow& r, const char* name) {
    return r.window.findChild<QPushButton*>(QLatin1StringView(name));
}

QString RingLabel(NotesWindow& r, const char* name) {
    return r.window.findChild<QLabel*>(QLatin1StringView(name))->text();
}

Sent Last(NotesWindow& r) { return r.sent.isEmpty() ? Sent{} : r.sent.last(); }

void ShowError(NotesWindow& r, const QString& callId, const QString& chatId, const QString& words) {
    em::CallError& error = r.core.store.calls.error;
    error = {.callId = callId, .chatId = chatId, .words = words, .count = error.count + 1};
    r.window.FollowChats();
    QApplication::processEvents();
}

qsizetype Frames(NotesWindow& r, std::string_view type) {
    return std::ranges::count_if(r.core.outbox.haoma, [type](const QJsonObject& frame) {
        return frame.value(QStringLiteral("type")).toString() == nr::Word(type);
    });
}

bool Gone(const QPointer<QWidget>& popup) { return popup.isNull() || !popup->isVisible(); }

constexpr int kWaitMs = 2000;
constexpr int kWordsWaitMs = 6000;

QWidget* Named(NotesWindow& r, const char* name) { return r.window.findChild<QWidget*>(QLatin1StringView(name)); }

QString LabelText(NotesWindow& r, const char* name) {
    auto* label = r.window.findChild<QLabel*>(QLatin1StringView(name));
    return label == nullptr ? QString() : label->text();
}

QString LastFrameId(NotesWindow& r, std::string_view type) {
    for (auto frame = r.core.outbox.haoma.crbegin(); frame != r.core.outbox.haoma.crend(); ++frame) {
        if (frame->value(QStringLiteral("type")).toString() == nr::Word(type)) {
            return frame->value(QStringLiteral("id")).toString();
        }
    }
    return {};
}

void Controlled(NotesWindow& r, const QString& callId, const QString& action) {
    const QJsonObject frame{
        {QStringLiteral("type"), nr::Word(haoma::wire::kCallControlled)},
        {QStringLiteral("id"), LastFrameId(r, haoma::wire::kCallControl)},
        {QStringLiteral("payload"), QJsonObject{{QStringLiteral("call_id"), callId}, {QStringLiteral("action"), action}}}};
    r.core.dispatcher.OnHaomaFrame(QJsonDocument(frame).toJson(QJsonDocument::Compact));
    QApplication::processEvents();
}

struct SampleOf {
    qint64 ageMs = 0;
    qint64 frames = 0;
    double jitterMs = 0;
};

em::StreamSide Side(const SampleOf& sample) {
    constexpr qint64 kEarlierFrames = 100;
    em::StreamSide side;
    side.lastSampleMs = QDateTime::currentMSecsSinceEpoch() - sample.ageMs;
    side.framesOut = sample.frames;
    side.prevFramesOut = kEarlierFrames;
    side.framesIn = sample.frames;
    side.prevFramesIn = kEarlierFrames;
    side.jitterMs = sample.jitterMs;
    side.hasPrev = true;
    return side;
}

QString Arrow(em::theme::Role role, const char* arrow) {
    return QStringLiteral("color:%1'>%2").arg(em::theme::Color(em::theme::DefaultTheme(), role).name(),
                                              QString::fromUtf8(arrow));
}

QWidget* OpenStats(NotesWindow& r) {
    QWidget* chip = Named(r, "messengerCallStatsChip");
    const QPoint at(1, 1);
    QContextMenuEvent rightClick(QContextMenuEvent::Mouse, at, chip->mapToGlobal(at));
    QApplication::sendEvent(chip, &rightClick);
    QApplication::processEvents();
    return Named(r, "messengerCallStats");
}

constexpr const char* kLongCallId = "a1b2c3d4e5f6a7b8c9d0";
constexpr qint64 kFrames = 2140;
constexpr qint64 kFreshMs = 120;
constexpr qint64 kWarnAgeMs = 3000;
constexpr double kJitterMs = 27.6;
constexpr double kMicJitterMs = 14.2;
constexpr int kTickWaitMs = 2500;

constexpr QLatin1StringView kSpeakerId{"alsa_output.pci-a"};
constexpr QLatin1StringView kMicId{"alsa_input.pci-a"};
constexpr QLatin1StringView kHeadsetOutId{"alsa_output.usb-a"};
constexpr QLatin1StringView kHeadsetInId{"alsa_input.usb-a"};
constexpr QLatin1StringView kBudsId{"bluez_output.a"};
constexpr QLatin1StringView kCamId{"v4l2_input.pci-a"};
constexpr QLatin1StringView kUsbCamId{"v4l2_input.usb-a"};

em::AudioSide Side(QLatin1StringView id) { return {.id = QString(id), .volume = 1, .mute = false}; }

em::audio_route::Snapshot Devices() {
    return {.devices = {{.id = QStringLiteral("card-pci"),
                         .name = QStringLiteral("Built-in Audio"),
                         .kind = nr::Word(em::calls::kKindSpeaker),
                         .out = Side(kSpeakerId),
                         .in = Side(kMicId)},
                        {.id = QStringLiteral("card-usb"),
                         .name = QStringLiteral("USB Headset"),
                         .kind = nr::Word(em::calls::kKindHeadset),
                         .out = Side(kHeadsetOutId),
                         .in = Side(kHeadsetInId)},
                        {.id = QStringLiteral("card-bt"),
                         .name = QStringLiteral("Buds"),
                         .kind = nr::Word(em::calls::kKindBluetooth),
                         .out = Side(kBudsId),
                         .in = std::nullopt}},
            .speaker = QString(kSpeakerId),
            .mic = QString(kMicId),
            .spkStream = em::StreamVolume{.volume = 1, .mute = false},
            .micStream = em::StreamVolume{.volume = 1, .mute = false},
            .cameras = {{.id = QString(kCamId), .name = QStringLiteral("Integrated Camera")},
                        {.id = QString(kUsbCamId), .name = QStringLiteral("USB Camera")}},
            .camera = QString(kCamId)};
}

void FeedDevices(NotesWindow& r, const em::audio_route::Snapshot& devices) {
    r.core.dispatcher.OnAction(em::Source::System, em::system_events::kAudioDevices,
                               em::audio_route::SnapshotJson(devices));
    QApplication::processEvents();
}

QAbstractButton* RouteChip(NotesWindow& r) {
    return r.window.findChild<QAbstractButton*>(QStringLiteral("messengerCallRouteChip"));
}

QWidget* OpenRoute(NotesWindow& r) {
    RouteChip(r)->click();
    QApplication::processEvents();
    return Named(r, "messengerCallRoute");
}

QList<QPushButton*> RouteCells(QWidget* popup) {
    return popup->findChildren<QPushButton*>(QStringLiteral("messengerCallRouteCell"));
}

QStringList CellNames(QWidget* popup) {
    QStringList names;
    for (const QPushButton* cell : RouteCells(popup)) {
        names.append(cell->accessibleName());
    }
    return names;
}

QStringList CurrentCells(QWidget* popup) {
    QStringList names;
    for (const QPushButton* cell : RouteCells(popup)) {
        if (cell->property("current").toBool()) {
            names.append(cell->accessibleName());
        }
    }
    return names;
}

QPushButton* Cell(QWidget* popup, const QString& name) {
    for (QPushButton* cell : RouteCells(popup)) {
        if (cell->accessibleName() == name) {
            return cell;
        }
    }
    return nullptr;
}

void MouseClick(QWidget* widget) {
    QTest::mouseClick(widget, Qt::LeftButton, {}, widget->rect().center());
    QApplication::processEvents();
}

QString RoleColour(em::theme::Role role) { return em::theme::Color(em::theme::DefaultTheme(), role).name(); }

}  

void WindowCallsTest::CallButtonOnDirectChatsOnly() {
    NotesWindow r;
    QVERIFY(OpenAlice(r));
    QVERIFY(CallButton(r)->isVisible());
    QCOMPARE(CallButton(r)->accessibleName(), QStringLiteral("Call"));
    QVERIFY(ClickChat(r, QStringLiteral("Book club")));
    QVERIFY(!CallButton(r)->isVisible());
    QVERIFY(ClickChat(r, QStringLiteral("Bob")));
    QVERIFY(CallButton(r)->isVisible());
}

void WindowCallsTest::StartPopupRowsSendCall() {
    NotesWindow r;
    QVERIFY(OpenAlice(r));
    for (const bool video : {false, true}) {
        CallButton(r)->click();
        QVERIFY(QTest::qWaitFor([&r] { return StartPopup(r) != nullptr && StartPopup(r)->isVisible(); }, kWaitMs));
        StartPopup(r)
            ->findChild<QPushButton*>(video ? QStringLiteral("messengerStartVideoCall")
                                            : QStringLiteral("messengerStartVoiceCall"))
            ->click();
        QCOMPARE(Last(r).name, QStringLiteral("call"));
        QCOMPARE(Last(r).args.value(QStringLiteral("chat_id")).toString(), kStubChatId);
        QCOMPARE(Last(r).args.value(QStringLiteral("video")).toBool(), video);
        QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    }
    QCOMPARE(r.Count(em::person_actions::kCall), 2);
}

void WindowCallsTest::PickAfterAChatChangeSendsNothing() {
    NotesWindow r;
    QVERIFY(OpenAlice(r));
    CallButton(r)->click();
    QVERIFY(QTest::qWaitFor([&r] { return StartPopup(r) != nullptr && StartPopup(r)->isVisible(); }, kWaitMs));
    QPointer<QWidget> popup = StartPopup(r);
    Header(r).Show(QStringLiteral("c-bob"));
    popup->findChild<QPushButton*>(QStringLiteral("messengerStartVoiceCall"))->click();
    QCOMPARE(r.Count(em::person_actions::kCall), 0);
}

void WindowCallsTest::InACallTheButtonHangsUp() {
    NotesWindow r;
    QVERIFY(OpenAlice(r));
    PushCall(r, {"k-1", "c-alice", "p-alice", "out", "accepted"});
    QCOMPARE(CallButton(r)->accessibleName(), QStringLiteral("End call"));
    CallButton(r)->click();
    QCOMPARE(Last(r).name, QStringLiteral("hang_up"));
    QCOMPARE(Last(r).args.value(QStringLiteral("call_id")).toString(), QStringLiteral("k-1"));
    QVERIFY(StartPopup(r) == nullptr);
    Pill(r)->findChild<QAbstractButton*>(QStringLiteral("messengerCallEnd"))->click();
    QCOMPARE(r.Count(em::person_actions::kHangUp), 2);
    QCOMPARE(Last(r).args.value(QStringLiteral("call_id")).toString(), QStringLiteral("k-1"));
}

void WindowCallsTest::PillWordsPerStatus() {
    NotesWindow r;
    QVERIFY(OpenAlice(r));
    QVERIFY(!Pill(r)->isVisible());
    PushCall(r, {"k-1", "c-alice", "p-alice", "out", "offered"});
    QVERIFY(Pill(r)->isVisible());
    QCOMPARE(Pill(r)->Shown(), QStringLiteral("Calling…"));
    PushCall(r, {"k-1", "c-alice", "p-alice", "out", "ended"});
    QVERIFY(!Pill(r)->isVisible());
    QCOMPARE(CallButton(r)->accessibleName(), QStringLiteral("Call"));
    constexpr qint64 kAge = 42;
    const qint64 started = QDateTime::currentSecsSinceEpoch() - kAge;
    PushCall(r, {"k-2", "c-alice", "p-alice", "in", "ringing", false, started});
    QCOMPARE(Pill(r)->Shown(), QStringLiteral("Ringing…"));
    PushCall(r, {"k-2", "c-alice", "p-alice", "in", "accepted", false, started});
    QVERIFY2(QRegularExpression(QStringLiteral("^00:4[23]$")).match(Pill(r)->Shown()).hasMatch(),
             qPrintable(Pill(r)->Shown()));
    constexpr qint64 kStart = 1000;
    constexpr qint64 kLong = (62 * 60) + 5;
    em::CallEntry fixed;
    fixed.status = QStringLiteral("accepted");
    fixed.startedAt = kStart;
    QCOMPARE(em::callwidgets::PillStatus(fixed, kStart + kAge), QStringLiteral("00:42"));
    QCOMPARE(em::callwidgets::PillStatus(fixed, kStart + kLong), QStringLiteral("62:05"));
}

void WindowCallsTest::RingAnswersAndDeclinesItsCall() {
    NotesWindow r;
    QVERIFY(OpenAlice(r));
    QVERIFY(!Ring(r)->isVisible());
    PushCall(r, {"k-1", "c-bob", "p-bob", "in", "ringing"});
    QVERIFY(Ring(r)->isVisible());
    QCOMPARE(RingLabel(r, "messengerRingTitle"), QStringLiteral("Incoming audio call"));
    QCOMPARE(RingLabel(r, "messengerRingFrom"), QStringLiteral("From: bob"));
    SearchConnected(r);
    RingButton(r, "messengerRingAnswer")->click();
    RingButton(r, "messengerRingAnswer")->click();
    QCOMPARE(r.Count(em::person_actions::kAnswer), 2);
    QCOMPARE(Frames(r, haoma::wire::kRespondCall), 1);
    QCOMPARE(Last(r).args.value(QStringLiteral("call_id")).toString(), QStringLiteral("k-1"));
    RingButton(r, "messengerRingDecline")->click();
    QCOMPARE(Last(r).name, QStringLiteral("decline"));
    QCOMPARE(Last(r).args.value(QStringLiteral("call_id")).toString(), QStringLiteral("k-1"));
    PushCall(r, {"k-1", "c-bob", "p-bob", "in", "ended"});
    PushCall(r, {"k-2", "c-zz", "zz9x8w7v6u5t4", "in", "ringing", true});
    QCOMPARE(RingLabel(r, "messengerRingTitle"), QStringLiteral("Incoming video call"));
    QCOMPARE(RingLabel(r, "messengerRingFrom"),
             QStringLiteral("From: %1").arg(em::contacts::ShortId(QStringLiteral("zz9x8w7v6u5t4"))));
}

void WindowCallsTest::RingClosesOnATerminalPush() {
    NotesWindow r;
    QVERIFY(OpenAlice(r));
    PushCall(r, {"k-1", "c-bob", "p-bob", "in", "ringing"});
    QVERIFY(Ring(r)->isVisible());
    PushCall(r, {"k-1", "c-bob", "p-bob", "in", "rejected"});
    QVERIFY(!Ring(r)->isVisible());
}

void WindowCallsTest::RingSilenceClosesThePopup() {
    NotesWindow r;
    QVERIFY(OpenAlice(r));
    SearchConnected(r);
    PushCall(r, {"k-1", "c-bob", "p-bob", "in", "ringing"});
    QVERIFY(Ring(r)->isVisible());
    const qsizetype frames = r.core.outbox.haoma.size();
    RingButton(r, "messengerRingSilence")->click();
    QCOMPARE(Last(r).name, QStringLiteral("silence"));
    QCOMPARE(Last(r).args.value(QStringLiteral("call_id")).toString(), QStringLiteral("k-1"));
    QCOMPARE(r.core.outbox.haoma.size(), frames);
    QVERIFY(!Ring(r)->isVisible());
    PushCall(r, {"k-1", "c-bob", "p-bob", "in", "ringing"});
    QVERIFY(!Ring(r)->isVisible());
    PushCall(r, {"k-2", "c-alice", "p-alice", "in", "ringing"});
    QVERIFY(Ring(r)->isVisible());
    QCOMPARE(Ring(r)->CallId(), QStringLiteral("k-2"));
}

void WindowCallsTest::RingClosesAtALock() {
    NotesWindow r;
    QVERIFY(OpenAlice(r));
    PushCall(r, {"k-1", "c-bob", "p-bob", "in", "ringing"});
    QPointer<em::RingPopup> ring = Ring(r);
    QVERIFY(ring->isVisible());
    Keeper(r, {{QStringLiteral("event"), QStringLiteral("mode_changed")},
               {QStringLiteral("mode"), QStringLiteral("soft-lock")},
               {QStringLiteral("reason"), QStringLiteral("person")}});
    QVERIFY(ring.isNull() || !ring->isVisible());
    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    QVERIFY(ring.isNull());
}

void WindowCallsTest::NewerRingTakesThePopup() {
    NotesWindow r;
    QVERIFY(OpenAlice(r));
    constexpr qint64 kEarlier = 5;
    const qint64 now = QDateTime::currentSecsSinceEpoch();
    PushCall(r, {"k-2", "c-bob", "p-bob", "in", "ringing", false, now - kEarlier});
    PushCall(r, {"k-1", "c-dave", "p-dave", "in", "ringing", true, now});
    QCOMPARE(Ring(r)->CallId(), QStringLiteral("k-1"));
    QCOMPARE(RingLabel(r, "messengerRingFrom"), QStringLiteral("From: Dave"));
    PushCall(r, {"k-1", "c-dave", "p-dave", "in", "ended", true, now});
    QCOMPARE(Ring(r)->CallId(), QStringLiteral("k-2"));
    PushCall(r, {"k-3", "c-dave", "p-dave", "in", "ringing", false, now + kEarlier});
    QCOMPARE(Ring(r)->CallId(), QStringLiteral("k-3"));
}

void WindowCallsTest::PillShowsTheNewestCallOfItsChat() {
    constexpr qint64 kStep = 5;
    NotesWindow r;
    QVERIFY(OpenAlice(r));
    const qint64 now = QDateTime::currentSecsSinceEpoch();
    PushCall(r, {"k-5", "c-alice", "p-alice", "out", "offered", false, now - kStep});
    PushCall(r, {"k-4", "c-alice", "p-alice", "in", "ringing", false, now});
    QCOMPARE(Pill(r)->CallId(), QStringLiteral("k-4"));
    PushCall(r, {"k-6", "c-alice", "p-alice", "in", "ringing", false, now + kStep});
    QCOMPARE(Pill(r)->CallId(), QStringLiteral("k-6"));
}

void WindowCallsTest::DeclineOnlyDuringAnAcceptedCall() {
    NotesWindow r;
    QVERIFY(OpenAlice(r));
    PushCall(r, {"k-0", "c-alice", "p-alice", "out", "accepted"});
    PushCall(r, {"k-1", "c-bob", "p-bob", "in", "ringing"});
    QVERIFY(Ring(r)->isVisible());
    QVERIFY(RingButton(r, "messengerRingDecline")->isVisible());
    QVERIFY(!RingButton(r, "messengerRingAnswer")->isVisible());
    PushCall(r, {"k-0", "c-alice", "p-alice", "out", "ended"});
    QVERIFY(RingButton(r, "messengerRingAnswer")->isVisible());
}

void WindowCallsTest::ErrorWordsShowAndClear() {
    NotesWindow r;
    QVERIFY(OpenAlice(r));
    PushCall(r, {"k-1", "c-bob", "p-bob", "in", "ringing"});
    ShowError(r, QStringLiteral("k-1"), QStringLiteral("c-bob"), QStringLiteral("The call could not be answered."));
    auto* ringWords = r.window.findChild<QLabel*>(QStringLiteral("messengerRingWords"));
    QVERIFY(ringWords->isVisible());
    QCOMPARE(ringWords->text(), QStringLiteral("The call could not be answered."));
    ShowError(r, {}, kStubChatId, QStringLiteral("This contact is retired."));
    auto* headerWords = r.window.findChild<QLabel*>(QStringLiteral("messengerCallWords"));
    QVERIFY(headerWords->isVisible());
    QCOMPARE(headerWords->text(), QStringLiteral("This contact is retired."));
    PushCall(r, {"k-2", "c-alice", "p-alice", "out", "offered"});
    ShowError(r, QStringLiteral("k-2"), kStubChatId, QStringLiteral("The call could not be ended."));
    QCOMPARE(Pill(r)->Shown(), QStringLiteral("The call could not be ended."));
    QVERIFY(QTest::qWaitFor([&] { return Pill(r)->Shown() == QStringLiteral("Calling…"); }, kWordsWaitMs));
    QVERIFY(!headerWords->isVisible());
    QVERIFY(!ringWords->isVisible());
}

void WindowCallsTest::ACallTakesTheErrorLinesPlace() {
    NotesWindow r;
    QVERIFY(OpenAlice(r));
    ShowError(r, {}, kStubChatId, QStringLiteral("This contact is retired."));
    auto* headerWords = r.window.findChild<QLabel*>(QStringLiteral("messengerCallWords"));
    QVERIFY(headerWords->isVisible());
    PushCall(r, {"k-1", "c-alice", "p-alice", "out", "offered"});
    QVERIFY(Pill(r)->isVisible());
    QVERIFY(!headerWords->isVisible());
}

void WindowCallsTest::LongNameLeavesThePillItsRoom() {
    constexpr int kNarrow = 700;
    NotesWindow r;
    QVERIFY(OpenAlice(r));
    r.window.resize(kNarrow, kMessengerHeight);
    QVERIFY(ClickChat(r, QStringLiteral("Maximiliana Konstantinopoulou-Abernathy")));
    QApplication::processEvents();
    QVERIFY(!Header(r).NameShown().endsWith(QChar(0x2026)));
    PushCall(r, {"k-1", "c-long", "p-long", "out", "offered"});
    QVERIFY(Pill(r)->isVisible());
    QVERIFY2(Header(r).NameShown().endsWith(QChar(0x2026)), qPrintable(Header(r).NameShown()));
    QVERIFY2(Pill(r)->geometry().right() < CallButton(r)->geometry().left(),
             qPrintable(QStringLiteral("pill ends at %1, the call button starts at %2")
                            .arg(Pill(r)->geometry().right())
                            .arg(CallButton(r)->geometry().left())));
}

void WindowCallsTest::LockClosesTheStartPopup() {
    NotesWindow r;
    QVERIFY(OpenAlice(r));
    CallButton(r)->click();
    QVERIFY(QTest::qWaitFor([&r] { return StartPopup(r) != nullptr && StartPopup(r)->isVisible(); }, kWaitMs));
    const QPointer<QWidget> popup = StartPopup(r);
    Keeper(r, {{QStringLiteral("event"), QStringLiteral("mode_changed")},
               {QStringLiteral("mode"), QStringLiteral("soft-lock")},
               {QStringLiteral("reason"), QStringLiteral("person")}});
    QVERIFY(Gone(popup));
}

void WindowCallsTest::ChatChangeOrACallClosesTheStartPopup() {
    NotesWindow r;
    QVERIFY(OpenAlice(r));
    CallButton(r)->click();
    QVERIFY(QTest::qWaitFor([&r] { return StartPopup(r) != nullptr && StartPopup(r)->isVisible(); }, kWaitMs));
    QPointer<QWidget> popup = StartPopup(r);
    Header(r).Show(QStringLiteral("c-bob"));
    QVERIFY(Gone(popup));
    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    QVERIFY(popup.isNull());
    CallButton(r)->click();
    QVERIFY(QTest::qWaitFor([&r] { return StartPopup(r) != nullptr && StartPopup(r)->isVisible(); }, kWaitMs));
    popup = StartPopup(r);
    PushCall(r, {"k-1", "c-bob", "p-bob", "in", "ringing"});
    QVERIFY(Gone(popup));
}

void WindowCallsTest::CallStatusLineShowsOnThePage() {
    NotesWindow r;
    QVERIFY(OpenAlice(r));
    PushCall(r, {"k-1", "c-bob", "p-bob", "in", "ringing"});
    PushCall(r, {"k-1", "c-bob", "p-bob", "in", "ended"});
    const QString words = r.core.store.calls.statusWords;
    QVERIFY(!words.isEmpty());
    QCOMPARE(Messenger(r)->StatusWords(), words);
}

void WindowCallsTest::StatusLineFallbackNamesThePeer() {
    NotesWindow r;
    QVERIFY(OpenAlice(r));
    ShowError(r, {}, QStringLiteral("c-bob"), QStringLiteral("Already on a call."));
    QCOMPARE(Messenger(r)->StatusWords(), QStringLiteral("bob: Already on a call."));
}

void WindowCallsTest::RingPlacesItselfAgainAfterTheWords() {
    NotesWindow r;
    QVERIFY(OpenAlice(r));
    PushCall(r, {"k-1", "c-bob", "p-bob", "in", "ringing"});
    const QRect before = Ring(r)->geometry();
    ShowError(r, QStringLiteral("k-1"), QStringLiteral("c-bob"), QStringLiteral("The call could not be answered."));
    QVERIFY(Ring(r)->geometry() != before);
    QVERIFY(QTest::qWaitFor([&r] { return !r.window.findChild<QLabel*>(QStringLiteral("messengerRingWords"))->isVisible(); },
                            kWordsWaitMs));
    QCOMPARE(Ring(r)->geometry(), before);
}

void WindowCallsTest::ChipsOnlyWhileAccepted() {
    for (const bool video : {false, true}) {
        NotesWindow r;
        QVERIFY(OpenAlice(r));
        PushCall(r, {"k-1", "c-alice", "p-alice", "out", "ringing", video});
        QVERIFY(Pill(r)->isVisible());
        QVERIFY(!Named(r, "messengerCallStatsChip")->isVisible());
        QVERIFY(!Named(r, "messengerCallMic")->isVisible());
        QVERIFY(!Named(r, "messengerCallCamera")->isVisible());
        PushCall(r, {"k-1", "c-alice", "p-alice", "out", "accepted", video});
        QVERIFY(Named(r, "messengerCallStatsChip")->isVisible());
        QVERIFY(Named(r, "messengerCallMic")->isVisible());
        QCOMPARE(Named(r, "messengerCallCamera")->isVisible(), video);
        QCOMPARE(Named(r, "messengerCallCamera")->toolTip(), QStringLiteral("Turn camera off"));
    }
}

void WindowCallsTest::ArrowsFollowTheHealth() {
    using em::theme::Role;
    NotesWindow r;
    QVERIFY(OpenAlice(r));
    PushCall(r, {"k-1", "c-alice", "p-alice", "out", "accepted"});
    auto* chip = r.window.findChild<QLabel*>(QStringLiteral("messengerCallStatsChip"));
    QVERIFY(chip->text().contains(Arrow(Role::FgCallBad, "↑")));
    QVERIFY(chip->text().contains(Arrow(Role::FgCallBad, "↓")));
    QVERIFY(chip->text().endsWith(QStringLiteral(" —")));
    em::CallStream stream;
    stream.mic = Side({.ageMs = kFreshMs, .frames = kFrames, .jitterMs = 0});
    stream.spk = Side({.ageMs = kWarnAgeMs, .frames = kFrames, .jitterMs = kJitterMs});
    r.core.store.calls.streams.insert(QStringLiteral("k-1"), stream);
    r.window.FollowChats();
    QVERIFY(chip->text().contains(Arrow(Role::FgCallOk, "↑")));
    QVERIFY(chip->text().contains(Arrow(Role::FgCallWarn, "↓")));
    QVERIFY(chip->text().endsWith(QStringLiteral(" 27ms")));
}

void WindowCallsTest::MicMutesTheShownCall() {
    NotesWindow r;
    QVERIFY(OpenAlice(r));
    PushCall(r, {"k-1", "c-alice", "p-alice", "out", "accepted"});
    auto* mic = r.window.findChild<QPushButton*>(QStringLiteral("messengerCallMic"));
    QCOMPARE(mic->text(), QString(QChar(em::callwidgets::kMicrophone)));
    QCOMPARE(mic->accessibleName(), QStringLiteral("Mute"));
    QVERIFY(!mic->styleSheet().contains(QStringLiteral("color: ") + RoleColour(em::theme::Role::CDanger)));
    QVERIFY(mic->styleSheet().contains(QStringLiteral("rgba(0, 0, 0, 51)")));
    QCOMPARE(mic->toolTip(), QStringLiteral("Mute"));
    SearchConnected(r);
    mic->click();
    QCOMPARE(Last(r).name, QStringLiteral("mute"));
    QCOMPARE(Last(r).args.value(QStringLiteral("call_id")).toString(), QStringLiteral("k-1"));
    QCOMPARE(Frames(r, haoma::wire::kCallControl), 1);
    QCOMPARE(mic->accessibleName(), QStringLiteral("Mute"));
    Controlled(r, QStringLiteral("k-1"), QStringLiteral("mute"));
    QCOMPARE(mic->text(), QString(QChar(em::callwidgets::kMicrophoneSlash)));
    QCOMPARE(mic->accessibleName(), QStringLiteral("Unmute"));
    QCOMPARE(mic->toolTip(), QStringLiteral("Muted in app"));
    QVERIFY(mic->styleSheet().contains(QStringLiteral("color: ") + RoleColour(em::theme::Role::CDanger)));
    QVERIFY(mic->styleSheet().contains(QStringLiteral("rgba(0, 0, 0, 102)")));
    QVERIFY(mic->styleSheet().contains(
        em::theme::Color(em::theme::DefaultTheme(), em::theme::Role::CDanger).name()));
    mic->click();
    Controlled(r, QStringLiteral("k-1"), QStringLiteral("unmute"));
    QCOMPARE(mic->text(), QString(QChar(em::callwidgets::kMicrophone)));
}

void WindowCallsTest::CameraTurnsOffAndOn() {
    NotesWindow r;
    QVERIFY(OpenAlice(r));
    PushCall(r, {"k-1", "c-alice", "p-alice", "out", "accepted", true});
    auto* camera = r.window.findChild<QPushButton*>(QStringLiteral("messengerCallCamera"));
    QVERIFY(camera != nullptr);
    QCOMPARE(camera->text(), QString(QChar(em::callwidgets::kVideo)));
    QCOMPARE(camera->toolTip(), QStringLiteral("Turn camera off"));
    QCOMPARE(camera->cursor().shape(), Qt::PointingHandCursor);
    QVERIFY(!camera->styleSheet().contains(QStringLiteral("color: ") + RoleColour(em::theme::Role::CDanger)));
    SearchConnected(r);
    camera->click();
    QCOMPARE(Last(r).name, QStringLiteral("camera"));
    QCOMPARE(Last(r).args.value(QStringLiteral("call_id")).toString(), QStringLiteral("k-1"));
    QCOMPARE(Frames(r, haoma::wire::kCallControl), 1);
    QCOMPARE(camera->text(), QString(QChar(em::callwidgets::kVideo)));
    Controlled(r, QStringLiteral("k-1"), QStringLiteral("video_mute"));
    QCOMPARE(camera->text(), QString(QChar(em::callwidgets::kVideoSlash)));
    QCOMPARE(camera->toolTip(), QStringLiteral("Turn camera on"));
    QVERIFY(camera->styleSheet().contains(QStringLiteral("color: ") + RoleColour(em::theme::Role::CDanger)));
    camera->click();
    QCOMPARE(Frames(r, haoma::wire::kCallControl), 2);
    Controlled(r, QStringLiteral("k-1"), QStringLiteral("video_unmute"));
    QCOMPARE(camera->text(), QString(QChar(em::callwidgets::kVideo)));
}

void WindowCallsTest::CameraFailedHasNoClick() {
    NotesWindow r;
    QVERIFY(OpenAlice(r));
    PushCall(r, {"k-1", "c-alice", "p-alice", "out", "accepted", true});
    SearchConnected(r);
    PushHaoma(r, haoma::wire::kCallStreamEvent,
              {{QStringLiteral("call_id"), QStringLiteral("k-1")},
               {QStringLiteral("side"), QStringLiteral("cam")},
               {QStringLiteral("type"), QStringLiteral("error")},
               {QStringLiteral("reason"), QStringLiteral("video_capture_open")}});
    QApplication::processEvents();
    auto* camera = r.window.findChild<QPushButton*>(QStringLiteral("messengerCallCamera"));
    QVERIFY(camera != nullptr);
    QCOMPARE(camera->text(), QString(QChar(em::callwidgets::kVideoSlash)));
    QCOMPARE(camera->toolTip(), QStringLiteral("No camera"));
    QCOMPARE(camera->cursor().shape(), Qt::ArrowCursor);
    QVERIFY(camera->styleSheet().contains(QStringLiteral("color: ") + RoleColour(em::theme::Role::CDanger)));
    const qsizetype before = r.sent.size();
    camera->click();
    QCOMPARE(r.sent.size(), before);
    QCOMPARE(Frames(r, haoma::wire::kCallControl), 0);
}

void WindowCallsTest::StatsPopupShowsAndRefreshes() {
    NotesWindow r;
    QVERIFY(OpenAlice(r));
    PushCall(r, {kLongCallId, "c-alice", "p-alice", "out", "accepted"});
    em::CallStream stream;
    constexpr qint64 kMicFramesIn = 7;
    em::StreamSide mic = Side({.ageMs = kFreshMs, .frames = kFrames, .jitterMs = kMicJitterMs});
    mic.framesIn = kMicFramesIn;
    stream.mic = mic;
    r.core.store.calls.streams.insert(QString::fromUtf8(kLongCallId), stream);
    QPointer<QWidget> stats = OpenStats(r);
    QVERIFY(stats != nullptr && stats->isVisible());
    QCOMPARE(LabelText(r, "messengerCallStatsCallId"), QStringLiteral("a1b2c3d4e5f6a7b8"));
    QCOMPARE(LabelText(r, "messengerCallStatsMicFrames"), QStringLiteral("2140"));
    QVERIFY(QRegularExpression(QStringLiteral("^\\d+ms$")).match(LabelText(r, "messengerCallStatsMicAge")).hasMatch());
    QCOMPARE(LabelText(r, "messengerCallStatsMicJitter"), QStringLiteral("14.2ms"));
    QCOMPARE(LabelText(r, "messengerCallStatsSpkFrames"), QStringLiteral("0"));
    QCOMPARE(LabelText(r, "messengerCallStatsSpkAge"), QStringLiteral("—"));
    QCOMPARE(LabelText(r, "messengerCallStatsSpkJitter"), QStringLiteral("—"));
    QCOMPARE(LabelText(r, "messengerCallStatsMicFramesKey"), QStringLiteral("frames out"));
    QCOMPARE(LabelText(r, "messengerCallStatsSpkFramesKey"), QStringLiteral("frames in"));
    constexpr qint64 kFramesIn = 1830;
    em::StreamSide spk = Side({.ageMs = kFreshMs, .frames = kFrames, .jitterMs = kJitterMs});
    spk.framesIn = kFramesIn;
    stream.spk = spk;
    r.core.store.calls.streams.insert(QString::fromUtf8(kLongCallId), stream);
    QVERIFY(QTest::qWaitFor([&r] { return LabelText(r, "messengerCallStatsSpkJitter") == QStringLiteral("27.6ms"); },
                            kTickWaitMs));
    QCOMPARE(LabelText(r, "messengerCallStatsSpkFrames"), QStringLiteral("1830"));
    PushCall(r, {kLongCallId, "c-alice", "p-alice", "out", "ended"});
    QVERIFY(Gone(stats));
}

void WindowCallsTest::StatsPopupClosesAtALock() {
    NotesWindow r;
    QVERIFY(OpenAlice(r));
    PushCall(r, {"k-1", "c-alice", "p-alice", "out", "accepted"});
    QPointer<QWidget> stats = OpenStats(r);
    QVERIFY(stats != nullptr && stats->isVisible());
    Keeper(r, {{QStringLiteral("event"), QStringLiteral("mode_changed")},
               {QStringLiteral("mode"), QStringLiteral("soft-lock")},
               {QStringLiteral("reason"), QStringLiteral("person")}});
    QVERIFY(!stats.isNull() && !stats->isVisible());
    QApplication::processEvents();
    QVERIFY(Gone(stats));
}

void WindowCallsTest::SameRingIsNotShownAgain() {
    NotesWindow r;
    QVERIFY(OpenAlice(r));
    PushCall(r, {"k-1", "c-bob", "p-bob", "in", "ringing"});
    em::RingPopup* ring = Ring(r);
    QVERIFY(ring->isVisible());
    const QPoint moved(1, 1);
    ring->move(moved);
    r.window.FollowChats();
    QApplication::processEvents();
    QCOMPARE(ring->pos(), moved);
    PushCall(r, {"k-2", "c-alice", "p-alice", "out", "accepted"});
    QVERIFY(ring->pos() != moved);
    QVERIFY(!RingButton(r, "messengerRingAnswer")->isVisible());
}

void WindowCallsTest::RouteChipOnlyWithDevicesWhileAccepted() {
    NotesWindow r;
    QVERIFY(OpenAlice(r));
    PushCall(r, {"k-1", "c-alice", "p-alice", "out", "ringing"});
    em::AudioDevices& route = r.core.store.calls.route;
    route.devices = Devices().devices;
    route.speaker = Devices().speaker;
    r.window.FollowChats();
    QApplication::processEvents();
    QVERIFY(!RouteChip(r)->isVisible());
    route = em::AudioDevices{};
    PushCall(r, {"k-1", "c-alice", "p-alice", "out", "accepted"});
    QVERIFY(Named(r, "messengerCallMic")->isVisible());
    QVERIFY(!RouteChip(r)->isVisible());
    FeedDevices(r, Devices());
    QVERIFY(RouteChip(r)->isVisible());
    QCOMPARE(RouteChip(r)->accessibleName(), QStringLiteral("Devices"));
    QCOMPARE(RouteChip(r)->toolTip(), QStringLiteral("Devices"));
}

void WindowCallsTest::RouteChipIsAGear() {
    NotesWindow r;
    QVERIFY(OpenAlice(r));
    PushCall(r, {"k-1", "c-alice", "p-alice", "out", "accepted"});
    em::audio_route::Snapshot devices = Devices();
    FeedDevices(r, devices);
    QCOMPARE(RouteChip(r)->text(), QString(QChar(em::callwidgets::kGear)));
    QVERIFY(RouteChip(r)->styleSheet().contains(QStringLiteral("font-weight: 900")));
    devices.speaker = QString(kBudsId);
    FeedDevices(r, devices);
    QCOMPARE(RouteChip(r)->text(), QString(QChar(em::callwidgets::kGear)));
    QVERIFY(RouteChip(r)->styleSheet().contains(QStringLiteral("font-weight: 900")));
    QCOMPARE(RouteChip(r)->accessibleName(), QStringLiteral("Devices"));
}

void WindowCallsTest::RoutePopupMatrixAndCurrent() {
    using em::theme::Role;
    NotesWindow r;
    QVERIFY(OpenAlice(r));
    PushCall(r, {"k-1", "c-alice", "p-alice", "out", "accepted"});
    FeedDevices(r, Devices());
    QWidget* popup = OpenRoute(r);
    QVERIFY(popup != nullptr && popup->isVisible());
    QCOMPARE(CellNames(popup),
             QStringList({QStringLiteral("Speaker: Built-in Audio"), QStringLiteral("Microphone: Built-in Audio"),
                          QStringLiteral("Speaker: USB Headset"), QStringLiteral("Microphone: USB Headset"),
                          QStringLiteral("Speaker: Buds")}));
    QCOMPARE(CurrentCells(popup), QStringList({QStringLiteral("Speaker: Built-in Audio"),
                                               QStringLiteral("Microphone: Built-in Audio")}));
    for (const QPushButton* cell : RouteCells(popup)) {
        const bool current = cell->property("current").toBool();
        QCOMPARE(cell->styleSheet().contains(QStringLiteral("background-color: ") + RoleColour(Role::FgAccent)),
                 current);
    }
    QVERIFY(popup->findChild<QLabel*>(QStringLiteral("messengerCallRouteNone")) == nullptr);
    em::audio_route::Snapshot devices = Devices();
    devices.devices.clear();
    FeedDevices(r, devices);
    QVERIFY(!RouteChip(r)->isVisible());
}

void WindowCallsTest::RouteCellClickSendsRouteAndStaysOpen() {
    NotesWindow r;
    QVERIFY(OpenAlice(r));
    PushCall(r, {"k-1", "c-alice", "p-alice", "out", "accepted"});
    FeedDevices(r, Devices());
    QPointer<QWidget> popup = OpenRoute(r);
    QVERIFY(popup != nullptr && popup->isVisible());
    MouseClick(Cell(popup, QStringLiteral("Speaker: Buds")));
    QCOMPARE(Last(r).name, QStringLiteral("route"));
    QCOMPARE(Last(r).args.value(QStringLiteral("stream")).toString(), nr::Word(em::calls::kRouteSpk));
    QCOMPARE(Last(r).args.value(QStringLiteral("device")).toString(), QString(kBudsId));
    const em::AudioDevices& route = r.core.store.calls.route;
    QCOMPARE(route.wanted.device, QString(kBudsId));
    QCOMPARE(route.moves, std::uint64_t{1});
    QVERIFY(popup->isVisible());
    QVERIFY(!CurrentCells(popup).contains(QStringLiteral("Speaker: Buds")));
    MouseClick(Cell(popup, QStringLiteral("Microphone: USB Headset")));
    QCOMPARE(Last(r).args.value(QStringLiteral("stream")).toString(), nr::Word(em::calls::kRouteMic));
    QCOMPARE(Last(r).args.value(QStringLiteral("device")).toString(), QString(kHeadsetInId));
    QCOMPARE(route.moves, std::uint64_t{2});
}

void WindowCallsTest::RouteCameraGroupOnAVideoCall() {
    NotesWindow r;
    QVERIFY(OpenAlice(r));
    PushCall(r, {"k-1", "c-alice", "p-alice", "out", "accepted", true});
    FeedDevices(r, Devices());
    QPointer<QWidget> popup = OpenRoute(r);
    QVERIFY(popup != nullptr && popup->isVisible());
    QCOMPARE(popup->findChild<QLabel*>(QStringLiteral("messengerCallRouteTitle"))->text(), QStringLiteral("Devices"));
    const auto* cameras = popup->findChild<QLabel*>(QStringLiteral("messengerCallRouteCameras"));
    QVERIFY(cameras != nullptr);
    QCOMPARE(cameras->text(), QStringLiteral("Video"));
    QCOMPARE(popup->findChild<QLabel*>(QStringLiteral("messengerCallRouteAudio"))->text(), QStringLiteral("Audio"));
    const auto* head = popup->findChild<QLabel*>(QStringLiteral("messengerCallRouteCamerasHead"));
    QVERIFY(head != nullptr);
    QCOMPARE(head->text(), QString(QChar(em::callwidgets::kVideo)));
    QVERIFY(head->isVisible());
    QVERIFY(qAbs(head->geometry().center().y() - cameras->geometry().center().y()) <= 1);
    QVERIFY(qAbs(head->geometry().center().x() -
                 Cell(popup, QStringLiteral("Camera: Integrated Camera"))->geometry().center().x()) <= 1);
    const QStringList names = CellNames(popup);
    QCOMPARE(names.mid(names.size() - 2),
             QStringList({QStringLiteral("Camera: Integrated Camera"), QStringLiteral("Camera: USB Camera")}));
    QVERIFY(CurrentCells(popup).contains(QStringLiteral("Camera: Integrated Camera")));
    MouseClick(Cell(popup, QStringLiteral("Camera: USB Camera")));
    QCOMPARE(Last(r).name, QStringLiteral("route"));
    QCOMPARE(Last(r).args.value(QStringLiteral("stream")).toString(), nr::Word(em::calls::kRouteCam));
    QCOMPARE(Last(r).args.value(QStringLiteral("device")).toString(), QString(kUsbCamId));
    QCOMPARE(r.core.store.calls.route.moves, std::uint64_t{1});
    QVERIFY(popup->isVisible());
}

void WindowCallsTest::RouteCameraGroupFollowsTheCamera() {
    NotesWindow r;
    QVERIFY(OpenAlice(r));
    PushCall(r, {"k-1", "c-alice", "p-alice", "out", "accepted", true});
    FeedDevices(r, Devices());
    QPointer<QWidget> popup = OpenRoute(r);
    QVERIFY(popup != nullptr && popup->isVisible());
    QVERIFY(popup->findChild<QLabel*>(QStringLiteral("messengerCallRouteCameras")) != nullptr);
    PushHaoma(r, haoma::wire::kCallStreamEvent,
              {{QStringLiteral("call_id"), QStringLiteral("k-1")},
               {QStringLiteral("side"), QStringLiteral("cam")},
               {QStringLiteral("type"), QStringLiteral("error")},
               {QStringLiteral("reason"), QStringLiteral("video_capture_reopen")}});
    QApplication::processEvents();
    QVERIFY(r.core.store.calls.videoMuted.contains(QStringLiteral("k-1")));
    QVERIFY(popup != nullptr && popup->isVisible());
    QVERIFY(popup->findChild<QLabel*>(QStringLiteral("messengerCallRouteCameras")) == nullptr);
    for (const QString& name : CellNames(popup)) {
        QVERIFY2(!name.startsWith(QStringLiteral("Camera: ")), qPrintable(name));
    }
}

void WindowCallsTest::RouteCameraGroupHidden_data() {
    QTest::addColumn<bool>("video");
    QTest::addColumn<bool>("failed");
    QTest::addColumn<bool>("off");
    QTest::addColumn<bool>("listed");
    QTest::addColumn<bool>("linked");
    QTest::newRow("audio call") << false << false << false << true << true;
    QTest::newRow("camera failed") << true << true << false << true << true;
    QTest::newRow("camera off") << true << false << true << true << true;
    QTest::newRow("no camera listed") << true << false << false << false << false;
    QTest::newRow("no current camera") << true << false << false << true << false;
}

void WindowCallsTest::RouteCameraGroupHidden() {
    QFETCH(bool, video);
    QFETCH(bool, failed);
    QFETCH(bool, off);
    QFETCH(bool, listed);
    QFETCH(bool, linked);
    NotesWindow r;
    QVERIFY(OpenAlice(r));
    PushCall(r, {"k-1", "c-alice", "p-alice", "out", "accepted", video});
    SearchConnected(r);
    if (off) {
        r.core.store.calls.videoMuted.insert(QStringLiteral("k-1"));
    }
    if (failed) {
        PushHaoma(r, haoma::wire::kCallStreamEvent,
                  {{QStringLiteral("call_id"), QStringLiteral("k-1")},
                   {QStringLiteral("side"), QStringLiteral("cam")},
                   {QStringLiteral("type"), QStringLiteral("error")},
                   {QStringLiteral("reason"), QStringLiteral("video_capture_open")}});
        QApplication::processEvents();
    }
    em::audio_route::Snapshot devices = Devices();
    if (!listed) {
        devices.cameras.clear();
    }
    if (!linked) {
        devices.camera.clear();
    }
    FeedDevices(r, devices);
    QWidget* popup = OpenRoute(r);
    QVERIFY(popup != nullptr && popup->isVisible());
    QVERIFY(popup->findChild<QLabel*>(QStringLiteral("messengerCallRouteCameras")) == nullptr);
    for (const QString& name : CellNames(popup)) {
        QVERIFY2(!name.startsWith(QStringLiteral("Camera: ")), qPrintable(name));
    }
    constexpr qsizetype kAudioCells = 5;
    QCOMPARE(CellNames(popup).size(), kAudioCells);
}

void WindowCallsTest::RouteScrollCountsTheCameras_data() {
    QTest::addColumn<int>("audioLines");
    QTest::addColumn<bool>("scrolls");
    constexpr int kManyLines = 9;
    constexpr int kFewLines = 3;
    QTest::newRow("many lines") << kManyLines << true;
    QTest::newRow("few lines") << kFewLines << false;
}

void WindowCallsTest::RouteScrollCountsTheCameras() {
    QFETCH(int, audioLines);
    QFETCH(bool, scrolls);
    NotesWindow r;
    QVERIFY(OpenAlice(r));
    PushCall(r, {"k-1", "c-alice", "p-alice", "out", "accepted", true});
    em::audio_route::Snapshot devices = Devices();
    devices.devices.clear();
    for (int i = 0; i < audioLines; ++i) {
        const QString n = QString::number(i);
        devices.devices.append({.id = QStringLiteral("card-") + n,
                                .name = QStringLiteral("Speaker ") + n,
                                .kind = nr::Word(em::calls::kKindSpeaker),
                                .out = em::AudioSide{.id = QStringLiteral("sink-") + n, .volume = 1, .mute = false},
                                .in = std::nullopt});
    }
    devices.speaker = QStringLiteral("sink-0");
    FeedDevices(r, devices);
    QWidget* popup = OpenRoute(r);
    QVERIFY(popup != nullptr && popup->isVisible());
    QVERIFY(popup->findChild<QLabel*>(QStringLiteral("messengerCallRouteCameras")) != nullptr);
    QCOMPARE(popup->findChild<QWidget*>(QStringLiteral("messengerCallRouteScroll")) != nullptr, scrolls);
}

void WindowCallsTest::RoutePopupFollowsTheLists() {
    NotesWindow r;
    QVERIFY(OpenAlice(r));
    PushCall(r, {"k-1", "c-alice", "p-alice", "out", "accepted"});
    FeedDevices(r, Devices());
    QWidget* popup = OpenRoute(r);
    QVERIFY(popup != nullptr && popup->isVisible());
    em::audio_route::Snapshot devices = Devices();
    devices.devices.removeLast();
    FeedDevices(r, devices);
    QVERIFY(Cell(popup, QStringLiteral("Speaker: Buds")) == nullptr);
    devices.speaker = QString(kHeadsetOutId);
    FeedDevices(r, devices);
    QCOMPARE(CurrentCells(popup), QStringList({QStringLiteral("Microphone: Built-in Audio"),
                                               QStringLiteral("Speaker: USB Headset")}));
    QVERIFY(popup->isVisible());
}

void WindowCallsTest::RoutePopupClosesWhenTheChipHides() {
    NotesWindow r;
    QVERIFY(OpenAlice(r));
    PushCall(r, {"k-1", "c-alice", "p-alice", "out", "accepted"});
    FeedDevices(r, Devices());
    QPointer<QWidget> popup = OpenRoute(r);
    QVERIFY(popup != nullptr && popup->isVisible());
    FeedDevices(r, em::audio_route::Snapshot{});
    QVERIFY(!RouteChip(r)->isVisible());
    QVERIFY(Gone(popup));
}

void WindowCallsTest::RoutePopupClosesOnATerminalPush() {
    NotesWindow r;
    QVERIFY(OpenAlice(r));
    PushCall(r, {"k-1", "c-alice", "p-alice", "out", "accepted"});
    FeedDevices(r, Devices());
    QPointer<QWidget> popup = OpenRoute(r);
    QVERIFY(popup != nullptr && popup->isVisible());
    PushCall(r, {"k-1", "c-alice", "p-alice", "out", "ended"});
    QVERIFY(Gone(popup));
}

void WindowCallsTest::PillPopupsCloseAtALockAtOnce() {
    for (const bool route : {false, true}) {
        NotesWindow r;
        QVERIFY(OpenAlice(r));
        PushCall(r, {"k-1", "c-alice", "p-alice", "out", "accepted"});
        FeedDevices(r, Devices());
        QPointer<QWidget> popup = route ? OpenRoute(r) : OpenStats(r);
        QVERIFY(popup != nullptr && popup->isVisible());
        Keeper(r, {{QStringLiteral("event"), QStringLiteral("mode_changed")},
                   {QStringLiteral("mode"), QStringLiteral("soft-lock")},
                   {QStringLiteral("reason"), QStringLiteral("person")}});
        QVERIFY2(!popup.isNull() && popup->isHidden(), route ? "route popup" : "stats popup");
    }
}

void WindowCallsTest::RoutePopupCloseButton() {
    NotesWindow r;
    QVERIFY(OpenAlice(r));
    PushCall(r, {"k-1", "c-alice", "p-alice", "out", "accepted"});
    FeedDevices(r, Devices());
    QPointer<QWidget> popup = OpenRoute(r);
    QVERIFY(popup != nullptr && popup->isVisible());
    const qsizetype before = r.sent.size();
    popup->findChild<QPushButton*>(QStringLiteral("messengerCallRouteClose"))->click();
    QVERIFY(Gone(popup));
    QCOMPARE(r.sent.size(), before);
}

void WindowCallsTest::RoutePopupClosesOnEsc() {
    NotesWindow r;
    QVERIFY(OpenAlice(r));
    PushCall(r, {"k-1", "c-alice", "p-alice", "out", "accepted"});
    FeedDevices(r, Devices());
    QPointer<QWidget> popup = OpenRoute(r);
    QVERIFY(popup != nullptr && popup->isVisible());
    const qsizetype before = r.sent.size();
    QTest::keyClick(popup, Qt::Key_Escape);
    QApplication::processEvents();
    QVERIFY(Gone(popup));
    QCOMPARE(r.sent.size(), before);
}

void WindowCallsTest::LevelsCheckShowsTheBars() {
    NotesWindow r;
    QVERIFY(OpenAlice(r));
    PushCall(r, {"k-1", "c-alice", "p-alice", "out", "accepted"});
    FeedDevices(r, Devices());
    QWidget* pill = Named(r, "messengerCallPill");
    QPointer<QWidget> popup = OpenRoute(r);
    auto* check = popup->findChild<QCheckBox*>(QStringLiteral("messengerCallRouteLevels"));
    QVERIFY(check != nullptr && check->isChecked());
    QWidget* levels = Named(r, "messengerCallLevels");
    QVERIFY(levels != nullptr && levels->isVisible());
    const int wide = pill->sizeHint().width();
    MouseClick(check);
    QCOMPARE(r.Count(em::person_actions::kSoundLevels), 1);
    QVERIFY(!r.core.store.calls.showLevels);
    QVERIFY(!check->isChecked());
    QVERIFY(popup->isVisible());
    QVERIFY(!levels->isVisible());
    QVERIFY(pill->sizeHint().width() + levels->width() <= wide);
    MouseClick(check);
    QVERIFY(r.core.store.calls.showLevels);
    QVERIFY(levels->isVisible());
}

void WindowCallsTest::LevelBarSetsTheStreamVolume() {
    NotesWindow r;
    QVERIFY(OpenAlice(r));
    PushCall(r, {"k-1", "c-alice", "p-alice", "out", "accepted"});
    FeedDevices(r, Devices());
    r.core.dispatcher.OnAction(em::Source::Person, em::person_actions::kSoundLevels,
                               {{QStringLiteral("show"), true}});
    QApplication::processEvents();
    QWidget* levels = Named(r, "messengerCallLevels");
    QVERIFY(levels != nullptr && levels->isVisible());
    const QPoint micEnd(levels->width() - 1, levels->height() / 4);
    QTest::mousePress(levels, Qt::LeftButton, {}, micEnd);
    QCOMPARE(Last(r).name, QStringLiteral("audio_volume"));
    QCOMPARE(Last(r).args.value(QStringLiteral("stream")).toString(), nr::Word(em::calls::kRouteMic));
    QCOMPARE(Last(r).args.value(QStringLiteral("volume")).toDouble(), em::calls::kMaxVolume);
    QTest::mouseRelease(levels, Qt::LeftButton, {}, micEnd);
    const QPoint spkStart(0, (levels->height() * 3) / 4);
    QTest::mousePress(levels, Qt::LeftButton, {}, spkStart);
    QCOMPARE(Last(r).args.value(QStringLiteral("stream")).toString(), nr::Word(em::calls::kRouteSpk));
    QCOMPARE(Last(r).args.value(QStringLiteral("volume")).toDouble(), 0.0);
    QTest::mouseMove(levels, QPoint(levels->width() - 1, (levels->height() * 3) / 4));
    QCOMPARE(Last(r).args.value(QStringLiteral("stream")).toString(), nr::Word(em::calls::kRouteSpk));
    QCOMPARE(Last(r).args.value(QStringLiteral("volume")).toDouble(), em::calls::kMaxVolume);
    QTest::mouseRelease(levels, Qt::LeftButton, {}, QPoint(levels->width() - 1, (levels->height() * 3) / 4));
}

void WindowCallsTest::PillAnswersARingingCall() {
    NotesWindow r;
    QVERIFY(OpenAlice(r));
    PushCall(r, {"k-1", "c-alice", "p-alice", "in", "ringing"});
    QWidget* answer = Named(r, "messengerCallAnswer");
    QWidget* end = Named(r, "messengerCallEnd");
    QVERIFY(answer != nullptr && answer->isVisible());
    constexpr int kButtonGap = 18;
    QCOMPARE(answer->x() - (end->x() + end->width()), kButtonGap);
    SearchConnected(r);
    MouseClick(answer);
    QCOMPARE(Last(r).name, QStringLiteral("answer"));
    QCOMPARE(Last(r).args.value(QStringLiteral("call_id")).toString(), QStringLiteral("k-1"));
    PushCall(r, {"k-2", "c-bob", "p-bob", "out", "accepted"});
    QVERIFY(!answer->isVisible());
    NotesWindow out;
    QVERIFY(OpenAlice(out));
    PushCall(out, {"k-3", "c-alice", "p-alice", "out", "ringing"});
    QVERIFY(!Named(out, "messengerCallAnswer")->isVisible());
}

void WindowCallsTest::SystemMuteFillsTheChip() {
    using em::theme::Role;
    NotesWindow r;
    QVERIFY(OpenAlice(r));
    PushCall(r, {"k-1", "c-alice", "p-alice", "out", "accepted"});
    FeedDevices(r, Devices());
    QWidget* mic = Named(r, "messengerCallMic");
    const QString yellow = QStringLiteral("background-color: ") + RoleColour(Role::FgCallPeer);
    QVERIFY(mic->styleSheet().startsWith(QStringLiteral("#messengerCallMic {")));
    QVERIFY(!mic->styleSheet().contains(yellow));
    QVERIFY(!RouteChip(r)->styleSheet().contains(yellow));
    em::audio_route::Snapshot devices = Devices();
    std::optional<em::AudioSide>& in = devices.devices.first().in;
    if (!in.has_value()) {
        QFAIL("Devices()'s first line has no in side");
    }
    in->mute = true;
    FeedDevices(r, devices);
    QVERIFY(mic->styleSheet().contains(yellow));
    QCOMPARE(mic->toolTip(), QStringLiteral("Muted in system"));
    QVERIFY(!mic->styleSheet().contains(QStringLiteral("color: ") + RoleColour(Role::CDanger)));
    QVERIFY(!RouteChip(r)->styleSheet().contains(yellow));
    if (!devices.spkStream.has_value()) {
        QFAIL("Devices() has no spkStream");
    }
    devices.spkStream->mute = true;
    FeedDevices(r, devices);
    QVERIFY(RouteChip(r)->styleSheet().contains(yellow));
    QCOMPARE(RouteChip(r)->toolTip(), QStringLiteral("Muted in system"));
}

void WindowCallsTest::SystemMuteBothInAppAndSystem() {
    NotesWindow r;
    QVERIFY(OpenAlice(r));
    PushCall(r, {"k-1", "c-alice", "p-alice", "out", "accepted"});
    em::audio_route::Snapshot devices = Devices();
    if (!devices.micStream.has_value()) {
        QFAIL("Devices() has no micStream");
    }
    devices.micStream->mute = true;
    FeedDevices(r, devices);
    SearchConnected(r);
    auto* mic = r.window.findChild<QPushButton*>(QStringLiteral("messengerCallMic"));
    mic->click();
    Controlled(r, QStringLiteral("k-1"), QStringLiteral("mute"));
    QCOMPARE(mic->toolTip(), QStringLiteral("Muted in app\nMuted in system"));
}

namespace {
const Area kArea{&MakeArea<WindowCallsTest>};
}  

}  

#include "window_calls_test.moc"
