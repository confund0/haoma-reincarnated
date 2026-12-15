
#include <QAbstractButton>
#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QContextMenuEvent>
#include <QDateTime>
#include <QDialog>
#include <QDir>
#include <QElapsedTimer>
#include <QImage>
#include <QJsonArray>
#include <QKeyEvent>
#include <QKeySequence>
#include <QLoggingCategory>
#include <QTimer>
#include <QLineEdit>
#include <QListView>
#include <QPainter>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QToolButton>

#include <algorithm>
#include <cstdint>

#include "src/app/browser.h"
#include "src/app/clipboard_owner.h"
#include "src/core/clipboard.h"
#include "src/core/devicelink.h"
#include "src/core/settings_draft.h"
#include "src/ui/messenger/add_contact_page.h"
#include "src/ui/messenger/contacts_tab.h"
#include "src/ui/messenger/emoji_picker.h"
#include "src/ui/messenger/messenger_page.h"
#include "src/ui/messenger/security_dialogs.h"
#include "src/ui/messenger/settings_page.h"
#include "src/ui/passphrase_field.h"
#include "src/ui/theme/apply.h"
#include "src/ui/theme/themes.h"
#include "src/core/inherited.h"
#include "src/core/invitations.h"
#include "src/core/invites.h"
#include "test/call_mocks.h"
#include "test/window_contacts_rig.h"
#include "test/window_invites_rig.h"
#include "test/window_messenger_rig.h"
#include "test/window_rig.h"
#include "test/window_settings_rig.h"

namespace window_rig {

class ShotsTest final : public WindowTest {
    Q_OBJECT

   private slots:
    void MessengerInEveryTheme();
    void CallMocks();
    void Hand();
};

void ShotsTest::MessengerInEveryTheme() {
    const QString dir = qEnvironmentVariable("HAOMA_SHOTS_DIR");
    QVERIFY2(!dir.isEmpty(), "HAOMA_SHOTS_DIR is not set");
    QVERIFY(QDir().mkpath(dir));
    constexpr int kWidth = 1024;
    constexpr int kHeight = 768;
    for (const em::theme::Theme& theme : em::theme::Themes()) {
        const QString id = QString::fromUtf8(theme.id.data(), static_cast<qsizetype>(theme.id.size()));
        NotesWindow r;
        r.window.resize(kWidth, kHeight);
        QVERIFY(Activate(r));
        FillStubs(r);
        OpenMessenger(r);
        QVERIFY(PickTheme(r, id));
        em::theme::Apply(Qapp(), theme, r.core.store.settings.zoom);
        QApplication::processEvents();
        const auto save = [&r, &dir, &id](const QString& suffix) {
            const QImage shot = r.window.grab().toImage();
            const QString path = dir + QStringLiteral("/messenger-") + id + suffix + QStringLiteral(".png");
            return shot.size() == QSize(kWidth, kHeight) && shot.save(path);
        };
        QVERIFY(save({}));
        r.core.store.status.noticeSnoozeRead = true;
        r.core.store.status.passphraseIsDefault = true;
        const auto sendParts = [&r](const QStringList& parts) {
            r.core.dispatcher.OnAction(
                em::Source::System, em::system_events::kMissingParts,
                {{QStringLiteral("parts"), QJsonArray::fromStringList(parts)},
                 {QStringLiteral("os"), QStringLiteral("debian")}});
            QApplication::processEvents();
        };
        sendParts({QStringLiteral("session_manager"), QStringLiteral("emoji_font")});
        r.window.findChild<QToolButton*>(QStringLiteral("messengerStatusLight"))->click();
        QApplication::processEvents();
        QVERIFY(save(QStringLiteral("-status-notices")));
        r.core.store.status.passphraseIsDefault = false;
        sendParts({});
        auto* contacts = r.window.findChild<QToolButton*>(QStringLiteral("messengerContactsButton"));
        QVERIFY(contacts != nullptr);
        contacts->click();
        QApplication::processEvents();
        QVERIFY(save(QStringLiteral("-section")));
        QVERIFY(ClickChat(r, kStubChatName));
        QApplication::processEvents();
        QVERIFY(save(QStringLiteral("-chat")));
        auto* timeline = r.window.findChild<QListView*>(QStringLiteral("messengerTimeline"));
        QVERIFY(timeline != nullptr);
        timeline->scrollToTop();
        QApplication::processEvents();
        QVERIFY(save(QStringLiteral("-chat-top")));
        r.core.store.timeline.chats[kStubChatId].rows.append(
            StubRow("text", "in", 0, "m-new", "", Says("One more thing.")));
        r.window.FollowTimeline();
        QApplication::processEvents();
        QVERIFY(save(QStringLiteral("-chat-unseen")));
        auto* text = r.window.findChild<QPlainTextEdit*>(QStringLiteral("messengerComposeText"));
        QVERIFY(text != nullptr);
        text->setPlainText(QStringLiteral("See you at six.\nI'll bring the map 🗺️\nAnd snacks 😀"));
        QApplication::processEvents();
        QApplication::processEvents();
        QVERIFY(save(QStringLiteral("-chat-compose")));
        r.window.findChild<QToolButton*>(QStringLiteral("messengerComposeEmoji"))->click();
        QApplication::processEvents();
        auto* picker = r.window.findChild<em::EmojiPicker*>();
        QVERIFY(picker != nullptr && picker->isVisible());
        QImage shot = r.window.grab().toImage();
        {
            QPainter painter(&shot);
            painter.drawPixmap(r.window.mapFromGlobal(picker->pos()), picker->grab());
        }
        picker->close();
        QVERIFY(shot.save(dir + QStringLiteral("/messenger-") + id + QStringLiteral("-chat-emoji.png")));
        r.window.findChild<QAbstractButton*>(QStringLiteral("messengerChatCallButton"))->click();
        QApplication::processEvents();
        auto* startCall = r.window.findChild<QWidget*>(QStringLiteral("messengerStartCall"));
        QVERIFY(startCall != nullptr && startCall->isVisible());
        shot = r.window.grab().toImage();
        {
            QPainter painter(&shot);
            painter.drawPixmap(r.window.mapFromGlobal(startCall->pos()), startCall->grab());
        }
        startCall->close();
        QVERIFY(shot.save(dir + QStringLiteral("/messenger-") + id + QStringLiteral("-start-call.png")));
        em::CallEntry call;
        call.callId = QStringLiteral("k-shot");
        call.chatId = kStubChatId;
        call.peerId = QStringLiteral("p-alice");
        call.direction = QStringLiteral("out");
        call.status = QStringLiteral("offered");
        call.modalities = {QStringLiteral("audio")};
        call.startedAt = QDateTime::currentSecsSinceEpoch();
        r.core.store.calls.live.insert(call.callId, call);
        r.window.FollowChats();
        QApplication::processEvents();
        QVERIFY(save(QStringLiteral("-chat-calling")));
        constexpr qint64 kInCallSecs = 42;
        call.status = QStringLiteral("accepted");
        call.startedAt = QDateTime::currentSecsSinceEpoch() - kInCallSecs;
        r.core.store.calls.live.insert(call.callId, call);
        constexpr qint64 kFramesBefore = 2100;
        constexpr qint64 kFramesNow = 2140;
        constexpr double kShotJitterMs = 27.0;
        constexpr double kShotMicJitterMs = 14.2;
        constexpr qint64 kFreshMs = 120;
        constexpr qint64 kWarnAgeMs = 3000;
        const qint64 nowMs = QDateTime::currentMSecsSinceEpoch();
        em::StreamSide mic;
        mic.lastSampleMs = nowMs - kFreshMs;
        mic.framesOut = kFramesNow;
        mic.prevFramesOut = kFramesBefore;
        mic.jitterMs = kShotMicJitterMs;
        mic.hasPrev = true;
        em::StreamSide spk;
        spk.lastSampleMs = nowMs - kFreshMs;
        spk.framesIn = kFramesNow;
        spk.prevFramesIn = kFramesBefore;
        spk.framesOut = kFramesNow;
        spk.jitterMs = kShotJitterMs;
        spk.hasPrev = true;
        r.core.store.calls.streams.insert(call.callId, {.mic = mic, .spk = spk});
        r.window.FollowChats();
        QApplication::processEvents();
        QVERIFY(save(QStringLiteral("-chat-in-call")));
        auto* statsChip = r.window.findChild<QWidget*>(QStringLiteral("messengerCallStatsChip"));
        QVERIFY(statsChip != nullptr && statsChip->isVisible());
        const QPoint chipPoint(1, 1);
        QContextMenuEvent rightClick(QContextMenuEvent::Mouse, chipPoint, statsChip->mapToGlobal(chipPoint));
        QApplication::sendEvent(statsChip, &rightClick);
        QApplication::processEvents();
        auto* stats = r.window.findChild<QWidget*>(QStringLiteral("messengerCallStats"));
        QVERIFY(stats != nullptr && stats->isVisible());
        shot = r.window.grab().toImage();
        {
            QPainter painter(&shot);
            painter.drawPixmap(r.window.mapFromGlobal(stats->pos()), stats->grab());
        }
        stats->close();
        QVERIFY(shot.save(dir + QStringLiteral("/messenger-") + id + QStringLiteral("-call-stats.png")));
        constexpr double kBuiltinOutVolume = 0.4;
        constexpr double kBuiltinInVolume = 0.03;
        constexpr double kUsbOutVolume = 0.1;
        constexpr double kUsbInVolume = 0.02;
        constexpr double kSpkStreamVolume = 0.06;
        em::AudioDevices& route = r.core.store.calls.route;
        route.devices = {{.id = QStringLiteral("alsa_card.pci"),
                          .name = QStringLiteral("Built-in Audio Analog Stereo"),
                          .kind = QStringLiteral("speaker"),
                          .out = em::AudioSide{.id = QStringLiteral("alsa_output.pci-analog-stereo"),
                                               .volume = kBuiltinOutVolume},
                          .in = em::AudioSide{.id = QStringLiteral("alsa_input.pci-analog-stereo"),
                                              .volume = kBuiltinInVolume,
                                              .mute = true}},
                         {.id = QStringLiteral("alsa_card.usb-headset"),
                          .name = QStringLiteral("USB Headset"),
                          .kind = QStringLiteral("headset"),
                          .out = em::AudioSide{.id = QStringLiteral("alsa_output.usb-headset"), .volume = kUsbOutVolume},
                          .in = em::AudioSide{.id = QStringLiteral("alsa_input.usb-headset"), .volume = kUsbInVolume}},
                         {.id = QStringLiteral("bluez_card.shot"),
                          .name = QStringLiteral("WH-1000XM4"),
                          .kind = QStringLiteral("bluetooth"),
                          .out = em::AudioSide{.id = QStringLiteral("bluez_output.shot"), .volume = 1},
                          .in = std::nullopt}};
        route.speaker = QStringLiteral("alsa_output.pci-analog-stereo");
        route.mic = QStringLiteral("alsa_input.pci-analog-stereo");
        route.spkStream = em::StreamVolume{.volume = kSpkStreamVolume, .mute = false};
        route.micStream = em::StreamVolume{.volume = 1, .mute = false};
        r.core.store.calls.showLevels = true;
        r.window.FollowChats();
        QApplication::processEvents();
        QVERIFY(save(QStringLiteral("-chat-in-call-route")));
        auto* routeChip = r.window.findChild<QAbstractButton*>(QStringLiteral("messengerCallRouteChip"));
        QVERIFY(routeChip != nullptr && routeChip->isVisible());
        routeChip->click();
        QApplication::processEvents();
        auto* routePopup = r.window.findChild<QWidget*>(QStringLiteral("messengerCallRoute"));
        QVERIFY(routePopup != nullptr && routePopup->isVisible());
        shot = r.window.grab().toImage();
        {
            QPainter painter(&shot);
            painter.drawPixmap(r.window.mapFromGlobal(routePopup->pos()), routePopup->grab());
        }
        routePopup->close();
        QVERIFY(shot.save(dir + QStringLiteral("/messenger-") + id + QStringLiteral("-call-route.png")));
        route = em::AudioDevices{};
        r.core.store.calls.showLevels = false;
        call.modalities = {QStringLiteral("audio"), QStringLiteral("video")};
        r.core.store.calls.live.insert(call.callId, call);
        r.core.store.calls.muted.insert(call.callId);
        spk.lastSampleMs = QDateTime::currentMSecsSinceEpoch() - kWarnAgeMs;
        r.core.store.calls.streams.insert(call.callId, {.mic = mic, .spk = spk});
        r.window.FollowChats();
        QApplication::processEvents();
        QVERIFY(save(QStringLiteral("-chat-in-call-video-muted")));
        r.core.store.calls.muted.clear();
        r.core.store.calls.streams.clear();
        call.modalities = {QStringLiteral("audio")};
        r.core.store.calls.live.clear();
        call.callId = QStringLiteral("k-ring");
        call.chatId = QStringLiteral("c-bob");
        call.peerId = QStringLiteral("p-bob");
        call.direction = QStringLiteral("in");
        call.status = QStringLiteral("ringing");
        r.core.store.calls.live.insert(call.callId, call);
        r.window.FollowChats();
        QApplication::processEvents();
        QVERIFY(save(QStringLiteral("-ring")));
        r.core.store.calls.live.clear();
        r.window.FollowChats();
        auto* page = r.window.findChild<em::MessengerPage*>();
        QVERIFY(page != nullptr);
        page->OpenDetails(kStubChatId);
        auto* nick = r.window.findChild<QLineEdit*>(QStringLiteral("detailsNick"));
        QVERIFY(nick != nullptr);
        QTest::keyClicks(nick, QStringLiteral("me here"));
        QApplication::processEvents();
        QVERIFY(save(QStringLiteral("-details")));
        auto* contactsTab = r.window.findChild<em::ContactsTab*>();
        QVERIFY(contactsTab != nullptr);
        r.window.findChild<QToolButton*>(QStringLiteral("messengerContactsButton"))->click();
        QApplication::processEvents();
        QVERIFY(save(QStringLiteral("-contacts")));
        contactsTab->OpenPage(QStringLiteral("p-dave"));
        r.core.store.contacts.fingerprint.state = em::ContactFingerprint::State::Ready;
        r.core.store.contacts.fingerprint.hex =
            QStringLiteral("05a1b2c3d4e5f60718293a4b5c6d7e8f90a1b2c3d4e5f60718293a4b5c6d7e8f90");
        r.window.FollowChats();
        QTest::keyClicks(r.window.findChild<QLineEdit*>(QStringLiteral("contactAlias")), QStringLiteral(" B."));
        r.window.findChild<QCheckBox*>(QStringLiteral("contactRisks"))->setChecked(true);
        QApplication::processEvents();
        QVERIFY(save(QStringLiteral("-contact")));
        contactsTab->ShowList();
        {
            em::InheritedPairing& pairing = r.core.store.contacts.inherited;
            ApplyStubInherited(pairing);
            pairing.states.insert(StubErin(), em::PairState::Failed);
            pairing.details.insert(StubErin(), em::inherited::ExplainOffer(QStringLiteral("self_check_failed")).Lines());
            pairing.states.insert(StubGus(), em::PairState::Offering);
            pairing.queue = QStringList{StubGus()};
            pairing.note = QStringLiteral("pairing with 1 contact(s), one at a time…");
            r.window.FollowChats();
            QApplication::processEvents();
            QVERIFY(save(QStringLiteral("-linked")));
            constexpr qint64 kTenMinutes = 600;
            const qint64 until = QDateTime::currentSecsSinceEpoch() + kTenMinutes;
            em::OfferedToMe& offered = r.core.store.invites.offered;
            offered.rows = {{.msgId = QStringLiteral("m-kim"), .label = QStringLiteral("kim"), .expiresAt = until,
                             .state = QStringLiteral("live")},
                            {.msgId = QStringLiteral("m-lee"), .label = {}, .expiresAt = until,
                             .state = QStringLiteral("live")}};
            offered.outcome = em::AcceptOutcome{
                .ok = false,
                .lines = em::invitations::ExplainAccept(QStringLiteral("rendezvous_unreachable")).Lines(),
                .torSlow = true};
            r.core.store.session.haomaConnected = true;
            r.window.FollowInvites();
            QApplication::processEvents();
            QVERIFY(save(QStringLiteral("-invitations")));
            r.core.store.session.haomaConnected = false;
            offered = {};
            r.window.FollowInvites();
            pairing = {};
            r.window.FollowChats();
        }
        {
            const QStringList words = QStringLiteral("acid bolt cleat dent fable gown junky").split(QLatin1Char(' '));
            const qint64 now = QDateTime::currentSecsSinceEpoch();
            constexpr qint64 kHour = 3600;
            constexpr qint64 kFiveMinutes = 300;
            em::InvitesPart& invites = r.core.store.invites;
            invites.live = {
                {.handleId = QStringLiteral("a1b2c3d4e5"), .alias = QStringLiteral("Bob"), .words = words,
                 .ready = true, .expiresAt = now + kHour, .probeNote = {}},
                {.handleId = QStringLiteral("f6a7b8c9d0"), .alias = {}, .words = words, .ready = true,
                 .expiresAt = now + kHour - kFiveMinutes, .probeNote = QStringLiteral("probe-timeout")},
                {.handleId = QStringLiteral("e1f2a3b4c5"), .alias = {}, .words = words, .ready = false,
                 .expiresAt = now + kHour, .probeNote = {}},
            };
            invites.ended = {
                {.handleId = QStringLiteral("h1"), .alias = QStringLiteral("Carol"),
                 .outcome = em::InviteOutcome::Paired, .peerId = QStringLiteral("9f8e7d6c5b4a"),
                 .nick = QStringLiteral("carol"), .reason = {}, .at = now - kFiveMinutes},
                {.handleId = QStringLiteral("h2"), .alias = {}, .outcome = em::InviteOutcome::Failed,
                 .peerId = {}, .nick = {}, .reason = QStringLiteral("timeout"), .at = now - kHour},
                {.handleId = QStringLiteral("h3"), .alias = {}, .outcome = em::InviteOutcome::Cancelled,
                 .peerId = {}, .nick = {}, .reason = {}, .at = now - (3 * kHour)},
            };
            invites.join.words = words.join(QLatin1Char(' '));
            invites.join.error = QString::fromUtf8(em::invites::kJoinTorSlow);
            r.core.store.settings.selfNickIsDefault = true;
            r.core.store.contacts.fresh.insert(r.core.store.contacts.rows.first().id);
            r.window.findChild<QToolButton*>(QStringLiteral("messengerAddContactButton"))->click();
            r.window.FollowInvites();
            r.window.FollowSelf();
            r.window.FollowChats();
            QApplication::processEvents();
            QVERIFY(save(QStringLiteral("-add-contact")));
            auto* addContact = r.window.findChild<em::AddContactPage*>();
            QVERIFY(addContact != nullptr);
            addContact->Show(em::AddContactPage::Form::Accept);
            QApplication::processEvents();
            QVERIFY(save(QStringLiteral("-add-contact-accept")));
            addContact->Show(em::AddContactPage::Form::Invite);
            invites.live.clear();
            invites.ended.clear();
            invites.join = {};
            r.core.store.settings.selfNickIsDefault = false;
            r.core.store.contacts.fresh.clear();
            r.window.FollowInvites();
            r.window.FollowSelf();
            r.window.FollowChats();
        }
        em::SettingsPage* settings = OpenSettings(r);
        QVERIFY(settings != nullptr);
        const QList<QPushButton*> items = settings->findChildren<QPushButton*>(QStringLiteral("settingsSectionItem"));
        const auto item = [&items](em::settings_draft::Section section) {
            return items.at(std::ranges::find(em::settings_draft::kSections, section) -
                            em::settings_draft::kSections.begin());
        };
        QCOMPARE(items.size(), static_cast<qsizetype>(em::settings_draft::kSections.size()));
        item(em::settings_draft::Section::ChatDefaults)->click();
        auto* levels = settings->findChild<QComboBox*>(QStringLiteral("settingsLevels"));
        QVERIFY(levels != nullptr);
        emit levels->activated(levels->findText(QStringLiteral("1h")));
        QApplication::processEvents();
        QVERIFY(save(QStringLiteral("-settings-chat")));
        item(em::settings_draft::Section::Appearance)->click();
        QApplication::processEvents();
        QVERIFY(save(QStringLiteral("-settings-look")));
        item(em::settings_draft::Section::Security)->click();
        for (QComboBox* box : settings->findChildren<QComboBox*>(QStringLiteral("settingsChoice"))) {
            if (box->property("key").toString() == QStringLiteral("idle_action")) {
                emit box->activated(box->findText(QStringLiteral("hard-lock")));
            }
        }
        settings->findChild<QPushButton*>(QStringLiteral("settingsAction"))->setFocus(Qt::TabFocusReason);
        QApplication::processEvents();
        QVERIFY(save(QStringLiteral("-settings-security")));
        settings->findChild<QPushButton*>(QStringLiteral("settingsRevert"))->click();
        const auto dialog = [&settings, &dir, &id](const QString& label, const QString& suffix) {
            for (QPushButton* button : settings->findChildren<QPushButton*>(QStringLiteral("settingsAction"))) {
                if (button->text() == label) {
                    button->click();
                }
            }
            em::SecurityDialog* open = settings->OpenSecurityDialog();
            if (open == nullptr) {
                return false;
            }
            if (auto* current = open->findChild<em::PassphraseField*>(QStringLiteral("securityCurrent"))) {
                QTest::keyClicks(current, QStringLiteral("7896"));
                QTest::keyClicks(open->findChild<em::PassphraseField*>(QStringLiteral("securityNew")), QStringLiteral("12"));
                QTest::keyClicks(open->findChild<em::PassphraseField*>(QStringLiteral("securityRepeat")),
                                 QStringLiteral("1"));
            } else {
                open->findChild<QPushButton*>(QStringLiteral("securityCancel"))->setFocus(Qt::TabFocusReason);
            }
            QApplication::processEvents();
            const bool saved =
                open->grab().toImage().save(dir + QStringLiteral("/messenger-") + id + suffix + QStringLiteral(".png"));
            open->reject();
            QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
            return saved;
        };
        QVERIFY(dialog(QStringLiteral("Change PIN…"), QStringLiteral("-security-pin")));
        QVERIFY(dialog(QStringLiteral("Change passphrase…"), QStringLiteral("-security-pass")));
        QVERIFY(dialog(QStringLiteral("Unlock keys…"), QStringLiteral("-security-keys")));
        item(em::settings_draft::Section::Files)->click();
        QApplication::processEvents();
        QVERIFY(save(QStringLiteral("-settings-files")));
        item(em::settings_draft::Section::Tor)->click();
        QApplication::processEvents();
        QVERIFY(save(QStringLiteral("-settings-tor")));
        item(em::settings_draft::Section::Advanced)->click();
        QApplication::processEvents();
        QVERIFY(save(QStringLiteral("-settings-advanced")));
        item(em::settings_draft::Section::LinkedDevices)->click();
        r.core.store.linkedDevices.devices = QList<em::LinkedDevice>{};
        settings->FollowLinked();
        QApplication::processEvents();
        QVERIFY(save(QStringLiteral("-settings-linked")));
        {
            const auto peers = r.core.store.contacts.rows;
            const auto chats = r.core.store.chats.rows;
            r.core.store.contacts.rows.clear();
            r.core.store.chats.rows.clear();
            settings->FollowLinked();
            QApplication::processEvents();
            QVERIFY(save(QStringLiteral("-settings-linked-fresh")));
            r.core.store.contacts.rows = peers;
            r.core.store.chats.rows = chats;
        }
        {
            em::LinkRun run;
            run.id = 1;
            run.phase = em::LinkPhase::Working;
            run.busy = true;
            run.myPin = QStringLiteral("1234");
            run.otherPin = QStringLiteral("5678");
            run.handleId = QStringLiteral("h-shots");
            run.words = QStringLiteral("acid bolt cleat dent fable gown junky").split(QLatin1Char(' '));
            run.wordsReleased = true;
            run.log = {{.text = QString::fromUtf8(em::devicelink::kOfferPublishing), .outcome = em::LinkOutcome::Done},
                       {.text = QString::fromUtf8(em::devicelink::kOfferWaitingForJoin)},
                       {.text = QString::fromUtf8(em::devicelink::kProbeReachable), .aside = true}};
            r.core.store.linkedDevices.run = run;
        }
        settings->FollowLinked();
        QApplication::processEvents();
        QVERIFY(save(QStringLiteral("-settings-linked-run")));
        r.core.store.linkedDevices.run.reset();
        {
            const QString bob = QStringLiteral("peer-bob-0123456789");
            em::LinkedDevicesPart& part = r.core.store.linkedDevices;
            part.devices = QList<em::LinkedDevice>{{.peerId = bob, .linkedAt = QDateTime::currentSecsSinceEpoch()}};
            part.guard = em::DestroyGuard{.set = false, .saltHeld = {bob}, .waiting = {}};
            part.action.peerId = bob;
            part.action.note = QString::fromUtf8(em::devicelink::kVerifyAccepted);
            part.action.noteKind = em::LinkedActionKind::Verify;
            settings->FollowLinked();
            settings->findChild<QCheckBox*>(QStringLiteral("linkRisks"))->click();
            QApplication::processEvents();
            QVERIFY(save(QStringLiteral("-settings-linked-card")));
            settings->findChild<QPushButton*>(QStringLiteral("linkDestroy"))->click();
            QApplication::processEvents();
            auto* destroy = settings->findChild<QDialog*>(QStringLiteral("linkPinDialog"));
            QVERIFY(destroy != nullptr);
            QTest::keyClicks(destroy->findChild<QLineEdit*>(QStringLiteral("linkDialogPin")), QStringLiteral("87"));
            QApplication::processEvents();
            QVERIFY(destroy->grab().toImage().save(dir + QStringLiteral("/messenger-") + id +
                                                   QStringLiteral("-linked-destroy.png")));
            destroy->reject();
            QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
            constexpr qint64 kHoldSeconds = qint64{5} * 3600;
            part.devices = QList<em::LinkedDevice>{};
            part.guard = em::DestroyGuard{
                .set = true,
                .saltHeld = {},
                .waiting = em::DestroyWaiting{.peerId = bob,
                                              .deadline = QDateTime::currentSecsSinceEpoch() + kHoldSeconds,
                                              .startedAt = QDateTime::currentSecsSinceEpoch()}};
            part.action.note = QString::fromUtf8(em::devicelink::kDestroySentNoAnswer);
            part.action.noteKind = em::LinkedActionKind::Destroy;
            settings->FollowLinked();
            QApplication::processEvents();
            QVERIFY(save(QStringLiteral("-settings-linked-waiting")));
            part.guard.reset();
            part.action = em::LinkedAction{};
        }
        settings->FollowLinked();
        item(em::settings_draft::Section::Tor)->click();
        for (QPushButton* button : settings->findChildren<QPushButton*>(QStringLiteral("settingsAction"))) {
            if (button->text() == QStringLiteral("Change password override…")) {
                button->click();
            }
        }
        em::SecurityDialog* tor = settings->OpenSecurityDialog();
        QVERIFY(tor != nullptr);
        QTest::keyClicks(tor->findChild<em::PassphraseField*>(QStringLiteral("securityNew")), QStringLiteral("pass"));
        QApplication::processEvents();
        QVERIFY(tor->grab().toImage().save(dir + QStringLiteral("/messenger-") + id +
                                           QStringLiteral("-tor-password.png")));
        tor->reject();
        QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
        item(em::settings_draft::Section::Notifications)->click();
        for (QCheckBox* box : settings->findChildren<QCheckBox*>(QStringLiteral("settingsSwitch"))) {
            if (box->property("key").toString() == QStringLiteral("notify_show_body")) {
                box->click();
            }
        }
        QApplication::processEvents();
        QVERIFY(save(QStringLiteral("-settings")));
        settings->findChild<QPushButton*>(QStringLiteral("settingsSave"))->click();
        AnswerKeeper(r, em::keeper::kWriteSettings,
                     {{QStringLiteral("ok"), false},
                      {QStringLiteral("code"), QStringLiteral("invalid_value")},
                      {QStringLiteral("bad_fields"), QJsonObject{{QStringLiteral("notify_show_body"), QStringLiteral("invalid_value")},
                                                                 {QStringLiteral("threat_profile"), QStringLiteral("invalid_value")}}}});
        QApplication::processEvents();
        QVERIFY(save(QStringLiteral("-settings-refused")));
    }
}

void ShotsTest::CallMocks() {
    const QString dir = qEnvironmentVariable("HAOMA_SHOTS_DIR");
    QVERIFY2(!dir.isEmpty(), "HAOMA_SHOTS_DIR is not set");
    QVERIFY(QDir().mkpath(dir));
    const std::array<const em::theme::Theme*, 2> themes{&em::theme::DefaultTheme(),
                                                         &em::theme::FindTheme(QStringLiteral("light_grey"))};
    for (const em::theme::Theme* themePtr : themes) {
        const em::theme::Theme& theme = *themePtr;
        const QString id = QString::fromUtf8(theme.id.data(), static_cast<qsizetype>(theme.id.size()));
        em::theme::Apply(Qapp(), theme, 1.0);
        int n = 1;
        const auto save = [&dir, &id, &n](const QString& name, QWidget* widget) {
            widget->show();
            QApplication::processEvents();
            const QImage shot = widget->grab().toImage();
            const QString path = dir + QStringLiteral("/calls-") + id + QStringLiteral("-") +
                                 QString::number(n++) + QStringLiteral("-") + name + QStringLiteral(".png");
            const bool ok = shot.save(path);
            widget->close();
            delete widget;
            return ok;
        };
        const call_mocks::PillColours pill = call_mocks::Pill(theme);
        QVERIFY(save(QStringLiteral("header-idle"), call_mocks::BuildHeader(theme, nullptr, {})));
        QVERIFY(save(QStringLiteral("header-calling"),
                     call_mocks::BuildHeader(theme, &pill, {QStringLiteral("Calling…"), false, false, false})));
        QVERIFY(save(QStringLiteral("header-audio"),
                     call_mocks::BuildHeader(theme, &pill, {QStringLiteral("00:42"), true, false, false})));
        QVERIFY(save(QStringLiteral("header-audio-muted"),
                     call_mocks::BuildHeader(theme, &pill, {QStringLiteral("00:42"), true, true, false})));
        QVERIFY(save(QStringLiteral("header-video"),
                     call_mocks::BuildHeader(theme, &pill, {QStringLiteral("03:15"), true, false, true})));
        QVERIFY(save(QStringLiteral("start-call-menu"), call_mocks::BuildStartCallMenu(theme)));
        QVERIFY(save(QStringLiteral("ring-audio"), call_mocks::BuildRingDialog(theme, false)));
        QVERIFY(save(QStringLiteral("ring-video"), call_mocks::BuildRingDialog(theme, true)));
        QVERIFY(save(QStringLiteral("audio-route"), call_mocks::BuildAudioRoute(theme)));
        QVERIFY(save(QStringLiteral("stats-sheet"), call_mocks::BuildStatsSheet(theme)));
        QVERIFY(save(QStringLiteral("video-call"), call_mocks::BuildVideoCall(theme, false)));
        QVERIFY(save(QStringLiteral("video-call-camera-off"), call_mocks::BuildVideoCall(theme, true)));
        QVERIFY(save(QStringLiteral("chat-row"), call_mocks::BuildChatRow(theme, false)));
        QVERIFY(save(QStringLiteral("chat-row-in-call"), call_mocks::BuildChatRow(theme, true)));
        QVERIFY(save(QStringLiteral("call-chip"), call_mocks::BuildCallChip(theme)));
        QVERIFY(save(QStringLiteral("call-history"), call_mocks::BuildCallHistory(theme)));
        QVERIFY(save(QStringLiteral("settings-advanced"), call_mocks::BuildSettingsAdvanced()));
    }
}

namespace {

Q_LOGGING_CATEGORY(lcHand, "haoma.hand")

class HandProbe final : public QObject {
   public:
    HandProbe() {
        clock_.start();
        connect(&tick_, &QTimer::timeout, this, [this] {
            const qint64 now = clock_.elapsed();
            if (now - last_ > kStallMs) {
                qCDebug(lcHand) << "stall: the event loop ran nothing for" << (now - last_) << "ms";
            }
            last_ = now;
        });
        tick_.start(kTickMs);
        QCoreApplication::instance()->installEventFilter(this);
    }

   protected:
    bool eventFilter(QObject* watched, QEvent* event) override {
        const auto* key = dynamic_cast<const QKeyEvent*>(event);
        if (key != nullptr && (event->type() == QEvent::KeyPress || event->type() == QEvent::KeyRelease) &&
            watched->isWidgetType()) {
            const Seen seen{event->type(), key->timestamp(), key->keyCombination()};
            if (seen != last_seen_) {
                last_seen_ = seen;
                qCDebug(lcHand).noquote()
                    << (event->type() == QEvent::KeyPress ? "key press" : "key release")
                    << QKeySequence(key->keyCombination()).toString() << "to" << watched->metaObject()->className()
                    << watched->objectName() << "auto-repeat" << key->isAutoRepeat();
            }
        }
        return false;
    }

   private:
    struct Seen {
        QEvent::Type type = QEvent::None;
        quint64 time = 0;
        QKeyCombination keys;
        bool operator==(const Seen&) const = default;
    };
    static constexpr int kTickMs = 50;
    static constexpr qint64 kStallMs = 300;
    QElapsedTimer clock_;
    QTimer tick_;
    qint64 last_ = 0;
    Seen last_seen_;
};

}  

void ShotsTest::Hand() {
    if (qEnvironmentVariable("HAOMA_HAND") != QStringLiteral("1")) {
        QSKIP("HAOMA_HAND is not 1");
    }
    const HandProbe probe;
    NotesWindow r;
    QVERIFY(OpenAlice(r));
    const QString id = qEnvironmentVariable("HAOMA_HAND_THEME");
    const em::theme::Theme& theme = id.isEmpty() ? em::theme::DefaultTheme() : em::theme::FindTheme(id);
    QVERIFY(PickTheme(r, QString::fromUtf8(theme.id.data(), static_cast<qsizetype>(theme.id.size()))));
    Drawn drawn;
    DrawSettings(r, drawn);
    SearchConnected(r);
    Welcome(r);
    qsizetype answered = r.core.outbox.haoma.size();
    SettingsStub settings;
    em::ClipboardOwner clipboard(em::clipboard::kClearAfter,
                                 [&r] { r.core.System(em::system_events::kClipboardTimer); });
    std::uint64_t copies = 0;
    std::uint64_t clears = 0;
    std::uint64_t opens = 0;
    ContactsStub contacts;
    InvitesStub invites;
    constexpr int kTick = 100;
    constexpr int kContactsEvery = 15;
    constexpr int kPairingEvery = em::inherited::kTimerMs / kTick;
    int ticks = 0;
    while (r.window.isVisible()) {
        QTest::qWait(kTick);
        ++ticks;
        AnswerSearches(r, answered);
        if (ticks % kContactsEvery == 0) {
            AnswerContacts(r, contacts);
            AnswerInvites(r, invites);
        }
        if (ticks % kPairingEvery == 0) {
            r.core.dispatcher.OnAction(em::Source::System, em::system_events::kPairingTimer,
                                       {{QStringLiteral("now"), QDateTime::currentSecsSinceEpoch()}});
        }
        AnswerSettings(r, settings);
        if (r.core.store.clipboard.clears != clears) {
            clears = r.core.store.clipboard.clears;
            clipboard.Clear();
        }
        if (r.core.store.clipboard.copies != copies) {
            copies = r.core.store.clipboard.copies;
            clipboard.Put({.text = r.core.store.clipboard.text,
                           .html = r.core.store.clipboard.html,
                           .image = r.core.store.clipboard.image});
        }
        if (r.core.store.links.opens != opens) {
            opens = r.core.store.links.opens;
            em::OpenLink(r.core.store.links.opened, r.core.store.links.browser);
        }
        DrawSettings(r, drawn);
    }
}

namespace {
const Area kArea{&MakeArea<ShotsTest>};
}  

}  

#include "shots_test.moc"
