
#include <QAbstractButton>
#include <QImage>
#include <QJsonObject>
#include <QListView>

#include <chrono>
#include <memory>

#include "src/core/video_frame.h"
#include "src/ui/messenger/call_widgets.h"
#include "src/ui/messenger/chat_view.h"
#include "src/ui/messenger/video_call_view.h"
#include "test/window_messenger_rig.h"
#include "test/window_rig.h"

namespace window_rig {

class WindowVideoTest final : public WindowTest {
    Q_OBJECT

   private slots:
    void OpensAtAcceptedForVideoOnly();
    void OverlayWordsAndThePicture();
    void EscapeMinimizesAndTheScreenButtonReopens();
    void DiscMinimizesAndTheFillReopens();
    void MinimizeStaysAfterTheNextPush();
    void ScreenButtonMovesNothing();
    void TheCallsEndLeavesTheView();
    void ChatSwitchHidesTheView();
    void TimelineBehindTheVideoIsNotSeen();
    void RowClickKeepsTheKeysOnTheView();
    void OpensWhenItsChatIsShownLater();
    void ChatSwitchDropsTheMinimizesPicture();
    void RowUnderTheVideoIsNews();
    void SearchBringsTheTimelineBack();
    void UnmuteShowsNoOldPicture();
    void OwnViewPaintsMirrored();
    void OwnViewWords();
    void OwnUnmuteShowsNoOldPicture();
    void OwnViewFollowsTheShownCall();
    void SyncingAudioUntilASample();
    void SamplePaintsTheMatchingPicture();
};

namespace {

constexpr int kWaitMs = 2000;
constexpr int kSettleMs = 150;
constexpr QRgb kPictureRgb = 0xFF336699;

em::ChatView& View(NotesWindow& r) { return *r.window.findChild<em::ChatView*>(); }

em::VideoCallView& Video(NotesWindow& r) { return *r.window.findChild<em::VideoCallView*>(); }

QAbstractButton* Button(NotesWindow& r, const char* name) {
    return r.window.findChild<QAbstractButton*>(QLatin1StringView(name));
}

QWidget* Pill(NotesWindow& r) { return r.window.findChild<QWidget*>(QStringLiteral("messengerCallPill")); }

void VideoCall(NotesWindow& r, const char* status) { PushCall(r, {"k-1", "c-alice", "p-alice", "out", status, true}); }

void CameraEvent(NotesWindow& r, const QString& type) {
    PushHaoma(r, haoma::wire::kCallStreamEvent,
              {{QStringLiteral("call_id"), QStringLiteral("k-1")},
               {QStringLiteral("side"), QStringLiteral("cam")},
               {QStringLiteral("type"), type}});
}

QImage Flat(QRgb colour = kPictureRgb) {
    QImage image(em::video::kWidth, em::video::kHeight, QImage::Format_RGB32);
    image.fill(colour);
    return image;
}

constexpr qint64 kMs = 1'000'000;
constexpr qint64 kVoicePts = 1000 * kMs;
constexpr qint64 k100Ms = 100 * kMs;
constexpr qint64 k200Ms = 200 * kMs;
constexpr qint64 k600Ms = 600 * kMs;
constexpr int kInPlate = 14;

void Clock(NotesWindow& r, qint64 senderPtsNs = kVoicePts) {
    const auto steady = std::chrono::steady_clock::now().time_since_epoch();
    const qint64 now = std::chrono::duration_cast<std::chrono::nanoseconds>(steady).count();
    PushHaoma(r, haoma::wire::kCallClockSample,
              {{QStringLiteral("call_id"), QStringLiteral("k-1")},
               {QStringLiteral("local_ns"), now},
               {QStringLiteral("sender_pts_ns"), senderPtsNs}});
}

bool Shown(NotesWindow& r) {
    r.window.show();
    return QTest::qWaitForWindowExposed(&r.window) && View(r).VideoShown() && Video(r).isVisible();
}

}  

void WindowVideoTest::OpensAtAcceptedForVideoOnly() {
    NotesWindow r;
    QVERIFY(OpenAlice(r));
    PushCall(r, {"k-0", "c-alice", "p-alice", "out", "accepted"});
    QVERIFY(!View(r).VideoShown());
    PushCall(r, {"k-0", "c-alice", "p-alice", "out", "ended"});
    VideoCall(r, "ringing");
    QVERIFY(!View(r).VideoShown());
    VideoCall(r, "accepted");
    QVERIFY(View(r).VideoShown());
    QCOMPARE(Video(r).CallId(), QStringLiteral("k-1"));
    QVERIFY(!r.window.findChild<QListView*>(QStringLiteral("messengerTimeline"))->isVisibleTo(&View(r)));
}

void WindowVideoTest::OverlayWordsAndThePicture() {
    NotesWindow r;
    em::video::CallFrames frames;
    r.window.SetVideoFrames(&frames);
    QVERIFY(OpenAlice(r));
    VideoCall(r, "accepted");
    QVERIFY(Shown(r));
    QCOMPARE(Video(r).Overlay(), QStringLiteral("Connecting…"));
    auto slot = std::make_shared<em::video::FrameSlot>();
    frames.peer.insert(QStringLiteral("k-1"), slot);
    QVERIFY(QTest::qWaitFor([&r] { return Video(r).Overlay() == QStringLiteral("No video"); }, kWaitMs));
    slot->Put(Flat(), 0);
    Clock(r);
    QVERIFY(QTest::qWaitFor([&r] { return Video(r).Overlay().isEmpty(); }, kWaitMs));
    const QImage grabbed = Video(r).grab().toImage();
    const QPoint middle = Video(r).rect().center();
    QCOMPARE(grabbed.pixel(middle), kPictureRgb);
    CameraEvent(r, QStringLiteral("video_mute"));
    QVERIFY(QTest::qWaitFor([&r] { return Video(r).Overlay() == QStringLiteral("Camera off"); }, kWaitMs));
    QVERIFY(Video(r).grab().toImage().pixel(middle) != kPictureRgb);
    CameraEvent(r, QStringLiteral("video_unmute"));
    slot->Put(Flat(), 0);
    Clock(r);
    QVERIFY(QTest::qWaitFor([&r] { return Video(r).Overlay().isEmpty(); }, kWaitMs));
}

void WindowVideoTest::EscapeMinimizesAndTheScreenButtonReopens() {
    NotesWindow r;
    QVERIFY(OpenAlice(r));
    r.window.activateWindow();
    QVERIFY(QTest::qWaitForWindowActive(&r.window));
    r.window.findChild<QListView*>(QStringLiteral("messengerChats"))->setFocus();
    VideoCall(r, "accepted");
    QVERIFY(Shown(r));
    QAbstractButton* screen = Button(r, "messengerCallScreen");
    QVERIFY(screen != nullptr && !screen->isVisible());
    QVERIFY(QTest::qWaitFor([&r] { return Video(r).hasFocus(); }, kWaitMs));
    QTest::keyClick(QApplication::focusWidget(), Qt::Key_Escape);
    QVERIFY(!View(r).VideoShown());
    QVERIFY(screen->isVisible());
    screen->click();
    QVERIFY(View(r).VideoShown());
    QVERIFY(!screen->isVisible());
}

void WindowVideoTest::DiscMinimizesAndTheFillReopens() {
    NotesWindow r;
    QVERIFY(OpenAlice(r));
    VideoCall(r, "accepted");
    QVERIFY(Shown(r));
    QAbstractButton* disc = Button(r, "messengerVideoMinimize");
    QVERIFY(disc != nullptr && disc->isVisible());
    disc->click();
    QVERIFY(!View(r).VideoShown());
    QWidget* pill = Pill(r);
    QTest::mouseClick(pill, Qt::LeftButton, {}, QPoint(pill->height() / 2, pill->height() / 2));
    QVERIFY(View(r).VideoShown());
}

void WindowVideoTest::MinimizeStaysAfterTheNextPush() {
    NotesWindow r;
    QVERIFY(OpenAlice(r));
    VideoCall(r, "accepted");
    QVERIFY(Shown(r));
    Button(r, "messengerVideoMinimize")->click();
    VideoCall(r, "accepted");
    PushCall(r, {"k-2", "c-bob", "p-bob", "in", "ringing"});
    QVERIFY(!View(r).VideoShown());
}

void WindowVideoTest::ScreenButtonMovesNothing() {
    NotesWindow r;
    QVERIFY(OpenAlice(r));
    VideoCall(r, "accepted");
    QVERIFY(Shown(r));
    QWidget* pill = Pill(r);
    const QRect before = pill->geometry();
    Button(r, "messengerVideoMinimize")->click();
    QApplication::processEvents();
    QVERIFY(Button(r, "messengerCallScreen")->isVisible());
    QCOMPARE(pill->geometry(), before);
}

void WindowVideoTest::TheCallsEndLeavesTheView() {
    NotesWindow r;
    QVERIFY(OpenAlice(r));
    VideoCall(r, "accepted");
    QVERIFY(Shown(r));
    VideoCall(r, "ended");
    QVERIFY(!View(r).VideoShown());
    QVERIFY(r.window.findChild<QListView*>(QStringLiteral("messengerTimeline"))->isVisible());
}

void WindowVideoTest::ChatSwitchHidesTheView() {
    NotesWindow r;
    QVERIFY(OpenAlice(r));
    VideoCall(r, "accepted");
    QVERIFY(Shown(r));
    QVERIFY(ClickChat(r, QStringLiteral("Bob")));
    QVERIFY(!View(r).VideoShown());
    QVERIFY(ClickChat(r, QStringLiteral("Alice")));
    QVERIFY(!View(r).VideoShown());
    Button(r, "messengerCallScreen")->click();
    QVERIFY(View(r).VideoShown());
}

void WindowVideoTest::TimelineBehindTheVideoIsNotSeen() {
    NotesWindow r;
    QVERIFY(OpenAlice(r));
    r.window.show();
    QVERIFY(QTest::qWaitForWindowExposed(&r.window));
    QVERIFY(QTest::qWaitFor([&r] { return r.core.store.timeline.gate.atBottom; }, kWaitMs));
    VideoCall(r, "accepted");
    QVERIFY(View(r).VideoShown());
    QVERIFY(QTest::qWaitFor([&r] { return !r.core.store.timeline.gate.atBottom; }, kWaitMs));
    Button(r, "messengerVideoMinimize")->click();
    QVERIFY(QTest::qWaitFor([&r] { return r.core.store.timeline.gate.atBottom; }, kWaitMs));
}

void WindowVideoTest::RowUnderTheVideoIsNews() {
    NotesWindow r;
    QVERIFY(OpenAlice(r));
    r.window.show();
    QVERIFY(QTest::qWaitForWindowExposed(&r.window));
    VideoCall(r, "accepted");
    QVERIFY(View(r).VideoShown());
    r.core.store.timeline.chats[kStubChatId].rows.append(
        StubRow("text", "in", 0, "under-video", "", Says("A row under the video.")));
    r.window.FollowTimeline();
    QTest::qWait(kSettleMs);
    QVERIFY(!r.core.store.timeline.gate.atBottom);
    QVERIFY(r.core.store.files.inView.isEmpty());
    Button(r, "messengerVideoMinimize")->click();
    QApplication::processEvents();
    QVERIFY(View(r).Unseen());
    QVERIFY(!r.core.store.timeline.gate.atBottom);
}

void WindowVideoTest::SearchBringsTheTimelineBack() {
    NotesWindow r;
    QVERIFY(OpenAlice(r));
    VideoCall(r, "accepted");
    QVERIFY(Shown(r));
    View(r).FocusSearch();
    QVERIFY(!View(r).VideoShown());
}

void WindowVideoTest::UnmuteShowsNoOldPicture() {
    constexpr QRgb kNewRgb = 0xFF996633;
    NotesWindow r;
    em::video::CallFrames frames;
    r.window.SetVideoFrames(&frames);
    auto slot = std::make_shared<em::video::FrameSlot>();
    frames.peer.insert(QStringLiteral("k-1"), slot);
    QVERIFY(OpenAlice(r));
    VideoCall(r, "accepted");
    QVERIFY(Shown(r));
    slot->Put(Flat(), 0);
    Clock(r);
    QVERIFY(QTest::qWaitFor([&r] { return Video(r).Overlay().isEmpty(); }, kWaitMs));
    CameraEvent(r, QStringLiteral("video_mute"));
    QVERIFY(QTest::qWaitFor([&r] { return Video(r).Overlay() == QStringLiteral("Camera off"); }, kWaitMs));
    CameraEvent(r, QStringLiteral("video_unmute"));
    QVERIFY(QTest::qWaitFor([&r] { return Video(r).Overlay() == QStringLiteral("No video"); }, kWaitMs));
    QTest::qWait(kSettleMs);
    QCOMPARE(Video(r).Overlay(), QStringLiteral("No video"));
    QImage fresh(em::video::kWidth, em::video::kHeight, QImage::Format_RGB32);
    fresh.fill(kNewRgb);
    slot->Put(fresh, 0);
    Clock(r);
    QVERIFY(QTest::qWaitFor([&r] { return Video(r).Overlay().isEmpty(); }, kWaitMs));
    QCOMPARE(Video(r).grab().toImage().pixel(Video(r).rect().center()), kNewRgb);
}

void WindowVideoTest::RowClickKeepsTheKeysOnTheView() {
    NotesWindow r;
    QVERIFY(OpenAlice(r));
    r.window.activateWindow();
    QVERIFY(QTest::qWaitForWindowActive(&r.window));
    VideoCall(r, "accepted");
    QVERIFY(Shown(r));
    QVERIFY(ClickChat(r, QStringLiteral("Alice")));
    QVERIFY(QTest::qWaitFor([&r] { return Video(r).hasFocus(); }, kWaitMs));
}

void WindowVideoTest::OpensWhenItsChatIsShownLater() {
    NotesWindow r;
    QVERIFY(OpenAlice(r));
    QVERIFY(ClickChat(r, QStringLiteral("Bob")));
    VideoCall(r, "accepted");
    QVERIFY(!View(r).VideoShown());
    QVERIFY(ClickChat(r, QStringLiteral("Alice")));
    QVERIFY(View(r).VideoShown());
}

void WindowVideoTest::ChatSwitchDropsTheMinimizesPicture() {
    NotesWindow r;
    QVERIFY(OpenAlice(r));
    VideoCall(r, "accepted");
    QVERIFY(Shown(r));
    Button(r, "messengerVideoMinimize")->click();
    QVERIFY(r.window.findChild<QWidget*>(QStringLiteral("messengerVideoGhost")) != nullptr);
    QVERIFY(ClickChat(r, QStringLiteral("Bob")));
    QVERIFY(r.window.findChild<QWidget*>(QStringLiteral("messengerVideoGhost")) == nullptr);
}

void WindowVideoTest::OwnViewPaintsMirrored() {
    constexpr QRgb kLeftRgb = 0xFFCC0000;
    constexpr int kInset = 30;
    NotesWindow r;
    em::video::CallFrames frames;
    r.window.SetVideoFrames(&frames);
    auto own = std::make_shared<em::video::FrameSlot>();
    frames.own.insert(QStringLiteral("k-1"), own);
    QVERIFY(OpenAlice(r));
    VideoCall(r, "accepted");
    QVERIFY(Shown(r));
    QVERIFY(Video(r).OwnWords().isEmpty());
    QImage picture = Flat();
    for (int y = 0; y < picture.height(); ++y) {
        for (int x = 0; x < picture.width() / 2; ++x) {
            picture.setPixel(x, y, kLeftRgb);
        }
    }
    own->Put(picture, 0);
    const QRect box = Video(r).OwnBox();
    const QPoint right(box.right() - kInset, box.center().y());
    const QPoint left(box.left() + kInset, box.center().y());
    QVERIFY(QTest::qWaitFor([&r, right] { return Video(r).grab().toImage().pixel(right) == kLeftRgb; }, kWaitMs));
    QCOMPARE(Video(r).grab().toImage().pixel(left), kPictureRgb);
}

void WindowVideoTest::OwnViewWords() {
    NotesWindow r;
    em::video::CallFrames frames;
    r.window.SetVideoFrames(&frames);
    auto own = std::make_shared<em::video::FrameSlot>();
    frames.own.insert(QStringLiteral("k-1"), own);
    QVERIFY(OpenAlice(r));
    VideoCall(r, "accepted");
    QVERIFY(Shown(r));
    own->Put(Flat(), 0);
    const QPoint middle = Video(r).OwnBox().center();
    QVERIFY(QTest::qWaitFor([&r, middle] { return Video(r).grab().toImage().pixel(middle) == kPictureRgb; }, kWaitMs));
    r.core.store.calls.videoMuted.insert(QStringLiteral("k-1"));
    QCOMPARE(Video(r).OwnWords(), QStringLiteral("Camera off"));
    QVERIFY(QTest::qWaitFor([&r, middle] { return Video(r).grab().toImage().pixel(middle) != kPictureRgb; }, kWaitMs));
    PushHaoma(r, haoma::wire::kCallStreamEvent,
              {{QStringLiteral("call_id"), QStringLiteral("k-1")},
               {QStringLiteral("side"), QStringLiteral("cam")},
               {QStringLiteral("type"), QStringLiteral("error")},
               {QStringLiteral("reason"), QStringLiteral("video_capture_open")}});
    QCOMPARE(Video(r).OwnWords(), QStringLiteral("No camera"));
}

void WindowVideoTest::OwnUnmuteShowsNoOldPicture() {
    constexpr QRgb kNewRgb = 0xFF996633;
    NotesWindow r;
    em::video::CallFrames frames;
    r.window.SetVideoFrames(&frames);
    auto own = std::make_shared<em::video::FrameSlot>();
    frames.own.insert(QStringLiteral("k-1"), own);
    QVERIFY(OpenAlice(r));
    VideoCall(r, "accepted");
    QVERIFY(Shown(r));
    own->Put(Flat(), 0);
    const QPoint middle = Video(r).OwnBox().center();
    QVERIFY(QTest::qWaitFor([&r, middle] { return Video(r).grab().toImage().pixel(middle) == kPictureRgb; }, kWaitMs));
    r.core.store.calls.videoMuted.insert(QStringLiteral("k-1"));
    QVERIFY(QTest::qWaitFor([&r, middle] { return Video(r).grab().toImage().pixel(middle) != kPictureRgb; }, kWaitMs));
    QTest::qWait(kSettleMs);
    r.core.store.calls.videoMuted.remove(QStringLiteral("k-1"));
    QVERIFY(Video(r).OwnWords().isEmpty());
    QTest::qWait(kSettleMs);
    QVERIFY(Video(r).grab().toImage().pixel(middle) != kPictureRgb);
    QImage fresh(em::video::kWidth, em::video::kHeight, QImage::Format_RGB32);
    fresh.fill(kNewRgb);
    own->Put(fresh, 0);
    QVERIFY(QTest::qWaitFor([&r, middle] { return Video(r).grab().toImage().pixel(middle) == kNewRgb; }, kWaitMs));
}

void WindowVideoTest::OwnViewFollowsTheShownCall() {
    constexpr QRgb kOtherRgb = 0xFF996633;
    NotesWindow r;
    em::video::CallFrames frames;
    r.window.SetVideoFrames(&frames);
    auto own = std::make_shared<em::video::FrameSlot>();
    frames.own.insert(QStringLiteral("k-1"), own);
    QVERIFY(OpenAlice(r));
    VideoCall(r, "accepted");
    QVERIFY(Shown(r));
    own->Put(Flat(), 0);
    const QPoint middle = Video(r).OwnBox().center();
    QVERIFY(QTest::qWaitFor([&r, middle] { return Video(r).grab().toImage().pixel(middle) == kPictureRgb; }, kWaitMs));
    auto other = std::make_shared<em::video::FrameSlot>();
    frames.own.insert(QStringLiteral("k-2"), other);
    Video(r).Show(QStringLiteral("k-2"));
    QTest::qWait(kSettleMs);
    QVERIFY(Video(r).grab().toImage().pixel(middle) != kPictureRgb);
    QImage picture(em::video::kWidth, em::video::kHeight, QImage::Format_RGB32);
    picture.fill(kOtherRgb);
    other->Put(picture, 0);
    QVERIFY(QTest::qWaitFor([&r, middle] { return Video(r).grab().toImage().pixel(middle) == kOtherRgb; }, kWaitMs));
}

void WindowVideoTest::SyncingAudioUntilASample() {
    NotesWindow r;
    em::video::CallFrames frames;
    r.window.SetVideoFrames(&frames);
    auto slot = std::make_shared<em::video::FrameSlot>(em::video::kRingFrames);
    frames.peer.insert(QStringLiteral("k-1"), slot);
    QVERIFY(OpenAlice(r));
    VideoCall(r, "accepted");
    QVERIFY(Shown(r));
    slot->Put(Flat(), 0);
    QVERIFY(QTest::qWaitFor([&r] { return Video(r).Overlay() == QStringLiteral("Syncing audio…"); }, kWaitMs));
    const QPoint inPlate = Video(r).rect().center() - QPoint(0, kInPlate);
    QCOMPARE(Video(r).grab().toImage().pixel(inPlate), kPictureRgb);
    Clock(r);
    QVERIFY(QTest::qWaitFor([&r] { return Video(r).Overlay().isEmpty(); }, kWaitMs));
}

void WindowVideoTest::SamplePaintsTheMatchingPicture() {
    constexpr QRgb kNewestRgb = 0xFF996633;
    NotesWindow r;
    em::video::CallFrames frames;
    r.window.SetVideoFrames(&frames);
    auto slot = std::make_shared<em::video::FrameSlot>(em::video::kRingFrames);
    frames.peer.insert(QStringLiteral("k-1"), slot);
    QVERIFY(OpenAlice(r));
    VideoCall(r, "accepted");
    QVERIFY(Shown(r));
    Clock(r, k200Ms);
    slot->Put(Flat(), k100Ms);
    slot->Put(Flat(kNewestRgb), k600Ms);
    QVERIFY(QTest::qWaitFor([&r] { return Video(r).Overlay().isEmpty(); }, kWaitMs));
    QCOMPARE(Video(r).grab().toImage().pixel(Video(r).rect().center()), kPictureRgb);
}

namespace {
const Area kArea{&MakeArea<WindowVideoTest>};
}  

}  

#include "window_video_test.moc"
