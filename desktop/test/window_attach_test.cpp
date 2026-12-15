
#include "test/window_rig.h"

namespace window_rig {

class WindowAttachTest final : public WindowTest {
    Q_OBJECT

   private slots:
    void AttachFileSendsOneRequestPerFileAndInsertsTheLinksInOrder();
    void PictureInsertsAnImageAndANonImageAsALink();
    void AttachReplyGoesToItsOwnNoteOrNowhere();
    void AttachRefusedShowsItsLineUnderASaveLineAndHideClearsIt();
    void AttachActionsAreOffOnALoadingNoteAndAfterAStop();
    void RightClickMenuAttachesToItsOwnNote();
    void DropOfLocalFilesSendsPicturesAndOtherDropsGoToLumos();
    void AttachKeepsASelectionAndLeavesNoStrayLineBreak();
    void AttachIsOffOnAGoneNote();
    void CtrlClickOpensAnAttachmentAndNothingElse();
    void OpenAttachmentMenuFollowsTheClickPointAndItsNote();
    void OpenAttachmentRepliesShowLinesOrAreDropped();
};

em::LumosNoteEditor* OpenForAttach(NotesWindow& r, const QString& key, const QString& text) {
    r.Click(key);
    r.core.Opened(r.core.LastId(), key, text);
    QCoreApplication::sendPostedEvents();
    return dynamic_cast<em::LumosNoteEditor*>(r.Pane().PageOf(key));
}

QJsonObject Attached(const QString& id, const QString& link, bool image) {
    const QFileInfo stored(link);
    return {{QStringLiteral("id"), id},
            {QStringLiteral("ok"), true},
            {QStringLiteral("path"), QStringLiteral("notes/") + link},
            {QStringLiteral("link"), link},
            {QStringLiteral("label"), image ? stored.completeBaseName() : stored.fileName()},
            {QStringLiteral("image"), image}};
}

QStringList AttachIds(const NotesWindow& r) {
    QStringList ids;
    for (const SentRequest& one : r.requests) {
        if (one.name == nr::Word(em::disk::kAttachFile)) {
            ids.append(one.id);
        }
    }
    return ids;
}

void WindowAttachTest::AttachFileSendsOneRequestPerFileAndInsertsTheLinksInOrder() {
    NotesWindow r;
    QVERIFY(QTest::qWaitForWindowExposed(&r.window));
    r.core.Start(Base());
    em::LumosNoteEditor* editor = OpenForAttach(r, kN3, QStringLiteral("hello"));
    QVERIFY(editor != nullptr);
    QVERIFY(r.window.AttachFileAction()->isEnabled());
    const QList<QAction*> onBar = r.window.FormatBar()->actions();
    QCOMPARE(onBar.indexOf(r.window.AttachFileAction()),
             onBar.indexOf(r.window.Formats().Action(em::FormatItem::Link)) + 1);
    QString folderAsked = QStringLiteral("unset");
    r.window.SetAskFiles([&folderAsked](QWidget*  , em::AttachMode mode, const QString& folder) {
        folderAsked = folder;
        return mode == em::AttachMode::File ? QStringList{QStringLiteral("/x/a.pdf"), QStringLiteral("/x/b.txt")}
                                            : QStringList();
    });
    r.requests.clear();
    r.window.AttachFileAction()->trigger();
    QCOMPARE(folderAsked, QString());
    const QStringList ids = AttachIds(r);
    QCOMPARE(ids.size(), 2);
    QCOMPARE(r.requests.at(0).args.value(QStringLiteral("key")).toString(), QString(kN3));
    QCOMPARE(r.requests.at(0).args.value(QStringLiteral("source")).toString(), QStringLiteral("/x/a.pdf"));
    QCOMPARE(r.requests.at(0).args.value(QStringLiteral("mode")).toString(), QStringLiteral("file"));
    QCOMPARE(r.requests.at(1).args.value(QStringLiteral("source")).toString(), QStringLiteral("/x/b.txt"));
    r.Pane().TakeAttached(Attached(ids.at(0), QStringLiteral("n3/a.pdf"), false));
    r.Pane().TakeAttached(Attached(ids.at(1), QStringLiteral("n3/b.txt"), false));
    QCoreApplication::sendPostedEvents();
    QVERIFY2(editor->Text().contains(QStringLiteral("[a.pdf](n3/a.pdf)\n[b.txt](n3/b.txt)")), qPrintable(editor->Text()));
    const QString withLinks = editor->Text();
    const QString secondLink = QStringLiteral("(n3/b.txt)");
    QCOMPARE(editor->Editor()->cursor_position(),
             static_cast<std::size_t>(withLinks.indexOf(secondLink) + secondLink.size()));
    editor->Undo();
    editor->Undo();
    QCOMPARE(editor->Text(), QStringLiteral("hello"));
    editor->Redo();
    editor->Redo();
    QCOMPARE(editor->Text(), withLinks);
    r.requests.clear();
    r.window.SetAskFiles([&folderAsked](QWidget*  , em::AttachMode  , const QString& folder) {
        folderAsked = folder;
        return QStringList{QStringLiteral("/y/c.zip")};
    });
    r.window.AttachFileAction()->trigger();
    QCOMPARE(folderAsked, QStringLiteral("/x"));
    r.Pane().TakeAttached(Attached(AttachIds(r).constFirst(), QStringLiteral("n3/c.zip"), false));
    QCoreApplication::sendPostedEvents();
    QVERIFY2(editor->Text().contains(QStringLiteral("(n3/b.txt)[c.zip](n3/c.zip)")), qPrintable(editor->Text()));
}

void WindowAttachTest::PictureInsertsAnImageAndANonImageAsALink() {
    NotesWindow r;
    QVERIFY(QTest::qWaitForWindowExposed(&r.window));
    r.core.Start(Base());
    em::LumosNoteEditor* editor = OpenForAttach(r, kN3, QStringLiteral("hello"));
    QVERIFY(editor != nullptr);
    r.window.SetAskFiles([](QWidget*  , em::AttachMode mode, const QString&  ) {
        return mode == em::AttachMode::Picture
                   ? QStringList{QStringLiteral("/x/photo.png"), QStringLiteral("/x/notes.txt")}
                   : QStringList();
    });
    r.requests.clear();
    r.window.PictureAction()->trigger();
    const QStringList ids = AttachIds(r);
    QCOMPARE(ids.size(), 2);
    QCOMPARE(r.requests.at(0).args.value(QStringLiteral("mode")).toString(), QStringLiteral("picture"));
    r.Pane().TakeAttached(Attached(ids.at(0), QStringLiteral("n3/photo.jpg"), true));
    r.Pane().TakeAttached(Attached(ids.at(1), QStringLiteral("n3/notes.txt"), false));
    QCoreApplication::sendPostedEvents();
    QVERIFY2(editor->Text().contains(QStringLiteral("![photo](n3/photo.jpg)\n[notes.txt](n3/notes.txt)")),
             qPrintable(editor->Text()));
}

void WindowAttachTest::AttachReplyGoesToItsOwnNoteOrNowhere() {
    NotesWindow r;
    QVERIFY(QTest::qWaitForWindowExposed(&r.window));
    r.core.Start(Base());
    em::LumosNoteEditor* three = OpenForAttach(r, kN3, QStringLiteral("three"));
    QVERIFY(three != nullptr);
    r.window.SetAskFiles([](QWidget*  , em::AttachMode  , const QString&  ) {
        return QStringList{QStringLiteral("/x/a.pdf")};
    });
    r.requests.clear();
    r.window.AttachFileAction()->trigger();
    const QString forThree = AttachIds(r).constFirst();
    em::LumosNoteEditor* one = OpenForAttach(r, kN1, QStringLiteral("one"));
    QVERIFY(one != nullptr);
    QCOMPARE(r.Pane().ShownEditor(), static_cast<em::NoteEditor*>(one));
    r.Pane().TakeAttached(Attached(forThree, QStringLiteral("n3/a.pdf"), false));
    QCoreApplication::sendPostedEvents();
    QVERIFY(three->Text().contains(QStringLiteral("[a.pdf](n3/a.pdf)")));
    QCOMPARE(one->Text(), QStringLiteral("one"));
    r.requests.clear();
    r.window.AttachFileAction()->trigger();
    const QString forOne = AttachIds(r).constFirst();
    const QPointer<em::LumosNoteEditor> closed = one;
    r.CloseTab(kN1);
    QCoreApplication::sendPostedEvents();
    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    QVERIFY(r.Pane().PageOf(kN1) == nullptr);
    QVERIFY(closed.isNull());
    r.Pane().TakeAttached(Attached(forOne, QStringLiteral("f1/n1/a.pdf"), false));
    QCoreApplication::sendPostedEvents();
    QVERIFY(!r.Shows(QStringLiteral("f1/n1/a.pdf")));
    r.requests.clear();
    r.window.AttachFileAction()->trigger();
    const QString beforeStop = AttachIds(r).constFirst();
    r.core.Messenger();
    QCoreApplication::sendPostedEvents();
    r.Pane().TakeAttached(Attached(beforeStop, QStringLiteral("n3/late.pdf"), false));
    QCoreApplication::sendPostedEvents();
    QVERIFY(!r.Shows(QStringLiteral("late.pdf")));
}

void WindowAttachTest::AttachRefusedShowsItsLineUnderASaveLineAndHideClearsIt() {
    NotesWindow r;
    QVERIFY(QTest::qWaitForWindowExposed(&r.window));
    r.core.Start(Base());
    QVERIFY(OpenForAttach(r, kN3, QStringLiteral("hello")) != nullptr);
    r.window.SetAskFiles([](QWidget*  , em::AttachMode  , const QString&  ) {
        return QStringList{QStringLiteral("/x/big.iso")};
    });
    r.requests.clear();
    r.window.AttachFileAction()->trigger();
    r.Pane().TakeAttached({{QStringLiteral("id"), AttachIds(r).constFirst()},
                           {QStringLiteral("ok"), false},
                           {QStringLiteral("code"), nr::Word(em::disk::kCodeTooLarge)}});
    QCoreApplication::sendPostedEvents();
    QCOMPARE(r.Pane().LineOf(kN3), QStringLiteral("Not attached: the file is too large."));
    QCOMPARE(r.BannerSeverity(kN3), QStringLiteral("warn"));
    auto* hide = r.TabOf(kN3)->findChild<QPushButton*>(QStringLiteral("coverNoteBannerHideButton"));
    QVERIFY(hide != nullptr);
    QVERIFY(hide->isVisibleTo(r.TabOf(kN3)));
    QTest::mouseClick(hide, Qt::LeftButton);
    QCOMPARE(r.Pane().LineOf(kN3), QString());
    r.requests.clear();
    r.window.AttachFileAction()->trigger();
    r.Pane().TakeAttached({{QStringLiteral("id"), AttachIds(r).constFirst()},
                           {QStringLiteral("ok"), false},
                           {QStringLiteral("code"), nr::Word(em::disk::kCodeNotSupported)}});
    QCoreApplication::sendPostedEvents();
    QCOMPARE(r.Pane().LineOf(kN3), QStringLiteral("Not attached: this kind of file cannot be attached."));
    r.window.AttachFileAction()->trigger();
    QCOMPARE(r.Pane().LineOf(kN3), QString());
    r.Type(kN3, QStringLiteral("!"));
    r.Pane().SaveActive();
    r.Pane().TakeRefused(
        QJsonObject{{QStringLiteral("id"), r.LastRequestId()}, {QStringLiteral("code"), nr::Word(em::disk::kCodeIo)}});
    QCoreApplication::sendPostedEvents();
    const QString saveLine = r.Pane().LineOf(kN3);
    QVERIFY(!saveLine.isEmpty());
    r.requests.clear();
    r.window.AttachFileAction()->trigger();
    r.Pane().TakeAttached({{QStringLiteral("id"), AttachIds(r).constFirst()},
                           {QStringLiteral("ok"), false},
                           {QStringLiteral("code"), nr::Word(em::disk::kCodeIo)}});
    QCoreApplication::sendPostedEvents();
    QCOMPARE(r.Pane().LineOf(kN3), saveLine);
}

void WindowAttachTest::AttachActionsAreOffOnALoadingNoteAndAfterAStop() {
    NotesWindow r;
    QVERIFY(QTest::qWaitForWindowExposed(&r.window));
    r.core.Start(Base());
    QVERIFY(!r.window.AttachFileAction()->isEnabled());
    r.Click(kN3);
    QCoreApplication::sendPostedEvents();
    QVERIFY(!r.window.PictureAction()->isEnabled());
    QVERIFY(!r.window.AttachFileAction()->isEnabled());
    bool asked = false;
    r.window.SetAskFiles([&asked](QWidget*  , em::AttachMode  , const QString&  ) {
        asked = true;
        return QStringList{QStringLiteral("/x/a.pdf")};
    });
    r.requests.clear();
    r.window.AttachFileAction()->trigger();
    QVERIFY(!asked);
    QVERIFY(AttachIds(r).isEmpty());
    r.core.Opened(r.core.IdOf(em::disk::kOpenNote), kN3, QStringLiteral("hello"));
    QCoreApplication::sendPostedEvents();
    QVERIFY(r.window.PictureAction()->isEnabled());
    QVERIFY(r.window.AttachFileAction()->isEnabled());
    r.core.Messenger();
    QCoreApplication::sendPostedEvents();
    QVERIFY(!r.window.AttachFileAction()->isEnabled());
}

void WindowAttachTest::RightClickMenuAttachesToItsOwnNote() {
    NotesWindow r;
    QVERIFY(QTest::qWaitForWindowExposed(&r.window));
    r.core.Start(Base());
    em::LumosNoteEditor* three = OpenForAttach(r, kN3, QStringLiteral("three"));
    QVERIFY(three != nullptr);
    QVERIFY(OpenForAttach(r, kN1, QStringLiteral("one")) != nullptr);
    std::unique_ptr<QMenu> menu(three->MakeMenu(QPoint(1, 1)));
    QVERIFY(ActionOf(*menu, QStringLiteral("Picture...")) != nullptr);
    r.window.SetAskFiles([](QWidget*  , em::AttachMode  , const QString&  ) {
        return QStringList{QStringLiteral("/x/a.pdf")};
    });
    r.requests.clear();
    ActionOf(*menu, QStringLiteral("Attach file..."))->trigger();
    QVERIFY(AttachIds(r).isEmpty());
    QCoreApplication::sendPostedEvents();
    QCOMPARE(AttachIds(r).size(), 1);
    QCOMPARE(r.requests.last().args.value(QStringLiteral("key")).toString(), QString(kN3));
    QCOMPARE(r.requests.last().args.value(QStringLiteral("mode")).toString(), QStringLiteral("file"));
    r.window.SetAskFiles([&r](QWidget*  , em::AttachMode  , const QString&  ) {
        r.CloseTab(kN1);
        QCoreApplication::sendPostedEvents();
        return QStringList{QStringLiteral("/x/b.pdf")};
    });
    r.requests.clear();
    r.window.AttachFileAction()->trigger();
    QVERIFY(r.Pane().PageOf(kN1) == nullptr);
    QVERIFY(AttachIds(r).isEmpty());
    bool asked = false;
    r.window.SetAskFiles([&asked](QWidget*  , em::AttachMode  , const QString&  ) {
        asked = true;
        return QStringList{QStringLiteral("/x/c.pdf")};
    });
    menu.reset(three->MakeMenu(QPoint(1, 1)));
    ActionOf(*menu, QStringLiteral("Attach file..."))->trigger();
    menu.reset();
    r.CloseTab(kN3);
    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    QCoreApplication::sendPostedEvents();
    QVERIFY(!asked);
    QVERIFY(AttachIds(r).isEmpty());
}

void WindowAttachTest::DropOfLocalFilesSendsPicturesAndOtherDropsGoToLumos() {
    NotesWindow r;
    QVERIFY(QTest::qWaitForWindowExposed(&r.window));
    r.core.Start(Base());
    em::LumosNoteEditor* editor = OpenForAttach(r, kN3, QStringLiteral("hello"));
    QVERIFY(editor != nullptr);
    QWidget* viewport = editor->Editor()->viewport();
    const auto drop = [viewport](const QList<QUrl>& urls, Qt::DropActions actions = Qt::CopyAction) {
        QMimeData mime;
        mime.setUrls(urls);
        const QPoint at(2, 2);
        QDragEnterEvent enter(at, actions, &mime, Qt::LeftButton, Qt::NoModifier);
        QApplication::sendEvent(viewport, &enter);
        const bool accepted = enter.isAccepted() && enter.dropAction() == Qt::CopyAction;
        QDropEvent dropped(QPointF(at), actions, &mime, Qt::LeftButton, Qt::NoModifier);
        QApplication::sendEvent(viewport, &dropped);
        return accepted;
    };
    r.requests.clear();
    QVERIFY(drop({QUrl::fromLocalFile(QStringLiteral("/x/photo.png")), QUrl(QStringLiteral("https://example.org/a")),
                  QUrl::fromLocalFile(QStringLiteral("/x/b.pdf"))}));
    const QStringList ids = AttachIds(r);
    QCOMPARE(ids.size(), 2);
    QCOMPARE(r.requests.at(0).args.value(QStringLiteral("source")).toString(), QStringLiteral("/x/photo.png"));
    QCOMPARE(r.requests.at(0).args.value(QStringLiteral("mode")).toString(), QStringLiteral("picture"));
    QCOMPARE(r.requests.at(1).args.value(QStringLiteral("source")).toString(), QStringLiteral("/x/b.pdf"));
    QVERIFY(!editor->Text().contains(QStringLiteral("example.org")));
    r.requests.clear();
    drop({QUrl(QStringLiteral("https://example.org/b"))});
    QVERIFY(AttachIds(r).isEmpty());
    QVERIFY(!drop({QUrl::fromLocalFile(QStringLiteral("/x/m.png"))}, Qt::MoveAction));
    QVERIFY(AttachIds(r).isEmpty());
    QVERIFY(!editor->Text().contains(QStringLiteral("/x/m.png")));
    QVERIFY(drop({QUrl::fromLocalFile(QStringLiteral("/x/cm.png"))}, Qt::CopyAction | Qt::MoveAction));
    QCOMPARE(AttachIds(r).size(), 1);
    r.requests.clear();
    editor->SetReadOnly(true);
    r.requests.clear();
    QVERIFY(!drop({QUrl::fromLocalFile(QStringLiteral("/x/c.png"))}));
    QVERIFY(AttachIds(r).isEmpty());
    QVERIFY(!editor->Text().contains(QStringLiteral("/x/c.png")));
}

void WindowAttachTest::AttachKeepsASelectionAndLeavesNoStrayLineBreak() {
    NotesWindow r;
    QVERIFY(QTest::qWaitForWindowExposed(&r.window));
    r.core.Start(Base());
    em::LumosNoteEditor* editor = OpenForAttach(r, kN3, QStringLiteral("hello world [x](y)"));
    QVERIFY(editor != nullptr);
    r.window.SetAskFiles([](QWidget*  , em::AttachMode  , const QString&  ) {
        return QStringList{QStringLiteral("/x/a.pdf"), QStringLiteral("/x/b.pdf"), QStringLiteral("/x/c.pdf")};
    });
    r.requests.clear();
    r.window.AttachFileAction()->trigger();
    const QStringList ids = AttachIds(r);
    QCOMPARE(ids.size(), 3);
    editor->Editor()->select(0, 0);
    r.Pane().TakeAttached(Attached(ids.at(0), QStringLiteral("n3/a.pdf"), false));
    QCoreApplication::sendPostedEvents();
    QCOMPARE(editor->Text(), QStringLiteral("[a.pdf](n3/a.pdf)hello world [x](y)"));
    const QString selected = QStringLiteral("world");
    const auto world = static_cast<std::size_t>(editor->Text().indexOf(selected));
    editor->Editor()->select(world, world + static_cast<std::size_t>(selected.size()));
    r.Pane().TakeAttached(Attached(ids.at(1), QStringLiteral("n3/b.pdf"), false));
    QCoreApplication::sendPostedEvents();
    QCOMPARE(editor->Text(), QStringLiteral("[a.pdf](n3/a.pdf)hello world\n[b.pdf](n3/b.pdf) [x](y)"));
    const auto inLink = static_cast<std::size_t>(editor->Text().indexOf(QStringLiteral("x]")));
    editor->Editor()->select(inLink, inLink);
    r.Pane().TakeAttached(Attached(ids.at(2), QStringLiteral("n3/c.pdf"), false));
    QCoreApplication::sendPostedEvents();
    QCOMPARE(editor->Text(), QStringLiteral("[a.pdf](n3/a.pdf)hello world\n[b.pdf](n3/b.pdf) [x](y)"));
}

void WindowAttachTest::AttachIsOffOnAGoneNote() {
    NotesWindow r;
    QVERIFY(QTest::qWaitForWindowExposed(&r.window));
    r.core.Start(Base());
    em::LumosNoteEditor* editor = OpenForAttach(r, kN3, QStringLiteral("hello"));
    QVERIFY(editor != nullptr);
    r.core.Scan(Without(Base(), kN3));
    QCoreApplication::sendPostedEvents();
    QCOMPARE(r.Pane().LineOf(kN3), QStringLiteral("Deleted externally."));
    QVERIFY(!editor->IsReadOnly());
    QVERIFY(!r.window.AttachFileAction()->isEnabled());
    QVERIFY(!r.window.PictureAction()->isEnabled());
    const std::unique_ptr<QMenu> menu(editor->MakeMenu(QPoint(1, 1)));
    QVERIFY(ActionOf(*menu, QStringLiteral("Attach file...")) == nullptr);
    QMimeData mime;
    mime.setUrls({QUrl::fromLocalFile(QStringLiteral("/x/a.png"))});
    QDragEnterEvent enter(QPoint(2, 2), Qt::CopyAction, &mime, Qt::LeftButton, Qt::NoModifier);
    QApplication::sendEvent(editor->Editor()->viewport(), &enter);
    QVERIFY(!enter.isAccepted());
}

QString OpenText() {
    return QStringLiteral(
        "[a](x/report.pdf) ![p](x/photo.jpg) [w](https://example.org/) [h](http://example.org/)\n"
        "[m](mailto:me@example.org?subject=hi) [n](mailto:me@example.org?Attach=/etc/passwd)\n"
        "[o](mailto:me@example.org?subject=x&attachment=a.txt) [i](mailto:me@example.org?insert=a.txt)\n"
        "[q](mailto:me@example.org?subject=x#&attach=a.txt) [t](ftp://example.org/)\n"
        "[s](mailto:me@example.org?subject=hi?attach=a.txt) [v](<http://exa mple.org/>)\n"
        "[f](file:///etc/hosts) [b](/etc/hosts) plain");
}

const QList<std::pair<QString, QString>>& WebLinks() {
    static const QList<std::pair<QString, QString>> links{
        {QStringLiteral("[w]"), QStringLiteral("https://example.org/")},
        {QStringLiteral("[h]"), QStringLiteral("http://example.org/")},
        {QStringLiteral("[m]"), QStringLiteral("mailto:me@example.org?subject=hi")}};
    return links;
}
QStringList ClosedLinks() {
    return {QStringLiteral("[n]"), QStringLiteral("[o]"), QStringLiteral("[i]"), QStringLiteral("[q]"),
            QStringLiteral("[s]"), QStringLiteral("[v]"), QStringLiteral("[t]"), QStringLiteral("[f]"),
            QStringLiteral("[b]")};
}

QStringList FindIds(const NotesWindow& r) {
    QStringList ids;
    for (const SentRequest& one : r.requests) {
        if (one.name == nr::Word(em::disk::kFindAttachment)) {
            ids.append(one.id);
        }
    }
    return ids;
}

QPoint PointOn(lumos::qt::SourceEditor* edit, const QString& what) {
    const auto at = static_cast<std::size_t>(OpenText().indexOf(what));
    edit->set_cursor_position(at + 1);
    const QPoint point = edit->cursor_rect().center();
    edit->set_cursor_position(0);
    return point;
}

void CtrlClick(lumos::qt::SourceEditor* edit, const QPoint& point) {
    QTest::mouseClick(edit->viewport(), Qt::LeftButton, Qt::ControlModifier, point);
    QCoreApplication::sendPostedEvents();
}

void WindowAttachTest::CtrlClickOpensAnAttachmentAndNothingElse() {
    NotesWindow r;
    QVERIFY(QTest::qWaitForWindowExposed(&r.window));
    r.core.Start(Base());
    QList<QUrl> opened;
    r.Pane().SetOpener([&opened](const QUrl& url) {
        opened.append(url);
        return true;
    });
    em::LumosNoteEditor* editor = OpenForAttach(r, kN3, OpenText());
    QVERIFY(editor != nullptr);
    lumos::qt::SourceEditor* edit = editor->Editor();
    r.requests.clear();
    QTest::mouseClick(edit->viewport(), Qt::LeftButton, Qt::NoModifier, PointOn(edit, QStringLiteral("[a]")));
    QCoreApplication::sendPostedEvents();
    QVERIFY(FindIds(r).isEmpty());
    edit->set_cursor_position(0);
    CtrlClick(edit, PointOn(edit, QStringLiteral("[a]")));
    QCOMPARE(edit->cursor_position(), std::size_t{0});
    QCOMPARE(FindIds(r).size(), 1);
    QCOMPARE(r.requests.last().args.value(QStringLiteral("key")).toString(), QString(kN3));
    QCOMPARE(r.requests.last().args.value(QStringLiteral("url")).toString(), QStringLiteral("x/report.pdf"));
    const QString open = QStringLiteral("file:///store/x/report%20one.pdf");
    r.Pane().TakeFoundAttachment(
        {{QStringLiteral("id"), FindIds(r).constFirst()}, {QStringLiteral("ok"), true}, {QStringLiteral("open"), open}});
    QCoreApplication::sendPostedEvents();
    QCOMPARE(opened, QList<QUrl>{QUrl(open)});
    CtrlClick(edit, PointOn(edit, QStringLiteral("![p]")));
    QCOMPARE(FindIds(r).size(), 2);
    QCOMPARE(r.requests.last().args.value(QStringLiteral("url")).toString(), QStringLiteral("x/photo.jpg"));
    editor->SetReadOnly(true);
    CtrlClick(edit, PointOn(edit, QStringLiteral("[a]")));
    QCOMPARE(FindIds(r).size(), 3);
    editor->SetReadOnly(false);
    const QString closed = QStringLiteral("Not opened: only attached files and web links open from here.");
    for (const QString& other : ClosedLinks()) {
        CtrlClick(edit, PointOn(edit, QStringLiteral("[a]")));
        QCOMPARE(r.Pane().LineOf(kN3), QString());
        const qsizetype sent = FindIds(r).size();
        CtrlClick(edit, PointOn(edit, other));
        QCOMPARE(FindIds(r).size(), sent);
        QVERIFY2(r.Pane().LineOf(kN3) == closed, qPrintable(other));
    }
    QCOMPARE(opened.size(), 1);
    const qsizetype sent = FindIds(r).size();
    for (const auto& [on, url] : WebLinks()) {
        CtrlClick(edit, PointOn(edit, QStringLiteral("[t]")));
        QCOMPARE(r.Pane().LineOf(kN3), closed);
        CtrlClick(edit, PointOn(edit, on));
        QVERIFY2(opened.last() == QUrl(url), qPrintable(on));
        QCOMPARE(r.Pane().LineOf(kN3), QString());
    }
    QCOMPARE(opened.size(), 1 + WebLinks().size());
    QCOMPARE(FindIds(r).size(), sent);
}

void WindowAttachTest::OpenAttachmentMenuFollowsTheClickPointAndItsNote() {
    NotesWindow r;
    QVERIFY(QTest::qWaitForWindowExposed(&r.window));
    r.core.Start(Base());
    em::LumosNoteEditor* three = OpenForAttach(r, kN3, OpenText());
    QVERIFY(three != nullptr);
    lumos::qt::SourceEditor* edit = three->Editor();
    const QString item = QStringLiteral("Open attachment");
    for (const QString& on : {QStringLiteral("[a]"), QStringLiteral("![p]")}) {
        const std::unique_ptr<QMenu> menu(three->MakeMenu(PointOn(edit, on)));
        QVERIFY2(ActionOf(*menu, item) != nullptr, qPrintable(on));
    }
    const QString linkItem = QStringLiteral("Open link");
    for (const auto& [on, url] : WebLinks()) {
        const std::unique_ptr<QMenu> menu(three->MakeMenu(PointOn(edit, on)));
        QVERIFY2(ActionOf(*menu, item) == nullptr, qPrintable(on));
        QVERIFY2(ActionOf(*menu, linkItem) != nullptr, qPrintable(on));
    }
    for (const QString& on : ClosedLinks() + QStringList{QStringLiteral("plain")}) {
        const std::unique_ptr<QMenu> menu(three->MakeMenu(PointOn(edit, on)));
        QVERIFY2(ActionOf(*menu, item) == nullptr, qPrintable(on));
        QVERIFY2(ActionOf(*menu, linkItem) == nullptr, qPrintable(on));
    }
    {
        QList<QUrl> opened;
        r.Pane().SetOpener([&opened](const QUrl& url) {
            opened.append(url);
            return true;
        });
        const std::unique_ptr<QMenu> menu(three->MakeMenu(PointOn(edit, QStringLiteral("[h]"))));
        ActionOf(*menu, linkItem)->trigger();
        QVERIFY(opened.isEmpty());
        QCoreApplication::sendPostedEvents();
        QCOMPARE(opened, QList<QUrl>{QUrl(QStringLiteral("http://example.org/"))});
    }
    const QPoint plain = PointOn(edit, QStringLiteral("plain"));
    edit->set_cursor_position(2);
    {
        const std::unique_ptr<QMenu> menu(three->MakeMenu(plain));
        QVERIFY(ActionOf(*menu, item) == nullptr);
    }
    three->SetReadOnly(true);
    {
        const std::unique_ptr<QMenu> menu(three->MakeMenu(PointOn(edit, QStringLiteral("[a]"))));
        QVERIFY(ActionOf(*menu, item) != nullptr);
    }
    three->SetReadOnly(false);
    std::unique_ptr<QMenu> menu(three->MakeMenu(PointOn(edit, QStringLiteral("![p]"))));
    QVERIFY(OpenForAttach(r, kN1, QStringLiteral("one")) != nullptr);
    r.requests.clear();
    ActionOf(*menu, item)->trigger();
    QVERIFY(FindIds(r).isEmpty());
    QCoreApplication::sendPostedEvents();
    QCOMPARE(FindIds(r).size(), 1);
    QCOMPARE(r.requests.last().args.value(QStringLiteral("key")).toString(), QString(kN3));
    QCOMPARE(r.requests.last().args.value(QStringLiteral("url")).toString(), QStringLiteral("x/photo.jpg"));
}

void WindowAttachTest::OpenAttachmentRepliesShowLinesOrAreDropped() {
    NotesWindow r;
    QVERIFY(QTest::qWaitForWindowExposed(&r.window));
    r.core.Start(Base());
    QList<QUrl> opened;
    bool canOpen = true;
    r.Pane().SetOpener([&opened, &canOpen](const QUrl& url) {
        opened.append(url);
        return canOpen;
    });
    em::LumosNoteEditor* three = OpenForAttach(r, kN3, OpenText());
    QVERIFY(three != nullptr);
    lumos::qt::SourceEditor* edit = three->Editor();
    const QPoint link = PointOn(edit, QStringLiteral("[a]"));
    const auto reply = [&r](const QJsonObject& rest) {
        QJsonObject found = rest;
        found.insert(QStringLiteral("id"), FindIds(r).constLast());
        r.Pane().TakeFoundAttachment(found);
        QCoreApplication::sendPostedEvents();
    };
    const QJsonObject ok{{QStringLiteral("ok"), true}, {QStringLiteral("open"), QStringLiteral("file:///s/x/report.pdf")}};
    CtrlClick(edit, link);
    reply({{QStringLiteral("ok"), false}, {QStringLiteral("code"), nr::Word(em::disk::kCodeNotFound)}});
    QCOMPARE(r.Pane().LineOf(kN3), QStringLiteral("Not opened: the file was not found."));
    QCOMPARE(r.BannerSeverity(kN3), QStringLiteral("warn"));
    CtrlClick(edit, link);
    QCOMPARE(r.Pane().LineOf(kN3), QString());
    reply({{QStringLiteral("ok"), false}, {QStringLiteral("code"), nr::Word(em::disk::kCodeNotSupported)}});
    QCOMPARE(r.Pane().LineOf(kN3), QStringLiteral("Not opened: this file cannot be opened from a note."));
    canOpen = false;
    CtrlClick(edit, link);
    reply(ok);
    QCOMPARE(opened.size(), 1);
    QCOMPARE(r.Pane().LineOf(kN3), QStringLiteral("Not opened: no app opens this kind of file."));
    canOpen = true;
    canOpen = false;
    CtrlClick(edit, PointOn(edit, QStringLiteral("[w]")));
    QCOMPARE(opened.size(), 2);
    QCOMPARE(r.Pane().LineOf(kN3), QStringLiteral("Not opened: no app opens this kind of link."));
    canOpen = true;
    qsizetype sent = FindIds(r).size();
    CtrlClick(edit, link);
    QCOMPARE(FindIds(r).size(), sent + 1);
    {
        const std::unique_ptr<QMenu> menu(three->MakeMenu(PointOn(edit, QStringLiteral("[h]"))));
        ActionOf(*menu, QStringLiteral("Open link"))->trigger();
    }
    r.CloseTab(kN3);
    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    QCoreApplication::sendPostedEvents();
    reply(ok);
    QCOMPARE(opened.size(), 2);
    three = OpenForAttach(r, kN3, OpenText());
    QVERIFY(three != nullptr);
    sent = FindIds(r).size();
    CtrlClick(three->Editor(), PointOn(three->Editor(), QStringLiteral("[a]")));
    QCOMPARE(FindIds(r).size(), sent + 1);
    {
        const std::unique_ptr<QMenu> menu(three->MakeMenu(PointOn(three->Editor(), QStringLiteral("[h]"))));
        ActionOf(*menu, QStringLiteral("Open link"))->trigger();
    }
    r.core.Messenger();
    QCoreApplication::sendPostedEvents();
    reply(ok);
    QCOMPARE(opened.size(), 2);
}

namespace {
const Area kArea{&MakeArea<WindowAttachTest>};
}  

}  

#include "window_attach_test.moc"
