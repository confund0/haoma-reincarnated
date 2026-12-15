
#include <QtTest/QtTest>

#include <QApplication>
#include <QPlainTextEdit>

#include "src/ui/notes/note_editor.h"

namespace {

using haoma::desktop::PlainNoteEditor;

class NoteEditorTest : public QObject {
    Q_OBJECT

   private slots:
    void SetTextIsCleanAndUncounted();
    void TypingRaisesRevisionAndModifies();
    void MarkSavedClearsModifiedKeepsUndo();
    void UndoPastMarkSavedIsModifiedAgain();
    void ReplaceTextIsOneStepAndWorksReadOnly();
    void TextKeepsEveryByte();
    void UndoAllTypingIsCleanAgain();
    void LengthMatchesTextSize();
    void SeamUndoRedoMatchRawWidget();
    void SeamCanUndoCanRedoMatchRawWidget();
    void SeamUndoWorksEvenReadOnly();
};

void NoteEditorTest::UndoAllTypingIsCleanAgain() {
    PlainNoteEditor editor;
    editor.SetText(QStringLiteral("# Untitled"));
    editor.Edit()->moveCursor(QTextCursor::End);
    QTest::keyClicks(editor.Edit(), QStringLiteral("ab cd"));
    QTest::keyClick(editor.Edit(), Qt::Key_Return);
    QTest::keyClicks(editor.Edit(), QStringLiteral("ef"));
    QVERIFY(editor.IsModified());
    while (editor.Edit()->document()->isUndoAvailable()) {
        editor.Edit()->undo();
    }
    QCOMPARE(editor.Text(), QStringLiteral("# Untitled"));
    QVERIFY(!editor.IsModified());
}

void NoteEditorTest::SetTextIsCleanAndUncounted() {
    PlainNoteEditor editor;
    editor.SetText(QStringLiteral("hello"));
    QCOMPARE(editor.Text(), QStringLiteral("hello"));
    QVERIFY(!editor.IsModified());
    QCOMPARE(editor.Revision(), std::uint64_t{0});
}

void NoteEditorTest::TypingRaisesRevisionAndModifies() {
    PlainNoteEditor editor;
    editor.SetText(QStringLiteral("hello"));
    editor.Edit()->textCursor().insertText(QStringLiteral("x"));
    QVERIFY(editor.IsModified());
    QCOMPARE(editor.Revision(), std::uint64_t{1});
}

void NoteEditorTest::MarkSavedClearsModifiedKeepsUndo() {
    PlainNoteEditor editor;
    editor.SetText(QStringLiteral("hello"));
    editor.Edit()->textCursor().insertText(QStringLiteral("x"));
    editor.MarkSaved();
    QVERIFY(!editor.IsModified());
    QVERIFY(editor.Edit()->document()->isUndoAvailable());
}

void NoteEditorTest::UndoPastMarkSavedIsModifiedAgain() {
    PlainNoteEditor editor;
    editor.SetText(QStringLiteral("hello"));
    editor.Edit()->textCursor().insertText(QStringLiteral("x"));
    editor.MarkSaved();
    editor.Edit()->undo();
    QVERIFY(editor.IsModified());
}

void NoteEditorTest::ReplaceTextIsOneStepAndWorksReadOnly() {
    PlainNoteEditor editor;
    editor.SetText(QStringLiteral("hello"));
    editor.MarkSaved();
    editor.SetReadOnly(true);
    editor.ReplaceText(QStringLiteral("world"));
    QCOMPARE(editor.Text(), QStringLiteral("world"));
    editor.Edit()->undo();
    QCOMPARE(editor.Text(), QStringLiteral("hello"));
}

void NoteEditorTest::TextKeepsEveryByte() {
    PlainNoteEditor editor;
    editor.SetText(QStringLiteral("a b c\nd"));
    QTextCursor cursor = editor.Edit()->textCursor();
    cursor.movePosition(QTextCursor::End);
    cursor.insertText(QStringLiteral("x"));
    QCOMPARE(editor.Text(), QStringLiteral("a b c\ndx"));

    const QString withSpecials = QStringLiteral("a") + QChar(0x00A0) + QStringLiteral("b") + QChar(0x2028) + QStringLiteral("c");
    editor.SetText(withSpecials);
    cursor = editor.Edit()->textCursor();
    cursor.movePosition(QTextCursor::End);
    cursor.insertText(QStringLiteral("z"));
    QCOMPARE(editor.Text(), withSpecials + QStringLiteral("z"));
}

void NoteEditorTest::LengthMatchesTextSize() {
    PlainNoteEditor editor;
    editor.SetText(QString());
    QCOMPARE(editor.Length(), editor.Text().size());

    editor.SetText(QStringLiteral("a\nb"));
    QCOMPARE(editor.Length(), editor.Text().size());

    const QString withSpecials = QStringLiteral("a") + QChar(0x00A0) + QStringLiteral("b") + QChar(0x2028) + QStringLiteral("c");
    editor.SetText(withSpecials);
    QCOMPARE(editor.Length(), editor.Text().size());
}

void NoteEditorTest::SeamUndoRedoMatchRawWidget() {
    PlainNoteEditor editor;
    editor.SetText(QStringLiteral("hello"));
    QTextCursor cursor = editor.Edit()->textCursor();
    cursor.movePosition(QTextCursor::End);
    cursor.insertText(QStringLiteral("x"));
    QCOMPARE(editor.Text(), QStringLiteral("hellox"));
    editor.Undo();
    QCOMPARE(editor.Text(), QStringLiteral("hello"));
    QVERIFY(!editor.IsModified());
    editor.Redo();
    QCOMPARE(editor.Text(), QStringLiteral("hellox"));
    QVERIFY(editor.IsModified());
}

void NoteEditorTest::SeamCanUndoCanRedoMatchRawWidget() {
    PlainNoteEditor editor;
    editor.SetText(QStringLiteral("hello"));
    QVERIFY(!editor.CanUndo());
    QVERIFY(!editor.CanRedo());
    editor.Edit()->textCursor().insertText(QStringLiteral("x"));
    QVERIFY(editor.CanUndo());
    QVERIFY(!editor.CanRedo());
    editor.Undo();
    QVERIFY(!editor.CanUndo());
    QVERIFY(editor.CanRedo());
}

void NoteEditorTest::SeamUndoWorksEvenReadOnly() {
    PlainNoteEditor editor;
    editor.SetText(QStringLiteral("hello"));
    editor.Edit()->textCursor().insertText(QStringLiteral("x"));
    editor.SetReadOnly(true);
    editor.Undo();
    QCOMPARE(editor.Text(), QStringLiteral("hello"));
}

}  

QTEST_MAIN(NoteEditorTest)
#include "note_editor_test.moc"
