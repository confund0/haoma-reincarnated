
#include <QAbstractButton>
#include <QBuffer>
#include <QClipboard>
#include <QContextMenuEvent>
#include <QDialogButtonBox>
#include <QDir>
#include <QDropEvent>
#include <QFile>
#include <QFileInfo>
#include <QMimeData>
#include <QUrl>
#include <QFileDialog>
#include <QImage>
#include <QImageWriter>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QListView>
#include <QMenu>
#include <QPlainTextEdit>
#include <QPointer>
#include <QPushButton>
#include <QTemporaryDir>
#include <QToolButton>

#include <sys/stat.h>

#include <memory>
#include <string_view>

#include "src/core/bubble_text.h"
#include "src/ui/messenger/attach_dialog.h"
#include "src/ui/messenger/paste_dir.h"
#include "src/ui/messenger/timeline_list.h"
#include "test/window_messenger_rig.h"
#include "test/window_rig.h"

namespace window_rig {

class WindowSendFileTest final : public WindowTest {
    Q_OBJECT

   private slots:
    void AttachRules();
    void PlusOpensTheFileDialogOnlyWithAnEmptyBox();
    void WordsForAPictureAndAPdf();
    void ToggleOnlyForABigPicture();
    void MetadataLineForATiff();
    void CancelSendsNothing();
    void SendGoesToTheChatItWasOpenedFor();
    void LockClosesBothDialogs();
    void StripSendingThenFailed();
    void PendingStripOpensNoMenu();
    void NonRegularPickOpensNoDialog();
    void SentReachesTheStatusBar();
    void PastedImageOpensTheAttachPopup();
    void TextBesideAnImagePastesTheText();
    void PastedFileOpensWithItsPath();
    void DroppedFileIsACopy();
    void PasteGoesAfterFileSentOrCancel();
    void EnterInTheCaptionSends();
    void TabStaysInThePanelAndReturnPressesCancel();
    void FocusGoesToTheBoxAfterAPick();
};

namespace {

namespace attach = em::attach;

constexpr int kSmallSide = 8;
constexpr QRgb kFill = 0xff3366ccU;
constexpr qsizetype kPadding = 600'000;
constexpr qint64 kHalfMegabyte = 500'000;
constexpr qint64 kMegabyte = 1'000'000;
constexpr int kSmallEdge = 1000;
constexpr int kSmallOther = 800;
constexpr int kBigEdge = 3840;
constexpr int kBigOther = 2160;
constexpr qint64 kStripOnlyBytes = 950'000;
constexpr qint64 kQuarterBytes = 250'000;
constexpr int kInset = 2;
constexpr double kSmallEstimate = 0.95;
constexpr qsizetype kTiffBody = 64;

QByteArray SmallPng() {
    QImage image(kSmallSide, kSmallSide, QImage::Format_RGB32);
    image.fill(kFill);
    QByteArray bytes;
    QBuffer buffer(&bytes);
    buffer.open(QIODevice::WriteOnly);
    QImageWriter(&buffer, "png").write(image);
    return bytes;
}

QString Write(const QTemporaryDir& dir, std::string_view name, const QByteArray& bytes) {
    const QString path =
        dir.path() + QLatin1Char('/') + QString::fromUtf8(name.data(), static_cast<qsizetype>(name.size()));
    QFile file(path);
    if (file.open(QIODevice::WriteOnly)) {
        file.write(bytes);
    }
    return path;
}

qsizetype SentCount(const NotesWindow& r, std::string_view action) {
    qsizetype count = 0;
    for (const Sent& sent : r.sent) {
        count += sent.name == nr::Word(action) ? 1 : 0;
    }
    return count;
}

const Sent* LastSent(const NotesWindow& r, std::string_view action) {
    for (auto it = r.sent.crbegin(); it != r.sent.crend(); ++it) {
        if (it->name == nr::Word(action)) {
            return &*it;
        }
    }
    return nullptr;
}

QString LastOut(NotesWindow& r, std::string_view type) {
    QString id;
    for (const QJsonObject& frame : r.core.outbox.haoma) {
        if (frame.value(QStringLiteral("type")).toString() == nr::Word(type)) {
            id = frame.value(QStringLiteral("id")).toString();
        }
    }
    return id;
}

void Reply(NotesWindow& r, std::string_view type, const QString& id, const QJsonObject& payload) {
    const QJsonObject frame{
        {QStringLiteral("type"), nr::Word(type)}, {QStringLiteral("id"), id}, {QStringLiteral("payload"), payload}};
    r.core.dispatcher.OnHaomaFrame(QJsonDocument(frame).toJson(QJsonDocument::Compact));
    QApplication::processEvents();
}

bool BackToWindow(NotesWindow& r) {
    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    r.window.activateWindow();
    return QTest::qWaitForWindowActive(&r.window);
}

template <typename T>
T* Shown(NotesWindow& r, const char* name) {
    for (T* widget : r.window.findChildren<T*>(QString::fromLatin1(name))) {
        if (widget->isVisible()) {
            return widget;
        }
    }
    return nullptr;
}

bool OpenChat(NotesWindow& r) {
    if (!OpenAlice(r)) {
        return false;
    }
    SearchConnected(r);
    return true;
}

void ClickPlus(NotesWindow& r) {
    r.window.findChild<QToolButton*>(QStringLiteral("messengerComposeSend"))->click();
    QApplication::processEvents();
}

em::AttachDialog* Pick(NotesWindow& r, const QString& path) {
    ClickPlus(r);
    QFileDialog* dialog = Shown<QFileDialog>(r, "fileAttachDialog");
    if (dialog == nullptr) {
        return nullptr;
    }
    emit dialog->fileSelected(path);
    dialog->reject();
    QApplication::processEvents();
    return Shown<em::AttachDialog>(r, "attachDialog");
}

QString Text(QWidget* dialog, const char* name) {
    const auto* label = dialog->findChild<QLabel*>(QString::fromLatin1(name));
    return label == nullptr ? QStringLiteral("(none)") : label->text();
}

QPushButton* Toggle(QWidget* dialog) { return dialog->findChild<QPushButton*>(QStringLiteral("attachSizeToggle")); }

QLabel& StatusWords(NotesWindow& r) { return *r.window.findChild<QLabel*>(QStringLiteral("messengerStatusWords")); }

QStringList Rows(NotesWindow& r) {
    const auto* model = qobject_cast<const em::TimelineModel*>(
        r.window.findChild<QListView*>(QStringLiteral("messengerTimeline"))->model());
    QStringList rows;
    for (int row = 0; row < model->rowCount(); ++row) {
        rows.append(model->data(model->index(row, 0), Qt::DisplayRole).toString());
    }
    return rows;
}

QMenu* RightClickLast(NotesWindow& r) {
    r.window.findChild<QListView*>(QStringLiteral("messengerChats"))->setFocus();
    auto& list = *r.window.findChild<QListView*>(QStringLiteral("messengerTimeline"));
    const int row = list.model()->rowCount() - 1;
    const QModelIndex index = list.model()->index(row, 0);
    list.scrollTo(index, QAbstractItemView::PositionAtCenter);
    QApplication::processEvents();
    const auto& bubbles = *qobject_cast<const em::BubbleDelegate*>(list.itemDelegate());
    const QPoint pos =
        bubbles.BubblePlace(list.font(), row).translated(list.visualRect(index).topLeft()).topLeft() + QPoint(kInset, kInset);
    QWidget* viewport = list.viewport();
    QTest::mouseMove(r.window.windowHandle(), viewport->mapTo(&r.window, pos));
    QContextMenuEvent event(QContextMenuEvent::Mouse, pos, viewport->mapToGlobal(pos));
    QApplication::sendEvent(viewport, &event);
    QApplication::processEvents();
    for (QWidget* widget : QApplication::topLevelWidgets()) {
        auto* menu = qobject_cast<QMenu*>(widget);
        if (menu != nullptr && menu->isVisible() && menu->objectName() == QStringLiteral("messengerBubbleMenu")) {
            return menu;
        }
    }
    return nullptr;
}

QString FailedLineOfLast(NotesWindow& r) {
    const auto* model = qobject_cast<const em::TimelineModel*>(
        r.window.findChild<QListView*>(QStringLiteral("messengerTimeline"))->model());
    return model->FailedLineAt(model->rowCount() - 1);
}

}  

void WindowSendFileTest::AttachRules() {
    for (const char* mime : {"image/jpeg", "image/png", "image/webp"}) {
        QVERIFY2(attach::Compressible(QString::fromLatin1(mime)), mime);
        QVERIFY2(!attach::KeepsMetadata(QString::fromLatin1(mime)), mime);
        QVERIFY2(attach::ShowsToggle(QString::fromLatin1(mime), kHalfMegabyte), mime);
        QVERIFY2(!attach::ShowsToggle(QString::fromLatin1(mime), kHalfMegabyte - 1), mime);
    }
    for (const char* mime : {"image/tiff", "image/heic", "image/avif", "image/gif"}) {
        QVERIFY2(!attach::Compressible(QString::fromLatin1(mime)), mime);
        QVERIFY2(attach::KeepsMetadata(QString::fromLatin1(mime)), mime);
        QVERIFY2(!attach::ShowsToggle(QString::fromLatin1(mime), kMegabyte), mime);
    }
    for (const char* mime : {"application/pdf", "text/plain", ""}) {
        QVERIFY2(!attach::KeepsMetadata(QString::fromLatin1(mime)), mime);
        QVERIFY2(!attach::ShowsToggle(QString::fromLatin1(mime), kMegabyte), mime);
    }
    QCOMPARE(attach::EstimateBytes(kMegabyte, QSize(kSmallEdge, kSmallOther)), std::optional<qint64>(kStripOnlyBytes));
    QCOMPARE(attach::EstimateBytes(kMegabyte, QSize(kBigOther, kBigEdge)), std::optional<qint64>(kQuarterBytes));
    QCOMPARE(attach::EstimateBytes(0, QSize(kSmallEdge, kSmallOther)), std::nullopt);
    QCOMPARE(attach::EstimateBytes(kMegabyte, QSize()), std::nullopt);
    QCOMPARE(attach::ExtensionLabel(QStringLiteral("report.pdf")), QStringLiteral("PDF"));
    QCOMPARE(attach::ExtensionLabel(QStringLiteral("archive.tar.gzipped")), QStringLiteral("GZIPP"));
    QCOMPARE(attach::ExtensionLabel(QStringLiteral("README")), QStringLiteral("FILE"));
    QCOMPARE(attach::ExtensionLabel(QStringLiteral(".hidden")), QStringLiteral("FILE"));
    QCOMPARE(attach::ExtensionLabel(QStringLiteral("dot.")), QStringLiteral("FILE"));
    QCOMPARE(attach::SubtitleOf({.mime = QStringLiteral("image/png"), .size = kMegabyte, .estimate = kQuarterBytes,
                                 .compressed = true}),
             QStringLiteral("~") + em::bubble::HumanBytes(kQuarterBytes) + QStringLiteral(" · image/png"));
    QCOMPARE(attach::SubtitleOf({.mime = QStringLiteral("image/png"), .size = kMegabyte, .estimate = kQuarterBytes,
                                 .compressed = false}),
             em::bubble::HumanBytes(kMegabyte) + QStringLiteral(" · image/png"));
    QCOMPARE(attach::SubtitleOf({.mime = {}, .size = kMegabyte, .estimate = std::nullopt, .compressed = true}),
             em::bubble::HumanBytes(kMegabyte) + QStringLiteral(" · unknown"));
}

void WindowSendFileTest::PlusOpensTheFileDialogOnlyWithAnEmptyBox() {
    NotesWindow r;
    QVERIFY(OpenChat(r));
    ClickPlus(r);
    QPointer<QFileDialog> dialog = Shown<QFileDialog>(r, "fileAttachDialog");
    QVERIFY(dialog != nullptr);
    QVERIFY(dialog->testOption(QFileDialog::DontUseNativeDialog));
    QCOMPARE(dialog->fileMode(), QFileDialog::ExistingFile);
    QCOMPARE(dialog->acceptMode(), QFileDialog::AcceptOpen);
    QCOMPARE(dialog->windowModality(), Qt::WindowModal);
    dialog->reject();
    QVERIFY(BackToWindow(r));
    QVERIFY(dialog.isNull());
    r.window.findChild<QPlainTextEdit*>(QStringLiteral("messengerComposeText"))->setPlainText(QStringLiteral("hi"));
    QApplication::processEvents();
    ClickPlus(r);
    QVERIFY(Shown<QFileDialog>(r, "fileAttachDialog") == nullptr);
    QCOMPARE(SentCount(r, em::person_actions::kSendFile), 0);
}

void WindowSendFileTest::WordsForAPictureAndAPdf() {
    const QByteArray png = SmallPng();
    const QByteArray pdf("%PDF-1.4\n%\xe2\xe3\xcf\xd3\n1 0 obj\n<<>>\nendobj\ntrailer\n<<>>\n%%EOF\n");
    {
        NotesWindow r;
        QVERIFY(OpenChat(r));
        em::AttachDialog* dialog = Pick(r, Write(TestDir(), "dot.png", png));
        QVERIFY(dialog != nullptr);
        QCOMPARE(dialog->accessibleName(), kStubChatName);
        QCOMPARE(Text(dialog, "attachTitle"), kStubChatName);
        QCOMPARE(Text(dialog, "attachName"), QStringLiteral("dot.png"));
        QCOMPARE(Text(dialog, "attachDetails"),
                 QStringLiteral("~") +
                     em::bubble::HumanBytes(static_cast<qint64>(static_cast<double>(png.size()) * kSmallEstimate)) +
                     QStringLiteral(" · image/png"));
        QVERIFY(!dialog->findChild<QLabel*>(QStringLiteral("attachPicture"))->pixmap().isNull());
        QVERIFY(!Toggle(dialog)->isVisible());
        QCOMPARE(Text(dialog, "attachMetadata"), QStringLiteral("(none)"));
        QCOMPARE(dialog->findChild<QPlainTextEdit*>(QStringLiteral("attachCaption"))->placeholderText(),
                 QStringLiteral("Add a caption…"));
        QCOMPARE(dialog->findChild<QPushButton*>(QStringLiteral("attachSend"))->text(),
                 QStringLiteral("Send attachment"));
        dialog->Close();
        QVERIFY(BackToWindow(r));
    }
    NotesWindow r;
    QVERIFY(OpenChat(r));
    em::AttachDialog* dialog = Pick(r, Write(TestDir(), "minutes.pdf", pdf));
    QVERIFY(dialog != nullptr);
    QCOMPARE(Text(dialog, "attachPicture"), QStringLiteral("PDF"));
    QCOMPARE(Text(dialog, "attachDetails"), em::bubble::HumanBytes(pdf.size()) + QStringLiteral(" · application/pdf"));
    QVERIFY(!Toggle(dialog)->isVisible());
    QCOMPARE(Text(dialog, "attachMetadata"), QStringLiteral("(none)"));
    dialog->Close();
    QVERIFY(BackToWindow(r));
}

void WindowSendFileTest::ToggleOnlyForABigPicture() {
    NotesWindow r;
    QVERIFY(OpenChat(r));
    em::AttachDialog* dialog = Pick(r, Write(TestDir(), "big.png", SmallPng() + QByteArray(kPadding, '\0')));
    QVERIFY(dialog != nullptr);
    QPushButton* toggle = Toggle(dialog);
    QVERIFY(toggle->isVisible());
    QCOMPARE(toggle->text(), QStringLiteral("size: compressed (click for original)"));
    QVERIFY(Text(dialog, "attachDetails").startsWith(QLatin1Char('~')));
    toggle->click();
    QCOMPARE(toggle->text(), QStringLiteral("size: original (click for compressed)"));
    QVERIFY(!Text(dialog, "attachDetails").startsWith(QLatin1Char('~')));
    dialog->findChild<QPushButton*>(QStringLiteral("attachSend"))->click();
    QVERIFY(BackToWindow(r));
    const Sent* sent = LastSent(r, em::person_actions::kSendFile);
    QVERIFY(sent != nullptr);
    QCOMPARE(sent->args.value(QStringLiteral("compressed")).toBool(true), false);
}

void WindowSendFileTest::MetadataLineForATiff() {
    NotesWindow r;
    QVERIFY(OpenChat(r));
    em::AttachDialog* dialog = Pick(r, Write(TestDir(), "scan.tif", QByteArray("II*\0", 4) + QByteArray(kTiffBody, '\0')));
    QVERIFY(dialog != nullptr);
    QCOMPARE(Text(dialog, "attachMetadata"),
             QStringLiteral("This picture keeps its metadata (place, time, camera). Remove it before sending if it is "
                            "sensitive."));
    QCOMPARE(Text(dialog, "attachPicture"), QStringLiteral("TIF"));
    QVERIFY(!Toggle(dialog)->isVisible());
    dialog->Close();
    QVERIFY(BackToWindow(r));
}

void WindowSendFileTest::CancelSendsNothing() {
    NotesWindow r;
    QVERIFY(OpenChat(r));
    QPointer<em::AttachDialog> dialog = Pick(r, Write(TestDir(), "dot.png", SmallPng()));
    QVERIFY(dialog != nullptr);
    dialog->Close();
    QVERIFY(BackToWindow(r));
    QVERIFY(dialog.isNull());
    QCOMPARE(SentCount(r, em::person_actions::kSendFile), 0);
    QVERIFY(LastOut(r, haoma::wire::kSendFile).isEmpty());
}

void WindowSendFileTest::SendGoesToTheChatItWasOpenedFor() {
    NotesWindow r;
    QVERIFY(OpenChat(r));
    em::AttachDialog* dialog = Pick(r, Write(TestDir(), "dot.png", SmallPng()));
    QVERIFY(dialog != nullptr);
    r.core.dispatcher.OnAction(em::Source::Person, em::person_actions::kSelectChat,
                               {{QStringLiteral("chat_id"), QStringLiteral("c-bob")}});
    QApplication::processEvents();
    dialog->findChild<QPlainTextEdit*>(QStringLiteral("attachCaption"))->setPlainText(QStringLiteral(" hello "));
    dialog->findChild<QPushButton*>(QStringLiteral("attachSend"))->click();
    QVERIFY(BackToWindow(r));
    QCOMPARE(SentCount(r, em::person_actions::kSendFile), 1);
    const Sent* sent = LastSent(r, em::person_actions::kSendFile);
    QCOMPARE(sent->args.value(QStringLiteral("chat_id")).toString(), kStubChatId);
    QCOMPARE(sent->args.value(QStringLiteral("caption")).toString(), QStringLiteral(" hello "));
    QVERIFY(!LastOut(r, haoma::wire::kSendFile).isEmpty());
}

void WindowSendFileTest::LockClosesBothDialogs() {
    for (const char* name : {"fileAttachDialog", "attachDialog"}) {
        NotesWindow r;
        QVERIFY(OpenChat(r));
        if (QByteArray(name) == "attachDialog") {
            QVERIFY(Pick(r, Write(TestDir(), "dot.png", SmallPng())) != nullptr);
        } else {
            ClickPlus(r);
        }
        QPointer<QWidget> dialog = Shown<QWidget>(r, name);
        QVERIFY2(dialog != nullptr, name);
        Keeper(r, {{QStringLiteral("event"), QStringLiteral("mode_changed")},
                   {QStringLiteral("mode"), QStringLiteral("soft-lock")},
                   {QStringLiteral("reason"), QStringLiteral("person")}});
        QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
        QVERIFY2(dialog.isNull(), name);
        QCOMPARE(SentCount(r, em::person_actions::kSendFile), 0);
        QVERIFY(BackToWindow(r));
    }
}

void WindowSendFileTest::StripSendingThenFailed() {
    NotesWindow r;
    QVERIFY(OpenChat(r));
    const QByteArray png = SmallPng();
    em::AttachDialog* dialog = Pick(r, Write(TestDir(), "dot.png", png));
    QVERIFY(dialog != nullptr);
    dialog->findChild<QPushButton*>(QStringLiteral("attachSend"))->click();
    QVERIFY(BackToWindow(r));
    const QString size = em::bubble::HumanBytes(png.size());
    QCOMPARE(Rows(r).last(), size + QStringLiteral(" · sending"));
    QVERIFY(FailedLineOfLast(r).isEmpty());
    Reply(r, haoma::wire::kError, LastOut(r, haoma::wire::kSendFile),
          {{QStringLiteral("code"), QStringLiteral("file_open")},
           {QStringLiteral("message"), QStringLiteral("stat /home/x")}});
    QCOMPARE(Rows(r).last(), size + QStringLiteral(" · failed"));
    QCOMPARE(FailedLineOfLast(r), QStringLiteral("Failed: The file could not be read."));
    QCOMPARE(StatusWords(r).text(), QStringLiteral("The file could not be read."));
}

void WindowSendFileTest::PendingStripOpensNoMenu() {
    NotesWindow r;
    QVERIFY(OpenChat(r));
    em::AttachDialog* dialog = Pick(r, Write(TestDir(), "dot.png", SmallPng()));
    QVERIFY(dialog != nullptr);
    dialog->findChild<QPushButton*>(QStringLiteral("attachSend"))->click();
    QVERIFY(BackToWindow(r));
    QVERIFY(Rows(r).last().endsWith(QStringLiteral(" · sending")));
    QVERIFY(RightClickLast(r) == nullptr);
    Reply(r, haoma::wire::kError, LastOut(r, haoma::wire::kSendFile),
          {{QStringLiteral("code"), QStringLiteral("file_open")}, {QStringLiteral("message"), QString()}});
    QVERIFY(Rows(r).last().endsWith(QStringLiteral(" · failed")));
    QVERIFY(RightClickLast(r) == nullptr);
    QVERIFY(BackToWindow(r));
}

void WindowSendFileTest::NonRegularPickOpensNoDialog() {
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString fifo = dir.path() + QStringLiteral("/pipe.png");
    QCOMPARE(::mkfifo(QFile::encodeName(fifo).constData(), S_IRUSR | S_IWUSR), 0);
    const QString zero = dir.path() + QStringLiteral("/zero.png");
    QVERIFY(QFile::link(QStringLiteral("/dev/zero"), zero));
    for (const QString& path : {fifo, zero}) {
        NotesWindow r;
        QVERIFY(OpenChat(r));
        QVERIFY2(Pick(r, path) == nullptr, qPrintable(path));
        QCOMPARE(StatusWords(r).text(), QStringLiteral("The file could not be read."));
        QVERIFY(LastOut(r, haoma::wire::kSendFile).isEmpty());
        QVERIFY(BackToWindow(r));
    }
}

void WindowSendFileTest::SentReachesTheStatusBar() {
    NotesWindow r;
    QVERIFY(OpenChat(r));
    em::AttachDialog* dialog = Pick(r, Write(TestDir(), "dot.png", SmallPng()));
    QVERIFY(dialog != nullptr);
    dialog->findChild<QPushButton*>(QStringLiteral("attachSend"))->click();
    QVERIFY(BackToWindow(r));
    const qsizetype before = Rows(r).size();
    constexpr qint64 kSentSize = 2048;
    Reply(r, haoma::wire::kFileSent, LastOut(r, haoma::wire::kSendFile),
          {{QStringLiteral("msg_id"), QStringLiteral("m-new")},
           {QStringLiteral("size"), kSentSize},
           {QStringLiteral("mime"), QStringLiteral("image/png")}});
    QCOMPARE(StatusWords(r).text(), QStringLiteral("Sent (%1).").arg(em::bubble::HumanBytes(kSentSize)));
    QCOMPARE(Rows(r).size(), before - 1);
}

namespace {

class PasteRoot {
   public:
    explicit PasteRoot(const QTemporaryDir& dir) : root_(dir.path() + QStringLiteral("/paste")) {
        em::paste_dir::InitAt(root_);
    }
    PasteRoot(const PasteRoot&) = delete;
    PasteRoot& operator=(const PasteRoot&) = delete;
    PasteRoot(PasteRoot&&) = delete;
    PasteRoot& operator=(PasteRoot&&) = delete;
    ~PasteRoot() { em::paste_dir::InitAt(QString()); }

    [[nodiscard]] qsizetype Pastes() const {
        return QDir(root_).entryList(QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden).size();
    }

   private:
    QString root_;
};

QPlainTextEdit& Box(NotesWindow& r) {
    return *r.window.findChild<QPlainTextEdit*>(QStringLiteral("messengerComposeText"));
}

void Paste(NotesWindow& r, QMimeData* data) {
    QApplication::clipboard()->setMimeData(data);
    Box(r).setFocus();
    Box(r).paste();
    QApplication::processEvents();
}

QMimeData* ImageData(const QString& text = {}) {
    auto* data = new QMimeData;
    QImage image(kSmallSide, kSmallSide, QImage::Format_RGB32);
    image.fill(kFill);
    data->setImageData(image);
    if (!text.isEmpty()) {
        data->setText(text);
    }
    return data;
}

QMimeData* FileData(const QString& path) {
    auto* data = new QMimeData;
    data->setUrls({QUrl::fromLocalFile(path)});
    return data;
}

em::AttachDialog* Attach(NotesWindow& r) { return Shown<em::AttachDialog>(r, "attachDialog"); }

QPushButton* ButtonNamed(QWidget* popup, const QString& text) {
    for (QPushButton* button : popup->findChildren<QPushButton*>()) {
        if (button->text() == text) {
            return button;
        }
    }
    return nullptr;
}

void FileSent(NotesWindow& r) {
    constexpr qint64 kSentSize = 2048;
    Reply(r, haoma::wire::kFileSent, LastOut(r, haoma::wire::kSendFile),
          {{QStringLiteral("msg_id"), QStringLiteral("m-new")},
           {QStringLiteral("size"), kSentSize},
           {QStringLiteral("mime"), QStringLiteral("image/png")}});
}

constexpr int kTabSteps = 12;

}  

void WindowSendFileTest::PastedImageOpensTheAttachPopup() {
    NotesWindow r;
    QVERIFY(OpenChat(r));
    const PasteRoot root(TestDir());
    Box(r).setPlainText(QStringLiteral("keep"));
    Paste(r, ImageData());
    em::AttachDialog* dialog = Attach(r);
    QVERIFY(dialog != nullptr);
    QVERIFY(em::paste_dir::Holds(dialog->Path()));
    QCOMPARE(QFileInfo(dialog->Path()).fileName(), QStringLiteral("image.png"));
    QVERIFY(QFileInfo::exists(dialog->Path()));
    QCOMPARE(Box(r).toPlainText(), QStringLiteral("keep"));
    QCOMPARE(root.Pastes(), 1);
    QTest::keyClick(dialog->Caption(), Qt::Key_Escape);
    QApplication::processEvents();
    QVERIFY(Attach(r) == nullptr);
    QVERIFY(Box(r).hasFocus());
    QCOMPARE(root.Pastes(), 0);
    QCOMPARE(SentCount(r, em::person_actions::kSendFile), 0);
    QVERIFY(BackToWindow(r));
}

void WindowSendFileTest::TextBesideAnImagePastesTheText() {
    NotesWindow r;
    QVERIFY(OpenChat(r));
    const PasteRoot root(TestDir());
    Paste(r, ImageData(QStringLiteral("cell words")));
    QVERIFY(Attach(r) == nullptr);
    QCOMPARE(Box(r).toPlainText(), QStringLiteral("cell words"));
    auto* plain = new QMimeData;
    plain->setText(QStringLiteral(" more"));
    Paste(r, plain);
    QVERIFY(Attach(r) == nullptr);
    QCOMPARE(Box(r).toPlainText(), QStringLiteral("cell words more"));
    QCOMPARE(root.Pastes(), 0);
}

void WindowSendFileTest::PastedFileOpensWithItsPath() {
    NotesWindow r;
    QVERIFY(OpenChat(r));
    const PasteRoot root(TestDir());
    const QString path = Write(TestDir(), "dot.png", SmallPng());
    Paste(r, FileData(path));
    em::AttachDialog* dialog = Attach(r);
    QVERIFY(dialog != nullptr);
    QCOMPARE(dialog->Path(), path);
    QVERIFY(!em::paste_dir::Any());
    QCOMPARE(root.Pastes(), 0);
    dialog->Close();
    QVERIFY(BackToWindow(r));
}

void WindowSendFileTest::DroppedFileIsACopy() {
    NotesWindow r;
    QVERIFY(OpenChat(r));
    const QString path = Write(TestDir(), "dot.png", SmallPng());
    const std::unique_ptr<QMimeData> data(FileData(path));
    QWidget* viewport = Box(r).viewport();
    const QPointF at(viewport->mapTo(&r.window, viewport->rect().center()));
    QDragEnterEvent enter(at.toPoint(), Qt::CopyAction | Qt::MoveAction, data.get(), Qt::LeftButton,
                          Qt::ShiftModifier);
    QApplication::sendEvent(r.window.windowHandle(), &enter);
    QVERIFY(enter.isAccepted());
    QDropEvent drop(at, Qt::CopyAction | Qt::MoveAction, data.get(), Qt::LeftButton, Qt::ShiftModifier);
    QCOMPARE(drop.proposedAction(), Qt::MoveAction);
    QApplication::sendEvent(r.window.windowHandle(), &drop);
    QApplication::processEvents();
    QCOMPARE(drop.dropAction(), Qt::CopyAction);
    QVERIFY(drop.isAccepted());
    em::AttachDialog* dialog = Attach(r);
    QVERIFY(dialog != nullptr);
    QCOMPARE(dialog->Path(), path);
    dialog->Close();
    QVERIFY(BackToWindow(r));
}

void WindowSendFileTest::PasteGoesAfterFileSentOrCancel() {
    NotesWindow r;
    QVERIFY(OpenChat(r));
    const PasteRoot root(TestDir());
    Paste(r, ImageData());
    em::AttachDialog* dialog = Attach(r);
    QVERIFY(dialog != nullptr);
    dialog->findChild<QPushButton*>(QStringLiteral("attachSend"))->click();
    QApplication::processEvents();
    QCOMPARE(SentCount(r, em::person_actions::kSendFile), 1);
    QVERIFY(!LastOut(r, haoma::wire::kSendFile).isEmpty());
    QCOMPARE(root.Pastes(), 1);
    FileSent(r);
    QCOMPARE(root.Pastes(), 0);
    QVERIFY(BackToWindow(r));
    Paste(r, ImageData());
    dialog = Attach(r);
    QVERIFY(dialog != nullptr);
    QCOMPARE(root.Pastes(), 1);
    ButtonNamed(dialog, QStringLiteral("Cancel"))->click();
    QApplication::processEvents();
    QVERIFY(Attach(r) == nullptr);
    QCOMPARE(root.Pastes(), 0);
    QVERIFY(BackToWindow(r));
}

void WindowSendFileTest::EnterInTheCaptionSends() {
    NotesWindow r;
    QVERIFY(OpenChat(r));
    em::AttachDialog* dialog = Pick(r, Write(TestDir(), "dot.png", SmallPng()));
    QVERIFY(dialog != nullptr);
    dialog->Caption()->setFocus();
    QTest::keyClicks(dialog->Caption(), QStringLiteral("a"));
    QTest::keyClick(dialog->Caption(), Qt::Key_Return, Qt::ShiftModifier);
    QTest::keyClicks(dialog->Caption(), QStringLiteral("b"));
    QCOMPARE(dialog->Caption()->toPlainText(), QStringLiteral("a\nb"));
    QCOMPARE(SentCount(r, em::person_actions::kSendFile), 0);
    QTest::keyClick(dialog->Caption(), Qt::Key_Return);
    QApplication::processEvents();
    QCOMPARE(SentCount(r, em::person_actions::kSendFile), 1);
    QCOMPARE(LastSent(r, em::person_actions::kSendFile)->args.value(QStringLiteral("caption")).toString(),
             QStringLiteral("a\nb"));
    QVERIFY(Attach(r) == nullptr);
    QVERIFY(BackToWindow(r));
}

void WindowSendFileTest::TabStaysInThePanelAndReturnPressesCancel() {
    NotesWindow r;
    QVERIFY(OpenChat(r));
    em::AttachDialog* dialog = Pick(r, Write(TestDir(), "dot.png", SmallPng()));
    QVERIFY(dialog != nullptr);
    QPushButton* send = dialog->findChild<QPushButton*>(QStringLiteral("attachSend"));
    QVERIFY(BackToWindow(r));
    send->setFocus();
    QVERIFY(send->hasFocus());
    QPushButton* cancel = nullptr;
    for (const Qt::KeyboardModifier modifier : {Qt::NoModifier, Qt::ShiftModifier}) {
        for (int step = 0; step < kTabSteps; ++step) {
            QTest::keyClick(QApplication::focusWidget(), Qt::Key_Tab, modifier);
            QWidget* focused = QApplication::focusWidget();
            QVERIFY(focused != nullptr);
            QVERIFY2(dialog->Panel()->isAncestorOf(focused), qPrintable(focused->objectName()));
            auto* button = qobject_cast<QPushButton*>(focused);
            if (button != nullptr && button->text() == QStringLiteral("Cancel")) {
                cancel = button;
            }
        }
    }
    QVERIFY(cancel != nullptr);
    cancel->setFocus();
    QTest::keyClick(cancel, Qt::Key_Return);
    QApplication::processEvents();
    QVERIFY(Attach(r) == nullptr);
    QCOMPARE(SentCount(r, em::person_actions::kSendFile), 0);
    QVERIFY(BackToWindow(r));
}

void WindowSendFileTest::FocusGoesToTheBoxAfterAPick() {
    NotesWindow r;
    QVERIFY(OpenChat(r));
    if (QWidget* focused = QApplication::focusWidget()) {
        focused->clearFocus();
    }
    QVERIFY(QApplication::focusWidget() == nullptr);
    em::AttachDialog* dialog = Pick(r, Write(TestDir(), "dot.png", SmallPng()));
    QVERIFY(dialog != nullptr);
    dialog->findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Cancel)->click();
    QApplication::processEvents();
    QVERIFY(Attach(r) == nullptr);
    QVERIFY(BackToWindow(r));
    QVERIFY(Box(r).hasFocus());
}

namespace {
const Area kArea{&MakeArea<WindowSendFileTest>};
}  

}  

#include "window_send_file_test.moc"
