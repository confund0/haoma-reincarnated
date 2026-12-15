
#include "test/window_rig.h"

namespace window_rig {

class WindowViewTest final : public WindowTest {
    Q_OBJECT

   private slots:
    void TitleAndMenus();
    void NoFileDrawsTheDefaultAndWritesNothing();
    void ThemeMenuSwitchesAndSaves();
    void SavedThemeIsDrawnAtStart();
    void UnknownThemeDrawsTheDefault();
    void ZoomStepsStopAtTheLimits();
    void WaitingZoomIsWrittenByOtherChangeAndEnd();
    void BadZoomInFileIsNotTaken();
    void NoteWidthMenuAppliesToOpenTabAndSaves();
    void BadNoteWidthInFileIsNotTaken();
    void NoteFontDialogAppliesToOpenTabAndSaves();
    void NoteFontInFileAppliesToNewTab();
    void CtrlWheelZooms();
    void TabKeysShowNextAndPreviousTab();
    void LumosTabGetsThemeMarginAndGutterColour();
    void FormatBoldKeyAndCheckFollowCursor();
    void FormatActionsOffWithNoTabOrReadOnly();
    void FormatActionsFollowReadOnlyAndClose();
    void FormatLinkDialogClosesWithItsTab();
    void FormatHeadingBoxAndMenu();
    void FormatLinkAskedAndDroppedWhenTyped();
    void FormatKeysRunTheirItems();
    void TableInsertAndTableMenu();
    void TablePopupTakesTheKeys();
    void TablePickStaysWithItsNote();
    void ListNumberOutOfSequenceMenu();
    void EditKeysRedoAndSearchAll();
    void FindBarOpensAtTheBottomWithTheSelection();
    void FindBarCounts();
    void FindBarEscapesTheSelectionForRegex();
    void FindBarMovesAndWraps();
    void FindBarEscClosesAndClearsMarks();
    void FindBarReplaceOneAndAll();
    void FindBarReadOnlyHasNoReplace();
    void FindBarFollowsTextChanges();
    void FindBarPerTabAndGoesWithIt();
    void FindLogsNoPattern();
    void ToolbarIconFollowsPalette();
    void OtherKeysAreKept();
    void UnwritableSettingsKeepTheChoice();
    void NotesStartAgainAfterTheMessenger();
    void TrashAgeFollowsNotesStart();
};

namespace {

constexpr int kZoomWriteWaitMs = static_cast<int>((10 * App::kZoomWriteDelay).count());

QColor Bg(std::string_view id) { return theme::Color(theme::FindTheme(QString::fromUtf8(id.data(), static_cast<qsizetype>(id.size()))), Role::BgBase); }

QStringList IniKeys(const Paths& paths) {
    const QSettings ini(paths.settingsFile, QSettings::IniFormat);
    QStringList keys = ini.allKeys();
    keys.sort();
    return keys;
}

QAction* ThemeAction(const CoverWindow& window, const QString& id) {
    for (QAction* action : window.ThemeGroup()->actions()) {
        if (action->data().toString() == id) {
            return action;
        }
    }
    return nullptr;
}

QString CheckedTheme(const CoverWindow& window) {
    QAction* checked = window.ThemeGroup()->checkedAction();
    return checked != nullptr ? checked->data().toString() : QString();
}

QAction* NoteWidthAction(const CoverWindow& window, int chars) {
    for (QAction* action : window.NoteWidthGroup()->actions()) {
        if (action->data().toInt() == chars) {
            return action;
        }
    }
    return nullptr;
}

int CheckedNoteWidth(const CoverWindow& window) {
    QAction* checked = window.NoteWidthGroup()->checkedAction();
    return checked != nullptr ? checked->data().toInt() : -1;
}

}  

void WindowViewTest::TitleAndMenus() {
    App app(Qapp(), TestPaths());
    app.Start();
    QCOMPARE(app.window().windowTitle(), QStringLiteral("Notes"));
    QStringList menus;
    for (QAction* action : app.window().menuBar()->actions()) {
        if (action->isVisible()) {
            menus.append(action->text().remove(QLatin1Char('&')));
        }
    }
    QCOMPARE(menus, (QStringList{QStringLiteral("File"), QStringLiteral("Edit"), QStringLiteral("View"),
                                 QStringLiteral("Insert"), QStringLiteral("Format"), QStringLiteral("Table"),
                                 QStringLiteral("Help")}));
    QCOMPARE(app.window().ThemeGroup()->actions().size(), static_cast<qsizetype>(theme::Themes().size()));
}

void WindowViewTest::NoFileDrawsTheDefaultAndWritesNothing() {
    App app(Qapp(), TestPaths());
    app.Start();
    QCOMPARE(Window(), Bg("gruvbox"));
    QCOMPARE(CheckedTheme(app.window()), QStringLiteral("gruvbox"));
    QVERIFY(Qapp().styleSheet().contains(theme::FontSize(1.0)));
    QVERIFY(!QFile::exists(TestPaths().settingsFile));
}

void WindowViewTest::ThemeMenuSwitchesAndSaves() {
    App app(Qapp(), TestPaths());
    app.Start();
    QAction* grey = ThemeAction(app.window(), QStringLiteral("light_grey"));
    QVERIFY(grey != nullptr);
    grey->trigger();
    QCOMPARE(app.state().settings.theme, QStringLiteral("light_grey"));
    QCOMPARE(Window(), Bg("light_grey"));
    QCOMPARE(CheckedTheme(app.window()), QStringLiteral("light_grey"));
    QCOMPARE(IniValue(TestPaths(), QStringLiteral("theme")).toString(), QStringLiteral("light_grey"));
    QCOMPARE(IniKeys(TestPaths()),
             (QStringList{QStringLiteral("note_font"), QStringLiteral("note_max_width"), QStringLiteral("restore_tabs"),
                          QStringLiteral("reveal_open_note"), QStringLiteral("theme"), QStringLiteral("zoom")}));
    QCOMPARE(IniValue(TestPaths(), QStringLiteral("reveal_open_note")).toString(), QStringLiteral("false"));

    ThemeAction(app.window(), QStringLiteral("gruvbox"))->trigger();
    QCOMPARE(Window(), Bg("gruvbox"));
    QCOMPARE(IniValue(TestPaths(), QStringLiteral("theme")).toString(), QStringLiteral("gruvbox"));
}

void WindowViewTest::SavedThemeIsDrawnAtStart() {
    constexpr double kSaved = 1.3;
    WriteIni(TestPaths(), {{QStringLiteral("theme"), QStringLiteral("light_grey")}, {QStringLiteral("zoom"), kSaved}});
    const QDateTime before = QFileInfo(TestPaths().settingsFile).lastModified();
    App app(Qapp(), TestPaths());
    app.Start();
    QCOMPARE(Window(), Bg("light_grey"));
    QCOMPARE(CheckedTheme(app.window()), QStringLiteral("light_grey"));
    QCOMPARE(app.state().settings.zoom, kSaved);
    QVERIFY(Qapp().styleSheet().contains(theme::FontSize(kSaved)));
    QCOMPARE(QFileInfo(TestPaths().settingsFile).lastModified(), before);
}

void WindowViewTest::UnknownThemeDrawsTheDefault() {
    WriteIni(TestPaths(), {{QStringLiteral("theme"), QStringLiteral("dark")}});
    App app(Qapp(), TestPaths());
    app.Start();
    QCOMPARE(app.state().settings.theme, QStringLiteral("dark"));
    QCOMPARE(app.drawnTheme(), QStringLiteral("gruvbox"));
    QCOMPARE(Window(), Bg("gruvbox"));
    QCOMPARE(CheckedTheme(app.window()), QStringLiteral("gruvbox"));
    QCOMPARE(IniValue(TestPaths(), QStringLiteral("theme")).toString(), QStringLiteral("dark"));
}

void WindowViewTest::ZoomStepsStopAtTheLimits() {
    App app(Qapp(), TestPaths());
    app.Start();
    CoverWindow& window = app.window();
    QVERIFY(!window.ResetZoomAction()->isEnabled());
    constexpr double kOneStep = 1.1;
    constexpr int kManySteps = 40;
    window.ZoomInAction()->trigger();
    QCOMPARE(app.state().settings.zoom, kOneStep);
    QVERIFY(Qapp().styleSheet().contains(theme::FontSize(kOneStep)));
    QVERIFY(!QFile::exists(TestPaths().settingsFile));
    QVERIFY(QTest::qWaitFor([this] { return IniValue(TestPaths(), QStringLiteral("zoom")).toDouble() == kOneStep; },
                            kZoomWriteWaitMs));
    for (int i = 0; i < kManySteps && window.ZoomInAction()->isEnabled(); ++i) {
        window.ZoomInAction()->trigger();
    }
    QCOMPARE(app.state().settings.zoom, haoma::desktop::SettingsPart::kMaxZoom);
    QVERIFY(!window.ZoomInAction()->isEnabled());
    window.ResetZoomAction()->trigger();
    QCOMPARE(app.state().settings.zoom, 1.0);
    for (int i = 0; i < kManySteps && window.ZoomOutAction()->isEnabled(); ++i) {
        window.ZoomOutAction()->trigger();
    }
    QCOMPARE(app.state().settings.zoom, haoma::desktop::SettingsPart::kMinZoom);
    QVERIFY(!window.ZoomOutAction()->isEnabled());
    QVERIFY(Qapp().styleSheet().contains(theme::FontSize(haoma::desktop::SettingsPart::kMinZoom)));
}

void WindowViewTest::WaitingZoomIsWrittenByOtherChangeAndEnd() {
    App app(Qapp(), TestPaths());
    app.Start();
    CoverWindow& window = app.window();
    window.ZoomInAction()->trigger();
    QVERIFY(!QFile::exists(TestPaths().settingsFile));
    ThemeAction(window, QStringLiteral("light_grey"))->trigger();
    QCOMPARE(IniValue(TestPaths(), QStringLiteral("zoom")).toDouble(), app.state().settings.zoom);

    window.ZoomInAction()->trigger();
    const double zoomed = app.state().settings.zoom;
    QVERIFY(IniValue(TestPaths(), QStringLiteral("zoom")).toDouble() != zoomed);
    (void)app.End();
    QCOMPARE(IniValue(TestPaths(), QStringLiteral("zoom")).toDouble(), zoomed);
}

void WindowViewTest::LumosTabGetsThemeMarginAndGutterColour() {
    App app(Qapp(), TestPaths());
    app.Start();
    em::NotesPane& pane = app.window().Notes();
    QVERIFY(QTest::qWaitFor([&pane] { return pane.Proxy()->rowCount() > 0; }));
    app.window().NewNoteAction()->trigger();
    const QString made = app.state().coverNotes.active;
    QVERIFY(!made.isEmpty());
    QVERIFY(QTest::qWaitFor([&pane, &made] { return pane.PageOf(made) != nullptr; }));
    auto* lumos = dynamic_cast<em::LumosNoteEditor*>(pane.PageOf(made));
    QVERIFY(lumos != nullptr);
    const theme::Theme& gruvbox = theme::FindTheme(QStringLiteral("gruvbox"));
    QCOMPARE(lumos->Editor()->style_table().page_margin, 0);
    QCOMPARE(lumos->Editor()->style_table().gutter_text, theme::Color(gruvbox, Role::CWarn));
    QCOMPARE(lumos->Editor()->style_table().outside_background.color(), theme::Color(gruvbox, Role::BgBase));
    QVERIFY(lumos->Editor()->style_table().outside_background.color() !=
            lumos->Editor()->style_table().page_background.color());
    QCOMPARE(lumos->ListMarkColour(), theme::Color(gruvbox, Role::CDanger));

    ThemeAction(app.window(), QStringLiteral("light_grey"))->trigger();
    const theme::Theme& grey = theme::FindTheme(QStringLiteral("light_grey"));
    QCOMPARE(lumos->Editor()->style_table().page_margin, 0);
    QCOMPARE(lumos->Editor()->style_table().gutter_text, theme::Color(grey, Role::CWarn));
    QCOMPARE(lumos->Editor()->style_table().outside_background.color(), theme::Color(grey, Role::BgBase));
    QCOMPARE(lumos->ListMarkColour(), theme::Color(grey, Role::CDanger));
    QVERIFY(app.StopNotes());
}

void WindowViewTest::NoteWidthMenuAppliesToOpenTabAndSaves() {
    constexpr int kWidth = 80;  
    App app(Qapp(), TestPaths());
    app.Start();
    em::NotesPane& pane = app.window().Notes();
    QVERIFY(QTest::qWaitFor([&pane] { return pane.Proxy()->rowCount() > 0; }));
    app.window().NewNoteAction()->trigger();
    const QString made = app.state().coverNotes.active;
    QVERIFY(!made.isEmpty());
    QVERIFY(QTest::qWaitFor([&pane, &made] { return pane.PageOf(made) != nullptr; }));
    auto* lumos = dynamic_cast<em::LumosNoteEditor*>(pane.PageOf(made));
    QVERIFY(lumos != nullptr);
    QCOMPARE(lumos->Editor()->max_text_width(), 0);
    QCOMPARE(CheckedNoteWidth(app.window()), 0);

    QAction* eighty = NoteWidthAction(app.window(), kWidth);
    QVERIFY(eighty != nullptr);
    eighty->trigger();
    QCOMPARE(app.state().settings.noteMaxWidth, kWidth);
    QCOMPARE(lumos->Editor()->max_text_width(), kWidth);
    QCOMPARE(CheckedNoteWidth(app.window()), kWidth);
    QCOMPARE(IniValue(TestPaths(), QStringLiteral("note_max_width")).toInt(), kWidth);

    app.window().NewNoteAction()->trigger();
    const QString madeAfter = app.state().coverNotes.active;
    QVERIFY(!madeAfter.isEmpty() && madeAfter != made);
    QVERIFY(QTest::qWaitFor([&pane, &madeAfter] { return pane.PageOf(madeAfter) != nullptr; }));
    auto* lumosAfter = dynamic_cast<em::LumosNoteEditor*>(pane.PageOf(madeAfter));
    QVERIFY(lumosAfter != nullptr);
    QCOMPARE(lumosAfter->Editor()->max_text_width(), kWidth);

    NoteWidthAction(app.window(), 0)->trigger();
    QCOMPARE(lumos->Editor()->max_text_width(), 0);
    QCOMPARE(CheckedNoteWidth(app.window()), 0);
    QVERIFY(app.StopNotes());
}

void WindowViewTest::BadNoteWidthInFileIsNotTaken() {
    constexpr int kBadWidth = 90;  
    WriteIni(TestPaths(), {{QStringLiteral("note_max_width"), kBadWidth}});
    App app(Qapp(), TestPaths());
    app.Start();
    QCOMPARE(app.state().settings.noteMaxWidth, 0);
    QCOMPARE(CheckedNoteWidth(app.window()), 0);
}

namespace {

QString OtherFamily() {
    const QString mono = QFontDatabase::systemFont(QFontDatabase::FixedFont).family();
    for (const QString& family : QFontDatabase::families()) {
        if (family.compare(mono, Qt::CaseInsensitive) != 0 && !family.contains(QLatin1Char('['))) {
            return family;
        }
    }
    return {};
}

}  

void WindowViewTest::NoteFontDialogAppliesToOpenTabAndSaves() {
    const QString family = OtherFamily();
    if (family.isEmpty()) {
        QSKIP("one font family installed");
    }
    App app(Qapp(), TestPaths());
    app.Start();
    em::NotesPane& pane = app.window().Notes();
    QVERIFY(QTest::qWaitFor([&pane] { return pane.Proxy()->rowCount() > 0; }));
    app.window().NewNoteAction()->trigger();
    const QString made = app.state().coverNotes.active;
    QVERIFY(QTest::qWaitFor([&pane, &made] { return pane.PageOf(made) != nullptr; }));
    auto* lumos = dynamic_cast<em::LumosNoteEditor*>(pane.PageOf(made));
    QVERIFY(lumos != nullptr);
    const QString mono = QFontDatabase::systemFont(QFontDatabase::FixedFont).family();
    QCOMPARE(lumos->Editor()->font().family(), mono);
    app.window().ZoomInAction()->trigger();
    app.window().ZoomInAction()->trigger();
    const qreal zoomed = lumos->Editor()->font().pointSizeF();
    QVERIFY(QTest::qWaitFor([this, &app] { return IniValue(TestPaths(), QStringLiteral("zoom")).toDouble() == app.state().settings.zoom; },
                            kZoomWriteWaitMs));

    app.window().NoteFontAction()->trigger();
    QPointer<QFontDialog> dialog = app.window().NoteFontDialog();
    QVERIFY(dialog != nullptr);
    QVERIFY(dialog->isVisible());
    QCOMPARE(dialog->currentFont().family().toLower(), mono.toLower());
    app.window().NoteFontAction()->trigger();
    QCOMPARE(app.window().NoteFontDialog(), dialog.data());
    QCOMPARE(app.window().findChildren<QFontDialog*>().size(), 1);
    QVERIFY(QFile::remove(TestPaths().settingsFile));
    dialog->accept();
    QCOMPARE(app.state().settings.noteFont, QString());
    QVERIFY(!QFile::exists(TestPaths().settingsFile));
    QVERIFY(QTest::qWaitFor([&dialog] { return dialog.isNull(); }));
    app.window().NoteFontAction()->trigger();
    dialog = app.window().NoteFontDialog();
    QVERIFY(dialog != nullptr);
    dialog->setCurrentFont(QFont(family));
    dialog->accept();
    QCOMPARE(app.state().settings.noteFont, family);
    QCOMPARE(lumos->Editor()->font().family(), family);
    QCOMPARE(lumos->Editor()->font().pointSizeF(), zoomed);
    const auto codeFamily = [](em::LumosNoteEditor* editor) {
        return editor->Editor()->style_table()[lumos::NodeKind::code_span].fontFamilies().toStringList().value(0);
    };
    QCOMPARE(codeFamily(lumos), QFontInfo(QFont(family)).fixedPitch() ? family : mono);
    {
        const std::unique_ptr<QMenu> menu(lumos->MakeMenu(QPoint(0, 0)));
        menu->ensurePolished();
        QVERIFY(menu->font().family() != family);
    }
    app.window().ResetZoomAction()->trigger();
    QVERIFY(lumos->Editor()->font().pointSizeF() < zoomed);
    QCOMPARE(lumos->Editor()->font().family(), family);
    QCOMPARE(IniValue(TestPaths(), QStringLiteral("note_font")).toString(), family);
    QVERIFY(QTest::qWaitFor([&dialog] { return dialog.isNull(); }));

    app.window().NewNoteAction()->trigger();
    const QString madeAfter = app.state().coverNotes.active;
    QVERIFY(!madeAfter.isEmpty() && madeAfter != made);
    QVERIFY(QTest::qWaitFor([&pane, &madeAfter] { return pane.PageOf(madeAfter) != nullptr; }));
    auto* lumosAfter = dynamic_cast<em::LumosNoteEditor*>(pane.PageOf(madeAfter));
    QVERIFY(lumosAfter != nullptr);
    QCOMPARE(lumosAfter->Editor()->font().family(), family);

    app.window().NoteFontAction()->trigger();
    dialog = app.window().NoteFontDialog();
    QVERIFY(dialog != nullptr);
    QCOMPARE(dialog->currentFont().family(), family);
    dialog->setCurrentFont(QFont(mono));
    dialog->reject();
    QCOMPARE(app.state().settings.noteFont, family);
    QCOMPARE(lumos->Editor()->font().family(), family);
    QVERIFY(QTest::qWaitFor([&dialog] { return dialog.isNull(); }));

    app.window().NoteFontAction()->trigger();
    dialog = app.window().NoteFontDialog();
    QVERIFY(dialog != nullptr);
    dialog->setCurrentFont(QFont(mono));
    dialog->accept();
    QCOMPARE(app.state().settings.noteFont, QString());
    QCOMPARE(lumos->Editor()->font().family(), mono);
    QCOMPARE(lumosAfter->Editor()->font().family(), mono);
    QCOMPARE(codeFamily(lumos), mono);
    QCOMPARE(IniValue(TestPaths(), QStringLiteral("note_font")).toString(), QString());
    QVERIFY(app.StopNotes());
}

void WindowViewTest::NoteFontInFileAppliesToNewTab() {
    const QString family = OtherFamily();
    if (family.isEmpty()) {
        QSKIP("one font family installed");
    }
    WriteIni(TestPaths(), {{QStringLiteral("note_font"), family}});
    App app(Qapp(), TestPaths());
    app.Start();
    QCOMPARE(app.state().settings.noteFont, family);
    em::NotesPane& pane = app.window().Notes();
    QVERIFY(QTest::qWaitFor([&pane] { return pane.Proxy()->rowCount() > 0; }));
    app.window().NewNoteAction()->trigger();
    const QString made = app.state().coverNotes.active;
    QVERIFY(QTest::qWaitFor([&pane, &made] { return pane.PageOf(made) != nullptr; }));
    auto* lumos = dynamic_cast<em::LumosNoteEditor*>(pane.PageOf(made));
    QVERIFY(lumos != nullptr);
    QCOMPARE(lumos->Editor()->font().family(), family);
    const QString mono = QFontDatabase::systemFont(QFontDatabase::FixedFont).family();
    QAction* useDefault = app.window().DefaultNoteFontAction();
    QVERIFY(useDefault->isEnabled());
    useDefault->trigger();
    QCOMPARE(app.state().settings.noteFont, QString());
    QCOMPARE(lumos->Editor()->font().family(), mono);
    QCOMPARE(IniValue(TestPaths(), QStringLiteral("note_font")).toString(), QString());
    QVERIFY(IniKeys(TestPaths()).contains(QStringLiteral("note_font")));
    QVERIFY(!useDefault->isEnabled());
    pane.SetNoteFont(QStringLiteral("No Such Family 7f3a"));
    QVERIFY(QFontInfo(lumos->Editor()->font()).fixedPitch());
    const auto codeFamily = [lumos] {
        return lumos->Editor()->style_table()[lumos::NodeKind::code_span].fontFamilies().toStringList().value(0);
    };
    pane.SetNoteFont(QString());
    QCOMPARE(codeFamily(), mono);
    pane.SetNoteFont(family);
    QCOMPARE(codeFamily(), QFontInfo(QFont(family)).fixedPitch() ? family : mono);
    QVERIFY(app.StopNotes());
}

void WindowViewTest::CtrlWheelZooms() {
    App app(Qapp(), TestPaths());
    app.Start();
    QWidget* target = app.window().Notes().Tree()->viewport();
    const double start = app.state().settings.zoom;
    const auto wheel = [target](int angle, Qt::KeyboardModifiers mods) {
        const QPointF at(4, 4);
        QWheelEvent event(at, target->mapToGlobal(at), QPoint(), QPoint(0, angle), Qt::NoButton, mods,
                          Qt::NoScrollPhase, false);
        QApplication::sendEvent(target, &event);
    };
    constexpr int kNotch = 120;  
    constexpr int kHalf = kNotch / 2;
    QVERIFY(!app.window().menuBar()->isEnabled());
    wheel(kNotch, Qt::ControlModifier);
    QCOMPARE(app.state().settings.zoom, start);
    QVERIFY(WaitForInputEnabled(app));
    const double one = em::CoverWindow::ZoomIn(start);
    wheel(kNotch, Qt::ControlModifier);
    QCOMPARE(app.state().settings.zoom, one);
    wheel(kNotch, Qt::NoModifier);
    QCOMPARE(app.state().settings.zoom, one);
    wheel(kHalf, Qt::ControlModifier);
    QCOMPARE(app.state().settings.zoom, one);
    wheel(kHalf, Qt::ControlModifier);
    QCOMPARE(app.state().settings.zoom, em::CoverWindow::ZoomIn(one));
    wheel(-2 * kNotch, Qt::ControlModifier);
    QCOMPARE(app.state().settings.zoom, em::CoverWindow::ZoomOut(one));
}

namespace {

em::LumosNoteEditor* OpenLumos(NotesWindow& r, const QString& text) {
    r.core.Start(Base());
    r.Click(kN3);
    r.core.Opened(r.core.LastId(), kN3, text);
    QCoreApplication::sendPostedEvents();
    return qobject_cast<em::LumosNoteEditor*>(r.Pane().PageOf(kN3));
}

}  

void WindowViewTest::FormatBoldKeyAndCheckFollowCursor() {
    NotesWindow r;
    r.window.activateWindow();
    QVERIFY(QTest::qWaitForWindowActive(&r.window));
    em::LumosNoteEditor* lumos = OpenLumos(r, QStringLiteral("word rest"));
    QVERIFY(lumos != nullptr);
    QAction* bold = r.window.Formats().Action(em::FormatItem::Bold);
    QVERIFY(bold->isEnabled());
    QVERIFY(!bold->isChecked());
    lumos->setFocus();
    lumos->Editor()->select(0, 4);
    QTest::keyClick(QApplication::focusWidget(), Qt::Key_B, Qt::ControlModifier);
    QCOMPARE(lumos->Text(), QStringLiteral("**word** rest"));
    QVERIFY(bold->isChecked());
    lumos->Editor()->set_cursor_position(lumos->Editor()->document().buffer().size());
    QVERIFY(!bold->isChecked());
    lumos->Undo();
    QCOMPARE(lumos->Text(), QStringLiteral("word rest"));
    lumos->Editor()->select(0, 4);
    auto* search = r.window.findChild<QLineEdit*>(QStringLiteral("coverSearch"));
    QVERIFY(search != nullptr);
    search->setFocus();
    QTest::keyClick(search, Qt::Key_B, Qt::ControlModifier);
    QCOMPARE(lumos->Text(), QStringLiteral("word rest"));
}

void WindowViewTest::FormatActionsOffWithNoTabOrReadOnly() {
    NotesWindow r;
    QVERIFY(QTest::qWaitForWindowExposed(&r.window));
    em::FormatActions& formats = r.window.Formats();
    QVERIFY(!formats.Action(em::FormatItem::Bold)->isEnabled());
    QVERIFY(!formats.Action(em::FormatItem::HorizontalLine)->isEnabled());
    QVERIFY(!formats.HeadingBox()->isEnabled());
    r.core.Start(Base());
    r.Click(kN3);
    r.core.Reply(r.core.LastId(), {{QStringLiteral("key"), QString(kN3)},
                                   {QStringLiteral("text"), QStringLiteral("big")},
                                   {QStringLiteral("hash"), QStringLiteral("h")},
                                   {QStringLiteral("read_only"), true},
                                   {QStringLiteral("reason"), nr::Word(em::disk::kReasonTooLarge)}});
    QCoreApplication::sendPostedEvents();
    QVERIFY(r.Pane().PageOf(kN3)->IsReadOnly());
    QVERIFY(!formats.Action(em::FormatItem::Bold)->isEnabled());
    QVERIFY(!formats.HeadingAction(1)->isEnabled());
    QVERIFY(!formats.HeadingBox()->isEnabled());
    formats.Action(em::FormatItem::Bold)->trigger();
    QCOMPARE(r.Pane().PageOf(kN3)->Text(), QStringLiteral("big"));
}

void WindowViewTest::FormatActionsFollowReadOnlyAndClose() {
    NotesWindow r;
    QVERIFY(QTest::qWaitForWindowExposed(&r.window));
    em::LumosNoteEditor* lumos = OpenLumos(r, QStringLiteral("word"));
    QVERIFY(lumos != nullptr);
    QAction* bold = r.window.Formats().Action(em::FormatItem::Bold);
    QVERIFY(bold->isEnabled());
    lumos->SetReadOnly(true);
    QVERIFY(!bold->isEnabled());
    lumos->SetReadOnly(false);
    QVERIFY(bold->isEnabled());
    r.Pane().CloseActiveTab();
    QCoreApplication::sendPostedEvents();
    QCOMPARE(r.Tabs().count(), 0);
    QVERIFY(!bold->isEnabled());
}

void WindowViewTest::FormatLinkDialogClosesWithItsTab() {
    constexpr int kGiveUpMs = 2000;
    NotesWindow r;
    QVERIFY(QTest::qWaitForWindowExposed(&r.window));
    em::LumosNoteEditor* lumos = OpenLumos(r, QStringLiteral("word"));
    QVERIFY(lumos != nullptr);
    lumos->Editor()->select(0, 4);
    bool closedByTab = false;
    QTimer::singleShot(0, &r.window, [&r, &closedByTab] {
        QVERIFY(QApplication::activeModalWidget() != nullptr);
        r.Pane().CloseActiveTab();
        QCoreApplication::sendPostedEvents();
        closedByTab = QApplication::activeModalWidget() == nullptr;
    });
    QTimer::singleShot(kGiveUpMs, &r.window, [] {
        if (QWidget* modal = QApplication::activeModalWidget(); modal != nullptr) {
            modal->close();
        }
    });
    r.window.Formats().Action(em::FormatItem::Link)->trigger();
    QVERIFY(closedByTab);
    QCOMPARE(r.Tabs().count(), 0);
}

void WindowViewTest::FormatHeadingBoxAndMenu() {
    NotesWindow r;
    QVERIFY(QTest::qWaitForWindowExposed(&r.window));
    em::LumosNoteEditor* lumos = OpenLumos(r, QStringLiteral("word"));
    QVERIFY(lumos != nullptr);
    em::FormatActions& formats = r.window.Formats();
    emit formats.HeadingBox()->activated(2);
    QCOMPARE(lumos->Text(), QStringLiteral("## word"));
    QCOMPARE(formats.HeadingBox()->currentIndex(), 2);
    formats.HeadingAction(2)->trigger();
    QCOMPARE(lumos->Text(), QStringLiteral("word"));
    QCOMPARE(formats.HeadingBox()->currentIndex(), 0);
}

void WindowViewTest::FormatLinkAskedAndDroppedWhenTyped() {
    NotesWindow r;
    QVERIFY(QTest::qWaitForWindowExposed(&r.window));
    em::LumosNoteEditor* lumos = OpenLumos(r, QStringLiteral("word"));
    QVERIFY(lumos != nullptr);
    em::FormatActions& formats = r.window.Formats();
    QString asked;
    formats.SetAskLink([&asked](QWidget*  , const QString& text) {
        asked = text;
        return std::optional<em::FormatActions::Link>({QStringLiteral("site"), QStringLiteral(" https://x ")});
    });
    lumos->Editor()->set_cursor_position(lumos->Editor()->document().buffer().size());
    formats.Action(em::FormatItem::Link)->trigger();
    QCOMPARE(asked, QString());
    QCOMPARE(lumos->Text(), QStringLiteral("word[site](https://x)"));

    lumos->SetText(QStringLiteral("word"));
    formats.SetAskLink([&r](QWidget*  , const QString&  ) {
        r.Type(kN3, QStringLiteral("y"));
        return std::optional<em::FormatActions::Link>({QStringLiteral("site"), QStringLiteral("https://x")});
    });
    formats.Action(em::FormatItem::Link)->trigger();
    QCOMPARE(lumos->Text(), QStringLiteral("wordy"));

    const QPointer<em::LumosNoteEditor> closed(lumos);
    formats.SetAskLink([&r](QWidget*  , const QString&  ) {
        r.Pane().CloseActiveTab();
        QCoreApplication::sendPostedEvents();
        return std::optional<em::FormatActions::Link>({QStringLiteral("site"), QStringLiteral("https://x")});
    });
    formats.Action(em::FormatItem::Link)->trigger();
    QCOMPARE(r.Tabs().count(), 0);
    QVERIFY(closed.isNull() || !closed->Text().contains(QStringLiteral("](")));
}

namespace {

void KeyToFocused(Qt::Key key, Qt::KeyboardModifiers modifiers = Qt::NoModifier) {
    QTest::keyClick(QApplication::focusWidget(), key, modifiers);
}

constexpr Qt::KeyboardModifiers kCtrlShift = Qt::ControlModifier | Qt::ShiftModifier;

em::LumosNoteEditor* OpenLumosActive(NotesWindow& r, const QString& text) {
    r.window.activateWindow();
    if (!QTest::qWaitForWindowActive(&r.window)) {
        return nullptr;
    }
    em::LumosNoteEditor* lumos = OpenLumos(r, text);
    if (lumos != nullptr) {
        lumos->setFocus();
    }
    return lumos;
}

}  

void WindowViewTest::FormatKeysRunTheirItems() {
    NotesWindow r;
    em::LumosNoteEditor* lumos = OpenLumosActive(r, QStringLiteral("word"));
    QVERIFY(lumos != nullptr);
    em::FormatActions& formats = r.window.Formats();
    struct Case {
        Qt::Key key;
        em::FormatItem item;
    };
    for (const Case& c : {Case{Qt::Key_X, em::FormatItem::Strike}, Case{Qt::Key_C, em::FormatItem::Code},
                          Case{Qt::Key_8, em::FormatItem::BulletList}, Case{Qt::Key_7, em::FormatItem::OrderedList},
                          Case{Qt::Key_9, em::FormatItem::TaskList}, Case{Qt::Key_K, em::FormatItem::CodeBlock}}) {
        lumos->Editor()->select(0, 4);
        KeyToFocused(c.key, kCtrlShift);
        QVERIFY2(formats.Action(c.item)->isChecked(), qPrintable(QString::number(static_cast<int>(c.item))));
        lumos->Undo();
        QCOMPARE(lumos->Text(), QStringLiteral("word"));
    }
    lumos->Editor()->set_cursor_position(0);
    KeyToFocused(Qt::Key_2, Qt::ControlModifier);
    QCOMPARE(lumos->Text(), QStringLiteral("## word"));
    KeyToFocused(Qt::Key_N, kCtrlShift);
    QCOMPARE(lumos->Text(), QStringLiteral("word"));
    KeyToFocused(Qt::Key_6, Qt::ControlModifier);
    QCOMPARE(lumos->Text(), QStringLiteral("###### word"));
    KeyToFocused(Qt::Key_6, Qt::ControlModifier);
    QCOMPARE(lumos->Text(), QStringLiteral("word"));
    r.Tree().setFocus();
    QTest::keyClick(&r.Tree(), Qt::Key_2, Qt::ControlModifier);
    QTest::keyClick(&r.Tree(), Qt::Key_X, kCtrlShift);
    QCOMPARE(lumos->Text(), QStringLiteral("word"));
    lumos->setFocus();
    KeyToFocused(Qt::Key_F, Qt::ControlModifier);
    em::NoteFindBar* bar = r.Pane().FindBarOf(kN3);
    QTest::keyClicks(bar->PatternField(), QStringLiteral("word"));
    KeyToFocused(Qt::Key_Return);
    for (const Qt::Key key : {Qt::Key_B, Qt::Key_I, Qt::Key_2}) {
        QTest::keyClick(bar->PatternField(), key, Qt::ControlModifier);
    }
    QTest::keyClick(bar->PatternField(), Qt::Key_X, kCtrlShift);
    QCOMPARE(lumos->Text(), QStringLiteral("word"));
}

namespace {

qsizetype TableRows(const QString& text) {
    qsizetype rows = 0;
    for (const QString& line : text.split(QLatin1Char('\n'))) {
        rows += line.startsWith(QLatin1Char('|')) ? 1 : 0;
    }
    return rows;
}

QAction* MenuAction(const QMenu& menu, const QString& text) {
    for (QAction* action : menu.actions()) {
        if (action->text() == text) {
            return action;
        }
    }
    return nullptr;
}

}  

void WindowViewTest::TableInsertAndTableMenu() {
    NotesWindow r;
    em::LumosNoteEditor* lumos = OpenLumosActive(r, QStringLiteral("word"));
    QVERIFY(lumos != nullptr);
    em::FormatActions& formats = r.window.Formats();
    QAction* insert = formats.Action(em::TableItem::Insert);
    QAction* next = formats.Action(em::TableItem::NextCell);
    QAction* format = formats.Action(em::TableItem::Format);
    QCOMPARE(lumos->Editor()->font().family(), QFontDatabase::systemFont(QFontDatabase::FixedFont).family());
    lumos->Editor()->set_cursor_position(4);
    QVERIFY(insert->isEnabled());
    QVERIFY(formats.TableButton()->isEnabled());
    QVERIFY(!next->isEnabled());
    QVERIFY(!format->isEnabled());
    QWidget* picker = formats.TablePicker();
    formats.TableButton()->menu()->popup(formats.TableButton()->mapToGlobal(QPoint()));
    for (const Qt::Key key : {Qt::Key_Right, Qt::Key_Down, Qt::Key_Down, Qt::Key_Return}) {
        QTest::keyClick(picker, key);
    }
    const QString text = lumos->Text();
    QVERIFY2(text.startsWith(QStringLiteral("word\n")), qPrintable(text));
    QVERIFY2(text.contains(QStringLiteral("\n| --- | --- |\n")), qPrintable(text));
    QCOMPARE(TableRows(text), 4);
    QVERIFY(!insert->isEnabled());
    QVERIFY(!formats.TableButton()->isEnabled());
    QVERIFY(next->isEnabled());
    QVERIFY(format->isEnabled());
    const std::size_t before = lumos->Editor()->selection().cursor;
    next->trigger();
    QVERIFY(lumos->Editor()->selection().cursor > before);
    QCOMPARE(lumos->Text(), text);
    lumos->Undo();
    QCOMPARE(lumos->Text(), QStringLiteral("word"));
    lumos->ReplaceText(QStringLiteral("|a|b|\n|-|-|\n"));
    lumos->Editor()->set_cursor_position(1);
    QVERIFY(format->isEnabled());
    format->trigger();
    QCOMPARE(lumos->Text(), QStringLiteral("| a   | b   |\n| --- | --- |\n"));
    lumos->Undo();
    QCOMPARE(lumos->Text(), QStringLiteral("|a|b|\n|-|-|\n"));
    constexpr std::size_t kInsideCode = 5;  
    lumos->ReplaceText(QStringLiteral("```\nx\n```\n"));
    lumos->Editor()->set_cursor_position(kInsideCode);
    QVERIFY(!insert->isEnabled());
    QVERIFY(!formats.TableButton()->isEnabled());
    lumos->ReplaceText(QStringLiteral("|a|b|\n|-|-|\n"));
    lumos->SetReadOnly(true);
    for (const em::TableItem item : {em::TableItem::Insert, em::TableItem::NextCell, em::TableItem::PreviousCell,
                                     em::TableItem::NextRow, em::TableItem::PreviousRow, em::TableItem::Format}) {
        QVERIFY2(!formats.Action(item)->isEnabled(), qPrintable(QString::number(static_cast<int>(item))));
    }
    QVERIFY(!formats.TableButton()->isEnabled());
    format->trigger();
    QCOMPARE(lumos->Text(), QStringLiteral("|a|b|\n|-|-|\n"));
}

void WindowViewTest::TablePopupTakesTheKeys() {
    constexpr int kGiveUpMs = 2000;
    NotesWindow r;
    em::LumosNoteEditor* lumos = OpenLumosActive(r, QStringLiteral("word"));
    QVERIFY(lumos != nullptr);
    lumos->Editor()->set_cursor_position(4);
    em::FormatActions& formats = r.window.Formats();
    bool focused = false;
    QTimer::singleShot(0, &r.window, [&formats, &focused] {
        QWidget* popup = QApplication::activePopupWidget();
        QVERIFY(popup != nullptr);
        focused = popup->focusWidget() == formats.TablePicker();
        QTest::keyClick(popup->focusWidget(), Qt::Key_Right);
        QTest::keyClick(popup->focusWidget(), Qt::Key_Return);
    });
    QTimer::singleShot(kGiveUpMs, &r.window, [] {
        if (QWidget* popup = QApplication::activePopupWidget(); popup != nullptr) {
            popup->close();
        }
    });
    formats.Action(em::TableItem::Insert)->trigger();
    QVERIFY(focused);
    QVERIFY(QApplication::activePopupWidget() == nullptr);
    QVERIFY2(lumos->Text().contains(QStringLiteral("\n| --- | --- |")), qPrintable(lumos->Text()));
    QCOMPARE(TableRows(lumos->Text()), 2);
}

void WindowViewTest::TablePickStaysWithItsNote() {
    NotesWindow r;
    em::LumosNoteEditor* lumos = OpenLumosActive(r, QStringLiteral("word"));
    QVERIFY(lumos != nullptr);
    lumos->Editor()->set_cursor_position(4);
    em::FormatActions& formats = r.window.Formats();
    QMenu* popup = formats.TableButton()->menu();
    QWidget* picker = formats.TablePicker();
    popup->popup(formats.TableButton()->mapToGlobal(QPoint()));
    QVERIFY(popup->isVisible());
    const QPoint onLabel(picker->width() / 2, picker->height() - 4);
    QTest::mousePress(picker, Qt::LeftButton, {}, onLabel);
    QTest::mouseRelease(picker, Qt::LeftButton, {}, onLabel);
    QCOMPARE(lumos->Text(), QStringLiteral("word"));
    QVERIFY(popup->isVisible());
    constexpr int kCellCentre = 6 + 11;
    constexpr int kSecondRow = kCellCentre + 22;
    QTest::mouseMove(picker, QPoint(kCellCentre, kSecondRow));
    QTest::mouseMove(picker, onLabel);
    QTest::keyClick(picker, Qt::Key_Return);
    const QString text = lumos->Text();
    QCOMPARE(TableRows(text), 3);
    QVERIFY(!popup->isVisible());
    popup->popup(formats.TableButton()->mapToGlobal(QPoint()));
    QVERIFY(popup->isVisible());
    r.Click(kN1);
    r.core.Opened(r.core.LastId(), kN1, QStringLiteral("other"));
    QCoreApplication::sendPostedEvents();
    auto* other = qobject_cast<em::LumosNoteEditor*>(r.Pane().PageOf(kN1));
    QVERIFY(other != nullptr);
    QVERIFY(!popup->isVisible());
    QTest::keyClick(picker, Qt::Key_Return);
    QCOMPARE(lumos->Text(), text);
    QCOMPARE(other->Text(), QStringLiteral("other"));
}

void WindowViewTest::TabKeysShowNextAndPreviousTab() {
    NotesWindow r;
    const QString table = QStringLiteral("| a | b |\n| --- | --- |\n| 1 | 2 |\n");
    em::LumosNoteEditor* first = OpenLumosActive(r, table);
    QVERIFY(first != nullptr);
    for (const QLatin1String key : {kN1, kN2}) {
        r.Click(key);
        r.core.Opened(r.core.LastId(), key, key);
        QCoreApplication::sendPostedEvents();
        QVERIFY(r.Pane().PageOf(key) != nullptr);
    }
    QTabWidget* tabs = r.Pane().Tabs();
    QCOMPARE(tabs->count(), 3);
    const auto indexOf = [tabs, &r](const QString& key) {
        return tabs->indexOf(r.Pane().PageOf(key)->parentWidget());
    };
    tabs->setCurrentIndex(indexOf(kN3));
    first->setFocus();
    first->Editor()->set_cursor_position(2);  
    QCOMPARE(QApplication::focusWidget(), static_cast<QWidget*>(first->Editor()));
    const QStringList order{kN3, kN1, kN2};
    QCOMPARE(indexOf(kN1), 1);
    QCOMPARE(indexOf(kN2), 2);
    struct TabStep {
        Qt::Key key = Qt::Key_Tab;
        Qt::KeyboardModifiers mods = Qt::ControlModifier;
        bool next = true;
        int shown = 0;
    };
    const std::array<TabStep, 6> steps{{
        {Qt::Key_Tab, Qt::ControlModifier, true, 1},
        {Qt::Key_PageDown, Qt::ControlModifier, true, 2},
        {Qt::Key_Tab, Qt::ControlModifier, true, 0},     
        {Qt::Key_PageUp, Qt::ControlModifier, false, 2},  
        {Qt::Key_Backtab, kCtrlShift, false, 1},
        {Qt::Key_Tab, kCtrlShift, false, 0},
    }};
    QSignalSpy nextRan(r.window.NextTabAction(), &QAction::triggered);
    QSignalSpy previousRan(r.window.PreviousTabAction(), &QAction::triggered);
    const auto run = [&](const TabStep& step) {
        const qsizetype nextBefore = nextRan.size();
        const qsizetype previousBefore = previousRan.size();
        QTest::keyClick(QApplication::focusWidget(), step.key, step.mods);
        QCOMPARE(nextRan.size(), nextBefore + (step.next ? 1 : 0));
        QCOMPARE(previousRan.size(), previousBefore + (step.next ? 0 : 1));
        QCOMPARE(tabs->currentIndex(), step.shown);
    };
    for (const TabStep& step : steps) {
        run(step);
        const QString shownKey = order.at(step.shown);
        QVERIFY2(r.Pane().PageOf(shownKey)->isAncestorOf(QApplication::focusWidget()), qPrintable(shownKey));
    }
    QCOMPARE(first->Text(), table);
    QCOMPARE(first->Editor()->selection().cursor, std::size_t{2});
    r.Pane().Tree()->setFocus();
    for (const TabStep& step : steps) {
        run(step);
        QCOMPARE(QApplication::focusWidget(), static_cast<QWidget*>(r.Pane().Tree()));
    }
}

void WindowViewTest::ListNumberOutOfSequenceMenu() {
    NotesWindow r;
    const QString gap = QStringLiteral("1. a\n3. b\n");
    em::LumosNoteEditor* lumos = OpenLumosActive(r, gap);
    QVERIFY(lumos != nullptr);
    lumos::qt::SourceEditor* edit = lumos->Editor();
    QCOMPARE(edit->marks(em::LumosNoteEditor::kListMarkLayer).size(), std::size_t{1});
    const auto pointAt = [edit](std::size_t offset) {
        edit->set_cursor_position(offset);
        return edit->cursor_rect().center();
    };
    const QString renumber = QStringLiteral("Renumber list");
    const QString toText = QStringLiteral("Make it text");
    {
        const std::unique_ptr<QMenu> onFirst(lumos->MakeMenu(pointAt(0)));
        QVERIFY(MenuAction(*onFirst, renumber) == nullptr);
    }
    {
        const std::unique_ptr<QMenu> menu(lumos->MakeMenu(pointAt(5)));
        QAction* action = MenuAction(*menu, renumber);
        QVERIFY(action != nullptr);
        action->trigger();
        QCOMPARE(lumos->Text(), QStringLiteral("1. a\n2. b\n"));
        QVERIFY(edit->marks(em::LumosNoteEditor::kListMarkLayer).empty());
    }
    lumos->Undo();
    QCOMPARE(lumos->Text(), gap);
    QCOMPARE(edit->marks(em::LumosNoteEditor::kListMarkLayer).size(), std::size_t{1});
    {
        const std::unique_ptr<QMenu> menu(lumos->MakeMenu(pointAt(5)));
        QAction* action = MenuAction(*menu, toText);
        QVERIFY(action != nullptr);
        action->trigger();
        QCOMPARE(lumos->Text(), QStringLiteral("1. a\n3\\. b\n"));
    }
    lumos->Undo();
    const QString moved = QStringLiteral("x\n1. a\n3. b\n");
    for (const auto& change : std::initializer_list<std::function<void()>>{
             [lumos, &moved] { lumos->ReplaceText(moved); },
             [edit] {
                 edit->set_cursor_position(0);
                 edit->insert_text("x\n");
             },
             [lumos, &moved] { lumos->SetText(moved); },
         }) {
        lumos->SetText(gap);
        const std::unique_ptr<QMenu> menu(lumos->MakeMenu(pointAt(5)));
        QAction* action = MenuAction(*menu, renumber);
        QVERIFY(action != nullptr);
        change();
        QCOMPARE(lumos->Text(), moved);
        action->trigger();
        QCOMPARE(lumos->Text(), moved);
    }
    lumos->SetText(gap);
    lumos->SetReadOnly(true);
    const std::unique_ptr<QMenu> readOnly(lumos->MakeMenu(pointAt(5)));
    QVERIFY(MenuAction(*readOnly, renumber) == nullptr);
    QVERIFY(MenuAction(*readOnly, toText) == nullptr);
}

void WindowViewTest::EditKeysRedoAndSearchAll() {
    NotesWindow r;
    em::LumosNoteEditor* lumos = OpenLumosActive(r, QStringLiteral("word"));
    QVERIFY(lumos != nullptr);
    r.Type(kN3, QStringLiteral("x"));
    const QString typed = lumos->Text();
    lumos->setFocus();
    KeyToFocused(Qt::Key_Z, Qt::ControlModifier);
    QCOMPARE(lumos->Text(), QStringLiteral("word"));
    KeyToFocused(Qt::Key_Y, Qt::ControlModifier);
    QCOMPARE(lumos->Text(), typed);
    KeyToFocused(Qt::Key_F, kCtrlShift);
    QCOMPARE(QApplication::focusWidget(), r.window.findChild<QLineEdit*>(QStringLiteral("coverSearch")));
    QVERIFY(!r.Pane().FindBarOf(kN3)->isVisible());
}

void WindowViewTest::FindBarOpensAtTheBottomWithTheSelection() {
    constexpr std::size_t kTwoStart = 4;
    constexpr std::size_t kTwoEnd = 7;
    NotesWindow r;
    QVERIFY(QTest::qWaitForWindowExposed(&r.window));
    QVERIFY(!r.window.FindAction()->isEnabled());
    em::LumosNoteEditor* lumos = OpenLumosActive(r, QStringLiteral("one two\nthree"));
    QVERIFY(lumos != nullptr);
    QVERIFY(r.window.FindAction()->isEnabled());
    em::NoteFindBar* bar = r.Pane().FindBarOf(kN3);
    QVERIFY(bar != nullptr);
    QVERIFY(!bar->isVisible());
    lumos->Editor()->select(kTwoStart, kTwoEnd);
    KeyToFocused(Qt::Key_F, Qt::ControlModifier);
    QVERIFY(bar->isVisible());
    QVERIFY(!bar->ReplaceShown());
    QCOMPARE(bar->PatternField()->text(), QStringLiteral("two"));
    QCOMPARE(QApplication::focusWidget(), bar->PatternField());
    QCOMPARE(bar->PatternField()->selectedText(), QStringLiteral("two"));
    QVERIFY(bar->mapTo(&r.window, QPoint(0, 0)).y() >= lumos->mapTo(&r.window, QPoint(0, lumos->height())).y());
    lumos->Editor()->select(0, lumos->Editor()->document().buffer().size());
    lumos->setFocus();
    KeyToFocused(Qt::Key_F, Qt::ControlModifier);
    QCOMPARE(bar->PatternField()->text(), QStringLiteral("two"));
}

void WindowViewTest::FindBarCounts() {
    NotesWindow r;
    em::LumosNoteEditor* lumos = OpenLumosActive(r, QStringLiteral("one two one"));
    QVERIFY(lumos != nullptr);
    em::NoteFindBar* bar = r.Pane().FindBarOf(kN3);
    lumos->Editor()->set_cursor_position(0);
    KeyToFocused(Qt::Key_F, Qt::ControlModifier);
    QCOMPARE(bar->CountText(), QString());
    QTest::keyClicks(bar->PatternField(), QStringLiteral("one"));
    QCOMPARE(bar->CountText(), QStringLiteral("1/2"));
    QCOMPARE(lumos->Editor()->marks(em::NoteFindBar::kMatchLayer).size(), 2U);
    QCOMPARE(lumos->Editor()->marks(em::NoteFindBar::kCurrentLayer).size(), 1U);
    bar->PatternField()->setText(QStringLiteral("zzz"));
    QCOMPARE(bar->CountText(), QStringLiteral("No matches"));
    QVERIFY(lumos->Editor()->marks(em::NoteFindBar::kMatchLayer).empty());
    bar->RegexBox()->setChecked(true);
    bar->PatternField()->setText(QStringLiteral("("));
    QCOMPARE(bar->CountText(), QStringLiteral("Not a valid pattern"));
    bar->PatternField()->setText(QStringLiteral("o.e"));
    QCOMPARE(bar->CountText(), QStringLiteral("1/2"));
    bar->RegexBox()->setChecked(false);
    bar->CaseBox()->setChecked(true);
    bar->PatternField()->setText(QStringLiteral("ONE"));
    QCOMPARE(bar->CountText(), QStringLiteral("No matches"));
    bar->CaseBox()->setChecked(false);
    bar->WordBox()->setChecked(true);
    bar->PatternField()->setText(QStringLiteral("on"));
    QCOMPARE(bar->CountText(), QStringLiteral("No matches"));
    bar->PatternField()->setText(QStringLiteral("one"));
    QCOMPARE(bar->CountText(), QStringLiteral("1/2"));
    bar->WordBox()->setChecked(false);
    bar->RegexBox()->setChecked(true);
    bar->PatternField()->setText(QStringLiteral("o*"));
    QCOMPARE(bar->CountText(), QStringLiteral("1/3"));
    QVERIFY(!bar->ReplaceAllButton()->isEnabled());
    lumos->Editor()->select(0, 1);
    bar->OpenFind();
    QCOMPARE(bar->PatternField()->text(), QStringLiteral("o*"));
    constexpr std::size_t kTwoStart = 4;
    constexpr std::size_t kTwoEnd = 7;
    lumos->Editor()->select(kTwoStart, kTwoEnd);
    bar->OpenFind();
    QCOMPARE(bar->PatternField()->text(), QStringLiteral("two"));
    QVERIFY(bar->ReplaceAllButton()->isEnabled());
}

void WindowViewTest::FindBarEscapesTheSelectionForRegex() {
    NotesWindow r;
    em::LumosNoteEditor* lumos = OpenLumosActive(r, QStringLiteral("f(x) and f(x)"));
    QVERIFY(lumos != nullptr);
    em::NoteFindBar* bar = r.Pane().FindBarOf(kN3);
    bar->RegexBox()->setChecked(true);
    constexpr std::size_t kCall = 4;
    lumos->Editor()->select(0, kCall);
    KeyToFocused(Qt::Key_F, Qt::ControlModifier);
    QCOMPARE(bar->PatternField()->text(), QStringLiteral("f\\(x\\)"));
    QCOMPARE(bar->CountText(), QStringLiteral("1/2"));
}

void WindowViewTest::FindBarMovesAndWraps() {
    NotesWindow r;
    em::LumosNoteEditor* lumos = OpenLumosActive(r, QStringLiteral("a b a b a"));
    QVERIFY(lumos != nullptr);
    em::NoteFindBar* bar = r.Pane().FindBarOf(kN3);
    lumos->Editor()->set_cursor_position(0);
    KeyToFocused(Qt::Key_F3);
    QVERIFY(bar->isVisible());
    QTest::keyClicks(bar->PatternField(), QStringLiteral("a"));
    QCOMPARE(bar->CountText(), QStringLiteral("1/3"));
    const auto selected = [lumos] {
        const lumos::Selection sel = lumos->Editor()->selection();
        return std::pair{std::min(sel.anchor, sel.cursor), std::max(sel.anchor, sel.cursor)};
    };
    KeyToFocused(Qt::Key_Return);
    QCOMPARE(selected(), (std::pair<std::size_t, std::size_t>{0, 1}));
    KeyToFocused(Qt::Key_F3);
    QCOMPARE(selected(), (std::pair<std::size_t, std::size_t>{4, 5}));
    QCOMPARE(bar->CountText(), QStringLiteral("2/3"));
    KeyToFocused(Qt::Key_Return);
    KeyToFocused(Qt::Key_Return);
    QCOMPARE(selected(), (std::pair<std::size_t, std::size_t>{0, 1}));
    QCOMPARE(bar->CountText(), QStringLiteral("1/3"));
    KeyToFocused(Qt::Key_Return, Qt::ShiftModifier);
    QCOMPARE(selected(), (std::pair<std::size_t, std::size_t>{8, 9}));
    KeyToFocused(Qt::Key_F3, Qt::ShiftModifier);
    QCOMPARE(selected(), (std::pair<std::size_t, std::size_t>{4, 5}));
    QCOMPARE(bar->CountText(), QStringLiteral("2/3"));
    lumos->setFocus();
    KeyToFocused(Qt::Key_F3);
    QCOMPARE(selected(), (std::pair<std::size_t, std::size_t>{8, 9}));
}

void WindowViewTest::FindBarEscClosesAndClearsMarks() {
    NotesWindow r;
    em::LumosNoteEditor* lumos = OpenLumosActive(r, QStringLiteral("a a"));
    QVERIFY(lumos != nullptr);
    em::NoteFindBar* bar = r.Pane().FindBarOf(kN3);
    KeyToFocused(Qt::Key_F, Qt::ControlModifier);
    QTest::keyClicks(bar->PatternField(), QStringLiteral("a"));
    QVERIFY(!lumos->Editor()->marks(em::NoteFindBar::kMatchLayer).empty());
    KeyToFocused(Qt::Key_Escape);
    QVERIFY(!bar->isVisible());
    QVERIFY(lumos->Editor()->marks(em::NoteFindBar::kMatchLayer).empty());
    QVERIFY(lumos->Editor()->marks(em::NoteFindBar::kCurrentLayer).empty());
    QVERIFY(lumos->isAncestorOf(QApplication::focusWidget()) || QApplication::focusWidget() == lumos);
    KeyToFocused(Qt::Key_F, Qt::ControlModifier);
    lumos->setFocus();
    KeyToFocused(Qt::Key_Escape);
    QVERIFY(!bar->isVisible());
    QVERIFY(lumos->Editor()->marks(em::NoteFindBar::kMatchLayer).empty());
}

void WindowViewTest::FindBarReplaceOneAndAll() {
    NotesWindow r;
    em::LumosNoteEditor* lumos = OpenLumosActive(r, QStringLiteral("a b a b a"));
    QVERIFY(lumos != nullptr);
    em::NoteFindBar* bar = r.Pane().FindBarOf(kN3);
    lumos->Editor()->set_cursor_position(0);
    KeyToFocused(Qt::Key_H, Qt::ControlModifier);
    QVERIFY(bar->isVisible());
    QVERIFY(bar->ReplaceShown());
    QVERIFY(!bar->ReplaceButton()->isEnabled());
    QTest::keyClicks(bar->PatternField(), QStringLiteral("a"));
    bar->ReplacementField()->setText(QStringLiteral("x"));
    QVERIFY(bar->ReplaceButton()->isEnabled());
    bar->ReplaceButton()->click();
    QCOMPARE(lumos->Text(), QStringLiteral("x b a b a"));
    QCOMPARE(bar->CountText(), QStringLiteral("1/2"));
    lumos->Undo();
    QCOMPARE(lumos->Text(), QStringLiteral("a b a b a"));
    QCOMPARE(bar->CountText().section(QLatin1Char('/'), 1), QStringLiteral("3"));
    bar->ReplaceAllButton()->click();
    QCOMPARE(lumos->Text(), QStringLiteral("x b x b x"));
    QCOMPARE(bar->CountText(), QStringLiteral("No matches"));
    QVERIFY(!bar->ReplaceAllButton()->isEnabled());
    lumos->Undo();
    QCOMPARE(lumos->Text(), QStringLiteral("a b a b a"));
    bar->ReplacementField()->setFocus();
    KeyToFocused(Qt::Key_Return);
    QCOMPARE(lumos->Text().count(QLatin1Char('x')), 1);
    constexpr std::size_t kLastA = 4;
    lumos->SetText(QStringLiteral("a b a"));
    lumos->Editor()->set_cursor_position(kLastA);
    bar->FindNext(true);
    QCOMPARE(bar->CountText(), QStringLiteral("2/2"));
    bar->ReplaceButton()->click();
    QCOMPARE(lumos->Text(), QStringLiteral("a b x"));
    QCOMPARE(bar->CountText(), QStringLiteral("-/1"));
    QVERIFY(!bar->ReplaceButton()->isEnabled());
    QVERIFY(bar->ReplaceAllButton()->isEnabled());
}

void WindowViewTest::FindBarReadOnlyHasNoReplace() {
    NotesWindow r;
    em::LumosNoteEditor* lumos = OpenLumosActive(r, QStringLiteral("a a"));
    QVERIFY(lumos != nullptr);
    em::NoteFindBar* bar = r.Pane().FindBarOf(kN3);
    lumos->SetReadOnly(true);
    lumos->setFocus();
    KeyToFocused(Qt::Key_H, Qt::ControlModifier);
    QVERIFY(bar->isVisible());
    QVERIFY(!bar->ReplaceShown());
    QTest::keyClicks(bar->PatternField(), QStringLiteral("a"));
    QCOMPARE(bar->CountText(), QStringLiteral("1/2"));
    QVERIFY(!bar->ReplaceButton()->isEnabled());
    lumos->SetReadOnly(false);
    QVERIFY(bar->ReplaceShown());
    QVERIFY(bar->ReplaceButton()->isEnabled());
    QVERIFY(bar->ReplaceAllButton()->isEnabled());
    lumos->SetReadOnly(true);
    QVERIFY(!bar->ReplaceButton()->isEnabled());
    QVERIFY(!bar->ReplaceAllButton()->isEnabled());
    QVERIFY(!bar->ReplaceShown());
}

void WindowViewTest::FindBarFollowsTextChanges() {
    NotesWindow r;
    em::LumosNoteEditor* lumos = OpenLumosActive(r, QStringLiteral("a"));
    QVERIFY(lumos != nullptr);
    em::NoteFindBar* bar = r.Pane().FindBarOf(kN3);
    KeyToFocused(Qt::Key_F, Qt::ControlModifier);
    QTest::keyClicks(bar->PatternField(), QStringLiteral("a"));
    QCOMPARE(bar->CountText().section(QLatin1Char('/'), 1), QStringLiteral("1"));
    r.Type(kN3, QStringLiteral(" a"));
    QCOMPARE(bar->CountText().section(QLatin1Char('/'), 1), QStringLiteral("2"));
    QCOMPARE(lumos->Editor()->marks(em::NoteFindBar::kMatchLayer).size(), 2U);
    lumos->SetText(QStringLiteral("a a a"));
    QCOMPARE(bar->CountText().section(QLatin1Char('/'), 1), QStringLiteral("3"));
    KeyToFocused(Qt::Key_Escape);
    lumos->SetText(QStringLiteral("a a a a"));
    QVERIFY(lumos->Editor()->marks(em::NoteFindBar::kMatchLayer).empty());
}

void WindowViewTest::FindBarPerTabAndGoesWithIt() {
    NotesWindow r;
    em::LumosNoteEditor* lumos = OpenLumosActive(r, QStringLiteral("a"));
    QVERIFY(lumos != nullptr);
    KeyToFocused(Qt::Key_F, Qt::ControlModifier);
    QTest::keyClicks(QApplication::focusWidget(), QStringLiteral("a"));
    const QPointer<em::NoteFindBar> three(r.Pane().FindBarOf(kN3));
    r.Click(kN1);
    r.core.Opened(r.core.LastId(), kN1, QStringLiteral("b"));
    QCoreApplication::sendPostedEvents();
    const QPointer<em::NoteFindBar> one(r.Pane().FindBarOf(kN1));
    QVERIFY(one != nullptr && one != three);
    QCOMPARE(r.Pane().ShownFindBar(), one.data());
    QVERIFY(!one->isVisible());
    r.Pane().PageOf(kN3)->SetText(QStringLiteral("a a"));
    r.Click(kN3);
    QCoreApplication::sendPostedEvents();
    QCOMPARE(r.Pane().ShownFindBar(), three.data());
    QVERIFY(three->isVisible());
    QCOMPARE(three->PatternField()->text(), QStringLiteral("a"));
    QCOMPARE(three->CountText().section(QLatin1Char('/'), 1), QStringLiteral("2"));
    r.Pane().CloseActiveTab();
    QVERIFY(three->PatternField()->text().isEmpty());
    QCoreApplication::sendPostedEvents();
    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    QVERIFY(three.isNull());
    r.core.Messenger();
    QCoreApplication::sendPostedEvents();
    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    QVERIFY(one.isNull());
    QVERIFY(!r.window.FindAction()->isEnabled());
    QVERIFY(!r.window.ReplaceAction()->isEnabled());
    QVERIFY(!r.window.FindNextAction()->isEnabled());
    QVERIFY(!r.window.FindPreviousAction()->isEnabled());
}

void WindowViewTest::FindLogsNoPattern() {
    NotesWindow r;
    em::LumosNoteEditor* lumos = OpenLumosActive(r, QStringLiteral("SECRET SECRET"));
    QVERIFY(lumos != nullptr);
    QLoggingCategory::setFilterRules(QStringLiteral("haoma.*.debug=true"));
    ClearWindowLines();
    const QtMessageHandler before = qInstallMessageHandler(KeepWindowLine);
    em::NoteFindBar* bar = r.Pane().FindBarOf(kN3);
    constexpr std::size_t kFirstWord = 6;
    lumos->Editor()->select(0, kFirstWord);
    bar->OpenReplace();
    bar->ReplacementField()->setText(QStringLiteral("SECRET-NEW"));
    bar->ReplaceButton()->click();
    bar->ReplaceAllButton()->click();
    bar->RegexBox()->setChecked(true);
    bar->PatternField()->setText(QStringLiteral("SECRET("));
    KeyToFocused(Qt::Key_Escape);
    qInstallMessageHandler(before);
    QLoggingCategory::setFilterRules(QString());
    const QStringList lines = WindowLinesNow();
    QVERIFY(std::ranges::any_of(lines, [](const QString& line) { return line.contains(QStringLiteral("replace")); }));
    for (const QString& line : lines) {
        QVERIFY2(!line.contains(QStringLiteral("SECRET")), qPrintable(line));
    }
}

void WindowViewTest::ToolbarIconFollowsPalette() {
    constexpr int kSize = 16;
    constexpr int kHigh = 200;
    constexpr int kLow = 60;
    const QIcon icon = em::ToolbarIcon(em::ToolIcon::Bold);
    const QPalette old = QGuiApplication::palette();
    const QImage before = icon.pixmap(kSize, kSize).toImage();
    QPalette red = old;
    red.setColor(QPalette::Active, QPalette::ButtonText, Qt::red);
    QApplication::setPalette(red);
    const QImage image = icon.pixmap(kSize, kSize).toImage();
    QApplication::setPalette(old);
    QVERIFY(image != before);
    bool found = false;
    for (int y = 0; y < image.height() && !found; ++y) {
        for (int x = 0; x < image.width() && !found; ++x) {
            const QColor c = image.pixelColor(x, y);
            found = c.alpha() > kHigh && c.red() > kHigh && c.green() < kLow;
        }
    }
    QVERIFY(found);
}

void WindowViewTest::BadZoomInFileIsNotTaken() {
    for (const QString& bad : {QStringLiteral("9"), QStringLiteral("0.1"), QStringLiteral("nan"),
                               QStringLiteral("inf"), QStringLiteral("big")}) {
        init();
        WriteIni(TestPaths(), {{QStringLiteral("zoom"), bad}});
        App app(Qapp(), TestPaths());
        app.Start();
        QCOMPARE(app.state().settings.zoom, 1.0);
        QVERIFY2(Qapp().styleSheet().contains(theme::FontSize(1.0)), qPrintable(bad));
    }
}

void WindowViewTest::OtherKeysAreKept() {
    WriteIni(TestPaths(), {{QStringLiteral("debug_log"), true}});
    App app(Qapp(), TestPaths());
    app.Start();
    ThemeAction(app.window(), QStringLiteral("light_grey"))->trigger();
    QCOMPARE(IniKeys(TestPaths()),
             (QStringList{QStringLiteral("debug_log"), QStringLiteral("note_font"), QStringLiteral("note_max_width"),
                          QStringLiteral("restore_tabs"),
                          QStringLiteral("reveal_open_note"), QStringLiteral("theme"), QStringLiteral("zoom")}));
    QVERIFY(haoma::desktop::LocalSettings(TestPaths().settingsFile).DebugLog());
}

void WindowViewTest::UnwritableSettingsKeepTheChoice() {
    QFile blocker(TestDir().filePath(QStringLiteral("config")));
    QVERIFY(blocker.open(QIODevice::WriteOnly));
    blocker.close();
    App app(Qapp(), TestPaths());
    app.Start();
    ThemeAction(app.window(), QStringLiteral("light_grey"))->trigger();
    QCOMPARE(Window(), Bg("light_grey"));
    QCOMPARE(CheckedTheme(app.window()), QStringLiteral("light_grey"));
}

void WindowViewTest::NotesStartAgainAfterTheMessenger() {
    namespace em = haoma::desktop;
    App app(Qapp(), TestPaths());
    app.Start();
    QVERIFY(app.state().coverNotes.running);
    em::Dispatcher& dispatcher = app.dispatcher();
    const auto keeper = [&dispatcher](const QByteArray& line) { dispatcher.OnKeeperLine(line); };
    keeper(R"({"event":"started","first_run":false,"vault_exists":true,"mode":"hard-lock"})");
    dispatcher.OnAction(em::Source::System, em::system_events::kArmKeys);
    dispatcher.OnAction(em::Source::Person, em::person_actions::kSubmitUnlockPin);
    nr::SendSecret(dispatcher, em::keeper::kCheckPin, u"0000");
    keeper(R"({"id":"k-1","ok":true,"match":true})");
    dispatcher.OnAction(em::Source::Person, em::person_actions::kSubmitPassphrase);
    nr::SendSecret(dispatcher, em::keeper::kUnlock, u"p");
    keeper(R"({"event":"mode_changed","mode":"unlocked","reason":"person"})");
    QCOMPARE(app.state().lock.screen, em::screens::Screen::Messenger);
    QVERIFY(!app.state().coverNotes.running);
    QCoreApplication::sendPostedEvents();
    QVERIFY(!app.state().coverNotes.running);
    dispatcher.OnAction(em::Source::System, em::system_events::kTripleEscape);
    QCOMPARE(app.state().lock.screen, em::screens::Screen::Cover);
    QVERIFY(!app.state().coverNotes.running);
    QCoreApplication::sendPostedEvents();
    QVERIFY(app.state().coverNotes.running);
}

void WindowViewTest::TrashAgeFollowsNotesStart() {
    namespace em = haoma::desktop;
    constexpr int kDays = 30;
    constexpr int kLonger = 99999;
    const QList<std::pair<QVariant, int>> cases{
        {QVariant(kDays), kDays},      {QVariant(0), 0}, {QVariant(-1), 0}, {QVariant(QStringLiteral("x")), 0},
        {QVariant(QStringLiteral("2.5")), 0}, {QVariant(kLonger), em::disk::kTrashTtlDaysMax}, {QVariant(), 0}};
    for (const auto& [value, days] : cases) {
        init();
        if (value.isValid()) {
            WriteIni(TestPaths(), {{QStringLiteral("trash_ttl_days"), value}});
        }
        App app(Qapp(), TestPaths());
        app.Start();
        QCOMPARE(app.state().coverNotes.trashTtlDays, days);
        QCOMPARE(app.state().coverNotes.trashNow.isEmpty(), days == 0);
    }
}

namespace {
const Area kArea{&MakeArea<WindowViewTest>};
}  

}  

#include "window_view_test.moc"
