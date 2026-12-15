
#include <QBuffer>
#include <QDialog>
#include <QImageWriter>
#include <QJsonArray>
#include <QListView>

#include <algorithm>
#include <string_view>

#include "src/ui/messenger/image_viewer.h"
#include "src/ui/messenger/contacts_tab.h"
#include "src/ui/messenger/search_bar.h"
#include "src/ui/messenger/timeline_list.h"
#include "test/window_messenger_rig.h"
#include "test/window_rig.h"

namespace window_rig {

class WindowImagesTest final : public WindowTest {
    Q_OBJECT

   private slots:
    void PictureDrawsInlineWithItsCaption();
    void ClickOpensTheViewerAndEscAndALockClose();
    void ScrollReportsTheRowsInView();
    void ReopenedChatAsksForItsPictures();
    void ViewerClosesOnAPictureClickAndOnTheScrim();
    void ViewerPanelIsThePictureAndItsMargin();
    void PageShortcutsDoNothingUnderAPopup();
};

namespace {

constexpr qint64 kPictureMinutesAgo = 1;
constexpr qint64 kFillerMinutesAgo = 2;
constexpr int kFillers = 30;
constexpr int kPictureWide = 400;
constexpr int kPictureHigh = 200;
constexpr int kFileSize = 2048;
constexpr int kInset = 4;
constexpr QRgb kFill = 0xff3366ccU;

QListView& Timeline(NotesWindow& r) { return *r.window.findChild<QListView*>(QStringLiteral("messengerTimeline")); }
const em::BubbleDelegate& Bubbles(NotesWindow& r) {
    return *qobject_cast<const em::BubbleDelegate*>(Timeline(r).itemDelegate());
}

const Sent* LastSent(const NotesWindow& r, std::string_view action) {
    for (auto it = r.sent.crbegin(); it != r.sent.crend(); ++it) {
        if (it->name == nr::Word(action)) {
            return &*it;
        }
    }
    return nullptr;
}

qsizetype SentCount(const NotesWindow& r, std::string_view action) {
    return std::count_if(r.sent.cbegin(), r.sent.cend(), [action](const Sent& s) { return s.name == nr::Word(action); });
}

QJsonObject LastOut(NotesWindow& r, std::string_view type) {
    QJsonObject last;
    for (const QJsonObject& frame : r.core.outbox.haoma) {
        if (frame.value(QStringLiteral("type")).toString() == nr::Word(type)) {
            last = frame;
        }
    }
    return last;
}

void Reply(NotesWindow& r, std::string_view type, const QString& id, const QJsonObject& payload) {
    const QJsonObject frame{
        {QStringLiteral("type"), nr::Word(type)}, {QStringLiteral("id"), id}, {QStringLiteral("payload"), payload}};
    r.core.dispatcher.OnHaomaFrame(QJsonDocument(frame).toJson(QJsonDocument::Compact));
    QApplication::processEvents();
}

QByteArray Png() {
    QImage image(kPictureWide, kPictureHigh, QImage::Format_RGB32);
    image.fill(kFill);
    QByteArray bytes;
    QBuffer buffer(&bytes);
    buffer.open(QIODevice::WriteOnly);
    QImageWriter(&buffer, "png").write(image);
    return bytes;
}

QJsonObject PictureReady() {
    return {{QStringLiteral("bytes_b64"), QString::fromLatin1(Png().toBase64())},
            {QStringLiteral("sniffed_mime"), QStringLiteral("image/png")},
            {QStringLiteral("mime_matches"), true}};
}

em::ChatTimeline PictureTimeline() {
    em::ChatTimeline chat = StubTimeline();
    for (int i = 0; i < kFillers; ++i) {
        const QByteArray msgId = QByteArrayLiteral("t-") + QByteArray::number(i);
        chat.rows.append(StubRow("text", "in", kFillerMinutesAgo, msgId.constData(), "", Says("A line.")));
    }
    chat.rows.append(StubRow("file", "in", kPictureMinutesAgo, "f-pic", "",
                             {{QStringLiteral("name"), QStringLiteral("photo.png")},
                              {QStringLiteral("size"), kFileSize},
                              {QStringLiteral("mime"), QStringLiteral("image/png")},
                              {QStringLiteral("state"), QStringLiteral("ready")},
                              {QStringLiteral("caption"), QStringLiteral("At the lake")}}));
    return chat;
}

int RowOf(NotesWindow& r, const QString& msgId) {
    const auto* model = qobject_cast<const em::TimelineModel*>(Timeline(r).model());
    for (int row = 0; row < model->rowCount(); ++row) {
        if (model->At(row).msgId == msgId) {
            return row;
        }
    }
    return -1;
}

QString ImageAt(NotesWindow& r, const QPoint& pos) {
    return Bubbles(r).ImageAt(Timeline(r).font(), RowOf(r, QStringLiteral("f-pic")), pos);
}

QRect PictureBubble(NotesWindow& r) {
    return Bubbles(r).BubblePlace(Timeline(r).font(), RowOf(r, QStringLiteral("f-pic")));
}

bool OpenPictures(NotesWindow& r) {
    SearchConnected(r);
    return OpenAlice(r, PictureTimeline());
}

bool OpenWithPicture(NotesWindow& r) {
    if (!OpenPictures(r)) {
        return false;
    }
    QApplication::processEvents();
    const QJsonObject out = LastOut(r, haoma::wire::kImageStream);
    if (out.value(QStringLiteral("payload")).toObject().value(QStringLiteral("msg_id")).toString() !=
        QStringLiteral("f-pic")) {
        return false;
    }
    Reply(r, haoma::wire::kImageStreamReady, out.value(QStringLiteral("id")).toString(), PictureReady());
    return r.core.store.files.images.contains(QStringLiteral("f-pic"));
}

em::ImageViewer* Viewer(NotesWindow& r) {
    auto* viewer = r.window.findChild<em::ImageViewer*>(QStringLiteral("messengerImageViewer"));
    return viewer != nullptr && viewer->isVisible() ? viewer : nullptr;
}

bool ClickPicture(NotesWindow& r) {
    QListView& list = Timeline(r);
    const QModelIndex index = list.model()->index(RowOf(r, QStringLiteral("f-pic")), 0);
    list.scrollTo(index);
    QApplication::processEvents();
    const QPoint inRow = PictureBubble(r).topLeft() + QPoint(kInset * 3, kInset * 2);
    if (ImageAt(r, inRow) != QStringLiteral("f-pic")) {
        return false;
    }
    QTest::mouseClick(list.viewport(), Qt::LeftButton, {}, inRow + list.visualRect(index).topLeft());
    QApplication::processEvents();
    return Viewer(r) != nullptr;
}

bool BackToWindow(NotesWindow& r) {
    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    r.window.activateWindow();
    return QTest::qWaitForWindowActive(&r.window);
}

}  

void WindowImagesTest::PictureDrawsInlineWithItsCaption() {
    NotesWindow r;
    QVERIFY(OpenPictures(r));
    QApplication::processEvents();
    const QListView& list = Timeline(r);
    const int row = RowOf(r, QStringLiteral("f-pic"));
    QStyleOptionViewItem option;
    option.font = list.font();
    const int stripHeight = Bubbles(r).sizeHint(option, list.model()->index(row, 0)).height();
    QVERIFY(ImageAt(r, PictureBubble(r).topLeft() + QPoint(kInset * 3, kInset * 2)).isEmpty());
    const QJsonObject out = LastOut(r, haoma::wire::kImageStream);
    QVERIFY(!out.isEmpty());
    Reply(r, haoma::wire::kImageStreamReady, out.value(QStringLiteral("id")).toString(), PictureReady());
    QVERIFY(r.core.store.files.images.contains(QStringLiteral("f-pic")));
    const QRect bubble = PictureBubble(r);
    QVERIFY(Bubbles(r).sizeHint(option, list.model()->index(row, 0)).height() > stripHeight);
    QCOMPARE(ImageAt(r, bubble.topLeft() + QPoint(kInset * 3, kInset * 2)), QStringLiteral("f-pic"));
    QVERIFY(ImageAt(r, QPoint(bubble.left() + (kInset * 3), bubble.bottom() - kInset)).isEmpty());
}

void WindowImagesTest::ClickOpensTheViewerAndEscAndALockClose() {
    NotesWindow r;
    QVERIFY(OpenWithPicture(r));
    QVERIFY(ClickPicture(r));
    const Sent* asked = LastSent(r, em::person_actions::kViewImage);
    QVERIFY(asked != nullptr);
    QCOMPARE(asked->args.value(QStringLiteral("msg_id")).toString(), QStringLiteral("f-pic"));
    QVERIFY(asked->args.value(QStringLiteral("max_side")).toInt() > 0);
    const QJsonObject out = LastOut(r, haoma::wire::kImageStream);
    QCOMPARE(out.value(QStringLiteral("id")).toString(), r.core.store.files.view.requestId);
    Reply(r, haoma::wire::kImageStreamReady, out.value(QStringLiteral("id")).toString(), PictureReady());
    QVERIFY(!r.core.store.files.view.image.isNull());
    QTest::keyClick(Viewer(r), Qt::Key_Escape);
    QApplication::processEvents();
    QVERIFY(Viewer(r) == nullptr);
    QCOMPARE(SentCount(r, em::person_actions::kCloseImage), 1);
    QVERIFY(r.core.store.files.view.msgId.isEmpty());
    QVERIFY(BackToWindow(r));
    QVERIFY(ClickPicture(r));
    Keeper(r, {{QStringLiteral("event"), QStringLiteral("mode_changed")},
               {QStringLiteral("mode"), QStringLiteral("soft-lock")},
               {QStringLiteral("reason"), QStringLiteral("person")}});
    QApplication::processEvents();
    QVERIFY(Viewer(r) == nullptr);
    QVERIFY(r.core.store.files.view.msgId.isEmpty());
    QVERIFY(BackToWindow(r));
}

void WindowImagesTest::ScrollReportsTheRowsInView() {
    NotesWindow r;
    QVERIFY(OpenPictures(r));
    QApplication::processEvents();
    const Sent* first = LastSent(r, em::person_actions::kTimelineInView);
    QVERIFY(first != nullptr);
    const QJsonArray bottom = first->args.value(QStringLiteral("msg_ids")).toArray();
    QVERIFY(bottom.contains(QStringLiteral("f-pic")));
    QCOMPARE(r.core.store.files.inView.size(), bottom.size());
    Timeline(r).verticalScrollBar()->setValue(0);
    QApplication::processEvents();
    const QJsonArray top = LastSent(r, em::person_actions::kTimelineInView)->args.value(QStringLiteral("msg_ids")).toArray();
    QVERIFY(!top.contains(QStringLiteral("f-pic")));
    QVERIFY(top.contains(QStringLiteral("m1")));
    QVERIFY(r.core.store.files.inView.contains(QStringLiteral("m1")));
}

namespace {

bool AskedAgain(NotesWindow& r, qsizetype reports, qsizetype streams) {
    const QList<QJsonObject> asked = HaomaFrames(r, haoma::wire::kImageStream);
    return SentCount(r, em::person_actions::kTimelineInView) > reports && asked.size() > streams &&
           asked.last().value(QStringLiteral("payload")).toObject().value(QStringLiteral("msg_id")).toString() ==
               QStringLiteral("f-pic");
}

}  

void WindowImagesTest::ReopenedChatAsksForItsPictures() {
    NotesWindow r;
    QVERIFY(OpenPictures(r));
    QApplication::processEvents();
    QCOMPARE(HaomaFrames(r, haoma::wire::kImageStream).size(), 1);
    QVERIFY(ClickChat(r, QStringLiteral("Bob")));
    QApplication::processEvents();
    qsizetype reports = SentCount(r, em::person_actions::kTimelineInView);
    qsizetype streams = HaomaFrames(r, haoma::wire::kImageStream).size();
    QVERIFY(ClickChat(r, kStubChatName));
    QApplication::processEvents();
    QVERIFY(AskedAgain(r, reports, streams));
    QVERIFY(r.core.store.files.inView.contains(QStringLiteral("f-pic")));
    Keeper(r, {{QStringLiteral("event"), QStringLiteral("mode_changed")},
               {QStringLiteral("mode"), QStringLiteral("soft-lock")},
               {QStringLiteral("reason"), QStringLiteral("idle")}});
    QApplication::processEvents();
    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    reports = SentCount(r, em::person_actions::kTimelineInView);
    streams = HaomaFrames(r, haoma::wire::kImageStream).size();
    OpenMessenger(r);
    QApplication::processEvents();
    QVERIFY(ClickChat(r, kStubChatName));
    QApplication::processEvents();
    QVERIFY(AskedAgain(r, reports, streams));
}

namespace {

em::ImageViewer* ViewerWithPicture(NotesWindow& r) {
    if (!OpenWithPicture(r) || !ClickPicture(r)) {
        return nullptr;
    }
    const QJsonObject out = LastOut(r, haoma::wire::kImageStream);
    Reply(r, haoma::wire::kImageStreamReady, out.value(QStringLiteral("id")).toString(), PictureReady());
    return Viewer(r);
}

bool ContactsShown(NotesWindow& r) {
    const auto* contacts = r.window.findChild<em::ContactsTab*>();
    return contacts != nullptr && contacts->isVisible();
}

constexpr int kScrimInset = 2;
constexpr double kViewerMargin = 1.12;
constexpr double kPageShare = 0.9;
constexpr int kBigWide = 6000;
constexpr int kBigHigh = 3000;
constexpr int kBigAspect = 2;
constexpr int kRounding = 2;

}  

void WindowImagesTest::ViewerClosesOnAPictureClickAndOnTheScrim() {
    NotesWindow r;
    em::ImageViewer* viewer = ViewerWithPicture(r);
    QVERIFY(viewer != nullptr);
    QTest::mouseClick(viewer->Panel(), Qt::LeftButton, {}, viewer->Panel()->rect().center());
    QApplication::processEvents();
    QVERIFY(Viewer(r) == nullptr);
    QCOMPARE(SentCount(r, em::person_actions::kCloseImage), 1);
    QVERIFY(BackToWindow(r));
    QVERIFY(ClickPicture(r));
    viewer = Viewer(r);
    QVERIFY(viewer != nullptr);
    QVERIFY(!viewer->Panel()->geometry().contains(QPoint(kScrimInset, kScrimInset)));
    QTest::mousePress(viewer, Qt::LeftButton, {}, QPoint(kScrimInset, kScrimInset));
    QApplication::processEvents();
    QVERIFY(Viewer(r) == nullptr);
    QCOMPARE(SentCount(r, em::person_actions::kCloseImage), 2);
    QVERIFY(BackToWindow(r));
}

void WindowImagesTest::ViewerPanelIsThePictureAndItsMargin() {
    NotesWindow r;
    em::ImageViewer* viewer = ViewerWithPicture(r);
    QVERIFY(viewer != nullptr);
    QCOMPARE(viewer->Panel()->size(), (QSizeF(kPictureWide, kPictureHigh) * kViewerMargin).toSize());
    QImage big(kBigWide, kBigHigh, QImage::Format_RGB32);
    big.fill(kFill);
    viewer->ShowImage(big);
    QApplication::processEvents();
    const QSize page = viewer->parentWidget()->size();
    const QSize panel = viewer->Panel()->size();
    QVERIFY(panel.width() <= qRound(page.width() * kPageShare));
    QVERIFY(panel.height() <= qRound(page.height() * kPageShare));
    QVERIFY(panel.width() >= qRound(page.width() * kPageShare) - kRounding);
    QVERIFY(qAbs(panel.width() - (panel.height() * kBigAspect)) <= kRounding);
    QTest::keyClick(viewer, Qt::Key_Escape);
    QVERIFY(BackToWindow(r));
}

void WindowImagesTest::PageShortcutsDoNothingUnderAPopup() {
    NotesWindow r;
    em::ImageViewer* viewer = ViewerWithPicture(r);
    QVERIFY(viewer != nullptr);
    QVERIFY(!ContactsShown(r));
    QTest::keyClick(&r.window, Qt::Key_F, Qt::ControlModifier);
    QTest::keyClick(&r.window, Qt::Key_2, Qt::ControlModifier);
    QApplication::processEvents();
    auto* bar = r.window.findChild<em::SearchBar*>();
    QVERIFY(bar == nullptr || bar->isHidden());
    QVERIFY(!ContactsShown(r));
    QVERIFY(Viewer(r) != nullptr);
    QTest::keyClick(viewer, Qt::Key_Escape);
    QVERIFY(BackToWindow(r));
    QTest::keyClick(&r.window, Qt::Key_F, Qt::ControlModifier);
    bar = r.window.findChild<em::SearchBar*>();
    QVERIFY(bar != nullptr && !bar->isHidden());
    QTest::keyClick(&r.window, Qt::Key_2, Qt::ControlModifier);
    QVERIFY(ContactsShown(r));
}

namespace {

const Area kArea{&MakeArea<WindowImagesTest>};

}  

}  

#include "window_images_test.moc"
