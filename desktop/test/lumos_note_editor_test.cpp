
#include <QtTest/QtTest>

#include <QApplication>

#include "src/ui/notes/note_editor_lumos.h"
#include "src/ui/notes/note_find_bar.h"

#include <QCheckBox>
#include <QLineEdit>
#include <QPushButton>
#include <QVBoxLayout>

#include <lumos/qt/source_editor.hpp>

namespace {

using haoma::desktop::LumosNoteEditor;

class LumosNoteEditorTest : public QObject {
    Q_OBJECT

   private slots:
    void SetTextIsCleanAndUncounted();
    void TypingRaisesRevisionAndModifies();
    void MarkSavedClearsModifiedKeepsUndo();
    void UndoPastMarkSavedIsModifiedAgain();
    void ReplaceTextIsOneStepAndWorksReadOnly();
    void LengthMatchesTextSize();
    void SeamUndoRedoMatchRawWidget();
    void SeamCanUndoCanRedoMatchRawWidget();
    void SeamUndoNoOpsWhenReadOnly();
    void PageIsLeftNotCentred();
    void SetMaxTextWidthForwardsToSourceEditor();
    void SetStyleTableForwardsToSourceEditor();
    void DeletedWithMarksAndFindBar();
    void RegexOnALargeNoteDoesNotCrash();
    void SlowPatternSaysSo();
};

void LumosNoteEditorTest::SetTextIsCleanAndUncounted() {
    LumosNoteEditor editor;
    editor.SetText(QStringLiteral("hello"));
    QCOMPARE(editor.Text(), QStringLiteral("hello"));
    QVERIFY(!editor.IsModified());
    QCOMPARE(editor.Revision(), std::uint64_t{0});
}

void LumosNoteEditorTest::TypingRaisesRevisionAndModifies() {
    LumosNoteEditor editor;
    editor.SetText(QStringLiteral("hello"));
    editor.Editor()->set_cursor_position(editor.Editor()->length());
    editor.Editor()->insert_text("x");
    QVERIFY(editor.IsModified());
    QCOMPARE(editor.Revision(), std::uint64_t{1});
}

void LumosNoteEditorTest::MarkSavedClearsModifiedKeepsUndo() {
    LumosNoteEditor editor;
    editor.SetText(QStringLiteral("hello"));
    editor.Editor()->set_cursor_position(editor.Editor()->length());
    editor.Editor()->insert_text("x");
    editor.MarkSaved();
    QVERIFY(!editor.IsModified());
    QVERIFY(editor.Editor()->canUndo());
}

void LumosNoteEditorTest::UndoPastMarkSavedIsModifiedAgain() {
    LumosNoteEditor editor;
    editor.SetText(QStringLiteral("hello"));
    editor.Editor()->set_cursor_position(editor.Editor()->length());
    editor.Editor()->insert_text("x");
    editor.MarkSaved();
    editor.Editor()->undo();
    QVERIFY(editor.IsModified());
}

void LumosNoteEditorTest::ReplaceTextIsOneStepAndWorksReadOnly() {
    LumosNoteEditor editor;
    editor.SetText(QStringLiteral("hello"));
    editor.MarkSaved();
    editor.SetReadOnly(true);
    editor.ReplaceText(QStringLiteral("world"));
    QCOMPARE(editor.Text(), QStringLiteral("world"));
    editor.SetReadOnly(false);
    editor.Editor()->undo();
    QCOMPARE(editor.Text(), QStringLiteral("hello"));
}

void LumosNoteEditorTest::LengthMatchesTextSize() {
    LumosNoteEditor editor;
    editor.SetText(QString());
    QCOMPARE(editor.Length(), editor.Text().size());

    editor.SetText(QStringLiteral("a\nb"));
    QCOMPARE(editor.Length(), editor.Text().size());

    const QString withSpecials = QStringLiteral("a") + QChar(0x00A0) + QStringLiteral("b") + QChar(0x2028) + QStringLiteral("c");
    editor.SetText(withSpecials);
    QCOMPARE(editor.Length(), editor.Text().size());
}

void LumosNoteEditorTest::SeamUndoRedoMatchRawWidget() {
    LumosNoteEditor editor;
    editor.SetText(QStringLiteral("hello"));
    editor.Editor()->set_cursor_position(editor.Editor()->length());
    editor.Editor()->insert_text("x");
    QCOMPARE(editor.Text(), QStringLiteral("hellox"));
    editor.Undo();
    QCOMPARE(editor.Text(), QStringLiteral("hello"));
    QVERIFY(!editor.IsModified());
    editor.Redo();
    QCOMPARE(editor.Text(), QStringLiteral("hellox"));
    QVERIFY(editor.IsModified());
}

void LumosNoteEditorTest::SeamCanUndoCanRedoMatchRawWidget() {
    LumosNoteEditor editor;
    editor.SetText(QStringLiteral("hello"));
    QVERIFY(!editor.CanUndo());
    QVERIFY(!editor.CanRedo());
    editor.Editor()->set_cursor_position(editor.Editor()->length());
    editor.Editor()->insert_text("x");
    QVERIFY(editor.CanUndo());
    QVERIFY(!editor.CanRedo());
    editor.Undo();
    QVERIFY(!editor.CanUndo());
    QVERIFY(editor.CanRedo());
}

void LumosNoteEditorTest::SeamUndoNoOpsWhenReadOnly() {
    LumosNoteEditor editor;
    editor.SetText(QStringLiteral("hello"));
    editor.Editor()->set_cursor_position(editor.Editor()->length());
    editor.Editor()->insert_text("x");
    editor.SetReadOnly(true);
    editor.Undo();
    QCOMPARE(editor.Text(), QStringLiteral("hellox"));
}

void LumosNoteEditorTest::PageIsLeftNotCentred() {
    LumosNoteEditor editor;
    QVERIFY(!editor.Editor()->page_centred());
}

void LumosNoteEditorTest::SetMaxTextWidthForwardsToSourceEditor() {
    constexpr int kDefault = 100;  
    constexpr int kWidth = 80;     
    LumosNoteEditor editor;
    QCOMPARE(editor.Editor()->max_text_width(), kDefault);
    editor.SetMaxTextWidth(kWidth);
    QCOMPARE(editor.Editor()->max_text_width(), kWidth);
    editor.SetMaxTextWidth(0);
    QCOMPARE(editor.Editor()->max_text_width(), 0);
}

void LumosNoteEditorTest::SetStyleTableForwardsToSourceEditor() {
    LumosNoteEditor editor;
    lumos::qt::StyleTable table;
    table.page_margin = 0;
    table.gutter_text = QColor(Qt::red);
    editor.SetStyleTable(table);
    QCOMPARE(editor.Editor()->style_table().page_margin, 0);
    QCOMPARE(editor.Editor()->style_table().gutter_text, QColor(Qt::red));
}

}  

QTEST_MAIN(LumosNoteEditorTest)
void LumosNoteEditorTest::DeletedWithMarksAndFindBar() {
    auto* container = new QWidget;
    auto* layout = new QVBoxLayout(container);
    auto* editor = new LumosNoteEditor;
    editor->SetReadOnly(false);
    auto* bar = new haoma::desktop::NoteFindBar(editor);
    layout->addWidget(editor);
    layout->addWidget(bar);
    container->show();
    QVERIFY(QTest::qWaitForWindowExposed(container));
    editor->SetText(QStringLiteral("a a"));
    bar->OpenFind();
    bar->PatternField()->setText(QStringLiteral("a"));
    QCOMPARE(editor->Editor()->marks(haoma::desktop::NoteFindBar::kMatchLayer).size(), 2U);
    bar->Clear();
    editor->SetText(QString());
    delete container;
}

void LumosNoteEditorTest::RegexOnALargeNoteDoesNotCrash() {
    constexpr int kPlainSize = 256 * 1024;
    constexpr int kValgrindSize = 8 * 1024;
    const int kSize = qEnvironmentVariableIsEmpty("HAOMA_UNDER_VALGRIND") ? kPlainSize : kValgrindSize;
    auto* container = new QWidget;
    auto* layout = new QVBoxLayout(container);
    auto* editor = new LumosNoteEditor;
    editor->SetReadOnly(false);
    auto* bar = new haoma::desktop::NoteFindBar(editor);
    layout->addWidget(editor);
    layout->addWidget(bar);
    editor->SetText(QString(kSize, QLatin1Char('a')));
    bar->OpenReplace();
    bar->RegexBox()->setChecked(true);
    bar->PatternField()->setText(QStringLiteral("[^x]+"));
    QCOMPARE(bar->CountText(), QStringLiteral("1/1"));
    bar->ReplacementField()->setText(QStringLiteral("b"));
    bar->ReplaceAllButton()->click();
    QCOMPARE(editor->Text(), QStringLiteral("b"));
    delete container;
}

void LumosNoteEditorTest::SlowPatternSaysSo() {
    constexpr int kSize = 4 * 1024;
    auto* container = new QWidget;
    auto* layout = new QVBoxLayout(container);
    auto* editor = new LumosNoteEditor;
    editor->SetReadOnly(false);
    auto* bar = new haoma::desktop::NoteFindBar(editor);
    layout->addWidget(editor);
    layout->addWidget(bar);
    editor->SetText(QString(kSize, QLatin1Char('a')));
    bar->OpenReplace();
    bar->RegexBox()->setChecked(true);
    bar->PatternField()->setText(QStringLiteral("(a*)*[bc]"));
    QCOMPARE(bar->CountText(), QStringLiteral("Pattern too slow"));
    QVERIFY(!bar->ReplaceAllButton()->isEnabled());
    bar->PatternField()->setText(QStringLiteral("(a"));
    QCOMPARE(bar->CountText(), QStringLiteral("Not a valid pattern"));
    delete container;
}

#include "lumos_note_editor_test.moc"
